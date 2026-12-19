#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _XOPEN_SOURCE 700
#define _POSIX_C_SOURCE 200809L

#include <bred/bred_editor.h>
#include <bred/bred_make.h>
#include <bred/bred_project.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/regex/regex.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

enum {
    BRED_DIRED_HEADER_LINES   = 2,
    BRED_RESULTS_HEADER_LINES = 2,
    BRED_PROJECT_MAX_DEPTH    = 24,
    BRED_PROJECT_MAX_FILES    = 8192,
    BRED_FUZZY_CAND_LIMIT     = 256,
    BRED_GREP_MAX_FILE_BYTES  = 4 * 1024 * 1024,
    BRED_GREP_MAX_MATCHES     = 2000,
    BRED_COMPILE_MAX_BYTES    = 2 * 1024 * 1024,
};

typedef struct {
    char*  buf;
    size_t len;
    size_t cap;
} BredProjText;

static char* bred_proj_strdup_n(const char* s, size_t n) {
    if (n > (size_t)PTRDIFF_MAX - 1u)
        return nullptr;
    char* out = malloc(n + 1u);
    if (!out)
        return nullptr;
    if (s && n > 0)
        memcpy(out, s, n);
    out[n] = '\0';
    return out;
}

static char* bred_proj_strdup(const char* s) {
    if (!s)
        return nullptr;
    return bred_proj_strdup_n(s, strlen(s));
}

static bool bred_proj_copy(char* dst, size_t cap, const char* src) {
    if (!dst || cap == 0)
        return false;
    if (!src) {
        dst[0] = '\0';
        return true;
    }
    size_t slen = strlen(src);
    if (slen >= cap) {
        memcpy(dst, src, cap - 1u);
        dst[cap - 1u] = '\0';
        return false;
    }
    memcpy(dst, src, slen + 1u);
    return true;
}

static bool bred_tb_reserve(BredProjText* tb, size_t extra) {
    if (extra > (size_t)PTRDIFF_MAX - tb->len - 1u)
        return false;
    size_t need = tb->len + extra + 1u;
    if (need <= tb->cap)
        return true;
    size_t next = tb->cap ? tb->cap : 1024u;
    while (next < need) {
        if (next > (size_t)PTRDIFF_MAX / 2u) {
            next = need;
            break;
        }
        next *= 2u;
    }
    char* grown = realloc(tb->buf, next);
    if (!grown)
        return false;
    tb->buf = grown;
    tb->cap = next;
    return true;
}

static void bred_tb_append_n(BredProjText* tb, const char* s, size_t n) {
    if (!tb || !s || n == 0)
        return;
    if (!bred_tb_reserve(tb, n))
        return;
    memcpy(tb->buf + tb->len, s, n);
    tb->len += n;
    tb->buf[tb->len] = '\0';
}

static void bred_tb_appendf(BredProjText* tb, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    char tmp[2048] = {};
    int  n         = vsnprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);
    if (n <= 0)
        return;
    size_t add = (size_t)n;
    if (add >= sizeof(tmp))
        add = sizeof(tmp) - 1u;
    bred_tb_append_n(tb, tmp, add);
}

bool bred_project_path_join(const char* base, const char* rel, char* out, size_t cap) {
    if (!out || cap == 0)
        return false;
    out[0] = '\0';
    if (!base || !*base)
        return bred_proj_copy(out, cap, rel ? rel : "");
    if (!rel || !*rel)
        return bred_proj_copy(out, cap, base);

    size_t blen = strlen(base);
    while (blen > 1u && base[blen - 1u] == '/')
        blen--;
    while (*rel == '/')
        rel++;
    size_t rlen = strlen(rel);
    if (rlen == 0) {
        if (blen >= cap)
            return false;
        memcpy(out, base, blen);
        out[blen] = '\0';
        return true;
    }

    bool   need_slash = !(blen == 1u && base[0] == '/');
    size_t total      = blen + (need_slash ? 1u : 0u) + rlen;
    if (total >= cap || total > (size_t)PTRDIFF_MAX - 1u)
        return false;

    memcpy(out, base, blen);
    size_t pos = blen;
    if (need_slash)
        out[pos++] = '/';
    memcpy(out + pos, rel, rlen);
    out[pos + rlen] = '\0';
    return true;
}

bool bred_project_normalize_path(const char* in, char* out, size_t cap) {
    if (!out || cap < 2u)
        return false;
    out[0] = '\0';

    const char* src                          = (in && *in) ? in : ".";
    char        expanded[BRED_PATH_CAP * 2u] = {};
    if (src[0] == '~' && (src[1] == '/' || src[1] == '\0')) {
        const char* home = getenv("HOME");
        if (home && *home) {
            if (!bred_project_path_join(home, src + (src[1] == '/' ? 2 : 1), expanded, sizeof(expanded)))
                return false;
        } else {
            if (!bred_proj_copy(expanded, sizeof(expanded), src))
                return false;
        }
    } else {
        if (!bred_proj_copy(expanded, sizeof(expanded), src))
            return false;
    }

    char combined[BRED_PATH_CAP * 2u] = {};
    if (expanded[0] == '/') {
        if (!bred_proj_copy(combined, sizeof(combined), expanded))
            return false;
    } else {
        char cwd[BRED_PATH_CAP] = {};
        if (!getcwd(cwd, sizeof(cwd)))
            return false;
        if (!bred_project_path_join(cwd, expanded, combined, sizeof(combined)))
            return false;
    }

    const char* seg_starts[128] = {};
    size_t      seg_lens[128]   = {};
    size_t      seg_count       = 0;

    const char* p = combined;
    while (*p) {
        while (*p == '/')
            p++;
        if (!*p)
            break;
        const char* seg = p;
        while (*p && *p != '/')
            p++;
        size_t slen = (size_t)(p - seg);
        if (slen == 1u && seg[0] == '.')
            continue;
        if (slen == 2u && seg[0] == '.' && seg[1] == '.') {
            if (seg_count > 0)
                seg_count--;
            continue;
        }
        if (seg_count >= 128u)
            return false;
        seg_starts[seg_count] = seg;
        seg_lens[seg_count]   = slen;
        seg_count++;
    }

    if (seg_count == 0) {
        out[0] = '/';
        out[1] = '\0';
        return true;
    }

    size_t pos = 0;
    for (size_t i = 0; i < seg_count; ++i) {
        if (pos + 1u + seg_lens[i] >= cap)
            return false;
        out[pos++] = '/';
        memcpy(out + pos, seg_starts[i], seg_lens[i]);
        pos += seg_lens[i];
    }
    out[pos] = '\0';
    return true;
}

static bool bred_parent_dir(const char* path, char* out, size_t cap) {
    char norm[BRED_PATH_CAP] = {};
    if (!bred_project_normalize_path(path, norm, sizeof(norm)))
        return false;
    if (strcmp(norm, "/") == 0)
        return bred_proj_copy(out, cap, "/");
    char* slash = strrchr(norm, '/');
    if (!slash)
        return bred_proj_copy(out, cap, "/");
    if (slash == norm)
        return bred_proj_copy(out, cap, "/");
    *slash = '\0';
    return bred_proj_copy(out, cap, norm);
}

