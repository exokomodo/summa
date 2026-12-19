#define _POSIX_C_SOURCE 200809L
#define SUMMA_TEST_IMPLEMENTATION
#include <bred/bred_dbg.h>
#include <bred/bred_dbg.h> /* verify include guard */
#include <bred/bred_dbg_scheme.h>
#include <bred/bred_dbg_scheme_backend.h>
#include <bred/bred_dbg_sourcemap.h>
#include <bred/bred_dbg_ui.h>
#include <bred/bred_editor.h>
#include <komodo/km_engine.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/test/test.h>
#include <time.h>
#include <unistd.h>

typedef struct {
    KmEngine   eng;
    BredEditor ed;
    bool       ok;
} BredTestEnv;

typedef BredTestEnv* BredTestEnvPtr;

static BredTestEnvPtr make_env(void) {
    BredTestEnvPtr env = calloc(1u, sizeof(*env));
    if (!env)
        return nullptr;
    if (!km_engine_init(&env->eng, 960u, 600u, 1u)) {
        free(env);
        return nullptr;
    }
    BredInitOptions opts = {.no_init = true};
    if (!bred_editor_init_with_options(&env->ed, &env->eng, &opts)) {
        km_engine_free(&env->eng);
        free(env);
        return nullptr;
    }
    env->ok = true;
    return env;
}

static void free_env(BredTestEnvPtr env) {
    if (!env)
        return;
    if (env->ok)
        bred_editor_free(&env->ed);
    km_engine_free(&env->eng);
    free(env);
}

#define SCOPED_ENV(var) SUMMA_TEST_SCOPED_VALUE(BredTestEnvPtr, var, make_env(), free_env)

static void free_proc(BredDbgProc p) {
    bred_dbg_proc_stop(&p);
}

#define SCOPED_PROC(var, init) SUMMA_TEST_SCOPED_VALUE(BredDbgProc, var, init, free_proc)

static void test_dbg_mock_lifecycle_and_stepping(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(env && env->ok);
        BredEditor* ed = &env->ed;
        bred_dbg_use_mock_backend(ed);

        uint32_t bp = bred_dbg_add_breakpoint(ed, "demo.c", 12u, nullptr);
        SUMMA_TEST_ASSERT(bp != 0u);
        SUMMA_TEST_ASSERT(bred_dbg_breakpoint_at_line(ed->dbg, "demo.c", 12u) != nullptr);

        BredDbgLaunchConfig cfg = {
            .backend = BRED_DBG_BACKEND_MOCK,
        };
        snprintf(cfg.program, sizeof(cfg.program), "demo.c");
        SUMMA_TEST_ASSERT(bred_dbg_launch(ed, &cfg));
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_STOPPED, ed->dbg->state);
        SUMMA_TEST_ASSERT(ed->dbg->thread_count == 2u);
        SUMMA_TEST_ASSERT(ed->dbg->frame_count == 2u);
        SUMMA_TEST_ASSERT(ed->dbg->local_count >= 4u);
        SUMMA_TEST_ASSERT(ed->dbg->bps[0].verified);

        /* Step over increments counter and marks it changed */
        SUMMA_TEST_ASSERT(bred_dbg_step_over(ed));
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_STOPPED, ed->dbg->state);
        SUMMA_TEST_ASSERT_EQ_STR("counter", ed->dbg->locals[0].name);
        SUMMA_TEST_ASSERT_EQ_STR("2", ed->dbg->locals[0].display_val);
        SUMMA_TEST_ASSERT(ed->dbg->locals[0].changed);

        /* Expand struct var */
        BredDbgVar* pos = &ed->dbg->locals[3];
        SUMMA_TEST_ASSERT_EQ_STR("pos", pos->name);
        SUMMA_TEST_ASSERT(pos->has_children);
        SUMMA_TEST_ASSERT(bred_dbg_toggle_var_expand(ed, pos));
        SUMMA_TEST_ASSERT(pos->expanded);
        SUMMA_TEST_ASSERT_EQ(2u, pos->child_count);
        SUMMA_TEST_ASSERT_EQ_STR("x", pos->children[0].name);

        /* Format cycling on watch */
        uint32_t wid = bred_dbg_add_watch(ed, BRED_DBG_WATCH_NATIVE, "counter");
        SUMMA_TEST_ASSERT(wid != 0u);
        SUMMA_TEST_ASSERT_EQ_STR("2", ed->dbg->watches[0].value);
        SUMMA_TEST_ASSERT(bred_dbg_cycle_watch_format(ed, wid));
        SUMMA_TEST_ASSERT_EQ_STR("0x2", ed->dbg->watches[0].value);

        /* Frame selection switches locals */
        SUMMA_TEST_ASSERT(bred_dbg_select_frame(ed, 1u));
        SUMMA_TEST_ASSERT_EQ_STR("argc", ed->dbg->locals[0].name);

        /* Memory, registers, disassembly */
        SUMMA_TEST_ASSERT(bred_dbg_read_memory(ed, "0x100004000", 64u));
        SUMMA_TEST_ASSERT(ed->dbg->mem.valid);
        SUMMA_TEST_ASSERT_EQ(64u, ed->dbg->mem.len);
        SUMMA_TEST_ASSERT(bred_dbg_refresh_registers(ed));
        SUMMA_TEST_ASSERT(ed->dbg->reg_count == 2u);
        SUMMA_TEST_ASSERT(bred_dbg_refresh_disasm(ed, 0x100001000ULL, 8u));
        SUMMA_TEST_ASSERT_EQ(8u, ed->dbg->disasm_count);

        /* Continue hits breakpoint; removing bp lets continue exit */
        SUMMA_TEST_ASSERT(bred_dbg_continue(ed));
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_STOPPED, ed->dbg->state);
        SUMMA_TEST_ASSERT(bred_dbg_remove_breakpoint(ed, bp));
        SUMMA_TEST_ASSERT(bred_dbg_continue(ed));
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_EXITED, ed->dbg->state);

        SUMMA_TEST_ASSERT(bred_dbg_stop(ed));
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_IDLE, ed->dbg->state);
    }
}

