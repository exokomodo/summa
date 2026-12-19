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
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

enum {
    BRED_MAKE_MAX_FILE_BYTES = 4 * 1024 * 1024,
    BRED_MAKE_PICKER_LIMIT   = 256,
    BRED_MAKE_LABEL_BUF_CAP  = 192,
    BRED_MAKE_VAR_LIST_INIT  = 16,
};

typedef struct {
    char*  data;
    size_t len;
    size_t cap;
} BredMakeStrBuf;

static bool bred_make_copy(char* dst, size_t cap, const char* src) {
    if (!dst || cap == 0)
        return false;
    if (!src) {
        dst[0] = '\0';
        return true;
    }
    size_t n = strlen(src);
    if (n >= cap) {
        memcpy(dst, src, cap - 1u);
        dst[cap - 1u] = '\0';
        return false;
    }
    memcpy(dst, src, n + 1u);
    return true;
}

static bool bred_make_sb_reserve(BredMakeStrBuf* sb, size_t extra) {
    if (!sb || extra > (size_t)PTRDIFF_MAX - sb->len - 1u)
        return false;
    size_t need = sb->len + extra + 1u;
    if (need <= sb->cap)
        return true;
    size_t next = sb->cap ? sb->cap : 256u;
    while (next < need) {
        if (next > (size_t)PTRDIFF_MAX / 2u) {
            next = need;
            break;
        }
        next *= 2u;
    }
    char* grown = realloc(sb->data, next);
    if (!grown)
        return false;
    sb->data = grown;
    sb->cap  = next;
    return true;
}

static bool bred_make_sb_append_n(BredMakeStrBuf* sb, const char* s, size_t n) {
    if (!sb)
        return false;
    if (n == 0) {
        if (!sb->data && !bred_make_sb_reserve(sb, 0u))
            return false;
        if (sb->data)
            sb->data[sb->len] = '\0';
        return true;
    }
    if (!bred_make_sb_reserve(sb, n))
        return false;
    memcpy(sb->data + sb->len, s, n);
    sb->len += n;
    sb->data[sb->len] = '\0';
    return true;
}

static bool bred_make_sb_append_ch(BredMakeStrBuf* sb, char ch) {
    return bred_make_sb_append_n(sb, &ch, 1u);
}

static void bred_make_sb_reset(BredMakeStrBuf* sb) {
    if (!sb)
        return;
    sb->len = 0;
    if (sb->data)
        sb->data[0] = '\0';
}

static void bred_make_sb_free(BredMakeStrBuf* sb) {
    if (!sb)
        return;
    free(sb->data);
    sb->data = nullptr;
    sb->len  = 0;
    sb->cap  = 0;
}

