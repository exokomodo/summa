#include <bred/bred_editor.h>
#include <bred/bred_extension.h>
#include <bred/bred_highlight.h>
#include <bred/bred_mode.h>
#include <bred/bred_scheme.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <summa/glob/glob.h>

/* ── Registry ───────────────────────────────────────────────────────────────── */

#define BRED_STRS(...) ((const char* const[]){__VA_ARGS__, nullptr})

static const BredMode BRED_BUILTIN_MODES[BRED_MODE_BUILTIN_COUNT] = {
    [BRED_MODE_FUNDAMENTAL] = {.name    = "Fundamental",
                               .aliases = BRED_STRS("text"),
                               .comment = "; ",
                               .parent  = BRED_MODE_NONE},
    [BRED_MODE_SCHEME]      = {.name     = "Scheme",
                               .aliases  = BRED_STRS("lisp"),
                               .patterns = BRED_STRS("*.scm", "*.ss", "*.sld"),
                               .shebangs = BRED_STRS("scheme", "guile", "gosh", "chibi-scheme"),
                               .comment  = "; ",
                               .parent   = BRED_MODE_NONE},
    [BRED_MODE_C]           = {.name     = "C",
                               .aliases  = BRED_STRS("c23", "cpp"),
                               .patterns = BRED_STRS("*.c", "*.h", "*.cc", "*.cpp", "*.cxx", "*.hh", "*.hpp", "*.hxx"),
                               .comment  = "// ",
                               .parent   = BRED_MODE_NONE},
    [BRED_MODE_DAYBREAK]    = {.name     = "Daybreak",
                               .patterns = BRED_STRS("*.day"),
                               .comment  = "? ",
                               .parent   = BRED_MODE_NONE},
    [BRED_MODE_DRON] = {.name = "DRON", .patterns = BRED_STRS("*.dron"), .comment = "; ", .parent = BRED_MODE_NONE},
    [BRED_MODE_MARKDOWN]   = {.name     = "Markdown",
                              .aliases  = BRED_STRS("md"),
                              .patterns = BRED_STRS("*.md", "*.markdown"),
                              .comment  = "<!-- ",
                              .parent   = BRED_MODE_NONE},
    [BRED_MODE_BAZEL]      = {.name     = "Bazel",
                              .aliases  = BRED_STRS("starlark"),
                              .patterns = BRED_STRS(
                                  "BUILD", "BUILD.bazel", "MODULE.bazel", "WORKSPACE", "WORKSPACE.bazel", "*.bzl"),
                              .comment = "# ",
                              .parent  = BRED_MODE_NONE},
    [BRED_MODE_CLOJURE]    = {.name     = "Clojure",
                              .aliases  = BRED_STRS("clj", "cljs", "edn"),
                              .patterns = BRED_STRS("*.clj", "*.cljs", "*.cljc", "*.edn", "*.bb"),
                              .shebangs = BRED_STRS("bb", "clojure"),
                              .comment  = "; ",
                              .parent   = BRED_MODE_NONE},
    [BRED_MODE_RUST]       = {.name     = "Rust",
                              .aliases  = BRED_STRS("rs"),
                              .patterns = BRED_STRS("*.rs"),
                              .comment  = "// ",
                              .parent   = BRED_MODE_NONE},
    [BRED_MODE_GO]         = {.name     = "Go",
                              .aliases  = BRED_STRS("golang"),
                              .patterns = BRED_STRS("*.go"),
                              .comment  = "// ",
                              .parent   = BRED_MODE_NONE},
    [BRED_MODE_TYPESCRIPT] = {.name     = "TypeScript",
                              .aliases  = BRED_STRS("ts", "tsx"),
                              .patterns = BRED_STRS("*.ts", "*.tsx", "*.mts", "*.cts"),
                              .shebangs = BRED_STRS("ts-node", "tsx"),
                              .comment  = "// ",
                              .parent   = BRED_MODE_NONE},
    [BRED_MODE_JAVASCRIPT] = {.name     = "JavaScript",
                              .aliases  = BRED_STRS("js", "jsx"),
                              .patterns = BRED_STRS("*.js", "*.jsx", "*.mjs", "*.cjs"),
                              .shebangs = BRED_STRS("node", "deno", "bun"),
                              .comment  = "// ",
                              .parent   = BRED_MODE_NONE},
    [BRED_MODE_HTML]       = {.name     = "HTML",
                              .aliases  = BRED_STRS("xml", "svg"),
                              .patterns = BRED_STRS("*.html", "*.htm", "*.xml", "*.svg"),
                              .comment  = "<!-- ",
                              .parent   = BRED_MODE_NONE},
    [BRED_MODE_CSS]        = {.name     = "CSS",
                              .aliases  = BRED_STRS("scss"),
                              .patterns = BRED_STRS("*.css", "*.scss"),
                              .comment  = "// ",
                              .parent   = BRED_MODE_NONE},
    [BRED_MODE_JSON]       = {.name     = "JSON",
                              .aliases  = BRED_STRS("jsonl", "jsonc"),
                              .patterns = BRED_STRS("*.json", "*.jsonl", "*.jsonc"),
                              .comment  = "// ",
                              .parent   = BRED_MODE_NONE},
    [BRED_MODE_YAML]       = {.name     = "YAML",
                              .aliases  = BRED_STRS("yml"),
                              .patterns = BRED_STRS("*.yml", "*.yaml"),
                              .comment  = "# ",
                              .parent   = BRED_MODE_NONE},
    [BRED_MODE_TOML]  = {.name = "TOML", .patterns = BRED_STRS("*.toml"), .comment = "# ", .parent = BRED_MODE_NONE},
    [BRED_MODE_SHELL] = {.name     = "Shell",
                         .aliases  = BRED_STRS("sh", "bash", "zsh"),
                         .patterns = BRED_STRS(
                             ".bashrc", ".zshrc", ".profile", ".bash_profile", ".zprofile", "*.sh", "*.bash", "*.zsh"),
                         .shebangs = BRED_STRS("sh", "bash", "zsh", "dash", "ksh", "ash"),
                         .comment  = "# ",
                         .parent   = BRED_MODE_NONE},
    [BRED_MODE_MAKEFILE] = {.name     = "Makefile",
                            .aliases  = BRED_STRS("make"),
                            .patterns = BRED_STRS("Makefile", "makefile", "GNUmakefile", "*.mk", "*.mak"),
                            .shebangs = BRED_STRS("make", "gmake"),
                            .comment  = "# ",
                            .parent   = BRED_MODE_NONE},
};