static void test_dbg_console_and_output_buffers(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(env && env->ok);
        BredEditor* ed = &env->ed;
        bred_dbg_use_mock_backend(ed);

        SUMMA_TEST_ASSERT(bred_dbg_open_console(ed));
        SUMMA_TEST_ASSERT(bred_dbg_send_console(ed, "info locals"));
        size_t cidx = bred_editor_find_buffer(ed, "*dbg-console*");
        SUMMA_TEST_ASSERT(cidx != BRED_INVALID_IDX);
        char* text = bred_buffer_to_string(&ed->buffers[cidx], nullptr);
        SUMMA_TEST_ASSERT(text != nullptr);
        SUMMA_TEST_ASSERT(strstr(text, "[mock] info locals") != nullptr);
        free(text);

        bred_dbg_output_append(ed, "hello inferior\n", 15u);
        SUMMA_TEST_ASSERT(bred_dbg_open_output(ed));
        size_t oidx = bred_editor_find_buffer(ed, "*dbg-output*");
        SUMMA_TEST_ASSERT(oidx != BRED_INVALID_IDX);
        SUMMA_TEST_ASSERT(ed->buffers[oidx].read_only);
    }
}

static void test_dbg_var_meta_and_format(void) {
    BredDbgVar v = {0};
    snprintf(v.name, sizeof(v.name), "mask");
    snprintf(v.type_name, sizeof(v.type_name), "uint32_t");
    snprintf(v.raw_val, sizeof(v.raw_val), "10");
    bred_dbg_parse_value_meta(&v);
    SUMMA_TEST_ASSERT_EQ(BRED_DBG_VAL_UINT, v.val_kind);
    SUMMA_TEST_ASSERT_EQ(10u, v.scalar.u64);
    v.fmt = BRED_DBG_FMT_HEX;
    bred_dbg_format_var(&v);
    SUMMA_TEST_ASSERT_EQ_STR("0xa", v.display_val);
    v.fmt = BRED_DBG_FMT_BIN;
    bred_dbg_format_var(&v);
    SUMMA_TEST_ASSERT_EQ_STR("0b1010", v.display_val);
    v.fmt = BRED_DBG_FMT_DEC;
    bred_dbg_format_var(&v);
    SUMMA_TEST_ASSERT_EQ_STR("10", v.display_val);

    BredDbgVar ptr = {0};
    snprintf(ptr.name, sizeof(ptr.name), "node");
    snprintf(ptr.type_name, sizeof(ptr.type_name), "struct Node *");
    snprintf(ptr.raw_val, sizeof(ptr.raw_val), "0xdeadbeef");
    bred_dbg_parse_value_meta(&ptr);
    SUMMA_TEST_ASSERT_EQ(BRED_DBG_VAL_POINTER, ptr.val_kind);
    SUMMA_TEST_ASSERT_EQ(0xdeadbeefULL, ptr.scalar.addr);
    SUMMA_TEST_ASSERT(ptr.has_children);
}

static void test_dbg_proc_pipe_roundtrip(void) {
    BredDbgProc init = {0};
    bred_dbg_proc_init(&init);
    SCOPED_PROC(proc, init) {
        const char* const argv[] = {"/bin/cat", nullptr};
        SUMMA_TEST_ASSERT(bred_dbg_proc_spawn(&proc, argv, nullptr, false));
        const char* msg = "ping-bred\n";
        SUMMA_TEST_ASSERT(bred_dbg_proc_write_all(&proc, msg, strlen(msg)));

        char   acc[128] = {0};
        size_t pos      = 0;
        for (int i = 0; i < 100 && strstr(acc, "ping-bred") == nullptr; ++i) {
            char      chunk[64];
            ptrdiff_t n = bred_dbg_proc_read_stdout(&proc, chunk, sizeof(chunk));
            if (n > 0) {
                size_t copy = (size_t)n < (sizeof(acc) - 1u - pos) ? (size_t)n : (sizeof(acc) - 1u - pos);
                memcpy(acc + pos, chunk, copy);
                pos += copy;
                acc[pos] = '\0';
            } else {
                struct timespec ts = {0, 10000000L};
                (void)nanosleep(&ts, nullptr);
            }
        }
        SUMMA_TEST_ASSERT(strstr(acc, "ping-bred") != nullptr);
        SUMMA_TEST_ASSERT(bred_dbg_proc_is_alive(&proc, nullptr));
        bred_dbg_proc_stop(&proc);
        SUMMA_TEST_ASSERT(!bred_dbg_proc_is_alive(&proc, nullptr));
    }
}

