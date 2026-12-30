#include "km_console.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    KM_CONSOLE_LINE_CAP    = 1024,
    KM_CONSOLE_HISTORY_CAP = 128,
    KM_CONSOLE_LOG_CAP     = 64 * 1024,
};

static const char* const KM_CONSOLE_INPUT_ID = "km-console-input";

struct KmConsole {
    bool        open;
    bool        shown; /* open when this frame began */
    bool        close_requested;
    bool        was_paused;
    bool        game_captured; /* what the game asked for; the engine's own flag stays off while open */
    KmUiContext ui;
    KmDrawList  draw;

    /* The frame's real input, and what is needed to hide the console's share of it from the game. */
    KmInputState input;
    float        game_mouse_x;
    float        game_mouse_y;
    bool         game_keys[KM_KEY_COUNT];
    bool         game_buttons[KM_MOUSE_BUTTON_COUNT];
    bool         own_keys[KM_KEY_COUNT];
    bool         own_buttons[KM_MOUSE_BUTTON_COUNT];

    char   line[KM_CONSOLE_LINE_CAP];
    char   draft[KM_CONSOLE_LINE_CAP]; /* the line being typed, while an earlier one is recalled */
    char   history[KM_CONSOLE_HISTORY_CAP][KM_CONSOLE_LINE_CAP];
    size_t history_count;
    size_t history_at; /* history_count when not recalling */

    char   log[KM_CONSOLE_LOG_CAP];
    size_t log_len;
    size_t scroll; /* rows up from the end */
};

KmConsole* km_console_create(void) {
    KmConsole* const c = calloc(1, sizeof(*c));
    if (!c)
        return nullptr;
    km_ui_init(&c->ui);
    km_draw_init(&c->draw);
    km_console_log(c, "", "Type (help) for help.");
    return c;
}

void km_console_free(KmConsole* c) {
    if (!c)
        return;
    km_draw_free(&c->draw);
    free(c);
}

bool km_console_is_open(const KmConsole* c) {
    return c && c->open;
}

const char* km_console_log_text(const KmConsole* c) {
    return c ? c->log : "";
}

const char* km_console_line(const KmConsole* c) {
    return c ? c->line : "";
}

void km_console_open(KmConsole* c, KmEngine* eng) {
    if (c->open)
        return;
    c->open             = true;
    c->close_requested  = false;
    c->game_captured    = eng->mouse_captured;
    eng->mouse_captured = false;
}

static void km_console_close(KmConsole* c, KmEngine* eng) {
    c->open             = false;
    c->close_requested  = false;
    eng->mouse_captured = c->game_captured;
}

void km_console_request_close(KmConsole* c) {
    c->close_requested = c->open;
}

static void km_console_log_n(KmConsole* c, const char* text, size_t n) {
    if (n > KM_CONSOLE_LOG_CAP / 2u) {
        text += n - KM_CONSOLE_LOG_CAP / 2u;
        n = KM_CONSOLE_LOG_CAP / 2u;
    }
    if (c->log_len + n + 1u > KM_CONSOLE_LOG_CAP) {
        /* Drop the oldest text, up to the end of a line. */
        size_t            cut = c->log_len + n + 1u - KM_CONSOLE_LOG_CAP;
        const char* const end = memchr(c->log + cut, '\n', c->log_len - cut);
        cut                   = end ? (size_t)(end - c->log) + 1u : c->log_len;
        memmove(c->log, c->log + cut, c->log_len - cut);
        c->log_len -= cut;
    }
    for (size_t i = 0; i < n; ++i) {
        const unsigned char ch = (unsigned char)text[i];
        c->log[c->log_len++]   = (ch < 32u && ch != '\n') || ch == 127u ? ' ' : (char)ch;
    }
    c->log[c->log_len] = '\0';
}

void km_console_log(KmConsole* c, const char* prefix, const char* text) {
    const size_t n = strlen(text);
    km_console_log_n(c, prefix, strlen(prefix));
    km_console_log_n(c, text, n);
    if (n == 0u || text[n - 1u] != '\n')
        km_console_log_n(c, "\n", 1u);
    c->scroll = 0u;
}

/* Turns real keys or buttons into the ones the game sees: none while the console is open, and none pressed in it until
 * they are let go. A release the game missed while the console was open is given to it afterward. */
