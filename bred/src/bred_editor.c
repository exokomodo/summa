#include <bred/bred_bagit.h>
#include <bred/bred_bible.h>
#include <bred/bred_extension.h>
#include <bred/bred_dbg.h>
#include <bred/bred_dbg_ui.h>
#include <bred/bred_editor.h>
#include <bred/bred_make.h>
#include <bred/bred_popup.h>
#include <bred/bred_process.h>
#include <terminal/terminal_kernel.h>
#include <bred/bred_scheme.h>
#include <bred/bred_shell.h>
#include <bred/bred_timer.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static char* bred_cstr_dup_n(const char* s, size_t n) {
    char* copy = malloc(n + 1u);
    if (!copy)
        return nullptr;
    if (s && n > 0)
        memcpy(copy, s, n);
    copy[n] = '\0';
    return copy;
}

void bred_pane_clamp_cursor(const BredBuffer* buf, BredPane* p) {
    if (!buf || !p || buf->line_count == 0)
        return;
    if (p->cursor_line >= buf->line_count)
        p->cursor_line = buf->line_count - 1u;
    if (p->cursor_col > buf->lines[p->cursor_line].len)
        p->cursor_col = buf->lines[p->cursor_line].len;
    if (p->mark_active) {
        if (p->mark_line >= buf->line_count)
            p->mark_line = buf->line_count - 1u;
        if (p->mark_col > buf->lines[p->mark_line].len)
            p->mark_col = buf->lines[p->mark_line].len;
    }
}

static void bred_sync_buf_from_active_pane(BredEditor* ed) {
    BredPane* p = bred_editor_active_pane(ed);
    if (!p || ed->buffer_count == 0)
        return;
    size_t      idx = p->buffer_idx < ed->buffer_count ? p->buffer_idx : 0;
    BredBuffer* buf = &ed->buffers[idx];
    if (idx == ed->synced_buf_idx && p->cursor_line == ed->synced_cursor_line &&
        p->cursor_col == ed->synced_cursor_col &&
        (buf->cursor_line != ed->synced_cursor_line || buf->cursor_col != ed->synced_cursor_col)) {
        p->cursor_line = buf->cursor_line;
        p->cursor_col  = buf->cursor_col;
        p->goal_col    = buf->goal_col;
    } else {
        buf->cursor_line = p->cursor_line;
        buf->cursor_col  = p->cursor_col;
        buf->goal_col    = p->goal_col;
    }
    bred_pane_clamp_cursor(buf, p);
    buf->cursor_line       = p->cursor_line;
    buf->cursor_col        = p->cursor_col;
    ed->synced_buf_idx     = idx;
    ed->synced_cursor_line = buf->cursor_line;
    ed->synced_cursor_col  = buf->cursor_col;
}

void bred_editor_sync_buf_from_pane(BredEditor* ed) {
    bred_sync_buf_from_active_pane(ed);
}

void bred_editor_sync_for_render(BredEditor* ed) {
    bred_sync_buf_from_active_pane(ed);
}

static void bred_sync_active_pane_from_buf(BredEditor* ed) {
    BredPane* p = bred_editor_active_pane(ed);
    if (!p || ed->buffer_count == 0)
        return;
    size_t      idx          = p->buffer_idx < ed->buffer_count ? p->buffer_idx : 0;
    BredBuffer* buf          = &ed->buffers[idx];
    p->cursor_line           = buf->cursor_line;
    p->cursor_col            = buf->cursor_col;
    p->goal_col              = buf->goal_col;
    p->ensure_cursor_visible = true;
    bred_pane_clamp_cursor(buf, p);
    ed->synced_buf_idx     = idx;
    ed->synced_cursor_line = p->cursor_line;
    ed->synced_cursor_col  = p->cursor_col;
}

static void bred_load_pane_into_buf(BredEditor* ed) {
    BredPane* p = bred_editor_active_pane(ed);
    if (!p || ed->buffer_count == 0)
        return;
    size_t      idx = p->buffer_idx < ed->buffer_count ? p->buffer_idx : 0;
    BredBuffer* buf = &ed->buffers[idx];
    bred_pane_clamp_cursor(buf, p);
    buf->cursor_line       = p->cursor_line;
    buf->cursor_col        = p->cursor_col;
    buf->goal_col          = p->goal_col;
    ed->synced_buf_idx     = idx;
    ed->synced_cursor_line = p->cursor_line;
    ed->synced_cursor_col  = p->cursor_col;
}

void bred_editor_load_pane_cursor(BredEditor* ed) {
    bred_load_pane_into_buf(ed);
}

static void bred_adjust_other_panes(BredEditor* ed,
                                    size_t      buf_idx,
                                    size_t      before_lines,
                                    size_t      before_line,
                                    size_t      before_col,
                                    size_t      before_line_len) {
    if (!ed || buf_idx >= ed->buffer_count)
        return;
    const BredBuffer* buf    = &ed->buffers[buf_idx];
    const BredPane*   active = bred_editor_active_pane(ed);
    for (size_t i = 0; i < ed->pane_count; ++i) {
        BredPane* p = &ed->panes[i];
        if (p == active || p->buffer_idx != buf_idx)
            continue;
        if (buf->line_count > before_lines) {
            size_t dl = buf->line_count - before_lines;
            if (p->cursor_line > before_line) {
                p->cursor_line += dl;
            } else if (p->cursor_line == before_line && p->cursor_col >= before_col) {
                p->cursor_line += dl;
                p->cursor_col = p->cursor_col - before_col + buf->cursor_col;
            }
        } else if (buf->line_count < before_lines) {
            size_t dl = before_lines - buf->line_count;
            if (p->cursor_line > before_line + dl) {
                p->cursor_line -= dl;
            } else if (p->cursor_line > before_line) {
                p->cursor_line = buf->cursor_line;
                p->cursor_col  = buf->cursor_col;
            }
        } else if (before_line < buf->line_count && p->cursor_line == before_line && p->cursor_col >= before_col) {
            long dc = (long)buf->lines[before_line].len - (long)before_line_len;
            long nc = (long)p->cursor_col + dc;
            if (nc < 0)
                nc = 0;
            p->cursor_col = (size_t)nc;
        }
        bred_pane_clamp_cursor(buf, p);
    }
}

void bred_editor_sync_pane_from_buf(BredEditor* ed) {
    bred_sync_active_pane_from_buf(ed);
}

void bred_editor_adjust_other_panes(BredEditor* ed,
                                    size_t      buf_idx,
                                    size_t      before_lines,
                                    size_t      before_line,
                                    size_t      before_col,
                                    size_t      before_line_len) {
    bred_adjust_other_panes(ed, buf_idx, before_lines, before_line, before_col, before_line_len);
}

/* Runs a hook without arguments for a buffer that callbacks may have killed. */
static void bred_run_buffer_id_hook(BredEditor* ed, BredHookKind kind, uint64_t id) {
    const size_t idx = bred_editor_buffer_index(ed, id);
    if (idx != BRED_INVALID_IDX)
        bred_scheme_run_hooks(ed, kind, idx, 0u, nullptr);
}

bool bred_editor_set_active_mode(BredEditor* ed, BredMajorMode mode) {
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!buf)
        return false;
    const uint64_t id = buf->id;
    snprintf(ed->echo, sizeof(ed->echo), "Major mode: %s", bred_mode_get(&ed->modes, mode)->name);
    bred_editor_change_mode(ed, id, mode);
    bred_run_buffer_id_hook(ed, BRED_HOOK_MODE, id);
    return true;
}

/* Loading and saving pick a mode for the file. When that differs from `old`, leave the one and enter the other. */
static void bred_settle_file_mode(BredEditor* ed, BredBuffer* buf, BredMajorMode old) {
    const BredMajorMode detected = buf->mode;
    if (detected == old)
        return;
    buf->mode = old;
    bred_editor_change_mode(ed, buf->id, detected);
}

uint64_t bred_editor_buffer_id(const BredEditor* ed, size_t idx) {
    return idx < ed->buffer_count ? ed->buffers[idx].id : 0u;
}

/* Runs a hook that takes the buffer's name. Returns where the buffer is now, or BRED_INVALID_IDX if the hook killed
 * it. */
static size_t bred_run_buffer_hook(BredEditor* ed, BredHookKind kind, size_t idx) {
    const uint64_t id   = bred_editor_buffer_id(ed, idx);
    KmHostValue    name = km_host_string_dup(ed->buffers[idx].name);
    bred_scheme_run_hooks(ed, kind, idx, 1u, &name);
    km_host_value_free(&name);
    return bred_editor_buffer_index(ed, id);
}

bool bred_editor_save_active_buffer(BredEditor* ed, const char* path_override) {
    const BredBuffer* active = bred_editor_active_buffer(ed);
    if (!active || (!(path_override && *path_override) && !active->path[0]))
        return false;
    const size_t idx = bred_run_buffer_hook(ed, BRED_HOOK_BEFORE_SAVE, (size_t)(active - ed->buffers));
    if (idx == BRED_INVALID_IDX)
        return false;
    BredBuffer*         buf = &ed->buffers[idx];
    const BredMajorMode old = buf->mode;
    if (!bred_buffer_save_file(buf, path_override))
        return false;
    snprintf(ed->echo, sizeof(ed->echo), "Saved %.200s", buf->path);
    const uint64_t id = buf->id;
    char           path[BRED_PATH_CAP]; /* a hook or a mode can move or kill the buffer */
    memcpy(path, buf->path, sizeof(path));
    bred_settle_file_mode(ed, buf, old);
    bred_run_buffer_id_hook(ed, BRED_HOOK_AFTER_SAVE, id);
    bred_ext_file_saved(ed, path);
    return true;
}

size_t bred_editor_pane_index_by_id(const BredEditor* ed, size_t pane_id) {
    for (size_t i = 0; i < ed->pane_count; ++i) {
        if (ed->panes[i].id == pane_id)
            return i;
    }
    return 0;
}

static bool bred_buffers_ensure_cap(BredEditor* ed, size_t need) {
    if (need <= ed->buffer_cap)
        return true;
    size_t next = ed->buffer_cap ? ed->buffer_cap * 2u : 8u;
    while (next < need)
        next *= 2u;
    BredBuffer* grown = realloc(ed->buffers, next * sizeof(BredBuffer));
    if (!grown)
        return false;
    ed->buffers    = grown;
    ed->buffer_cap = next;
    return true;
}

static bool bred_panes_ensure_cap(BredEditor* ed, size_t need) {
    if (need <= ed->pane_cap)
        return true;
    size_t next = ed->pane_cap ? ed->pane_cap * 2u : 8u;
    while (next < need)
        next *= 2u;
    BredPane* grown = realloc(ed->panes, next * sizeof(BredPane));
    if (!grown)
        return false;
    ed->panes    = grown;
    ed->pane_cap = next;
    return true;
}

BredPane* bred_editor_active_pane(BredEditor* ed) {
    if (!ed || ed->pane_count == 0)
        return nullptr;
    if (ed->active_pane >= ed->pane_count)
        ed->active_pane = 0;
    return &ed->panes[ed->active_pane];
}

void bred_editor_ensure_layout(BredEditor* ed) {
    if (!ed || !ed->split_root)
        return;
    float x0 = ed->has_viewport_bounds ? ed->viewport_bounds.x : 0.0f;
    float y0 = ed->has_viewport_bounds ? ed->viewport_bounds.y : 0.0f;
    float w  = ed->has_viewport_bounds ? ed->viewport_bounds.w : (ed->engine ? (float)ed->engine->width : 900.0f);
    float h  = ed->has_viewport_bounds ? ed->viewport_bounds.h : (ed->engine ? (float)ed->engine->height : 600.0f);
    const KmFont* ttf    = (ed->font_id != 0 && ed->engine) ? km_font_get(&ed->engine->fonts, ed->font_id) : nullptr;
    const float   echo_h = (ttf && ttf->line_height > 20.0f) ? ttf->line_height + 6.0f : 24.0f;
    KmRect        work   = {0};
    bred_dbg_ui_compute_layout(ed, (KmRect){x0, y0, w, h}, echo_h, &work);
    float tab_h = bred_tab_bar_height(ed);
    if (tab_h > 0.0f && work.h > tab_h + 40.0f && work.w > 40.0f) {
        ed->tab_bar_rect = (KmRect){work.x, work.y, work.w, tab_h};
        work.y += tab_h;
        work.h -= tab_h;
    } else {
        ed->tab_bar_rect = (KmRect){0};
    }
    bred_split_layout(ed->split_root, work, ed->panes, ed->pane_count);
    const BredPane* ap = bred_editor_active_pane(ed);
    if (ap && ap->side == BRED_SIDE_NONE)
        ed->last_main_pane_id = ap->id;
}

bool bred_editor_select_window(BredEditor* ed, size_t pane_idx) {
    if (!ed || pane_idx >= ed->pane_count)
        return false;
    bred_sync_buf_from_active_pane(ed);
    ed->active_pane = pane_idx;
    bred_load_pane_into_buf(ed);
    return true;
}

/* Moves from a side window to the ordinary window used last, so opening things from a panel leaves the panel alone. */
static void bred_leave_side_window(BredEditor* ed) {
    const BredPane* ap = bred_editor_active_pane(ed);
    if (!ap || ap->side == BRED_SIDE_NONE)
        return;
    size_t target = bred_editor_pane_index_by_id(ed, ed->last_main_pane_id);
    if (ed->panes[target].id != ed->last_main_pane_id || ed->panes[target].side != BRED_SIDE_NONE) {
        size_t first = 0;
        bred_split_collect_order(*bred_split_main(&ed->split_root), &first, 1u);
        target = bred_editor_pane_index_by_id(ed, first);
    }
    bred_editor_select_window(ed, target);
}

bool bred_editor_split_window(BredEditor* ed, BredSplitDir dir) {
    if (!ed || dir == BRED_SPLIT_LEAF || ed->pane_count == 0)
        return false;
    ed->mouse_drag_divider  = nullptr;
    ed->mouse_dragging_text = false;
    bred_leave_side_window(ed);
    bred_sync_buf_from_active_pane(ed);
    if (!bred_panes_ensure_cap(ed, ed->pane_count + 1u))
        return false;
    BredPane src    = ed->panes[ed->active_pane];
    size_t   new_id = ed->next_pane_id++;
    if (!bred_split_leaf(ed->split_root, src.id, dir, new_id))
        return false;
    BredPane np                 = src;
    np.id                       = new_id;
    np.mark_active              = false;
    ed->panes[ed->pane_count++] = np;
    bred_editor_ensure_layout(ed);
    return true;
}

bool bred_editor_delete_window(BredEditor* ed) {
    const BredPane* ap = bred_editor_active_pane(ed);
    return ap && bred_editor_delete_window_id(ed, ap->id);
}

bool bred_editor_delete_window_id(BredEditor* ed, size_t target_id) {
    if (!ed || ed->pane_count == 0)
        return false;
    const size_t target = bred_editor_pane_index_by_id(ed, target_id);
    if (ed->panes[target].id != target_id)
        return false;
    if (ed->panes[target].side == BRED_SIDE_NONE && bred_split_count_leaves(*bred_split_main(&ed->split_root)) <= 1u) {
        snprintf(ed->echo, sizeof(ed->echo), "Attempt to delete sole ordinary window");
        return false;
    }
    ed->mouse_drag_divider  = nullptr;
    ed->mouse_dragging_text = false;
    bred_sync_buf_from_active_pane(ed);
    if (ed->active_pane == target)
        bred_leave_side_window(ed);
    const size_t active_id   = ed->panes[ed->active_pane].id;
    size_t       fallback_id = 0;
    if (!bred_split_delete_leaf(&ed->split_root, target_id, &fallback_id))
        return false;
    memmove(&ed->panes[target], &ed->panes[target + 1u], (ed->pane_count - target - 1u) * sizeof(BredPane));
    ed->pane_count--;
    ed->active_pane = bred_editor_pane_index_by_id(ed, active_id == target_id ? fallback_id : active_id);
    bred_load_pane_into_buf(ed);
    bred_editor_ensure_layout(ed);
    return true;
}

bool bred_editor_delete_other_windows(BredEditor* ed) {
    if (!ed || ed->pane_count == 0)
        return false;
    ed->mouse_drag_divider  = nullptr;
    ed->mouse_dragging_text = false;
    bred_sync_buf_from_active_pane(ed);
    const BredPane keep = ed->panes[ed->active_pane];
    if (keep.side != BRED_SIDE_NONE) {
        snprintf(ed->echo, sizeof(ed->echo), "A side window cannot fill the frame");
        return false;
    }
    if (!bred_split_keep_only(bred_split_main(&ed->split_root), keep.id))
        return false;
    size_t kept = 0;
    for (size_t i = 0; i < ed->pane_count; ++i) {
        if (ed->panes[i].id == keep.id || ed->panes[i].side != BRED_SIDE_NONE)
            ed->panes[kept++] = ed->panes[i];
    }
    ed->pane_count  = kept;
    ed->active_pane = bred_editor_pane_index_by_id(ed, keep.id);
    bred_load_pane_into_buf(ed);
    bred_editor_ensure_layout(ed);
    return true;
}

size_t bred_editor_display_side_buffer(BredEditor* ed, size_t buf_idx, BredSide side, size_t size) {
    if (!ed || buf_idx >= ed->buffer_count || side == BRED_SIDE_NONE)
        return 0;
    size_t idx = 0;
    while (idx < ed->pane_count && ed->panes[idx].side != side)
        idx++;
    if (idx == ed->pane_count) {
        ed->mouse_drag_divider = nullptr;
        if (!bred_panes_ensure_cap(ed, ed->pane_count + 1u) ||
            !bred_split_dock(&ed->split_root, side, ed->next_pane_id))
            return 0;
        ed->panes[ed->pane_count++] = (BredPane){.id = ed->next_pane_id++, .side = side};
    }
    bred_editor_set_window_buffer(ed, idx, buf_idx);
    bred_editor_ensure_layout(ed);
    BredSplitNode* node = bred_split_dock_node(ed->split_root, side);
    if (size > 0 && node) {
        /* ponytail: stored as a share of the frame, so the panel scales when the frame is resized. */
        const BredBuffer*       buf   = &ed->buffers[buf_idx];
        const BredGutterMetrics gm    = bred_editor_gutter_metrics(ed, buf);
        const bool              wide  = node->dir == BRED_SPLIT_RIGHT;
        const float             total = wide ? node->rect.w : node->rect.h;
        const float want  = wide ? gm.gutter_w + BRED_PANE_TEXT_PAD + (float)size * gm.char_w
                                 : gm.modeline_h * (buf->header_line ? 2.0f : 1.0f) + (float)size * gm.line_h;
        const float share = total > 0.0f ? (want + 1.0f) / total : 0.3f;
        node->ratio       = (side == BRED_SIDE_LEFT || side == BRED_SIDE_TOP) ? share : 1.0f - share;
        bred_editor_ensure_layout(ed);
    }
    return ed->panes[idx].id;
}

void bred_editor_window_size(BredEditor* ed, size_t pane_idx, size_t* out_cols, size_t* out_lines) {
    bred_editor_ensure_layout(ed);
    const BredPane*         p   = &ed->panes[pane_idx];
    const BredBuffer*       buf = &ed->buffers[p->buffer_idx < ed->buffer_count ? p->buffer_idx : 0];
    const BredGutterMetrics gm  = bred_editor_gutter_metrics(ed, buf);
    const float             w   = p->rect.w - gm.gutter_w - BRED_PANE_TEXT_PAD;
    const float             h   = p->rect.h - gm.modeline_h - bred_pane_top_inset(ed, p, buf);
    *out_cols                   = w > gm.char_w ? (size_t)(w / gm.char_w) : 1u;
    *out_lines                  = h > gm.line_h ? (size_t)(h / gm.line_h) : 1u;
}