static void test_dbg_sourcemap_and_gutter_ui(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(env && env->ok);
        BredEditor* ed = &env->ed;
        bred_dbg_use_mock_backend(ed);

        /* Bidirectional explicit prefix rewrite rule */
        SUMMA_TEST_ASSERT(bred_dbg_sourcemap_add(ed, "/build/docker/src", "/workspace/src"));
        char mapped[BRED_PATH_CAP] = {0};
        SUMMA_TEST_ASSERT(
            bred_dbg_sourcemap_to_local(ed->dbg, ed, "/build/docker/src/main.c", mapped, sizeof(mapped)));
        SUMMA_TEST_ASSERT_EQ_STR("/workspace/src/main.c", mapped);

        char remote[BRED_PATH_CAP] = {0};
        SUMMA_TEST_ASSERT(bred_dbg_sourcemap_to_remote(ed->dbg, "/workspace/src/main.c", remote, sizeof(remote)));
        SUMMA_TEST_ASSERT_EQ_STR("/build/docker/src/main.c", remote);

        /* Bazel execroot strip */
        bred_editor_set_project_root(ed, "/workspace");
        SUMMA_TEST_ASSERT(bred_dbg_sourcemap_to_local(
            ed->dbg, ed, "/root/.cache/bazel/execroot/_main/bred/main.c", mapped, sizeof(mapped)));
        SUMMA_TEST_ASSERT(strstr(mapped, "bred/main.c") != nullptr);

        /* Gutter left-click toggles BP, Shift-click disables it */
        size_t bidx = bred_editor_find_or_create_buffer(ed, "demo.c");
        bred_buffer_set_text(&ed->buffers[bidx], "int a = 1;\nint b = 2;\nint c = 3;\n");
        bred_editor_switch_to_buffer_idx(ed, bidx);
        bred_editor_ensure_layout(ed);
        bred_editor_render(ed, &env->eng);

        km_input_begin_frame(&env->eng.input);
        env->eng.input.mouse_x                      = 8.0f;
        env->eng.input.mouse_y                      = 24.0f;
        env->eng.input.mouse_pressed[KM_MOUSE_LEFT] = true;
        bred_editor_update(ed, &env->eng.input);
        const BredDbgBreakpoint* bp = bred_dbg_breakpoint_at_line(ed->dbg, "demo.c", 2u);
        SUMMA_TEST_ASSERT(bp != nullptr);
        SUMMA_TEST_ASSERT(bp->enabled);

        km_input_begin_frame(&env->eng.input);
        env->eng.input.mouse_x                      = 8.0f;
        env->eng.input.mouse_y                      = 24.0f;
        env->eng.input.mods                         = KM_MOD_SHIFT;
        env->eng.input.mouse_pressed[KM_MOUSE_LEFT] = true;
        bred_editor_update(ed, &env->eng.input);
        bp = bred_dbg_breakpoint_at_line(ed->dbg, "demo.c", 2u);
        SUMMA_TEST_ASSERT(bp != nullptr);
        SUMMA_TEST_ASSERT(!bp->enabled);

        /* PC line highlight + theme slots + render */
        BredDbgLaunchConfig cfg = {.backend = BRED_DBG_BACKEND_MOCK};
        snprintf(cfg.program, sizeof(cfg.program), "demo.c");
        SUMMA_TEST_ASSERT(bred_dbg_launch(ed, &cfg));
        bool is_top    = false;
        bool is_caller = false;
        SUMMA_TEST_ASSERT(bred_dbg_buffer_line_role(ed->dbg, &ed->buffers[bidx], 12u, &is_top, &is_caller));
        SUMMA_TEST_ASSERT(is_top);
        bred_editor_render(ed, &env->eng);

        /* Line edit delta shifts breakpoints below edit line */
        bred_dbg_on_buffer_lines_changed(ed, "demo.c", 3u, 0u, 5u);
        SUMMA_TEST_ASSERT(bred_dbg_breakpoint_at_line(ed->dbg, "demo.c", 4u) != nullptr);
    }
}

static void test_dbg_scheme_watches_and_marshaling(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(env && env->ok);
        BredEditor* ed = &env->ed;
        bred_dbg_use_mock_backend(ed);

        BredDbgLaunchConfig cfg = {.backend = BRED_DBG_BACKEND_MOCK};
        snprintf(cfg.program, sizeof(cfg.program), "demo.c");
        SUMMA_TEST_ASSERT(bred_dbg_launch(ed, &cfg));

        /* Direct frame local binding inside Scheme watch expression */
        uint32_t w1 = bred_dbg_add_watch(ed, BRED_DBG_WATCH_SCHEME, "(* vx vy)");
        SUMMA_TEST_ASSERT(w1 != 0u);
        SUMMA_TEST_ASSERT(!ed->dbg->watches[0].has_error);
        SUMMA_TEST_ASSERT(strcmp(ed->dbg->watches[0].value, "12") == 0 ||
                          strcmp(ed->dbg->watches[0].value, "12.0") == 0);

        /* Step updates Scheme watch automatically (vx becomes 4.0 after continue) */
        (void)bred_dbg_add_breakpoint(ed, "demo.c", 12u, nullptr);
        SUMMA_TEST_ASSERT(bred_dbg_continue(ed));
        SUMMA_TEST_ASSERT(ed->dbg->watches[0].changed);
        SUMMA_TEST_ASSERT(strcmp(ed->dbg->watches[0].value, "16") == 0 ||
                          strcmp(ed->dbg->watches[0].value, "16.0") == 0);

        /* Struct alist marshaling + (bred debug) dbg/field */
        char out[256] = {0};
        char err[256] = {0};
        SUMMA_TEST_ASSERT(bred_editor_eval_cstr(ed, "(import (bred debug))", out, sizeof(out)));
        SUMMA_TEST_ASSERT(bred_dbg_eval_scheme_expr(ed, "(dbg/field pos 'y)", out, sizeof(out), err, sizeof(err)));
        SUMMA_TEST_ASSERT(strcmp(out, "4") == 0 || strcmp(out, "4.0") == 0);

        /* Keyword collision safety: local named `do` must NOT shadow Scheme `do`, while `$do` resolves to 99 */
        SUMMA_TEST_ASSERT(bred_dbg_is_scheme_keyword("do"));
        SUMMA_TEST_ASSERT(bred_dbg_is_scheme_keyword("if"));
        SUMMA_TEST_ASSERT(!bred_dbg_is_scheme_keyword("vx"));
        SUMMA_TEST_ASSERT(bred_dbg_eval_scheme_expr(
            ed, "(+ $do (do ((i 0 (+ i 1))) ((= i 3) i)))", out, sizeof(out), err, sizeof(err)));
        SUMMA_TEST_ASSERT_EQ_STR("102", out);

        /* Error isolation: broken watch records error without affecting valid watches */
        uint32_t wbad = bred_dbg_add_watch(ed, BRED_DBG_WATCH_SCHEME, "(undefined-symbol 1 2)");
        SUMMA_TEST_ASSERT(wbad != 0u);
        SUMMA_TEST_ASSERT(ed->dbg->watches[1].has_error);
        SUMMA_TEST_ASSERT(strstr(ed->dbg->watches[1].value, "<error:") != nullptr);
        SUMMA_TEST_ASSERT(!ed->dbg->watches[0].has_error);

        /* Custom type pretty-printer (nakst/gf gf_hooks equivalent) */
        SUMMA_TEST_ASSERT(bred_dbg_register_printer(
            ed, "Vec2", "(lambda (v) (string-append \"V(\" (number->string (dbg/field v 'x)) \")\"))"));
        char pbuf[128] = {0};
        SUMMA_TEST_ASSERT(bred_dbg_format_with_printer(ed, &ed->dbg->locals[3], pbuf, sizeof(pbuf)));
        SUMMA_TEST_ASSERT(strstr(pbuf, "V(4") != nullptr);

        /* Pointer marshaling + predicate eval */
        BredDbgVar ptr = {0};
        snprintf(ptr.name, sizeof(ptr.name), "p");
        snprintf(ptr.type_name, sizeof(ptr.type_name), "int *");
        snprintf(ptr.raw_val, sizeof(ptr.raw_val), "0x1234");
        bred_dbg_parse_value_meta(&ptr);
        KmHostValue hv = bred_dbg_var_to_host_value(&ptr, 1);
        SUMMA_TEST_ASSERT_EQ(KM_HOST_LIST, hv.kind);
        km_host_value_free(&hv);

        bool pred = false;
        SUMMA_TEST_ASSERT(bred_dbg_eval_scheme_predicate(ed, "(> counter 5)", &pred, err, sizeof(err)));
        SUMMA_TEST_ASSERT(pred);
    }
}