static bool bred_is_dir_path(const char* path) {
    if (!path || !*path)
        return false;
    struct stat st = {};
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

static bool bred_path_exists(const char* path) {
    if (!path || !*path)
        return false;
    struct stat st = {};
    return stat(path, &st) == 0;
}

static bool bred_active_start_dir(const BredEditor* ed, char* out, size_t cap) {
    char raw[BRED_PATH_CAP] = {};
    if (ed && ed->buffer_count > 0) {
        size_t idx = 0;
        if (ed->pane_count > 0 && ed->active_pane < ed->pane_count &&
            ed->panes[ed->active_pane].buffer_idx < ed->buffer_count) {
            idx = ed->panes[ed->active_pane].buffer_idx;
        }
        const BredBuffer* buf = &ed->buffers[idx];
        if (buf->path[0] != '\0') {
            if (buf->kind == BRED_BUF_DIRED || bred_is_dir_path(buf->path)) {
                bred_proj_copy(raw, sizeof(raw), buf->path);
            } else {
                bred_parent_dir(buf->path, raw, sizeof(raw));
            }
        }
    }
    if (!raw[0])
        bred_proj_copy(raw, sizeof(raw), ".");
    return bred_project_normalize_path(raw, out, cap);
}

void bred_editor_set_project_root(BredEditor* ed, const char* root_path) {
    if (!ed)
        return;
    if (!root_path || !*root_path) {
        ed->project_root[0] = '\0';
        return;
    }
    char norm[BRED_PATH_CAP] = {};
    if (bred_project_normalize_path(root_path, norm, sizeof(norm))) {
        bred_proj_copy(ed->project_root, sizeof(ed->project_root), norm);
    }
}

static const BredBuffer* bred_active_buffer_const(const BredEditor* ed) {
    if (!ed || ed->buffer_count == 0)
        return nullptr;
    size_t idx = 0;
    if (ed->pane_count > 0 && ed->active_pane < ed->pane_count &&
        ed->panes[ed->active_pane].buffer_idx < ed->buffer_count) {
        idx = ed->panes[ed->active_pane].buffer_idx;
    }
    return &ed->buffers[idx];
}

static bool bred_buffer_dir(const BredBuffer* buf, char* out, size_t cap) {
    if (!buf || buf->path[0] == '\0' || !out || cap == 0)
        return false;
    char norm[BRED_PATH_CAP] = {};
    if (!bred_project_normalize_path(buf->path, norm, sizeof(norm)))
        return false;
    if (buf->kind == BRED_BUF_DIRED || bred_is_dir_path(norm)) {
        return bred_proj_copy(out, cap, norm);
    }
    return bred_parent_dir(norm, out, cap);
}

bool bred_project_find_marker_root(const char* dir_path, char* out, size_t cap) {
    if (!dir_path || !*dir_path || !out || cap == 0)
        return false;
    out[0] = '\0';

    char cur[BRED_PATH_CAP] = {};
    if (!bred_project_normalize_path(dir_path, cur, sizeof(cur)))
        return false;
    struct stat st = {};
    if (stat(cur, &st) == 0 && !S_ISDIR(st.st_mode)) {
        char parent[BRED_PATH_CAP] = {};
        if (!bred_parent_dir(cur, parent, sizeof(parent)))
            return false;
        bred_proj_copy(cur, sizeof(cur), parent);
    }

    static const char* const MARKERS[] = {
        ".git",
        "MODULE.bazel",
        "WORKSPACE.bazel",
        "WORKSPACE",
        "GNUmakefile",
        "makefile",
        "Makefile",
        "Cargo.toml",
        "package.json",
        ".bred-project",
    };

    for (;;) {
        for (size_t i = 0; i < sizeof(MARKERS) / sizeof(MARKERS[0]); ++i) {
            char probe[BRED_PATH_CAP] = {};
            if (bred_project_path_join(cur, MARKERS[i], probe, sizeof(probe)) && bred_path_exists(probe)) {
                return bred_proj_copy(out, cap, cur);
            }
        }
        if (strcmp(cur, "/") == 0)
            break;
        char next[BRED_PATH_CAP] = {};
        if (!bred_parent_dir(cur, next, sizeof(next)) || strcmp(next, cur) == 0)
            break;
        bred_proj_copy(cur, sizeof(cur), next);
    }
    return false;
}

bool bred_project_set_transient_dir(BredEditor* ed, const char* dir_path) {
    if (!ed)
        return false;
    if (!dir_path || !*dir_path) {
        bred_project_clear_transient_dir(ed);
        return true;
    }
    char norm[BRED_PATH_CAP] = {};
    if (!bred_project_normalize_path(dir_path, norm, sizeof(norm))) {
        snprintf(ed->echo, sizeof(ed->echo), "Invalid directory path");
        ed->bell_triggered = true;
        return false;
    }
    struct stat st = {};
    if (stat(norm, &st) == 0 && !S_ISDIR(st.st_mode)) {
        char parent[BRED_PATH_CAP] = {};
        if (!bred_parent_dir(norm, parent, sizeof(parent))) {
            snprintf(ed->echo, sizeof(ed->echo), "Invalid directory path");
            ed->bell_triggered = true;
            return false;
        }
        bred_proj_copy(norm, sizeof(norm), parent);
    }
    if (!bred_is_dir_path(norm)) {
        snprintf(ed->echo, sizeof(ed->echo), "Not a directory: %.180s", norm);
        ed->bell_triggered = true;
        return false;
    }
    bred_proj_copy(ed->transient_project_dir, sizeof(ed->transient_project_dir), norm);
    snprintf(ed->echo, sizeof(ed->echo), "Transient project dir: %.180s", norm);
    return true;
}

void bred_project_clear_transient_dir(BredEditor* ed) {
    if (!ed)
        return;
    char old_dir[BRED_PATH_CAP] = {};
    bred_proj_copy(old_dir, sizeof(old_dir), ed->transient_project_dir);
    ed->transient_project_dir[0] = '\0';

    for (size_t i = 0; i < ed->buffer_count; ++i) {
        BredBuffer* b = &ed->buffers[i];
        if (b->project_dir[0] == '\0')
            continue;
        bool own_marker                 = false;
        char buf_dir[BRED_PATH_CAP]     = {};
        char marker_root[BRED_PATH_CAP] = {};
        if (b->path[0] != '\0' && bred_buffer_dir(b, buf_dir, sizeof(buf_dir)) &&
            bred_project_find_marker_root(buf_dir, marker_root, sizeof(marker_root)) &&
            strcmp(marker_root, b->project_dir) == 0) {
            own_marker = true;
        }
        if (!own_marker &&
            (b->kind != BRED_BUF_DIRED || (old_dir[0] != '\0' && strcmp(b->project_dir, old_dir) == 0))) {
            b->project_dir[0] = '\0';
        }
    }
    snprintf(ed->echo, sizeof(ed->echo), "Cleared transient project directory");
}

void bred_project_on_buffer_opened(BredEditor* ed, BredBuffer* buf) {
    if (!ed || !buf || buf->path[0] == '\0')
        return;
    char buf_dir[BRED_PATH_CAP] = {};
    if (!bred_buffer_dir(buf, buf_dir, sizeof(buf_dir)))
        return;
    char marker_root[BRED_PATH_CAP] = {};
    if (bred_project_find_marker_root(buf_dir, marker_root, sizeof(marker_root))) {
        bred_proj_copy(buf->project_dir, sizeof(buf->project_dir), marker_root);
        if (ed->transient_project_dir[0] == '\0') {
            bred_proj_copy(ed->transient_project_dir, sizeof(ed->transient_project_dir), marker_root);
        }
    } else if (ed->transient_project_dir[0] != '\0') {
        bred_proj_copy(buf->project_dir, sizeof(buf->project_dir), ed->transient_project_dir);
    } else {
        buf->project_dir[0] = '\0';
    }
}

bool bred_project_detect_root(const BredEditor* ed, char* out, size_t cap) {
    if (!out || cap == 0)
        return false;
    /* 1. Hard project root */
    if (ed && ed->project_root[0] != '\0') {
        return bred_project_normalize_path(ed->project_root, out, cap);
    }

    /* 2. Active buffer's own distinct project root */
    const BredBuffer* buf = bred_active_buffer_const(ed);
    if (buf && buf->path[0] != '\0') {
        char buf_dir[BRED_PATH_CAP]     = {};
        char marker_root[BRED_PATH_CAP] = {};
        if (bred_buffer_dir(buf, buf_dir, sizeof(buf_dir)) &&
            bred_project_find_marker_root(buf_dir, marker_root, sizeof(marker_root))) {
            return bred_proj_copy(out, cap, marker_root);
        }
    }

    /* 3. Buffer / transient project dir */
    if (buf && buf->project_dir[0] != '\0') {
        return bred_project_normalize_path(buf->project_dir, out, cap);
    }
    if (ed && ed->transient_project_dir[0] != '\0') {
        return bred_project_normalize_path(ed->transient_project_dir, out, cap);
    }

    /* 4. Active dir fallback */
    char start[BRED_PATH_CAP] = {};
    if (!bred_active_start_dir(ed, start, sizeof(start)))
        return false;
    char marker_root[BRED_PATH_CAP] = {};
    if (bred_project_find_marker_root(start, marker_root, sizeof(marker_root))) {
        return bred_proj_copy(out, cap, marker_root);
    }
    return bred_proj_copy(out, cap, start);
}

/* ── #96: Dired Directory Browser ──────────────────────────────────────────── */

static int bred_dired_entry_cmp(const void* a, const void* b) {
    const BredDiredEntry* ea = (const BredDiredEntry*)a;
    const BredDiredEntry* eb = (const BredDiredEntry*)b;
    if (ea->is_dir != eb->is_dir)
        return ea->is_dir ? -1 : 1;
    return strcmp(ea->name, eb->name);
}

static void bred_format_mode_bits(uint32_t m, bool is_dir, bool is_link, char out[11]) {
    out[0]  = is_dir ? 'd' : (is_link ? 'l' : '-');
    out[1]  = (m & S_IRUSR) ? 'r' : '-';
    out[2]  = (m & S_IWUSR) ? 'w' : '-';
    out[3]  = (m & S_IXUSR) ? 'x' : '-';
    out[4]  = (m & S_IRGRP) ? 'r' : '-';
    out[5]  = (m & S_IWGRP) ? 'w' : '-';
    out[6]  = (m & S_IXGRP) ? 'x' : '-';
    out[7]  = (m & S_IROTH) ? 'r' : '-';
    out[8]  = (m & S_IWOTH) ? 'w' : '-';
    out[9]  = (m & S_IXOTH) ? 'x' : '-';
    out[10] = '\0';
}

static void bred_make_dired_buf_name(const char* dir_path, char out[BRED_NAME_CAP]) {
    size_t len = strlen(dir_path);
    if (len <= 52u) {
        snprintf(out, BRED_NAME_CAP, "*dired: %.52s*", dir_path);
    } else {
        snprintf(out, BRED_NAME_CAP, "*dired: ...%.49s*", dir_path + len - 49u);
    }
}

static bool bred_dired_populate(BredBuffer* buf, const char* dir_path) {
    DIR* d = opendir(dir_path);
    if (!d)
        return false;

    BredDiredEntry* items = nullptr;
    size_t          count = 0;
    size_t          cap   = 0;

    struct dirent* ent = nullptr;
    while ((ent = readdir(d)) != nullptr) {
        const char* name = ent->d_name;
        if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0)
            continue;
        if (count == cap) {
            size_t next = cap ? cap * 2u : 32u;
            if (next > (size_t)PTRDIFF_MAX / sizeof(BredDiredEntry)) {
                free(items);
                closedir(d);
                return false;
            }
            BredDiredEntry* grown = realloc(items, next * sizeof(BredDiredEntry));
            if (!grown) {
                free(items);
                closedir(d);
                return false;
            }
            items = grown;
            cap   = next;
        }

        BredDiredEntry item = {};
        bred_proj_copy(item.name, sizeof(item.name), name);

        char full[BRED_PATH_CAP] = {};
        if (bred_project_path_join(dir_path, name, full, sizeof(full))) {
            struct stat lst = {};
            if (lstat(full, &lst) == 0) {
                item.mode = (uint32_t)lst.st_mode;
                item.size = lst.st_size > 0 ? (uint64_t)lst.st_size : 0u;
                if (S_ISDIR(lst.st_mode)) {
                    item.is_dir = true;
                } else if (S_ISLNK(lst.st_mode)) {
                    struct stat st = {};
                    if (stat(full, &st) == 0 && S_ISDIR(st.st_mode)) {
                        item.is_dir = true;
                    }
                }
            }
        }
        items[count++] = item;
    }
    closedir(d);

    if (count > 1u) {
        qsort(items, count, sizeof(BredDiredEntry), bred_dired_entry_cmp);
    }

    BredProjText tb = {};
    bred_tb_appendf(
        &tb, "; *dired: %.200s*  (n/p move, RET open, ^ up, g refresh, + mkdir, D delete, q quit)\n", dir_path);
    bred_tb_appendf(&tb, "; Directory: %.240s  (%zu %s)\n", dir_path, count, count == 1u ? "entry" : "entries");
    if (count == 0) {
        bred_tb_appendf(&tb, "  (empty directory)\n");
    } else {
        for (size_t i = 0; i < count; ++i) {
            char perms[11] = {};
            bool is_link   = S_ISLNK((mode_t)items[i].mode);
            bred_format_mode_bits(items[i].mode, items[i].is_dir, is_link, perms);
            if (items[i].is_dir) {
                bred_tb_appendf(&tb, "  %s  [dir]            -  %.250s/\n", perms, items[i].name);
            } else {
                bred_tb_appendf(
                    &tb, "  %s  [file]  %10llu  %.250s\n", perms, (unsigned long long)items[i].size, items[i].name);
            }
        }
    }

    buf->read_only = false;
    bool ok        = bred_buffer_set_text(buf, tb.buf ? tb.buf : "");
    free(tb.buf);
    if (!ok) {
        free(items);
        return false;
    }

    free(buf->dired_entries);
    buf->dired_entries     = items;
    buf->dired_entry_count = count;
    buf->dired_entry_cap   = cap;
    buf->kind              = BRED_BUF_DIRED;
    buf->mode              = BRED_MODE_FUNDAMENTAL;
    buf->read_only         = true;
    buf->dirty             = false;
    bred_proj_copy(buf->path, sizeof(buf->path), dir_path);
    bred_make_dired_buf_name(dir_path, buf->name);
    return true;
}

static size_t bred_find_dired_buffer(const BredEditor* ed, const char* norm_dir) {
    for (size_t i = 0; i < ed->buffer_count; ++i) {
        if (ed->buffers[i].kind == BRED_BUF_DIRED && strcmp(ed->buffers[i].path, norm_dir) == 0) {
            return i;
        }
    }
    return BRED_INVALID_IDX;
}

static void bred_record_prev_normal_buffer(BredEditor* ed, size_t target_idx) {
    const BredPane* ap = bred_editor_active_pane(ed);
    if (!ap || ap->buffer_idx >= ed->buffer_count || ap->buffer_idx == target_idx)
        return;
    const BredBuffer* cur = &ed->buffers[ap->buffer_idx];
    if (cur->kind == BRED_BUF_NORMAL && strcmp(cur->name, "*help*") != 0 && strcmp(cur->name, "*buffers*") != 0) {
        ed->help_prev_buffer_idx = ap->buffer_idx;
    }
}

size_t bred_dired_open(BredEditor* ed, const char* dir_path) {
    if (!ed)
        return BRED_INVALID_IDX;
    char norm[BRED_PATH_CAP] = {};
    if (dir_path && *dir_path) {
        if (!bred_project_normalize_path(dir_path, norm, sizeof(norm))) {
            snprintf(ed->echo, sizeof(ed->echo), "Invalid directory path");
            ed->bell_triggered = true;
            return BRED_INVALID_IDX;
        }
    } else if (!bred_active_start_dir(ed, norm, sizeof(norm))) {
        snprintf(ed->echo, sizeof(ed->echo), "Cannot resolve current directory");
        ed->bell_triggered = true;
        return BRED_INVALID_IDX;
    }

    if (!bred_is_dir_path(norm)) {
        snprintf(ed->echo, sizeof(ed->echo), "Not a directory: %.180s", norm);
        ed->bell_triggered = true;
        return BRED_INVALID_IDX;
    }

    size_t idx = bred_find_dired_buffer(ed, norm);
    if (idx == BRED_INVALID_IDX) {
        char bname[BRED_NAME_CAP] = {};
        bred_make_dired_buf_name(norm, bname);
        idx = bred_editor_find_or_create_buffer(ed, bname);
        if (idx == BRED_INVALID_IDX)
            return BRED_INVALID_IDX;
    }

    bred_record_prev_normal_buffer(ed, idx);

    BredBuffer* buf = &ed->buffers[idx];
    if (!bred_dired_populate(buf, norm)) {
        snprintf(ed->echo, sizeof(ed->echo), "Failed to open directory: %.180s", norm);
        ed->bell_triggered = true;
        return BRED_INVALID_IDX;
    }

    bred_proj_copy(buf->project_dir, sizeof(buf->project_dir), norm);
    bred_proj_copy(ed->transient_project_dir, sizeof(ed->transient_project_dir), norm);

    buf->cursor_line = (size_t)BRED_DIRED_HEADER_LINES;
    buf->cursor_col  = 0;
    buf->goal_col    = 0;
    if (buf->cursor_line >= buf->line_count)
        buf->cursor_line = buf->line_count > 0 ? buf->line_count - 1u : 0u;

    bred_editor_switch_to_buffer_idx(ed, idx);
    bred_editor_sync_pane_from_buf(ed);
    snprintf(ed->echo, sizeof(ed->echo), "Dired: %.200s (%zu entries)", norm, buf->dired_entry_count);
    return idx;
}

