#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _XOPEN_SOURCE 700
#define _POSIX_C_SOURCE 200809L

#include <bred/bred_bagit.h>
#include <bred/bred_bible.h>
#include <bred/bred_dbg_scheme.h>
#include <bred/bred_extension.h>
#include <bred/bred_highlight.h>
#include <bred/bred_popup.h>
#include <bred/bred_process.h>
#include <bred/bred_project.h>
#include <bred/bred_scheme.h>
#include <bred/bred_syntax.h>
#include <bred/bred_timer.h>
#include <ctype.h>
#include <dirent.h>
#include <limits.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

static char* bred_scm_strdup(const char* s) {
    if (!s)
        return nullptr;
    size_t n = strlen(s);
    char*  p = malloc(n + 1u);
    if (!p)
        return nullptr;
    memcpy(p, s, n + 1u);
    return p;
}

static bool bred_file_is_regular(const char* path) {
    if (!path || !*path)
        return false;
    struct stat st = {0};
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

static bool bred_dir_is_dir(const char* path) {
    if (!path || !*path)
        return false;
    struct stat st = {0};
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

static bool bred_dir_has_init(const char* dir) {
    if (!dir || !*dir)
        return false;
    char probe[BRED_PATH_CAP];
    snprintf(probe, sizeof(probe), "%.480s/init.scm", dir);
    return bred_file_is_regular(probe);
}

static bool bred_ends_with_scm(const char* path) {
    if (!path)
        return false;
    size_t n = strlen(path);
    return n >= 4u && strcmp(path + n - 4u, ".scm") == 0;
}

static bool bred_add_load_path(BredEditor* ed, const char* dir) {
    if (!ed || !dir || !*dir)
        return false;
    for (size_t i = 0; i < ed->load_path_count; ++i) {
        if (strcmp(ed->load_paths[i], dir) == 0) {
            if (ed->scheme)
                km_cartridge_add_library_path(ed->scheme, dir);
            return true;
        }
    }
    if (ed->load_path_count == ed->load_path_cap) {
        size_t next  = ed->load_path_cap ? ed->load_path_cap * 2u : 8u;
        char** grown = realloc(ed->load_paths, next * sizeof(char*));
        if (!grown)
            return false;
        ed->load_paths    = grown;
        ed->load_path_cap = next;
    }
    char* copy = bred_scm_strdup(dir);
    if (!copy)
        return false;
    ed->load_paths[ed->load_path_count++] = copy;
    if (ed->scheme)
        km_cartridge_add_library_path(ed->scheme, dir);
    return true;
}

static void bred_scheme_register_library_paths(BredEditor* ed, bool include_fallbacks) {
    if (!ed || !ed->scheme)
        return;

    if (ed->lisp_dir[0] != '\0') {
        km_cartridge_add_library_path(ed->scheme, ed->lisp_dir);
    }

    if (include_fallbacks) {
        const char* RF_BASES[] = {getenv("TEST_SRCDIR"), getenv("RUNFILES_DIR")};
        for (size_t i = 0; i < sizeof(RF_BASES) / sizeof(RF_BASES[0]); ++i) {
            if (!RF_BASES[i] || !*RF_BASES[i])
                continue;
            char cand[BRED_PATH_CAP] = {0};
            snprintf(cand, sizeof(cand), "%.440s/_main/bred/lisp", RF_BASES[i]);
            if (bred_dir_is_dir(cand))
                km_cartridge_add_library_path(ed->scheme, cand);
            snprintf(cand, sizeof(cand), "%.440s/__main__/bred/lisp", RF_BASES[i]);
            if (bred_dir_is_dir(cand))
                km_cartridge_add_library_path(ed->scheme, cand);
        }

        const char* bwd = getenv("BUILD_WORKSPACE_DIRECTORY");
        if (bwd && *bwd) {
            char cand[BRED_PATH_CAP] = {0};
            snprintf(cand, sizeof(cand), "%.440s/bred/lisp", bwd);
            if (bred_dir_is_dir(cand))
                km_cartridge_add_library_path(ed->scheme, cand);
        }

        if (bred_dir_is_dir("bred/lisp"))
            km_cartridge_add_library_path(ed->scheme, "bred/lisp");
    }

    const char* home = getenv("HOME");
    if (home && *home) {
        size_t hlen = strlen(home);
        if (hlen + sizeof("/.bred/lib") < BRED_PATH_CAP) {
            char user_lib[BRED_PATH_CAP] = {0};
            memcpy(user_lib, home, hlen);
            memcpy(user_lib + hlen, "/.bred/lib", sizeof("/.bred/lib"));
            km_cartridge_add_library_path(ed->scheme, user_lib);
        }
    }
}

static bool bred_get_exe_path(char* out, size_t cap) {
    if (!out || cap == 0u)
        return false;
#if defined(__APPLE__)
    char     raw[PATH_MAX] = {0};
    uint32_t sz            = (uint32_t)sizeof(raw);
    if (_NSGetExecutablePath(raw, &sz) == 0) {
        char        resolved[PATH_MAX] = {0};
        const char* src                = realpath(raw, resolved) ? resolved : raw;
        size_t      len                = strlen(src);
        if (len < cap) {
            memcpy(out, src, len + 1u);
            return true;
        }
    }
    return false;
#elif defined(__linux__)
    ssize_t n = readlink("/proc/self/exe", out, cap - 1u);
    if (n > 0) {
        out[n] = '\0';
        return true;
    }
    return false;
#else
    (void)out;
    (void)cap;
    return false;
#endif
}

static bool bred_scheme_resolve_lisp_dir(BredEditor* ed, const char* override) {
    if (!ed)
        return false;
    if (override && *override) {
        if (bred_dir_has_init(override)) {
            snprintf(ed->lisp_dir, sizeof(ed->lisp_dir), "%.511s", override);
            return true;
        }
        return false;
    }

    const char* env_dir = getenv("BRED_LISP_DIR");
    if (env_dir && *env_dir) {
        if (bred_dir_has_init(env_dir)) {
            snprintf(ed->lisp_dir, sizeof(ed->lisp_dir), "%.511s", env_dir);
            return true;
        }
        return false;
    }

    const char* RF_BASES[] = {getenv("TEST_SRCDIR"), getenv("RUNFILES_DIR")};
    for (size_t i = 0; i < sizeof(RF_BASES) / sizeof(RF_BASES[0]); ++i) {
        if (!RF_BASES[i] || !*RF_BASES[i])
            continue;
        char cand[BRED_PATH_CAP];
        snprintf(cand, sizeof(cand), "%.440s/_main/bred/lisp", RF_BASES[i]);
        if (bred_dir_has_init(cand)) {
            snprintf(ed->lisp_dir, sizeof(ed->lisp_dir), "%.511s", cand);
            return true;
        }
        snprintf(cand, sizeof(cand), "%.440s/__main__/bred/lisp", RF_BASES[i]);
        if (bred_dir_has_init(cand)) {
            snprintf(ed->lisp_dir, sizeof(ed->lisp_dir), "%.511s", cand);
            return true;
        }
    }

    char exe[1024] = {0};
    if (bred_get_exe_path(exe, sizeof(exe))) {
        char cand[1024];
        snprintf(cand, sizeof(cand), "%.900s.runfiles/_main/bred/lisp", exe);
        if (strlen(cand) < sizeof(ed->lisp_dir) && bred_dir_has_init(cand)) {
            snprintf(ed->lisp_dir, sizeof(ed->lisp_dir), "%.511s", cand);
            return true;
        }
        snprintf(cand, sizeof(cand), "%.900s.runfiles/__main__/bred/lisp", exe);
        if (strlen(cand) < sizeof(ed->lisp_dir) && bred_dir_has_init(cand)) {
            snprintf(ed->lisp_dir, sizeof(ed->lisp_dir), "%.511s", cand);
            return true;
        }

        char* slash = strrchr(exe, '/');
        if (slash) {
            *slash                 = '\0';
            const char* REL_SUBS[] = {
                "bred.runfiles/_main/bred/lisp",
                "bred_test.runfiles/_main/bred/lisp",
                "../lisp",
                "lisp",
                "bred/lisp",
            };
            for (size_t i = 0; i < sizeof(REL_SUBS) / sizeof(REL_SUBS[0]); ++i) {
                snprintf(cand, sizeof(cand), "%.900s/%s", exe, REL_SUBS[i]);
                if (strlen(cand) < sizeof(ed->lisp_dir) && bred_dir_has_init(cand)) {
                    snprintf(ed->lisp_dir, sizeof(ed->lisp_dir), "%.511s", cand);
                    return true;
                }
            }
        }
    }

    const char* bwd = getenv("BUILD_WORKSPACE_DIRECTORY");
    if (bwd && *bwd) {
        char cand[BRED_PATH_CAP];
        snprintf(cand, sizeof(cand), "%.440s/bred/lisp", bwd);
        if (bred_dir_has_init(cand)) {
            snprintf(ed->lisp_dir, sizeof(ed->lisp_dir), "%.511s", cand);
            return true;
        }
    }

    if (bred_dir_has_init("bred/lisp")) {
        snprintf(ed->lisp_dir, sizeof(ed->lisp_dir), "bred/lisp");
        return true;
    }

    return false;
}

bool bred_scheme_resolve_path(const BredEditor* ed, const char* req, char* out, size_t cap) {
    if (!req || !*req || !out || cap == 0)
        return false;

    if (req[0] == '~' && (req[1] == '/' || req[1] == '\0')) {
        const char* home = getenv("HOME");
        if (home && *home) {
            snprintf(out, cap, "%.250s%.250s", home, req + 1);
            if (bred_file_is_regular(out))
                return true;
            if (!bred_ends_with_scm(out)) {
                char alt[BRED_PATH_CAP];
                snprintf(alt, sizeof(alt), "%.500s.scm", out);
                if (bred_file_is_regular(alt)) {
                    snprintf(out, cap, "%.511s", alt);
                    return true;
                }
            }
        }
        return false;
    }

    if (req[0] == '/' || strncmp(req, "./", 2) == 0 || strncmp(req, "../", 3) == 0) {
        if (bred_file_is_regular(req)) {
            snprintf(out, cap, "%.511s", req);
            return true;
        }
        if (!bred_ends_with_scm(req)) {
            char alt[BRED_PATH_CAP];
            snprintf(alt, sizeof(alt), "%.500s.scm", req);
            if (bred_file_is_regular(alt)) {
                snprintf(out, cap, "%.511s", alt);
                return true;
            }
        }
        return false;
    }

    for (size_t i = 0; i < ed->load_path_count; ++i) {
        char cand[BRED_PATH_CAP];
        snprintf(cand, sizeof(cand), "%.320s/%.180s", ed->load_paths[i], req);
        if (bred_file_is_regular(cand)) {
            snprintf(out, cap, "%.511s", cand);
            return true;
        }
        if (!bred_ends_with_scm(req)) {
            snprintf(cand, sizeof(cand), "%.320s/%.170s.scm", ed->load_paths[i], req);
            if (bred_file_is_regular(cand)) {
                snprintf(out, cap, "%.511s", cand);
                return true;
            }
        }
    }

    if (bred_file_is_regular(req)) {
        snprintf(out, cap, "%.511s", req);
        return true;
    }
    if (!bred_ends_with_scm(req)) {
        char alt[BRED_PATH_CAP];
        snprintf(alt, sizeof(alt), "%.500s.scm", req);
        if (bred_file_is_regular(alt)) {
            snprintf(out, cap, "%.511s", alt);
            return true;
        }
    }
    return false;
}

bool bred_scheme_load_file(BredEditor* ed, const char* path, char* err_buf, size_t err_cap) {
    if (!ed || !ed->scheme || !path || !*path) {
        if (err_buf && err_cap > 0)
            snprintf(err_buf, err_cap, "load-file: empty path");
        return false;
    }
    char resolved[BRED_PATH_CAP] = {0};
    if (!bred_ext_sibling(ed, path, resolved, sizeof(resolved)) &&
        !bred_scheme_resolve_path(ed, path, resolved, sizeof(resolved))) {
        char msg[320];
        snprintf(msg, sizeof(msg), "load-file: cannot find '%.200s'", path);
        snprintf(ed->echo, sizeof(ed->echo), "%.240s", msg);
        bred_editor_log(ed, msg);
        if (err_buf && err_cap > 0)
            snprintf(err_buf, err_cap, "%.255s", msg);
        return false;
    }

    char kerr[256] = {0};
    if (!km_cartridge_load_file(ed->scheme, resolved, kerr, sizeof(kerr))) {
        char msg[384];
        snprintf(msg, sizeof(msg), "load-file error (%.120s): %.200s", resolved, kerr);
        snprintf(ed->echo, sizeof(ed->echo), "%.240s", msg);
        bred_editor_log(ed, msg);
        if (err_buf && err_cap > 0)
            snprintf(err_buf, err_cap, "%.255s", msg);
        return false;
    }
    return true;
}

static bool bred_scheme_load_user_init(BredEditor* ed) {
    if (!ed || ed->no_user_init)
        return true;

    if (ed->user_init_path[0]) {
        if (!bred_file_is_regular(ed->user_init_path)) {
            char msg[320];
            snprintf(msg, sizeof(msg), "User init not found: %.220s", ed->user_init_path);
            snprintf(ed->echo, sizeof(ed->echo), "%.240s", msg);
            bred_editor_log(ed, msg);
            return false;
        }
        char err[256] = {0};
        return bred_scheme_load_file(ed, ed->user_init_path, err, sizeof(err));
    }

    const char* home = getenv("HOME");
    if (!home || !*home)
        return true;

    char cfg1[BRED_PATH_CAP];
    char cfg2[BRED_PATH_CAP];
    snprintf(cfg1, sizeof(cfg1), "%.440s/.config/bred/init.scm", home);
    snprintf(cfg2, sizeof(cfg2), "%.440s/.bred.scm", home);
    if (bred_file_is_regular(cfg1)) {
        char err[256] = {0};
        return bred_scheme_load_file(ed, cfg1, err, sizeof(err));
    }
    if (bred_file_is_regular(cfg2)) {
        char err[256] = {0};
        return bred_scheme_load_file(ed, cfg2, err, sizeof(err));
    }
    return true;
}

static bool bred_scheme_load_runtime_files(BredEditor* ed, const char* lisp_dir_override) {
    if (!bred_scheme_resolve_lisp_dir(ed, lisp_dir_override)) {
        bred_scheme_register_library_paths(ed, false);
        const char* hint = lisp_dir_override ? lisp_dir_override : "bred/lisp";
        char        msg[320];
        snprintf(msg, sizeof(msg), "Failed to locate Scheme runtime dir (init.scm) near '%.180s'", hint);
        snprintf(ed->echo, sizeof(ed->echo), "%.240s", msg);
        bred_editor_log(ed, msg);
        return false;
    }

    bred_add_load_path(ed, ed->lisp_dir);
    bred_scheme_register_library_paths(ed, lisp_dir_override == nullptr);
    char init_path[BRED_PATH_CAP];
    snprintf(init_path, sizeof(init_path), "%.480s/init.scm", ed->lisp_dir);
    char err[256] = {0};
    if (!bred_scheme_load_file(ed, init_path, err, sizeof(err)))
        return false;

    bred_scheme_load_user_init(ed);
    return true;
}

/* Hooks and timers added while `loading_init` is set belong to init and are replaced by the next successful reload. */
static bool bred_scheme_begin_init(BredEditor* ed) {
    const bool outer = ed->loading_init;
    if (!outer)
        ed->init_gen++;
    ed->loading_init = true;
    return outer;
}

bool bred_scheme_load_runtime(BredEditor* ed, const char* lisp_dir_override) {
    if (!ed)
        return false;
    const bool outer = bred_scheme_begin_init(ed);
    const bool ok    = bred_scheme_load_runtime_files(ed, lisp_dir_override);
    ed->loading_init = false; /* reload-init does not re-run the project config */
    if (ok)
        bred_ext_load_all(ed, false);
    if (ok && !ed->no_user_init)
        (void)bred_dbg_load_project_config(ed);
    ed->loading_init = outer;
    return ok;
}

static void bred_hooks_drop_stale_init(BredEditor* ed);

static bool bred_scheme_reload_init_files(BredEditor* ed) {
    char err[256] = {0};
    if (ed->lisp_dir[0]) {
        bred_scheme_register_library_paths(ed, false);
        char init_path[BRED_PATH_CAP];
        snprintf(init_path, sizeof(init_path), "%.480s/init.scm", ed->lisp_dir);
        if (!bred_scheme_load_file(ed, init_path, err, sizeof(err)))
            return false;
    } else if (!bred_scheme_load_runtime(ed, nullptr)) {
        return false;
    }
    return bred_scheme_load_user_init(ed);
}

bool bred_scheme_reload_init(BredEditor* ed) {
    if (!ed)
        return false;
    const bool outer = bred_scheme_begin_init(ed);
    const bool ok    = bred_scheme_reload_init_files(ed);
    ed->loading_init = outer;
    if (ok) {
        bred_hooks_drop_stale_init(ed);
        bred_timer_drop_stale_init(ed);
        snprintf(ed->echo, sizeof(ed->echo), "Reloaded Bred Scheme init");
        bred_editor_log(ed, ed->echo);
        bred_ext_load_all(ed, true); /* extensions apply on top of init, as at startup */
    }
    return ok;
}

static const char* const BRED_HOOK_NAMES[BRED_HOOK_COUNT] = {
    [BRED_HOOK_AFTER_SAVE]    = "after-save-hook",
    [BRED_HOOK_FIND_FILE]     = "find-file-hook",
    [BRED_HOOK_MODE]          = "mode-hook",
    [BRED_HOOK_PRE_COMMAND]   = "pre-command-hook",
    [BRED_HOOK_POST_COMMAND]  = "post-command-hook",
    [BRED_HOOK_AFTER_CHANGE]  = "after-change-hook",
    [BRED_HOOK_BEFORE_SAVE]   = "before-save-hook",
    [BRED_HOOK_BUFFER_SWITCH] = "buffer-switch-hook",
    [BRED_HOOK_KILL_BUFFER]   = "kill-buffer-hook",
    [BRED_HOOK_WINDOW_CHANGE] = "window-change-hook",
    [BRED_HOOK_EXIT]          = "exit-hook",
};

const char* bred_scheme_hook_name(BredHookKind kind) {
    return (size_t)kind < BRED_HOOK_COUNT ? BRED_HOOK_NAMES[kind] : "";
}

static bool bred_parse_hook_name(const char* name, BredHookKind* out) {
    for (size_t i = 0; name && i < BRED_HOOK_COUNT; ++i) {
        if (strcmp(name, BRED_HOOK_NAMES[i]) == 0) {
            *out = (BredHookKind)i;
            return true;
        }
    }
    return false;
}

static bool bred_action_same(const KmHostValue* a, const KmHostValue* b) {
    if (a->kind == KM_HOST_STRING && b->kind == KM_HOST_STRING)
        return strcmp(a->as.string, b->as.string) == 0;
    return km_host_proc_same(a, b);
}

/* Holds its own reference for the duration of the call, so an action may redefine or remove itself. */
bool bred_scheme_run_action(BredEditor* ed, const KmHostValue* action, char* err_buf, size_t err_cap) {
    KmHostValue held = km_host_value_clone(action);
    bool        ok   = false;
    if (held.kind == KM_HOST_STRING) {
        ok = km_cartridge_eval(ed->scheme, held.as.string, nullptr, 0u, err_buf, err_cap);
    } else if (held.kind == KM_HOST_PROC) {
        const KmHostBinding bind = {.name = "__bred_action__", .value = held};
        ok =
            km_cartridge_eval_with_bindings(ed->scheme, &bind, 1u, "(__bred_action__)", nullptr, 0u, err_buf, err_cap);
    } else {
        snprintf(err_buf, err_cap, "action is not callable");
    }
    km_host_value_free(&held);
    return ok;
}

bool bred_scheme_call(BredEditor*        ed,
                      const KmHostValue* proc,
                      size_t             argc,
                      const KmHostValue* argv,
                      KmHostValue*       out,
                      char*              err_buf,
                      size_t             err_cap) {
    if (!proc || proc->kind != KM_HOST_PROC || argc > BRED_CALLBACK_MAX_ARGS) {
        snprintf(err_buf, err_cap, argc > BRED_CALLBACK_MAX_ARGS ? "too many arguments" : "not a procedure");
        return false;
    }
    /* Holds its own reference: the callee may drop the one passed in. */
    KmHostValue   held                                   = km_host_value_clone(proc);
    char          names[BRED_CALLBACK_MAX_ARGS][16]      = {0};
    char          expr[BRED_CALLBACK_MAX_ARGS * 16 + 32] = "(__bred_proc__";
    KmHostBinding binds[BRED_CALLBACK_MAX_ARGS + 1]      = {{.name = "__bred_proc__", .value = held}};
    size_t        len                                    = strlen(expr);
    for (size_t i = 0; i < argc; ++i) {
        snprintf(names[i], sizeof(names[i]), "__bred_%zu__", i);
        binds[i + 1u] = (KmHostBinding){.name = names[i], .value = argv[i]};
        len += (size_t)snprintf(expr + len, sizeof(expr) - len, " %s", names[i]);
    }
    snprintf(expr + len, sizeof(expr) - len, ")");
    const bool ok =
        km_cartridge_eval_with_bindings_value(ed->scheme, binds, argc + 1u, expr, out, nullptr, 0u, err_buf, err_cap);
    km_host_value_free(&held);
    return ok;
}

static BredHook* bred_hook_find(BredHookList* list, const KmHostValue* action, uint64_t buffer_id, uint32_t owner) {
    for (size_t i = 0; i < list->count; ++i) {
        const BredHook* h = &list->items[i];
        if (h->buffer_id == buffer_id && h->owner == owner && bred_action_same(&h->action, action))
            return &list->items[i];
    }
    return nullptr;
}

bool bred_scheme_add_hook(BredEditor* ed, BredHookKind kind, const KmHostValue* action, uint64_t buffer_id) {
    if (!ed || !action || (size_t)kind >= BRED_HOOK_COUNT)
        return false;
    if (action->kind != KM_HOST_PROC && (action->kind != KM_HOST_STRING || !action->as.string || !*action->as.string))
        return false;
    const uint32_t gen   = ed->loading_init ? ed->init_gen : 0u;
    const uint32_t owner = bred_ext_current(ed);
    BredHookList*  list  = &ed->hooks[kind];
    BredHook*      same  = bred_hook_find(list, action, buffer_id, owner);
    if (same) {
        if (same->init_gen != 0u)
            same->init_gen = gen;
        return true;
    }
    if (list->count == list->cap) {
        size_t    next  = list->cap ? list->cap * 2u : 4u;
        BredHook* grown = realloc(list->items, next * sizeof(*grown));
        if (!grown)
            return false;
        list->items = grown;
        list->cap   = next;
    }
    KmHostValue held = km_host_value_clone(action);
    if (held.kind == KM_HOST_NIL)
        return false;
    list->items[list->count++] = (BredHook){.action = held, .init_gen = gen, .owner = owner, .buffer_id = buffer_id};
    return true;
}

static void bred_hook_remove_at(BredHookList* list, size_t i) {
    km_host_value_free(&list->items[i].action);
    memmove(&list->items[i], &list->items[i + 1u], (list->count - i - 1u) * sizeof(*list->items));
    list->count--;
}

static void bred_hooks_remove_scope(BredHookList* list, uint64_t buffer_id) {
    for (size_t i = list->count; i > 0; --i) {
        if (list->items[i - 1u].buffer_id == buffer_id)
            bred_hook_remove_at(list, i - 1u);
    }
}

bool bred_scheme_remove_hook(BredEditor*        ed,
                             BredHookKind       kind,
                             const KmHostValue* action_or_null,
                             uint64_t           buffer_id) {
    if (!ed || (size_t)kind >= BRED_HOOK_COUNT)
        return false;
    BredHookList* list = &ed->hooks[kind];
    if (!action_or_null) {
        bred_hooks_remove_scope(list, buffer_id);
        return true;
    }
    bool removed = false;
    for (size_t i = list->count; i-- > 0;) { /* one entry per owner */
        if (list->items[i].buffer_id == buffer_id && bred_action_same(&list->items[i].action, action_or_null)) {
            bred_hook_remove_at(list, i);
            removed = true;
        }
    }
    return removed;
}

void bred_scheme_drop_buffer_hooks(BredEditor* ed, uint64_t buffer_id) {
    for (size_t h = 0; buffer_id != 0u && h < BRED_HOOK_COUNT; ++h)
        bred_hooks_remove_scope(&ed->hooks[h], buffer_id);
}

void bred_scheme_drop_owner_hooks(BredEditor* ed, uint32_t owner) {
    for (size_t h = 0; h < BRED_HOOK_COUNT; ++h) {
        BredHookList* list = &ed->hooks[h];
        for (size_t i = list->count; i-- > 0;) {
            if (list->items[i].owner == owner)
                bred_hook_remove_at(list, i);
        }
    }
}

/* A lambda is a new object on every load, so reloading init would stack duplicates without this. */
static void bred_hooks_drop_stale_init(BredEditor* ed) {
    for (size_t h = 0; h < BRED_HOOK_COUNT; ++h) {
        BredHookList* list = &ed->hooks[h];
        for (size_t i = list->count; i > 0; --i) {
            const uint32_t gen = list->items[i - 1u].init_gen;
            if (gen != 0u && gen != ed->init_gen)
                bred_hook_remove_at(list, i - 1u);
        }
    }
}

void bred_scheme_report(BredEditor* ed, const char* msg) {
    bred_editor_log(ed, msg);
    if (!ed->hook_report[0]) /* the first of several is the one shown */
        snprintf(ed->hook_report, sizeof(ed->hook_report), "%.240s", msg);
    snprintf(ed->echo, sizeof(ed->echo), "%s", ed->hook_report);
}

/* The hook may be gone from the list by now, so it is looked up again. */
static void bred_hook_finished(BredEditor* ed, BredHookKind kind, const BredHook* ran, const char* err_or_null) {
    BredHookList* list = &ed->hooks[kind];
    BredHook*     live = bred_hook_find(list, &ran->action, ran->buffer_id, ran->owner);
    if (!err_or_null) {
        if (live)
            live->failures = 0u;
        return;
    }
    const uint32_t failures = live ? ++live->failures : 1u;
    char           msg[320];
    if (failures == 1u) {
        snprintf(msg, sizeof(msg), "Hook error: %s: %.200s", BRED_HOOK_NAMES[kind], err_or_null);
        bred_scheme_report(ed, msg);
    } else if (failures >= BRED_CALLBACK_MAX_FAILURES) {
        bred_hook_remove_at(list, (size_t)(live - list->items));
        snprintf(msg,
                 sizeof(msg),
                 "Hook removed after %u failures: %s: %.180s",
                 failures,
                 BRED_HOOK_NAMES[kind],
                 err_or_null);
        bred_scheme_report(ed, msg);
    }
}

int bred_scheme_run_hooks(BredEditor* ed, BredHookKind kind, size_t buf_idx, size_t argc, const KmHostValue* argv) {
    if (!ed || !ed->scheme || (size_t)kind >= BRED_HOOK_COUNT || ed->hook_depth >= 8)
        return 0;
    const BredHookList* list = &ed->hooks[kind];
    if (list->count == 0)
        return 0;

    BredHook* batch = calloc(list->count, sizeof(*batch));
    if (!batch)
        return 0;
    const uint64_t buffer_id = bred_editor_buffer_id(ed, buf_idx);
    size_t         n         = 0;
    for (size_t i = 0; i < list->count; ++i) {
        const BredHook* h = &list->items[i];
        if (h->buffer_id != 0u && h->buffer_id != buffer_id && buf_idx != BRED_INVALID_IDX)
            continue;
        batch[n]        = *h;
        batch[n].action = km_host_value_clone(&h->action);
        n++;
    }

    ed->hook_depth++;
    for (size_t i = 0; i < n; ++i) {
        char       err[256] = {0};
        const bool ok       = batch[i].action.kind == KM_HOST_PROC
                                  ? bred_scheme_call(ed, &batch[i].action, argc, argv, nullptr, err, sizeof(err))
                                  : bred_scheme_run_action(ed, &batch[i].action, err, sizeof(err));
        bred_hook_finished(ed, kind, &batch[i], ok ? nullptr : err);
        km_host_value_free(&batch[i].action);
    }
    ed->hook_depth--;
    free(batch);
    if (ed->hook_report[0]) /* a later hook's message must not hide it */
        snprintf(ed->echo, sizeof(ed->echo), "%s", ed->hook_report);
    return (int)n;
}

static void bred_run_change_hooks(BredEditor* ed) {
    typedef struct {
        uint64_t   buffer_id;
        BredChange change;
    } Changed;
    Changed* changed =
        ed->hooks[BRED_HOOK_AFTER_CHANGE].count > 0 ? calloc(ed->buffer_count, sizeof(*changed)) : nullptr;
    size_t n = 0;
    for (size_t i = 0; i < ed->buffer_count; ++i) {
        if (changed && ed->buffers[i].change.pending)
            changed[n++] = (Changed){.buffer_id = bred_editor_buffer_id(ed, i), .change = ed->buffers[i].change};
        ed->buffers[i].change = (BredChange){0};
    }
    for (size_t i = 0; i < n; ++i) {
        const size_t idx = bred_editor_buffer_index(ed, changed[i].buffer_id);
        if (idx == BRED_INVALID_IDX)
            continue;
        const BredChange* c      = &changed[i].change;
        KmHostValue       argv[] = {km_host_string_dup(ed->buffers[idx].name),
                                    km_host_int((int64_t)c->start + 1),
                                    km_host_int((int64_t)c->end + 1),
                                    km_host_int((int64_t)c->old_end + 1)};
        bred_scheme_run_hooks(ed, BRED_HOOK_AFTER_CHANGE, idx, 4u, argv);
        km_host_value_free(&argv[0]);
    }
    free(changed);
    /* What the hooks themselves edited is not reported, or a hook that edits would never stop running. */
    for (size_t i = 0; n > 0 && i < ed->buffer_count; ++i)
        ed->buffers[i].change = (BredChange){0};
}

static uint64_t bred_hash_bytes(uint64_t hash, const void* data, size_t len) {
    const unsigned char* bytes = data;
    for (size_t i = 0; i < len; ++i)
        hash = (hash ^ bytes[i]) * 1099511628211u; /* FNV-1a */
    return hash;
}

/* Changes when a window opens, closes, moves, resizes, shows another buffer, or becomes the selected one. */
static uint64_t bred_windows_fingerprint(BredEditor* ed) {
    bred_editor_ensure_layout(ed);
    uint64_t hash = bred_hash_bytes(14695981039346656037u, &ed->active_pane, sizeof(ed->active_pane));
    for (size_t i = 0; i < ed->pane_count; ++i) {
        const BredPane* p         = &ed->panes[i];
        const uint64_t  buffer_id = bred_editor_buffer_id(ed, p->buffer_idx);
        const float     rect[]    = {p->rect.x, p->rect.y, p->rect.w, p->rect.h};
        hash                      = bred_hash_bytes(hash, &p->id, sizeof(p->id));
        hash                      = bred_hash_bytes(hash, &buffer_id, sizeof(buffer_id));
        hash                      = bred_hash_bytes(hash, rect, sizeof(rect));
    }
    return hash;
}

void bred_scheme_run_pending_hooks(BredEditor* ed) {
    if (!ed || !ed->scheme || ed->command_depth > 0 || ed->hook_depth > 0)
        return;
    bred_editor_sync_buf_from_pane(ed);
    bred_run_change_hooks(ed);

    /* The new state is stored before the hooks run, so what they switch or move is reported next time. */
    const size_t   idx       = bred_editor_active_buffer_idx(ed);
    const uint64_t buffer_id = bred_editor_buffer_id(ed, idx);
    if (buffer_id != ed->seen_buffer_id) {
        ed->seen_buffer_id = buffer_id;
        KmHostValue name   = km_host_string_dup(ed->buffers[idx].name);
        bred_scheme_run_hooks(ed, BRED_HOOK_BUFFER_SWITCH, idx, 1u, &name);
        km_host_value_free(&name);
    }
    const uint64_t windows = bred_windows_fingerprint(ed);
    if (windows != ed->seen_windows) {
        ed->seen_windows = windows;
        bred_scheme_run_hooks(ed, BRED_HOOK_WINDOW_CHANGE, bred_editor_active_buffer_idx(ed), 0u, nullptr);
    }
    if (ed->hook_report[0]) {
        memcpy(ed->echo, ed->hook_report, sizeof(ed->echo));
        ed->hook_report[0] = '\0';
    }
}

void bred_scheme_reset_pending_hooks(BredEditor* ed) {
    for (size_t i = 0; i < ed->buffer_count; ++i)
        ed->buffers[i].change = (BredChange){0};
    ed->seen_buffer_id = bred_editor_buffer_id(ed, bred_editor_active_buffer_idx(ed));
    ed->seen_windows   = bred_windows_fingerprint(ed);
}

typedef struct {
    const char* name;
    size_t      offset;
} BredThemeSlot;

bool bred_theme_slot(const char* name, size_t* out_offset) {
    static const BredThemeSlot SLOTS[] = {
        {"bg", offsetof(BredTheme, bg)},
        {"bg-inactive", offsetof(BredTheme, bg_inactive)},
        {"gutter-bg", offsetof(BredTheme, gutter_bg)},
        {"gutter-fg", offsetof(BredTheme, gutter_fg)},
        {"fg", offsetof(BredTheme, fg)},
        {"accent", offsetof(BredTheme, accent)},
        {"cursor-bg", offsetof(BredTheme, cursor_bg)},
        {"cursor-fg", offsetof(BredTheme, cursor_fg)},
        {"modeline-active-bg", offsetof(BredTheme, modeline_active_bg)},
        {"modeline-inactive-bg", offsetof(BredTheme, modeline_inactive_bg)},
        {"modeline-fg", offsetof(BredTheme, modeline_fg)},
        {"border", offsetof(BredTheme, border)},
        {"comment-fg", offsetof(BredTheme, comment_fg)},
        {"keyword-fg", offsetof(BredTheme, keyword_fg)},
        {"builtin-fg", offsetof(BredTheme, builtin_fg)},
        {"type-fg", offsetof(BredTheme, type_fg)},
        {"string-fg", offsetof(BredTheme, string_fg)},
        {"number-fg", offsetof(BredTheme, number_fg)},
        {"constant-fg", offsetof(BredTheme, constant_fg)},
        {"preproc-fg", offsetof(BredTheme, preproc_fg)},
        {"operator-fg", offsetof(BredTheme, operator_fg)},
        {"paren-match-bg", offsetof(BredTheme, paren_match_bg)},
        {"paren-mismatch-bg", offsetof(BredTheme, paren_mismatch_bg)},
        {"current-line-bg", offsetof(BredTheme, current_line_bg)},
        {"region-bg", offsetof(BredTheme, region_bg)},
        {"search-match-bg", offsetof(BredTheme, search_match_bg)},
        {"search-cur-bg", offsetof(BredTheme, search_cur_bg)},
        {"scrollbar-bg", offsetof(BredTheme, scrollbar_bg)},
        {"scrollbar-fg", offsetof(BredTheme, scrollbar_fg)},
        {"diag-error-fg", offsetof(BredTheme, diag_error_fg)},
        {"diag-error-bg", offsetof(BredTheme, diag_error_bg)},
        {"diag-warn-fg", offsetof(BredTheme, diag_warn_fg)},
        {"diag-warn-bg", offsetof(BredTheme, diag_warn_bg)},
        {"diag-info-fg", offsetof(BredTheme, diag_info_fg)},
        {"diag-info-bg", offsetof(BredTheme, diag_info_bg)},
        {"dbg-bp-fg", offsetof(BredTheme, dbg_bp_fg)},
        {"dbg-bp-disabled-fg", offsetof(BredTheme, dbg_bp_disabled_fg)},
        {"dbg-bp-cond-fg", offsetof(BredTheme, dbg_bp_cond_fg)},
        {"dbg-pc-bg", offsetof(BredTheme, dbg_pc_bg)},
        {"dbg-pc-fg", offsetof(BredTheme, dbg_pc_fg)},
        {"dbg-frame-bg", offsetof(BredTheme, dbg_frame_bg)},
        {"dbg-changed-fg", offsetof(BredTheme, dbg_changed_fg)},
    };
    for (size_t i = 0; i < sizeof(SLOTS) / sizeof(SLOTS[0]); ++i) {
        if (strcmp(SLOTS[i].name, name) == 0) {
            *out_offset = SLOTS[i].offset;
            return true;
        }
    }
    return false;
}

static const char* bred_hv_cstr(const KmHostValue* v) {
    return (v && v->kind == KM_HOST_STRING) ? (v->as.string ? v->as.string : "") : nullptr;
}

static bool bred_hv_is_action(const KmHostValue* v) {
    return v->kind == KM_HOST_PROC || v->kind == KM_HOST_STRING;
}

static bool bred_hv_is_string_list(const KmHostValue* v) {
    if (v->kind != KM_HOST_LIST)
        return false;
    for (size_t i = 0; i < v->as.list.count; ++i) {
        if (v->as.list.items[i].kind != KM_HOST_STRING)
            return false;
    }
    return true;
}

/* Strings, or (label . text to match) pairs. */
static bool bred_hv_is_candidate_list(const KmHostValue* v) {
    for (size_t i = 0; v->kind == KM_HOST_LIST && i < v->as.list.count; ++i) {
        const KmHostValue* c = &v->as.list.items[i];
        if (c->kind != KM_HOST_STRING && !(c->kind == KM_HOST_PAIR && c->as.pair.car->kind == KM_HOST_STRING &&
                                           c->as.pair.cdr->kind == KM_HOST_STRING))
            return false;
    }
    return v->kind == KM_HOST_LIST;
}

/* An alist from key chord to procedure. */
static bool bred_hv_is_chord_list(const KmHostValue* v) {
    for (size_t i = 0; v->kind == KM_HOST_LIST && i < v->as.list.count; ++i) {
        const KmHostValue* c     = &v->as.list.items[i];
        BredKeyChord       chord = {0};
        if (c->kind != KM_HOST_PAIR || c->as.pair.car->kind != KM_HOST_STRING ||
            c->as.pair.cdr->kind != KM_HOST_PROC || !bred_key_parse_chord(c->as.pair.car->as.string, &chord) ||
            chord.len != 1u)
            return false;
    }
    return v->kind == KM_HOST_LIST;
}

static bool bred_hv_int(const KmHostValue* v, int64_t* out) {
    if (!v || !out)
        return false;
    if (v->kind == KM_HOST_INT) {
        *out = v->as.integer;
        return true;
    }
    if (v->kind == KM_HOST_FLOAT) {
        *out = (int64_t)v->as.floating;
        return true;
    }
    return false;
}

static bool bred_hv_u8(const KmHostValue* v, uint8_t* out) {
    int64_t i = 0;
    if (!bred_hv_int(v, &i))
        return false;
    if (i < 0)
        i = 0;
    if (i > 255)
        i = 255;
    *out = (uint8_t)i;
    return true;
}

static bool bred_hv_truthy(const KmHostValue* v) {
    if (!v)
        return false;
    if (v->kind == KM_HOST_BOOL)
        return v->as.boolean;
    return v->kind != KM_HOST_NIL;
}

/* Whether read-only text stopped the edit just tried; sets the error message then. */
static bool bred_scm_edit_refused(BredBuffer* buf, bool ok, char* err, size_t err_cap) {
    if (ok || !buf->edit_refused)
        return false;
    buf->edit_refused = false;
    snprintf(err, err_cap, "text is read-only");
    return true;
}

static bool
bred_scm_insert(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed  = ud;
    const char* str = (argc >= 1) ? bred_hv_cstr(&argv[0]) : nullptr;
    if (!str) {
        snprintf(err, err_cap, "bred/insert! expects string");
        return false;
    }
    bred_editor_sync_buf_from_pane(ed);
    BredBuffer* buf = bred_editor_active_buffer(ed);
    BredPane*   ap  = bred_editor_active_pane(ed);
    if (!buf)
        return false;
    if (buf->read_only) {
        snprintf(err, err_cap, "buffer is read-only");
        return false;
    }
    size_t buf_idx = ap ? ap->buffer_idx : 0;
    size_t blines  = buf->line_count;
    size_t bline   = buf->cursor_line;
    size_t bcol    = buf->cursor_col;
    size_t bllen   = buf->lines[bline].len;
    bool   ok      = bred_buffer_insert_text(buf, str, strlen(str), true);
    if (bred_scm_edit_refused(buf, ok, err, err_cap))
        return false;
    bred_editor_sync_pane_from_buf(ed);
    bred_editor_adjust_other_panes(ed, buf_idx, blines, bline, bcol, bllen);
    *out = km_host_bool(ok);
    return true;
}

static bool
bred_scm_message(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed  = ud;
    const char* msg = (argc >= 1) ? bred_hv_cstr(&argv[0]) : nullptr;
    if (!msg) {
        snprintf(err, err_cap, "bred/message! expects string");
        return false;
    }
    snprintf(ed->echo, sizeof(ed->echo), "%.240s", msg);
    bred_editor_log(ed, ed->echo);
    *out = km_host_string_dup(ed->echo);
    return true;
}

/* The buffer named by argument `i`, or the active one when it is absent or #f. Null, with `err` set, for a bad name.
 */
static BredBuffer*
bred_scm_buffer_arg(BredEditor* ed, size_t i, size_t argc, const KmHostValue* argv, char* err, size_t err_cap) {
    if (i >= argc || !bred_hv_truthy(&argv[i])) {
        bred_editor_sync_buf_from_pane(ed);
        BredBuffer* active = bred_editor_active_buffer(ed);
        if (!active)
            snprintf(err, err_cap, "no active buffer");
        return active;
    }
    const char*  name = bred_hv_cstr(&argv[i]);
    const size_t idx  = name ? bred_editor_find_buffer(ed, name) : BRED_INVALID_IDX;
    if (idx == BRED_INVALID_IDX) {
        snprintf(err, err_cap, "no buffer named %.63s", name ? name : "(not a string)");
        return nullptr;
    }
    return &ed->buffers[idx];
}

static bool
bred_scm_buffer_text(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    const BredBuffer* buf = bred_scm_buffer_arg(ud, 0u, argc, argv, err, err_cap);
    if (!buf)
        return false;
    char* txt = bred_buffer_to_string(buf, nullptr);
    *out      = km_host_string_take(txt ? txt : bred_scm_strdup(""));
    return true;
}

static bool
bred_scm_buffer_special(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    const BredBuffer* buf = bred_scm_buffer_arg(ud, 0u, argc, argv, err, err_cap);
    if (!buf)
        return false;
    *out = km_host_bool(buf->special || buf->is_repl || buf->kind != BRED_BUF_NORMAL);
    return true;
}

static bool bred_scm_buffer_read_only(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    const BredBuffer* buf = bred_scm_buffer_arg(ud, 0u, argc, argv, err, err_cap);
    if (!buf)
        return false;
    *out = km_host_bool(buf->read_only);
    return true;
}

static bool
bred_scm_buffer_language(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    const BredBuffer* buf = bred_scm_buffer_arg(ud, 0u, argc, argv, err, err_cap);
    if (!buf)
        return false;
    *out = km_host_string_dup(bred_mode_name(bred_buffer_language(buf)));
    return true;
}

static bool
bred_scm_file_language(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    const BredEditor* ed   = ud;
    const char*       path = argc == 1u ? bred_hv_cstr(&argv[0]) : nullptr;
    if (!path) {
        snprintf(err, err_cap, "bred/file-language expects path string");
        return false;
    }
    const char*         slash = strrchr(path, '/');
    const BredMajorMode mode  = bred_modes_detect(&ed->modes, slash ? slash + 1 : path, path, nullptr, 0u);
    *out                      = km_host_string_dup(bred_mode_name(bred_mode_language(&ed->modes, mode)));
    return true;
}

/* A position from two numbers, line counted from 1 and column in bytes, moved into the buffer. */
static bool bred_scm_position(const BredBuffer* buf, const KmHostValue* argv, size_t* line, size_t* col) {
    int64_t l = 0;
    int64_t c = 0;
    if (!bred_hv_int(&argv[0], &l) || !bred_hv_int(&argv[1], &c))
        return false;
    const size_t last = buf->line_count > 0u ? buf->line_count - 1u : 0u;
    *line             = l > 1 ? (size_t)(l - 1) : 0u;
    *line             = *line > last ? last : *line;
    *col              = c > 0 ? (size_t)c : 0u;
    *col              = *col > buf->lines[*line].len ? buf->lines[*line].len : *col;
    return true;
}

static bool
bred_scm_range_text(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    const BredBuffer* buf = bred_scm_buffer_arg(ud, 4u, argc, argv, err, err_cap);
    size_t            l0 = 0, c0 = 0, l1 = 0, c1 = 0;
    if (!buf)
        return false;
    if (argc < 4u || !bred_scm_position(buf, argv, &l0, &c0) || !bred_scm_position(buf, argv + 2, &l1, &c1)) {
        snprintf(err, err_cap, "bred/range-text expects (line col end-line end-col [buffer-name])");
        return false;
    }
    char* txt = bred_buffer_get_range(buf, l0, c0, l1, c1, nullptr);
    *out      = km_host_string_take(txt ? txt : bred_scm_strdup(""));
    return true;
}

static bool
bred_scm_replace_range(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor*     ed   = ud;
    BredBuffer*     buf  = bred_scm_buffer_arg(ed, argc, argc, argv, err, err_cap);
    const BredPane* ap   = bred_editor_active_pane(ed);
    const char*     text = argc == 5u ? bred_hv_cstr(&argv[4]) : nullptr;
    size_t          l0 = 0, c0 = 0, l1 = 0, c1 = 0;
    if (!buf || !ap)
        return false;
    if (!text || !bred_scm_position(buf, argv, &l0, &c0) || !bred_scm_position(buf, argv + 2, &l1, &c1)) {
        snprintf(err, err_cap, "bred/replace-range! expects (line col end-line end-col string)");
        return false;
    }
    if (buf->read_only) {
        snprintf(err, err_cap, "buffer is read-only");
        return false;
    }
    const size_t blines = buf->line_count;
    const size_t bllen  = buf->lines[l0].len;
    const bool   ok     = bred_buffer_replace_range(buf, l0, c0, l1, c1, text, strlen(text), true);
    bred_editor_sync_pane_from_buf(ed);
    bred_editor_adjust_other_panes(ed, ap->buffer_idx, blines, l0, c0, bllen);
    *out = km_host_bool(ok);
    return true;
}

/* For output that arrives on its own: no undo, never dirty, and every window on the buffer follows it. */
static bool bred_scm_append_to_buffer(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor*  ed   = ud;
    const char*  name = argc == 2u ? bred_hv_cstr(&argv[0]) : nullptr;
    const char*  text = argc == 2u ? bred_hv_cstr(&argv[1]) : nullptr;
    const size_t idx  = name ? bred_editor_find_buffer(ed, name) : BRED_INVALID_IDX;
    if (!name || !text) {
        snprintf(err, err_cap, "bred/append-to-buffer! expects (buffer-name string)");
        return false;
    }
    *out = km_host_bool(idx != BRED_INVALID_IDX);
    if (idx == BRED_INVALID_IDX)
        return true;
    BredBuffer* buf    = &ed->buffers[idx];
    const bool  was_ro = buf->read_only;
    buf->read_only     = false;
    bred_buffer_move_eob(buf);
    bred_buffer_insert_text(buf, text, strlen(text), false);
    bred_buffer_move_eob(buf);
    buf->dirty          = false;
    buf->saved_revision = buf->revision;
    buf->read_only      = was_ro;
    for (size_t i = 0; i < ed->pane_count; ++i) {
        BredPane* p = &ed->panes[i];
        if (p->buffer_idx != idx)
            continue;
        p->cursor_line           = buf->cursor_line;
        p->cursor_col            = buf->cursor_col;
        p->goal_col              = buf->cursor_col;
        p->ensure_cursor_visible = true;
    }
    return true;
}

static bool
bred_scm_bell(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed  = ud;
    const char* msg = argc >= 1u ? bred_hv_cstr(&argv[0]) : nullptr;
    if (argc >= 1u && !msg) {
        snprintf(err, err_cap, "bred/bell! expects ([string])");
        return false;
    }
    if (msg)
        snprintf(ed->echo, sizeof(ed->echo), "%.240s", msg);
    ed->bell_triggered = true;
    *out               = km_host_bool(false);
    return true;
}

static bool
bred_scm_last_command(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    const BredEditor* ed = ud;
    *out                 = km_host_string_dup(ed->prev_command);
    return true;
}

static bool
bred_scm_show_help(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    const char* text = argc == 1u ? bred_hv_cstr(&argv[0]) : nullptr;
    if (!text) {
        snprintf(err, err_cap, "bred/show-help! expects string");
        return false;
    }
    *out = km_host_bool(bred_show_help_text(ud, bred_scm_strdup(text)));
    return true;
}

static bool
bred_scm_set_buffer_text(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed  = ud;
    const char* txt = (argc >= 1) ? bred_hv_cstr(&argv[0]) : nullptr;
    if (!txt) {
        snprintf(err, err_cap, "bred/set-buffer-text! expects string");
        return false;
    }
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!buf)
        return false;
    bool was_ro = buf->read_only;
    if (was_ro) {
        snprintf(err, err_cap, "buffer is read-only");
        return false;
    }
    bool ok    = bred_buffer_set_text(buf, txt);
    bool clean = (argc >= 2) ? bred_hv_truthy(&argv[1]) : false;
    if (clean) {
        buf->saved_revision = buf->revision;
        buf->dirty          = false;
    } else if (ok) {
        buf->dirty = (txt[0] != '\0');
    }
    bred_editor_sync_pane_from_buf(ed);
    *out = km_host_bool(ok);
    return true;
}

static bool
bred_scm_mark_clean(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    BredEditor* ed  = ud;
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (buf) {
        buf->saved_revision = buf->revision;
        buf->dirty          = false;
    }
    *out = km_host_bool(buf != nullptr);
    return true;
}

static bool
bred_scm_current_line(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    BredEditor* ed = ud;
    bred_editor_sync_buf_from_pane(ed);
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!buf || buf->line_count == 0) {
        *out = km_host_string_dup("");
        return true;
    }
    *out = km_host_string_dup(buf->lines[buf->cursor_line].text);
    return true;
}

