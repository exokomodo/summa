#ifndef KOMODO_KM_CONSOLE_H
#define KOMODO_KM_CONSOLE_H

/*
 * km_console.h — the console a cartridge host can open over a running game (private to //komodo:scheme).
 * Knows nothing of Scheme: km_cartridge.c evaluates the lines and logs the results.
 */

#include <komodo/km_engine.h>
#include <stdbool.h>

typedef struct KmConsole KmConsole;

KmConsole* km_console_create(void);
void       km_console_free(KmConsole* c);

bool        km_console_is_open(const KmConsole* c);
const char* km_console_log_text(const KmConsole* c);
const char* km_console_line(const KmConsole* c);

void km_console_open(KmConsole* c, KmEngine* eng);
/* Takes effect at the end of the current frame. */
void km_console_request_close(KmConsole* c);
/* Adds `prefix` and `text` to the log, ending the line. */
void km_console_log(KmConsole* c, const char* prefix, const char* text);

/* Between begin and end, eng->input, eng->paused, and eng->mouse_captured are what the game should see. */
void km_console_begin_frame(KmConsole* c, KmEngine* eng);
/* Lets the user edit the line. Returns it when Enter was pressed, or nullptr; valid until the next call. */
const char* km_console_edit(KmConsole* c, const KmEngine* eng);
/* Adds the console to eng->draw, over whatever the game drew. */
void km_console_draw(KmConsole* c, KmEngine* eng);
/* Clears the frame's input, as km_engine_end_step does. */
void km_console_end_frame(KmConsole* c, KmEngine* eng);

#endif /* KOMODO_KM_CONSOLE_H */
