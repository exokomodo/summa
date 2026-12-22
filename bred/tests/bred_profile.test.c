#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _XOPEN_SOURCE 700
#define _POSIX_C_SOURCE 200809L

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <bred/bred_editor.h>
#include <komodo/km_engine.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/*
 * Workspace profiles (bred/lisp/profile.scm). HOME points at a scratch directory, so the profiles live in its
 * .config/bred/profiles/, and each test starts with none. Every "restart" is a fresh editor.
 */

typedef struct {
    KmEngine   eng;
    BredEditor ed;
} ProfileEnv;
typedef ProfileEnv* ProfileEnvPtr;

static char TMP_DIR[256];
static char PROJ[320];
static char OTHER[320];

/* The layout with buffer names for windows and ratios as whole percentages, so two layouts compare as strings. */
static const char SHAPE[] = "(let walk ((t (bred/window-tree)))"
                            "  (cond ((integer? t) (bred/window-buffer t))"
                            "        (else (list (car t) (cadr t) (exact (round (* 100 (caddr t)))) (walk (cadddr t))"
                            "                    (walk (car (cddddr t)))))))";

static ProfileEnv* env_create(bool no_init) {
    ProfileEnv* env = calloc(1u, sizeof(*env));
    SUMMA_TEST_ASSERT_NOT_NULL(env);
    SUMMA_TEST_ASSERT(km_engine_init(&env->eng, 900u, 600u, 1u));
    SUMMA_TEST_ASSERT(bred_editor_init_with_options(&env->ed, &env->eng, &(BredInitOptions){.no_init = no_init}));
    char out[256] = {0};
    SUMMA_TEST_ASSERT(
        bred_editor_eval_cstr(&env->ed,
                              "(define (t/contains? text needle)"
                              "  (let ((n (string-length needle)) (m (string-length text)))"
                              "    (let loop ((i 0))"
                              "      (and (<= (+ i n) m)"
                              "           (or (string=? needle (substring text i (+ i n))) (loop (+ i 1)))))))",
                              out,
                              sizeof(out)));
    return env;
}

static void env_destroy(ProfileEnv* env) {
    bred_editor_free(&env->ed);
    km_engine_free(&env->eng);
    free(env);
}

#define SCOPED_ENV(var) SUMMA_TEST_SCOPED_VALUE(ProfileEnvPtr, var, env_create(false), env_destroy)
#define SCOPED_NO_INIT_ENV(var) SUMMA_TEST_SCOPED_VALUE(ProfileEnvPtr, var, env_create(true), env_destroy)

static bool eval_to(ProfileEnv* env, const char* expr, char* out, size_t cap) {
    const bool ok = bred_editor_eval_cstr(&env->ed, expr, out, cap);
    if (!ok)
        fprintf(stderr, "eval failed: %s\n  %s\n", expr, out);
    return ok;
}

static bool eval_is(ProfileEnv* env, const char* expr, const char* expected) {
    char       out[2048] = {0};
    const bool ok        = eval_to(env, expr, out, sizeof(out)) && strcmp(out, expected) == 0;
    if (!ok)
        fprintf(stderr, "eval_is: %s\n  expected %s\n  got      %s\n", expr, expected, out);
    return ok;
}

static bool evalf(ProfileEnv* env, const char* fmt, const char* arg) {
    char expr[2048];
    snprintf(expr, sizeof(expr), fmt, arg);
    char out[2048] = {0};
    return eval_to(env, expr, out, sizeof(out));
}

static void write_file(const char* path, const char* text) {
    FILE* f = fopen(path, "wb");
    SUMMA_TEST_ASSERT_NOT_NULL(f);
    if (f) {
        fputs(text, f);
        fclose(f);
    }
}

static void reset_dirs(void) {
    char cmd[1024];
    snprintf(cmd, sizeof(cmd), "rm -rf '%s/.config' '%s' '%s'", TMP_DIR, PROJ, OTHER);
    SUMMA_TEST_ASSERT(system(cmd) == 0);
    char sub[400];
    snprintf(sub, sizeof(sub), "%s/sub", PROJ);
    SUMMA_TEST_ASSERT(mkdir(PROJ, 0700) == 0 && mkdir(sub, 0700) == 0 && mkdir(OTHER, 0700) == 0);
    const char* const names[] = {"a.c", "b.c", "c.c"};
    for (size_t i = 0; i < 3u; ++i) {
        char path[400];
        snprintf(path, sizeof(path), "%s/%s", PROJ, names[i]);
        write_file(path, "line 1\nline 2\nline 3\nline 4\nline 5\nline 6\n");
    }
}

