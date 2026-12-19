#ifndef SUMMA_TERMINAL_H
#define SUMMA_TERMINAL_H

/*
 * summa/terminal/terminal.h — zero-dep C23 VT100/ANSI/xterm cell grid, scrollback, UTF-8, TrueColor & DRON.
 * No external dependencies. C23.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <summa/dron/dron.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ── Types ────────────────────────────────────────────────────────────────── */

enum {
    SUMMA_TERM_ATTR_BOLD      = 1u << 0u,
    SUMMA_TERM_ATTR_DIM       = 1u << 1u,
    SUMMA_TERM_ATTR_ITALIC    = 1u << 2u,
    SUMMA_TERM_ATTR_UNDERLINE = 1u << 3u,
    SUMMA_TERM_ATTR_INVERSE   = 1u << 4u,
    SUMMA_TERM_SCROLLBACK_MAX = 1000u,
};

typedef enum {
    SUMMA_TERM_KEY_NONE   = 0,
    SUMMA_TERM_KEY_UP     = 1,
    SUMMA_TERM_KEY_DOWN   = 2,
    SUMMA_TERM_KEY_LEFT   = 3,
    SUMMA_TERM_KEY_RIGHT  = 4,
    SUMMA_TERM_KEY_HOME   = 5,
    SUMMA_TERM_KEY_END    = 6,
    SUMMA_TERM_KEY_PGUP   = 7,
    SUMMA_TERM_KEY_PGDN   = 8,
    SUMMA_TERM_KEY_INSERT = 9,
    SUMMA_TERM_KEY_DELETE = 10,
    SUMMA_TERM_KEY_TAB    = 11,
    SUMMA_TERM_KEY_ENTER  = 12,
    SUMMA_TERM_KEY_BACK   = 13,
    SUMMA_TERM_KEY_ESC    = 14,
} SummaTermKeyKind;

typedef enum {
    SUMMA_TERM_PARSE_NORMAL  = 0,
    SUMMA_TERM_PARSE_ESC     = 1,
    SUMMA_TERM_PARSE_CSI     = 2,
    SUMMA_TERM_PARSE_OSC     = 3,
    SUMMA_TERM_PARSE_CHARSET = 4,
    SUMMA_TERM_PARSE_STRING  = 5,
} SummaTermParseState;

typedef struct {
    uint32_t cp;
    uint32_t fg;
    uint32_t bg;
    uint16_t attrs;
} SummaTermCell;

typedef struct {
    uint32_t cols;
    uint32_t rows;

    SummaTermCell* main_cells;
    SummaTermCell* alt_cells;
    bool           using_alt;

    SummaTermCell* scrollback; /* ring of up to SUMMA_TERM_SCROLLBACK_MAX * cols */
    uint32_t       scrollback_cap;
    uint32_t       scrollback_count;
    uint32_t       scrollback_head;
    uint32_t       view_offset; /* 0 = live bottom */

    uint32_t cursor_x;
    uint32_t cursor_y;
    uint32_t saved_cx;
    uint32_t saved_cy;
    uint32_t alt_saved_cx;
    uint32_t alt_saved_cy;
    bool     cursor_visible;
    bool     app_cursor_keys;
    bool     bracketed_paste;
    bool     wrap_pending;

    uint32_t scroll_top;
    uint32_t scroll_bottom;

    uint32_t default_fg;
    uint32_t default_bg;
    uint32_t cur_fg;
    uint32_t cur_bg;
    uint16_t cur_attrs;

    uint32_t utf8_cp;
    uint8_t  utf8_rem;

    SummaTermParseState parse_state;
    int                 csi_params[16];
    int                 csi_cur;
    bool                csi_has_digits;
    size_t              csi_n;
    bool                csi_priv;
    char                osc_buf[256];
    size_t              osc_len;
    bool                osc_saw_esc;

    char     title[128];
    char     reply_buf[256];
    size_t   reply_len;
    uint64_t dirty_seq;
} SummaTerminal;

inline static uint32_t summa_term_rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    return (uint32_t)r | ((uint32_t)g << 8u) | ((uint32_t)b << 16u) | ((uint32_t)a << 24u);
}

/* ── API ──────────────────────────────────────────────────────────────────── */

bool summa_terminal_init(SummaTerminal* t, uint32_t cols, uint32_t rows);
void summa_terminal_free(SummaTerminal* t);
void summa_terminal_free_ptr(void* p);
bool summa_terminal_resize(SummaTerminal* t, uint32_t cols, uint32_t rows);
void summa_terminal_clear(SummaTerminal* t, bool clear_scrollback);

void   summa_terminal_feed(SummaTerminal* t, const char* bytes, size_t len);
size_t summa_terminal_consume_reply(SummaTerminal* t, char* out, size_t cap);
void   summa_terminal_scroll_view(SummaTerminal* t, int delta_lines);

const SummaTermCell* summa_terminal_visible_row(const SummaTerminal* t, uint32_t vis_row);
size_t               summa_terminal_copy_screen_text(const SummaTerminal* t, char* out, size_t cap);
size_t summa_terminal_encode_special_key(SummaTermKeyKind key, bool ctrl, bool alt, bool shift, char* out, size_t cap);

bool summa_terminal_to_dron_text(const SummaTerminal* t, bool pretty, char** out_text, size_t* out_len);
bool summa_terminal_from_dron_text(const char* text, SummaTerminal* out_t, char* err_buf, size_t err_cap);

#ifdef __cplusplus
}
#endif

#endif /* SUMMA_TERMINAL_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_TERMINAL_IMPLEMENTATION
#ifndef SUMMA_TERMINAL_IMPLEMENTATION_ONCE
#define SUMMA_TERMINAL_IMPLEMENTATION_ONCE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t summa_term__ansi16(uint32_t idx) {
    static const uint32_t PAL[16] = {
        0xFF1A1B26u,
        0xFF6877F7u,
        0xFF7AF79Eu,
        0xFF68CFE0u,
        0xFFF7A27Au,
        0xFFF77ABB,
        0xFFF5DC7Du,
        0xFFD5D6C0u,
        0xFF6E5956u,
        0xFF8989FFu,
        0xFF8EFFB9u,
        0xFF8CE6FFu,
        0xFFFFBA99u,
        0xFFFF9AD5u,
        0xFFFFEA9Eu,
        0xFFFFFFFFu,
    };
    (void)PAL;
    static const uint8_t RGB16[16][3] = {
        {24, 26, 36},
        {224, 82, 92},
        {110, 212, 124},
        {228, 192, 96},
        {102, 162, 242},
        {198, 120, 221},
        {86, 198, 208},
        {210, 216, 224},
        {96, 106, 124},
        {248, 118, 128},
        {140, 238, 156},
        {248, 220, 128},
        {138, 192, 255},
        {224, 152, 245},
        {128, 228, 236},
        {245, 248, 252},
    };
    uint32_t i = idx & 15u;
    return summa_term_rgba(RGB16[i][0], RGB16[i][1], RGB16[i][2], 255u);
}

