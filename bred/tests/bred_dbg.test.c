#define _POSIX_C_SOURCE 200809L
#define SUMMA_TEST_IMPLEMENTATION
#include <bred/bred_dbg.h>
#include <bred/bred_dbg.h> /* verify include guard */
#include <bred/bred_dbg_adapter.h>
#include <bred/bred_dbg_scheme.h>
#include <bred/bred_dbg_scheme_backend.h>
#include <bred/bred_dbg_sourcemap.h>
#include <bred/bred_dbg_ui.h>
#include <bred/bred_editor.h>
#include <komodo/km_engine.h>
#include <math.h>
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

        float line2_y = ed->panes[0].rect.y + 24.0f;
        km_input_begin_frame(&env->eng.input);
        env->eng.input.mouse_x                      = 8.0f;
        env->eng.input.mouse_y                      = line2_y;
        env->eng.input.mouse_pressed[KM_MOUSE_LEFT] = true;
        bred_editor_update(ed, &env->eng.input);
        const BredDbgBreakpoint* bp = bred_dbg_breakpoint_at_line(ed->dbg, "demo.c", 2u);
        SUMMA_TEST_ASSERT(bp != nullptr);
        SUMMA_TEST_ASSERT(bp->enabled);

        km_input_begin_frame(&env->eng.input);
        env->eng.input.mouse_x                      = 8.0f;
        env->eng.input.mouse_y                      = line2_y;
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

        /* Non-local/virtual source paths must not create empty phantom buffers */
        size_t            prev_buf_count = ed->buffer_count;
        const BredBuffer* prev_active    = bred_editor_active_buffer(ed);
        SUMMA_TEST_ASSERT(!bred_dbg_jump_to_location(ed, "/usr/lib/dyld`start", 1749u));
        SUMMA_TEST_ASSERT_EQ(prev_buf_count, ed->buffer_count);
        SUMMA_TEST_ASSERT(bred_editor_active_buffer(ed) == prev_active);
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

        /* Before debug session, toolbar is hidden and panes start right below the tab bar */
        SUMMA_TEST_ASSERT(ed->dbg->toolbar_rect.h == 0.0f);
        SUMMA_TEST_ASSERT(ed->tab_bar_rect.y == 0.0f && ed->tab_bar_rect.h > 0.0f);
        SUMMA_TEST_ASSERT(ed->panes[0].rect.y == ed->tab_bar_rect.y + ed->tab_bar_rect.h);

        BredDbgLaunchConfig cfg = {.backend = BRED_DBG_BACKEND_MOCK};
        snprintf(cfg.program, sizeof(cfg.program), "demo.c");
        SUMMA_TEST_ASSERT(bred_dbg_launch(ed, &cfg));
        bred_editor_ensure_layout(ed);

        /* Auto-shown during active session: toolbar -> tab bar -> panes with zero overlap */
        SUMMA_TEST_ASSERT(ed->dbg->toolbar_rect.h > 20.0f);
        SUMMA_TEST_ASSERT(ed->tab_bar_rect.y == ed->dbg->toolbar_rect.y + ed->dbg->toolbar_rect.h);
        SUMMA_TEST_ASSERT(ed->panes[0].rect.y == ed->tab_bar_rect.y + ed->tab_bar_rect.h);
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

