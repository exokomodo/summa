#define SUMMA_TERMINAL_IMPLEMENTATION
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <terminal/terminal_kernel.h>
#include <terminal/terminal_pty.h>

struct TerminalKernelState {
    KmEngine*     host_engine;
    SummaTerminal term;
    SummaTermPty* pty;
    float         blink_timer;
    bool          cursor_phase;
    bool          alive;
    int           exit_code;
    char          file_path[512];
    char*         clipboard_snap;
    size_t        clipboard_snap_len;
    char*         clipboard_copy;
    size_t        clipboard_copy_len;
    bool          has_clipboard_copy;
    char*         pty_tx_buf;
    size_t        pty_tx_len;
    size_t        pty_tx_off;
    size_t        pty_tx_cap;
    bool          sel_active;
    bool          sel_dragging;
    uint32_t      sel_r0, sel_c0;
    uint32_t      sel_r1, sel_c1;
    float         last_cell_w;
    float         last_cell_h;
    KmRect        last_rect;
    KmRect        restart_btn_rect;
};

static KmFontId term_pick_font(const KmFontStore* fonts) {
    if (!fonts)
        return 0u;
    for (uint32_t i = 1u; i <= KM_MAX_FONTS; ++i) {
        if (km_font_get(fonts, i) != nullptr)
            return i;
    }
    return 0u;
}

static KmColor term_unpack_km_color(uint32_t c, bool dim) {
    uint8_t r = (uint8_t)(c & 0xFFu);
    uint8_t g = (uint8_t)((c >> 8u) & 0xFFu);
    uint8_t b = (uint8_t)((c >> 16u) & 0xFFu);
    uint8_t a = (uint8_t)((c >> 24u) & 0xFFu);
    if (dim) {
        r = (uint8_t)((r * 2u) / 3u);
        g = (uint8_t)((g * 2u) / 3u);
        b = (uint8_t)((b * 2u) / 3u);
    }
    return km_color_rgba(r, g, b, a);
}

TerminalKernelState*
terminal_kernel_create_embedded(uint32_t cols, uint32_t rows, const char* shell_or_null, const char* cwd_or_null) {
    TerminalKernelState* st = calloc(1u, sizeof(*st));
    if (!st)
        return nullptr;
    uint32_t c = cols ? cols : 80u;
    uint32_t r = rows ? rows : 24u;
    if (!summa_terminal_init(&st->term, c, r)) {
        free(st);
        return nullptr;
    }
    st->pty          = summa_term_pty_spawn(c, r, shell_or_null, cwd_or_null);
    st->alive        = st->pty != nullptr;
    st->cursor_phase = true;
    snprintf(st->file_path, sizeof(st->file_path), "untitled.term.dron");
    if (!st->pty) {
        const char* msg = "[terminal] PTY unavailable (offline mode)\r\n";
        summa_terminal_feed(&st->term, msg, strlen(msg));
    }
    return st;
}

void terminal_kernel_destroy_embedded(TerminalKernelState* st) {
    if (!st)
        return;
    summa_term_pty_destroy(st->pty);
    summa_terminal_free(&st->term);
    free(st->clipboard_snap);
    free(st->clipboard_copy);
    free(st->pty_tx_buf);
    free(st);
}

static void* term_create(KmEngine* host, KmJobSystem* jobs) {
    (void)jobs;
    TerminalKernelState* st = terminal_kernel_create_embedded(80u, 24u, nullptr, nullptr);
    if (st)
        st->host_engine = host;
    return st;
}

static void term_destroy(void* ptr) {
    terminal_kernel_destroy_embedded(ptr);
}

static bool term_enqueue_pty_tx(TerminalKernelState* st, const char* data, size_t len) {
    if (!st || !data || len == 0u)
        return false;
    if (st->pty_tx_off > 0u) {
        size_t rem = st->pty_tx_len - st->pty_tx_off;
        if (rem > 0u)
            memmove(st->pty_tx_buf, st->pty_tx_buf + st->pty_tx_off, rem);
        st->pty_tx_len = rem;
        st->pty_tx_off = 0u;
    }
    size_t needed = st->pty_tx_len + len;
    if (needed > st->pty_tx_cap) {
        size_t cap = st->pty_tx_cap ? st->pty_tx_cap * 2u : 4096u;
        if (cap < needed)
            cap = needed;
        char* grown = realloc(st->pty_tx_buf, cap);
        if (!grown)
            return false;
        st->pty_tx_buf = grown;
        st->pty_tx_cap = cap;
    }
    memcpy(st->pty_tx_buf + st->pty_tx_len, data, len);
    st->pty_tx_len += len;
    return true;
}

void terminal_kernel_pump(TerminalKernelState* st) {
    if (!st || !st->pty)
        return;
    char buf[4096];
    for (int iter = 0; iter < 16; ++iter) {
        bool      progressed = false;
        ptrdiff_t n          = summa_term_pty_read(st->pty, buf, sizeof(buf));
        if (n > 0) {
            summa_terminal_feed(&st->term, buf, (size_t)n);
            progressed = true;
        }
        if (st->pty_tx_off < st->pty_tx_len) {
            ptrdiff_t wn =
                summa_term_pty_write(st->pty, st->pty_tx_buf + st->pty_tx_off, st->pty_tx_len - st->pty_tx_off);
            if (wn > 0) {
                st->pty_tx_off += (size_t)wn;
                if (st->pty_tx_off == st->pty_tx_len) {
                    st->pty_tx_off = 0u;
                    st->pty_tx_len = 0u;
                }
                progressed = true;
            } else if (wn < 0) {
                st->pty_tx_off = 0u;
                st->pty_tx_len = 0u;
            }
        }
        if (!progressed)
            break;
    }
    char   reply[256];
    size_t rn = summa_terminal_consume_reply(&st->term, reply, sizeof(reply));
    if (rn > 0u)
        terminal_kernel_send_bytes(st, reply, rn);
    st->alive = summa_term_pty_is_alive(st->pty, &st->exit_code);
}