static uint32_t summa_term__xterm256(uint32_t n) {
    if (n < 16u)
        return summa_term__ansi16(n);
    if (n < 232u) {
        uint32_t v  = n - 16u;
        uint32_t b  = v % 6u;
        uint32_t g  = (v / 6u) % 6u;
        uint32_t r  = v / 36u;
        uint8_t  r8 = r ? (uint8_t)(r * 40u + 55u) : 0u;
        uint8_t  g8 = g ? (uint8_t)(g * 40u + 55u) : 0u;
        uint8_t  b8 = b ? (uint8_t)(b * 40u + 55u) : 0u;
        return summa_term_rgba(r8, g8, b8, 255u);
    }
    uint8_t gray = (uint8_t)(8u + (n - 232u) * 10u);
    return summa_term_rgba(gray, gray, gray, 255u);
}

static SummaTermCell summa_term__blank_cell(const SummaTerminal* t) {
    return (SummaTermCell){.cp = ' ', .fg = t->cur_fg, .bg = t->cur_bg, .attrs = 0u};
}

static SummaTermCell* summa_term__active_grid(SummaTerminal* t) {
    return t->using_alt ? t->alt_cells : t->main_cells;
}

static const SummaTermCell* summa_term__active_grid_c(const SummaTerminal* t) {
    return t->using_alt ? t->alt_cells : t->main_cells;
}

static void summa_term__fill_cells(SummaTermCell* dst, size_t count, SummaTermCell fill) {
    for (size_t i = 0; i < count; ++i)
        dst[i] = fill;
}

bool summa_terminal_init(SummaTerminal* t, uint32_t cols, uint32_t rows) {
    if (!t || cols == 0u || rows == 0u || cols > 512u || rows > 256u)
        return false;
    memset(t, 0, sizeof(*t));
    t->cols           = cols;
    t->rows           = rows;
    t->default_fg     = summa_term_rgba(220u, 226, 236u, 255u);
    t->default_bg     = summa_term_rgba(18u, 21u, 28u, 255u);
    t->cur_fg         = t->default_fg;
    t->cur_bg         = t->default_bg;
    t->cursor_visible = true;
    t->scroll_top     = 0u;
    t->scroll_bottom  = rows - 1u;
    t->scrollback_cap = SUMMA_TERM_SCROLLBACK_MAX;
    snprintf(t->title, sizeof(t->title), "summa terminal");

    size_t n      = (size_t)cols * (size_t)rows;
    t->main_cells = malloc(n * sizeof(SummaTermCell));
    t->alt_cells  = malloc(n * sizeof(SummaTermCell));
    t->scrollback = malloc((size_t)t->scrollback_cap * cols * sizeof(SummaTermCell));
    if (!t->main_cells || !t->alt_cells || !t->scrollback) {
        summa_terminal_free(t);
        return false;
    }
    SummaTermCell blk = summa_term__blank_cell(t);
    summa_term__fill_cells(t->main_cells, n, blk);
    summa_term__fill_cells(t->alt_cells, n, blk);
    summa_term__fill_cells(t->scrollback, (size_t)t->scrollback_cap * cols, blk);
    t->dirty_seq = 1u;
    return true;
}

void summa_terminal_free(SummaTerminal* t) {
    if (!t)
        return;
    free(t->main_cells);
    free(t->alt_cells);
    free(t->scrollback);
    memset(t, 0, sizeof(*t));
}

void summa_terminal_free_ptr(void* p) {
    free(p);
}