bool bred_dired_refresh(BredEditor* ed, BredBuffer* buf) {
    if (!ed || !buf || buf->kind != BRED_BUF_DIRED || !buf->path[0])
        return false;
    bred_editor_sync_buf_from_pane(ed);

    char   prev_name[256] = {};
    size_t cur_line       = buf->cursor_line;
    if (cur_line >= (size_t)BRED_DIRED_HEADER_LINES) {
        size_t eidx = cur_line - (size_t)BRED_DIRED_HEADER_LINES;
        if (eidx < buf->dired_entry_count) {
            bred_proj_copy(prev_name, sizeof(prev_name), buf->dired_entries[eidx].name);
        }
    }

    char dir_copy[BRED_PATH_CAP] = {};
    bred_proj_copy(dir_copy, sizeof(dir_copy), buf->path);
    if (!bred_dired_populate(buf, dir_copy)) {
        snprintf(ed->echo, sizeof(ed->echo), "Dired refresh failed");
        ed->bell_triggered = true;
        return false;
    }

    size_t target = (size_t)BRED_DIRED_HEADER_LINES;
    if (buf->dired_entry_count > 0) {
        bool found = false;
        if (prev_name[0]) {
            for (size_t i = 0; i < buf->dired_entry_count; ++i) {
                if (strcmp(buf->dired_entries[i].name, prev_name) == 0) {
                    target = (size_t)BRED_DIRED_HEADER_LINES + i;
                    found  = true;
                    break;
                }
            }
        }
        if (!found) {
            size_t max_l = (size_t)BRED_DIRED_HEADER_LINES + buf->dired_entry_count - 1u;
            target       = cur_line < (size_t)BRED_DIRED_HEADER_LINES ? (size_t)BRED_DIRED_HEADER_LINES : cur_line;
            if (target > max_l)
                target = max_l;
        }
    }
    if (target >= buf->line_count && buf->line_count > 0)
        target = buf->line_count - 1u;

    buf->cursor_line = target;
    buf->cursor_col  = 0;
    buf->goal_col    = 0;
    bred_editor_sync_pane_from_buf(ed);
    snprintf(ed->echo, sizeof(ed->echo), "Refreshed %.200s", dir_copy);
    return true;
}

static const BredDiredEntry* bred_dired_selected_entry(BredEditor* ed, const BredBuffer* buf) {
    if (!ed || !buf || buf->kind != BRED_BUF_DIRED || buf->dired_entry_count == 0)
        return nullptr;
    bred_editor_sync_buf_from_pane(ed);
    if (buf->cursor_line < (size_t)BRED_DIRED_HEADER_LINES)
        return nullptr;
    size_t idx = buf->cursor_line - (size_t)BRED_DIRED_HEADER_LINES;
    if (idx >= buf->dired_entry_count)
        return nullptr;
    return &buf->dired_entries[idx];
}

static size_t bred_find_dired_for_action_dir(const BredEditor* ed) {
    if (!ed || !ed->dired_action_dir[0])
        return BRED_INVALID_IDX;
    return bred_find_dired_buffer(ed, ed->dired_action_dir);
}

bool bred_dired_create_dir(BredEditor* ed, const char* name) {
    if (!ed || !name || !*name) {
        if (ed) {
            snprintf(ed->echo, sizeof(ed->echo), "Directory name is empty");
            ed->bell_triggered = true;
        }
        return false;
    }

    char base[BRED_PATH_CAP] = {};
    if (ed->dired_action_dir[0]) {
        bred_proj_copy(base, sizeof(base), ed->dired_action_dir);
    } else {
        BredBuffer* buf = bred_editor_active_buffer(ed);
        if (buf && buf->kind == BRED_BUF_DIRED)
            bred_proj_copy(base, sizeof(base), buf->path);
        else
            bred_active_start_dir(ed, base, sizeof(base));
    }

    char target[BRED_PATH_CAP] = {};
    if (name[0] == '/') {
        if (!bred_project_normalize_path(name, target, sizeof(target)))
            return false;
    } else {
        char joined[BRED_PATH_CAP] = {};
        if (!bred_project_path_join(base, name, joined, sizeof(joined)) ||
            !bred_project_normalize_path(joined, target, sizeof(target))) {
            snprintf(ed->echo, sizeof(ed->echo), "Invalid directory path");
            ed->bell_triggered = true;
            return false;
        }
    }

    if (mkdir(target, 0755) != 0) {
        snprintf(ed->echo, sizeof(ed->echo), "mkdir failed: %.180s", target);
        ed->bell_triggered = true;
        return false;
    }

    size_t didx = bred_find_dired_for_action_dir(ed);
    if (didx == BRED_INVALID_IDX) {
        BredBuffer* cur = bred_editor_active_buffer(ed);
        if (cur && cur->kind == BRED_BUF_DIRED)
            bred_dired_refresh(ed, cur);
    } else {
        bred_dired_refresh(ed, &ed->buffers[didx]);
    }
    snprintf(ed->echo, sizeof(ed->echo), "Created directory %.180s", target);
    return true;
}

bool bred_dired_confirm_delete(BredEditor* ed) {
    if (!ed || !ed->dired_delete_path[0])
        return false;

    int rc = ed->dired_delete_is_dir ? rmdir(ed->dired_delete_path) : remove(ed->dired_delete_path);
    if (rc != 0) {
        snprintf(
            ed->echo, sizeof(ed->echo), "Delete failed (non-empty dir or permission): %.140s", ed->dired_delete_path);
        ed->bell_triggered       = true;
        ed->dired_delete_path[0] = '\0';
        return false;
    }

    char deleted[BRED_PATH_CAP] = {};
    bred_proj_copy(deleted, sizeof(deleted), ed->dired_delete_path);
    ed->dired_delete_path[0] = '\0';
    ed->dired_delete_is_dir  = false;

    size_t didx = bred_find_dired_for_action_dir(ed);
    if (didx != BRED_INVALID_IDX) {
        bred_dired_refresh(ed, &ed->buffers[didx]);
    } else {
        BredBuffer* cur = bred_editor_active_buffer(ed);
        if (cur && cur->kind == BRED_BUF_DIRED)
            bred_dired_refresh(ed, cur);
    }
    snprintf(ed->echo, sizeof(ed->echo), "Deleted %.180s", deleted);
    return true;
}

static bool bred_dired_step(BredEditor* ed, BredBuffer* buf, int delta) {
    bred_editor_sync_buf_from_pane(ed);
    if (buf->dired_entry_count == 0) {
        buf->cursor_line = buf->line_count > (size_t)BRED_DIRED_HEADER_LINES ? (size_t)BRED_DIRED_HEADER_LINES : 0u;
        buf->cursor_col  = 0;
        bred_editor_sync_pane_from_buf(ed);
        return true;
    }
    size_t min_l = (size_t)BRED_DIRED_HEADER_LINES;
    size_t max_l = min_l + buf->dired_entry_count - 1u;
    size_t cur   = buf->cursor_line;
    if (cur < min_l) {
        cur = min_l;
    } else if (delta > 0) {
        if (cur < max_l)
            cur++;
    } else if (delta < 0) {
        if (cur > min_l)
            cur--;
    }
    if (cur > max_l)
        cur = max_l;
    buf->cursor_line = cur;
    buf->cursor_col  = 0;
    buf->goal_col    = 0;
    bred_editor_sync_pane_from_buf(ed);
    return true;
}

/* ── #96: Recursive Workspace Walker & Fuzzy Finder ────────────────────────── */

static bool bred_should_skip_dir_name(const char* name) {
    if (!name || !*name)
        return true;
    if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0)
        return true;
    if (strcmp(name, ".git") == 0 || strncmp(name, "bazel-", 6) == 0)
        return true;
    if (name[0] == '.')
        return true;
    return false;
}

static bool bred_has_suffix_ci(const char* s, const char* suf) {
    size_t sl = strlen(s);
    size_t fl = strlen(suf);
    if (sl < fl)
        return false;
    for (size_t i = 0; i < fl; ++i) {
        if (tolower((unsigned char)s[sl - fl + i]) != tolower((unsigned char)suf[i]))
            return false;
    }
    return true;
}

static bool bred_should_skip_file_name(const char* name) {
    if (!name || !*name)
        return true;
    if (strcmp(name, ".DS_Store") == 0)
        return true;
    if (bred_has_suffix_ci(name, ".o") || bred_has_suffix_ci(name, ".a") || bred_has_suffix_ci(name, ".so") ||
        bred_has_suffix_ci(name, ".dylib") || bred_has_suffix_ci(name, ".pyc")) {
        return true;
    }
    return false;
}

typedef struct {
    char** items;
    size_t count;
    size_t cap;
    size_t max_files;
} BredFileCollector;

static bool bred_collector_push(BredFileCollector* col, const char* rel) {
    if (col->count >= col->max_files)
        return false;
    if (col->count == col->cap) {
        size_t next = col->cap ? col->cap * 2u : 64u;
        if (next > col->max_files)
            next = col->max_files;
        if (next > (size_t)PTRDIFF_MAX / sizeof(char*))
            return false;
        char** grown = realloc(col->items, next * sizeof(char*));
        if (!grown)
            return false;
        col->items = grown;
        col->cap   = next;
    }
    char* copy = bred_proj_strdup(rel);
    if (!copy)
        return false;
    col->items[col->count++] = copy;
    return true;
}

static void bred_walk_dir_rec(const char* root, const char* rel_prefix, int depth, BredFileCollector* col) {
    if (depth > BRED_PROJECT_MAX_DEPTH || col->count >= col->max_files)
        return;

    char dir_full[BRED_PATH_CAP] = {};
    if (rel_prefix && *rel_prefix) {
        if (!bred_project_path_join(root, rel_prefix, dir_full, sizeof(dir_full)))
            return;
    } else {
        if (!bred_proj_copy(dir_full, sizeof(dir_full), root))
            return;
    }

    DIR* d = opendir(dir_full);
    if (!d)
        return;

    struct dirent* ent = nullptr;
    while ((ent = readdir(d)) != nullptr && col->count < col->max_files) {
        const char* name = ent->d_name;
        if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0)
            continue;

        char full[BRED_PATH_CAP] = {};
        if (!bred_project_path_join(dir_full, name, full, sizeof(full)))
            continue;

        struct stat lst = {};
        if (lstat(full, &lst) != 0)
            continue;
        if (S_ISLNK(lst.st_mode))
            continue;

        char rel[BRED_PATH_CAP] = {};
        if (rel_prefix && *rel_prefix) {
            if (!bred_project_path_join(rel_prefix, name, rel, sizeof(rel)))
                continue;
        } else {
            if (!bred_proj_copy(rel, sizeof(rel), name))
                continue;
        }

        if (S_ISDIR(lst.st_mode)) {
            if (bred_should_skip_dir_name(name))
                continue;
            bred_walk_dir_rec(root, rel, depth + 1, col);
        } else if (S_ISREG(lst.st_mode)) {
            if (bred_should_skip_file_name(name))
                continue;
            bred_collector_push(col, rel);
        }
    }
    closedir(d);
}

static int bred_proj_cmp_str(const void* a, const void* b) {
    const char* sa = *(const char* const*)a;
    const char* sb = *(const char* const*)b;
    return strcmp(sa, sb);
}

bool bred_project_collect_files(const char* root, char*** out_files, size_t* out_count, size_t max_files) {
    if (!root || !*root || !out_files || !out_count)
        return false;
    *out_files = nullptr;
    *out_count = 0;

    char norm[BRED_PATH_CAP] = {};
    if (!bred_project_normalize_path(root, norm, sizeof(norm)) || !bred_is_dir_path(norm))
        return false;

    BredFileCollector col = {
        .max_files = max_files > 0 ? max_files : BRED_PROJECT_MAX_FILES,
    };
    bred_walk_dir_rec(norm, "", 0, &col);
    if (col.count > 1u) {
        qsort(col.items, col.count, sizeof(char*), bred_proj_cmp_str);
    }
    *out_files = col.items;
    *out_count = col.count;
    return true;
}

void bred_project_files_free(char** files, size_t count) {
    if (!files)
        return;
    for (size_t i = 0; i < count; ++i)
        free(files[i]);
    free(files);
}

static bool bred_fuzzy_score_from(const char* query, const char* cand, size_t start_off, size_t base_off, int* out) {
    size_t clen = strlen(cand);
    if (!query || !*query) {
        *out = -(int)(clen / 4u);
        return true;
    }

    int    score      = 0;
    size_t qi         = 0;
    size_t prev_match = SIZE_MAX;

    for (size_t ci = start_off; ci < clen && query[qi] != '\0'; ++ci) {
        unsigned char qc = (unsigned char)query[qi];
        unsigned char cc = (unsigned char)cand[ci];
        if (tolower(qc) != tolower(cc))
            continue;

        int char_score = 10;
        if (qc == cc)
            char_score += 2;
        if (prev_match != SIZE_MAX && ci == prev_match + 1u) {
            char_score += 15;
        } else if (prev_match != SIZE_MAX) {
            size_t gap = ci - prev_match - 1u;
            int    pen = gap > 10u ? 10 : (int)gap;
            char_score -= pen;
        }
        if (ci == 0) {
            char_score += 20;
        } else {
            char prev = cand[ci - 1u];
            if (prev == '/' || prev == '_' || prev == '-' || prev == '.' || prev == ' ') {
                char_score += 20;
            } else if (islower((unsigned char)prev) && isupper(cc)) {
                char_score += 16;
            }
        }
        if (ci >= base_off)
            char_score += 10;

        score += char_score;
        prev_match = ci;
        qi++;
    }

    if (query[qi] != '\0')
        return false;
    score -= (int)(clen / 4u);
    *out = score;
    return true;
}

