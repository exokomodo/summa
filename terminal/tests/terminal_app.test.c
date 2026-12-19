#define _POSIX_C_SOURCE 200809L
#define SUMMA_TEST_IMPLEMENTATION
#include <komodo/km_cartridge.h>
#include <komodo/km_jobs.h>
#include <komodo/km_kernel.h>
#include <komodo/km_mcp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/test/test.h>
#include <terminal/terminal_kernel.h>
#include <time.h>
#include <unistd.h>

typedef KmEngine* TermEngPtr;
static TermEngPtr make_term_eng(uint32_t w, uint32_t h) {
    TermEngPtr e = calloc(1u, sizeof(*e));
    if (e && !km_engine_init(e, w, h, 1u)) {
        free(e);
        return nullptr;
    }
    return e;
}
static void free_term_eng(TermEngPtr e) {
    if (!e)
        return;
    km_engine_free(e);
    free(e);
}
#define SCOPED_ENG(var, w, h) SUMMA_TEST_SCOPED_VALUE(TermEngPtr, var, make_term_eng((w), (h)), free_term_eng)

typedef KmJobSystem* TermJobsPtr;
static void          free_term_jobs(TermJobsPtr j) {
    km_job_system_destroy(j);
}
#define SCOPED_JOBS(var, n) SUMMA_TEST_SCOPED_VALUE(TermJobsPtr, var, km_job_system_create(n), free_term_jobs)

typedef KmAppKernel* TermKernPtr;
static TermKernPtr   make_term_kern(const KmAppKernelVTable* vt, KmEngine* e, KmJobSystem* j) {
    TermKernPtr k = calloc(1u, sizeof(*k));
    if (k && !km_app_kernel_init(k, vt, e, j)) {
        free(k);
        return nullptr;
    }
    return k;
}
static void free_term_kern(TermKernPtr k) {
    if (!k)
        return;
    km_app_kernel_destroy(k);
    free(k);
}
#define SCOPED_KERN(var, vt, e, j) \
    SUMMA_TEST_SCOPED_VALUE(TermKernPtr, var, make_term_kern((vt), (e), (j)), free_term_kern)

typedef KmCartridge* TermCartPtr;
static void          free_term_cart(TermCartPtr c) {
    km_cartridge_destroy(c);
}
#define SCOPED_CART(var, e) SUMMA_TEST_SCOPED_VALUE(TermCartPtr, var, km_cartridge_create(e), free_term_cart)

typedef TerminalKernelState* EmbedTermPtr;
static void                  free_embed_term(EmbedTermPtr st) {
    terminal_kernel_destroy_embedded(st);
}
#define SCOPED_EMBED_TERM(var, c, r, sh, cwd) \
    SUMMA_TEST_SCOPED_VALUE(EmbedTermPtr, var, terminal_kernel_create_embedded((c), (r), (sh), (cwd)), free_embed_term)

typedef char* OwnedTermStr;
static void   free_owned_term_str(OwnedTermStr p) {
    free(p);
}
#define SCOPED_OWNED_STR(var, init) SUMMA_TEST_SCOPED_VALUE(OwnedTermStr, var, init, free_owned_term_str)

typedef KmDrawList* DrawListPtr;
static DrawListPtr  make_draw_list(void) {
    DrawListPtr dl = calloc(1u, sizeof(*dl));
    if (dl)
        km_draw_init(dl);
    return dl;
}
static void free_draw_list(DrawListPtr dl) {
    if (!dl)
        return;
    km_draw_free(dl);
    free(dl);
}
#define SCOPED_DRAW_LIST(var) SUMMA_TEST_SCOPED_VALUE(DrawListPtr, var, make_draw_list(), free_draw_list)

typedef struct {
    char buf[8192];
} TermMockClip;

static char* term_mock_clip_get(void* ud) {
    TermMockClip* mc  = ud;
    size_t        len = strlen(mc->buf);
    char*         out = malloc(len + 1u);
    if (out)
        memcpy(out, mc->buf, len + 1u);
    return out;
}

static bool term_mock_clip_set(const char* text, void* ud) {
    TermMockClip* mc = ud;
    snprintf(mc->buf, sizeof(mc->buf), "%.8191s", text ? text : "");
    return true;
}

