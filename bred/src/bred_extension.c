#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _XOPEN_SOURCE 700
#define _POSIX_C_SOURCE 200809L

#include <bred/bred_extension.h>
#include <bred/bred_project.h>
#include <bred/bred_scheme.h>
#include <bred/bred_timer.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

enum {
    BRED_EXT_POLL_TICKS = 60,
};

typedef struct {
    int64_t sec;
    int64_t nsec;
    int64_t size;
    int64_t ino;
} BredExtStamp;

typedef struct {
    uint32_t     id;
    char         name[BRED_NAME_CAP];
    char         path[BRED_PATH_CAP];
    BredExtStamp stamp;
    bool         loaded; /* some version is in effect; `error` can still describe a newer one */
    char         error[320];
} BredExtension;

typedef struct BredExtState {
    BredExtension*  items;
    size_t          count;
    size_t          cap;
    uint32_t        last_id;
    uint32_t        current;
    unsigned        ticks;
    bool            no_auto_reload;
    BredCommand*    shadow_cmds; /* oldest first, at most one per (name, owner) */
    size_t          shadow_cmd_count;
    size_t          shadow_cmd_cap;
    BredKeyBinding* shadow_binds;
    size_t          shadow_bind_count;
    size_t          shadow_bind_cap;
} BredExtState;

static BredExtState* bred_ext_state(BredEditor* ed) {
    if (!ed->ext)
        ed->ext = calloc(1u, sizeof(*ed->ext));
    return ed->ext;
}

/* Returns `items` with room for one more, or nullptr with `items` still valid. */
static void* bred_ext_grow(void* items, size_t* cap, size_t count, size_t item_size) {
    if (count < *cap)
        return items;
    const size_t next  = *cap ? *cap * 2u : 8u;
    void*        grown = realloc(items, next * item_size);
    if (grown)
        *cap = next;
    return grown;
}

uint32_t bred_ext_current(const BredEditor* ed) {
    return ed->ext ? ed->ext->current : 0u;
}

/* ── Ownership ─── */

static void bred_ext_cmd_remove(BredCommand* items, size_t* count, size_t i) {
    bred_cmd_release(&items[i]);
    memmove(&items[i], &items[i + 1u], (*count - i - 1u) * sizeof(*items));
    (*count)--;
}

static void bred_ext_bind_remove(BredKeyBinding* items, size_t* count, size_t i) {
    memmove(&items[i], &items[i + 1u], (*count - i - 1u) * sizeof(*items));
    (*count)--;
}

static bool bred_ext_same_chord(const BredKeyChord* a, const BredKeyChord* b) {
    if (a->len != b->len)
        return false;
    for (uint8_t i = 0; i < a->len; ++i) {
        if (a->strokes[i].key != b->strokes[i].key || a->strokes[i].mods != b->strokes[i].mods)
            return false;
    }
    return true;
}

static void bred_ext_unshadow_cmd(BredExtState* st, const char* name, uint32_t owner) {
    for (size_t i = st->shadow_cmd_count; i-- > 0;) {
        if (st->shadow_cmds[i].owner == owner && strcmp(st->shadow_cmds[i].name, name) == 0)
            bred_ext_cmd_remove(st->shadow_cmds, &st->shadow_cmd_count, i);
    }
}

static void bred_ext_unshadow_bind(BredExtState* st, const BredKeyChord* chord, uint32_t owner) {
    for (size_t i = st->shadow_bind_count; i-- > 0;) {
        if (st->shadow_binds[i].owner == owner && bred_ext_same_chord(&st->shadow_binds[i].chord, chord))
            bred_ext_bind_remove(st->shadow_binds, &st->shadow_bind_count, i);
    }
}

bool bred_ext_register_command(BredEditor*        ed,
                               const char*        name,
                               const KmHostValue* action,
                               const char*        doc,
                               const char*        category,
                               bool               prompts,
                               const char*        prompt_labels) {
    BredExtState*  st    = ed->ext;
    const uint32_t owner = bred_ext_current(ed);
    if (st) {
        const BredCommand* live = bred_cmd_find(ed->cmds, ed->cmd_count, name);
        if (live && live->owner != owner) {
            bred_ext_unshadow_cmd(st, live->name, live->owner);
            BredCommand* grown =
                bred_ext_grow(st->shadow_cmds, &st->shadow_cmd_cap, st->shadow_cmd_count, sizeof(*grown));
            if (!grown)
                return false;
            st->shadow_cmds                         = grown;
            st->shadow_cmds[st->shadow_cmd_count++] = bred_cmd_clone(live);
        }
        bred_ext_unshadow_cmd(st, name, owner);
    }
    if (!bred_cmd_register_scheme(
            &ed->cmds, &ed->cmd_count, &ed->cmd_cap, name, action, doc, category, prompts, prompt_labels))
        return false;
    for (size_t i = 0; i < ed->cmd_count; ++i) {
        if (strcmp(ed->cmds[i].name, name) == 0)
            ed->cmds[i].owner = owner;
    }
    return true;
}