bool bred_fuzzy_score(const char* query, const char* candidate, int* out_score) {
    if (!candidate)
        return false;
    const char* slash    = strrchr(candidate, '/');
    size_t      base_off = slash ? (size_t)(slash - candidate + 1) : 0u;

    int  s1  = 0;
    bool ok1 = bred_fuzzy_score_from(query ? query : "", candidate, 0u, base_off, &s1);
    int  s2  = 0;
    bool ok2 = (base_off > 0u) && bred_fuzzy_score_from(query ? query : "", candidate, base_off, base_off, &s2);

    if (!ok1 && !ok2)
        return false;
    int best = ok1 ? s1 : s2;
    if (ok2 && (!ok1 || s2 > best))
        best = s2;
    if (out_score)
        *out_score = best;
    return true;
}

typedef struct {
    const char* path;
    int         score;
} BredFuzzyMatch;

static int bred_fuzzy_match_cmp(const void* a, const void* b) {
    const BredFuzzyMatch* ma = (const BredFuzzyMatch*)a;
    const BredFuzzyMatch* mb = (const BredFuzzyMatch*)b;
    if (ma->score != mb->score)
        return (mb->score > ma->score) ? 1 : -1;
    size_t la = strlen(ma->path);
    size_t lb = strlen(mb->path);
    if (la != lb)
        return (la < lb) ? -1 : 1;
    return strcmp(ma->path, mb->path);
}

void bred_project_find_file_clear(BredEditor* ed) {
    if (!ed)
        return;
    bred_project_files_free(ed->project_files, ed->project_file_count);
    ed->project_files          = nullptr;
    ed->project_file_count     = 0;
    ed->project_active_root[0] = '\0';
}

void bred_project_update_fuzzy_candidates(BredEditor* ed) {
    if (!ed || ed->mini_mode != BRED_MINI_PROJECT_FIND_FILE)
        return;
    bred_minibuffer_clear_candidates(ed);
    if (ed->project_file_count == 0)
        return;

    size_t n = ed->project_file_count;
    if (n > (size_t)PTRDIFF_MAX / sizeof(BredFuzzyMatch))
        return;
    BredFuzzyMatch* matches = malloc(n * sizeof(BredFuzzyMatch));
    if (!matches)
        return;

    size_t mcount = 0;
    for (size_t i = 0; i < n; ++i) {
        int score = 0;
        if (bred_fuzzy_score(ed->mini_input, ed->project_files[i], &score)) {
            matches[mcount++] = (BredFuzzyMatch){.path = ed->project_files[i], .score = score};
        }
    }

    if (mcount > 1u) {
        qsort(matches, mcount, sizeof(BredFuzzyMatch), bred_fuzzy_match_cmp);
    }

    size_t limit = mcount < (size_t)BRED_FUZZY_CAND_LIMIT ? mcount : (size_t)BRED_FUZZY_CAND_LIMIT;
    for (size_t i = 0; i < limit; ++i) {
        bred_minibuffer_push_candidate(ed, matches[i].path);
    }
    free(matches);
    ed->mini_cand_index  = 0;
    ed->mini_cand_cycled = false;
}

bool bred_project_find_file_open(BredEditor* ed) {
    if (!ed)
        return false;
    bred_project_find_file_clear(ed);

    char root[BRED_PATH_CAP] = {};
    if (!bred_project_detect_root(ed, root, sizeof(root))) {
        snprintf(ed->echo, sizeof(ed->echo), "Cannot determine project root");
        ed->bell_triggered = true;
        return false;
    }

    if (!bred_project_collect_files(root, &ed->project_files, &ed->project_file_count, BRED_PROJECT_MAX_FILES)) {
        snprintf(ed->echo, sizeof(ed->echo), "Failed to scan project root: %.180s", root);
        ed->bell_triggered = true;
        return false;
    }

    bred_proj_copy(ed->project_active_root, sizeof(ed->project_active_root), root);
    bred_minibuffer_open(ed, BRED_MINI_PROJECT_FIND_FILE, "");
    bred_project_update_fuzzy_candidates(ed);
    return true;
}

/* ── #97: Diagnostic Parser, Grep, Compile, Jump-to-Error ──────────────────── */

bool bred_parse_diagnostic_line(const char* line, char* out_file, size_t file_cap, size_t* out_line, size_t* out_col) {
    if (!line || !out_file || file_cap == 0 || !out_line)
        return false;

    const char* p = line;
    while (*p == ' ' || *p == '\t')
        p++;
    if (*p == '\0' || *p == ';')
        return false;

    const char* c1 = strchr(p, ':');
    if (!c1 || c1 == p)
        return false;
    if (c1[1] == '/' && c1[2] == '/')
        return false;

    size_t flen          = (size_t)(c1 - p);
    bool   has_non_digit = false;
    for (size_t i = 0; i < flen; ++i) {
        unsigned char ch = (unsigned char)p[i];
        if (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r')
            return false;
        if (!isdigit(ch))
            has_non_digit = true;
    }
    if (!has_non_digit || flen >= file_cap)
        return false;

    const char* lp = c1 + 1;
    if (!isdigit((unsigned char)*lp))
        return false;
    size_t line_num = 0;
    while (isdigit((unsigned char)*lp)) {
        size_t d = (size_t)(*lp - '0');
        if (line_num > (SIZE_MAX - d) / 10u)
            return false;
        line_num = line_num * 10u + d;
        lp++;
    }
    if (*lp != ':' || line_num == 0)
        return false;

    size_t      col_num = 0;
    const char* cp      = lp + 1;
    if (isdigit((unsigned char)*cp)) {
        size_t cval = 0;
        while (isdigit((unsigned char)*cp)) {
            size_t d = (size_t)(*cp - '0');
            if (cval > (SIZE_MAX - d) / 10u) {
                cval = 0;
                break;
            }
            cval = cval * 10u + d;
            cp++;
        }
        if (*cp == ':' && cval > 0)
            col_num = cval;
    }

    memcpy(out_file, p, flen);
    out_file[flen] = '\0';
    *out_line      = line_num;
    if (out_col)
        *out_col = col_num;
    return true;
}

static bool bred_proj_strstr_ci(const char* hay, const char* needle) {
    if (!hay || !needle || !*needle)
        return false;
    size_t nlen = strlen(needle);
    for (const char* p = hay; *p; ++p) {
        size_t i = 0;
        while (i < nlen && p[i] && tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i]))
            i++;
        if (i == nlen)
            return true;
    }
    return false;
}

static void
bred_parse_diagnostic_meta(const char* raw_line, BredDiagSeverity* out_sev, char* out_msg, size_t msg_cap) {
    if (out_sev)
        *out_sev = BRED_DIAG_INFO;
    if (out_msg && msg_cap > 0)
        out_msg[0] = '\0';
    if (!raw_line)
        return;

    const char* p = raw_line;
    while (*p == ' ' || *p == '\t')
        p++;
    const char* c1 = strchr(p, ':');
    if (!c1)
        return;
    const char* lp = c1 + 1;
    while (isdigit((unsigned char)*lp))
        lp++;
    if (*lp != ':')
        return;
    const char* mp = lp + 1;
    const char* cp = mp;
    if (isdigit((unsigned char)*cp)) {
        while (isdigit((unsigned char)*cp))
            cp++;
        if (*cp == ':')
            mp = cp + 1;
    }
    while (*mp == ' ' || *mp == '\t')
        mp++;
    if (out_msg && msg_cap > 0)
        bred_proj_copy(out_msg, msg_cap, *mp ? mp : raw_line);

    if (out_sev) {
        if (bred_proj_strstr_ci(mp, "error:") || bred_proj_strstr_ci(mp, "fatal error:") ||
            bred_proj_strstr_ci(mp, "error ")) {
            *out_sev = BRED_DIAG_ERROR;
        } else if (bred_proj_strstr_ci(mp, "warning:") || bred_proj_strstr_ci(mp, "warning ")) {
            *out_sev = BRED_DIAG_WARNING;
        } else {
            *out_sev = BRED_DIAG_INFO;
        }
    }
}

static void bred_error_locs_clear(BredEditor* ed) {
    ed->error_loc_count = 0;
    ed->error_loc_next  = 0;
}

static bool bred_error_locs_push(BredEditor*      ed,
                                 const char*      file,
                                 size_t           line,
                                 size_t           col,
                                 size_t           result_line,
                                 BredDiagSeverity severity,
                                 const char*      message) {
    if (!ed || !file || !*file || line == 0)
        return false;
    if (ed->error_loc_count == ed->error_loc_cap) {
        size_t next = ed->error_loc_cap ? ed->error_loc_cap * 2u : 32u;
        if (next > (size_t)PTRDIFF_MAX / sizeof(BredErrorLoc))
            return false;
        BredErrorLoc* grown = realloc(ed->error_locs, next * sizeof(BredErrorLoc));
        if (!grown)
            return false;
        ed->error_locs    = grown;
        ed->error_loc_cap = next;
    }
    BredErrorLoc* slot = &ed->error_locs[ed->error_loc_count++];
    memset(slot, 0, sizeof(*slot));
    bred_proj_copy(slot->file, sizeof(slot->file), file);
    if (file[0] == '/') {
        if (!bred_project_normalize_path(file, slot->abs_path, sizeof(slot->abs_path)))
            bred_proj_copy(slot->abs_path, sizeof(slot->abs_path), file);
    } else {
        const char* base                  = ed->error_base_dir[0] ? ed->error_base_dir : ".";
        char        joined[BRED_PATH_CAP] = {};
        if (!bred_project_path_join(base, file, joined, sizeof(joined)) ||
            !bred_project_normalize_path(joined, slot->abs_path, sizeof(slot->abs_path))) {
            bred_proj_copy(slot->abs_path, sizeof(slot->abs_path), file);
        }
    }
    slot->line        = line;
    slot->col         = col;
    slot->result_line = result_line;
    slot->severity    = severity;
    if (message && *message)
        bred_proj_copy(slot->message, sizeof(slot->message), message);
    return true;
}

static bool bred_jump_to_loc(BredEditor* ed, const char* base_dir, const char* file, size_t line, size_t col) {
    if (!ed || !file || !*file)
        return false;

    char target[BRED_PATH_CAP] = {};
    if (file[0] == '/') {
        if (!bred_project_normalize_path(file, target, sizeof(target)))
            return false;
    } else {
        const char* base                  = (base_dir && *base_dir) ? base_dir : ".";
        char        joined[BRED_PATH_CAP] = {};
        if (!bred_project_path_join(base, file, joined, sizeof(joined)) ||
            !bred_project_normalize_path(joined, target, sizeof(target))) {
            return false;
        }
    }

    size_t idx = bred_editor_open_file(ed, target);
    if (idx == BRED_INVALID_IDX) {
        snprintf(ed->echo, sizeof(ed->echo), "Failed to open %.180s", target);
        ed->bell_triggered = true;
        return false;
    }

    BredBuffer* buf = bred_editor_active_buffer(ed);
    BredPane*   ap  = bred_editor_active_pane(ed);
    if (buf && ap && buf->line_count > 0) {
        size_t l = line > 0 ? line - 1u : 0u;
        if (l >= buf->line_count)
            l = buf->line_count - 1u;
        size_t c = col > 0 ? col - 1u : 0u;
        if (c > buf->lines[l].len)
            c = buf->lines[l].len;
        buf->cursor_line          = l;
        buf->cursor_col           = c;
        buf->goal_col             = c;
        ap->cursor_line           = l;
        ap->cursor_col            = c;
        ap->goal_col              = c;
        ap->ensure_cursor_visible = true;
        bred_editor_load_pane_cursor(ed);
    }
    if (!bred_project_echo_diagnostic_at_point(ed))
        snprintf(ed->echo, sizeof(ed->echo), "Jumped to %.180s:%zu", file, line);
    return true;
}

bool bred_project_jump_loc_text(struct BredEditor* ed, const char* line_text) {
    if (!ed || !line_text || !*line_text)
        return false;
    char   file[BRED_PATH_CAP] = {};
    size_t line = 0, col = 0;
    if (!bred_parse_diagnostic_line(line_text, file, sizeof(file), &line, &col))
        return false;
    const char* base =
        ed->error_base_dir[0]
            ? ed->error_base_dir
            : (ed->project_active_root[0] ? ed->project_active_root : (ed->project_root[0] ? ed->project_root : "."));
    return bred_jump_to_loc(ed, base, file, line, col);
}

static bool bred_regex_pat_has_upper(const char* s) {
    if (!s)
        return false;
    for (; *s; ++s) {
        if (isupper((unsigned char)*s))
            return true;
    }
    return false;
}