static bool
bred_scm_buffer_name(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    BredBuffer* buf = bred_editor_active_buffer(ud);
    *out            = km_host_string_dup(buf ? buf->name : "");
    return true;
}

static bool
bred_scm_buffer_path(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    const BredBuffer* buf = bred_scm_buffer_arg(ud, 0u, argc, argv, err, err_cap);
    if (!buf)
        return false;
    *out = km_host_string_dup(buf->path);
    return true;
}

static bool
bred_scm_buffer_mode(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    const BredBuffer* buf = bred_scm_buffer_arg(ud, 0u, argc, argv, err, err_cap);
    if (!buf)
        return false;
    *out = km_host_string_dup(bred_mode_get(buf->modes, buf->mode)->name);
    return true;
}

static bool
bred_scm_set_buffer_mode(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor*   ed   = ud;
    const char*   name = (argc >= 1) ? bred_hv_cstr(&argv[0]) : nullptr;
    BredMajorMode mode = BRED_MODE_FUNDAMENTAL;
    if (!name || !bred_mode_find(&ed->modes, name, &mode) || ed->modes.items[mode].minor) {
        snprintf(err, err_cap, "unknown mode name");
        return false;
    }
    *out = km_host_bool(bred_editor_set_active_mode(ed, mode));
    return true;
}