bool bred_ext_bind_key(BredEditor* ed, const char* spec, const char* cmd_name) {
    BredExtState*  st    = ed->ext;
    const uint32_t owner = bred_ext_current(ed);
    BredKeyChord   chord = {0};
    if (!bred_key_parse_chord(spec, &chord))
        return false;
    for (size_t i = 0; st && i < ed->bind_count; ++i) {
        const BredKeyBinding* live = &ed->binds[i];
        if (live->owner == owner || !bred_ext_same_chord(&live->chord, &chord))
            continue;
        bred_ext_unshadow_bind(st, &chord, live->owner);
        BredKeyBinding* grown =
            bred_ext_grow(st->shadow_binds, &st->shadow_bind_cap, st->shadow_bind_count, sizeof(*grown));
        if (!grown)
            return false;
        st->shadow_binds                          = grown;
        st->shadow_binds[st->shadow_bind_count++] = *live;
    }
    if (st)
        bred_ext_unshadow_bind(st, &chord, owner);
    if (!bred_keymap_bind(&ed->binds, &ed->bind_count, &ed->bind_cap, chord, cmd_name))
        return false;
    for (size_t i = 0; i < ed->bind_count; ++i) {
        if (bred_ext_same_chord(&ed->binds[i].chord, &chord))
            ed->binds[i].owner = owner;
    }
    return true;
}

/* Removes everything `owner` registered and brings back whatever it had replaced. */
static void bred_ext_drop_owner(BredEditor* ed, uint32_t owner) {
    BredExtState* st = ed->ext;
    for (size_t i = st->shadow_cmd_count; i-- > 0;) {
        if (st->shadow_cmds[i].owner == owner)
            bred_ext_cmd_remove(st->shadow_cmds, &st->shadow_cmd_count, i);
    }
    for (size_t i = st->shadow_bind_count; i-- > 0;) {
        if (st->shadow_binds[i].owner == owner)
            bred_ext_bind_remove(st->shadow_binds, &st->shadow_bind_count, i);
    }
    for (size_t i = ed->cmd_count; i-- > 0;) {
        if (ed->cmds[i].owner != owner)
            continue;
        size_t s = st->shadow_cmd_count;
        while (s > 0 && strcmp(st->shadow_cmds[s - 1u].name, ed->cmds[i].name) != 0)
            s--;
        if (s == 0) {
            bred_ext_cmd_remove(ed->cmds, &ed->cmd_count, i);
            continue;
        }
        bred_cmd_release(&ed->cmds[i]);
        ed->cmds[i]             = st->shadow_cmds[s - 1u];
        st->shadow_cmds[s - 1u] = (BredCommand){0}; /* moved */
        bred_ext_cmd_remove(st->shadow_cmds, &st->shadow_cmd_count, s - 1u);
    }
    for (size_t i = ed->bind_count; i-- > 0;) {
        if (ed->binds[i].owner != owner)
            continue;
        size_t s = st->shadow_bind_count;
        while (s > 0 && !bred_ext_same_chord(&st->shadow_binds[s - 1u].chord, &ed->binds[i].chord))
            s--;
        if (s == 0) {
            bred_ext_bind_remove(ed->binds, &ed->bind_count, i);
            continue;
        }
        ed->binds[i] = st->shadow_binds[s - 1u];
        bred_ext_bind_remove(st->shadow_binds, &st->shadow_bind_count, s - 1u);
    }
    bred_modes_drop_owner(&ed->modes, owner);
    bred_faces_drop_owner(&ed->faces, owner);
    bred_scheme_drop_owner_hooks(ed, owner);
    bred_timer_drop_owner(ed, owner);
}

/* ── Rollback ─── */

/* Every registry an extension can change, copied before a load so a failed one can be undone. */
typedef struct {
    BredCommand*      cmds;
    size_t            cmd_count;
    BredKeyBinding*   binds;
    size_t            bind_count;
    BredHookList      hooks[BRED_HOOK_COUNT];
    BredModeRegistry  modes;
    BredCommand*      shadow_cmds;
    size_t            shadow_cmd_count;
    BredKeyBinding*   shadow_binds;
    size_t            shadow_bind_count;
    struct BredTimer* timers;
    BredFaceDef*      face_defs;
    size_t            face_def_count;
    BredTheme         custom_dark;
    BredTheme         custom_light;
    bool              has_custom_theme;
} BredExtSnapshot;

static void* bred_ext_copy_array(const void* items, size_t count, size_t item_size, bool* ok) {
    if (count == 0u)
        return nullptr;
    void* copy = malloc(count * item_size);
    if (copy)
        memcpy(copy, items, count * item_size);
    else
        *ok = false;
    return copy;
}

static BredCommand* bred_ext_copy_cmds(const BredCommand* items, size_t count, bool* ok) {
    BredCommand* copy = bred_ext_copy_array(items, count, sizeof(*items), ok);
    for (size_t i = 0; copy && i < count; ++i)
        copy[i] = bred_cmd_clone(&items[i]);
    return copy;
}

static void bred_ext_hooks_free(BredHookList* list) {
    for (size_t i = 0; list->items && i < list->count; ++i)
        km_host_value_free(&list->items[i].action);
    free(list->items);
    *list = (BredHookList){0};
}

