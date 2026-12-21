#include <bred/bred_buffer.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/utf8/utf8.h>
#include <terminal/terminal_kernel.h>

enum {
    BRED_UNDO_PAUSE_MS = 750u,
};

static bool bred_line_ensure(BredLine* line, size_t need_cap) {
    if (need_cap <= line->cap)
        return true;
    size_t next = line->cap ? line->cap * 2u : 32u;
    while (next < need_cap)
        next *= 2u;
    char* grown = realloc(line->text, next);
    if (!grown)
        return false;
    line->text = grown;
    line->cap  = next;
    return true;
}

static bool bred_line_init_n(BredLine* line, const char* s, size_t len) {
    line->text = nullptr;
    line->len  = 0;
    line->cap  = 0;
    if (!bred_line_ensure(line, len + 1u))
        return false;
    if (s && len > 0)
        memcpy(line->text, s, len);
    line->text[len] = '\0';
    line->len       = len;
    return true;
}

static void bred_line_free(BredLine* line) {
    free(line->text);
    line->text = nullptr;
    line->len  = 0;
    line->cap  = 0;
}

static bool bred_lines_ensure_cap(BredBuffer* buf, size_t need) {
    if (need <= buf->line_cap)
        return true;
    size_t next = buf->line_cap ? buf->line_cap * 2u : 16u;
    while (next < need)
        next *= 2u;
    BredLine* grown = realloc(buf->lines, next * sizeof(BredLine));
    if (!grown)
        return false;
    buf->lines    = grown;
    buf->line_cap = next;
    return true;
}

static void bred_edit_op_free(BredEditOp* op) {
    free(op->text);
    bred_props_free(&op->props);
    op->text = nullptr;
    op->len  = 0;
}

static void bred_clear_undo_ops(BredBuffer* buf) {
    for (size_t i = 0; i < buf->undo_len; ++i) {
        bred_edit_op_free(&buf->undo_ops[i]);
    }
    free(buf->undo_ops);
    buf->undo_ops          = nullptr;
    buf->undo_len          = 0;
    buf->undo_cap          = 0;
    buf->undo_cursor       = 0;
    buf->undo_can_coalesce = false;
}

static void bred_truncate_redo_tail(BredBuffer* buf) {
    for (size_t i = buf->undo_cursor; i < buf->undo_len; ++i) {
        bred_edit_op_free(&buf->undo_ops[i]);
    }
    buf->undo_len = buf->undo_cursor;
}

static bool bred_undo_ensure_cap(BredBuffer* buf, size_t need) {
    if (need <= buf->undo_cap)
        return true;
    size_t next = buf->undo_cap ? buf->undo_cap * 2u : 32u;
    while (next < need)
        next *= 2u;
    BredEditOp* grown = realloc(buf->undo_ops, next * sizeof(BredEditOp));
    if (!grown)
        return false;
    buf->undo_ops = grown;
    buf->undo_cap = next;
    return true;
}

/* Start of the valid character that contains byte `off`, or `off` itself if there is none. */
static size_t bred_utf8_char_start(const char* text, size_t len, size_t off) {
    for (size_t back = 1u; back < SUMMA_UTF8_MAX_BYTES && back <= off; ++back) {
        size_t end = off - back;
        if (summa_utf8_decode(text, len, &end, nullptr) && end > off)
            return off - back;
    }
    return off;
}

size_t bred_utf8_next(const char* text, size_t len, size_t off) {
    if (off >= len)
        return len;
    size_t end = bred_utf8_char_start(text, len, off);
    return summa_utf8_decode(text, len, &end, nullptr) ? end : off + 1u;
}

size_t bred_utf8_prev(const char* text, size_t len, size_t off) {
    if (off > len)
        off = len;
    return off > 0 ? bred_utf8_char_start(text, len, off - 1u) : 0;
}

/* Keeps the cursor inside the buffer and off the interior bytes of a multi-byte character. */
static void bred_clamp_cursor(BredBuffer* buf) {
    if (buf->line_count == 0) {
        buf->cursor_line = 0;
        buf->cursor_col  = 0;
        return;
    }
    if (buf->cursor_line >= buf->line_count)
        buf->cursor_line = buf->line_count - 1u;
    const BredLine* cur = &buf->lines[buf->cursor_line];
    if (buf->cursor_col > cur->len)
        buf->cursor_col = cur->len;
    buf->cursor_col = bred_utf8_char_start(cur->text, cur->len, buf->cursor_col);
}

static void bred_clamp_pos(const BredBuffer* buf, size_t* line, size_t* col) {
    if (buf->line_count == 0) {
        *line = 0;
        *col  = 0;
        return;
    }
    if (*line >= buf->line_count)
        *line = buf->line_count - 1u;
    size_t max_col = buf->lines[*line].len;
    if (*col > max_col)
        *col = max_col;
}

static void bred_order_positions(size_t* l0, size_t* c0, size_t* l1, size_t* c1) {
    if (*l0 > *l1 || (*l0 == *l1 && *c0 > *c1)) {
        size_t tl = *l0;
        size_t tc = *c0;
        *l0       = *l1;
        *c0       = *c1;
        *l1       = tl;
        *c1       = tc;
    }
}

bool bred_buffer_add_button(BredBuffer* buf, size_t line, size_t start, size_t end, const KmHostValue* action) {
    if (!buf || !action || line >= buf->line_count || start >= end || end > buf->lines[line].len)
        return false;
    if (buf->button_count == buf->button_cap) {
        const size_t next  = buf->button_cap ? buf->button_cap * 2u : 8u;
        BredButton*  grown = realloc(buf->buttons, next * sizeof(*grown));
        if (!grown)
            return false;
        buf->buttons    = grown;
        buf->button_cap = next;
    }
    const KmHostValue held = km_host_value_clone(action);
    if (held.kind == KM_HOST_NIL)
        return false;
    buf->buttons[buf->button_count++] = (BredButton){.line = line, .start = start, .end = end, .action = held};
    return true;
}

const BredButton* bred_buffer_button_at(const BredBuffer* buf, size_t line, size_t col) {
    for (size_t i = buf ? buf->button_count : 0u; i > 0; --i) { /* the newest wins where two overlap */
        const BredButton* b = &buf->buttons[i - 1u];
        if (b->line == line && col >= b->start && col < b->end)
            return b;
    }
    return nullptr;
}

void bred_buffer_clear_buttons(BredBuffer* buf) {
    for (size_t i = 0; i < buf->button_count; ++i)
        km_host_value_free(&buf->buttons[i].action);
    free(buf->buttons);
    buf->buttons      = nullptr;
    buf->button_count = 0;
    buf->button_cap   = 0;
}

static bool bred_pos_before(size_t l0, size_t c0, size_t l1, size_t c1) {
    return l0 < l1 || (l0 == l1 && c0 < c1);
}

/* Moves or drops the buttons affected by a replacement; see bred_text_replaced. */
static void bred_buttons_adjust(BredBuffer* buf, size_t l0, size_t c0, size_t l1, size_t c1, size_t nl, size_t nc) {
    size_t kept = 0;
    for (size_t i = 0; i < buf->button_count; ++i) {
        BredButton b = buf->buttons[i];
        if (!bred_pos_before(b.line, b.start, l1, c1)) {
            if (b.line == l1) {
                b.start = b.start - c1 + nc;
                b.end   = b.end - c1 + nc;
            }
            b.line = b.line - l1 + nl;
        } else if (bred_pos_before(l0, c0, b.line, b.end)) {
            km_host_value_free(&b.action);
            continue;
        }
        buf->buttons[kept++] = b;
    }
    buf->button_count = kept;
}

/* Lines first..last became first..new_last. Merges that into the change waiting to be reported. */
static void bred_note_change(BredBuffer* buf, size_t first, size_t last, size_t new_last) {
    BredChange* c = &buf->change;
    if (!c->pending) {
        *c = (BredChange){.pending = true, .start = first, .end = new_last, .old_end = last};
        return;
    }
    const size_t reach = last > c->end ? last : c->end; /* in lines as they were just before this edit */
    c->start           = first < c->start ? first : c->start;
    c->old_end         = reach - c->end + c->old_end;
    c->end             = reach - last + new_last;
}

