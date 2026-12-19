#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _XOPEN_SOURCE 700
#define _POSIX_C_SOURCE 200809L

#include <bred/bred_dbg_sourcemap.h>
#include <bred/bred_editor.h>
#include <bred/bred_project.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static bool dbg_sm_file_exists(const char* path) {
    if (!path || !path[0])
        return false;
    struct stat st = {0};
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

bool bred_dbg_paths_same_file(const char* a, const char* b) {
    if (!a || !a[0] || !b || !b[0])
        return false;
    if (strcmp(a, b) == 0)
        return true;
    struct stat sa = {0};
    struct stat sb = {0};
    if (stat(a, &sa) == 0 && stat(b, &sb) == 0) {
        return sa.st_dev == sb.st_dev && sa.st_ino == sb.st_ino;
    }
    return false;
}

static bool dbg_sm_find_open_buffer_path(const BredEditor* ed, const char* path, char* out, size_t cap) {
    if (!ed || !path || !path[0] || !out || cap == 0u)
        return false;
    for (size_t i = 0; i < ed->buffer_count; ++i) {
        const char* bp = ed->buffers[i].path;
        if (bp[0] && bred_dbg_paths_same_file(bp, path)) {
            snprintf(out, cap, "%s", bp);
            return true;
        }
    }
    return false;
}

static bool dbg_sm_has_prefix(const char* path, const char* prefix) {
    if (!path || !prefix || !prefix[0])
        return false;
    size_t plen = strlen(prefix);
    return strncmp(path, prefix, plen) == 0 && (path[plen] == '\0' || path[plen] == '/' || prefix[plen - 1u] == '/');
}

static const char* dbg_sm_base(const char* path) {
    if (!path)
        return "";
    const char* s = strrchr(path, '/');
    return s ? s + 1 : path;
}

static bool dbg_sm_paths_match(const char* a, const char* b) {
    if (!a || !a[0] || !b || !b[0])
        return false;
    if (strcmp(a, b) == 0)
        return true;
    const char* ba = dbg_sm_base(a);
    const char* bb = dbg_sm_base(b);
    return ba[0] && bb[0] && strcmp(ba, bb) == 0;
}

bool bred_dbg_sourcemap_add(BredEditor* ed, const char* target_prefix, const char* local_prefix) {
    if (!ed || !target_prefix || !target_prefix[0] || !local_prefix || !local_prefix[0])
        return false;
    BredDbgState* dbg = bred_dbg_ensure(ed);
    if (!dbg)
        return false;
    for (size_t i = 0; i < dbg->source_map_count; ++i) {
        if (strcmp(dbg->source_maps[i].target, target_prefix) == 0) {
            snprintf(dbg->source_maps[i].local, sizeof(dbg->source_maps[i].local), "%.511s", local_prefix);
            return true;
        }
    }
    if (dbg->source_map_count == dbg->source_map_cap) {
        size_t                next  = dbg->source_map_cap ? dbg->source_map_cap * 2u : 8u;
        BredDbgSourceMapRule* grown = realloc(dbg->source_maps, next * sizeof(*grown));
        if (!grown)
            return false;
        dbg->source_maps    = grown;
        dbg->source_map_cap = next;
    }
    BredDbgSourceMapRule rule = {0};
    snprintf(rule.target, sizeof(rule.target), "%.511s", target_prefix);
    snprintf(rule.local, sizeof(rule.local), "%.511s", local_prefix);
    dbg->source_maps[dbg->source_map_count++] = rule;
    return true;
}

void bred_dbg_sourcemap_clear(BredEditor* ed) {
    if (!ed || !ed->dbg)
        return;
    ed->dbg->source_map_count = 0;
}

void bred_dbg_sourcemap_set_comp_dir(BredEditor* ed, const char* comp_dir) {
    if (!ed)
        return;
    BredDbgState* dbg = bred_dbg_ensure(ed);
    if (!dbg)
        return;
    snprintf(dbg->comp_dir, sizeof(dbg->comp_dir), "%.511s", comp_dir ? comp_dir : "");
}

