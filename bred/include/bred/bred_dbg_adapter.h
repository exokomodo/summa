#ifndef BRED_BRED_DBG_ADAPTER_H
#define BRED_BRED_DBG_ADAPTER_H

/*
 * bred/bred_dbg_adapter.h — debugger backends written in Scheme: the registry behind dbg/register-adapter!, and the
 * backend vtable that forwards to a registered adapter.
 */

#include <bred/bred_dbg.h>
#include <komodo/km_cartridge.h>
#include <stddef.h>

/* True when `name` is registered, loading the adapter from bred/lisp/bred/ first if it is one that ships with bred. */
bool bred_dbg_adapter_available(BredDbgState* dbg, const char* name);
/* Opens a session of the adapter. Null with dbg->last_error set when there is no such adapter or it fails to open. */
BredDbgBackend*
bred_dbg_adapter_backend_create(BredDbgState* dbg, const char* name, BredDbgBackendKind kind, const char* exe);
/* Call after the active backend is destroyed and before the interpreter is. */
void bred_dbg_adapters_free(BredDbgState* dbg);

/* ── Daybreak ────────────────────────────────────────────────────────────── */

/* Source-level debugging of Daybreak programs on top of the active backend, by (bred debug-daybreak). It is registered
 * like an adapter, but its session has operations of its own and stays open from the first launch or dbg/ procedure
 * that needs it until the editor closes. Before that, everything except open and prepare does nothing. */

/* False with dbg->last_error set when the library does not load. */
bool bred_dbg_daybreak_open(BredDbgState* dbg);
/* Calls one operation; the caller frees `out`. False when there is no session or it raised. */
bool bred_dbg_daybreak_call(BredDbgState* dbg, const char* op, size_t argc, const KmHostValue* argv, KmHostValue* out);
/* Before a launch: builds a .day file, or loads the map of a program that has one. `out_cfg`, a copy of `cfg`, gets
 * the program to run instead. False with dbg->last_error set when that fails. */
bool bred_dbg_daybreak_prepare(BredDbgState* dbg, const BredDbgLaunchConfig* cfg, BredDbgLaunchConfig* out_cfg);
/* After the target is gone: removes what prepare built. */
void bred_dbg_daybreak_stop(BredDbgState* dbg);
void bred_dbg_daybreak_free(BredDbgState* dbg);
/* Gives breakpoints in .day files the path that the debug info has. */
void bred_dbg_daybreak_sync_breakpoint_paths(BredDbgState* dbg);
void bred_dbg_daybreak_format_var(BredDbgState* dbg, BredDbgVar* var);
/* Drops the compiler's temporaries and formats the rest. */
void bred_dbg_daybreak_postprocess_locals(BredDbgState* dbg);
/* Says that the user steps, or that the step is over without a stop. */
void bred_dbg_daybreak_step(BredDbgState* dbg, bool on);
/* After a stop: steps on while a step has left Daybreak code. True when the target runs again. */
bool bred_dbg_daybreak_handle_stop(BredDbgState* dbg);

/* ── Scheme primitives ───────────────────────────────────────────────────── */

bool bred_scm_dbg_register_adapter(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud);
bool bred_scm_dbg_notify_stopped(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud);
bool bred_scm_dbg_notify_running(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud);
bool bred_scm_dbg_notify_exited(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud);
bool bred_scm_dbg_console_append(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud);
bool bred_scm_dbg_output_append(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud);
bool bred_scm_dbg_adapter_breakpoints(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud);
bool bred_scm_dbg_breakpoint_verified(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud);

#endif /* BRED_BRED_DBG_ADAPTER_H */