static void assert_gutter_clicks_at_scale(BredEditor* ed, KmEngine* eng, size_t scroll_line, size_t row) {
    BredPane*         pane        = &ed->panes[0];
    const BredBuffer* buf         = &ed->buffers[pane->buffer_idx];
    const char*       fp          = buf->path[0] ? buf->path : buf->name;
    size_t            target_line = scroll_line + row + 1u;

    pane->scroll_line           = scroll_line;
    pane->scroll_col            = 0u;
    pane->ensure_cursor_visible = false;
    ed->soft_wrap               = false;
    bred_editor_render(ed, eng);

    BredGutterMetrics gm = bred_editor_gutter_metrics(ed, buf);
    float             my = pane->rect.y + 4.0f + ((float)row + 0.5f) * gm.line_h;

    /* Ensure clean starting state for target_line */
    const BredDbgBreakpoint* existing = bred_dbg_breakpoint_at_line(ed->dbg, fp, target_line);
    if (existing) {
        (void)bred_dbg_remove_breakpoint(ed, existing->id);
    }

    /* Click breakpoint circle center -> adds breakpoint */
    click_at(ed, pane->rect.x + gm.bp_cx_off, my);
    SUMMA_TEST_ASSERT(bred_dbg_breakpoint_at_line(ed->dbg, fp, target_line) != nullptr);

    /* Click right interior edge of gutter -> toggles breakpoint off */
    click_at(ed, pane->rect.x + gm.gutter_w - 2.0f, my);
    SUMMA_TEST_ASSERT(bred_dbg_breakpoint_at_line(ed->dbg, fp, target_line) == nullptr);

    /* Click inside text area -> no breakpoint added, cursor moves to target_line */
    click_at(ed, pane->rect.x + gm.gutter_w + 10.0f, my);
    SUMMA_TEST_ASSERT(bred_dbg_breakpoint_at_line(ed->dbg, fp, target_line) == nullptr);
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
        SUMMA_TEST_ASSERT(env && env->ok);
        BredEditor* ed = &env->ed;
        bred_dbg_use_mock_backend(ed);
        ed->has_viewport_bounds = true;
        ed->viewport_bounds     = (KmRect){0.0f, 0.0f, 960.0f, 600.0f};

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
        SUMMA_TEST_ASSERT(bred_editor_switch_to_buffer_idx(ed, bidx));
        bred_editor_ensure_layout(ed);

        uint32_t bp_en  = bred_dbg_add_breakpoint(ed, "gutter_demo.c", 100u, nullptr);
        uint32_t bp_dis = bred_dbg_add_breakpoint(ed, "gutter_demo.c", 101u, nullptr);
        SUMMA_TEST_ASSERT(bp_en != 0u && bp_dis != 0u);
        SUMMA_TEST_ASSERT(bred_dbg_set_breakpoint_enabled(ed, bp_dis, false));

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
            assert_gutter_clicks_at_scale(ed, &env->eng, 99u, 3u);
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
        click_at(ed, ed->panes[0].rect.x + (old_bm.gutter_w + new_bm.gutter_w) * 0.5f, live_bm_y);
        SUMMA_TEST_ASSERT(bred_dbg_breakpoint_at_line(ed->dbg, "gutter_demo.c", 104u) != nullptr);
        click_at(ed, ed->panes[0].rect.x + (old_bm.gutter_w + new_bm.gutter_w) * 0.5f, live_bm_y);
        SUMMA_TEST_ASSERT(bred_dbg_breakpoint_at_line(ed->dbg, "gutter_demo.c", 104u) == nullptr);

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
            assert_gutter_clicks_at_scale(ed, &env->eng, 99u, 3u);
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
        click_at(ed, ed->panes[0].rect.x + (old_tm.gutter_w + new_tm.gutter_w) * 0.5f, live_tm_y);
        SUMMA_TEST_ASSERT(bred_dbg_breakpoint_at_line(ed->dbg, "gutter_demo.c", 104u) != nullptr);
        click_at(ed, ed->panes[0].rect.x + (old_tm.gutter_w + new_tm.gutter_w) * 0.5f, live_tm_y);
        SUMMA_TEST_ASSERT(bred_dbg_breakpoint_at_line(ed->dbg, "gutter_demo.c", 104u) == nullptr);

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

        /* Delete watch 0 (now row 13: 0=LOCALS, 1..9 locals, 10..11 pos children, 12=WATCH, 13=watch0) */
        click_at(ed, sb.x + sb.w - 12.0f, by + 13.0f * rowh + 10.0f);
        SUMMA_TEST_ASSERT_EQ(1u, ed->dbg->watch_count);
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_WATCH_SCHEME, ed->dbg->watches[0].kind);

        /* Collapse `pos` so row indices are compact again */
        click_at(ed, sb.x + 20.0f, by + 4.0f * rowh + 10.0f);
        SUMMA_TEST_ASSERT(!ed->dbg->locals[3].expanded);

        /* Rows: 0=LOCALS, 1..9 locals, 10=WATCH, 11=watch0, 12=CALL STACK, 13=thread, 14=frame0, 15=frame1, 16=BPS,
         * 17=bp0
         */
        /* 4. Click BP checkbox on row 17 to toggle enabled */
        SUMMA_TEST_ASSERT(ed->dbg->bps[0].enabled);
        click_at(ed, sb.x + 12.0f, by + 17.0f * rowh + 10.0f);
        SUMMA_TEST_ASSERT(!ed->dbg->bps[0].enabled);

        /* 5. Click stack frame #1 (row 15) -> switches active frame & locals */
        click_at(ed, sb.x + 24.0f, by + 15.0f * rowh + 10.0f);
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

typedef struct {
    int    step_idx;
    size_t step_out_calls;
    size_t step_over_calls;
    size_t step_into_calls;
    bool   stay_in_runtime;
} DbStepMockCtx;

static bool db_step_mock_launch(BredDbgBackend* be, BredDbgState* dbg, const BredDbgLaunchConfig* cfg) {
    (void)cfg;
    DbStepMockCtx* mc   = be->ctx;
    mc->step_idx        = 0;
    mc->step_out_calls  = 0;
    mc->step_over_calls = 0;
    mc->step_into_calls = 0;
    bred_dbg_notify_stopped(dbg, BRED_DBG_STOP_BREAKPOINT);
    return true;
}

static bool db_step_mock_advance(BredDbgBackend* be, BredDbgState* dbg, int kind) {
    DbStepMockCtx* mc = be->ctx;
    if (kind == 1)
        mc->step_over_calls++;
    else if (kind == 2)
        mc->step_into_calls++;
    else if (kind == 3)
        mc->step_out_calls++;
    mc->step_idx++;
    bred_dbg_notify_stopped(dbg, BRED_DBG_STOP_STEP);
    return true;
}

static bool db_step_mock_over(BredDbgBackend* be, BredDbgState* dbg) {
    return db_step_mock_advance(be, dbg, 1);
}
static bool db_step_mock_into(BredDbgBackend* be, BredDbgState* dbg) {
    return db_step_mock_advance(be, dbg, 2);
}
static bool db_step_mock_out(BredDbgBackend* be, BredDbgState* dbg) {
    return db_step_mock_advance(be, dbg, 3);
}

static bool db_step_mock_stack(BredDbgBackend* be, BredDbgState* dbg, int64_t thread_id) {
    (void)thread_id;
    DbStepMockCtx* mc = be->ctx;
    free(dbg->frames);
    dbg->frames = calloc(2u, sizeof(BredDbgFrame));
    if (!dbg->frames)
        return false;
    dbg->frame_count = 2u;
    dbg->frame_cap   = 2u;

    if (mc->stay_in_runtime) {
        dbg->frames[0] = (BredDbgFrame){.index = 0, .id = 1, .line = 62u};
        snprintf(dbg->frames[0].func, sizeof(dbg->frames[0].func), "db_list_new");
        snprintf(
            dbg->frames[0].raw_file, sizeof(dbg->frames[0].raw_file), "/repo/daybreak/include/daybreak/db_runtime.h");
        dbg->frames[1] = (BredDbgFrame){.index = 1, .id = 2, .line = 12u};
        snprintf(dbg->frames[1].func, sizeof(dbg->frames[1].func), "main");
        snprintf(dbg->frames[1].raw_file, sizeof(dbg->frames[1].raw_file), "/repo/app.day");
        return true;
    }

    if (mc->step_idx == 1) {
        dbg->frames[0] = (BredDbgFrame){.index = 0, .id = 1, .line = 62u};
        snprintf(dbg->frames[0].func, sizeof(dbg->frames[0].func), "db_list_new");
        snprintf(
            dbg->frames[0].raw_file, sizeof(dbg->frames[0].raw_file), "/repo/daybreak/include/daybreak/db_runtime.h");
        dbg->frames[1] = (BredDbgFrame){.index = 1, .id = 2, .line = 10u};
        snprintf(dbg->frames[1].func, sizeof(dbg->frames[1].func), "main");
        snprintf(dbg->frames[1].raw_file, sizeof(dbg->frames[1].raw_file), "/repo/app.day");
    } else if (mc->step_idx == 2) {
        dbg->frames[0] = (BredDbgFrame){.index = 0, .id = 1, .line = 80u};
        snprintf(dbg->frames[0].func, sizeof(dbg->frames[0].func), "summa_string_make");
        snprintf(dbg->frames[0].raw_file, sizeof(dbg->frames[0].raw_file), "/repo/include/summa/string/string.h");
        dbg->frames[1] = (BredDbgFrame){.index = 1, .id = 2, .line = 11u};
        snprintf(dbg->frames[1].func, sizeof(dbg->frames[1].func), "main");
        snprintf(dbg->frames[1].raw_file, sizeof(dbg->frames[1].raw_file), "/repo/app.day");
    } else {
        dbg->frames[0] = (BredDbgFrame){.index = 0, .id = 1, .line = 12u};
        snprintf(dbg->frames[0].func, sizeof(dbg->frames[0].func), "main");
        snprintf(dbg->frames[0].raw_file, sizeof(dbg->frames[0].raw_file), "/repo/app.day");
        dbg->frames[1] = (BredDbgFrame){.index = 1, .id = 2, .line = 1u};
        snprintf(dbg->frames[1].func, sizeof(dbg->frames[1].func), "start");
        dbg->frames[1].raw_file[0] = '\0';
    }
    return true;
}