static bool dbg_sm_try_bazel_strip(const char* raw, const char* root, char* out, size_t cap) {
    static const char* const MARKERS[] = {
        "/execroot/_main/",
        "/execroot/__main__/",
        "/proc/self/cwd/",
    };
    for (size_t i = 0; i < sizeof(MARKERS) / sizeof(MARKERS[0]); ++i) {
        const char* m = strstr(raw, MARKERS[i]);
        if (!m)
            continue;
        const char* rel = m + strlen(MARKERS[i]);
        if (root && root[0]) {
            char cand[BRED_PATH_CAP];
            if (bred_project_path_join(root, rel, cand, sizeof(cand))) {
                snprintf(out, cap, "%s", cand);
                return true;
            }
        }
        snprintf(out, cap, "%s", rel);
        return true;
    }
    if (strncmp(raw, "./", 2u) == 0 && root && root[0]) {
        return bred_project_path_join(root, raw + 2u, out, cap);
    }
    /* Strip leading bazel-out/<cfg>/bin/ if present. */
    const char* bo = strstr(raw, "bazel-out/");
    if (bo) {
        const char* bin = strstr(bo, "/bin/");
        if (bin && root && root[0]) {
            char cand[BRED_PATH_CAP];
            if (bred_project_path_join(root, bin + 5u, cand, sizeof(cand)) && dbg_sm_file_exists(cand)) {
                snprintf(out, cap, "%s", cand);
                return true;
            }
        }
    }
    return false;
}

bool bred_dbg_sourcemap_to_local(
    const BredDbgState* dbg, const BredEditor* ed, const char* raw_path, char* out, size_t cap) {
    if (!out || cap == 0)
        return false;
    out[0] = '\0';
    if (!raw_path || !raw_path[0])
        return false;

    char root[BRED_PATH_CAP] = {0};
    if (ed) {
        if (ed->project_active_root[0])
            snprintf(root, sizeof(root), "%s", ed->project_active_root);
        else
            (void)bred_project_detect_root(ed, root, sizeof(root));
    }

    /* 1. Ordered explicit prefix-rewrite rules (from -> to). */
    if (dbg) {
        for (size_t i = 0; i < dbg->source_map_count; ++i) {
            const BredDbgSourceMapRule* r = &dbg->source_maps[i];
            if (dbg_sm_has_prefix(raw_path, r->target)) {
                size_t      tlen = strlen(r->target);
                const char* tail = raw_path + tlen;
                while (*tail == '/')
                    tail++;
                char cand[BRED_PATH_CAP];
                if (bred_project_path_join(r->local, tail, cand, sizeof(cand))) {
                    if (!dbg_sm_find_open_buffer_path(ed, cand, out, cap))
                        snprintf(out, cap, "%s", cand);
                    return true;
                }
            }
        }
    }

    /* 2. Bazel execroot / sandbox / /proc/self/cwd normalization. */
    char bazel_cand[BRED_PATH_CAP] = {0};
    if (dbg_sm_try_bazel_strip(raw_path, root, bazel_cand, sizeof(bazel_cand))) {
        if (dbg_sm_file_exists(bazel_cand)) {
            if (!dbg_sm_find_open_buffer_path(ed, bazel_cand, out, cap))
                snprintf(out, cap, "%s", bazel_cand);
            return true;
        }
    }

    /* 3. Direct path (reuse matching open buffer path; preserve symlink spelling like /tmp/...). */
    if (dbg_sm_file_exists(raw_path)) {
        if (!dbg_sm_find_open_buffer_path(ed, raw_path, out, cap))
            snprintf(out, cap, "%s", raw_path);
        return true;
    }

    /* 4. DWARF comp_dir + relative path joining. */
    if (raw_path[0] != '/' && dbg && dbg->comp_dir[0]) {
        char cand[BRED_PATH_CAP];
        if (bred_project_path_join(dbg->comp_dir, raw_path, cand, sizeof(cand))) {
            if (dbg_sm_file_exists(cand)) {
                if (!dbg_sm_find_open_buffer_path(ed, cand, out, cap))
                    snprintf(out, cap, "%s", cand);
                return true;
            }
        }
    }

    /* 5. Workspace root fallback. */
    if (raw_path[0] != '/' && root[0]) {
        char cand[BRED_PATH_CAP];
        if (bred_project_path_join(root, raw_path, cand, sizeof(cand))) {
            snprintf(out, cap, "%s", cand);
            return true;
        }
    }

    /* 6. Unmatched Bazel candidate or raw path. */
    snprintf(out, cap, "%s", bazel_cand[0] ? bazel_cand : raw_path);
    return true;
}

