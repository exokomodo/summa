#ifndef BRED_BRED_SCHEME_H
#define BRED_BRED_SCHEME_H

/*
 * bred/bred_scheme.h — disk Scheme loader, typed host primitives, hooks, theme overrides, and *repl*.
 */

#include <bred/bred_editor.h>
#include <stdbool.h>
#include <stddef.h>

void bred_scheme_attach(BredEditor* ed);
void bred_scheme_free(BredEditor* ed);

/* Makes every summa Scheme binding importable as (summa ...) in the editor's interpreter. */
void bred_scheme_register_summa_libs(BredEditor* ed);
/* Stops the servers, clients, pools, and stores Scheme code left open. They are process-wide, so
 * this also closes those of any other live editor. Call it while the interpreter is still alive. */
void bred_scheme_shutdown_summa_libs(void);

bool bred_scheme_load_runtime(BredEditor* ed, const char* lisp_dir_override);
bool bred_scheme_load_file(BredEditor* ed, const char* path, char* err_buf, size_t err_cap);
bool bred_scheme_reload_init(BredEditor* ed);
/* Finds a file the way bred/load-file does: ~, the .scm suffix, and the load path. */
bool bred_scheme_resolve_path(const BredEditor* ed, const char* req, char* out, size_t cap);

int bred_scheme_run_hooks(BredEditor* ed, BredHookKind kind);
/* Hook and command actions are a procedure (KM_HOST_PROC) or a legacy expression string (KM_HOST_STRING). */
bool        bred_scheme_add_hook(BredEditor* ed, BredHookKind kind, const KmHostValue* action);
bool        bred_scheme_remove_hook(BredEditor* ed, BredHookKind kind, const KmHostValue* action_or_null);
const char* bred_scheme_hook_name(BredHookKind kind);
void        bred_scheme_drop_owner_hooks(BredEditor* ed, uint32_t owner);
bool        bred_scheme_run_action(BredEditor* ed, const KmHostValue* action, char* err_buf, size_t err_cap);

/* Calls a procedure with zero or one argument. `out` may be null; otherwise the caller frees it. */
bool bred_scheme_call(BredEditor*        ed,
                      const KmHostValue* proc,
                      const KmHostValue* arg_or_null,
                      KmHostValue*       out,
                      char*              err_buf,
                      size_t             err_cap);

typedef struct {
    const char*        name;
    const KmHostValue* value; /* null when the call left it out */
} BredScmOption;

/* Reads the #:name value pairs from argv[first] on. Keywords arrive as strings. */
bool bred_scm_options(const char*        who,
                      size_t             first,
                      size_t             argc,
                      const KmHostValue* argv,
                      BredScmOption*     opts,
                      size_t             opt_count,
                      char*              err,
                      size_t             err_cap);

bool bred_repl_open(BredEditor* ed);
bool bred_scheme_repl_open(BredEditor* ed);
bool bred_repl_handle_key(BredEditor* ed, const KmInputState* input);

#endif /* BRED_BRED_SCHEME_H */