size_t bred_project_expand_capture(const char*   line_text,
                                   size_t        mstart,
                                   size_t        mend,
                                   const size_t* gstarts,
                                   const size_t* gends,
                                   uint32_t      gcount,
                                   const char*   tpl,
                                   char*         out,
                                   size_t        cap) {
    if (!out || cap == 0)
        return 0u;
    size_t pos = 0;
    if (!tpl)
        tpl = "";
    for (size_t i = 0; tpl[i] && pos + 1u < cap; ++i) {
        if (tpl[i] == '$' && tpl[i + 1u] != '\0') {
            char nxt = tpl[i + 1u];
            if (nxt == '$') {
                out[pos++] = '$';
                i++;
                continue;
            }
            if (nxt == '&' || nxt == '0') {
                size_t seg = mend > mstart ? (mend - mstart) : 0u;
                if (seg > cap - 1u - pos)
                    seg = cap - 1u - pos;
                if (line_text && seg > 0)
                    memcpy(out + pos, line_text + mstart, seg);
                pos += seg;
                i++;
                continue;
            }
            if (nxt >= '1' && nxt <= '9') {
                uint32_t gidx = (uint32_t)(nxt - '0');
                if (gidx < gcount && gstarts && gends && gends[gidx] >= gstarts[gidx]) {
                    size_t gs  = gstarts[gidx];
                    size_t ge  = gends[gidx];
                    size_t seg = ge - gs;
                    if (seg > cap - 1u - pos)
                        seg = cap - 1u - pos;
                    if (line_text && seg > 0)
                        memcpy(out + pos, line_text + gs, seg);
                    pos += seg;
                }
                i++;
                continue;
            }
        }
        out[pos++] = tpl[i];
    }
    out[pos] = '\0';
    return pos;
}

static bool
bred_project_grep_impl(struct BredEditor* ed, const char* query, bool use_regex, const char* root_override) {
    if (!ed || !query || !*query) {
        if (ed) {
            snprintf(ed->echo, sizeof(ed->echo), "Grep query is empty");
            ed->bell_triggered = true;
        }
        return false;
    }

    SummaRegex* re = nullptr;
    if (use_regex) {
        SummaRegexError rerr   = {0};
        uint32_t        rflags = bred_regex_pat_has_upper(query) ? 0u : SUMMA_REGEX_ICASE;
        re                     = summa_regex_compile(query, rflags, &rerr);
        if (!re) {
            snprintf(ed->echo, sizeof(ed->echo), "Invalid regexp: %.180s", rerr.message);
            ed->bell_triggered = true;
            return false;
        }
    }

    char root[BRED_PATH_CAP] = {};
    if (root_override && *root_override) {
        if (!bred_project_normalize_path(root_override, root, sizeof(root))) {
            if (re)
                summa_regex_free(re);
            return false;
        }
    } else if (!bred_project_detect_root(ed, root, sizeof(root))) {
        if (re)
            summa_regex_free(re);
        return false;
    }

    char** files      = nullptr;
    size_t file_count = 0;
    if (!bred_project_collect_files(root, &files, &file_count, BRED_PROJECT_MAX_FILES)) {
        if (re)
            summa_regex_free(re);
        snprintf(ed->echo, sizeof(ed->echo), "Grep failed to scan %.180s", root);
        ed->bell_triggered = true;
        return false;
    }

    bred_proj_copy(ed->last_grep_query, sizeof(ed->last_grep_query), query);
    bred_error_locs_clear(ed);
    bred_proj_copy(ed->error_base_dir, sizeof(ed->error_base_dir), root);

    BredProjText tb = {};
    bred_tb_appendf(&tb,
                    "; *grep* (%s) - \"%.120s\"  (RET/C-x ` jump, n/p step, g rerun, q quit)\n",
                    use_regex ? "regexp" : "literal",
                    query);
    bred_tb_appendf(&tb, "; Root: %.240s\n", root);

    size_t cur_line    = (size_t)BRED_RESULTS_HEADER_LINES;
    size_t match_count = 0;

    for (size_t fi = 0; fi < file_count && match_count < (size_t)BRED_GREP_MAX_MATCHES; ++fi) {
        char full[BRED_PATH_CAP] = {};
        if (!bred_project_path_join(root, files[fi], full, sizeof(full)))
            continue;

        struct stat st = {};
        if (stat(full, &st) != 0 || !S_ISREG(st.st_mode))
            continue;
        if (st.st_size <= 0 || st.st_size > (off_t)BRED_GREP_MAX_FILE_BYTES)
            continue;

        size_t sz = (size_t)st.st_size;
        if (sz > (size_t)PTRDIFF_MAX - 1u)
            continue;

        FILE* fp = fopen(full, "rb");
        if (!fp)
            continue;
        char* data = malloc(sz + 1u);
        if (!data) {
            fclose(fp);
            continue;
        }
        size_t n = fread(data, 1u, sz, fp);
        fclose(fp);
        data[n] = '\0';

        if (n == 0 || memchr(data, '\0', n) != nullptr) {
            free(data);
            continue;
        }

        size_t      line_no = 1;
        const char* p       = data;
        const char* end     = data + n;
        while (p < end && match_count < (size_t)BRED_GREP_MAX_MATCHES) {
            const char* nl   = memchr(p, '\n', (size_t)(end - p));
            size_t      llen = nl ? (size_t)(nl - p) : (size_t)(end - p);
            if (llen > 0 && p[llen - 1u] == '\r')
                llen--;

            size_t mcol = 0;
            bool   hit  = false;
            if (use_regex) {
                SummaRegexMatch rm = {0};
                if (summa_regex_find_at(re, p, llen, 0u, nullptr, 0, &rm) && rm.matched) {
                    mcol = rm.start;
                    hit  = true;
                }
            } else {
                hit = bred_search_find_on_line(p, llen, query, 0u, &mcol);
            }
            if (hit) {
                size_t snippet_len = llen > 512u ? 512u : llen;
                char   msg[256]    = {};
                size_t mlen        = llen < sizeof(msg) ? llen : sizeof(msg) - 1u;
                memcpy(msg, p, mlen);
                msg[mlen] = '\0';
                bred_tb_appendf(&tb, "%.255s:%zu:", files[fi], line_no);
                bred_tb_append_n(&tb, p, snippet_len);
                bred_tb_append_n(&tb, "\n", 1u);
                bred_error_locs_push(ed, files[fi], line_no, mcol + 1u, cur_line, BRED_DIAG_INFO, msg);
                cur_line++;
                match_count++;
            }

            if (!nl)
                break;
            p = nl + 1;
            line_no++;
        }
        free(data);
    }
    bred_project_files_free(files, file_count);
    if (re)
        summa_regex_free(re);

    if (match_count == 0) {
        bred_tb_appendf(&tb, "(No matches found)\n");
    }

    size_t gidx = bred_editor_find_or_create_buffer(ed, "*grep*");
    if (gidx == BRED_INVALID_IDX) {
        free(tb.buf);
        return false;
    }
    bred_record_prev_normal_buffer(ed, gidx);

    BredBuffer* gbuf = &ed->buffers[gidx];
    gbuf->read_only  = false;
    bred_buffer_set_text(gbuf, tb.buf ? tb.buf : "");
    free(tb.buf);
    gbuf->kind      = BRED_BUF_GREP;
    gbuf->mode      = BRED_MODE_FUNDAMENTAL;
    gbuf->read_only = true;
    gbuf->dirty     = false;
    bred_proj_copy(gbuf->path, sizeof(gbuf->path), root);

    gbuf->cursor_line = (size_t)BRED_RESULTS_HEADER_LINES;
    gbuf->cursor_col  = 0;
    gbuf->goal_col    = 0;
    if (gbuf->cursor_line >= gbuf->line_count && gbuf->line_count > 0)
        gbuf->cursor_line = gbuf->line_count - 1u;

    bred_editor_switch_to_buffer_idx(ed, gidx);
    bred_editor_sync_pane_from_buf(ed);
    snprintf(ed->echo, sizeof(ed->echo), "Grep: %zu match(es) for \"%.100s\"", match_count, query);
    return true;
}

bool bred_project_grep(struct BredEditor* ed, const char* query, const char* root_override) {
    return bred_project_grep_impl(ed, query, false, root_override);
}

bool bred_project_grep_regexp(struct BredEditor* ed, const char* pattern, const char* root_override) {
    return bred_project_grep_impl(ed, pattern, true, root_override);
}

bool bred_project_query_replace_regexp(
    struct BredEditor* ed, const char* pattern, const char* replacement, bool* out_bad_regex, size_t* out_replaced) {
    if (out_bad_regex)
        *out_bad_regex = false;
    if (out_replaced)
        *out_replaced = 0u;
    if (!ed || !pattern || !*pattern)
        return false;
    bred_editor_sync_buf_from_pane(ed);
    BredBuffer* buf = bred_editor_active_buffer(ed);
    BredPane*   ap  = bred_editor_active_pane(ed);
    if (!buf || buf->read_only) {
        snprintf(ed->echo, sizeof(ed->echo), "Buffer is read-only");
        return false;
    }

    SummaRegexError rerr   = {0};
    uint32_t        rflags = bred_regex_pat_has_upper(pattern) ? 0u : SUMMA_REGEX_ICASE;
    SummaRegex*     re     = summa_regex_compile(pattern, rflags, &rerr);
    if (!re) {
        if (out_bad_regex)
            *out_bad_regex = true;
        snprintf(ed->echo, sizeof(ed->echo), "Invalid regexp: %.180s", rerr.message);
        ed->bell_triggered = true;
        return false;
    }

    size_t start_line = ap ? ap->cursor_line : buf->cursor_line;
    size_t start_col  = ap ? ap->cursor_col : buf->cursor_col;
    size_t count      = 0;

    bred_buffer_undo_begin_group(buf);
    for (size_t li = start_line; li < buf->line_count; ++li) {
        size_t col = (li == start_line) ? start_col : 0u;
        for (;;) {
            const BredLine* ln = &buf->lines[li];
            if (col > ln->len)
                break;
            SummaRegexMatch rm = {0};
            if (!summa_regex_find_at(re, ln->text, ln->len, col, nullptr, 0, &rm) || !rm.matched)
                break;

            size_t gs[10] = {0};
            size_t ge[10] = {0};
            for (size_t g = 0; g < rm.group_count && g < 10u; ++g) {
                if (rm.groups[g].matched) {
                    gs[g] = rm.groups[g].start;
                    ge[g] = rm.groups[g].end;
                }
            }
            char   exp[BRED_PATH_CAP * 2u] = {};
            size_t elen                    = bred_project_expand_capture(
                ln->text, rm.start, rm.end, gs, ge, (uint32_t)rm.group_count, replacement, exp, sizeof(exp));
            if (!bred_buffer_replace_range(buf, li, rm.start, li, rm.end, exp, elen, true))
                break;
            count++;
            size_t adv = rm.start + elen;
            if (rm.end == rm.start)
                adv++;
            col = adv;
        }
    }
    bred_buffer_undo_end_group(buf);
    summa_regex_free(re);

    bred_editor_sync_pane_from_buf(ed);
    if (out_replaced)
        *out_replaced = count;
    snprintf(ed->echo, sizeof(ed->echo), "Replaced %zu regexp occurrence(s)", count);
    return true;
}

struct BredCompileProc {
    bool         running;
    bool         killed;
    bool         truncated;
    bool         eof_reached;
    bool         user_moved_cursor;
    pid_t        pid;
    pid_t        pgid;
    int          read_fd;
    size_t       total_bytes;
    size_t       cur_line;
    size_t       last_known_cursor_line;
    BredProjText line_buf;
    char         cmd[BRED_PATH_CAP];
    char         work_dir[BRED_PATH_CAP];
};

static void bred_compile_set_nonblock_cloexec(int fd) {
    if (fd < 0)
        return;
    int fl = fcntl(fd, F_GETFL, 0);
    if (fl >= 0) {
        (void)fcntl(fd, F_SETFL, fl | O_NONBLOCK);
    }
    int fdfl = fcntl(fd, F_GETFD, 0);
    if (fdfl >= 0) {
        (void)fcntl(fd, F_SETFD, fdfl | FD_CLOEXEC);
    }
}

static struct BredCompileProc* bred_compile_ensure_proc(BredEditor* ed) {
    if (!ed)
        return nullptr;
    if (!ed->compile_proc) {
        ed->compile_proc = calloc(1u, sizeof(struct BredCompileProc));
        if (!ed->compile_proc)
            return nullptr;
        ed->compile_proc->pid     = -1;
        ed->compile_proc->pgid    = -1;
        ed->compile_proc->read_fd = -1;
    }
    return ed->compile_proc;
}

static void bred_compile_append_buffer(BredEditor* ed, const char* text, size_t len) {
    if (!ed || !text || len == 0)
        return;
    size_t cidx = bred_editor_find_buffer(ed, "*compilation*");
    if (cidx == BRED_INVALID_IDX)
        return;
    BredBuffer* cbuf       = &ed->buffers[cidx];
    size_t      saved_line = cbuf->cursor_line;
    size_t      saved_col  = cbuf->cursor_col;
    size_t      saved_goal = cbuf->goal_col;
    bool        was_ro     = cbuf->read_only;
    cbuf->read_only        = false;
    bred_buffer_move_eob(cbuf);
    bred_buffer_insert_text(cbuf, text, len, false);
    if (cbuf->line_count > 0) {
        if (saved_line >= cbuf->line_count)
            saved_line = cbuf->line_count - 1u;
        if (saved_col > cbuf->lines[saved_line].len)
            saved_col = cbuf->lines[saved_line].len;
    } else {
        saved_line = 0;
        saved_col  = 0;
    }
    cbuf->cursor_line    = saved_line;
    cbuf->cursor_col     = saved_col;
    cbuf->goal_col       = saved_goal;
    cbuf->dirty          = false;
    cbuf->saved_revision = cbuf->revision;
    cbuf->read_only      = was_ro;
}