bool bred_editor_other_window(BredEditor* ed) {
    if (!ed || ed->pane_count <= 1u || !ed->split_root)
        return false;
    bred_sync_buf_from_active_pane(ed);
    size_t* order = malloc(ed->pane_count * sizeof(size_t));
    if (!order)
        return false;
    size_t n      = bred_split_collect_order(ed->split_root, order, ed->pane_count);
    size_t cur_id = ed->panes[ed->active_pane].id;
    size_t pos    = 0;
    for (size_t i = 0; i < n; ++i) {
        if (order[i] == cur_id) {
            pos = (i + 1u) % n;
            break;
        }
    }
    size_t next_id = n > 0 ? order[pos] : cur_id;
    free(order);
    ed->active_pane = bred_editor_pane_index_by_id(ed, next_id);
    bred_load_pane_into_buf(ed);
    return true;
}

bool bred_editor_windmove(BredEditor* ed, int dx, int dy) {
    if (!ed || !ed->split_root || ed->pane_count <= 1u)
        return false;
    bred_editor_ensure_layout(ed);
    bred_sync_buf_from_active_pane(ed);
    size_t cur_id = ed->panes[ed->active_pane].id;
    size_t nid    = 0;
    if (!bred_split_find_neighbor(ed->split_root, cur_id, dx, dy, &nid)) {
        snprintf(ed->echo, sizeof(ed->echo), "No window in that direction");
        return false;
    }
    ed->active_pane = bred_editor_pane_index_by_id(ed, nid);
    bred_load_pane_into_buf(ed);
    return true;
}

bool bred_editor_swap_window(BredEditor* ed) {
    const BredPane* ap = bred_editor_active_pane(ed);
    if (!ap || !ed->split_root || ap->side != BRED_SIDE_NONE ||
        bred_split_count_leaves(*bred_split_main(&ed->split_root)) < 2u) {
        if (ed)
            snprintf(ed->echo, sizeof(ed->echo), "Need at least 2 windows to swap");
        return false;
    }
    size_t* order = malloc(ed->pane_count * sizeof(size_t));
    if (!order)
        return false;
    size_t n      = bred_split_collect_order(*bred_split_main(&ed->split_root), order, ed->pane_count);
    size_t cur_id = ed->panes[ed->active_pane].id;
    size_t other  = cur_id;
    for (size_t i = 0; i < n; ++i) {
        if (order[i] == cur_id) {
            other = order[(i + 1u) % n];
            break;
        }
    }
    free(order);
    if (other == cur_id || !bred_split_swap_panes(ed->split_root, cur_id, other))
        return false;
    bred_editor_ensure_layout(ed);
    snprintf(ed->echo, sizeof(ed->echo), "Swapped windows");
    return true;
}

bool bred_editor_rotate_window(BredEditor* ed) {
    if (!ed || !ed->split_root || ed->pane_count < 2u)
        return false;
    if (!bred_split_rotate_panes(*bred_split_main(&ed->split_root), false))
        return false;
    bred_editor_ensure_layout(ed);
    snprintf(ed->echo, sizeof(ed->echo), "Rotated windows");
    return true;
}

bool bred_editor_transpose_frame(BredEditor* ed) {
    if (!ed || !ed->split_root || ed->pane_count < 2u)
        return false;
    BredPane* ap = bred_editor_active_pane(ed);
    if (!ap || !bred_split_transpose_parent(*bred_split_main(&ed->split_root), ap->id))
        return false;
    bred_editor_ensure_layout(ed);
    snprintf(ed->echo, sizeof(ed->echo), "Transposed split orientation");
    return true;
}

bool bred_editor_shrink_window(BredEditor* ed) {
    if (!ed || !ed->split_root)
        return false;
    BredPane* ap = bred_editor_active_pane(ed);
    if (ap && bred_split_resize(ed->split_root, ap->id, BRED_SPLIT_BELOW, -0.05f)) {
        bred_editor_ensure_layout(ed);
        return true;
    }
    return false;
}

void bred_editor_tick(BredEditor* ed) {
    if (!ed)
        return;
    bred_shell_poll(ed);
    bred_project_compile_poll(ed);
    bred_bagit_poll(ed);
    bred_bible_poll(ed);
    bred_process_poll(ed);
    bred_ext_poll(ed);
}

static void bred_pane_show_buffer(const BredEditor* ed, BredPane* p, size_t idx) {
    p->buffer_idx            = idx;
    p->cursor_line           = ed->buffers[idx].cursor_line;
    p->cursor_col            = ed->buffers[idx].cursor_col;
    p->goal_col              = ed->buffers[idx].goal_col;
    p->scroll_line           = 0;
    p->scroll_col            = 0;
    p->mark_active           = false;
    p->ensure_cursor_visible = true;
}

void bred_editor_set_window_buffer(BredEditor* ed, size_t pane_idx, size_t buf_idx) {
    if (!ed || pane_idx >= ed->pane_count || buf_idx >= ed->buffer_count)
        return;
    bred_sync_buf_from_active_pane(ed);
    bred_pane_show_buffer(ed, &ed->panes[pane_idx], buf_idx);
    if (pane_idx == ed->active_pane)
        bred_load_pane_into_buf(ed);
}

size_t bred_editor_buffer_index(const BredEditor* ed, uint64_t buffer_id) {
    for (size_t i = 0; i < ed->buffer_count; ++i) {
        if (ed->buffers[i].id == buffer_id)
            return i;
    }
    return BRED_INVALID_IDX;
}

bool bred_editor_run_in_buffer(
    BredEditor* ed, uint64_t buffer_id, const KmHostValue* proc, char* err, size_t err_cap) {
    const size_t    idx = bred_editor_buffer_index(ed, buffer_id);
    const BredPane* ap  = bred_editor_active_pane(ed);
    if (idx == BRED_INVALID_IDX || !ap || !ed->scheme) {
        snprintf(err, err_cap, "no such buffer");
        return false;
    }
    const BredBuffer* shown = bred_editor_active_buffer(ed);
    bool              ok    = false;
    if (shown->id == buffer_id) {
        ok = bred_scheme_run_action(ed, proc, err, err_cap);
    } else {
        bred_sync_buf_from_active_pane(ed);
        const BredPane saved    = *ap;
        const uint64_t shown_id = shown->id;
        bred_pane_show_buffer(ed, &ed->panes[ed->active_pane], idx);
        bred_load_pane_into_buf(ed);
        ok = bred_scheme_run_action(ed, proc, err, err_cap);
        bred_sync_buf_from_active_pane(ed);
        const size_t back = bred_editor_buffer_index(ed, shown_id);
        const size_t now  = bred_editor_buffer_index(ed, buffer_id);
        for (size_t i = 0; i < ed->pane_count && back != BRED_INVALID_IDX; ++i) {
            BredPane* p = &ed->panes[i];
            if (p->id != saved.id || (now != BRED_INVALID_IDX && p->buffer_idx != now))
                continue;
            p->buffer_idx            = back;
            p->cursor_line           = saved.cursor_line;
            p->cursor_col            = saved.cursor_col;
            p->goal_col              = saved.goal_col;
            p->scroll_line           = saved.scroll_line;
            p->scroll_col            = saved.scroll_col;
            p->mark_active           = saved.mark_active;
            p->mark_from_shift       = saved.mark_from_shift;
            p->mark_line             = saved.mark_line;
            p->mark_col              = saved.mark_col;
            p->ensure_cursor_visible = saved.ensure_cursor_visible;
        }
        bred_load_pane_into_buf(ed);
    }
    for (size_t i = 0; i < ed->pane_count; ++i) {
        if (ed->panes[i].buffer_idx < ed->buffer_count)
            bred_pane_clamp_cursor(&ed->buffers[ed->panes[i].buffer_idx], &ed->panes[i]);
    }
    return ok;
}

bool bred_editor_switch_to_buffer_idx(BredEditor* ed, size_t idx) {
    if (!ed || idx >= ed->buffer_count)
        return false;
    BredPane* ap = bred_editor_active_pane(ed);
    if (!ap)
        return false;
    if (ap->buffer_idx != idx) {
        bred_leave_side_window(ed);
        ap = bred_editor_active_pane(ed);
    }
    if (ap->buffer_idx != idx && ap->buffer_idx < ed->buffer_count)
        bred_sync_buf_from_active_pane(ed);
    bred_pane_show_buffer(ed, ap, idx);
    bred_load_pane_into_buf(ed);
    bred_tab_bar_ensure_active_visible(ed);
    return true;
}

bool bred_editor_next_tab(BredEditor* ed) {
    if (!ed || ed->buffer_count == 0u)
        return false;
    BredPane* ap = bred_editor_active_pane(ed);
    if (!ap)
        return false;
    bred_sync_buf_from_active_pane(ed);
    size_t cur  = ap->buffer_idx < ed->buffer_count ? ap->buffer_idx : 0u;
    size_t next = (cur + 1u) % ed->buffer_count;
    if (!bred_editor_switch_to_buffer_idx(ed, next))
        return false;
    snprintf(ed->echo, sizeof(ed->echo), "Buffer: %.63s", ed->buffers[next].name);
    return true;
}

bool bred_editor_previous_tab(BredEditor* ed) {
    if (!ed || ed->buffer_count == 0u)
        return false;
    BredPane* ap = bred_editor_active_pane(ed);
    if (!ap)
        return false;
    bred_sync_buf_from_active_pane(ed);
    size_t cur  = ap->buffer_idx < ed->buffer_count ? ap->buffer_idx : 0u;
    size_t prev = (cur == 0u) ? (ed->buffer_count - 1u) : (cur - 1u);
    if (!bred_editor_switch_to_buffer_idx(ed, prev))
        return false;
    snprintf(ed->echo, sizeof(ed->echo), "Buffer: %.63s", ed->buffers[prev].name);
    return true;
}

bool bred_editor_close_tab(BredEditor* ed, size_t idx) {
    if (!ed || idx >= ed->buffer_count)
        return false;
    if (ed->buffers[idx].path[0] != '\0' && ed->buffers[idx].dirty) {
        ed->confirm_buf_idx = idx;
        bred_minibuffer_open(ed, BRED_MINI_CONFIRM_KILL, "");
        return true;
    }
    char name[BRED_NAME_CAP];
    snprintf(name, sizeof(name), "%.63s", ed->buffers[idx].name);
    if (!bred_editor_kill_buffer(ed, idx))
        return false;
    snprintf(ed->echo, sizeof(ed->echo), "Closed tab %.63s", name);
    return true;
}

/* Appends an empty buffer with a fresh id, in the mode its name calls for but without entering it. */
static size_t bred_add_buffer(BredEditor* ed, const char* name) {
    if (!bred_buffers_ensure_cap(ed, ed->buffer_count + 1u))
        return BRED_INVALID_IDX;
    BredBuffer* buf = &ed->buffers[ed->buffer_count];
    if (!bred_buffer_init(buf, name))
        return BRED_INVALID_IDX;
    buf->id    = ++ed->last_buffer_id;
    buf->modes = &ed->modes;
    buf->mode  = bred_modes_detect(&ed->modes, name, nullptr, nullptr, 0u);
    return ed->buffer_count++;
}

bool bred_editor_kill_buffer(BredEditor* ed, size_t idx) {
    if (!ed || idx >= ed->buffer_count)
        return false;
    const uint64_t id = ed->buffers[idx].id;
    if (!ed->buffers[idx].dying) {
        ed->buffers[idx].dying = true;
        if (bred_run_buffer_hook(ed, BRED_HOOK_KILL_BUFFER, idx) != BRED_INVALID_IDX)
            bred_editor_leave_modes(ed, id);
        idx = bred_editor_buffer_index(ed, id);
        if (idx == BRED_INVALID_IDX)
            return true; /* a callback killed it already */
    }
    bred_scheme_drop_buffer_hooks(ed, id);
    for (size_t i = ed->pane_count; i > 0; --i) {
        if (ed->panes[i - 1u].side != BRED_SIDE_NONE && ed->panes[i - 1u].buffer_idx == idx)
            bred_editor_delete_window_id(ed, ed->panes[i - 1u].id);
    }
    bred_shell_on_buffer_killed(ed, idx);
    bred_project_on_buffer_killed(ed, idx);
    bred_bagit_on_buffer_killed(ed, idx);
    bred_bible_on_buffer_killed(ed, idx);
    bred_buffer_free(&ed->buffers[idx]);
    if (idx + 1u < ed->buffer_count) {
        memmove(&ed->buffers[idx], &ed->buffers[idx + 1u], (ed->buffer_count - idx - 1u) * sizeof(BredBuffer));
    }
    ed->buffer_count--;
    if (ed->buffer_count == 0) {
        if (bred_add_buffer(ed, "*scratch*") == BRED_INVALID_IDX)
            return false;
    }
    size_t fallback = idx < ed->buffer_count ? idx : (ed->buffer_count - 1u);
    for (size_t i = 0; i < ed->pane_count; ++i) {
        BredPane* p = &ed->panes[i];
        if (p->buffer_idx == idx) {
            bred_pane_show_buffer(ed, p, fallback);
        } else if (p->buffer_idx > idx) {
            p->buffer_idx--;
        }
        bred_pane_clamp_cursor(&ed->buffers[p->buffer_idx], p);
    }
    if (ed->help_prev_buffer_idx == idx)
        ed->help_prev_buffer_idx = 0;
    else if (ed->help_prev_buffer_idx > idx)
        ed->help_prev_buffer_idx--;
    ed->tab_bar_hover_idx   = BRED_INVALID_IDX;
    ed->tab_bar_hover_close = false;
    bred_load_pane_into_buf(ed);
    bred_tab_bar_ensure_active_visible(ed);
    return true;
}

bool bred_show_help_text(BredEditor* ed, char* owned_text) {
    if (!ed || !owned_text)
        return false;
    size_t hidx = bred_editor_find_or_create_buffer(ed, "*help*");
    if (hidx == BRED_INVALID_IDX) {
        free(owned_text);
        return false;
    }
    BredPane* ap = bred_editor_active_pane(ed);
    if (ap && ap->buffer_idx != hidx)
        ed->help_prev_buffer_idx = ap->buffer_idx;

    BredBuffer* hbuf = &ed->buffers[hidx];
    hbuf->read_only  = false;
    bred_buffer_set_text(hbuf, owned_text);
    hbuf->read_only = true;
    hbuf->dirty     = false;
    free(owned_text);

    return bred_editor_switch_to_buffer_idx(ed, hidx);
}

bool bred_pane_ordered_region(const BredPane* p, size_t* l0, size_t* c0, size_t* l1, size_t* c1) {
    if (!p || !p->mark_active)
        return false;
    size_t a_l = p->mark_line, a_c = p->mark_col;
    size_t b_l = p->cursor_line, b_c = p->cursor_col;
    if (a_l > b_l || (a_l == b_l && a_c > b_c)) {
        *l0 = b_l;
        *c0 = b_c;
        *l1 = a_l;
        *c1 = a_c;
    } else {
        *l0 = a_l;
        *c0 = a_c;
        *l1 = b_l;
        *c1 = b_c;
    }
    return true;
}

const char* bred_editor_kill_newest(const BredEditor* ed) {
    if (!ed || ed->kill_ring_len == 0)
        return nullptr;
    return ed->kill_ring[ed->kill_ring_head];
}

static const char* bred_kill_ring_at(const BredEditor* ed, size_t offset) {
    if (!ed || ed->kill_ring_len == 0)
        return nullptr;
    size_t idx = (ed->kill_ring_head + ed->kill_ring_len - (offset % ed->kill_ring_len)) % ed->kill_ring_len;
    return ed->kill_ring[idx];
}

static void bred_kill_ring_push(BredEditor* ed, char* owned_text, bool append_if_consecutive, bool sync_clipboard) {
    if (!ed || !owned_text)
        return;
    if (append_if_consecutive && ed->prev_cmd_was_kill && ed->kill_ring_len > 0) {
        char*  cur   = ed->kill_ring[ed->kill_ring_head];
        size_t clen  = strlen(cur);
        size_t alen  = strlen(owned_text);
        char*  grown = realloc(cur, clen + alen + 1u);
        if (grown) {
            memcpy(grown + clen, owned_text, alen + 1u);
            ed->kill_ring[ed->kill_ring_head] = grown;
        }
        free(owned_text);
    } else {
        size_t head = (ed->kill_ring_len == 0) ? 0u : ((ed->kill_ring_head + 1u) % BRED_KILL_RING_CAP);
        if (ed->kill_ring_len < BRED_KILL_RING_CAP) {
            ed->kill_ring_len++;
        } else {
            free(ed->kill_ring[head]);
            ed->kill_ring[head] = nullptr;
        }
        ed->kill_ring[head] = owned_text;
        ed->kill_ring_head  = head;
    }
    const char* newest = bred_editor_kill_newest(ed);
    if (sync_clipboard && newest && ed->engine) {
        km_engine_clipboard_set(ed->engine, newest);
        free(ed->last_clipboard_pushed);
        ed->last_clipboard_pushed = bred_cstr_dup_n(newest, strlen(newest));
    }
}

void bred_editor_kill_ring_push(BredEditor* ed, const char* text) {
    if (!ed || !text)
        return;
    char* copy = bred_cstr_dup_n(text, strlen(text));
    if (copy)
        bred_kill_ring_push(ed, copy, false, true);
}

static void bred_clear_shift_mark(BredEditor* ed) {
    BredPane* ap = bred_editor_active_pane(ed);
    if (ap && ap->mark_active && ap->mark_from_shift) {
        ap->mark_active     = false;
        ap->mark_from_shift = false;
    }
}

static void bred_ensure_shift_mark(BredEditor* ed) {
    BredPane* ap = bred_editor_active_pane(ed);
    if (ap && !ap->mark_active) {
        ap->mark_active     = true;
        ap->mark_from_shift = true;
        ap->mark_line       = ap->cursor_line;
        ap->mark_col        = ap->cursor_col;
    }
}

/* ── Built-in Commands ─────────────────────────────────────────────────────── */

