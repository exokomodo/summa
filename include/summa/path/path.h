#ifndef SUMMA_PATH_H
#define SUMMA_PATH_H

/*
 * summa/path/path.h — Portable POSIX/Windows lexical path library & sandbox containment.
 *
 * Includes:
 *   - Non-allocating slice views: is_abs, root, dirname, basename, ext, stem
 *   - Lexical operations: clean, join, join_many, with_ext, relative, common_prefix
 *   - Security-hardened sandbox helpers: is_within, join_safe
 *   - Component & PATH-list splitting: split, split_list
 *
 * Zero external dependencies. No <math.h> required. C23.
 * Define SUMMA_PATH_IMPLEMENTATION in exactly one translation unit before including.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ── Types & Status ───────────────────────────────────────────────────────── */

typedef enum SummaPathStatus {
    SUMMA_PATH_OK = 0,
    SUMMA_PATH_ERR_INVALID_ARG,
    SUMMA_PATH_ERR_ALLOC,
    SUMMA_PATH_ERR_TRAVERSAL,
    SUMMA_PATH_ERR_INCOMPATIBLE,
} SummaPathStatus;

const char* summa_path_status_str(SummaPathStatus status);

typedef enum SummaPathFlavor {
    SUMMA_PATH_POSIX   = 0,
    SUMMA_PATH_WINDOWS = 1,
} SummaPathFlavor;

typedef struct SummaPathView {
    const char* ptr;
    size_t      len;
} SummaPathView;

typedef struct SummaPathBuffer {
    char*  data;
    size_t len;
    size_t cap;
} SummaPathBuffer;

typedef struct SummaPathParts {
    char** items;
    size_t count;
} SummaPathParts;

void summa_path_buffer_free(SummaPathBuffer* buf);
void summa_path_parts_free(SummaPathParts* parts);

/* ── Non-Allocating Slice Views ───────────────────────────────────────────── */

bool          summa_path_is_abs(const char* path, size_t len, SummaPathFlavor flavor);
SummaPathView summa_path_root(const char* path, size_t len, SummaPathFlavor flavor);
SummaPathView summa_path_dirname(const char* path, size_t len, SummaPathFlavor flavor);
SummaPathView summa_path_basename(const char* path, size_t len, SummaPathFlavor flavor);
SummaPathView summa_path_ext(const char* path, size_t len, SummaPathFlavor flavor);
SummaPathView summa_path_stem(const char* path, size_t len, SummaPathFlavor flavor);

/* ── Lexical & Sandbox Operations ─────────────────────────────────────────── */

SummaPathStatus summa_path_clean(const char* path, size_t len, SummaPathFlavor flavor, SummaPathBuffer* out);
SummaPathStatus
summa_path_join(const char* a, size_t alen, const char* b, size_t blen, SummaPathFlavor flavor, SummaPathBuffer* out);
SummaPathStatus
summa_path_join_many(const char* const* parts, size_t count, SummaPathFlavor flavor, SummaPathBuffer* out);
SummaPathStatus
summa_path_with_ext(const char* path, size_t len, const char* new_ext, SummaPathFlavor flavor, SummaPathBuffer* out);
SummaPathStatus summa_path_relative(
    const char* base, size_t blen, const char* target, size_t tlen, SummaPathFlavor flavor, SummaPathBuffer* out);
SummaPathStatus
summa_path_common_prefix(const char* const* paths, size_t count, SummaPathFlavor flavor, SummaPathBuffer* out);

bool summa_path_is_within(const char* root, size_t rlen, const char* candidate, size_t clen, SummaPathFlavor flavor);
SummaPathStatus summa_path_join_safe(const char*      root,
                                     size_t           rlen,
                                     const char*      untrusted_rel,
                                     size_t           ulen,
                                     SummaPathFlavor  flavor,
                                     SummaPathBuffer* out);

SummaPathStatus summa_path_split(const char* path, size_t len, SummaPathFlavor flavor, SummaPathParts* out);
SummaPathStatus summa_path_split_list(const char* list, size_t len, SummaPathFlavor flavor, SummaPathParts* out);

#endif /* SUMMA_PATH_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_PATH_IMPLEMENTATION
#ifndef SUMMA_PATH_IMPLEMENTATION_ONCE
#define SUMMA_PATH_IMPLEMENTATION_ONCE

#include <stdlib.h>
#include <string.h>

/* ── Helpers ──────────────────────────────────────────────────────────────── */

const char* summa_path_status_str(SummaPathStatus status) {
    switch (status) {
    case SUMMA_PATH_OK:
        return "ok";
    case SUMMA_PATH_ERR_INVALID_ARG:
        return "invalid argument";
    case SUMMA_PATH_ERR_ALLOC:
        return "out of memory";
    case SUMMA_PATH_ERR_TRAVERSAL:
        return "path traversal rejected";
    case SUMMA_PATH_ERR_INCOMPATIBLE:
        return "incompatible path roots";
    }
    return "unknown error";
}

