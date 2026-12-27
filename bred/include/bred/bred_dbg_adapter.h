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
