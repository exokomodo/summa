#ifndef BRED_BRED_PROCESS_H
#define BRED_BRED_PROCESS_H

/*
 * bred/bred_process.h — bred/process-* and bred/http-start Scheme primitives and what they start.
 */

#include <bred/bred_editor.h>
#include <stddef.h>

/* Delivers pending output and exits to the Scheme callbacks. Main thread only. True if anything happened. */
bool bred_process_poll(BredEditor* ed);
/* Kills and reaps every process without running callbacks. Call before the interpreter is destroyed. */
void bred_process_free(BredEditor* ed);

bool bred_scm_process_run(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud);
bool bred_scm_process_start(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud);
bool bred_scm_http_start(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud);
bool bred_scm_process_send(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud);
bool bred_scm_process_close_stdin(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud);
bool bred_scm_process_kill(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud);
bool bred_scm_process_interrupt(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud);
bool bred_scm_process_wait(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud);
bool bred_scm_process_alive(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud);
bool bred_scm_process_list(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud);

#endif /* BRED_BRED_PROCESS_H */
