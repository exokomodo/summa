#ifndef KOMODO_KM_CONSOLE_H
#define KOMODO_KM_CONSOLE_H

/*
 * komodo/km_console.h — the ~ console: evaluates Scheme inside a running cartridge.
 *
 * Turn it on with km_cartridge_enable_console. km_cartridge_step then drives it; everything else here is
 * for that function and for tests.
 */

#include <komodo/km_cartridge.h>
#include <komodo/km_engine.h>
#include <stdbool.h>
#include <stddef.h>

typedef struct KmConsole KmConsole;

typedef enum {
    KM_CONSOLE_INFO = 0,
    KM_CONSOLE_INPUT,
    KM_CONSOLE_OUTPUT,
    KM_CONSOLE_RESULT,
    KM_CONSOLE_ERROR,
} KmConsoleLineKind;

KmConsole* km_console_create(KmCartridge* cart);
void       km_console_destroy(KmConsole* con);

bool km_console_is_open(const KmConsole* con);
/* Resumes the game: restores its paused state and mouse capture. Returns whether the console was open. */
bool km_console_close(KmConsole* con);

/* What the game asked for with km/mouse-capture!. While the console is open the mouse stays free, and this
 * is applied on closing. */
bool km_console_mouse_captured(const KmConsole* con);
void km_console_set_mouse_captured(KmConsole* con, bool captured);

/* Opens or closes on this frame's keys, then hides from the game any input the console uses. Call before the engine
 * step, and km_console_end_step after it to put the real input back. */
void km_console_begin_step(KmConsole* con);
void km_console_end_step(KmConsole* con);
/* Handles typing and draws over the finished frame. Returns whether it evaluated a line. */
bool km_console_draw(KmConsole* con);

/* Adds `text` to the log, one entry per line. */
void km_console_log(KmConsole* con, KmConsoleLineKind kind, const char* text);

size_t            km_console_line_count(const KmConsole* con);
const char*       km_console_line_text(const KmConsole* con, size_t index);
KmConsoleLineKind km_console_line_kind(const KmConsole* con, size_t index);
/* The line being typed. */
const char* km_console_input_text(const KmConsole* con);

#endif /* KOMODO_KM_CONSOLE_H */
