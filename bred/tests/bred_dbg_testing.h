#ifndef BRED_DBG_TESTING_H
#define BRED_DBG_TESTING_H

/*
 * What the debugger tests share: an editor to debug in, and Scheme to look at the session with. Include after
 * summa/test/test.h.
 */

#include <bred/bred_editor.h>
#include <errno.h>
#include <komodo/km_engine.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

typedef struct {
    KmEngine   eng;
    BredEditor ed;
} DbgEnv;

typedef DbgEnv* DbgEnvPtr;

/* `(local 'pos)` is a variable, `(shown 'pos)` how it shows, `(child v 0)` a part of it, and `(top)` the innermost
 * frame. Sidebar rows are found by how they start. */
static const char DBG_PRELUDE[] =
    "(import (scheme base) (bred debug) (bred debug-session) (bred debug-value) (bred debug-adapter) (bred debug-ui)"
    "        (bred text))"
    "(define (local name)"
    "  (find-first (lambda (v) (string=? (var-name v) (symbol->string name))) (local-list)))"
    "(define (shown name) (let ((v (local name))) (if v (var-display v) \"<missing>\")))"
    "(define (child v i) (list-ref (var-children v) i))"
    "(define (child-count v) (length (or (var-children v) '())))"
    "(define (names) (map (lambda (v) (string->symbol (var-name v))) (local-list)))"
    "(define (page v) (list (var-offset v) (child-count v) (and (var-more? v) #t)))"
    "(define (top) (car (frame-list)))"
    "(define (bp i) (list-ref (breakpoint-list) i))"
    "(define (watch i) (list-ref (watch-list) i))"
    "(define (values-of) (map watch-value (watch-list)))"
    "(define (exit-code) (and (string=? (dbg/state) \"exited\") (string->number (stop-reason))))"
    "(define (mock!) (dbg/launch! \"demo.c\" \"\" \"mock\"))"
    "(define (config program backend exe . more)"
    "  (append (list (cons 'program program) (cons 'args \"\") (cons 'backend backend) (cons 'exe exe)) more))"
    "(define (has? text part) (contains? text part))"
    "(define (rows-with start) (filter (lambda (r) (string-prefix? start (string-trim r))) (sidebar-rows)))"
    "(define (run! . names) (for-each bred/exec-command! names))"
    "'ready";

/* Evaluates `expr` and prints the value into `out`, or the error, when it returns false. */
inline static bool dbg_eval(DbgEnvPtr env, const char* expr, char* out, size_t cap) {
    out[0] = '\0';
    return bred_editor_eval_cstr(&env->ed, expr, out, cap);
}

/* Evaluates `expr` and checks how its value prints. */
inline static void assert_eval(DbgEnvPtr env, const char* want, const char* expr) {
    char       out[4096];
    const bool ok = dbg_eval(env, expr, out, sizeof(out));
    if (!ok || strcmp(want, out) != 0)
        fprintf(stderr, "%s: %s\n", ok ? "unexpected value of" : "eval failed", expr);
    SUMMA_TEST_ASSERT(ok);
    SUMMA_TEST_ASSERT_EQ_STR(want, out);
}

/* Every one of the expressions must be #t. */
inline static void assert_true(DbgEnvPtr env, const char* expr) {
    assert_eval(env, "#t", expr);
}

inline static void assert_eval_fails(DbgEnvPtr env, const char* error, const char* expr) {
    char out[4096];
    SUMMA_TEST_ASSERT(!dbg_eval(env, expr, out, sizeof(out)));
    if (!strstr(out, error))
        fprintf(stderr, "%s failed with %s, not %s\n", expr, out, error);
    SUMMA_TEST_ASSERT(strstr(out, error) != nullptr);
}

/* Defines a name as a string, which needs no quoting. */
inline static void dbg_define(DbgEnvPtr env, const char* name, const char* text) {
    char* const expr = malloc(2u * strlen(text) + strlen(name) + 32u);
    char*       p    = expr + sprintf(expr, "(define %s \"", name);
    for (const char* t = text; *t; ++t) {
        if (*t == '"' || *t == '\\')
            *p++ = '\\';
        *p++ = *t;
    }
    memcpy(p, "\")", 3u);
    char out[256];
    SUMMA_TEST_ASSERT(dbg_eval(env, expr, out, sizeof(out)));
    free(expr);
}

inline static DbgEnvPtr dbg_env_create(void) {
    DbgEnvPtr             env  = calloc(1u, sizeof(*env));
    const BredInitOptions opts = {.no_init = true};
    if (!env || !km_engine_init(&env->eng, 960u, 600u, 1u) ||
        !bred_editor_init_with_options(&env->ed, &env->eng, &opts)) {
        fprintf(stderr, "cannot create a test editor\n");
        exit(1);
    }
    env->ed.has_viewport_bounds = true;
    env->ed.viewport_bounds     = (KmRect){0.0f, 0.0f, 960.0f, 600.0f};
    bred_editor_ensure_layout(&env->ed);
    assert_eval(env, "ready", DBG_PRELUDE);
    return env;
}

