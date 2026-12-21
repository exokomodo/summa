#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _XOPEN_SOURCE 700
#define _POSIX_C_SOURCE 200809L

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <bred/bred_editor.h>
#include <errno.h>
#include <fcntl.h>
#include <komodo/km_engine.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

/* ── Scoped Test Helpers ────────────────────────────────────────────────────── */

typedef struct {
    KmEngine   eng;
    BredEditor ed;
    bool       eng_ok;
    bool       ed_ok;
} BagitTestEnv;

static BagitTestEnv* bagit_env_create(void) {
    BagitTestEnv* env = calloc(1u, sizeof(BagitTestEnv));
    if (!env)
        return nullptr;
    env->eng_ok = km_engine_init(&env->eng, 1024u, 768u, 1u);
    if (!env->eng_ok)
        return env;
    BredInitOptions opts = {.no_init = true};
    env->ed_ok           = bred_editor_init_with_options(&env->ed, &env->eng, &opts);
    return env;
}

static void bagit_env_destroy(BagitTestEnv* env) {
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

typedef BagitTestEnv* BagitTestEnvPtr;
typedef char*         TempDirPtr;

#define SCOPED_ENV(var) SUMMA_TEST_SCOPED_VALUE(BagitTestEnvPtr, var, bagit_env_create(), bagit_env_destroy)
#define SCOPED_DIR(var, pfx) SUMMA_TEST_SCOPED_VALUE(TempDirPtr, var, make_temp_dir(pfx), remove_temp_dir)

static bool run_git(const char* cwd, const char* const* argv, size_t argc, char* out, size_t out_cap) {
    if (out && out_cap > 0u)
        out[0] = '\0';
    int pfd[2] = {-1, -1};
    if (pipe(pfd) != 0)
        return false;
    char** child_argv = calloc(argc + 1u, sizeof(char*));
    if (!child_argv) {
        close(pfd[0]);
        close(pfd[1]);
        return false;
    }
    for (size_t i = 0u; i < argc; ++i)
        child_argv[i] = (char*)argv[i];
    pid_t pid = fork();
    if (pid == 0) {
        if (cwd && cwd[0] && chdir(cwd) != 0)
            _exit(127);
        int devnull = open("/dev/null", O_RDONLY);
        if (devnull >= 0) {
            dup2(devnull, STDIN_FILENO);
            close(devnull);
        }
        dup2(pfd[1], STDOUT_FILENO);
        int devnull_err = open("/dev/null", O_WRONLY);
        if (devnull_err >= 0) {
            dup2(devnull_err, STDERR_FILENO);
            close(devnull_err);
        }
        close(pfd[0]);
        close(pfd[1]);
        (void)setenv("GIT_TERMINAL_PROMPT", "0", 1);
        (void)setenv("LC_ALL", "C", 1);
        execvp(child_argv[0], child_argv);
        _exit(127);
    }
    free(child_argv);
    close(pfd[1]);
    size_t pos = 0u;
    char   buf[1024];
    for (;;) {
        ssize_t n = read(pfd[0], buf, sizeof(buf));
        if (n > 0) {
            if (out && pos + 1u < out_cap) {
                size_t take = (size_t)n;
                if (pos + take >= out_cap)
                    take = out_cap - 1u - pos;
                memcpy(out + pos, buf, take);
                pos += take;
                out[pos] = '\0';
            }
        } else if (n < 0 && errno == EINTR) {
            continue;
        } else {
            break;
        }
    }
    close(pfd[0]);
    int st = 0;
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {
    }
    return WIFEXITED(st) && WEXITSTATUS(st) == 0;
}

static void init_repo(const char* dir) {
    const char* a1[] = {"git", "init", "-b", "main"};
    const char* a2[] = {"git", "config", "user.name", "Bagit Test"};
    const char* a3[] = {"git", "config", "user.email", "bagit@example.com"};
    const char* a4[] = {"git", "config", "commit.gpgsign", "false"};
    const char* a5[] = {"git", "config", "core.hooksPath", "/dev/null"};
    SUMMA_TEST_ASSERT(run_git(dir, a1, 4u, nullptr, 0u));
    SUMMA_TEST_ASSERT(run_git(dir, a2, 4u, nullptr, 0u));
    SUMMA_TEST_ASSERT(run_git(dir, a3, 4u, nullptr, 0u));
    SUMMA_TEST_ASSERT(run_git(dir, a4, 4u, nullptr, 0u));
    SUMMA_TEST_ASSERT(run_git(dir, a5, 4u, nullptr, 0u));
}

static void write_repo_file(const char* dir, const char* rel, const char* content) {
    char path[BRED_PATH_CAP];
    snprintf(path, sizeof(path), "%.400s/%.100s", dir, rel);
    FILE* f = fopen(path, "wb");
    SUMMA_TEST_ASSERT(f != nullptr);
    if (f) {
        size_t len = strlen(content);
        SUMMA_TEST_ASSERT(fwrite(content, 1u, len, f) == len);
        fclose(f);
    }
}

static void commit_all(const char* dir, const char* msg) {
    const char* add[] = {"git", "add", "-A"};
    const char* ci[]  = {"git", "commit", "-m", msg};
    SUMMA_TEST_ASSERT(run_git(dir, add, 3u, nullptr, 0u));
    SUMMA_TEST_ASSERT(run_git(dir, ci, 4u, nullptr, 0u));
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

static void send_scroll(BredEditor* ed, float x, float y, float sy) {
    KmInputState in = {0};
    in.mouse_x      = x;
    in.mouse_y      = y;
    in.scroll_y     = sy;
    bred_editor_update(ed, &in);
}

/* ── Scheme Helpers ─────────────────────────────────────────────────────────── */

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

static long eval_int(BredEditor* ed, const char* expr) {
    char out[128] = {0};
    if (!bred_editor_eval_cstr(ed, expr, out, sizeof(out)))
        return -1;
    char*      end = nullptr;
    const long v   = strtol(out, &end, 10);
    return end == out ? -1 : v;
}

static long bagit_count(BredEditor* ed, const char* what) {
    char expr[96];
    snprintf(expr, sizeof(expr), "(bagit/count '%s)", what);
    return eval_int(ed, expr);
}

/* Line (from 1) of the first status row of that kind and section containing needle, or -1. */
static long find_row(BredEditor* ed, const char* kind, const char* sec, const char* needle) {
    char expr[256];
    snprintf(expr,
             sizeof(expr),
             "(bagit/find-row '%s %s%s %s%s%s)",
             kind,
             sec ? "'" : "",
             sec ? sec : "#f",
             needle ? "\"" : "",
             needle ? needle : "#f",
             needle ? "\"" : "");
    return eval_int(ed, expr);
}

static void goto_line(BredEditor* ed, long line) {
    char expr[64];
    snprintf(expr, sizeof(expr), "(bred/goto-line! %ld)", line);
    char out[64] = {0};
    SUMMA_TEST_ASSERT(bred_editor_eval_cstr(ed, expr, out, sizeof(out)));
}

static const char* active_name(BredEditor* ed) {
    return bred_editor_active_buffer(ed)->name;
}

static bool buf_contains(const BredBuffer* buf, const char* needle) {
    if (!buf || !needle)
        return false;
    for (size_t i = 0u; i < buf->line_count; ++i) {
        if (strstr(buf->lines[i].text, needle) != nullptr)
            return true;
    }
    return false;
}

static bool active_contains(BredEditor* ed, const char* needle) {
    return buf_contains(bred_editor_active_buffer(ed), needle);
}

/* Runs frames until the background git command ends. */
static bool wait_idle(BredEditor* ed) {
    char out[512] = {0};
    for (int i = 0; i < 1000; ++i) {
        if (bred_editor_eval_cstr(ed, "(bagit/running?)", out, sizeof(out)) && strcmp(out, "#f") == 0)
            return true;
        KmInputState in = {0};
        bred_editor_update(ed, &in);
        nanosleep(&(struct timespec){.tv_nsec = 10000000L}, nullptr);
    }
    if (bred_editor_eval_cstr(ed, "(bred/messages 10)", out, sizeof(out)))
        fprintf(stderr, "wait_idle timed out: %s\n", out);
    return false;
}

/* Clicks the middle of the first occurrence of needle in the window showing buffer name. */
static bool click_text(BagitTestEnvPtr env, const char* name, const char* needle) {
    BredEditor* ed = &env->ed;
    bred_editor_render(ed, &env->eng);
    const size_t idx = bred_editor_find_buffer(ed, name);
    for (size_t p = 0u; p < ed->pane_count; ++p) {
        const BredPane* pane = &ed->panes[p];
        if (pane->buffer_idx != idx)
            continue;
        const BredBuffer* buf = &ed->buffers[idx];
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
    }
    return false;
}

/* ── Test 1: Status, Sections, Navigation, Folding & Scheme API ─────────────── */

static void test_bagit_status_sections_navigation_folding_and_scheme_api(void) {
    SCOPED_DIR(dir, "bagit_status")
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(dir != nullptr && env != nullptr && env->eng_ok && env->ed_ok);
        BredEditor* ed = &env->ed;
        init_repo(dir);
        write_repo_file(dir, "hello.txt", "line1\nline2\n");
        commit_all(dir, "initial commit");
        write_repo_file(dir, "hello.txt", "line1\nline2 changed\n");
        write_repo_file(dir, "untracked.txt", "new file\n");

        /* Open file so C-x g detects repo root from active buffer. */
        char file_path[BRED_PATH_CAP];
        snprintf(file_path, sizeof(file_path), "%.400s/hello.txt", dir);
        bred_editor_open_file(ed, file_path);

        send_key(ed, 'x', KM_MOD_CTRL);
        send_char(ed, 'g');

        SUMMA_TEST_ASSERT_EQ_STR("*bagit*", active_name(ed));
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/buffer-mode)", "\"Bagit\""));
        SUMMA_TEST_ASSERT(active_contains(ed, "Head:"));
        SUMMA_TEST_ASSERT(active_contains(ed, "initial commit"));
        SUMMA_TEST_ASSERT(active_contains(ed, "Untracked files (1)"));
        SUMMA_TEST_ASSERT(active_contains(ed, "Unstaged changes (1)"));
        SUMMA_TEST_ASSERT(active_contains(ed, "Recent commits (1)"));

        /* Visibility levels 1..4 & S-TAB */
        send_char(ed, '4');
        SUMMA_TEST_ASSERT(active_contains(ed, "@@ "));
        SUMMA_TEST_ASSERT(active_contains(ed, "+line2 changed"));

        send_char(ed, '1');
        SUMMA_TEST_ASSERT(!active_contains(ed, "untracked.txt"));
        send_char(ed, '2');
        SUMMA_TEST_ASSERT(active_contains(ed, "untracked.txt"));
        SUMMA_TEST_ASSERT(!active_contains(ed, "@@ "));

        send_key(ed, KM_KEY_TAB, KM_MOD_SHIFT); /* cycle 2 -> 3 */
        SUMMA_TEST_ASSERT(eval_int(ed, "(bagit/visibility)") == 3);
        SUMMA_TEST_ASSERT(active_contains(ed, "@@ "));
        SUMMA_TEST_ASSERT(!active_contains(ed, "+line2 changed"));

        /* Fold file manually with TAB, verify refresh (g) preserves fold */
        const long file_row = find_row(ed, "file", "unstaged", "hello.txt");
        SUMMA_TEST_ASSERT(file_row > 0);
        goto_line(ed, file_row);
        send_key(ed, KM_KEY_TAB, 0u);
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bagit/file-folded? 'unstaged \"hello.txt\")"));
        send_char(ed, 'g');
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bagit/file-folded? 'unstaged \"hello.txt\")"));

        /* n/p and M-n/M-p navigation */
        goto_line(ed, find_row(ed, "section", "untracked", nullptr));
        send_key(ed, 'n', KM_MOD_ALT);
        SUMMA_TEST_ASSERT(eval_is(ed, "(bagit/row-kind (bred/point-line))", "section"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(bagit/row-section (bred/point-line))", "unstaged"));
        send_key(ed, 'p', KM_MOD_ALT);
        SUMMA_TEST_ASSERT(eval_is(ed, "(bagit/row-section (bred/point-line))", "untracked"));
        send_char(ed, 'n');
        SUMMA_TEST_ASSERT(eval_is(ed, "(bagit/row-kind (bred/point-line))", "file"));
        send_char(ed, 'p');
        SUMMA_TEST_ASSERT(eval_is(ed, "(bagit/row-kind (bred/point-line))", "section"));

        /* Scheme API */
        char out[256] = {};
        SUMMA_TEST_ASSERT(bred_editor_eval_cstr(ed, "(bagit/branch)", out, sizeof(out)));
        SUMMA_TEST_ASSERT(strstr(out, "main") != nullptr);
        SUMMA_TEST_ASSERT(bred_editor_eval_cstr(ed, "(bagit/repo-root)", out, sizeof(out)));
        SUMMA_TEST_ASSERT(strstr(out, "bagit_status_") != nullptr);
        SUMMA_TEST_ASSERT(eval_is(ed, "(bagit/running?)", "#f"));

        /* $ opens *bagit-process*, q returns from *bagit* */
        send_char(ed, '$');
        SUMMA_TEST_ASSERT_EQ_STR("*bagit-process*", active_name(ed));
        send_char(ed, 'q');
        send_char(ed, 'q');
        SUMMA_TEST_ASSERT(strcmp(active_name(ed), "*bagit*") != 0);
    }
}