bool terminal_kernel_send_bytes(TerminalKernelState* st, const char* data, size_t len) {
    if (!st || !data || len == 0u)
        return false;
    if (!st->pty) {
        summa_terminal_feed(&st->term, data, len);
        return true;
    }
    size_t written = 0u;
    if (st->pty_tx_off == st->pty_tx_len) {
        while (written < len) {
            ptrdiff_t n = summa_term_pty_write(st->pty, data + written, len - written);
            if (n > 0) {
                written += (size_t)n;
            } else if (n == 0) {
                break;
            } else {
                return written > 0u;
            }
        }
    }
    if (written < len)
        return term_enqueue_pty_tx(st, data + written, len - written);
    return true;
}

bool terminal_kernel_resize(TerminalKernelState* st, uint32_t cols, uint32_t rows) {
    if (!st)
        return false;
    if (!summa_terminal_resize(&st->term, cols, rows))
        return false;
    if (st->pty)
        summa_term_pty_resize(st->pty, cols, rows);
    return true;
}

size_t terminal_kernel_read_screen_text(const TerminalKernelState* st, char* out, size_t cap) {
    if (!st)
        return 0u;
    return summa_terminal_copy_screen_text(&st->term, out, cap);
}

bool terminal_kernel_set_clipboard_snapshot(TerminalKernelState* st, const char* text) {
    if (!st)
        return false;
    if (!text || text[0] == '\0') {
        free(st->clipboard_snap);
        st->clipboard_snap     = nullptr;
        st->clipboard_snap_len = 0u;
        return true;
    }
    size_t len = strlen(text);
    if (st->clipboard_snap && st->clipboard_snap_len == len && memcmp(st->clipboard_snap, text, len) == 0)
        return true;
    char* copy = malloc(len + 1u);
    if (!copy)
        return false;
    memcpy(copy, text, len + 1u);
    free(st->clipboard_snap);
    st->clipboard_snap     = copy;
    st->clipboard_snap_len = len;
    return true;
}

char* terminal_kernel_take_clipboard_copy(TerminalKernelState* st) {
    if (!st || !st->has_clipboard_copy)
        return nullptr;
    char* out              = st->clipboard_copy;
    st->clipboard_copy     = nullptr;
    st->clipboard_copy_len = 0u;
    st->has_clipboard_copy = false;
    if (!out || out[0] == '\0') {
        free(out);
        return nullptr;
    }
    return out;
}

SummaTerminal* terminal_kernel_state(TerminalKernelState* st) {
    return st ? &st->term : nullptr;
}

static bool term_is_powerline_or_box(uint32_t cp) {
    return (cp >= 0xE0B0u && cp <= 0xE0D7u) || (cp >= 0x2500u && cp <= 0x259Fu);
}

static char term_cp_to_ascii(uint32_t cp) {
    if (cp == 0u)
        return ' ';
    return km_utf8_fallback_ascii(cp);
}

static bool term_cell_selected(const TerminalKernelState* st, uint32_t r, uint32_t c) {
    if (!st->sel_active)
        return false;
    uint32_t r0 = st->sel_r0, c0 = st->sel_c0;
    uint32_t r1 = st->sel_r1, c1 = st->sel_c1;
    if (r0 > r1 || (r0 == r1 && c0 > c1)) {
        uint32_t tr = r0, tc = c0;
        r0 = r1;
        c0 = c1;
        r1 = tr;
        c1 = tc;
    }
    if (r < r0 || r > r1)
        return false;
    if (r == r0 && r == r1)
        return c >= c0 && c <= c1;
    if (r == r0)
        return c >= c0;
    if (r == r1)
        return c <= c1;
    return true;
}

static size_t term_encode_utf8(uint32_t cp, char out[4]) {
    if (cp == 0u || cp < 32u) {
        out[0] = ' ';
        return 1u;
    }
    if (cp < 0x80u) {
        out[0] = (char)cp;
        return 1u;
    }
    if (cp < 0x800u) {
        out[0] = (char)(0xC0u | (cp >> 6u));
        out[1] = (char)(0x80u | (cp & 0x3Fu));
        return 2u;
    }
    if (cp < 0x10000u) {
        out[0] = (char)(0xE0u | (cp >> 12u));
        out[1] = (char)(0x80u | ((cp >> 6u) & 0x3Fu));
        out[2] = (char)(0x80u | (cp & 0x3Fu));
        return 3u;
    }
    if (cp <= 0x10FFFFu) {
        out[0] = (char)(0xF0u | (cp >> 18u));
        out[1] = (char)(0x80u | ((cp >> 12u) & 0x3Fu));
        out[2] = (char)(0x80u | ((cp >> 6u) & 0x3Fu));
        out[3] = (char)(0x80u | (cp & 0x3Fu));
        return 4u;
    }
    out[0] = '?';
    return 1u;
}

