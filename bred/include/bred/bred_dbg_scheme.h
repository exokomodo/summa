#ifndef BRED_BRED_DBG_SCHEME_H
#define BRED_BRED_DBG_SCHEME_H

/*
 * bred/bred_dbg_scheme.h — Scheme debugger bridge, typed value marshaler,
 * live Scheme watch evaluator, pretty-printers, stop hooks, and (bred debug) natives.
 * Keeps summa/scheme/scheme.h encapsulated behind komodo/km_cartridge.h. C23.
 */

#include <bred/bred_dbg.h>
#include <komodo/km_cartridge.h>
#include <stdbool.h>
#include <stddef.h>

struct BredEditor;

bool        bred_dbg_is_scheme_keyword(const char* name);
KmHostValue bred_dbg_var_to_host_value(const BredDbgVar* var, int max_depth);

void bred_dbg_scheme_attach(struct BredEditor* ed);
void bred_dbg_scheme_free(BredDbgState* dbg);

void bred_dbg_eval_scheme_watches(struct BredEditor* ed);
void bred_dbg_scheme_free_host_val(void* hv);
bool bred_dbg_scheme_expand_var(struct BredEditor* ed, BredDbgVar* var);
bool bred_dbg_eval_scheme_expr(
    struct BredEditor* ed, const char* expr, char* out_val, size_t val_cap, char* out_err, size_t err_cap);
bool bred_dbg_eval_scheme_predicate(
    struct BredEditor* ed, const char* expr, bool* out_truthy, char* out_err, size_t err_cap);

bool bred_dbg_register_printer(struct BredEditor* ed, const char* type_pattern, const char* proc_expr);
bool bred_dbg_format_with_printer(struct BredEditor* ed, const BredDbgVar* var, char* out, size_t cap);
bool bred_dbg_add_stop_hook(struct BredEditor* ed, const char* expr);
void bred_dbg_run_stop_hooks(struct BredEditor* ed);

#endif /* BRED_BRED_DBG_SCHEME_H */