static void sleep_ms(long ms) {
    struct timespec ts = {.tv_sec = ms / 1000L, .tv_nsec = (ms % 1000L) * 1000000L};
    nanosleep(&ts, nullptr);
}

static bool wait_for_term_screen(TerminalKernelState* st, const char* needle, int max_tries) {
    char screen[8192] = {0};
    for (int i = 0; i < max_tries; ++i) {
        terminal_kernel_pump(st);
        terminal_kernel_read_screen_text(st, screen, sizeof(screen));
        if (strstr(screen, needle) != nullptr)
            return true;
        sleep_ms(10);
    }
    return false;
}

static char* read_file_bytes(const char* path, size_t* out_len) {
    if (out_len)
        *out_len = 0u;
    FILE* f = fopen(path, "rb");
    if (!f)
        return nullptr;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return nullptr;
    }
    long sz = ftell(f);
    if (sz < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return nullptr;
    }
    char* buf = malloc((size_t)sz + 1u);
    if (!buf) {
        fclose(f);
        return nullptr;
    }
    size_t nr = sz > 0 ? fread(buf, 1u, (size_t)sz, f) : 0u;
    fclose(f);
    buf[nr] = '\0';
    if (out_len)
        *out_len = nr;
    return buf;
}

static char* make_large_payload(size_t len) {
    char* buf = malloc(len + 1u);
    if (!buf)
        return nullptr;
    for (size_t i = 0u; i < len; ++i)
        buf[i] = (char)('A' + (i % 26u));
    buf[len] = '\0';
    return buf;
}

static void test_terminal_kernel_pty_cartridge_mcp_and_scheme(void) {
    SCOPED_ENG(eng, 800u, 500u)
    SCOPED_JOBS(jobs, 2u)
    SCOPED_KERN(kernel, terminal_kernel_vtable(), eng, jobs) {
        SUMMA_TEST_ASSERT_EQ(KM_KERNEL_THREAD_PARALLEL, kernel->vt->thread_policy);

        /* Send real shell echo command via MCP and read PTY output from cell grid */
        KmMcpServer mcp = {0};
        km_mcp_init(&mcp, eng, nullptr);
        terminal_kernel_register_mcp(&mcp, kernel->state, "terminal");
        char out[8192] = {0};
        SUMMA_TEST_ASSERT(km_mcp_handle_line(
            &mcp,
            "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{\"name\":\"terminal/send_input\","
            "\"arguments\":{\"text\":\"echo SUMMA_TERM_OK\\r\"}}}",
            out,
            sizeof(out)));
        SUMMA_TEST_ASSERT(strstr(out, "\"isError\":false") != nullptr);

        bool found = false;
        for (int tries = 0; tries < 25 && !found; ++tries) {
            sleep_ms(20);
            SUMMA_TEST_ASSERT(km_mcp_handle_line(&mcp,
                                                 "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/"
                                                 "call\",\"params\":{\"name\":\"terminal/read_screen\"}}",
                                                 out,
                                                 sizeof(out)));
            if (strstr(out, "SUMMA_TERM_OK") != nullptr)
                found = true;
        }
        SUMMA_TEST_ASSERT(found);

        /* Parallel KmPaneSurface render */
        KmPaneSurface surf = {0};
        km_pane_surface_init(&surf, (KmRect){0.0f, 0.0f, 800.0f, 500.0f}, &eng->fonts);
        km_pane_surface_reset_frame(
            &surf, (KmRect){0.0f, 0.0f, 800.0f, 500.0f}, &eng->fonts, &eng->input, 1.0f, nullptr);
        kernel->vt->tick_and_draw(kernel->state, &surf, 1.0f / 60.0f, &kernel->cancel);
        km_ui_end(&surf.ui);
        SUMMA_TEST_ASSERT(surf.dl.count > 0u);
        km_pane_surface_commit_to_engine(&surf, eng);
        km_pane_surface_free(&surf, eng);

        /* Loadable Komodo Scheme cartridge test */
        SCOPED_CART(cart, eng) {
            SUMMA_TEST_ASSERT(cart != nullptr);
            char err[256] = {0};
            SUMMA_TEST_ASSERT(terminal_kernel_register_scheme(cart, kernel->state, err, sizeof(err)));
            SUMMA_TEST_ASSERT(km_cartridge_load_file(cart, "terminal/cartridge.scm", err, sizeof(err)));
            SUMMA_TEST_ASSERT(km_cartridge_step(cart, 1.0f / 60.0f, true, err, sizeof(err)));
        }
    }
}