static void term_copy_selection(TerminalKernelState* st) {
    if (!st || !st->sel_active || st->term.rows == 0u || st->term.cols == 0u)
        return;
    uint32_t r0 = st->sel_r0 < st->term.rows ? st->sel_r0 : (st->term.rows - 1u);
    uint32_t c0 = st->sel_c0 < st->term.cols ? st->sel_c0 : (st->term.cols - 1u);
    uint32_t r1 = st->sel_r1 < st->term.rows ? st->sel_r1 : (st->term.rows - 1u);
    uint32_t c1 = st->sel_c1 < st->term.cols ? st->sel_c1 : (st->term.cols - 1u);
    if (r0 > r1 || (r0 == r1 && c0 > c1)) {
        uint32_t tr = r0, tc = c0;
        r0 = r1;
        c0 = c1;
        r1 = tr;
        c1 = tc;
    }
    size_t row_count = (size_t)(r1 - r0) + 1u;
    size_t cap       = row_count * ((size_t)st->term.cols * 4u + 1u) + 1u;
    char*  buf       = malloc(cap);
    if (!buf)
        return;
    size_t pos = 0u;
    for (uint32_t r = r0; r <= r1; ++r) {
        const SummaTermCell* row = summa_terminal_visible_row(&st->term, r);
        if (!row)
            continue;
        uint32_t cs = (r == r0) ? c0 : 0u;
        uint32_t ce = (r == r1) ? c1 : (st->term.cols - 1u);
        while (ce > cs && (row[ce].cp == 0u || row[ce].cp == ' '))
            ce--;
        for (uint32_t c = cs; c <= ce; ++c) {
            char   utf8[4];
            size_t n = term_encode_utf8(row[c].cp, utf8);
            memcpy(buf + pos, utf8, n);
            pos += n;
        }
        if (r < r1)
            buf[pos++] = '\n';
    }
    buf[pos] = '\0';
    free(st->clipboard_copy);
    if (pos > 0u) {
        st->clipboard_copy     = buf;
        st->clipboard_copy_len = pos;
        st->has_clipboard_copy = true;
    } else {
        free(buf);
        st->clipboard_copy     = nullptr;
        st->clipboard_copy_len = 0u;
        st->has_clipboard_copy = false;
    }
}

static bool term_send_paste(TerminalKernelState* st, const char* text, size_t len) {
    if (!st || !text || len == 0u)
        return false;
    if (st->term.bracketed_paste) {
        static const char BP_START[] = "\x1b[200~";
        static const char BP_END[]   = "\x1b[201~";
        if (!terminal_kernel_send_bytes(st, BP_START, sizeof(BP_START) - 1u))
            return false;
        if (!terminal_kernel_send_bytes(st, text, len))
            return false;
        return terminal_kernel_send_bytes(st, BP_END, sizeof(BP_END) - 1u);
    }
    return terminal_kernel_send_bytes(st, text, len);
}

static void term_respawn_pty(TerminalKernelState* st) {
    if (!st)
        return;
    summa_term_pty_destroy(st->pty);
    st->pty                  = summa_term_pty_spawn(st->term.cols, st->term.rows, nullptr, nullptr);
    st->alive                = (st->pty != nullptr);
    st->pty_tx_len           = 0u;
    st->pty_tx_off           = 0u;
    st->term.bracketed_paste = false;
    if (st->alive) {
        const char* msg = "\r\n[terminal] Shell restarted\r\n";
        summa_terminal_feed(&st->term, msg, strlen(msg));
    }
}