static void click_at(BredEditor* ed, float x, float y) {
    KmInputState in     = {0};
    in.mouse_x          = x;
    in.mouse_y          = y;
    in.mouse_pressed[0] = true;
    in.mouse_down[0]    = true;
    in.mouse_clicks[0]  = 1u;
    bred_editor_update(ed, &in);
}

typedef char* BredOwnedStr;

static void test_dbg_toolbar_hotkeys_and_minibuffer(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(env && env->ok);
        BredEditor* ed = &env->ed;
        bred_dbg_use_mock_backend(ed);
        ed->has_viewport_bounds = true;
        ed->viewport_bounds     = (KmRect){0.0f, 0.0f, 960.0f, 600.0f};
        bred_editor_ensure_layout(ed);

        /* Before debug session, toolbar is hidden and panes start at y=0 */
        SUMMA_TEST_ASSERT(ed->panes[0].rect.y == 0.0f);

        BredDbgLaunchConfig cfg = {.backend = BRED_DBG_BACKEND_MOCK};
        snprintf(cfg.program, sizeof(cfg.program), "demo.c");
        SUMMA_TEST_ASSERT(bred_dbg_launch(ed, &cfg));
        bred_editor_ensure_layout(ed);

        /* Auto-shown during active session without overlapping panes */
        SUMMA_TEST_ASSERT(ed->dbg->toolbar_rect.h > 20.0f);
        SUMMA_TEST_ASSERT(ed->panes[0].rect.y >= ed->dbg->toolbar_rect.y + ed->dbg->toolbar_rect.h);
        SUMMA_TEST_ASSERT(bred_dbg_toolbar_button_count() == BRED_DBG_BTN_COUNT);

        /* Enabled/disabled gating while STOPPED vs RUNNING */
        SUMMA_TEST_ASSERT(bred_dbg_toolbar_button_enabled(ed, BRED_DBG_BTN_STEP_OVER));
        SUMMA_TEST_ASSERT(bred_dbg_toolbar_button_enabled(ed, BRED_DBG_BTN_STOP));
        ed->dbg->state = BRED_DBG_RUNNING;
        SUMMA_TEST_ASSERT(!bred_dbg_toolbar_button_enabled(ed, BRED_DBG_BTN_STEP_OVER));
        SUMMA_TEST_ASSERT(!bred_dbg_toolbar_button_enabled(ed, BRED_DBG_BTN_STEP_INTO));
        SUMMA_TEST_ASSERT(!bred_dbg_toolbar_button_enabled(ed, BRED_DBG_BTN_STEP_OUT));
        SUMMA_TEST_ASSERT(bred_dbg_toolbar_button_enabled(ed, BRED_DBG_BTN_CONTINUE_PAUSE));
        ed->dbg->state = BRED_DBG_STOPPED;

        /* Mouse hover echo & click hit-testing on Step Over & Toggle Sidebar */
        KmRect step_r = {0};
        SUMMA_TEST_ASSERT(bred_dbg_toolbar_button_rect(ed, BRED_DBG_BTN_STEP_OVER, &step_r));
        KmInputState hov = {0};
        hov.mouse_x      = step_r.x + step_r.w * 0.5f;
        hov.mouse_y      = step_r.y + step_r.h * 0.5f;
        bred_editor_update(ed, &hov);
        SUMMA_TEST_ASSERT(strstr(ed->echo, "Step Over") != nullptr);

        size_t before_line = ed->dbg->frames[0].line;
        click_at(ed, step_r.x + step_r.w * 0.5f, step_r.y + step_r.h * 0.5f);
        SUMMA_TEST_ASSERT(ed->dbg->frames[0].line > before_line);

        KmRect sb_r = {0};
        SUMMA_TEST_ASSERT(bred_dbg_toolbar_button_rect(ed, BRED_DBG_BTN_SIDEBAR, &sb_r));
        SUMMA_TEST_ASSERT(ed->dbg->sidebar_visible);
        SUMMA_TEST_ASSERT(ed->dbg->sidebar_rect.w >= 180.0f);
        click_at(ed, sb_r.x + sb_r.w * 0.5f, sb_r.y + sb_r.h * 0.5f);
        SUMMA_TEST_ASSERT(!ed->dbg->sidebar_visible);
        SUMMA_TEST_ASSERT(ed->dbg->sidebar_rect.w == 0.0f);

        /* F10 hotkey dispatches dbg-step-over */
        size_t       line2          = ed->dbg->frames[0].line;
        KmInputState fk             = {0};
        fk.keys_pressed[KM_KEY_F10] = true;
        bred_editor_update(ed, &fk);
        SUMMA_TEST_ASSERT(ed->dbg->frames[0].line > line2);

        /* Emacs chord C-c d v toggles sidebar */
        KmInputState c1      = {0};
        c1.mods              = KM_MOD_CTRL;
        c1.keys_pressed['c'] = true;
        bred_editor_update(ed, &c1);
        KmInputState c2  = {0};
        c2.text_input[0] = 'd';
        c2.text_len      = 1u;
        bred_editor_update(ed, &c2);
        KmInputState c3  = {0};
        c3.text_input[0] = 'v';
        c3.text_len      = 1u;
        bred_editor_update(ed, &c3);
        SUMMA_TEST_ASSERT(ed->dbg->sidebar_visible);

        /* Minibuffer Scheme watch submission */
        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "dbg-add-scheme-watch"));
        SUMMA_TEST_ASSERT_EQ(BRED_MINI_DBG_SCHEME_WATCH, ed->mini_mode);
        snprintf(ed->mini_input, sizeof(ed->mini_input), "(+ counter 10)");
        ed->mini_cursor                = strlen(ed->mini_input);
        KmInputState ent               = {0};
        ent.keys_pressed[KM_KEY_ENTER] = true;
        bred_editor_update(ed, &ent);
        SUMMA_TEST_ASSERT_EQ(BRED_MINI_NONE, ed->mini_mode);
        SUMMA_TEST_ASSERT_EQ(1u, ed->dbg->watch_count);
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_WATCH_SCHEME, ed->dbg->watches[0].kind);

        /* C-h ? help menu includes Debugger section */
        SUMMA_TEST_SCOPED_VALUE(
            BredOwnedStr, help, bred_help_build_menu(ed->cmds, ed->cmd_count, ed->binds, ed->bind_count), free) {
            SUMMA_TEST_ASSERT(help != nullptr);
            SUMMA_TEST_ASSERT(strstr(help, "## Debugger") != nullptr);
            SUMMA_TEST_ASSERT(strstr(help, "dbg-step-over") != nullptr);
        }

        /* Stop button click shuts down session */
        KmRect stop_r = {0};
        SUMMA_TEST_ASSERT(bred_dbg_toolbar_button_rect(ed, BRED_DBG_BTN_STOP, &stop_r));
        click_at(ed, stop_r.x + stop_r.w * 0.5f, stop_r.y + stop_r.h * 0.5f);
        SUMMA_TEST_ASSERT(!bred_dbg_is_active(ed));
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