static bool
bred_scm_point_line(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    BredEditor* ed = ud;
    bred_editor_sync_buf_from_pane(ed);
    BredBuffer* buf = bred_editor_active_buffer(ed);
    *out            = km_host_int(buf ? (int64_t)(buf->cursor_line + 1u) : 1);
    return true;
}

static bool
bred_scm_point_col(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    BredEditor* ed = ud;
    bred_editor_sync_buf_from_pane(ed);
    BredBuffer* buf = bred_editor_active_buffer(ed);
    *out            = km_host_int(buf ? (int64_t)buf->cursor_col : 0);
    return true;
}

static bool
bred_scm_line_count(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    const BredBuffer* buf = bred_scm_buffer_arg(ud, 0u, argc, argv, err, err_cap);
    if (!buf && argc > 0u)
        return false;
    *out = km_host_int(buf ? (int64_t)buf->line_count : 0);
    return true;
}

static bool
bred_scm_goto_line(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed     = ud;
    int64_t     target = 1;
    if (argc < 1 || !bred_hv_int(&argv[0], &target)) {
        snprintf(err, err_cap, "bred/goto-line! expects integer");
        return false;
    }
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!buf || buf->line_count == 0)
        return false;
    size_t line = target > 0 ? (size_t)(target - 1) : 0u;
    if (line >= buf->line_count)
        line = buf->line_count - 1u;
    buf->cursor_line = line;
    buf->cursor_col  = 0;
    buf->goal_col    = 0;
    bred_editor_sync_pane_from_buf(ed);
    *out = km_host_int((int64_t)(line + 1u));
    return true;
}