static bool bred_cmd_forward_char(BredEditor* ed) {
    bred_clear_shift_mark(ed);
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (buf && buf->line_count > 0 && buf->cursor_line + 1u == buf->line_count &&
        buf->cursor_col >= buf->lines[buf->cursor_line].len) {
        ed->bell_triggered = true;
        snprintf(ed->echo, sizeof(ed->echo), "End of buffer");
        return false;
    }
    bred_buffer_move(buf, 0, 1);
    bred_sync_active_pane_from_buf(ed);
    return true;
}
static bool bred_cmd_backward_char(BredEditor* ed) {
    bred_clear_shift_mark(ed);
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (buf && buf->cursor_line == 0 && buf->cursor_col == 0) {
        ed->bell_triggered = true;
        snprintf(ed->echo, sizeof(ed->echo), "Beginning of buffer");
        return false;
    }
    bred_buffer_move(buf, 0, -1);
    bred_sync_active_pane_from_buf(ed);
    return true;
}
static bool bred_cmd_next_line(BredEditor* ed) {
    bred_clear_shift_mark(ed);
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (buf && (buf->line_count == 0 || buf->cursor_line + 1u >= buf->line_count)) {
        ed->bell_triggered = true;
        snprintf(ed->echo, sizeof(ed->echo), "End of buffer");
        return false;
    }
    bred_buffer_move_vert(buf, 1);
    bred_sync_active_pane_from_buf(ed);
    return true;
}
static bool bred_cmd_previous_line(BredEditor* ed) {
    bred_clear_shift_mark(ed);
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (buf && buf->cursor_line == 0) {
        ed->bell_triggered = true;
        snprintf(ed->echo, sizeof(ed->echo), "Beginning of buffer");
        return false;
    }
    bred_buffer_move_vert(buf, -1);
    bred_sync_active_pane_from_buf(ed);
    return true;
}
static bool bred_cmd_bol(BredEditor* ed) {
    bred_clear_shift_mark(ed);
    bred_buffer_move_bol(bred_editor_active_buffer(ed));
    bred_sync_active_pane_from_buf(ed);
    return true;
}
static bool bred_cmd_eol(BredEditor* ed) {
    bred_clear_shift_mark(ed);
    bred_buffer_move_eol(bred_editor_active_buffer(ed));
    bred_sync_active_pane_from_buf(ed);
    return true;
}
static bool bred_cmd_bob(BredEditor* ed) {
    bred_clear_shift_mark(ed);
    bred_buffer_move_bob(bred_editor_active_buffer(ed));
    bred_sync_active_pane_from_buf(ed);
    return true;
}
static bool bred_cmd_eob(BredEditor* ed) {
    bred_clear_shift_mark(ed);
    bred_buffer_move_eob(bred_editor_active_buffer(ed));
    bred_sync_active_pane_from_buf(ed);
    return true;
}
static bool bred_cmd_shift_forward_char(BredEditor* ed) {
    bred_ensure_shift_mark(ed);
    bred_buffer_move(bred_editor_active_buffer(ed), 0, 1);
    bred_sync_active_pane_from_buf(ed);
    return true;
}
static bool bred_cmd_shift_backward_char(BredEditor* ed) {
    bred_ensure_shift_mark(ed);
    bred_buffer_move(bred_editor_active_buffer(ed), 0, -1);
    bred_sync_active_pane_from_buf(ed);
    return true;
}
static bool bred_cmd_shift_next_line(BredEditor* ed) {
    bred_ensure_shift_mark(ed);
    bred_buffer_move_vert(bred_editor_active_buffer(ed), 1);
    bred_sync_active_pane_from_buf(ed);
    return true;
}
static bool bred_cmd_shift_previous_line(BredEditor* ed) {
    bred_ensure_shift_mark(ed);
    bred_buffer_move_vert(bred_editor_active_buffer(ed), -1);
    bred_sync_active_pane_from_buf(ed);
    return true;
}
static bool bred_cmd_shift_bol(BredEditor* ed) {
    bred_ensure_shift_mark(ed);
    bred_buffer_move_bol(bred_editor_active_buffer(ed));
    bred_sync_active_pane_from_buf(ed);
    return true;
}
static bool bred_cmd_shift_eol(BredEditor* ed) {
    bred_ensure_shift_mark(ed);
    bred_buffer_move_eol(bred_editor_active_buffer(ed));
    bred_sync_active_pane_from_buf(ed);
    return true;
}
static bool bred_cmd_set_mark(BredEditor* ed) {
    BredPane* ap = bred_editor_active_pane(ed);
    if (!ap)
        return false;
    if (ap->mark_active && ap->mark_line == ap->cursor_line && ap->mark_col == ap->cursor_col) {
        ap->mark_active     = false;
        ap->mark_from_shift = false;
        snprintf(ed->echo, sizeof(ed->echo), "Mark deactivated");
    } else {
        ap->mark_active     = true;
        ap->mark_from_shift = false;
        ap->mark_line       = ap->cursor_line;
        ap->mark_col        = ap->cursor_col;
        snprintf(ed->echo, sizeof(ed->echo), "Mark set");
    }
    return true;
}
static bool bred_cmd_exchange_point_and_mark(BredEditor* ed) {
    BredPane*   ap  = bred_editor_active_pane(ed);
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!ap || !buf)
        return false;
    size_t ml           = ap->mark_line;
    size_t mc           = ap->mark_col;
    ap->mark_line       = ap->cursor_line;
    ap->mark_col        = ap->cursor_col;
    ap->cursor_line     = ml;
    ap->cursor_col      = mc;
    ap->goal_col        = mc;
    ap->mark_active     = true;
    ap->mark_from_shift = false;
    bred_pane_clamp_cursor(buf, ap);
    buf->cursor_line          = ap->cursor_line;
    buf->cursor_col           = ap->cursor_col;
    buf->goal_col             = ap->cursor_col;
    ap->ensure_cursor_visible = true;
    ed->synced_cursor_line    = ap->cursor_line;
    ed->synced_cursor_col     = ap->cursor_col;
    return true;
}
static bool bred_cmd_mark_whole_buffer(BredEditor* ed) {
    BredPane*   ap  = bred_editor_active_pane(ed);
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!ap || !buf || buf->line_count == 0)
        return false;
    ap->mark_active     = true;
    ap->mark_from_shift = false;
    ap->mark_line       = buf->line_count - 1u;
    ap->mark_col        = buf->lines[ap->mark_line].len;
    bred_buffer_move_bob(buf);
    bred_sync_active_pane_from_buf(ed);
    snprintf(ed->echo, sizeof(ed->echo), "Mark set whole buffer");
    return true;
}
static bool bred_delete_active_region(BredEditor* ed) {
    BredPane*   ap  = bred_editor_active_pane(ed);
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!ap || !buf || buf->read_only)
        return false;
    size_t l0 = 0, c0 = 0, l1 = 0, c1 = 0;
    if (!bred_pane_ordered_region(ap, &l0, &c0, &l1, &c1) || (l0 == l1 && c0 == c1))
        return false;
    bool ok             = bred_buffer_delete_range(buf, l0, c0, l1, c1, true);
    ap->mark_active     = false;
    ap->mark_from_shift = false;
    if (ok)
        bred_sync_active_pane_from_buf(ed);
    return ok;
}
static bool bred_cmd_delete_char(BredEditor* ed) {
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (buf && buf->read_only) {
        snprintf(ed->echo, sizeof(ed->echo), "Buffer is read-only");
        return false;
    }
    if (bred_delete_active_region(ed))
        return true;
    bool ok = bred_buffer_delete_char(buf, true);
    bred_sync_active_pane_from_buf(ed);
    return ok;
}
static bool bred_cmd_backspace(BredEditor* ed) {
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (buf && buf->read_only) {
        snprintf(ed->echo, sizeof(ed->echo), "Buffer is read-only");
        return false;
    }
    if (bred_delete_active_region(ed))
        return true;
    bool ok = bred_buffer_backspace(buf, true);
    bred_sync_active_pane_from_buf(ed);
    return ok;
}
static bool bred_cmd_kill_line(BredEditor* ed) {
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (buf && buf->read_only) {
        snprintf(ed->echo, sizeof(ed->echo), "Buffer is read-only");
        return false;
    }
    char* killed = bred_buffer_kill_line(buf, true);
    if (killed) {
        bred_kill_ring_push(ed, killed, true, true);
        ed->last_cmd_was_kill = true;
    }
    bred_sync_active_pane_from_buf(ed);
    return killed != nullptr;
}
static bool bred_cmd_kill_region(BredEditor* ed) {
    BredPane*   ap  = bred_editor_active_pane(ed);
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!ap || !buf)
        return false;
    if (buf->read_only) {
        snprintf(ed->echo, sizeof(ed->echo), "Buffer is read-only");
        return false;
    }
    size_t l0 = 0, c0 = 0, l1 = 0, c1 = 0;
    if (!bred_pane_ordered_region(ap, &l0, &c0, &l1, &c1) || (l0 == l1 && c0 == c1)) {
        snprintf(ed->echo, sizeof(ed->echo), "The mark is not set now");
        return false;
    }
    char* text = bred_buffer_get_range(buf, l0, c0, l1, c1, nullptr);
    if (!text)
        return false;
    if (!bred_buffer_delete_range(buf, l0, c0, l1, c1, true)) {
        free(text);
        return false;
    }
    ap->mark_active     = false;
    ap->mark_from_shift = false;
    bred_kill_ring_push(ed, text, false, true);
    ed->last_cmd_was_kill = true;
    bred_sync_active_pane_from_buf(ed);
    return true;
}
static bool bred_cmd_kill_ring_save(BredEditor* ed) {
    BredPane*   ap  = bred_editor_active_pane(ed);
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!ap || !buf)
        return false;
    size_t l0 = 0, c0 = 0, l1 = 0, c1 = 0;
    if (!bred_pane_ordered_region(ap, &l0, &c0, &l1, &c1) || (l0 == l1 && c0 == c1)) {
        snprintf(ed->echo, sizeof(ed->echo), "The mark is not set now");
        return false;
    }
    char* text = bred_buffer_get_range(buf, l0, c0, l1, c1, nullptr);
    if (!text)
        return false;
    ap->mark_active     = false;
    ap->mark_from_shift = false;
    bred_kill_ring_push(ed, text, false, true);
    ed->last_cmd_was_kill = true;
    snprintf(ed->echo, sizeof(ed->echo), "Copied region");
    return true;
}
static bool bred_cmd_yank(BredEditor* ed) {
    BredPane*   ap  = bred_editor_active_pane(ed);
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!ap || !buf)
        return false;
    if (buf->read_only) {
        snprintf(ed->echo, sizeof(ed->echo), "Buffer is read-only");
        return false;
    }
    char* clip = km_engine_clipboard_get(ed->engine);
    if (clip && clip[0] != '\0' && (!ed->last_clipboard_pushed || strcmp(clip, ed->last_clipboard_pushed) != 0)) {
        bred_kill_ring_push(ed, clip, false, false);
        free(ed->last_clipboard_pushed);
        ed->last_clipboard_pushed = bred_cstr_dup_n(clip, strlen(clip));
    } else {
        free(clip);
    }

    const char* txt = bred_editor_kill_newest(ed);
    if (!txt)
        return false;
    size_t l0 = 0, c0 = 0, l1 = 0, c1 = 0;
    bool   has_sel = bred_pane_ordered_region(ap, &l0, &c0, &l1, &c1) && !(l0 == l1 && c0 == c1);
    bool   ok      = false;
    if (has_sel) {
        ed->yank_start_line = l0;
        ed->yank_start_col  = c0;
        ok                  = bred_buffer_replace_range(buf, l0, c0, l1, c1, txt, strlen(txt), true);
    } else {
        ed->yank_start_line = buf->cursor_line;
        ed->yank_start_col  = buf->cursor_col;
        ok                  = bred_buffer_insert_text(buf, txt, strlen(txt), true);
    }
    if (ok) {
        ed->yank_end_line     = buf->cursor_line;
        ed->yank_end_col      = buf->cursor_col;
        ed->yank_ring_offset  = 0;
        ed->last_cmd_was_yank = true;
        ap->mark_active       = false;
        ap->mark_from_shift   = false;
    }
    bred_sync_active_pane_from_buf(ed);
    return ok;
}
static bool bred_cmd_yank_pop(BredEditor* ed) {
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!buf)
        return false;
    if (buf->read_only) {
        snprintf(ed->echo, sizeof(ed->echo), "Buffer is read-only");
        return false;
    }
    if (!ed->prev_cmd_was_yank || ed->kill_ring_len == 0) {
        snprintf(ed->echo, sizeof(ed->echo), "Previous command was not a yank");
        return false;
    }
    ed->yank_ring_offset = (ed->yank_ring_offset + 1u) % ed->kill_ring_len;
    const char* txt      = bred_kill_ring_at(ed, ed->yank_ring_offset);
    if (!txt)
        return false;
    bool ok = bred_buffer_replace_range(
        buf, ed->yank_start_line, ed->yank_start_col, ed->yank_end_line, ed->yank_end_col, txt, strlen(txt), true);
    if (ok) {
        ed->yank_end_line     = buf->cursor_line;
        ed->yank_end_col      = buf->cursor_col;
        ed->last_cmd_was_yank = true;
    }
    bred_sync_active_pane_from_buf(ed);
    return ok;
}
static bool bred_cmd_comment_dwim(BredEditor* ed) {
    BredPane*   ap  = bred_editor_active_pane(ed);
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!ap || !buf || buf->line_count == 0)
        return false;
    if (buf->read_only) {
        snprintf(ed->echo, sizeof(ed->echo), "Buffer is read-only");
        return false;
    }

    size_t l0 = ap->cursor_line, c0 = 0, l1 = ap->cursor_line, c1 = 0;
    if (bred_pane_ordered_region(ap, &l0, &c0, &l1, &c1)) {
        if (l1 > l0 && c1 == 0)
            l1--;
    }

    const char* cmt     = bred_mode_line_comment(bred_buffer_language(buf));
    size_t      cmt_len = strlen(cmt);
    char        tok[16] = {0};
    size_t      tok_len = cmt_len;
    while (tok_len > 0 && cmt[tok_len - 1u] == ' ')
        tok_len--;
    if (tok_len >= sizeof(tok))
        tok_len = sizeof(tok) - 1u;
    memcpy(tok, cmt, tok_len);
    tok[tok_len] = '\0';

    bool   has_non_blank = false;
    bool   all_commented = true;
    size_t min_indent    = SIZE_MAX;

    for (size_t li = l0; li <= l1 && li < buf->line_count; ++li) {
        const BredLine* ln  = &buf->lines[li];
        size_t          ind = 0;
        while (ind < ln->len && (ln->text[ind] == ' ' || ln->text[ind] == '\t'))
            ind++;
        if (ind == ln->len)
            continue;
        has_non_blank = true;
        if (ind < min_indent)
            min_indent = ind;
        if (ln->len < ind + tok_len || memcmp(ln->text + ind, tok, tok_len) != 0)
            all_commented = false;
    }

    bred_buffer_undo_begin_group(buf);
    if (!has_non_blank) {
        buf->cursor_line = l0;
        buf->cursor_col  = 0;
        bred_buffer_insert_text(buf, cmt, cmt_len, true);
    } else if (all_commented) {
        for (size_t li = l0; li <= l1 && li < buf->line_count; ++li) {
            const BredLine* ln  = &buf->lines[li];
            size_t          ind = 0;
            while (ind < ln->len && (ln->text[ind] == ' ' || ln->text[ind] == '\t'))
                ind++;
            if (ind == ln->len)
                continue;
            size_t del = tok_len;
            if (ind + del < ln->len && ln->text[ind + del] == ' ')
                del++;
            bred_buffer_delete_range(buf, li, ind, li, ind + del, true);
        }
    } else {
        if (min_indent == SIZE_MAX)
            min_indent = 0;
        for (size_t li = l0; li <= l1 && li < buf->line_count; ++li) {
            const BredLine* ln  = &buf->lines[li];
            size_t          ind = 0;
            while (ind < ln->len && (ln->text[ind] == ' ' || ln->text[ind] == '\t'))
                ind++;
            if (ind == ln->len)
                continue;
            buf->cursor_line = li;
            buf->cursor_col  = min_indent <= ln->len ? min_indent : ln->len;
            bred_buffer_insert_text(buf, cmt, cmt_len, true);
        }
    }
    bred_buffer_undo_end_group(buf);
    ap->mark_active     = false;
    ap->mark_from_shift = false;
    bred_sync_active_pane_from_buf(ed);
    return true;
}
static bool bred_cmd_newline(BredEditor* ed) {
    BredPane*   ap  = bred_editor_active_pane(ed);
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (buf && buf->read_only) {
        snprintf(ed->echo, sizeof(ed->echo), "Buffer is read-only");
        return false;
    }
    size_t l0 = 0, c0 = 0, l1 = 0, c1 = 0;
    bool   has_sel = ap && buf && bred_pane_ordered_region(ap, &l0, &c0, &l1, &c1) && !(l0 == l1 && c0 == c1);
    bool   ok      = false;
    if (has_sel) {
        bred_buffer_undo_begin_group(buf);
        bred_buffer_delete_range(buf, l0, c0, l1, c1, true);
        ap->mark_active     = false;
        ap->mark_from_shift = false;
        ok                  = bred_buffer_newline_and_indent(buf, true);
        bred_buffer_undo_end_group(buf);
    } else {
        ok = bred_buffer_newline_and_indent(buf, true);
    }
    bred_sync_active_pane_from_buf(ed);
    return ok;
}
static bool bred_cmd_open_line(BredEditor* ed) {
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (buf && buf->read_only) {
        snprintf(ed->echo, sizeof(ed->echo), "Buffer is read-only");
        return false;
    }
    bool ok = bred_buffer_open_line(buf, true);
    bred_sync_active_pane_from_buf(ed);
    return ok;
}
static bool bred_cmd_forward_word(BredEditor* ed) {
    bred_buffer_move_word_forward(bred_editor_active_buffer(ed));
    bred_sync_active_pane_from_buf(ed);
    return true;
}
static bool bred_cmd_backward_word(BredEditor* ed) {
    bred_buffer_move_word_backward(bred_editor_active_buffer(ed));
    bred_sync_active_pane_from_buf(ed);
    return true;
}
static bool bred_cmd_kill_word(BredEditor* ed) {
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (buf && buf->read_only) {
        snprintf(ed->echo, sizeof(ed->echo), "Buffer is read-only");
        return false;
    }
    char* killed = bred_buffer_kill_word_forward(buf, true);
    if (killed) {
        bred_kill_ring_push(ed, killed, false, true);
        ed->last_cmd_was_kill = true;
    }
    bred_sync_active_pane_from_buf(ed);
    return killed != nullptr;
}
static bool bred_cmd_backward_kill_word(BredEditor* ed) {
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (buf && buf->read_only) {
        snprintf(ed->echo, sizeof(ed->echo), "Buffer is read-only");
        return false;
    }
    char* killed = bred_buffer_kill_word_backward(buf, true);
    if (killed) {
        bred_kill_ring_push(ed, killed, false, true);
        ed->last_cmd_was_kill = true;
    }
    bred_sync_active_pane_from_buf(ed);
    return killed != nullptr;
}
static bool bred_cmd_forward_sexp(BredEditor* ed) {
    bred_clear_shift_mark(ed);
    bred_buffer_move_sexp_forward(bred_editor_active_buffer(ed));
    bred_sync_active_pane_from_buf(ed);
    return true;
}
static bool bred_cmd_backward_sexp(BredEditor* ed) {
    bred_clear_shift_mark(ed);
    bred_buffer_move_sexp_backward(bred_editor_active_buffer(ed));
    bred_sync_active_pane_from_buf(ed);
    return true;
}
static bool bred_cmd_kill_sexp(BredEditor* ed) {
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (buf && buf->read_only) {
        snprintf(ed->echo, sizeof(ed->echo), "Buffer is read-only");
        return false;
    }
    char* killed = bred_buffer_kill_sexp(buf, true);
    if (killed) {
        bred_kill_ring_push(ed, killed, false, true);
        ed->last_cmd_was_kill = true;
    }
    bred_sync_active_pane_from_buf(ed);
    return killed != nullptr;
}
static size_t bred_effective_visible_lines(BredEditor* ed, BredPane* ap) {
    if (ap && ap->visible_lines > 0)
        return ap->visible_lines;
    bred_editor_ensure_layout(ed);
    float         scale  = ed->font_scale > 0.5f ? ed->font_scale : 2.0f;
    const KmFont* ttf    = (ed->font_id != 0 && ed->engine) ? km_font_get(&ed->engine->fonts, ed->font_id) : nullptr;
    float         line_h = ttf ? (ttf->line_height > 4.0f ? ttf->line_height + 2.0f : 18.0f) : (9.0f * scale);
    float         modeline_h = line_h > 20.0f ? line_h + 4.0f : 22.0f;
    float         h          = 550.0f;
    if (ap)
        h = ap->rect.h - modeline_h - bred_pane_top_inset(ed, ap, bred_editor_active_buffer(ed));
    if (h < line_h)
        h = line_h;
    size_t v = (size_t)(h / line_h);
    return v > 0 ? v : 1u;
}
static bool bred_cmd_scroll_up(BredEditor* ed) {
    BredBuffer* buf = bred_editor_active_buffer(ed);
    BredPane*   ap  = bred_editor_active_pane(ed);
    if (!buf || !ap)
        return false;
    size_t v    = bred_effective_visible_lines(ed, ap);
    int    step = v > 2u ? (int)(v - 2u) : 1;
    bred_buffer_move_vert(buf, step);
    bred_sync_active_pane_from_buf(ed);
    return true;
}
static bool bred_cmd_scroll_down(BredEditor* ed) {
    BredBuffer* buf = bred_editor_active_buffer(ed);
    BredPane*   ap  = bred_editor_active_pane(ed);
    if (!buf || !ap)
        return false;
    size_t v    = bred_effective_visible_lines(ed, ap);
    int    step = v > 2u ? (int)(v - 2u) : 1;
    bred_buffer_move_vert(buf, -step);
    bred_sync_active_pane_from_buf(ed);
    return true;
}
static bool bred_cmd_recenter(BredEditor* ed) {
    BredPane* ap = bred_editor_active_pane(ed);
    if (!ap)
        return false;
    size_t v = bred_effective_visible_lines(ed, ap);
    if (ed->recenter_cycle == 0) {
        size_t half     = v / 2u;
        ap->scroll_line = ap->cursor_line > half ? (ap->cursor_line - half) : 0;
    } else if (ed->recenter_cycle == 1) {
        ap->scroll_line = ap->cursor_line;
    } else {
        size_t off      = v > 1u ? (v - 1u) : 0;
        ap->scroll_line = ap->cursor_line > off ? (ap->cursor_line - off) : 0;
    }
    ed->recenter_cycle = (uint8_t)((ed->recenter_cycle + 1u) % 3u);
    return true;
}
static void bred_editor_reload_scaled_font(BredEditor* ed) {
    if (!ed || !ed->engine || ed->font_path[0] == '\0' || ed->base_font_size <= 1.0f)
        return;
    float target = ed->base_font_size * (ed->font_scale / 2.0f);
    if (target < 6.0f)
        target = 6.0f;
    if (target > 96.0f)
        target = 96.0f;
    KmFontId fid = km_font_load_ttf_file(&ed->engine->fonts, &ed->engine->textures, ed->font_path, target);
    if (fid == 0)
        return;
    if (ed->font_id != 0) {
        km_font_copy_fallbacks(&ed->engine->fonts, fid, ed->font_id);
        km_font_destroy(&ed->engine->fonts, &ed->engine->textures, ed->font_id);
    }
    ed->font_id   = fid;
    ed->font_size = target;
    bred_editor_ensure_layout(ed);
}
static void bred_echo_font_scale(BredEditor* ed) {
    if (ed->font_id != 0) {
        snprintf(
            ed->echo, sizeof(ed->echo), "Font scale: %.2fx (%.0fpx)", (double)ed->font_scale, (double)ed->font_size);
    } else {
        snprintf(ed->echo, sizeof(ed->echo), "Font scale: %.2fx", (double)ed->font_scale);
    }
}
static bool bred_cmd_text_scale_increase(BredEditor* ed) {
    if (ed->font_scale < 4.0f)
        ed->font_scale += 0.25f;
    if (ed->font_scale > 4.0f)
        ed->font_scale = 4.0f;
    bred_editor_reload_scaled_font(ed);
    bred_echo_font_scale(ed);
    return true;
}
static bool bred_cmd_text_scale_decrease(BredEditor* ed) {
    if (ed->font_scale > 1.0f)
        ed->font_scale -= 0.25f;
    if (ed->font_scale < 1.0f)
        ed->font_scale = 1.0f;
    bred_editor_reload_scaled_font(ed);
    bred_echo_font_scale(ed);
    return true;
}
static bool bred_cmd_text_scale_reset(BredEditor* ed) {
    ed->font_scale = 2.0f;
    bred_editor_reload_scaled_font(ed);
    bred_echo_font_scale(ed);
    return true;
}
static bool bred_cmd_toggle_word_wrap(BredEditor* ed) {
    ed->soft_wrap = !ed->soft_wrap;
    snprintf(ed->echo, sizeof(ed->echo), "Soft wrap: %s", ed->soft_wrap ? "ON" : "OFF");
    return true;
}
static bool bred_cmd_indent_tab(BredEditor* ed) {
    return bred_indent_for_tab(ed);
}
static bool bred_cmd_dedent_tab(BredEditor* ed) {
    return bred_dedent_for_tab(ed);
}
static bool bred_cmd_xref_find_definitions(BredEditor* ed) {
    return bred_xref_find_definitions(ed);
}
static bool bred_cmd_xref_pop_marker(BredEditor* ed) {
    return bred_xref_pop_marker(ed);
}
static bool bred_cmd_imenu(BredEditor* ed) {
    return bred_imenu_open(ed);
}
static bool bred_cmd_next_error_in_file(BredEditor* ed) {
    return bred_project_next_error_in_file(ed);
}
static bool bred_cmd_previous_error(BredEditor* ed) {
    return bred_project_previous_error(ed);
}
static bool bred_cmd_dabbrev_expand(BredEditor* ed) {
    return bred_dabbrev_expand(ed);
}
static bool bred_cmd_occur(BredEditor* ed) {
    bred_minibuffer_open(ed, BRED_MINI_OCCUR, ed->last_occur_query);
    return true;
}
static bool bred_cmd_point_to_register(BredEditor* ed) {
    bred_minibuffer_open(ed, BRED_MINI_REG_POINT, "");
    return true;
}
static bool bred_cmd_jump_to_register(BredEditor* ed) {
    bred_minibuffer_open(ed, BRED_MINI_REG_JUMP, "");
    return true;
}
static bool bred_cmd_copy_to_register(BredEditor* ed) {
    bred_editor_sync_buf_from_pane(ed);
    const BredPane* ap = bred_editor_active_pane(ed);
    size_t          l0 = 0, c0 = 0, l1 = 0, c1 = 0;
    if (!ap || !bred_pane_ordered_region(ap, &l0, &c0, &l1, &c1) || (l0 == l1 && c0 == c1)) {
        snprintf(ed->echo, sizeof(ed->echo), "The mark is not set now");
        return false;
    }
    bred_minibuffer_open(ed, BRED_MINI_REG_COPY, "");
    return true;
}
static bool bred_cmd_insert_register(BredEditor* ed) {
    const BredBuffer* buf = bred_editor_active_buffer(ed);
    if (buf && buf->read_only) {
        snprintf(ed->echo, sizeof(ed->echo), "Buffer is read-only");
        return false;
    }
    bred_minibuffer_open(ed, BRED_MINI_REG_INSERT, "");
    return true;
}
static bool bred_cmd_undo(BredEditor* ed) {
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (buf && bred_buffer_undo(buf)) {
        bred_sync_active_pane_from_buf(ed);
        snprintf(ed->echo, sizeof(ed->echo), "Undo!");
        return true;
    }
    snprintf(ed->echo, sizeof(ed->echo), "No further undo information");
    return false;
}
static bool bred_cmd_redo(BredEditor* ed) {
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (buf && bred_buffer_redo(buf)) {
        bred_sync_active_pane_from_buf(ed);
        snprintf(ed->echo, sizeof(ed->echo), "Redo!");
        return true;
    }
    snprintf(ed->echo, sizeof(ed->echo), "No further redo information");
    return false;
}
static bool bred_cmd_eval_buffer(BredEditor* ed) {
    return bred_editor_eval_buffer(ed);
}
static bool bred_cmd_eval_expression(BredEditor* ed) {
    bred_minibuffer_open(ed, BRED_MINI_EVAL_EXPR, "");
    return true;
}
static bool bred_cmd_eval_last_sexp(BredEditor* ed) {
    return bred_editor_eval_before_point(ed);
}
static bool bred_cmd_load_file(BredEditor* ed) {
    bred_minibuffer_open(ed, BRED_MINI_LOAD_FILE, "");
    return true;
}
static bool bred_cmd_reload_init(BredEditor* ed) {
    return bred_scheme_reload_init(ed);
}
static bool bred_cmd_list_extensions(BredEditor* ed) {
    return bred_ext_show_list(ed);
}
static bool bred_cmd_load_extension(BredEditor* ed) {
    bred_minibuffer_open(ed, BRED_MINI_EXT_LOAD, "");
    return true;
}
static bool bred_cmd_reload_extension(BredEditor* ed) {
    bred_minibuffer_open(ed, BRED_MINI_EXT_RELOAD, "");
    return true;
}
static bool bred_cmd_unload_extension(BredEditor* ed) {
    bred_minibuffer_open(ed, BRED_MINI_EXT_UNLOAD, "");
    return true;
}
static bool bred_cmd_repl(BredEditor* ed) {
    return bred_repl_open(ed);
}
static bool bred_cmd_scheme_repl(BredEditor* ed) {
    return bred_scheme_repl_open(ed);
}
bool bred_editor_open_term(BredEditor* ed) {
    if (!ed)
        return false;
    size_t idx = bred_editor_find_or_create_buffer(ed, "*terminal*");
    if (idx == BRED_INVALID_IDX)
        return false;
    BredBuffer* buf = &ed->buffers[idx];
    buf->kind       = BRED_BUF_TERM;
    buf->mode       = BRED_MODE_FUNDAMENTAL;
    buf->read_only  = false;
    if (!buf->term) {
        const char* term_dir = ed->project_root[0]
                                   ? ed->project_root
                                   : (ed->transient_project_dir[0] ? ed->transient_project_dir : nullptr);
        buf->term            = terminal_kernel_create_embedded(80u, 24u, nullptr, term_dir);
    }
    bred_editor_switch_to_buffer_idx(ed, idx);
    snprintf(ed->echo, sizeof(ed->echo), "Opened embedded *terminal* (C-x escapes to bred)");
    return buf->term != nullptr;
}

