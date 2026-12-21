#ifndef BRED_BRED_TIMER_H
#define BRED_BRED_TIMER_H

/*
 * bred/bred_timer.h — bred/run-at-time, bred/run-with-idle-timer and bred/cancel-timer!.
 */

#include <bred/bred_editor.h>
#include <stddef.h>

/* Calls every timer that is due, earliest first. Main thread only. */
void bred_timer_poll(BredEditor* ed);
/* Starts a new idle period if this step has any keyboard or mouse button or wheel input. */
void bred_timer_note_input(BredEditor* ed, const KmInputState* input);
void bred_timer_drop_stale_init(BredEditor* ed);
void bred_timer_free(BredEditor* ed);

bool bred_scm_run_at_time(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud);
bool bred_scm_run_with_idle_timer(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud);
bool bred_scm_cancel_timer(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud);

#endif /* BRED_BRED_TIMER_H */