bool summa_terminal_resize(SummaTerminal* t, uint32_t new_cols, uint32_t new_rows) {
    if (!t || new_cols == 0u || new_rows == 0u || new_cols > 512u || new_rows > 256u)
        return false;
    if (new_cols == t->cols && new_rows == t->rows)
        return true;

    size_t         nn = (size_t)new_cols * (size_t)new_rows;
    SummaTermCell* nm = malloc(nn * sizeof(SummaTermCell));
    SummaTermCell* na = malloc(nn * sizeof(SummaTermCell));
    SummaTermCell* ns = malloc((size_t)t->scrollback_cap * new_cols * sizeof(SummaTermCell));
    if (!nm || !na || !ns) {
        free(nm);
        free(na);
        free(ns);
        return false;
    }
    SummaTermCell blk = summa_term__blank_cell(t);
    summa_term__fill_cells(nm, nn, blk);
    summa_term__fill_cells(na, nn, blk);
    summa_term__fill_cells(ns, (size_t)t->scrollback_cap * new_cols, blk);

    uint32_t cc       = new_cols < t->cols ? new_cols : t->cols;
    uint32_t ns_head  = 0u;
    uint32_t ns_count = 0u;
    if (t->scrollback && t->scrollback_cap > 0u && t->scrollback_count > 0u) {
        uint32_t oldest = (t->scrollback_head + t->scrollback_cap - t->scrollback_count) % t->scrollback_cap;
        for (uint32_t s = 0u; s < t->scrollback_count; ++s) {
            uint32_t             src_idx = (oldest + s) % t->scrollback_cap;
            const SummaTermCell* src_row = t->scrollback + (size_t)src_idx * t->cols;
            SummaTermCell*       dst_row = ns + (size_t)ns_head * new_cols;
            memcpy(dst_row, src_row, (size_t)cc * sizeof(SummaTermCell));
            ns_head = (ns_head + 1u) % t->scrollback_cap;
            if (ns_count < t->scrollback_cap)
                ns_count++;
        }
    }

    uint32_t push_cnt = 0u;
    if (!t->using_alt && new_rows < t->rows && t->cursor_y >= new_rows) {
        push_cnt = t->cursor_y - (new_rows - 1u);
        if (push_cnt > t->rows - new_rows)
            push_cnt = t->rows - new_rows;
        for (uint32_t r = 0u; r < push_cnt && t->scrollback_cap > 0u; ++r) {
            const SummaTermCell* src_row = t->main_cells + (size_t)r * t->cols;
            SummaTermCell*       dst_row = ns + (size_t)ns_head * new_cols;
            summa_term__fill_cells(dst_row, new_cols, blk);
            memcpy(dst_row, src_row, (size_t)cc * sizeof(SummaTermCell));
            ns_head = (ns_head + 1u) % t->scrollback_cap;
            if (ns_count < t->scrollback_cap)
                ns_count++;
        }
    }

    uint32_t avail_main = t->rows - push_cnt;
    uint32_t copy_main  = new_rows < avail_main ? new_rows : avail_main;
    for (uint32_t r = 0u; r < copy_main; ++r) {
        memcpy(nm + (size_t)r * new_cols,
               t->main_cells + (size_t)(push_cnt + r) * t->cols,
               (size_t)cc * sizeof(SummaTermCell));
    }
    uint32_t copy_alt = new_rows < t->rows ? new_rows : t->rows;
    for (uint32_t r = 0u; r < copy_alt; ++r) {
        memcpy(na + (size_t)r * new_cols, t->alt_cells + (size_t)r * t->cols, (size_t)cc * sizeof(SummaTermCell));
    }

    free(t->main_cells);
    free(t->alt_cells);
    free(t->scrollback);
    t->main_cells       = nm;
    t->alt_cells        = na;
    t->scrollback       = ns;
    t->cols             = new_cols;
    t->rows             = new_rows;
    t->scroll_top       = 0u;
    t->scroll_bottom    = new_rows - 1u;
    t->scrollback_count = ns_count;
    t->scrollback_head  = ns_head;
    if (t->view_offset > t->scrollback_count)
        t->view_offset = t->scrollback_count;
    if (!t->using_alt && t->cursor_y >= push_cnt)
        t->cursor_y -= push_cnt;
    if (t->cursor_x >= new_cols)
        t->cursor_x = new_cols - 1u;
    if (t->cursor_y >= new_rows)
        t->cursor_y = new_rows - 1u;
    t->wrap_pending = false;
    t->dirty_seq++;
    return true;
}

void summa_terminal_clear(SummaTerminal* t, bool clear_scrollback) {
    if (!t)
        return;
    SummaTermCell blk = summa_term__blank_cell(t);
    summa_term__fill_cells(summa_term__active_grid(t), (size_t)t->cols * t->rows, blk);
    t->cursor_x     = 0u;
    t->cursor_y     = 0u;
    t->wrap_pending = false;
    if (clear_scrollback) {
        t->scrollback_count = 0u;
        t->scrollback_head  = 0u;
        t->view_offset      = 0u;
    }
    t->dirty_seq++;
}

static void summa_term__push_scrollback_row(SummaTerminal* t, const SummaTermCell* row) {
    if (!t->scrollback || t->scrollback_cap == 0u)
        return;
    uint32_t slot = t->scrollback_head;
    memcpy(t->scrollback + (size_t)slot * t->cols, row, (size_t)t->cols * sizeof(SummaTermCell));
    t->scrollback_head = (t->scrollback_head + 1u) % t->scrollback_cap;
    if (t->scrollback_count < t->scrollback_cap)
        t->scrollback_count++;
}

static void summa_term__scroll_up(SummaTerminal* t, uint32_t top, uint32_t bottom, uint32_t n_lines) {
    if (top >= bottom || bottom >= t->rows || n_lines == 0u)
        return;
    SummaTermCell* g = summa_term__active_grid(t);
    if (n_lines > (bottom - top + 1u))
        n_lines = bottom - top + 1u;
    for (uint32_t i = 0; i < n_lines; ++i) {
        if (!t->using_alt && top == 0u)
            summa_term__push_scrollback_row(t, g + (size_t)i * t->cols);
    }
    uint32_t move_rows = (bottom - top + 1u) - n_lines;
    if (move_rows > 0u) {
        memmove(g + (size_t)top * t->cols,
                g + (size_t)(top + n_lines) * t->cols,
                (size_t)move_rows * t->cols * sizeof(SummaTermCell));
    }
    SummaTermCell blk = summa_term__blank_cell(t);
    summa_term__fill_cells(g + (size_t)(top + move_rows) * t->cols, (size_t)n_lines * t->cols, blk);
}

static void summa_term__scroll_down(SummaTerminal* t, uint32_t top, uint32_t bottom, uint32_t n_lines) {
    if (top >= bottom || bottom >= t->rows || n_lines == 0u)
        return;
    SummaTermCell* g = summa_term__active_grid(t);
    if (n_lines > (bottom - top + 1u))
        n_lines = bottom - top + 1u;
    uint32_t move_rows = (bottom - top + 1u) - n_lines;
    if (move_rows > 0u) {
        memmove(g + (size_t)(top + n_lines) * t->cols,
                g + (size_t)top * t->cols,
                (size_t)move_rows * t->cols * sizeof(SummaTermCell));
    }
    SummaTermCell blk = summa_term__blank_cell(t);
    summa_term__fill_cells(g + (size_t)top * t->cols, (size_t)n_lines * t->cols, blk);
}

static void summa_term__linefeed(SummaTerminal* t) {
    t->wrap_pending = false;
    if (t->cursor_y == t->scroll_bottom)
        summa_term__scroll_up(t, t->scroll_top, t->scroll_bottom, 1u);
    else if (t->cursor_y + 1u < t->rows)
        t->cursor_y++;
}

static bool summa_term__is_zero_width(uint32_t cp) {
    return (cp >= 0x0300u && cp <= 0x036Fu) || (cp >= 0x1AB0u && cp <= 0x1AFFu) || (cp >= 0x1DC0u && cp <= 0x1DFFu) ||
           (cp >= 0x200Bu && cp <= 0x200Fu) || (cp >= 0x20D0u && cp <= 0x20FFu) || (cp >= 0xFE00u && cp <= 0xFE0Fu) ||
           (cp >= 0xFE20u && cp <= 0xFE2Fu) || cp == 0xFEFFu || (cp >= 0xE0100u && cp <= 0xE01EFu);
}