static void bred_compile_parse_line(BredEditor* ed, const char* line_str, size_t result_line) {
    if (!ed || !line_str || !*line_str)
        return;
    char   dfile[BRED_PATH_CAP] = {};
    size_t dline                = 0;
    size_t dcol                 = 0;
    if (bred_parse_diagnostic_line(line_str, dfile, sizeof(dfile), &dline, &dcol)) {
        BredDiagSeverity sev      = BRED_DIAG_INFO;
        char             msg[256] = {};
        bred_parse_diagnostic_meta(line_str, &sev, msg, sizeof(msg));
        bred_error_locs_push(ed, dfile, dline, dcol, result_line, sev, msg);
    }
}

static void bred_compile_ingest_bytes(BredEditor* ed, struct BredCompileProc* cp, const char* data, size_t len) {
    if (!ed || !cp || !data || len == 0)
        return;
    if (cp->total_bytes >= (size_t)BRED_COMPILE_MAX_BYTES) {
        cp->truncated = true;
        return;
    }
    size_t take = len;
    if (take > (size_t)BRED_COMPILE_MAX_BYTES - cp->total_bytes) {
        take          = (size_t)BRED_COMPILE_MAX_BYTES - cp->total_bytes;
        cp->truncated = true;
    }
    cp->total_bytes += take;

    size_t off = 0;
    while (off < take) {
        char   clean[4096];
        size_t clen = 0;
        while (off < take && clen < sizeof(clean)) {
            char ch = data[off++];
            if (ch == '\r' || ch == '\0')
                continue;
            clean[clen++] = ch;
        }
        if (clen == 0)
            continue;

        bred_compile_append_buffer(ed, clean, clen);

        const char* p   = clean;
        const char* end = clean + clen;
        while (p < end) {
            const char* nl = memchr(p, '\n', (size_t)(end - p));
            if (nl) {
                size_t seg = (size_t)(nl - p);
                if (seg > 0)
                    bred_tb_append_n(&cp->line_buf, p, seg);
                bred_compile_parse_line(ed, cp->line_buf.buf ? cp->line_buf.buf : "", cp->cur_line);
                cp->line_buf.len = 0;
                if (cp->line_buf.buf)
                    cp->line_buf.buf[0] = '\0';
                cp->cur_line++;
                p = nl + 1;
            } else {
                bred_tb_append_n(&cp->line_buf, p, (size_t)(end - p));
                break;
            }
        }
    }
}

static bool bred_compile_drain_pipe(BredEditor* ed, struct BredCompileProc* cp, int max_iters) {
    if (!cp || cp->read_fd < 0)
        return false;
    bool updated = false;
    char chunk[4096];
    for (int iter = 0; iter < max_iters; ++iter) {
        ssize_t r = read(cp->read_fd, chunk, sizeof(chunk));
        if (r > 0) {
            bred_compile_ingest_bytes(ed, cp, chunk, (size_t)r);
            updated = true;
        } else if (r == 0) {
            close(cp->read_fd);
            cp->read_fd     = -1;
            cp->eof_reached = true;
            updated         = true;
            break;
        } else {
            if (errno == EINTR)
                continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK)
                break;
            close(cp->read_fd);
            cp->read_fd     = -1;
            cp->eof_reached = true;
            updated         = true;
            break;
        }
    }
    return updated;
}

static void bred_compile_finalize(BredEditor* ed, struct BredCompileProc* cp, int exit_code) {
    if (!ed || !cp)
        return;
    if (cp->line_buf.len > 0) {
        bred_compile_parse_line(ed, cp->line_buf.buf ? cp->line_buf.buf : "", cp->cur_line);
        bred_compile_append_buffer(ed, "\n", 1u);
        cp->line_buf.len = 0;
        if (cp->line_buf.buf)
            cp->line_buf.buf[0] = '\0';
        cp->cur_line++;
    }
    if (cp->truncated) {
        bred_compile_append_buffer(ed, "\n[Output truncated]\n", 20u);
    }
    char footer[128];
    int  fw = 0;
    if (cp->killed) {
        fw = snprintf(footer, sizeof(footer), "\nCompilation killed (exit code %d)\n", exit_code);
    } else {
        fw = snprintf(footer,
                      sizeof(footer),
                      "\nCompilation %s (exit code %d)\n",
                      exit_code == 0 ? "finished" : "exited",
                      exit_code);
    }
    if (fw > 0) {
        size_t flen = (size_t)fw < sizeof(footer) ? (size_t)fw : sizeof(footer) - 1u;
        bred_compile_append_buffer(ed, footer, flen);
    }

    ed->last_compile_status = exit_code;
    cp->running             = false;
    cp->pid                 = -1;
    cp->pgid                = -1;

    size_t cidx = bred_editor_find_buffer(ed, "*compilation*");
    if (cidx != BRED_INVALID_IDX && !cp->user_moved_cursor) {
        BredBuffer* cbuf = &ed->buffers[cidx];
        size_t      init_line =
            (ed->error_loc_count > 0) ? ed->error_locs[0].result_line : (size_t)BRED_RESULTS_HEADER_LINES;
        if (cbuf->line_count > 0 && init_line >= cbuf->line_count)
            init_line = cbuf->line_count - 1u;
        cbuf->cursor_line          = init_line;
        cbuf->cursor_col           = 0;
        cbuf->goal_col             = 0;
        cp->last_known_cursor_line = init_line;
        for (size_t i = 0; i < ed->pane_count; ++i) {
            if (ed->panes[i].buffer_idx == cidx) {
                ed->panes[i].cursor_line           = init_line;
                ed->panes[i].cursor_col            = 0;
                ed->panes[i].goal_col              = 0;
                ed->panes[i].ensure_cursor_visible = true;
            }
        }
        const BredPane* ap = bred_editor_active_pane(ed);
        if (ap && ap->buffer_idx == cidx) {
            bred_editor_sync_pane_from_buf(ed);
        }
    }

    if (cp->killed) {
        snprintf(ed->echo, sizeof(ed->echo), "Compilation killed (exit code %d)", exit_code);
    } else {
        snprintf(ed->echo, sizeof(ed->echo), "Compile exited %d (%zu diagnostic(s))", exit_code, ed->error_loc_count);
    }
}

static void bred_compile_stop_silent(BredEditor* ed) {
    if (!ed || !ed->compile_proc)
        return;
    struct BredCompileProc* cp = ed->compile_proc;
    if (cp->read_fd >= 0) {
        close(cp->read_fd);
        cp->read_fd = -1;
    }
    if (cp->pid > 0) {
        (void)kill(-cp->pgid, SIGTERM);
        for (int tries = 0; tries < 10; ++tries) {
            int   st = 0;
            pid_t r  = waitpid(cp->pid, &st, WNOHANG);
            if (r == cp->pid || r < 0) {
                cp->pid = -1;
                break;
            }
            struct timespec ts = {0, 10000000L};
            (void)nanosleep(&ts, nullptr);
        }
        if (cp->pid > 0) {
            (void)kill(-cp->pgid, SIGKILL);
            int st = 0;
            (void)waitpid(cp->pid, &st, 0);
            cp->pid = -1;
        }
    }
    cp->pgid         = -1;
    cp->running      = false;
    cp->killed       = false;
    cp->eof_reached  = true;
    cp->line_buf.len = 0;
    if (cp->line_buf.buf)
        cp->line_buf.buf[0] = '\0';
}

bool bred_project_has_modified_buffers(const struct BredEditor* ed) {
    if (!ed)
        return false;
    for (size_t i = 0; i < ed->buffer_count; ++i) {
        const BredBuffer* b = &ed->buffers[i];
        if (b->kind == BRED_BUF_NORMAL && b->path[0] != '\0' && b->dirty && !b->read_only)
            return true;
    }
    return false;
}

size_t bred_project_save_modified_buffers(struct BredEditor* ed) {
    if (!ed)
        return 0u;
    size_t saved = 0u;
    for (size_t i = 0; i < ed->buffer_count; ++i) {
        BredBuffer* b = &ed->buffers[i];
        if (b->kind == BRED_BUF_NORMAL && b->path[0] != '\0' && b->dirty && !b->read_only) {
            if (bred_buffer_save_file(b, nullptr))
                saved++;
        }
    }
    return saved;
}

bool bred_project_set_compile_command(struct BredEditor* ed, const char* command, const char* dir_override) {
    if (!ed || !command || !*command) {
        if (ed) {
            snprintf(ed->echo, sizeof(ed->echo), "Compile command is empty");
            ed->bell_triggered = true;
        }
        return false;
    }
    char cmd_copy[BRED_PATH_CAP] = {};
    bred_proj_copy(cmd_copy, sizeof(cmd_copy), command);

    if (dir_override && *dir_override) {
        char norm[BRED_PATH_CAP] = {};
        if (!bred_project_normalize_path(dir_override, norm, sizeof(norm)))
            return false;
        bred_proj_copy(ed->last_compile_dir, sizeof(ed->last_compile_dir), norm);
    } else if (dir_override != nullptr && dir_override[0] == '\0') {
        ed->last_compile_dir[0] = '\0';
    } else if (!ed->last_compile_dir[0]) {
        char root[BRED_PATH_CAP] = {};
        if (bred_project_detect_root(ed, root, sizeof(root))) {
            bred_proj_copy(ed->last_compile_dir, sizeof(ed->last_compile_dir), root);
        }
    }

    bred_proj_copy(ed->last_compile_cmd, sizeof(ed->last_compile_cmd), cmd_copy);
    bred_minibuffer_history_push(ed, BRED_MINI_COMPILE, cmd_copy);
    snprintf(ed->echo, sizeof(ed->echo), "Compile command set: %.180s", cmd_copy);
    return true;
}

bool bred_project_compile_is_running(const struct BredEditor* ed) {
    return ed && ed->compile_proc && ed->compile_proc->running;
}

bool bred_project_compile_start_ex(struct BredEditor* ed,
                                   const char*        command,
                                   const char*        dir_override,
                                   bool               record_as_compile_cmd) {
    if (!ed || !command || !*command) {
        if (ed) {
            snprintf(ed->echo, sizeof(ed->echo), "Compile command is empty");
            ed->bell_triggered = true;
        }
        return false;
    }

    /* Copy before mutating ed->last_compile_cmd / ed->last_compile_dir to avoid aliasing. */
    char cmd_copy[BRED_PATH_CAP] = {};
    char dir_copy[BRED_PATH_CAP] = {};
    bred_proj_copy(cmd_copy, sizeof(cmd_copy), command);
    if (dir_override && *dir_override)
        bred_proj_copy(dir_copy, sizeof(dir_copy), dir_override);

    char work_dir[BRED_PATH_CAP] = {};
    if (dir_copy[0]) {
        if (!bred_project_normalize_path(dir_copy, work_dir, sizeof(work_dir)))
            return false;
        if (!bred_is_dir_path(work_dir)) {
            snprintf(ed->echo, sizeof(ed->echo), "Not a directory: %.180s", work_dir);
            ed->bell_triggered = true;
            return false;
        }
    } else if (!bred_project_detect_root(ed, work_dir, sizeof(work_dir))) {
        return false;
    }

    if (ed->compile_save_all) {
        (void)bred_project_save_modified_buffers(ed);
    }

    bred_compile_stop_silent(ed);

    struct BredCompileProc* cp = bred_compile_ensure_proc(ed);
    if (!cp)
        return false;

    size_t cidx = bred_editor_find_or_create_buffer(ed, "*compilation*");
    if (cidx == BRED_INVALID_IDX)
        return false;

    int out_pipe[2] = {-1, -1};
    if (pipe(out_pipe) != 0) {
        snprintf(ed->echo, sizeof(ed->echo), "Failed to execute compile command");
        ed->bell_triggered = true;
        return false;
    }

    pid_t pid = fork();
    if (pid < 0) {
        close(out_pipe[0]);
        close(out_pipe[1]);
        snprintf(ed->echo, sizeof(ed->echo), "Failed to execute compile command");
        ed->bell_triggered = true;
        return false;
    }

    if (pid == 0) {
        (void)setpgid(0, 0);
        if (chdir(work_dir) != 0)
            _exit(126);
        int dn = open("/dev/null", O_RDONLY);
        if (dn >= 0) {
            (void)dup2(dn, STDIN_FILENO);
            close(dn);
        }
        (void)dup2(out_pipe[1], STDOUT_FILENO);
        (void)dup2(out_pipe[1], STDERR_FILENO);
        close(out_pipe[0]);
        close(out_pipe[1]);
        execl("/bin/sh", "sh", "-c", cmd_copy, (char*)nullptr);
        _exit(127);
    }

    (void)setpgid(pid, pid);
    close(out_pipe[1]);
    bred_compile_set_nonblock_cloexec(out_pipe[0]);

    if (record_as_compile_cmd) {
        bred_proj_copy(ed->last_compile_cmd, sizeof(ed->last_compile_cmd), cmd_copy);
        bred_proj_copy(ed->last_compile_dir, sizeof(ed->last_compile_dir), work_dir);
        bred_minibuffer_history_push(ed, BRED_MINI_COMPILE, cmd_copy);
    }
    bred_error_locs_clear(ed);
    bred_proj_copy(ed->error_base_dir, sizeof(ed->error_base_dir), work_dir);
    ed->last_compile_status = -1;

    bred_record_prev_normal_buffer(ed, cidx);

    char hdr[BRED_PATH_CAP + 256u];
    snprintf(hdr,
             sizeof(hdr),
             "; *compilation* - %.120s  (RET/C-x ` jump, n/p step, g recompile, C-c C-k kill, q quit)\n"
             "; Directory: %.240s\n",
             cmd_copy,
             work_dir);

    BredBuffer* cbuf = &ed->buffers[cidx];
    cbuf->read_only  = false;
    bred_buffer_set_text(cbuf, hdr);
    cbuf->kind        = BRED_BUF_COMPILE;
    cbuf->mode        = BRED_MODE_FUNDAMENTAL;
    cbuf->read_only   = true;
    cbuf->dirty       = false;
    cbuf->cursor_line = (size_t)BRED_RESULTS_HEADER_LINES;
    cbuf->cursor_col  = 0;
    cbuf->goal_col    = 0;
    bred_proj_copy(cbuf->path, sizeof(cbuf->path), work_dir);

    cp->running                = true;
    cp->killed                 = false;
    cp->truncated              = false;
    cp->eof_reached            = false;
    cp->user_moved_cursor      = false;
    cp->pid                    = pid;
    cp->pgid                   = pid;
    cp->read_fd                = out_pipe[0];
    cp->total_bytes            = 0;
    cp->cur_line               = (size_t)BRED_RESULTS_HEADER_LINES;
    cp->last_known_cursor_line = (size_t)BRED_RESULTS_HEADER_LINES;
    cp->line_buf.len           = 0;
    if (cp->line_buf.buf)
        cp->line_buf.buf[0] = '\0';
    bred_proj_copy(cp->cmd, sizeof(cp->cmd), cmd_copy);
    bred_proj_copy(cp->work_dir, sizeof(cp->work_dir), work_dir);

    bred_editor_switch_to_buffer_idx(ed, cidx);
    bred_editor_sync_pane_from_buf(ed);
    snprintf(ed->echo, sizeof(ed->echo), "%s: %.180s", record_as_compile_cmd ? "Compiling" : "Running task", cmd_copy);
    return true;
}