static void test_terminal_kernel_clipboard_large_bracketed_and_copy(void) {
    SCOPED_EMBED_TERM(st, 80u, 24u, "/bin/sh", nullptr) {
        SUMMA_TEST_ASSERT(st != nullptr);
        const char* init_cmd = "printf 'SH''_READY'\r";
        SUMMA_TEST_ASSERT(terminal_kernel_send_bytes(st, init_cmd, strlen(init_cmd)));
        SUMMA_TEST_ASSERT(wait_for_term_screen(st, "SH_READY", 200));

        /* Large (>4096-byte) paste via Cmd-v */
        const size_t large_len = 6144u;
        char         large_path[128];
        snprintf(large_path, sizeof(large_path), "/tmp/term_clip_large_%ld.bin", (long)getpid());
        remove(large_path);
        SCOPED_OWNED_STR(payload, make_large_payload(large_len)) {
            SUMMA_TEST_ASSERT(payload != nullptr);
            char cmd[384];
            int  cn = snprintf(cmd,
                               sizeof(cmd),
                               "stty raw -echo; printf 'READY''_LARGE'; dd bs=1 count=%zu of=%s 2>/dev/null; "
                               "stty sane; printf 'DONE''_LARGE'\r",
                               large_len,
                               large_path);
            SUMMA_TEST_ASSERT(cn > 0 && (size_t)cn < sizeof(cmd));
            SUMMA_TEST_ASSERT(terminal_kernel_send_bytes(st, cmd, (size_t)cn));
            SUMMA_TEST_ASSERT(wait_for_term_screen(st, "READY_LARGE", 200));
            SUMMA_TEST_ASSERT(terminal_kernel_set_clipboard_snapshot(st, payload));

            KmInputState in      = {0};
            in.mods              = KM_MOD_GUI;
            in.keys_pressed['v'] = true;
            SUMMA_TEST_ASSERT(terminal_kernel_handle_input(st, &in));
            SUMMA_TEST_ASSERT(wait_for_term_screen(st, "DONE_LARGE", 400));

            size_t got_len = 0u;
            SCOPED_OWNED_STR(got, read_file_bytes(large_path, &got_len)) {
                SUMMA_TEST_ASSERT(got != nullptr);
                SUMMA_TEST_ASSERT_EQ(large_len, got_len);
                if (got && got_len == large_len)
                    SUMMA_TEST_ASSERT(memcmp(got, payload, large_len) == 0);
            }
            remove(large_path);
        }

        /* Bracketed paste enabled (?2004h) via Ctrl+Shift+V */
        const char* bp_text = "hello bracketed\nline2";
        const char* bp_exp  = "\x1b[200~hello bracketed\nline2\x1b[201~";
        size_t      bp_len  = strlen(bp_exp);
        char        bp_path[128];
        snprintf(bp_path, sizeof(bp_path), "/tmp/term_clip_bp_%ld.bin", (long)getpid());
        remove(bp_path);
        {
            char cmd[384];
            int  cn = snprintf(cmd,
                               sizeof(cmd),
                               "stty raw -echo; printf '\\033[?2004hREADY''_BP'; dd bs=1 count=%zu of=%s 2>/dev/null; "
                               "stty sane; printf '\\033[?2004lDONE''_BP'\r",
                               bp_len,
                               bp_path);
            SUMMA_TEST_ASSERT(cn > 0 && (size_t)cn < sizeof(cmd));
            SUMMA_TEST_ASSERT(terminal_kernel_send_bytes(st, cmd, (size_t)cn));
            SUMMA_TEST_ASSERT(wait_for_term_screen(st, "READY_BP", 200));
            SUMMA_TEST_ASSERT(terminal_kernel_state(st)->bracketed_paste);
            SUMMA_TEST_ASSERT(terminal_kernel_set_clipboard_snapshot(st, bp_text));

            KmInputState in      = {0};
            in.mods              = KM_MOD_CTRL | KM_MOD_SHIFT;
            in.keys_pressed['v'] = true;
            SUMMA_TEST_ASSERT(terminal_kernel_handle_input(st, &in));
            SUMMA_TEST_ASSERT(wait_for_term_screen(st, "DONE_BP", 300));

            size_t got_len = 0u;
            SCOPED_OWNED_STR(got, read_file_bytes(bp_path, &got_len)) {
                SUMMA_TEST_ASSERT(got != nullptr);
                SUMMA_TEST_ASSERT_EQ(bp_len, got_len);
                if (got && got_len == bp_len)
                    SUMMA_TEST_ASSERT(memcmp(got, bp_exp, bp_len) == 0);
            }
            remove(bp_path);
        }

        /* Plain paste when ?2004l is active */
        const char* pl_text = "hello plain";
        size_t      pl_len  = strlen(pl_text);
        char        pl_path[128];
        snprintf(pl_path, sizeof(pl_path), "/tmp/term_clip_plain_%ld.bin", (long)getpid());
        remove(pl_path);
        {
            char cmd[384];
            int  cn = snprintf(cmd,
                               sizeof(cmd),
                               "stty raw -echo; printf '\\033[?2004lREADY''_PL'; dd bs=1 count=%zu of=%s 2>/dev/null; "
                               "stty sane; printf 'DONE''_PL'\r",
                               pl_len,
                               pl_path);
            SUMMA_TEST_ASSERT(cn > 0 && (size_t)cn < sizeof(cmd));
            SUMMA_TEST_ASSERT(terminal_kernel_send_bytes(st, cmd, (size_t)cn));
            SUMMA_TEST_ASSERT(wait_for_term_screen(st, "READY_PL", 200));
            SUMMA_TEST_ASSERT(!terminal_kernel_state(st)->bracketed_paste);
            SUMMA_TEST_ASSERT(terminal_kernel_set_clipboard_snapshot(st, pl_text));

            KmInputState in      = {0};
            in.mods              = KM_MOD_CTRL | KM_MOD_SHIFT;
            in.keys_pressed['v'] = true;
            SUMMA_TEST_ASSERT(terminal_kernel_handle_input(st, &in));
            SUMMA_TEST_ASSERT(wait_for_term_screen(st, "DONE_PL", 300));

            size_t got_len = 0u;
            SCOPED_OWNED_STR(got, read_file_bytes(pl_path, &got_len)) {
                SUMMA_TEST_ASSERT(got != nullptr);
                SUMMA_TEST_ASSERT_EQ(pl_len, got_len);
                if (got && got_len == pl_len)
                    SUMMA_TEST_ASSERT(memcmp(got, pl_text, pl_len) == 0);
            }
            remove(pl_path);
        }

        /* Empty clipboard Ctrl+Shift+V is consumed without sending raw ^V */
        SUMMA_TEST_ASSERT(terminal_kernel_set_clipboard_snapshot(st, nullptr));
        {
            KmInputState in      = {0};
            in.mods              = KM_MOD_CTRL | KM_MOD_SHIFT;
            in.keys_pressed['v'] = true;
            SUMMA_TEST_ASSERT(terminal_kernel_handle_input(st, &in));
        }

        /* Mouse selection + copy via Cmd-c and Ctrl+Shift+C */
        const char* copy_cmd = "printf '\\033[2J\\033[HTERM_COPY''_ALPHA\\r\\n'; read _x\r";
        SUMMA_TEST_ASSERT(terminal_kernel_send_bytes(st, copy_cmd, strlen(copy_cmd)));
        SUMMA_TEST_ASSERT(wait_for_term_screen(st, "TERM_COPY_ALPHA", 200));
        SCOPED_DRAW_LIST(dl) {
            SUMMA_TEST_ASSERT(dl != nullptr);
            SUMMA_TEST_ASSERT(terminal_kernel_pump_and_render(
                st, dl, nullptr, 0u, (KmRect){0.0f, 0.0f, 800.0f, 400.0f}, nullptr, true, 0.016f));
        }

        KmInputState m_press                 = {0};
        m_press.mouse_x                      = 8.5f;
        m_press.mouse_y                      = 12.0f;
        m_press.mouse_pressed[KM_MOUSE_LEFT] = true;
        m_press.mouse_down[KM_MOUSE_LEFT]    = true;
        terminal_kernel_handle_input(st, &m_press);

        KmInputState m_drag              = {0};
        m_drag.mouse_x                   = 134.5f;
        m_drag.mouse_y                   = 12.0f;
        m_drag.mouse_down[KM_MOUSE_LEFT] = true;
        terminal_kernel_handle_input(st, &m_drag);

        KmInputState m_rel = {0};
        m_rel.mouse_x      = 134.5f;
        m_rel.mouse_y      = 12.0f;
        terminal_kernel_handle_input(st, &m_rel);

        KmInputState copy_gui      = {0};
        copy_gui.mods              = KM_MOD_GUI;
        copy_gui.keys_pressed['c'] = true;
        SUMMA_TEST_ASSERT(terminal_kernel_handle_input(st, &copy_gui));
        SCOPED_OWNED_STR(c1, terminal_kernel_take_clipboard_copy(st)) {
            SUMMA_TEST_ASSERT(c1 != nullptr);
            SUMMA_TEST_ASSERT_EQ_STR("TERM_COPY_ALPHA", c1);
        }
        SCOPED_OWNED_STR(c_empty, terminal_kernel_take_clipboard_copy(st)) {
            SUMMA_TEST_ASSERT(c_empty == nullptr);
        }

        KmInputState copy_csv      = {0};
        copy_csv.mods              = KM_MOD_CTRL | KM_MOD_SHIFT;
        copy_csv.keys_pressed['c'] = true;
        SUMMA_TEST_ASSERT(terminal_kernel_handle_input(st, &copy_csv));
        SCOPED_OWNED_STR(c2, terminal_kernel_take_clipboard_copy(st)) {
            SUMMA_TEST_ASSERT(c2 != nullptr);
            SUMMA_TEST_ASSERT_EQ_STR("TERM_COPY_ALPHA", c2);
        }

        /* Studio KmPaneSurface tick_and_draw flushes clipboard copy to engine hooks */
        SCOPED_ENG(eng, 800u, 400u) {
            TermMockClip clip = {0};
            km_engine_set_clipboard_hooks(eng, term_mock_clip_get, term_mock_clip_set, &clip);
            KmPaneSurface surf = {0};
            km_pane_surface_init(&surf, (KmRect){0.0f, 0.0f, 800.0f, 400.0f}, &eng->fonts);
            km_pane_surface_reset_frame(
                &surf, (KmRect){0.0f, 0.0f, 800.0f, 400.0f}, &eng->fonts, &copy_gui, 1.0f, nullptr);
            terminal_kernel_vtable()->tick_and_draw(st, &surf, 1.0f / 60.0f, nullptr);
            km_ui_end(&surf.ui);
            km_pane_surface_commit_to_engine(&surf, eng);
            km_pane_surface_free(&surf, eng);
            SUMMA_TEST_ASSERT_EQ_STR("TERM_COPY_ALPHA", clip.buf);
        }
        SUMMA_TEST_ASSERT(terminal_kernel_send_bytes(st, "\r", 1u));
    }
}