static bool bred_cmd_shell(BredEditor* ed) {
    return bred_shell_open(ed, nullptr);
}
static bool bred_cmd_term(BredEditor* ed) {
    return bred_editor_open_term(ed);
}
static bool bred_cmd_async_shell(BredEditor* ed) {
    bred_minibuffer_open(ed, BRED_MINI_ASYNC_SHELL, "");
    return true;
}
static bool bred_cmd_shell_interrupt(BredEditor* ed) {
    return bred_shell_interrupt(ed);
}
static bool bred_cmd_split_below(BredEditor* ed) {
    if (bred_editor_split_window(ed, BRED_SPLIT_BELOW)) {
        snprintf(ed->echo, sizeof(ed->echo), "Split window below");
        return true;
    }
    return false;
}
static bool bred_cmd_split_right(BredEditor* ed) {
    if (bred_editor_split_window(ed, BRED_SPLIT_RIGHT)) {
        snprintf(ed->echo, sizeof(ed->echo), "Split window right");
        return true;
    }
    return false;
}
static bool bred_cmd_delete_window(BredEditor* ed) {
    return bred_editor_delete_window(ed);
}
static bool bred_cmd_delete_other_windows(BredEditor* ed) {
    if (bred_editor_delete_other_windows(ed)) {
        snprintf(ed->echo, sizeof(ed->echo), "Deleted other windows");
        return true;
    }
    return false;
}
static bool bred_cmd_other_window(BredEditor* ed) {
    return bred_editor_other_window(ed);
}
static bool bred_cmd_enlarge_window(BredEditor* ed) {
    BredPane* ap = bred_editor_active_pane(ed);
    if (ap && bred_split_resize(ed->split_root, ap->id, BRED_SPLIT_BELOW, 0.05f)) {
        bred_editor_ensure_layout(ed);
        return true;
    }
    return false;
}
static bool bred_cmd_enlarge_window_h(BredEditor* ed) {
    BredPane* ap = bred_editor_active_pane(ed);
    if (ap && bred_split_resize(ed->split_root, ap->id, BRED_SPLIT_RIGHT, 0.05f)) {
        bred_editor_ensure_layout(ed);
        return true;
    }
    return false;
}
static bool bred_cmd_shrink_window_h(BredEditor* ed) {
    BredPane* ap = bred_editor_active_pane(ed);
    if (ap && bred_split_resize(ed->split_root, ap->id, BRED_SPLIT_RIGHT, -0.05f)) {
        bred_editor_ensure_layout(ed);
        return true;
    }
    return false;
}
static bool bred_cmd_shrink_window_v(BredEditor* ed) {
    return bred_editor_shrink_window(ed);
}
static bool bred_cmd_swap_window(BredEditor* ed) {
    return bred_editor_swap_window(ed);
}
static bool bred_cmd_rotate_window(BredEditor* ed) {
    return bred_editor_rotate_window(ed);
}
static bool bred_cmd_transpose_frame(BredEditor* ed) {
    return bred_editor_transpose_frame(ed);
}
static bool bred_cmd_windmove_left(BredEditor* ed) {
    return bred_editor_windmove(ed, -1, 0);
}
static bool bred_cmd_windmove_right(BredEditor* ed) {
    return bred_editor_windmove(ed, 1, 0);
}
static bool bred_cmd_windmove_up(BredEditor* ed) {
    return bred_editor_windmove(ed, 0, -1);
}
static bool bred_cmd_windmove_down(BredEditor* ed) {
    return bred_editor_windmove(ed, 0, 1);
}
static bool bred_cmd_windmove_default_keybindings(BredEditor* ed) {
    ed->windmove_shift_arrows = !ed->windmove_shift_arrows;
    const char* left_cmd      = ed->windmove_shift_arrows ? "windmove-left" : "shift-backward-char";
    const char* right_cmd     = ed->windmove_shift_arrows ? "windmove-right" : "shift-forward-char";
    const char* up_cmd        = ed->windmove_shift_arrows ? "windmove-up" : "shift-previous-line";
    const char* down_cmd      = ed->windmove_shift_arrows ? "windmove-down" : "shift-next-line";
    bred_keymap_bind_str(&ed->binds, &ed->bind_count, &ed->bind_cap, "S-Left", left_cmd);
    bred_keymap_bind_str(&ed->binds, &ed->bind_count, &ed->bind_cap, "S-Right", right_cmd);
    bred_keymap_bind_str(&ed->binds, &ed->bind_count, &ed->bind_cap, "S-Up", up_cmd);
    bred_keymap_bind_str(&ed->binds, &ed->bind_count, &ed->bind_cap, "S-Down", down_cmd);
    snprintf(ed->echo, sizeof(ed->echo), "windmove Shift+Arrows: %s", ed->windmove_shift_arrows ? "ON" : "OFF");
    return true;
}
static bool bred_cmd_balance_windows(BredEditor* ed) {
    bred_split_balance(*bred_split_main(&ed->split_root));
    bred_editor_ensure_layout(ed);
    snprintf(ed->echo, sizeof(ed->echo), "Balanced windows");
    return true;
}
static bool bred_cmd_theme_toggle(BredEditor* ed) {
    ed->dark_theme = !ed->dark_theme;
    snprintf(ed->echo, sizeof(ed->echo), "Theme: %s", ed->dark_theme ? "dark" : "light");
    return true;
}
static bool bred_cmd_show_paren_mode(BredEditor* ed) {
    ed->show_paren_mode = !ed->show_paren_mode;
    snprintf(ed->echo, sizeof(ed->echo), "show-paren-mode: %s", ed->show_paren_mode ? "ON" : "OFF");
    return true;
}
static bool bred_set_active_mode(BredEditor* ed, BredMajorMode mode) {
    return bred_editor_set_active_mode(ed, mode);
}
static bool bred_cmd_mode_scheme(BredEditor* ed) {
    return bred_set_active_mode(ed, BRED_MODE_SCHEME);
}
static bool bred_cmd_mode_c(BredEditor* ed) {
    return bred_set_active_mode(ed, BRED_MODE_C);
}
static bool bred_cmd_mode_daybreak(BredEditor* ed) {
    return bred_set_active_mode(ed, BRED_MODE_DAYBREAK);
}
static bool bred_cmd_mode_dron(BredEditor* ed) {
    return bred_set_active_mode(ed, BRED_MODE_DRON);
}
static bool bred_cmd_mode_markdown(BredEditor* ed) {
    return bred_set_active_mode(ed, BRED_MODE_MARKDOWN);
}
static bool bred_cmd_mode_bazel(BredEditor* ed) {
    return bred_set_active_mode(ed, BRED_MODE_BAZEL);
}
static bool bred_cmd_mode_clojure(BredEditor* ed) {
    return bred_set_active_mode(ed, BRED_MODE_CLOJURE);
}
static bool bred_cmd_mode_rust(BredEditor* ed) {
    return bred_set_active_mode(ed, BRED_MODE_RUST);
}
static bool bred_cmd_mode_go(BredEditor* ed) {
    return bred_set_active_mode(ed, BRED_MODE_GO);
}
static bool bred_cmd_mode_typescript(BredEditor* ed) {
    return bred_set_active_mode(ed, BRED_MODE_TYPESCRIPT);
}
static bool bred_cmd_mode_javascript(BredEditor* ed) {
    return bred_set_active_mode(ed, BRED_MODE_JAVASCRIPT);
}
static bool bred_cmd_mode_html(BredEditor* ed) {
    return bred_set_active_mode(ed, BRED_MODE_HTML);
}
static bool bred_cmd_mode_css(BredEditor* ed) {
    return bred_set_active_mode(ed, BRED_MODE_CSS);
}
static bool bred_cmd_mode_json(BredEditor* ed) {
    return bred_set_active_mode(ed, BRED_MODE_JSON);
}
static bool bred_cmd_mode_yaml(BredEditor* ed) {
    return bred_set_active_mode(ed, BRED_MODE_YAML);
}
static bool bred_cmd_mode_toml(BredEditor* ed) {
    return bred_set_active_mode(ed, BRED_MODE_TOML);
}
static bool bred_cmd_mode_shell(BredEditor* ed) {
    return bred_set_active_mode(ed, BRED_MODE_SHELL);
}
static bool bred_cmd_mode_makefile(BredEditor* ed) {
    return bred_set_active_mode(ed, BRED_MODE_MAKEFILE);
}
static bool bred_cmd_mode_fundamental(BredEditor* ed) {
    return bred_set_active_mode(ed, BRED_MODE_FUNDAMENTAL);
}
static bool bred_cmd_save_buffer(BredEditor* ed) {
    if (bred_editor_save_active_buffer(ed, nullptr))
        return true;
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (buf && !buf->path[0]) {
        bred_minibuffer_open(ed, BRED_MINI_WRITE_FILE, buf->name[0] ? buf->name : "");
        return true;
    }
    snprintf(ed->echo, sizeof(ed->echo), "No file path on buffer");
    return false;
}
static bool bred_cmd_write_file(BredEditor* ed) {
    BredBuffer* buf = bred_editor_active_buffer(ed);
    bred_minibuffer_open(ed, BRED_MINI_WRITE_FILE, buf ? buf->path : "");
    return true;
}
static bool bred_cmd_revert_buffer(BredEditor* ed) {
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (buf && buf->revert.kind == KM_HOST_PROC)
        return bred_editor_run_revert(ed, buf->id);
    if (!buf || !buf->path[0]) {
        snprintf(ed->echo, sizeof(ed->echo), "Buffer has no file on disk");
        return false;
    }
    char path_copy[BRED_PATH_CAP];
    snprintf(path_copy, sizeof(path_copy), "%.511s", buf->path);
    const BredMajorMode old_mode = buf->mode;
    bool                was_ro   = buf->read_only;
    buf->read_only               = false;
    bool ok                      = bred_buffer_load_file(buf, path_copy);
    buf->read_only               = was_ro;
    if (!ok) {
        snprintf(ed->echo, sizeof(ed->echo), "Failed to revert %.200s", path_copy);
        return false;
    }
    BredPane* ap      = bred_editor_active_pane(ed);
    size_t    buf_idx = ap ? ap->buffer_idx : 0;
    for (size_t i = 0; i < ed->pane_count; ++i) {
        if (ed->panes[i].buffer_idx == buf_idx)
            bred_pane_clamp_cursor(buf, &ed->panes[i]);
    }
    bred_load_pane_into_buf(ed);
    snprintf(ed->echo, sizeof(ed->echo), "Reverted %.200s", path_copy);
    bred_settle_file_mode(ed, buf, old_mode);
    return true;
}
static bool bred_cmd_read_only_mode(BredEditor* ed) {
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!buf)
        return false;
    buf->read_only = !buf->read_only;
    snprintf(ed->echo, sizeof(ed->echo), "Read-only mode %s", buf->read_only ? "enabled" : "disabled");
    return true;
}
static bool bred_cmd_kill_buffer(BredEditor* ed) {
    bred_minibuffer_open(ed, BRED_MINI_KILL_BUFFER, "");
    return true;
}
static bool bred_cmd_next_tab(BredEditor* ed) {
    return bred_editor_next_tab(ed);
}
static bool bred_cmd_previous_tab(BredEditor* ed) {
    return bred_editor_previous_tab(ed);
}
static bool bred_cmd_close_tab(BredEditor* ed) {
    BredPane* ap = bred_editor_active_pane(ed);
    if (!ap)
        return false;
    return bred_editor_close_tab(ed, ap->buffer_idx);
}
static bool bred_cmd_toggle_tab_bar(BredEditor* ed) {
    if (!ed)
        return false;
    ed->show_tab_bar = !ed->show_tab_bar;
    bred_editor_ensure_layout(ed);
    snprintf(ed->echo, sizeof(ed->echo), "Tab bar %s", ed->show_tab_bar ? "shown" : "hidden");
    return true;
}
static bool bred_cmd_list_buffers(BredEditor* ed) {
    size_t bidx = bred_editor_find_or_create_buffer(ed, "*buffers*");
    if (bidx == BRED_INVALID_IDX)
        return false;
    BredPane* ap = bred_editor_active_pane(ed);
    if (ap && ap->buffer_idx != bidx)
        ed->help_prev_buffer_idx = ap->buffer_idx;

    size_t cap = 256u + ed->buffer_count * 640u;
    char*  txt = malloc(cap);
    if (!txt)
        return false;
    size_t pos = 0;
    int    w   = snprintf(txt, cap, "; *buffers* - Active Buffers (Enter: switch, 'q': close)\n\n");
    if (w > 0)
        pos += (size_t)w;
    w = snprintf(txt + pos, cap - pos, "%-3s %-24s %7s  %s\n", "MR", "Buffer", "Lines", "Path");
    if (w > 0 && pos + (size_t)w < cap)
        pos += (size_t)w;
    w = snprintf(txt + pos, cap - pos, "%-3s %-24s %7s  %s\n", "--", "------", "-----", "----");
    if (w > 0 && pos + (size_t)w < cap)
        pos += (size_t)w;
    for (size_t i = 0; i < ed->buffer_count; ++i) {
        const BredBuffer* b = &ed->buffers[i];
        char              mr[4];
        mr[0] = b->dirty ? '*' : ' ';
        mr[1] = b->read_only ? '%' : ' ';
        mr[2] = '\0';
        w     = snprintf(txt + pos,
                         cap - pos,
                         "%-3s %-24.24s %7zu  %.240s\n",
                         mr,
                         b->name,
                         b->line_count,
                         b->path[0] ? b->path : "(none)");
        if (w > 0 && pos + (size_t)w < cap)
            pos += (size_t)w;
    }

    BredBuffer* lbuf = &ed->buffers[bidx];
    lbuf->read_only  = false;
    bred_buffer_set_text(lbuf, txt);
    lbuf->read_only = true;
    lbuf->dirty     = false;
    free(txt);

    snprintf(ed->echo, sizeof(ed->echo), "Listed %zu buffers (*buffers*)", ed->buffer_count);
    return bred_editor_switch_to_buffer_idx(ed, bidx);
}
static bool bred_cmd_find_file(BredEditor* ed) {
    bred_minibuffer_open(ed, BRED_MINI_FIND_FILE, "");
    return true;
}
static bool bred_cmd_switch_buffer(BredEditor* ed) {
    bred_minibuffer_open(ed, BRED_MINI_SWITCH_BUFFER, "");
    return true;
}
static bool bred_cmd_mx(BredEditor* ed) {
    if (ed->kmacro_recording) {
        ed->kmacro_pre_mx_len = (ed->kmacro_rec_len >= ed->kmacro_trigger_strokes)
                                    ? (ed->kmacro_rec_len - ed->kmacro_trigger_strokes)
                                    : 0u;
    }
    ed->uarg_reading_digits = false;
    bred_minibuffer_open(ed, BRED_MINI_MX, "");
    return true;
}
static bool bred_cmd_dired(BredEditor* ed) {
    char        initial[BRED_PATH_CAP] = {};
    BredBuffer* buf                    = bred_editor_active_buffer(ed);
    if (buf && buf->path[0]) {
        if (buf->kind == BRED_BUF_DIRED) {
            bred_project_normalize_path(buf->path, initial, sizeof(initial));
        } else {
            const char* slash = strrchr(buf->path, '/');
            if (slash && slash > buf->path) {
                size_t len = (size_t)(slash - buf->path);
                if (len < sizeof(initial)) {
                    memcpy(initial, buf->path, len);
                    initial[len] = '\0';
                }
            } else {
                bred_project_normalize_path(".", initial, sizeof(initial));
            }
        }
    } else if (ed->project_root[0]) {
        bred_project_normalize_path(ed->project_root, initial, sizeof(initial));
    } else if (ed->transient_project_dir[0]) {
        bred_project_normalize_path(ed->transient_project_dir, initial, sizeof(initial));
    } else {
        bred_project_normalize_path(".", initial, sizeof(initial));
    }
    size_t ilen = strlen(initial);
    if (ilen > 1u && ilen + 1u < sizeof(initial) && initial[ilen - 1u] != '/') {
        initial[ilen]      = '/';
        initial[ilen + 1u] = '\0';
    }
    bred_minibuffer_open(ed, BRED_MINI_DIRED, initial);
    return true;
}
static bool bred_cmd_project_find_file(BredEditor* ed) {
    return bred_project_find_file_open(ed);
}
static bool bred_cmd_grep(BredEditor* ed) {
    bred_minibuffer_open(ed, BRED_MINI_GREP, ed->last_grep_query);
    return true;
}
static bool bred_cmd_grep_regexp(BredEditor* ed) {
    bred_minibuffer_open(ed, BRED_MINI_GREP_REGEXP, ed->last_grep_query);
    return true;
}
static bool bred_cmd_compile(BredEditor* ed) {
    bool had_uarg = false;
    (void)bred_uarg_take(ed, &had_uarg);
    ed->compile_pending_dir[0] = '\0';
    ed->compile_pending_cmd[0] = '\0';
    if (had_uarg) {
        char init_dir[BRED_PATH_CAP] = {};
        if (ed->last_compile_dir[0]) {
            snprintf(init_dir, sizeof(init_dir), "%.511s", ed->last_compile_dir);
        } else if (!bred_project_detect_root(ed, init_dir, sizeof(init_dir))) {
            snprintf(init_dir, sizeof(init_dir), ".");
        }
        bred_minibuffer_open(ed, BRED_MINI_COMPILE_DIR, init_dir);
    } else {
        bred_minibuffer_open(ed, BRED_MINI_COMPILE, ed->last_compile_cmd);
    }
    return true;
}
static bool bred_cmd_recompile(BredEditor* ed) {
    return bred_project_recompile(ed);
}
static bool bred_cmd_compile_kill(BredEditor* ed) {
    return bred_project_compile_kill(ed);
}
static bool bred_cmd_make_run(BredEditor* ed) {
    return bred_make_picker_open(ed, BRED_MAKE_FILTER_ALL, false);
}
static bool bred_cmd_make_run_phony(BredEditor* ed) {
    return bred_make_picker_open(ed, BRED_MAKE_FILTER_PHONY, false);
}
static bool bred_cmd_make_run_non_phony(BredEditor* ed) {
    return bred_make_picker_open(ed, BRED_MAKE_FILTER_NON_PHONY, false);
}
static bool bred_cmd_make_set_compile(BredEditor* ed) {
    return bred_make_picker_open(ed, BRED_MAKE_FILTER_ALL, true);
}
static bool bred_cmd_make_set_var(BredEditor* ed) {
    bred_minibuffer_open(ed, BRED_MINI_MAKE_VAR, "");
    return true;
}
static bool bred_cmd_make_clear_vars(BredEditor* ed) {
    bred_make_clear_vars(ed);
    return true;
}
static bool bred_cmd_make_list_vars(BredEditor* ed) {
    return bred_make_list_vars(ed);
}
static bool bred_cmd_project_set_transient_dir(BredEditor* ed) {
    char init_dir[BRED_PATH_CAP] = {};
    if (ed->transient_project_dir[0]) {
        bred_project_normalize_path(ed->transient_project_dir, init_dir, sizeof(init_dir));
    } else if (!bred_project_detect_root(ed, init_dir, sizeof(init_dir))) {
        bred_project_normalize_path(".", init_dir, sizeof(init_dir));
    }
    bred_minibuffer_open(ed, BRED_MINI_PROJECT_TRANSIENT_DIR, init_dir);
    return true;
}
static bool bred_cmd_project_clear_transient_dir(BredEditor* ed) {
    bred_project_clear_transient_dir(ed);
    return true;
}
static bool bred_cmd_next_error(BredEditor* ed) {
    return bred_project_next_error(ed);
}
static bool bred_cmd_universal_argument(BredEditor* ed) {
    return bred_uarg_command(ed);
}
static bool bred_cmd_kmacro_start(BredEditor* ed) {
    return bred_kmacro_start(ed);
}
static bool bred_cmd_kmacro_end(BredEditor* ed) {
    return bred_kmacro_end(ed);
}
static bool bred_cmd_kmacro_end_and_call(BredEditor* ed) {
    return bred_kmacro_end_and_call(ed);
}
static bool bred_cmd_kill_rectangle(BredEditor* ed) {
    return bred_rect_kill(ed);
}
static bool bred_cmd_yank_rectangle(BredEditor* ed) {
    return bred_rect_yank(ed);
}
static bool bred_cmd_string_rectangle(BredEditor* ed) {
    return bred_rect_string_prompt(ed);
}
static bool bred_cmd_quit_editor(BredEditor* ed) {
    for (size_t i = 0; i < ed->buffer_count; ++i) {
        if (ed->buffers[i].path[0] != '\0' && ed->buffers[i].dirty) {
            bred_minibuffer_open(ed, BRED_MINI_CONFIRM_QUIT, "");
            return true;
        }
    }
    ed->quit_requested = true;
    return true;
}
static bool bred_cmd_bagit_status(BredEditor* ed) {
    return bred_bagit_status(ed, nullptr);
}
static bool bred_cmd_bagit_refresh(BredEditor* ed) {
    return bred_bagit_refresh(ed);
}
static bool bred_cmd_bagit_log(BredEditor* ed) {
    return bred_bagit_show_log(ed, false, false);
}
static bool bred_cmd_bagit_diff(BredEditor* ed) {
    return bred_bagit_show_diff(ed, "unstaged");
}
static bool bred_cmd_bible(BredEditor* ed) {
    return bred_bible_open(ed, "bsb");
}
static bool bred_cmd_bible_goto(BredEditor* ed) {
    bred_minibuffer_open(ed, BRED_MINI_BIBLE_GOTO, "");
    return true;
}
static bool bred_cmd_bible_translation(BredEditor* ed) {
    bred_minibuffer_open(ed, BRED_MINI_BIBLE_TRANSLATION, "");
    return true;
}
static bool bred_cmd_bible_add_translation(BredEditor* ed) {
    bred_minibuffer_open(ed, BRED_MINI_BIBLE_ADD_TRANSLATION, "");
    return true;
}
static bool bred_cmd_bible_link(BredEditor* ed) {
    bred_minibuffer_open(ed, BRED_MINI_BIBLE_LINK, "");
    return true;
}
static bool bred_cmd_bible_unlink(BredEditor* ed) {
    return bred_bible_unlink(ed);
}
static bool bred_cmd_bible_download(BredEditor* ed) {
    bred_minibuffer_open(ed, BRED_MINI_BIBLE_DOWNLOAD, "");
    return true;
}
static bool bred_cmd_bible_search(BredEditor* ed) {
    bred_minibuffer_open(ed, BRED_MINI_BIBLE_SEARCH, "");
    return true;
}
static bool bred_cmd_bible_load_local(BredEditor* ed) {
    bred_minibuffer_open(ed, BRED_MINI_BIBLE_LOAD_LOCAL, "");
    return true;
}
static bool bred_cmd_bagit_process(BredEditor* ed) {
    return bred_bagit_open_process_log(ed);
}
static bool bred_cmd_keyboard_quit(BredEditor* ed) {
    if (bred_bagit_popup_active(ed)) {
        ed->bagit->popup                = BRED_BAGIT_POPUP_NONE;
        ed->bagit->popup_waiting_switch = false;
    }
    ed->describe_key_mode = false;
    ed->has_prefix        = false;
    ed->prefix_cx         = false;
    ed->pending_len       = 0;
    memset(ed->pending_strokes, 0, sizeof(ed->pending_strokes));
    bred_uarg_reset(ed);
    bred_project_find_file_clear(ed);
    bred_make_picker_clear(ed);
    bred_xref_clear_selection(ed);
    bred_dabbrev_reset(ed);
    bred_kmacro_abort_recording(ed);
    if (ed->kmacro_replaying)
        ed->bell_triggered = true;
    ed->mouse_dragging_text = false;
    ed->mouse_drag_divider  = nullptr;
    BredPane* ap            = bred_editor_active_pane(ed);
    if (ap) {
        ap->mark_active     = false;
        ap->mark_from_shift = false;
    }
    snprintf(ed->echo, sizeof(ed->echo), "Quit");
    bred_minibuffer_cancel(ed);
    return true;
}
static bool bred_cmd_quit_window(BredEditor* ed) {
    BredPane*   ap  = bred_editor_active_pane(ed);
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!ap || !buf || !buf->read_only)
        return false;
    if (ap->side != BRED_SIDE_NONE)
        return bred_editor_delete_window(ed);
    size_t target = ed->help_prev_buffer_idx < ed->buffer_count ? ed->help_prev_buffer_idx : 0;
    if (&ed->buffers[target] == buf)
        target = 0;
    for (size_t i = 0; i < ed->pane_count; ++i) {
        if (ed->panes[i].side != BRED_SIDE_NONE && ed->panes[i].buffer_idx == target)
            target = 0; /* help was opened from a panel */
    }
    bred_editor_switch_to_buffer_idx(ed, target);
    snprintf(ed->echo, sizeof(ed->echo), "Buffer: %.200s", ed->buffers[target].name);
    return true;
}
static bool bred_cmd_help_menu(BredEditor* ed) {
    char* txt = bred_help_build_menu(ed->cmds, ed->cmd_count, ed->binds, ed->bind_count);
    snprintf(ed->echo, sizeof(ed->echo), "Help menu (*help*) - press 'q' to close");
    return bred_show_help_text(ed, txt);
}
static bool bred_cmd_describe_bindings(BredEditor* ed) {
    const BredBuffer* buf   = bred_editor_active_buffer(ed);
    BredKeyLayer      layer = {0};
    size_t            count = 0;
    while (bred_key_layer_at(ed, buf, count, &layer))
        count++;
    BredKeyLayer* layers = calloc(count, sizeof(*layers));
    if (!layers)
        return false;
    for (size_t i = 0; i < count; ++i)
        (void)bred_key_layer_at(ed, buf, i, &layers[i]);
    char* txt = bred_help_build_bindings(ed->cmds, ed->cmd_count, layers, count);
    free(layers);
    snprintf(ed->echo, sizeof(ed->echo), "Active keybindings (*help*)");
    return bred_show_help_text(ed, txt);
}
static bool bred_cmd_describe_key(BredEditor* ed) {
    ed->describe_key_mode       = true;
    ed->describe_key_has_prefix = false;
    ed->describe_key_len        = 0;
    memset(ed->describe_key_strokes, 0, sizeof(ed->describe_key_strokes));
    snprintf(ed->echo, sizeof(ed->echo), "Describe key: ");
    return true;
}
static bool bred_cmd_describe_command(BredEditor* ed) {
    bred_minibuffer_open(ed, BRED_MINI_DESCRIBE_CMD, "");
    return true;
}
static bool bred_cmd_apropos(BredEditor* ed) {
    bred_minibuffer_open(ed, BRED_MINI_APROPOS, "");
    return true;
}
static void bred_begin_isearch(BredEditor* ed, BredMinibufferMode mode) {
    BredPane* ap                 = bred_editor_active_pane(ed);
    ed->isearch_orig_line        = ap ? ap->cursor_line : 0;
    ed->isearch_orig_col         = ap ? ap->cursor_col : 0;
    ed->isearch_orig_scroll_line = ap ? ap->scroll_line : 0;
    ed->isearch_orig_scroll_col  = ap ? ap->scroll_col : 0;
    ed->isearch_found            = false;
    ed->isearch_wrapped          = false;
    ed->isearch_match_line       = 0;
    ed->isearch_match_col        = 0;
    ed->isearch_match_len        = 0;
    ed->isearch_match_idx        = 0;
    ed->isearch_match_total      = 0;
    bred_minibuffer_open(ed, mode, "");
}
static bool bred_cmd_isearch_forward(BredEditor* ed) {
    ed->isearch_regex = false;
    bred_begin_isearch(ed, BRED_MINI_ISEARCH_FWD);
    return true;
}
static bool bred_cmd_isearch_backward(BredEditor* ed) {
    ed->isearch_regex = false;
    bred_begin_isearch(ed, BRED_MINI_ISEARCH_BWD);
    return true;
}
static bool bred_cmd_isearch_forward_regexp(BredEditor* ed) {
    ed->isearch_regex = true;
    bred_begin_isearch(ed, BRED_MINI_ISEARCH_FWD);
    return true;
}
static bool bred_cmd_isearch_backward_regexp(BredEditor* ed) {
    ed->isearch_regex = true;
    bred_begin_isearch(ed, BRED_MINI_ISEARCH_BWD);
    return true;
}
static bool bred_cmd_query_replace(BredEditor* ed) {
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (buf && buf->read_only) {
        snprintf(ed->echo, sizeof(ed->echo), "Buffer is read-only");
        return false;
    }
    ed->qrepl_regex = false;
    bred_minibuffer_open(ed, BRED_MINI_QREPL_FROM, "");
    return true;
}
static bool bred_cmd_query_replace_regexp(BredEditor* ed) {
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (buf && buf->read_only) {
        snprintf(ed->echo, sizeof(ed->echo), "Buffer is read-only");
        return false;
    }
    ed->qrepl_regex = true;
    bred_minibuffer_open(ed, BRED_MINI_QREPL_FROM, "");
    return true;
}
static bool bred_cmd_goto_line(BredEditor* ed) {
    bred_minibuffer_open(ed, BRED_MINI_GOTO_LINE, "");
    return true;
}