static bool
bred_scm_set_point(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed   = ud;
    int64_t     line = 1;
    int64_t     col  = 0;
    if (argc != 2 || !bred_hv_int(&argv[0], &line) || !bred_hv_int(&argv[1], &col)) {
        snprintf(err, err_cap, "bred/set-point! expects (line col)");
        return false;
    }
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!buf || buf->line_count == 0) {
        *out = km_host_bool(false);
        return true;
    }
    size_t l = line > 0 ? (size_t)(line - 1) : 0u;
    if (l >= buf->line_count)
        l = buf->line_count - 1u;
    size_t c = col > 0 ? (size_t)col : 0u;
    if (c > buf->lines[l].len)
        c = buf->lines[l].len;
    buf->cursor_line = l;
    buf->cursor_col  = c;
    buf->goal_col    = c;
    bred_editor_sync_pane_from_buf(ed);
    *out = km_host_bool(true);
    return true;
}

static bool
bred_scm_move_eol(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    BredEditor* ed  = ud;
    BredBuffer* buf = bred_editor_active_buffer(ed);
    bred_editor_sync_buf_from_pane(ed);
    if (buf)
        bred_buffer_move_eol(buf);
    bred_editor_sync_pane_from_buf(ed);
    *out = km_host_int(buf ? (int64_t)buf->cursor_col : 0);
    return true;
}

static bool
bred_scm_region_active(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    const BredPane* ap = bred_editor_active_pane(ud);
    *out               = km_host_bool(ap && ap->mark_active);
    return true;
}

static bool
bred_scm_region_text(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    BredEditor*     ed  = ud;
    const BredPane* ap  = bred_editor_active_pane(ed);
    BredBuffer*     buf = bred_editor_active_buffer(ed);
    size_t          l0 = 0, c0 = 0, l1 = 0, c1 = 0;
    if (!ap || !buf || !bred_pane_ordered_region(ap, &l0, &c0, &l1, &c1)) {
        *out = km_host_bool(false);
        return true;
    }
    char* txt = bred_buffer_get_range(buf, l0, c0, l1, c1, nullptr);
    *out      = txt ? km_host_string_take(txt) : km_host_bool(false);
    return true;
}

static bool
bred_scm_replace_region(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed  = ud;
    const char* txt = (argc >= 1) ? bred_hv_cstr(&argv[0]) : nullptr;
    if (!txt) {
        snprintf(err, err_cap, "bred/replace-region! expects string");
        return false;
    }
    BredPane*   ap  = bred_editor_active_pane(ed);
    BredBuffer* buf = bred_editor_active_buffer(ed);
    size_t      l0 = 0, c0 = 0, l1 = 0, c1 = 0;
    if (!ap || !buf || !bred_pane_ordered_region(ap, &l0, &c0, &l1, &c1)) {
        *out = km_host_bool(false);
        return true;
    }
    if (buf->read_only) {
        snprintf(err, err_cap, "buffer is read-only");
        return false;
    }
    size_t buf_idx = ap->buffer_idx;
    size_t blines  = buf->line_count;
    size_t bline   = buf->cursor_line;
    size_t bcol    = buf->cursor_col;
    size_t bllen   = buf->lines[bline].len;
    bool   ok      = bred_buffer_replace_range(buf, l0, c0, l1, c1, txt, strlen(txt), true);
    if (bred_scm_edit_refused(buf, ok, err, err_cap))
        return false;
    if (ok) {
        ap->mark_active     = false;
        ap->mark_from_shift = false;
        bred_editor_sync_pane_from_buf(ed);
        bred_editor_adjust_other_panes(ed, buf_idx, blines, bline, bcol, bllen);
    }
    *out = km_host_bool(ok);
    return true;
}

static bool
bred_scm_delete_region(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    BredEditor* ed  = ud;
    BredPane*   ap  = bred_editor_active_pane(ed);
    BredBuffer* buf = bred_editor_active_buffer(ed);
    size_t      l0 = 0, c0 = 0, l1 = 0, c1 = 0;
    if (!ap || !buf || !bred_pane_ordered_region(ap, &l0, &c0, &l1, &c1)) {
        *out = km_host_bool(false);
        return true;
    }
    if (buf->read_only) {
        snprintf(err, err_cap, "buffer is read-only");
        return false;
    }
    size_t buf_idx = ap->buffer_idx;
    size_t blines  = buf->line_count;
    size_t bline   = buf->cursor_line;
    size_t bcol    = buf->cursor_col;
    size_t bllen   = buf->lines[bline].len;
    bool   ok      = bred_buffer_delete_range(buf, l0, c0, l1, c1, true);
    if (bred_scm_edit_refused(buf, ok, err, err_cap))
        return false;
    if (ok) {
        ap->mark_active     = false;
        ap->mark_from_shift = false;
        bred_editor_sync_pane_from_buf(ed);
        bred_editor_adjust_other_panes(ed, buf_idx, blines, bline, bcol, bllen);
    }
    *out = km_host_bool(ok);
    return true;
}

static bool
bred_scm_set_mark(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed     = ud;
    BredPane*   ap     = bred_editor_active_pane(ed);
    bool        active = (argc >= 1) ? bred_hv_truthy(&argv[0]) : true;
    size_t      line   = ap ? ap->cursor_line : 0u;
    size_t      col    = ap ? ap->cursor_col : 0u;
    if (argc > 1u && (argc != 3u || !ap || !bred_scm_position(bred_editor_active_buffer(ed), argv + 1, &line, &col))) {
        snprintf(err, err_cap, "bred/set-mark! expects ([active? [line col]])");
        return false;
    }
    if (ap) {
        ap->mark_active     = active;
        ap->mark_from_shift = false;
        ap->mark_line       = line;
        ap->mark_col        = col;
    }
    *out = km_host_bool(ap != nullptr);
    return true;
}

static bool
bred_scm_region_bounds(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    const BredPane* ap = bred_editor_active_pane(ud);
    size_t          l0 = 0, c0 = 0, l1 = 0, c1 = 0;
    if (!ap || !bred_pane_ordered_region(ap, &l0, &c0, &l1, &c1)) {
        *out = km_host_bool(false);
        return true;
    }
    *out = km_host_list_new(4u);
    km_host_list_push(out, km_host_int((int64_t)l0 + 1));
    km_host_list_push(out, km_host_int((int64_t)c0));
    km_host_list_push(out, km_host_int((int64_t)l1 + 1));
    km_host_list_push(out, km_host_int((int64_t)c1));
    return true;
}

static bool
bred_scm_buffer_list(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    const BredEditor* ed   = ud;
    KmHostValue       list = km_host_list_new(ed->buffer_count);
    for (size_t i = 0; i < ed->buffer_count; ++i) {
        km_host_list_push(&list, km_host_string_dup(ed->buffers[i].name));
    }
    *out = list;
    return true;
}

static bool
bred_scm_switch_buffer(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed   = ud;
    const char* name = (argc >= 1) ? bred_hv_cstr(&argv[0]) : nullptr;
    if (!name || !*name) {
        snprintf(err, err_cap, "bred/switch-buffer! expects buffer name");
        return false;
    }
    size_t idx = bred_editor_find_or_create_buffer(ed, name);
    /* `q` in a special buffer goes back to where it was opened from. */
    const BredPane* ap = bred_editor_active_pane(ed);
    if (idx != BRED_INVALID_IDX && ed->buffers[idx].special && ap && ap->buffer_idx != idx &&
        !ed->buffers[ap->buffer_idx].special)
        ed->help_prev_buffer_idx = ap->buffer_idx;
    bool ok = (idx != BRED_INVALID_IDX) && bred_editor_switch_to_buffer_idx(ed, idx);
    *out    = km_host_bool(ok);
    return true;
}

static bool
bred_scm_create_buffer(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed   = ud;
    const char* name = (argc >= 1) ? bred_hv_cstr(&argv[0]) : nullptr;
    if (!name || !*name) {
        snprintf(err, err_cap, "bred/create-buffer! expects buffer name");
        return false;
    }
    size_t idx = bred_editor_find_or_create_buffer(ed, name);
    *out       = km_host_bool(idx != BRED_INVALID_IDX);
    return true;
}

static bool
bred_scm_kill_buffer(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)err;
    (void)err_cap;
    BredEditor* ed  = ud;
    size_t      idx = BRED_INVALID_IDX;
    if (argc >= 1 && argv[0].kind == KM_HOST_STRING) {
        idx = bred_editor_find_buffer(ed, bred_hv_cstr(&argv[0]));
    } else {
        BredPane* ap = bred_editor_active_pane(ed);
        idx          = ap ? ap->buffer_idx : 0;
    }
    bool ok = (idx != BRED_INVALID_IDX) && bred_editor_kill_buffer(ed, idx);
    *out    = km_host_bool(ok);
    return true;
}

static bool
bred_scm_next_tab(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    *out = km_host_bool(bred_editor_next_tab(ud));
    return true;
}

static bool
bred_scm_previous_tab(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    *out = km_host_bool(bred_editor_previous_tab(ud));
    return true;
}

static bool
bred_scm_close_tab(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)err;
    (void)err_cap;
    BredEditor* ed  = ud;
    size_t      idx = BRED_INVALID_IDX;
    if (argc >= 1 && argv[0].kind == KM_HOST_STRING) {
        idx = bred_editor_find_buffer(ed, bred_hv_cstr(&argv[0]));
    } else if (argc >= 1 && (argv[0].kind == KM_HOST_INT || argv[0].kind == KM_HOST_FLOAT)) {
        int64_t raw = -1;
        if (bred_hv_int(&argv[0], &raw) && raw >= 0 && (size_t)raw < ed->buffer_count)
            idx = (size_t)raw;
    } else {
        BredPane* ap = bred_editor_active_pane(ed);
        idx          = ap ? ap->buffer_idx : 0u;
    }
    bool ok = (idx != BRED_INVALID_IDX) && bred_editor_close_tab(ed, idx);
    *out    = km_host_bool(ok);
    return true;
}

static bool
bred_scm_find_file(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed   = ud;
    const char* path = (argc >= 1) ? bred_hv_cstr(&argv[0]) : nullptr;
    if (!path || !*path) {
        snprintf(err, err_cap, "bred/find-file! expects path");
        return false;
    }
    size_t idx = bred_editor_open_file(ed, path);
    *out       = km_host_bool(idx != BRED_INVALID_IDX);
    return true;
}

static bool
bred_scm_save_buffer(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)err;
    (void)err_cap;
    BredEditor* ed   = ud;
    const char* path = (argc >= 1 && argv[0].kind == KM_HOST_STRING) ? bred_hv_cstr(&argv[0]) : nullptr;
    *out             = km_host_bool(bred_editor_save_active_buffer(ed, path));
    return true;
}

static bool
bred_scm_split(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed   = ud;
    const char* mode = (argc >= 1) ? bred_hv_cstr(&argv[0]) : nullptr;
    if (!mode) {
        snprintf(err, err_cap, "bred/split! expects direction string");
        return false;
    }
    bool ok = false;
    if (strcmp(mode, "right") == 0 || strcmp(mode, "horizontal") == 0) {
        ok = bred_editor_split_window(ed, BRED_SPLIT_RIGHT);
    } else if (strcmp(mode, "below") == 0 || strcmp(mode, "vertical") == 0) {
        ok = bred_editor_split_window(ed, BRED_SPLIT_BELOW);
    } else {
        ok = bred_editor_delete_other_windows(ed);
    }
    *out = km_host_bool(ok);
    return true;
}

/* Window handles are pane ids. An absent or #f argument means the selected window. */
static bool bred_scm_window_arg(
    BredEditor* ed, const KmHostValue* arg_or_null, const char* who, size_t* out_idx, char* err, size_t err_cap) {
    if (!arg_or_null || (arg_or_null->kind == KM_HOST_BOOL && !arg_or_null->as.boolean)) {
        *out_idx = ed->active_pane;
        return bred_editor_active_pane(ed) != nullptr;
    }
    if (arg_or_null->kind != KM_HOST_INT) {
        snprintf(err, err_cap, "%s expects a window from (bred/window-list)", who);
        return false;
    }
    for (size_t i = 0; i < ed->pane_count; ++i) {
        if ((int64_t)ed->panes[i].id == arg_or_null->as.integer) {
            *out_idx = i;
            return true;
        }
    }
    snprintf(err, err_cap, "%s: no such window: %lld", who, (long long)arg_or_null->as.integer);
    return false;
}

bool bred_scm_options(const char*        who,
                      size_t             first,
                      size_t             argc,
                      const KmHostValue* argv,
                      BredScmOption*     opts,
                      size_t             opt_count,
                      char*              err,
                      size_t             err_cap) {
    for (size_t i = first; i < argc; i += 2u) {
        const char* key = bred_hv_cstr(&argv[i]);
        size_t      o   = 0;
        while (o < opt_count && !(key && strcmp(opts[o].name, key) == 0))
            o++;
        if (o == opt_count) {
            snprintf(err, err_cap, "%s: unknown option %.40s", who, key ? key : "(not a #:keyword)");
            return false;
        }
        if (i + 1u >= argc) {
            snprintf(err, err_cap, "%s: %s needs a value", who, key);
            return false;
        }
        opts[o].value = &argv[i + 1u];
    }
    return true;
}

static bool
bred_scm_window_list(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    const BredEditor* ed  = ud;
    size_t*           ids = malloc(ed->pane_count * sizeof(*ids));
    if (!ids) {
        snprintf(err, err_cap, "out of memory");
        return false;
    }
    const size_t n = bred_split_collect_order(ed->split_root, ids, ed->pane_count);
    *out           = km_host_list_new(n);
    for (size_t i = 0; i < n; ++i)
        km_host_list_push(out, km_host_int((int64_t)ids[i]));
    free(ids);
    return true;
}

static bool
bred_scm_selected_window(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    const BredPane* ap = bred_editor_active_pane(ud);
    *out               = ap ? km_host_int((int64_t)ap->id) : km_host_bool(false);
    return true;
}

static bool
bred_scm_select_window(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    size_t idx = 0;
    if (!bred_scm_window_arg(ud, argc >= 1 ? &argv[0] : nullptr, "bred/select-window!", &idx, err, err_cap))
        return false;
    *out = km_host_bool(bred_editor_select_window(ud, idx));
    return true;
}

static bool
bred_scm_window_buffer(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    const BredEditor* ed  = ud;
    size_t            idx = 0;
    if (!bred_scm_window_arg(ud, argc >= 1 ? &argv[0] : nullptr, "bred/window-buffer", &idx, err, err_cap))
        return false;
    const size_t buf = ed->panes[idx].buffer_idx;
    *out             = km_host_string_dup(buf < ed->buffer_count ? ed->buffers[buf].name : "");
    return true;
}

static bool bred_scm_set_window_buffer(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed   = ud;
    const char* name = argc >= 2 ? bred_hv_cstr(&argv[1]) : nullptr;
    size_t      idx  = 0;
    if (!name || !*name) {
        snprintf(err, err_cap, "bred/set-window-buffer! expects (window buffer-name)");
        return false;
    }
    if (!bred_scm_window_arg(ed, &argv[0], "bred/set-window-buffer!", &idx, err, err_cap))
        return false;
    const size_t buf = bred_editor_find_or_create_buffer(ed, name);
    if (buf != BRED_INVALID_IDX)
        bred_editor_set_window_buffer(ed, idx, buf);
    *out = km_host_bool(buf != BRED_INVALID_IDX);
    return true;
}

static bool
bred_scm_delete_window(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed  = ud;
    size_t      idx = 0;
    if (!bred_scm_window_arg(ed, argc >= 1 ? &argv[0] : nullptr, "bred/delete-window!", &idx, err, err_cap))
        return false;
    *out = km_host_bool(bred_editor_delete_window_id(ed, ed->panes[idx].id));
    return true;
}