/* The text in (l0,c0)..(l1,c1) was replaced by text ending at (nl,nc). */
static void bred_text_replaced(BredBuffer* buf, size_t l0, size_t c0, size_t l1, size_t c1, size_t nl, size_t nc) {
    bred_note_change(buf, l0, l1, nl);
    bred_buttons_adjust(buf, l0, c0, l1, c1, nl, nc);
}

bool bred_buffer_put_property(BredBuffer* buf, const BredProp* prop) {
    BredProp p = *prop;
    bred_clamp_pos(buf, &p.l0, &p.c0);
    bred_clamp_pos(buf, &p.l1, &p.c1);
    bred_order_positions(&p.l0, &p.c0, &p.l1, &p.c1);
    return !bred_pos_before(p.l0, p.c0, p.l1, p.c1) || bred_props_put(&buf->props, &p);
}

size_t bred_buffer_add_overlay(BredBuffer* buf, size_t l0, size_t c0, size_t l1, size_t c1, unsigned face) {
    bred_clamp_pos(buf, &l0, &c0);
    bred_clamp_pos(buf, &l1, &c1);
    bred_order_positions(&l0, &c0, &l1, &c1);
    const BredProp overlay = {
        .l0 = l0, .c0 = c0, .l1 = l1, .c1 = c1, .kind = BRED_PROP_FACE, .face = face, .id = buf->next_overlay_id + 1u};
    if (!bred_pos_before(l0, c0, l1, c1) || !bred_props_add(&buf->overlays, &overlay))
        return 0u;
    return ++buf->next_overlay_id;
}

static void bred_ranges_inserted(BredBuffer* buf, size_t line, size_t col, size_t end_line, size_t end_col) {
    bred_text_replaced(buf, line, col, line, col, end_line, end_col);
    bred_props_inserted(&buf->props, line, col, end_line, end_col);
    bred_props_inserted(&buf->overlays, line, col, end_line, end_col);
}

static void bred_ranges_deleted(BredBuffer* buf, size_t l0, size_t c0, size_t l1, size_t c1) {
    bred_text_replaced(buf, l0, c0, l1, c1, l0, c0);
    bred_props_deleted(&buf->props, l0, c0, l1, c1, &buf->cut);
    bred_props_deleted(&buf->overlays, l0, c0, l1, c1, nullptr);
}

/* True, and noted for the editor, when read-only text is in the way. */
static bool bred_refuse_edit(BredBuffer* buf, size_t l0, size_t c0, size_t l1, size_t c1) {
    if (!bred_buffer_locked(buf, l0, c0, l1, c1))
        return false;
    buf->edit_refused = true;
    return true;
}

static bool bred_raw_insert(BredBuffer* buf,
                            size_t      line,
                            size_t      col,
                            const char* text,
                            size_t      len,
                            size_t*     out_end_line,
                            size_t*     out_end_col) {
    if (!buf || buf->line_count == 0)
        return false;
    bred_clamp_pos(buf, &line, &col);
    if (len == 0) {
        if (out_end_line)
            *out_end_line = line;
        if (out_end_col)
            *out_end_col = col;
        return true;
    }

    size_t nl_count = 0;
    for (size_t i = 0; i < len; ++i) {
        if (text[i] == '\n')
            nl_count++;
    }

    if (nl_count == 0) {
        BredLine* cur = &buf->lines[line];
        if (!bred_line_ensure(cur, cur->len + len + 1u))
            return false;
        memmove(cur->text + col + len, cur->text + col, cur->len - col + 1u);
        memcpy(cur->text + col, text, len);
        cur->len += len;
        bred_syntax_cache_invalidate(buf, line, line, 0);
        bred_ranges_inserted(buf, line, col, line, col + len);
        if (out_end_line)
            *out_end_line = line;
        if (out_end_col)
            *out_end_col = col + len;
        return true;
    }

    if (!bred_lines_ensure_cap(buf, buf->line_count + nl_count))
        return false;

    BredLine* first    = &buf->lines[line];
    size_t    tail_len = first->len - col;
    char*     tail     = nullptr;
    if (tail_len > 0) {
        tail = malloc(tail_len);
        if (!tail)
            return false;
        memcpy(tail, first->text + col, tail_len);
    }

    if (line + 1u < buf->line_count) {
        memmove(&buf->lines[line + 1u + nl_count],
                &buf->lines[line + 1u],
                (buf->line_count - (line + 1u)) * sizeof(BredLine));
    }

    const char* p    = text;
    const char* end  = text + len;
    const char* nl   = memchr(p, '\n', (size_t)(end - p));
    size_t      seg0 = (size_t)(nl - p);
    if (!bred_line_ensure(&buf->lines[line], col + seg0 + 1u)) {
        if (line + 1u < buf->line_count) {
            memmove(&buf->lines[line + 1u],
                    &buf->lines[line + 1u + nl_count],
                    (buf->line_count - (line + 1u)) * sizeof(BredLine));
        }
        free(tail);
        return false;
    }
    first = &buf->lines[line];
    if (seg0 > 0)
        memcpy(first->text + col, p, seg0);
    first->len              = col + seg0;
    first->text[first->len] = '\0';

    p = nl + 1;
    for (size_t k = 1; k < nl_count; ++k) {
        nl        = memchr(p, '\n', (size_t)(end - p));
        size_t sl = (size_t)(nl - p);
        if (!bred_line_init_n(&buf->lines[line + k], p, sl)) {
            for (size_t j = 1; j < k; ++j)
                bred_line_free(&buf->lines[line + j]);
            if (line + 1u < buf->line_count) {
                memmove(&buf->lines[line + 1u],
                        &buf->lines[line + 1u + nl_count],
                        (buf->line_count - (line + 1u)) * sizeof(BredLine));
            }
            free(tail);
            return false;
        }
        p = nl + 1;
    }

    size_t    last_seg = (size_t)(end - p);
    BredLine* last_ln  = &buf->lines[line + nl_count];
    last_ln->text      = nullptr;
    last_ln->len       = 0;
    last_ln->cap       = 0;
    if (!bred_line_ensure(last_ln, last_seg + tail_len + 1u)) {
        for (size_t j = 1; j < nl_count; ++j)
            bred_line_free(&buf->lines[line + j]);
        if (line + 1u < buf->line_count) {
            memmove(&buf->lines[line + 1u],
                    &buf->lines[line + 1u + nl_count],
                    (buf->line_count - (line + 1u)) * sizeof(BredLine));
        }
        free(tail);
        return false;
    }
    if (last_seg > 0)
        memcpy(last_ln->text, p, last_seg);
    if (tail_len > 0)
        memcpy(last_ln->text + last_seg, tail, tail_len);
    last_ln->len                = last_seg + tail_len;
    last_ln->text[last_ln->len] = '\0';
    free(tail);

    buf->line_count += nl_count;
    bred_syntax_cache_invalidate(buf, line, line, (ptrdiff_t)nl_count);
    bred_ranges_inserted(buf, line, col, line + nl_count, last_seg);
    if (out_end_line)
        *out_end_line = line + nl_count;
    if (out_end_col)
        *out_end_col = last_seg;
    return true;
}

static bool
bred_raw_delete(BredBuffer* buf, size_t l0, size_t c0, size_t l1, size_t c1, char** out_deleted, size_t* out_len) {
    if (!buf || buf->line_count == 0)
        return false;
    bred_props_free(&buf->cut);
    bred_clamp_pos(buf, &l0, &c0);
    bred_clamp_pos(buf, &l1, &c1);
    bred_order_positions(&l0, &c0, &l1, &c1);

    if (out_deleted) {
        size_t dlen = 0;
        char*  del  = bred_buffer_get_range(buf, l0, c0, l1, c1, &dlen);
        if (!del)
            return false;
        *out_deleted = del;
        if (out_len)
            *out_len = dlen;
    }

    if (l0 == l1 && c0 == c1)
        return true;

    if (l0 == l1) {
        BredLine* cur = &buf->lines[l0];
        memmove(cur->text + c0, cur->text + c1, cur->len - c1 + 1u);
        cur->len -= (c1 - c0);
        bred_syntax_cache_invalidate(buf, l0, l0, 0);
        bred_ranges_deleted(buf, l0, c0, l1, c1);
        return true;
    }

    BredLine* first    = &buf->lines[l0];
    BredLine* last     = &buf->lines[l1];
    size_t    tail_len = last->len - c1;
    if (!bred_line_ensure(first, c0 + tail_len + 1u))
        return false;
    last = &buf->lines[l1];
    if (tail_len > 0)
        memcpy(first->text + c0, last->text + c1, tail_len);
    first->len              = c0 + tail_len;
    first->text[first->len] = '\0';

    for (size_t i = l0 + 1u; i <= l1; ++i) {
        bred_line_free(&buf->lines[i]);
    }
    size_t removed = l1 - l0;
    if (l1 + 1u < buf->line_count) {
        memmove(&buf->lines[l0 + 1u], &buf->lines[l1 + 1u], (buf->line_count - (l1 + 1u)) * sizeof(BredLine));
    }
    buf->line_count -= removed;
    bred_syntax_cache_invalidate(buf, l0, l1, -(ptrdiff_t)removed);
    bred_ranges_deleted(buf, l0, c0, l1, c1);
    return true;
}

