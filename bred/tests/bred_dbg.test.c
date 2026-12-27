#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _XOPEN_SOURCE 700
#define _POSIX_C_SOURCE 200809L
#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <bred/bred_dbg_scheme_backend.h>
#include <bred/bred_dbg_scheme_backend.h> /* verify include guard */
#include <bred/bred_dbg_sourcemap.h>
#include <bred/bred_dbg_sourcemap.h> /* verify include guard */
#include <math.h>

#include "bred_dbg_testing.h"

typedef char* BredOwnedStr;

static void test_dbg_mock_lifecycle_and_stepping(void) {
    SCOPED_ENV(env) {
        assert_true(env, "(dbg/toggle-breakpoint! \"demo.c\" 12)");
        assert_true(env, "(and (breakpoint-at \"demo.c\" 12) #t)");
        assert_true(env, "(mock!)");
        assert_eval(env,
                    "(\"stopped\" 2 2 #t)",
                    "(list (dbg/state) (length (thread-list)) (length (frame-list)) (breakpoint-verified? (bp 0)))");
        assert_eval(env, "(counter vx vy pos do samples dyn_buf dyn_len pkt)", "(names)");

        /* Stepping over increments counter, which shows as changed. */
        assert_true(env, "(dbg/step-over!)");
        assert_eval(
            env, "(\"stopped\" \"2\" #t)", "(list (dbg/state) (shown 'counter) (var-changed? (local 'counter)))");

        assert_true(env, "(begin (toggle-var! (local 'pos)) (var-expanded? (local 'pos)))");
        assert_eval(env, "(2 \"x\")", "(list (child-count (local 'pos)) (var-name (child (local 'pos) 0)))");

        /* A watch has a format of its own. */
        assert_eval(env, "\"2\"", "(begin (add-watch! \"counter\" #f) (watch-value (watch 0)))");
        assert_eval(env, "\"0x2\"", "(begin (cycle-var-format! (watch-var (watch 0))) (watch-value (watch 0)))");

        assert_eval(env, "argc", "(begin (dbg/select-frame! 1) (car (names)))");

        assert_eval(env,
                    "(#t 64)",
                    "(let ((ok (read-memory! \"0x100004000\" 64))) (list ok (bytevector-length (memory-bytes))))");
        assert_eval(env, "2", "(begin (show-tab! 'registers) (length (register-list)))");
        assert_eval(env, "16", "(begin (show-tab! 'disassembly) (length (disassembly)))");

        /* Continuing hits the breakpoint, and without it the program ends. */
        assert_eval(env, "(#t \"stopped\")", "(let ((ok (dbg/continue!))) (list ok (dbg/state)))");
        assert_true(env, "(remove-breakpoint! (breakpoint-id (bp 0)))");
        assert_eval(env, "(#t \"exited\")", "(let ((ok (dbg/continue!))) (list ok (dbg/state)))");
        assert_eval(env, "(#t \"idle\")", "(let ((ok (dbg/stop!))) (list ok (dbg/state)))");
    }
}

static void test_dbg_console_and_output_buffers(void) {
    SCOPED_ENV(env) {
        BredEditor* const ed = &env->ed;
        /* Without a session there is nobody to send to. */
        assert_eval(env, "#f", "(send-console! \"x\")");
        assert_true(env, "(has? (bred/buffer-text \"*dbg-console*\") \"[no active debugger backend]\")");
        assert_true(env, "(mock!)");
        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "dbg-console"));
        assert_eval(env, "(\"*dbg-console*\" \"Debugger Console\")", "(list (bred/buffer-name) (bred/buffer-mode))");
        assert_eval(env, "ok", "(begin (bred/insert! \"info locals\") 'ok)");
        dbg_key(env, KM_KEY_ENTER, 0u);
        assert_true(env, "(has? (bred/buffer-text) \"info locals\\n[mock] info locals\\n(dbg) \")");

        /* History, which keeps what was being typed, and a prompt that cannot be deleted. */
        assert_eval(
            env,
            "(\"(dbg) info locals\" \"(dbg) dr\" \"(dbg) \")",
            "(let* ((last (lambda () (bred/range-text (bred/line-count) 0 (bred/line-count) 1000)))"
            "       (a (begin (bred/insert! \"dr\") (run! \"dbg-console-previous\" \"dbg-console-previous\") (last)))"
            "       (b (begin (run! \"dbg-console-next\" \"dbg-console-next\") (last))))"
            "  (run! \"dbg-console-delete-backward\" \"dbg-console-delete-backward\""
            "        \"dbg-console-delete-backward\")"
            "  (list a b (last)))");

        assert_true(env, "(dbg/output-append! \"hello inferior\\n\")");
        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "dbg-output"));
        assert_eval(env, "\"hello inferior\n\"", "(bred/buffer-text \"*dbg-output*\")");
        const size_t output = bred_editor_find_buffer(ed, "*dbg-output*");
        SUMMA_TEST_ASSERT(output != BRED_INVALID_IDX);
        SUMMA_TEST_ASSERT(ed->buffers[output].read_only);
    }
}

static void test_dbg_var_meta_and_format(void) {
    SCOPED_ENV(env) {
        assert_eval(
            env,
            "(uint 10 (\"0xa\" \"0b1010\" \"10\"))",
            "(let ((v (make-var \"mask\" \"mask\" \"uint32_t\" \"10\" 0 0 #f)))"
            "  (list (var-kind v) (var-scalar v)"
            "        (map (lambda (f) (set-var-format! v f) (format-var! v) (var-display v)) '(hex bin dec))))");
        assert_eval(env,
                    "(pointer #t #t)",
                    "(let ((v (make-var \"node\" \"node\" \"struct Node *\" \"0xdeadbeef\" 0 0 #f)))"
                    "  (list (var-kind v) (= (var-scalar v) #xdeadbeef) (and (var-expandable? v) #t)))");
    }
}

