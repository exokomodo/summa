#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _XOPEN_SOURCE 700
#define _POSIX_C_SOURCE 200809L

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <bred/bred_editor.h>
#include <errno.h>
#include <komodo/km_engine.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

/* ── Scoped Test Helpers ────────────────────────────────────────────────────── */

typedef struct {
    KmEngine   eng;
    BredEditor ed;
    bool       eng_ok;
    bool       ed_ok;
} TreeTestEnv;

static TreeTestEnv* tree_env_create(void) {
    TreeTestEnv* env = calloc(1u, sizeof(TreeTestEnv));
    if (!env)
        return nullptr;
    env->eng_ok = km_engine_init(&env->eng, 1024u, 768u, 1u);
    if (!env->eng_ok)
        return env;
    BredInitOptions opts = {.no_init = true};
    env->ed_ok           = bred_editor_init_with_options(&env->ed, &env->eng, &opts);
    return env;
}

static void tree_env_destroy(TreeTestEnv* env) {
    if (!env)
        return;
    if (env->ed_ok)
        bred_editor_free(&env->ed);
    if (env->eng_ok)
        km_engine_free(&env->eng);
    free(env);
}

static char* make_temp_dir(const char* prefix) {
    const char* base = getenv("TEST_TMPDIR");
    if (!base || !base[0])
        base = "/tmp";
    size_t cap = strlen(base) + strlen(prefix) + 32u;
    char*  dir = malloc(cap);
    if (!dir)
        return nullptr;
    snprintf(dir, cap, "%s/%s_XXXXXX", base, prefix);
    if (!mkdtemp(dir)) {
        free(dir);
        return nullptr;
    }
    return dir;
}

static void remove_temp_dir(char* dir) {
    if (!dir)
        return;
    pid_t pid = fork();
    if (pid == 0) {
        char* argv[] = {(char*)"rm", (char*)"-rf", dir, nullptr};
        execvp("rm", argv);
        _exit(127);
    }
    if (pid > 0) {
        int st = 0;
        while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {
        }
    }
    free(dir);
}

typedef TreeTestEnv* TreeTestEnvPtr;
typedef char*        TempDirPtr;

#define SCOPED_ENV(var) SUMMA_TEST_SCOPED_VALUE(TreeTestEnvPtr, var, tree_env_create(), tree_env_destroy)
#define SCOPED_DIR(var, pfx) SUMMA_TEST_SCOPED_VALUE(TempDirPtr, var, make_temp_dir(pfx), remove_temp_dir)

static void write_file(const char* dir, const char* rel, const char* content) {
    char path[BRED_PATH_CAP];
    snprintf(path, sizeof(path), "%.400s/%.100s", dir, rel);
    FILE* f = fopen(path, "wb");
    SUMMA_TEST_ASSERT(f != nullptr);
    if (f) {
        fputs(content, f);
        fclose(f);
    }
}

static void make_dir(const char* dir, const char* rel) {
    char path[BRED_PATH_CAP];
    snprintf(path, sizeof(path), "%.400s/%.100s", dir, rel);
    SUMMA_TEST_ASSERT(mkdir(path, 0755) == 0);
}

static bool exists(const char* dir, const char* rel) {
    char path[BRED_PATH_CAP];
    snprintf(path, sizeof(path), "%.400s/%.100s", dir, rel);
    struct stat st;
    return stat(path, &st) == 0;
}

/* A small project: nested sources, a dotfile, a .git directory, and ignored build output. */
static void make_project(const char* dir) {
    make_dir(dir, "src");
    make_dir(dir, "src/lib");
    make_dir(dir, ".git");
    make_dir(dir, "build");
    write_file(dir, "src/main.c", "int main(void) { return 0; }\n");
    write_file(dir, "src/lib/util.c", "int util;\n");
    write_file(dir, "README.md", "# readme\n");
    write_file(dir, ".hidden", "secret\n");
    write_file(dir, ".git/HEAD", "ref: refs/heads/main\n");
    write_file(dir, "build/out.o", "obj\n");
    write_file(dir, "app.log", "log\n");
    write_file(dir, ".gitignore", "build/\n*.log\n");
}

static void send_key(BredEditor* ed, int key, uint32_t mods) {
    KmInputState in = {0};
    if (key >= 0 && key < KM_KEY_COUNT)
        in.keys_pressed[key] = true;
    in.mods = mods;
    bred_editor_update(ed, &in);
}

