#include <komodo/km_console.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    KM_CONSOLE_LINE_CAP    = 1000,
    KM_CONSOLE_HISTORY_CAP = 100,
    KM_CONSOLE_INPUT_CAP   = 1024,
    KM_CONSOLE_KEY         = '`',
    KM_CONSOLE_KEY_SHIFTED = '~', /* some layouts report the shifted key */
};

static const char KM_CONSOLE_INPUT_ID[] = "komodo-console-input";

typedef struct {
    KmConsoleLineKind kind;
    char*             text;
} KmConsoleLine;

struct KmConsole {
    KmCartridge* cart;
    KmEngine*    engine;
    KmUiContext  ui;
    bool         open;
    bool         was_open; /* as of the last step */
    bool         resume_paused;
    bool         resume_mouse_captured;

    /* The real input of this step, put back after the game has run on a filtered copy. */
    KmInputState real;
    /* Down when the console closed, and hidden from the game until released. */
    bool held_keys[KM_KEY_COUNT];
    bool held_mouse[KM_MOUSE_BUTTON_COUNT];

    KmConsoleLine lines[KM_CONSOLE_LINE_CAP]; /* ring */
    size_t        line_start;
    size_t        line_count;
    size_t        scroll; /* rows up from the newest */

    char*  history[KM_CONSOLE_HISTORY_CAP]; /* oldest first */
    size_t history_count;
    size_t history_at; /* history_count while typing a new line */
    char   draft[KM_CONSOLE_INPUT_CAP];
    char   input[KM_CONSOLE_INPUT_CAP];

    char result_buf[8192];
    char stdout_buf[16384];
    char stderr_buf[4096];
    char err_buf[1024];
};

KmConsole* km_console_create(KmCartridge* cart) {
    KmEngine* const engine = km_cartridge_engine(cart);
    KmConsole*      con    = engine ? calloc(1, sizeof(*con)) : nullptr;
    if (!con)
        return nullptr;
    con->cart   = cart;
    con->engine = engine;
    km_ui_init(&con->ui);
    km_ui_bind_fonts(&con->ui, &engine->fonts);
    km_console_log(con, KM_CONSOLE_INFO, "Scheme console. Type (help) for help.");
    return con;
}

void km_console_destroy(KmConsole* con) {
    if (!con)
        return;
    for (size_t i = 0; i < KM_CONSOLE_LINE_CAP; ++i)
        free(con->lines[i].text);
    for (size_t i = 0; i < con->history_count; ++i)
        free(con->history[i]);
    free(con);
}

bool km_console_is_open(const KmConsole* con) {
    return con && con->open;
}

bool km_console_close(KmConsole* con) {
    if (!km_console_is_open(con))
        return false;
    con->open                   = false;
    con->engine->paused         = con->resume_paused;
    con->engine->mouse_captured = con->resume_mouse_captured;
    return true;
}

static void km_console_open(KmConsole* con) {
    con->open                   = true;
    con->resume_paused          = con->engine->paused;
    con->resume_mouse_captured  = con->engine->mouse_captured;
    con->engine->paused         = true;
    con->engine->mouse_captured = false;
}

bool km_console_mouse_captured(const KmConsole* con) {
    return con && con->resume_mouse_captured;
}

void km_console_set_mouse_captured(KmConsole* con, bool captured) {
    if (con)
        con->resume_mouse_captured = captured;
}

/* ── Log ────────────────────────────────────────────────────────────────── */

static char* km_console_dup_n(const char* text, size_t len) {
    char* copy = malloc(len + 1u);
    if (copy) {
        memcpy(copy, text, len);
        copy[len] = '\0';
    }
    return copy;
}

void km_console_log(KmConsole* con, KmConsoleLineKind kind, const char* text) {
    if (!con || !text)
        return;
    for (const char* line = text; line;) {
        const char* const end  = strchr(line, '\n');
        const size_t      len  = end ? (size_t)(end - line) : strlen(line);
        char* const       copy = km_console_dup_n(line, len);
        if (!copy)
            return;
        KmConsoleLine* const slot = &con->lines[(con->line_start + con->line_count) % KM_CONSOLE_LINE_CAP];
        free(slot->text);
        *slot = (KmConsoleLine){.kind = kind, .text = copy};
        if (con->line_count < KM_CONSOLE_LINE_CAP)
            con->line_count++;
        else
            con->line_start = (con->line_start + 1u) % KM_CONSOLE_LINE_CAP;
        line = end ? end + 1 : nullptr;
    }
    con->scroll = 0;
}

