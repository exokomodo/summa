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

enum {
    BRED_CALLBACK_MAX_FAILURES = 3, /* in a row, before a hook or timer is removed */
    BRED_CALLBACK_MAX_ARGS     = 8,
};

/* Runs the global hooks and those local to the buffer, or to any buffer when buf_idx is BRED_INVALID_IDX. Hooks run
 * arbitrary Scheme: buffer and pane pointers and indices are stale afterwards. */
int bred_scheme_run_hooks(BredEditor* ed, BredHookKind kind, size_t buf_idx, size_t argc, const KmHostValue* argv);
/* Runs the after-change, buffer-switch and window-change hooks for what happened since the last call. They wait for
 * this because the code that edits text and moves windows holds pointers. Does nothing inside a command or hook. */
void bred_scheme_run_pending_hooks(BredEditor* ed);
/* Makes the current state the one that later changes are measured against. */
void bred_scheme_reset_pending_hooks(BredEditor* ed);
/* Hook and command actions are a procedure (KM_HOST_PROC) or a legacy expression string (KM_HOST_STRING).
 * buffer_id is 0 for a global hook. */
bool bred_scheme_add_hook(BredEditor* ed, BredHookKind kind, const KmHostValue* action, uint64_t buffer_id);
bool bred_scheme_remove_hook(BredEditor* ed, BredHookKind kind, const KmHostValue* action_or_null, uint64_t buffer_id);
void bred_scheme_drop_buffer_hooks(BredEditor* ed, uint64_t buffer_id);
void bred_scheme_drop_owner_hooks(BredEditor* ed, uint32_t owner);
const char* bred_scheme_hook_name(BredHookKind kind);
/* Logs a hook or timer error and shows it, again at the end of the step in case the step wrote something else. */
void bred_scheme_report(BredEditor* ed, const char* msg);
bool bred_scheme_run_action(BredEditor* ed, const KmHostValue* action, char* err_buf, size_t err_cap);

/* Calls a procedure with up to BRED_CALLBACK_MAX_ARGS arguments. `out` may be null; otherwise the caller frees it. */
bool bred_scheme_call(BredEditor*        ed,
                      const KmHostValue* proc,
                      size_t             argc,
                      const KmHostValue* argv,
                      KmHostValue*       out,
                      char*              err_buf,
                      size_t             err_cap);

/* Calls the procedure bound to a global name, such as one defined in bred/lisp/, and drops its result. */
bool bred_scheme_call_global(
    BredEditor* ed, const char* name, size_t argc, const KmHostValue* argv, char* err_buf, size_t err_cap);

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