static bool bred_record_edit(BredBuffer*  buf,
                             BredEditKind kind,
                             size_t       l0,
                             size_t       c0,
                             size_t       l1,
                             size_t       c1,
                             const char*  text,
                             size_t       len,
                             size_t       cb_line,
                             size_t       cb_col,
                             size_t       ca_line,
                             size_t       ca_col,
                             bool         allow_coalesce,
                             bool         is_backspace) {
    bred_truncate_redo_tail(buf);

    uint64_t rev_before = buf->revision;
    uint64_t rev_after  = ++buf->next_revision;
    buf->revision       = rev_after;
    buf->dirty          = (buf->revision != buf->saved_revision);

    bool is_space = (len == 1 && (text[0] == ' ' || text[0] == '\t'));
    bool pause_ok = true;
    if (buf->current_time_ms > buf->undo_last_time_ms) {
        pause_ok = (buf->current_time_ms - buf->undo_last_time_ms) <= BRED_UNDO_PAUSE_MS;
    }

    if (allow_coalesce && !buf->in_group && buf->undo_can_coalesce && buf->undo_len > 0 && pause_ok) {
        BredEditOp* top = &buf->undo_ops[buf->undo_len - 1u];
        if (top->rev_after != buf->saved_revision && !(buf->undo_last_was_space && !is_space)) {
            if (kind == BRED_EDIT_INSERT && !is_backspace && top->kind == BRED_EDIT_INSERT && l0 == top->end_line &&
                c0 == top->end_col) {
                char* grown = realloc(top->text, top->len + len + 1u);
                if (grown) {
                    memcpy(grown + top->len, text, len);
                    top->len += len;
                    grown[top->len]          = '\0';
                    top->text                = grown;
                    top->end_line            = l1;
                    top->end_col             = c1;
                    top->cursor_after_line   = ca_line;
                    top->cursor_after_col    = ca_col;
                    top->rev_after           = rev_after;
                    buf->undo_last_was_space = is_space;
                    buf->undo_last_time_ms   = buf->current_time_ms;
                    return true;
                }
            } else if (kind == BRED_EDIT_DELETE && is_backspace && top->kind == BRED_EDIT_DELETE && l1 == top->line &&
                       c1 == top->col) {
                char* grown = realloc(top->text, top->len + len + 1u);
                if (grown) {
                    memmove(grown + len, grown, top->len + 1u);
                    memcpy(grown, text, len);
                    for (size_t i = 0; i < buf->cut.count; ++i)
                        (void)bred_props_add(&top->props, &buf->cut.items[i]);
                    top->len += len;
                    top->text                = grown;
                    top->line                = l0;
                    top->col                 = c0;
                    top->cursor_after_line   = ca_line;
                    top->cursor_after_col    = ca_col;
                    top->rev_after           = rev_after;
                    buf->undo_last_was_space = is_space;
                    buf->undo_last_time_ms   = buf->current_time_ms;
                    return true;
                }
            }
        }
    }

    if (!bred_undo_ensure_cap(buf, buf->undo_len + 1u))
        return false;
    char* copy = malloc(len + 1u);
    if (!copy)
        return false;
    if (len > 0)
        memcpy(copy, text, len);
    copy[len] = '\0';

    uint64_t gid                   = buf->in_group ? buf->active_group_id : ++buf->next_group_id;
    buf->undo_ops[buf->undo_len++] = (BredEditOp){
        .kind               = kind,
        .line               = l0,
        .col                = c0,
        .end_line           = l1,
        .end_col            = c1,
        .text               = copy,
        .len                = len,
        .cursor_before_line = cb_line,
        .cursor_before_col  = cb_col,
        .cursor_after_line  = ca_line,
        .cursor_after_col   = ca_col,
        .rev_before         = rev_before,
        .rev_after          = rev_after,
        .group_id           = gid,
    };
    if (kind == BRED_EDIT_DELETE) {
        buf->undo_ops[buf->undo_len - 1u].props = buf->cut;
        buf->cut                                = (BredPropList){0};
    }
    buf->undo_cursor = buf->undo_len;

    if (allow_coalesce) {
        buf->undo_can_coalesce   = true;
        buf->undo_last_kind      = kind;
        buf->undo_last_was_space = is_space;
        buf->undo_last_time_ms   = buf->current_time_ms;
    } else {
        buf->undo_can_coalesce = false;
    }
    return true;
}

bool bred_buffer_init(BredBuffer* buf, const char* name) {
    if (!buf)
        return false;
    memset(buf, 0, sizeof(*buf));
    snprintf(buf->name, sizeof(buf->name), "%s", (name && *name) ? name : "*scratch*");
    buf->mode = bred_mode_detect(buf->name, "");
    if (!bred_lines_ensure_cap(buf, 4u))
        return false;
    if (!bred_line_init_n(&buf->lines[0], "", 0)) {
        free(buf->lines);
        buf->lines = nullptr;
        return false;
    }
    buf->line_count = 1;
    return true;
}

void bred_buffer_free(BredBuffer* buf) {
    if (!buf)
        return;
    for (size_t i = 0; i < buf->line_count; ++i) {
        bred_line_free(&buf->lines[i]);
    }
    free(buf->lines);
    free(buf->dired_entries);
    buf->dired_entries     = nullptr;
    buf->dired_entry_count = 0;
    buf->dired_entry_cap   = 0;
    bred_clear_undo_ops(buf);
    bred_syntax_cache_free(&buf->syntax_cache);
    terminal_kernel_destroy_embedded(buf->term);
    buf->term = nullptr;
    bred_buffer_clear_buttons(buf);
    bred_props_free(&buf->props);
    bred_props_free(&buf->overlays);
    bred_props_free(&buf->cut);
    free(buf->mode_line);
    free(buf->header_line);
    free(buf->minors);
    for (size_t i = 0; i < buf->local_count; ++i) {
        free(buf->locals[i].name);
        km_host_value_free(&buf->locals[i].value);
    }
    free(buf->locals);
    km_host_value_free(&buf->revert);
    memset(buf, 0, sizeof(*buf));
}

bool bred_buffer_set_text(BredBuffer* buf, const char* text) {
    if (!buf)
        return false;
    const size_t old_last = buf->line_count > 0 ? buf->line_count - 1u : 0u;
    bred_syntax_cache_free(&buf->syntax_cache);
    for (size_t i = 0; i < buf->line_count; ++i) {
        bred_line_free(&buf->lines[i]);
    }
    buf->line_count = 0;
    bred_buffer_clear_buttons(buf);
    bred_props_free(&buf->props);
    bred_props_free(&buf->overlays);
    bred_clear_undo_ops(buf);

    const char* s = text ? text : "";
    const char* p = s;
    for (;;) {
        const char* nl  = strchr(p, '\n');
        size_t      len = nl ? (size_t)(nl - p) : strlen(p);
        if (len > 0 && p[len - 1u] == '\r')
            len--;
        if (!bred_lines_ensure_cap(buf, buf->line_count + 1u))
            return false;
        if (!bred_line_init_n(&buf->lines[buf->line_count], p, len))
            return false;
        buf->line_count++;
        if (!nl)
            break;
        p = nl + 1;
    }
    bred_note_change(buf, 0, old_last, buf->line_count - 1u);
    buf->cursor_line    = 0;
    buf->cursor_col     = 0;
    buf->goal_col       = 0;
    buf->revision       = 0;
    buf->saved_revision = 0;
    buf->next_revision  = 0;
    buf->dirty          = false;
    return true;
}