static bool draw_list_contains_text(const KmDrawList* dl, const char* needle) {
    for (size_t i = 0; i < dl->count; ++i) {
        if (dl->cmds[i].kind == KM_CMD_TEXT) {
            const char* txt = km_draw_cmd_text_ptr(dl, &dl->cmds[i]);
            if (txt && strstr(txt, needle) != nullptr)
                return true;
        }
    }
    return false;
}

static void test_dbg_sidebar_interactions(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(env && env->ok);
        BredEditor* ed = &env->ed;
        bred_dbg_use_mock_backend(ed);
        ed->has_viewport_bounds = true;
        ed->viewport_bounds     = (KmRect){0.0f, 0.0f, 960.0f, 600.0f};

        (void)bred_dbg_add_breakpoint(ed, "demo.c", 12u, nullptr);
        BredDbgLaunchConfig cfg = {.backend = BRED_DBG_BACKEND_MOCK};
        snprintf(cfg.program, sizeof(cfg.program), "demo.c");
        SUMMA_TEST_ASSERT(bred_dbg_launch(ed, &cfg));
        bred_editor_ensure_layout(ed);
        SUMMA_TEST_ASSERT(ed->dbg->sidebar_visible);

        KmRect sb   = ed->dbg->sidebar_rect;
        float  tabh = 24.0f;
        float  rowh = 20.0f;
        float  by   = sb.y + tabh;

        /* 1. Divider resize drag */
        KmRect       div    = ed->dbg->sidebar_divider_rect;
        KmInputState dn     = {0};
        dn.mouse_x          = div.x + div.w * 0.5f;
        dn.mouse_y          = div.y + 40.0f;
        dn.mouse_pressed[0] = true;
        dn.mouse_down[0]    = true;
        bred_editor_update(ed, &dn);
        SUMMA_TEST_ASSERT(ed->dbg->sidebar_dragging_divider);
        KmInputState mv  = {0};
        mv.mouse_x       = 960.0f - 384.0f; /* 0.40 ratio */
        mv.mouse_y       = div.y + 40.0f;
        mv.mouse_down[0] = true;
        bred_editor_update(ed, &mv);
        SUMMA_TEST_ASSERT(ed->dbg->sidebar_ratio > 0.38f && ed->dbg->sidebar_ratio < 0.42f);
        KmInputState up = {0};
        up.mouse_x      = mv.mouse_x;
        up.mouse_y      = mv.mouse_y;
        bred_editor_update(ed, &up);
        SUMMA_TEST_ASSERT(!ed->dbg->sidebar_dragging_divider);

        sb = ed->dbg->sidebar_rect;

        /* 2. Click `pos` row (row 4) to expand struct children */
        SUMMA_TEST_ASSERT(!ed->dbg->locals[3].expanded);
        click_at(ed, sb.x + 20.0f, by + 4.0f * rowh + 10.0f);
        SUMMA_TEST_ASSERT(ed->dbg->sidebar_focused);
        SUMMA_TEST_ASSERT(ed->dbg->locals[3].expanded);
        SUMMA_TEST_ASSERT_EQ(2u, ed->dbg->locals[3].child_count);

        /* 3. Promote `counter` (row 1) to watch via [+W] button */
        click_at(ed, sb.x + sb.w - 14.0f, by + 1.0f * rowh + 10.0f);
        SUMMA_TEST_ASSERT_EQ(1u, ed->dbg->watch_count);
        SUMMA_TEST_ASSERT_EQ_STR("counter", ed->dbg->watches[0].expr);

        /* Add a Scheme watch and verify [SCM] renders */
        (void)bred_dbg_add_watch(ed, BRED_DBG_WATCH_SCHEME, "(* vx vy)");
        SUMMA_TEST_SCOPED_VALUE(BredOwnedDrawList, dl, make_draw_list(), free_draw_list) {
            SUMMA_TEST_ASSERT(dl != nullptr);
            bred_editor_render_to_list(ed, &env->eng, dl, ed->viewport_bounds);
            SUMMA_TEST_ASSERT(draw_list_contains_text(dl, "[SCM]"));
        }

        /* Delete watch 0 (now row 9: 0=LOCALS, 1..5 locals, 6..7 pos children, 8=WATCH, 9=watch0) */
        click_at(ed, sb.x + sb.w - 12.0f, by + 9.0f * rowh + 10.0f);
        SUMMA_TEST_ASSERT_EQ(1u, ed->dbg->watch_count);
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_WATCH_SCHEME, ed->dbg->watches[0].kind);

        /* Collapse `pos` so row indices are compact again */
        click_at(ed, sb.x + 20.0f, by + 4.0f * rowh + 10.0f);
        SUMMA_TEST_ASSERT(!ed->dbg->locals[3].expanded);

        /* Rows: 0=LOCALS, 1..5 locals, 6=WATCH, 7=watch0, 8=CALL STACK, 9=thread, 10=frame0, 11=frame1, 12=BPS, 13=bp0
         */
        /* 4. Click BP checkbox on row 13 to toggle enabled */
        SUMMA_TEST_ASSERT(ed->dbg->bps[0].enabled);
        click_at(ed, sb.x + 12.0f, by + 13.0f * rowh + 10.0f);
        SUMMA_TEST_ASSERT(!ed->dbg->bps[0].enabled);

        /* 5. Click stack frame #1 (row 11) -> switches active frame & locals */
        click_at(ed, sb.x + 24.0f, by + 11.0f * rowh + 10.0f);
        SUMMA_TEST_ASSERT_EQ(1u, ed->dbg->active_frame_idx);
        SUMMA_TEST_ASSERT_EQ_STR("argc", ed->dbg->locals[0].name);

        /* 6. Switch tabs: Regs, Mem, Disasm */
        float tw = sb.w / 5.0f;
        click_at(ed, sb.x + tw * 1.5f, sb.y + tabh * 0.5f);
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_TAB_REGS, ed->dbg->sidebar_tab);
        SUMMA_TEST_ASSERT(ed->dbg->reg_count > 0u);
        click_at(ed, sb.x + tw * 2.5f, sb.y + tabh * 0.5f);
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_TAB_MEM, ed->dbg->sidebar_tab);
        click_at(ed, sb.x + tw * 3.5f, sb.y + tabh * 0.5f);
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_TAB_DISASM, ed->dbg->sidebar_tab);
        SUMMA_TEST_ASSERT(ed->dbg->disasm_count > 0u);

        /* 7. Mouse wheel scroll in Disasm */
        KmInputState wh = {0};
        wh.mouse_x      = sb.x + 40.0f;
        wh.mouse_y      = by + 40.0f;
        wh.scroll_y     = -1.0f;
        bred_editor_update(ed, &wh);
        SUMMA_TEST_ASSERT(ed->dbg->sidebar_scroll_y >= 0.0f);

        /* 8. Keyboard nav + F10 passthrough + ESC unfocus */
        ed->dbg->sidebar_focused      = true;
        ed->dbg->sidebar_tab          = BRED_DBG_TAB_INSPECT;
        ed->dbg->sidebar_selected_row = 0;
        KmInputState kd               = {0};
        kd.keys_pressed[KM_KEY_DOWN]  = true;
        bred_editor_update(ed, &kd);
        SUMMA_TEST_ASSERT_EQ(1, ed->dbg->sidebar_selected_row);

        size_t       fline           = ed->dbg->frames[0].line;
        KmInputState f10             = {0};
        f10.keys_pressed[KM_KEY_F10] = true;
        bred_editor_update(ed, &f10);
        SUMMA_TEST_ASSERT(ed->dbg->frames[0].line > fline);
        SUMMA_TEST_ASSERT(ed->dbg->sidebar_focused);

        KmInputState esc                = {0};
        esc.keys_pressed[KM_KEY_ESCAPE] = true;
        bred_editor_update(ed, &esc);
        SUMMA_TEST_ASSERT(!ed->dbg->sidebar_focused);
    }
}