static void test_dbg_sourcemap_and_gutter_ui(void) {
    SCOPED_ENV(env) {
        BredEditor* const ed                    = &env->ed;
        char              mapped[BRED_PATH_CAP] = {0};

        /* A rule rewrites in both directions. */
        assert_true(env, "(dbg/add-source-map! \"/build/docker/src\" \"/workspace/src\")");
        SUMMA_TEST_ASSERT(bred_dbg_sourcemap_to_local(ed, "/build/docker/src/main.c", mapped, sizeof(mapped)));
        SUMMA_TEST_ASSERT_EQ_STR("/workspace/src/main.c", mapped);
        SUMMA_TEST_ASSERT(
            bred_dbg_sourcemap_to_remote(ed, "/workspace/src/main.c", "", nullptr, 0u, mapped, sizeof(mapped)));
        SUMMA_TEST_ASSERT_EQ_STR("/build/docker/src/main.c", mapped);

        /* Bazel execroots are stripped. */
        bred_editor_set_project_root(ed, "/workspace");
        SUMMA_TEST_ASSERT(
            bred_dbg_sourcemap_to_local(ed, "/root/.cache/bazel/execroot/_main/bred/main.c", mapped, sizeof(mapped)));
        SUMMA_TEST_ASSERT(strstr(mapped, "bred/main.c") != nullptr);

        /* A click in the gutter toggles a breakpoint, and with Shift disables it. */
        const size_t bidx = bred_editor_find_or_create_buffer(ed, "demo.c");
        bred_buffer_set_text(&ed->buffers[bidx], "int a = 1;\nint b = 2;\nint c = 3;\nint d = 4;\nint counter;\n");
        bred_editor_update(ed, &(KmInputState){0}); /* reports the change */
        bred_editor_switch_to_buffer_idx(ed, bidx);
        bred_editor_ensure_layout(ed);
        bred_editor_render(ed, &env->eng);
        const float line2_y = ed->panes[0].rect.y + 28.0f;
        dbg_click(env, ed->panes[0].rect.x + 8.0f, line2_y);
        assert_eval(env, "(2 #t)", "(list (breakpoint-line (bp 0)) (breakpoint-enabled? (bp 0)))");
        KmInputState in                 = {.mods = KM_MOD_SHIFT};
        in.mouse_x                      = ed->panes[0].rect.x + 8.0f;
        in.mouse_y                      = line2_y;
        in.mouse_pressed[KM_MOUSE_LEFT] = true;
        bred_editor_update(ed, &in);
        assert_eval(env, "(2 #f)", "(list (breakpoint-line (bp 0)) (breakpoint-enabled? (bp 0)))");
        BredDbgLineMarks marks = {0};
        SUMMA_TEST_ASSERT(bred_dbg_line_marks(ed, &ed->buffers[bidx], 2u, &marks));
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_MARK_DISABLED, marks.breakpoint);

        /* A right click asks for a condition, on a new breakpoint if there is none. */
        in                               = (KmInputState){0};
        in.mouse_x                       = ed->panes[0].rect.x + 8.0f;
        in.mouse_y                       = ed->panes[0].rect.y + 10.0f;
        in.mouse_pressed[KM_MOUSE_RIGHT] = true;
        bred_editor_update(ed, &in);
        SUMMA_TEST_ASSERT(ed->mini_mode != BRED_MINI_NONE);
        snprintf(ed->mini_input, sizeof(ed->mini_input), "scm:(> counter 2)");
        ed->mini_cursor = strlen(ed->mini_input);
        dbg_key(env, KM_KEY_ENTER, 0u);
        assert_eval(env,
                    "(1 #t \"(> counter 2)\")",
                    "(let ((b (breakpoint-at \"demo.c\" 1)))"
                    "  (list (breakpoint-line b) (breakpoint-scheme? b) (breakpoint-condition b)))");
        SUMMA_TEST_ASSERT(bred_dbg_line_marks(ed, &ed->buffers[bidx], 1u, &marks));
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_MARK_CONDITION, marks.breakpoint);

        /* The line of the current frame and that of a selected caller are marked, only while stopped. */
        assert_true(env, "(mock!)");
        SUMMA_TEST_ASSERT(bred_dbg_line_marks(ed, &ed->buffers[bidx], 12u, &marks));
        SUMMA_TEST_ASSERT(marks.is_pc);
        assert_true(env, "(dbg/select-frame! 1)");
        SUMMA_TEST_ASSERT(bred_dbg_line_marks(ed, &ed->buffers[bidx], 42u, &marks));
        SUMMA_TEST_ASSERT(marks.is_frame && !marks.is_pc);
        bred_editor_render(ed, &env->eng);

        /* A click on a local shows its value. */
        assert_true(env, "(dbg/select-frame! 0)");
        dbg_click_text(env, "demo.c", "int counter", "counter");
        SUMMA_TEST_ASSERT_EQ_STR("counter = 1", ed->echo);
        assert_true(env, "(dbg/stop!)");
        SUMMA_TEST_ASSERT(!bred_dbg_line_marks(ed, &ed->buffers[bidx], 12u, &marks));

        /* Breakpoints move with the lines they are on. */
        assert_eval(env,
                    "ok",
                    "(begin (bred/switch-buffer! \"demo.c\") (bred/set-point! 1 10) (bred/insert! \"\\n\\n\") 'ok)");
        bred_editor_update(ed, &(KmInputState){0});
        assert_eval(env, "(1 4)", "(list (breakpoint-line (bp 1)) (breakpoint-line (bp 0)))");

        /* Paths that lead nowhere open no buffer. */
        const size_t            count  = ed->buffer_count;
        const BredBuffer* const active = bred_editor_active_buffer(ed);
        SUMMA_TEST_ASSERT(!bred_dbg_jump_to_location(ed, "/usr/lib/dyld`start", 1749u, 0u));
        SUMMA_TEST_ASSERT_EQ(count, ed->buffer_count);
        SUMMA_TEST_ASSERT(bred_editor_active_buffer(ed) == active);
    }
}

static void test_dbg_scheme_watches_and_marshaling(void) {
    SCOPED_ENV(env) {
        assert_true(env, "(mock!)");

        /* The locals of the frame are bound while a Scheme expression runs, also in one that is not read as inexact.
         */
        assert_true(env, "(begin (add-watch! \"(* vx vy)\" #t) (= 12 (var-datum (watch-var (watch 0)))))");
        assert_eval(env, "#f", "(watch-error (watch 0))");
        assert_true(env, "(begin (dbg/toggle-breakpoint! \"demo.c\" 12) (dbg/continue!))");
        assert_true(env, "(and (watch-changed? (watch 0)) (= 16 (var-datum (watch-var (watch 0)))))");

        /* A struct is an alist. */
        assert_true(env, "(and (member (eval-scheme-text \"(dbg/field pos 'y)\") '(\"4\" \"4.0\")) #t)");

        /* A local called `do` leaves the syntax alone and is there as `$do`. */
        assert_eval(env, "\"102\"", "(dbg/eval-scheme \"(+ $do (do ((i 0 (+ i 1))) ((= i 3) i)))\")");

        /* One broken watch does not disturb the others. */
        assert_eval(env,
                    "(#f #t)",
                    "(begin (add-watch! \"(undefined-symbol 1 2)\" #t)"
                    "       (list (watch-error (watch 0)) (has? (watch-value (watch 1)) \"<error:\")))");

        /* Printers go by type and show wherever the value does. */
        assert_true(env,
                    "(dbg/register-printer! \"Vec2\""
                    "  \"(lambda (v) (string-append \\\"V(\\\" (number->string (dbg/field v 'x)) \\\")\\\"))\")");
        assert_true(env, "(has? (var-text (local 'pos)) \"V(4\")");
        assert_eval(env, "1", "(length (rows-with \"> pos: \\\"V(4\"))");

        /* A pointer is a record of its address and type. */
        assert_eval(env,
                    "(4660 #f)",
                    "(let ((p (var->value (make-var \"p\" \"p\" \"int *\" \"0x1234\" 0 0 #f) 1)))"
                    "  (list (dbg/ptr-addr p) (dbg/ptr-null? p)))");
        assert_eval(env, "\"#t\"", "(dbg/eval-scheme \"(> counter 5)\")");
    }
}

/* A breakpoint with a Scheme condition only stops where it holds, and one whose condition fails to run stops. */
static void test_dbg_scheme_conditions(void) {
    SCOPED_ENV(env) {
        assert_true(env, "(set-breakpoint-condition! (add-breakpoint! \"demo.c\" 12) \"(> counter 1000)\" #t)");
        assert_true(env, "(mock!)");
        assert_true(env, "(begin (dbg/continue!) (set-breakpoint-condition! 1 \"(no-such-thing)\" #t))");
        assert_eval(env, "ok", "(begin (mock!) 'ok)");
        SUMMA_TEST_ASSERT(dbg_poll_until(env, "stopped"));
    }
}

static void test_dbg_toolbar_hotkeys_and_minibuffer(void) {
    SCOPED_ENV(env) {
        BredEditor* const ed = &env->ed;
        SUMMA_TEST_ASSERT_EQ(1u, ed->pane_count);
        SUMMA_TEST_ASSERT(ed->panes[0].rect.y == ed->tab_bar_rect.y + ed->tab_bar_rect.h);

        /* A launch opens the toolbar and the sidebar beside the source, which keeps the focus. */
        assert_eval(env, "\"*scratch*\"", "(begin (mock!) (bred/buffer-name))");
        bred_editor_ensure_layout(ed);
        SUMMA_TEST_ASSERT_EQ(3u, ed->pane_count);
        assert_true(env, "(has? (bred/buffer-text \"*debugger-toolbar*\") \"Continue F5\")");

        assert_eval(env, "12", "(frame-line (top))");
        dbg_click_text(env, "*debugger-toolbar*", "Over", "Over");
        assert_eval(env, "(13 \"*scratch*\")", "(list (frame-line (top)) (bred/buffer-name))");
        dbg_click_text(env, "*debugger-toolbar*", "Sidebar", "Sidebar");
        SUMMA_TEST_ASSERT_EQ(2u, ed->pane_count);
        dbg_key(env, KM_KEY_F10, 0u);
        assert_eval(env, "14", "(frame-line (top))");

        /* C-c d v shows it again. */
        KmInputState c      = {.mods = KM_MOD_CTRL};
        c.keys_pressed['c'] = true;
        bred_editor_update(ed, &c);
        bred_editor_update(ed, &(KmInputState){.text_input = "d", .text_len = 1u});
        bred_editor_update(ed, &(KmInputState){.text_input = "v", .text_len = 1u});
        SUMMA_TEST_ASSERT_EQ(3u, ed->pane_count);

        /* Commands that need text ask for it, and run without asking when they are given it. */
        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "dbg-add-scheme-watch"));
        SUMMA_TEST_ASSERT(ed->mini_mode != BRED_MINI_NONE);
        snprintf(ed->mini_input, sizeof(ed->mini_input), "(+ counter 10)");
        ed->mini_cursor = strlen(ed->mini_input);
        dbg_key(env, KM_KEY_ENTER, 0u);
        SUMMA_TEST_ASSERT_EQ(BRED_MINI_NONE, ed->mini_mode);
        assert_eval(env, "(#t \"13\")", "(list (watch-scheme? (watch 0)) (watch-value (watch 0)))");

        SUMMA_TEST_SCOPED_VALUE(
            BredOwnedStr, help, bred_help_build_menu(ed->cmds, ed->cmd_count, ed->binds, ed->bind_count), free) {
            SUMMA_TEST_ASSERT(help != nullptr);
            SUMMA_TEST_ASSERT(strstr(help, "## Debugger") != nullptr);
            SUMMA_TEST_ASSERT(strstr(help, "dbg-step-over") != nullptr);
        }

        /* What cannot be done now is not a button. */
        dbg_click_text(env, "*debugger-toolbar*", "Stop", "Stop");
        assert_eval(env, "(\"idle\" #f)", "(list (dbg/state) (active?))");
        assert_eval(
            env,
            "(dbg-pc dbg-dim)",
            "(let ((from (bred/selected-window)))"
            "  (bred/select-window! (car (filter (lambda (w) (string=? (bred/window-buffer w) \"*debugger-toolbar*\"))"
            "                                    (bred/window-list))))"
            "  (let ((faces (map (lambda (col) (bred/get-text-property 1 col 'face)) '(0 13))))"
            "    (bred/select-window! from)"
            "    faces))");
    }
}