bool bred_dbg_sourcemap_to_remote(const BredDbgState* dbg, const char* local_path, char* out, size_t cap) {
    if (!out || cap == 0)
        return false;
    out[0] = '\0';
    if (!local_path || !local_path[0])
        return false;

    if (dbg) {
        for (size_t i = 0; i < dbg->source_map_count; ++i) {
            const BredDbgSourceMapRule* r = &dbg->source_maps[i];
            if (dbg_sm_has_prefix(local_path, r->local)) {
                size_t      llen = strlen(r->local);
                const char* tail = local_path + llen;
                while (*tail == '/')
                    tail++;
                return bred_project_path_join(r->target, tail, out, cap);
            }
        }
        /* Prefer the exact raw_file path seen in debug info for the same inode (e.g. /tmp vs /private/tmp). */
        for (size_t i = 0; i < dbg->frame_count; ++i) {
            const BredDbgFrame* fr = &dbg->frames[i];
            if (fr->raw_file[0] && bred_dbg_paths_same_file(fr->raw_file, local_path)) {
                snprintf(out, cap, "%s", fr->raw_file);
                return true;
            }
        }
        /* Reverse symlink canonicalization relative to launch cwd (e.g. /private/tmp/... -> /tmp/...). */
        if (dbg->launch_cfg.cwd[0]) {
            char* cwd_real = realpath(dbg->launch_cfg.cwd, nullptr);
            if (cwd_real && strcmp(cwd_real, dbg->launch_cfg.cwd) != 0 && dbg_sm_has_prefix(local_path, cwd_real)) {
                size_t      rlen = strlen(cwd_real);
                const char* tail = local_path + rlen;
                while (*tail == '/')
                    tail++;
                bool ok = bred_project_path_join(dbg->launch_cfg.cwd, tail, out, cap);
                free(cwd_real);
                if (ok)
                    return true;
            }
            free(cwd_real);
        }
    }
    snprintf(out, cap, "%s", local_path);
    return true;
}

static size_t dbg_sm_pick_code_pane(const BredEditor* ed) {
    if (!ed || ed->pane_count == 0)
        return 0;
    size_t ap = ed->active_pane < ed->pane_count ? ed->active_pane : 0;
    if (ed->panes[ap].buffer_idx < ed->buffer_count) {
        BredBufferKind k = ed->buffers[ed->panes[ap].buffer_idx].kind;
        if (k == BRED_BUF_NORMAL)
            return ap;
    }
    for (size_t i = 0; i < ed->pane_count; ++i) {
        if (ed->panes[i].buffer_idx < ed->buffer_count &&
            ed->buffers[ed->panes[i].buffer_idx].kind == BRED_BUF_NORMAL) {
            return i;
        }
    }
    return ap;
}