static void send_char(BredEditor* ed, char ch) {
    KmInputState in                    = {0};
    in.text_input[0]                   = ch;
    in.text_len                        = 1u;
    in.keys_pressed[(unsigned char)ch] = true;
    if (ch >= 'A' && ch <= 'Z') {
        in.keys_pressed[(unsigned char)(ch - 'A' + 'a')] = true;
        in.mods |= KM_MOD_SHIFT;
    }
    bred_editor_update(ed, &in);
}

static void send_text(BredEditor* ed, const char* s) {
    for (const char* p = s; p && *p; ++p) {
        KmInputState in  = {0};
        in.text_input[0] = *p;
        in.text_len      = 1u;
        bred_editor_update(ed, &in);
    }
}

static bool eval_is(BredEditor* ed, const char* expr, const char* expected) {
    char       out[512] = {0};
    const bool ok       = bred_editor_eval_cstr(ed, expr, out, sizeof(out)) && strcmp(out, expected) == 0;
    if (!ok)
        fprintf(stderr, "eval_is: %s\n  expected %s\n  got      %s\n", expr, expected, out);
    return ok;
}

static bool eval_ok(BredEditor* ed, const char* expr) {
    return eval_is(ed, expr, "#t");
}

static const char* active_name(BredEditor* ed) {
    return bred_editor_active_buffer(ed)->name;
}

static const BredBuffer* tree_buffer(BredEditor* ed) {
    const size_t idx = bred_editor_find_buffer(ed, "*file-tree*");
    return idx == BRED_INVALID_IDX ? nullptr : &ed->buffers[idx];
}

/* Line (from 1) of the first *file-tree* line ending in name, or -1. */
static long tree_line(BredEditor* ed, const char* name) {
    const BredBuffer* buf = tree_buffer(ed);
    if (!buf)
        return -1;
    const size_t n = strlen(name);
    for (size_t i = 0u; i < buf->line_count; ++i) {
        const char*  t   = buf->lines[i].text;
        const size_t len = strlen(t);
        if (len >= n && strcmp(t + len - n, name) == 0 && (len == n || t[len - n - 1u] == ' '))
            return (long)i + 1;
    }
    return -1;
}

static bool tree_shows(BredEditor* ed, const char* name) {
    return tree_line(ed, name) > 0;
}

/* The pane showing *file-tree*, or nullptr. */
static const BredPane* tree_pane(BredEditor* ed) {
    const size_t idx = bred_editor_find_buffer(ed, "*file-tree*");
    for (size_t p = 0u; idx != BRED_INVALID_IDX && p < ed->pane_count; ++p) {
        if (ed->panes[p].buffer_idx == idx)
            return &ed->panes[p];
    }
    return nullptr;
}

/* Selects the tree window and moves point to the row ending in name. */
static void tree_goto(BredEditor* ed, const char* name) {
    SUMMA_TEST_ASSERT(eval_ok(ed, "(file-tree/select!)"));
    const long line = tree_line(ed, name);
    SUMMA_TEST_ASSERT(line > 0);
    char expr[64];
    snprintf(expr, sizeof(expr), "(bred/goto-line! %ld)", line);
    char out[64] = {0};
    SUMMA_TEST_ASSERT(bred_editor_eval_cstr(ed, expr, out, sizeof(out)));
}

static bool open_tree(BredEditor* ed, const char* dir) {
    char expr[600];
    snprintf(expr, sizeof(expr), "(file-tree! \"%.500s\")", dir);
    return eval_ok(ed, expr);
}

/* Clicks the middle of the first occurrence of needle in the tree window. */
static bool click_tree(TreeTestEnvPtr env, const char* needle) {
    BredEditor* ed = &env->ed;
    bred_editor_render(ed, &env->eng);
    const BredPane* pane = tree_pane(ed);
    if (!pane)
        return false;
    const BredBuffer* buf = tree_buffer(ed);
    for (size_t l = pane->scroll_line; l < buf->line_count; ++l) {
        const char* hit = strstr(buf->lines[l].text, needle);
        if (!hit)
            continue;
        const BredGutterMetrics gm      = bred_editor_gutter_metrics(ed, buf);
        const float             col     = (float)(hit - buf->lines[l].text) + (float)strlen(needle) * 0.5f;
        KmInputState            in      = {0};
        in.mouse_x                      = pane->rect.x + gm.gutter_w + 8.0f + col * gm.char_w;
        in.mouse_y                      = pane->rect.y + bred_pane_top_inset(ed, pane, buf) + 4.0f +
                                          ((float)(l - pane->scroll_line) + 0.5f) * gm.line_h;
        in.mouse_pressed[KM_MOUSE_LEFT] = true;
        in.mouse_down[KM_MOUSE_LEFT]    = true;
        in.mouse_clicks[KM_MOUSE_LEFT]  = 1u;
        bred_editor_update(ed, &in);
        return true;
    }
    return false;
}