/* What the prompts of the commands accept. */
static void test_dbg_commands_with_prompts(void) {
    static const struct {
        const char* command;
        const char* input;
        const char* echo;
    } CASES[] = {
        {"dbg-eval", "counter * 2", "=> 2"},
        {"dbg-eval", "scm:(* vx 2)", "[SCM] => 6.0"},
        {"dbg-eval", "(nope)", "[SCM] error"},
        {"dbg-add-watch", "counter", "Added watch #1: counter"},
        {"dbg-mem-view", "0x1000", "Memory @ 0x1000"},
        {"dbg-pair-array", "dyn_buf dyn_len", "Paired dyn_buf with dyn_len (rule #1)"},
        {"dbg-pair-array", "Packet:data count", "Paired Packet.data with count (rule #2)"},
        {"dbg-pair-array", "dyn_buf", "Expected: <ptr_expr> <len_expr>"},
        {"dbg-set-page-size", "16", "16"},
        {"dbg-set-page-size", "x", "Invalid page size: x"},
        {"dbg-attach", "-1", "Invalid PID: -1"},
        {"dbg-bp-condition", "x > 1", "BP #1 condition set"},
        {"dbg-bp-condition", "", "BP #1 condition cleared"},
    };
    SCOPED_ENV(env) {
        BredEditor* const ed = &env->ed;
        assert_true(env, "(mock!)");
        for (size_t i = 0; i < sizeof(CASES) / sizeof(CASES[0]); ++i) {
            SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, CASES[i].command));
            SUMMA_TEST_ASSERT(ed->mini_mode != BRED_MINI_NONE);
            snprintf(ed->mini_input, sizeof(ed->mini_input), "%s", CASES[i].input);
            ed->mini_cursor = strlen(ed->mini_input);
            dbg_key(env, KM_KEY_ENTER, 0u);
            if (!strstr(ed->echo, CASES[i].echo))
                fprintf(stderr, "%s %s: %s\n", CASES[i].command, CASES[i].input, ed->echo);
            SUMMA_TEST_ASSERT(strstr(ed->echo, CASES[i].echo) != nullptr);
        }

        /* A launch takes a program with arguments, or the name of a target. */
        assert_true(env, "(dbg/define-target! \"t\" \"prog\" \"--x\" \"mock\")");
        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "dbg-start"));
        SUMMA_TEST_ASSERT_EQ_STR("demo.c", ed->mini_input);
        snprintf(ed->mini_input, sizeof(ed->mini_input), "t");
        ed->mini_cursor = 1u;
        dbg_key(env, KM_KEY_ENTER, 0u);
        assert_eval(env,
                    "(\"prog\" \"--x\" \"stopped\")",
                    "(list (field (launch-config) 'program) (field (launch-config) 'args) (dbg/state))");
        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "dbg-restart"));
        assert_eval(env, "\"stopped\"", "(dbg/state)");
    }
}

typedef KmDrawList* BredOwnedDrawList;

static BredOwnedDrawList make_draw_list(void) {
    KmDrawList* dl = calloc(1u, sizeof(*dl));
    if (dl)
        km_draw_init(dl);
    return dl;
}

static void free_draw_list(KmDrawList* dl) {
    if (!dl)
        return;
    km_draw_free(dl);
    free(dl);
}

static size_t
count_wrapped_chunks_for_line(const BredEditor* ed, const BredPane* pane, const BredBuffer* buf, size_t li) {
    if (!ed->soft_wrap || li >= buf->line_count)
        return 1u;
    size_t visible_cols = pane->visible_cols;
    if (visible_cols == 0u) {
        BredGutterMetrics gm     = bred_editor_gutter_metrics(ed, buf);
        float             text_w = pane->rect.w - gm.gutter_w - 8.0f - 6.0f - 4.0f;
        visible_cols             = text_w >= gm.char_w ? (size_t)(text_w / gm.char_w) : 1u;
    }
    size_t len = buf->lines[li].len;
    return len == 0u ? 1u : ((len + visible_cols - 1u) / visible_cols);
}

static void assert_single_bp_circle_invariants(
    const KmDrawCmd* circle, float pane_x, float lnum_x, float expected_ly, float line_h) {
    float cx           = circle->as.circle.cx;
    float cy           = circle->as.circle.cy;
    float radius       = circle->as.circle.radius;
    float circle_left  = cx - radius;
    float circle_right = cx + radius;
    float border_right = pane_x + 1.0f;

    SUMMA_TEST_ASSERT(circle_left > border_right);
    SUMMA_TEST_ASSERT(circle_left >= pane_x + 5.0f - 0.01f);
    SUMMA_TEST_ASSERT(circle_right < lnum_x);
    SUMMA_TEST_ASSERT(lnum_x - circle_right >= 4.0f - 0.01f);
    SUMMA_TEST_ASSERT(fabsf((circle_left - border_right) - (lnum_x - circle_right)) < 0.01f);
    if (!circle->as.circle.filled) {
        float outer_r = radius + circle->as.circle.thickness * 0.5f;
        SUMMA_TEST_ASSERT(cx - outer_r > border_right);
        SUMMA_TEST_ASSERT(cx + outer_r < lnum_x);
    }
    SUMMA_TEST_ASSERT(cy - radius >= expected_ly);
    SUMMA_TEST_ASSERT(cy + radius <= expected_ly + line_h);
}