static void bred_ext_snapshot_free(BredExtSnapshot* snap) {
    bred_cmds_free(snap->cmds, snap->cmd_count);
    bred_cmds_free(snap->shadow_cmds, snap->shadow_cmd_count);
    free(snap->binds);
    free(snap->shadow_binds);
    free(snap->face_defs);
    for (size_t h = 0; h < BRED_HOOK_COUNT; ++h)
        bred_ext_hooks_free(&snap->hooks[h]);
    bred_timer_list_free(snap->timers);
    bred_modes_free(&snap->modes);
}

static bool bred_ext_snapshot_take(const BredEditor* ed, BredExtSnapshot* snap) {
    const BredExtState* st = ed->ext;
    bool                ok = true;
    *snap                  = (BredExtSnapshot){
        .cmds              = bred_ext_copy_cmds(ed->cmds, ed->cmd_count, &ok),
        .cmd_count         = ed->cmd_count,
        .binds             = bred_ext_copy_array(ed->binds, ed->bind_count, sizeof(*ed->binds), &ok),
        .bind_count        = ed->bind_count,
        .shadow_cmds       = bred_ext_copy_cmds(st->shadow_cmds, st->shadow_cmd_count, &ok),
        .shadow_cmd_count  = st->shadow_cmd_count,
        .shadow_binds      = bred_ext_copy_array(st->shadow_binds, st->shadow_bind_count, sizeof(BredKeyBinding), &ok),
        .shadow_bind_count = st->shadow_bind_count,
        .timers            = bred_timer_list_copy(ed->timers, &ok),
        .face_defs         = bred_ext_copy_array(ed->faces.defs, ed->faces.def_count, sizeof(BredFaceDef), &ok),
        .face_def_count    = ed->faces.def_count,
        .custom_dark       = ed->custom_dark,
        .custom_light      = ed->custom_light,
        .has_custom_theme  = ed->has_custom_theme,
    };
    for (size_t h = 0; h < BRED_HOOK_COUNT; ++h) {
        const BredHookList* src = &ed->hooks[h];
        BredHook*           dst = bred_ext_copy_array(src->items, src->count, sizeof(*dst), &ok);
        for (size_t i = 0; dst && i < src->count; ++i)
            dst[i].action = km_host_value_clone(&src->items[i].action);
        snap->hooks[h] = (BredHookList){.items = dst, .count = src->count, .cap = src->count};
    }
    ok = bred_modes_copy(&ed->modes, &snap->modes) && ok;
    if (!ok)
        bred_ext_snapshot_free(snap);
    return ok;
}

/* Consumes `snap`. */
static void bred_ext_snapshot_restore(BredEditor* ed, BredExtSnapshot* snap) {
    BredExtState* st = ed->ext;
    bred_cmds_free(ed->cmds, ed->cmd_count);
    ed->cmds      = snap->cmds;
    ed->cmd_count = ed->cmd_cap = snap->cmd_count;
    free(ed->binds);
    ed->binds      = snap->binds;
    ed->bind_count = ed->bind_cap = snap->bind_count;
    bred_cmds_free(st->shadow_cmds, st->shadow_cmd_count);
    st->shadow_cmds      = snap->shadow_cmds;
    st->shadow_cmd_count = st->shadow_cmd_cap = snap->shadow_cmd_count;
    free(st->shadow_binds);
    st->shadow_binds      = snap->shadow_binds;
    st->shadow_bind_count = st->shadow_bind_cap = snap->shadow_bind_count;
    for (size_t h = 0; h < BRED_HOOK_COUNT; ++h) {
        bred_ext_hooks_free(&ed->hooks[h]);
        ed->hooks[h] = snap->hooks[h];
    }
    bred_timer_list_free(ed->timers);
    ed->timers = snap->timers;
    bred_modes_restore(&ed->modes, &snap->modes);
    free(ed->faces.defs);
    ed->faces.defs      = snap->face_defs;
    ed->faces.def_count = ed->faces.def_cap = snap->face_def_count;
    ed->custom_dark                         = snap->custom_dark;
    ed->custom_light                        = snap->custom_light;
    ed->has_custom_theme                    = snap->has_custom_theme;
}

/* ── Files ─── */

static bool bred_ext_is_file(const char* path) {
    struct stat st = {0};
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

static bool bred_ext_stamp(const char* path, BredExtStamp* out) {
    struct stat st = {0};
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode))
        return false;
#if defined(__APPLE__)
    const struct timespec mtime = st.st_mtimespec;
#else
    const struct timespec mtime = st.st_mtim;
#endif
    *out = (BredExtStamp){
        .sec  = (int64_t)mtime.tv_sec,
        .nsec = (int64_t)mtime.tv_nsec,
        .size = (int64_t)st.st_size,
        .ino  = (int64_t)st.st_ino,
    };
    return true;
}

static bool bred_ext_stamp_eq(const BredExtStamp* a, const BredExtStamp* b) {
    return a->sec == b->sec && a->nsec == b->nsec && a->size == b->size && a->ino == b->ino;
}

static bool bred_ext_same_file(const char* a, const char* b) {
    struct stat sa = {0};
    struct stat sb = {0};
    return stat(a, &sa) == 0 && stat(b, &sb) == 0 && sa.st_dev == sb.st_dev && sa.st_ino == sb.st_ino;
}