static bool bred_scm_delete_other_windows(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed  = ud;
    size_t      idx = 0;
    if (!bred_scm_window_arg(ed, argc >= 1 ? &argv[0] : nullptr, "bred/delete-other-windows!", &idx, err, err_cap))
        return false;
    const bool ok = ed->panes[idx].side == BRED_SIDE_NONE && bred_editor_select_window(ed, idx) &&
                    bred_editor_delete_other_windows(ed);
    *out          = km_host_bool(ok);
    return true;
}

static bool
bred_scm_window_size(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    size_t idx = 0, cols = 0, lines = 0;
    if (!bred_scm_window_arg(ud, argc >= 1 ? &argv[0] : nullptr, "bred/window-size", &idx, err, err_cap))
        return false;
    bred_editor_window_size(ud, idx, &cols, &lines);
    *out = km_host_pair_new(km_host_int((int64_t)cols), km_host_int((int64_t)lines));
    return true;
}

static bool
bred_scm_display_buffer(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    static const char* const WHO     = "bred/display-buffer";
    static const char* const SIDES[] = {[BRED_SIDE_LEFT]   = "left",
                                        [BRED_SIDE_RIGHT]  = "right",
                                        [BRED_SIDE_TOP]    = "top",
                                        [BRED_SIDE_BOTTOM] = "bottom"};
    BredEditor*              ed      = ud;
    const char*              name    = argc >= 1 ? bred_hv_cstr(&argv[0]) : nullptr;
    if (!name || !*name) {
        snprintf(err, err_cap, "%s expects (buffer-name [#:side side] [#:size n])", WHO);
        return false;
    }
    BredScmOption opts[] = {{.name = "#:side"}, {.name = "#:size"}};
    if (!bred_scm_options(WHO, 1u, argc, argv, opts, 2u, err, err_cap))
        return false;
    BredSide side = BRED_SIDE_RIGHT;
    if (opts[0].value) {
        const char* want = bred_hv_cstr(opts[0].value);
        side             = BRED_SIDE_NONE;
        for (size_t s = BRED_SIDE_LEFT; s <= BRED_SIDE_BOTTOM; ++s) {
            if (want && strcmp(want, SIDES[s]) == 0)
                side = (BredSide)s;
        }
    }
    int64_t size = 0;
    if (side == BRED_SIDE_NONE || (opts[1].value && (!bred_hv_int(opts[1].value, &size) || size < 1))) {
        snprintf(err, err_cap, "%s: #:side is 'left, 'right, 'top or 'bottom and #:size a positive integer", WHO);
        return false;
    }
    const size_t buf = bred_editor_find_or_create_buffer(ed, name);
    const size_t id  = bred_editor_display_side_buffer(ed, buf, side, (size_t)size);
    *out             = id ? km_host_int((int64_t)id) : km_host_bool(false);
    return true;
}

static bool
bred_scm_popup(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    static const char* const WHO = "bred/popup";
    BredEditor*              ed  = ud;
    bool                     ok  = argc >= 1 && argv[0].kind == KM_HOST_LIST;
    for (size_t i = 0; ok && i < argv[0].as.list.count; ++i)
        ok = argv[0].as.list.items[i].kind == KM_HOST_STRING;
    if (!ok) {
        snprintf(err, err_cap, "%s expects (list-of-strings [#:at window-or-'point] [#:on-select procedure])", WHO);
        return false;
    }
    BredScmOption opts[] = {{.name = "#:at"}, {.name = "#:on-select"}};
    if (!bred_scm_options(WHO, 1u, argc, argv, opts, 2u, err, err_cap))
        return false;
    const char* at       = bred_hv_cstr(opts[0].value);
    const bool  at_point = !opts[0].value || (at && strcmp(at, "point") == 0);
    size_t      idx      = 0;
    if (!bred_scm_window_arg(ed, at_point ? nullptr : opts[0].value, WHO, &idx, err, err_cap))
        return false;
    if (opts[1].value && opts[1].value->kind != KM_HOST_PROC) {
        snprintf(err, err_cap, "%s: #:on-select must be a procedure of the chosen index", WHO);
        return false;
    }
    bred_editor_sync_buf_from_pane(ed); /* point may have moved through the buffer only */
    *out = km_host_bool(bred_popup_open(ed, &argv[0], opts[1].value, ed->panes[idx].id, at_point));
    return true;
}

static bool bred_scm_set_status_line(
    const char* who, char** slot, size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap) {
    const char* text  = argc >= 1 ? bred_hv_cstr(&argv[0]) : nullptr;
    const bool  reset = argc >= 1 && argv[0].kind == KM_HOST_BOOL && !argv[0].as.boolean;
    if (!text && !reset) {
        snprintf(err, err_cap, "%s expects a string, or #f for the default", who);
        return false;
    }
    free(*slot);
    *slot = bred_scm_strdup(text);
    *out  = km_host_bool(true);
    return true;
}

static bool
bred_scm_set_mode_line(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredBuffer* buf = bred_editor_active_buffer(ud);
    return buf && bred_scm_set_status_line("bred/set-mode-line!", &buf->mode_line, argc, argv, out, err, err_cap);
}

static bool
bred_scm_set_header_line(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredBuffer* buf = bred_editor_active_buffer(ud);
    return buf && bred_scm_set_status_line("bred/set-header-line!", &buf->header_line, argc, argv, out, err, err_cap);
}

static bool
bred_scm_add_button(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredBuffer* buf  = bred_editor_active_buffer(ud);
    int64_t     line = 0, start = 0, end = 0;
    const bool  to_eol = argc >= 3 && argv[2].kind == KM_HOST_BOOL && !argv[2].as.boolean;
    if (argc < 4 || !bred_hv_int(&argv[0], &line) || !bred_hv_int(&argv[1], &start) ||
        !(to_eol || bred_hv_int(&argv[2], &end)) || argv[3].kind != KM_HOST_PROC) {
        snprintf(err, err_cap, "bred/add-button! expects (line start-col end-col-or-#f procedure)");
        return false;
    }
    if (!buf || line < 1 || (size_t)line > buf->line_count || start < 0 || end < 0) {
        snprintf(err, err_cap, "bred/add-button!: no such position in the buffer");
        return false;
    }
    const size_t len  = buf->lines[line - 1].len;
    const size_t stop = to_eol || (size_t)end > len ? len : (size_t)end;
    *out              = km_host_bool(bred_buffer_add_button(buf, (size_t)line - 1u, (size_t)start, stop, &argv[3]));
    return true;
}

static bool
bred_scm_theme_toggle(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    BredEditor* ed = ud;
    ed->dark_theme = !ed->dark_theme;
    *out           = km_host_string_dup(ed->dark_theme ? "dark" : "light");
    return true;
}

static bool
bred_scm_set_theme_color(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed   = ud;
    const char* slot = (argc >= 4) ? bred_hv_cstr(&argv[0]) : nullptr;
    uint8_t     r = 0, g = 0, b = 0, a = 255;
    if (!slot || !bred_hv_u8(&argv[1], &r) || !bred_hv_u8(&argv[2], &g) || !bred_hv_u8(&argv[3], &b)) {
        snprintf(err, err_cap, "bred/set-theme-color! expects (slot r g b [a [dark|light]])");
        return false;
    }
    if (argc >= 5 && !bred_hv_u8(&argv[4], &a)) {
        snprintf(err, err_cap, "bred/set-theme-color!: invalid alpha");
        return false;
    }
    const char* which  = (argc >= 6) ? bred_hv_cstr(&argv[5]) : nullptr;
    BredTheme*  target = ed->dark_theme ? &ed->custom_dark : &ed->custom_light;
    if (which && strcmp(which, "dark") == 0)
        target = &ed->custom_dark;
    else if (which && strcmp(which, "light") == 0)
        target = &ed->custom_light;

    size_t offset = 0;
    if (!bred_theme_slot(slot, &offset)) {
        snprintf(err, err_cap, "unknown theme color slot: %.64s", slot);
        return false;
    }
    *(KmColor*)((char*)target + offset) = km_color_rgba(r, g, b, a);
    ed->has_custom_theme                = true;
    *out                                = km_host_bool(true);
    return true;
}

static bool bred_scm_reset_theme_colors(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    BredEditor* ed   = ud;
    ed->custom_dark  = bred_theme_default(true);
    ed->custom_light = bred_theme_default(false);
    bred_faces_drop_theme(&ed->faces);
    *out = km_host_bool(true);
    return true;
}

static bool
bred_scm_define_command(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed   = ud;
    const char* name = (argc >= 2) ? bred_hv_cstr(&argv[0]) : nullptr;
    const char* doc  = (argc >= 3) ? bred_hv_cstr(&argv[2]) : nullptr;
    const char* cat  = (argc >= 4) ? bred_hv_cstr(&argv[3]) : nullptr;
    if (!name || !*name || !bred_hv_is_action(&argv[1])) {
        snprintf(err, err_cap, "bred/define-command! expects (name procedure-or-string [doc [category [prompts]]])");
        return false;
    }
    if (argc >= 5 && argv[4].kind == KM_HOST_LIST && !bred_hv_is_string_list(&argv[4])) {
        snprintf(err, err_cap, "bred/define-command!: prompts must be a boolean or a list of strings");
        return false;
    }
    bool prompts                    = argc >= 5 && bred_hv_truthy(&argv[4]);
    char labels[BRED_PATH_CAP * 2u] = {};
    if (argc >= 5 && argv[4].kind == KM_HOST_LIST) {
        prompts    = argv[4].as.list.count > 0;
        size_t len = 0;
        for (size_t i = 0; i < argv[4].as.list.count; ++i) {
            const char* label = argv[4].as.list.items[i].as.string;
            if (strchr(label, '|') || len + strlen(label) + 2u > sizeof(labels)) {
                snprintf(err, err_cap, "bred/define-command!: prompts must be short and cannot contain '|'");
                return false;
            }
            len += (size_t)snprintf(labels + len, sizeof(labels) - len, "%s%s", i ? "|" : "", label);
        }
    }
    *out =
        km_host_bool(bred_ext_register_command(ed, name, &argv[1], doc, cat, prompts, labels[0] ? labels : nullptr));
    return true;
}

static void bred_record_push(KmHostValue* rec, const char* field, KmHostValue val) {
    km_host_list_push(rec, km_host_pair_new(km_host_symbol_dup(field), val));
}

/* The declared prompts as a list, or a boolean when there are none or they are not known. */
static KmHostValue bred_prompt_label_list(const BredCommand* cmd) {
    if (!cmd->prompt_labels)
        return km_host_bool(cmd->prompts);
    KmHostValue list = km_host_list_new(1u);
    for (const char* p = cmd->prompt_labels; p;) {
        const char* bar  = strchr(p, '|');
        KmHostValue item = km_host_string_dup(p);
        if (bar && item.as.string)
            item.as.string[bar - p] = '\0';
        km_host_list_push(&list, item);
        p = bar ? bar + 1 : nullptr;
    }
    return list;
}

/* Alist records: ((name . str) (doc . str) (category . str) (keys str ...) (prompts . bool-or-list) (scheme . bool))
 */
static bool
bred_scm_list_commands(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    const BredEditor* ed   = ud;
    KmHostValue       list = km_host_list_new(ed->cmd_count);
    for (size_t i = 0; i < ed->cmd_count; ++i) {
        const BredCommand* cmd  = &ed->cmds[i];
        KmHostValue        keys = km_host_list_new(0u);
        for (size_t b = 0; b < ed->bind_count; ++b) {
            if (strcmp(ed->binds[b].cmd_name, cmd->name) != 0)
                continue;
            char chord[64];
            bred_key_format_chord(ed->binds[b].chord, chord, sizeof(chord));
            km_host_list_push(&keys, km_host_string_dup(chord));
        }
        KmHostValue rec = km_host_list_new(6u);
        bred_record_push(&rec, "name", km_host_string_dup(cmd->name));
        bred_record_push(&rec, "doc", km_host_string_dup(cmd->doc));
        bred_record_push(&rec, "category", km_host_string_dup(cmd->category));
        bred_record_push(&rec, "keys", keys);
        bred_record_push(&rec, "prompts", bred_prompt_label_list(cmd));
        bred_record_push(&rec, "scheme", km_host_bool(cmd->is_scheme));
        km_host_list_push(&list, rec);
    }
    *out = list;
    return true;
}

/* Alist records: ((key . str) (command . str)) */
static bool
bred_scm_list_bindings(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    const BredEditor* ed   = ud;
    KmHostValue       list = km_host_list_new(ed->bind_count);
    for (size_t i = 0; i < ed->bind_count; ++i) {
        char chord[64];
        bred_key_format_chord(ed->binds[i].chord, chord, sizeof(chord));
        KmHostValue rec = km_host_list_new(2u);
        bred_record_push(&rec, "key", km_host_string_dup(chord));
        bred_record_push(&rec, "command", km_host_string_dup(ed->binds[i].cmd_name));
        km_host_list_push(&list, rec);
    }
    *out = list;
    return true;
}

static bool
bred_scm_bind_key(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed   = ud;
    const char* spec = (argc >= 2) ? bred_hv_cstr(&argv[0]) : nullptr;
    const char* cmd  = (argc >= 2) ? bred_hv_cstr(&argv[1]) : nullptr;
    if (!spec || !*spec || !cmd || !*cmd) {
        snprintf(err, err_cap, "bred/bind-key! expects (chord-spec cmd-name)");
        return false;
    }
    bool ok = bred_ext_bind_key(ed, spec, cmd);
    *out    = km_host_bool(ok);
    return true;
}

static bool
bred_scm_bind_cx(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed  = ud;
    const char* key = (argc >= 2) ? bred_hv_cstr(&argv[0]) : nullptr;
    const char* cmd = (argc >= 2) ? bred_hv_cstr(&argv[1]) : nullptr;
    if (!key || !*key || !cmd || !*cmd) {
        snprintf(err, err_cap, "bred/bind-cx! expects (key cmd-name)");
        return false;
    }
    char spec[64];
    snprintf(spec, sizeof(spec), "C-x %.48s", key);
    bool ok = bred_ext_bind_key(ed, spec, cmd);
    *out    = km_host_bool(ok);
    return true;
}

static bool
bred_scm_exec_command(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed  = ud;
    const char* cmd = (argc >= 1) ? bred_hv_cstr(&argv[0]) : nullptr;
    if (!cmd || !*cmd) {
        snprintf(err, err_cap, "bred/exec-command! expects command name");
        return false;
    }
    if (argc >= 2) {
        if (argv[1].kind != KM_HOST_LIST) {
            snprintf(err, err_cap, "bred/exec-command! expects (name [answers]), with answers a list");
            return false;
        }
        const bool ok =
            bred_editor_exec_command_with_answers(ed, cmd, argv[1].as.list.items, argv[1].as.list.count, err, err_cap);
        *out = km_host_bool(ok);
        return ok || !err[0];
    }
    *out = km_host_bool(bred_editor_exec_command(ed, cmd));
    return true;
}

/* Fills `p` from (prompt [candidates] callback) and the #:option value pairs after it. Keywords arrive as strings. */
static bool bred_scm_open_prompt(const char*        who,
                                 BredPromptStyle    style,
                                 bool               has_candidates,
                                 size_t             argc,
                                 const KmHostValue* argv,
                                 KmHostValue*       out,
                                 char*              err,
                                 size_t             err_cap,
                                 BredEditor*        ed) {
    const size_t       fixed    = has_candidates ? 3u : 2u;
    const char*        text     = argc >= fixed ? bred_hv_cstr(&argv[0]) : nullptr;
    const KmHostValue* accept   = argc >= fixed ? &argv[fixed - 1u] : nullptr;
    const KmHostValue* cands    = has_candidates && argc >= fixed ? &argv[1] : nullptr;
    const bool         cands_ok = !cands || cands->kind == KM_HOST_PROC || bred_hv_is_candidate_list(cands);
    if (!text || accept->kind != KM_HOST_PROC || !cands_ok) {
        snprintf(err,
                 err_cap,
                 "%s expects (prompt %sprocedure [#:option value ...])",
                 who,
                 has_candidates ? "list-or-procedure " : "");
        return false;
    }
    const char*        initial = "";
    const char*        history = "minibuffer";
    const KmHostValue* cancel  = nullptr;
    const KmHostValue* keys    = nullptr;
    bool               fuzzy   = false;
    for (size_t i = fixed; i < argc; i += 2u) {
        const char*        key     = bred_hv_cstr(&argv[i]);
        const KmHostValue* val     = i + 1u < argc ? &argv[i + 1u] : nullptr;
        const char*        str     = bred_hv_cstr(val);
        const bool         is_text = style == BRED_PROMPT_TEXT || style == BRED_PROMPT_FILE;
        const bool         unset   = val && val->kind == KM_HOST_BOOL && !val->as.boolean; /* #f keeps the default */
        if (key && is_text && (str || unset) && strcmp(key, "#:initial") == 0) {
            initial = str ? str : initial;
        } else if (key && is_text && (str || unset) && strcmp(key, "#:history") == 0) {
            history = str ? str : history;
        } else if (key && val && (val->kind == KM_HOST_PROC || unset) && strcmp(key, "#:on-cancel") == 0) {
            cancel = unset ? cancel : val;
        } else if (key && cands && cands->kind == KM_HOST_LIST && val && strcmp(key, "#:fuzzy") == 0) {
            fuzzy = bred_hv_truthy(val);
        } else if (key && cands && val && bred_hv_is_chord_list(val) && strcmp(key, "#:keys") == 0) {
            keys = val;
        } else {
            snprintf(err,
                     err_cap,
                     "%s: bad option or value for %.40s (options: %s%s#:on-cancel procedure)",
                     who,
                     key ? key : "argument",
                     is_text ? "#:initial string, #:history symbol, " : "",
                     cands ? "#:fuzzy boolean, #:keys alist, " : "");
            return false;
        }
    }
    if (cands && cands->kind == KM_HOST_LIST && !fuzzy && !bred_hv_is_string_list(cands)) {
        snprintf(err, err_cap, "%s: (label . text) candidates need #:fuzzy #t", who);
        return false;
    }
    BredPrompt p = {.style = style, .fuzzy = fuzzy};
    snprintf(p.text, sizeof(p.text), style == BRED_PROMPT_YES_NO ? "%.115s (y or n) " : "%.127s", text);
    snprintf(p.history, sizeof(p.history), "%.63s", history);
    p.on_accept = km_host_value_clone(accept);
    if (cancel)
        p.on_cancel = km_host_value_clone(cancel);
    if (cands)
        p.candidates = km_host_value_clone(cands);
    if (keys)
        p.keys = km_host_value_clone(keys);
    bred_prompt_open(ed, p, initial);
    *out = km_host_bool(true);
    return true;
}

