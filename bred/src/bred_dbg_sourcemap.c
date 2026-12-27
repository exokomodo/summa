#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _XOPEN_SOURCE 700
#define _POSIX_C_SOURCE 200809L

#include <bred/bred_dbg_sourcemap.h>
#include <bred/bred_editor.h>
#include <bred/bred_project.h>
#include <komodo/km_cartridge.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

typedef struct {
    char target[BRED_PATH_CAP];
    char local[BRED_PATH_CAP];
} DbgSourceRule;

typedef struct {
    BredDbgMarkKind kind;
    char            file[BRED_PATH_CAP];
    size_t          line;
    size_t          col;
    size_t          end_line; /* 0 without a span */
    size_t          end_col;
} DbgMark;

struct BredDbgSource {
    DbgSourceRule* rules;
    size_t         rule_count;
    size_t         rule_cap;
    char           comp_dir[BRED_PATH_CAP];
    DbgMark*       marks;
    size_t         mark_count;
};

static BredDbgSource* dbg_sm_ensure(BredEditor* ed) {
    if (!ed->dbg)
        ed->dbg = calloc(1u, sizeof(*ed->dbg));
    return ed->dbg;
}

void bred_dbg_sourcemap_free(BredEditor* ed) {
    if (!ed || !ed->dbg)
        return;
    free(ed->dbg->rules);
    free(ed->dbg->marks);
    free(ed->dbg);
    ed->dbg = nullptr;
}