char* bred_buffer_to_string(const BredBuffer* buf, size_t* out_len) {
    if (!buf || buf->line_count == 0)
        return nullptr;
    size_t total = 0;
    for (size_t i = 0; i < buf->line_count; ++i) {
        total += buf->lines[i].len + (i + 1u < buf->line_count ? 1u : 0u);
    }
    char* out = malloc(total + 1u);
    if (!out)
        return nullptr;
    size_t pos = 0;
    for (size_t i = 0; i < buf->line_count; ++i) {
        if (buf->lines[i].len > 0) {
            memcpy(out + pos, buf->lines[i].text, buf->lines[i].len);
            pos += buf->lines[i].len;
        }
        if (i + 1u < buf->line_count)
            out[pos++] = '\n';
    }
    out[pos] = '\0';
    if (out_len)
        *out_len = pos;
    return out;
}

bool bred_buffer_load_file(BredBuffer* buf, const char* path) {
    if (!buf || !path)
        return false;
    FILE* f = fopen(path, "rb");
    if (!f)
        return false;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return false;
    }
    long sz = ftell(f);
    if (sz < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return false;
    }
    char* text = malloc((size_t)sz + 1u);
    if (!text) {
        fclose(f);
        return false;
    }
    size_t n = fread(text, 1, (size_t)sz, f);
    fclose(f);
    text[n] = '\0';
    bool ok = bred_buffer_set_text(buf, text);
    free(text);
    if (ok) {
        snprintf(buf->path, sizeof(buf->path), "%.511s", path);
        const char* base = strrchr(path, '/');
        snprintf(buf->name, sizeof(buf->name), "%.63s", base ? base + 1 : path);
        buf->mode = bred_modes_detect(buf->modes,
                                      buf->name,
                                      buf->path,
                                      buf->line_count > 0 ? buf->lines[0].text : "",
                                      buf->line_count > 0 ? buf->lines[0].len : 0u);
    }
    return ok;
}

bool bred_buffer_save_file(BredBuffer* buf, const char* path_override) {
    if (!buf)
        return false;
    const char* target = (path_override && *path_override) ? path_override : buf->path;
    if (!target || !*target)
        return false;
    size_t len  = 0;
    char*  text = bred_buffer_to_string(buf, &len);
    if (!text)
        return false;
    FILE* f = fopen(target, "wb");
    if (!f) {
        free(text);
        return false;
    }
    size_t written = fwrite(text, 1, len, f);
    int    rc      = fclose(f);
    free(text);
    if (written == len && rc == 0) {
        if (path_override && *path_override) {
            snprintf(buf->path, sizeof(buf->path), "%.511s", path_override);
            const char* base = strrchr(path_override, '/');
            snprintf(buf->name, sizeof(buf->name), "%.63s", base ? base + 1 : path_override);
            buf->mode = bred_modes_detect(buf->modes,
                                          buf->name,
                                          buf->path,
                                          buf->line_count > 0 ? buf->lines[0].text : "",
                                          buf->line_count > 0 ? buf->lines[0].len : 0u);
        }
        buf->saved_revision    = buf->revision;
        buf->dirty             = false;
        buf->undo_can_coalesce = false;
        return true;
    }
    return false;
}

void bred_buffer_set_time_ms(BredBuffer* buf, uint64_t now_ms) {
    if (buf)
        buf->current_time_ms = now_ms;
}

void bred_buffer_break_undo_coalesce(BredBuffer* buf) {
    if (buf)
        buf->undo_can_coalesce = false;
}

void bred_buffer_undo_begin_group(BredBuffer* buf) {
    if (!buf)
        return;
    if (buf->group_depth == 0) {
        buf->in_group          = true;
        buf->active_group_id   = ++buf->next_group_id;
        buf->undo_can_coalesce = false;
    }
    buf->group_depth++;
}

void bred_buffer_undo_end_group(BredBuffer* buf) {
    if (!buf)
        return;
    if (buf->group_depth > 0)
        buf->group_depth--;
    if (buf->group_depth == 0) {
        buf->in_group          = false;
        buf->undo_can_coalesce = false;
    }
}

/* Repeats or reverts a recorded edit. Its text comes back with exactly the properties it was deleted with. */
static bool bred_apply_op(BredBuffer* buf, BredEditOp* op, bool insert) {
    if (!insert) {
        if (!bred_raw_delete(buf, op->line, op->col, op->end_line, op->end_col, nullptr, nullptr))
            return false;
        bred_props_free(&op->props);
        op->props = buf->cut;
        buf->cut  = (BredPropList){0};
        return true;
    }
    if (!bred_raw_insert(buf, op->line, op->col, op->text, op->len, nullptr, nullptr))
        return false;
    (void)bred_props_remove(&buf->props, op->line, op->col, op->end_line, op->end_col, nullptr);
    for (size_t i = 0; i < op->props.count; ++i)
        (void)bred_props_put(&buf->props, &op->props.items[i]);
    return true;
}

/* Undoes or redoes one group. A group that fails part way, or that read-only text stops, is left as it was. */
static bool bred_undo_step(BredBuffer* buf, bool undo) {
    if (!buf || buf->read_only || buf->undo_cursor == (undo ? 0u : buf->undo_len))
        return false;
    buf->undo_can_coalesce = false;
    const size_t   start   = buf->undo_cursor;
    const size_t   line    = buf->cursor_line;
    const size_t   col     = buf->cursor_col;
    const uint64_t rev     = buf->revision;
    const uint64_t gid     = buf->undo_ops[undo ? start - 1u : start].group_id;
    while (buf->undo_cursor != (undo ? 0u : buf->undo_len)) {
        BredEditOp* op = &buf->undo_ops[undo ? buf->undo_cursor - 1u : buf->undo_cursor];
        if (op->group_id != gid)
            break;
        const bool   insert = (op->kind == BRED_EDIT_INSERT) != undo;
        const size_t l1     = insert ? op->line : op->end_line;
        const size_t c1     = insert ? op->col : op->end_col;
        if (bred_refuse_edit(buf, op->line, op->col, l1, c1) || !bred_apply_op(buf, op, insert)) {
            while (buf->undo_cursor != start) {
                op = &buf->undo_ops[undo ? buf->undo_cursor++ : --buf->undo_cursor];
                (void)bred_apply_op(buf, op, (op->kind == BRED_EDIT_INSERT) == undo);
            }
            buf->cursor_line = line;
            buf->cursor_col  = col;
            buf->revision    = rev;
            return false;
        }
        buf->undo_cursor = undo ? buf->undo_cursor - 1u : buf->undo_cursor + 1u;
        buf->cursor_line = undo ? op->cursor_before_line : op->cursor_after_line;
        buf->cursor_col  = undo ? op->cursor_before_col : op->cursor_after_col;
        buf->revision    = undo ? op->rev_before : op->rev_after;
    }
    bred_clamp_cursor(buf);
    buf->goal_col = buf->cursor_col;
    buf->dirty    = (buf->revision != buf->saved_revision);
    return true;
}

bool bred_buffer_undo(BredBuffer* buf) {
    return bred_undo_step(buf, true);
}

bool bred_buffer_redo(BredBuffer* buf) {
    return bred_undo_step(buf, false);
}

char* bred_buffer_get_range(const BredBuffer* buf, size_t l0, size_t c0, size_t l1, size_t c1, size_t* out_len) {
    if (!buf || buf->line_count == 0)
        return nullptr;
    bred_clamp_pos(buf, &l0, &c0);
    bred_clamp_pos(buf, &l1, &c1);
    bred_order_positions(&l0, &c0, &l1, &c1);

    size_t total = 0;
    if (l0 == l1) {
        total = c1 - c0;
    } else {
        total = (buf->lines[l0].len - c0) + 1u;
        for (size_t i = l0 + 1u; i < l1; ++i)
            total += buf->lines[i].len + 1u;
        total += c1;
    }

    char* out = malloc(total + 1u);
    if (!out)
        return nullptr;
    size_t pos = 0;
    if (l0 == l1) {
        if (total > 0) {
            memcpy(out, buf->lines[l0].text + c0, total);
            pos = total;
        }
    } else {
        size_t head = buf->lines[l0].len - c0;
        if (head > 0) {
            memcpy(out + pos, buf->lines[l0].text + c0, head);
            pos += head;
        }
        out[pos++] = '\n';
        for (size_t i = l0 + 1u; i < l1; ++i) {
            if (buf->lines[i].len > 0) {
                memcpy(out + pos, buf->lines[i].text, buf->lines[i].len);
                pos += buf->lines[i].len;
            }
            out[pos++] = '\n';
        }
        if (c1 > 0) {
            memcpy(out + pos, buf->lines[l1].text, c1);
            pos += c1;
        }
    }
    out[pos] = '\0';
    if (out_len)
        *out_len = pos;
    return out;
}