static bool bred_cmd_dbg_start(BredEditor* ed) {
    BredDbgState* dbg = bred_dbg_ensure(ed);
    bred_minibuffer_open(ed, BRED_MINI_DBG_LAUNCH, dbg ? dbg->launch_cfg.program : "");
    return true;
}
static bool bred_cmd_dbg_attach(BredEditor* ed) {
    bred_minibuffer_open(ed, BRED_MINI_DBG_ATTACH, "");
    return true;
}
static bool bred_cmd_dbg_continue(BredEditor* ed) {
    BredDbgState* dbg = bred_dbg_ensure(ed);
    if (!dbg)
        return false;
    if (dbg->state == BRED_DBG_STOPPED)
        return bred_dbg_continue(ed);
    if (dbg->state == BRED_DBG_RUNNING)
        return bred_dbg_pause(ed);
    if (dbg->launch_cfg.program[0] != '\0')
        return bred_dbg_restart(ed);
    bred_minibuffer_open(ed, BRED_MINI_DBG_LAUNCH, "");
    return true;
}
static bool bred_cmd_dbg_pause(BredEditor* ed) {
    return bred_dbg_pause(ed);
}
static bool bred_cmd_dbg_step_over(BredEditor* ed) {
    return bred_dbg_step_over(ed);
}
static bool bred_cmd_dbg_step_into(BredEditor* ed) {
    return bred_dbg_step_into(ed);
}
static bool bred_cmd_dbg_step_out(BredEditor* ed) {
    return bred_dbg_step_out(ed);
}
static bool bred_cmd_dbg_restart(BredEditor* ed) {
    return bred_dbg_restart(ed);
}
static bool bred_cmd_dbg_stop(BredEditor* ed) {
    return bred_dbg_stop(ed);
}
static bool bred_cmd_dbg_toggle_bp(BredEditor* ed) {
    BredPane*   ap  = bred_editor_active_pane(ed);
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!ap || !buf)
        return false;
    const char* fp = buf->path[0] ? buf->path : buf->name;
    (void)bred_dbg_toggle_breakpoint(ed, fp, ap->cursor_line + 1u);
    snprintf(ed->echo, sizeof(ed->echo), "Toggled breakpoint at %s:%zu", buf->name, ap->cursor_line + 1u);
    return true;
}
static bool bred_cmd_dbg_bp_condition(BredEditor* ed) {
    BredPane*   ap  = bred_editor_active_pane(ed);
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!ap || !buf)
        return false;
    BredDbgState* dbg = bred_dbg_ensure(ed);
    if (!dbg)
        return false;
    const char*              fp = buf->path[0] ? buf->path : buf->name;
    const BredDbgBreakpoint* ex = bred_dbg_breakpoint_at_line(dbg, fp, ap->cursor_line + 1u);
    if (!ex) {
        (void)bred_dbg_add_breakpoint(ed, fp, ap->cursor_line + 1u, nullptr);
        ex = bred_dbg_breakpoint_at_line(dbg, fp, ap->cursor_line + 1u);
    }
    if (!ex)
        return false;
    ed->dbg_cond_bp_id = ex->id;
    char init[BRED_DBG_VALUE_CAP + 8u];
    if (ex->is_scheme_cond && ex->condition[0])
        snprintf(init, sizeof(init), "scm:%s", ex->condition);
    else
        snprintf(init, sizeof(init), "%s", ex->condition);
    bred_minibuffer_open(ed, BRED_MINI_DBG_BP_COND, init);
    return true;
}
static bool bred_cmd_dbg_add_watch(BredEditor* ed) {
    bred_minibuffer_open(ed, BRED_MINI_DBG_WATCH, "");
    return true;
}
static bool bred_cmd_dbg_add_scheme_watch(BredEditor* ed) {
    bred_minibuffer_open(ed, BRED_MINI_DBG_SCHEME_WATCH, "");
    return true;
}
static bool bred_cmd_dbg_eval(BredEditor* ed) {
    bred_minibuffer_open(ed, BRED_MINI_DBG_EVAL, "");
    return true;
}
static bool bred_cmd_dbg_toggle_sidebar(BredEditor* ed) {
    BredDbgState* dbg = bred_dbg_ensure(ed);
    if (!dbg)
        return false;
    dbg->sidebar_visible = !dbg->sidebar_visible;
    bred_editor_ensure_layout(ed);
    snprintf(ed->echo, sizeof(ed->echo), "Debugger sidebar %s", dbg->sidebar_visible ? "shown" : "hidden");
    return true;
}
static bool bred_cmd_dbg_toggle_sidebar_side(BredEditor* ed) {
    BredDbgState* dbg = bred_dbg_ensure(ed);
    if (!dbg)
        return false;
    dbg->sidebar_dock_left = !dbg->sidebar_dock_left;
    dbg->sidebar_visible   = true;
    bred_editor_ensure_layout(ed);
    snprintf(ed->echo, sizeof(ed->echo), "Debugger sidebar docked %s", dbg->sidebar_dock_left ? "left" : "right");
    return true;
}
static bool bred_cmd_dbg_toggle_toolbar(BredEditor* ed) {
    BredDbgState* dbg = bred_dbg_ensure(ed);
    if (!dbg)
        return false;
    bool currently_vis           = (!dbg->toolbar_manual_override && bred_dbg_is_active(ed)) || dbg->toolbar_visible;
    dbg->toolbar_manual_override = true;
    dbg->toolbar_visible         = !currently_vis;
    bred_editor_ensure_layout(ed);
    snprintf(ed->echo, sizeof(ed->echo), "Debugger toolbar %s", dbg->toolbar_visible ? "shown" : "hidden");
    return true;
}
static bool bred_cmd_dbg_console(BredEditor* ed) {
    return bred_dbg_open_console(ed);
}
static bool bred_cmd_dbg_output(BredEditor* ed) {
    return bred_dbg_open_output(ed);
}
static bool bred_cmd_dbg_mem_view(BredEditor* ed) {
    BredDbgState* dbg = bred_dbg_ensure(ed);
    bred_minibuffer_open(ed, BRED_MINI_DBG_MEM_ADDR, dbg ? dbg->mem.addr_expr : "");
    return true;
}
static bool bred_cmd_dbg_focus_sidebar(BredEditor* ed) {
    BredDbgState* dbg = bred_dbg_ensure(ed);
    if (!dbg)
        return false;
    dbg->sidebar_visible = true;
    dbg->sidebar_focused = true;
    bred_editor_ensure_layout(ed);
    snprintf(ed->echo, sizeof(ed->echo), "Debugger sidebar focused (ESC to return)");
    return true;
}
static bool bred_cmd_dbg_load_config(BredEditor* ed) {
    if (bred_dbg_load_project_config(ed)) {
        snprintf(ed->echo, sizeof(ed->echo), "Loaded debug config (.bred-debug.scm)");
    } else {
        snprintf(ed->echo, sizeof(ed->echo), "No .bred-debug.scm or ~/.config/bred/debug.scm found");
    }
    return true;
}
static bool bred_cmd_dbg_pair_array(BredEditor* ed) {
    bred_minibuffer_open(ed, BRED_MINI_DBG_PAIR_ARRAY, "");
    return true;
}
static bool bred_cmd_dbg_unpair_array(BredEditor* ed) {
    if (ed->dbg && ed->dbg->array_assoc_count > 0u) {
        uint32_t last_id = ed->dbg->array_assocs[ed->dbg->array_assoc_count - 1u].id;
        return bred_dbg_unpair_array(ed, last_id);
    }
    snprintf(ed->echo, sizeof(ed->echo), "No dynamic array associations");
    return false;
}
static bool bred_cmd_dbg_clear_array_pairs(BredEditor* ed) {
    bred_dbg_clear_array_pairs(ed);
    return true;
}
static bool bred_cmd_dbg_set_page_size(BredEditor* ed) {
    char init[32];
    snprintf(init, sizeof(init), "%zu", bred_dbg_page_size(ed->dbg));
    bred_minibuffer_open(ed, BRED_MINI_DBG_PAGE_SIZE, init);
    return true;
}