/* ── Test 1: Toggle, Expand/Collapse, State Across Refresh, Hidden Entries ──── */

static void test_file_tree_toggle_expand_collapse_and_hidden(void) {
    SCOPED_DIR(dir, "tree_expand")
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(dir && env && env->eng_ok && env->ed_ok);
        BredEditor* ed = &env->ed;
        make_project(dir);

        const size_t panes = ed->pane_count;
        SUMMA_TEST_ASSERT(open_tree(ed, dir));
        SUMMA_TEST_ASSERT_EQ(panes + 1u, ed->pane_count);
        SUMMA_TEST_ASSERT_EQ_STR("*file-tree*", active_name(ed));
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/buffer-mode)", "\"File-Tree\""));
        SUMMA_TEST_ASSERT(tree_pane(ed) != nullptr && tree_pane(ed)->side == BRED_SIDE_LEFT);

        /* Top level: dotfiles, .git, and .gitignore'd entries are hidden by default. */
        SUMMA_TEST_ASSERT(tree_shows(ed, "src/"));
        SUMMA_TEST_ASSERT(tree_shows(ed, "README.md"));
        SUMMA_TEST_ASSERT(!tree_shows(ed, "main.c"));
        SUMMA_TEST_ASSERT(!tree_shows(ed, ".hidden"));
        SUMMA_TEST_ASSERT(!tree_shows(ed, ".git/"));
        SUMMA_TEST_ASSERT(!tree_shows(ed, "build/"));
        SUMMA_TEST_ASSERT(!tree_shows(ed, "app.log"));
        SUMMA_TEST_ASSERT(tree_line(ed, "src/") < tree_line(ed, "README.md")); /* directories first */

        /* TAB expands a directory inline, RET expands a nested one. */
        tree_goto(ed, "src/");
        send_key(ed, KM_KEY_TAB, 0u);
        SUMMA_TEST_ASSERT(tree_shows(ed, "main.c"));
        SUMMA_TEST_ASSERT(tree_shows(ed, "lib/"));
        SUMMA_TEST_ASSERT_EQ_STR("*file-tree*", active_name(ed));
        tree_goto(ed, "lib/");
        send_key(ed, KM_KEY_ENTER, 0u);
        SUMMA_TEST_ASSERT(tree_shows(ed, "util.c"));
        SUMMA_TEST_ASSERT(tree_line(ed, "lib/") < tree_line(ed, "util.c"));
        SUMMA_TEST_ASSERT(tree_line(ed, "util.c") < tree_line(ed, "main.c"));

        /* Nested rows are indented deeper than their parents. */
        {
            const BredBuffer* buf  = tree_buffer(ed);
            const long        srcl = tree_line(ed, "src/");
            const long        utl  = tree_line(ed, "util.c");
            SUMMA_TEST_ASSERT(buf != nullptr && srcl > 0 && utl > 0);
            if (buf && srcl > 0 && utl > 0) {
                const char* src  = buf->lines[srcl - 1].text;
                const char* util = buf->lines[utl - 1].text;
                SUMMA_TEST_ASSERT(strstr(util, "util.c") - util > strstr(src, "src/") - src);
            }
        }

        /* g refreshes and keeps what was expanded; new files show up. */
        write_file(dir, "src/added.c", "\n");
        send_char(ed, 'g');
        SUMMA_TEST_ASSERT(tree_shows(ed, "util.c"));
        SUMMA_TEST_ASSERT(tree_shows(ed, "added.c"));

        /* h collapses, l expands again with the nested state kept. */
        tree_goto(ed, "src/");
        send_char(ed, 'h');
        SUMMA_TEST_ASSERT(!tree_shows(ed, "main.c"));
        send_char(ed, 'l');
        SUMMA_TEST_ASSERT(tree_shows(ed, "main.c"));
        SUMMA_TEST_ASSERT(tree_shows(ed, "util.c"));

        /* h on a file moves to its parent directory. */
        tree_goto(ed, "util.c");
        send_char(ed, 'h');
        SUMMA_TEST_ASSERT(eval_ok(ed, "(string=? (path-basename (file-tree/path-at-point)) \"lib\")"));

        /* n and p move between rows. */
        tree_goto(ed, "src/");
        send_char(ed, 'n');
        SUMMA_TEST_ASSERT(eval_ok(ed, "(string=? (path-basename (file-tree/path-at-point)) \"lib\")"));
        send_char(ed, 'p');
        SUMMA_TEST_ASSERT(eval_ok(ed, "(string=? (path-basename (file-tree/path-at-point)) \"src\")"));

        /* . shows dotfiles and ignored entries, H hides them again. */
        send_char(ed, '.');
        SUMMA_TEST_ASSERT(tree_shows(ed, ".hidden"));
        SUMMA_TEST_ASSERT(tree_shows(ed, ".git/"));
        SUMMA_TEST_ASSERT(tree_shows(ed, "build/"));
        SUMMA_TEST_ASSERT(tree_shows(ed, "app.log"));
        send_char(ed, 'H');
        SUMMA_TEST_ASSERT(!tree_shows(ed, ".hidden"));
        SUMMA_TEST_ASSERT(!tree_shows(ed, "build/"));

        /* M-x file-tree toggles the sidebar; reopening keeps the expanded directories. */
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bred/exec-command! \"file-tree\")"));
        SUMMA_TEST_ASSERT_EQ(panes, ed->pane_count);
        SUMMA_TEST_ASSERT(tree_pane(ed) == nullptr);
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bred/exec-command! \"file-tree\")"));
        SUMMA_TEST_ASSERT_EQ(panes + 1u, ed->pane_count);
        SUMMA_TEST_ASSERT(tree_shows(ed, "util.c"));

        /* The side and width are configurable. */
        SUMMA_TEST_ASSERT(eval_ok(ed, "(begin (bred/exec-command! \"file-tree\") (set! file-tree/side 'right) #t)"));
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bred/exec-command! \"file-tree\")"));
        SUMMA_TEST_ASSERT(tree_pane(ed) != nullptr && tree_pane(ed)->side == BRED_SIDE_RIGHT);
    }
}