bool bred_buffer_delete_range(BredBuffer* buf, size_t l0, size_t c0, size_t l1, size_t c1, bool record_undo) {
    if (!buf || buf->read_only || buf->line_count == 0)
        return false;
    bred_clamp_pos(buf, &l0, &c0);
    bred_clamp_pos(buf, &l1, &c1);
    bred_order_positions(&l0, &c0, &l1, &c1);
    if ((l0 == l1 && c0 == c1) || bred_refuse_edit(buf, l0, c0, l1, c1))
        return false;

    size_t cb_line = buf->cursor_line;
    size_t cb_col  = buf->cursor_col;
    char*  deleted = nullptr;
    size_t dlen    = 0;
    if (!bred_raw_delete(buf, l0, c0, l1, c1, record_undo ? &deleted : nullptr, &dlen))
        return false;

    buf->cursor_line = l0;
    buf->cursor_col  = c0;
    bred_clamp_cursor(buf);
    buf->goal_col = buf->cursor_col;

    if (record_undo) {
        bred_record_edit(buf,
                         BRED_EDIT_DELETE,
                         l0,
                         c0,
                         l1,
                         c1,
                         deleted,
                         dlen,
                         cb_line,
                         cb_col,
                         buf->cursor_line,
                         buf->cursor_col,
                         false,
                         false);
        free(deleted);
    } else {
        buf->dirty = true;
    }
    return true;
}

bool bred_buffer_replace_range(
    BredBuffer* buf, size_t l0, size_t c0, size_t l1, size_t c1, const char* text, size_t len, bool record_undo) {
    if (!buf || buf->read_only || !text)
        return false;
    bred_clamp_pos(buf, &l0, &c0);
    bred_clamp_pos(buf, &l1, &c1);
    bred_order_positions(&l0, &c0, &l1, &c1);
    if (bred_refuse_edit(buf, l0, c0, l1, c1))
        return false;

    if (record_undo)
        bred_buffer_undo_begin_group(buf);
    if (l0 != l1 || c0 != c1) {
        bred_buffer_delete_range(buf, l0, c0, l1, c1, record_undo);
    } else {
        buf->cursor_line = l0;
        buf->cursor_col  = c0;
    }
    bool ok = bred_buffer_insert_text(buf, text, len, record_undo);
    if (record_undo)
        bred_buffer_undo_end_group(buf);
    return ok;
}

bool bred_buffer_insert_char(BredBuffer* buf, char ch, bool record_undo) {
    if (!buf || buf->read_only || buf->line_count == 0)
        return false;
    bred_clamp_cursor(buf);
    if (bred_refuse_edit(buf, buf->cursor_line, buf->cursor_col, buf->cursor_line, buf->cursor_col))
        return false;

    char   norm    = (ch == '\r') ? '\n' : ch;
    size_t cb_line = buf->cursor_line;
    size_t cb_col  = buf->cursor_col;
    size_t el      = cb_line;
    size_t ec      = cb_col;
    if (!bred_raw_insert(buf, cb_line, cb_col, &norm, 1u, &el, &ec))
        return false;

    buf->cursor_line = el;
    buf->cursor_col  = ec;
    buf->goal_col    = ec;

    if (record_undo) {
        bred_record_edit(
            buf, BRED_EDIT_INSERT, cb_line, cb_col, el, ec, &norm, 1u, cb_line, cb_col, el, ec, norm != '\n', false);
    } else {
        buf->dirty = true;
    }
    return true;
}

bool bred_buffer_insert_text(BredBuffer* buf, const char* text, size_t len, bool record_undo) {
    if (!buf || buf->read_only || !text || buf->line_count == 0)
        return false;
    if (len == 0)
        return true;
    bred_clamp_cursor(buf);
    if (bred_refuse_edit(buf, buf->cursor_line, buf->cursor_col, buf->cursor_line, buf->cursor_col))
        return false;

    char*  norm = malloc(len + 1u);
    size_t nlen = 0;
    if (!norm)
        return false;
    for (size_t i = 0; i < len; ++i) {
        if (text[i] == '\r') {
            norm[nlen++] = '\n';
            if (i + 1u < len && text[i + 1u] == '\n')
                i++;
        } else {
            norm[nlen++] = text[i];
        }
    }
    norm[nlen] = '\0';

    size_t cb_line = buf->cursor_line;
    size_t cb_col  = buf->cursor_col;
    size_t el      = cb_line;
    size_t ec      = cb_col;
    bool   ok      = bred_raw_insert(buf, cb_line, cb_col, norm, nlen, &el, &ec);
    if (ok) {
        buf->cursor_line = el;
        buf->cursor_col  = ec;
        buf->goal_col    = ec;
        if (record_undo) {
            bred_record_edit(
                buf, BRED_EDIT_INSERT, cb_line, cb_col, el, ec, norm, nlen, cb_line, cb_col, el, ec, false, false);
        } else {
            buf->dirty = true;
        }
    }
    free(norm);
    return ok;
}

bool bred_buffer_backspace(BredBuffer* buf, bool record_undo) {
    if (!buf || buf->read_only || buf->line_count == 0)
        return false;
    bred_clamp_cursor(buf);
    if (buf->cursor_line == 0 && buf->cursor_col == 0)
        return false;

    size_t cb_line = buf->cursor_line;
    size_t cb_col  = buf->cursor_col;
    size_t l0      = cb_line;
    size_t c0      = cb_col;
    if (c0 > 0) {
        c0 = bred_utf8_prev(buf->lines[l0].text, buf->lines[l0].len, c0);
    } else {
        l0--;
        c0 = buf->lines[l0].len;
    }

    char*  deleted = nullptr;
    size_t dlen    = 0;
    if (bred_refuse_edit(buf, l0, c0, cb_line, cb_col) ||
        !bred_raw_delete(buf, l0, c0, cb_line, cb_col, record_undo ? &deleted : nullptr, &dlen))
        return false;

    buf->cursor_line = l0;
    buf->cursor_col  = c0;
    buf->goal_col    = c0;

    if (record_undo) {
        bred_record_edit(buf,
                         BRED_EDIT_DELETE,
                         l0,
                         c0,
                         cb_line,
                         cb_col,
                         deleted,
                         dlen,
                         cb_line,
                         cb_col,
                         l0,
                         c0,
                         deleted[0] != '\n',
                         true);
        free(deleted);
    } else {
        buf->dirty = true;
    }
    return true;
}

bool bred_buffer_delete_char(BredBuffer* buf, bool record_undo) {
    if (!buf || buf->read_only || buf->line_count == 0)
        return false;
    bred_clamp_cursor(buf);

    size_t cb_line = buf->cursor_line;
    size_t cb_col  = buf->cursor_col;
    size_t l1      = cb_line;
    size_t c1      = cb_col;
    if (cb_col < buf->lines[cb_line].len) {
        c1 = bred_utf8_next(buf->lines[cb_line].text, buf->lines[cb_line].len, cb_col);
    } else if (cb_line + 1u < buf->line_count) {
        l1 = cb_line + 1u;
        c1 = 0;
    } else {
        return false;
    }

    char*  deleted = nullptr;
    size_t dlen    = 0;
    if (bred_refuse_edit(buf, cb_line, cb_col, l1, c1) ||
        !bred_raw_delete(buf, cb_line, cb_col, l1, c1, record_undo ? &deleted : nullptr, &dlen))
        return false;

    buf->goal_col = buf->cursor_col;
    if (record_undo) {
        bred_record_edit(buf,
                         BRED_EDIT_DELETE,
                         cb_line,
                         cb_col,
                         l1,
                         c1,
                         deleted,
                         dlen,
                         cb_line,
                         cb_col,
                         buf->cursor_line,
                         buf->cursor_col,
                         false,
                         false);
        free(deleted);
    } else {
        buf->dirty = true;
    }
    return true;
}