static void db_step_mock_destroy(BredDbgBackend* be) {
    if (!be)
        return;
    free(be->ctx);
    free(be);
}

static const BredDbgBackendVTable DB_STEP_MOCK_VT = {
    .name          = "db-step-mock",
    .kind          = BRED_DBG_BACKEND_MOCK,
    .launch        = db_step_mock_launch,
    .step_over     = db_step_mock_over,
    .step_into     = db_step_mock_into,
    .step_out      = db_step_mock_out,
    .refresh_stack = db_step_mock_stack,
    .destroy       = db_step_mock_destroy,
};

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

/* Loads a Daybreak map the way a user does, from a file. */
static bool load_daybreak_map(BredEditor* ed, const char* json) {
    bool ok = false;
    SCOPED_TMP_FILE(path, write_temp_scm("bred_daymap", json)) {
        char expr[BRED_PATH_CAP + 64u];
        char out[256] = {0};
        snprintf(expr, sizeof(expr), "(dbg/load-daybreak-map! \"%s\")", path ? path : "");
        ok = bred_editor_eval_cstr(ed, expr, out, sizeof(out)) && strcmp(out, "#t") == 0;
    }
    return ok;
}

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
        SUMMA_TEST_ASSERT(env && env->ok);
        BredEditor* ed = &env->ed;
        SUMMA_TEST_ASSERT(load_daybreak_map(ed, DAYMAP_JSON));
        /* What is not a map leaves the loaded one alone. */
        SUMMA_TEST_ASSERT(!load_daybreak_map(ed, "[1, 2]"));
        SUMMA_TEST_ASSERT(!load_daybreak_map(ed, "{\"modules\": "));

        /* Populate locals with synthetic temps + enums + ccstring + SummaString + array */
        BredDbgVar* lv = calloc(8u, sizeof(BredDbgVar));
        SUMMA_TEST_ASSERT(lv != nullptr);
        snprintf(lv[0].name, sizeof(lv[0].name), "db_match_0");
        lv[0].children    = calloc(1u, sizeof(BredDbgVar));
        lv[0].child_count = 1u;
        snprintf(lv[1].name, sizeof(lv[1].name), "_db_tmp");
        snprintf(lv[2].name, sizeof(lv[2].name), "__db_res");
        snprintf(lv[3].name, sizeof(lv[3].name), "opt");
        snprintf(lv[3].type_name, sizeof(lv[3].type_name), "Option");
        snprintf(lv[3].raw_val, sizeof(lv[3].raw_val), "100");
        snprintf(lv[4].name, sizeof(lv[4].name), "col");
        snprintf(lv[4].type_name, sizeof(lv[4].type_name), "enum Color");
        snprintf(lv[4].raw_val, sizeof(lv[4].raw_val), "Color_Red");
        snprintf(lv[5].name, sizeof(lv[5].name), "msg");
        snprintf(lv[5].type_name, sizeof(lv[5].type_name), "ccstring");
        snprintf(lv[5].raw_val, sizeof(lv[5].raw_val), "0x100003f90 \"hello\"");
        snprintf(lv[6].name, sizeof(lv[6].name), "ss");
        snprintf(lv[6].type_name, sizeof(lv[6].type_name), "SummaString");
        snprintf(lv[6].raw_val, sizeof(lv[6].raw_val), "{value = 0x100 \"daybreak\", length = 8}");
        snprintf(lv[7].name, sizeof(lv[7].name), "primes");
        snprintf(lv[7].type_name, sizeof(lv[7].type_name), "int[3]");
        snprintf(lv[7].raw_val, sizeof(lv[7].raw_val), "{2, 3, 5}");

        for (size_t i = 0; i < 8u; ++i)
            bred_dbg_parse_value_meta(&lv[i]);
        ed->dbg->locals      = lv;
        ed->dbg->local_count = 8u;
        ed->dbg->local_cap   = 8u;

        bred_dbg_daybreak_postprocess_locals(ed->dbg);
        SUMMA_TEST_ASSERT_EQ(5u, ed->dbg->local_count);
        SUMMA_TEST_ASSERT_EQ_STR("opt", ed->dbg->locals[0].name);
        SUMMA_TEST_ASSERT_EQ_STR("Option.Some", ed->dbg->locals[0].display_val);
        SUMMA_TEST_ASSERT_EQ_STR("col", ed->dbg->locals[1].name);
        SUMMA_TEST_ASSERT_EQ_STR("Color.Red", ed->dbg->locals[1].display_val);
        SUMMA_TEST_ASSERT_EQ_STR("msg", ed->dbg->locals[2].name);
        SUMMA_TEST_ASSERT_EQ_STR("\"hello\"", ed->dbg->locals[2].display_val);
        SUMMA_TEST_ASSERT_EQ_STR("ss", ed->dbg->locals[3].name);
        SUMMA_TEST_ASSERT_EQ_STR("\"daybreak\" (len=8)", ed->dbg->locals[3].display_val);
        SUMMA_TEST_ASSERT_EQ_STR("primes", ed->dbg->locals[4].name);
        SUMMA_TEST_ASSERT_EQ_STR("[2, 3, 5]", ed->dbg->locals[4].display_val);

        /* A long value can be cut inside a character. */
        BredDbgVar cut = {.type_name = "char *", .raw_val = "0x1 \"caf\xC3", .display_val = "as is"};
        bred_dbg_daybreak_format_var(ed->dbg, &cut);
        SUMMA_TEST_ASSERT_EQ_STR("as is", cut.display_val);
        snprintf(cut.type_name, sizeof(cut.type_name), "char *[9]");
        snprintf(cut.raw_val, sizeof(cut.raw_val), "{\"caf\xC3");
        bred_dbg_daybreak_format_var(ed->dbg, &cut);
        SUMMA_TEST_ASSERT_EQ_STR(cut.raw_val, cut.display_val);

        /* Scheme bindings & printer */
        char out[256] = {0};
        char err[256] = {0};
        SUMMA_TEST_ASSERT(bred_editor_eval_cstr(ed, "(import (bred debug))", out, sizeof(out)));
        SUMMA_TEST_ASSERT(bred_dbg_eval_scheme_expr(ed, "(dbg/daybreak-active?)", out, sizeof(out), err, sizeof(err)));
        SUMMA_TEST_ASSERT_EQ_STR("#t", out);
        SUMMA_TEST_ASSERT(bred_dbg_eval_scheme_expr(
            ed, "(dbg/daybreak-enum-name \"Option\" 100)", out, sizeof(out), err, sizeof(err)));
        SUMMA_TEST_ASSERT_EQ_STR("\"Option.Some\"", out);
        SUMMA_TEST_ASSERT(bred_dbg_eval_scheme_expr(
            ed, "(dbg/daybreak-enum-name \"Color\" \"Color_Green\")", out, sizeof(out), err, sizeof(err)));
        SUMMA_TEST_ASSERT_EQ_STR("\"Color.Green\"", out);
        SUMMA_TEST_ASSERT(bred_dbg_eval_scheme_expr(
            ed, "(dbg/daybreak-enum-name \"Option\" 5)", out, sizeof(out), err, sizeof(err)));
        SUMMA_TEST_ASSERT_EQ_STR("#f", out);
        SUMMA_TEST_ASSERT(
            bred_dbg_eval_scheme_expr(ed,
                                      "(dbg/define-daybreak-target! \"e1\" \"euler/001.day\" \"daybreak/examples\")",
                                      out,
                                      sizeof(out),
                                      err,
                                      sizeof(err)));
        SUMMA_TEST_ASSERT_EQ_STR("#t", out);
        SUMMA_TEST_ASSERT_EQ(1u, ed->dbg->saved_target_count);
        SUMMA_TEST_ASSERT_EQ_STR("euler/001.day", ed->dbg->saved_targets[0].program);
        SUMMA_TEST_ASSERT_EQ_STR("daybreak/examples", ed->dbg->saved_targets[0].daybreak_include_dir);

        char pbuf[128] = {0};
        SUMMA_TEST_ASSERT(bred_dbg_format_with_printer(ed, &ed->dbg->locals[3], pbuf, sizeof(pbuf)));
        SUMMA_TEST_ASSERT(strstr(pbuf, "daybreak") != nullptr);
    }
}

