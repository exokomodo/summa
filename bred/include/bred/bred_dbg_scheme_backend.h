#ifndef BRED_BRED_DBG_SCHEME_BACKEND_H
#define BRED_BRED_DBG_SCHEME_BACKEND_H

/*
 * bred/bred_dbg_scheme_backend.h — pluggable S-form-aware Summa Scheme debugger backend.
 * Zero external dependencies. C23.
 */

#include <bred/bred_dbg.h>
#include <stdbool.h>

struct BredEditor;

BredDbgBackend* bred_dbg_scheme_backend_create(void);
bool            bred_dbg_is_scheme_program(const char* path);
bool            bred_dbg_launch_scheme_source(struct BredEditor* ed,
                                              const char*        virtual_name,
                                              const char*        source,
                                              bool               stop_on_entry);

#endif /* BRED_BRED_DBG_SCHEME_BACKEND_H */