typedef struct {
    uint8_t* data;
    size_t   len;
    size_t   cap;
} TAppBuf;

static void tab_push(TAppBuf* b, uint8_t v) {
    if (b->len == b->cap) {
        size_t   nc = b->cap ? b->cap * 2u : 128u;
        uint8_t* p  = realloc(b->data, nc);
        SUMMA_TEST_ASSERT(p != nullptr);
        b->data = p;
        b->cap  = nc;
    }
    b->data[b->len++] = v;
}
static void tab_u16(TAppBuf* b, uint16_t v) {
    tab_push(b, (uint8_t)(v >> 8u));
    tab_push(b, (uint8_t)v);
}
static void tab_i16(TAppBuf* b, int16_t v) {
    tab_u16(b, (uint16_t)v);
}
static void tab_u32(TAppBuf* b, uint32_t v) {
    tab_u16(b, (uint16_t)(v >> 16u));
    tab_u16(b, (uint16_t)v);
}
static void tab_zeros(TAppBuf* b, size_t n) {
    for (size_t i = 0u; i < n; ++i)
        tab_push(b, 0u);
}
static void tab_append(TAppBuf* b, const uint8_t* src, size_t n) {
    for (size_t i = 0u; i < n; ++i)
        tab_push(b, src[i]);
}
static void tab_cff_int(TAppBuf* b, int32_t v) {
    if (v >= -107 && v <= 107) {
        tab_push(b, (uint8_t)(v + 139));
    } else {
        tab_push(b, 28u);
        tab_i16(b, (int16_t)v);
    }
}
static void tab_cff_index(TAppBuf* out, const TAppBuf* items, size_t count) {
    tab_u16(out, (uint16_t)count);
    if (count == 0u)
        return;
    tab_push(out, 4u);
    uint32_t off = 1u;
    tab_u32(out, off);
    for (size_t i = 0u; i < count; ++i) {
        off += (uint32_t)items[i].len;
        tab_u32(out, off);
    }
    for (size_t i = 0u; i < count; ++i)
        tab_append(out, items[i].data, items[i].len);
}
static uint32_t tab_tag(char a, char b, char c, char d) {
    return ((uint32_t)(uint8_t)a << 24u) | ((uint32_t)(uint8_t)b << 16u) | ((uint32_t)(uint8_t)c << 8u) |
           (uint32_t)(uint8_t)d;
}