static void assert_gutter_circle_invariants(BredEditor* ed,
                                            KmEngine*   eng,
                                            size_t      pane_idx,
                                            size_t      scroll_line,
                                            size_t      enabled_line_1b,
                                            size_t      disabled_line_1b,
                                            size_t      expected_enabled_chunks) {
    BredPane*         pane      = &ed->panes[pane_idx];
    const BredBuffer* buf       = &ed->buffers[pane->buffer_idx];
    pane->scroll_line           = scroll_line;
    pane->scroll_col            = 0u;
    pane->ensure_cursor_visible = false;

    SUMMA_TEST_SCOPED_VALUE(BredOwnedDrawList, dl, make_draw_list(), free_draw_list) {
        SUMMA_TEST_ASSERT(dl != nullptr);
        bred_editor_render_to_list(ed, eng, dl, ed->viewport_bounds);
        BredGutterMetrics gm = bred_editor_gutter_metrics(ed, buf);
        SUMMA_TEST_ASSERT(fabsf(pane->gutter_w - gm.gutter_w) < 0.01f);

        size_t enabled_row = enabled_line_1b - 1u - scroll_line;
        size_t chunks      = count_wrapped_chunks_for_line(ed, pane, buf, enabled_line_1b - 1u);
        if (expected_enabled_chunks > 1u) {
            SUMMA_TEST_ASSERT(chunks >= expected_enabled_chunks);
        }
        size_t disabled_row = 0u;
        for (size_t li = scroll_line; li < disabled_line_1b - 1u; ++li) {
            disabled_row += count_wrapped_chunks_for_line(ed, pane, buf, li);
        }

        float enabled_ly  = pane->rect.y + 4.0f + (float)enabled_row * gm.line_h;
        float disabled_ly = pane->rect.y + 4.0f + (float)disabled_row * gm.line_h;
        float enabled_cy  = enabled_ly + gm.glyph_h * 0.5f;
        float disabled_cy = disabled_ly + gm.glyph_h * 0.5f;

        char enabled_lbl[32];
        char disabled_lbl[32];
        snprintf(enabled_lbl, sizeof(enabled_lbl), "%*zu", gm.digits, enabled_line_1b);
        snprintf(disabled_lbl, sizeof(disabled_lbl), "%*zu", gm.digits, disabled_line_1b);

        const KmDrawCmd* enabled_circle  = nullptr;
        const KmDrawCmd* disabled_circle = nullptr;
        const KmDrawCmd* enabled_text    = nullptr;
        const KmDrawCmd* disabled_text   = nullptr;
        size_t           gutter_circles  = 0u;
        float            gutter_left     = pane->rect.x;
        float            gutter_right    = pane->rect.x + pane->gutter_w;
        float            pane_bottom     = pane->rect.y + pane->rect.h - gm.modeline_h;

        for (size_t i = 0; i < dl->count; ++i) {
            const KmDrawCmd* c = &dl->cmds[i];
            if (c->kind == KM_CMD_CIRCLE && c->as.circle.cx >= gutter_left && c->as.circle.cx < gutter_right &&
                c->as.circle.cy >= pane->rect.y && c->as.circle.cy < pane_bottom) {
                gutter_circles++;
                if (c->as.circle.filled && fabsf(c->as.circle.cy - enabled_cy) < 1.0f) {
                    enabled_circle = c;
                } else if (!c->as.circle.filled && fabsf(c->as.circle.cy - disabled_cy) < 1.0f) {
                    disabled_circle = c;
                }
            } else if (c->kind == KM_CMD_TEXT && c->as.text.x >= gutter_left && c->as.text.x < gutter_right &&
                       c->as.text.y >= pane->rect.y && c->as.text.y < pane_bottom) {
                const char* txt = km_draw_cmd_text_ptr(dl, c);
                if (txt && c->as.text.len == strlen(enabled_lbl) && strncmp(txt, enabled_lbl, c->as.text.len) == 0 &&
                    fabsf(c->as.text.y - enabled_ly) < 1.0f) {
                    enabled_text = c;
                } else if (txt && c->as.text.len == strlen(disabled_lbl) &&
                           strncmp(txt, disabled_lbl, c->as.text.len) == 0 &&
                           fabsf(c->as.text.y - disabled_ly) < 1.0f) {
                    disabled_text = c;
                }
            }
        }

        SUMMA_TEST_ASSERT_EQ(2u, gutter_circles);
        SUMMA_TEST_ASSERT(enabled_circle != nullptr);
        SUMMA_TEST_ASSERT(disabled_circle != nullptr);
        SUMMA_TEST_ASSERT(enabled_text != nullptr);
        SUMMA_TEST_ASSERT(disabled_text != nullptr);
        assert_single_bp_circle_invariants(
            enabled_circle, pane->rect.x, enabled_text->as.text.x, enabled_ly, gm.line_h);
        assert_single_bp_circle_invariants(
            disabled_circle, pane->rect.x, disabled_text->as.text.x, disabled_ly, gm.line_h);
    }
}

/* As the renderer and the session see it. */
static bool has_breakpoint(DbgEnvPtr env, size_t line) {
    char out[64];
    char expr[96];
    snprintf(expr, sizeof(expr), "(and (breakpoint-at \"gutter_demo.c\" %zu) #t)", line);
    const size_t     idx = bred_editor_find_buffer(&env->ed, "gutter_demo.c");
    BredDbgLineMarks marks;
    const bool       marked = bred_dbg_line_marks(&env->ed, &env->ed.buffers[idx], line, &marks) && marks.breakpoint;
    SUMMA_TEST_ASSERT(dbg_eval(env, expr, out, sizeof(out)));
    SUMMA_TEST_ASSERT_EQ_STR(marked ? "#t" : "#f", out);
    return marked;
}

static void assert_gutter_clicks_at_scale(DbgEnvPtr env, size_t scroll_line, size_t row) {
    BredEditor* const ed          = &env->ed;
    BredPane*         pane        = &ed->panes[0];
    const BredBuffer* buf         = &ed->buffers[pane->buffer_idx];
    size_t            target_line = scroll_line + row + 1u;

    pane->scroll_line           = scroll_line;
    pane->scroll_col            = 0u;
    pane->ensure_cursor_visible = false;
    ed->soft_wrap               = false;
    bred_editor_render(ed, &env->eng);

    BredGutterMetrics gm = bred_editor_gutter_metrics(ed, buf);
    float             my = pane->rect.y + 4.0f + ((float)row + 0.5f) * gm.line_h;

    SUMMA_TEST_ASSERT(!has_breakpoint(env, target_line));
    /* Click breakpoint circle center -> adds breakpoint */
    dbg_click(env, pane->rect.x + gm.bp_cx_off, my);
    SUMMA_TEST_ASSERT(has_breakpoint(env, target_line));

    /* Click right interior edge of gutter -> toggles breakpoint off */
    dbg_click(env, pane->rect.x + gm.gutter_w - 2.0f, my);
    SUMMA_TEST_ASSERT(!has_breakpoint(env, target_line));

    /* Click inside text area -> no breakpoint added, cursor moves to target_line */
    dbg_click(env, pane->rect.x + gm.gutter_w + 10.0f, my);
    SUMMA_TEST_ASSERT(!has_breakpoint(env, target_line));
    SUMMA_TEST_ASSERT_EQ(target_line - 1u, pane->cursor_line);
}

static void set_editor_font_scale(BredEditor* ed, float target_scale) {
    while (ed->font_scale < target_scale - 0.01f) {
        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "text-scale-increase"));
    }
    while (ed->font_scale > target_scale + 0.01f) {
        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "text-scale-decrease"));
    }
    SUMMA_TEST_ASSERT(fabsf(ed->font_scale - target_scale) < 0.01f);
}