bool bred_project_compile_start(struct BredEditor* ed, const char* command, const char* dir_override) {
    return bred_project_compile_start_ex(ed, command, dir_override, true);
}

bool bred_project_compile_poll(struct BredEditor* ed) {
    if (!ed || !ed->compile_proc || !ed->compile_proc->running)
        return false;
    struct BredCompileProc* cp   = ed->compile_proc;
    size_t                  cidx = bred_editor_find_buffer(ed, "*compilation*");
    const BredPane*         ap   = bred_editor_active_pane(ed);
    if (cidx != BRED_INVALID_IDX && ap && ap->buffer_idx == cidx && ap->cursor_line != cp->last_known_cursor_line) {
        cp->user_moved_cursor = true;
    }

    bool updated = bred_compile_drain_pipe(ed, cp, 32);

    if (cp->eof_reached) {
        int   wstatus = 0;
        pid_t wr      = (cp->pid > 0) ? waitpid(cp->pid, &wstatus, WNOHANG) : cp->pid;
        if (wr == cp->pid || wr < 0) {
            int exit_code = -1;
            if (wr == cp->pid) {
                if (WIFEXITED(wstatus))
                    exit_code = WEXITSTATUS(wstatus);
                else if (WIFSIGNALED(wstatus))
                    exit_code = 128 + WTERMSIG(wstatus);
            }
            bred_compile_finalize(ed, cp, exit_code);
            return true;
        }
    }
    return updated;
}

static uint64_t bred_compile_now_ms(void) {
    struct timespec ts = {};
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
        return 0u;
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)(ts.tv_nsec / 1000000L);
}

bool bred_project_compile_wait(struct BredEditor* ed, uint32_t timeout_ms) {
    if (!ed)
        return false;
    uint64_t start_ms = bred_compile_now_ms();
    for (;;) {
        (void)bred_project_compile_poll(ed);
        if (!bred_project_compile_is_running(ed))
            return true;
        uint64_t now_ms  = bred_compile_now_ms();
        uint64_t elapsed = now_ms >= start_ms ? (now_ms - start_ms) : 0u;
        if (elapsed >= (uint64_t)timeout_ms)
            return false;
        uint64_t rem   = (uint64_t)timeout_ms - elapsed;
        int      slice = rem > 50u ? 50 : (int)rem;
        if (ed->compile_proc->read_fd >= 0) {
            struct pollfd pfd = {.fd = ed->compile_proc->read_fd, .events = POLLIN};
            (void)poll(&pfd, 1, slice);
        } else {
            struct timespec ts = {0, 1000000L};
            (void)nanosleep(&ts, nullptr);
        }
    }
}

bool bred_project_compile_kill(struct BredEditor* ed) {
    if (!ed || !ed->compile_proc || !ed->compile_proc->running) {
        if (ed)
            snprintf(ed->echo, sizeof(ed->echo), "No compilation process running");
        return false;
    }
    struct BredCompileProc* cp = ed->compile_proc;
    cp->killed                 = true;
    int exit_code              = 128 + SIGTERM;

    if (cp->pid > 0) {
        (void)kill(-cp->pgid, SIGTERM);
        bool reaped = false;
        for (int tries = 0; tries < 15; ++tries) {
            (void)bred_compile_drain_pipe(ed, cp, 16);
            int   st = 0;
            pid_t r  = waitpid(cp->pid, &st, WNOHANG);
            if (r == cp->pid || r < 0) {
                if (r == cp->pid) {
                    if (WIFEXITED(st))
                        exit_code = WEXITSTATUS(st);
                    else if (WIFSIGNALED(st))
                        exit_code = 128 + WTERMSIG(st);
                }
                reaped = true;
                break;
            }
            struct timespec ts = {0, 10000000L};
            (void)nanosleep(&ts, nullptr);
        }
        if (!reaped) {
            (void)kill(-cp->pgid, SIGKILL);
            int   st = 0;
            pid_t r  = waitpid(cp->pid, &st, 0);
            if (r == cp->pid) {
                if (WIFEXITED(st))
                    exit_code = WEXITSTATUS(st);
                else if (WIFSIGNALED(st))
                    exit_code = 128 + WTERMSIG(st);
            }
        }
    }

    (void)bred_compile_drain_pipe(ed, cp, 32);
    if (cp->read_fd >= 0) {
        close(cp->read_fd);
        cp->read_fd = -1;
    }
    cp->eof_reached = true;
    bred_compile_finalize(ed, cp, exit_code);
    return true;
}

bool bred_project_compile(struct BredEditor* ed, const char* command, const char* dir_override) {
    if (!bred_project_compile_start(ed, command, dir_override))
        return false;
    return bred_project_compile_wait(ed, 30000u);
}

bool bred_project_recompile(struct BredEditor* ed) {
    if (!ed)
        return false;
    if (!ed->last_compile_cmd[0]) {
        bred_minibuffer_open(ed, BRED_MINI_COMPILE, "");
        return true;
    }
    char cmd_copy[BRED_PATH_CAP] = {};
    char dir_copy[BRED_PATH_CAP] = {};
    bred_proj_copy(cmd_copy, sizeof(cmd_copy), ed->last_compile_cmd);
    bred_proj_copy(dir_copy, sizeof(dir_copy), ed->last_compile_dir);

    if (!ed->compile_save_all && ed->compile_prompt_save && bred_project_has_modified_buffers(ed)) {
        bred_proj_copy(ed->compile_pending_cmd, sizeof(ed->compile_pending_cmd), cmd_copy);
        bred_proj_copy(ed->compile_pending_dir, sizeof(ed->compile_pending_dir), dir_copy);
        bred_minibuffer_open(ed, BRED_MINI_CONFIRM_COMPILE_SAVE, "");
        return true;
    }
    return bred_project_compile_start(ed, cmd_copy, dir_copy[0] ? dir_copy : nullptr);
}

void bred_project_on_buffer_killed(struct BredEditor* ed, size_t killed_idx) {
    if (!ed || killed_idx >= ed->buffer_count)
        return;
    if (ed->buffers[killed_idx].kind == BRED_BUF_COMPILE) {
        bred_compile_stop_silent(ed);
    }
}

bool bred_project_next_error(struct BredEditor* ed) {
    if (!ed)
        return false;
    if (ed->error_loc_count == 0 || ed->error_loc_next >= ed->error_loc_count) {
        snprintf(ed->echo, sizeof(ed->echo), "No more errors");
        ed->bell_triggered = true;
        return false;
    }

    const BredErrorLoc loc = ed->error_locs[ed->error_loc_next++];
    return bred_jump_to_loc(ed, ed->error_base_dir, loc.file, loc.line, loc.col);
}

bool bred_project_jump_at_point(struct BredEditor* ed) {
    if (!ed)
        return false;
    bred_editor_sync_buf_from_pane(ed);
    const BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!buf || (buf->kind != BRED_BUF_GREP && buf->kind != BRED_BUF_COMPILE))
        return false;
    if (buf->cursor_line >= buf->line_count)
        return false;

    const char* base = buf->path[0] ? buf->path : ed->error_base_dir;
    for (size_t i = 0; i < ed->error_loc_count; ++i) {
        if (ed->error_locs[i].result_line == buf->cursor_line) {
            ed->error_loc_next     = i + 1u;
            const BredErrorLoc loc = ed->error_locs[i];
            return bred_jump_to_loc(ed, base, loc.file, loc.line, loc.col);
        }
    }

    char   file[BRED_PATH_CAP] = {};
    size_t line                = 0;
    size_t col                 = 0;
    if (!bred_parse_diagnostic_line(buf->lines[buf->cursor_line].text, file, sizeof(file), &line, &col)) {
        snprintf(ed->echo, sizeof(ed->echo), "No error location on current line");
        ed->bell_triggered = true;
        return false;
    }
    return bred_jump_to_loc(ed, base, file, line, col);
}

static const char* bred_diag_sev_tag(BredDiagSeverity sev) {
    switch (sev) {
    case BRED_DIAG_ERROR:
        return "error";
    case BRED_DIAG_WARNING:
        return "warning";
    default:
        return "diag";
    }
}

const BredErrorLoc* bred_diagnostic_at_line(const struct BredEditor* ed, const BredBuffer* buf, size_t line_0based) {
    if (!ed || !buf || buf->kind != BRED_BUF_NORMAL || !buf->path[0] || ed->error_loc_count == 0)
        return nullptr;
    char norm[BRED_PATH_CAP] = {};
    if (!bred_project_normalize_path(buf->path, norm, sizeof(norm)))
        bred_proj_copy(norm, sizeof(norm), buf->path);

    size_t              want_line = line_0based + 1u;
    const BredErrorLoc* best      = nullptr;
    for (size_t i = 0; i < ed->error_loc_count; ++i) {
        const BredErrorLoc* loc = &ed->error_locs[i];
        if (loc->line != want_line)
            continue;
        if (strcmp(loc->abs_path, norm) != 0)
            continue;
        if (!best || loc->severity > best->severity)
            best = loc;
    }
    return best;
}

bool bred_project_echo_diagnostic_at_point(struct BredEditor* ed) {
    if (!ed)
        return false;
    const BredBuffer* buf = bred_editor_active_buffer(ed);
    const BredPane*   ap  = bred_editor_active_pane(ed);
    if (!buf || !ap)
        return false;
    const BredErrorLoc* loc = bred_diagnostic_at_line(ed, buf, ap->cursor_line);
    if (!loc)
        return false;
    if (loc->message[0]) {
        snprintf(ed->echo,
                 sizeof(ed->echo),
                 "[%s] L%zu: %.180s",
                 bred_diag_sev_tag(loc->severity),
                 loc->line,
                 loc->message);
    } else {
        snprintf(
            ed->echo, sizeof(ed->echo), "[%s] %.180s:%zu", bred_diag_sev_tag(loc->severity), loc->file, loc->line);
    }
    return true;
}

static const struct BredEditor* g_diag_sort_ed = nullptr;

static int bred_diag_idx_cmp(const void* a, const void* b) {
    size_t              ia = *(const size_t*)a;
    size_t              ib = *(const size_t*)b;
    const BredErrorLoc* la = &g_diag_sort_ed->error_locs[ia];
    const BredErrorLoc* lb = &g_diag_sort_ed->error_locs[ib];
    if (la->line != lb->line)
        return la->line < lb->line ? -1 : 1;
    if (la->col != lb->col)
        return la->col < lb->col ? -1 : 1;
    return ia < ib ? -1 : (ia > ib ? 1 : 0);
}