static void summa_term__put_cp(SummaTerminal* t, uint32_t cp) {
    if (summa_term__is_zero_width(cp))
        return;
    if (t->wrap_pending) {
        t->cursor_x = 0u;
        summa_term__linefeed(t);
    }
    SummaTermCell* g                               = summa_term__active_grid(t);
    g[(size_t)t->cursor_y * t->cols + t->cursor_x] = (SummaTermCell){
        .cp    = cp,
        .fg    = t->cur_fg,
        .bg    = t->cur_bg,
        .attrs = t->cur_attrs,
    };
    if (t->cursor_x + 1u < t->cols) {
        t->cursor_x++;
    } else {
        t->wrap_pending = true;
    }
}

static void summa_term__apply_sgr(SummaTerminal* t) {
    if (t->csi_n == 0u) {
        t->cur_fg    = t->default_fg;
        t->cur_bg    = t->default_bg;
        t->cur_attrs = 0u;
        return;
    }
    for (size_t i = 0; i < t->csi_n; ++i) {
        int p = t->csi_params[i];
        if (p == 0) {
            t->cur_fg    = t->default_fg;
            t->cur_bg    = t->default_bg;
            t->cur_attrs = 0u;
        } else if (p == 1) {
            t->cur_attrs |= SUMMA_TERM_ATTR_BOLD;
        } else if (p == 2) {
            t->cur_attrs |= SUMMA_TERM_ATTR_DIM;
        } else if (p == 3) {
            t->cur_attrs |= SUMMA_TERM_ATTR_ITALIC;
        } else if (p == 4) {
            t->cur_attrs |= SUMMA_TERM_ATTR_UNDERLINE;
        } else if (p == 7) {
            t->cur_attrs |= SUMMA_TERM_ATTR_INVERSE;
        } else if (p == 22) {
            t->cur_attrs &= (uint16_t)~(SUMMA_TERM_ATTR_BOLD | SUMMA_TERM_ATTR_DIM);
        } else if (p == 23) {
            t->cur_attrs &= (uint16_t)~SUMMA_TERM_ATTR_ITALIC;
        } else if (p == 24) {
            t->cur_attrs &= (uint16_t)~SUMMA_TERM_ATTR_UNDERLINE;
        } else if (p == 27) {
            t->cur_attrs &= (uint16_t)~SUMMA_TERM_ATTR_INVERSE;
        } else if (p >= 30 && p <= 37) {
            t->cur_fg = summa_term__ansi16((uint32_t)(p - 30));
        } else if (p == 39) {
            t->cur_fg = t->default_fg;
        } else if (p >= 40 && p <= 47) {
            t->cur_bg = summa_term__ansi16((uint32_t)(p - 40));
        } else if (p == 49) {
            t->cur_bg = t->default_bg;
        } else if (p >= 90 && p <= 97) {
            t->cur_fg = summa_term__ansi16((uint32_t)(p - 90 + 8));
        } else if (p >= 100 && p <= 107) {
            t->cur_bg = summa_term__ansi16((uint32_t)(p - 100 + 8));
        } else if (p == 38 || p == 48) {
            bool fg = (p == 38);
            if (i + 2u < t->csi_n && t->csi_params[i + 1u] == 5) {
                uint32_t col = summa_term__xterm256((uint32_t)(t->csi_params[i + 2u] & 255));
                if (fg)
                    t->cur_fg = col;
                else
                    t->cur_bg = col;
                i += 2u;
            } else if (i + 4u < t->csi_n && t->csi_params[i + 1u] == 2) {
                uint8_t  r   = (uint8_t)(t->csi_params[i + 2u] & 255);
                uint8_t  g   = (uint8_t)(t->csi_params[i + 3u] & 255);
                uint8_t  b   = (uint8_t)(t->csi_params[i + 4u] & 255);
                uint32_t col = summa_term_rgba(r, g, b, 255u);
                if (fg)
                    t->cur_fg = col;
                else
                    t->cur_bg = col;
                i += 4u;
            }
        }
    }
}

static int summa_term__p(const SummaTerminal* t, size_t idx, int def) {
    return (idx < t->csi_n && t->csi_params[idx] > 0) ? t->csi_params[idx] : def;
}