char* bred_buffer_kill_line(BredBuffer* buf, bool record_undo) {
    if (!buf || buf->read_only || buf->line_count == 0)
        return nullptr;
    bred_clamp_cursor(buf);
    BredLine* cur = &buf->lines[buf->cursor_line];
    if (buf->cursor_col < cur->len) {
        size_t l0     = buf->cursor_line;
        size_t c0     = buf->cursor_col;
        size_t c1     = cur->len;
        char*  killed = bred_buffer_get_range(buf, l0, c0, l0, c1, nullptr);
        if (!killed)
            return nullptr;
        if (!bred_buffer_delete_range(buf, l0, c0, l0, c1, record_undo)) {
            free(killed);
            return nullptr;
        }
        return killed;
    }
    if (buf->cursor_line + 1u < buf->line_count) {
        if (bred_buffer_delete_char(buf, record_undo)) {
            char* nl = malloc(2u);
            if (nl) {
                nl[0] = '\n';
                nl[1] = '\0';
            }
            return nl;
        }
    }
    return nullptr;
}

static bool bred_step_forward(BredBuffer* buf) {
    const BredLine* cur = &buf->lines[buf->cursor_line];
    if (buf->cursor_col < cur->len) {
        buf->cursor_col = bred_utf8_next(cur->text, cur->len, buf->cursor_col);
    } else if (buf->cursor_line + 1u < buf->line_count) {
        buf->cursor_line++;
        buf->cursor_col = 0;
    } else {
        return false;
    }
    return true;
}

static bool bred_step_backward(BredBuffer* buf) {
    const BredLine* cur = &buf->lines[buf->cursor_line];
    if (buf->cursor_col > 0) {
        buf->cursor_col = bred_utf8_prev(cur->text, cur->len, buf->cursor_col);
    } else if (buf->cursor_line > 0) {
        buf->cursor_line--;
        buf->cursor_col = buf->lines[buf->cursor_line].len;
    } else {
        return false;
    }
    return true;
}

static bool bred_cursor_on_hidden(const BredBuffer* buf) {
    return buf->props.kinds[BRED_PROP_INVISIBLE] > 0u &&
           bred_buffer_property_at(buf, buf->cursor_line, buf->cursor_col, "invisible");
}

void bred_buffer_move(BredBuffer* buf, int dline, int dcol) {
    if (!buf || buf->line_count == 0)
        return;
    bred_buffer_break_undo_coalesce(buf);
    bred_clamp_cursor(buf);
    if (dline != 0) {
        buf->cursor_line = bred_buffer_visible_line(buf, buf->cursor_line, dline);
        if (dcol == 0)
            buf->cursor_col = buf->goal_col;
        bred_clamp_cursor(buf);
        while (bred_cursor_on_hidden(buf) && buf->cursor_col < buf->lines[buf->cursor_line].len)
            bred_step_forward(buf);
    }
    for (int i = 0; i < dcol; ++i) {
        while (bred_step_forward(buf) && bred_cursor_on_hidden(buf)) {
        }
    }
    for (int i = 0; i > dcol; --i) {
        while (bred_step_backward(buf) && bred_cursor_on_hidden(buf)) {
        }
        while (bred_cursor_on_hidden(buf) && bred_step_forward(buf)) { /* the buffer starts with hidden text */
        }
    }
    bred_clamp_cursor(buf);
    if (dcol != 0 || dline == 0)
        buf->goal_col = buf->cursor_col;
}

void bred_buffer_move_vert(BredBuffer* buf, int dline) {
    bred_buffer_move(buf, dline, 0);
}

void bred_buffer_move_bol(BredBuffer* buf) {
    if (buf) {
        bred_buffer_break_undo_coalesce(buf);
        buf->cursor_col = 0;
        buf->goal_col   = 0;
    }
}

void bred_buffer_move_eol(BredBuffer* buf) {
    if (!buf || buf->line_count == 0)
        return;
    bred_buffer_break_undo_coalesce(buf);
    bred_clamp_cursor(buf);
    buf->cursor_col = buf->lines[buf->cursor_line].len;
    buf->goal_col   = buf->cursor_col;
}

void bred_buffer_move_bob(BredBuffer* buf) {
    if (!buf)
        return;
    bred_buffer_break_undo_coalesce(buf);
    buf->cursor_line = 0;
    buf->cursor_col  = 0;
    buf->goal_col    = 0;
}

void bred_buffer_move_eob(BredBuffer* buf) {
    if (!buf || buf->line_count == 0)
        return;
    bred_buffer_break_undo_coalesce(buf);
    buf->cursor_line = buf->line_count - 1u;
    buf->cursor_col  = buf->lines[buf->cursor_line].len;
    buf->goal_col    = buf->cursor_col;
}

static bool bred_is_word_ch(char ch) {
    unsigned char u = (unsigned char)ch;
    return isalnum(u) || u == '_';
}

void bred_buffer_move_word_forward(BredBuffer* buf) {
    if (!buf || buf->line_count == 0)
        return;
    bred_buffer_break_undo_coalesce(buf);
    bred_clamp_cursor(buf);

    for (;;) {
        const BredLine* cur = &buf->lines[buf->cursor_line];
        while (buf->cursor_col < cur->len && !bred_is_word_ch(cur->text[buf->cursor_col]))
            buf->cursor_col++;
        if (buf->cursor_col < cur->len) {
            while (buf->cursor_col < cur->len && bred_is_word_ch(cur->text[buf->cursor_col]))
                buf->cursor_col++;
            break;
        }
        if (buf->cursor_line + 1u >= buf->line_count)
            break;
        buf->cursor_line++;
        buf->cursor_col = 0;
    }
    buf->goal_col = buf->cursor_col;
}

void bred_buffer_move_word_backward(BredBuffer* buf) {
    if (!buf || buf->line_count == 0)
        return;
    bred_buffer_break_undo_coalesce(buf);
    bred_clamp_cursor(buf);

    for (;;) {
        const BredLine* cur = &buf->lines[buf->cursor_line];
        while (buf->cursor_col > 0 && !bred_is_word_ch(cur->text[buf->cursor_col - 1u]))
            buf->cursor_col--;
        if (buf->cursor_col > 0) {
            while (buf->cursor_col > 0 && bred_is_word_ch(cur->text[buf->cursor_col - 1u]))
                buf->cursor_col--;
            break;
        }
        if (buf->cursor_line == 0)
            break;
        buf->cursor_line--;
        buf->cursor_col = buf->lines[buf->cursor_line].len;
    }
    buf->goal_col = buf->cursor_col;
}

char* bred_buffer_kill_word_forward(BredBuffer* buf, bool record_undo) {
    if (!buf || buf->read_only || buf->line_count == 0)
        return nullptr;
    bred_clamp_cursor(buf);
    size_t l0 = buf->cursor_line;
    size_t c0 = buf->cursor_col;
    bred_buffer_move_word_forward(buf);
    size_t l1 = buf->cursor_line;
    size_t c1 = buf->cursor_col;
    if (l0 == l1 && c0 == c1)
        return nullptr;
    buf->cursor_line = l0;
    buf->cursor_col  = c0;
    char* killed     = bred_buffer_get_range(buf, l0, c0, l1, c1, nullptr);
    if (!killed)
        return nullptr;
    if (!bred_buffer_delete_range(buf, l0, c0, l1, c1, record_undo)) {
        free(killed);
        return nullptr;
    }
    return killed;
}

char* bred_buffer_kill_word_backward(BredBuffer* buf, bool record_undo) {
    if (!buf || buf->read_only || buf->line_count == 0)
        return nullptr;
    bred_clamp_cursor(buf);
    size_t l1 = buf->cursor_line;
    size_t c1 = buf->cursor_col;
    bred_buffer_move_word_backward(buf);
    size_t l0 = buf->cursor_line;
    size_t c0 = buf->cursor_col;
    if (l0 == l1 && c0 == c1)
        return nullptr;
    char* killed = bred_buffer_get_range(buf, l0, c0, l1, c1, nullptr);
    if (!killed)
        return nullptr;
    buf->cursor_line = l1;
    buf->cursor_col  = c1;
    if (!bred_buffer_delete_range(buf, l0, c0, l1, c1, record_undo)) {
        free(killed);
        return nullptr;
    }
    return killed;
}