size_t km_console_line_count(const KmConsole* con) {
    return con ? con->line_count : 0u;
}

static const KmConsoleLine* km_console_line(const KmConsole* con, size_t index) {
    return &con->lines[(con->line_start + index) % KM_CONSOLE_LINE_CAP];
}

const char* km_console_line_text(const KmConsole* con, size_t index) {
    return index < km_console_line_count(con) ? km_console_line(con, index)->text : "";
}

KmConsoleLineKind km_console_line_kind(const KmConsole* con, size_t index) {
    return index < km_console_line_count(con) ? km_console_line(con, index)->kind : KM_CONSOLE_INFO;
}

const char* km_console_input_text(const KmConsole* con) {
    return con ? con->input : "";
}

/* ── Input ──────────────────────────────────────────────────────────────── */

/* Hides what was already down when the console closed, so releasing Enter or Escape is not seen by the game. */
static void km_console_hide_held(bool* held, bool* down, bool* released, const bool* pressed, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        if (!held[i])
            continue;
        held[i] = down[i] && !pressed[i];
        if (!pressed[i]) {
            down[i]     = false;
            released[i] = false;
        }
    }
}

void km_console_begin_step(KmConsole* con) {
    KmInputState* const in = &con->engine->input;
    con->real              = *in;

    if (in->keys_pressed[KM_CONSOLE_KEY] || in->keys_pressed[KM_CONSOLE_KEY_SHIFTED]) {
        if (!km_console_close(con))
            km_console_open(con);
    } else if (in->keys_pressed[KM_KEY_ESCAPE]) {
        (void)km_console_close(con);
    }
    /* The key also types itself, and goes on doing so while held. */
    if (in->keys_down[KM_CONSOLE_KEY] || in->keys_down[KM_CONSOLE_KEY_SHIFTED]) {
        con->real.text_len      = 0;
        con->real.text_input[0] = '\0';
    }

    if (con->open || con->was_open) {
        memcpy(con->held_keys, in->keys_down, sizeof(con->held_keys));
        memcpy(con->held_mouse, in->mouse_down, sizeof(con->held_mouse));
        *in = (KmInputState){.mouse_x = in->mouse_x, .mouse_y = in->mouse_y};
    } else {
        km_console_hide_held(con->held_keys, in->keys_down, in->keys_released, in->keys_pressed, KM_KEY_COUNT);
        km_console_hide_held(
            con->held_mouse, in->mouse_down, in->mouse_released, in->mouse_pressed, KM_MOUSE_BUTTON_COUNT);
    }
    con->was_open = con->open;
}

void km_console_end_step(KmConsole* con) {
    con->engine->input = con->real;
    km_input_begin_frame(&con->engine->input);
}

static void km_console_set_input(KmConsole* con, const char* text) {
    snprintf(con->input, sizeof(con->input), "%s", text);
    con->ui.text_caret      = strlen(con->input);
    con->ui.text_sel_anchor = con->ui.text_caret;
    con->ui.text_has_sel    = false;
    con->ui.text_scroll_x   = 0.0f;
}

static void km_console_recall(KmConsole* con, bool older) {
    if (older ? con->history_at == 0u : con->history_at == con->history_count)
        return;
    if (con->history_at == con->history_count)
        memcpy(con->draft, con->input, sizeof(con->draft));
    con->history_at += older ? (size_t)-1 : 1u;
    km_console_set_input(con, con->history_at == con->history_count ? con->draft : con->history[con->history_at]);
}

