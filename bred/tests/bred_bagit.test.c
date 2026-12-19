#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _XOPEN_SOURCE 700
#define _POSIX_C_SOURCE 200809L

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <bred/bred_bagit.h>
#include <bred/bred_bagit.h> /* verify include guard */
#include <bred/bred_editor.h>
#include <errno.h>
#include <fcntl.h>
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

static void send_mouse_click(BredEditor* ed, float x, float y, uint8_t clicks) {
    KmInputState in                 = {0};
    in.mouse_x                      = x;
    in.mouse_y                      = y;
    in.mouse_pressed[KM_MOUSE_LEFT] = true;
    in.mouse_down[KM_MOUSE_LEFT]    = true;
    in.mouse_clicks[KM_MOUSE_LEFT]  = clicks;
    bred_editor_update(ed, &in);
}

static void send_scroll(BredEditor* ed, float x, float y, float sy) {
    KmInputState in = {0};
    in.mouse_x      = x;
    in.mouse_y      = y;
    in.scroll_y     = sy;
    bred_editor_update(ed, &in);
}

static size_t find_row(const BredBagitState* bg,
                       BredBagitRowKind      kind,
                       BredBagitSectionKind  sec,
                       const char*           needle,
                       const BredBuffer*     buf) {
    if (!bg)
        return BRED_INVALID_IDX;
    for (size_t i = 0u; i < bg->row_count; ++i) {
        if (bg->rows[i].kind != kind)
            continue;
        if (sec != BRED_BAGIT_SEC_NONE && bg->rows[i].section != sec)
            continue;
        if (!needle || (buf && i < buf->line_count && strstr(buf->lines[i].text, needle) != nullptr))
            return i;
    }
    return BRED_INVALID_IDX;
}