void bred_buffer_word_bounds_at(
    const BredBuffer* buf, size_t line, size_t col, size_t* out_start_col, size_t* out_end_col) {
    size_t s = 0, e = 0;
    if (buf && line < buf->line_count) {
        const BredLine* ln = &buf->lines[line];
        if (ln->len > 0) {
            size_t c = col < ln->len ? col : ln->len - 1u;
            if (bred_is_word_ch(ln->text[c])) {
                s = c;
                e = c + 1u;
                while (s > 0 && bred_is_word_ch(ln->text[s - 1u]))
                    s--;
                while (e < ln->len && bred_is_word_ch(ln->text[e]))
                    e++;
            } else if (ln->text[c] == ' ' || ln->text[c] == '\t') {
                s = c;
                e = c + 1u;
                while (s > 0 && (ln->text[s - 1u] == ' ' || ln->text[s - 1u] == '\t'))
                    s--;
                while (e < ln->len && (ln->text[e] == ' ' || ln->text[e] == '\t'))
                    e++;
            } else {
                s = c;
                e = c + 1u;
            }
        }
    }
    if (out_start_col)
        *out_start_col = s;
    if (out_end_col)
        *out_end_col = e;
}

static size_t bred_cursor_byte_offset(const BredBuffer* buf, const char* full) {
    (void)full;
    size_t off = 0;
    for (size_t i = 0; i < buf->cursor_line && i < buf->line_count; ++i) {
        off += buf->lines[i].len + 1u;
    }
    if (buf->cursor_line < buf->line_count) {
        size_t c = buf->cursor_col;
        if (c > buf->lines[buf->cursor_line].len)
            c = buf->lines[buf->cursor_line].len;
        off += c;
    }
    return off;
}

static void bred_offset_to_line_col(const BredBuffer* buf, size_t off, size_t* out_line, size_t* out_col) {
    size_t rem = off;
    for (size_t i = 0; i < buf->line_count; ++i) {
        if (rem <= buf->lines[i].len) {
            *out_line = i;
            *out_col  = rem;
            return;
        }
        rem -= (buf->lines[i].len + 1u);
    }
    *out_line = buf->line_count - 1u;
    *out_col  = buf->lines[*out_line].len;
}

static bool bred_sexp_is_delim(char ch) {
    return ch <= ' ' || ch == '(' || ch == ')' || ch == '[' || ch == ']' || ch == '{' || ch == '}' || ch == '"' ||
           ch == ';';
}

void bred_buffer_move_sexp_forward(BredBuffer* buf) {
    if (!buf || buf->line_count == 0)
        return;
    bred_buffer_break_undo_coalesce(buf);
    bred_clamp_cursor(buf);
    size_t total = 0;
    char*  text  = bred_buffer_to_string(buf, &total);
    if (!text)
        return;
    size_t p = bred_cursor_byte_offset(buf, text);
    while (p < total) {
        if (text[p] <= ' ') {
            p++;
        } else if (text[p] == ';') {
            while (p < total && text[p] != '\n')
                p++;
        } else {
            break;
        }
    }
    while (p < total && (text[p] == '\'' || text[p] == '`' || text[p] == ',' || text[p] == '#')) {
        if (p + 1u < total && text[p] == '#' && text[p + 1u] == '\\') {
            p += 2u;
            if (p < total) {
                p++;
                while (p < total && isalpha((unsigned char)text[p]))
                    p++;
            }
            goto finish;
        }
        if (p + 1u < total && text[p] == '#' && text[p + 1u] == '(') {
            p++;
            break;
        }
        p++;
        if (p < total && text[p - 1u] == ',' && text[p] == '@')
            p++;
    }
    if (p < total) {
        char ch = text[p];
        if (ch == '(' || ch == '[' || ch == '{') {
            int  depth  = 0;
            bool in_str = false;
            while (p < total) {
                char c = text[p];
                if (in_str) {
                    if (c == '\\' && p + 1u < total)
                        p += 2u;
                    else {
                        if (c == '"')
                            in_str = false;
                        p++;
                    }
                    continue;
                }
                if (c == '"') {
                    in_str = true;
                    p++;
                    continue;
                }
                if (c == ';') {
                    while (p < total && text[p] != '\n')
                        p++;
                    continue;
                }
                if (c == '(' || c == '[' || c == '{')
                    depth++;
                else if (c == ')' || c == ']' || c == '}') {
                    depth--;
                    p++;
                    if (depth == 0)
                        break;
                    continue;
                }
                p++;
            }
        } else if (ch == '"') {
            p++;
            while (p < total) {
                if (text[p] == '\\' && p + 1u < total)
                    p += 2u;
                else if (text[p] == '"') {
                    p++;
                    break;
                } else
                    p++;
            }
        } else {
            while (p < total && !bred_sexp_is_delim(text[p]))
                p++;
        }
    }
finish:
    bred_offset_to_line_col(buf, p, &buf->cursor_line, &buf->cursor_col);
    buf->goal_col = buf->cursor_col;
    free(text);
}

void bred_buffer_move_sexp_backward(BredBuffer* buf) {
    if (!buf || buf->line_count == 0)
        return;
    bred_buffer_break_undo_coalesce(buf);
    bred_clamp_cursor(buf);
    size_t total = 0;
    char*  text  = bred_buffer_to_string(buf, &total);
    if (!text)
        return;
    size_t p = bred_cursor_byte_offset(buf, text);
    while (p > 0 && text[p - 1u] <= ' ')
        p--;
    if (p > 0) {
        char last = text[p - 1u];
        if (last == ')' || last == ']' || last == '}') {
            int  depth  = 0;
            bool in_str = false;
            while (p > 0) {
                p--;
                char c = text[p];
                if (c == '"') {
                    size_t bs = 0;
                    size_t k  = p;
                    while (k > 0 && text[k - 1u] == '\\') {
                        bs++;
                        k--;
                    }
                    if ((bs % 2u) == 0)
                        in_str = !in_str;
                    continue;
                }
                if (in_str)
                    continue;
                if (c == ')' || c == ']' || c == '}')
                    depth++;
                else if (c == '(' || c == '[' || c == '{') {
                    depth--;
                    if (depth == 0)
                        break;
                }
            }
        } else if (last == '"') {
            p--;
            while (p > 0) {
                p--;
                if (text[p] == '"') {
                    size_t bs = 0;
                    size_t k  = p;
                    while (k > 0 && text[k - 1u] == '\\') {
                        bs++;
                        k--;
                    }
                    if ((bs % 2u) == 0)
                        break;
                }
            }
        } else {
            while (p > 0 && !bred_sexp_is_delim(text[p - 1u]))
                p--;
        }
        while (p > 0) {
            char pr = text[p - 1u];
            if (pr == '\'' || pr == '`' || pr == ',' || pr == '#') {
                p--;
            } else if (pr == '@' && p >= 2u && text[p - 2u] == ',') {
                p -= 2u;
            } else {
                break;
            }
        }
    }
    bred_offset_to_line_col(buf, p, &buf->cursor_line, &buf->cursor_col);
    buf->goal_col = buf->cursor_col;
    free(text);
}

char* bred_buffer_kill_sexp(BredBuffer* buf, bool record_undo) {
    if (!buf || buf->read_only || buf->line_count == 0)
        return nullptr;
    bred_clamp_cursor(buf);
    size_t l0 = buf->cursor_line;
    size_t c0 = buf->cursor_col;
    bred_buffer_move_sexp_forward(buf);
    size_t l1 = buf->cursor_line;
    size_t c1 = buf->cursor_col;
    if (l0 == l1 && c0 == c1)
        return nullptr;
    buf->cursor_line = l0;
    buf->cursor_col  = c0;
    char* killed     = bred_buffer_get_range(buf, l0, c0, l1, c1, nullptr);
    if (!killed)
        return nullptr;
    if (!bred_buffer_delete_range(buf, l0, c0, l1, c1, record_undo)) {
        free(killed);
        return nullptr;
    }
    return killed;
}