static void km_console_remember(KmConsole* con, const char* line) {
    const bool repeat = con->history_count > 0u && strcmp(con->history[con->history_count - 1u], line) == 0;
    char*      copy   = repeat ? nullptr : km_console_dup_n(line, strlen(line));
    if (copy) {
        if (con->history_count == KM_CONSOLE_HISTORY_CAP) {
            free(con->history[0]);
            memmove(con->history, con->history + 1, (KM_CONSOLE_HISTORY_CAP - 1u) * sizeof(con->history[0]));
            con->history_count--;
        }
        con->history[con->history_count++] = copy;
    }
    con->history_at = con->history_count;
}

/* Logs a stream's output without the blank line its last newline would leave. */
static void km_console_log_output(KmConsole* con, KmConsoleLineKind kind, char* text, size_t cap) {
    const size_t len = strlen(text);
    if (len == 0u)
        return;
    if (text[len - 1u] == '\n')
        text[len - 1u] = '\0';
    km_console_log(con, kind, text);
    if (len + 1u >= cap)
        km_console_log(con, KM_CONSOLE_INFO, "(cut off: too long to show)");
}

static void km_console_eval(KmConsole* con) {
    char line[KM_CONSOLE_INPUT_CAP];
    memcpy(line, con->input, sizeof(line));
    km_console_set_input(con, "");
    km_console_remember(con, line);

    char echo[KM_CONSOLE_INPUT_CAP + 2];
    snprintf(echo, sizeof(echo), "> %s", line);
    km_console_log(con, KM_CONSOLE_INPUT, echo);

    const bool ok = km_cartridge_eval_capture(con->cart,
                                              line,
                                              con->result_buf,
                                              sizeof(con->result_buf),
                                              con->stdout_buf,
                                              sizeof(con->stdout_buf),
                                              con->stderr_buf,
                                              sizeof(con->stderr_buf),
                                              con->err_buf,
                                              sizeof(con->err_buf));
    km_console_log_output(con, KM_CONSOLE_OUTPUT, con->stdout_buf, sizeof(con->stdout_buf));
    km_console_log_output(con, KM_CONSOLE_ERROR, con->stderr_buf, sizeof(con->stderr_buf));
    if (ok) {
        if (strcmp(con->result_buf, "#<unspecified>") != 0)
            km_console_log_output(con, KM_CONSOLE_RESULT, con->result_buf, sizeof(con->result_buf));
        return;
    }
    static const char READER[] = "summa_scheme_read - ";
    const char*       message  = con->err_buf;
    if (strncmp(message, READER, sizeof(READER) - 1u) == 0)
        message += sizeof(READER) - 1u;
    if (strcmp(message, "input ended inside a list") == 0)
        message = "a ( has no matching )";
    char error[sizeof(con->err_buf) + 8];
    snprintf(error, sizeof(error), "error: %s", message);
    km_console_log(con, KM_CONSOLE_ERROR, error);
}

/* ── Drawing ────────────────────────────────────────────────────────────── */

static KmColor km_console_color(const KmUiTheme* theme, KmConsoleLineKind kind) {
    switch (kind) {
    case KM_CONSOLE_INPUT:
        return theme->accent;
    case KM_CONSOLE_RESULT:
        return km_color_rgb(150, 220, 150);
    case KM_CONSOLE_ERROR:
        return km_color_rgb(255, 130, 120);
    case KM_CONSOLE_INFO:
        return theme->muted_text;
    case KM_CONSOLE_OUTPUT:
        break;
    }
    return theme->text;
}

/* Bytes of `text` that fit in `cols` characters, never splitting one. */
static size_t km_console_row_len(const char* text, size_t cols) {
    size_t i = 0;
    for (size_t n = 0; text[i]; ++i) {
        const bool starts_char = ((unsigned char)text[i] & 0xc0u) != 0x80u;
        if (starts_char && n++ == cols)
            break;
    }
    return i;
}

static size_t km_console_row_count(const char* text, size_t cols) {
    size_t rows = 0;
    do {
        text += km_console_row_len(text, cols);
        rows++;
    } while (*text);
    return rows;
}