/* ── Test 2: Opening Files Keeps the Tree Docked, Splits, and Reveal ────────── */

static void test_file_tree_open_split_and_reveal(void) {
    SCOPED_DIR(dir, "tree_open")
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(dir && env && env->eng_ok && env->ed_ok);
        BredEditor* ed = &env->ed;
        make_project(dir);

        /* R reveals the current buffer's file, expanding its parents. */
        char file[BRED_PATH_CAP];
        snprintf(file, sizeof(file), "%.400s/src/lib/util.c", dir);
        SUMMA_TEST_ASSERT(bred_editor_open_file(ed, file) != BRED_INVALID_IDX);
        SUMMA_TEST_ASSERT(open_tree(ed, dir));
        SUMMA_TEST_ASSERT(!tree_shows(ed, "util.c"));
        send_char(ed, 'R');
        SUMMA_TEST_ASSERT(tree_shows(ed, "util.c"));
        SUMMA_TEST_ASSERT_EQ_STR("*file-tree*", active_name(ed));
        SUMMA_TEST_ASSERT(eval_ok(ed, "(string=? (path-basename (file-tree/path-at-point)) \"util.c\")"));

        /* RET on a file opens it in an ordinary window; the tree stays docked. */
        const size_t panes = ed->pane_count;
        tree_goto(ed, "main.c");
        send_key(ed, KM_KEY_ENTER, 0u);
        SUMMA_TEST_ASSERT_EQ_STR("main.c", active_name(ed));
        SUMMA_TEST_ASSERT(bred_editor_active_pane(ed)->side == BRED_SIDE_NONE);
        SUMMA_TEST_ASSERT(tree_pane(ed) != nullptr);
        SUMMA_TEST_ASSERT_EQ(panes, ed->pane_count);

        /* A click on a file does the same. */
        SUMMA_TEST_ASSERT(click_tree(env, "README.md"));
        SUMMA_TEST_ASSERT_EQ_STR("README.md", active_name(ed));
        SUMMA_TEST_ASSERT(tree_pane(ed) != nullptr);

        /* A click on a directory toggles it. */
        SUMMA_TEST_ASSERT(click_tree(env, "lib/"));
        SUMMA_TEST_ASSERT(!tree_shows(ed, "util.c"));

        /* | opens the file at point in a new window to the right. */
        tree_goto(ed, "main.c");
        send_char(ed, '|');
        SUMMA_TEST_ASSERT_EQ(panes + 1u, ed->pane_count);
        SUMMA_TEST_ASSERT_EQ_STR("main.c", active_name(ed));
        SUMMA_TEST_ASSERT(tree_pane(ed) != nullptr);
    }
}