bool bred_dbg_jump_to_location(BredEditor* ed, const char* raw_path, size_t line_1based) {
    if (!ed || !raw_path || !raw_path[0])
        return false;
    BredDbgState* dbg = bred_dbg_ensure(ed);
    if (!dbg)
        return false;

    char mapped[BRED_PATH_CAP] = {0};
    (void)bred_dbg_sourcemap_to_local(dbg, ed, raw_path, mapped, sizeof(mapped));
    if (!mapped[0])
        return false;

    size_t bidx = BRED_INVALID_IDX;
    for (size_t i = 0; i < ed->buffer_count; ++i) {
        const char* bp = ed->buffers[i].path;
        if (bp[0] && (bred_dbg_paths_same_file(bp, mapped) || bred_dbg_paths_same_file(bp, raw_path))) {
            bidx = i;
            break;
        }
        if (!bp[0] && ed->buffers[i].name[0] && strcmp(ed->buffers[i].name, raw_path) == 0) {
            bidx = i;
            break;
        }
    }
    if (bidx == BRED_INVALID_IDX && !dbg_sm_file_exists(mapped)) {
        snprintf(ed->echo, sizeof(ed->echo), "No local source for %.200s", raw_path);
        return false;
    }

    size_t target_pane = dbg_sm_pick_code_pane(ed);
    ed->active_pane    = target_pane;
    if (bidx != BRED_INVALID_IDX) {
        bred_editor_switch_to_buffer_idx(ed, bidx);
    } else {
        bidx = bred_editor_open_file(ed, mapped);
    }
    if (bidx == BRED_INVALID_IDX)
        return false;
    BredBuffer* buf = &ed->buffers[bidx];
    if (buf->line_count > 0) {
        size_t l0 = line_1based > 0 ? line_1based - 1u : 0u;
        if (l0 >= buf->line_count)
            l0 = buf->line_count - 1u;
        buf->cursor_line = l0;
        buf->cursor_col  = 0;
        buf->goal_col    = 0;
        bred_editor_sync_pane_from_buf(ed);
        BredPane* ap = bred_editor_active_pane(ed);
        if (ap) {
            size_t half               = ap->visible_lines / 2u;
            ap->scroll_line           = l0 > half ? (l0 - half) : 0u;
            ap->ensure_cursor_visible = true;
        }
    }
    return true;
}

bool bred_dbg_jump_to_frame(BredEditor* ed, size_t frame_idx) {
    if (!ed || !ed->dbg || frame_idx >= ed->dbg->frame_count)
        return false;
    BredDbgFrame* fr = &ed->dbg->frames[frame_idx];
    if (!fr->raw_file[0]) {
        snprintf(ed->echo, sizeof(ed->echo), "Stopped in %.120s (no local source)", fr->func[0] ? fr->func : "??");
        return false;
    }
    (void)bred_dbg_sourcemap_to_local(ed->dbg, ed, fr->raw_file, fr->mapped_file, sizeof(fr->mapped_file));

    bool ok = false;
    if (!dbg_sm_file_exists(fr->mapped_file) && !dbg_sm_file_exists(fr->raw_file)) {
        size_t vidx = bred_editor_find_buffer(ed, fr->raw_file);
        if (vidx != BRED_INVALID_IDX) {
            size_t target_pane = dbg_sm_pick_code_pane(ed);
            ed->active_pane    = target_pane;
            bred_editor_switch_to_buffer_idx(ed, vidx);
            BredBuffer* buf = &ed->buffers[vidx];
            if (buf->line_count > 0) {
                size_t l0 = fr->line > 0 ? fr->line - 1u : 0u;
                if (l0 >= buf->line_count)
                    l0 = buf->line_count - 1u;
                buf->cursor_line = l0;
                buf->cursor_col  = 0u;
                buf->goal_col    = 0u;
                bred_editor_sync_pane_from_buf(ed);
                BredPane* ap = bred_editor_active_pane(ed);
                if (ap) {
                    size_t half               = ap->visible_lines / 2u;
                    ap->scroll_line           = l0 > half ? (l0 - half) : 0u;
                    ap->ensure_cursor_visible = true;
                }
            }
            ok = true;
        }
    }
    if (!ok) {
        ok = bred_dbg_jump_to_location(ed, fr->raw_file, fr->line);
    }
    if (ok && fr->col > 0u) {
        BredBuffer* buf = bred_editor_active_buffer(ed);
        BredPane*   ap  = bred_editor_active_pane(ed);
        if (buf && ap && buf->cursor_line < buf->line_count) {
            size_t c0 = fr->col - 1u;
            if (c0 > buf->lines[buf->cursor_line].len)
                c0 = buf->lines[buf->cursor_line].len;
            buf->cursor_col           = c0;
            buf->goal_col             = c0;
            ap->cursor_col            = c0;
            ap->goal_col              = c0;
            ap->ensure_cursor_visible = true;
        }
    }
    return ok;
}