static void unlink_tmp_file(char* path) {
    if (path) {
        (void)unlink(path);
        free(path);
    }
}

#define SCOPED_TMP_FILE(var, init) SUMMA_TEST_SCOPED_VALUE(BredOwnedStr, var, init, unlink_tmp_file)

static char* write_temp_scm(const char* tag, const char* content) {
    const char* dir = getenv("TEST_TMPDIR");
    if (!dir || !dir[0])
        dir = "/tmp";
    char path[BRED_PATH_CAP];
    snprintf(path, sizeof(path), "%.420s/%s_%ld.scm", dir, tag, (long)getpid());
    FILE* fp = fopen(path, "wb");
    if (!fp)
        return nullptr;
    (void)fwrite(content, 1u, strlen(content), fp);
    fclose(fp);
    size_t n   = strlen(path);
    char*  dup = malloc(n + 1u);
    if (dup)
        memcpy(dup, path, n + 1u);
    return dup;
}

static bool poll_until_state(BredEditor* ed, BredDbgStateKind target, int max_iters) {
    for (int i = 0; i < max_iters; i++) {
        (void)bred_dbg_poll(ed);
        if (ed->dbg && ed->dbg->state == target)
            return true;
        if (ed->dbg && (ed->dbg->state == BRED_DBG_EXITED || ed->dbg->state == BRED_DBG_ERROR) &&
            target != ed->dbg->state)
            return false;
        struct timespec ts = {0, 2000000L};
        (void)nanosleep(&ts, nullptr);
    }
    return false;
}

