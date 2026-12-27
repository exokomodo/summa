#ifndef BRED_BRED_DBG_SCHEME_BACKEND_H
#define BRED_BRED_DBG_SCHEME_BACKEND_H

/*
 * bred/bred_dbg_scheme_backend.h — runs a Scheme program on a thread of its own under the interpreter's debugger.
 * lisp/bred/debug-scheme.sld makes a debug adapter of it.
 * Zero external dependencies. C23.
 */

struct BredEditor;

/* What runs, at BredEditor.dbg_scheme. */
typedef struct BredDbgSchemeCtx BredDbgSchemeCtx;

/* Registers (bred debug-scheme-native). */
void bred_dbg_scheme_backend_attach(struct BredEditor* ed);
/* Aborts the program and waits for its thread. */
void bred_dbg_scheme_backend_free(struct BredEditor* ed);

#endif /* BRED_BRED_DBG_SCHEME_BACKEND_H */