static bool
bred_scm_read_string(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    return bred_scm_open_prompt("bred/read-string", BRED_PROMPT_TEXT, false, argc, argv, out, err, err_cap, ud);
}

static bool
bred_scm_completing_read(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    return bred_scm_open_prompt("bred/completing-read", BRED_PROMPT_TEXT, true, argc, argv, out, err, err_cap, ud);
}

static bool
bred_scm_read_file_name(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    return bred_scm_open_prompt("bred/read-file-name", BRED_PROMPT_FILE, false, argc, argv, out, err, err_cap, ud);
}

static bool
bred_scm_y_or_n(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    return bred_scm_open_prompt("bred/y-or-n?", BRED_PROMPT_YES_NO, false, argc, argv, out, err, err_cap, ud);
}

static bool
bred_scm_read_char(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    return bred_scm_open_prompt("bred/read-char", BRED_PROMPT_CHAR, false, argc, argv, out, err, err_cap, ud);
}

static bool
bred_scm_load_file(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed   = ud;
    const char* path = (argc >= 1) ? bred_hv_cstr(&argv[0]) : nullptr;
    if (!path || !*path) {
        snprintf(err, err_cap, "bred/load-file expects path string");
        return false;
    }
    bool ok = bred_scheme_load_file(ed, path, err, err_cap);
    *out    = km_host_bool(ok);
    return ok;
}

static bool
bred_scm_load_path(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    const BredEditor* ed   = ud;
    KmHostValue       list = km_host_list_new(ed->load_path_count);
    for (size_t i = 0; i < ed->load_path_count; ++i) {
        km_host_list_push(&list, km_host_string_dup(ed->load_paths[i]));
    }
    *out = list;
    return true;
}

static bool
bred_scm_add_load_path(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed  = ud;
    const char* dir = (argc >= 1) ? bred_hv_cstr(&argv[0]) : nullptr;
    if (!dir || !*dir) {
        snprintf(err, err_cap, "bred/add-load-path! expects directory path");
        return false;
    }
    *out = km_host_bool(bred_add_load_path(ed, dir));
    return true;
}

static bool
bred_scm_reload_init(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    *out = km_host_bool(bred_scheme_reload_init(ud));
    return true;
}

static uint64_t bred_hv_hook_scope(BredEditor* ed, size_t argc, const KmHostValue* argv) {
    return argc >= 3u && bred_hv_truthy(&argv[2]) ? bred_editor_buffer_id(ed, bred_editor_active_buffer_idx(ed)) : 0u;
}

static bool
bred_scm_list_extensions(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    *out = bred_ext_list(ud);
    return true;
}

static bool bred_scm_ext_call(const char* prim,
                              bool (*fn)(BredEditor*, const char*, char*, size_t),
                              size_t             argc,
                              const KmHostValue* argv,
                              KmHostValue*       out,
                              char*              err,
                              size_t             err_cap,
                              void*              ud) {
    const char* name = argc >= 1 ? bred_hv_cstr(&argv[0]) : nullptr;
    if (!name || !*name) {
        snprintf(err, err_cap, "%s expects an extension name", prim);
        return false;
    }
    *out = km_host_bool(true);
    return fn(ud, name, err, err_cap);
}

static bool
bred_scm_load_extension(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    return bred_scm_ext_call("bred/load-extension!", bred_ext_load, argc, argv, out, err, err_cap, ud);
}

static bool bred_scm_reload_extension(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    return bred_scm_ext_call("bred/reload-extension!", bred_ext_reload, argc, argv, out, err, err_cap, ud);
}

static bool bred_scm_unload_extension(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    return bred_scm_ext_call("bred/unload-extension!", bred_ext_unload, argc, argv, out, err, err_cap, ud);
}

static bool
bred_scm_write_extension(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)ud;
    const char* path = argc >= 1 ? bred_hv_cstr(&argv[0]) : nullptr;
    const char* text = argc >= 2 ? bred_hv_cstr(&argv[1]) : nullptr;
    if (!path || !text) {
        snprintf(err, err_cap, "bred/write-extension! expects a path and the file's text");
        return false;
    }
    char name[BRED_NAME_CAP];
    if (!bred_ext_write(path, text, strlen(text), name, sizeof(name), err, err_cap))
        return false;
    *out = km_host_string_dup(name);
    return true;
}

static bool
bred_scm_extension_guide(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    const char* section = argc >= 1 ? bred_hv_cstr(&argv[0]) : nullptr;
    if (argc >= 1 && !section) {
        snprintf(err, err_cap, "bred/extension-guide expects a section title");
        return false;
    }
    char* text = bred_ext_guide(ud, section, err, err_cap);
    if (!text)
        return false;
    *out = km_host_string_take(text);
    return true;
}

static bool
bred_scm_messages(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    int64_t count = BRED_MESSAGES_DEFAULT;
    if (argc >= 1 && (!bred_hv_int(&argv[0], &count) || count < 1)) {
        snprintf(err, err_cap, "bred/messages expects a count of at least 1");
        return false;
    }
    *out = bred_editor_messages(ud, (size_t)count);
    return true;
}

static bool bred_scm_set_extension_auto_reload(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    if (argc < 1) {
        snprintf(err, err_cap, "bred/set-extension-auto-reload! expects #t or #f");
        return false;
    }
    bred_ext_set_auto_reload(ud, bred_hv_truthy(&argv[0]));
    *out = km_host_bool(true);
    return true;
}

static bool
bred_scm_add_hook(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor*  ed   = ud;
    const char*  hstr = (argc >= 2) ? bred_hv_cstr(&argv[0]) : nullptr;
    BredHookKind kind = BRED_HOOK_AFTER_SAVE;
    if (!hstr || !bred_hv_is_action(&argv[1]) || !bred_parse_hook_name(hstr, &kind)) {
        snprintf(err, err_cap, "bred/add-hook! expects (hook-name procedure-or-string [local?])");
        return false;
    }
    *out = km_host_bool(bred_scheme_add_hook(ed, kind, &argv[1], bred_hv_hook_scope(ed, argc, argv)));
    return true;
}

static bool
bred_scm_remove_hook(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor*  ed   = ud;
    const char*  hstr = (argc >= 1) ? bred_hv_cstr(&argv[0]) : nullptr;
    BredHookKind kind = BRED_HOOK_AFTER_SAVE;
    if (!hstr || !bred_parse_hook_name(hstr, &kind)) {
        snprintf(err, err_cap, "bred/remove-hook! expects valid hook-name");
        return false;
    }
    const bool all = argc < 2 || (argv[1].kind == KM_HOST_STRING && !*bred_hv_cstr(&argv[1])) ||
                     (argc >= 3 && !bred_hv_truthy(&argv[1]));
    *out =
        km_host_bool(bred_scheme_remove_hook(ed, kind, all ? nullptr : &argv[1], bred_hv_hook_scope(ed, argc, argv)));
    return true;
}

static bool
bred_scm_run_hooks(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor*  ed   = ud;
    const char*  hstr = (argc >= 1) ? bred_hv_cstr(&argv[0]) : nullptr;
    BredHookKind kind = BRED_HOOK_AFTER_SAVE;
    if (!hstr || !bred_parse_hook_name(hstr, &kind)) {
        snprintf(err, err_cap, "bred/run-hooks! expects valid hook-name");
        return false;
    }
    *out = km_host_int(bred_scheme_run_hooks(ed, kind, bred_editor_active_buffer_idx(ed), argc - 1u, argv + 1));
    return true;
}

static bool bred_scm_set_compile_command(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed  = ud;
    const char* cmd = (argc >= 1) ? bred_hv_cstr(&argv[0]) : nullptr;
    if (!cmd || !*cmd) {
        snprintf(err, err_cap, "bred-set-compile-command! expects non-empty command string");
        return false;
    }
    const char* dir = nullptr;
    if (argc >= 2) {
        if (argv[1].kind == KM_HOST_STRING) {
            dir = bred_hv_cstr(&argv[1]);
        } else if (!(argv[1].kind == KM_HOST_BOOL && !argv[1].as.boolean) && argv[1].kind != KM_HOST_NIL) {
            snprintf(err, err_cap, "bred-set-compile-command! expects optional dir string or #f");
            return false;
        }
    }
    *out = km_host_bool(bred_project_set_compile_command(ed, cmd, dir));
    return true;
}

static bool
bred_scm_compile(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed  = ud;
    const char* cmd = (argc >= 1) ? bred_hv_cstr(&argv[0]) : nullptr;
    if (!cmd || !*cmd) {
        snprintf(err, err_cap, "bred-compile! expects non-empty command string");
        return false;
    }
    const char* dir = nullptr;
    if (argc >= 2) {
        if (argv[1].kind == KM_HOST_STRING) {
            dir = bred_hv_cstr(&argv[1]);
        } else if (!(argv[1].kind == KM_HOST_BOOL && !argv[1].as.boolean) && argv[1].kind != KM_HOST_NIL) {
            snprintf(err, err_cap, "bred-compile! expects optional dir string or #f");
            return false;
        }
    }
    *out = km_host_bool(bred_project_compile_start_ex(ed, cmd, dir, argc < 3u || bred_hv_truthy(&argv[2])));
    return true;
}

static bool
bred_scm_recompile(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    *out = km_host_bool(bred_project_recompile(ud));
    return true;
}

static bool
bred_scm_compile_kill(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    *out = km_host_bool(bred_project_compile_kill(ud));
    return true;
}

static bool
bred_scm_compile_command(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    const BredEditor* ed = ud;
    *out                 = km_host_string_dup(ed ? ed->last_compile_cmd : "");
    return true;
}

static bool
bred_scm_compile_dir(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    const BredEditor* ed = ud;
    *out                 = km_host_string_dup(ed ? ed->last_compile_dir : "");
    return true;
}

static bool
bred_scm_compile_running(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    *out = km_host_bool(bred_project_compile_is_running(ud));
    return true;
}

static bool bred_scm_set_compile_save_all(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed = ud;
    if (argc < 1) {
        snprintf(err, err_cap, "bred-set-compile-save-all! expects boolean flag");
        return false;
    }
    ed->compile_save_all = bred_hv_truthy(&argv[0]);
    *out                 = km_host_bool(true);
    return true;
}

static bool
bred_scm_load_font(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed = ud;
    if (!ed || !ed->engine || argc < 1 || argv[0].kind != KM_HOST_STRING || !argv[0].as.string ||
        !argv[0].as.string[0]) {
        snprintf(err, err_cap, "bred/load-font! expects non-empty path string");
        return false;
    }
    float size = ed->base_font_size > 1.0f ? ed->base_font_size : 16.0f;
    if (argc >= 2) {
        if (argv[1].kind == KM_HOST_INT)
            size = (float)argv[1].as.integer;
        else if (argv[1].kind == KM_HOST_FLOAT)
            size = (float)argv[1].as.floating;
        else {
            snprintf(err, err_cap, "bred/load-font! expects numeric optional size");
            return false;
        }
    }
    bool ok = bred_editor_load_font(ed, ed->engine, argv[0].as.string, size);
    if (ok)
        km_font_attach_default_fallbacks(&ed->engine->fonts, ed->font_id, argv[0].as.string);
    *out = km_host_bool(ok);
    return true;
}

static bool bred_scm_add_fallback_font(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed = ud;
    if (!ed || !ed->engine || argc < 1 || argv[0].kind != KM_HOST_STRING || !argv[0].as.string ||
        !argv[0].as.string[0]) {
        snprintf(err, err_cap, "bred/add-fallback-font! expects non-empty path string");
        return false;
    }
    if (ed->font_id == 0u) {
        *out = km_host_bool(false);
        return true;
    }
    *out = km_host_bool(km_font_add_fallback_file(&ed->engine->fonts, ed->font_id, argv[0].as.string));
    return true;
}

static bool
bred_scm_bagit_status(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)err;
    (void)err_cap;
    BredEditor* ed  = ud;
    const char* dir = (argc >= 1u) ? bred_hv_cstr(&argv[0]) : nullptr;
    *out            = km_host_bool(bred_bagit_status(ed, (dir && dir[0]) ? dir : nullptr));
    return true;
}

static bool
bred_scm_bagit_refresh(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    BredEditor* ed = ud;
    *out           = km_host_bool(bred_bagit_refresh(ed));
    return true;
}

static bool
bred_scm_bagit_repo_root(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    BredEditor* ed = ud;
    *out           = km_host_string_dup((ed && ed->bagit) ? ed->bagit->repo_root : "");
    return true;
}

static bool
bred_scm_bagit_branch(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    BredEditor* ed = ud;
    *out           = km_host_string_dup((ed && ed->bagit) ? ed->bagit->head_branch : "");
    return true;
}

static bool
bred_scm_bagit_stage_all(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    BredEditor* ed = ud;
    *out           = km_host_bool(bred_bagit_stage_all(ed));
    return true;
}

static bool bred_scm_bagit_unstage_all(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    BredEditor* ed = ud;
    *out           = km_host_bool(bred_bagit_unstage_all(ed));
    return true;
}

static bool
bred_scm_bagit_running(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    BredEditor* ed = ud;
    *out           = km_host_bool(bred_bagit_is_running(ed));
    return true;
}

static bool
bred_scm_bible_open(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)err;
    (void)err_cap;
    BredEditor* ed = ud;
    const char* id = (argc >= 1u) ? bred_hv_cstr(&argv[0]) : "bsb";
    *out           = km_host_bool(bred_bible_open(ed, (id && id[0]) ? id : "bsb"));
    return true;
}

static bool
bred_scm_bible_goto(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed  = ud;
    const char* ref = (argc >= 1u) ? bred_hv_cstr(&argv[0]) : nullptr;
    if (!ref || !ref[0]) {
        snprintf(err, err_cap, "bred/bible-goto! expects non-empty reference string");
        return false;
    }
    *out = km_host_bool(bred_bible_goto(ed, ref));
    return true;
}

static bool bred_scm_bible_translation(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed = ud;
    const char* id = (argc >= 1u) ? bred_hv_cstr(&argv[0]) : nullptr;
    if (!id || !id[0]) {
        snprintf(err, err_cap, "bred/bible-translation! expects translation id string");
        return false;
    }
    *out = km_host_bool(bred_bible_switch_translation(ed, id));
    return true;
}

static bool bred_scm_bible_add_translation(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed = ud;
    const char* id = (argc >= 1u) ? bred_hv_cstr(&argv[0]) : nullptr;
    if (!id || !id[0]) {
        snprintf(err, err_cap, "bred/bible-add-translation! expects translation id string");
        return false;
    }
    *out = km_host_bool(bred_bible_add_translation(ed, id));
    return true;
}

static bool
bred_scm_bible_link(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)err;
    (void)err_cap;
    BredEditor* ed  = ud;
    const char* grp = (argc >= 1u) ? bred_hv_cstr(&argv[0]) : "A";
    if (!grp || !grp[0] || strcmp(grp, "unlinked") == 0 || strcmp(grp, "Unlinked") == 0 || strcmp(grp, "0") == 0) {
        *out = km_host_bool(bred_bible_unlink(ed));
        return true;
    }
    char c = (char)toupper((unsigned char)grp[0]);
    if (c < 'A' || c > 'Z') {
        *out = km_host_bool(false);
        return true;
    }
    *out = km_host_bool(bred_bible_set_link_group(ed, (uint8_t)(c - 'A' + 1)));
    return true;
}

static bool
bred_scm_bible_unlink(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    BredEditor* ed = ud;
    *out           = km_host_bool(bred_bible_unlink(ed));
    return true;
}

static bool
bred_scm_bible_download(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed = ud;
    const char* id = (argc >= 1u) ? bred_hv_cstr(&argv[0]) : nullptr;
    if (!id || !id[0]) {
        snprintf(err, err_cap, "bred/bible-download! expects translation id string");
        return false;
    }
    *out = km_host_bool(bred_bible_prompt_download(ed, id, false));
    return true;
}