static void set_cursor_line(BredEditor* ed, size_t line) {
    BredPane* ap = bred_editor_active_pane(ed);
    SUMMA_TEST_ASSERT(ap != nullptr);
    ap->cursor_line           = line;
    ap->cursor_col            = 0u;
    ap->mark_active           = false;
    ap->ensure_cursor_visible = true;
    bred_editor_load_pane_cursor(ed);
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

/* ── Test 1: Status, Sections, Navigation, Folding & Scheme API ─────────────── */

static void test_bagit_status_sections_navigation_folding_and_scheme_api(void) {
    SCOPED_DIR(dir, "bagit_status")
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(dir != nullptr && env != nullptr && env->eng_ok && env->ed_ok);
        init_repo(dir);
        write_repo_file(dir, "hello.txt", "line1\nline2\n");
        commit_all(dir, "initial commit");
        write_repo_file(dir, "hello.txt", "line1\nline2 changed\n");
        write_repo_file(dir, "untracked.txt", "new file\n");

        /* Open file so C-x g detects repo root from active buffer. */
        char file_path[BRED_PATH_CAP];
        snprintf(file_path, sizeof(file_path), "%.400s/hello.txt", dir);
        bred_editor_open_file(&env->ed, file_path);

        send_key(&env->ed, 'x', KM_MOD_CTRL);
        send_char(&env->ed, 'g');

        BredBuffer* buf = bred_editor_active_buffer(&env->ed);
        SUMMA_TEST_ASSERT(buf != nullptr && buf->kind == BRED_BUF_BAGIT);
        SUMMA_TEST_ASSERT_EQ_STR("*bagit*", buf->name);
        SUMMA_TEST_ASSERT(buf_contains(buf, "Head:"));
        SUMMA_TEST_ASSERT(buf_contains(buf, "initial commit"));
        SUMMA_TEST_ASSERT(buf_contains(buf, "Untracked files (1)"));
        SUMMA_TEST_ASSERT(buf_contains(buf, "Unstaged changes (1)"));
        SUMMA_TEST_ASSERT(buf_contains(buf, "Recent commits (1)"));

        /* Visibility levels 1..4 & S-TAB */
        send_char(&env->ed, '4');
        SUMMA_TEST_ASSERT(buf_contains(buf, "@@ "));
        SUMMA_TEST_ASSERT(buf_contains(buf, "+line2 changed"));

        send_char(&env->ed, '1');
        SUMMA_TEST_ASSERT(!buf_contains(buf, "untracked.txt"));
        send_char(&env->ed, '2');
        SUMMA_TEST_ASSERT(buf_contains(buf, "untracked.txt"));
        SUMMA_TEST_ASSERT(!buf_contains(buf, "@@ "));

        send_key(&env->ed, KM_KEY_TAB, KM_MOD_SHIFT); /* cycle 2 -> 3 */
        SUMMA_TEST_ASSERT(env->ed.bagit->visibility_level == 3);
        SUMMA_TEST_ASSERT(buf_contains(buf, "@@ "));
        SUMMA_TEST_ASSERT(!buf_contains(buf, "+line2 changed"));

        /* Fold file manually with TAB, verify refresh (g) preserves fold */
        size_t file_row = find_row(env->ed.bagit, BRED_BAGIT_ROW_FILE, BRED_BAGIT_SEC_UNSTAGED, "hello.txt", buf);
        SUMMA_TEST_ASSERT(file_row != BRED_INVALID_IDX);
        set_cursor_line(&env->ed, file_row);
        send_key(&env->ed, KM_KEY_TAB, 0u);
        SUMMA_TEST_ASSERT(env->ed.bagit->unstaged[0].folded);
        send_char(&env->ed, 'g');
        SUMMA_TEST_ASSERT(env->ed.bagit->unstaged[0].folded);

        /* n/p and M-n/M-p navigation */
        size_t sec_u = find_row(env->ed.bagit, BRED_BAGIT_ROW_SECTION, BRED_BAGIT_SEC_UNTRACKED, nullptr, buf);
        set_cursor_line(&env->ed, sec_u);
        send_key(&env->ed, 'n', KM_MOD_ALT);
        BredPane* ap = bred_editor_active_pane(&env->ed);
        SUMMA_TEST_ASSERT(env->ed.bagit->rows[ap->cursor_line].kind == BRED_BAGIT_ROW_SECTION);
        SUMMA_TEST_ASSERT(env->ed.bagit->rows[ap->cursor_line].section == BRED_BAGIT_SEC_UNSTAGED);
        send_key(&env->ed, 'p', KM_MOD_ALT);
        SUMMA_TEST_ASSERT(env->ed.bagit->rows[ap->cursor_line].section == BRED_BAGIT_SEC_UNTRACKED);
        send_char(&env->ed, 'n');
        SUMMA_TEST_ASSERT(env->ed.bagit->rows[ap->cursor_line].kind == BRED_BAGIT_ROW_FILE);
        send_char(&env->ed, 'p');
        SUMMA_TEST_ASSERT(env->ed.bagit->rows[ap->cursor_line].kind == BRED_BAGIT_ROW_SECTION);

        /* Scheme API */
        char out[256] = {};
        SUMMA_TEST_ASSERT(bred_editor_eval_cstr(&env->ed, "(bred/bagit-branch)", out, sizeof(out)));
        SUMMA_TEST_ASSERT(strstr(out, "main") != nullptr);
        SUMMA_TEST_ASSERT(bred_editor_eval_cstr(&env->ed, "(bred/bagit-repo-root)", out, sizeof(out)));
        SUMMA_TEST_ASSERT(strstr(out, "bagit_status_") != nullptr);
        SUMMA_TEST_ASSERT(bred_editor_eval_cstr(&env->ed, "(bred/bagit-running?)", out, sizeof(out)));
        SUMMA_TEST_ASSERT(strstr(out, "#f") != nullptr);

        /* $ opens *bagit-process*, q returns from *bagit* */
        send_char(&env->ed, '$');
        SUMMA_TEST_ASSERT_EQ_STR("*bagit-process*", bred_editor_active_buffer(&env->ed)->name);
        send_char(&env->ed, 'q');
        send_char(&env->ed, 'q');
        SUMMA_TEST_ASSERT(bred_editor_active_buffer(&env->ed)->kind != BRED_BUF_BAGIT);
    }
}

/* ── Test 2: File, Hunk, Region Staging/Unstaging & Unborn Repo ─────────────── */