static void bred_register_builtins(BredEditor* ed) {
    struct Reg {
        const char*   name;
        const char*   cat;
        const char*   doc;
        BredCommandFn fn;
    };
    static const struct Reg REGS[] = {
        {"forward-char", "Navigation", "Move cursor forward one character", bred_cmd_forward_char},
        {"backward-char", "Navigation", "Move cursor backward one character", bred_cmd_backward_char},
        {"next-line", "Navigation", "Move cursor down one line", bred_cmd_next_line},
        {"previous-line", "Navigation", "Move cursor up one line", bred_cmd_previous_line},
        {"move-beginning-of-line", "Navigation", "Move cursor to start of line", bred_cmd_bol},
        {"move-end-of-line", "Navigation", "Move cursor to end of line", bred_cmd_eol},
        {"beginning-of-buffer", "Navigation", "Move cursor to start of buffer", bred_cmd_bob},
        {"end-of-buffer", "Navigation", "Move cursor to end of buffer", bred_cmd_eob},
        {"forward-word", "Navigation", "Move cursor forward one word", bred_cmd_forward_word},
        {"backward-word", "Navigation", "Move cursor backward one word", bred_cmd_backward_word},
        {"forward-sexp", "Navigation", "Move cursor forward one balanced s-expr", bred_cmd_forward_sexp},
        {"backward-sexp", "Navigation", "Move cursor backward one balanced s-expr", bred_cmd_backward_sexp},
        {"scroll-up-command", "Navigation", "Scroll viewport forward by one page", bred_cmd_scroll_up},
        {"scroll-down-command", "Navigation", "Scroll viewport backward by one page", bred_cmd_scroll_down},
        {"recenter-top-bottom", "Navigation", "Recenter viewport line (center/top/bottom)", bred_cmd_recenter},
        {"shift-forward-char", "Selection", "Move forward one char extending selection", bred_cmd_shift_forward_char},
        {"shift-backward-char",
         "Selection",
         "Move backward one char extending selection",
         bred_cmd_shift_backward_char},
        {"shift-next-line", "Selection", "Move down one line extending selection", bred_cmd_shift_next_line},
        {"shift-previous-line", "Selection", "Move up one line extending selection", bred_cmd_shift_previous_line},
        {"shift-move-bol", "Selection", "Move to start of line extending selection", bred_cmd_shift_bol},
        {"shift-move-eol", "Selection", "Move to end of line extending selection", bred_cmd_shift_eol},
        {"set-mark-command", "Selection", "Set or deactivate the region mark at point", bred_cmd_set_mark},
        {"exchange-point-and-mark",
         "Selection",
         "Swap point and mark and activate region",
         bred_cmd_exchange_point_and_mark},
        {"mark-whole-buffer", "Selection", "Select entire buffer contents", bred_cmd_mark_whole_buffer},
        {"delete-char", "Editing", "Delete character under cursor", bred_cmd_delete_char},
        {"backward-delete-char", "Editing", "Delete character before cursor", bred_cmd_backspace},
        {"kill-line", "Editing", "Kill rest of line to kill ring", bred_cmd_kill_line},
        {"kill-region", "Editing", "Cut active region into kill ring and clipboard", bred_cmd_kill_region},
        {"kill-ring-save", "Editing", "Copy active region into kill ring and clipboard", bred_cmd_kill_ring_save},
        {"kill-word", "Editing", "Kill word forward to kill ring", bred_cmd_kill_word},
        {"backward-kill-word", "Editing", "Kill word backward to kill ring", bred_cmd_backward_kill_word},
        {"kill-sexp", "Editing", "Kill balanced s-expr forward", bred_cmd_kill_sexp},
        {"yank", "Editing", "Insert most recently killed or copied text", bred_cmd_yank},
        {"yank-pop", "Editing", "Replace prior yank with older kill-ring entry", bred_cmd_yank_pop},
        {"kill-rectangle", "Editing", "Kill column rectangle between point and mark", bred_cmd_kill_rectangle},
        {"yank-rectangle", "Editing", "Insert most recently killed rectangle at point", bred_cmd_yank_rectangle},
        {"string-rectangle", "Editing", "Replace column rectangle with prompted string", bred_cmd_string_rectangle},
        {"comment-dwim", "Editing", "Toggle line or region comments for active mode", bred_cmd_comment_dwim},
        {"newline", "Editing", "Insert newline and match indentation", bred_cmd_newline},
        {"open-line", "Editing", "Insert newline after cursor without moving", bred_cmd_open_line},
        {"indent-tab", "Editing", "Indent current line or region", bred_cmd_indent_tab},
        {"indent-for-tab-command", "Editing", "Indent current line or region for mode", bred_cmd_indent_tab},
        {"dedent-line-or-region",
         "Editing",
         "Dedent current line or active region by one indent stop",
         bred_cmd_dedent_tab},
        {"dabbrev-expand", "Editing", "Expand dynamic abbreviation before point", bred_cmd_dabbrev_expand},
        {"point-to-register", "Editing", "Save current buffer position into a register", bred_cmd_point_to_register},
        {"jump-to-register", "Editing", "Jump to buffer position saved in a register", bred_cmd_jump_to_register},
        {"copy-to-register", "Editing", "Copy active region into a text register", bred_cmd_copy_to_register},
        {"insert-register", "Editing", "Insert text saved in a register at point", bred_cmd_insert_register},
        {"undo", "Editing", "Undo the previous edit step", bred_cmd_undo},
        {"redo", "Editing", "Redo the previously undone edit step", bred_cmd_redo},
        {"split-window-below", "Windows", "Split active pane top and bottom", bred_cmd_split_below},
        {"split-below", "Windows", "Alias for split-window-below", bred_cmd_split_below},
        {"split-window-right", "Windows", "Split active pane side by side", bred_cmd_split_right},
        {"split-right", "Windows", "Alias for split-window-right", bred_cmd_split_right},
        {"delete-window", "Windows", "Delete the active window pane", bred_cmd_delete_window},
        {"delete-other-windows", "Windows", "Make the active window fill the frame", bred_cmd_delete_other_windows},
        {"other-window", "Windows", "Select the next window pane", bred_cmd_other_window},
        {"enlarge-window", "Windows", "Grow active pane vertically", bred_cmd_enlarge_window},
        {"shrink-window", "Windows", "Shrink active pane vertically", bred_cmd_shrink_window_v},
        {"enlarge-window-horizontally", "Windows", "Grow active pane horizontally", bred_cmd_enlarge_window_h},
        {"shrink-window-horizontally", "Windows", "Shrink active pane horizontally", bred_cmd_shrink_window_h},
        {"balance-windows", "Windows", "Rebalance split tree ratios evenly", bred_cmd_balance_windows},
        {"swap-window", "Windows", "Swap active pane with next pane", bred_cmd_swap_window},
        {"rotate-window", "Windows", "Rotate pane assignments in split tree", bred_cmd_rotate_window},
        {"transpose-frame",
         "Windows",
         "Toggle horizontal/vertical orientation of parent split",
         bred_cmd_transpose_frame},
        {"windmove-left", "Windows", "Focus neighbor pane to the left", bred_cmd_windmove_left},
        {"windmove-right", "Windows", "Focus neighbor pane to the right", bred_cmd_windmove_right},
        {"windmove-up", "Windows", "Focus neighbor pane above", bred_cmd_windmove_up},
        {"windmove-down", "Windows", "Focus neighbor pane below", bred_cmd_windmove_down},
        {"windmove-default-keybindings",
         "Windows",
         "Toggle Shift+Arrow directional pane focus",
         bred_cmd_windmove_default_keybindings},
        {"find-file", "Buffers & Files", "Open a file into a buffer", bred_cmd_find_file},
        {"dired", "Buffers & Files", "Browse a directory in *dired* buffer", bred_cmd_dired},
        {"project-find-file", "Project & Build", "Fuzzy find a file in workspace root", bred_cmd_project_find_file},
        {"grep", "Project & Build", "Search project files into *grep* buffer", bred_cmd_grep},
        {"project-grep-regexp",
         "Project & Build",
         "Regex search project files into *grep* buffer",
         bred_cmd_grep_regexp},
        {"compile",
         "Project & Build",
         "Run compile command async into *compilation* (C-u overrides dir)",
         bred_cmd_compile},
        {"recompile",
         "Project & Build",
         "Re-run last compile command in saved directory without prompting",
         bred_cmd_recompile},
        {"compile-kill",
         "Project & Build",
         "Interrupt and kill running *compilation* process group",
         bred_cmd_compile_kill},
        {"make-run", "Project & Build", "Pick and run a Makefile target as a task", bred_cmd_make_run},
        {"make-run-phony", "Project & Build", "Pick and run a .PHONY Makefile target", bred_cmd_make_run_phony},
        {"make-run-non-phony",
         "Project & Build",
         "Pick and run a non-phony (file) Makefile target",
         bred_cmd_make_run_non_phony},
        {"make-set-compile",
         "Project & Build",
         "Pick a Makefile target as the active compile command",
         bred_cmd_make_set_compile},
        {"make-set-var",
         "Project & Build",
         "Set or unset a Make variable override (VAR=value or VAR=)",
         bred_cmd_make_set_var},
        {"make-clear-vars", "Project & Build", "Clear all Make variable overrides", bred_cmd_make_clear_vars},
        {"make-list-vars", "Project & Build", "List configured Make variable overrides", bred_cmd_make_list_vars},
        {"project-set-transient-dir",
         "Project & Build",
         "Set soft transient project directory for buffers",
         bred_cmd_project_set_transient_dir},
        {"project-clear-transient-dir",
         "Project & Build",
         "Clear soft transient project directory",
         bred_cmd_project_clear_transient_dir},
        {"shell", "Project & Build", "Open interactive non-blocking *shell* buffer", bred_cmd_shell},
        {"term", "Project & Build", "Open embedded GPU VT100/xterm *terminal* buffer", bred_cmd_term},
        {"ansi-term", "Project & Build", "Open embedded GPU VT100/xterm *terminal* buffer", bred_cmd_term},
        {"async-shell-command",
         "Project & Build",
         "Run async command streaming into *async-shell*",
         bred_cmd_async_shell},
        {"shell-interrupt",
         "Project & Build",
         "Send SIGINT to running *shell* process group",
         bred_cmd_shell_interrupt},
        {"next-error", "Project & Build", "Jump to next *grep* or *compilation* match", bred_cmd_next_error},
        {"next-error-in-file",
         "Project & Build",
         "Jump to next diagnostic in active file",
         bred_cmd_next_error_in_file},
        {"previous-error", "Project & Build", "Jump to previous diagnostic", bred_cmd_previous_error},
        {"xref-find-definitions",
         "Navigation",
         "Find symbol definitions across workspace",
         bred_cmd_xref_find_definitions},
        {"xref-pop-marker-stack", "Navigation", "Return to prior xref marker location", bred_cmd_xref_pop_marker},
        {"imenu", "Navigation", "Jump to symbol definition in current buffer", bred_cmd_imenu},
        {"occur", "Search", "List matching lines from buffer into *occur*", bred_cmd_occur},
        {"universal-argument", "Macros", "Set numeric prefix count for next command", bred_cmd_universal_argument},
        {"kmacro-start-macro", "Macros", "Start recording keyboard macro events", bred_cmd_kmacro_start},
        {"kmacro-end-macro", "Macros", "Stop recording keyboard macro", bred_cmd_kmacro_end},
        {"kmacro-end-and-call-macro",
         "Macros",
         "End recording if active and replay keyboard macro",
         bred_cmd_kmacro_end_and_call},
        {"switch-to-buffer", "Buffers & Files", "Switch to or create a named buffer", bred_cmd_switch_buffer},
        {"next-tab", "Buffers & Files", "Cycle forward to the next buffer tab", bred_cmd_next_tab},
        {"previous-tab", "Buffers & Files", "Cycle backward to the previous buffer tab", bred_cmd_previous_tab},
        {"close-tab", "Buffers & Files", "Close the active buffer tab", bred_cmd_close_tab},
        {"toggle-tab-bar", "Buffers & Files", "Show or hide the multi-buffer tab bar", bred_cmd_toggle_tab_bar},
        {"kill-buffer", "Buffers & Files", "Close a buffer by name", bred_cmd_kill_buffer},
        {"list-buffers", "Buffers & Files", "List all open buffers in *buffers*", bred_cmd_list_buffers},
        {"save-buffer", "Buffers & Files", "Save active buffer to disk", bred_cmd_save_buffer},
        {"write-file", "Buffers & Files", "Save active buffer to a new file path", bred_cmd_write_file},
        {"revert-buffer", "Buffers & Files", "Reload active buffer from disk", bred_cmd_revert_buffer},
        {"read-only-mode", "Buffers & Files", "Toggle read-only protection on active buffer", bred_cmd_read_only_mode},
        {"save-buffers-kill-terminal",
         "Buffers & Files",
         "Exit Bred editor (prompt if unsaved)",
         bred_cmd_quit_editor},
        {"quit-window", "Buffers & Files", "Close read-only help or list buffer", bred_cmd_quit_window},
        {"eval-last-sexp", "Scheme", "Evaluate s-expression before point", bred_cmd_eval_last_sexp},
        {"eval-expression",
         "Scheme",
         "Evaluate a Scheme expression read from the minibuffer",
         bred_cmd_eval_expression},
        {"eval-buffer", "Scheme", "Evaluate entire active buffer as Scheme", bred_cmd_eval_buffer},
        {"execute-extended-command", "Scheme", "Run a named command via minibuffer", bred_cmd_mx},
        {"load-file", "Scheme", "Load and evaluate a Scheme file from disk", bred_cmd_load_file},
        {"reload-init", "Scheme", "Reload Bred Scheme runtime and user init", bred_cmd_reload_init},
        {"list-extensions", "Scheme", "List extensions and what each one registered", bred_cmd_list_extensions},
        {"load-extension", "Scheme", "Load an extension by name or path", bred_cmd_load_extension},
        {"reload-extension", "Scheme", "Reload an extension from disk", bred_cmd_reload_extension},
        {"unload-extension", "Scheme", "Remove everything an extension registered", bred_cmd_unload_extension},
        {"repl", "Scheme", "Open interactive *repl* Scheme buffer", bred_cmd_repl},
        {"scheme-repl", "Scheme", "Open interactive *scheme-repl* Scheme buffer", bred_cmd_scheme_repl},
        {"isearch-forward", "Search", "Incremental search forward from point", bred_cmd_isearch_forward},
        {"isearch-backward", "Search", "Incremental search backward from point", bred_cmd_isearch_backward},
        {"isearch-forward-regexp",
         "Search",
         "Incremental regex search forward from point",
         bred_cmd_isearch_forward_regexp},
        {"isearch-backward-regexp",
         "Search",
         "Incremental regex search backward from point",
         bred_cmd_isearch_backward_regexp},
        {"query-replace", "Search", "Interactively search and replace text", bred_cmd_query_replace},
        {"query-replace-regexp",
         "Search",
         "Interactively regex search and replace with captures",
         bred_cmd_query_replace_regexp},
        {"goto-line", "Search", "Jump cursor to 1-based line number", bred_cmd_goto_line},
        {"help-menu", "Help", "Open categorized Bred quick-reference help", bred_cmd_help_menu},
        {"describe-bindings", "Help", "List all active keybindings and docstrings", bred_cmd_describe_bindings},
        {"describe-key", "Help", "Inspect the command bound to next key chord", bred_cmd_describe_key},
        {"describe-command", "Help", "Show docstring and bindings for a command", bred_cmd_describe_command},
        {"apropos-command", "Help", "Search commands matching a substring", bred_cmd_apropos},
        {"theme-toggle", "Help", "Toggle between dark and light UI themes", bred_cmd_theme_toggle},
        {"text-scale-increase", "Help", "Increase editor font zoom scale", bred_cmd_text_scale_increase},
        {"text-scale-decrease", "Help", "Decrease editor font zoom scale", bred_cmd_text_scale_decrease},
        {"text-scale-reset", "Help", "Reset editor font zoom scale to 2.0x", bred_cmd_text_scale_reset},
        {"toggle-word-wrap", "Help", "Toggle line soft-wrapping in panes", bred_cmd_toggle_word_wrap},
        {"show-paren-mode", "Modes", "Toggle matching parenthesis highlighting", bred_cmd_show_paren_mode},
        {"scheme-mode", "Modes", "Enable Scheme major mode", bred_cmd_mode_scheme},
        {"c-mode", "Modes", "Enable C/C23 major mode", bred_cmd_mode_c},
        {"daybreak-mode", "Modes", "Enable Daybreak major mode", bred_cmd_mode_daybreak},
        {"dron-mode", "Modes", "Enable DRON major mode", bred_cmd_mode_dron},
        {"markdown-mode", "Modes", "Enable Markdown major mode", bred_cmd_mode_markdown},
        {"bazel-mode", "Modes", "Enable Bazel/Starlark major mode", bred_cmd_mode_bazel},
        {"clojure-mode", "Modes", "Enable Clojure/EDN major mode", bred_cmd_mode_clojure},
        {"rust-mode", "Modes", "Enable Rust major mode", bred_cmd_mode_rust},
        {"go-mode", "Modes", "Enable Go major mode", bred_cmd_mode_go},
        {"typescript-mode", "Modes", "Enable TypeScript major mode", bred_cmd_mode_typescript},
        {"javascript-mode", "Modes", "Enable JavaScript major mode", bred_cmd_mode_javascript},
        {"html-mode", "Modes", "Enable HTML/XML/SVG major mode", bred_cmd_mode_html},
        {"css-mode", "Modes", "Enable CSS/SCSS major mode", bred_cmd_mode_css},
        {"json-mode", "Modes", "Enable JSON/JSONL/JSONC major mode", bred_cmd_mode_json},
        {"yaml-mode", "Modes", "Enable YAML major mode", bred_cmd_mode_yaml},
        {"toml-mode", "Modes", "Enable TOML major mode", bred_cmd_mode_toml},
        {"sh-mode", "Modes", "Enable Shell major mode", bred_cmd_mode_shell},
        {"makefile-mode", "Modes", "Enable Makefile major mode", bred_cmd_mode_makefile},
        {"fundamental-mode", "Modes", "Enable plain Fundamental mode", bred_cmd_mode_fundamental},
        {"dbg-start", "Debugger", "Launch debugger target via minibuffer", bred_cmd_dbg_start},
        {"dbg-attach", "Debugger", "Attach debugger to running PID", bred_cmd_dbg_attach},
        {"dbg-continue", "Debugger", "Continue, pause, or launch debug session", bred_cmd_dbg_continue},
        {"dbg-pause", "Debugger", "Interrupt running debug target", bred_cmd_dbg_pause},
        {"dbg-step-over", "Debugger", "Step over current source line", bred_cmd_dbg_step_over},
        {"dbg-step-into", "Debugger", "Step into function call", bred_cmd_dbg_step_into},
        {"dbg-step-out", "Debugger", "Step out of current function", bred_cmd_dbg_step_out},
        {"dbg-restart", "Debugger", "Restart current debug session", bred_cmd_dbg_restart},
        {"dbg-stop", "Debugger", "Stop and disconnect debug session", bred_cmd_dbg_stop},
        {"dbg-toggle-breakpoint", "Debugger", "Toggle breakpoint at current line", bred_cmd_dbg_toggle_bp},
        {"dbg-bp-condition", "Debugger", "Edit condition (prefix scm:) on breakpoint", bred_cmd_dbg_bp_condition},
        {"dbg-add-watch", "Debugger", "Add native debugger watch expression", bred_cmd_dbg_add_watch},
        {"dbg-add-scheme-watch", "Debugger", "Add live Scheme watch expression", bred_cmd_dbg_add_scheme_watch},
        {"dbg-eval", "Debugger", "Evaluate native or Scheme expression", bred_cmd_dbg_eval},
        {"dbg-toggle-sidebar", "Debugger", "Show or hide debugger inspector sidebar", bred_cmd_dbg_toggle_sidebar},
        {"dbg-toggle-sidebar-side", "Debugger", "Toggle sidebar dock left or right", bred_cmd_dbg_toggle_sidebar_side},
        {"dbg-toggle-toolbar", "Debugger", "Show or hide debug control toolbar", bred_cmd_dbg_toggle_toolbar},
        {"dbg-console", "Debugger", "Open interactive *dbg-console* buffer", bred_cmd_dbg_console},
        {"dbg-output", "Debugger", "Open target *dbg-output* buffer", bred_cmd_dbg_output},
        {"dbg-mem-view", "Debugger", "Inspect target memory at address", bred_cmd_dbg_mem_view},
        {"dbg-focus-sidebar", "Debugger", "Show and focus debugger sidebar", bred_cmd_dbg_focus_sidebar},
        {"dbg-load-config", "Debugger", "Load .bred-debug.scm launch config", bred_cmd_dbg_load_config},
        {"dbg-pair-array",
         "Debugger",
         "Associate pointer and integer length as dynamic array",
         bred_cmd_dbg_pair_array},
        {"dbg-unpair-array", "Debugger", "Remove last dynamic array association", bred_cmd_dbg_unpair_array},
        {"dbg-clear-array-pairs", "Debugger", "Clear all dynamic array associations", bred_cmd_dbg_clear_array_pairs},
        {"dbg-set-page-size", "Debugger", "Set array pagination page size (4-256)", bred_cmd_dbg_set_page_size},
        {"bagit", "Git", "Open interactive *bagit* status buffer (Magit-style)", bred_cmd_bagit_status},
        {"bagit-status", "Git", "Open interactive *bagit* status buffer (Magit-style)", bred_cmd_bagit_status},
        {"bagit-refresh", "Git", "Refresh *bagit* status buffer", bred_cmd_bagit_refresh},
        {"bagit-log", "Git", "Show Git log in *bagit-log*", bred_cmd_bagit_log},
        {"bagit-diff", "Git", "Show unstaged Git diff in *bagit-diff*", bred_cmd_bagit_diff},
        {"bagit-process", "Git", "Open *bagit-process* command log buffer", bred_cmd_bagit_process},
        {"bible", "Bible", "Open interactive USFM Bible reader (*bible:bsb*)", bred_cmd_bible},
        {"bible-goto", "Bible", "Jump to a Bible reference (e.g. Gen 1, Psalm 23:1-6)", bred_cmd_bible_goto},
        {"bible-translation", "Bible", "Switch active Bible pane translation", bred_cmd_bible_translation},
        {"bible-add-translation",
         "Bible",
         "Open a side-by-side Bible translation pane",
         bred_cmd_bible_add_translation},
        {"bible-link", "Bible", "Assign active Bible pane to a link group (A-Z)", bred_cmd_bible_link},
        {"bible-unlink", "Bible", "Unlink active Bible pane for independent browsing", bred_cmd_bible_unlink},
        {"bible-download", "Bible", "Download a catalog Bible translation (prompts first)", bred_cmd_bible_download},
        {"bible-search", "Bible", "Full-text search the active Bible translation", bred_cmd_bible_search},
        {"bible-load-local",
         "Bible",
         "Load a local USFM directory, .zip archive, or VPL file",
         bred_cmd_bible_load_local},
        {"keyboard-quit", "Help", "Cancel current prefix or minibuffer action", bred_cmd_keyboard_quit},
    };
    for (size_t i = 0; i < sizeof(REGS) / sizeof(REGS[0]); ++i) {
        bred_cmd_register(&ed->cmds, &ed->cmd_count, &ed->cmd_cap, REGS[i].name, REGS[i].cat, REGS[i].doc, REGS[i].fn);
    }

    /* Commands that may wait for user input; keep in sync with REGS. */
    static const struct {
        const char* name;
        const char* labels; /* BredCommand.prompt_labels */
    } PROMPTS[] = {
        {"string-rectangle", "Text"},
        {"point-to-register", "Register (one character)"},
        {"jump-to-register", "Register (one character)"},
        {"copy-to-register", "Register (one character)"},
        {"insert-register", "Register (one character)"},
        {"find-file", "Find file"},
        {"dired", "Directory"},
        {"project-find-file", "Project file (fuzzy)"},
        {"grep", "Search text"},
        {"project-grep-regexp", "Search regexp"},
        {"compile", "Directory (only with a prefix argument)|Shell command|Save modified buffers? (y/n, only if any)"},
        {"recompile", "Shell command (only without a previous one)|Save modified buffers? (y/n, only if any)"},
        {"make-run", "Make target (fuzzy)"},
        {"make-run-phony", "Make target (fuzzy)"},
        {"make-run-non-phony", "Make target (fuzzy)"},
        {"make-set-compile", "Make target (fuzzy)"},
        {"make-set-var", "VAR=value"},
        {"project-set-transient-dir", "Directory"},
        {"async-shell-command", "Shell command"},
        {"xref-find-definitions", "Definition (fuzzy, only if several match)"},
        {"imenu", "Symbol (fuzzy)"},
        {"occur", "Search text"},
        {"switch-to-buffer", "Buffer name"},
        {"close-tab", "Discard changes? (y/n, only if modified)"},
        {"kill-buffer", "Buffer name (empty for the current one)|Discard changes? (y/n, only if modified)"},
        {"save-buffer", "File path (only if the buffer has none)"},
        {"write-file", "File path"},
        {"save-buffers-kill-terminal", "Exit anyway? (y/n, only with modified buffers)"},
        {"execute-extended-command", "Command name"},
        {"eval-expression", "Scheme expression"},
        {"load-file", "Scheme file path"},
        {"load-extension", "Extension name, .scm file, or directory"},
        {"reload-extension", "Extension name"},
        {"unload-extension", "Extension name"},
        {"isearch-forward", "Search text"},
        {"isearch-backward", "Search text"},
        {"isearch-forward-regexp", "Search regexp"},
        {"isearch-backward-regexp", "Search regexp"},
        {"query-replace", "Search text|Replacement|Action per match (y/n/!/q)"},
        {"query-replace-regexp", "Search regexp|Replacement|Action per match (y/n/!/q)"},
        {"goto-line", "Line number"},
        {"describe-key", "Key chord, such as C-x C-f"},
        {"describe-command", "Command name"},
        {"apropos-command", "Search text"},
        {"dbg-start", "Program with arguments, or a saved target"},
        {"dbg-attach", "Process id"},
        {"dbg-continue", "Program with arguments, or a saved target (only without a session)"},
        {"dbg-bp-condition", "Condition (prefix scm: for Scheme)"},
        {"dbg-add-watch", "Native expression"},
        {"dbg-add-scheme-watch", "Scheme expression"},
        {"dbg-eval", "Expression (prefix scm: for Scheme)"},
        {"dbg-mem-view", "Address expression"},
        {"dbg-pair-array", "Pointer and length expressions"},
        {"dbg-set-page-size", "Array page size (4-256)"},
        {"bible", "Download the translation? (y/n, only if missing)"},
        {"bible-goto", "Reference"},
        {"bible-translation", "Translation"},
        {"bible-add-translation", "Translation"},
        {"bible-link", "Pane link"},
        {"bible-download", "Translation|Download it? (y/n)"},
        {"bible-search", "Search text"},
        {"bible-load-local", "File or directory path"},
    };
    for (size_t p = 0; p < sizeof(PROMPTS) / sizeof(PROMPTS[0]); ++p) {
        for (size_t i = 0; i < ed->cmd_count; ++i) {
            if (strcmp(ed->cmds[i].name, PROMPTS[p].name) == 0)
                bred_cmd_set_prompts(&ed->cmds[i], true, PROMPTS[p].labels);
        }
    }
}

