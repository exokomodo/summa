#ifndef BRED_BRED_MAKE_H
#define BRED_BRED_MAKE_H

/*
 * bred/bred_make.h — Makefile detection, target parser, Make variable overrides, and interactive picker.
 */

#include <bred/bred_buffer.h>
#include <stdbool.h>
#include <stddef.h>

struct BredEditor;

enum {
    BRED_MAKE_TARGET_NAME_CAP = 128,
    BRED_MAKE_VAR_NAME_CAP    = 64,
    BRED_MAKE_VAR_VAL_CAP     = 256,
};

typedef enum {
    BRED_MAKE_FILTER_ALL = 0,
    BRED_MAKE_FILTER_PHONY,
    BRED_MAKE_FILTER_NON_PHONY,
    BRED_MAKE_FILTER_COUNT,
} BredMakeFilterMode;

typedef struct {
    char   name[BRED_MAKE_TARGET_NAME_CAP];
    bool   is_phony;
    size_t line; /* 1-based source line number */
} BredMakeTarget;

typedef struct {
    BredMakeTarget* items;
    size_t          count;
    size_t          cap;
} BredMakeTargetList;

typedef struct {
    char name[BRED_MAKE_VAR_NAME_CAP];
    char value[BRED_MAKE_VAR_VAL_CAP];
    bool enabled;
} BredMakeVar;

void bred_make_target_list_free(BredMakeTargetList* list);
bool bred_make_parse_text(const char* text, size_t len, BredMakeTargetList* out);
bool bred_make_parse_file(const char* makefile_path, BredMakeTargetList* out);

bool bred_make_find_makefile(const struct BredEditor* ed,
                             const char*              dir_override,
                             char*                    out_makefile_path,
                             size_t                   makefile_cap,
                             char*                    out_make_dir,
                             size_t                   dir_cap);

const char* bred_make_filter_label(BredMakeFilterMode mode);

bool bred_make_set_var(struct BredEditor* ed, const char* name, const char* value);
bool bred_make_set_var_expr(struct BredEditor* ed, const char* expr);
bool bred_make_toggle_var(struct BredEditor* ed, const char* name);
bool bred_make_set_var_enabled(struct BredEditor* ed, const char* name, bool enabled);
bool bred_make_unset_var(struct BredEditor* ed, const char* name);
void bred_make_clear_vars(struct BredEditor* ed);
bool bred_make_list_vars(struct BredEditor* ed);

bool bred_make_format_command(const struct BredEditor* ed, const char* target, char* out, size_t cap);

bool bred_make_run_target(struct BredEditor* ed, const char* target, bool set_as_compile);
bool bred_make_run_target_in_dir(struct BredEditor* ed,
                                 const char*        target,
                                 const char*        dir_override,
                                 bool               set_as_compile);
bool bred_make_set_compile_target(struct BredEditor* ed, const char* target);
bool bred_make_set_compile_target_in_dir(struct BredEditor* ed, const char* target, const char* dir_override);

bool bred_make_picker_open(struct BredEditor* ed, BredMakeFilterMode initial_filter, bool set_compile_mode);
void bred_make_picker_update_candidates(struct BredEditor* ed);
void bred_make_picker_cycle_filter(struct BredEditor* ed);
bool bred_make_picker_select_index(struct BredEditor* ed, size_t cand_index, bool set_as_compile);
void bred_make_picker_clear(struct BredEditor* ed);

void bred_make_free(struct BredEditor* ed);

#endif /* BRED_BRED_MAKE_H */