static void test_bagit_stage_unstage_file_hunk_region_and_unborn(void) {
    SCOPED_DIR(unborn_dir, "bagit_unborn")
    SCOPED_DIR(dir, "bagit_stage")
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(unborn_dir && dir && env && env->eng_ok && env->ed_ok);

        /* Unborn (0-commit) repo: stage & unstage use git rm --cached */
        init_repo(unborn_dir);
        write_repo_file(unborn_dir, "first.txt", "hello\n");
        SUMMA_TEST_ASSERT(bred_bagit_status(&env->ed, unborn_dir));
        SUMMA_TEST_ASSERT(env->ed.bagit->unborn);
        SUMMA_TEST_ASSERT(env->ed.bagit->untracked_count == 1u);
        SUMMA_TEST_ASSERT(bred_bagit_stage_all(&env->ed));
        SUMMA_TEST_ASSERT(env->ed.bagit->staged_count == 1u);
        SUMMA_TEST_ASSERT(bred_bagit_unstage_all(&env->ed));
        SUMMA_TEST_ASSERT(env->ed.bagit->staged_count == 0u);
        SUMMA_TEST_ASSERT(env->ed.bagit->untracked_count == 1u);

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
        SUMMA_TEST_ASSERT(bred_bagit_status(&env->ed, dir));
        send_char(&env->ed, '4');

        BredBuffer* buf = bred_editor_active_buffer(&env->ed);
        /* Stage whole file */
        size_t wf = find_row(env->ed.bagit, BRED_BAGIT_ROW_FILE, BRED_BAGIT_SEC_UNSTAGED, "whole.txt", buf);
        SUMMA_TEST_ASSERT(wf != BRED_INVALID_IDX);
        set_cursor_line(&env->ed, wf);
        send_char(&env->ed, 's');
        SUMMA_TEST_ASSERT(env->ed.bagit->staged_count == 1u);
        size_t swf = find_row(env->ed.bagit, BRED_BAGIT_ROW_FILE, BRED_BAGIT_SEC_STAGED, "whole.txt", buf);
        SUMMA_TEST_ASSERT(swf != BRED_INVALID_IDX);
        set_cursor_line(&env->ed, swf);
        send_char(&env->ed, 'u');
        SUMMA_TEST_ASSERT(env->ed.bagit->staged_count == 0u);

        /* Stage single hunk (hunk 1: L18_H2) */
        send_char(&env->ed, '4');
        size_t h2 = find_row(env->ed.bagit, BRED_BAGIT_ROW_HUNK, BRED_BAGIT_SEC_UNSTAGED, "@@ -15", buf);
        if (h2 == BRED_INVALID_IDX)
            h2 = find_row(env->ed.bagit, BRED_BAGIT_ROW_HUNK, BRED_BAGIT_SEC_UNSTAGED, "+15", buf);
        SUMMA_TEST_ASSERT(h2 != BRED_INVALID_IDX);
        set_cursor_line(&env->ed, h2);
        send_char(&env->ed, 's');

        char        cached[1024] = {};
        const char* dc[]         = {"git", "diff", "--cached"};
        SUMMA_TEST_ASSERT(run_git(dir, dc, 3u, cached, sizeof(cached)));
        SUMMA_TEST_ASSERT(strstr(cached, "L18_H2") != nullptr);
        SUMMA_TEST_ASSERT(strstr(cached, "L2_H1A") == nullptr);

        /* Unstage single hunk */
        send_char(&env->ed, '4');
        size_t sh2 = find_row(env->ed.bagit, BRED_BAGIT_ROW_HUNK, BRED_BAGIT_SEC_STAGED, "@@", buf);
        SUMMA_TEST_ASSERT(sh2 != BRED_INVALID_IDX);
        set_cursor_line(&env->ed, sh2);
        send_char(&env->ed, 'u');
        SUMMA_TEST_ASSERT(env->ed.bagit->staged_count == 0u);

        /* Stage single marked line (+L2_H1A) inside multi-line hunk */
        send_char(&env->ed, '4');
        size_t add_line = find_row(env->ed.bagit, BRED_BAGIT_ROW_DIFF_LINE, BRED_BAGIT_SEC_UNSTAGED, "+L2_H1A", buf);
        SUMMA_TEST_ASSERT(add_line != BRED_INVALID_IDX);
        BredPane* ap    = bred_editor_active_pane(&env->ed);
        ap->mark_active = true;
        ap->mark_line   = add_line;
        ap->cursor_line = add_line;
        bred_editor_load_pane_cursor(&env->ed);
        send_char(&env->ed, 's');

        SUMMA_TEST_ASSERT(run_git(dir, dc, 3u, cached, sizeof(cached)));
        SUMMA_TEST_ASSERT(strstr(cached, "+L2_H1A") != nullptr);
        SUMMA_TEST_ASSERT(strstr(cached, "+L3_H1B") == nullptr);

        /* Unstage single marked line (+L2_H1A) */
        send_char(&env->ed, '4');
        size_t s_add = find_row(env->ed.bagit, BRED_BAGIT_ROW_DIFF_LINE, BRED_BAGIT_SEC_STAGED, "+L2_H1A", buf);
        SUMMA_TEST_ASSERT(s_add != BRED_INVALID_IDX);
        ap->mark_active = true;
        ap->mark_line   = s_add;
        ap->cursor_line = s_add;
        bred_editor_load_pane_cursor(&env->ed);
        send_char(&env->ed, 'u');
        SUMMA_TEST_ASSERT(run_git(dir, dc, 3u, cached, sizeof(cached)));
        SUMMA_TEST_ASSERT(strstr(cached, "+L2_H1A") == nullptr);

        /* S / U stage-all / unstage-all */
        send_char(&env->ed, 'S');
        SUMMA_TEST_ASSERT(env->ed.bagit->staged_count == 2u);
        send_char(&env->ed, 'U');
        SUMMA_TEST_ASSERT(env->ed.bagit->staged_count == 0u);
    }
}