static void summa_term__dispatch_csi(SummaTerminal* t, char ch) {
    SummaTermCell* g   = summa_term__active_grid(t);
    SummaTermCell  blk = summa_term__blank_cell(t);
    switch (ch) {
    case 'A': {
        int n           = summa_term__p(t, 0u, 1);
        t->cursor_y     = t->cursor_y > (uint32_t)n ? t->cursor_y - (uint32_t)n : 0u;
        t->wrap_pending = false;
        break;
    }
    case 'B':
    case 'e': {
        int n = summa_term__p(t, 0u, 1);
        t->cursor_y += (uint32_t)n;
        if (t->cursor_y >= t->rows)
            t->cursor_y = t->rows - 1u;
        t->wrap_pending = false;
        break;
    }
    case 'C':
    case 'a': {
        int n = summa_term__p(t, 0u, 1);
        t->cursor_x += (uint32_t)n;
        if (t->cursor_x >= t->cols)
            t->cursor_x = t->cols - 1u;
        t->wrap_pending = false;
        break;
    }
    case 'D': {
        int n           = summa_term__p(t, 0u, 1);
        t->cursor_x     = t->cursor_x > (uint32_t)n ? t->cursor_x - (uint32_t)n : 0u;
        t->wrap_pending = false;
        break;
    }
    case 'E': {
        int n       = summa_term__p(t, 0u, 1);
        t->cursor_x = 0u;
        t->cursor_y += (uint32_t)n;
        if (t->cursor_y >= t->rows)
            t->cursor_y = t->rows - 1u;
        t->wrap_pending = false;
        break;
    }
    case 'F': {
        int n           = summa_term__p(t, 0u, 1);
        t->cursor_x     = 0u;
        t->cursor_y     = t->cursor_y > (uint32_t)n ? t->cursor_y - (uint32_t)n : 0u;
        t->wrap_pending = false;
        break;
    }
    case 'G':
    case '`': {
        uint32_t c = (uint32_t)summa_term__p(t, 0u, 1) - 1u;
        if (c >= t->cols)
            c = t->cols - 1u;
        t->cursor_x     = c;
        t->wrap_pending = false;
        break;
    }
    case 'd': {
        uint32_t r = (uint32_t)summa_term__p(t, 0u, 1) - 1u;
        if (r >= t->rows)
            r = t->rows - 1u;
        t->cursor_y     = r;
        t->wrap_pending = false;
        break;
    }
    case 'H':
    case 'f': {
        uint32_t r = (uint32_t)summa_term__p(t, 0u, 1) - 1u;
        uint32_t c = (uint32_t)summa_term__p(t, 1u, 1) - 1u;
        if (r >= t->rows)
            r = t->rows - 1u;
        if (c >= t->cols)
            c = t->cols - 1u;
        t->cursor_y     = r;
        t->cursor_x     = c;
        t->wrap_pending = false;
        break;
    }
    case 'J': {
        int mode = t->csi_n ? t->csi_params[0] : 0;
        if (mode == 2 || mode == 3) {
            summa_term__fill_cells(g, (size_t)t->cols * t->rows, blk);
        } else if (mode == 0) {
            size_t start = (size_t)t->cursor_y * t->cols + t->cursor_x;
            size_t total = (size_t)t->cols * t->rows;
            if (start < total)
                summa_term__fill_cells(g + start, total - start, blk);
        } else if (mode == 1) {
            size_t end = (size_t)t->cursor_y * t->cols + t->cursor_x + 1u;
            if (end <= (size_t)t->cols * t->rows)
                summa_term__fill_cells(g, end, blk);
        }
        break;
    }
    case 'K': {
        int            mode = t->csi_n ? t->csi_params[0] : 0;
        SummaTermCell* row  = g + (size_t)t->cursor_y * t->cols;
        if (mode == 2) {
            summa_term__fill_cells(row, t->cols, blk);
        } else if (mode == 0) {
            summa_term__fill_cells(row + t->cursor_x, t->cols - t->cursor_x, blk);
        } else if (mode == 1) {
            summa_term__fill_cells(row, t->cursor_x + 1u, blk);
        }
        break;
    }
    case 'L': {
        uint32_t n = (uint32_t)summa_term__p(t, 0u, 1);
        summa_term__scroll_down(t, t->cursor_y, t->scroll_bottom, n);
        break;
    }
    case 'M': {
        uint32_t n = (uint32_t)summa_term__p(t, 0u, 1);
        summa_term__scroll_up(t, t->cursor_y, t->scroll_bottom, n);
        break;
    }
    case 'P': {
        uint32_t       n   = (uint32_t)summa_term__p(t, 0u, 1);
        SummaTermCell* row = g + (size_t)t->cursor_y * t->cols;
        if (n > t->cols - t->cursor_x)
            n = t->cols - t->cursor_x;
        memmove(row + t->cursor_x, row + t->cursor_x + n, (size_t)(t->cols - t->cursor_x - n) * sizeof(SummaTermCell));
        summa_term__fill_cells(row + t->cols - n, n, blk);
        break;
    }
    case '@': {
        uint32_t       n   = (uint32_t)summa_term__p(t, 0u, 1);
        SummaTermCell* row = g + (size_t)t->cursor_y * t->cols;
        if (n > t->cols - t->cursor_x)
            n = t->cols - t->cursor_x;
        memmove(row + t->cursor_x + n, row + t->cursor_x, (size_t)(t->cols - t->cursor_x - n) * sizeof(SummaTermCell));
        summa_term__fill_cells(row + t->cursor_x, n, blk);
        break;
    }
    case 'S':
        summa_term__scroll_up(t, t->scroll_top, t->scroll_bottom, (uint32_t)summa_term__p(t, 0u, 1));
        break;
    case 'T':
        summa_term__scroll_down(t, t->scroll_top, t->scroll_bottom, (uint32_t)summa_term__p(t, 0u, 1));
        break;
    case 'X': {
        uint32_t       n   = (uint32_t)summa_term__p(t, 0u, 1);
        SummaTermCell* row = g + (size_t)t->cursor_y * t->cols;
        if (n > t->cols - t->cursor_x)
            n = t->cols - t->cursor_x;
        summa_term__fill_cells(row + t->cursor_x, n, blk);
        break;
    }
    case 'm':
        summa_term__apply_sgr(t);
        break;
    case 'r': {
        uint32_t top = (uint32_t)summa_term__p(t, 0u, 1) - 1u;
        uint32_t bot = (t->csi_n >= 2u && t->csi_params[1] > 0) ? (uint32_t)(t->csi_params[1] - 1) : (t->rows - 1u);
        if (top < bot && bot < t->rows) {
            t->scroll_top    = top;
            t->scroll_bottom = bot;
            t->cursor_x      = 0u;
            t->cursor_y      = 0u;
        }
        break;
    }
    case 's':
        t->saved_cx = t->cursor_x;
        t->saved_cy = t->cursor_y;
        break;
    case 'u':
        t->cursor_x = t->saved_cx < t->cols ? t->saved_cx : (t->cols - 1u);
        t->cursor_y = t->saved_cy < t->rows ? t->saved_cy : (t->rows - 1u);
        break;
    case 'n': {
        int  p        = t->csi_n ? t->csi_params[0] : 0;
        char rbuf[64] = {0};
        if (p == 6)
            snprintf(rbuf, sizeof(rbuf), "\x1b[%u;%uR", t->cursor_y + 1u, t->cursor_x + 1u);
        else if (p == 5)
            snprintf(rbuf, sizeof(rbuf), "\x1b[0n");
        size_t rl = strlen(rbuf);
        if (rl && t->reply_len + rl < sizeof(t->reply_buf)) {
            memcpy(t->reply_buf + t->reply_len, rbuf, rl);
            t->reply_len += rl;
        }
        break;
    }
    case 'h':
    case 'l': {
        bool set = (ch == 'h');
        if (t->csi_priv) {
            for (size_t i = 0; i < t->csi_n; ++i) {
                int p = t->csi_params[i];
                if (p == 1) {
                    t->app_cursor_keys = set;
                } else if (p == 25) {
                    t->cursor_visible = set;
                } else if (p == 2004) {
                    t->bracketed_paste = set;
                } else if (p == 1049 || p == 1047 || p == 47) {
                    if (set && !t->using_alt) {
                        if (p == 1049) {
                            t->alt_saved_cx = t->cursor_x;
                            t->alt_saved_cy = t->cursor_y;
                        }
                        t->using_alt = true;
                        summa_term__fill_cells(t->alt_cells, (size_t)t->cols * t->rows, blk);
                    } else if (!set && t->using_alt) {
                        t->using_alt = false;
                        if (p == 1049) {
                            t->cursor_x = t->alt_saved_cx < t->cols ? t->alt_saved_cx : (t->cols - 1u);
                            t->cursor_y = t->alt_saved_cy < t->rows ? t->alt_saved_cy : (t->rows - 1u);
                        }
                    }
                    t->view_offset = 0u;
                }
            }
        }
        break;
    }
    default:
        break;
    }
}