static bool bred_project_step_diagnostic(struct BredEditor* ed, int dir) {
    if (!ed)
        return false;
    if (ed->error_loc_count == 0) {
        snprintf(ed->echo, sizeof(ed->echo), "No diagnostics");
        ed->bell_triggered = true;
        return false;
    }

    bred_editor_sync_buf_from_pane(ed);
    BredBuffer* buf = bred_editor_active_buffer(ed);
    BredPane*   ap  = bred_editor_active_pane(ed);

    if (buf && ap && buf->kind == BRED_BUF_NORMAL && buf->path[0]) {
        char norm[BRED_PATH_CAP] = {};
        if (!bred_project_normalize_path(buf->path, norm, sizeof(norm)))
            bred_proj_copy(norm, sizeof(norm), buf->path);

        size_t* matches = malloc(ed->error_loc_count * sizeof(size_t));
        size_t  mcount  = 0;
        if (matches) {
            for (size_t i = 0; i < ed->error_loc_count; ++i) {
                if (strcmp(ed->error_locs[i].abs_path, norm) == 0)
                    matches[mcount++] = i;
            }
            if (mcount > 0) {
                if (mcount > 1u) {
                    g_diag_sort_ed = ed;
                    qsort(matches, mcount, sizeof(size_t), bred_diag_idx_cmp);
                }
                size_t cur_l1 = ap->cursor_line + 1u;
                size_t cur_c1 = ap->cursor_col + 1u;
                size_t pick   = 0;
                if (dir >= 0) {
                    bool found = false;
                    for (size_t i = 0; i < mcount; ++i) {
                        const BredErrorLoc* loc = &ed->error_locs[matches[i]];
                        size_t              lc  = loc->col > 0 ? loc->col : 1u;
                        if (loc->line > cur_l1 || (loc->line == cur_l1 && lc > cur_c1)) {
                            pick  = i;
                            found = true;
                            break;
                        }
                    }
                    if (!found)
                        pick = 0;
                } else {
                    bool found = false;
                    for (size_t i = mcount; i > 0; --i) {
                        const BredErrorLoc* loc = &ed->error_locs[matches[i - 1u]];
                        size_t              lc  = loc->col > 0 ? loc->col : 1u;
                        if (loc->line < cur_l1 || (loc->line == cur_l1 && lc < cur_c1)) {
                            pick  = i - 1u;
                            found = true;
                            break;
                        }
                    }
                    if (!found)
                        pick = mcount - 1u;
                }

                size_t              loc_idx = matches[pick];
                const BredErrorLoc* loc     = &ed->error_locs[loc_idx];
                free(matches);
                ed->error_loc_next = loc_idx + 1u;

                size_t l = loc->line > 0 ? loc->line - 1u : 0u;
                if (l >= buf->line_count)
                    l = buf->line_count - 1u;
                size_t c = loc->col > 0 ? loc->col - 1u : 0u;
                if (c > buf->lines[l].len)
                    c = buf->lines[l].len;
                buf->cursor_line          = l;
                buf->cursor_col           = c;
                buf->goal_col             = c;
                ap->cursor_line           = l;
                ap->cursor_col            = c;
                ap->goal_col              = c;
                ap->ensure_cursor_visible = true;
                bred_editor_load_pane_cursor(ed);
                snprintf(ed->echo,
                         sizeof(ed->echo),
                         "[%zu/%zu] [%s] L%zu: %.160s",
                         pick + 1u,
                         mcount,
                         bred_diag_sev_tag(loc->severity),
                         loc->line,
                         loc->message[0] ? loc->message : loc->file);
                return true;
            }
            free(matches);
        }
    }

    size_t idx = 0;
    if (dir >= 0) {
        idx                = (ed->error_loc_next < ed->error_loc_count) ? ed->error_loc_next : 0u;
        ed->error_loc_next = idx + 1u;
    } else {
        size_t cur =
            (ed->error_loc_next > 0 && ed->error_loc_next <= ed->error_loc_count) ? (ed->error_loc_next - 1u) : 0u;
        idx                = (cur == 0) ? (ed->error_loc_count - 1u) : (cur - 1u);
        ed->error_loc_next = idx + 1u;
    }
    const BredErrorLoc loc = ed->error_locs[idx];
    return bred_jump_to_loc(ed, ed->error_base_dir, loc.file, loc.line, loc.col);
}

bool bred_project_next_error_in_file(struct BredEditor* ed) {
    return bred_project_step_diagnostic(ed, 1);
}

bool bred_project_previous_error(struct BredEditor* ed) {
    return bred_project_step_diagnostic(ed, -1);
}

/* ── Special Buffer Key Dispatch & Cleanup ─────────────────────────────────── */

static bool bred_special_lower_hit(const KmInputState* input, int ch) {
    if (input->mods != 0)
        return false;
    if (input->keys_pressed[ch])
        return true;
    if (input->text_len == 1 && input->text_input[0] == (char)ch)
        return true;
    return false;
}

static bool bred_special_shifted_hit(const KmInputState* input, int ch, int base_key) {
    if ((input->mods & ~KM_MOD_SHIFT) != 0)
        return false;
    if (input->keys_pressed[ch])
        return true;
    if (base_key >= 0 && (input->mods & KM_MOD_SHIFT) != 0 && input->keys_pressed[base_key])
        return true;
    if (input->text_len == 1 && input->text_input[0] == (char)ch)
        return true;
    return false;
}

bool bred_project_handle_special_key(struct BredEditor* ed, const KmInputState* input) {
    if (!ed || !input || ed->has_prefix)
        return false;

    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!buf)
        return false;

    bool plain_no_mod = (input->mods == 0);

    if (strcmp(buf->name, "*buffers*") == 0) {
        if (plain_no_mod && input->keys_pressed[KM_KEY_ENTER]) {
            if (buf->cursor_line >= 4u && buf->lines[buf->cursor_line].len > 4u) {
                const char* line = buf->lines[buf->cursor_line].text;
                size_t      len  = buf->lines[buf->cursor_line].len;
                size_t      s    = 4u;
                while (s < len && line[s] == ' ')
                    s++;
                size_t e = s;
                while (e < len && line[e] != ' ')
                    e++;
                if (e > s && e - s < BRED_NAME_CAP) {
                    char target_nm[BRED_NAME_CAP];
                    memcpy(target_nm, line + s, e - s);
                    target_nm[e - s] = '\0';
                    size_t bidx      = bred_editor_find_buffer(ed, target_nm);
                    if (bidx != BRED_INVALID_IDX) {
                        bred_editor_switch_to_buffer_idx(ed, bidx);
                        snprintf(ed->echo, sizeof(ed->echo), "Switched to %.64s", target_nm);
                        return true;
                    }
                }
            }
            return true;
        }
        if (bred_special_lower_hit(input, 'n')) {
            bred_editor_exec_command(ed, "next-line");
            return true;
        }
        if (bred_special_lower_hit(input, 'p')) {
            bred_editor_exec_command(ed, "previous-line");
            return true;
        }
        if (bred_special_lower_hit(input, 'q')) {
            bred_editor_exec_command(ed, "quit-window");
            return true;
        }
        return false;
    }

    if (buf->kind == BRED_BUF_DIRED) {
        if (bred_special_lower_hit(input, 'n') || (plain_no_mod && input->keys_pressed[KM_KEY_DOWN])) {
            return bred_dired_step(ed, buf, 1);
        }
        if (bred_special_lower_hit(input, 'p') || (plain_no_mod && input->keys_pressed[KM_KEY_UP])) {
            return bred_dired_step(ed, buf, -1);
        }
        if (plain_no_mod && input->keys_pressed[KM_KEY_ENTER]) {
            const BredDiredEntry* ent = bred_dired_selected_entry(ed, buf);
            if (!ent) {
                snprintf(ed->echo, sizeof(ed->echo), "No entry at point");
                ed->bell_triggered = true;
                return true;
            }
            char full[BRED_PATH_CAP] = {};
            if (!bred_project_path_join(buf->path, ent->name, full, sizeof(full)))
                return true;
            if (ent->is_dir) {
                bred_dired_open(ed, full);
            } else {
                bred_editor_open_file(ed, full);
            }
            return true;
        }
        if (bred_special_shifted_hit(input, '^', '6')) {
            char parent[BRED_PATH_CAP] = {};
            if (bred_parent_dir(buf->path, parent, sizeof(parent))) {
                bred_dired_open(ed, parent);
            }
            return true;
        }
        if (bred_special_lower_hit(input, 'g')) {
            bred_dired_refresh(ed, buf);
            return true;
        }
        if (bred_special_shifted_hit(input, '+', '=')) {
            bred_proj_copy(ed->dired_action_dir, sizeof(ed->dired_action_dir), buf->path);
            bred_minibuffer_open(ed, BRED_MINI_DIRED_MKDIR, "");
            return true;
        }
        if (bred_special_shifted_hit(input, 'D', 'd')) {
            const BredDiredEntry* ent = bred_dired_selected_entry(ed, buf);
            if (!ent) {
                snprintf(ed->echo, sizeof(ed->echo), "No entry at point");
                ed->bell_triggered = true;
                return true;
            }
            char full[BRED_PATH_CAP] = {};
            if (!bred_project_path_join(buf->path, ent->name, full, sizeof(full)))
                return true;
            bred_proj_copy(ed->dired_action_dir, sizeof(ed->dired_action_dir), buf->path);
            bred_proj_copy(ed->dired_delete_path, sizeof(ed->dired_delete_path), full);
            ed->dired_delete_is_dir = ent->is_dir;
            bred_minibuffer_open(ed, BRED_MINI_CONFIRM_DIRED_DELETE, "");
            return true;
        }
        if (bred_special_lower_hit(input, 'q')) {
            bred_editor_exec_command(ed, "quit-window");
            return true;
        }
        return false;
    }

    if (buf->kind == BRED_BUF_OCCUR) {
        if (plain_no_mod && input->keys_pressed[KM_KEY_ENTER]) {
            bred_occur_jump_at_point(ed);
            return true;
        }
        if (bred_special_lower_hit(input, 'n')) {
            bred_editor_exec_command(ed, "next-line");
            return true;
        }
        if (bred_special_lower_hit(input, 'p')) {
            bred_editor_exec_command(ed, "previous-line");
            return true;
        }
        if (bred_special_lower_hit(input, 'q')) {
            bred_editor_exec_command(ed, "quit-window");
            return true;
        }
        return false;
    }

    if (buf->kind == BRED_BUF_GREP || buf->kind == BRED_BUF_COMPILE) {
        if (plain_no_mod && input->keys_pressed[KM_KEY_ENTER]) {
            bred_project_jump_at_point(ed);
            return true;
        }
        if (bred_special_lower_hit(input, 'n')) {
            bred_editor_exec_command(ed, "next-line");
            return true;
        }
        if (bred_special_lower_hit(input, 'p')) {
            bred_editor_exec_command(ed, "previous-line");
            return true;
        }
        if (bred_special_lower_hit(input, 'g')) {
            if (buf->kind == BRED_BUF_GREP && ed->last_grep_query[0]) {
                char q[BRED_PATH_CAP] = {};
                char d[BRED_PATH_CAP] = {};
                bred_proj_copy(q, sizeof(q), ed->last_grep_query);
                bred_proj_copy(d, sizeof(d), buf->path);
                bred_project_grep(ed, q, d[0] ? d : nullptr);
            } else if (buf->kind == BRED_BUF_COMPILE && ed->last_compile_cmd[0]) {
                if (!ed->last_compile_dir[0] && buf->path[0]) {
                    bred_proj_copy(ed->last_compile_dir, sizeof(ed->last_compile_dir), buf->path);
                }
                bred_project_recompile(ed);
            }
            return true;
        }
        if (bred_special_lower_hit(input, 'q')) {
            bred_editor_exec_command(ed, "quit-window");
            return true;
        }
        return false;
    }

    if (buf->kind == BRED_BUF_OCCUR) {
        if (plain_no_mod && input->keys_pressed[KM_KEY_ENTER]) {
            bred_occur_jump_at_point(ed);
            return true;
        }
        if (bred_special_lower_hit(input, 'n')) {
            bred_editor_exec_command(ed, "next-line");
            return true;
        }
        if (bred_special_lower_hit(input, 'p')) {
            bred_editor_exec_command(ed, "previous-line");
            return true;
        }
        if (bred_special_lower_hit(input, 'q')) {
            bred_editor_exec_command(ed, "quit-window");
            return true;
        }
        return false;
    }

    return false;
}

void bred_project_free(struct BredEditor* ed) {
    if (!ed)
        return;
    bred_make_free(ed);
    bred_compile_stop_silent(ed);
    if (ed->compile_proc) {
        free(ed->compile_proc->line_buf.buf);
        free(ed->compile_proc);
        ed->compile_proc = nullptr;
    }
    bred_project_find_file_clear(ed);
    free(ed->error_locs);
    ed->error_locs      = nullptr;
    ed->error_loc_count = 0;
    ed->error_loc_cap   = 0;
    ed->error_loc_next  = 0;
}