static bool dbg_sm_file_exists(const char* path) {
    if (!path || !path[0])
        return false;
    struct stat st = {0};
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

static bool dbg_sm_same_file(const char* a, const char* b) {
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
        if (bp[0] && dbg_sm_same_file(bp, path)) {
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
    BredDbgSource* dbg = dbg_sm_ensure(ed);
    if (!dbg)
        return false;
    for (size_t i = 0; i < dbg->rule_count; ++i) {
        if (strcmp(dbg->rules[i].target, target_prefix) == 0) {
            snprintf(dbg->rules[i].local, sizeof(dbg->rules[i].local), "%.511s", local_prefix);
            return true;
        }
    }
    if (dbg->rule_count == dbg->rule_cap) {
        size_t         next  = dbg->rule_cap ? dbg->rule_cap * 2u : 8u;
        DbgSourceRule* grown = realloc(dbg->rules, next * sizeof(*grown));
        if (!grown)
            return false;
        dbg->rules    = grown;
        dbg->rule_cap = next;
    }
    DbgSourceRule rule = {0};
    snprintf(rule.target, sizeof(rule.target), "%.511s", target_prefix);
    snprintf(rule.local, sizeof(rule.local), "%.511s", local_prefix);
    dbg->rules[dbg->rule_count++] = rule;
    return true;
}

void bred_dbg_sourcemap_clear(BredEditor* ed) {
    if (!ed || !ed->dbg)
        return;
    ed->dbg->rule_count = 0;
}

void bred_dbg_sourcemap_set_comp_dir(BredEditor* ed, const char* comp_dir) {
    if (!ed)
        return;
    BredDbgSource* dbg = dbg_sm_ensure(ed);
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

bool bred_dbg_sourcemap_to_local(const BredEditor* ed, const char* raw_path, char* out, size_t cap) {
    const BredDbgSource* dbg = ed ? ed->dbg : nullptr;
    if (!out || cap == 0)
        return false;
    out[0] = '\0';
    if (!raw_path || !raw_path[0])
        return false;

    char root[BRED_PATH_CAP] = {0};
    if (ed) {
        (void)bred_project_detect_root(ed, root, sizeof(root));
    }

    /* 1. Ordered explicit prefix-rewrite rules (from -> to). */
    if (dbg) {
        for (size_t i = 0; i < dbg->rule_count; ++i) {
            const DbgSourceRule* r = &dbg->rules[i];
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

bool bred_dbg_sourcemap_to_remote(const BredEditor*  ed,
                                  const char*        local_path,
                                  const char*        cwd,
                                  const char* const* raw_files,
                                  size_t             raw_file_count,
                                  char*              out,
                                  size_t             cap) {
    if (!out || cap == 0)
        return false;
    out[0] = '\0';
    if (!ed || !local_path || !local_path[0])
        return false;
    const BredDbgSource* dbg = ed->dbg;
    if (dbg) {
        for (size_t i = 0; i < dbg->rule_count; ++i) {
            const DbgSourceRule* r = &dbg->rules[i];
            if (dbg_sm_has_prefix(local_path, r->local)) {
                size_t      llen = strlen(r->local);
                const char* tail = local_path + llen;
                while (*tail == '/')
                    tail++;
                return bred_project_path_join(r->target, tail, out, cap);
            }
        }
    }
    /* Prefer the exact path seen in debug info for the same inode (e.g. /tmp vs /private/tmp). */
    for (size_t i = 0; i < raw_file_count; ++i) {
        if (dbg_sm_same_file(raw_files[i], local_path)) {
            snprintf(out, cap, "%s", raw_files[i]);
            return true;
        }
    }
    /* Reverse symlink canonicalization relative to launch cwd (e.g. /private/tmp/... -> /tmp/...). */
    if (cwd && cwd[0]) {
        char*       cwd_real = realpath(cwd, nullptr);
        const bool  under    = cwd_real && strcmp(cwd_real, cwd) != 0 && dbg_sm_has_prefix(local_path, cwd_real);
        const char* tail     = under ? local_path + strlen(cwd_real) : "";
        while (*tail == '/')
            tail++;
        const bool ok = under && bred_project_path_join(cwd, tail, out, cap);
        free(cwd_real);
        if (ok)
            return true;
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

bool bred_dbg_jump_to_location(BredEditor* ed, const char* raw_path, size_t line_1based, size_t col_1based) {
    if (!ed || !raw_path || !raw_path[0])
        return false;
    char mapped[BRED_PATH_CAP] = {0};
    (void)bred_dbg_sourcemap_to_local(ed, raw_path, mapped, sizeof(mapped));
    if (!mapped[0])
        return false;

    size_t bidx = BRED_INVALID_IDX;
    for (size_t i = 0; i < ed->buffer_count && bidx == BRED_INVALID_IDX; ++i) {
        const char* bp = ed->buffers[i].path;
        if (bp[0] ? (dbg_sm_same_file(bp, mapped) || dbg_sm_same_file(bp, raw_path))
                  : strcmp(ed->buffers[i].name, raw_path) == 0)
            bidx = i;
    }
    if (bidx == BRED_INVALID_IDX && !dbg_sm_file_exists(mapped)) {
        snprintf(ed->echo, sizeof(ed->echo), "No local source for %.200s", raw_path);
        return false;
    }

    ed->active_pane = dbg_sm_pick_code_pane(ed);
    if (bidx != BRED_INVALID_IDX) {
        bred_editor_switch_to_buffer_idx(ed, bidx);
    } else {
        bidx = bred_editor_open_file(ed, mapped);
    }
    if (bidx == BRED_INVALID_IDX)
        return false;
    BredBuffer* buf = &ed->buffers[bidx];
    if (buf->line_count > 0) {
        const size_t line = line_1based > 0 ? line_1based - 1u : 0u;
        buf->cursor_line  = line < buf->line_count ? line : buf->line_count - 1u;
        const size_t col  = col_1based > 0 ? col_1based - 1u : 0u;
        const size_t len  = buf->lines[buf->cursor_line].len;
        buf->cursor_col   = col < len ? col : len;
        buf->goal_col     = buf->cursor_col;
        bred_editor_sync_pane_from_buf(ed);
        BredPane* ap = bred_editor_active_pane(ed);
        if (ap) {
            const size_t half         = ap->visible_lines / 2u;
            ap->scroll_line           = buf->cursor_line > half ? (buf->cursor_line - half) : 0u;
            ap->ensure_cursor_visible = true;
        }
    }
    return true;
}

/* ── Marks ── */

static void dbg_mark_span(const DbgMark* m, const BredBuffer* buf, size_t line_1based, BredDbgLineMarks* out) {
    if (m->col == 0u || line_1based < m->line || line_1based > m->end_line || line_1based > buf->line_count)
        return;
    const size_t len = buf->lines[line_1based - 1u].len;
    size_t       s   = line_1based == m->line ? m->col - 1u : 0u;
    size_t       e   = line_1based == m->end_line && m->end_col > 1u ? m->end_col - 1u : len;
    s                = s < len ? s : len;
    e                = e < len ? e : len;
    if (e <= s)
        return;
    out->has_span   = true;
    out->is_pc_span = m->kind == BRED_DBG_MARK_PC;
    out->col_start  = s;
    out->col_end    = e;
}

bool bred_dbg_line_marks(const BredEditor* ed, const BredBuffer* buf, size_t line_1based, BredDbgLineMarks* out) {
    *out                     = (BredDbgLineMarks){};
    const BredDbgSource* dbg = ed->dbg;
    if (!dbg)
        return false;
    const char* path = buf->path[0] ? buf->path : buf->name;
    for (size_t i = 0; i < dbg->mark_count; ++i) {
        const DbgMark* m      = &dbg->marks[i];
        const bool     inside = m->end_line > 0u && line_1based >= m->line && line_1based <= m->end_line;
        if ((m->line != line_1based && !inside) || !dbg_sm_paths_match(m->file, path))
            continue;
        if (m->line == line_1based) {
            if (m->kind == BRED_DBG_MARK_PC)
                out->is_pc = true;
            else if (m->kind == BRED_DBG_MARK_FRAME)
                out->is_frame = true;
            else if (out->breakpoint == BRED_DBG_MARK_NONE)
                out->breakpoint = m->kind;
        }
        dbg_mark_span(m, buf, line_1based, out);
    }
    return out->breakpoint != BRED_DBG_MARK_NONE || out->is_pc || out->is_frame || out->has_span;
}

/* ── (bred debug-native) ── */

static const char* dbg_arg_str(size_t argc, const KmHostValue* argv, size_t i) {
    return i < argc && (argv[i].kind == KM_HOST_STRING || argv[i].kind == KM_HOST_SYMBOL) ? argv[i].as.string : "";
}

static size_t dbg_arg_size(size_t argc, const KmHostValue* argv, size_t i) {
    return i < argc && argv[i].kind == KM_HOST_INT && argv[i].as.integer > 0 ? (size_t)argv[i].as.integer : 0u;
}

static bool
dbg_nat_map_add(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)err;
    (void)err_cap;
    *out = km_host_bool(bred_dbg_sourcemap_add(ud, dbg_arg_str(argc, argv, 0u), dbg_arg_str(argc, argv, 1u)));
    return true;
}

static bool
dbg_nat_maps_clear(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    bred_dbg_sourcemap_clear(ud);
    *out = km_host_bool(true);
    return true;
}

static bool dbg_nat_maps(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    const BredDbgSource* dbg = ((const BredEditor*)ud)->dbg;
    *out                     = km_host_list_new(dbg ? dbg->rule_count : 0u);
    for (size_t i = 0; dbg && i < dbg->rule_count; ++i) {
        KmHostValue rule = km_host_list_new(2u);
        km_host_list_push(&rule, km_host_string_dup(dbg->rules[i].target));
        km_host_list_push(&rule, km_host_string_dup(dbg->rules[i].local));
        km_host_list_push(out, rule);
    }
    return true;
}

static bool
dbg_nat_source_local(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)err;
    (void)err_cap;
    const char* raw                   = dbg_arg_str(argc, argv, 0u);
    char        mapped[BRED_PATH_CAP] = {0};
    (void)bred_dbg_sourcemap_to_local(ud, raw, mapped, sizeof(mapped));
    *out = km_host_string_dup(dbg_sm_file_exists(mapped) ? mapped : raw);
    return true;
}

static bool
dbg_nat_source_remote(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)err;
    (void)err_cap;
    const bool   has_files = argc > 2u && argv[2].kind == KM_HOST_LIST;
    const size_t count     = has_files ? argv[2].as.list.count : 0u;
    const char** files     = calloc(count + 1u, sizeof(*files));
    if (!files)
        return false;
    for (size_t i = 0; i < count; ++i)
        files[i] = dbg_arg_str(count, argv[2].as.list.items, i);
    char remote[BRED_PATH_CAP] = {0};
    (void)bred_dbg_sourcemap_to_remote(
        ud, dbg_arg_str(argc, argv, 0u), dbg_arg_str(argc, argv, 1u), files, count, remote, sizeof(remote));
    free((void*)files);
    *out = km_host_string_dup(remote);
    return true;
}

static bool
dbg_nat_source_jump(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)err;
    (void)err_cap;
    *out = km_host_bool(bred_dbg_jump_to_location(
        ud, dbg_arg_str(argc, argv, 0u), dbg_arg_size(argc, argv, 1u), dbg_arg_size(argc, argv, 2u)));
    return true;
}

static BredDbgMarkKind dbg_mark_kind(const char* name) {
    static const struct {
        const char*     name;
        BredDbgMarkKind kind;
    } KINDS[] = {
        {"breakpoint", BRED_DBG_MARK_BREAKPOINT},
        {"condition", BRED_DBG_MARK_CONDITION},
        {"unverified", BRED_DBG_MARK_UNVERIFIED},
        {"disabled", BRED_DBG_MARK_DISABLED},
        {"pc", BRED_DBG_MARK_PC},
        {"frame", BRED_DBG_MARK_FRAME},
    };
    for (size_t i = 0; i < sizeof(KINDS) / sizeof(KINDS[0]); ++i) {
        if (strcmp(KINDS[i].name, name) == 0)
            return KINDS[i].kind;
    }
    return BRED_DBG_MARK_NONE;
}

static bool
dbg_nat_set_marks(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    if (argc != 1u || (argv[0].kind != KM_HOST_LIST && argv[0].kind != KM_HOST_NIL)) {
        snprintf(err, err_cap, "debug/set-marks! expects a list of (kind file line [col end-line end-col])");
        return false;
    }
    BredDbgSource* dbg = dbg_sm_ensure(ud);
    if (!dbg)
        return false;
    const size_t count = argv[0].kind == KM_HOST_LIST ? argv[0].as.list.count : 0u;
    DbgMark*     marks = count ? calloc(count, sizeof(*marks)) : nullptr;
    if (count && !marks)
        return false;
    size_t used = 0u;
    for (size_t i = 0; i < count; ++i) {
        const KmHostValue* m = &argv[0].as.list.items[i];
        if (m->kind != KM_HOST_LIST)
            continue;
        const size_t          n    = m->as.list.count;
        const KmHostValue*    f    = m->as.list.items;
        const BredDbgMarkKind kind = dbg_mark_kind(dbg_arg_str(n, f, 0u));
        if (kind == BRED_DBG_MARK_NONE || dbg_arg_size(n, f, 2u) == 0u)
            continue;
        DbgMark* to = &marks[used++];
        *to         = (DbgMark){
            .kind     = kind,
            .line     = dbg_arg_size(n, f, 2u),
            .col      = dbg_arg_size(n, f, 3u),
            .end_line = dbg_arg_size(n, f, 4u),
            .end_col  = dbg_arg_size(n, f, 5u),
        };
        snprintf(to->file, sizeof(to->file), "%.511s", dbg_arg_str(n, f, 1u));
    }
    free(dbg->marks);
    dbg->marks      = marks;
    dbg->mark_count = used;
    *out            = km_host_bool(true);
    return true;
}

void bred_dbg_sourcemap_attach(BredEditor* ed) {
    const KmHostNativeEntry entries[] = {
        {"debug/source-map-add!", dbg_nat_map_add, ed},
        {"debug/source-maps", dbg_nat_maps, ed},
        {"debug/source-maps-clear!", dbg_nat_maps_clear, ed},
        {"debug/source-local", dbg_nat_source_local, ed},
        {"debug/source-remote", dbg_nat_source_remote, ed},
        {"debug/source-jump!", dbg_nat_source_jump, ed},
        {"debug/set-marks!", dbg_nat_set_marks, ed},
    };
    const char* const name[] = {"bred", "debug-native"};
    (void)km_cartridge_register_library(ed->scheme, name, 2u, entries, sizeof(entries) / sizeof(entries[0]));
}