/* ── Test 3: Create, Rename, Delete, Change Root, and Go Up ─────────────────── */

static void test_file_tree_create_rename_delete_and_root(void) {
    SCOPED_DIR(dir, "tree_ops")
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(dir && env && env->eng_ok && env->ed_ok);
        BredEditor* ed = &env->ed;
        make_project(dir);
        SUMMA_TEST_ASSERT(open_tree(ed, dir));

        /* a creates a file in the directory at point, which is expanded to show it. */
        tree_goto(ed, "src/");
        send_char(ed, 'a');
        SUMMA_TEST_ASSERT(ed->mini_mode != BRED_MINI_NONE);
        send_text(ed, "new.txt");
        send_key(ed, KM_KEY_ENTER, 0u);
        SUMMA_TEST_ASSERT(exists(dir, "src/new.txt"));
        SUMMA_TEST_ASSERT(tree_shows(ed, "new.txt"));

        /* A creates a directory next to the file at point; + does too. */
        tree_goto(ed, "new.txt");
        send_char(ed, 'A');
        send_text(ed, "made");
        send_key(ed, KM_KEY_ENTER, 0u);
        SUMMA_TEST_ASSERT(exists(dir, "src/made"));
        SUMMA_TEST_ASSERT(tree_shows(ed, "made/"));
        tree_goto(ed, "README.md");
        send_char(ed, '+');
        send_text(ed, "top");
        send_key(ed, KM_KEY_ENTER, 0u);
        SUMMA_TEST_ASSERT(exists(dir, "top"));
        SUMMA_TEST_ASSERT(tree_shows(ed, "top/"));

        /* r renames the entry at point. */
        tree_goto(ed, "new.txt");
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bred/exec-command! \"file-tree-rename\" '(\"renamed.txt\"))"));
        SUMMA_TEST_ASSERT(!exists(dir, "src/new.txt"));
        SUMMA_TEST_ASSERT(exists(dir, "src/renamed.txt"));
        SUMMA_TEST_ASSERT(!tree_shows(ed, "new.txt"));
        SUMMA_TEST_ASSERT(tree_shows(ed, "renamed.txt"));
        tree_goto(ed, "renamed.txt");
        send_char(ed, 'r');
        SUMMA_TEST_ASSERT(ed->mini_mode != BRED_MINI_NONE);
        send_key(ed, 'g', KM_MOD_CTRL);

        /* d asks first: n keeps the file, y deletes it. */
        tree_goto(ed, "renamed.txt");
        send_char(ed, 'd');
        SUMMA_TEST_ASSERT(ed->mini_mode != BRED_MINI_NONE);
        send_char(ed, 'n');
        SUMMA_TEST_ASSERT(exists(dir, "src/renamed.txt"));
        send_char(ed, 'd');
        send_char(ed, 'y');
        SUMMA_TEST_ASSERT(!exists(dir, "src/renamed.txt"));
        SUMMA_TEST_ASSERT(!tree_shows(ed, "renamed.txt"));

        /* ^ moves the root up a level, keeping the old root expanded. */
        const char* base = strrchr(dir, '/') + 1;
        char        dir_row[128];
        snprintf(dir_row, sizeof(dir_row), "%.100s/", base);
        send_char(ed, '^');
        SUMMA_TEST_ASSERT(tree_shows(ed, dir_row));
        SUMMA_TEST_ASSERT(tree_shows(ed, "src/"));

        /* C changes the root. */
        char cmd[700];
        snprintf(cmd, sizeof(cmd), "(bred/exec-command! \"file-tree-change-root\" '(\"%.500s/src\"))", dir);
        SUMMA_TEST_ASSERT(eval_ok(ed, cmd));
        SUMMA_TEST_ASSERT(tree_shows(ed, "main.c"));
        SUMMA_TEST_ASSERT(!tree_shows(ed, "README.md"));
    }
}

int main(int argc, char** argv) {
    summa_test_begin("bred_file_tree", argc, argv);
    SUMMA_TEST_RUN(test_file_tree_toggle_expand_collapse_and_hidden);
    SUMMA_TEST_RUN(test_file_tree_open_split_and_reveal);
    SUMMA_TEST_RUN(test_file_tree_create_rename_delete_and_root);
    return summa_test_end();
}