static uint8_t* build_term_synth_nerd_otf(size_t* out_len) {
    /* GID 1 (U+E0B0): full cell solid block; GID 2 (U+F07B): filled 0..600 x 0..800; GID 3 (U+F024B): hollow */
    TAppBuf cs[4] = {0};
    tab_push(&cs[0], 14u);

    tab_cff_int(&cs[1], 0);
    tab_cff_int(&cs[1], -200);
    tab_push(&cs[1], 21u);
    tab_cff_int(&cs[1], 1000);
    tab_cff_int(&cs[1], 600);
    tab_cff_int(&cs[1], -1000);
    tab_push(&cs[1], 7u);
    tab_push(&cs[1], 14u);

    tab_cff_int(&cs[2], 0);
    tab_cff_int(&cs[2], 0);
    tab_push(&cs[2], 21u);
    tab_cff_int(&cs[2], 800);
    tab_cff_int(&cs[2], 600);
    tab_cff_int(&cs[2], -800);
    tab_push(&cs[2], 7u);
    tab_push(&cs[2], 14u);

    tab_cff_int(&cs[3], 0);
    tab_cff_int(&cs[3], 0);
    tab_push(&cs[3], 21u);
    tab_cff_int(&cs[3], 600);
    tab_cff_int(&cs[3], 600);
    tab_cff_int(&cs[3], -600);
    tab_push(&cs[3], 7u);
    tab_cff_int(&cs[3], -450);
    tab_cff_int(&cs[3], 150);
    tab_push(&cs[3], 21u);
    tab_cff_int(&cs[3], 300);
    tab_cff_int(&cs[3], 300);
    tab_cff_int(&cs[3], -300);
    tab_push(&cs[3], 6u);
    tab_push(&cs[3], 14u);

    TAppBuf cs_idx = {0}, name_idx = {0}, fname = {0}, str_idx = {0}, gsubr_idx = {0}, td = {0}, td_idx = {0};
    tab_cff_index(&cs_idx, cs, 4u);
    tab_append(&fname, (const uint8_t*)"TermNF", 6u);
    tab_cff_index(&name_idx, &fname, 1u);
    tab_cff_index(&str_idx, nullptr, 0u);
    tab_cff_index(&gsubr_idx, nullptr, 0u);
    uint32_t td_idx_len = 2u + 1u + 2u * 4u + 6u;
    uint32_t cs_off     = 4u + (uint32_t)name_idx.len + td_idx_len + (uint32_t)str_idx.len + (uint32_t)gsubr_idx.len;
    tab_push(&td, 29u);
    tab_u32(&td, cs_off);
    tab_push(&td, 17u);
    tab_cff_index(&td_idx, &td, 1u);

    TAppBuf cff = {0};
    tab_push(&cff, 1u);
    tab_push(&cff, 0u);
    tab_push(&cff, 4u);
    tab_push(&cff, 4u);
    tab_append(&cff, name_idx.data, name_idx.len);
    tab_append(&cff, td_idx.data, td_idx.len);
    tab_append(&cff, str_idx.data, str_idx.len);
    tab_append(&cff, gsubr_idx.data, gsubr_idx.len);
    tab_append(&cff, cs_idx.data, cs_idx.len);

    TAppBuf head = {0}, hhea = {0}, maxp = {0}, hmtx = {0}, cmap = {0};
    tab_u32(&head, 0x00010000u);
    tab_u32(&head, 0x00010000u);
    tab_zeros(&head, 4u);
    tab_u32(&head, 0x5F0F3CF5u);
    tab_u16(&head, 0u);
    tab_u16(&head, 1000u);
    tab_zeros(&head, 30u);
    tab_i16(&head, 0);
    tab_i16(&head, 0);

    tab_u32(&hhea, 0x00010000u);
    tab_i16(&hhea, 800);
    tab_i16(&hhea, -200);
    tab_i16(&hhea, 0);
    tab_zeros(&hhea, 24u);
    tab_u16(&hhea, 4u);

    tab_u32(&maxp, 0x00005000u);
    tab_u16(&maxp, 4u);

    for (int i = 0; i < 4; ++i) {
        tab_u16(&hmtx, 600u);
        tab_i16(&hmtx, 0);
    }

    tab_u16(&cmap, 0u);
    tab_u16(&cmap, 1u);
    tab_u16(&cmap, 3u);
    tab_u16(&cmap, 10u);
    tab_u32(&cmap, 12u);
    tab_u16(&cmap, 12u);
    tab_u16(&cmap, 0u);
    tab_u32(&cmap, 16u + 3u * 12u);
    tab_u32(&cmap, 0u);
    tab_u32(&cmap, 3u);
    tab_u32(&cmap, 0xE0B0u);
    tab_u32(&cmap, 0xE0B0u);
    tab_u32(&cmap, 1u);
    tab_u32(&cmap, 0xF07Bu);
    tab_u32(&cmap, 0xF07Bu);
    tab_u32(&cmap, 2u);
    tab_u32(&cmap, 0xF024Bu);
    tab_u32(&cmap, 0xF024Bu);
    tab_u32(&cmap, 3u);

    struct {
        uint32_t tag;
        TAppBuf  buf;
    } tabs[6] = {
        {tab_tag('C', 'F', 'F', ' '), cff},
        {tab_tag('c', 'm', 'a', 'p'), cmap},
        {tab_tag('h', 'e', 'a', 'd'), head},
        {tab_tag('h', 'h', 'e', 'a'), hhea},
        {tab_tag('h', 'm', 't', 'x'), hmtx},
        {tab_tag('m', 'a', 'x', 'p'), maxp},
    };
    TAppBuf sfnt = {0};
    tab_u32(&sfnt, tab_tag('O', 'T', 'T', 'O'));
    tab_u16(&sfnt, 6u);
    tab_u16(&sfnt, 16u);
    tab_u16(&sfnt, 0u);
    tab_u16(&sfnt, 0u);
    size_t dir = sfnt.len;
    tab_zeros(&sfnt, 6u * 16u);
    for (size_t i = 0u; i < 6u; ++i) {
        while ((sfnt.len & 3u) != 0u)
            tab_push(&sfnt, 0u);
        uint32_t off = (uint32_t)sfnt.len;
        uint32_t len = (uint32_t)tabs[i].buf.len;
        tab_append(&sfnt, tabs[i].buf.data, len);
        size_t   rec         = dir + i * 16u;
        uint32_t tag         = tabs[i].tag;
        sfnt.data[rec + 0u]  = (uint8_t)(tag >> 24u);
        sfnt.data[rec + 1u]  = (uint8_t)(tag >> 16u);
        sfnt.data[rec + 2u]  = (uint8_t)(tag >> 8u);
        sfnt.data[rec + 3u]  = (uint8_t)tag;
        sfnt.data[rec + 8u]  = (uint8_t)(off >> 24u);
        sfnt.data[rec + 9u]  = (uint8_t)(off >> 16u);
        sfnt.data[rec + 10u] = (uint8_t)(off >> 8u);
        sfnt.data[rec + 11u] = (uint8_t)off;
        sfnt.data[rec + 12u] = (uint8_t)(len >> 24u);
        sfnt.data[rec + 13u] = (uint8_t)(len >> 16u);
        sfnt.data[rec + 14u] = (uint8_t)(len >> 8u);
        sfnt.data[rec + 15u] = (uint8_t)len;
    }
    while ((sfnt.len & 3u) != 0u)
        tab_push(&sfnt, 0u);
    for (size_t i = 0u; i < 6u; ++i)
        free(tabs[i].buf.data);
    for (size_t i = 0u; i < 4u; ++i)
        free(cs[i].data);
    free(cs_idx.data);
    free(name_idx.data);
    free(fname.data);
    free(str_idx.data);
    free(gsubr_idx.data);
    free(td.data);
    free(td_idx.data);
    *out_len = sfnt.len;
    return sfnt.data;
}