bool bred_buffer_newline_and_indent(BredBuffer* buf, bool record_undo) {
    if (!buf || buf->read_only || buf->line_count == 0)
        return false;
    bred_clamp_cursor(buf);
    const BredLine* cur   = &buf->lines[buf->cursor_line];
    size_t          limit = buf->cursor_col < cur->len ? buf->cursor_col : cur->len;

    size_t base_indent = 0;
    while (base_indent < limit && (cur->text[base_indent] == ' ' || cur->text[base_indent] == '\t'))
        base_indent++;

    int  net_open = 0;
    bool in_str   = false;
    for (size_t i = base_indent; i < limit; ++i) {
        char ch = cur->text[i];
        if (in_str) {
            if (ch == '\\' && i + 1u < limit)
                i++;
            else if (ch == '"')
                in_str = false;
            continue;
        }
        if (ch == '"') {
            in_str = true;
            continue;
        }
        if (ch == ';')
            break;
        if (ch == '(' || ch == '[' || ch == '{')
            net_open++;
        else if ((ch == ')' || ch == ']' || ch == '}') && net_open > 0)
            net_open--;
    }

    size_t extra = net_open > 0 ? 2u : 0u;
    size_t total = 1u + base_indent + extra;
    char*  ins   = malloc(total + 1u);
    if (!ins)
        return false;
    ins[0] = '\n';
    if (base_indent > 0)
        memcpy(ins + 1u, cur->text, base_indent);
    for (size_t i = 0; i < extra; ++i)
        ins[1u + base_indent + i] = ' ';
    ins[total] = '\0';

    bool ok = bred_buffer_insert_text(buf, ins, total, record_undo);
    free(ins);
    return ok;
}

bool bred_buffer_open_line(BredBuffer* buf, bool record_undo) {
    if (!buf || buf->read_only || buf->line_count == 0)
        return false;
    bred_clamp_cursor(buf);
    size_t line = buf->cursor_line;
    size_t col  = buf->cursor_col;
    if (!bred_buffer_insert_char(buf, '\n', record_undo))
        return false;
    buf->cursor_line = line;
    buf->cursor_col  = col;
    buf->goal_col    = col;
    return true;
}

typedef struct {
    size_t start;
    char   open;
} BredSexprFrame;

static bool bred_is_scm_delim(char ch) {
    return ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r' || ch == '\v' || ch == '\f' || ch == '(' || ch == ')' ||
           ch == '[' || ch == ']' || ch == '"' || ch == ';';
}

static bool
bred_sexpr_scan(const char* text, size_t end, size_t* out_last_start, size_t* out_last_end, bool* out_complete) {
    BredSexprFrame* stack        = nullptr;
    size_t          stack_len    = 0;
    size_t          stack_cap    = 0;
    bool            has_prefix   = false;
    size_t          prefix_start = 0;
    bool            has_last     = false;
    size_t          last_start   = 0;
    size_t          last_end     = 0;
    bool            unterminated = false;

    size_t i = 0;
    while (i < end) {
        unsigned char c = (unsigned char)text[i];
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f') {
            i++;
            continue;
        }
        if (c == ';') {
            while (i < end && text[i] != '\n')
                i++;
            continue;
        }
        if (c == '#' && i + 1u < end && text[i + 1u] == '|') {
            int depth = 1;
            i += 2u;
            while (i < end && depth > 0) {
                if (i + 1u < end && text[i] == '|' && text[i + 1u] == '#') {
                    depth--;
                    i += 2u;
                } else if (i + 1u < end && text[i] == '#' && text[i + 1u] == '|') {
                    depth++;
                    i += 2u;
                } else {
                    i++;
                }
            }
            if (depth > 0) {
                unterminated = true;
                has_last     = false;
                has_prefix   = false;
                break;
            }
            continue;
        }
        if (c == '"') {
            size_t start = has_prefix ? prefix_start : i;
            has_prefix   = false;
            i++;
            bool closed = false;
            while (i < end) {
                if (text[i] == '\\') {
                    i += (i + 1u < end) ? 2u : 1u;
                } else if (text[i] == '"') {
                    i++;
                    closed = true;
                    break;
                } else {
                    i++;
                }
            }
            if (!closed) {
                unterminated = true;
                has_last     = false;
                break;
            }
            last_start = start;
            last_end   = i;
            has_last   = true;
            continue;
        }
        if (c == '#' && i + 1u < end && text[i + 1u] == '\\') {
            size_t start = has_prefix ? prefix_start : i;
            has_prefix   = false;
            i += 2u;
            if (i >= end) {
                unterminated = true;
                has_last     = false;
                break;
            }
            unsigned char first = (unsigned char)text[i++];
            if (isalpha(first)) {
                while (i < end && isalpha((unsigned char)text[i]))
                    i++;
            }
            last_start = start;
            last_end   = i;
            has_last   = true;
            continue;
        }
        if (c == '\'' || c == '`' || c == ',') {
            if (!has_prefix) {
                prefix_start = i;
                has_prefix   = true;
            }
            i++;
            if (c == ',' && i < end && text[i] == '@')
                i++;
            continue;
        }

        size_t vec_hdr = 0;
        if (c == '#' && i + 1u < end && text[i + 1u] == '(') {
            vec_hdr = 1u;
        } else if (c == '#' && i + 3u < end && text[i + 1u] == 'u' && text[i + 2u] == '8' && text[i + 3u] == '(') {
            vec_hdr = 3u;
        }

        if (vec_hdr > 0 || c == '(' || c == '[') {
            if (stack_len == stack_cap) {
                size_t          next  = stack_cap ? stack_cap * 2u : 16u;
                BredSexprFrame* grown = realloc(stack, next * sizeof(BredSexprFrame));
                if (!grown) {
                    free(stack);
                    if (out_complete)
                        *out_complete = false;
                    return false;
                }
                stack     = grown;
                stack_cap = next;
            }
            size_t start = has_prefix ? prefix_start : i;
            has_prefix   = false;
            i += vec_hdr;
            stack[stack_len++] = (BredSexprFrame){.start = start, .open = text[i]};
            has_last           = false;
            i++;
            continue;
        }

        if (c == ')' || c == ']') {
            has_prefix = false;
            if (stack_len > 0) {
                BredSexprFrame top      = stack[--stack_len];
                bool           matching = (top.open == '(' && c == ')') || (top.open == '[' && c == ']');
                if (matching) {
                    last_start = top.start;
                    last_end   = i + 1u;
                    has_last   = true;
                } else {
                    has_last = false;
                }
            } else {
                has_last = false;
            }
            i++;
            continue;
        }

        size_t start = has_prefix ? prefix_start : i;
        has_prefix   = false;
        while (i < end && !bred_is_scm_delim(text[i]))
            i++;
        last_start = start;
        last_end   = i;
        has_last   = true;
    }

    if (out_complete)
        *out_complete = (!unterminated && stack_len == 0 && !has_prefix);
    free(stack);
    if (!has_last)
        return false;
    if (out_last_start)
        *out_last_start = last_start;
    if (out_last_end)
        *out_last_end = last_end;
    return true;
}

bool bred_sexpr_is_complete(const char* text, size_t len) {
    if (!text)
        return true;
    bool complete = false;
    bred_sexpr_scan(text, len, nullptr, nullptr, &complete);
    return complete;
}

char* bred_buffer_extract_sexpr_before_point(const BredBuffer* buf) {
    if (!buf || buf->line_count == 0)
        return nullptr;
    size_t total_len = 0;
    char*  text      = bred_buffer_to_string(buf, &total_len);
    if (!text)
        return nullptr;

    size_t end = bred_cursor_byte_offset(buf, text);
    if (end > total_len)
        end = total_len;

    size_t start    = 0;
    size_t form_end = 0;
    if (!bred_sexpr_scan(text, end, &start, &form_end, nullptr) || form_end <= start) {
        free(text);
        return nullptr;
    }

    size_t slen = form_end - start;
    char*  res  = malloc(slen + 1u);
    if (res) {
        memcpy(res, text + start, slen);
        res[slen] = '\0';
    }
    free(text);
    return res;
}