/* Every test ends by checking that closing the editor left neither a running debugger nor a zombie. */
inline static void dbg_env_destroy(DbgEnvPtr env) {
    bred_editor_free(&env->ed);
    km_engine_free(&env->eng);
    free(env);
    SUMMA_TEST_ASSERT(waitpid(-1, nullptr, WNOHANG) < 0 && errno == ECHILD);
}
#define SCOPED_ENV(var) SUMMA_TEST_SCOPED_VALUE(DbgEnvPtr, var, dbg_env_create(), dbg_env_destroy)

/* Runs the session until it is in `state`. */
inline static bool dbg_poll_until(DbgEnvPtr env, const char* state) {
    char out[512];
    for (int i = 0; i < 2000; ++i) {
        (void)dbg_eval(env, "(begin (poll!) (string->symbol (dbg/state)))", out, sizeof(out));
        if (strcmp(out, state) == 0)
            return true;
        if (strcmp(out, "running") != 0 && strcmp(out, "launching") != 0)
            break;
        (void)nanosleep(&(struct timespec){.tv_nsec = 5000000L}, nullptr);
    }
    char error[512];
    (void)dbg_eval(env, "(dbg/last-error)", error, sizeof(error));
    fprintf(stderr, "%s instead of %s: %s\n", out, state, error);
    return false;
}

/* Does something that resumes the target, and waits for the next stop. */
inline static void assert_moves(DbgEnvPtr env, const char* expr, const char* state) {
    assert_true(env, expr);
    SUMMA_TEST_ASSERT(dbg_poll_until(env, state));
}

inline static void dbg_tmp_path(char* out, size_t cap, const char* name) {
    const char* const dir = getenv("TEST_TMPDIR");
    snprintf(out, cap, "%.300s/bred_%ld_%s", dir && dir[0] ? dir : "/tmp", (long)getpid(), name);
}

inline static void dbg_write_file(const char* path, const char* text, mode_t mode) {
    FILE* f = fopen(path, "w");
    SUMMA_TEST_ASSERT_NOT_NULL(f);
    if (!f)
        return;
    fputs(text, f);
    fclose(f);
    (void)chmod(path, mode);
}

inline static void dbg_click(DbgEnvPtr env, float x, float y) {
    KmInputState in     = {0};
    in.mouse_x          = x;
    in.mouse_y          = y;
    in.mouse_pressed[0] = true;
    in.mouse_down[0]    = true;
    in.mouse_clicks[0]  = 1u;
    bred_editor_update(&env->ed, &in);
    const KmInputState up = {.mouse_x = x, .mouse_y = y};
    bred_editor_update(&env->ed, &up);
}

inline static void dbg_key(DbgEnvPtr env, int key, uint32_t mods) {
    KmInputState in      = {0};
    in.keys_pressed[key] = true;
    in.mods              = mods;
    bred_editor_update(&env->ed, &in);
}

/* Clicks `label` where it is in the window of `buffer`, on the first line that has `line_start`. */
inline static void dbg_click_text(DbgEnvPtr env, const char* buffer, const char* line_start, const char* label) {
    BredEditor* const ed = &env->ed;
    bred_editor_ensure_layout(ed);
    for (size_t i = 0; i < ed->pane_count; ++i) {
        const BredPane* const   pane = &ed->panes[i];
        const BredBuffer* const buf  = &ed->buffers[pane->buffer_idx];
        if (strcmp(buf->name, buffer) != 0)
            continue;
        for (size_t l = 0; l < buf->line_count; ++l) {
            const char* const text = buf->lines[l].text ? buf->lines[l].text : "";
            const char* const at   = strstr(text, line_start) ? strstr(text, label) : nullptr;
            if (!at)
                continue;
            const BredGutterMetrics gm = bred_editor_gutter_metrics(ed, buf);
            dbg_click(env,
                      pane->rect.x + gm.gutter_w + 8.0f + ((float)(at - text) + 0.5f) * gm.char_w,
                      pane->rect.y + bred_pane_top_inset(ed, pane, buf) + 4.0f +
                          ((float)(l - pane->scroll_line) + 0.5f) * gm.line_h);
            return;
        }
    }
    fprintf(stderr, "no \"%s\" in %s\n", label, buffer);
    SUMMA_TEST_ASSERT(false);
}

#endif /* BRED_DBG_TESTING_H */