typedef uint8_t* TermBytePtr;
#define SCOPED_TERM_BYTES(var, init) SUMMA_TEST_SCOPED_VALUE(TermBytePtr, var, init, free)

static void test_terminal_nerd_font_rendering_and_cell_fit(void) {
    size_t otf_len = 0u;
    SCOPED_ENG(eng, 400u, 120u)
    SCOPED_EMBED_TERM(st, 40u, 6u, "/bin/sh", nullptr)
    SCOPED_TERM_BYTES(otf, build_term_synth_nerd_otf(&otf_len)) {
        SUMMA_TEST_ASSERT(st != nullptr);
        KmFontId fid = km_font_load_ttf_file(&eng->fonts, &eng->textures, "komodo/tests/data/test_mono.ttf", 16.0f);
        SUMMA_TEST_ASSERT(fid != 0u);
        SUMMA_TEST_ASSERT(km_font_add_fallback_memory(&eng->fonts, fid, otf, otf_len));

        SummaTerminal* t = terminal_kernel_state(st);
        summa_terminal_clear(t, true);
        const char* prompt = "\xEE\x82\xB0 \xEF\x81\xBB \xF3\xB0\x89\x8B OK";
        summa_terminal_feed(t, prompt, strlen(prompt));
        t->cursor_visible = false;

        km_engine_begin_step(eng, 0.016f);
        SUMMA_TEST_ASSERT(terminal_kernel_pump_and_render(
            st, &eng->draw, &eng->fonts, fid, (KmRect){0.0f, 0.0f, 400.0f, 120.0f}, nullptr, false, 0.0f));
        km_engine_end_step(eng, true);

        bool saw_e0b0  = false;
        bool saw_f07b  = false;
        bool saw_f024b = false;
        for (size_t i = 0u; i < eng->draw.count; ++i) {
            const KmDrawCmd* cmd = &eng->draw.cmds[i];
            if (cmd->kind != KM_CMD_TEXT || cmd->as.text.font != fid)
                continue;
            const char* s = km_draw_cmd_text_ptr(&eng->draw, cmd);
            if (cmd->as.text.len == 3u && memcmp(s, "\xEE\x82\xB0", 3u) == 0) {
                saw_e0b0 = true;
                SUMMA_TEST_ASSERT(cmd->as.text.y == 4.0f);
            } else if (cmd->as.text.len == 3u && memcmp(s, "\xEF\x81\xBB", 3u) == 0) {
                saw_f07b = true;
                SUMMA_TEST_ASSERT(cmd->as.text.y == 4.0f);
            } else if (cmd->as.text.len == 4u && memcmp(s, "\xF3\xB0\x89\x8B", 4u) == 0) {
                saw_f024b = true;
                SUMMA_TEST_ASSERT(cmd->as.text.y == 4.0f);
            }
        }
        SUMMA_TEST_ASSERT(saw_e0b0);
        SUMMA_TEST_ASSERT(saw_f07b);
        SUMMA_TEST_ASSERT(saw_f024b);

        /* Ensure U+E0B0 solid block rendered lit pixels in cell 0 */
        uint32_t bg_r = km_fb_get_pixel(&eng->fb, 390u, 110u).r;
        uint32_t lit  = 0u;
        for (uint32_t y = 4u; y < 20u; ++y) {
            for (uint32_t x = 4u; x < 14u; ++x) {
                if (km_fb_get_pixel(&eng->fb, x, y).r > bg_r + 80u)
                    lit++;
            }
        }
        SUMMA_TEST_ASSERT(lit > 30u);
    }
}

int main(int argc, char** argv) {
    summa_test_begin("terminal_app", argc, argv);
    SUMMA_TEST_RUN(test_terminal_kernel_pty_cartridge_mcp_and_scheme);
    SUMMA_TEST_RUN(test_terminal_kernel_clipboard_large_bracketed_and_copy);
    SUMMA_TEST_RUN(test_terminal_nerd_font_rendering_and_cell_fit);
    return summa_test_end();
}