static void test_dbg_daybreak_step_filtering(void) {
    static const char* const MAP_JSON = "{\"version\":1,\"entry\":\"/repo/app.day\",\"modules\":[\"/repo/app.day\"]}";
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(env && env->ok);
        BredEditor*   ed  = &env->ed;
        BredDbgState* dbg = bred_dbg_ensure(ed);
        SUMMA_TEST_ASSERT(dbg != nullptr);

        BredDbgBackend* be = calloc(1u, sizeof(*be));
        DbStepMockCtx*  mc = calloc(1u, sizeof(*mc));
        SUMMA_TEST_ASSERT(be != nullptr && mc != nullptr);
        be->vt       = &DB_STEP_MOCK_VT;
        be->ctx      = mc;
        dbg->backend = be;

        SUMMA_TEST_ASSERT(load_daybreak_map(ed, MAP_JSON));
        BredDbgLaunchConfig cfg = {.backend = BRED_DBG_BACKEND_MOCK};
        snprintf(cfg.program, sizeof(cfg.program), "/repo/app.day");
        SUMMA_TEST_ASSERT(bred_dbg_launch(ed, &cfg));
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_STOPPED, dbg->state);

        /* Step into enters db_runtime.h (step 1) -> summa/string.h (step 2) -> auto step_out back to app.day (step 3)
         */
        SUMMA_TEST_ASSERT(bred_dbg_step_into(ed));
        SUMMA_TEST_ASSERT_EQ(1u, mc->step_into_calls);
        SUMMA_TEST_ASSERT_EQ(2u, mc->step_out_calls);
        SUMMA_TEST_ASSERT(dbg->frame_count > 0u);
        SUMMA_TEST_ASSERT_EQ_STR("/repo/app.day", dbg->frames[0].raw_file);
        SUMMA_TEST_ASSERT_EQ(12u, dbg->frames[0].line);

        /* Bounded hop cap prevents infinite loop when trapped in non-.day frames */
        mc->stay_in_runtime = true;
        mc->step_out_calls  = 0u;
        SUMMA_TEST_ASSERT(bred_dbg_step_into(ed));
        SUMMA_TEST_ASSERT_EQ(32u, mc->step_out_calls);
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_STOPPED, dbg->state);

        /* Without the filter a step stays where it lands. */
        char out[64] = {0};
        SUMMA_TEST_ASSERT(bred_editor_eval_cstr(ed, "(dbg/daybreak-step-filter! #f)", out, sizeof(out)));
        SUMMA_TEST_ASSERT_EQ_STR("#t", out);
        SUMMA_TEST_ASSERT(bred_dbg_step_into(ed));
        SUMMA_TEST_ASSERT_EQ(32u, mc->step_out_calls);
    }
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

