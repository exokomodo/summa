#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _XOPEN_SOURCE 700
#define _POSIX_C_SOURCE 200809L

#include <bred/bred_extension.h>
#include <bred/bred_editor.h>
#include <bred/bred_project.h>
#include <bred/bred_subprocess.h>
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

bool bred_mkdir_p(const char* path) {
    if (!path || !path[0])
        return false;
    char tmp[BRED_PATH_CAP];
    int  w = snprintf(tmp, sizeof(tmp), "%.511s", path);
    if (w < 0 || (size_t)w >= sizeof(tmp))
        return false;
    size_t len = strlen(tmp);
    while (len > 1u && tmp[len - 1u] == '/')
        tmp[--len] = '\0';
    for (char* p = tmp + 1; *p; ++p) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(tmp, 0755) != 0 && errno != EEXIST)
                return false;
            *p = '/';
        }
    }
    if (mkdir(tmp, 0755) != 0 && errno != EEXIST)
        return false;
    return true;
}

enum {
    BRED_PROJECT_MAX_DEPTH = 24,
    BRED_PROJECT_MAX_FILES = 8192,
};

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
            if (bred_is_dir_path(buf->path)) {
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
    if (bred_is_dir_path(norm)) {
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
            (!bred_is_dir_path(b->path) || (old_dir[0] != '\0' && strcmp(b->project_dir, old_dir) == 0))) {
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

static void bred_error_locs_clear(BredEditor* ed) {
    ed->error_loc_count = 0;
    ed->error_loc_next  = 0;
}

static bool bred_error_locs_push(BredEditor*      ed,
                                 const char*      base_dir,
                                 const char*      file,
                                 size_t           line,
                                 size_t           col,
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
        const char* base                  = base_dir && *base_dir ? base_dir : ".";
        char        joined[BRED_PATH_CAP] = {};
        if (!bred_project_path_join(base, file, joined, sizeof(joined)) ||
            !bred_project_normalize_path(joined, slot->abs_path, sizeof(slot->abs_path))) {
            bred_proj_copy(slot->abs_path, sizeof(slot->abs_path), file);
        }
    }
    slot->line     = line;
    slot->col      = col;
    slot->severity = severity;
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

bool bred_project_jump_loc_text(struct BredEditor* ed, const char* line_text, const char* dir) {
    if (!ed || !line_text || !*line_text)
        return false;
    char   file[BRED_PATH_CAP] = {};
    size_t line = 0, col = 0;
    if (!bred_parse_diagnostic_line(line_text, file, sizeof(file), &line, &col))
        return false;
    char root[BRED_PATH_CAP] = {};
    if (!dir && !bred_project_detect_root(ed, root, sizeof(root)))
        bred_proj_copy(root, sizeof(root), ".");
    return bred_jump_to_loc(ed, dir ? dir : root, file, line, col);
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

size_t bred_project_save_modified_buffers(struct BredEditor* ed) {
    if (!ed)
        return 0u;
    size_t saved = 0u;
    for (size_t i = 0; i < ed->buffer_count; ++i) {
        BredBuffer* b = &ed->buffers[i];
        if (b->kind == BRED_BUF_NORMAL && b->path[0] != '\0' && b->dirty && !b->read_only) {
            if (bred_buffer_save_file(b, nullptr)) {
                saved++;
                char path[BRED_PATH_CAP]; /* reloading an extension can move the buffer array */
                memcpy(path, b->path, sizeof(path));
                bred_ext_file_saved(ed, path);
            }
        }
    }
    return saved;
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
    return bred_jump_to_loc(ed, nullptr, loc.abs_path, loc.line, loc.col);
}

bool bred_project_next_error_in_file(struct BredEditor* ed) {
    return bred_project_step_diagnostic(ed, 1);
}

bool bred_project_previous_error_in_file(struct BredEditor* ed) {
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

    return false;
}

void bred_project_free(struct BredEditor* ed) {
    if (!ed)
        return;
    free(ed->error_locs);
    ed->error_locs      = nullptr;
    ed->error_loc_count = 0;
    ed->error_loc_cap   = 0;
    ed->error_loc_next  = 0;
}

/* ── Scheme primitives: files, project files, diagnostics ──────────────────── */

static const char* bred_proj_hv_str(const KmHostValue* v) {
    return v && (v->kind == KM_HOST_STRING || v->kind == KM_HOST_SYMBOL) && v->as.string ? v->as.string : nullptr;
}

static KmHostValue bred_proj_field(const char* key, KmHostValue v) {
    return km_host_pair_new(km_host_symbol_dup(key), v);
}

/* Normalizes argument `i` as a path, or fails naming `who`. */
static bool bred_proj_arg_path(
    const char* who, size_t argc, const KmHostValue* argv, size_t i, char* out, char* err, size_t err_cap) {
    const char* raw = i < argc ? bred_proj_hv_str(&argv[i]) : nullptr;
    if (!raw || !*raw || !bred_project_normalize_path(raw, out, BRED_PATH_CAP)) {
        snprintf(err, err_cap, "%s expects a path string", who);
        return false;
    }
    return true;
}

/* (bred/file-attributes path) → alist about the file itself, not what a link points to, or #f when it is missing. */
bool bred_scm_file_attributes(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)ud;
    char path[BRED_PATH_CAP] = {};
    if (!bred_proj_arg_path("bred/file-attributes", argc, argv, 0u, path, err, err_cap))
        return false;
    struct stat lst = {};
    if (lstat(path, &lst) != 0) {
        *out = km_host_bool(false);
        return true;
    }
    *out = km_host_list_new(5u);
    km_host_list_push(out, bred_proj_field("directory?", km_host_bool(bred_is_dir_path(path))));
    km_host_list_push(out, bred_proj_field("symlink?", km_host_bool(S_ISLNK(lst.st_mode))));
    km_host_list_push(out, bred_proj_field("size", km_host_int(lst.st_size > 0 ? (int64_t)lst.st_size : 0)));
    km_host_list_push(out, bred_proj_field("mode", km_host_int((int64_t)(lst.st_mode & 07777))));
    km_host_list_push(out, bred_proj_field("mtime", km_host_int((int64_t)lst.st_mtime)));
    return true;
}

bool bred_scm_file_truename(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)ud;
    char path[BRED_PATH_CAP] = {};
    if (!bred_proj_arg_path("bred/file-truename", argc, argv, 0u, path, err, err_cap))
        return false;
    char* const resolved = realpath(path, nullptr);
    *out                 = resolved ? km_host_string_dup(resolved) : km_host_bool(false);
    free(resolved);
    return true;
}

bool bred_scm_make_directory(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)ud;
    char dir[BRED_PATH_CAP] = {};
    if (!bred_proj_arg_path("bred/make-directory!", argc, argv, 0u, dir, err, err_cap))
        return false;
    *out = km_host_bool(bred_mkdir_p(dir));
    return true;
}