/* False when the result does not fit, so a cut-off path is never used. */
static bool bred_ext_path(char* out, size_t cap, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    const int n = vsnprintf(out, cap, fmt, args);
    va_end(args);
    return n > 0 && (size_t)n < cap;
}

static bool bred_ext_dir(char* out, size_t cap) {
    const char* home = getenv("HOME");
    return home && *home && bred_ext_path(out, cap, "%s/.config/bred/extensions", home);
}

/* The main file of directory entry `entry`: NAME.scm itself, or main.scm inside NAME/. */
static bool bred_ext_entry_path(const char* dir, const char* entry, char* out, size_t cap) {
    const size_t len    = strlen(entry);
    const bool   is_scm = len > 4u && strcmp(entry + len - 4u, ".scm") == 0;
    return entry[0] != '.' && bred_ext_path(out, cap, is_scm ? "%s/%s" : "%s/%s/main.scm", dir, entry) &&
           bred_ext_is_file(out);
}

/* `entry` is a file name in the extension directory, with or without .scm, or a directory holding main.scm. */
static bool bred_ext_resolve_in_dir(const char* entry, char* out, size_t cap) {
    char dir[BRED_PATH_CAP];
    if (!*entry || strchr(entry, '/') || !bred_ext_dir(dir, sizeof(dir)))
        return false;
    return (bred_ext_path(out, cap, "%s/%s", dir, entry) && bred_ext_is_file(out)) ||
           (bred_ext_path(out, cap, "%s/%s.scm", dir, entry) && bred_ext_is_file(out)) ||
           (bred_ext_path(out, cap, "%s/%s/main.scm", dir, entry) && bred_ext_is_file(out));
}

static bool bred_ext_resolve(const BredEditor* ed, const char* arg, char* out, size_t cap) {
    if (bred_ext_resolve_in_dir(arg, out, cap))
        return true;
    const size_t len = strlen(arg);
    if (!strchr(arg, '/') && !(len > 4u && strcmp(arg + len - 4u, ".scm") == 0))
        return false; /* a bare name means the extension directory, not the load path */
    char found[BRED_PATH_CAP];
    char main_scm[BRED_PATH_CAP];
    if (!bred_scheme_resolve_path(ed, arg, found, sizeof(found)) &&
        !(bred_ext_path(main_scm, sizeof(main_scm), "%s/main.scm", arg) &&
          bred_scheme_resolve_path(ed, main_scm, found, sizeof(found))))
        return false;
    if (found[0] == '/')
        return bred_ext_path(out, cap, "%s", found);
    char*      real = realpath(found, nullptr);
    const bool ok   = real && bred_ext_path(out, cap, "%s", real);
    free(real);
    return ok;
}

/* dir/foo.scm and dir/foo/main.scm are both "foo". */
static void bred_ext_name_of(const char* path, char* out, size_t cap) {
    char buf[BRED_PATH_CAP];
    snprintf(buf, sizeof(buf), "%s", path);
    char* slash = strrchr(buf, '/');
    if (slash && slash != buf && strcmp(slash + 1, "main.scm") == 0) {
        *slash = '\0';
        slash  = strrchr(buf, '/');
    } else {
        char* dot = strrchr(slash ? slash : buf, '.');
        if (dot)
            *dot = '\0';
    }
    snprintf(out, cap, "%.*s", (int)(cap - 1u), slash ? slash + 1 : buf);
}

bool bred_ext_sibling(const BredEditor* ed, const char* name, char* out, size_t cap) {
    const uint32_t current = bred_ext_current(ed);
    if (current == 0u || !*name || strchr("/.~", name[0]))
        return false;
    for (size_t i = 0; i < ed->ext->count; ++i) {
        const BredExtension* ext = &ed->ext->items[i];
        if (ext->id != current)
            continue;
        const int dir_len = (int)(strrchr(ext->path, '/') - ext->path);
        return (bred_ext_path(out, cap, "%.*s/%s", dir_len, ext->path, name) && bred_ext_is_file(out)) ||
               (bred_ext_path(out, cap, "%.*s/%s.scm", dir_len, ext->path, name) && bred_ext_is_file(out));
    }
    return false;
}

/* ── Writing ─── */

/* Every component must be a plain name: no "", ".", "..", or hidden file, and so no absolute path either. */
static bool bred_ext_path_is_plain(const char* path) {
    for (const char* part = path; part; part = strchr(part, '/')) {
        part += *part == '/' && part != path;
        if (*part == '\0' || *part == '/' || *part == '.')
            return false;
    }
    return true;
}

/* Writes a temporary file and renames it, so a failed write cannot damage the old version. */
static bool bred_ext_write_at(int dir, const char* file, const char* text, size_t len) {
    struct stat st = {0};
    if (fstatat(dir, file, &st, AT_SYMLINK_NOFOLLOW) == 0 && !S_ISREG(st.st_mode)) {
        errno = S_ISLNK(st.st_mode) ? ELOOP : S_ISDIR(st.st_mode) ? EISDIR : EINVAL;
        return false;
    }
    char tmp[BRED_PATH_CAP];
    if (!bred_ext_path(tmp, sizeof(tmp), ".%s.%ld.tmp", file, (long)getpid())) {
        errno = ENAMETOOLONG;
        return false;
    }
    (void)unlinkat(dir, tmp, 0); /* left by a crash */
    const int fd = openat(dir, tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644);
    if (fd < 0)
        return false;
    bool ok = true;
    for (size_t done = 0u; ok && done < len;) {
        const ssize_t n = write(fd, text + done, len - done);
        if (n > 0)
            done += (size_t)n;
        else
            ok = n < 0 && errno == EINTR;
    }
    ok = close(fd) == 0 && ok;
    ok = ok && renameat(dir, tmp, dir, file) == 0;
    if (!ok) {
        const int saved = errno;
        (void)unlinkat(dir, tmp, 0);
        errno = saved;
    }
    return ok;
}