static void test_dbg_persistent_expansion_across_steps(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(env && env->ok);
        BredEditor* ed = &env->ed;
        bred_dbg_use_mock_backend(ed);

        BredDbgLaunchConfig cfg = {.backend = BRED_DBG_BACKEND_MOCK};
        snprintf(cfg.program, sizeof(cfg.program), "demo.c");
        SUMMA_TEST_ASSERT(bred_dbg_launch(ed, &cfg));

        BredDbgVar* pos = (BredDbgVar*)find_local(ed->dbg, "pos");
        SUMMA_TEST_ASSERT(pos != nullptr && pos->has_children);
        SUMMA_TEST_ASSERT(bred_dbg_toggle_var_expand(ed, pos));
        SUMMA_TEST_ASSERT(pos->expanded && pos->children_loaded);
        SUMMA_TEST_ASSERT_EQ(2u, pos->child_count);
        char prev_x[BRED_DBG_VALUE_CAP];
        snprintf(prev_x, sizeof(prev_x), "%s", pos->children[0].raw_val);

        /* Cycle format on nested child pos.x and confirm persistence */
        SUMMA_TEST_ASSERT(bred_dbg_var_cycle_format(ed, &pos->children[0]));
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_FMT_HEX, pos->children[0].fmt);

        /* Step over preserves expansion & format on nested child pos.x */
        SUMMA_TEST_ASSERT(bred_dbg_step_over(ed));
        pos = (BredDbgVar*)find_local(ed->dbg, "pos");
        SUMMA_TEST_ASSERT(pos != nullptr);
        SUMMA_TEST_ASSERT(pos->expanded);
        SUMMA_TEST_ASSERT(pos->children_loaded);
        SUMMA_TEST_ASSERT_EQ(2u, pos->child_count);
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_FMT_HEX, pos->children[0].fmt);

        /* Continue to breakpoint mutates velocity_x: pos stays expanded and pos.x marked changed */
        SUMMA_TEST_ASSERT(bred_dbg_add_breakpoint(ed, "demo.c", 12u, nullptr) != 0u);
        SUMMA_TEST_ASSERT(bred_dbg_continue(ed));
        pos = (BredDbgVar*)find_local(ed->dbg, "pos");
        SUMMA_TEST_ASSERT(pos != nullptr);
        SUMMA_TEST_ASSERT(pos->expanded);
        SUMMA_TEST_ASSERT(pos->children_loaded);
        SUMMA_TEST_ASSERT_EQ(2u, pos->child_count);
        SUMMA_TEST_ASSERT(strcmp(prev_x, pos->children[0].raw_val) != 0);
        SUMMA_TEST_ASSERT(pos->children[0].changed);
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_FMT_HEX, pos->children[0].fmt);

        /* Switch away to frame 1 and back to frame 0: pos still stays expanded */
        SUMMA_TEST_ASSERT(bred_dbg_select_frame(ed, 1u));
        SUMMA_TEST_ASSERT(bred_dbg_select_frame(ed, 0u));
        pos = (BredDbgVar*)find_local(ed->dbg, "pos");
        SUMMA_TEST_ASSERT(pos != nullptr && pos->expanded && pos->child_count == 2u);

        /* Collapse pos and step: stays collapsed */
        SUMMA_TEST_ASSERT(bred_dbg_toggle_var_expand(ed, pos));
        SUMMA_TEST_ASSERT(!pos->expanded);
        SUMMA_TEST_ASSERT(bred_dbg_step_over(ed));
        pos = (BredDbgVar*)find_local(ed->dbg, "pos");
        SUMMA_TEST_ASSERT(pos != nullptr && !pos->expanded);
    }
}

