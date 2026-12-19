#define SUMMA_DRON_IMPLEMENTATION
#define SUMMA_TERMINAL_IMPLEMENTATION
#define SUMMA_TEST_IMPLEMENTATION
#include <stdlib.h>
#include <string.h>
#include <summa/terminal/terminal.h>
#include <summa/test/test.h>

typedef SummaTerminal* TermPtr;
static TermPtr         make_term(uint32_t c, uint32_t r) {
    TermPtr t = calloc(1u, sizeof(*t));
    if (t && !summa_terminal_init(t, c, r)) {
        free(t);
        return nullptr;
    }
    return t;
}
static TermPtr make_term_dron(const char* txt, char* err, size_t cap) {
    TermPtr t = calloc(1u, sizeof(*t));
    if (t && !summa_terminal_from_dron_text(txt, t, err, cap)) {
        free(t);
        return nullptr;
    }
    return t;
}
static void free_term(TermPtr t) {
    if (!t)
        return;
    summa_terminal_free(t);
    free(t);
}
#define SCOPED_TERM(var, c, r) SUMMA_TEST_SCOPED_VALUE(TermPtr, var, make_term((c), (r)), free_term)
#define SCOPED_TERM_DRON(var, txt, err, cap) \
    SUMMA_TEST_SCOPED_VALUE(TermPtr, var, make_term_dron((txt), (err), (cap)), free_term)

typedef char* TermStrPtr;
static void   free_term_str(TermStrPtr p) {
    summa_terminal_free_ptr(p);
}
#define SCOPED_STR(var, init) SUMMA_TEST_SCOPED_VALUE(TermStrPtr, var, init, free_term_str)

static void test_terminal_ansi_sgr_scrollback_alt_utf8_and_dron(void) {
    SCOPED_TERM(t, 40u, 8u) {
        /* OSC title + TrueColor SGR + UTF-8 + DSR reply */
        const char* seq = "\x1b]2;SummaShell\x07"
                          "\x1b[38;2;255;128;64mHello\x1b[0m \xE2\x9C\x93"
                          "\x1b[6n";
        summa_terminal_feed(t, seq, strlen(seq));
        SUMMA_TEST_ASSERT_EQ_STR("SummaShell", t->title);
        const SummaTermCell* r0 = summa_terminal_visible_row(t, 0u);
        SUMMA_TEST_ASSERT_EQ((uint32_t)'H', r0[0].cp);
        SUMMA_TEST_ASSERT_EQ(summa_term_rgba(255u, 128u, 64u, 255u), r0[0].fg);
        SUMMA_TEST_ASSERT_EQ(0x2713u, r0[6].cp);

        char reply[64] = {0};
        SUMMA_TEST_ASSERT(summa_terminal_consume_reply(t, reply, sizeof(reply)) > 0u);
        SUMMA_TEST_ASSERT_EQ_STR("\x1b[1;8R", reply);

        /* Scrollback push */
        for (int i = 0; i < 12; ++i) {
            char line[32];
            snprintf(line, sizeof(line), "\r\nline%d", i);
            summa_terminal_feed(t, line, strlen(line));
        }
        SUMMA_TEST_ASSERT(t->scrollback_count > 0u);
        summa_terminal_scroll_view(t, 3);
        SUMMA_TEST_ASSERT_EQ(3u, t->view_offset);
        summa_terminal_scroll_view(t, -10);
        SUMMA_TEST_ASSERT_EQ(0u, t->view_offset);

        /* Alternate screen enter/exit preserves main grid */
        summa_terminal_feed(t, "\x1b[?1049h\x1b[2JALT", 15u);
        SUMMA_TEST_ASSERT(t->using_alt);
        char buf[1024] = {0};
        summa_terminal_copy_screen_text(t, buf, sizeof(buf));
        SUMMA_TEST_ASSERT(strstr(buf, "ALT") != nullptr);
        summa_terminal_feed(t, "\x1b[?1049l", 8u);
        SUMMA_TEST_ASSERT(!t->using_alt);
        summa_terminal_copy_screen_text(t, buf, sizeof(buf));
        SUMMA_TEST_ASSERT(strstr(buf, "line11") != nullptr);

        /* Key encoding */
        char kbuf[16] = {0};
        SUMMA_TEST_ASSERT_EQ(
            3u, summa_terminal_encode_special_key(SUMMA_TERM_KEY_UP, false, false, false, kbuf, sizeof(kbuf)));
        SUMMA_TEST_ASSERT_EQ_STR("\x1b[A", kbuf);

        /* .term.dron roundtrip */
        SCOPED_STR(dron, nullptr) {
            SUMMA_TEST_ASSERT(summa_terminal_to_dron_text(t, true, &dron, nullptr));
            SUMMA_TEST_ASSERT(strstr(dron, "^TerminalSession") != nullptr);
            char err[128] = {0};
            SCOPED_TERM_DRON(loaded, dron, err, sizeof(err)) {
                SUMMA_TEST_ASSERT(loaded != nullptr);
                SUMMA_TEST_ASSERT_EQ(40u, loaded->cols);
                SUMMA_TEST_ASSERT_EQ(8u, loaded->rows);
                SUMMA_TEST_ASSERT_EQ_STR("SummaShell", loaded->title);
            }
        }
    }
}