static void test_dbg_gutter_circle_geometry_and_zoom_clicks(void) {
    SCOPED_ENV(env) {
        BredEditor* ed = &env->ed;

        size_t bidx = bred_editor_find_or_create_buffer(ed, "gutter_demo.c");
        char   src[8192];
        size_t pos = 0u;
        for (int i = 1; i <= 120; ++i) {
            int w = 0;
            if (i == 100) {
                w = snprintf(src + pos,
                             sizeof(src) - pos,
                             "const char* long_line_100 = "
                             "\"012345678901234567890123456789012345678901234567890123456789"
                             "012345678901234567890123456789012345678901234567890123456789"
                             "012345678901234567890123456789012345678901234567890123456789"
                             "012345678901234567890123456789012345678901234567890123456789\";\n");
            } else {
                w = snprintf(src + pos, sizeof(src) - pos, "int line_%d = %d;\n", i, i);
            }
            SUMMA_TEST_ASSERT(w > 0 && pos + (size_t)w < sizeof(src));
            pos += (size_t)w;
        }
        SUMMA_TEST_ASSERT(bred_buffer_set_text(&ed->buffers[bidx], src));
        bred_editor_update(ed, &(KmInputState){0}); /* reports the change */
        SUMMA_TEST_ASSERT(bred_editor_switch_to_buffer_idx(ed, bidx));
        bred_editor_ensure_layout(ed);

        assert_true(env, "(dbg/toggle-breakpoint! \"gutter_demo.c\" 100)");
        assert_true(env, "(enable-breakpoint! (add-breakpoint! \"gutter_demo.c\" 101) #f)");

        /* 1. Bitmap mode across default, zoomed-out, and zoomed-in scales (unwrapped & soft-wrapped) */
        const float bitmap_scales[] = {2.0f, 1.0f, 3.0f, 4.0f};
        for (size_t i = 0; i < sizeof(bitmap_scales) / sizeof(bitmap_scales[0]); ++i) {
            set_editor_font_scale(ed, bitmap_scales[i]);
            ed->soft_wrap = false;
            assert_gutter_circle_invariants(ed, &env->eng, 0u, 99u, 100u, 101u, 1u);
            ed->soft_wrap = true;
            assert_gutter_circle_invariants(ed, &env->eng, 0u, 99u, 100u, 101u, 2u);
        }

        /* Bitmap gutter click hit-testing across default & zoomed scales */
        const float click_scales[] = {2.0f, 1.25f, 3.5f};
        for (size_t i = 0; i < sizeof(click_scales) / sizeof(click_scales[0]); ++i) {
            set_editor_font_scale(ed, click_scales[i]);
            assert_gutter_clicks_at_scale(env, 99u, 3u);
        }

        /* Zoom without re-rendering and verify click inside newly widened gutter hits live metrics */
        set_editor_font_scale(ed, 2.0f);
        ed->soft_wrap = false;
        bred_editor_render(ed, &env->eng);
        BredGutterMetrics old_bm = bred_editor_gutter_metrics(ed, &ed->buffers[bidx]);
        set_editor_font_scale(ed, 3.0f);
        BredGutterMetrics new_bm = bred_editor_gutter_metrics(ed, &ed->buffers[bidx]);
        SUMMA_TEST_ASSERT(new_bm.gutter_w > old_bm.gutter_w);
        float live_bm_y = ed->panes[0].rect.y + 4.0f + 4.5f * new_bm.line_h;
        dbg_click(env, ed->panes[0].rect.x + (old_bm.gutter_w + new_bm.gutter_w) * 0.5f, live_bm_y);
        SUMMA_TEST_ASSERT(has_breakpoint(env, 104u));
        dbg_click(env, ed->panes[0].rect.x + (old_bm.gutter_w + new_bm.gutter_w) * 0.5f, live_bm_y);
        SUMMA_TEST_ASSERT(!has_breakpoint(env, 104u));

        /* 2. TTF mode across default, zoomed-out, and zoomed-in scales (unwrapped & soft-wrapped) */
        set_editor_font_scale(ed, 2.0f);
        SUMMA_TEST_ASSERT(bred_editor_load_font(ed, &env->eng, "komodo/tests/data/test_mono.ttf", 16.0f));
        const float ttf_scales[] = {2.0f, 1.5f, 1.0f, 2.5f, 3.0f, 4.0f};
        for (size_t i = 0; i < sizeof(ttf_scales) / sizeof(ttf_scales[0]); ++i) {
            set_editor_font_scale(ed, ttf_scales[i]);
            ed->soft_wrap = false;
            assert_gutter_circle_invariants(ed, &env->eng, 0u, 99u, 100u, 101u, 1u);
            ed->soft_wrap = true;
            assert_gutter_circle_invariants(ed, &env->eng, 0u, 99u, 100u, 101u, 2u);
        }

        /* TTF gutter click hit-testing across default & zoomed scales */
        const float ttf_click_scales[] = {2.0f, 1.25f, 3.0f};
        for (size_t i = 0; i < sizeof(ttf_click_scales) / sizeof(ttf_click_scales[0]); ++i) {
            set_editor_font_scale(ed, ttf_click_scales[i]);
            assert_gutter_clicks_at_scale(env, 99u, 3u);
        }

        /* TTF zoom without re-rendering: click inside newly widened gutter */
        set_editor_font_scale(ed, 2.0f);
        ed->soft_wrap = false;
        bred_editor_render(ed, &env->eng);
        BredGutterMetrics old_tm = bred_editor_gutter_metrics(ed, &ed->buffers[bidx]);
        set_editor_font_scale(ed, 3.0f);
        BredGutterMetrics new_tm = bred_editor_gutter_metrics(ed, &ed->buffers[bidx]);
        SUMMA_TEST_ASSERT(new_tm.gutter_w > old_tm.gutter_w);
        float live_tm_y = ed->panes[0].rect.y + 4.0f + 4.5f * new_tm.line_h;
        dbg_click(env, ed->panes[0].rect.x + (old_tm.gutter_w + new_tm.gutter_w) * 0.5f, live_tm_y);
        SUMMA_TEST_ASSERT(has_breakpoint(env, 104u));
        dbg_click(env, ed->panes[0].rect.x + (old_tm.gutter_w + new_tm.gutter_w) * 0.5f, live_tm_y);
        SUMMA_TEST_ASSERT(!has_breakpoint(env, 104u));

        /* 3. Right split pane (pane_rect.x > 0.0f) */
        set_editor_font_scale(ed, 2.5f);
        ed->soft_wrap = false;
        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "split-window-right"));
        bred_editor_ensure_layout(ed);
        SUMMA_TEST_ASSERT_EQ(2u, ed->pane_count);
        SUMMA_TEST_ASSERT(ed->panes[1].rect.x > 0.0f);
        assert_gutter_circle_invariants(ed, &env->eng, 1u, 99u, 100u, 101u, 1u);
    }
}

static void test_dbg_sidebar_interactions(void) {
    SCOPED_ENV(env) {
        BredEditor* const ed = &env->ed;
        assert_true(env, "(dbg/toggle-breakpoint! \"demo.c\" 12)");
        assert_true(env, "(mock!)");

        /* Its share of the frame is that of its window, and outlives closing it. */
        assert_eval(env,
                    "(#t #t)",
                    "(let ((share (lambda () (field (debugger-settings) 'sidebar_ratio)))"
                    "      (window (car (filter (lambda (w) (string=? (bred/window-buffer w) \"*debugger*\")) "
                    "(bred/window-list)))))"
                    "  (bred/set-window-ratio! window 0.6)"
                    "  (let ((before (share)))"
                    "    (run! \"dbg-toggle-sidebar\" \"dbg-toggle-sidebar\")"
                    "    (list (< 0.39 before 0.41) (< 0.39 (share) 0.41))))");

        /* Clicks expand, watch, remove, enable, and select, and leave the focus on the sidebar. */
        dbg_click_text(env, "*debugger*", "> pos", "pos");
        assert_eval(env, "(#t 2)", "(list (var-expanded? (local 'pos)) (child-count (local 'pos)))");
        assert_eval(env, "1", "(length (rows-with \"x: 3.0\"))");
        dbg_click_text(env, "*debugger*", "  counter", "+W");
        assert_eval(env, "(#f \"counter\")", "(list (watch-scheme? (watch 0)) (watch-expr (watch 0)))");
        assert_eval(env, "1", "(begin (add-watch! \"(* vx vy)\" #t) (length (rows-with \"[SCM] (* vx vy): 12\")))");
        dbg_click_text(env, "*debugger*", "a x", "x");
        assert_eval(env, "(\"(* vx vy)\")", "(map watch-expr (watch-list))");
        dbg_click_text(env, "*debugger*", "[x] demo.c:12", "[x]");
        assert_eval(env, "(#f 1)", "(list (breakpoint-enabled? (bp 0)) (length (rows-with \"[ ] demo.c:12\")))");
        dbg_click_text(env, "*debugger*", "#1 main()", "main");
        assert_eval(env, "(1 argc)", "(list (active-frame) (car (names)))");
        assert_eval(env, "\"*debugger*\"", "(bred/buffer-name)");

        dbg_click_text(env, "*debugger*", "Inspect", "Regs");
        assert_eval(env, "(#t 1)", "(list (pair? (register-list)) (length (rows-with \"pc \")))");
        dbg_click_text(env, "*debugger*", "Inspect", "Mem");
        assert_eval(env, "1", "(length (rows-with \"Addr: <unset>\"))");
        assert_eval(env, "8", "(begin (read-memory! \"0x1000\" 64) (- (length (sidebar-rows)) 1))");
        dbg_click_text(env, "*debugger*", "Inspect", "Disasm");
        assert_eval(env, "1", "(length (rows-with \"> \"))");
        dbg_click_text(env, "*debugger*", "Inspect", "Inspect");

        /* Sections fold. */
        dbg_click_text(env, "*debugger*", "v LOCALS", "LOCALS");
        assert_eval(env, "0", "(length (rows-with \"argc\"))");

        /* Keys work on the row at point, F-keys still debug, and ESC goes back. */
        dbg_click_text(env, "*debugger*", "> LOCALS", "LOCALS");
        assert_eval(env, "ok", "(begin (dbg/select-frame! 0) (bred/set-point! 3 0) 'ok)");
        dbg_key(env, KM_KEY_DOWN, 0u);
        assert_eval(env, "4", "(bred/point-line)");
        bred_editor_update(ed, &(KmInputState){.text_input = "/", .text_len = 1u});
        assert_eval(env, "hex", "(var-format (local 'vx))");
        const char* const before = "(frame-line (top))";
        assert_eval(env, "12", before);
        dbg_key(env, KM_KEY_F10, 0u);
        assert_eval(env, "(13 \"*debugger*\")", "(list (frame-line (top)) (bred/buffer-name))");
        dbg_key(env, KM_KEY_ESCAPE, 0u);
        SUMMA_TEST_ASSERT_EQ_STR("Editor focused", ed->echo);
        assert_eval(env, "\"*scratch*\"", "(bred/buffer-name)");

        /* It moves to the other side with the same share. */
        assert_eval(env,
                    "(#t #t)",
                    "(begin (run! \"dbg-toggle-sidebar-side\")"
                    "       (let ((now (debugger-settings)))"
                    "         (list (field now 'sidebar_dock_left) (< 0.39 (field now 'sidebar_ratio) 0.41))))");
    }
}

static void unlink_tmp_file(char* path) {
    (void)unlink(path);
    free(path);
}

#define SCOPED_TMP_FILE(var, init) SUMMA_TEST_SCOPED_VALUE(BredOwnedStr, var, init, unlink_tmp_file)

static char* write_temp(const char* name, const char* content) {
    char path[BRED_PATH_CAP];
    dbg_tmp_path(path, sizeof(path), name);
    dbg_write_file(path, content, 0644);
    return strdup(path);
}