bool terminal_kernel_handle_input(TerminalKernelState* st, const KmInputState* in) {
    if (!st || !in)
        return false;
    bool handled = false;
    if (in->scroll_y != 0.0f) {
        summa_terminal_scroll_view(&st->term, in->scroll_y > 0.0f ? 3 : -3);
        handled = true;
    }

    if (!st->alive) {
        if ((in->keys_pressed[KM_KEY_ENTER]) || (in->mouse_pressed[KM_MOUSE_LEFT] && st->restart_btn_rect.w > 0.0f &&
                                                 km_rect_contains(st->restart_btn_rect, in->mouse_x, in->mouse_y))) {
            term_respawn_pty(st);
            return true;
        }
    }

    /* Mouse text selection on terminal grid */
    if (st->last_cell_w > 1.0f && st->last_cell_h > 1.0f && st->term.cols > 0u && st->term.rows > 0u) {
        float ox = st->last_rect.x + 4.0f;
        float oy = st->last_rect.y + 4.0f;
        int   mc = (int)((in->mouse_x - ox) / st->last_cell_w);
        int   mr = (int)((in->mouse_y - oy) / st->last_cell_h);
        if (mc < 0)
            mc = 0;
        if (mc >= (int)st->term.cols)
            mc = (int)st->term.cols - 1;
        if (mr < 0)
            mr = 0;
        if (mr >= (int)st->term.rows)
            mr = (int)st->term.rows - 1;
        if (in->mouse_pressed[KM_MOUSE_LEFT] && km_rect_contains(st->last_rect, in->mouse_x, in->mouse_y)) {
            st->sel_dragging = true;
            st->sel_active   = false;
            st->sel_r0       = (uint32_t)mr;
            st->sel_c0       = (uint32_t)mc;
            st->sel_r1       = (uint32_t)mr;
            st->sel_c1       = (uint32_t)mc;
        } else if (st->sel_dragging) {
            if (in->mouse_down[KM_MOUSE_LEFT]) {
                st->sel_r1     = (uint32_t)mr;
                st->sel_c1     = (uint32_t)mc;
                st->sel_active = (st->sel_r1 != st->sel_r0 || st->sel_c1 != st->sel_c0);
            } else {
                st->sel_dragging = false;
            }
        }
    }

    bool ctrl  = (in->mods & KM_MOD_CTRL) != 0u;
    bool alt   = (in->mods & KM_MOD_ALT) != 0u;
    bool shift = (in->mods & KM_MOD_SHIFT) != 0u;
    bool gui   = (in->mods & KM_MOD_GUI) != 0u;

    /* Copy & Paste (Cmd+C/V on macOS, Ctrl+Shift+C/V on Linux) */
    bool key_c    = in->keys_pressed['c'] || in->keys_pressed['C'];
    bool key_v    = in->keys_pressed['v'] || in->keys_pressed['V'];
    bool is_copy  = ((gui && !ctrl && !alt) || (ctrl && shift && !gui && !alt)) && key_c;
    bool is_paste = ((gui && !ctrl && !alt) || (ctrl && shift && !gui && !alt)) && key_v;
    if (is_copy) {
        if (st->sel_active)
            term_copy_selection(st);
        return true;
    }
    if (is_paste) {
        if (st->clipboard_snap && st->clipboard_snap_len > 0u) {
            st->term.view_offset = 0u;
            st->sel_active       = false;
            term_send_paste(st, st->clipboard_snap, st->clipboard_snap_len);
            st->blink_timer  = 0.0f;
            st->cursor_phase = true;
        }
        return true;
    }
    if (shift && in->keys_pressed[KM_KEY_PGUP]) {
        summa_terminal_scroll_view(&st->term, 5);
        return true;
    }
    if (shift && in->keys_pressed[KM_KEY_PGDN]) {
        summa_terminal_scroll_view(&st->term, -5);
        return true;
    }

    struct {
        int              km;
        SummaTermKeyKind tk;
    } const SPEC[] = {
        {KM_KEY_UP, SUMMA_TERM_KEY_UP},
        {KM_KEY_DOWN, SUMMA_TERM_KEY_DOWN},
        {KM_KEY_LEFT, SUMMA_TERM_KEY_LEFT},
        {KM_KEY_RIGHT, SUMMA_TERM_KEY_RIGHT},
        {KM_KEY_HOME, SUMMA_TERM_KEY_HOME},
        {KM_KEY_END, SUMMA_TERM_KEY_END},
        {KM_KEY_PGUP, SUMMA_TERM_KEY_PGUP},
        {KM_KEY_PGDN, SUMMA_TERM_KEY_PGDN},
        {KM_KEY_TAB, SUMMA_TERM_KEY_TAB},
        {KM_KEY_ENTER, SUMMA_TERM_KEY_ENTER},
        {KM_KEY_BACKSPACE, SUMMA_TERM_KEY_BACK},
        {KM_KEY_DELETE, SUMMA_TERM_KEY_DELETE},
        {KM_KEY_ESCAPE, SUMMA_TERM_KEY_ESC},
    };
    for (size_t i = 0; i < sizeof(SPEC) / sizeof(SPEC[0]); ++i) {
        if (in->keys_pressed[SPEC[i].km]) {
            char   seq[16];
            size_t n = 0u;
            if (st->term.app_cursor_keys && !ctrl && !alt && !shift && SPEC[i].tk >= SUMMA_TERM_KEY_UP &&
                SPEC[i].tk <= SUMMA_TERM_KEY_RIGHT) {
                static const char APP_CH[4] = {'A', 'B', 'D', 'C'};
                snprintf(seq, sizeof(seq), "\x1bO%c", APP_CH[(int)SPEC[i].tk - 1]);
                n = 3u;
            } else {
                n = summa_terminal_encode_special_key(SPEC[i].tk, ctrl, alt, shift, seq, sizeof(seq));
            }
            if (n > 0u) {
                st->term.view_offset = 0u;
                st->sel_active       = false;
                terminal_kernel_send_bytes(st, seq, n);
                handled = true;
            }
        }
    }
    if (ctrl && !gui && !(shift && in->keys_pressed['c'])) {
        for (int k = 'a'; k <= 'z'; ++k) {
            if (in->keys_pressed[k] || in->keys_pressed[k - 'a' + 'A']) {
                char c               = (char)(k - 'a' + 1);
                st->term.view_offset = 0u;
                terminal_kernel_send_bytes(st, &c, 1u);
                handled = true;
            }
        }
        if (in->keys_pressed['[']) {
            char c = 0x1B;
            terminal_kernel_send_bytes(st, &c, 1u);
            handled = true;
        } else if (in->keys_pressed['\\']) {
            char c = 0x1C;
            terminal_kernel_send_bytes(st, &c, 1u);
            handled = true;
        } else if (in->keys_pressed[']']) {
            char c = 0x1D;
            terminal_kernel_send_bytes(st, &c, 1u);
            handled = true;
        } else if (in->keys_pressed[' ']) {
            char c = 0x00;
            terminal_kernel_send_bytes(st, &c, 1u);
            handled = true;
        }
    } else if (alt && !ctrl && !gui) {
        for (int k = 32; k < 127; ++k) {
            if (in->keys_pressed[k]) {
                char seq[2]          = {'\x1b', (char)k};
                st->term.view_offset = 0u;
                terminal_kernel_send_bytes(st, seq, 2u);
                handled = true;
            }
        }
    } else if (!gui && in->text_len > 0u) {
        st->term.view_offset = 0u;
        st->sel_active       = false;
        terminal_kernel_send_bytes(st, in->text_input, in->text_len);
        handled = true;
    }
    if (handled && in->scroll_y == 0.0f) {
        st->blink_timer  = 0.0f;
        st->cursor_phase = true;
    }
    return handled;
}