static void test_terminal_bracketed_paste_mode(void) {
    SCOPED_TERM(t, 40u, 8u) {
        SUMMA_TEST_ASSERT(!t->bracketed_paste);
        summa_terminal_feed(t, "\x1b[?2004h", 8u);
        SUMMA_TEST_ASSERT(t->bracketed_paste);
        summa_terminal_feed(t, "\x1b[?2004l", 8u);
        SUMMA_TEST_ASSERT(!t->bracketed_paste);
        summa_terminal_feed(t, "\x1b[?1;2004h", 10u);
        SUMMA_TEST_ASSERT(t->app_cursor_keys);
        SUMMA_TEST_ASSERT(t->bracketed_paste);
        summa_terminal_feed(t, "\033c", 2u);
        SUMMA_TEST_ASSERT(!t->bracketed_paste);
    }
}

static void test_terminal_nerd_font_utf8_and_zero_width(void) {
    SCOPED_TERM(t, 40u, 8u) {
        /* U+E0B0 (Powerline), U+F07B (Font Awesome), U+F024B (Nerd v3 non-BMP), U+2699 + U+FE0F (VS16) */
        const char* seq = "\xEE\x82\xB0\xEF\x81\xBB\xF3\xB0\x89\x8B\xE2\x9A\x99\xEF\xB8\x8FX";
        summa_terminal_feed(t, seq, strlen(seq));
        const SummaTermCell* r0 = summa_terminal_visible_row(t, 0u);
        SUMMA_TEST_ASSERT_EQ(0xE0B0u, r0[0].cp);
        SUMMA_TEST_ASSERT_EQ(0xF07Bu, r0[1].cp);
        SUMMA_TEST_ASSERT_EQ(0xF024Bu, r0[2].cp);
        SUMMA_TEST_ASSERT_EQ(0x2699u, r0[3].cp);
        /* Variation selector U+FE0F must not consume a cell */
        SUMMA_TEST_ASSERT_EQ((uint32_t)'X', r0[4].cp);
        SUMMA_TEST_ASSERT_EQ(5u, t->cursor_x);

        char buf[128] = {0};
        summa_terminal_copy_screen_text(t, buf, sizeof(buf));
        SUMMA_TEST_ASSERT(strstr(buf, "\xEE\x82\xB0\xEF\x81\xBB\xF3\xB0\x89\x8B\xE2\x9A\x99X") != nullptr);
    }
}

int main(int argc, char** argv) {
    summa_test_begin("terminal", argc, argv);
    SUMMA_TEST_RUN(test_terminal_ansi_sgr_scrollback_alt_utf8_and_dron);
    SUMMA_TEST_RUN(test_terminal_bracketed_paste_mode);
    SUMMA_TEST_RUN(test_terminal_nerd_font_utf8_and_zero_width);
    return summa_test_end();
}