/* Loads a Daybreak map the way a user does, from a file. */
static void assert_daybreak_map(DbgEnvPtr env, bool loads, const char* json) {
    SCOPED_TMP_FILE(path, write_temp("daymap.json", json)) {
        dbg_define(env, "map-path", path);
        assert_eval(env, loads ? "#t" : "#f", "(dbg/load-daybreak-map! map-path)");
    }
}

/* An adapter whose locals are `scripted-locals` and whose stops are `scripted-stacks`, one for each step taken. Steps
 * are counted by kind. */
static const char SCRIPTED_ADAPTER[] =
    "(define scripted-locals '())"
    "(define scripted-stacks '(()))"
    "(define taken '())"
    "(define (count kind) (length (filter (lambda (t) (eq? t kind)) taken)))"
    "(define (frame id func file line) (list (cons 'id id) (cons 'func func) (cons 'file file) (cons 'line line)))"
    "(dbg/register-adapter! \"scripted\" \"SCRIPTED\""
    "  (lambda ()"
    "    (define (step kind)"
    "      (cons kind (lambda ()"
    "        (set! taken (cons kind taken))"
    "        (when (pair? (cdr scripted-stacks)) (set! scripted-stacks (cdr scripted-stacks)))"
    "        (dbg/notify-stopped! 'step) #t)))"
    "    (list (cons 'launch (lambda (config) (dbg/notify-stopped! 'breakpoint) #t))"
    "          (step 'step-over) (step 'step-into) (step 'step-out)"
    "          (cons 'stack (lambda (thread) (car scripted-stacks)))"
    "          (cons 'locals (lambda (frame) scripted-locals)))))";

static void test_dbg_daybreak_map_parsing_and_formatting(void) {
    static const char* const DAYMAP_JSON =
        "{\n"
        "  \"version\": 1,\n"
        "  \"entry\": \"/repo/app.day\",\n"
        "  \"modules\": [\"/repo/helper.day\", \"/repo/app.day\"],\n"
        "  \"functions\": [\n"
        "    {\"name\": \"scale_add\", \"file\": \"/repo/helper.day\", \"line\": 3, \"return_type\": \"int\"},\n"
        "    {\"name\": \"main\", \"file\": \"/repo/app.day\", \"line\": 10, \"return_type\": \"int\"}\n"
        "  ],\n"
        "  \"enums\": [\n"
        "    {\"name\": \"Option\", \"file\": \"/repo/app.day\", \"line\": 1, \"variants\": [\n"
        "      {\"name\": \"None\", \"c_name\": \"Option_None\", \"value\": 0},\n"
        "      {\"name\": \"Some\", \"c_name\": \"Option_Some\", \"value\": 100}\n"
        "    ]},\n"
        "    {\"name\": \"Color\", \"file\": \"/repo/app.day\", \"line\": 5, \"variants\": [\n"
        "      {\"name\": \"Red\", \"c_name\": \"Color_Red\", \"value\": 0},\n"
        "      {\"name\": \"Green\", \"c_name\": \"Color_Green\", \"value\": 1}\n"
        "    ]}\n"
        "  ],\n"
        "  \"structs\": [\n"
        "    {\"name\": \"Pair\", \"kind\": \"struct\", \"file\": \"/repo/app.day\", \"line\": 8}\n"
        "  ],\n"
        "  \"synthetic_prefixes\": [\"db_match_\", \"_db_\", \"__db_\"]\n"
        "}\n";

    SCOPED_ENV(env) {
        assert_daybreak_map(env, true, DAYMAP_JSON);
        /* What is not a map leaves the loaded one alone. */
        assert_daybreak_map(env, false, "[1, 2]");
        assert_daybreak_map(env, false, "{\"modules\": ");

        /* Temporaries of the compiler are left out, and the rest shows as Daybreak would write it. */
        assert_true(env, SCRIPTED_ADAPTER);
        assert_true(env,
                    "(begin"
                    "  (define (var name type value) (list (cons 'name name) (cons 'type type) (cons 'value value)))"
                    "  (set! scripted-stacks (list (list (frame 1 \"main\" \"/repo/app.day\" 10))))"
                    "  (set! scripted-locals"
                    "    (list (var \"db_match_0\" \"\" \"\") (var \"_db_tmp\" \"\" \"\") (var \"__db_res\" \"\" \"\")"
                    "          (var \"opt\" \"Option\" \"100\") (var \"col\" \"enum Color\" \"Color_Red\")"
                    "          (var \"msg\" \"ccstring\" \"0x100003f90 \\\"hello\\\"\")"
                    "          (var \"ss\" \"SummaString\" \"{value = 0x100 \\\"daybreak\\\", length = 8}\")"
                    "          (var \"primes\" \"int[3]\" \"{2, 3, 5}\")"
                    /* A long value can be cut short. */
                    "          (var \"cut\" \"char *\" \"0x1 \\\"caf\")))"
                    "  (dbg/launch! \"app\" \"\" \"scripted\"))");
        assert_eval(env, "(opt col msg ss primes cut)", "(names)");
        assert_eval(
            env,
            "(\"Option.Some\" \"Color.Red\" \"\"hello\"\" \"\"daybreak\" (len=8)\" \"[2, 3, 5]\" \"0x1 \"caf\")",
            "(map var-display (local-list))");

        assert_true(env, "(dbg/daybreak-active?)");
        assert_eval(env,
                    "(\"Option.Some\" \"Color.Green\" #f)",
                    "(list (dbg/daybreak-enum-name \"Option\" 100) (dbg/daybreak-enum-name \"Color\" \"Color_Green\")"
                    "      (dbg/daybreak-enum-name \"Option\" 5))");
        assert_true(env, "(dbg/define-daybreak-target! \"e1\" \"euler/001.day\" \"daybreak/examples\")");
        assert_eval(env, "(\"e1\")", "(target-names)");
    }
}

static void test_dbg_daybreak_step_filtering(void) {
    SCOPED_ENV(env) {
        assert_daybreak_map(env, true, "{\"version\":1,\"entry\":\"/repo/app.day\",\"modules\":[\"/repo/app.day\"]}");
        assert_true(env, SCRIPTED_ADAPTER);
        assert_true(env,
                    "(begin"
                    "  (define (at line) (frame 2 \"main\" \"/repo/app.day\" line))"
                    "  (define runtime (frame 1 \"db_list_new\" \"/repo/daybreak/include/daybreak/db_runtime.h\" 62))"
                    "  (define summa (frame 1 \"summa_string_make\" \"/repo/include/summa/string/string.h\" 80))"
                    "  (set! scripted-stacks"
                    "    (list (list (at 10)) (list runtime (at 10)) (list summa (at 11))"
                    "          (list (at 12) (frame 3 \"start\" \"\" 1))))"
                    "  (dbg/launch! \"/repo/app\" \"\" \"scripted\"))");

        /* A step into the runtime steps out until it is back in Daybreak code. */
        assert_eval(env,
                    "(#t 1 2 \"/repo/app.day\" 12)",
                    "(let ((ok (dbg/step-into!)))"
                    "  (list ok (count 'step-into) (count 'step-out) (frame-raw-file (top)) (frame-line (top))))");

        /* It gives up when it never gets there. */
        assert_eval(env,
                    "(#t 32 \"stopped\")",
                    "(begin (set! scripted-stacks (list (list runtime (at 12)))) (set! taken '())"
                    "       (let ((ok (dbg/step-into!))) (list ok (count 'step-out) (dbg/state))))");

        /* Without the filter a step stays where it lands. */
        assert_true(env, "(dbg/daybreak-step-filter! #f)");
        assert_eval(env, "(#t 32)", "(let ((ok (dbg/step-into!))) (list ok (count 'step-out)))");
    }
}