bool bred_ext_write(
    const char* path, const char* text, size_t len, char* name, size_t name_cap, char* err, size_t err_cap) {
    char root[BRED_PATH_CAP];
    char rel[BRED_PATH_CAP];
    if (!bred_ext_path_is_plain(path)) {
        snprintf(err,
                 err_cap,
                 "'%.120s' must be a relative path inside ~/.config/bred/extensions/, without .. or hidden names",
                 path);
        return false;
    }
    const char* slash    = strrchr(path, '/');
    const bool  suffixed = strchr(slash ? slash : path, '.') != nullptr;
    if (!bred_ext_path(rel, sizeof(rel), "%s%s", path, suffixed ? "" : ".scm")) {
        snprintf(err, err_cap, "path too long");
        return false;
    }
    if (!bred_ext_dir(root, sizeof(root)) || !bred_mkdir_p(root)) {
        snprintf(err, err_cap, "cannot create ~/.config/bred/extensions/; check $HOME");
        return false;
    }
    /* "notes/render.scm" belongs to "notes", as "notes.scm" does. */
    const size_t first = strcspn(rel, "/");
    const char*  dot   = rel[first] ? nullptr : strrchr(rel, '.');
    const size_t n     = dot ? (size_t)(dot - rel) : first;
    if (n >= name_cap || n >= BRED_NAME_CAP) {
        snprintf(err, err_cap, "extension name too long; the limit is %d bytes", BRED_NAME_CAP - 1);
        return false;
    }
    snprintf(name, name_cap, "%.*s", (int)n, rel);

    /* Opening one component at a time without following links leaves no gap for a symlink to be swapped in. */
    int   dir  = open(root, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    char* part = rel;
    for (char* sep = strchr(part, '/'); dir >= 0 && sep; sep = strchr(part, '/')) {
        *sep     = '\0';
        int next = -1;
        if (mkdirat(dir, part, 0755) == 0 || errno == EEXIST)
            next = openat(dir, part, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        const int saved = errno;
        close(dir);
        errno = saved;
        dir   = next;
        part  = sep + 1;
    }
    const bool ok    = dir >= 0 && bred_ext_write_at(dir, part, text, len);
    const int  saved = errno;
    if (dir >= 0)
        close(dir);
    if (!ok)
        snprintf(err, err_cap, "cannot write '%.120s': %s (symlinks are not followed)", path, strerror(saved));
    return ok;
}

/* ── Guide ─── */

/* Heading depth of `line`, with its title in `title`, or 0. */
static size_t bred_ext_heading(const BredLine* line, const char** title) {
    const size_t depth = strspn(line->text, "#");
    if (depth == 0u || line->text[depth] != ' ')
        return 0u;
    *title = line->text + depth + 1u;
    return depth;
}

static char* bred_ext_guide_section(const BredBuffer* guide, const char* section, char* err, size_t err_cap) {
    size_t used   = (size_t)snprintf(err, err_cap, "no section '%.60s'; sections: ", section);
    size_t from   = 0u;
    size_t depth  = 0u; /* of the section being collected; 0 until it is found */
    size_t end    = guide->line_count;
    bool   fence  = false;
    size_t listed = 0u;
    for (size_t i = 0; i < guide->line_count && end == guide->line_count; ++i) {
        const char* title = nullptr;
        fence             = fence != (strncmp(guide->lines[i].text, "```", 3u) == 0);
        const size_t d    = fence ? 0u : bred_ext_heading(&guide->lines[i], &title);
        if (d == 0u)
            continue;
        if (depth != 0u && d <= depth) {
            end = i;
        } else if (depth == 0u && strcasecmp(title, section) == 0) {
            from  = i;
            depth = d;
        } else if (depth == 0u && d > 1u && used < err_cap) {
            used += (size_t)snprintf(err + used, err_cap - used, "%s%s", listed++ ? "; " : "", title);
        }
    }
    if (depth == 0u)
        return nullptr;
    err[0] = '\0';
    return bred_buffer_get_range(guide, from, 0u, end - 1u, guide->lines[end - 1u].len, nullptr);
}

char* bred_ext_guide(const BredEditor* ed, const char* section_or_null, char* err, size_t err_cap) {
    char       path[BRED_PATH_CAP + 16];
    BredBuffer guide = {0};
    snprintf(path, sizeof(path), "%s/EXTENDING.md", ed->lisp_dir);
    if (!bred_ext_is_file(path) || !bred_buffer_init(&guide, "EXTENDING.md")) {
        snprintf(err, err_cap, "cannot read the guide at %.200s", path);
        return nullptr;
    }
    char* text = nullptr;
    if (!bred_buffer_load_file(&guide, path))
        snprintf(err, err_cap, "cannot read the guide at %.200s", path);
    else if (section_or_null && *section_or_null)
        text = bred_ext_guide_section(&guide, section_or_null, err, err_cap);
    else
        text = bred_buffer_to_string(&guide, nullptr);
    bred_buffer_free(&guide);
    return text;
}

/* ── Load, reload, unload ─── */

static BredExtension* bred_ext_find(const BredEditor* ed, const char* name) {
    for (size_t i = 0; ed->ext && i < ed->ext->count; ++i) {
        if (strcmp(ed->ext->items[i].name, name) == 0)
            return &ed->ext->items[i];
    }
    return nullptr;
}

static bool bred_ext_check_idle(const BredEditor* ed, char* err, size_t err_cap) {
    if (bred_ext_current(ed) == 0u)
        return true;
    snprintf(err, err_cap, "an extension cannot load or unload extensions while it is loading; use bred/load-file");
    return false;
}

static void bred_ext_report(BredEditor* ed, const char* msg) {
    snprintf(ed->echo, sizeof(ed->echo), "%.240s", msg);
    bred_editor_log(ed, msg);
}

static bool bred_ext_run(BredEditor* ed, BredExtension* ext, char* err, size_t err_cap) {
    BredExtState*   st   = ed->ext;
    BredExtSnapshot snap = {0};
    if (!bred_ext_snapshot_take(ed, &snap)) {
        snprintf(err, err_cap, "out of memory");
        return false;
    }
    (void)bred_ext_stamp(ext->path, &ext->stamp); /* before reading, so an edit during the load is noticed */

    const bool was_init = ed->loading_init;
    ed->loading_init    = false;
    bred_ext_drop_owner(ed, ext->id);
    st->current          = ext->id;
    size_t     line      = 0;
    char       kerr[256] = {0};
    const bool ok        = km_cartridge_load_file_atomic(ed->scheme, ext->path, &line, kerr, sizeof(kerr));
    st->current          = 0u;
    ed->loading_init     = was_init;

    if (ok) {
        bred_ext_snapshot_free(&snap);
        bred_editor_settle_modes(ed);
        ext->loaded   = true;
        ext->error[0] = '\0';
        return true;
    }
    bred_ext_snapshot_restore(ed, &snap);
    bred_editor_settle_modes(ed);
    snprintf(ext->error, sizeof(ext->error), "line %zu: %s", line, kerr);
    snprintf(err, err_cap, "%s:%zu: %s", ext->name, line, kerr);
    char msg[BRED_PATH_CAP + 384];
    snprintf(msg, sizeof(msg), "Extension error: %s:%zu: %s", ext->path, line, kerr);
    bred_editor_log(ed, msg);
    snprintf(ed->echo, sizeof(ed->echo), "Extension error: %.200s", err);
    return false;
}

static bool bred_ext_load_path(BredEditor* ed, const char* path, char* err, size_t err_cap) {
    BredExtState* st = bred_ext_state(ed);
    if (!st)
        return false;
    char name[BRED_NAME_CAP];
    bred_ext_name_of(path, name, sizeof(name));
    BredExtension* ext = bred_ext_find(ed, name);
    if (ext && strcmp(ext->path, path) != 0 && !bred_ext_same_file(ext->path, path)) {
        snprintf(err, err_cap, "extension '%s' is already loaded from %s", name, ext->path);
        return false;
    }
    if (!ext) {
        BredExtension* grown = bred_ext_grow(st->items, &st->cap, st->count, sizeof(*grown));
        if (!grown) {
            snprintf(err, err_cap, "out of memory");
            return false;
        }
        st->items = grown;
        ext       = &st->items[st->count++];
        *ext      = (BredExtension){.id = ++st->last_id};
        snprintf(ext->name, sizeof(ext->name), "%s", name);
        snprintf(ext->path, sizeof(ext->path), "%.*s", BRED_PATH_CAP - 1, path);
    }
    return bred_ext_run(ed, ext, err, err_cap);
}

bool bred_ext_load(BredEditor* ed, const char* name_or_path, char* err, size_t err_cap) {
    if (!bred_ext_check_idle(ed, err, err_cap))
        return false;
    char path[BRED_PATH_CAP];
    if (!bred_ext_resolve(ed, name_or_path, path, sizeof(path))) {
        snprintf(err, err_cap, "no extension '%.200s' in ~/.config/bred/extensions/", name_or_path);
        return false;
    }
    return bred_ext_load_path(ed, path, err, err_cap);
}

bool bred_ext_reload(BredEditor* ed, const char* name, char* err, size_t err_cap) {
    if (!bred_ext_check_idle(ed, err, err_cap))
        return false;
    BredExtension* ext = bred_ext_find(ed, name);
    if (!ext)
        return bred_ext_load(ed, name, err, err_cap);
    return bred_ext_run(ed, ext, err, err_cap);
}

bool bred_ext_unload(BredEditor* ed, const char* name, char* err, size_t err_cap) {
    if (!bred_ext_check_idle(ed, err, err_cap))
        return false;
    BredExtension* ext = bred_ext_find(ed, name);
    if (!ext) {
        snprintf(err, err_cap, "extension '%.200s' is not loaded", name);
        return false;
    }
    bred_ext_drop_owner(ed, ext->id);
    bred_editor_settle_modes(ed);
    BredExtState* st = ed->ext;
    const size_t  i  = (size_t)(ext - st->items);
    memmove(ext, ext + 1, (st->count - i - 1u) * sizeof(*ext));
    st->count--;
    return true;
}

void bred_ext_load_all(BredEditor* ed, bool reload) {
    if (!ed || !ed->scheme || bred_ext_current(ed) != 0u)
        return;
    char err[BRED_PATH_CAP + 128] = {0};
    for (size_t i = 0; reload && ed->ext && i < ed->ext->count; ++i)
        (void)bred_ext_run(ed, &ed->ext->items[i], err, sizeof(err));
    char dir[BRED_PATH_CAP];
    if (ed->no_user_init || !bred_ext_dir(dir, sizeof(dir)))
        return;
    struct dirent** entries = nullptr;
    const int       n       = scandir(dir, &entries, nullptr, alphasort);
    for (int i = 0; i < n; ++i) {
        char       path[BRED_PATH_CAP];
        const bool found = bred_ext_entry_path(dir, entries[i]->d_name, path, sizeof(path));
        free(entries[i]);
        if (!found)
            continue;
        char name[BRED_NAME_CAP];
        bred_ext_name_of(path, name, sizeof(name));
        const BredExtension* known = bred_ext_find(ed, name);
        if (known && bred_ext_same_file(known->path, path))
            continue;
        if (!bred_ext_load_path(ed, path, err, sizeof(err)) && known)
            bred_ext_report(ed, err); /* a load error has reported itself; a name clash has not */
    }
    free(entries);
}

/* ── Hot reload ─── */

static void bred_ext_reload_changed(BredEditor* ed, BredExtension* ext) {
    char err[BRED_PATH_CAP + 128] = {0};
    if (!bred_ext_run(ed, ext, err, sizeof(err)))
        return;
    char msg[BRED_NAME_CAP + 32];
    snprintf(msg, sizeof(msg), "Reloaded extension %s", ext->name);
    bred_ext_report(ed, msg);
}

void bred_ext_poll(BredEditor* ed) {
    BredExtState* st = ed->ext;
    if (!st || st->no_auto_reload || st->current != 0u || ++st->ticks < BRED_EXT_POLL_TICKS)
        return;
    st->ticks = 0;
    for (size_t i = 0; i < st->count; ++i) {
        BredExtStamp now = {0};
        if (bred_ext_stamp(st->items[i].path, &now) && !bred_ext_stamp_eq(&now, &st->items[i].stamp))
            bred_ext_reload_changed(ed, &st->items[i]);
    }
}

void bred_ext_file_saved(BredEditor* ed, const char* path) {
    BredExtState* st = ed->ext;
    if (!st || st->current != 0u)
        return;
    for (size_t i = 0; i < st->count; ++i) {
        if (bred_ext_same_file(st->items[i].path, path)) {
            bred_ext_reload_changed(ed, &st->items[i]);
            return;
        }
    }
}

void bred_ext_set_auto_reload(BredEditor* ed, bool on) {
    BredExtState* st = bred_ext_state(ed);
    if (st)
        st->no_auto_reload = !on;
}

/* ── Listing ─── */

static void bred_ext_put(KmHostValue* rec, const char* field, KmHostValue val) {
    km_host_list_push(rec, km_host_pair_new(km_host_symbol_dup(field), val));
}

static KmHostValue bred_ext_record(const char* name,
                                   const char* path,
                                   bool        loaded,
                                   const char* error,
                                   KmHostValue commands,
                                   KmHostValue keys,
                                   KmHostValue hooks,
                                   KmHostValue modes) {
    KmHostValue rec = km_host_list_new(8u);
    bred_ext_put(&rec, "name", km_host_string_dup(name));
    bred_ext_put(&rec, "path", km_host_string_dup(path));
    bred_ext_put(&rec, "loaded", km_host_bool(loaded));
    bred_ext_put(&rec, "error", km_host_string_dup(error));
    bred_ext_put(&rec, "commands", commands);
    bred_ext_put(&rec, "keys", keys);
    bred_ext_put(&rec, "hooks", hooks);
    bred_ext_put(&rec, "modes", modes);
    return rec;
}

static bool bred_ext_listed(const KmHostValue* list, const char* name) {
    for (size_t i = 0; i < list->as.list.count; ++i) {
        if (strcmp(list->as.list.items[i].as.list.items[0].as.pair.cdr->as.string, name) == 0)
            return true;
    }
    return false;
}

static void bred_ext_list_unloaded(KmHostValue* list) {
    char            dir[BRED_PATH_CAP];
    struct dirent** entries = nullptr;
    const int       n       = bred_ext_dir(dir, sizeof(dir)) ? scandir(dir, &entries, nullptr, alphasort) : 0;
    for (int i = 0; i < n; ++i) {
        char       path[BRED_PATH_CAP];
        char       name[BRED_NAME_CAP];
        const bool found = bred_ext_entry_path(dir, entries[i]->d_name, path, sizeof(path));
        free(entries[i]);
        if (!found)
            continue;
        bred_ext_name_of(path, name, sizeof(name));
        if (!bred_ext_listed(list, name))
            km_host_list_push(list,
                              bred_ext_record(name,
                                              path,
                                              false,
                                              "",
                                              km_host_list_new(0u),
                                              km_host_list_new(0u),
                                              km_host_list_new(0u),
                                              km_host_list_new(0u)));
    }
    free(entries);
}

KmHostValue bred_ext_list(const BredEditor* ed) {
    KmHostValue list = km_host_list_new(0u);
    for (size_t e = 0; ed->ext && e < ed->ext->count; ++e) {
        const BredExtension* ext      = &ed->ext->items[e];
        KmHostValue          commands = km_host_list_new(0u);
        KmHostValue          keys     = km_host_list_new(0u);
        KmHostValue          hooks    = km_host_list_new(0u);
        for (size_t i = 0; i < ed->cmd_count; ++i) {
            if (ed->cmds[i].owner == ext->id)
                km_host_list_push(&commands, km_host_string_dup(ed->cmds[i].name));
        }
        for (size_t i = 0; i < ed->bind_count; ++i) {
            if (ed->binds[i].owner != ext->id)
                continue;
            char chord[64];
            bred_key_format_chord(ed->binds[i].chord, chord, sizeof(chord));
            km_host_list_push(&keys, km_host_string_dup(chord));
        }
        for (size_t h = 0; h < BRED_HOOK_COUNT; ++h) {
            for (size_t i = 0; i < ed->hooks[h].count; ++i) {
                if (ed->hooks[h].items[i].owner == ext->id)
                    km_host_list_push(&hooks, km_host_string_dup(bred_scheme_hook_name((BredHookKind)h)));
            }
        }
        KmHostValue modes = km_host_list_new(0u);
        for (size_t i = 0; i < ed->modes.count; ++i) {
            if (ed->modes.items[i].owner == ext->id)
                km_host_list_push(&modes, km_host_string_dup(ed->modes.items[i].name));
        }
        km_host_list_push(
            &list, bred_ext_record(ext->name, ext->path, ext->loaded, ext->error, commands, keys, hooks, modes));
    }
    bred_ext_list_unloaded(&list);
    return list;
}

bool bred_ext_show_list(BredEditor* ed) {
    char*  text = nullptr;
    size_t len  = 0;
    FILE*  out  = open_memstream(&text, &len);
    if (!out)
        return false;
    fprintf(out, "# Extensions\n\nLoaded at startup from ~/.config/bred/extensions/ (q closes this list)\n");
    KmHostValue list = bred_ext_list(ed);
    if (list.as.list.count == 0u)
        fprintf(out, "\nNo extensions. Add NAME.scm there, then run M-x load-extension.\n");
    for (size_t e = 0; e < list.as.list.count; ++e) {
        const KmHostValue* fields = list.as.list.items[e].as.list.items;
        const char*        error  = fields[3].as.pair.cdr->as.string;
        fprintf(out,
                "\n## %s%s\n  %s\n",
                fields[0].as.pair.cdr->as.string,
                fields[2].as.pair.cdr->as.boolean ? "" : " (not loaded)",
                fields[1].as.pair.cdr->as.string);
        if (error[0])
            fprintf(out, "  error: %s\n", error);
        for (size_t f = 4u; f < 8u; ++f) {
            const KmHostValue* names = fields[f].as.pair.cdr;
            if (names->as.list.count == 0u)
                continue;
            fprintf(out, "  %s:", fields[f].as.pair.car->as.string);
            for (size_t i = 0; i < names->as.list.count; ++i)
                fprintf(out, "%s %s", i ? "," : "", names->as.list.items[i].as.string);
            fputc('\n', out);
        }
    }
    km_host_value_free(&list);
    fclose(out);
    return bred_show_help_text(ed, text);
}

void bred_ext_complete(BredEditor* ed, const char* prefix) {
    const size_t plen = strlen(prefix);
    if (ed->mini_mode != BRED_MINI_EXT_LOAD) {
        for (size_t i = 0; ed->ext && i < ed->ext->count; ++i) {
            if (strncmp(ed->ext->items[i].name, prefix, plen) == 0)
                bred_minibuffer_push_candidate(ed, ed->ext->items[i].name);
        }
        return;
    }
    char dir[BRED_PATH_CAP];
    DIR* d = bred_ext_dir(dir, sizeof(dir)) ? opendir(dir) : nullptr;
    for (const struct dirent* ent = d ? readdir(d) : nullptr; ent; ent = readdir(d)) {
        char path[BRED_PATH_CAP];
        char name[BRED_NAME_CAP];
        if (!bred_ext_entry_path(dir, ent->d_name, path, sizeof(path)))
            continue;
        bred_ext_name_of(path, name, sizeof(name));
        if (strncmp(name, prefix, plen) == 0)
            bred_minibuffer_push_candidate(ed, name);
    }
    if (d)
        closedir(d);
}

void bred_ext_free(BredEditor* ed) {
    BredExtState* st = ed->ext;
    if (!st)
        return;
    bred_cmds_free(st->shadow_cmds, st->shadow_cmd_count);
    free(st->shadow_binds);
    free(st->items);
    free(st);
    ed->ext = nullptr;
}