static bool bred_scm_bible_load_local(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed   = ud;
    const char* id   = (argc >= 1u) ? bred_hv_cstr(&argv[0]) : nullptr;
    const char* path = (argc >= 2u) ? bred_hv_cstr(&argv[1]) : nullptr;
    const char* name = (argc >= 3u) ? bred_hv_cstr(&argv[2]) : id;
    if (!id || !id[0] || !path || !path[0]) {
        snprintf(err, err_cap, "bred/bible-load-local! expects id and path strings");
        return false;
    }
    *out = km_host_bool(bred_bible_load_local(ed, id, path, name));
    return true;
}

static bool
bred_scm_bible_search(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed = ud;
    const char* q  = (argc >= 1u) ? bred_hv_cstr(&argv[0]) : nullptr;
    if (!q || !q[0]) {
        snprintf(err, err_cap, "bred/bible-search expects non-empty query string");
        return false;
    }
    *out = km_host_bool(bred_bible_search(ed, q));
    return true;
}

static bool
bred_scm_bible_state(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    BredEditor* ed       = ud;
    char        buf[128] = "";
    if (!bred_bible_format_state(ed, buf, sizeof(buf))) {
        *out = km_host_bool(false);
        return true;
    }
    *out = km_host_string_dup(buf);
    return true;
}

/* Appends the names in `files` and frees them. */
static KmHostValue bred_scm_take_names(char** files, size_t count) {
    KmHostValue list = km_host_list_new(count);
    for (size_t i = 0; i < count; ++i)
        km_host_list_push(&list, km_host_string_dup(files[i]));
    bred_project_files_free(files, count);
    return list;
}

static bool
bred_scm_project_files(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    char        root[BRED_PATH_CAP] = {};
    const char* dir                 = argc >= 1u ? bred_hv_cstr(&argv[0]) : nullptr;
    char**      files               = nullptr;
    size_t      count               = 0u;
    if (argc >= 1u && !dir) {
        snprintf(err, err_cap, "bred/project-files expects ([directory])");
        return false;
    }
    if (!dir && bred_project_detect_root(ud, root, sizeof(root)))
        dir = root;
    if (dir)
        (void)bred_project_collect_files(dir, &files, &count, 0u);
    *out = bred_scm_take_names(files, count);
    return true;
}

static bool
bred_scm_directory_files(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)ud;
    const char* dir = argc == 1u ? bred_hv_cstr(&argv[0]) : nullptr;
    if (!dir) {
        snprintf(err, err_cap, "bred/directory-files expects directory path");
        return false;
    }
    DIR* d = opendir(dir);
    *out   = d ? km_host_list_new(0u) : km_host_bool(false);
    for (const struct dirent* ent = d ? readdir(d) : nullptr; ent; ent = readdir(d)) {
        if (strcmp(ent->d_name, ".") != 0 && strcmp(ent->d_name, "..") != 0)
            km_host_list_push(out, km_host_string_dup(ent->d_name));
    }
    if (d)
        closedir(d);
    return true;
}

static bool bred_scm_expand_file_name(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)ud;
    const char* path                  = argc >= 1u ? bred_hv_cstr(&argv[0]) : nullptr;
    const char* dir                   = argc >= 2u ? bred_hv_cstr(&argv[1]) : nullptr;
    char        joined[BRED_PATH_CAP] = {};
    char        full[BRED_PATH_CAP]   = {};
    if (!path || (argc >= 2u && !dir)) {
        snprintf(err, err_cap, "bred/expand-file-name expects (path [directory])");
        return false;
    }
    if (dir && path[0] != '/' && path[0] != '~')
        path = bred_project_path_join(dir, path, joined, sizeof(joined)) ? joined : "";
    if (!*path || !bred_project_normalize_path(path, full, sizeof(full))) {
        snprintf(err, err_cap, "bred/expand-file-name: path is empty or too long");
        return false;
    }
    *out = km_host_string_dup(full);
    return true;
}

static bool bred_scm_jump_to_location(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    const char* text = argc >= 1u ? bred_hv_cstr(&argv[0]) : nullptr;
    const char* dir  = argc >= 2u ? bred_hv_cstr(&argv[1]) : nullptr;
    if (!text || (argc >= 2u && !dir)) {
        snprintf(err, err_cap, "bred/jump-to-location! expects (text [directory])");
        return false;
    }
    *out = km_host_bool(bred_project_jump_loc_text(ud, text, dir));
    return true;
}

static bool
bred_scm_project_root(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    const BredEditor* ed                  = ud;
    char              root[BRED_PATH_CAP] = {};
    if (bred_project_detect_root(ed, root, sizeof(root))) {
        *out = km_host_string_dup(root);
    } else {
        *out = km_host_string_dup("");
    }
    return true;
}

static bool bred_scm_project_transient_dir(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    const BredEditor* ed = ud;
    *out                 = km_host_string_dup(ed ? ed->transient_project_dir : "");
    return true;
}

static bool bred_scm_project_set_transient_dir(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredEditor* ed = ud;
    if (argc < 1) {
        snprintf(err, err_cap, "bred-project-set-transient-dir! expects dir string or #f");
        return false;
    }
    if ((argv[0].kind == KM_HOST_BOOL && !argv[0].as.boolean) || argv[0].kind == KM_HOST_NIL) {
        bred_project_clear_transient_dir(ed);
        *out = km_host_bool(true);
        return true;
    }
    const char* dir = bred_hv_cstr(&argv[0]);
    if (!dir) {
        snprintf(err, err_cap, "bred-project-set-transient-dir! expects dir string or #f");
        return false;
    }
    *out = km_host_bool(bred_project_set_transient_dir(ed, dir));
    return true;
}

static bool bred_scm_project_clear_transient_dir(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    bred_project_clear_transient_dir(ud);
    *out = km_host_bool(true);
    return true;
}

static bool bred_host_alloc_dispatch(
    const char* cmd, const char* arg, char** out_owned, char* err_buf, size_t err_cap, void* userdata) {
    BredEditor* ed = userdata;
    if (!ed || !cmd || !out_owned)
        return false;
    *out_owned = nullptr;
    bred_editor_sync_buf_from_pane(ed);
    BredBuffer* buf     = bred_editor_active_buffer(ed);
    BredPane*   ap      = bred_editor_active_pane(ed);
    size_t      buf_idx = ap ? ap->buffer_idx : 0;

    if (strcmp(cmd, "insert") == 0) {
        if (!buf)
            return false;
        if (buf->read_only) {
            snprintf(err_buf, err_cap, "buffer is read-only");
            return false;
        }
        size_t blines = buf->line_count;
        size_t bline  = buf->cursor_line;
        size_t bcol   = buf->cursor_col;
        size_t bllen  = buf->lines[bline].len;
        bred_buffer_insert_text(buf, arg, strlen(arg), true);
        bred_editor_sync_pane_from_buf(ed);
        bred_editor_adjust_other_panes(ed, buf_idx, blines, bline, bcol, bllen);
        *out_owned = bred_scm_strdup("ok");
        return true;
    }
    if (strcmp(cmd, "message") == 0) {
        snprintf(ed->echo, sizeof(ed->echo), "%.240s", arg);
        bred_editor_log(ed, ed->echo);
        *out_owned = bred_scm_strdup(ed->echo);
        return true;
    }
    if (strcmp(cmd, "buffer-text") == 0) {
        if (!buf)
            return false;
        char* txt  = bred_buffer_to_string(buf, nullptr);
        *out_owned = txt ? txt : bred_scm_strdup("");
        return true;
    }
    if (strcmp(cmd, "current-line") == 0) {
        if (!buf || buf->line_count == 0)
            return false;
        *out_owned = bred_scm_strdup(buf->lines[buf->cursor_line].text);
        return true;
    }
    if (strcmp(cmd, "buffer-name") == 0) {
        *out_owned = bred_scm_strdup(buf ? buf->name : "");
        return true;
    }
    if (strcmp(cmd, "point-line") == 0) {
        char num[32];
        snprintf(num, sizeof(num), "%zu", buf ? (buf->cursor_line + 1u) : 1u);
        *out_owned = bred_scm_strdup(num);
        return true;
    }
    if (strcmp(cmd, "point-col") == 0) {
        char num[32];
        snprintf(num, sizeof(num), "%zu", buf ? buf->cursor_col : 0u);
        *out_owned = bred_scm_strdup(num);
        return true;
    }
    if (strcmp(cmd, "line-count") == 0) {
        char num[32];
        snprintf(num, sizeof(num), "%zu", buf ? buf->line_count : 0u);
        *out_owned = bred_scm_strdup(num);
        return true;
    }
    if (strcmp(cmd, "goto-line") == 0) {
        if (!buf || buf->line_count == 0)
            return false;
        size_t target = (size_t)strtoul(arg, nullptr, 10);
        if (target > 0)
            target--;
        if (target >= buf->line_count)
            target = buf->line_count - 1u;
        buf->cursor_line = target;
        buf->cursor_col  = 0;
        buf->goal_col    = 0;
        bred_editor_sync_pane_from_buf(ed);
        char num[32];
        snprintf(num, sizeof(num), "%zu", target + 1u);
        *out_owned = bred_scm_strdup(num);
        return true;
    }
    if (strcmp(cmd, "split") == 0) {
        if (strcmp(arg, "horizontal") == 0 || strcmp(arg, "right") == 0)
            bred_editor_split_window(ed, BRED_SPLIT_RIGHT);
        else if (strcmp(arg, "vertical") == 0 || strcmp(arg, "below") == 0)
            bred_editor_split_window(ed, BRED_SPLIT_BELOW);
        else
            bred_editor_delete_other_windows(ed);
        *out_owned = bred_scm_strdup("ok");
        return true;
    }
    if (strcmp(cmd, "theme-toggle") == 0) {
        ed->dark_theme = !ed->dark_theme;
        *out_owned     = bred_scm_strdup(ed->dark_theme ? "dark" : "light");
        return true;
    }
    if (strcmp(cmd, "register-command") == 0) {
        const char* sep = strchr(arg, ':');
        if (!sep || sep == arg) {
            snprintf(err_buf, err_cap, "register-command expects name:expr");
            return false;
        }
        size_t nlen = (size_t)(sep - arg);
        char   cname[64];
        if (nlen >= sizeof(cname))
            nlen = sizeof(cname) - 1u;
        memcpy(cname, arg, nlen);
        cname[nlen]        = '\0';
        const char* rest   = sep + 1;
        const char* doc    = strchr(rest, '\x1f');
        KmHostValue action = km_host_string_dup(rest);
        if (doc && action.as.string)
            action.as.string[doc - rest] = '\0';
        bred_ext_register_command(ed, cname, &action, doc ? doc + 1 : nullptr, nullptr, false, nullptr);
        km_host_value_free(&action);
        *out_owned = bred_scm_strdup("ok");
        return true;
    }
    if (strcmp(cmd, "bind-cx") == 0) {
        const char* sep = strchr(arg, ':');
        if (!sep || sep == arg) {
            snprintf(err_buf, err_cap, "bind-cx expects key:command");
            return false;
        }
        char spec[16];
        snprintf(spec, sizeof(spec), "C-x %c", (unsigned char)arg[0]);
        bred_ext_bind_key(ed, spec, sep + 1);
        *out_owned = bred_scm_strdup("ok");
        return true;
    }
    snprintf(err_buf, err_cap, "unknown host command: %.64s", cmd);
    return false;
}