static const BredDbgVar* find_local(const BredDbgState* dbg, const char* name) {
    for (size_t i = 0; i < dbg->local_count; i++) {
        if (strcmp(dbg->locals[i].name, name) == 0)
            return &dbg->locals[i];
    }
    return nullptr;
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
    SCOPED_TMP_FILE(scm_path, write_temp_scm("bred_dbg_sform", scm_src))
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(scm_path != nullptr);
        SUMMA_TEST_ASSERT(env && env->ok);
        BredEditor* ed          = &env->ed;
        ed->has_viewport_bounds = true;
        ed->viewport_bounds     = (KmRect){0.0f, 0.0f, 960.0f, 600.0f};

        SUMMA_TEST_ASSERT(bred_dbg_is_scheme_program(scm_path));
        SUMMA_TEST_ASSERT(bred_dbg_add_breakpoint_col(ed, scm_path, 5u, 11u, nullptr) != 0u);

        BredDbgLaunchConfig cfg = {.backend = BRED_DBG_BACKEND_AUTO};
        snprintf(cfg.program, sizeof(cfg.program), "%s", scm_path);
        SUMMA_TEST_ASSERT(bred_dbg_launch(ed, &cfg));
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_BACKEND_SCHEME, ed->dbg->active_backend_kind);
        SUMMA_TEST_ASSERT_EQ_STR("SCHEME", ed->dbg->backend_label);

        SUMMA_TEST_ASSERT(poll_until_state(ed, BRED_DBG_STOPPED, 1000));
        SUMMA_TEST_ASSERT(ed->dbg->frame_count >= 2u);
        SUMMA_TEST_ASSERT_EQ(5u, ed->dbg->frames[0].line);
        SUMMA_TEST_ASSERT_EQ(11u, ed->dbg->frames[0].col);
        SUMMA_TEST_ASSERT_EQ(5u, ed->dbg->frames[0].end_line);
        SUMMA_TEST_ASSERT_EQ(30u, ed->dbg->frames[0].end_col);
        SUMMA_TEST_ASSERT(strstr(ed->dbg->status_note, "$form=") != nullptr);
        SUMMA_TEST_ASSERT(strstr(ed->dbg->status_note, "$branch=if:then") != nullptr);

        /* Verify exact S-form active span helper + render */
        size_t bidx = bred_editor_find_buffer(ed, scm_path);
        if (bidx == BRED_INVALID_IDX)
            bidx = bred_editor_open_file(ed, scm_path);
        SUMMA_TEST_ASSERT(bidx != BRED_INVALID_IDX);
        size_t s0 = 0u, s1 = 0u;
        bool   is_top = false;
        SUMMA_TEST_ASSERT(bred_dbg_buffer_active_span(ed->dbg, &ed->buffers[bidx], 5u, &s0, &s1, &is_top));
        SUMMA_TEST_ASSERT_EQ(10u, s0);
        SUMMA_TEST_ASSERT_EQ(29u, s1);
        SUMMA_TEST_ASSERT(is_top);
        SUMMA_TEST_SCOPED_VALUE(BredOwnedDrawList, dl, make_draw_list(), free_draw_list) {
            SUMMA_TEST_ASSERT(dl != nullptr);
            bred_editor_render_to_list(ed, &env->eng, dl, ed->viewport_bounds);
        }

        /* Inspect lexical bindings & closure capture & expand list */
        const BredDbgVar* var_v = find_local(ed->dbg, "v");
        const BredDbgVar* var_k = find_local(ed->dbg, "k");
        const BredDbgVar* var_n = find_local(ed->dbg, "nums");
        SUMMA_TEST_ASSERT(var_v != nullptr && strcmp(var_v->display_val, "5") == 0);
        SUMMA_TEST_ASSERT(var_k != nullptr && strcmp(var_k->display_val, "3") == 0);
        SUMMA_TEST_ASSERT(strstr(var_k->type_name, "[capture]") != nullptr);
        SUMMA_TEST_ASSERT(var_n != nullptr && var_n->has_children);
        SUMMA_TEST_ASSERT(bred_dbg_toggle_var_expand(ed, (BredDbgVar*)var_n));
        SUMMA_TEST_ASSERT_EQ(2u, var_n->child_count);
        SUMMA_TEST_ASSERT_EQ_STR("3", var_n->children[0].display_val);
        SUMMA_TEST_ASSERT_EQ_STR("5", var_n->children[1].display_val);

        /* Both native & Scheme watches evaluate inside paused Scheme frame */
        uint32_t wn = bred_dbg_add_watch(ed, BRED_DBG_WATCH_NATIVE, "(* k v)");
        uint32_t ws = bred_dbg_add_watch(ed, BRED_DBG_WATCH_SCHEME, "(+ k v)");
        SUMMA_TEST_ASSERT(wn != 0u && ws != 0u);
        SUMMA_TEST_ASSERT_EQ_STR("15", ed->dbg->watches[0].value);
        SUMMA_TEST_ASSERT_EQ_STR("8", ed->dbg->watches[1].value);

        /* Step into -> (* k v) at col 14..21 */
        SUMMA_TEST_ASSERT(bred_dbg_step_into(ed));
        SUMMA_TEST_ASSERT(poll_until_state(ed, BRED_DBG_STOPPED, 1000));
        SUMMA_TEST_ASSERT_EQ(5u, ed->dbg->frames[0].line);
        SUMMA_TEST_ASSERT_EQ(14u, ed->dbg->frames[0].col);
        SUMMA_TEST_ASSERT_EQ(21u, ed->dbg->frames[0].end_col);

        /* Step over -> (- v 1) at col 22..29, surfacing $result = 15 */
        SUMMA_TEST_ASSERT(bred_dbg_step_over(ed));
        SUMMA_TEST_ASSERT(poll_until_state(ed, BRED_DBG_STOPPED, 1000));
        SUMMA_TEST_ASSERT_EQ(5u, ed->dbg->frames[0].line);
        SUMMA_TEST_ASSERT_EQ(22u, ed->dbg->frames[0].col);
        SUMMA_TEST_ASSERT_EQ(29u, ed->dbg->frames[0].end_col);
        const BredDbgVar* res1 = find_local(ed->dbg, "$result");
        SUMMA_TEST_ASSERT(res1 != nullptr && strcmp(res1->display_val, "15") == 0);

        /* Step over -> AFTER (+ (* k v) (- v 1)), surfacing $result = 19 */
        SUMMA_TEST_ASSERT(bred_dbg_step_over(ed));
        SUMMA_TEST_ASSERT(poll_until_state(ed, BRED_DBG_STOPPED, 1000));
        const BredDbgVar* res2 = find_local(ed->dbg, "$result");
        SUMMA_TEST_ASSERT(res2 != nullptr && strcmp(res2->display_val, "19") == 0);

        /* Select caller frame (<top-level>) and inspect global user binding */
        SUMMA_TEST_ASSERT(bred_dbg_select_frame(ed, ed->dbg->frame_count - 1u));
        SUMMA_TEST_ASSERT(find_local(ed->dbg, "scale3") != nullptr);

        /* Continue to clean exit */
        SUMMA_TEST_ASSERT(bred_dbg_continue(ed));
        SUMMA_TEST_ASSERT(poll_until_state(ed, BRED_DBG_EXITED, 1000));
        SUMMA_TEST_ASSERT_EQ(0, ed->dbg->exit_code);
        SUMMA_TEST_ASSERT(bred_dbg_stop(ed));
    }
}