static void bred_register_default_bindings(BredEditor* ed) {
    struct Bind {
        const char* spec;
        const char* cmd;
    };
    static const struct Bind BINDS[] = {
        {"C-f", "forward-char"},
        {"C-b", "backward-char"},
        {"C-n", "next-line"},
        {"C-p", "previous-line"},
        {"C-a", "move-beginning-of-line"},
        {"C-e", "move-end-of-line"},
        {"M-<", "beginning-of-buffer"},
        {"M->", "end-of-buffer"},
        {"M-f", "forward-word"},
        {"M-b", "backward-word"},
        {"C-M-f", "forward-sexp"},
        {"C-M-b", "backward-sexp"},
        {"C-v", "scroll-up-command"},
        {"PgDn", "scroll-up-command"},
        {"M-v", "scroll-down-command"},
        {"PgUp", "scroll-down-command"},
        {"C-l", "recenter-top-bottom"},
        {"Right", "forward-char"},
        {"Left", "backward-char"},
        {"Down", "next-line"},
        {"Up", "previous-line"},
        {"Home", "move-beginning-of-line"},
        {"End", "move-end-of-line"},
        {"Cmd-Left", "move-beginning-of-line"},
        {"Cmd-Right", "move-end-of-line"},
        {"Cmd-Up", "beginning-of-buffer"},
        {"Cmd-Down", "end-of-buffer"},
        {"S-Right", "shift-forward-char"},
        {"S-Left", "shift-backward-char"},
        {"S-Down", "shift-next-line"},
        {"S-Up", "shift-previous-line"},
        {"S-Home", "shift-move-bol"},
        {"S-End", "shift-move-eol"},
        {"C-SPC", "set-mark-command"},
        {"C-x C-x", "exchange-point-and-mark"},
        {"C-x h", "mark-whole-buffer"},
        {"Cmd-a", "mark-whole-buffer"},
        {"C-w", "kill-region"},
        {"Cmd-x", "kill-region"},
        {"M-w", "kill-ring-save"},
        {"Cmd-c", "kill-ring-save"},
        {"C-S-c", "kill-ring-save"},
        {"C-d", "delete-char"},
        {"Delete", "delete-char"},
        {"Backspace", "backward-delete-char"},
        {"M-d", "kill-word"},
        {"M-Backspace", "backward-kill-word"},
        {"C-M-k", "kill-sexp"},
        {"C-k", "kill-line"},
        {"C-y", "yank"},
        {"Cmd-v", "yank"},
        {"C-S-v", "yank"},
        {"M-y", "yank-pop"},
        {"M-;", "comment-dwim"},
        {"RET", "newline"},
        {"C-o", "open-line"},
        {"TAB", "indent-for-tab-command"},
        {"S-TAB", "dedent-line-or-region"},
        {"M-/", "dabbrev-expand"},
        {"M-.", "xref-find-definitions"},
        {"M-,", "xref-pop-marker-stack"},
        {"C-c i", "imenu"},
        {"M-n", "next-error-in-file"},
        {"M-p", "previous-error"},
        {"M-s o", "occur"},
        {"C-x r SPC", "point-to-register"},
        {"C-x r j", "jump-to-register"},
        {"C-x r s", "copy-to-register"},
        {"C-x r i", "insert-register"},
        {"C-/", "undo"},
        {"C-_", "undo"},
        {"Cmd-z", "undo"},
        {"C-?", "redo"},
        {"M-_", "redo"},
        {"Cmd-S-z", "redo"},
        {"Cmd-y", "redo"},
        {"C-g", "keyboard-quit"},
        {"C-s", "isearch-forward"},
        {"Cmd-f", "isearch-forward"},
        {"C-r", "isearch-backward"},
        {"C-M-s", "isearch-forward-regexp"},
        {"C-M-r", "isearch-backward-regexp"},
        {"M-%", "query-replace"},
        {"C-M-%", "query-replace-regexp"},
        {"M-&", "async-shell-command"},
        {"C-c C-c", "shell-interrupt"},
        {"C-c C-k", "compile-kill"},
        {"C-c c", "recompile"},
        {"C-c C", "compile"},
        {"C-c m r", "make-run"},
        {"C-c m c", "make-set-compile"},
        {"C-c m v", "make-set-var"},
        {"C-c t", "term"},
        {"M-g g", "goto-line"},
        {"M-x", "execute-extended-command"},
        {"C-x C-e", "eval-last-sexp"},
        {"M-:", "eval-expression"},
        {"C-x C-s", "save-buffer"},
        {"Cmd-s", "save-buffer"},
        {"C-x C-w", "write-file"},
        {"C-x C-q", "read-only-mode"},
        {"C-x C-c", "save-buffers-kill-terminal"},
        {"Cmd-q", "save-buffers-kill-terminal"},
        {"C-x C-f", "find-file"},
        {"Cmd-o", "find-file"},
        {"C-x d", "dired"},
        {"C-x g", "bagit-status"},
        {"C-x p f", "project-find-file"},
        {"C-x p g", "project-grep-regexp"},
        {"Cmd-p", "project-find-file"},
        {"C-x `", "next-error"},
        {"C-u", "universal-argument"},
        {"C-x (", "kmacro-start-macro"},
        {"C-x )", "kmacro-end-macro"},
        {"C-x e", "kmacro-end-and-call-macro"},
        {"C-x r k", "kill-rectangle"},
        {"C-x r y", "yank-rectangle"},
        {"C-x r t", "string-rectangle"},
        {"C-x C-b", "list-buffers"},
        {"C-x b", "switch-to-buffer"},
        {"C-Tab", "next-tab"},
        {"C-S-Tab", "previous-tab"},
        {"C-x k", "kill-buffer"},
        {"Cmd-w", "close-tab"},
        {"C-x 0", "delete-window"},
        {"C-x 1", "delete-other-windows"},
        {"C-x 2", "split-window-below"},
        {"C-x 3", "split-window-right"},
        {"C-x o", "other-window"},
        {"C-x ^", "enlarge-window"},
        {"C-x -", "shrink-window"},
        {"C-x }", "enlarge-window-horizontally"},
        {"C-x {", "shrink-window-horizontally"},
        {"C-x +", "balance-windows"},
        {"C-x x s", "swap-window"},
        {"C-x x r", "rotate-window"},
        {"C-x x t", "transpose-frame"},
        {"C-x Left", "windmove-left"},
        {"C-x Right", "windmove-right"},
        {"C-x Up", "windmove-up"},
        {"C-x Down", "windmove-down"},
        {"M-S-Left", "windmove-left"},
        {"M-S-Right", "windmove-right"},
        {"M-S-Up", "windmove-up"},
        {"M-S-Down", "windmove-down"},
        {"C-x C-+", "text-scale-increase"},
        {"C-x C-=", "text-scale-increase"},
        {"C-x C--", "text-scale-decrease"},
        {"C-x C-0", "text-scale-reset"},
        {"Cmd-+", "text-scale-increase"},
        {"Cmd-=", "text-scale-increase"},
        {"Cmd--", "text-scale-decrease"},
        {"Cmd-_", "text-scale-decrease"},
        {"Cmd-0", "text-scale-reset"},
        {"C-+", "text-scale-increase"},
        {"C-=", "text-scale-increase"},
        {"C--", "text-scale-decrease"},
        {"C-0", "text-scale-reset"},
        {"C-h ?", "help-menu"},
        {"C-h h", "help-menu"},
        {"F1", "help-menu"},
        {"C-h b", "describe-bindings"},
        {"C-h k", "describe-key"},
        {"C-h f", "describe-command"},
        {"C-h a", "apropos-command"},
        {"F5", "dbg-continue"},
        {"S-F5", "dbg-stop"},
        {"C-S-F5", "dbg-restart"},
        {"F6", "dbg-pause"},
        {"F7", "recompile"},
        {"S-F7", "compile"},
        {"F9", "dbg-toggle-breakpoint"},
        {"F10", "dbg-step-over"},
        {"F11", "dbg-step-into"},
        {"S-F11", "dbg-step-out"},
        {"C-c d s", "dbg-start"},
        {"C-c d a", "dbg-attach"},
        {"C-c d c", "dbg-continue"},
        {"C-c d p", "dbg-pause"},
        {"C-c d n", "dbg-step-over"},
        {"C-c d i", "dbg-step-into"},
        {"C-c d o", "dbg-step-out"},
        {"C-c d r", "dbg-restart"},
        {"C-c d k", "dbg-stop"},
        {"C-c d b", "dbg-toggle-breakpoint"},
        {"C-c d B", "dbg-bp-condition"},
        {"C-c d w", "dbg-add-watch"},
        {"C-c d W", "dbg-add-scheme-watch"},
        {"C-c d e", "dbg-eval"},
        {"C-c d v", "dbg-toggle-sidebar"},
        {"C-c d t", "dbg-toggle-toolbar"},
        {"C-c d g", "dbg-console"},
    };
    for (size_t i = 0; i < sizeof(BINDS) / sizeof(BINDS[0]); ++i) {
        bred_keymap_bind_str(&ed->binds, &ed->bind_count, &ed->bind_cap, BINDS[i].spec, BINDS[i].cmd);
    }
}