static void summa_term__finish_osc(SummaTerminal* t) {
    t->osc_buf[t->osc_len < sizeof(t->osc_buf) ? t->osc_len : sizeof(t->osc_buf) - 1u] = '\0';
    if ((t->osc_buf[0] == '0' || t->osc_buf[0] == '2') && t->osc_buf[1] == ';')
        snprintf(t->title, sizeof(t->title), "%.127s", t->osc_buf + 2);
    t->osc_len     = 0u;
    t->osc_saw_esc = false;
    t->parse_state = SUMMA_TERM_PARSE_NORMAL;
}

void summa_terminal_feed(SummaTerminal* t, const char* bytes, size_t len) {
    if (!t || !bytes || len == 0u || !t->main_cells)
        return;
    for (size_t i = 0; i < len; ++i) {
        unsigned char c = (unsigned char)bytes[i];
        if (t->parse_state == SUMMA_TERM_PARSE_OSC) {
            if (c == 0x07u) {
                summa_term__finish_osc(t);
            } else if (t->osc_saw_esc && c == '\\') {
                if (t->osc_len > 0u)
                    t->osc_len--;
                summa_term__finish_osc(t);
            } else {
                t->osc_saw_esc = (c == 0x1Bu);
                if (t->osc_len + 1u < sizeof(t->osc_buf))
                    t->osc_buf[t->osc_len++] = (char)c;
            }
            continue;
        }
        if (t->parse_state == SUMMA_TERM_PARSE_STRING) {
            if (c == 0x07u || c == 0x9Cu || (t->osc_saw_esc && c == '\\')) {
                t->osc_saw_esc = false;
                t->parse_state = SUMMA_TERM_PARSE_NORMAL;
            } else {
                t->osc_saw_esc = (c == 0x1Bu);
            }
            continue;
        }
        if (t->parse_state == SUMMA_TERM_PARSE_CHARSET) {
            t->parse_state = SUMMA_TERM_PARSE_NORMAL;
            continue;
        }
        if (t->parse_state == SUMMA_TERM_PARSE_ESC) {
            if (c == '[') {
                t->parse_state    = SUMMA_TERM_PARSE_CSI;
                t->csi_n          = 0u;
                t->csi_cur        = 0;
                t->csi_has_digits = false;
                t->csi_priv       = false;
                memset(t->csi_params, 0, sizeof(t->csi_params));
            } else if (c == ']') {
                t->parse_state = SUMMA_TERM_PARSE_OSC;
                t->osc_len     = 0u;
                t->osc_saw_esc = false;
            } else if (c == 'P' || c == '_' || c == '^' || c == 'X') {
                t->parse_state = SUMMA_TERM_PARSE_STRING;
                t->osc_saw_esc = false;
            } else if (c == '(' || c == ')' || c == '*' || c == '+') {
                t->parse_state = SUMMA_TERM_PARSE_CHARSET;
            } else {
                if (c == 'M') {
                    if (t->cursor_y == t->scroll_top)
                        summa_term__scroll_down(t, t->scroll_top, t->scroll_bottom, 1u);
                    else if (t->cursor_y > 0u)
                        t->cursor_y--;
                } else if (c == '7') {
                    t->saved_cx = t->cursor_x;
                    t->saved_cy = t->cursor_y;
                } else if (c == '8') {
                    t->cursor_x = t->saved_cx;
                    t->cursor_y = t->saved_cy;
                } else if (c == 'c') {
                    summa_terminal_clear(t, true);
                    t->bracketed_paste = false;
                }
                t->parse_state = SUMMA_TERM_PARSE_NORMAL;
            }
            continue;
        }
        if (t->parse_state == SUMMA_TERM_PARSE_CSI) {
            if (c == '?' || c == '>' || c == '=') {
                t->csi_priv = true;
            } else if (c >= '0' && c <= '9') {
                t->csi_cur        = t->csi_cur * 10 + (c - '0');
                t->csi_has_digits = true;
            } else if (c == ';') {
                if (t->csi_n < 16u)
                    t->csi_params[t->csi_n++] = t->csi_has_digits ? t->csi_cur : 0;
                t->csi_cur        = 0;
                t->csi_has_digits = false;
            } else if (c >= 0x40u && c <= 0x7Eu) {
                if ((t->csi_has_digits || t->csi_n > 0u) && t->csi_n < 16u)
                    t->csi_params[t->csi_n++] = t->csi_has_digits ? t->csi_cur : 0;
                summa_term__dispatch_csi(t, (char)c);
                t->parse_state = SUMMA_TERM_PARSE_NORMAL;
            }
            continue;
        }

        /* Normal state */
        if (c == 0x1Bu) {
            t->utf8_rem    = 0u;
            t->parse_state = SUMMA_TERM_PARSE_ESC;
        } else if (c == '\r') {
            t->cursor_x     = 0u;
            t->wrap_pending = false;
        } else if (c == '\n' || c == '\v' || c == '\f') {
            summa_term__linefeed(t);
        } else if (c == '\b') {
            if (t->wrap_pending)
                t->wrap_pending = false;
            else if (t->cursor_x > 0u)
                t->cursor_x--;
        } else if (c == '\t') {
            uint32_t nxt    = (t->cursor_x + 8u) & ~7u;
            t->cursor_x     = nxt < t->cols ? nxt : (t->cols - 1u);
            t->wrap_pending = false;
        } else if (c == 0x07u || c == 0x7Fu) {
            /* BEL / DEL */
        } else if (c < 0x20u) {
            /* Ignore other C0 controls */
        } else if (c < 0x80u) {
            t->utf8_rem = 0u;
            summa_term__put_cp(t, c);
        } else if ((c & 0xE0u) == 0xC0u) {
            t->utf8_cp  = c & 0x1Fu;
            t->utf8_rem = 1u;
        } else if ((c & 0xF0u) == 0xE0u) {
            t->utf8_cp  = c & 0x0Fu;
            t->utf8_rem = 2u;
        } else if ((c & 0xF8u) == 0xF0u) {
            t->utf8_cp  = c & 0x07u;
            t->utf8_rem = 3u;
        } else if ((c & 0xC0u) == 0x80u && t->utf8_rem > 0u) {
            t->utf8_cp = (t->utf8_cp << 6u) | (c & 0x3Fu);
            t->utf8_rem--;
            if (t->utf8_rem == 0u)
                summa_term__put_cp(t, t->utf8_cp);
        }
    }
    t->dirty_seq++;
}