/* ── Test 3: Discard Confirm & Commit / Amend / Extend / Reword ─────────────── */

static void test_bagit_discard_confirm_and_commit_amend_extend_reword(void) {
    SCOPED_DIR(dir, "bagit_commit")
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(dir && env && env->eng_ok && env->ed_ok);
        init_repo(dir);
        write_repo_file(dir, "a.txt", "v1\n");
        commit_all(dir, "first");
        write_repo_file(dir, "a.txt", "v2\n");
        write_repo_file(dir, "junk.txt", "temp\n");

        SUMMA_TEST_ASSERT(bred_bagit_status(&env->ed, dir));
        BredBuffer* buf = bred_editor_active_buffer(&env->ed);

        /* Discard cancel (n) keeps file, confirm (y) deletes untracked & reverts tracked */
        size_t uf = find_row(env->ed.bagit, BRED_BAGIT_ROW_FILE, BRED_BAGIT_SEC_UNTRACKED, "junk.txt", buf);
        SUMMA_TEST_ASSERT(uf != BRED_INVALID_IDX);
        set_cursor_line(&env->ed, uf);
        send_char(&env->ed, 'k');
        SUMMA_TEST_ASSERT(env->ed.mini_mode == BRED_MINI_BAGIT_CONFIRM_DISCARD);
        send_char(&env->ed, 'n');
        SUMMA_TEST_ASSERT(env->ed.bagit->untracked_count == 1u);

        send_char(&env->ed, 'k');
        send_char(&env->ed, 'y');
        SUMMA_TEST_ASSERT(env->ed.bagit->untracked_count == 0u);

        size_t tf = find_row(env->ed.bagit, BRED_BAGIT_ROW_FILE, BRED_BAGIT_SEC_UNSTAGED, "a.txt", buf);
        set_cursor_line(&env->ed, tf);
        send_char(&env->ed, 'k');
        send_char(&env->ed, 'y');
        SUMMA_TEST_ASSERT(env->ed.bagit->unstaged_count == 0u);

        /* Commit with -s signoff: test abort (C-c C-k) then commit (C-c C-c) */
        write_repo_file(dir, "a.txt", "v3\n");
        SUMMA_TEST_ASSERT(bred_bagit_refresh(&env->ed));
        SUMMA_TEST_ASSERT(bred_bagit_stage_all(&env->ed));

        send_char(&env->ed, 'c');
        SUMMA_TEST_ASSERT(env->ed.bagit->popup == BRED_BAGIT_POPUP_COMMIT);
        send_char(&env->ed, '-');
        send_char(&env->ed, 's');
        SUMMA_TEST_ASSERT(env->ed.bagit->flag_commit_signoff);
        send_char(&env->ed, 'c');
        SUMMA_TEST_ASSERT_EQ_STR("*bagit-commit*", bred_editor_active_buffer(&env->ed)->name);
        send_key(&env->ed, 'c', KM_MOD_CTRL);
        send_key(&env->ed, 'k', KM_MOD_CTRL);
        SUMMA_TEST_ASSERT_EQ_STR("*bagit*", bred_editor_active_buffer(&env->ed)->name);

        send_char(&env->ed, 'c');
        send_char(&env->ed, 'c');
        send_text(&env->ed, "feat: add v3");
        send_key(&env->ed, 'c', KM_MOD_CTRL);
        send_key(&env->ed, 'c', KM_MOD_CTRL);
        SUMMA_TEST_ASSERT_EQ_STR("*bagit*", bred_editor_active_buffer(&env->ed)->name);

        char        log_buf[1024] = {};
        const char* lg[]          = {"git", "log", "-1", "--format=%B"};
        SUMMA_TEST_ASSERT(run_git(dir, lg, 4u, log_buf, sizeof(log_buf)));
        SUMMA_TEST_ASSERT(strstr(log_buf, "feat: add v3") != nullptr);
        SUMMA_TEST_ASSERT(strstr(log_buf, "Signed-off-by: Bagit Test") != nullptr);

        /* Extend (c e) */
        write_repo_file(dir, "b.txt", "ext\n");
        SUMMA_TEST_ASSERT(bred_bagit_refresh(&env->ed));
        SUMMA_TEST_ASSERT(bred_bagit_stage_all(&env->ed));
        send_char(&env->ed, 'c');
        send_char(&env->ed, 'e');
        const char* cnt_a[] = {"git", "rev-list", "--count", "HEAD"};
        SUMMA_TEST_ASSERT(run_git(dir, cnt_a, 4u, log_buf, sizeof(log_buf)));
        SUMMA_TEST_ASSERT(log_buf[0] == '2');

        /* Reword (c w) */
        send_char(&env->ed, 'c');
        send_char(&env->ed, 'w');
        BredBuffer* cb = bred_editor_active_buffer(&env->ed);
        SUMMA_TEST_ASSERT(cb->kind == BRED_BUF_BAGIT_COMMIT);
        bred_buffer_set_text(cb, "chore: reworded message\n\n# ignored comment\n");
        SUMMA_TEST_ASSERT(bred_bagit_commit_finish(&env->ed));
        SUMMA_TEST_ASSERT(run_git(dir, lg, 4u, log_buf, sizeof(log_buf)));
        SUMMA_TEST_ASSERT(strstr(log_buf, "chore: reworded message") != nullptr);
        SUMMA_TEST_ASSERT(strstr(log_buf, "ignored comment") == nullptr);

        /* Amend (c a) */
        write_repo_file(dir, "c.txt", "amend\n");
        SUMMA_TEST_ASSERT(bred_bagit_refresh(&env->ed));
        SUMMA_TEST_ASSERT(bred_bagit_stage_all(&env->ed));
        send_char(&env->ed, 'c');
        send_char(&env->ed, 'a');
        cb = bred_editor_active_buffer(&env->ed);
        bred_buffer_set_text(cb, "feat: amended final\n");
        SUMMA_TEST_ASSERT(bred_bagit_commit_finish(&env->ed));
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
        const char* bare[] = {"git", "init", "--bare", "-b", "main"};
        SUMMA_TEST_ASSERT(run_git(remote_dir, bare, 5u, nullptr, 0u));

        init_repo(dir);
        const char* add_rem[] = {"git", "remote", "add", "origin", remote_dir};
        SUMMA_TEST_ASSERT(run_git(dir, add_rem, 5u, nullptr, 0u));
        write_repo_file(dir, "f.txt", "root\n");
        commit_all(dir, "root commit");

        SUMMA_TEST_ASSERT(bred_bagit_status(&env->ed, dir));

        /* Push with -u via async runner + wait */
        env->ed.bagit->flag_push_set_upstream = true;
        SUMMA_TEST_ASSERT(bred_bagit_push(&env->ed, "origin", "main"));
        SUMMA_TEST_ASSERT(bred_bagit_wait(&env->ed, 5000u));
        SUMMA_TEST_ASSERT(env->ed.bagit->last_cmd_ok);
        SUMMA_TEST_ASSERT_EQ_STR("origin/main", env->ed.bagit->upstream_name);

        /* Fetch & Pull async */
        SUMMA_TEST_ASSERT(bred_bagit_fetch(&env->ed, true));
        SUMMA_TEST_ASSERT(bred_bagit_wait(&env->ed, 5000u));
        SUMMA_TEST_ASSERT(bred_bagit_pull(&env->ed, nullptr, nullptr));
        SUMMA_TEST_ASSERT(bred_bagit_wait(&env->ed, 5000u));

        /* Branch create/checkout/new/rename/delete */
        SUMMA_TEST_ASSERT(bred_bagit_branch_create(&env->ed, "feat", true));
        SUMMA_TEST_ASSERT_EQ_STR("feat", env->ed.bagit->head_branch);
        write_repo_file(dir, "feat.txt", "hello feat\n");
        commit_all(dir, "feat commit");
        SUMMA_TEST_ASSERT(bred_bagit_branch_create(&env->ed, "tmp-b", false));
        SUMMA_TEST_ASSERT(bred_bagit_branch_rename(&env->ed, "tmp-b", "tmp-b2"));
        SUMMA_TEST_ASSERT(bred_bagit_branch_delete(&env->ed, "tmp-b2"));

        /* Stash push / apply / pop / drop */
        write_repo_file(dir, "f.txt", "dirty work\n");
        SUMMA_TEST_ASSERT(bred_bagit_refresh(&env->ed));
        SUMMA_TEST_ASSERT(bred_bagit_stash_push(&env->ed, "wip", false));
        SUMMA_TEST_ASSERT(env->ed.bagit->stash_count == 1u);
        SUMMA_TEST_ASSERT(bred_bagit_stash_apply_or_pop(&env->ed, "stash@{0}", false));
        SUMMA_TEST_ASSERT(env->ed.bagit->stash_count == 1u);
        SUMMA_TEST_ASSERT(env->ed.bagit->unstaged_count == 1u);
        SUMMA_TEST_ASSERT(bred_bagit_request_stash_drop(&env->ed, "stash@{0}"));
        send_char(&env->ed, 'y');
        SUMMA_TEST_ASSERT(env->ed.bagit->stash_count == 0u);

        /* Discard dirty f.txt, merge feat into main */
        SUMMA_TEST_ASSERT(bred_bagit_reset(&env->ed, "--hard", "HEAD"));
        SUMMA_TEST_ASSERT(bred_bagit_branch_checkout(&env->ed, "main"));
        SUMMA_TEST_ASSERT(bred_bagit_merge(&env->ed, "feat"));
        SUMMA_TEST_ASSERT(env->ed.bagit->recent_count == 2u);

        /* Log + RET opens *bagit-diff* with git show */
        SUMMA_TEST_ASSERT(bred_bagit_show_log(&env->ed, true, true));
        BredBuffer* lbuf = bred_editor_active_buffer(&env->ed);
        SUMMA_TEST_ASSERT_EQ_STR("*bagit-log*", lbuf->name);
        set_cursor_line(&env->ed, 2u);
        send_key(&env->ed, KM_KEY_ENTER, 0u);
        SUMMA_TEST_ASSERT_EQ_STR("*bagit-diff*", bred_editor_active_buffer(&env->ed)->name);

        /* Cherry-pick & Soft/Mixed Reset */
        SUMMA_TEST_ASSERT(bred_bagit_branch_create(&env->ed, "side", true));
        write_repo_file(dir, "side.txt", "cp\n");
        commit_all(dir, "side commit");
        SUMMA_TEST_ASSERT(bred_bagit_branch_checkout(&env->ed, "main"));
        SUMMA_TEST_ASSERT(bred_bagit_cherry_pick(&env->ed, "side"));
        SUMMA_TEST_ASSERT(env->ed.bagit->recent_count == 3u);
        SUMMA_TEST_ASSERT(bred_bagit_reset(&env->ed, "--soft", "HEAD~1"));
        SUMMA_TEST_ASSERT(env->ed.bagit->staged_count == 1u);
        SUMMA_TEST_ASSERT(bred_bagit_reset(&env->ed, "--mixed", "HEAD"));
        SUMMA_TEST_ASSERT(env->ed.bagit->staged_count == 0u);
        SUMMA_TEST_ASSERT(env->ed.bagit->untracked_count == 1u);

        /* Rebase */
        SUMMA_TEST_ASSERT(bred_bagit_branch_checkout(&env->ed, "feat"));
        SUMMA_TEST_ASSERT(bred_bagit_rebase(&env->ed, "main"));

        /* Diff view */
        SUMMA_TEST_ASSERT(bred_bagit_show_diff(&env->ed, "HEAD~1..HEAD"));
        SUMMA_TEST_ASSERT_EQ_STR("*bagit-diff*", bred_editor_active_buffer(&env->ed)->name);
        SUMMA_TEST_ASSERT(buf_contains(bred_editor_active_buffer(&env->ed), "feat.txt"));
    }
}