bool bred_scm_delete_file(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)ud;
    char path[BRED_PATH_CAP] = {};
    if (!bred_proj_arg_path("bred/delete-file!", argc, argv, 0u, path, err, err_cap))
        return false;
    *out = km_host_bool(remove(path) == 0);
    return true;
}

/* Each diagnostic is a list (file line [col [severity [message]]]). */
bool bred_scm_set_diagnostics(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor*       ed      = ud;
    const char*       dir     = argc >= 2u ? bred_proj_hv_str(&argv[1]) : nullptr;
    static const char USAGE[] = "bred/set-diagnostics! expects (list-of-(file line [col [severity [message]]]) [dir])";
    if (argc < 1u || argv[0].kind != KM_HOST_LIST) {
        snprintf(err, err_cap, "%s", USAGE);
        return false;
    }
    bred_error_locs_clear(ed);
    for (size_t i = 0; i < argv[0].as.list.count; ++i) {
        const KmHostValue* d = &argv[0].as.list.items[i];
        const size_t       n = d->kind == KM_HOST_LIST ? d->as.list.count : 0u;
        const KmHostValue* f = n >= 2u ? d->as.list.items : nullptr;
        if (!f || !bred_proj_hv_str(&f[0]) || f[1].kind != KM_HOST_INT || f[1].as.integer < 1 ||
            (n >= 3u && f[2].kind != KM_HOST_INT)) {
            snprintf(err, err_cap, "%s", USAGE);
            return false;
        }
        const char*      sev_name = n >= 4u ? bred_proj_hv_str(&f[3]) : nullptr;
        BredDiagSeverity sev      = BRED_DIAG_INFO;
        if (sev_name && strcmp(sev_name, "error") == 0)
            sev = BRED_DIAG_ERROR;
        else if (sev_name && strcmp(sev_name, "warning") == 0)
            sev = BRED_DIAG_WARNING;
        const size_t col = n >= 3u && f[2].as.integer > 0 ? (size_t)f[2].as.integer : 0u;
        (void)bred_error_locs_push(ed,
                                   dir,
                                   bred_proj_hv_str(&f[0]),
                                   (size_t)f[1].as.integer,
                                   col,
                                   sev,
                                   n >= 5u ? bred_proj_hv_str(&f[4]) : nullptr);
    }
    *out = km_host_int((int64_t)ed->error_loc_count);
    return true;
}

bool bred_scm_modified_buffers(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    const BredEditor* ed = ud;
    *out                 = km_host_list_new(0u);
    for (size_t i = 0; i < ed->buffer_count; ++i) {
        const BredBuffer* b = &ed->buffers[i];
        if (b->kind == BRED_BUF_NORMAL && b->path[0] != '\0' && b->dirty && !b->read_only)
            km_host_list_push(out, km_host_string_dup(b->name));
    }
    return true;
}

bool bred_scm_save_some_buffers(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    bred_editor_sync_buf_from_pane(ud);
    *out = km_host_int((int64_t)bred_project_save_modified_buffers(ud));
    return true;
}

bool bred_scm_prefix_arg(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    const BredEditor* ed = ud;
    *out                 = ed->uarg_active ? km_host_int((int64_t)ed->uarg_count) : km_host_bool(false);
    return true;
}