bool terminal_kernel_pump_and_render(TerminalKernelState* st,
                                     KmDrawList*          dl,
                                     const KmFontStore*   fonts,
                                     KmFontId             font_id,
                                     KmRect               rect,
                                     const KmInputState*  input,
                                     bool                 focused,
                                     float                dt) {
    if (!st || !dl)
        return false;
    st->blink_timer += dt;
    if (st->blink_timer >= 0.5f) {
        st->blink_timer  = 0.0f;
        st->cursor_phase = !st->cursor_phase;
    }

    float         cell_w = 9.0f;
    float         cell_h = 16.0f;
    const KmFont* ttf    = (fonts && font_id != 0) ? km_font_get(fonts, font_id) : nullptr;
    if (ttf) {
        KmVec2 m = km_font_measure_text(fonts, font_id, "M");
        if (m.x > 3.0f)
            cell_w = m.x;
        if (ttf->line_height > 6.0f)
            cell_h = ttf->line_height;
    }
    st->last_cell_w = cell_w;
    st->last_cell_h = cell_h;
    st->last_rect   = rect;

    float inner_w = rect.w - 8.0f;
    float inner_h = rect.h - 8.0f;
    if (inner_w > cell_w && inner_h > cell_h) {
        uint32_t fit_c = (uint32_t)(inner_w / cell_w);
        uint32_t fit_r = (uint32_t)(inner_h / cell_h);
        if (fit_c < 8u)
            fit_c = 8u;
        if (fit_r < 2u)
            fit_r = 2u;
        if (fit_c > 240u)
            fit_c = 240u;
        if (fit_r > 120u)
            fit_r = 120u;
        if (fit_c != st->term.cols || fit_r != st->term.rows)
            terminal_kernel_resize(st, fit_c, fit_r);
    }

    if (focused && input)
        terminal_kernel_handle_input(st, input);
    terminal_kernel_pump(st);

    km_draw_push_clip(dl, rect);
    km_draw_rect(dl, rect, term_unpack_km_color(st->term.default_bg, false));
    float ox = floorf(rect.x + 4.0f);
    float oy = floorf(rect.y + 4.0f);

    char span[1024];
    for (uint32_t r = 0; r < st->term.rows; ++r) {
        const SummaTermCell* row = summa_terminal_visible_row(&st->term, r);
        if (!row)
            continue;
        float ry = oy + (float)r * cell_h;

        /* Pass A: merged non-default/inverse/selection background runs */
        uint32_t bc = 0u;
        while (bc < st->term.cols) {
            bool     is_cur = st->term.cursor_visible && st->term.view_offset == 0u && r == st->term.cursor_y &&
                              bc == st->term.cursor_x && (focused && st->cursor_phase);
            bool     inv    = ((row[bc].attrs & SUMMA_TERM_ATTR_INVERSE) != 0u) ^ is_cur;
            uint32_t bg     = inv ? row[bc].fg : row[bc].bg;
            bool     sel    = term_cell_selected(st, r, bc);
            bool     has_bg = (bg != st->term.default_bg) || is_cur || sel;
            if (!has_bg) {
                bc++;
                continue;
            }
            uint32_t start_c = bc;
            while (bc < st->term.cols) {
                bool     c_cur = st->term.cursor_visible && st->term.view_offset == 0u && r == st->term.cursor_y &&
                                 bc == st->term.cursor_x && (focused && st->cursor_phase);
                bool     c_inv = ((row[bc].attrs & SUMMA_TERM_ATTR_INVERSE) != 0u) ^ c_cur;
                uint32_t c_bg  = c_inv ? row[bc].fg : row[bc].bg;
                bool     c_sel = term_cell_selected(st, r, bc);
                if (c_bg != bg || c_sel != sel || c_cur != is_cur)
                    break;
                bc++;
            }
            KmColor col = sel ? km_color_rgb(56, 94, 152) : term_unpack_km_color(bg, false);
            float   x0  = ox + (float)start_c * cell_w;
            float   x1  = ox + (float)bc * cell_w;
            km_draw_rect(dl, (KmRect){x0, ry, x1 - x0, cell_h}, col);
        }

        /* Unfocused cursor outline */
        if (!focused && st->term.cursor_visible && st->term.view_offset == 0u && r == st->term.cursor_y &&
            st->term.cursor_x < st->term.cols) {
            KmRect cr = {ox + (float)st->term.cursor_x * cell_w, ry, cell_w, cell_h};
            km_draw_rect_lines(dl, cr, 1.5f, term_unpack_km_color(st->term.default_fg, false));
        }

        /* Pass B: aligned foreground text runs with native UTF-8 / Nerd Font glyph support */
        uint32_t c = 0u;
        while (c < st->term.cols) {
            bool     is_cur = st->term.cursor_visible && st->term.view_offset == 0u && r == st->term.cursor_y &&
                              c == st->term.cursor_x && (focused && st->cursor_phase);
            bool     inv    = ((row[c].attrs & SUMMA_TERM_ATTR_INVERSE) != 0u) ^ is_cur;
            uint32_t fg     = inv ? row[c].bg : row[c].fg;
            if ((row[c].attrs & SUMMA_TERM_ATTR_UNDERLINE) != 0u) {
                km_draw_rect(dl,
                             (KmRect){ox + (float)c * cell_w, ry + cell_h - 2.0f, cell_w, 1.5f},
                             term_unpack_km_color(fg, false));
            }
            uint32_t cp = row[c].cp;
            if (cp == 0u || cp == ' ') {
                c++;
                continue;
            }
            bool    run_dim  = (row[c].attrs & SUMMA_TERM_ATTR_DIM) != 0u;
            bool    run_bold = (row[c].attrs & SUMMA_TERM_ATTR_BOLD) != 0u;
            KmColor fcol     = term_unpack_km_color(fg, run_dim);
            if (run_bold && !run_dim) {
                fcol.r = (uint8_t)(fcol.r + (255u - fcol.r) / 4u);
                fcol.g = (uint8_t)(fcol.g + (255u - fcol.g) / 4u);
                fcol.b = (uint8_t)(fcol.b + (255u - fcol.b) / 4u);
            }
            if (ttf && cp >= 0x80u) {
                float cell_x = ox + (float)c * cell_w;
                if (km_font_has_glyph(ttf, cp)) {
                    char   u8[4];
                    size_t u8len = term_encode_utf8(cp, u8);
                    if (term_is_powerline_or_box(cp)) {
                        km_draw_text_font_n(dl, font_id, u8, u8len, cell_x, ry, fcol);
                    } else {
                        bool  next_empty = (c + 1u < st->term.cols) &&
                                           (row[c + 1u].cp == ' ' || row[c + 1u].cp == 0u) &&
                                           (row[c + 1u].bg == row[c].bg);
                        float avail_w    = next_empty ? (2.0f * cell_w) : cell_w;
                        km_draw_text_font_fit_n(dl, font_id, u8, u8len, cell_x, ry, avail_w, fcol);
                    }
                } else {
                    char ch = term_cp_to_ascii(cp);
                    km_draw_text_font_n(dl, font_id, &ch, 1u, cell_x, ry, fcol);
                }
                c++;
                continue;
            }
            size_t   slen    = 0u;
            uint32_t start_c = c;
            uint32_t run_fg  = fg;
            while (c < st->term.cols && slen + 2u < sizeof(span)) {
                bool     c_cur = st->term.cursor_visible && st->term.view_offset == 0u && r == st->term.cursor_y &&
                                 c == st->term.cursor_x && (focused && st->cursor_phase);
                bool     c_inv = ((row[c].attrs & SUMMA_TERM_ATTR_INVERSE) != 0u) ^ c_cur;
                uint32_t cfg   = c_inv ? row[c].bg : row[c].fg;
                bool     cdim  = (row[c].attrs & SUMMA_TERM_ATTR_DIM) != 0u;
                bool     cbold = (row[c].attrs & SUMMA_TERM_ATTR_BOLD) != 0u;
                if (cfg != run_fg || cdim != run_dim || cbold != run_bold || row[c].cp == 0u ||
                    (ttf && row[c].cp >= 0x80u) ||
                    (c > start_c && (c_cur || (row[c].attrs & SUMMA_TERM_ATTR_UNDERLINE))))
                    break;
                span[slen++] = term_cp_to_ascii(row[c].cp);
                c++;
                if (row[c - 1u].cp == ' ' && (c < st->term.cols && (row[c].cp == ' ' || row[c].cp == 0u)))
                    break;
            }
            float fx = ox + (float)start_c * cell_w;
            if (ttf)
                km_draw_text_font_n(dl, font_id, span, slen, fx, ry, fcol);
            else
                km_draw_text_n(dl, span, slen, fx, ry + 2.0f, 1.5f, fcol);
        }
    }

    if (st->term.view_offset > 0u && rect.w > 120.0f) {
        char sbuf[32];
        snprintf(sbuf, sizeof(sbuf), "SCROLL -%u", st->term.view_offset);
        KmRect sr = {rect.x + rect.w - 104.0f, rect.y + 4.0f, 96.0f, 18.0f};
        km_draw_rect(dl, sr, km_color_rgba(44, 72, 114, 230));
        km_draw_rect_lines(dl, sr, 1.0f, km_color_rgb(96, 184, 255));
        if (ttf)
            km_draw_text_font(dl, font_id, sbuf, sr.x + 6.0f, sr.y + 2.0f, km_color_rgb(235, 245, 255));
        else
            km_draw_text(dl, sbuf, sr.x + 6.0f, sr.y + 5.0f, 1.0f, km_color_rgb(235, 245, 255));
    }

    st->restart_btn_rect = (KmRect){0};
    if (!st->alive && rect.h > 40.0f) {
        KmRect br = {rect.x + 8.0f, rect.y + rect.h - 28.0f, rect.w - 16.0f, 22.0f};
        km_draw_rect(dl, br, km_color_rgba(72, 28, 34, 235));
        km_draw_rect_lines(dl, br, 1.0f, km_color_rgb(220, 88, 96));
        st->restart_btn_rect = (KmRect){br.x + br.w - 76.0f, br.y + 2.0f, 72.0f, 18.0f};
        km_draw_rect(dl, st->restart_btn_rect, km_color_rgb(56, 98, 152));
        if (ttf) {
            km_draw_text_font(dl,
                              font_id,
                              "Shell exited - Press Enter to restart",
                              br.x + 8.0f,
                              br.y + 3.0f,
                              km_color_rgb(255, 220, 222));
            km_draw_text_font(dl,
                              font_id,
                              "Restart",
                              st->restart_btn_rect.x + 8.0f,
                              st->restart_btn_rect.y + 2.0f,
                              km_color_rgb(240, 248, 255));
        } else {
            km_draw_text(
                dl, "Shell exited - Enter to restart", br.x + 8.0f, br.y + 7.0f, 1.0f, km_color_rgb(255, 220, 222));
            km_draw_text(dl,
                         "Restart",
                         st->restart_btn_rect.x + 8.0f,
                         st->restart_btn_rect.y + 5.0f,
                         1.0f,
                         km_color_rgb(240, 248, 255));
        }
    }
    km_draw_pop_clip(dl);
    return true;
}