/* ── Test 2: File, Hunk, Region Staging/Unstaging & Unborn Repo ─────────────── */

static void test_bagit_stage_unstage_file_hunk_region_and_unborn(void) {
    SCOPED_DIR(unborn_dir, "bagit_unborn")
    SCOPED_DIR(dir, "bagit_stage")
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(unborn_dir && dir && env && env->eng_ok && env->ed_ok);
        BredEditor* ed       = &env->ed;
        char        cmd[600] = {};

        /* Unborn (0-commit) repo: stage & unstage use git rm --cached */
        init_repo(unborn_dir);
        write_repo_file(unborn_dir, "first.txt", "hello\n");
        snprintf(cmd, sizeof(cmd), "(bagit/status! \"%s\")", unborn_dir);
        SUMMA_TEST_ASSERT(eval_ok(ed, cmd));
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bagit/unborn?)"));
        SUMMA_TEST_ASSERT(bagit_count(ed, "untracked") == 1);
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bagit/stage-all!)"));
        SUMMA_TEST_ASSERT(bagit_count(ed, "staged") == 1);
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bagit/unstage-all!)"));
        SUMMA_TEST_ASSERT(bagit_count(ed, "staged") == 0);
        SUMMA_TEST_ASSERT(bagit_count(ed, "untracked") == 1);

        /* Multi-hunk repo */
        init_repo(dir);
        write_repo_file(dir,
                        "multi.txt",
                        "L1\nL2\nL3\nL4\nL5\nL6\nL7\nL8\nL9\nL10\nL11\nL12\nL13\nL14\nL15\nL16\nL17\nL18\nL19\nL20\n");
        write_repo_file(dir, "whole.txt", "a\n");
        commit_all(dir, "base");

        write_repo_file(
            dir,
            "multi.txt",
            "L1\nL2_H1A\nL3_H1B\nL4\nL5\nL6\nL7\nL8\nL9\nL10\nL11\nL12\nL13\nL14\nL15\nL16\nL17\nL18_H2\nL19\nL20\n");
        write_repo_file(dir, "whole.txt", "b\n");
        snprintf(cmd, sizeof(cmd), "(bagit/status! \"%s\")", dir);
        SUMMA_TEST_ASSERT(eval_ok(ed, cmd));
        send_char(ed, '4');

        /* Stage whole file */
        const long wf = find_row(ed, "file", "unstaged", "whole.txt");
        SUMMA_TEST_ASSERT(wf > 0);
        goto_line(ed, wf);
        send_char(ed, 's');
        SUMMA_TEST_ASSERT(bagit_count(ed, "staged") == 1);
        const long swf = find_row(ed, "file", "staged", "whole.txt");
        SUMMA_TEST_ASSERT(swf > 0);
        goto_line(ed, swf);
        send_char(ed, 'u');
        SUMMA_TEST_ASSERT(bagit_count(ed, "staged") == 0);

        /* Stage single hunk (hunk 1: L18_H2) */
        send_char(ed, '4');
        const long h2 = find_row(ed, "hunk", "unstaged", "@@ -15");
        SUMMA_TEST_ASSERT(h2 > 0);
        goto_line(ed, h2);
        send_char(ed, 's');

        char        cached[1024] = {};
        const char* dc[]         = {"git", "diff", "--cached"};
        SUMMA_TEST_ASSERT(run_git(dir, dc, 3u, cached, sizeof(cached)));
        SUMMA_TEST_ASSERT(strstr(cached, "L18_H2") != nullptr);
        SUMMA_TEST_ASSERT(strstr(cached, "L2_H1A") == nullptr);

        /* Unstage single hunk */
        send_char(ed, '4');
        const long sh2 = find_row(ed, "hunk", "staged", "@@");
        SUMMA_TEST_ASSERT(sh2 > 0);
        goto_line(ed, sh2);
        send_char(ed, 'u');
        SUMMA_TEST_ASSERT(bagit_count(ed, "staged") == 0);

        /* Stage single marked line (+L2_H1A) inside multi-line hunk */
        send_char(ed, '4');
        const long add_line = find_row(ed, "diff", "unstaged", "+L2_H1A");
        SUMMA_TEST_ASSERT(add_line > 0);
        goto_line(ed, add_line);
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bred/set-mark!)"));
        send_char(ed, 's');

        SUMMA_TEST_ASSERT(run_git(dir, dc, 3u, cached, sizeof(cached)));
        SUMMA_TEST_ASSERT(strstr(cached, "+L2_H1A") != nullptr);
        SUMMA_TEST_ASSERT(strstr(cached, "+L3_H1B") == nullptr);
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/region-active?)", "#f"));

        /* Unstage single marked line (+L2_H1A) */
        send_char(ed, '4');
        const long s_add = find_row(ed, "diff", "staged", "+L2_H1A");
        SUMMA_TEST_ASSERT(s_add > 0);
        goto_line(ed, s_add);
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bred/set-mark!)"));
        send_char(ed, 'u');
        SUMMA_TEST_ASSERT(run_git(dir, dc, 3u, cached, sizeof(cached)));
        SUMMA_TEST_ASSERT(strstr(cached, "+L2_H1A") == nullptr);

        /* S / U stage-all / unstage-all */
        send_char(ed, 'S');
        SUMMA_TEST_ASSERT(bagit_count(ed, "staged") == 2);
        send_char(ed, 'U');
        SUMMA_TEST_ASSERT(bagit_count(ed, "staged") == 0);
    }
}