static void test_dbg_expandable_watches_and_host_scheme_watches(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(env && env->ok);
        BredEditor* ed = &env->ed;
        bred_dbg_use_mock_backend(ed);

        BredDbgLaunchConfig cfg = {.backend = BRED_DBG_BACKEND_MOCK};
        snprintf(cfg.program, sizeof(cfg.program), "demo.c");
        SUMMA_TEST_ASSERT(bred_dbg_launch(ed, &cfg));
        ed->dbg->sidebar_visible = true;
        bred_editor_ensure_layout(ed);

        /* Native struct watch expands & persists across steps */
        uint32_t wid_pos = bred_dbg_add_watch(ed, BRED_DBG_WATCH_NATIVE, "pos");
        SUMMA_TEST_ASSERT(wid_pos != 0u);
        BredDbgWatch* wp = &ed->dbg->watches[0];
        SUMMA_TEST_ASSERT(wp->var.has_children);
        SUMMA_TEST_ASSERT(bred_dbg_toggle_var_expand(ed, &wp->var));
        SUMMA_TEST_ASSERT(wp->var.expanded && wp->var.child_count == 2u);

        SUMMA_TEST_SCOPED_VALUE(BredOwnedDrawList, dl, make_draw_list(), free_draw_list) {
            BredTheme th = bred_theme_default(true);
            bred_dbg_sidebar_render(ed, dl, &th);
            SUMMA_TEST_ASSERT(draw_list_contains_text(dl, "x:"));
            SUMMA_TEST_ASSERT(draw_list_contains_text(dl, "y:"));
        }

        char prev_wx[BRED_DBG_VALUE_CAP];
        snprintf(prev_wx, sizeof(prev_wx), "%s", wp->var.children[0].raw_val);
        SUMMA_TEST_ASSERT(bred_dbg_step_over(ed));
        wp = &ed->dbg->watches[0];
        SUMMA_TEST_ASSERT(wp->var.expanded && wp->var.children_loaded && wp->var.child_count == 2u);
        SUMMA_TEST_ASSERT(bred_dbg_add_breakpoint(ed, "demo.c", 12u, nullptr) != 0u);
        SUMMA_TEST_ASSERT(bred_dbg_continue(ed));
        wp = &ed->dbg->watches[0];
        SUMMA_TEST_ASSERT(wp->var.expanded && wp->var.children_loaded && wp->var.child_count == 2u);
        SUMMA_TEST_ASSERT(strcmp(prev_wx, wp->var.children[0].raw_val) != 0);
        SUMMA_TEST_ASSERT(wp->var.children[0].changed);

        /* Host Scheme watch: alist expands as struct */
        uint32_t wid_alist = bred_dbg_add_watch(ed, BRED_DBG_WATCH_SCHEME, "'((a . 1) (b . 2))");
        SUMMA_TEST_ASSERT(wid_alist != 0u);
        BredDbgWatch* wa = &ed->dbg->watches[1];
        SUMMA_TEST_ASSERT(!wa->has_error);
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_VAL_STRUCT, wa->var.val_kind);
        SUMMA_TEST_ASSERT(wa->var.has_children);
        SUMMA_TEST_ASSERT(bred_dbg_toggle_var_expand(ed, &wa->var));
        SUMMA_TEST_ASSERT_EQ(2u, wa->var.child_count);
        SUMMA_TEST_ASSERT_EQ_STR("a", wa->var.children[0].name);
        SUMMA_TEST_ASSERT_EQ_STR("1", wa->var.children[0].display_val);
        SUMMA_TEST_ASSERT_EQ_STR("b", wa->var.children[1].name);
        SUMMA_TEST_ASSERT_EQ_STR("2", wa->var.children[1].display_val);

        /* Host Scheme watch: 70-element vector expands with pagination */
        uint32_t wid_vec = bred_dbg_add_watch(ed, BRED_DBG_WATCH_SCHEME, "(make-vector 70 42)");
        SUMMA_TEST_ASSERT(wid_vec != 0u);
        BredDbgWatch* wv = &ed->dbg->watches[2];
        SUMMA_TEST_ASSERT(!wv->has_error);
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_VAL_ARRAY, wv->var.val_kind);
        SUMMA_TEST_ASSERT_EQ(70u, wv->var.total_children);
        SUMMA_TEST_ASSERT(bred_dbg_toggle_var_expand(ed, &wv->var));
        SUMMA_TEST_ASSERT_EQ(32u, wv->var.child_count);
        SUMMA_TEST_ASSERT(wv->var.has_more_pages);
        SUMMA_TEST_ASSERT(bred_dbg_var_next_page(ed, &wv->var));
        SUMMA_TEST_ASSERT_EQ(32u, wv->var.page_offset);
        SUMMA_TEST_ASSERT_EQ(32u, wv->var.child_count);
        SUMMA_TEST_ASSERT(bred_dbg_var_next_page(ed, &wv->var));
        SUMMA_TEST_ASSERT_EQ(64u, wv->var.page_offset);
        SUMMA_TEST_ASSERT_EQ(6u, wv->var.child_count);
        SUMMA_TEST_ASSERT(!wv->var.has_more_pages);

        /* Removing watches cleans up cleanly */
        SUMMA_TEST_ASSERT(bred_dbg_remove_watch(ed, wid_vec));
        SUMMA_TEST_ASSERT(bred_dbg_remove_watch(ed, wid_alist));
        SUMMA_TEST_ASSERT_EQ(1u, ed->dbg->watch_count);
    }
}