static void test_dbg_scheme_backend_cond_bp_inline_stop_restart(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(env && env->ok);
        BredEditor* ed  = &env->ed;
        const char* src = "(let loop ((i 0))\n"
                          "  (if (= i 6)\n"
                          "      i\n"
                          "      (loop (+ i 1))))\n";

        SUMMA_TEST_ASSERT(bred_dbg_add_breakpoint(ed, "*inline-loop*", 2u, "(= i 4)") != 0u);
        SUMMA_TEST_ASSERT(bred_dbg_launch_scheme_source(ed, "*inline-loop*", src, false));
        SUMMA_TEST_ASSERT(poll_until_state(ed, BRED_DBG_STOPPED, 1000));
        SUMMA_TEST_ASSERT(ed->dbg->frame_count >= 1u);
        SUMMA_TEST_ASSERT(ed->dbg->frames[0].is_tail);
        const BredDbgVar* var_i = find_local(ed->dbg, "i");
        SUMMA_TEST_ASSERT(var_i != nullptr && strcmp(var_i->display_val, "4") == 0);

        /* Restart hits conditional breakpoint again cleanly */
        SUMMA_TEST_ASSERT(bred_dbg_restart(ed));
        SUMMA_TEST_ASSERT(poll_until_state(ed, BRED_DBG_STOPPED, 1000));
        var_i = find_local(ed->dbg, "i");
        SUMMA_TEST_ASSERT(var_i != nullptr && strcmp(var_i->display_val, "4") == 0);
        SUMMA_TEST_ASSERT(bred_dbg_stop(ed));

        /* Launch infinite loop and verify clean abort & thread join */
        SUMMA_TEST_ASSERT(bred_dbg_launch_scheme_source(ed, "*inf*", "(let loop () (loop))", false));
        struct timespec ts = {0, 10000000L};
        (void)nanosleep(&ts, nullptr);
        SUMMA_TEST_ASSERT(bred_dbg_stop(ed));
        SUMMA_TEST_ASSERT(!bred_dbg_is_active(ed));
    }
}

int main(int argc, char** argv) {
    summa_test_begin("bred_dbg", argc, argv);
    SUMMA_TEST_RUN(test_dbg_mock_lifecycle_and_stepping);
    SUMMA_TEST_RUN(test_dbg_console_and_output_buffers);
    SUMMA_TEST_RUN(test_dbg_var_meta_and_format);
    SUMMA_TEST_RUN(test_dbg_proc_pipe_roundtrip);
    SUMMA_TEST_RUN(test_dbg_sourcemap_and_gutter_ui);
    SUMMA_TEST_RUN(test_dbg_scheme_watches_and_marshaling);
    SUMMA_TEST_RUN(test_dbg_toolbar_hotkeys_and_minibuffer);
    SUMMA_TEST_RUN(test_dbg_sidebar_interactions);
    SUMMA_TEST_RUN(test_dbg_scheme_backend_file_stepping_and_spans);
    SUMMA_TEST_RUN(test_dbg_scheme_backend_cond_bp_inline_stop_restart);
    return summa_test_end();
}