static bool term_serialize(const void* ptr, char** out_text, size_t* out_len) {
    const TerminalKernelState* st = ptr;
    return st && summa_terminal_to_dron_text(&st->term, true, out_text, out_len);
}

static bool term_deserialize(void* ptr, const char* text, char* err_buf, size_t err_cap) {
    TerminalKernelState* st = ptr;
    SummaTerminal        nt = {0};
    if (!st || !summa_terminal_from_dron_text(text, &nt, err_buf, err_cap))
        return false;
    summa_terminal_free(&st->term);
    st->term = nt;
    if (st->pty)
        summa_term_pty_resize(st->pty, st->term.cols, st->term.rows);
    return true;
}

static bool term_open_file(void* ptr, const char* path, char* err_buf, size_t err_cap) {
    TerminalKernelState* st = ptr;
    if (!st || !path)
        return false;
    FILE* f = fopen(path, "rb");
    if (!f) {
        snprintf(err_buf, err_cap, "cannot open %.200s", path);
        return false;
    }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0 || sz > 8L * 1024L * 1024L) {
        fclose(f);
        return false;
    }
    char* buf = malloc((size_t)sz + 1u);
    if (!buf) {
        fclose(f);
        return false;
    }
    size_t n = fread(buf, 1u, (size_t)sz, f);
    fclose(f);
    buf[n]  = '\0';
    bool ok = term_deserialize(st, buf, err_buf, err_cap);
    free(buf);
    if (ok)
        snprintf(st->file_path, sizeof(st->file_path), "%.511s", path);
    return ok;
}