static void km_console_hide(
    size_t n, bool* down, bool* pressed, bool* released, bool* game_down, bool* own, bool console_frame, bool open) {
    for (size_t i = 0; i < n; ++i) {
        own[i] = own[i] || (console_frame && pressed[i]);
        if (own[i] || open) {
            own[i]  = own[i] && down[i];
            down[i] = pressed[i] = released[i] = false;
        }
        if (open)
            continue;
        released[i]  = released[i] || (game_down[i] && !down[i]);
        game_down[i] = down[i];
    }
}

void km_console_begin_frame(KmConsole* c, KmEngine* eng) {
    KmInputState* const in = &eng->input;
    /* The console's key types these, so neither the console nor the game takes them as text. */
    size_t kept = 0;
    for (size_t i = 0; i < in->text_len; ++i) {
        if (in->text_input[i] != '`' && in->text_input[i] != '~')
            in->text_input[kept++] = in->text_input[i];
    }
    in->text_len         = kept;
    in->text_input[kept] = '\0';

    const bool was_open = c->open;
    const bool toggled =
        (in->keys_pressed['`'] || in->keys_pressed['~']) && !(in->mods & (KM_MOD_CTRL | KM_MOD_ALT | KM_MOD_GUI));
    if (was_open && (toggled || in->keys_pressed[KM_KEY_ESCAPE])) {
        km_console_close(c, eng);
    } else if (toggled) {
        km_console_open(c, eng);
        in->text_len      = 0;
        in->text_input[0] = '\0';
    }

    c->shown                 = c->open;
    c->input                 = *in;
    const bool console_frame = was_open || c->open;
    km_console_hide(KM_KEY_COUNT,
                    in->keys_down,
                    in->keys_pressed,
                    in->keys_released,
                    c->game_keys,
                    c->own_keys,
                    console_frame,
                    c->open);
    km_console_hide(KM_MOUSE_BUTTON_COUNT,
                    in->mouse_down,
                    in->mouse_pressed,
                    in->mouse_released,
                    c->game_buttons,
                    c->own_buttons,
                    console_frame,
                    c->open);
    for (size_t b = 0; b < KM_MOUSE_BUTTON_COUNT; ++b) {
        if (!in->mouse_pressed[b])
            in->mouse_clicks[b] = 0;
    }
    if (console_frame) {
        in->mouse_dx = in->mouse_dy = in->scroll_y = 0.0f;
        in->text_len                               = 0;
        in->text_input[0]                          = '\0';
    }
    if (!c->open) {
        c->game_mouse_x = in->mouse_x;
        c->game_mouse_y = in->mouse_y;
        return;
    }
    in->mouse_x         = c->game_mouse_x;
    in->mouse_y         = c->game_mouse_y;
    in->mods            = 0u;
    c->was_paused       = eng->paused;
    eng->paused         = true;
    eng->mouse_captured = c->game_captured;
}

void km_console_end_frame(KmConsole* c, KmEngine* eng) {
    if (c->shown) {
        eng->paused         = c->was_paused;
        c->game_captured    = eng->mouse_captured;
        eng->mouse_captured = false;
    }
    eng->input = c->input;
    km_input_begin_frame(&eng->input);
    if (c->close_requested)
        km_console_close(c, eng);
}

static void km_console_set_line(KmConsole* c, const char* text) {
    memmove(c->line, text, strlen(text) + 1u);
    c->ui.text_edit_id = 0u; /* starts editing afresh, with the caret at the end */
}

static void km_console_recall(KmConsole* c, bool older) {
    if (older ? c->history_at == 0u : c->history_at == c->history_count)
        return;
    if (c->history_at == c->history_count)
        memcpy(c->draft, c->line, sizeof(c->draft));
    c->history_at += older ? (size_t)-1 : 1u;
    km_console_set_line(c, c->history_at == c->history_count ? c->draft : c->history[c->history_at]);
}

static void km_console_remember(KmConsole* c, const char* line) {
    if (c->history_count > 0u && strcmp(c->history[c->history_count - 1u], line) == 0)
        return;
    if (c->history_count == KM_CONSOLE_HISTORY_CAP) {
        memmove(c->history[0], c->history[1], sizeof(c->history) - sizeof(c->history[0]));
        c->history_count--;
    }
    snprintf(c->history[c->history_count++], KM_CONSOLE_LINE_CAP, "%s", line);
}