/* ── Test 3: Discard Confirm & Commit / Amend / Extend / Reword ─────────────── */

static void test_bagit_discard_confirm_and_commit_amend_extend_reword(void) {
    SCOPED_DIR(dir, "bagit_commit")
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(dir && env && env->eng_ok && env->ed_ok);
        BredEditor* ed       = &env->ed;
        char        cmd[600] = {};
        init_repo(dir);
        write_repo_file(dir, "a.txt", "v1\n");
        commit_all(dir, "first");
        write_repo_file(dir, "a.txt", "v2\n");
        write_repo_file(dir, "junk.txt", "temp\n");

        snprintf(cmd, sizeof(cmd), "(bagit/status! \"%s\")", dir);
        SUMMA_TEST_ASSERT(eval_ok(ed, cmd));

        /* Discard cancel (n) keeps file, confirm (y) deletes untracked & reverts tracked */
        const long uf = find_row(ed, "file", "untracked", "junk.txt");
        SUMMA_TEST_ASSERT(uf > 0);
        goto_line(ed, uf);
        send_char(ed, 'k');
        SUMMA_TEST_ASSERT(ed->mini_mode != BRED_MINI_NONE);
        send_char(ed, 'n');
        SUMMA_TEST_ASSERT(ed->mini_mode == BRED_MINI_NONE);
        SUMMA_TEST_ASSERT(bagit_count(ed, "untracked") == 1);

        send_char(ed, 'k');
        send_char(ed, 'y');
        SUMMA_TEST_ASSERT(bagit_count(ed, "untracked") == 0);

        goto_line(ed, find_row(ed, "file", "unstaged", "a.txt"));
        send_char(ed, 'k');
        send_char(ed, 'y');
        SUMMA_TEST_ASSERT(bagit_count(ed, "unstaged") == 0);

        /* Commit with -s signoff: test abort (C-c C-k) then commit (C-c C-c) */
        write_repo_file(dir, "a.txt", "v3\n");
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bagit/refresh!)"));
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bagit/stage-all!)"));

        send_char(ed, 'c');
        SUMMA_TEST_ASSERT(eval_is(ed, "bagit/menu", "commit"));
        SUMMA_TEST_ASSERT_EQ_STR("*bagit-menu*", active_name(ed));
        send_char(ed, '-');
        send_char(ed, 's');
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bagit/flag 'commit-signoff)"));
        send_char(ed, 'c');
        SUMMA_TEST_ASSERT(eval_is(ed, "bagit/menu", "#f"));
        SUMMA_TEST_ASSERT_EQ_STR("*bagit-commit*", active_name(ed));
        send_key(ed, 'c', KM_MOD_CTRL);
        send_key(ed, 'k', KM_MOD_CTRL);
        SUMMA_TEST_ASSERT_EQ_STR("*bagit*", active_name(ed));

        /* C-g closes a menu */
        send_char(ed, 'c');
        SUMMA_TEST_ASSERT(eval_is(ed, "bagit/menu", "commit"));
        send_key(ed, 'g', KM_MOD_CTRL);
        SUMMA_TEST_ASSERT(eval_is(ed, "bagit/menu", "#f"));
        SUMMA_TEST_ASSERT_EQ_STR("*bagit*", active_name(ed));

        send_char(ed, 'c');
        send_char(ed, 'c');
        send_text(ed, "feat: add v3");
        send_key(ed, 'c', KM_MOD_CTRL);
        send_key(ed, 'c', KM_MOD_CTRL);
        SUMMA_TEST_ASSERT_EQ_STR("*bagit*", active_name(ed));

        char        log_buf[1024] = {};
        const char* lg[]          = {"git", "log", "-1", "--format=%B"};
        SUMMA_TEST_ASSERT(run_git(dir, lg, 4u, log_buf, sizeof(log_buf)));
        SUMMA_TEST_ASSERT(strstr(log_buf, "feat: add v3") != nullptr);
        SUMMA_TEST_ASSERT(strstr(log_buf, "Signed-off-by: Bagit Test") != nullptr);

        /* Extend (c e) */
        write_repo_file(dir, "b.txt", "ext\n");
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bagit/refresh!)"));
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bagit/stage-all!)"));
        send_char(ed, 'c');
        send_char(ed, 'e');
        const char* cnt_a[] = {"git", "rev-list", "--count", "HEAD"};
        SUMMA_TEST_ASSERT(run_git(dir, cnt_a, 4u, log_buf, sizeof(log_buf)));
        SUMMA_TEST_ASSERT(log_buf[0] == '2');

        /* Reword (c w) */
        send_char(ed, 'c');
        send_char(ed, 'w');
        SUMMA_TEST_ASSERT_EQ_STR("*bagit-commit*", active_name(ed));
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/buffer-mode)", "\"Bagit-Commit\""));
        SUMMA_TEST_ASSERT(
            eval_ok(ed, "(bred/set-buffer-text! \"chore: reworded message\\n\\n# ignored comment\\n\")"));
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bagit/commit-finish!)"));
        SUMMA_TEST_ASSERT(run_git(dir, lg, 4u, log_buf, sizeof(log_buf)));
        SUMMA_TEST_ASSERT(strstr(log_buf, "chore: reworded message") != nullptr);
        SUMMA_TEST_ASSERT(strstr(log_buf, "ignored comment") == nullptr);

        /* Amend (c a) */
        write_repo_file(dir, "c.txt", "amend\n");
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bagit/refresh!)"));
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bagit/stage-all!)"));
        send_char(ed, 'c');
        send_char(ed, 'a');
        SUMMA_TEST_ASSERT(active_contains(ed, "chore: reworded message"));
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bred/set-buffer-text! \"feat: amended final\\n\")"));
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bagit/commit-finish!)"));
        SUMMA_TEST_ASSERT(run_git(dir, lg, 4u, log_buf, sizeof(log_buf)));
        SUMMA_TEST_ASSERT(strstr(log_buf, "feat: amended final") != nullptr);
    }
}