size_t summa_terminal_consume_reply(SummaTerminal* t, char* out, size_t cap) {
    if (!t || !out || cap == 0u || t->reply_len == 0u)
        return 0u;
    size_t n = t->reply_len < cap ? t->reply_len : cap;
    memcpy(out, t->reply_buf, n);
    if (n < t->reply_len)
        memmove(t->reply_buf, t->reply_buf + n, t->reply_len - n);
    t->reply_len -= n;
    return n;
}

void summa_terminal_scroll_view(SummaTerminal* t, int delta_lines) {
    if (!t || t->using_alt)
        return;
    int64_t nv = (int64_t)t->view_offset + delta_lines;
    if (nv < 0)
        nv = 0;
    if ((uint64_t)nv > t->scrollback_count)
        nv = (int64_t)t->scrollback_count;
    t->view_offset = (uint32_t)nv;
}

const SummaTermCell* summa_terminal_visible_row(const SummaTerminal* t, uint32_t vis_row) {
    if (!t || vis_row >= t->rows)
        return nullptr;
    if (t->using_alt || t->view_offset == 0u)
        return summa_term__active_grid_c(t) + (size_t)vis_row * t->cols;

    int32_t virt_idx = (int32_t)vis_row - (int32_t)t->view_offset;
    if (virt_idx >= 0)
        return t->main_cells + (size_t)virt_idx * t->cols;
    uint32_t back = (uint32_t)(-virt_idx);
    if (back > t->scrollback_count)
        back = t->scrollback_count;
    uint32_t ring_idx = (t->scrollback_head + t->scrollback_cap - back) % t->scrollback_cap;
    return t->scrollback + (size_t)ring_idx * t->cols;
}

size_t summa_terminal_copy_screen_text(const SummaTerminal* t, char* out, size_t cap) {
    if (!t || !out || cap == 0u)
        return 0u;
    size_t w = 0u;
    for (uint32_t r = 0; r < t->rows && w + 2u < cap; ++r) {
        const SummaTermCell* row  = summa_terminal_visible_row(t, r);
        uint32_t             last = t->cols;
        while (last > 0u && (row[last - 1u].cp == 0u || row[last - 1u].cp == ' '))
            last--;
        for (uint32_t c = 0; c < last && w + 4u < cap; ++c) {
            uint32_t cp = row[c].cp;
            if (cp < 0x80u) {
                out[w++] = cp ? (char)cp : ' ';
            } else if (cp < 0x800u) {
                out[w++] = (char)(0xC0u | (cp >> 6u));
                out[w++] = (char)(0x80u | (cp & 0x3Fu));
            } else if (cp < 0x10000u) {
                out[w++] = (char)(0xE0u | (cp >> 12u));
                out[w++] = (char)(0x80u | ((cp >> 6u) & 0x3Fu));
                out[w++] = (char)(0x80u | (cp & 0x3Fu));
            } else {
                out[w++] = (char)(0xF0u | (cp >> 18u));
                out[w++] = (char)(0x80u | ((cp >> 12u) & 0x3Fu));
                out[w++] = (char)(0x80u | ((cp >> 6u) & 0x3Fu));
                out[w++] = (char)(0x80u | (cp & 0x3Fu));
            }
        }
        if (r + 1u < t->rows && w + 2u < cap)
            out[w++] = '\n';
    }
    out[w] = '\0';
    return w;
}

size_t
summa_terminal_encode_special_key(SummaTermKeyKind key, bool ctrl, bool alt, bool shift, char* out, size_t cap) {
    if (!out || cap < 12u)
        return 0u;
    int mod = 1 + (shift ? 1 : 0) + (alt ? 2 : 0) + (ctrl ? 4 : 0);
    if (mod > 1) {
        char fin = 0;
        int  num = 0;
        switch (key) {
        case SUMMA_TERM_KEY_UP:
            fin = 'A';
            break;
        case SUMMA_TERM_KEY_DOWN:
            fin = 'B';
            break;
        case SUMMA_TERM_KEY_RIGHT:
            fin = 'C';
            break;
        case SUMMA_TERM_KEY_LEFT:
            fin = 'D';
            break;
        case SUMMA_TERM_KEY_HOME:
            fin = 'H';
            break;
        case SUMMA_TERM_KEY_END:
            fin = 'F';
            break;
        case SUMMA_TERM_KEY_PGUP:
            num = 5;
            break;
        case SUMMA_TERM_KEY_PGDN:
            num = 6;
            break;
        case SUMMA_TERM_KEY_INSERT:
            num = 2;
            break;
        case SUMMA_TERM_KEY_DELETE:
            num = 3;
            break;
        case SUMMA_TERM_KEY_BACK:
            if (alt) {
                out[0] = '\x1b';
                out[1] = '\x7f';
                out[2] = '\0';
                return 2u;
            }
            break;
        default:
            break;
        }
        if (fin != 0) {
            int n = snprintf(out, cap, "\x1b[1;%d%c", mod, fin);
            return n > 0 ? (size_t)n : 0u;
        }
        if (num > 0) {
            int n = snprintf(out, cap, "\x1b[%d;%d~", num, mod);
            return n > 0 ? (size_t)n : 0u;
        }
    }
    const char* seq = nullptr;
    switch (key) {
    case SUMMA_TERM_KEY_UP:
        seq = "\x1b[A";
        break;
    case SUMMA_TERM_KEY_DOWN:
        seq = "\x1b[B";
        break;
    case SUMMA_TERM_KEY_RIGHT:
        seq = "\x1b[C";
        break;
    case SUMMA_TERM_KEY_LEFT:
        seq = "\x1b[D";
        break;
    case SUMMA_TERM_KEY_HOME:
        seq = "\x1b[H";
        break;
    case SUMMA_TERM_KEY_END:
        seq = "\x1b[F";
        break;
    case SUMMA_TERM_KEY_PGUP:
        seq = "\x1b[5~";
        break;
    case SUMMA_TERM_KEY_PGDN:
        seq = "\x1b[6~";
        break;
    case SUMMA_TERM_KEY_INSERT:
        seq = "\x1b[2~";
        break;
    case SUMMA_TERM_KEY_DELETE:
        seq = "\x1b[3~";
        break;
    case SUMMA_TERM_KEY_TAB:
        seq = shift ? "\x1b[Z" : "\t";
        break;
    case SUMMA_TERM_KEY_ENTER:
        seq = "\r";
        break;
    case SUMMA_TERM_KEY_BACK:
        seq = "\x7f";
        break;
    case SUMMA_TERM_KEY_ESC:
        seq = "\x1b";
        break;
    default:
        return 0u;
    }
    size_t l = strlen(seq);
    memcpy(out, seq, l);
    out[l] = '\0';
    return l;
}