void bred_dbg_jump_to_active_frame(BredEditor* ed) {
    if (!ed || !ed->dbg || ed->dbg->frame_count == 0)
        return;
    size_t fi = ed->dbg->active_frame_idx < ed->dbg->frame_count ? ed->dbg->active_frame_idx : 0u;
    (void)bred_dbg_jump_to_frame(ed, fi);
}

void bred_dbg_on_buffer_lines_changed(
    BredEditor* ed, const char* path, size_t before_lines, size_t before_line, size_t after_lines) {
    if (!ed || !ed->dbg || !path || !path[0] || before_lines == after_lines)
        return;
    BredDbgState* dbg   = ed->dbg;
    ptrdiff_t     delta = (ptrdiff_t)after_lines - (ptrdiff_t)before_lines;
    size_t        edit1 = before_line + 1u;
    bool          moved = false;
    for (size_t i = 0; i < dbg->bp_count; ++i) {
        if (!dbg_sm_paths_match(dbg->bps[i].file, path))
            continue;
        if (dbg->bps[i].line > edit1) {
            ptrdiff_t next_line = (ptrdiff_t)dbg->bps[i].line + delta;
            if (next_line < 1)
                next_line = 1;
            dbg->bps[i].line  = (size_t)next_line;
            dbg->bps[i].stale = true;
            moved             = true;
        }
    }
    if (moved) {
        bred_dbg_sync_breakpoints(ed);
    }
}

bool bred_dbg_buffer_line_role(
    const BredDbgState* dbg, const BredBuffer* buf, size_t line_1based, bool* out_is_top, bool* out_is_caller) {
    if (out_is_top)
        *out_is_top = false;
    if (out_is_caller)
        *out_is_caller = false;
    if (!dbg || !buf || dbg->state != BRED_DBG_STOPPED || dbg->frame_count == 0 || line_1based == 0)
        return false;
    const char* bpath = buf->path[0] ? buf->path : buf->name;
    bool        hit   = false;

    const BredDbgFrame* top = &dbg->frames[0];
    if (top->line == line_1based &&
        (dbg_sm_paths_match(top->mapped_file, bpath) || dbg_sm_paths_match(top->raw_file, bpath))) {
        if (out_is_top)
            *out_is_top = true;
        hit = true;
    }
    if (dbg->active_frame_idx > 0 && dbg->active_frame_idx < dbg->frame_count) {
        const BredDbgFrame* sel = &dbg->frames[dbg->active_frame_idx];
        if (sel->line == line_1based &&
            (dbg_sm_paths_match(sel->mapped_file, bpath) || dbg_sm_paths_match(sel->raw_file, bpath))) {
            if (out_is_caller)
                *out_is_caller = true;
            hit = true;
        }
    }
    return hit;
}