/* ── Test 4: Branches, Stashes, Log, Diff, Merge, Cherry-pick, Reset, Remote ── */

static void test_bagit_branches_stashes_log_diff_merge_cherry_reset_and_local_remote(void) {
    SCOPED_DIR(remote_dir, "bagit_remote")
    SCOPED_DIR(dir, "bagit_ops")
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(remote_dir && dir && env && env->eng_ok && env->ed_ok);
        BredEditor* ed       = &env->ed;
        char        cmd[600] = {};
        const char* bare[]   = {"git", "init", "--bare", "-b", "main"};
        SUMMA_TEST_ASSERT(run_git(remote_dir, bare, 5u, nullptr, 0u));

        init_repo(dir);
        const char* add_rem[] = {"git", "remote", "add", "origin", remote_dir};
        SUMMA_TEST_ASSERT(run_git(dir, add_rem, 5u, nullptr, 0u));
        write_repo_file(dir, "f.txt", "root\n");
        commit_all(dir, "root commit");

        snprintf(cmd, sizeof(cmd), "(bagit/status! \"%s\")", dir);
        SUMMA_TEST_ASSERT(eval_ok(ed, cmd));

        /* Push with -u in the background */
        SUMMA_TEST_ASSERT(
            eval_ok(ed, "(begin (bagit/set-flag! 'push-set-upstream #t) (bagit/push \"origin\" \"main\"))"));
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bagit/running?)"));
        SUMMA_TEST_ASSERT(wait_idle(ed));
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bagit/last-ok?)"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(bagit/upstream)", "\"origin/main\""));
        SUMMA_TEST_ASSERT(active_contains(ed, "Merge:    origin/main"));

        /* Fetch & Pull in the background */
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bagit/fetch #t)"));
        SUMMA_TEST_ASSERT(wait_idle(ed));
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bagit/pull #f #f)"));
        SUMMA_TEST_ASSERT(wait_idle(ed));
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bagit/last-ok?)"));

        /* Branch create/checkout/new/rename/delete */
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bagit/branch-create \"feat\" #t)"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(bagit/branch)", "\"feat\""));
        write_repo_file(dir, "feat.txt", "hello feat\n");
        commit_all(dir, "feat commit");
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bagit/branch-create \"tmp-b\" #f)"));
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bagit/branch-rename \"tmp-b\" \"tmp-b2\")"));
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bagit/branch-delete \"tmp-b2\")"));

        /* Stash push / apply / drop */
        write_repo_file(dir, "f.txt", "dirty work\n");
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bagit/refresh!)"));
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bagit/stash-push \"wip\" #f)"));
        SUMMA_TEST_ASSERT(bagit_count(ed, "stashes") == 1);
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bagit/stash-apply \"stash@{0}\" #f)"));
        SUMMA_TEST_ASSERT(bagit_count(ed, "stashes") == 1);
        SUMMA_TEST_ASSERT(bagit_count(ed, "unstaged") == 1);
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bagit/stash-drop-request \"stash@{0}\")"));
        send_char(ed, 'y');
        SUMMA_TEST_ASSERT(bagit_count(ed, "stashes") == 0);

        /* Discard dirty f.txt, merge feat into main */
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bagit/reset \"--hard\" \"HEAD\")"));
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bagit/checkout \"main\")"));
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bagit/merge \"feat\")"));
        SUMMA_TEST_ASSERT(bagit_count(ed, "recent") == 2);

        /* Log + RET opens *bagit-diff* with git show */
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bagit/show-log #t #t)"));
        SUMMA_TEST_ASSERT_EQ_STR("*bagit-log*", active_name(ed));
        goto_line(ed, 3);
        send_key(ed, KM_KEY_ENTER, 0u);
        SUMMA_TEST_ASSERT_EQ_STR("*bagit-diff*", active_name(ed));
        SUMMA_TEST_ASSERT(active_contains(ed, "feat commit"));

        /* RET on an added line of the diff visits the file there */
        SUMMA_TEST_ASSERT(eval_ok(ed,
                                  "(let loop ((n 1)) (cond ((> n (bred/line-count)) #f)"
                                  " ((begin (bred/goto-line! n) (string=? (bred/current-line) \"+hello feat\")) #t)"
                                  " (else (loop (+ n 1)))))"));
        send_key(ed, KM_KEY_ENTER, 0u);
        SUMMA_TEST_ASSERT_EQ_STR("feat.txt", active_name(ed));
        SUMMA_TEST_ASSERT(eval_int(ed, "(bred/point-line)") == 1);
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bred/switch-buffer! \"*bagit*\")"));

        /* Cherry-pick & Soft/Mixed Reset */
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bagit/branch-create \"side\" #t)"));
        write_repo_file(dir, "side.txt", "cp\n");
        commit_all(dir, "side commit");
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bagit/checkout \"main\")"));
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bagit/cherry-pick \"side\")"));
        SUMMA_TEST_ASSERT(bagit_count(ed, "recent") == 3);
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bagit/reset \"--soft\" \"HEAD~1\")"));
        SUMMA_TEST_ASSERT(bagit_count(ed, "staged") == 1);
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bagit/reset \"--mixed\" \"HEAD\")"));
        SUMMA_TEST_ASSERT(bagit_count(ed, "staged") == 0);
        SUMMA_TEST_ASSERT(bagit_count(ed, "untracked") == 1);

        /* Rebase */
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bagit/checkout \"feat\")"));
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bagit/rebase \"main\")"));

        /* Diff view */
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bagit/show-diff \"HEAD~1..HEAD\")"));
        SUMMA_TEST_ASSERT_EQ_STR("*bagit-diff*", active_name(ed));
        SUMMA_TEST_ASSERT(active_contains(ed, "feat.txt"));

        /* The process log recorded the commands */
        send_char(ed, '$');
        SUMMA_TEST_ASSERT_EQ_STR("*bagit-process*", active_name(ed));
        SUMMA_TEST_ASSERT(active_contains(ed, "$ git cherry-pick side (exit 0)"));
    }
}