static bool term_save_file(void* ptr, const char* path, char* err_buf, size_t err_cap) {
    TerminalKernelState* st     = ptr;
    const char*          target = (path && *path) ? path : st->file_path;
    char*                txt    = nullptr;
    size_t               len    = 0u;
    if (!term_serialize(st, &txt, &len)) {
        snprintf(err_buf, err_cap, "serialize failed");
        return false;
    }
    FILE* f = fopen(target, "wb");
    if (!f) {
        summa_terminal_free_ptr(txt);
        snprintf(err_buf, err_cap, "cannot write %.200s", target);
        return false;
    }
    fwrite(txt, 1u, len, f);
    fclose(f);
    summa_terminal_free_ptr(txt);
    snprintf(st->file_path, sizeof(st->file_path), "%.511s", target);
    return true;
}

static void term_tick_and_draw(void* ptr, KmPaneSurface* surf, float dt, const KmCancelToken* cancel) {
    (void)cancel;
    TerminalKernelState* st = ptr;
    if (!st || !surf)
        return;
    terminal_kernel_set_clipboard_snapshot(st, surf->clipboard_snapshot);
    KmFontId fid = term_pick_font(surf->fonts);
    terminal_kernel_pump_and_render(
        st, &surf->dl, surf->fonts, fid, surf->viewport, &surf->input, surf->pane_focused, dt);
    char* copied = terminal_kernel_take_clipboard_copy(st);
    if (copied) {
        km_pane_surface_set_clipboard(surf, copied);
        free(copied);
    }
    snprintf(surf->status_line,
             sizeof(surf->status_line),
             "terminal %ux%u | %s | %s",
             st->term.cols,
             st->term.rows,
             st->term.title,
             st->alive ? "PTY alive" : "exited (Enter/Restart)");
}

/* ── Scheme Library: (summa terminal kernel) ─────────────────────────────── */

static bool term_scm_send(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    TerminalKernelState* st = ud;
    if (!st || argc < 1u || argv[0].kind != KM_HOST_STRING) {
        snprintf(err, cap, "terminal-send! expects (string)");
        return false;
    }
    const char* s = argv[0].as.string ? argv[0].as.string : "";
    *out          = km_host_bool(terminal_kernel_send_bytes(st, s, strlen(s)));
    return true;
}

static bool term_scm_pump(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)cap;
    TerminalKernelState* st = ud;
    if (st)
        terminal_kernel_pump(st);
    *out = km_host_bool(st != nullptr);
    return true;
}

static bool term_scm_screen(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)cap;
    TerminalKernelState* st = ud;
    if (!st) {
        *out = km_host_string_dup("");
        return true;
    }
    terminal_kernel_pump(st);
    char* buf = malloc(16384u);
    if (!buf) {
        *out = km_host_string_dup("");
        return true;
    }
    terminal_kernel_read_screen_text(st, buf, 16384u);
    *out = km_host_string_take(buf);
    return true;
}

static bool term_scm_cols(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)cap;
    const TerminalKernelState* st = ud;
    *out                          = km_host_int(st ? (int64_t)st->term.cols : 0);
    return true;
}

static bool term_scm_rows(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)cap;
    const TerminalKernelState* st = ud;
    *out                          = km_host_int(st ? (int64_t)st->term.rows : 0);
    return true;
}

static bool term_scm_resize(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    TerminalKernelState* st = ud;
    if (!st || argc < 2u || argv[0].kind != KM_HOST_INT || argv[1].kind != KM_HOST_INT) {
        snprintf(err, cap, "terminal-resize! expects (cols rows)");
        return false;
    }
    *out = km_host_bool(terminal_kernel_resize(st, (uint32_t)argv[0].as.integer, (uint32_t)argv[1].as.integer));
    return true;
}

static bool term_scm_clear(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)cap;
    TerminalKernelState* st = ud;
    if (st)
        summa_terminal_clear(&st->term, false);
    *out = km_host_bool(st != nullptr);
    return true;
}

static bool term_scm_render(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    (void)err;
    (void)cap;
    TerminalKernelState* st = ud;
    if (!st || !st->host_engine) {
        *out = km_host_bool(false);
        return true;
    }
    float    x   = (argc > 0u && (argv[0].kind == KM_HOST_FLOAT || argv[0].kind == KM_HOST_INT))
                       ? (argv[0].kind == KM_HOST_FLOAT ? (float)argv[0].as.floating : (float)argv[0].as.integer)
                       : 0.0f;
    float    y   = (argc > 1u && (argv[1].kind == KM_HOST_FLOAT || argv[1].kind == KM_HOST_INT))
                       ? (argv[1].kind == KM_HOST_FLOAT ? (float)argv[1].as.floating : (float)argv[1].as.integer)
                       : 0.0f;
    float    w   = (argc > 2u && (argv[2].kind == KM_HOST_FLOAT || argv[2].kind == KM_HOST_INT))
                       ? (argv[2].kind == KM_HOST_FLOAT ? (float)argv[2].as.floating : (float)argv[2].as.integer)
                       : (float)st->host_engine->width;
    float    h   = (argc > 3u && (argv[3].kind == KM_HOST_FLOAT || argv[3].kind == KM_HOST_INT))
                       ? (argv[3].kind == KM_HOST_FLOAT ? (float)argv[3].as.floating : (float)argv[3].as.integer)
                       : (float)st->host_engine->height;
    KmFontId fid = term_pick_font(&st->host_engine->fonts);
    bool     ok  = terminal_kernel_pump_and_render(st,
                                                   &st->host_engine->draw,
                                                   &st->host_engine->fonts,
                                                   fid,
                                                   (KmRect){x, y, w, h},
                                                   &st->host_engine->input,
                                                   true,
                                                   1.0f / 60.0f);
    *out         = km_host_bool(ok);
    return true;
}