static bool summa_path__is_sep(char c, SummaPathFlavor flavor) {
    return c == '/' || (flavor == SUMMA_PATH_WINDOWS && c == '\\');
}

static char summa_path__sep_char(SummaPathFlavor flavor) {
    return flavor == SUMMA_PATH_WINDOWS ? '\\' : '/';
}

static bool summa_path__is_alpha(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

static unsigned char summa_path__lower(unsigned char c) {
    return (c >= 'A' && c <= 'Z') ? (unsigned char)(c + ('a' - 'A')) : c;
}

static bool summa_path__eq_seg(SummaPathView a, SummaPathView b, SummaPathFlavor flavor) {
    if (a.len != b.len) {
        return false;
    }
    if (flavor != SUMMA_PATH_WINDOWS) {
        return a.len == 0u || memcmp(a.ptr, b.ptr, a.len) == 0;
    }
    for (size_t i = 0u; i < a.len; ++i) {
        if (summa_path__lower((unsigned char)a.ptr[i]) != summa_path__lower((unsigned char)b.ptr[i])) {
            return false;
        }
    }
    return true;
}

static bool summa_path__buf_reserve(SummaPathBuffer* buf, size_t extra) {
    if (extra > SIZE_MAX - buf->len - 1u) {
        return false;
    }
    size_t needed = buf->len + extra + 1u;
    if (needed <= buf->cap) {
        return true;
    }
    size_t new_cap = buf->cap == 0u ? 64u : buf->cap;
    while (new_cap < needed) {
        if (new_cap > SIZE_MAX / 2u) {
            new_cap = needed;
            break;
        }
        new_cap *= 2u;
    }
    char* grown = (char*)realloc(buf->data, new_cap);
    if (!grown) {
        return false;
    }
    buf->data = grown;
    buf->cap  = new_cap;
    return true;
}

static bool summa_path__buf_init_empty(SummaPathBuffer* buf) {
    *buf = (SummaPathBuffer){0};
    if (!summa_path__buf_reserve(buf, 0u)) {
        return false;
    }
    buf->data[0] = '\0';
    return true;
}

static bool summa_path__buf_push_c(SummaPathBuffer* buf, char c) {
    if (!summa_path__buf_reserve(buf, 1u)) {
        return false;
    }
    buf->data[buf->len++] = c;
    buf->data[buf->len]   = '\0';
    return true;
}

static bool summa_path__buf_push_n(SummaPathBuffer* buf, const char* s, size_t len) {
    if (!summa_path__buf_reserve(buf, len)) {
        return false;
    }
    if (len > 0u && s) {
        memcpy(buf->data + buf->len, s, len);
        buf->len += len;
    }
    buf->data[buf->len] = '\0';
    return true;
}

void summa_path_buffer_free(SummaPathBuffer* buf) {
    if (!buf) {
        return;
    }
    free(buf->data);
    *buf = (SummaPathBuffer){0};
}

void summa_path_parts_free(SummaPathParts* parts) {
    if (!parts) {
        return;
    }
    for (size_t i = 0u; i < parts->count; ++i) {
        free(parts->items[i]);
    }
    free(parts->items);
    *parts = (SummaPathParts){0};
}

/* ── Non-Allocating Slice Views ───────────────────────────────────────────── */

SummaPathView summa_path_root(const char* path, size_t len, SummaPathFlavor flavor) {
    if (!path || len == 0u) {
        return (SummaPathView){.ptr = path ? path : "", .len = 0u};
    }
    if (flavor == SUMMA_PATH_POSIX) {
        if (path[0] == '/') {
            return (SummaPathView){.ptr = path, .len = 1u};
        }
        return (SummaPathView){.ptr = path, .len = 0u};
    }
    /* Windows drive root: C:\ or C:/ or C: */
    if (len >= 2u && summa_path__is_alpha(path[0]) && path[1] == ':') {
        size_t rlen = (len >= 3u && summa_path__is_sep(path[2], flavor)) ? 3u : 2u;
        return (SummaPathView){.ptr = path, .len = rlen};
    }
    /* Windows UNC share: \\server\share(\) */
    if (len >= 2u && summa_path__is_sep(path[0], flavor) && summa_path__is_sep(path[1], flavor)) {
        size_t i = 2u;
        while (i < len && !summa_path__is_sep(path[i], flavor)) {
            i += 1u;
        }
        if (i > 2u && i < len) {
            size_t ssep = i;
            i += 1u;
            size_t sh_start = i;
            while (i < len && !summa_path__is_sep(path[i], flavor)) {
                i += 1u;
            }
            if (i > sh_start) {
                size_t rlen = (i < len && summa_path__is_sep(path[i], flavor)) ? (i + 1u) : i;
                (void)ssep;
                return (SummaPathView){.ptr = path, .len = rlen};
            }
        }
        return (SummaPathView){.ptr = path, .len = 1u};
    }
    if (summa_path__is_sep(path[0], flavor)) {
        return (SummaPathView){.ptr = path, .len = 1u};
    }
    return (SummaPathView){.ptr = path, .len = 0u};
}

bool summa_path_is_abs(const char* path, size_t len, SummaPathFlavor flavor) {
    SummaPathView r = summa_path_root(path, len, flavor);
    if (r.len == 0u) {
        return false;
    }
    if (flavor == SUMMA_PATH_POSIX) {
        return true;
    }
    if (summa_path__is_alpha(r.ptr[0]) && r.ptr[1] == ':') {
        return r.len == 3u;
    }
    if (r.len >= 4u && summa_path__is_sep(r.ptr[0], flavor) && summa_path__is_sep(r.ptr[1], flavor)) {
        return true;
    }
    return false;
}

static size_t summa_path__trim_trailing_seps(const char* path, size_t len, size_t root_len, SummaPathFlavor flavor) {
    while (len > root_len && summa_path__is_sep(path[len - 1u], flavor)) {
        len -= 1u;
    }
    return len;
}

SummaPathView summa_path_basename(const char* path, size_t len, SummaPathFlavor flavor) {
    if (!path || len == 0u) {
        return (SummaPathView){.ptr = ".", .len = 1u};
    }
    SummaPathView root = summa_path_root(path, len, flavor);
    size_t        end  = summa_path__trim_trailing_seps(path, len, root.len, flavor);
    if (end == root.len) {
        return root.len > 0u ? root : (SummaPathView){.ptr = ".", .len = 1u};
    }
    size_t pos = end;
    while (pos > root.len && !summa_path__is_sep(path[pos - 1u], flavor)) {
        pos -= 1u;
    }
    return (SummaPathView){.ptr = path + pos, .len = end - pos};
}

SummaPathView summa_path_dirname(const char* path, size_t len, SummaPathFlavor flavor) {
    if (!path || len == 0u) {
        return (SummaPathView){.ptr = ".", .len = 1u};
    }
    SummaPathView root = summa_path_root(path, len, flavor);
    size_t        end  = summa_path__trim_trailing_seps(path, len, root.len, flavor);
    if (end == root.len) {
        return root.len > 0u ? root : (SummaPathView){.ptr = ".", .len = 1u};
    }
    size_t pos = end;
    while (pos > root.len && !summa_path__is_sep(path[pos - 1u], flavor)) {
        pos -= 1u;
    }
    if (pos == root.len) {
        return root.len > 0u ? root : (SummaPathView){.ptr = ".", .len = 1u};
    }
    size_t dir_end = summa_path__trim_trailing_seps(path, pos, root.len, flavor);
    return (SummaPathView){.ptr = path, .len = dir_end};
}

SummaPathView summa_path_ext(const char* path, size_t len, SummaPathFlavor flavor) {
    SummaPathView base = summa_path_basename(path, len, flavor);
    if (base.len == 0u || (base.len == 1u && base.ptr[0] == '.') ||
        (base.len == 2u && base.ptr[0] == '.' && base.ptr[1] == '.')) {
        return (SummaPathView){.ptr = "", .len = 0u};
    }
    SummaPathView broot = summa_path_root(base.ptr, base.len, flavor);
    if (broot.len == base.len) {
        return (SummaPathView){.ptr = "", .len = 0u};
    }
    for (size_t i = base.len; i > 0u; --i) {
        if (base.ptr[i - 1u] == '.') {
            if (i - 1u == 0u) {
                return (SummaPathView){.ptr = "", .len = 0u};
            }
            return (SummaPathView){.ptr = base.ptr + (i - 1u), .len = base.len - (i - 1u)};
        }
    }
    return (SummaPathView){.ptr = "", .len = 0u};
}

SummaPathView summa_path_stem(const char* path, size_t len, SummaPathFlavor flavor) {
    SummaPathView base = summa_path_basename(path, len, flavor);
    SummaPathView ext  = summa_path_ext(path, len, flavor);
    return (SummaPathView){.ptr = base.ptr, .len = base.len - ext.len};
}

/* ── Internal Segment List ────────────────────────────────────────────────── */

typedef struct SummaPathSegList {
    SummaPathView* segs;
    size_t         count;
    size_t         cap;
} SummaPathSegList;

static bool summa_path__seg_push(SummaPathSegList* list, SummaPathView v) {
    if (list->count == list->cap) {
        size_t         new_cap = list->cap == 0u ? 8u : list->cap * 2u;
        SummaPathView* grown   = (SummaPathView*)realloc(list->segs, new_cap * sizeof(SummaPathView));
        if (!grown) {
            return false;
        }
        list->segs = grown;
        list->cap  = new_cap;
    }
    list->segs[list->count++] = v;
    return true;
}

static bool summa_path__parse_clean_segs(const char*       path,
                                         size_t            len,
                                         SummaPathFlavor   flavor,
                                         SummaPathView*    out_root,
                                         bool*             out_rooted,
                                         SummaPathSegList* segs) {
    SummaPathView root = summa_path_root(path, len, flavor);
    *out_root          = root;
    bool rooted        = false;
    if (root.len > 0u) {
        if (flavor == SUMMA_PATH_POSIX) {
            rooted = true;
        } else if (summa_path__is_alpha(root.ptr[0]) && root.ptr[1] == ':') {
            rooted = (root.len == 3u);
        } else {
            rooted = true; /* UNC or \ */
        }
    }
    *out_rooted = rooted;

    size_t pos = root.len;
    while (pos < len) {
        while (pos < len && summa_path__is_sep(path[pos], flavor)) {
            pos += 1u;
        }
        if (pos >= len) {
            break;
        }
        size_t start = pos;
        while (pos < len && !summa_path__is_sep(path[pos], flavor)) {
            pos += 1u;
        }
        SummaPathView seg = {.ptr = path + start, .len = pos - start};
        if (seg.len == 1u && seg.ptr[0] == '.') {
            continue;
        }
        if (seg.len == 2u && seg.ptr[0] == '.' && seg.ptr[1] == '.') {
            if (segs->count > 0u &&
                !(segs->segs[segs->count - 1u].len == 2u && segs->segs[segs->count - 1u].ptr[0] == '.' &&
                  segs->segs[segs->count - 1u].ptr[1] == '.')) {
                segs->count -= 1u;
            } else if (!rooted) {
                if (!summa_path__seg_push(segs, seg)) {
                    return false;
                }
            }
            continue;
        }
        if (!summa_path__seg_push(segs, seg)) {
            return false;
        }
    }
    return true;
}

static bool
summa_path__emit_root_canon(SummaPathBuffer* out, SummaPathView root, bool has_segs, SummaPathFlavor flavor) {
    if (root.len == 0u) {
        return true;
    }
    char sep = summa_path__sep_char(flavor);
    if (flavor == SUMMA_PATH_POSIX) {
        return summa_path__buf_push_c(out, '/');
    }
    if (summa_path__is_alpha(root.ptr[0]) && root.ptr[1] == ':') {
        if (!summa_path__buf_push_c(out, root.ptr[0]) || !summa_path__buf_push_c(out, ':')) {
            return false;
        }
        if (root.len == 3u) {
            return summa_path__buf_push_c(out, sep);
        }
        return true;
    }
    /* UNC or leading slash */
    if (root.len >= 4u && summa_path__is_sep(root.ptr[0], flavor) && summa_path__is_sep(root.ptr[1], flavor)) {
        size_t rlen = root.len;
        if (summa_path__is_sep(root.ptr[rlen - 1u], flavor)) {
            rlen -= 1u;
        }
        for (size_t i = 0u; i < rlen; ++i) {
            char c = summa_path__is_sep(root.ptr[i], flavor) ? sep : root.ptr[i];
            if (!summa_path__buf_push_c(out, c)) {
                return false;
            }
        }
        if (has_segs && !summa_path__buf_push_c(out, sep)) {
            return false;
        }
        return true;
    }
    return summa_path__buf_push_c(out, sep);
}

static bool summa_path__roots_equal(SummaPathView a, SummaPathView b, SummaPathFlavor flavor) {
    if (flavor == SUMMA_PATH_POSIX) {
        return a.len == b.len;
    }
    if (a.len == 0u && b.len == 0u) {
        return true;
    }
    if (a.len == 0u || b.len == 0u) {
        return false;
    }
    size_t al = summa_path__is_sep(a.ptr[a.len - 1u], flavor) && a.len > 1u ? a.len - 1u : a.len;
    size_t bl = summa_path__is_sep(b.ptr[b.len - 1u], flavor) && b.len > 1u ? b.len - 1u : b.len;
    if (al != bl) {
        return false;
    }
    for (size_t i = 0u; i < al; ++i) {
        char ca = summa_path__is_sep(a.ptr[i], flavor) ? '\\' : (char)summa_path__lower((unsigned char)a.ptr[i]);
        char cb = summa_path__is_sep(b.ptr[i], flavor) ? '\\' : (char)summa_path__lower((unsigned char)b.ptr[i]);
        if (ca != cb) {
            return false;
        }
    }
    return true;
}

/* ── Lexical & Sandbox Operations ─────────────────────────────────────────── */

SummaPathStatus summa_path_clean(const char* path, size_t len, SummaPathFlavor flavor, SummaPathBuffer* out) {
    if (!out || (!path && len > 0u)) {
        return SUMMA_PATH_ERR_INVALID_ARG;
    }
    SummaPathView    root   = {0};
    bool             rooted = false;
    SummaPathSegList segs   = {0};
    if (!summa_path__parse_clean_segs(path ? path : "", len, flavor, &root, &rooted, &segs)) {
        free(segs.segs);
        return SUMMA_PATH_ERR_ALLOC;
    }
    if (!summa_path__buf_init_empty(out)) {
        free(segs.segs);
        return SUMMA_PATH_ERR_ALLOC;
    }
    bool ok = true;
    if (root.len == 0u && segs.count == 0u) {
        ok = summa_path__buf_push_c(out, '.');
    } else {
        ok       = summa_path__emit_root_canon(out, root, segs.count > 0u, flavor);
        char sep = summa_path__sep_char(flavor);
        for (size_t i = 0u; i < segs.count && ok; ++i) {
            if (i > 0u) {
                ok = summa_path__buf_push_c(out, sep);
            }
            ok = ok && summa_path__buf_push_n(out, segs.segs[i].ptr, segs.segs[i].len);
        }
    }
    free(segs.segs);
    if (!ok) {
        summa_path_buffer_free(out);
        return SUMMA_PATH_ERR_ALLOC;
    }
    return SUMMA_PATH_OK;
}

SummaPathStatus
summa_path_join_many(const char* const* parts, size_t count, SummaPathFlavor flavor, SummaPathBuffer* out) {
    if (!out || (count > 0u && !parts)) {
        return SUMMA_PATH_ERR_INVALID_ARG;
    }
    SummaPathBuffer acc = {0};
    if (!summa_path__buf_init_empty(&acc)) {
        return SUMMA_PATH_ERR_ALLOC;
    }
    char sep = summa_path__sep_char(flavor);
    for (size_t i = 0u; i < count; ++i) {
        const char* p = parts[i];
        if (!p || p[0] == '\0') {
            continue;
        }
        size_t plen = strlen(p);
        if (summa_path_root(p, plen, flavor).len > 0u) {
            acc.len     = 0u;
            acc.data[0] = '\0';
            if (!summa_path__buf_push_n(&acc, p, plen)) {
                summa_path_buffer_free(&acc);
                return SUMMA_PATH_ERR_ALLOC;
            }
        } else {
            if (acc.len > 0u && !summa_path__is_sep(acc.data[acc.len - 1u], flavor) &&
                !summa_path__buf_push_c(&acc, sep)) {
                summa_path_buffer_free(&acc);
                return SUMMA_PATH_ERR_ALLOC;
            }
            if (!summa_path__buf_push_n(&acc, p, plen)) {
                summa_path_buffer_free(&acc);
                return SUMMA_PATH_ERR_ALLOC;
            }
        }
    }
    SummaPathStatus st = summa_path_clean(acc.data, acc.len, flavor, out);
    summa_path_buffer_free(&acc);
    return st;
}

SummaPathStatus
summa_path_join(const char* a, size_t alen, const char* b, size_t blen, SummaPathFlavor flavor, SummaPathBuffer* out) {
    if (!out || (!a && alen > 0u) || (!b && blen > 0u)) {
        return SUMMA_PATH_ERR_INVALID_ARG;
    }
    if (blen > 0u && summa_path_root(b, blen, flavor).len > 0u) {
        return summa_path_clean(b, blen, flavor, out);
    }
    if (alen == 0u) {
        return summa_path_clean(b ? b : "", blen, flavor, out);
    }
    if (blen == 0u) {
        return summa_path_clean(a, alen, flavor, out);
    }
    SummaPathBuffer acc = {0};
    if (!summa_path__buf_init_empty(&acc) || !summa_path__buf_push_n(&acc, a, alen) ||
        (!summa_path__is_sep(a[alen - 1u], flavor) && !summa_path__buf_push_c(&acc, summa_path__sep_char(flavor))) ||
        !summa_path__buf_push_n(&acc, b, blen)) {
        summa_path_buffer_free(&acc);
        return SUMMA_PATH_ERR_ALLOC;
    }
    SummaPathStatus st = summa_path_clean(acc.data, acc.len, flavor, out);
    summa_path_buffer_free(&acc);
    return st;
}

SummaPathStatus
summa_path_with_ext(const char* path, size_t len, const char* new_ext, SummaPathFlavor flavor, SummaPathBuffer* out) {
    if (!out || (!path && len > 0u)) {
        return SUMMA_PATH_ERR_INVALID_ARG;
    }
    SummaPathView ext = summa_path_ext(path, len, flavor);
    size_t        end = len - ext.len;
    if (!summa_path__buf_init_empty(out)) {
        return SUMMA_PATH_ERR_ALLOC;
    }
    bool ok = summa_path__buf_push_n(out, path ? path : "", end);
    if (ok && new_ext && new_ext[0] != '\0') {
        if (new_ext[0] != '.') {
            ok = summa_path__buf_push_c(out, '.');
        }
        ok = ok && summa_path__buf_push_n(out, new_ext, strlen(new_ext));
    }
    if (!ok) {
        summa_path_buffer_free(out);
        return SUMMA_PATH_ERR_ALLOC;
    }
    return SUMMA_PATH_OK;
}

SummaPathStatus summa_path_relative(
    const char* base, size_t blen, const char* target, size_t tlen, SummaPathFlavor flavor, SummaPathBuffer* out) {
    if (!out || (!base && blen > 0u) || (!target && tlen > 0u)) {
        return SUMMA_PATH_ERR_INVALID_ARG;
    }
    SummaPathBuffer bc = {0};
    SummaPathBuffer tc = {0};
    SummaPathStatus st = summa_path_clean(base ? base : "", blen, flavor, &bc);
    if (st != SUMMA_PATH_OK) {
        return st;
    }
    st = summa_path_clean(target ? target : "", tlen, flavor, &tc);
    if (st != SUMMA_PATH_OK) {
        summa_path_buffer_free(&bc);
        return st;
    }

    if (summa_path_is_abs(bc.data, bc.len, flavor) != summa_path_is_abs(tc.data, tc.len, flavor)) {
        summa_path_buffer_free(&bc);
        summa_path_buffer_free(&tc);
        return SUMMA_PATH_ERR_INCOMPATIBLE;
    }
    SummaPathView    broot = {0}, troot = {0};
    bool             bro = false, tro = false;
    SummaPathSegList bsegs = {0}, tsegs = {0};
    if (!summa_path__parse_clean_segs(bc.data, bc.len, flavor, &broot, &bro, &bsegs) ||
        !summa_path__parse_clean_segs(tc.data, tc.len, flavor, &troot, &tro, &tsegs)) {
        free(bsegs.segs);
        free(tsegs.segs);
        summa_path_buffer_free(&bc);
        summa_path_buffer_free(&tc);
        return SUMMA_PATH_ERR_ALLOC;
    }
    if (!summa_path__roots_equal(broot, troot, flavor)) {
        free(bsegs.segs);
        free(tsegs.segs);
        summa_path_buffer_free(&bc);
        summa_path_buffer_free(&tc);
        return SUMMA_PATH_ERR_INCOMPATIBLE;
    }

    size_t common = 0u;
    while (common < bsegs.count && common < tsegs.count &&
           summa_path__eq_seg(bsegs.segs[common], tsegs.segs[common], flavor)) {
        common += 1u;
    }
    if (!summa_path__buf_init_empty(out)) {
        free(bsegs.segs);
        free(tsegs.segs);
        summa_path_buffer_free(&bc);
        summa_path_buffer_free(&tc);
        return SUMMA_PATH_ERR_ALLOC;
    }
    bool   ok      = true;
    char   sep     = summa_path__sep_char(flavor);
    size_t emitted = 0u;
    for (size_t i = common; i < bsegs.count && ok; ++i) {
        if (emitted > 0u) {
            ok = summa_path__buf_push_c(out, sep);
        }
        ok = ok && summa_path__buf_push_n(out, "..", 2u);
        emitted += 1u;
    }
    for (size_t i = common; i < tsegs.count && ok; ++i) {
        if (emitted > 0u) {
            ok = summa_path__buf_push_c(out, sep);
        }
        ok = ok && summa_path__buf_push_n(out, tsegs.segs[i].ptr, tsegs.segs[i].len);
        emitted += 1u;
    }
    if (emitted == 0u && ok) {
        ok = summa_path__buf_push_c(out, '.');
    }

    free(bsegs.segs);
    free(tsegs.segs);
    summa_path_buffer_free(&bc);
    summa_path_buffer_free(&tc);
    if (!ok) {
        summa_path_buffer_free(out);
        return SUMMA_PATH_ERR_ALLOC;
    }
    return SUMMA_PATH_OK;
}

SummaPathStatus
summa_path_common_prefix(const char* const* paths, size_t count, SummaPathFlavor flavor, SummaPathBuffer* out) {
    if (!out || !paths || count == 0u) {
        return SUMMA_PATH_ERR_INVALID_ARG;
    }
    SummaPathBuffer first = {0};
    SummaPathStatus st = summa_path_clean(paths[0] ? paths[0] : "", paths[0] ? strlen(paths[0]) : 0u, flavor, &first);
    if (st != SUMMA_PATH_OK) {
        return st;
    }
    SummaPathView    froot = {0};
    bool             fro   = false;
    SummaPathSegList fsegs = {0};
    if (!summa_path__parse_clean_segs(first.data, first.len, flavor, &froot, &fro, &fsegs)) {
        free(fsegs.segs);
        summa_path_buffer_free(&first);
        return SUMMA_PATH_ERR_ALLOC;
    }
    size_t keep  = fsegs.count;
    bool   match = true;
    for (size_t i = 1u; i < count && match; ++i) {
        SummaPathBuffer cur = {0};
        const char*     p   = paths[i] ? paths[i] : "";
        st                  = summa_path_clean(p, strlen(p), flavor, &cur);
        if (st != SUMMA_PATH_OK) {
            free(fsegs.segs);
            summa_path_buffer_free(&first);
            return st;
        }
        SummaPathView    croot = {0};
        bool             cro   = false;
        SummaPathSegList csegs = {0};
        if (!summa_path__parse_clean_segs(cur.data, cur.len, flavor, &croot, &cro, &csegs)) {
            free(csegs.segs);
            summa_path_buffer_free(&cur);
            free(fsegs.segs);
            summa_path_buffer_free(&first);
            return SUMMA_PATH_ERR_ALLOC;
        }
        if (fro != cro || !summa_path__roots_equal(froot, croot, flavor)) {
            match = false;
        } else {
            size_t lim = keep < csegs.count ? keep : csegs.count;
            size_t j   = 0u;
            while (j < lim && summa_path__eq_seg(fsegs.segs[j], csegs.segs[j], flavor)) {
                j += 1u;
            }
            keep = j;
        }
        free(csegs.segs);
        summa_path_buffer_free(&cur);
    }

    if (!summa_path__buf_init_empty(out)) {
        free(fsegs.segs);
        summa_path_buffer_free(&first);
        return SUMMA_PATH_ERR_ALLOC;
    }
    bool ok = true;
    if (match) {
        ok       = summa_path__emit_root_canon(out, froot, keep > 0u, flavor);
        char sep = summa_path__sep_char(flavor);
        for (size_t i = 0u; i < keep && ok; ++i) {
            if (i > 0u) {
                ok = summa_path__buf_push_c(out, sep);
            }
            ok = ok && summa_path__buf_push_n(out, fsegs.segs[i].ptr, fsegs.segs[i].len);
        }
    }
    free(fsegs.segs);
    summa_path_buffer_free(&first);
    if (!ok) {
        summa_path_buffer_free(out);
        return SUMMA_PATH_ERR_ALLOC;
    }
    return SUMMA_PATH_OK;
}

bool summa_path_is_within(const char* root, size_t rlen, const char* candidate, size_t clen, SummaPathFlavor flavor) {
    if (!root || !candidate) {
        return false;
    }
    if (memchr(root, '\0', rlen) || memchr(candidate, '\0', clen)) {
        return false;
    }
    SummaPathBuffer rc = {0}, cc = {0};
    if (summa_path_clean(root, rlen, flavor, &rc) != SUMMA_PATH_OK ||
        summa_path_clean(candidate, clen, flavor, &cc) != SUMMA_PATH_OK) {
        summa_path_buffer_free(&rc);
        summa_path_buffer_free(&cc);
        return false;
    }
    SummaPathView    rroot = {0}, croot = {0};
    bool             rro = false, cro = false;
    SummaPathSegList rsegs = {0}, csegs = {0};
    bool             within = false;
    if (summa_path__parse_clean_segs(rc.data, rc.len, flavor, &rroot, &rro, &rsegs) &&
        summa_path__parse_clean_segs(cc.data, cc.len, flavor, &croot, &cro, &csegs)) {
        if (rro == cro && summa_path__roots_equal(rroot, croot, flavor) && rsegs.count <= csegs.count) {
            within = true;
            for (size_t i = 0u; i < rsegs.count; ++i) {
                if (!summa_path__eq_seg(rsegs.segs[i], csegs.segs[i], flavor)) {
                    within = false;
                    break;
                }
            }
        }
    }
    free(rsegs.segs);
    free(csegs.segs);
    summa_path_buffer_free(&rc);
    summa_path_buffer_free(&cc);
    return within;
}

SummaPathStatus summa_path_join_safe(const char*      root,
                                     size_t           rlen,
                                     const char*      untrusted_rel,
                                     size_t           ulen,
                                     SummaPathFlavor  flavor,
                                     SummaPathBuffer* out) {
    if (!out || !root || rlen == 0u || (!untrusted_rel && ulen > 0u)) {
        return SUMMA_PATH_ERR_INVALID_ARG;
    }
    if (memchr(root, '\0', rlen) || (ulen > 0u && memchr(untrusted_rel, '\0', ulen))) {
        return SUMMA_PATH_ERR_TRAVERSAL;
    }
    if (ulen > 0u && summa_path_root(untrusted_rel, ulen, flavor).len > 0u) {
        return SUMMA_PATH_ERR_TRAVERSAL;
    }
    /* Verify relative traversal depth never dips below root. */
    size_t depth = 0u;
    size_t pos   = 0u;
    while (pos < ulen) {
        while (pos < ulen && summa_path__is_sep(untrusted_rel[pos], flavor)) {
            pos += 1u;
        }
        if (pos >= ulen) {
            break;
        }
        size_t start = pos;
        while (pos < ulen && !summa_path__is_sep(untrusted_rel[pos], flavor)) {
            pos += 1u;
        }
        size_t slen = pos - start;
        if (slen == 1u && untrusted_rel[start] == '.') {
            continue;
        }
        if (slen == 2u && untrusted_rel[start] == '.' && untrusted_rel[start + 1u] == '.') {
            if (depth == 0u) {
                return SUMMA_PATH_ERR_TRAVERSAL;
            }
            depth -= 1u;
        } else {
            depth += 1u;
        }
    }

    SummaPathStatus st = summa_path_join(root, rlen, untrusted_rel ? untrusted_rel : "", ulen, flavor, out);
    if (st != SUMMA_PATH_OK) {
        return st;
    }
    if (!summa_path_is_within(root, rlen, out->data, out->len, flavor)) {
        summa_path_buffer_free(out);
        return SUMMA_PATH_ERR_TRAVERSAL;
    }
    return SUMMA_PATH_OK;
}

static bool summa_path__parts_push(SummaPathParts* parts, const char* s, size_t len) {
    char** grown = (char**)realloc(parts->items, (parts->count + 1u) * sizeof(char*));
    if (!grown) {
        return false;
    }
    parts->items = grown;
    char* copy   = (char*)malloc(len + 1u);
    if (!copy) {
        return false;
    }
    if (len > 0u && s) {
        memcpy(copy, s, len);
    }
    copy[len]                    = '\0';
    parts->items[parts->count++] = copy;
    return true;
}

SummaPathStatus summa_path_split(const char* path, size_t len, SummaPathFlavor flavor, SummaPathParts* out) {
    if (!out || (!path && len > 0u)) {
        return SUMMA_PATH_ERR_INVALID_ARG;
    }
    *out               = (SummaPathParts){0};
    SummaPathView root = summa_path_root(path ? path : "", len, flavor);
    if (root.len > 0u && !summa_path__parts_push(out, root.ptr, root.len)) {
        summa_path_parts_free(out);
        return SUMMA_PATH_ERR_ALLOC;
    }
    size_t pos = root.len;
    while (pos < len) {
        while (pos < len && summa_path__is_sep(path[pos], flavor)) {
            pos += 1u;
        }
        if (pos >= len) {
            break;
        }
        size_t start = pos;
        while (pos < len && !summa_path__is_sep(path[pos], flavor)) {
            pos += 1u;
        }
        if (!summa_path__parts_push(out, path + start, pos - start)) {
            summa_path_parts_free(out);
            return SUMMA_PATH_ERR_ALLOC;
        }
    }
    return SUMMA_PATH_OK;
}

SummaPathStatus summa_path_split_list(const char* list, size_t len, SummaPathFlavor flavor, SummaPathParts* out) {
    if (!out || (!list && len > 0u)) {
        return SUMMA_PATH_ERR_INVALID_ARG;
    }
    *out       = (SummaPathParts){0};
    char delim = (flavor == SUMMA_PATH_WINDOWS) ? ';' : ':';
    if (len == 0u) {
        return SUMMA_PATH_OK;
    }
    size_t pos = 0u;
    while (pos <= len) {
        size_t start = pos;
        while (pos < len && list[pos] != delim) {
            pos += 1u;
        }
        if (pos > start && !summa_path__parts_push(out, list + start, pos - start)) {
            summa_path_parts_free(out);
            return SUMMA_PATH_ERR_ALLOC;
        }
        if (pos == len) {
            break;
        }
        pos += 1u;
    }
    return SUMMA_PATH_OK;
}

#endif /* SUMMA_PATH_IMPLEMENTATION_ONCE */
#endif /* SUMMA_PATH_IMPLEMENTATION */