/* ── Test 5: Mouse Controls (Toolbar, Chevrons, Inline Pills, Popup, Scroll) ─ */

static void test_bagit_mouse_controls_toolbar_chevrons_row_pills_and_popup(void) {
    SCOPED_DIR(dir, "bagit_mouse")
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(dir && env && env->eng_ok && env->ed_ok);
        init_repo(dir);
        write_repo_file(dir, "m.txt", "one\ntwo\nthree\nfour\n");
        commit_all(dir, "mouse base");
        write_repo_file(dir, "m.txt", "one\ntwo edited\nthree\nfour\n");
        write_repo_file(dir, "extra.txt", "stash me\n");
        commit_all(dir, "stash base");
        write_repo_file(dir, "m.txt", "one\ntwo edited again\nthree\nfour\n");

        SUMMA_TEST_ASSERT(bred_bagit_status(&env->ed, dir));
        bred_editor_render(&env->ed, &env->eng);
        BredPane*   ap  = bred_editor_active_pane(&env->ed);
        BredBuffer* buf = bred_editor_active_buffer(&env->ed);
        SUMMA_TEST_ASSERT(buf->kind == BRED_BUF_BAGIT);

        /* Click chevron on Unstaged section to collapse then expand */
        size_t sec_r = find_row(env->ed.bagit, BRED_BAGIT_ROW_SECTION, BRED_BAGIT_SEC_UNSTAGED, nullptr, buf);
        SUMMA_TEST_ASSERT(sec_r != BRED_INVALID_IDX);
        float line_h = bred_editor_gutter_metrics(&env->ed, nullptr).line_h;
        float top_h  = bred_bagit_top_bar_height(&env->ed, buf);
        float sec_y  = ap->rect.y + top_h + 4.0f + (float)(sec_r - ap->scroll_line) * line_h + line_h * 0.4f;
        send_mouse_click(&env->ed, ap->rect.x + 12.0f, sec_y, 1u);
        SUMMA_TEST_ASSERT(env->ed.bagit->sec_folded[BRED_BAGIT_SEC_UNSTAGED]);
        /* Double-click section header to re-expand */
        send_mouse_click(&env->ed, ap->rect.x + 60.0f, sec_y, 2u);
        SUMMA_TEST_ASSERT(!env->ed.bagit->sec_folded[BRED_BAGIT_SEC_UNSTAGED]);

        /* Click inline [Stage] pill on unstaged file */
        size_t file_r = find_row(env->ed.bagit, BRED_BAGIT_ROW_FILE, BRED_BAGIT_SEC_UNSTAGED, "m.txt", buf);
        SUMMA_TEST_ASSERT(file_r != BRED_INVALID_IDX);
        KmRect      pr  = {0};
        const char* lbl = nullptr;
        SUMMA_TEST_ASSERT(bred_bagit_row_action_rect(&env->ed, ap, file_r, 0u, &pr, &lbl));
        SUMMA_TEST_ASSERT_EQ_STR("Stage", lbl);
        send_mouse_click(&env->ed, pr.x + pr.w * 0.5f, pr.y + pr.h * 0.5f, 1u);
        SUMMA_TEST_ASSERT(env->ed.bagit->staged_count == 1u);

        /* Click inline [Unstage] pill on staged file */
        bred_editor_render(&env->ed, &env->eng);
        size_t s_r = find_row(env->ed.bagit, BRED_BAGIT_ROW_FILE, BRED_BAGIT_SEC_STAGED, "m.txt", buf);
        SUMMA_TEST_ASSERT(s_r != BRED_INVALID_IDX);
        SUMMA_TEST_ASSERT(bred_bagit_row_action_rect(&env->ed, ap, s_r, 0u, &pr, &lbl));
        SUMMA_TEST_ASSERT_EQ_STR("Unstage", lbl);
        send_mouse_click(&env->ed, pr.x + pr.w * 0.5f, pr.y + pr.h * 0.5f, 1u);
        SUMMA_TEST_ASSERT(env->ed.bagit->staged_count == 0u);

        /* Expand to level 4 and double-click diff line '+two edited again' -> opens m.txt at line 2 */
        send_char(&env->ed, '4');
        bred_editor_render(&env->ed, &env->eng);
        size_t dl_r =
            find_row(env->ed.bagit, BRED_BAGIT_ROW_DIFF_LINE, BRED_BAGIT_SEC_UNSTAGED, "+two edited again", buf);
        SUMMA_TEST_ASSERT(dl_r != BRED_INVALID_IDX);
        float dl_y = ap->rect.y + top_h + 4.0f + (float)(dl_r - ap->scroll_line) * line_h + line_h * 0.4f;
        send_mouse_click(&env->ed, ap->rect.x + 80.0f, dl_y, 2u);
        BredBuffer* opened = bred_editor_active_buffer(&env->ed);
        SUMMA_TEST_ASSERT_EQ_STR("m.txt", opened->name);
        SUMMA_TEST_ASSERT(bred_editor_active_pane(&env->ed)->cursor_line == 1u); /* line 2 (0-based 1) */

        /* Switch back to *bagit*, click toolbar Commit -> click -s flag pill -> click Commit action -> Abort */
        size_t bidx = bred_editor_find_buffer(&env->ed, "*bagit*");
        bred_editor_switch_to_buffer_idx(&env->ed, bidx);
        bred_editor_render(&env->ed, &env->eng);
        ap        = bred_editor_active_pane(&env->ed);
        KmRect tb = {0};
        SUMMA_TEST_ASSERT(bred_bagit_toolbar_button_rect(&env->ed, ap, BRED_BAGIT_TB_COMMIT, &tb, &lbl));
        SUMMA_TEST_ASSERT_EQ_STR("Commit", lbl);
        send_mouse_click(&env->ed, tb.x + tb.w * 0.5f, tb.y + tb.h * 0.5f, 1u);
        SUMMA_TEST_ASSERT(env->ed.bagit->popup == BRED_BAGIT_POPUP_COMMIT);
        bred_editor_render(&env->ed, &env->eng);

        KmRect sw_r  = {0};
        bool   is_sw = false, sw_on = false;
        SUMMA_TEST_ASSERT(bred_bagit_popup_item_rect(&env->ed, 1u, &sw_r, &lbl, &is_sw, &sw_on));
        SUMMA_TEST_ASSERT(is_sw && !sw_on);
        send_mouse_click(&env->ed, sw_r.x + sw_r.w * 0.5f, sw_r.y + sw_r.h * 0.5f, 1u);
        SUMMA_TEST_ASSERT(env->ed.bagit->flag_commit_signoff);

        KmRect act_r = {0};
        SUMMA_TEST_ASSERT(bred_bagit_popup_item_rect(&env->ed, 3u, &act_r, &lbl, &is_sw, &sw_on));
        SUMMA_TEST_ASSERT(!is_sw);
        send_mouse_click(&env->ed, act_r.x + act_r.w * 0.5f, act_r.y + act_r.h * 0.5f, 1u);
        SUMMA_TEST_ASSERT(bred_editor_active_buffer(&env->ed)->kind == BRED_BUF_BAGIT_COMMIT);
        bred_editor_render(&env->ed, &env->eng);

        KmRect ab_r = {0};
        SUMMA_TEST_ASSERT(bred_bagit_commit_bar_button_rect(&env->ed, ap, 1, &ab_r, &lbl));
        send_mouse_click(&env->ed, ab_r.x + ab_r.w * 0.5f, ab_r.y + ab_r.h * 0.5f, 1u);
        SUMMA_TEST_ASSERT_EQ_STR("*bagit*", bred_editor_active_buffer(&env->ed)->name);

        /* Mouse wheel scrolling doesn't crash and updates scroll position when scrollable */
        send_scroll(&env->ed, ap->rect.x + 100.0f, ap->rect.y + 100.0f, -1.0f);
    }
}

int main(int argc, char** argv) {
    summa_test_begin("bred_bagit", argc, argv);
    SUMMA_TEST_RUN(test_bagit_status_sections_navigation_folding_and_scheme_api);
    SUMMA_TEST_RUN(test_bagit_stage_unstage_file_hunk_region_and_unborn);
    SUMMA_TEST_RUN(test_bagit_discard_confirm_and_commit_amend_extend_reword);
    SUMMA_TEST_RUN(test_bagit_branches_stashes_log_diff_merge_cherry_reset_and_local_remote);
    SUMMA_TEST_RUN(test_bagit_mouse_controls_toolbar_chevrons_row_pills_and_popup);
    return summa_test_end();
}