bool terminal_kernel_register_scheme(KmCartridge* cart, void* state_or_null, char* err_buf, size_t err_cap) {
    (void)err_buf;
    (void)err_cap;
    static const char* const LIB[3]    = {"summa", "terminal", "kernel"};
    const KmHostNativeEntry  entries[] = {
        {"terminal-send!", term_scm_send, state_or_null},
        {"terminal-pump!", term_scm_pump, state_or_null},
        {"terminal-screen-text", term_scm_screen, state_or_null},
        {"terminal-cols", term_scm_cols, state_or_null},
        {"terminal-rows", term_scm_rows, state_or_null},
        {"terminal-resize!", term_scm_resize, state_or_null},
        {"terminal-clear!", term_scm_clear, state_or_null},
        {"terminal-render!", term_scm_render, state_or_null},
    };
    return km_cartridge_register_library(cart, LIB, 3u, entries, sizeof(entries) / sizeof(entries[0]));
}

/* ── MCP Tools: terminal namespace ────────────────────────────────────────── */

static bool term_mcp_info(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    (void)args;
    TerminalKernelState* st = ud;
    terminal_kernel_pump(st);
    *is_err = false;
    snprintf(out,
             cap,
             "cols=%u rows=%u cursor=(%u,%u) title=%s alive=%s pid=%d",
             st->term.cols,
             st->term.rows,
             st->term.cursor_x,
             st->term.cursor_y,
             st->term.title,
             st->alive ? "true" : "false",
             summa_term_pty_pid(st->pty));
    return true;
}

static bool term_mcp_send_input(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    TerminalKernelState* st   = ud;
    const char*          text = km_mcp_arg_str(args, "text");
    if (!text) {
        *is_err = true;
        snprintf(out, cap, "requires 'text'");
        return true;
    }
    bool ok = terminal_kernel_send_bytes(st, text, strlen(text));
    terminal_kernel_pump(st);
    *is_err = !ok;
    snprintf(out, cap, ok ? "sent %zu bytes" : "send failed", strlen(text));
    return true;
}

static bool term_mcp_read_screen(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    (void)args;
    TerminalKernelState* st = ud;
    terminal_kernel_pump(st);
    terminal_kernel_read_screen_text(st, out, cap);
    *is_err = false;
    return true;
}

static bool term_mcp_resize(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    TerminalKernelState* st   = ud;
    int64_t              cols = 80, rows = 24;
    km_mcp_arg_i64(args, "cols", &cols);
    km_mcp_arg_i64(args, "rows", &rows);
    bool ok = terminal_kernel_resize(st, (uint32_t)cols, (uint32_t)rows);
    *is_err = !ok;
    snprintf(out, cap, ok ? "resized %ux%u" : "resize failed", st->term.cols, st->term.rows);
    return true;
}

static bool term_mcp_clear(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    (void)args;
    TerminalKernelState* st = ud;
    summa_terminal_clear(&st->term, false);
    *is_err = false;
    snprintf(out, cap, "cleared");
    return true;
}

static bool term_mcp_save_dron(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    TerminalKernelState* st       = ud;
    const char*          path     = km_mcp_arg_str(args, "path");
    char                 err[128] = {0};
    bool                 ok       = term_save_file(st, path, err, sizeof(err));
    *is_err                       = !ok;
    snprintf(out, cap, ok ? "saved %.255s" : "%s", ok ? st->file_path : err);
    return true;
}

void terminal_kernel_register_mcp(KmMcpServer* srv, void* state, const char* prefix) {
    if (!srv || !state)
        return;
    const char* pfx = (prefix && *prefix) ? prefix : "terminal";
    struct {
        const char* sub;
        const char* desc;
        const char* schema;
        KmMcpToolFn fn;
    } const TOOLS[] = {
        {"info",
         "Inspect terminal dimensions, cursor, title, and PTY status.",
         "{\"type\":\"object\"}",
         term_mcp_info},
        {"send_input",
         "Write text or escape sequences into terminal PTY.",
         "{\"type\":\"object\",\"properties\":{\"text\":{\"type\":\"string\"}}}",
         term_mcp_send_input},
        {"read_screen",
         "Pump PTY output and return visible terminal grid text.",
         "{\"type\":\"object\"}",
         term_mcp_read_screen},
        {"resize",
         "Resize terminal grid and PTY winsize.",
         "{\"type\":\"object\",\"properties\":{\"cols\":{\"type\":\"integer\"},\"rows\":{\"type\":\"integer\"}}}",
         term_mcp_resize},
        {"clear", "Clear visible terminal screen.", "{\"type\":\"object\"}", term_mcp_clear},
        {"save_dron",
         "Save terminal session snapshot as .term.dron.",
         "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"}}}",
         term_mcp_save_dron},
    };
    for (size_t i = 0; i < sizeof(TOOLS) / sizeof(TOOLS[0]); ++i) {
        char name[64];
        snprintf(name, sizeof(name), "%.20s/%.40s", pfx, TOOLS[i].sub);
        km_mcp_register_tool(srv, name, TOOLS[i].desc, TOOLS[i].schema, TOOLS[i].fn, state);
    }
}

static const KmAppKernelVTable TERMINAL_VTABLE = {
    .name             = "terminal",
    .display_name     = "Terminal",
    .extension        = ".term.dron",
    .thread_policy    = KM_KERNEL_THREAD_PARALLEL,
    .create           = term_create,
    .destroy          = term_destroy,
    .open_file        = term_open_file,
    .save_file        = term_save_file,
    .serialize_dron   = term_serialize,
    .deserialize_dron = term_deserialize,
    .tick_and_draw    = term_tick_and_draw,
    .on_asset_event   = nullptr,
    .register_mcp     = terminal_kernel_register_mcp,
    .register_scheme  = terminal_kernel_register_scheme,
};

const KmAppKernelVTable* terminal_kernel_vtable(void) {
    return &TERMINAL_VTABLE;
}