/* a.c | (b.c over c.c), with *messages* docked on the left, c.c selected and point on line 3 of b.c. */
static void build_layout(ProfileEnv* env) {
    SUMMA_TEST_ASSERT(evalf(env, "(bred/find-file! \"%s/a.c\")", PROJ));
    SUMMA_TEST_ASSERT(evalf(env, "(bred/find-file! \"%s/c.c\")", PROJ));
    SUMMA_TEST_ASSERT(evalf(env, "(bred/find-file! \"%s/b.c\")", PROJ));
    SUMMA_TEST_ASSERT(eval_is(env,
                              "(let ((w (car (bred/window-list))))"
                              "  (bred/set-window-buffer! w \"a.c\")"
                              "  (bred/split! \"right\")"
                              "  (let ((right (cadr (bred/window-list))))"
                              "    (bred/set-window-buffer! right \"b.c\")"
                              "    (bred/set-window-ratio! right 0.3)"
                              "    (bred/select-window! right)"
                              "    (bred/set-point! 3 2)"
                              "    (bred/split! \"below\")"
                              "    (let ((low (caddr (bred/window-list))))"
                              "      (bred/set-window-buffer! low \"c.c\")"
                              "      (bred/set-window-ratio! low 0.6)"
                              "      (bred/select-window! low))))",
                              "#t"));
    SUMMA_TEST_ASSERT(eval_is(env, "(integer? (bred/display-buffer \"*messages*\" #:side 'left))", "#t"));
}

static const char EXPECTED[] =
    "(dock left 30 \"*messages*\" (split right 30 \"a.c\" (split below 60 \"b.c\" \"c.c\")))";

void test_window_tree_primitives(void) {
    reset_dirs();
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(eval_is(env, "(integer? (bred/window-tree))", "#t"));
        build_layout(env);
        SUMMA_TEST_ASSERT(eval_is(env, SHAPE, EXPECTED));
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/set-window-ratio! (car (bred/window-list)) 0.5)", "#t"));
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/window-buffer)", "\"c.c\""));
    }
}

void test_directory_profile_restores_layout_on_startup(void) {
    reset_dirs();
    char before[2048] = {0};
    SCOPED_ENV(env) {
        build_layout(env);
        SUMMA_TEST_ASSERT(eval_to(env, SHAPE, before, sizeof(before)));
        SUMMA_TEST_ASSERT(evalf(env, "(bred/exec-command! \"profile-save-for-directory\" (list \"%s\"))", PROJ));
        SUMMA_TEST_ASSERT(evalf(env, "(and (member \"%s\" (profile/directory-profiles)) #t)", PROJ));
    }
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(bred_editor_load_startup_profile(&env->ed, PROJ));
        SUMMA_TEST_ASSERT(eval_is(env, SHAPE, before));
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/window-buffer)", "\"c.c\""));
        SUMMA_TEST_ASSERT(eval_is(env,
                                  "(begin (bred/select-window! (caddr (bred/window-list)))"
                                  "       (list (bred/window-buffer) (bred/point-line) (bred/point-col)))",
                                  "(\"b.c\" 3 2)"));
    }
    /* Launching in a subdirectory of the project finds the project's profile. */
    char sub[400];
    snprintf(sub, sizeof(sub), "%s/sub", PROJ);
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(bred_editor_load_startup_profile(&env->ed, sub));
        SUMMA_TEST_ASSERT(eval_is(env, SHAPE, before));
    }
}

void test_missing_file_is_skipped(void) {
    reset_dirs();
    SCOPED_ENV(env) {
        build_layout(env);
        SUMMA_TEST_ASSERT(evalf(env, "(profile/save-for-directory! \"%s\")", PROJ));
    }
    char gone[400];
    snprintf(gone, sizeof(gone), "%s/b.c", PROJ);
    SUMMA_TEST_ASSERT(unlink(gone) == 0);
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(bred_editor_load_startup_profile(&env->ed, PROJ));
        SUMMA_TEST_ASSERT(
            eval_is(env,
                    SHAPE,
                    "(dock left 30 \"*messages*\" (split right 30 \"a.c\" (split below 60 \"*scratch*\" \"c.c\")))"));
        SUMMA_TEST_ASSERT(eval_is(env, "(and (member \"b.c\" (bred/buffer-list)) #t)", "#f"));
        char expr[600];
        snprintf(expr, sizeof(expr), "(t/contains? (bred/buffer-text \"*messages*\") \"%s\")", gone);
        SUMMA_TEST_ASSERT(eval_is(env, expr, "#t"));
    }
}