bool summa_terminal_to_dron_text(const SummaTerminal* t, bool pretty, char** out_text, size_t* out_len) {
    if (!t || !out_text)
        return false;
    SummaDron root = summa_dron_make_map();
    summa_dron_map_set(&root, summa_dron_make_keyword("version"), summa_dron_make_int(1));
    summa_dron_map_set(&root, summa_dron_make_keyword("cols"), summa_dron_make_int((int64_t)t->cols));
    summa_dron_map_set(&root, summa_dron_make_keyword("rows"), summa_dron_make_int((int64_t)t->rows));
    summa_dron_map_set(&root, summa_dron_make_keyword("cursor-x"), summa_dron_make_int((int64_t)t->cursor_x));
    summa_dron_map_set(&root, summa_dron_make_keyword("cursor-y"), summa_dron_make_int((int64_t)t->cursor_y));
    summa_dron_map_set(&root, summa_dron_make_keyword("title"), summa_dron_make_string(t->title));
    size_t sz   = (size_t)t->cols * t->rows * 4u + t->rows + 16u;
    char*  text = malloc(sz);
    if (text) {
        summa_terminal_copy_screen_text(t, text, sz);
        summa_dron_map_set(&root, summa_dron_make_keyword("screen"), summa_dron_make_string(text));
        free(text);
    }

    SummaDron            tag = summa_dron_make_tagged("TerminalSession", root);
    SummaDronBytesResult res = summa_dron_format_text(&tag, pretty);
    summa_dron_free(&tag);
    if (!res.ok)
        return false;
    *out_text = malloc(res.buffer.len + 1u);
    if (!*out_text) {
        summa_dron_buffer_free(&res.buffer);
        return false;
    }
    memcpy(*out_text, res.buffer.data, res.buffer.len);
    (*out_text)[res.buffer.len] = '\0';
    if (out_len)
        *out_len = res.buffer.len;
    summa_dron_buffer_free(&res.buffer);
    return true;
}

bool summa_terminal_from_dron_text(const char* text, SummaTerminal* out_t, char* err_buf, size_t err_cap) {
    if (!text || !out_t)
        return false;
    SummaDronResult parsed = summa_dron_parse_text(text, strlen(text));
    if (!parsed.ok) {
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "terminal dron parse: %.160s", parsed.error.message);
        summa_dron_free(&parsed.value);
        return false;
    }
    const SummaDron* m = &parsed.value;
    if (m->type == SummaDronTagged && m->as.tagged.inner)
        m = m->as.tagged.inner;
    if (m->type != SummaDronMap) {
        summa_dron_free(&parsed.value);
        return false;
    }
    const SummaDron* cv   = summa_dron_map_get_keyword(m, "cols");
    const SummaDron* rv   = summa_dron_map_get_keyword(m, "rows");
    uint32_t         cols = (cv && cv->type == SummaDronInt && cv->as.integer > 0) ? (uint32_t)cv->as.integer : 80u;
    uint32_t         rows = (rv && rv->type == SummaDronInt && rv->as.integer > 0) ? (uint32_t)rv->as.integer : 24u;
    if (!summa_terminal_init(out_t, cols, rows)) {
        summa_dron_free(&parsed.value);
        return false;
    }
    const SummaDron* sv = summa_dron_map_get_keyword(m, "screen");
    if (sv && sv->type == SummaDronString && sv->as.slice.data) {
        for (size_t i = 0; i < sv->as.slice.len; ++i) {
            if (sv->as.slice.data[i] == '\n')
                summa_terminal_feed(out_t, "\r\n", 2u);
            else
                summa_terminal_feed(out_t, &sv->as.slice.data[i], 1u);
        }
    }
    const SummaDron* tv = summa_dron_map_get_keyword(m, "title");
    if (tv && tv->type == SummaDronString && tv->as.slice.data)
        snprintf(out_t->title, sizeof(out_t->title), "%.*s", (int)tv->as.slice.len, tv->as.slice.data);
    const SummaDron* cx = summa_dron_map_get_keyword(m, "cursor-x");
    const SummaDron* cy = summa_dron_map_get_keyword(m, "cursor-y");
    if (cx && cx->type == SummaDronInt && cx->as.integer >= 0 && (uint32_t)cx->as.integer < out_t->cols)
        out_t->cursor_x = (uint32_t)cx->as.integer;
    if (cy && cy->type == SummaDronInt && cy->as.integer >= 0 && (uint32_t)cy->as.integer < out_t->rows)
        out_t->cursor_y = (uint32_t)cy->as.integer;
    summa_dron_free(&parsed.value);
    return true;
}

#endif /* SUMMA_TERMINAL_IMPLEMENTATION_ONCE */
#endif /* SUMMA_TERMINAL_IMPLEMENTATION */