const char* km_console_edit(KmConsole* c, const KmEngine* eng) {
    if (!c->shown)
        return nullptr;
    KmUiContext* const ui = &c->ui;
    km_draw_reset(&c->draw);
    km_ui_set_pixel_scale(ui, eng->pixel_scale);
    /* ponytail: copies but does not paste, because a recording holds no clipboard; record pasted text to allow it. */
    km_ui_bind_clipboard(ui, nullptr, eng->clipboard_set, eng->clipboard_userdata);
    km_ui_begin(ui, &c->draw, &c->input);

    if (c->input.keys_pressed[KM_KEY_UP])
        km_console_recall(c, true);
    if (c->input.keys_pressed[KM_KEY_DOWN])
        km_console_recall(c, false);

    const float w    = (float)eng->width;
    const float full = (float)eng->height;
    const float half = full * 0.5f > 160.0f ? full * 0.5f : 160.0f;
    km_ui_begin_panel(ui, "Console", (KmRect){0.0f, 0.0f, w, half < full ? half : full});
    ui->cursor_y = ui->panel_rect.h - ui->theme.padding - ui->row_height;
    km_ui_focus(ui, KM_CONSOLE_INPUT_ID);
    km_ui_text_input(ui, KM_CONSOLE_INPUT_ID, c->line, sizeof(c->line));

    if (!c->input.keys_pressed[KM_KEY_ENTER] || c->line[strspn(c->line, " ")] == '\0')
        return nullptr;
    km_console_log(c, "> ", c->line);
    km_console_remember(c, c->line);
    c->history_at = c->history_count;
    memcpy(c->draft, c->line, sizeof(c->draft));
    km_console_set_line(c, "");
    return c->draft;
}

/* Bytes of `text` that fit in one row of `cols` characters. */
static size_t km_console_row_len(const char* text, size_t cols) {
    size_t n = 0;
    for (size_t used = 0; text[n] != '\0' && text[n] != '\n'; ++used) {
        if (used == cols)
            break;
        ++n;
        while (((unsigned char)text[n] & 0xC0u) == 0x80u)
            ++n;
    }
    return n;
}

void km_console_draw(KmConsole* c, KmEngine* eng) {
    if (!c->shown)
        return;
    KmUiContext* const ui     = &c->ui;
    const float        scale  = ui->theme.font_scale;
    const float        char_w = 6.0f * scale;
    const float        row_h  = 10.0f * scale;
    const float        x      = ui->theme.padding;
    const float        top    = ui->theme.header_height + ui->theme.padding;
    const float        bottom = ui->panel_rect.h - 2.0f * ui->theme.padding - ui->row_height;
    const float        fit_w  = (ui->panel_rect.w - 2.0f * x + scale) / char_w;
    const size_t       cols   = fit_w >= 1.0f ? (size_t)fit_w : 1u;
    const size_t       page   = bottom - top >= row_h ? (size_t)((bottom - top) / row_h) : 1u;

    size_t rows = 0;
    for (const char* p = c->log; *p; ++rows) {
        p += km_console_row_len(p, cols);
        p += *p == '\n';
    }
    const size_t max_scroll = rows > page ? rows - page : 0u;
    if (c->input.keys_pressed[KM_KEY_PGUP])
        c->scroll += page;
    if (c->input.keys_pressed[KM_KEY_PGDN])
        c->scroll -= c->scroll < page ? c->scroll : page;
    if (c->scroll > max_scroll)
        c->scroll = max_scroll;

    const size_t first = max_scroll - c->scroll;
    KmColor      color = ui->theme.text;
    const char*  p     = c->log;
    for (size_t row = 0; *p && row < first + page; ++row) {
        if (p == c->log || p[-1] == '\n') {
            color = strncmp(p, "> ", 2u) == 0        ? ui->theme.accent
                    : strncmp(p, "error: ", 7u) == 0 ? km_color_rgb(255, 120, 110)
                                                     : ui->theme.text;
        }
        const size_t n = km_console_row_len(p, cols);
        if (row >= first)
            km_draw_text_n(&c->draw, p, n, x, top + (float)(row - first) * row_h, scale, color);
        p += n;
        p += *p == '\n';
    }
    km_ui_end(ui);

    while (eng->draw.clip_depth > 0u) /* clips the game left on would cut the console off */
        km_draw_pop_clip(&eng->draw);
    km_draw_list_append(&eng->draw, &c->draw);
}