/* ── Test 5: Mouse Controls (Toolbar, Chevrons, Inline Pills, Menus, Scroll) ── */

static void test_bagit_mouse_controls_toolbar_chevrons_row_pills_and_popup(void) {
    SCOPED_DIR(dir, "bagit_mouse")
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(dir && env && env->eng_ok && env->ed_ok);
        BredEditor* ed       = &env->ed;
        char        cmd[600] = {};
        init_repo(dir);
        write_repo_file(dir, "m.txt", "one\ntwo\nthree\nfour\n");
        commit_all(dir, "mouse base");
        write_repo_file(dir, "m.txt", "one\ntwo edited\nthree\nfour\n");
        write_repo_file(dir, "extra.txt", "stash me\n");
        commit_all(dir, "stash base");
        write_repo_file(dir, "m.txt", "one\ntwo edited again\nthree\nfour\n");

        snprintf(cmd, sizeof(cmd), "(bagit/status! \"%s\")", dir);
        SUMMA_TEST_ASSERT(eval_ok(ed, cmd));

        /* Click the Unstaged section header to collapse, then again to expand */
        SUMMA_TEST_ASSERT(click_text(env, "*bagit*", "Unstaged changes"));
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bagit/section-folded? 'unstaged)"));
        SUMMA_TEST_ASSERT(click_text(env, "*bagit*", "Unstaged changes"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(bagit/section-folded? 'unstaged)", "#f"));

        /* Click the chevron of the file to unfold its hunks */
        SUMMA_TEST_ASSERT(click_text(env, "*bagit*", "> modified"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(bagit/file-folded? 'unstaged \"m.txt\")", "#f"));
        SUMMA_TEST_ASSERT(active_contains(ed, "@@ "));

        /* Click inline [Stage] pill on unstaged file, then [Unstage] on the staged one */
        SUMMA_TEST_ASSERT(click_text(env, "*bagit*", "[Stage]"));
        SUMMA_TEST_ASSERT(bagit_count(ed, "staged") == 1);
        SUMMA_TEST_ASSERT(click_text(env, "*bagit*", "[Unstage]"));
        SUMMA_TEST_ASSERT(bagit_count(ed, "staged") == 0);

        /* Expand to level 4, RET on diff line '+two edited again' -> opens m.txt at line 2 */
        send_char(ed, '4');
        goto_line(ed, find_row(ed, "diff", "unstaged", "+two edited again"));
        send_key(ed, KM_KEY_ENTER, 0u);
        SUMMA_TEST_ASSERT_EQ_STR("m.txt", active_name(ed));
        SUMMA_TEST_ASSERT(bred_editor_active_pane(ed)->cursor_line == 1u); /* line 2 (0-based 1) */

        /* Back to *bagit*: toolbar Commit -> signoff switch -> Commit action -> Abort button */
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bred/switch-buffer! \"*bagit*\")"));
        SUMMA_TEST_ASSERT(click_text(env, "*bagit*", "[Commit]"));
        SUMMA_TEST_ASSERT(eval_is(ed, "bagit/menu", "commit"));
        SUMMA_TEST_ASSERT(click_text(env, "*bagit-menu*", "signoff"));
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bagit/flag 'commit-signoff)"));
        SUMMA_TEST_ASSERT(click_text(env, "*bagit-menu*", "c   Commit"));
        SUMMA_TEST_ASSERT_EQ_STR("*bagit-commit*", active_name(ed));
        SUMMA_TEST_ASSERT(click_text(env, "*bagit-commit*", "[Abort]"));
        SUMMA_TEST_ASSERT_EQ_STR("*bagit*", active_name(ed));

        /* Toolbar Refresh, and a menu closed with its Close line */
        SUMMA_TEST_ASSERT(click_text(env, "*bagit*", "[Refresh]"));
        SUMMA_TEST_ASSERT(click_text(env, "*bagit*", "[Log]"));
        SUMMA_TEST_ASSERT(eval_is(ed, "bagit/menu", "log"));
        SUMMA_TEST_ASSERT(click_text(env, "*bagit-menu*", "q   Close"));
        SUMMA_TEST_ASSERT(eval_is(ed, "bagit/menu", "#f"));

        /* Mouse wheel scrolling doesn't crash */
        BredPane* ap = bred_editor_active_pane(ed);
        send_scroll(ed, ap->rect.x + 100.0f, ap->rect.y + 100.0f, -1.0f);
    }
}

/* ── Test 6: Reloading bagit code changes the running editor ────────────────── */

static void test_bagit_reload_changes_behavior(void) {
    SCOPED_DIR(dir, "bagit_reload")
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(dir && env && env->eng_ok && env->ed_ok);
        BredEditor* ed       = &env->ed;
        char        cmd[600] = {};
        init_repo(dir);
        write_repo_file(dir, "r.txt", "r\n");
        commit_all(dir, "reload base");

        snprintf(cmd, sizeof(cmd), "(bagit/status! \"%s\")", dir);
        SUMMA_TEST_ASSERT(eval_ok(ed, cmd));
        SUMMA_TEST_ASSERT(active_contains(ed, "Head:     main"));

        /* A changed bagit file, loaded over the running one, takes effect on the next refresh. */
        char patch[600];
        snprintf(patch, sizeof(patch), "%s/patch.scm", dir);
        FILE* f = fopen(patch, "wb");
        SUMMA_TEST_ASSERT(f != nullptr);
        if (f) {
            fputs("(define (bagit/header-lines) (list \"Head:     RELOADED\"))\n", f);
            fclose(f);
        }
        snprintf(cmd, sizeof(cmd), "(bred/load-file \"%.500s\")", patch);
        SUMMA_TEST_ASSERT(eval_ok(ed, cmd));
        send_char(ed, 'g');
        SUMMA_TEST_ASSERT(active_contains(ed, "RELOADED"));

        /* Loading the shipped files again restores them and keeps the repository state. */
        SUMMA_TEST_ASSERT(eval_ok(ed, "(bred/load-file \"bagit/main.scm\")"));
        send_char(ed, 'g');
        SUMMA_TEST_ASSERT(!active_contains(ed, "RELOADED"));
        SUMMA_TEST_ASSERT(active_contains(ed, "Head:     main"));
        SUMMA_TEST_ASSERT(bred_editor_eval_cstr(ed, "(bagit/repo-root)", cmd, sizeof(cmd)));
        SUMMA_TEST_ASSERT(strstr(cmd, "bagit_reload_") != nullptr);
        SUMMA_TEST_ASSERT(strstr(ed->buffers[bred_editor_find_buffer(ed, "*bagit*")].lines[0].text, "[Refresh]"));
    }
}

int main(int argc, char** argv) {
    summa_test_begin("bred_bagit", argc, argv);
    SUMMA_TEST_RUN(test_bagit_status_sections_navigation_folding_and_scheme_api);
    SUMMA_TEST_RUN(test_bagit_stage_unstage_file_hunk_region_and_unborn);
    SUMMA_TEST_RUN(test_bagit_discard_confirm_and_commit_amend_extend_reword);
    SUMMA_TEST_RUN(test_bagit_branches_stashes_log_diff_merge_cherry_reset_and_local_remote);
    SUMMA_TEST_RUN(test_bagit_mouse_controls_toolbar_chevrons_row_pills_and_popup);
    SUMMA_TEST_RUN(test_bagit_reload_changes_behavior);
    return summa_test_end();
}