void test_named_and_default_profiles(void) {
    reset_dirs();
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(evalf(env, "(bred/find-file! \"%s/a.c\")", PROJ));
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/split! \"right\")", "#t"));
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/exec-command! \"profile-save\" '(\"work\"))", "#t"));
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/exec-command! \"profile-save\" '(\"a/b \\\"odd\\\"\"))", "#t"));
        SUMMA_TEST_ASSERT(eval_is(env, "(equal? (profile/names) '(\"a/b \\\"odd\\\"\" \"work\"))", "#t"));
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/exec-command! \"profile-delete\" '(\"a/b \\\"odd\\\"\"))", "#t"));
        SUMMA_TEST_ASSERT(eval_is(env, "(profile/names)", "(\"work\")"));
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/exec-command! \"profile-set-default\" '(\"work\"))", "#t"));
        SUMMA_TEST_ASSERT(eval_is(env, "(profile/default)", "\"work\""));
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/exec-command! \"profile-list\")", "#t"));
        SUMMA_TEST_ASSERT(eval_is(env, "(t/contains? (bred/buffer-text \"*help*\") \"work (default)\")", "#t"));
    }
    /* No directory profile: the global default loads. */
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(bred_editor_load_startup_profile(&env->ed, OTHER));
        SUMMA_TEST_ASSERT(eval_is(env, SHAPE, "(split right 50 \"a.c\" \"a.c\")"));
        SUMMA_TEST_ASSERT(evalf(env, "(profile/save-for-directory! \"%s\")", OTHER));
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/split! \"none\")", "#t"));
        SUMMA_TEST_ASSERT(evalf(env, "(bred/find-file! \"%s/c.c\")", PROJ));
        SUMMA_TEST_ASSERT(evalf(env, "(profile/save-for-directory! \"%s\")", PROJ));
    }
    /* A directory profile wins over the default. */
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(bred_editor_load_startup_profile(&env->ed, PROJ));
        SUMMA_TEST_ASSERT(eval_is(env, SHAPE, "\"c.c\""));
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/exec-command! \"profile-load\" '(\"work\"))", "#t"));
        SUMMA_TEST_ASSERT(eval_is(env, SHAPE, "(split right 50 \"a.c\" \"a.c\")"));
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/exec-command! \"profile-clear-default\")", "#t"));
        SUMMA_TEST_ASSERT(eval_is(env, "(profile/default)", "#f"));
    }
    /* Neither: nothing loads. */
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(!bred_editor_load_startup_profile(&env->ed, TMP_DIR));
        SUMMA_TEST_ASSERT(eval_is(env, "(length (bred/window-list))", "1"));
    }
}

void test_no_init_skips_profiles(void) {
    reset_dirs();
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/split! \"right\")", "#t"));
        SUMMA_TEST_ASSERT(evalf(env, "(profile/save-for-directory! \"%s\")", PROJ));
    }
    SCOPED_NO_INIT_ENV(env) {
        SUMMA_TEST_ASSERT(!bred_editor_load_startup_profile(&env->ed, PROJ));
        SUMMA_TEST_ASSERT(eval_is(env, "(length (bred/window-list))", "1"));
    }
}

/* Profiles are read as data: a file holding code is refused and never run. */
void test_profile_file_is_data_not_code(void) {
    reset_dirs();
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(eval_is(env, "(bred/split! \"right\")", "#t"));
        SUMMA_TEST_ASSERT(eval_is(env, "(profile/save! \"evil\")", "#t"));
        char path[600];
        snprintf(path, sizeof(path), "%s/.config/bred/profiles/named/evil.scm", TMP_DIR);
        write_file(path, "(begin (bred/split! \"below\") (bred/split! \"below\"))\n");
        SUMMA_TEST_ASSERT(eval_is(env, "(profile/load! \"evil\")", "#f"));
        SUMMA_TEST_ASSERT(eval_is(env, "(length (bred/window-list))", "2"));
        write_file(path, "(bred-profile (version 1) (layout (split sideways 0.5 7 8)))\n");
        SUMMA_TEST_ASSERT(eval_is(env, "(profile/load! \"evil\")", "#f"));
        SUMMA_TEST_ASSERT(eval_is(env, "(length (bred/window-list))", "2"));
        SUMMA_TEST_ASSERT(eval_is(env, "(profile/load! \"never-saved\")", "#f"));
    }
}

int main(int argc, char** argv) {
    const char* const base = getenv("TEST_TMPDIR");
    snprintf(TMP_DIR, sizeof(TMP_DIR), "%.200s/bred_profile_XXXXXX", base ? base : "/tmp");
    if (!mkdtemp(TMP_DIR) || setenv("HOME", TMP_DIR, 1) != 0) {
        perror("bred_profile test setup");
        return 1;
    }
    unsetenv("BRED_PROFILE_DIR");
    snprintf(PROJ, sizeof(PROJ), "%s/proj", TMP_DIR);
    snprintf(OTHER, sizeof(OTHER), "%s/other", TMP_DIR);

    summa_test_begin("bred_profile", argc, argv);
    SUMMA_TEST_RUN(test_window_tree_primitives);
    SUMMA_TEST_RUN(test_directory_profile_restores_layout_on_startup);
    SUMMA_TEST_RUN(test_missing_file_is_skipped);
    SUMMA_TEST_RUN(test_named_and_default_profiles);
    SUMMA_TEST_RUN(test_no_init_skips_profiles);
    SUMMA_TEST_RUN(test_profile_file_is_data_not_code);
    char cleanup[300];
    snprintf(cleanup, sizeof(cleanup), "rm -rf '%s'", TMP_DIR);
    if (system(cleanup) != 0)
        fprintf(stderr, "could not remove %s\n", TMP_DIR);
    return summa_test_end();
}