static bool bred_mode_streq_ci(const char* a, const char* b) {
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return false;
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

static bool bred_mode_streq_ci_n(const char* s, const char* lit, size_t len) {
    for (size_t i = 0; i < len; ++i) {
        if (tolower((unsigned char)s[i]) != tolower((unsigned char)lit[i]))
            return false;
    }
    return lit[len] == '\0';
}

static bool bred_has_suffix_ci(const char* s, const char* suf) {
    if (!s || !suf)
        return false;
    size_t sl = strlen(s);
    size_t fl = strlen(suf);
    if (sl < fl)
        return false;
    const char* tail = s + (sl - fl);
    for (size_t i = 0; i < fl; ++i) {
        if (tolower((unsigned char)tail[i]) != tolower((unsigned char)suf[i]))
            return false;
    }
    return true;
}

static const char* bred_basename(const char* s) {
    if (!s)
        return "";
    const char* slash = strrchr(s, '/');
    return slash ? slash + 1 : s;
}

static bool bred_mode_reserve(void** items, size_t* cap, size_t need, size_t item_size) {
    if (need <= *cap)
        return true;
    const size_t next  = *cap ? *cap * 2u : 32u;
    void*        grown = realloc(*items, next * item_size);
    if (!grown)
        return false;
    *items = grown;
    *cap   = next;
    return true;
}

bool bred_modes_init(BredModeRegistry* reg) {
    if (!bred_mode_reserve((void**)&reg->items, &reg->cap, BRED_MODE_BUILTIN_COUNT, sizeof(*reg->items)))
        return false;
    memcpy(reg->items, BRED_BUILTIN_MODES, sizeof(BRED_BUILTIN_MODES));
    reg->count = BRED_MODE_BUILTIN_COUNT;
    return true;
}

static void bred_strs_free(char** strs) {
    for (size_t i = 0; strs && strs[i]; ++i)
        free(strs[i]);
    free(strs);
}

static void bred_mode_release(BredMode* m) {
    km_host_value_free(&m->on_enter);
    km_host_value_free(&m->on_exit);
    bred_strs_free(m->owned_patterns);
    bred_strs_free(m->owned_shebangs);
    free(m->owned_comment);
    if (m->shadowed)
        bred_mode_release(m->shadowed);
    free(m->shadowed);
}

static void bred_mode_bury(BredMode* m) {
    bred_mode_release(m);
    BredMode grave = {.parent = BRED_MODE_NONE, .dead = true};
    memcpy(grave.name, m->name, sizeof(grave.name));
    *m = grave;
}

void bred_modes_free(BredModeRegistry* reg) {
    for (size_t i = 0; i < reg->count; ++i)
        bred_mode_release(&reg->items[i]);
    free(reg->items);
    for (size_t i = 0; i < reg->keymap_count; ++i)
        free(reg->keymaps[i].binds);
    free(reg->keymaps);
    bred_highlighters_free(reg);
    *reg = (BredModeRegistry){0};
}

static char* bred_str_dup(const char* s) {
    const size_t n    = strlen(s) + 1u;
    char*        copy = malloc(n);
    return copy ? memcpy(copy, s, n) : nullptr;
}

static bool bred_strs_dup(char* const* strs, char*** out) {
    size_t count = 0;
    while (strs && strs[count])
        count++;
    *out = strs ? calloc(count + 1u, sizeof(**out)) : nullptr;
    for (size_t i = 0; *out && i < count; ++i) {
        const size_t n = strlen(strs[i]) + 1u;
        if (!((*out)[i] = malloc(n)))
            return false;
        memcpy((*out)[i], strs[i], n);
    }
    return !strs || *out;
}

/* Whatever the result, `out` can be released. */
static bool bred_mode_copy(const BredMode* m, BredMode* out) {
    *out          = *m;
    out->on_enter = km_host_value_clone(&m->on_enter);
    out->on_exit  = km_host_value_clone(&m->on_exit);
    out->shadowed = nullptr;
    bool ok       = bred_strs_dup(m->owned_patterns, &out->owned_patterns);
    ok            = bred_strs_dup(m->owned_shebangs, &out->owned_shebangs) && ok;
    if (m->owned_patterns)
        out->patterns = (const char* const*)out->owned_patterns;
    if (m->owned_shebangs)
        out->shebangs = (const char* const*)out->owned_shebangs;
    out->owned_comment = m->owned_comment ? bred_str_dup(m->owned_comment) : nullptr;
    ok                 = ok && (!m->owned_comment || out->owned_comment);
    if (m->owned_comment)
        out->comment = out->owned_comment;
    if (ok && m->shadowed) {
        out->shadowed = calloc(1u, sizeof(*out->shadowed));
        ok            = out->shadowed && bred_mode_copy(m->shadowed, out->shadowed);
    }
    return ok;
}

bool bred_modes_copy(const BredModeRegistry* reg, BredModeRegistry* out) {
    *out = (BredModeRegistry){
        .items   = calloc(reg->count, sizeof(*reg->items)),
        .keymaps = calloc(reg->keymap_count + 1u, sizeof(*reg->keymaps)),
    };
    bool ok = out->items && out->keymaps;
    while (ok && out->count < reg->count) {
        ok = bred_mode_copy(&reg->items[out->count], &out->items[out->count]);
        out->count++;
    }
    while (ok && out->keymap_count < reg->keymap_count) {
        const BredKeymap* src = &reg->keymaps[out->keymap_count];
        BredKeymap*       dst = &out->keymaps[out->keymap_count++];
        if (src->count == 0u)
            continue;
        dst->binds = malloc(src->count * sizeof(*dst->binds));
        ok         = dst->binds != nullptr;
        if (ok) {
            memcpy(dst->binds, src->binds, src->count * sizeof(*dst->binds));
            dst->count = dst->cap = src->count;
        }
    }
    ok = ok && bred_highlighters_copy(reg, out);
    if (!ok)
        bred_modes_free(out);
    return ok;
}

void bred_modes_restore(BredModeRegistry* reg, BredModeRegistry* copy) {
    for (size_t i = 0; i < reg->count; ++i) {
        if (i >= copy->count) {
            bred_mode_bury(&reg->items[i]);
            continue;
        }
        bred_mode_release(&reg->items[i]);
        reg->items[i] = copy->items[i];
    }
    for (size_t i = 0; i < reg->keymap_count; ++i) {
        free(reg->keymaps[i].binds);
        reg->keymaps[i] = i < copy->keymap_count ? copy->keymaps[i] : (BredKeymap){0};
    }
    free(copy->items);
    free(copy->keymaps);
    bred_highlighters_free(reg);
    reg->highlighters      = copy->highlighters;
    reg->highlighter_count = copy->highlighter_count;
    reg->highlighter_cap   = copy->highlighter_cap;
    *copy                  = (BredModeRegistry){0};
}

/* True when `mode` is `target` or one of its descendants, also through dead modes, which can come back. */
static bool bred_mode_descends(const BredModeRegistry* reg, BredMajorMode mode, BredMajorMode target) {
    while (mode < reg->count && mode != target)
        mode = reg->items[mode].parent;
    return mode == target;
}

static void bred_mode_unshadow(BredMode* top, uint32_t owner) {
    for (BredMode** at = &top->shadowed; *at; at = &(*at)->shadowed) {
        BredMode* m = *at;
        if (m->owner != owner)
            continue;
        *at         = m->shadowed;
        m->shadowed = nullptr;
        bred_mode_release(m);
        free(m);
        return;
    }
}

void bred_modes_drop_owner(BredModeRegistry* reg, uint32_t owner) {
    bred_highlighters_drop_owner(reg, owner);
    for (size_t i = 0; i < reg->count; ++i) {
        BredMode* top = &reg->items[i];
        bred_mode_unshadow(top, owner);
        if (top->dead || top->owner != owner)
            continue;
        BredMode* under = top->shadowed;
        if (!under) {
            bred_mode_bury(top);
            continue;
        }
        top->shadowed = nullptr;
        bred_mode_release(top);
        *top = *under;
        free(under);
        /* Its parent may have come to inherit from it while it was covered. */
        const BredMajorMode parent = top->parent;
        top->parent                = BRED_MODE_NONE;
        if (parent < reg->count && !bred_mode_descends(reg, parent, (BredMajorMode)i))
            top->parent = parent;
    }
    for (size_t i = 0; i < reg->keymap_count; ++i) {
        BredKeymap* km = &reg->keymaps[i];
        bred_keymap_drop_owner(km->binds, &km->count, owner);
        if (km->count == 0u) {
            free(km->binds);
            *km = (BredKeymap){0};
        }
    }
}

static size_t bred_mode_count(const BredModeRegistry* reg) {
    return reg ? reg->count : BRED_MODE_BUILTIN_COUNT;
}

const BredMode* bred_mode_get(const BredModeRegistry* reg, BredMajorMode mode) {
    const BredMode* items = reg ? reg->items : BRED_BUILTIN_MODES;
    return &items[mode < bred_mode_count(reg) ? mode : BRED_MODE_FUNDAMENTAL];
}

static bool bred_mode_usable(const BredModeRegistry* reg, BredMajorMode mode, bool minor) {
    return mode < bred_mode_count(reg) && !bred_mode_get(reg, mode)->dead && bred_mode_get(reg, mode)->minor == minor;
}

BredMajorMode bred_mode_parent(const BredModeRegistry* reg, BredMajorMode mode) {
    const BredMajorMode parent = bred_mode_get(reg, mode)->parent;
    return bred_mode_usable(reg, parent, false) ? parent : BRED_MODE_NONE;
}

/* Also finds dead modes. */
static bool bred_mode_find_named(const BredModeRegistry* reg, const char* name, BredMajorMode* out) {
    for (BredMajorMode i = 0; i < bred_mode_count(reg); ++i) {
        if (bred_mode_streq_ci(bred_mode_get(reg, i)->name, name)) {
            *out = i;
            return true;
        }
    }
    return false;
}

bool bred_mode_find(const BredModeRegistry* reg, const char* name, BredMajorMode* out) {
    if (!name || !out)
        return false;
    if (bred_mode_find_named(reg, name, out))
        return !bred_mode_get(reg, *out)->dead;
    for (BredMajorMode i = 0; i < bred_mode_count(reg); ++i) {
        const char* const* alias = bred_mode_get(reg, i)->aliases;
        while (alias && *alias && !bred_mode_streq_ci(*alias, name))
            alias++;
        if (alias && *alias) {
            *out = i;
            return true;
        }
    }
    return false;
}

BredMajorMode bred_mode_language(const BredModeRegistry* reg, BredMajorMode mode) {
    while (mode >= BRED_MODE_BUILTIN_COUNT && mode < bred_mode_count(reg))
        mode = bred_mode_parent(reg, mode);
    return mode < BRED_MODE_BUILTIN_COUNT ? mode : BRED_MODE_FUNDAMENTAL;
}

BredMajorMode bred_buffer_language(const BredBuffer* buf) {
    return bred_mode_language(buf->modes, buf->mode);
}

const char* bred_mode_name(BredMajorMode mode) {
    return bred_mode_get(nullptr, mode)->name;
}

bool bred_mode_from_name(const char* name, BredMajorMode* out) {
    return bred_mode_find(nullptr, name, out);
}

const char* bred_mode_line_comment(BredMajorMode mode) {
    return bred_mode_get(nullptr, mode)->comment;
}

const char* bred_modes_line_comment(const BredModeRegistry* reg, BredMajorMode mode) {
    for (BredMajorMode m = mode; m < bred_mode_count(reg); m = bred_mode_parent(reg, m)) {
        if (bred_mode_get(reg, m)->comment)
            return bred_mode_get(reg, m)->comment;
    }
    return bred_mode_line_comment(bred_mode_language(reg, mode));
}

/* ── Detection ──────────────────────────────────────────────────────────────── */

static bool bred_mode_pattern_matches(const char* pattern, const char* file_name) {
    static const char META[] = "*?[{\\";
    if (pattern[0] == '*' && !strpbrk(pattern + 1, META))
        return bred_has_suffix_ci(file_name, pattern + 1);
    if (!strpbrk(pattern, META))
        return strcmp(pattern, file_name) == 0;
    return summa_glob_match_cstr(pattern, file_name, SUMMA_GLOB_BRACES);
}

/* The program a "#!" line runs, seen through env; false when the line is not one. */
static bool
bred_shebang_interpreter(const char* first_line, size_t first_line_len, const char** out, size_t* out_len) {
    if (!first_line || first_line_len < 3u || first_line[0] != '#' || first_line[1] != '!')
        return false;

    size_t pos = 2u;
    while (pos < first_line_len && (first_line[pos] == ' ' || first_line[pos] == '\t'))
        pos++;
    size_t tok_start = pos;
    while (pos < first_line_len && first_line[pos] > ' ')
        pos++;
    size_t tok_end = pos;

    /* Extract basename of first path token */
    size_t base_start = tok_start;
    for (size_t k = tok_start; k < tok_end; ++k) {
        if (first_line[k] == '/')
            base_start = k + 1u;
    }
    const char* interp = first_line + base_start;
    size_t      ilen   = tok_end - base_start;

    if (ilen == 3u && bred_mode_streq_ci_n(interp, "env", 3u)) {
        while (pos < first_line_len) {
            while (pos < first_line_len && (first_line[pos] == ' ' || first_line[pos] == '\t'))
                pos++;
            if (pos >= first_line_len)
                break;
            size_t a0 = pos;
            while (pos < first_line_len && first_line[pos] > ' ')
                pos++;
            size_t a1 = pos;
            if (a1 - a0 >= 1u && first_line[a0] == '-') {
                continue; /* skip -S or other flags */
            }
            if (memchr(first_line + a0, '=', a1 - a0) != nullptr) {
                continue; /* skip env var assignment like FOO=bar */
            }
            size_t ab = a0;
            for (size_t k = a0; k < a1; ++k) {
                if (first_line[k] == '/')
                    ab = k + 1u;
            }
            interp = first_line + ab;
            ilen   = a1 - ab;
            break;
        }
    }
    *out     = interp;
    *out_len = ilen;
    return ilen > 0;
}

BredMajorMode bred_modes_detect(
    const BredModeRegistry* reg, const char* name, const char* path, const char* first_line, size_t first_line_len) {
    if (name && (strcmp(name, "*scratch*") == 0 || strcmp(name, "*repl*") == 0 || strcmp(name, "*scheme-repl*") == 0))
        return BRED_MODE_SCHEME;
    const bool has_path = path && *path;
    if (!has_path && (!name || !*name || name[0] == '*'))
        return BRED_MODE_FUNDAMENTAL; /* an application's buffer: "*help*" is no file name */
    const char* file = bred_basename(has_path ? path : name);
    for (size_t i = bred_mode_count(reg); i > 0; --i) {
        const char* const* pattern = bred_mode_get(reg, (BredMajorMode)(i - 1u))->patterns;
        for (; pattern && *pattern; ++pattern) {
            if (bred_mode_pattern_matches(*pattern, file))
                return (BredMajorMode)(i - 1u);
        }
    }
    const char* interp = nullptr;
    size_t      ilen   = 0;
    if (!bred_shebang_interpreter(first_line, first_line_len, &interp, &ilen))
        return BRED_MODE_FUNDAMENTAL;
    for (size_t i = bred_mode_count(reg); i > 0; --i) {
        const char* const* shebang = bred_mode_get(reg, (BredMajorMode)(i - 1u))->shebangs;
        for (; shebang && *shebang; ++shebang) {
            if (strlen(*shebang) == ilen && bred_mode_streq_ci_n(interp, *shebang, ilen))
                return (BredMajorMode)(i - 1u);
        }
    }
    return BRED_MODE_FUNDAMENTAL;
}

BredMajorMode bred_mode_detect(const char* name, const char* path) {
    return bred_modes_detect(nullptr, name, path, nullptr, 0u);
}

BredMajorMode
bred_mode_detect_content(const char* name, const char* path, const char* first_line, size_t first_line_len) {
    return bred_modes_detect(nullptr, name, path, first_line, first_line_len);
}

/* ── Entering and leaving ───────────────────────────────────────────────────── */

static BredBuffer* bred_buffer_by_id(BredEditor* ed, uint64_t id) {
    const size_t idx = bred_editor_buffer_index(ed, id);
    return idx == BRED_INVALID_IDX ? nullptr : &ed->buffers[idx];
}

/* Errors are reported like those of hooks: logged and echoed. The depth limit stops callbacks that retrigger
 * themselves. */
static bool bred_buffer_callback(BredEditor* ed, uint64_t id, const KmHostValue* proc, const char* what) {
    if (proc->kind != KM_HOST_PROC || ed->hook_depth >= 8)
        return proc->kind != KM_HOST_PROC;
    char err[256] = {0};
    ed->hook_depth++;
    const bool ok = bred_editor_run_in_buffer(ed, id, proc, err, sizeof(err));
    ed->hook_depth--;
    if (!ok) {
        char msg[320];
        snprintf(msg, sizeof(msg), "%s error: %.200s", what, err);
        bred_editor_log(ed, msg);
        snprintf(ed->echo, sizeof(ed->echo), "%.240s", msg);
    }
    return ok;
}

/* `target` is the mode being entered; its parents go first, and a callback that picks another mode ends the walk. */
static void bred_mode_enter_chain(BredEditor* ed, uint64_t id, BredMajorMode mode, BredMajorMode target) {
    if (mode >= ed->modes.count)
        return;
    bred_mode_enter_chain(ed, id, bred_mode_parent(&ed->modes, mode), target);
    const BredBuffer* buf = bred_buffer_by_id(ed, id);
    if (buf && buf->mode == target)
        (void)bred_buffer_callback(ed, id, &ed->modes.items[mode].on_enter, "Mode");
}

static void bred_mode_exit_chain(BredEditor* ed, uint64_t id, BredMajorMode mode) {
    for (; mode < ed->modes.count; mode = bred_mode_parent(&ed->modes, mode))
        (void)bred_buffer_callback(ed, id, &ed->modes.items[mode].on_exit, "Mode");
}

void bred_editor_enter_mode(BredEditor* ed, uint64_t buffer_id) {
    const BredBuffer* buf = bred_buffer_by_id(ed, buffer_id);
    if (buf)
        bred_mode_enter_chain(ed, buffer_id, buf->mode, buf->mode);
}

void bred_editor_change_mode(BredEditor* ed, uint64_t buffer_id, BredMajorMode mode) {
    BredBuffer* buf = bred_buffer_by_id(ed, buffer_id);
    if (!buf)
        return;
    bred_mode_exit_chain(ed, buffer_id, buf->mode);
    buf = bred_buffer_by_id(ed, buffer_id);
    if (!buf)
        return;
    buf->mode = mode;
    bred_editor_enter_mode(ed, buffer_id);
}

static size_t bred_minor_index(const BredBuffer* buf, BredMajorMode mode) {
    size_t i = 0;
    while (i < buf->minor_count && buf->minors[i] != mode)
        i++;
    return i;
}

static void bred_minor_mode_off(BredEditor* ed, BredBuffer* buf, size_t i) {
    const uint64_t      id   = buf->id;
    const BredMajorMode mode = buf->minors[i];
    memmove(&buf->minors[i], &buf->minors[i + 1u], (buf->minor_count - i - 1u) * sizeof(*buf->minors));
    buf->minor_count--;
    (void)bred_buffer_callback(ed, id, &ed->modes.items[mode].on_exit, "Mode");
}

static bool bred_minor_mode_on(BredEditor* ed, BredBuffer* buf, BredMajorMode mode) {
    BredMajorMode* grown = realloc(buf->minors, (buf->minor_count + 1u) * sizeof(*grown));
    if (!grown)
        return false;
    buf->minors                     = grown;
    buf->minors[buf->minor_count++] = mode;
    (void)bred_buffer_callback(ed, buf->id, &ed->modes.items[mode].on_enter, "Mode");
    return true;
}

void bred_editor_leave_modes(BredEditor* ed, uint64_t buffer_id) {
    BredBuffer* buf = nullptr;
    while ((buf = bred_buffer_by_id(ed, buffer_id)) != nullptr && buf->minor_count > 0)
        bred_minor_mode_off(ed, buf, buf->minor_count - 1u);
    if (buf)
        bred_mode_exit_chain(ed, buffer_id, buf->mode);
}

void bred_editor_settle_modes(BredEditor* ed) {
    for (size_t i = 0; i < ed->buffer_count; ++i) {
        BredBuffer* buf = &ed->buffers[i];
        if (!bred_mode_usable(&ed->modes, buf->mode, false))
            buf->mode = BRED_MODE_FUNDAMENTAL;
        size_t kept = 0;
        for (size_t m = 0; m < buf->minor_count; ++m) {
            if (bred_mode_usable(&ed->modes, buf->minors[m], true))
                buf->minors[kept++] = buf->minors[m];
        }
        buf->minor_count = kept;
    }
}

bool bred_editor_run_revert(BredEditor* ed, uint64_t buffer_id) {
    bred_editor_sync_buf_from_pane(ed);
    BredBuffer* buf = bred_buffer_by_id(ed, buffer_id);
    if (!buf)
        return false;
    const size_t line = buf->cursor_line;
    const size_t col  = buf->cursor_col;
    const bool   ro   = buf->read_only || !buf->special; /* a writable special buffer stays writable */
    buf->read_only    = false;
    const bool ok     = bred_buffer_callback(ed, buffer_id, &buf->revert, "Revert");

    buf = bred_buffer_by_id(ed, buffer_id);
    if (!buf)
        return ok;
    buf->read_only      = ro;
    buf->dirty          = false;
    buf->saved_revision = buf->revision;
    buf->cursor_line    = line < buf->line_count ? line : buf->line_count - 1u;
    buf->cursor_col     = col < buf->lines[buf->cursor_line].len ? col : buf->lines[buf->cursor_line].len;
    buf->goal_col       = buf->cursor_col;
    if (buf == bred_editor_active_buffer(ed))
        bred_editor_sync_pane_from_buf(ed);
    return ok;
}

/* ── Key lookup ─────────────────────────────────────────────────────────────── */

static bool bred_key_layer_of(const BredEditor* ed, BredMajorMode mode, BredKeyLayer* out) {
    const BredMode* m = &ed->modes.items[mode];
    if (m->keymap == 0)
        return false;
    const BredKeymap* km = &ed->modes.keymaps[m->keymap - 1u];
    *out                 = (BredKeyLayer){.mode = m->name, .minor = m->minor, .binds = km->binds, .count = km->count};
    return true;
}

bool bred_key_layer_at(const BredEditor* ed, const BredBuffer* buf, size_t index, BredKeyLayer* out) {
    size_t at = 0;
    for (size_t i = buf ? buf->minor_count : 0u; i > 0; --i) {
        if (bred_key_layer_of(ed, buf->minors[i - 1u], out) && at++ == index)
            return true;
    }
    for (BredMajorMode m = buf ? buf->mode : BRED_MODE_NONE; m < ed->modes.count;
         m               = bred_mode_parent(&ed->modes, m)) {
        if (bred_key_layer_of(ed, m, out) && at++ == index)
            return true;
    }
    *out = (BredKeyLayer){.binds = ed->binds, .count = ed->bind_count};
    return at == index;
}

BredKeyMatch bred_key_resolve(
    BredEditor* ed, const BredKeyStroke* strokes, uint8_t len, const char** out_cmd, BredKeyLayer* out_layer) {
    const BredBuffer* buf   = bred_editor_active_buffer(ed);
    BredKeyLayer      layer = {0};
    for (size_t i = 0; bred_key_layer_at(ed, buf, i, &layer); ++i) {
        const bool  prefix = bred_keymap_is_prefix_seq(layer.binds, layer.count, strokes, len);
        const char* cmd    = prefix ? nullptr : bred_keymap_lookup_seq(layer.binds, layer.count, strokes, len);
        if (!prefix && !cmd)
            continue;
        *out_cmd   = cmd;
        *out_layer = layer;
        return prefix ? BRED_KEY_PREFIX : BRED_KEY_COMMAND;
    }
    return BRED_KEY_UNBOUND;
}

/* ── Scheme primitives ──────────────────────────────────────────────────────── */

static const char* bred_mode_str(size_t argc, const KmHostValue* argv, size_t i) {
    return i < argc && argv[i].kind == KM_HOST_STRING && argv[i].as.string && argv[i].as.string[0] ? argv[i].as.string
                                                                                                   : nullptr;
}

static bool bred_mode_keymap_arg(const BredModeRegistry* reg, const KmHostValue* v) {
    return v->kind == KM_HOST_INT && v->as.integer >= 1 && (uint64_t)v->as.integer <= reg->keymap_count;
}

/* ponytail: a keymap lives until the editor exits, so each reload-init leaves its old ones behind, and each reload of
 * an extension leaves an empty one. Give handles a reference count if that ever amounts to something. */
bool bred_scm_make_keymap(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    BredModeRegistry* reg = &((BredEditor*)ud)->modes;
    if (!bred_mode_reserve((void**)&reg->keymaps, &reg->keymap_cap, reg->keymap_count + 1u, sizeof(*reg->keymaps))) {
        snprintf(err, err_cap, "out of memory");
        return false;
    }
    reg->keymaps[reg->keymap_count++] = (BredKeymap){0};
    *out                              = km_host_int((int64_t)reg->keymap_count);
    return true;
}

bool bred_scm_keymap_set(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredModeRegistry* reg   = &((BredEditor*)ud)->modes;
    const char*       chord = bred_mode_str(argc, argv, 1u);
    const char*       cmd   = bred_mode_str(argc, argv, 2u);
    if (!chord || !cmd || !bred_mode_keymap_arg(reg, &argv[0])) {
        snprintf(err, err_cap, "bred/keymap-set! expects (keymap chord command-name)");
        return false;
    }
    BredKeymap* km = &reg->keymaps[argv[0].as.integer - 1];
    *out = km_host_bool(bred_keymap_bind_owned(&km->binds, &km->count, &km->cap, chord, cmd, bred_ext_current(ud)));
    return true;
}

static bool bred_hv_is_false(const KmHostValue* v) {
    return v->kind == KM_HOST_BOOL && !v->as.boolean;
}

static bool bred_strs_copy(const KmHostValue* list, char*** out) {
    char** strs = calloc(list->as.list.count + 1u, sizeof(*strs));
    for (size_t i = 0; strs && i < list->as.list.count; ++i) {
        const char*  s = list->as.list.items[i].as.string;
        const size_t n = strlen(s) + 1u;
        if (!(strs[i] = malloc(n))) {
            bred_strs_free(strs);
            strs = nullptr;
            break;
        }
        memcpy(strs[i], s, n);
    }
    *out = strs;
    return strs != nullptr;
}

/* Everything is checked before the registry changes, so a bad definition leaves the old one in place. */
static bool bred_scm_define(
    bool minor, size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, BredEditor* ed) {
    enum {
        KEYMAP,
        ON_ENTER,
        ON_EXIT,
        MINOR_OPTIONS,
        PARENT = MINOR_OPTIONS,
        PATTERNS,
        SHEBANGS,
        COMMENT,
        OPTIONS
    };
    const char*       who           = minor ? "bred/define-minor-mode!" : "bred/define-mode!";
    BredModeRegistry* reg           = &ed->modes;
    const char*       name          = bred_mode_str(argc, argv, 0u);
    BredScmOption     opts[OPTIONS] = {
        [KEYMAP]   = {.name = "#:keymap"},
        [ON_ENTER] = {.name = "#:on-enter"},
        [ON_EXIT]  = {.name = "#:on-exit"},
        [PARENT]   = {.name = "#:parent"},
        [PATTERNS] = {.name = "#:file-patterns"},
        [SHEBANGS] = {.name = "#:shebangs"},
        [COMMENT]  = {.name = "#:comment"},
    };
    if (!name || strlen(name) >= BRED_MODE_NAME_CAP) {
        snprintf(err, err_cap, "%s expects a name of 1 to %d bytes", who, BRED_MODE_NAME_CAP - 1);
        return false;
    }
    if (!bred_scm_options(who, 1u, argc, argv, opts, minor ? MINOR_OPTIONS : OPTIONS, err, err_cap))
        return false;
    for (size_t o = 0; o < OPTIONS; ++o) {
        const KmHostValue* v = opts[o].value;
        if (!v || bred_hv_is_false(v)) {
            opts[o].value = nullptr;
            continue;
        }
        bool        ok   = false;
        const char* want = "a list of strings";
        if (o == KEYMAP) {
            ok   = bred_mode_keymap_arg(reg, v);
            want = "a keymap from bred/make-keymap";
        } else if (o == ON_ENTER || o == ON_EXIT) {
            ok   = v->kind == KM_HOST_PROC;
            want = "a procedure of no arguments";
        } else if (o == PARENT) {
            ok   = v->kind == KM_HOST_STRING;
            want = "the name of a major mode";
        } else if (o == COMMENT) {
            ok   = v->kind == KM_HOST_STRING && v->as.string;
            want = "a string";
        } else {
            ok = v->kind == KM_HOST_LIST;
            for (size_t i = 0; ok && i < v->as.list.count; ++i)
                ok = v->as.list.items[i].kind == KM_HOST_STRING && v->as.list.items[i].as.string;
        }
        if (!ok) {
            snprintf(err, err_cap, "%s: %s must be %s", who, opts[o].name, want);
            return false;
        }
    }

    BredMajorMode  idx   = (BredMajorMode)reg->count;
    const uint32_t owner = bred_ext_current(ed);
    const bool     known = bred_mode_find_named(reg, name, &idx) && !reg->items[idx].dead;
    if (known && reg->items[idx].minor != minor) {
        snprintf(err, err_cap, "%s: %s is a %s mode", who, reg->items[idx].name, minor ? "major" : "minor");
        return false;
    }
    BredMode next = {.parent = BRED_MODE_NONE};
    if (idx < BRED_MODE_BUILTIN_COUNT)
        next = BRED_BUILTIN_MODES[idx];
    else
        snprintf(next.name, sizeof(next.name), "%s", known ? reg->items[idx].name : name);
    next.minor = minor;
    next.owner = owner;
    if (opts[PARENT].value) {
        const char* parent = opts[PARENT].value->as.string;
        if (!bred_mode_find(reg, parent, &next.parent) || reg->items[next.parent].minor) {
            snprintf(err, err_cap, "%s: no major mode named %.64s", who, parent);
            return false;
        }
        if (bred_mode_descends(reg, next.parent, idx)) {
            snprintf(err, err_cap, "%s: %s would inherit from itself", who, next.name);
            return false;
        }
    }
    if (opts[KEYMAP].value)
        next.keymap = (size_t)opts[KEYMAP].value->as.integer;
    next.on_enter = km_host_value_clone(opts[ON_ENTER].value);
    next.on_exit  = km_host_value_clone(opts[ON_EXIT].value);
    bool ok       = bred_mode_reserve((void**)&reg->items, &reg->cap, (size_t)idx + 1u, sizeof(*reg->items));
    if (ok && opts[PATTERNS].value) {
        ok            = bred_strs_copy(opts[PATTERNS].value, &next.owned_patterns);
        next.patterns = (const char* const*)next.owned_patterns;
    }
    if (ok && opts[SHEBANGS].value) {
        ok            = bred_strs_copy(opts[SHEBANGS].value, &next.owned_shebangs);
        next.shebangs = (const char* const*)next.owned_shebangs;
    }
    if (ok && opts[COMMENT].value) {
        next.owned_comment = bred_str_dup(opts[COMMENT].value->as.string);
        next.comment       = next.owned_comment;
        ok                 = next.owned_comment != nullptr;
    }
    BredMode* under = nullptr;
    if (ok && known && reg->items[idx].owner != owner) {
        under = malloc(sizeof(*under));
        ok    = under != nullptr;
    }
    if (!ok) {
        bred_mode_release(&next);
        snprintf(err, err_cap, "out of memory");
        return false;
    }
    if (under) {
        *under        = reg->items[idx];
        next.shadowed = under;
        bred_mode_unshadow(&next, owner);
    } else if (idx < reg->count) {
        next.shadowed            = reg->items[idx].shadowed;
        reg->items[idx].shadowed = nullptr;
        bred_mode_release(&reg->items[idx]);
    } else {
        reg->count++;
    }
    reg->items[idx] = next;
    *out            = km_host_bool(true);
    return true;
}

bool bred_scm_define_mode(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    return bred_scm_define(false, argc, argv, out, err, err_cap, ud);
}

bool bred_scm_define_minor_mode(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    return bred_scm_define(true, argc, argv, out, err, err_cap, ud);
}

bool bred_scm_toggle_minor_mode(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor*   ed   = ud;
    BredBuffer*   buf  = bred_editor_active_buffer(ed);
    const char*   name = bred_mode_str(argc, argv, 0u);
    BredMajorMode mode = BRED_MODE_NONE;
    if (!buf || !bred_mode_find(&ed->modes, name, &mode) || !ed->modes.items[mode].minor) {
        snprintf(err, err_cap, "bred/toggle-minor-mode!: no minor mode named %.64s", name ? name : "(not a string)");
        return false;
    }
    const size_t i    = bred_minor_index(buf, mode);
    const bool   on   = i < buf->minor_count;
    const bool   want = argc >= 2u ? !bred_hv_is_false(&argv[1]) : !on;
    if (want != on) {
        snprintf(ed->echo, sizeof(ed->echo), "%s mode %s", ed->modes.items[mode].name, want ? "enabled" : "disabled");
        if (!want)
            bred_minor_mode_off(ed, buf, i);
        else if (!bred_minor_mode_on(ed, buf, mode)) {
            snprintf(err, err_cap, "out of memory");
            return false;
        }
    }
    *out = km_host_bool(want);
    return true;
}

bool bred_scm_buffer_minor_modes(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    BredEditor*       ed  = ud;
    const BredBuffer* buf = bred_editor_active_buffer(ed);
    *out                  = km_host_list_new(0u);
    for (size_t i = buf ? buf->minor_count : 0u; i > 0; --i)
        km_host_list_push(out, km_host_string_dup(ed->modes.items[buf->minors[i - 1u]].name));
    return true;
}

bool bred_scm_mode_comment_prefix(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    const BredBuffer* buf = bred_editor_active_buffer(ud);
    *out                  = km_host_string_dup(buf ? bred_modes_line_comment(buf->modes, buf->mode)
                                                   : bred_mode_line_comment(BRED_MODE_FUNDAMENTAL));
    return true;
}

bool bred_scm_create_special_buffer(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    static const char* const WHO       = "bred/create-special-buffer!";
    BredEditor*              ed        = ud;
    const char*              name      = bred_mode_str(argc, argv, 0u);
    const char*              mode_name = bred_mode_str(argc, argv, 1u);
    BredScmOption            opts[]    = {{.name = "#:revert"}, {.name = "#:writable"}};
    BredMajorMode            mode      = BRED_MODE_NONE;
    if (!name || !mode_name || strlen(name) >= BRED_NAME_CAP) {
        snprintf(err, err_cap, "%s expects (buffer-name mode [#:revert procedure] [#:writable boolean])", WHO);
        return false;
    }
    if (!bred_scm_options(WHO, 2u, argc, argv, opts, 2u, err, err_cap))
        return false;
    const KmHostValue* revert = opts[0].value && !bred_hv_is_false(opts[0].value) ? opts[0].value : nullptr;
    if (revert && revert->kind != KM_HOST_PROC) {
        snprintf(err, err_cap, "%s: #:revert must be a procedure of no arguments", WHO);
        return false;
    }
    if (!bred_mode_find(&ed->modes, mode_name, &mode) || ed->modes.items[mode].minor) {
        snprintf(err, err_cap, "%s: no major mode named %.64s", WHO, mode_name);
        return false;
    }
    size_t     idx   = bred_editor_find_buffer(ed, name);
    const bool fresh = idx == BRED_INVALID_IDX;
    if (!fresh && !ed->buffers[idx].special) {
        snprintf(err, err_cap, "%s: %.63s exists and is not a special buffer", WHO, name);
        return false;
    }
    if (fresh)
        idx = bred_editor_find_or_create_buffer(ed, name);
    if (idx == BRED_INVALID_IDX) {
        snprintf(err, err_cap, "%s: cannot create %.63s", WHO, name);
        return false;
    }
    BredBuffer*    buf = &ed->buffers[idx];
    const uint64_t id  = buf->id;
    buf->special       = true;
    buf->read_only     = !opts[1].value || bred_hv_is_false(opts[1].value);
    km_host_value_free(&buf->revert);
    buf->revert = km_host_value_clone(revert);
    if (fresh || buf->mode != mode)
        bred_editor_change_mode(ed, id, mode);
    *out = km_host_bool(!revert || bred_editor_run_revert(ed, id));
    return true;
}

bool bred_scm_revert_buffer(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed   = ud;
    const char* name = bred_mode_str(argc, argv, 0u);
    if (argc == 0u) {
        *out = km_host_bool(bred_editor_exec_command(ed, "revert-buffer"));
        return true;
    }
    const size_t idx = name ? bred_editor_find_buffer(ed, name) : BRED_INVALID_IDX;
    if (idx == BRED_INVALID_IDX || ed->buffers[idx].revert.kind != KM_HOST_PROC) {
        snprintf(err,
                 err_cap,
                 "bred/revert-buffer!: no buffer named %.63s with a revert procedure",
                 name ? name : "(not a string)");
        return false;
    }
    *out = km_host_bool(bred_editor_run_revert(ed, ed->buffers[idx].id));
    return true;
}

static BredLocal* bred_buffer_local(BredBuffer* buf, const char* name) {
    for (size_t i = 0; buf && i < buf->local_count; ++i) {
        if (strcmp(buf->locals[i].name, name) == 0)
            return &buf->locals[i];
    }
    return nullptr;
}

/* Symbols arrive as strings, so 'x and "x" name the same variable. */
bool bred_scm_buffer_local_ref(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    const char* name = bred_mode_str(argc, argv, 0u);
    if (!name) {
        snprintf(err, err_cap, "bred/buffer-local-ref expects (name [default])");
        return false;
    }
    const BredLocal* local = bred_buffer_local(bred_editor_active_buffer(ud), name);
    *out                   = local ? km_host_value_clone(&local->value)
                                   : (argc >= 2u ? km_host_value_clone(&argv[1]) : km_host_bool(false));
    return true;
}

bool bred_scm_buffer_local_set(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredBuffer* buf  = bred_editor_active_buffer(ud);
    const char* name = bred_mode_str(argc, argv, 0u);
    if (!buf || !name || argc < 2u) {
        snprintf(err, err_cap, "bred/buffer-local-set! expects (name value)");
        return false;
    }
    BredLocal* local = bred_buffer_local(buf, name);
    if (!local) {
        BredLocal* grown = realloc(buf->locals, (buf->local_count + 1u) * sizeof(*grown));
        if (grown)
            buf->locals = grown;
        KmHostValue key = grown ? km_host_string_dup(name) : km_host_nil();
        if (!key.as.string) {
            snprintf(err, err_cap, "out of memory");
            return false;
        }
        local  = &buf->locals[buf->local_count++];
        *local = (BredLocal){.name = key.as.string};
    }
    KmHostValue old = local->value;
    local->value    = km_host_value_clone(&argv[1]);
    km_host_value_free(&old);
    *out = km_host_bool(true);
    return true;
}
