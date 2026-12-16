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

bool bred_scheme_load_runtime(BredEditor* ed, const char* lisp_dir_override);
bool bred_scheme_load_file(BredEditor* ed, const char* path, char* err_buf, size_t err_cap);
bool bred_scheme_reload_init(BredEditor* ed);

int  bred_scheme_run_hooks(BredEditor* ed, BredHookKind kind);
bool bred_scheme_add_hook(BredEditor* ed, BredHookKind kind, const char* expr);
bool bred_scheme_remove_hook(BredEditor* ed, BredHookKind kind, const char* expr_or_null);

bool bred_repl_open(BredEditor* ed);
bool bred_scheme_repl_open(BredEditor* ed);
bool bred_repl_handle_key(BredEditor* ed, const KmInputState* input);

#endif /* BRED_BRED_SCHEME_H */