static void test_dbg_array_pagination_mock_and_scheme(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(env && env->ok);
        BredEditor* ed = &env->ed;
        bred_dbg_use_mock_backend(ed);

        BredDbgLaunchConfig cfg = {.backend = BRED_DBG_BACKEND_MOCK};
        snprintf(cfg.program, sizeof(cfg.program), "demo.c");
        SUMMA_TEST_ASSERT(bred_dbg_launch(ed, &cfg));

        /* Mock fixed array samples[150] */
        BredDbgVar* samples = (BredDbgVar*)find_local(ed->dbg, "samples");
        SUMMA_TEST_ASSERT(samples != nullptr && samples->has_children);
        SUMMA_TEST_ASSERT_EQ(150u, samples->total_children);
        SUMMA_TEST_ASSERT(bred_dbg_toggle_var_expand(ed, samples));
        SUMMA_TEST_ASSERT_EQ(32u, samples->child_count);
        SUMMA_TEST_ASSERT(samples->has_more_pages);
        SUMMA_TEST_ASSERT_EQ_STR("[0]", samples->children[0].name);
        SUMMA_TEST_ASSERT_EQ_STR("[31]", samples->children[31].name);

        SUMMA_TEST_ASSERT(bred_dbg_var_next_page(ed, samples));
        SUMMA_TEST_ASSERT_EQ(32u, samples->page_offset);
        SUMMA_TEST_ASSERT_EQ_STR("[32]", samples->children[0].name);
        char prev32[BRED_DBG_VALUE_CAP];
        snprintf(prev32, sizeof(prev32), "%s", samples->children[0].raw_val);

        /* Step preserves page_offset=32 and highlights mutated element [32] */
        SUMMA_TEST_ASSERT(bred_dbg_step_over(ed));
        samples = (BredDbgVar*)find_local(ed->dbg, "samples");
        SUMMA_TEST_ASSERT(samples != nullptr && samples->expanded);
        SUMMA_TEST_ASSERT_EQ(32u, samples->page_offset);
        SUMMA_TEST_ASSERT(strcmp(prev32, samples->children[0].raw_val) != 0);
        SUMMA_TEST_ASSERT(samples->children[0].changed);

        /* Jump to index 140 -> last partial page of 10 items */
        SUMMA_TEST_ASSERT(bred_dbg_var_set_page(ed, samples, 140u));
        SUMMA_TEST_ASSERT_EQ(140u, samples->page_offset);
        SUMMA_TEST_ASSERT_EQ(10u, samples->child_count);
        SUMMA_TEST_ASSERT(!samples->has_more_pages);
        SUMMA_TEST_ASSERT_EQ_STR("[149]", samples->children[9].name);

        SUMMA_TEST_ASSERT(bred_dbg_var_prev_page(ed, samples));
        SUMMA_TEST_ASSERT_EQ(108u, samples->page_offset);
        SUMMA_TEST_ASSERT_EQ(32u, samples->child_count);
        SUMMA_TEST_ASSERT(samples->has_more_pages);

        /* Change global page size to 16 */
        bred_dbg_set_page_size(ed, 16u);
        SUMMA_TEST_ASSERT_EQ(16u, bred_dbg_page_size(ed->dbg));
        SUMMA_TEST_ASSERT(bred_dbg_stop(ed));

        /* Scheme backend: 100-element list, vector, and bytevector (no 64 cap) */
        bred_dbg_set_page_size(ed, 32u);
        const char* src = "(define (make-seq n acc)\n"
                          "  (if (< n 0) acc (make-seq (- n 1) (cons n acc))))\n"
                          "(let* ((big-list (make-seq 99 '()))\n"
                          "       (big-vec  (list->vector big-list))\n"
                          "       (big-bv   (make-bytevector 100 0)))\n"
                          "  (bytevector-u8-set! big-bv 0 5)\n"
                          "  (bytevector-u8-set! big-bv 99 99)\n"
                          "  (+ (car big-list) (vector-ref big-vec 99) (bytevector-u8-ref big-bv 99)))\n";
        SUMMA_TEST_ASSERT(bred_dbg_add_breakpoint(ed, "*big-scm*", 8u, nullptr) != 0u);
        SUMMA_TEST_ASSERT(bred_dbg_launch_scheme_source(ed, "*big-scm*", src, false));
        SUMMA_TEST_ASSERT(poll_until_state(ed, BRED_DBG_STOPPED, 2000));

        const char* names[3] = {"big-list", "big-vec", "big-bv"};
        for (int k = 0; k < 3; ++k) {
            BredDbgVar* v = (BredDbgVar*)find_local(ed->dbg, names[k]);
            SUMMA_TEST_ASSERT(v != nullptr && v->has_children);
            SUMMA_TEST_ASSERT_EQ(100u, v->total_children);
            SUMMA_TEST_ASSERT(bred_dbg_toggle_var_expand(ed, v));
            SUMMA_TEST_ASSERT_EQ(32u, v->child_count);
            SUMMA_TEST_ASSERT(v->has_more_pages);
            SUMMA_TEST_ASSERT_EQ_STR("[0]", v->children[0].name);
            SUMMA_TEST_ASSERT_EQ_STR("[31]", v->children[31].name);
            if (k == 2) {
                SUMMA_TEST_ASSERT_EQ_STR("5", v->children[0].display_val);
                SUMMA_TEST_ASSERT_EQ_STR("0", v->children[31].display_val);
            } else {
                SUMMA_TEST_ASSERT_EQ_STR("31", v->children[31].display_val);
            }
            SUMMA_TEST_ASSERT(bred_dbg_var_set_page(ed, v, 96u));
            SUMMA_TEST_ASSERT_EQ(96u, v->page_offset);
            SUMMA_TEST_ASSERT_EQ(4u, v->child_count);
            SUMMA_TEST_ASSERT(!v->has_more_pages);
            SUMMA_TEST_ASSERT_EQ_STR("[99]", v->children[3].name);
            SUMMA_TEST_ASSERT_EQ_STR("99", v->children[3].display_val);
        }

        /* Target Scheme watch returns an expandable paginated vector */
        uint32_t wid = bred_dbg_add_watch(ed, BRED_DBG_WATCH_SCHEME, "(vector-copy big-vec 0 80)");
        SUMMA_TEST_ASSERT(wid != 0u);
        BredDbgWatch* sw = &ed->dbg->watches[ed->dbg->watch_count - 1u];
        SUMMA_TEST_ASSERT(!sw->has_error);
        SUMMA_TEST_ASSERT_EQ(80u, sw->var.total_children);
        SUMMA_TEST_ASSERT(bred_dbg_toggle_var_expand(ed, &sw->var));
        SUMMA_TEST_ASSERT_EQ(32u, sw->var.child_count);
        SUMMA_TEST_ASSERT(sw->var.has_more_pages);
        SUMMA_TEST_ASSERT(bred_dbg_var_next_page(ed, &sw->var));
        SUMMA_TEST_ASSERT_EQ(32u, sw->var.page_offset);
        SUMMA_TEST_ASSERT_EQ_STR("32", sw->var.children[0].display_val);

        SUMMA_TEST_ASSERT(bred_dbg_stop(ed));
    }
}