bool bred_dbg_buffer_active_span(const BredDbgState* dbg,
                                 const BredBuffer*   buf,
                                 size_t              line_1based,
                                 size_t*             out_col_start_0,
                                 size_t*             out_col_end_0,
                                 bool*               out_is_top) {
    if (out_col_start_0)
        *out_col_start_0 = 0u;
    if (out_col_end_0)
        *out_col_end_0 = 0u;
    if (out_is_top)
        *out_is_top = false;
    if (!dbg || !buf || dbg->state != BRED_DBG_STOPPED || dbg->frame_count == 0u || line_1based == 0u)
        return false;
    size_t              fi = dbg->active_frame_idx < dbg->frame_count ? dbg->active_frame_idx : 0u;
    const BredDbgFrame* fr = &dbg->frames[fi];
    if (fr->col == 0u || fr->line == 0u || fr->end_line == 0u)
        return false;
    const char* bpath = buf->path[0] ? buf->path : buf->name;
    if (!dbg_sm_paths_match(fr->mapped_file, bpath) && !dbg_sm_paths_match(fr->raw_file, bpath))
        return false;
    if (line_1based < fr->line || line_1based > fr->end_line)
        return false;
    size_t line_idx = line_1based - 1u;
    if (line_idx >= buf->line_count)
        return false;
    size_t line_len = buf->lines[line_idx].len;
    size_t s        = (line_1based == fr->line) ? (fr->col - 1u) : 0u;
    size_t e        = (line_1based == fr->end_line && fr->end_col > 1u) ? (fr->end_col - 1u) : line_len;
    if (s > line_len)
        s = line_len;
    if (e > line_len)
        e = line_len;
    if (e <= s)
        return false;
    if (out_col_start_0)
        *out_col_start_0 = s;
    if (out_col_end_0)
        *out_col_end_0 = e;
    if (out_is_top)
        *out_is_top = (fi == 0u);
    return true;
}

bool bred_dbg_preview_at_point(BredEditor* ed) {
    if (!ed || !ed->dbg || ed->dbg->state != BRED_DBG_STOPPED)
        return false;
    BredBuffer* buf = bred_editor_active_buffer(ed);
    BredPane*   ap  = bred_editor_active_pane(ed);
    if (!buf || !ap || ap->cursor_line >= buf->line_count)
        return false;
    const BredLine* ln = &buf->lines[ap->cursor_line];
    if (ln->len == 0)
        return false;
    size_t col = ap->cursor_col < ln->len ? ap->cursor_col : ln->len - 1u;
    if (!isalnum((unsigned char)ln->text[col]) && ln->text[col] != '_')
        return false;
    size_t s = col;
    while (s > 0 && (isalnum((unsigned char)ln->text[s - 1u]) || ln->text[s - 1u] == '_'))
        s--;
    size_t e = col;
    while (e < ln->len && (isalnum((unsigned char)ln->text[e]) || ln->text[e] == '_'))
        e++;
    size_t n = e - s;
    if (n == 0 || n >= BRED_DBG_SHORT_CAP)
        return false;
    char ident[BRED_DBG_SHORT_CAP];
    memcpy(ident, ln->text + s, n);
    ident[n] = '\0';

    BredDbgState* dbg = ed->dbg;
    int64_t       fid =
        (dbg->frame_count > 0 && dbg->active_frame_idx < dbg->frame_count) ? dbg->frames[dbg->active_frame_idx].id : 0;
    if (dbg->last_hover_valid && dbg->last_hover_frame_id == fid && strcmp(dbg->last_hover_ident, ident) == 0) {
        snprintf(ed->echo, sizeof(ed->echo), "%.64s = %.180s", ident, dbg->last_hover_value);
        return true;
    }
    /* Prefer frame locals before backend eval. */
    for (size_t i = 0; i < dbg->local_count; ++i) {
        if (strcmp(dbg->locals[i].name, ident) == 0) {
            snprintf(dbg->last_hover_ident, sizeof(dbg->last_hover_ident), "%s", ident);
            snprintf(dbg->last_hover_value, sizeof(dbg->last_hover_value), "%s", dbg->locals[i].display_val);
            dbg->last_hover_frame_id = fid;
            dbg->last_hover_valid    = true;
            snprintf(ed->echo, sizeof(ed->echo), "%.64s = %.180s", ident, dbg->last_hover_value);
            return true;
        }
    }
    return false;
}