static void test_dbg_scheme_backend_file_stepping_and_spans(void) {
    const char* scm_src = "(define (make-scale k)\n"
                          "  (lambda (v)\n"
                          "    (let ((nums (list k v)))\n"
                          "      (if (> v 0)\n"
                          "          (+ (* k v) (- v 1))\n"
                          "          0))))\n"
                          "(define scale3 (make-scale 3))\n"
                          "(scale3 5)\n";
    SCOPED_TMP_FILE(scm_path, write_temp("sform.scm", scm_src))
    SCOPED_ENV(env) {
        BredEditor* const ed = &env->ed;
        dbg_define(env, "path", scm_path);
        assert_true(env, "(dbg/toggle-breakpoint! path 5)");
        /* A Scheme program picks its backend by itself. */
        assert_moves(env, "(dbg/launch! path)", "stopped");
        assert_eval(env, "\"SCHEME\"", "(backend-label)");
        assert_true(env,
                    "(begin (define (span) (let ((f (top))) (list (frame-line f) (frame-col f) (frame-end-line f) "
                    "(frame-end-col f))))"
                    "       (>= (length (frame-list)) 2))");
        assert_eval(env, "(5 11 5 30)", "(span)");
        assert_eval(env, "(#t #t)", "(list (has? (stop-note) \"$form=\") (has? (stop-note) \"$branch=if:then\"))");

        /* The expression is highlighted, and drawing it works. */
        const size_t bidx = bred_editor_find_buffer(ed, strrchr(scm_path, '/') + 1);
        SUMMA_TEST_ASSERT(bidx != BRED_INVALID_IDX);
        BredDbgLineMarks marks = {0};
        SUMMA_TEST_ASSERT(bred_dbg_line_marks(ed, &ed->buffers[bidx], 5u, &marks));
        SUMMA_TEST_ASSERT(marks.has_span && marks.is_pc_span);
        SUMMA_TEST_ASSERT_EQ(10u, marks.col_start);
        SUMMA_TEST_ASSERT_EQ(29u, marks.col_end);
        SUMMA_TEST_SCOPED_VALUE(BredOwnedDrawList, dl, make_draw_list(), free_draw_list) {
            SUMMA_TEST_ASSERT(dl != nullptr);
            bred_editor_render_to_list(ed, &env->eng, dl, ed->viewport_bounds);
        }

        /* Bindings, among them captured ones, and lists. */
        assert_eval(
            env, "(\"5\" \"3\" #t)", "(list (shown 'v) (shown 'k) (has? (var-type (local 'k)) \"[capture]\"))");
        assert_eval(env,
                    "(\"3\" \"5\")",
                    "(begin (toggle-var! (local 'nums)) (map var-display (var-children (local 'nums))))");

        /* Both kinds of watches are Scheme here. */
        assert_eval(
            env, "(\"15\" \"8\")", "(begin (add-watch! \"(* k v)\" #f) (add-watch! \"(+ k v)\" #t) (values-of))");

        assert_moves(env, "(dbg/step-into!)", "stopped");
        assert_eval(env, "(5 14 5 21)", "(span)");
        assert_moves(env, "(dbg/step-over!)", "stopped");
        assert_eval(env, "((5 22 5 29) \"15\")", "(list (span) (shown '$result))");
        assert_moves(env, "(dbg/step-over!)", "stopped");
        assert_eval(env, "\"19\"", "(shown '$result)");
        assert_true(env, "(begin (dbg/select-frame! (- (length (frame-list)) 1)) (var? (local 'scale3)))");

        assert_moves(env, "(dbg/continue!)", "exited");
        assert_true(env, "(dbg/stop!)");
    }
}

/* Launches the Scheme program `text` under a name that is no file. */
static void launch_source(DbgEnvPtr env, const char* name, const char* text) {
    dbg_define(env, "source-name", name);
    dbg_define(env, "source-text", text);
    assert_true(env, "(launch-config! (config source-name \"scheme\" #f (cons 'source source-text)))");
}

static void test_dbg_scheme_backend_cond_bp_inline_stop_restart(void) {
    SCOPED_ENV(env) {
        assert_true(env, "(set-breakpoint-condition! (add-breakpoint! \"*inline-loop*\" 2) \"(= i 4)\" #f)");
        launch_source(env,
                      "*inline-loop*",
                      "(let loop ((i 0))\n"
                      "  (if (= i 6)\n"
                      "      i\n"
                      "      (loop (+ i 1))))\n");
        SUMMA_TEST_ASSERT(dbg_poll_until(env, "stopped"));
        assert_eval(env, "(\"4\" #t)", "(list (shown 'i) (> (frame-tail (top)) 0))");

        assert_moves(env, "(restart!)", "stopped");
        assert_eval(env, "\"4\"", "(shown 'i)");
        assert_true(env, "(dbg/stop!)");

        /* A program that never ends is stopped too, and can be paused. */
        launch_source(env, "*inf*", "(let loop () (loop))");
        assert_moves(env, "(dbg/pause!)", "stopped");
        assert_true(env, "(dbg/continue!)");
        assert_eval(env, "(#t #f)", "(let ((ok (dbg/stop!))) (list ok (active?)))");

        /* So is one that is still running when the editor closes. */
        launch_source(env, "*inf*", "(let loop () (loop))");
    }
}

static void test_dbg_persistent_expansion_across_steps(void) {
    SCOPED_ENV(env) {
        assert_true(env, "(mock!)");
        assert_true(env, "(begin (define (pos) (local 'pos)) (define (x) (child (pos) 0)) (toggle-var! (pos)))");
        assert_eval(env, "ok", "(begin (define before (var-raw (x))) (cycle-var-format! (x)) 'ok)");
        assert_eval(env, "(#t 2 hex)", "(list (var-expanded? (pos)) (child-count (pos)) (var-format (x)))");
        assert_eval(env,
                    "(#t 2 hex)",
                    "(begin (dbg/step-over!) (list (var-expanded? (pos)) (child-count (pos)) (var-format (x))))");

        /* Continuing changes pos.x. */
        assert_true(env, "(begin (add-breakpoint! \"demo.c\" 12) (dbg/continue!))");
        assert_eval(env,
                    "(#t 2 hex #t #f)",
                    "(list (var-expanded? (pos)) (child-count (pos)) (var-format (x)) (var-changed? (x))"
                    "      (string=? before (var-raw (x))))");

        assert_eval(
            env,
            "(#t 2)",
            "(begin (dbg/select-frame! 1) (dbg/select-frame! 0) (list (var-expanded? (pos)) (child-count (pos))))");
        assert_eval(env,
                    "(#f #f)",
                    "(begin (toggle-var! (pos))"
                    "       (let ((now (var-expanded? (pos)))) (dbg/step-over!) (list now (var-expanded? (pos)))))");
    }
}

static void test_dbg_expandable_watches_and_host_scheme_watches(void) {
    SCOPED_ENV(env) {
        assert_true(env, "(mock!)");

        /* A struct expands in a watch as among the locals, and stays so. */
        assert_eval(
            env, "ok", "(begin (add-watch! \"pos\" #f) (define (w i) (watch-var (watch i))) (toggle-var! (w 0)) 'ok)");
        assert_eval(env, "(1 1)", "(list (length (rows-with \"x:\")) (length (rows-with \"y:\")))");
        assert_eval(env, "ok", "(begin (define before (var-raw (child (w 0) 0))) 'ok)");
        assert_eval(env, "(#t 2)", "(begin (dbg/step-over!) (list (var-expanded? (w 0)) (child-count (w 0))))");
        assert_eval(env,
                    "(#t 2 #t #f)",
                    "(begin (add-breakpoint! \"demo.c\" 12) (dbg/continue!)"
                    "       (list (var-expanded? (w 0)) (child-count (w 0)) (var-changed? (child (w 0) 0))"
                    "             (string=? before (var-raw (child (w 0) 0)))))");

        /* What a Scheme watch returns expands too: an alist by its keys, and a vector page by page. */
        assert_eval(env,
                    "(struct (\"a\" \"b\") (\"1\" \"2\"))",
                    "(begin (add-watch! \"'((a . 1) (b . 2))\" #t) (toggle-var! (w 1))"
                    "       (list (var-kind (w 1)) (map var-name (var-children (w 1)))"
                    "             (map var-display (var-children (w 1)))))");
        assert_eval(env,
                    "(array 70 (0 32 #t))",
                    "(begin (add-watch! \"(make-vector 70 42)\" #t) (toggle-var! (w 2))"
                    "       (list (var-kind (w 2)) (var-total (w 2)) (page (w 2))))");
        assert_eval(env, "(32 32 #t)", "(begin (turn-page! (w 2) 1) (page (w 2)))");
        assert_eval(env, "(64 6 #f)", "(begin (turn-page! (w 2) 1) (page (w 2)))");
        assert_eval(env,
                    "(#t #t (\"pos\"))",
                    "(let* ((a (dbg/remove-watch! (watch-id (watch 2)))) (b (dbg/remove-watch! (watch-id (watch 1)))))"
                    "  (list a b (map watch-expr (watch-list))))");
    }
}