static void km_console_draw_log(KmConsole* con, KmRect area, float scale) {
    const float  row_h = 9.0f * scale;
    const size_t cols  = (size_t)fmaxf(1.0f, floorf(area.w / (6.0f * scale)));
    const size_t fits  = (size_t)fmaxf(1.0f, floorf(area.h / row_h));

    size_t total = 0;
    for (size_t i = 0; i < con->line_count; ++i)
        total += km_console_row_count(km_console_line(con, i)->text, cols);

    const KmInputState* const in = &con->real;
    if (in->keys_pressed[KM_KEY_PGUP])
        con->scroll += fits;
    if (in->scroll_y > 0.0f)
        con->scroll += (size_t)ceilf(3.0f * in->scroll_y);
    const size_t max_scroll = total > fits ? total - fits : 0u;
    if (con->scroll > max_scroll)
        con->scroll = max_scroll;
    size_t down = in->keys_pressed[KM_KEY_PGDN] ? fits : 0u;
    if (in->scroll_y < 0.0f)
        down += (size_t)ceilf(-3.0f * in->scroll_y);
    con->scroll -= down < con->scroll ? down : con->scroll;

    /* Walk up from the newest line; `bottom` counts rows from the end of the log. */
    size_t bottom = 0;
    for (size_t i = con->line_count; i-- > 0u && bottom < con->scroll + fits;) {
        const KmConsoleLine* const line  = km_console_line(con, i);
        const size_t               rows  = km_console_row_count(line->text, cols);
        const KmColor              color = km_console_color(&con->ui.theme, line->kind);
        const char*                text  = line->text;
        for (size_t row = 0; row < rows; ++row) {
            const size_t len  = km_console_row_len(text, cols);
            const size_t from = bottom + (rows - 1u - row);
            if (from >= con->scroll && from < con->scroll + fits) {
                const float y = area.y + area.h - (float)(from - con->scroll + 1u) * row_h;
                km_draw_text_n(&con->engine->draw, text, len, area.x, y, scale, color);
            }
            text += len;
        }
        bottom += rows;
    }
}

bool km_console_draw(KmConsole* con) {
    if (!con->open)
        return false;
    KmEngine* const   eng   = con->engine;
    KmDrawList* const dl    = &eng->draw;
    const float       w     = (float)eng->width;
    const float       h     = (float)eng->height;
    const float       scale = fmaxf(2.0f, floorf(fminf(h / 360.0f, w / 640.0f)));
    const float       row_h = 7.0f * scale + 10.0f;

    while (dl->clip_depth > 0u)
        km_draw_pop_clip(dl);

    KmUiContext* const ui   = &con->ui;
    ui->theme.font_scale    = scale;
    ui->theme.panel_bg.a    = 245;
    ui->theme.header_height = row_h;
    km_ui_set_pixel_scale(ui, eng->pixel_scale);
    km_ui_bind_clipboard(ui, eng->clipboard_get, eng->clipboard_set, eng->clipboard_userdata);
    km_ui_begin(ui, dl, &con->real);

    const float  pad       = ui->theme.padding;
    const KmRect rect      = {0.0f, 0.0f, w, fmaxf(floorf(0.45f * h), fminf(h, 220.0f))};
    bool         evaluated = false;
    if (km_ui_begin_panel(ui, "CONSOLE   ~ or Esc: close   (help): commands", rect)) {
        const KmInputState* const in = &con->real;
        if (in->keys_pressed[KM_KEY_UP])
            km_console_recall(con, true);
        else if (in->keys_pressed[KM_KEY_DOWN])
            km_console_recall(con, false);

        ui->cursor_y = rect.h - pad - row_h;
        km_ui_row(ui, row_h, 1);
        km_ui_focus(ui, KM_CONSOLE_INPUT_ID);
        (void)km_ui_text_input(ui, KM_CONSOLE_INPUT_ID, con->input, sizeof(con->input));
        if (in->keys_pressed[KM_KEY_ENTER] && con->input[strspn(con->input, " ")] != '\0') {
            km_console_eval(con);
            evaluated = true;
        }

        const float top = row_h + pad;
        km_console_draw_log(con, (KmRect){pad, top, w - 2.0f * pad, rect.h - 2.0f * pad - row_h - top}, scale);
        km_ui_end_panel(ui);
    }
    km_ui_end(ui);
    return evaluated;
}