void bred_scheme_attach(BredEditor* ed) {
    if (!ed || !ed->scheme)
        return;
    km_cartridge_set_host_dispatch_alloc(ed->scheme, bred_host_alloc_dispatch, ed);

    struct Reg {
        const char*    name;
        KmHostNativeFn fn;
    };
    static const struct Reg NATIVES[] = {
        {"bred/insert!", bred_scm_insert},
        {"bred/message!", bred_scm_message},
        {"bred/bell!", bred_scm_bell},
        {"bred/show-help!", bred_scm_show_help},
        {"bred/last-command", bred_scm_last_command},
        {"bred/buffer-text", bred_scm_buffer_text},
        {"bred/range-text", bred_scm_range_text},
        {"bred/replace-range!", bred_scm_replace_range},
        {"bred/append-to-buffer!", bred_scm_append_to_buffer},
        {"bred/set-buffer-text!", bred_scm_set_buffer_text},
        {"bred/mark-clean!", bred_scm_mark_clean},
        {"bred/current-line", bred_scm_current_line},
        {"bred/buffer-name", bred_scm_buffer_name},
        {"bred/buffer-path", bred_scm_buffer_path},
        {"bred/buffer-mode", bred_scm_buffer_mode},
        {"bred/buffer-language", bred_scm_buffer_language},
        {"bred/file-language", bred_scm_file_language},
        {"bred/buffer-special?", bred_scm_buffer_special},
        {"bred/buffer-read-only?", bred_scm_buffer_read_only},
        {"bred/set-buffer-mode!", bred_scm_set_buffer_mode},
        {"bred/define-mode!", bred_scm_define_mode},
        {"bred/define-minor-mode!", bred_scm_define_minor_mode},
        {"bred/define-highlighter!", bred_scm_define_highlighter},
        {"bred/toggle-minor-mode!", bred_scm_toggle_minor_mode},
        {"bred/buffer-minor-modes", bred_scm_buffer_minor_modes},
        {"bred/mode-comment-prefix", bred_scm_mode_comment_prefix},
        {"bred/create-special-buffer!", bred_scm_create_special_buffer},
        {"bred/revert-buffer!", bred_scm_revert_buffer},
        {"bred/buffer-local-ref", bred_scm_buffer_local_ref},
        {"bred/buffer-local-set!", bred_scm_buffer_local_set},
        {"bred/make-keymap", bred_scm_make_keymap},
        {"bred/keymap-set!", bred_scm_keymap_set},
        {"bred/point-line", bred_scm_point_line},
        {"bred/point-col", bred_scm_point_col},
        {"bred/line-count", bred_scm_line_count},
        {"bred/goto-line!", bred_scm_goto_line},
        {"bred/set-point!", bred_scm_set_point},
        {"bred/move-eol!", bred_scm_move_eol},
        {"bred/region-active?", bred_scm_region_active},
        {"bred/region-text", bred_scm_region_text},
        {"bred/region-bounds", bred_scm_region_bounds},
        {"bred/replace-region!", bred_scm_replace_region},
        {"bred/delete-region!", bred_scm_delete_region},
        {"bred/set-mark!", bred_scm_set_mark},
        {"bred/buffer-list", bred_scm_buffer_list},
        {"bred/switch-buffer!", bred_scm_switch_buffer},
        {"bred/create-buffer!", bred_scm_create_buffer},
        {"bred/kill-buffer!", bred_scm_kill_buffer},
        {"bred/next-tab!", bred_scm_next_tab},
        {"bred/previous-tab!", bred_scm_previous_tab},
        {"bred/close-tab!", bred_scm_close_tab},
        {"bred/find-file!", bred_scm_find_file},
        {"bred/save-buffer!", bred_scm_save_buffer},
        {"bred/split!", bred_scm_split},
        {"bred/window-list", bred_scm_window_list},
        {"bred/selected-window", bred_scm_selected_window},
        {"bred/select-window!", bred_scm_select_window},
        {"bred/window-buffer", bred_scm_window_buffer},
        {"bred/set-window-buffer!", bred_scm_set_window_buffer},
        {"bred/delete-window!", bred_scm_delete_window},
        {"bred/delete-other-windows!", bred_scm_delete_other_windows},
        {"bred/window-size", bred_scm_window_size},
        {"bred/display-buffer", bred_scm_display_buffer},
        {"bred/popup", bred_scm_popup},
        {"bred/set-mode-line!", bred_scm_set_mode_line},
        {"bred/set-header-line!", bred_scm_set_header_line},
        {"bred/add-button!", bred_scm_add_button},
        {"bred/put-text-property!", bred_scm_put_text_property},
        {"bred/get-text-property", bred_scm_get_text_property},
        {"bred/remove-text-properties!", bred_scm_remove_text_properties},
        {"bred/make-overlay!", bred_scm_make_overlay},
        {"bred/delete-overlay!", bred_scm_delete_overlay},
        {"bred/clear-overlays!", bred_scm_clear_overlays},
        {"bred/define-face!", bred_scm_define_face},
        {"bred/set-theme-face!", bred_scm_set_theme_face},
        {"bred/theme-toggle!", bred_scm_theme_toggle},
        {"bred/set-theme-color!", bred_scm_set_theme_color},
        {"bred/reset-theme-colors!", bred_scm_reset_theme_colors},
        {"bred/define-command!", bred_scm_define_command},
        {"bred/list-commands", bred_scm_list_commands},
        {"bred/list-bindings", bred_scm_list_bindings},
        {"bred/bind-key!", bred_scm_bind_key},
        {"bred/bind-cx!", bred_scm_bind_cx},
        {"bred/exec-command!", bred_scm_exec_command},
        {"bred/read-string", bred_scm_read_string},
        {"bred/completing-read", bred_scm_completing_read},
        {"bred/read-file-name", bred_scm_read_file_name},
        {"bred/y-or-n?", bred_scm_y_or_n},
        {"bred/read-char", bred_scm_read_char},
        {"bred/load-file", bred_scm_load_file},
        {"bred/load-path", bred_scm_load_path},
        {"bred/add-load-path!", bred_scm_add_load_path},
        {"bred/reload-init!", bred_scm_reload_init},
        {"bred/list-extensions", bred_scm_list_extensions},
        {"bred/load-extension!", bred_scm_load_extension},
        {"bred/reload-extension!", bred_scm_reload_extension},
        {"bred/unload-extension!", bred_scm_unload_extension},
        {"bred/set-extension-auto-reload!", bred_scm_set_extension_auto_reload},
        {"bred/write-extension!", bred_scm_write_extension},
        {"bred/extension-guide", bred_scm_extension_guide},
        {"bred/messages", bred_scm_messages},
        {"bred/add-hook!", bred_scm_add_hook},
        {"bred/remove-hook!", bred_scm_remove_hook},
        {"bred/run-hooks!", bred_scm_run_hooks},
        {"bred/run-at-time", bred_scm_run_at_time},
        {"bred/run-with-idle-timer", bred_scm_run_with_idle_timer},
        {"bred/cancel-timer!", bred_scm_cancel_timer},
        {"bred-set-compile-command!", bred_scm_set_compile_command},
        {"bred/set-compile-command!", bred_scm_set_compile_command},
        {"bred-compile!", bred_scm_compile},
        {"bred/compile!", bred_scm_compile},
        {"bred-recompile!", bred_scm_recompile},
        {"bred/recompile!", bred_scm_recompile},
        {"bred-compile-kill!", bred_scm_compile_kill},
        {"bred/compile-kill!", bred_scm_compile_kill},
        {"bred-compile-command", bred_scm_compile_command},
        {"bred/compile-command", bred_scm_compile_command},
        {"bred-compile-dir", bred_scm_compile_dir},
        {"bred/compile-dir", bred_scm_compile_dir},
        {"bred-compile-running?", bred_scm_compile_running},
        {"bred/compile-running?", bred_scm_compile_running},
        {"bred-set-compile-save-all!", bred_scm_set_compile_save_all},
        {"bred/set-compile-save-all!", bred_scm_set_compile_save_all},
        {"bred-load-font!", bred_scm_load_font},
        {"bred/load-font!", bred_scm_load_font},
        {"bred-add-fallback-font!", bred_scm_add_fallback_font},
        {"bred/add-fallback-font!", bred_scm_add_fallback_font},
        {"bred-bagit-status!", bred_scm_bagit_status},
        {"bred/bagit-status!", bred_scm_bagit_status},
        {"bred-bagit-refresh!", bred_scm_bagit_refresh},
        {"bred/bagit-refresh!", bred_scm_bagit_refresh},
        {"bred-bagit-repo-root", bred_scm_bagit_repo_root},
        {"bred/bagit-repo-root", bred_scm_bagit_repo_root},
        {"bred-bagit-branch", bred_scm_bagit_branch},
        {"bred/bagit-branch", bred_scm_bagit_branch},
        {"bred-bagit-stage-all!", bred_scm_bagit_stage_all},
        {"bred/bagit-stage-all!", bred_scm_bagit_stage_all},
        {"bred-bagit-unstage-all!", bred_scm_bagit_unstage_all},
        {"bred/bagit-unstage-all!", bred_scm_bagit_unstage_all},
        {"bred-bagit-running?", bred_scm_bagit_running},
        {"bred/bagit-running?", bred_scm_bagit_running},
        {"bred-bible!", bred_scm_bible_open},
        {"bred/bible!", bred_scm_bible_open},
        {"bred-bible-goto!", bred_scm_bible_goto},
        {"bred/bible-goto!", bred_scm_bible_goto},
        {"bred-bible-translation!", bred_scm_bible_translation},
        {"bred/bible-translation!", bred_scm_bible_translation},
        {"bred-bible-add-translation!", bred_scm_bible_add_translation},
        {"bred/bible-add-translation!", bred_scm_bible_add_translation},
        {"bred-bible-link!", bred_scm_bible_link},
        {"bred/bible-link!", bred_scm_bible_link},
        {"bred-bible-unlink!", bred_scm_bible_unlink},
        {"bred/bible-unlink!", bred_scm_bible_unlink},
        {"bred-bible-download!", bred_scm_bible_download},
        {"bred/bible-download!", bred_scm_bible_download},
        {"bred-bible-load-local!", bred_scm_bible_load_local},
        {"bred/bible-load-local!", bred_scm_bible_load_local},
        {"bred-bible-search", bred_scm_bible_search},
        {"bred/bible-search", bred_scm_bible_search},
        {"bred-bible-state", bred_scm_bible_state},
        {"bred/bible-state", bred_scm_bible_state},
        {"bred-project-root", bred_scm_project_root},
        {"bred/project-root", bred_scm_project_root},
        {"bred/project-files", bred_scm_project_files},
        {"bred/directory-files", bred_scm_directory_files},
        {"bred/expand-file-name", bred_scm_expand_file_name},
        {"bred/jump-to-location!", bred_scm_jump_to_location},
        {"bred-project-transient-dir", bred_scm_project_transient_dir},
        {"bred/project-transient-dir", bred_scm_project_transient_dir},
        {"bred-project-set-transient-dir!", bred_scm_project_set_transient_dir},
        {"bred/project-set-transient-dir!", bred_scm_project_set_transient_dir},
        {"bred-project-clear-transient-dir!", bred_scm_project_clear_transient_dir},
        {"bred/project-clear-transient-dir!", bred_scm_project_clear_transient_dir},
        {"bred/process-run", bred_scm_process_run},
        {"bred/process-start", bred_scm_process_start},
        {"bred/http-start", bred_scm_http_start},
        {"bred/process-send!", bred_scm_process_send},
        {"bred/process-close-stdin!", bred_scm_process_close_stdin},
        {"bred/process-kill!", bred_scm_process_kill},
        {"bred/process-interrupt!", bred_scm_process_interrupt},
        {"bred/process-alive?", bred_scm_process_alive},
        {"bred/process-list", bred_scm_process_list},
    };
    KmHostNativeEntry lib_entries[sizeof(NATIVES) / sizeof(NATIVES[0])] = {};
    for (size_t i = 0; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        km_cartridge_define_native(ed->scheme, NATIVES[i].name, NATIVES[i].fn, ed);
        lib_entries[i] = (KmHostNativeEntry){
            .name     = NATIVES[i].name,
            .fn       = NATIVES[i].fn,
            .userdata = ed,
        };
    }
    const char* core_parts[2] = {"bred", "core"};
    km_cartridge_register_library(
        ed->scheme, core_parts, 2u, lib_entries, sizeof(lib_entries) / sizeof(lib_entries[0]));
    (void)km_cartridge_keep_native_args(ed->scheme, "bred/buffer-local-ref", 1u);
    (void)km_cartridge_keep_native_args(ed->scheme, "bred/buffer-local-set!", 1u);
    (void)km_cartridge_keep_native_args(ed->scheme, "bred/put-text-property!", 5u);
    (void)km_cartridge_keep_native_args(ed->scheme, "bred/get-text-property", 3u);
    bred_dbg_scheme_attach(ed);
    bred_scheme_register_summa_libs(ed);
}

void bred_scheme_free(BredEditor* ed) {
    if (!ed)
        return;
    if (ed->scheme)
        bred_scheme_shutdown_summa_libs();
    for (size_t i = 0; i < ed->load_path_count; ++i)
        free(ed->load_paths[i]);
    free(ed->load_paths);
    ed->load_paths      = nullptr;
    ed->load_path_count = 0;
    ed->load_path_cap   = 0;

    for (size_t h = 0; h < BRED_HOOK_COUNT; ++h) {
        for (size_t i = 0; i < ed->hooks[h].count; ++i)
            km_host_value_free(&ed->hooks[h].items[i].action);
        free(ed->hooks[h].items);
        ed->hooks[h].items = nullptr;
        ed->hooks[h].count = 0;
        ed->hooks[h].cap   = 0;
    }

    for (size_t i = 0; i < ed->repl_history.count; ++i) {
        free(ed->repl_history.items[i]);
        ed->repl_history.items[i] = nullptr;
    }
    ed->repl_history.count = 0;
}

static void bred_repl_history_push(BredEditor* ed, const char* entry) {
    if (!ed || !entry || !*entry)
        return;
    BredMiniHistory* h = &ed->repl_history;
    if (h->count > 0 && strcmp(h->items[h->count - 1u], entry) == 0)
        return;
    if (h->count == BRED_MINI_HISTORY_CAP) {
        free(h->items[0]);
        memmove(&h->items[0], &h->items[1], (BRED_MINI_HISTORY_CAP - 1u) * sizeof(char*));
        h->count--;
    }
    char* copy = bred_scm_strdup(entry);
    if (copy)
        h->items[h->count++] = copy;
}

static void bred_repl_replace_input(BredEditor* ed, BredBuffer* buf, const char* text) {
    size_t last_line = buf->line_count > 0 ? buf->line_count - 1u : 0u;
    size_t last_col  = buf->line_count > 0 ? buf->lines[last_line].len : 0u;
    bred_buffer_replace_range(
        buf, buf->repl_prompt_line, buf->repl_prompt_col, last_line, last_col, text, strlen(text), false);
    bred_buffer_move_eob(buf);
    buf->dirty = false;
    bred_editor_sync_pane_from_buf(ed);
}

static void bred_repl_history_step(BredEditor* ed, BredBuffer* buf, int dir) {
    const BredMiniHistory* h = &ed->repl_history;
    if (h->count == 0)
        return;
    if (dir < 0) {
        if (ed->repl_hist_pos == -1) {
            size_t ll  = buf->line_count > 0 ? buf->line_count - 1u : 0u;
            size_t lc  = buf->line_count > 0 ? buf->lines[ll].len : 0u;
            char*  cur = bred_buffer_get_range(buf, buf->repl_prompt_line, buf->repl_prompt_col, ll, lc, nullptr);
            snprintf(ed->repl_hist_draft, sizeof(ed->repl_hist_draft), "%.511s", cur ? cur : "");
            free(cur);
            ed->repl_hist_pos = (int)h->count - 1;
        } else if (ed->repl_hist_pos > 0) {
            ed->repl_hist_pos--;
        }
        bred_repl_replace_input(ed, buf, h->items[ed->repl_hist_pos]);
    } else if (dir > 0 && ed->repl_hist_pos >= 0) {
        if ((size_t)(ed->repl_hist_pos + 1) < h->count) {
            ed->repl_hist_pos++;
            bred_repl_replace_input(ed, buf, h->items[ed->repl_hist_pos]);
        } else {
            ed->repl_hist_pos = -1;
            bred_repl_replace_input(ed, buf, ed->repl_hist_draft);
        }
    }
}

static bool bred_repl_open_named(BredEditor* ed, const char* buf_name) {
    if (!ed || !buf_name || !*buf_name)
        return false;
    size_t idx = bred_editor_find_or_create_buffer(ed, buf_name);
    if (idx == BRED_INVALID_IDX)
        return false;
    BredBuffer* buf = &ed->buffers[idx];
    buf->mode       = BRED_MODE_SCHEME;
    buf->is_repl    = true;
    buf->read_only  = false;
    if (buf->line_count == 1 && buf->lines[0].len == 0) {
        char intro[160];
        snprintf(intro,
                 sizeof(intro),
                 "; %s - Interactive summa/scheme REPL (RET eval, M-p/M-n history)\nbred> ",
                 buf_name);
        bred_buffer_set_text(buf, intro);
        buf->repl_prompt_line = 1;
        buf->repl_prompt_col  = 6;
    }
    bred_buffer_move_eob(buf);
    buf->dirty          = false;
    buf->saved_revision = buf->revision;
    ed->repl_hist_pos   = -1;
    bred_editor_switch_to_buffer_idx(ed, idx);
    bred_editor_sync_pane_from_buf(ed);
    snprintf(ed->echo, sizeof(ed->echo), "Scheme REPL ready (%.64s)", buf_name);
    return true;
}

bool bred_repl_open(BredEditor* ed) {
    return bred_repl_open_named(ed, "*repl*");
}

bool bred_scheme_repl_open(BredEditor* ed) {
    return bred_repl_open_named(ed, "*scheme-repl*");
}

static bool bred_pos_before_prompt(const BredBuffer* buf, bool inclusive) {
    if (buf->cursor_line < buf->repl_prompt_line)
        return true;
    if (buf->cursor_line > buf->repl_prompt_line)
        return false;
    return inclusive ? (buf->cursor_col <= buf->repl_prompt_col) : (buf->cursor_col < buf->repl_prompt_col);
}

bool bred_repl_handle_key(BredEditor* ed, const KmInputState* input) {
    if (!ed || !input)
        return false;
    bred_editor_sync_buf_from_pane(ed);
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!buf || !buf->is_repl)
        return false;

    bool ctrl = (input->mods & KM_MOD_CTRL) != 0;
    bool alt  = (input->mods & KM_MOD_ALT) != 0;
    bool gui  = (input->mods & KM_MOD_GUI) != 0;

    if (alt && input->keys_pressed['p']) {
        bred_repl_history_step(ed, buf, -1);
        return true;
    }
    if (alt && input->keys_pressed['n']) {
        bred_repl_history_step(ed, buf, 1);
        return true;
    }
    if (ctrl && input->keys_pressed['a'] && buf->cursor_line == buf->repl_prompt_line) {
        buf->cursor_col = buf->repl_prompt_col;
        buf->goal_col   = buf->cursor_col;
        bred_editor_sync_pane_from_buf(ed);
        return true;
    }
    if (input->keys_pressed[KM_KEY_BACKSPACE] && bred_pos_before_prompt(buf, true)) {
        return true;
    }
    if ((input->keys_pressed[KM_KEY_DELETE] || (ctrl && input->keys_pressed['d'])) &&
        bred_pos_before_prompt(buf, false)) {
        return true;
    }
    if (!ctrl && !alt && !gui && input->keys_pressed[KM_KEY_ENTER]) {
        if (buf->line_count == 0)
            return true;
        if (buf->cursor_line < buf->repl_prompt_line && buf->cursor_line < buf->line_count) {
            if (bred_project_jump_loc_text(ed, buf->lines[buf->cursor_line].text, nullptr))
                return true;
        }
        size_t ll   = buf->line_count - 1u;
        size_t lc   = buf->lines[ll].len;
        size_t elen = 0;
        char*  expr = bred_buffer_get_range(buf, buf->repl_prompt_line, buf->repl_prompt_col, ll, lc, &elen);
        if (!expr) {
            bred_buffer_move_eob(buf);
            bred_buffer_insert_text(buf, "\nbred> ", 7, false);
            buf->repl_prompt_line = buf->line_count - 1u;
            buf->repl_prompt_col  = 6;
            buf->dirty            = false;
            bred_editor_sync_pane_from_buf(ed);
            return true;
        }
        if (!bred_sexpr_is_complete(expr, elen)) {
            free(expr);
            bred_buffer_newline_and_indent(buf, true);
            bred_editor_sync_pane_from_buf(ed);
            return true;
        }

        const char* p = expr;
        while (*p && isspace((unsigned char)*p))
            p++;
        size_t plen = strlen(p);
        while (plen > 0 && isspace((unsigned char)p[plen - 1u]))
            plen--;

        bred_buffer_move_eob(buf);
        if (plen > 0) {
            char* trimmed = malloc(plen + 1u);
            if (trimmed) {
                memcpy(trimmed, p, plen);
                trimmed[plen] = '\0';
                bred_repl_history_push(ed, trimmed);
                ed->repl_hist_pos = -1;

                char res[512] = {0};
                char so[1024] = {0};
                char se[512]  = {0};
                char err[256] = {0};
                bool ok       = km_cartridge_eval_capture(
                    ed->scheme, trimmed, res, sizeof(res), so, sizeof(so), se, sizeof(se), err, sizeof(err));
                if (so[0]) {
                    bred_buffer_insert_text(buf, "\n", 1u, false);
                    size_t solen = strlen(so);
                    if (solen > 0 && so[solen - 1u] == '\n')
                        solen--;
                    if (solen > 0)
                        bred_buffer_insert_text(buf, so, solen, false);
                }
                if (se[0]) {
                    bred_buffer_insert_text(buf, "\n[stderr] ", 10u, false);
                    size_t selen = strlen(se);
                    if (selen > 0 && se[selen - 1u] == '\n')
                        selen--;
                    if (selen > 0)
                        bred_buffer_insert_text(buf, se, selen, false);
                }
                char out[800];
                if (ok) {
                    snprintf(out, sizeof(out), "\n=> %.511s\nbred> ", res);
                    snprintf(ed->echo, sizeof(ed->echo), "=> %.240s", res);
                } else {
                    snprintf(out, sizeof(out), "\nError: %.255s\nbred> ", err);
                    snprintf(ed->echo, sizeof(ed->echo), "Eval error: %.200s", err);
                }
                bred_buffer_insert_text(buf, out, strlen(out), false);
                free(trimmed);
            }
        } else {
            bred_buffer_insert_text(buf, "\nbred> ", 7, false);
        }
        free(expr);
        buf->repl_prompt_line = buf->line_count - 1u;
        buf->repl_prompt_col  = buf->lines[buf->repl_prompt_line].len;
        bred_buffer_move_eob(buf);
        buf->dirty          = false;
        buf->saved_revision = buf->revision;
        bred_editor_sync_pane_from_buf(ed);
        return true;
    }

    if (!ctrl && !alt && !gui && !ed->has_prefix && input->text_len > 0 && bred_pos_before_prompt(buf, false)) {
        bred_buffer_move_eob(buf);
        bred_editor_sync_pane_from_buf(ed);
    }
    return false;
}