static void test_dbg_array_pagination_mock_and_scheme(void) {
    SCOPED_ENV(env) {
        assert_true(env, "(mock!)");
        assert_eval(env, "ok", "(begin (define (samples) (local 'samples)) (toggle-var! (samples)) 'ok)");
        assert_eval(env,
                    "(150 (0 32 #t) \"[0]\" \"[31]\")",
                    "(list (var-total (samples)) (page (samples)) (var-name (child (samples) 0))"
                    "      (var-name (child (samples) 31)))");
        assert_eval(env,
                    "((32 32 #t) \"[32]\")",
                    "(begin (turn-page! (samples) 1) (list (page (samples)) (var-name (child (samples) 0))))");

        /* A step keeps the page and shows which elements changed. */
        assert_eval(
            env,
            "(#t (32 32 #t) #f #t)",
            "(let ((before (var-raw (child (samples) 0))))"
            "  (dbg/step-over!)"
            "  (list (var-expanded? (samples)) (page (samples)) (string=? before (var-raw (child (samples) 0)))"
            "        (var-changed? (child (samples) 0))))");
        assert_eval(env, "(140 10 #f)", "(begin (page-var! (samples) 140) (page (samples)))");
        assert_eval(env, "\"[149]\"", "(var-name (child (samples) 9))");
        assert_eval(env, "(108 32 #t)", "(begin (turn-page! (samples) -1) (page (samples)))");
        assert_eval(env, "(108 16 #t)", "(begin (dbg/set-page-size! 16) (page (samples)))");
        assert_eval(env, "32", "(begin (dbg/stop!) (dbg/set-page-size! 32) (page-size))");

        /* Lists, vectors and bytevectors of a Scheme target. */
        assert_true(env, "(dbg/toggle-breakpoint! \"*big-scm*\" 8)");
        launch_source(env,
                      "*big-scm*",
                      "(define (make-seq n acc)\n"
                      "  (if (< n 0) acc (make-seq (- n 1) (cons n acc))))\n"
                      "(let* ((big-list (make-seq 99 '()))\n"
                      "       (big-vec  (list->vector big-list))\n"
                      "       (big-bv   (make-bytevector 100 0)))\n"
                      "  (bytevector-u8-set! big-bv 0 5)\n"
                      "  (bytevector-u8-set! big-bv 99 99)\n"
                      "  (+ (car big-list) (vector-ref big-vec 99) (bytevector-u8-ref big-bv 99)))\n");
        SUMMA_TEST_ASSERT(dbg_poll_until(env, "stopped"));
        assert_eval(
            env,
            "((100 (0 32 #t) \"[0]\" \"0\" \"[31]\" \"31\") (100 (0 32 #t) \"[0]\" \"0\" \"[31]\" \"31\")"
            " (100 (0 32 #t) \"[0]\" \"5\" \"[31]\" \"0\"))",
            "(map (lambda (name)"
            "       (toggle-var! (local name))"
            "       (let* ((v (local name)) (a (child v 0)) (b (child v 31)))"
            "         (list (var-total v) (page v) (var-name a) (var-display a) (var-name b) (var-display b))))"
            "     '(big-list big-vec big-bv))");
        assert_eval(env,
                    "(((96 4 #f) \"[99]\" \"99\") ((96 4 #f) \"[99]\" \"99\") ((96 4 #f) \"[99]\" \"99\"))",
                    "(map (lambda (name)"
                    "       (page-var! (local name) 96)"
                    "       (let ((v (local name)))"
                    "         (list (page v) (var-name (child v 3)) (var-display (child v 3)))))"
                    "     '(big-list big-vec big-bv))");

        /* So does a watch that runs in the target. */
        assert_eval(
            env,
            "(80 (32 32 #t) \"32\")",
            "(begin (add-watch! \"(vector-copy big-vec 0 80)\" #t)"
            "       (toggle-var! (watch-var (watch 0))) (turn-page! (watch-var (watch 0)) 1)"
            "       (let ((v (watch-var (watch 0)))) (list (var-total v) (page v) (var-display (child v 0)))))");
    }
}

static void test_dbg_dynamic_array_pointer_int_pairing(void) {
    SCOPED_ENV(env) {
        assert_true(env, "(mock!)");

        /* Picking a length and a pointer, in either order, makes an array of them. */
        assert_eval(env, "ok", "(begin (define (buf) (local 'dyn_buf)) 'ok)");
        assert_eval(env,
                    "(#t #f #t 1)",
                    "(let ((ok (pair-var! (local 'dyn_len) #f)))"
                    "  (list ok (and (car (pairing)) #t) (and (cdr (pairing)) #t) (length (rows-with \"Pair: "
                    "len=dyn_len\"))))");
        assert_eval(env, "(#t #f)", "(let ((ok (pair-var! (buf) #f))) (list ok (pairing)))");
        assert_eval(env,
                    "(#t 75 #t (0 32 #t) \"[0]\" \"1001\")",
                    "(list (and (var-pair (buf)) #t) (var-total (buf)) (var-expanded? (buf)) (page (buf))"
                    "      (var-name (child (buf) 0)) (var-display (child (buf) 0)))");
        assert_eval(env, "\"[32]\"", "(begin (turn-page! (buf) 1) (var-name (child (buf) 0)))");
        assert_eval(env,
                    "((64 11 #f) \"[74]\")",
                    "(begin (page-var! (buf) 64) (list (page (buf)) (var-name (child (buf) 10))))");

        /* A step keeps the pair and the page, and reads the elements again. */
        assert_eval(env,
                    "(#t #t (64 11 #f) #f #t)",
                    "(let ((before (var-raw (child (buf) 10))))"
                    "  (dbg/step-over!)"
                    "  (list (and (var-pair (buf)) #t) (var-expanded? (buf)) (page (buf))"
                    "        (string=? before (var-raw (child (buf) 10))) (var-changed? (child (buf) 10))))");

        assert_eval(env,
                    "(#t #f #f 0)",
                    "(let ((ok (unpair! (var-pair (buf)))))"
                    "  (list ok (var-pair (buf)) (has? (var-display (buf)) \"[len=\") (child-count (buf))))");

        /* Two fields of a struct are paired for its type, which holds for a watch too. */
        assert_eval(env,
                    "(#t #t 40 #t (0 32 #t))",
                    "(begin"
                    "  (toggle-var! (local 'pkt))"
                    "  (pair-var! (child (local 'pkt) 0) (local 'pkt))"
                    "  (pair-var! (child (local 'pkt) 1) (local 'pkt))"
                    "  (let* ((pkt (local 'pkt)) (data (child pkt 0)))"
                    "    (list (var-expanded? pkt) (and (var-pair data) #t) (var-total data) (var-expanded? data) "
                    "(page data))))");
        assert_eval(env,
                    "(2 #t 40)",
                    "(begin"
                    "  (add-watch! \"pkt\" #f)"
                    "  (toggle-var! (watch-var (watch 0)))"
                    "  (let* ((pkt (watch-var (watch 0))) (data (child pkt 0)))"
                    "    (list (child-count pkt) (and (var-pair data) #t) (var-total data))))");

        assert_true(env, "(begin (dbg/pair-array! \"dyn_buf\" \"dyn_len\") (and (var-pair (buf)) #t))");
        assert_eval(env, "#f", "(begin (dbg/unpair-array! \"dyn_buf\") (var-pair (buf)))");
        assert_eval(env, "0", "(begin (dbg/clear-array-pairs!) (var-total (child (local 'pkt) 0)))");
        assert_eval(env, "16", "(begin (dbg/set-page-size! 16) (page-size))");
    }
}

int main(int argc, char** argv) {
    summa_test_begin("bred_dbg", argc, argv);
    SUMMA_TEST_RUN(test_dbg_mock_lifecycle_and_stepping);
    SUMMA_TEST_RUN(test_dbg_console_and_output_buffers);
    SUMMA_TEST_RUN(test_dbg_var_meta_and_format);
    SUMMA_TEST_RUN(test_dbg_sourcemap_and_gutter_ui);
    SUMMA_TEST_RUN(test_dbg_scheme_watches_and_marshaling);
    SUMMA_TEST_RUN(test_dbg_scheme_conditions);
    SUMMA_TEST_RUN(test_dbg_toolbar_hotkeys_and_minibuffer);
    SUMMA_TEST_RUN(test_dbg_commands_with_prompts);
    SUMMA_TEST_RUN(test_dbg_gutter_circle_geometry_and_zoom_clicks);
    SUMMA_TEST_RUN(test_dbg_sidebar_interactions);
    SUMMA_TEST_RUN(test_dbg_daybreak_map_parsing_and_formatting);
    SUMMA_TEST_RUN(test_dbg_daybreak_step_filtering);
    SUMMA_TEST_RUN(test_dbg_scheme_backend_file_stepping_and_spans);
    SUMMA_TEST_RUN(test_dbg_scheme_backend_cond_bp_inline_stop_restart);
    SUMMA_TEST_RUN(test_dbg_persistent_expansion_across_steps);
    SUMMA_TEST_RUN(test_dbg_expandable_watches_and_host_scheme_watches);
    SUMMA_TEST_RUN(test_dbg_array_pagination_mock_and_scheme);
    SUMMA_TEST_RUN(test_dbg_dynamic_array_pointer_int_pairing);
    return summa_test_end();
}