static bool bred_make_is_dir(const char* path) {
    if (!path || !*path)
        return false;
    struct stat st = {};
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

static bool bred_make_is_file(const char* path) {
    if (!path || !*path)
        return false;
    struct stat st = {};
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

static bool bred_make_parent_dir(const char* path, char* out, size_t cap) {
    char norm[BRED_PATH_CAP] = {};
    if (!bred_project_normalize_path(path, norm, sizeof(norm)))
        return false;
    if (strcmp(norm, "/") == 0)
        return bred_make_copy(out, cap, "/");
    char* slash = strrchr(norm, '/');
    if (!slash || slash == norm)
        return bred_make_copy(out, cap, "/");
    *slash = '\0';
    return bred_make_copy(out, cap, norm);
}

/* ── Makefile Target Parser ────────────────────────────────────────────────── */

void bred_make_target_list_free(BredMakeTargetList* list) {
    if (!list)
        return;
    free(list->items);
    list->items = nullptr;
    list->count = 0;
    list->cap   = 0;
}

static bool bred_make_ends_with_odd_backslash(const char* s, size_t len) {
    size_t count = 0;
    while (len > 0 && s[len - 1u] == '\\') {
        count++;
        len--;
    }
    return (count % 2u) == 1u;
}

static bool bred_make_is_escaped(const char* start, const char* pos) {
    size_t count = 0;
    while (pos > start && pos[-1] == '\\') {
        count++;
        pos--;
    }
    return (count % 2u) == 1u;
}

static size_t bred_make_trim_left(const char* s, size_t len) {
    size_t i = 0;
    while (i < len && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r'))
        i++;
    return i;
}

static size_t bred_make_trim_right(const char* s, size_t len) {
    while (len > 0 && (s[len - 1u] == ' ' || s[len - 1u] == '\t' || s[len - 1u] == '\r'))
        len--;
    return len;
}

static bool bred_make_word_matches(const char* s, size_t len, const char* kw) {
    size_t klen = strlen(kw);
    if (len < klen || strncmp(s, kw, klen) != 0)
        return false;
    if (len == klen)
        return true;
    char next = s[klen];
    return next == ' ' || next == '\t' || next == '\r' || next == '#';
}

static bool bred_make_starts_with_define(const char* s, size_t len) {
    if (bred_make_word_matches(s, len, "define") && len > 6u && (s[6] == ' ' || s[6] == '\t'))
        return true;
    static const char* const MODS[] = {"override", "export", "private"};
    for (size_t i = 0; i < sizeof(MODS) / sizeof(MODS[0]); ++i) {
        size_t mlen = strlen(MODS[i]);
        if (len > mlen && strncmp(s, MODS[i], mlen) == 0 && (s[mlen] == ' ' || s[mlen] == '\t')) {
            size_t rest_off = mlen + bred_make_trim_left(s + mlen, len - mlen);
            if (rest_off < len && bred_make_word_matches(s + rest_off, len - rest_off, "define") &&
                len - rest_off > 6u && (s[rest_off + 6u] == ' ' || s[rest_off + 6u] == '\t')) {
                return true;
            }
        }
    }
    return false;
}

static bool bred_make_is_directive(const char* s, size_t len) {
    static const char* const DIRS[] = {
        "ifeq",
        "ifneq",
        "ifdef",
        "ifndef",
        "else",
        "endif",
        "include",
        "-include",
        "sinclude",
        "export",
        "unexport",
        "vpath",
        "override",
        "private",
        "undefine",
    };
    for (size_t i = 0; i < sizeof(DIRS) / sizeof(DIRS[0]); ++i) {
        size_t dlen = strlen(DIRS[i]);
        if (len >= dlen && strncmp(s, DIRS[i], dlen) == 0) {
            if (len == dlen)
                return true;
            char ch = s[dlen];
            if (ch == ' ' || ch == '\t' || ch == '(')
                return true;
        }
    }
    return false;
}

static size_t bred_make_strip_comment(const char* s, size_t len) {
    int paren = 0;
    int brace = 0;
    for (size_t i = 0; i < len; ++i) {
        if (s[i] == '$' && i + 1u < len && !bred_make_is_escaped(s, s + i)) {
            if (s[i + 1u] == '(') {
                paren++;
                i++;
                continue;
            }
            if (s[i + 1u] == '{') {
                brace++;
                i++;
                continue;
            }
        } else if (s[i] == ')' && paren > 0) {
            paren--;
        } else if (s[i] == '}' && brace > 0) {
            brace--;
        } else if (s[i] == '#' && paren == 0 && brace == 0 && !bred_make_is_escaped(s, s + i)) {
            return i;
        }
    }
    return len;
}

static bool bred_make_is_valid_target_name(const char* tok, size_t len) {
    if (!tok || len == 0 || len >= BRED_MAKE_TARGET_NAME_CAP)
        return false;
    if (tok[0] == '.' && (len == 1u || tok[1] != '/'))
        return false;
    for (size_t i = 0; i < len; ++i) {
        unsigned char c = (unsigned char)tok[i];
        if (c < 33u || c == 127u)
            return false;
        switch (c) {
        case '%':
        case '$':
        case '(':
        case ')':
        case '=':
        case ';':
        case ',':
        case '\'':
        case '"':
        case '`':
        case '*':
        case '?':
            return false;
        default:
            break;
        }
    }
    return true;
}

static bool bred_make_record_target(BredMakeTargetList* out,
                                    bool**              has_rule,
                                    size_t*             has_rule_cap,
                                    const char*         name,
                                    size_t              nlen,
                                    size_t              line,
                                    bool                is_phony,
                                    bool                from_rule) {
    if (!bred_make_is_valid_target_name(name, nlen))
        return true;

    for (size_t i = 0; i < out->count; ++i) {
        if (strlen(out->items[i].name) == nlen && memcmp(out->items[i].name, name, nlen) == 0) {
            if (is_phony)
                out->items[i].is_phony = true;
            if (from_rule && !(*has_rule)[i]) {
                out->items[i].line = line;
                (*has_rule)[i]     = true;
            }
            return true;
        }
    }

    if (out->count == out->cap) {
        size_t next = out->cap ? out->cap * 2u : 32u;
        if (next > (size_t)PTRDIFF_MAX / sizeof(BredMakeTarget))
            return false;
        BredMakeTarget* grown = realloc(out->items, next * sizeof(BredMakeTarget));
        if (!grown)
            return false;
        out->items = grown;
        out->cap   = next;
    }
    if (out->count == *has_rule_cap) {
        size_t next = *has_rule_cap ? *has_rule_cap * 2u : 32u;
        bool*  g    = realloc(*has_rule, next * sizeof(bool));
        if (!g)
            return false;
        *has_rule     = g;
        *has_rule_cap = next;
    }

    BredMakeTarget* t = &out->items[out->count];
    memset(t, 0, sizeof(*t));
    memcpy(t->name, name, nlen);
    t->name[nlen]           = '\0';
    t->is_phony             = is_phony;
    t->line                 = line;
    (*has_rule)[out->count] = from_rule;
    out->count++;
    return true;
}

static bool bred_make_rhs_is_target_var_assign(const char* rhs, size_t len) {
    int paren = 0;
    int brace = 0;
    for (size_t i = 0; i < len; ++i) {
        char c = rhs[i];
        if (c == ';' && paren == 0 && brace == 0)
            return false;
        if (c == '$' && i + 1u < len && !bred_make_is_escaped(rhs, rhs + i)) {
            if (rhs[i + 1u] == '(') {
                paren++;
                i++;
                continue;
            }
            if (rhs[i + 1u] == '{') {
                brace++;
                i++;
                continue;
            }
        } else if (c == ')' && paren > 0) {
            paren--;
        } else if (c == '}' && brace > 0) {
            brace--;
        } else if (c == '=' && paren == 0 && brace == 0) {
            return true;
        }
    }
    return false;
}

static bool bred_make_split_and_record(BredMakeTargetList* out,
                                       bool**              has_rule,
                                       size_t*             has_rule_cap,
                                       const char*         s,
                                       size_t              len,
                                       size_t              line,
                                       bool                is_phony,
                                       bool                from_rule) {
    size_t i = 0;
    while (i < len) {
        while (i < len && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r'))
            i++;
        if (i >= len || s[i] == ';')
            break;
        size_t start = i;
        while (i < len && s[i] != ' ' && s[i] != '\t' && s[i] != '\r' && s[i] != ';')
            i++;
        if (i > start) {
            if (!bred_make_record_target(
                    out, has_rule, has_rule_cap, s + start, i - start, line, is_phony, from_rule)) {
                return false;
            }
        }
    }
    return true;
}

bool bred_make_parse_text(const char* text, size_t len, BredMakeTargetList* out) {
    if (!out)
        return false;
    bred_make_target_list_free(out);
    if (!text || len == 0)
        return true;

    bool*          has_rule     = nullptr;
    size_t         has_rule_cap = 0;
    BredMakeStrBuf logical      = {};
    int            define_depth = 0;
    size_t         pos          = 0;
    size_t         line_no      = 1u;
    bool           ok           = true;

    while (pos < len) {
        size_t      start_line = line_no;
        const char* p          = text + pos;
        const char* nl         = memchr(p, '\n', len - pos);
        size_t      plen       = nl ? (size_t)(nl - p) : (len - pos);
        size_t      advance    = nl ? (plen + 1u) : plen;
        size_t      clean_len  = (plen > 0 && p[plen - 1u] == '\r') ? (plen - 1u) : plen;
        pos += advance;
        line_no++;

        /* Skip recipe lines (starting with tab) including backslash continuations */
        if (clean_len > 0 && p[0] == '\t') {
            bool cont = bred_make_ends_with_odd_backslash(p, clean_len);
            while (cont && pos < len) {
                const char* cp     = text + pos;
                const char* cnl    = memchr(cp, '\n', len - pos);
                size_t      clen   = cnl ? (size_t)(cnl - cp) : (len - pos);
                size_t      cadv   = cnl ? (clen + 1u) : clen;
                size_t      cclean = (clen > 0 && cp[clen - 1u] == '\r') ? (clen - 1u) : clen;
                pos += cadv;
                line_no++;
                cont = bred_make_ends_with_odd_backslash(cp, cclean);
            }
            continue;
        }

        /* Skip pure comment lines without joining continuations */
        size_t lead = bred_make_trim_left(p, clean_len);
        if (lead < clean_len && p[lead] == '#') {
            continue;
        }

        /* Build logical line joining trailing odd backslash continuations */
        bred_make_sb_reset(&logical);
        if (!bred_make_sb_append_n(&logical, p, clean_len)) {
            ok = false;
            break;
        }
        while (bred_make_ends_with_odd_backslash(logical.data, logical.len) && pos < len) {
            logical.len--;
            logical.data[logical.len] = '\0';
            if (!bred_make_sb_append_ch(&logical, ' ')) {
                ok = false;
                break;
            }
            const char* cp     = text + pos;
            const char* cnl    = memchr(cp, '\n', len - pos);
            size_t      clen   = cnl ? (size_t)(cnl - cp) : (len - pos);
            size_t      cadv   = cnl ? (clen + 1u) : clen;
            size_t      cclean = (clen > 0 && cp[clen - 1u] == '\r') ? (clen - 1u) : clen;
            pos += cadv;
            line_no++;
            size_t clead = bred_make_trim_left(cp, cclean);
            if (clead < cclean && !bred_make_sb_append_n(&logical, cp + clead, cclean - clead)) {
                ok = false;
                break;
            }
        }
        if (!ok)
            break;

        const char* s    = logical.data ? logical.data : "";
        size_t      slen = logical.len;
        size_t      lo   = bred_make_trim_left(s, slen);
        s += lo;
        slen -= lo;
        slen = bred_make_trim_right(s, slen);
        if (slen == 0)
            continue;

        if (bred_make_word_matches(s, slen, "endef")) {
            if (define_depth > 0)
                define_depth--;
            continue;
        }
        if (define_depth > 0) {
            if (bred_make_starts_with_define(s, slen))
                define_depth++;
            continue;
        }
        if (bred_make_starts_with_define(s, slen)) {
            define_depth++;
            continue;
        }

        slen = bred_make_strip_comment(s, slen);
        slen = bred_make_trim_right(s, slen);
        if (slen == 0)
            continue;

        if (bred_make_is_directive(s, slen))
            continue;

        /* Find first top-level operator (=, ?=, +=, !=, :=, ::=, :::=, ::, :) */
        int    paren      = 0;
        int    brace      = 0;
        bool   is_assign  = false;
        bool   found_rule = false;
        size_t lhs_end    = 0;
        size_t rhs_start  = 0;

        for (size_t i = 0; i < slen; ++i) {
            char c = s[i];
            if (c == '$' && i + 1u < slen && !bred_make_is_escaped(s, s + i)) {
                if (s[i + 1u] == '(') {
                    paren++;
                    i++;
                    continue;
                }
                if (s[i + 1u] == '{') {
                    brace++;
                    i++;
                    continue;
                }
            } else if (c == ')' && paren > 0) {
                paren--;
            } else if (c == '}' && brace > 0) {
                brace--;
            } else if (paren == 0 && brace == 0) {
                if (c == '=' || ((c == '!' || c == '?' || c == '+') && i + 1u < slen && s[i + 1u] == '=')) {
                    is_assign = true;
                    break;
                }
                if (c == ':') {
                    if (i + 1u < slen && s[i + 1u] == '=') {
                        is_assign = true;
                        break;
                    }
                    if (i + 2u < slen && s[i + 1u] == ':' && s[i + 2u] == '=') {
                        is_assign = true;
                        break;
                    }
                    if (i + 3u < slen && s[i + 1u] == ':' && s[i + 2u] == ':' && s[i + 3u] == '=') {
                        is_assign = true;
                        break;
                    }
                    found_rule = true;
                    lhs_end    = i;
                    rhs_start  = (i + 1u < slen && s[i + 1u] == ':') ? (i + 2u) : (i + 1u);
                    break;
                }
            }
        }

        if (is_assign || !found_rule)
            continue;

        size_t      lhs_len = bred_make_trim_right(s, lhs_end);
        const char* rhs     = s + rhs_start;
        size_t      rhs_len = slen - rhs_start;
        size_t      rlo     = bred_make_trim_left(rhs, rhs_len);
        rhs += rlo;
        rhs_len -= rlo;

        if (lhs_len == 6u && memcmp(s, ".PHONY", 6u) == 0) {
            if (!bred_make_split_and_record(out, &has_rule, &has_rule_cap, rhs, rhs_len, start_line, true, false)) {
                ok = false;
                break;
            }
            continue;
        }

        if (bred_make_rhs_is_target_var_assign(rhs, rhs_len))
            continue;

        if (!bred_make_split_and_record(out, &has_rule, &has_rule_cap, s, lhs_len, start_line, false, true)) {
            ok = false;
            break;
        }
    }

    bred_make_sb_free(&logical);
    free(has_rule);
    if (!ok) {
        bred_make_target_list_free(out);
    }
    return ok;
}

bool bred_make_parse_file(const char* makefile_path, BredMakeTargetList* out) {
    if (!makefile_path || !*makefile_path || !out)
        return false;
    bred_make_target_list_free(out);

    struct stat st = {};
    if (stat(makefile_path, &st) != 0 || !S_ISREG(st.st_mode))
        return false;
    if (st.st_size < 0 || st.st_size > (off_t)BRED_MAKE_MAX_FILE_BYTES)
        return false;

    size_t sz = (size_t)st.st_size;
    FILE*  fp = fopen(makefile_path, "rb");
    if (!fp)
        return false;

    if (sz == 0) {
        fclose(fp);
        return true;
    }

    char* buf = malloc(sz + 1u);
    if (!buf) {
        fclose(fp);
        return false;
    }
    size_t n = fread(buf, 1u, sz, fp);
    fclose(fp);
    buf[n] = '\0';

    bool ok = bred_make_parse_text(buf, n, out);
    free(buf);
    return ok;
}

/* ── Makefile Discovery ────────────────────────────────────────────────────── */

static bool bred_make_find_in_dir(const char* dir, char* out_file, size_t file_cap, char* out_dir, size_t dir_cap) {
    if (!dir || !*dir)
        return false;
    static const char* const NAMES[] = {
        "GNUmakefile",
        "makefile",
        "Makefile",
    };
    DIR* d = opendir(dir);
    if (!d)
        return false;

    int            best_rank = 3;
    struct dirent* ent       = nullptr;
    while ((ent = readdir(d)) != nullptr) {
        for (int rank = 0; rank < best_rank; ++rank) {
            if (strcmp(ent->d_name, NAMES[rank]) == 0) {
                char probe[BRED_PATH_CAP] = {};
                if (bred_project_path_join(dir, NAMES[rank], probe, sizeof(probe)) && bred_make_is_file(probe)) {
                    best_rank = rank;
                }
                break;
            }
        }
        if (best_rank == 0)
            break;
    }
    closedir(d);

    if (best_rank < 3) {
        char probe[BRED_PATH_CAP] = {};
        if (bred_project_path_join(dir, NAMES[best_rank], probe, sizeof(probe))) {
            if (out_file && file_cap > 0)
                bred_make_copy(out_file, file_cap, probe);
            if (out_dir && dir_cap > 0)
                bred_make_copy(out_dir, dir_cap, dir);
            return true;
        }
    }
    return false;
}

static bool bred_make_dir_has_non_make_marker(const char* dir) {
    static const char* const MARKERS[] = {
        ".git",
        "MODULE.bazel",
        "WORKSPACE.bazel",
        "WORKSPACE",
        "Cargo.toml",
        "package.json",
        ".bred-project",
    };
    for (size_t i = 0; i < sizeof(MARKERS) / sizeof(MARKERS[0]); ++i) {
        char        probe[BRED_PATH_CAP] = {};
        struct stat st                   = {};
        if (bred_project_path_join(dir, MARKERS[i], probe, sizeof(probe)) && stat(probe, &st) == 0)
            return true;
    }
    return false;
}

static bool bred_make_path_is_within(const char* path, const char* root) {
    if (!path || !root || !*root)
        return false;
    if (strcmp(root, "/") == 0)
        return path[0] == '/';
    size_t rlen = strlen(root);
    return strncmp(path, root, rlen) == 0 && (path[rlen] == '\0' || path[rlen] == '/');
}

static const BredBuffer* bred_make_active_buffer(const BredEditor* ed) {
    if (!ed || ed->buffer_count == 0)
        return nullptr;
    size_t idx = 0;
    if (ed->pane_count > 0 && ed->active_pane < ed->pane_count &&
        ed->panes[ed->active_pane].buffer_idx < ed->buffer_count) {
        idx = ed->panes[ed->active_pane].buffer_idx;
    }
    return &ed->buffers[idx];
}

static bool bred_make_buffer_dir(const BredBuffer* buf, char* out, size_t cap) {
    if (!buf || buf->path[0] == '\0')
        return false;
    char norm[BRED_PATH_CAP] = {};
    if (!bred_project_normalize_path(buf->path, norm, sizeof(norm)))
        return false;
    if (buf->kind == BRED_BUF_DIRED || bred_make_is_dir(norm))
        return bred_make_copy(out, cap, norm);
    return bred_make_parent_dir(norm, out, cap);
}

bool bred_make_find_makefile(const struct BredEditor* ed,
                             const char*              dir_override,
                             char*                    out_makefile_path,
                             size_t                   makefile_cap,
                             char*                    out_make_dir,
                             size_t                   dir_cap) {
    if (out_makefile_path && makefile_cap > 0)
        out_makefile_path[0] = '\0';
    if (out_make_dir && dir_cap > 0)
        out_make_dir[0] = '\0';

    if (dir_override && *dir_override) {
        char norm[BRED_PATH_CAP] = {};
        if (!bred_project_normalize_path(dir_override, norm, sizeof(norm)))
            return false;
        if (bred_make_is_file(norm)) {
            char parent[BRED_PATH_CAP] = {};
            if (!bred_make_parent_dir(norm, parent, sizeof(parent)))
                return false;
            bred_make_copy(norm, sizeof(norm), parent);
        }
        return bred_make_find_in_dir(norm, out_makefile_path, makefile_cap, out_make_dir, dir_cap);
    }

    const BredBuffer* buf = bred_make_active_buffer(ed);
    if (ed && ed->project_root[0] != '\0') {
        char hard_root[BRED_PATH_CAP] = {};
        if (bred_project_normalize_path(ed->project_root, hard_root, sizeof(hard_root))) {
            char buf_dir[BRED_PATH_CAP] = {};
            if (bred_make_buffer_dir(buf, buf_dir, sizeof(buf_dir)) && bred_make_path_is_within(buf_dir, hard_root)) {
                char cur[BRED_PATH_CAP] = {};
                bred_make_copy(cur, sizeof(cur), buf_dir);
                for (;;) {
                    if (bred_make_find_in_dir(cur, out_makefile_path, makefile_cap, out_make_dir, dir_cap))
                        return true;
                    if (strcmp(cur, hard_root) == 0 || strcmp(cur, "/") == 0)
                        break;
                    char next[BRED_PATH_CAP] = {};
                    if (!bred_make_parent_dir(cur, next, sizeof(next)) || strcmp(next, cur) == 0)
                        break;
                    bred_make_copy(cur, sizeof(cur), next);
                }
            }
            if (bred_make_find_in_dir(hard_root, out_makefile_path, makefile_cap, out_make_dir, dir_cap))
                return true;
        }
    } else if (buf && buf->path[0] != '\0') {
        char buf_dir[BRED_PATH_CAP] = {};
        if (bred_make_buffer_dir(buf, buf_dir, sizeof(buf_dir))) {
            char cur[BRED_PATH_CAP] = {};
            bred_make_copy(cur, sizeof(cur), buf_dir);
            for (;;) {
                if (bred_make_find_in_dir(cur, out_makefile_path, makefile_cap, out_make_dir, dir_cap))
                    return true;
                if (bred_make_dir_has_non_make_marker(cur) || strcmp(cur, "/") == 0)
                    break;
                char next[BRED_PATH_CAP] = {};
                if (!bred_make_parent_dir(cur, next, sizeof(next)) || strcmp(next, cur) == 0)
                    break;
                bred_make_copy(cur, sizeof(cur), next);
            }
        }
    }

    char root[BRED_PATH_CAP] = {};
    if (bred_project_detect_root(ed, root, sizeof(root)) &&
        bred_make_find_in_dir(root, out_makefile_path, makefile_cap, out_make_dir, dir_cap)) {
        return true;
    }

    if (buf && buf->project_dir[0] != '\0' &&
        bred_make_find_in_dir(buf->project_dir, out_makefile_path, makefile_cap, out_make_dir, dir_cap)) {
        return true;
    }

    if (ed && ed->transient_project_dir[0] != '\0' &&
        bred_make_find_in_dir(ed->transient_project_dir, out_makefile_path, makefile_cap, out_make_dir, dir_cap)) {
        return true;
    }

    return false;
}

const char* bred_make_filter_label(BredMakeFilterMode mode) {
    switch (mode) {
    case BRED_MAKE_FILTER_PHONY:
        return "Phony";
    case BRED_MAKE_FILTER_NON_PHONY:
        return "Non-Phony";
    case BRED_MAKE_FILTER_ALL:
    default:
        return "All";
    }
}

/* ── Make Variables & Shell Quoting ────────────────────────────────────────── */

static bool bred_make_var_name_valid(const char* name) {
    if (!name || !*name)
        return false;
    size_t len = strlen(name);
    if (len >= BRED_MAKE_VAR_NAME_CAP)
        return false;
    for (size_t i = 0; i < len; ++i) {
        unsigned char c = (unsigned char)name[i];
        if (!(isalnum(c) || c == '_' || c == '.' || c == '-'))
            return false;
    }
    return true;
}

static size_t bred_make_find_var(const BredEditor* ed, const char* name) {
    if (!ed || !name)
        return BRED_INVALID_IDX;
    for (size_t i = 0; i < ed->make_var_count; ++i) {
        if (strcmp(ed->make_vars[i].name, name) == 0)
            return i;
    }
    return BRED_INVALID_IDX;
}

bool bred_make_unset_var(struct BredEditor* ed, const char* name) {
    if (!ed || !name || !*name)
        return false;
    size_t idx = bred_make_find_var(ed, name);
    if (idx == BRED_INVALID_IDX)
        return false;
    if (idx + 1u < ed->make_var_count) {
        memmove(&ed->make_vars[idx], &ed->make_vars[idx + 1u], (ed->make_var_count - idx - 1u) * sizeof(BredMakeVar));
    }
    ed->make_var_count--;
    snprintf(ed->echo, sizeof(ed->echo), "Unset Make var: %.63s", name);
    return true;
}

bool bred_make_set_var(struct BredEditor* ed, const char* name, const char* value) {
    if (!ed || !bred_make_var_name_valid(name)) {
        if (ed) {
            snprintf(ed->echo, sizeof(ed->echo), "Invalid Make variable name");
            ed->bell_triggered = true;
        }
        return false;
    }
    if (!value || !*value) {
        (void)bred_make_unset_var(ed, name);
        snprintf(ed->echo, sizeof(ed->echo), "Unset Make var: %.63s", name);
        return true;
    }
    if (strlen(value) >= BRED_MAKE_VAR_VAL_CAP) {
        snprintf(ed->echo, sizeof(ed->echo), "Make variable value too long");
        ed->bell_triggered = true;
        return false;
    }

    size_t idx = bred_make_find_var(ed, name);
    if (idx != BRED_INVALID_IDX) {
        bred_make_copy(ed->make_vars[idx].value, sizeof(ed->make_vars[idx].value), value);
        ed->make_vars[idx].enabled = true;
    } else {
        if (ed->make_var_count == ed->make_var_cap) {
            size_t next = ed->make_var_cap ? ed->make_var_cap * 2u : (size_t)BRED_MAKE_VAR_LIST_INIT;
            if (next > (size_t)PTRDIFF_MAX / sizeof(BredMakeVar))
                return false;
            BredMakeVar* grown = realloc(ed->make_vars, next * sizeof(BredMakeVar));
            if (!grown)
                return false;
            ed->make_vars    = grown;
            ed->make_var_cap = next;
        }
        BredMakeVar* v = &ed->make_vars[ed->make_var_count++];
        memset(v, 0, sizeof(*v));
        bred_make_copy(v->name, sizeof(v->name), name);
        bred_make_copy(v->value, sizeof(v->value), value);
        v->enabled = true;
    }
    snprintf(ed->echo, sizeof(ed->echo), "Make var set: %.63s=%.160s", name, value);
    return true;
}

bool bred_make_set_var_expr(struct BredEditor* ed, const char* expr) {
    if (!ed || !expr)
        return false;
    size_t      len  = strlen(expr);
    size_t      lo   = bred_make_trim_left(expr, len);
    const char* s    = expr + lo;
    size_t      slen = bred_make_trim_right(s, len - lo);
    if (slen == 0) {
        snprintf(ed->echo, sizeof(ed->echo), "Expected VAR=value");
        ed->bell_triggered = true;
        return false;
    }
    const char* eq = memchr(s, '=', slen);
    if (!eq || eq == s) {
        snprintf(ed->echo, sizeof(ed->echo), "Expected VAR=value (or VAR= to unset)");
        ed->bell_triggered = true;
        return false;
    }
    size_t nlen = bred_make_trim_right(s, (size_t)(eq - s));
    if (nlen == 0 || nlen >= BRED_MAKE_VAR_NAME_CAP) {
        snprintf(ed->echo, sizeof(ed->echo), "Invalid Make variable name");
        ed->bell_triggered = true;
        return false;
    }
    char name[BRED_MAKE_VAR_NAME_CAP] = {};
    memcpy(name, s, nlen);
    name[nlen] = '\0';

    const char* vptr = eq + 1;
    size_t      vlen = (size_t)((s + slen) - vptr);
    if (vlen >= BRED_MAKE_VAR_VAL_CAP) {
        snprintf(ed->echo, sizeof(ed->echo), "Make variable value too long");
        ed->bell_triggered = true;
        return false;
    }
    char val[BRED_MAKE_VAR_VAL_CAP] = {};
    if (vlen > 0)
        memcpy(val, vptr, vlen);
    val[vlen] = '\0';
    return bred_make_set_var(ed, name, val);
}

bool bred_make_set_var_enabled(struct BredEditor* ed, const char* name, bool enabled) {
    if (!ed || !name)
        return false;
    size_t idx = bred_make_find_var(ed, name);
    if (idx == BRED_INVALID_IDX)
        return false;
    ed->make_vars[idx].enabled = enabled;
    snprintf(ed->echo, sizeof(ed->echo), "Make var %.63s %s", name, enabled ? "enabled" : "disabled");
    return true;
}

bool bred_make_toggle_var(struct BredEditor* ed, const char* name) {
    if (!ed || !name)
        return false;
    size_t idx = bred_make_find_var(ed, name);
    if (idx == BRED_INVALID_IDX)
        return false;
    ed->make_vars[idx].enabled = !ed->make_vars[idx].enabled;
    snprintf(
        ed->echo, sizeof(ed->echo), "Make var %.63s %s", name, ed->make_vars[idx].enabled ? "enabled" : "disabled");
    return true;
}

void bred_make_clear_vars(struct BredEditor* ed) {
    if (!ed)
        return;
    ed->make_var_count = 0;
    snprintf(ed->echo, sizeof(ed->echo), "Cleared all Make variable overrides");
}

static bool bred_make_needs_shell_quote(const char* s) {
    if (!s || !*s)
        return true;
    for (const char* p = s; *p; ++p) {
        unsigned char c = (unsigned char)*p;
        if (isalnum(c))
            continue;
        switch (c) {
        case '_':
        case '.':
        case '/':
        case ':':
        case '=':
        case '+':
        case '-':
        case '@':
        case ',':
        case '%':
            continue;
        default:
            return true;
        }
    }
    return false;
}

static bool bred_make_append_str(char* out, size_t cap, size_t* pos, const char* s) {
    size_t n = strlen(s);
    if (*pos + n >= cap)
        return false;
    memcpy(out + *pos, s, n);
    *pos += n;
    out[*pos] = '\0';
    return true;
}

static bool bred_make_append_ch(char* out, size_t cap, size_t* pos, char ch) {
    if (*pos + 1u >= cap)
        return false;
    out[(*pos)++] = ch;
    out[*pos]     = '\0';
    return true;
}

static bool bred_make_append_quoted(char* out, size_t cap, size_t* pos, const char* tok) {
    if (!bred_make_needs_shell_quote(tok)) {
        return bred_make_append_str(out, cap, pos, tok);
    }
    if (!bred_make_append_ch(out, cap, pos, '\''))
        return false;
    for (const char* p = tok; *p; ++p) {
        if (*p == '\'') {
            if (!bred_make_append_str(out, cap, pos, "'\\''"))
                return false;
        } else {
            if (!bred_make_append_ch(out, cap, pos, *p))
                return false;
        }
    }
    return bred_make_append_ch(out, cap, pos, '\'');
}

bool bred_make_format_command(const struct BredEditor* ed, const char* target, char* out, size_t cap) {
    if (!out || cap < 5u)
        return false;
    out[0]     = '\0';
    size_t pos = 0;
    if (!bred_make_append_str(out, cap, &pos, "make"))
        return false;

    if (ed) {
        for (size_t i = 0; i < ed->make_var_count; ++i) {
            const BredMakeVar* v = &ed->make_vars[i];
            if (!v->enabled)
                continue;
            char pair[BRED_MAKE_VAR_NAME_CAP + BRED_MAKE_VAR_VAL_CAP + 2u] = {};
            int  nw = snprintf(pair, sizeof(pair), "%.63s=%.255s", v->name, v->value);
            if (nw <= 0 || (size_t)nw >= sizeof(pair))
                return false;
            if (!bred_make_append_ch(out, cap, &pos, ' '))
                return false;
            if (!bred_make_append_quoted(out, cap, &pos, pair))
                return false;
        }
    }

    if (target && *target) {
        if (!bred_make_append_ch(out, cap, &pos, ' '))
            return false;
        if (!bred_make_append_quoted(out, cap, &pos, target))
            return false;
    }
    return true;
}

bool bred_make_list_vars(struct BredEditor* ed) {
    if (!ed)
        return false;
    if (ed->make_var_count == 0) {
        snprintf(ed->echo, sizeof(ed->echo), "No Make variable overrides configured");
        return true;
    }

    BredMakeStrBuf sb = {};
    bred_make_sb_append_n(&sb, "Make Variable Overrides\n=======================\n\n", 49u);
    for (size_t i = 0; i < ed->make_var_count; ++i) {
        const BredMakeVar* v        = &ed->make_vars[i];
        char               row[400] = {};
        int rw = snprintf(row, sizeof(row), "  [%s] %.63s=%.255s\n", v->enabled ? "on " : "off", v->name, v->value);
        if (rw > 0) {
            size_t rlen = (size_t)rw < sizeof(row) ? (size_t)rw : sizeof(row) - 1u;
            bred_make_sb_append_n(&sb, row, rlen);
        }
    }

    char preview[BRED_PATH_CAP] = {};
    if (bred_make_format_command(ed, "<target>", preview, sizeof(preview))) {
        char foot[BRED_PATH_CAP + 32u] = {};
        int  fw                        = snprintf(foot, sizeof(foot), "\nCommand preview:\n  %.511s\n", preview);
        if (fw > 0) {
            size_t flen = (size_t)fw < sizeof(foot) ? (size_t)fw : sizeof(foot) - 1u;
            bred_make_sb_append_n(&sb, foot, flen);
        }
    }

    snprintf(ed->echo, sizeof(ed->echo), "%zu Make variable override(s)", ed->make_var_count);
    return bred_show_help_text(ed, sb.data);
}

/* ── Task & Compile Integration ────────────────────────────────────────────── */

static bool bred_make_resolve_dir(const BredEditor* ed, const char* dir_override, char* out_dir, size_t dir_cap) {
    if (dir_override && *dir_override) {
        char norm[BRED_PATH_CAP] = {};
        if (!bred_project_normalize_path(dir_override, norm, sizeof(norm)))
            return false;
        if (bred_make_is_file(norm)) {
            char parent[BRED_PATH_CAP] = {};
            if (!bred_make_parent_dir(norm, parent, sizeof(parent)))
                return false;
            bred_make_copy(norm, sizeof(norm), parent);
        }
        if (!bred_make_is_dir(norm))
            return false;
        return bred_make_copy(out_dir, dir_cap, norm);
    }
    char mkfile[BRED_PATH_CAP] = {};
    return bred_make_find_makefile(ed, nullptr, mkfile, sizeof(mkfile), out_dir, dir_cap);
}

bool bred_make_run_target_in_dir(struct BredEditor* ed,
                                 const char*        target,
                                 const char*        dir_override,
                                 bool               set_as_compile) {
    if (!ed)
        return false;
    char mk_dir[BRED_PATH_CAP] = {};
    if (!bred_make_resolve_dir(ed, dir_override, mk_dir, sizeof(mk_dir))) {
        snprintf(ed->echo, sizeof(ed->echo), "No Makefile found");
        ed->bell_triggered = true;
        return false;
    }
    char cmd[BRED_PATH_CAP] = {};
    if (!bred_make_format_command(ed, target, cmd, sizeof(cmd))) {
        snprintf(ed->echo, sizeof(ed->echo), "Make command too long");
        ed->bell_triggered = true;
        return false;
    }
    return bred_project_compile_start_ex(ed, cmd, mk_dir, set_as_compile);
}

bool bred_make_run_target(struct BredEditor* ed, const char* target, bool set_as_compile) {
    return bred_make_run_target_in_dir(ed, target, nullptr, set_as_compile);
}

bool bred_make_set_compile_target_in_dir(struct BredEditor* ed, const char* target, const char* dir_override) {
    if (!ed)
        return false;
    char mk_dir[BRED_PATH_CAP] = {};
    if (!bred_make_resolve_dir(ed, dir_override, mk_dir, sizeof(mk_dir))) {
        snprintf(ed->echo, sizeof(ed->echo), "No Makefile found");
        ed->bell_triggered = true;
        return false;
    }
    char cmd[BRED_PATH_CAP] = {};
    if (!bred_make_format_command(ed, target, cmd, sizeof(cmd))) {
        snprintf(ed->echo, sizeof(ed->echo), "Make command too long");
        ed->bell_triggered = true;
        return false;
    }
    return bred_project_set_compile_command(ed, cmd, mk_dir);
}

bool bred_make_set_compile_target(struct BredEditor* ed, const char* target) {
    return bred_make_set_compile_target_in_dir(ed, target, nullptr);
}

/* ── Interactive Target Picker ─────────────────────────────────────────────── */

typedef struct {
    size_t      idx;
    int         score;
    const char* name;
    char        label[BRED_MAKE_LABEL_BUF_CAP];
} BredMakePickEntry;

static int bred_make_pick_cmp(const void* a, const void* b) {
    const BredMakePickEntry* ma = (const BredMakePickEntry*)a;
    const BredMakePickEntry* mb = (const BredMakePickEntry*)b;
    if (ma->score != mb->score)
        return (mb->score > ma->score) ? 1 : -1;
    size_t la = strlen(ma->name);
    size_t lb = strlen(mb->name);
    if (la != lb)
        return (la < lb) ? -1 : 1;
    return strcmp(ma->name, mb->name);
}

static bool bred_make_ensure_filtered_cap(BredEditor* ed, size_t need) {
    if (need <= ed->make_picker_filtered_cap)
        return true;
    size_t next = ed->make_picker_filtered_cap ? ed->make_picker_filtered_cap : 32u;
    while (next < need) {
        if (next > (size_t)PTRDIFF_MAX / sizeof(size_t))
            return false;
        next *= 2u;
    }
    size_t* grown = realloc(ed->make_picker_filtered, next * sizeof(size_t));
    if (!grown)
        return false;
    ed->make_picker_filtered     = grown;
    ed->make_picker_filtered_cap = next;
    return true;
}

void bred_make_picker_clear(struct BredEditor* ed) {
    if (!ed)
        return;
    bred_make_target_list_free(&ed->make_picker_targets);
    ed->make_picker_filtered_count = 0;
    ed->make_picker_set_compile    = false;
    ed->make_picker_dir[0]         = '\0';
    ed->make_picker_file[0]        = '\0';
}

bool bred_make_picker_open(struct BredEditor* ed, BredMakeFilterMode initial_filter, bool set_compile_mode) {
    if (!ed)
        return false;
    bred_make_picker_clear(ed);

    char mkfile[BRED_PATH_CAP] = {};
    char mk_dir[BRED_PATH_CAP] = {};
    if (!bred_make_find_makefile(ed, nullptr, mkfile, sizeof(mkfile), mk_dir, sizeof(mk_dir))) {
        snprintf(ed->echo, sizeof(ed->echo), "No Makefile found");
        ed->bell_triggered = true;
        return false;
    }

    if (!bred_make_parse_file(mkfile, &ed->make_picker_targets) || ed->make_picker_targets.count == 0) {
        bred_make_picker_clear(ed);
        snprintf(ed->echo, sizeof(ed->echo), "No targets found in Makefile");
        ed->bell_triggered = true;
        return false;
    }

    bred_make_copy(ed->make_picker_dir, sizeof(ed->make_picker_dir), mk_dir);
    bred_make_copy(ed->make_picker_file, sizeof(ed->make_picker_file), mkfile);
    ed->make_picker_filter      = (initial_filter < BRED_MAKE_FILTER_COUNT) ? initial_filter : BRED_MAKE_FILTER_ALL;
    ed->make_picker_set_compile = set_compile_mode;

    bred_minibuffer_open(ed, BRED_MINI_MAKE_TARGET, "");
    bred_make_picker_update_candidates(ed);
    return true;
}

void bred_make_picker_update_candidates(struct BredEditor* ed) {
    if (!ed || ed->mini_mode != BRED_MINI_MAKE_TARGET)
        return;
    bred_minibuffer_clear_candidates(ed);
    ed->make_picker_filtered_count = 0;

    size_t n = ed->make_picker_targets.count;
    if (n == 0)
        return;
    if (n > (size_t)PTRDIFF_MAX / sizeof(BredMakePickEntry))
        return;

    BredMakePickEntry* entries = calloc(n, sizeof(BredMakePickEntry));
    if (!entries)
        return;

    size_t mcount = 0;
    for (size_t i = 0; i < n; ++i) {
        const BredMakeTarget* t = &ed->make_picker_targets.items[i];
        if (ed->make_picker_filter == BRED_MAKE_FILTER_PHONY && !t->is_phony)
            continue;
        if (ed->make_picker_filter == BRED_MAKE_FILTER_NON_PHONY && t->is_phony)
            continue;

        int score = 0;
        if (ed->mini_input[0] != '\0' && !bred_fuzzy_score(ed->mini_input, t->name, &score))
            continue;

        BredMakePickEntry* e = &entries[mcount++];
        e->idx               = i;
        e->score             = score;
        e->name              = t->name;
        snprintf(e->label, sizeof(e->label), "%.127s [%s] L%zu", t->name, t->is_phony ? "phony" : "file", t->line);
    }

    if (ed->mini_input[0] != '\0' && mcount > 1u) {
        qsort(entries, mcount, sizeof(BredMakePickEntry), bred_make_pick_cmp);
    }

    size_t limit = mcount < (size_t)BRED_MAKE_PICKER_LIMIT ? mcount : (size_t)BRED_MAKE_PICKER_LIMIT;
    if (bred_make_ensure_filtered_cap(ed, limit)) {
        for (size_t i = 0; i < limit; ++i) {
            ed->make_picker_filtered[ed->make_picker_filtered_count++] = entries[i].idx;
            bred_minibuffer_push_candidate(ed, entries[i].label);
        }
    }

    free(entries);
    ed->mini_cand_index  = 0;
    ed->mini_cand_cycled = false;
}

void bred_make_picker_cycle_filter(struct BredEditor* ed) {
    if (!ed || ed->mini_mode != BRED_MINI_MAKE_TARGET)
        return;
    ed->make_picker_filter = (BredMakeFilterMode)(((int)ed->make_picker_filter + 1) % (int)BRED_MAKE_FILTER_COUNT);
    bred_make_picker_update_candidates(ed);
}

bool bred_make_picker_select_index(struct BredEditor* ed, size_t cand_index, bool set_as_compile) {
    if (!ed)
        return false;
    if (ed->make_picker_filtered_count == 0) {
        bred_make_picker_clear(ed);
        snprintf(ed->echo, sizeof(ed->echo), "No matching Make target");
        ed->bell_triggered = true;
        return false;
    }

    size_t ci   = cand_index < ed->make_picker_filtered_count ? cand_index : 0u;
    size_t tidx = ed->make_picker_filtered[ci];
    if (tidx >= ed->make_picker_targets.count) {
        bred_make_picker_clear(ed);
        return false;
    }

    char target[BRED_MAKE_TARGET_NAME_CAP] = {};
    char dir[BRED_PATH_CAP]                = {};
    bred_make_copy(target, sizeof(target), ed->make_picker_targets.items[tidx].name);
    bred_make_copy(dir, sizeof(dir), ed->make_picker_dir);
    bred_make_picker_clear(ed);

    if (set_as_compile) {
        return bred_make_set_compile_target_in_dir(ed, target, dir[0] ? dir : nullptr);
    }
    return bred_make_run_target_in_dir(ed, target, dir[0] ? dir : nullptr, false);
}

void bred_make_free(struct BredEditor* ed) {
    if (!ed)
        return;
    free(ed->make_vars);
    ed->make_vars      = nullptr;
    ed->make_var_count = 0;
    ed->make_var_cap   = 0;
    bred_make_picker_clear(ed);
    free(ed->make_picker_filtered);
    ed->make_picker_filtered       = nullptr;
    ed->make_picker_filtered_count = 0;
    ed->make_picker_filtered_cap   = 0;
}