bool bred_editor_init_with_options(BredEditor* ed, KmEngine* engine, const BredInitOptions* opts) {
    if (!ed || !engine)
        return false;
    memset(ed, 0, sizeof(*ed));
    ed->engine            = engine;
    ed->dark_theme        = true;
    ed->show_paren_mode   = true;
    ed->show_tab_bar      = true;
    ed->tab_bar_hover_idx = BRED_INVALID_IDX;
    ed->font_scale        = 2.0f;
    ed->next_pane_id      = 1;
    ed->repl_hist_pos     = -1;
    ed->custom_dark       = bred_theme_default(true);
    ed->custom_light      = bred_theme_default(false);
    ed->has_custom_theme  = true;
    if (opts) {
        ed->no_user_init = opts->no_init;
        if (opts->init_file && opts->init_file[0])
            snprintf(ed->user_init_path, sizeof(ed->user_init_path), "%.511s", opts->init_file);
    }

    if (!bred_modes_init(&ed->modes) || bred_add_buffer(ed, "*scratch*") == BRED_INVALID_IDX ||
        bred_add_buffer(ed, "*messages*") == BRED_INVALID_IDX) {
        bred_editor_free(ed);
        return false;
    }
    bred_buffer_set_text(&ed->buffers[1], "; *messages* - live summa/scheme evaluation log");
    ed->buffers[1].read_only = true;

    if (!bred_panes_ensure_cap(ed, 4u)) {
        bred_editor_free(ed);
        return false;
    }
    size_t root_id = ed->next_pane_id++;
    ed->panes[0]   = (BredPane){
        .id                    = root_id,
        .buffer_idx            = 0,
        .cursor_line           = ed->buffers[0].cursor_line,
        .cursor_col            = ed->buffers[0].cursor_col,
        .goal_col              = ed->buffers[0].cursor_col,
        .ensure_cursor_visible = true,
    };
    ed->pane_count  = 1;
    ed->active_pane = 0;
    ed->split_root  = bred_split_make_leaf(root_id);
    if (!ed->split_root) {
        bred_editor_free(ed);
        return false;
    }
    ed->synced_buf_idx     = 0;
    ed->synced_cursor_line = ed->panes[0].cursor_line;
    ed->synced_cursor_col  = ed->panes[0].cursor_col;
    bred_editor_ensure_layout(ed);

    bred_register_builtins(ed);
    bred_register_default_bindings(ed);

    ed->scheme = km_cartridge_create(engine);
    if (!ed->scheme) {
        bred_editor_free(ed);
        return false;
    }
    bred_scheme_attach(ed);
    snprintf(ed->echo, sizeof(ed->echo), "Bred ready | C-h ? help | C-x C-e eval | C-x 2/3 split | M-x cmd");

    bred_scheme_load_runtime(ed, opts ? opts->lisp_dir : nullptr);
    bred_sync_active_pane_from_buf(ed);
    bred_scheme_reset_pending_hooks(ed);
    return true;
}

bool bred_editor_init(BredEditor* ed, KmEngine* engine) {
    return bred_editor_init_with_options(ed, engine, nullptr);
}

bool bred_editor_load_font(BredEditor* ed, KmEngine* engine, const char* ttf_path, float pixel_height) {
    if (!ed || !engine || !ttf_path || !ttf_path[0] || pixel_height <= 1.0f)
        return false;
    KmFontId fid = km_font_load_ttf_file(&engine->fonts, &engine->textures, ttf_path, pixel_height);
    if (fid == 0)
        return false;
    if (ed->font_id != 0) {
        km_font_destroy(&engine->fonts, &engine->textures, ed->font_id);
    }
    ed->font_id        = fid;
    ed->font_size      = pixel_height;
    ed->base_font_size = pixel_height;
    ed->font_scale     = 2.0f;
    if (ttf_path != ed->font_path) {
        snprintf(ed->font_path, sizeof(ed->font_path), "%.511s", ttf_path);
    }
    bred_editor_ensure_layout(ed);
    return true;
}

void bred_editor_free(BredEditor* ed) {
    if (!ed)
        return;
    /* First, while everything a hook might use still exists. */
    ed->hook_report[0] = '\0';
    bred_scheme_run_hooks(ed, BRED_HOOK_EXIT, BRED_INVALID_IDX, 0u, nullptr);
    if (ed->hook_report[0]) /* the echo area will not be drawn again */
        fprintf(stderr, "bred: %s\n", ed->hook_report);
    bred_timer_list_free(ed->timers);
    ed->timers = nullptr;
    bred_popup_close(ed);
    bred_process_free(ed);
    bred_shell_free(ed);
    bred_dbg_free(ed);
    bred_bagit_free(ed);
    bred_bible_free(ed);
    bred_ext_free(ed);
    for (size_t i = 0; i < ed->buffer_count; ++i) {
        bred_buffer_free(&ed->buffers[i]);
    }
    free(ed->buffers);
    bred_split_free(ed->split_root);
    free(ed->panes);
    for (size_t i = 0; i < BRED_KILL_RING_CAP; ++i) {
        free(ed->kill_ring[i]);
    }
    free(ed->last_clipboard_pushed);
    bred_cmds_free(ed->cmds, ed->cmd_count);
    free(ed->binds);
    bred_modes_free(&ed->modes);
    bred_faces_free(&ed->faces);
    bred_minibuffer_free(ed);
    bred_project_free(ed);
    bred_xref_free(ed);
    bred_ergo_free(ed);
    bred_macro_free(ed);
    bred_scheme_free(ed);
    if (ed->font_id != 0 && ed->engine) {
        km_font_destroy(&ed->engine->fonts, &ed->engine->textures, ed->font_id);
    }
    if (ed->scheme)
        km_cartridge_destroy(ed->scheme);
    memset(ed, 0, sizeof(*ed));
}

size_t bred_editor_find_buffer(const BredEditor* ed, const char* name) {
    if (!ed || !name || !*name)
        return BRED_INVALID_IDX;
    for (size_t i = 0; i < ed->buffer_count; ++i) {
        if (strcmp(ed->buffers[i].name, name) == 0)
            return i;
    }
    return BRED_INVALID_IDX;
}

size_t bred_editor_find_or_create_buffer(BredEditor* ed, const char* name) {
    if (!ed || !name || !*name)
        return BRED_INVALID_IDX;
    size_t existing = bred_editor_find_buffer(ed, name);
    if (existing != BRED_INVALID_IDX)
        return existing;
    const size_t idx = bred_add_buffer(ed, name);
    if (idx == BRED_INVALID_IDX)
        return BRED_INVALID_IDX;
    if (ed->transient_project_dir[0] != '\0' && name[0] != '*') {
        snprintf(
            ed->buffers[idx].project_dir, sizeof(ed->buffers[idx].project_dir), "%.511s", ed->transient_project_dir);
    }
    const uint64_t id = ed->buffers[idx].id;
    bred_editor_enter_mode(ed, id);
    return bred_editor_buffer_index(ed, id);
}

size_t bred_editor_open_file(BredEditor* ed, const char* path) {
    if (!ed || !path || !*path)
        return BRED_INVALID_IDX;
    struct stat st = {};
    if (stat(path, &st) == 0 && S_ISDIR(st.st_mode))
        return bred_dired_open(ed, path);
    for (size_t i = 0; i < ed->buffer_count; ++i) {
        if (strcmp(ed->buffers[i].path, path) == 0) {
            if (ed->buffers[i].project_dir[0] == '\0') {
                bred_project_on_buffer_opened(ed, &ed->buffers[i]);
            }
            bred_editor_switch_to_buffer_idx(ed, i);
            return i;
        }
    }
    const char*  slash = strrchr(path, '/');
    const char*  name  = slash ? slash + 1 : path;
    const size_t idx   = bred_add_buffer(ed, name);
    if (idx == BRED_INVALID_IDX)
        return BRED_INVALID_IDX;
    const uint64_t id = ed->buffers[idx].id;
    if (!bred_buffer_load_file(&ed->buffers[idx], path)) {
        snprintf(ed->buffers[idx].path, sizeof(ed->buffers[idx].path), "%.511s", path);
        ed->buffers[idx].mode =
            bred_modes_detect(&ed->modes, ed->buffers[idx].name, ed->buffers[idx].path, nullptr, 0u);
        snprintf(ed->echo, sizeof(ed->echo), "(New file) %.200s", path);
    } else {
        snprintf(ed->echo, sizeof(ed->echo), "Opened %.200s", path);
    }
    ed->buffers[idx].change = (BredChange){0}; /* loading is not an edit */
    bred_project_on_buffer_opened(ed, &ed->buffers[idx]);
    bred_editor_switch_to_buffer_idx(ed, idx);
    bred_editor_enter_mode(ed, id);
    bred_run_buffer_id_hook(ed, BRED_HOOK_FIND_FILE, id);
    bred_run_buffer_id_hook(ed, BRED_HOOK_MODE, id);
    return bred_editor_buffer_index(ed, id);
}

BredBuffer* bred_editor_active_buffer(BredEditor* ed) {
    if (!ed || ed->buffer_count == 0)
        return nullptr;
    BredPane* ap  = bred_editor_active_pane(ed);
    size_t    idx = (ap && ap->buffer_idx < ed->buffer_count) ? ap->buffer_idx : 0;
    return &ed->buffers[idx];
}

size_t bred_editor_active_buffer_idx(BredEditor* ed) {
    const BredBuffer* buf = bred_editor_active_buffer(ed);
    return buf ? (size_t)(buf - ed->buffers) : BRED_INVALID_IDX;
}

void bred_editor_log(BredEditor* ed, const char* msg) {
    const size_t idx = bred_editor_find_buffer(ed, "*messages*"); /* killing a buffer can move it */
    if (!msg || idx == BRED_INVALID_IDX)
        return;
    BredBuffer* m   = &ed->buffers[idx];
    bool        was = m->read_only;
    /* Not reported as a change, or a change hook that logs would keep itself running. */
    const BredChange change = m->change;
    m->read_only            = false;
    bred_buffer_move_eob(m);
    bred_buffer_insert_char(m, '\n', false);
    bred_buffer_insert_text(m, msg, strlen(msg), false);
    m->dirty     = false;
    m->read_only = was;
    m->change    = change;
}

KmHostValue bred_editor_messages(const BredEditor* ed, size_t count) {
    KmHostValue       lines = km_host_list_new(0u);
    const BredBuffer* log   = ed->buffer_count >= 2u ? &ed->buffers[1] : nullptr;
    const size_t      total = log ? log->line_count : 0u;
    for (size_t i = count < total ? total - count : 0u; i < total; ++i)
        km_host_list_push(&lines, km_host_string_dup(log->lines[i].text));
    KmHostValue out = km_host_list_new(2u);
    km_host_list_push(&out, km_host_pair_new(km_host_symbol_dup("echo"), km_host_string_dup(ed->echo)));
    km_host_list_push(&out, km_host_pair_new(km_host_symbol_dup("messages"), lines));
    return out;
}

bool bred_editor_eval_cstr(BredEditor* ed, const char* expr, char* out_buf, size_t out_cap) {
    if (!ed || !ed->scheme || !expr)
        return false;
    char       err[256]   = {0};
    char       local[512] = {0};
    const bool direct     = out_buf && out_cap > sizeof(local); /* print straight into a roomier caller buffer */
    char*      res        = direct ? out_buf : local;
    if (!km_cartridge_eval(ed->scheme, expr, res, direct ? out_cap : sizeof(local), err, sizeof(err))) {
        snprintf(ed->echo, sizeof(ed->echo), "Eval error: %.200s", err);
        bred_editor_log(ed, ed->echo);
        if (out_buf && out_cap > 0)
            snprintf(out_buf, out_cap, "Error: %.200s", err);
        return false;
    }
    snprintf(ed->echo, sizeof(ed->echo), "=> %.240s", res);
    char log_line[640];
    snprintf(log_line, sizeof(log_line), "%.200s => %.240s", expr, res);
    bred_editor_log(ed, log_line);
    if (out_buf && out_cap > 0 && !direct)
        snprintf(out_buf, out_cap, "%s", res);
    return true;
}

bool bred_editor_eval_before_point(BredEditor* ed) {
    bred_sync_buf_from_active_pane(ed);
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!buf)
        return false;
    char* expr = bred_buffer_extract_sexpr_before_point(buf);
    if (!expr) {
        snprintf(ed->echo, sizeof(ed->echo), "No balanced s-expr before point");
        return false;
    }
    char out[256] = {0};
    bool ok       = bred_editor_eval_cstr(ed, expr, out, sizeof(out));
    free(expr);
    return ok;
}

bool bred_editor_eval_buffer(BredEditor* ed) {
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!buf)
        return false;
    char* full = bred_buffer_to_string(buf, nullptr);
    if (!full)
        return false;
    char out[256] = {0};
    bool ok       = bred_editor_eval_cstr(ed, full, out, sizeof(out));
    free(full);
    return ok;
}

static bool bred_exec_command_body(BredEditor* ed, const char* cmd_name) {
    if (strcmp(cmd_name, "recenter-top-bottom") != 0)
        ed->recenter_cycle = 0;
    ed->prev_cmd_was_kill    = ed->last_cmd_was_kill;
    ed->prev_cmd_was_yank    = ed->last_cmd_was_yank;
    ed->prev_cmd_was_dabbrev = ed->last_cmd_was_dabbrev;
    ed->last_cmd_was_kill    = false;
    ed->last_cmd_was_yank    = false;
    ed->last_cmd_was_dabbrev = false;
    if (strcmp(cmd_name, "dabbrev-expand") != 0)
        bred_dabbrev_reset(ed);
    /* Decided up front: cmd_name may point into the binding table, which the command can rebind or grow. */
    const bool keep_uarg = strcmp(cmd_name, "universal-argument") == 0 ||
                           strcmp(cmd_name, "kmacro-end-and-call-macro") == 0 ||
                           strcmp(cmd_name, "execute-extended-command") == 0;
    bred_sync_buf_from_active_pane(ed);
    const BredPane* prev_ap                    = bred_editor_active_pane(ed);
    size_t          prev_buf_idx               = prev_ap ? prev_ap->buffer_idx : 0u;
    size_t          prev_line                  = prev_ap ? prev_ap->cursor_line : 0u;
    char            echo_before[BRED_ECHO_CAP] = {};
    memcpy(echo_before, ed->echo, sizeof(echo_before));
    const BredCommand* cmd = bred_cmd_find(ed->cmds, ed->cmd_count, cmd_name);
    if (!cmd) {
        snprintf(ed->echo, sizeof(ed->echo), "Unknown command: %.200s", cmd_name);
        ed->bell_triggered = true;
        bred_uarg_reset(ed);
        return false;
    }
    bool ok = false;
    if (cmd->is_scheme) {
        char err[256] = {0};
        if (!bred_scheme_run_action(ed, &cmd->action, err, sizeof(err))) {
            snprintf(ed->echo, sizeof(ed->echo), "Command error: %.200s", err);
            ed->bell_triggered = true;
            ok                 = false;
        } else {
            ok = true;
        }
    } else {
        ok = cmd->fn ? cmd->fn(ed) : false;
        if (!ok)
            ed->bell_triggered = true;
    }
    if (ok && ed->mini_mode == BRED_MINI_NONE && !ed->has_prefix) {
        const BredPane* cur_ap = bred_editor_active_pane(ed);
        if (cur_ap && (cur_ap->buffer_idx != prev_buf_idx || cur_ap->cursor_line != prev_line) &&
            strcmp(ed->echo, echo_before) == 0) {
            bred_project_echo_diagnostic_at_point(ed);
        }
    }
    if (!keep_uarg)
        bred_uarg_reset(ed);
    return ok;
}

bool bred_editor_exec_command(BredEditor* ed, const char* cmd_name) {
    if (!ed || !cmd_name)
        return false;
    /* Commands run by another command or by a hook are part of it. */
    const bool outer =
        ed->command_depth == 0 && ed->hook_depth == 0 && bred_cmd_find(ed->cmds, ed->cmd_count, cmd_name) != nullptr;
    /* Copied: cmd_name may point into the binding table, which a hook can change. */
    KmHostValue name = outer ? km_host_string_dup(cmd_name) : km_host_nil();
    if (outer)
        bred_scheme_run_hooks(ed, BRED_HOOK_PRE_COMMAND, bred_editor_active_buffer_idx(ed), 1u, &name);
    ed->command_depth++;
    const bool ok = bred_exec_command_body(ed, name.kind == KM_HOST_STRING ? name.as.string : cmd_name);
    ed->command_depth--;
    if (outer) {
        bred_scheme_run_pending_hooks(ed);
        bred_scheme_run_hooks(ed, BRED_HOOK_POST_COMMAND, bred_editor_active_buffer_idx(ed), 1u, &name);
        km_host_value_free(&name);
    }
    return ok;
}

void bred_editor_finish_edit_step(BredEditor* ed,
                                  size_t      before_pane_id,
                                  size_t      before_buf_idx,
                                  size_t      before_lines,
                                  size_t      before_line,
                                  size_t      before_col,
                                  size_t      before_line_len) {
    BredPane* cur_ap = bred_editor_active_pane(ed);
    if (!cur_ap || cur_ap->id != before_pane_id || cur_ap->buffer_idx != before_buf_idx ||
        before_buf_idx >= ed->buffer_count) {
        return;
    }
    bred_sync_active_pane_from_buf(ed);
    bred_adjust_other_panes(ed, before_buf_idx, before_lines, before_line, before_col, before_line_len);
    if (ed->dbg && before_buf_idx < ed->buffer_count && ed->buffers[before_buf_idx].line_count != before_lines) {
        const BredBuffer* b = &ed->buffers[before_buf_idx];
        bred_dbg_on_buffer_lines_changed(ed, b->path[0] ? b->path : b->name, before_lines, before_line, b->line_count);
    }
}