static void test_dbg_dynamic_array_pointer_int_pairing(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(env && env->ok);
        BredEditor* ed = &env->ed;
        bred_dbg_use_mock_backend(ed);

        BredDbgLaunchConfig cfg = {.backend = BRED_DBG_BACKEND_MOCK};
        snprintf(cfg.program, sizeof(cfg.program), "demo.c");
        SUMMA_TEST_ASSERT(bred_dbg_launch(ed, &cfg));

        /* Interactive two-step pairing in reverse order: integer first, pointer second */
        BredDbgVar* dyn_len = (BredDbgVar*)find_local(ed->dbg, "dyn_len");
        BredDbgVar* dyn_buf = (BredDbgVar*)find_local(ed->dbg, "dyn_buf");
        SUMMA_TEST_ASSERT(dyn_len != nullptr && dyn_buf != nullptr);
        SUMMA_TEST_ASSERT(bred_dbg_pair_select_var(ed, dyn_len, nullptr));
        SUMMA_TEST_ASSERT(ed->dbg->pair_select_active && ed->dbg->pair_has_len && !ed->dbg->pair_has_ptr);
        SUMMA_TEST_ASSERT(bred_dbg_pair_select_var(ed, dyn_buf, nullptr));
        SUMMA_TEST_ASSERT(!ed->dbg->pair_select_active);

        dyn_buf = (BredDbgVar*)find_local(ed->dbg, "dyn_buf");
        SUMMA_TEST_ASSERT(dyn_buf != nullptr && dyn_buf->is_dyn_array);
        SUMMA_TEST_ASSERT_EQ(75u, dyn_buf->total_children);
        SUMMA_TEST_ASSERT(dyn_buf->expanded);
        SUMMA_TEST_ASSERT_EQ(32u, dyn_buf->child_count);
        SUMMA_TEST_ASSERT(dyn_buf->has_more_pages);
        SUMMA_TEST_ASSERT_EQ_STR("[0]", dyn_buf->children[0].name);
        SUMMA_TEST_ASSERT_EQ_STR("1001", dyn_buf->children[0].display_val);

        SUMMA_TEST_ASSERT(bred_dbg_var_next_page(ed, dyn_buf));
        SUMMA_TEST_ASSERT_EQ(32u, dyn_buf->page_offset);
        SUMMA_TEST_ASSERT_EQ_STR("[32]", dyn_buf->children[0].name);
        SUMMA_TEST_ASSERT(bred_dbg_var_set_page(ed, dyn_buf, 64u));
        SUMMA_TEST_ASSERT_EQ(11u, dyn_buf->child_count);
        SUMMA_TEST_ASSERT(!dyn_buf->has_more_pages);
        SUMMA_TEST_ASSERT_EQ_STR("[74]", dyn_buf->children[10].name);

        /* Step preserves pairing, expansion, page, and updates element values */
        char prev74[BRED_DBG_VALUE_CAP];
        snprintf(prev74, sizeof(prev74), "%s", dyn_buf->children[10].raw_val);
        SUMMA_TEST_ASSERT(bred_dbg_step_over(ed));
        dyn_buf = (BredDbgVar*)find_local(ed->dbg, "dyn_buf");
        SUMMA_TEST_ASSERT(dyn_buf != nullptr && dyn_buf->is_dyn_array && dyn_buf->expanded);
        SUMMA_TEST_ASSERT_EQ(64u, dyn_buf->page_offset);
        SUMMA_TEST_ASSERT(strcmp(prev74, dyn_buf->children[10].raw_val) != 0);
        SUMMA_TEST_ASSERT(dyn_buf->children[10].changed);

        /* Unpair cleanly */
        SUMMA_TEST_ASSERT(bred_dbg_unpair_array(ed, dyn_buf->dyn_assoc_id));
        dyn_buf = (BredDbgVar*)find_local(ed->dbg, "dyn_buf");
        SUMMA_TEST_ASSERT(dyn_buf != nullptr && !dyn_buf->is_dyn_array);
        SUMMA_TEST_ASSERT(strstr(dyn_buf->display_val, "[len=") == nullptr);
        SUMMA_TEST_ASSERT_EQ(0u, dyn_buf->child_count);

        /* Pair sibling struct fields pkt.data + pkt.count -> type rule applies to watch pkt too */
        BredDbgVar* pkt = (BredDbgVar*)find_local(ed->dbg, "pkt");
        SUMMA_TEST_ASSERT(pkt != nullptr && bred_dbg_toggle_var_expand(ed, pkt));
        SUMMA_TEST_ASSERT_EQ(2u, pkt->child_count);
        SUMMA_TEST_ASSERT(bred_dbg_pair_select_var(ed, &pkt->children[0], pkt));
        SUMMA_TEST_ASSERT(bred_dbg_pair_select_var(ed, &pkt->children[1], pkt));
        pkt = (BredDbgVar*)find_local(ed->dbg, "pkt");
        SUMMA_TEST_ASSERT(pkt != nullptr && pkt->expanded && pkt->children[0].is_dyn_array);
        SUMMA_TEST_ASSERT_EQ(40u, pkt->children[0].total_children);
        SUMMA_TEST_ASSERT(pkt->children[0].expanded);
        SUMMA_TEST_ASSERT_EQ(32u, pkt->children[0].child_count);
        SUMMA_TEST_ASSERT(pkt->children[0].has_more_pages);

        uint32_t wpkt_id = bred_dbg_add_watch(ed, BRED_DBG_WATCH_NATIVE, "pkt");
        SUMMA_TEST_ASSERT(wpkt_id != 0u);
        BredDbgWatch* wpkt = &ed->dbg->watches[ed->dbg->watch_count - 1u];
        SUMMA_TEST_ASSERT(bred_dbg_toggle_var_expand(ed, &wpkt->var));
        SUMMA_TEST_ASSERT_EQ(2u, wpkt->var.child_count);
        SUMMA_TEST_ASSERT(wpkt->var.children[0].is_dyn_array);
        SUMMA_TEST_ASSERT_EQ(40u, wpkt->var.children[0].total_children);

        /* Scheme API smoke check */
        char out[128] = {0}, err[128] = {0};
        SUMMA_TEST_ASSERT(bred_dbg_eval_scheme_expr(
            ed, "(dbg/pair-array! \"dyn_buf\" \"dyn_len\")", out, sizeof(out), err, sizeof(err)));
        dyn_buf = (BredDbgVar*)find_local(ed->dbg, "dyn_buf");
        SUMMA_TEST_ASSERT(dyn_buf != nullptr && dyn_buf->is_dyn_array);
        SUMMA_TEST_ASSERT(
            bred_dbg_eval_scheme_expr(ed, "(dbg/unpair-array! \"dyn_buf\")", out, sizeof(out), err, sizeof(err)));
        dyn_buf = (BredDbgVar*)find_local(ed->dbg, "dyn_buf");
        SUMMA_TEST_ASSERT(dyn_buf != nullptr && !dyn_buf->is_dyn_array);
        SUMMA_TEST_ASSERT(
            bred_dbg_eval_scheme_expr(ed, "(dbg/set-page-size! 16)", out, sizeof(out), err, sizeof(err)));
        SUMMA_TEST_ASSERT_EQ(16u, bred_dbg_page_size(ed->dbg));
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
    SUMMA_TEST_RUN(test_dbg_gutter_circle_geometry_and_zoom_clicks);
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
