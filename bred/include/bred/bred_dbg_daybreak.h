#ifndef BRED_BRED_DBG_DAYBREAK_H
#define BRED_BRED_DBG_DAYBREAK_H

/*
 * bred/bred_dbg_daybreak.h — source-level Daybreak (.day) debugging support for bred/dbg:
 * .daymap.json loader, synthetic temporary filtering, enum/string/array formatting,
 * "Just My Daybreak Code" step filtering, and direct .day compile-and-launch.
 * Zero external dependencies beyond repo's summa/json. C23.
 */

#include <bred/bred_dbg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct BredEditor;

typedef struct {
    char    name[BRED_DBG_SHORT_CAP];
    char    c_name[BRED_DBG_SHORT_CAP];
    int64_t value;
} BredDbgDaybreakEnumVariant;

typedef struct {
    char                        name[BRED_DBG_SHORT_CAP];
    char                        file[BRED_PATH_CAP];
    size_t                      line;
    BredDbgDaybreakEnumVariant* variants;
    size_t                      variant_count;
} BredDbgDaybreakEnum;

typedef struct {
    char   name[BRED_DBG_SHORT_CAP];
    char   file[BRED_PATH_CAP];
    size_t line;
    char   ret_type[BRED_DBG_SHORT_CAP];
} BredDbgDaybreakFunc;

typedef struct {
    char   name[BRED_DBG_SHORT_CAP];
    char   kind[16];
    char   file[BRED_PATH_CAP];
    size_t line;
} BredDbgDaybreakStruct;

typedef enum {
    BRED_DBG_DAYBREAK_STEP_NONE = 0,
    BRED_DBG_DAYBREAK_STEP_OVER,
    BRED_DBG_DAYBREAK_STEP_INTO,
    BRED_DBG_DAYBREAK_STEP_OUT,
} BredDbgDaybreakStepOp;

typedef struct BredDbgDaybreakState {
    bool active;
    bool filter_steps;
    bool hide_synthetics;

    char map_path[BRED_PATH_CAP];
    char entry_source[BRED_PATH_CAP];

    /* Temp build artifacts owned when launching a .day source file directly */
    bool owns_temp_artifacts;
    char temp_c_path[BRED_PATH_CAP];
    char temp_bin_path[BRED_PATH_CAP];
    char temp_map_path[BRED_PATH_CAP];
    char temp_dsym_path[BRED_PATH_CAP];

    /* Parsed .daymap.json metadata */
    char**                 modules;
    size_t                 module_count;
    BredDbgDaybreakFunc*   funcs;
    size_t                 func_count;
    BredDbgDaybreakEnum*   enums;
    size_t                 enum_count;
    BredDbgDaybreakStruct* structs;
    size_t                 struct_count;
    char**                 synthetic_prefixes;
    size_t                 synthetic_prefix_count;

    /* Step filtering ("Just My Daybreak Code") */
    BredDbgDaybreakStepOp pending_step_op;
    size_t                step_filter_hops;
    size_t                step_filter_max_hops;

    /* Optional toolchain overrides (useful for tests/custom setups) */
    char daybreak_exe[BRED_PATH_CAP];
    char cc_exe[BRED_PATH_CAP];
    char include_root[BRED_PATH_CAP];
    char search_dir[BRED_PATH_CAP];
} BredDbgDaybreakState;

/* Lifecycle & metadata loading */
BredDbgDaybreakState* bred_dbg_daybreak_ensure(BredDbgState* dbg);
void                  bred_dbg_daybreak_free(BredDbgState* dbg);
void                  bred_dbg_daybreak_clear(struct BredEditor* ed);
bool                  bred_dbg_daybreak_is_active(const BredDbgState* dbg);
bool                  bred_dbg_daybreak_load_map(struct BredEditor* ed, const char* map_path);
bool bred_dbg_daybreak_load_map_cstr(struct BredEditor* ed, const char* json_text, const char* logical_path);
bool bred_dbg_daybreak_set_step_filter(struct BredEditor* ed, bool enabled);

/* Path, synthetic, and frame predicates */
bool bred_dbg_daybreak_is_day_file(const BredDbgDaybreakState* db, const char* path);
bool bred_dbg_daybreak_is_user_frame(const BredDbgDaybreakState* db, const BredDbgFrame* frame);
bool bred_dbg_daybreak_is_synthetic_var(const BredDbgDaybreakState* db, const char* name);
void bred_dbg_daybreak_sync_breakpoint_paths(BredDbgState* dbg);

/* Value & enum formatting */
bool bred_dbg_daybreak_format_enum(
    const BredDbgDaybreakState* db, const char* type_name, const char* raw_val, char* out, size_t cap);
bool bred_dbg_daybreak_lookup_enum_int(
    const BredDbgDaybreakState* db, const char* enum_name, int64_t val, char* out, size_t cap);
void bred_dbg_daybreak_format_var(struct BredEditor* ed, BredDbgVar* var);
bool bred_dbg_daybreak_format_watch(
    struct BredEditor* ed, const char* expr, const char* type_name, const char* raw_val, char* out, size_t cap);
void bred_dbg_daybreak_postprocess_locals(struct BredEditor* ed);

/* Step filtering ("Just My Daybreak Code") */
void bred_dbg_daybreak_begin_step(BredDbgState* dbg, BredDbgDaybreakStepOp op);
void bred_dbg_daybreak_cancel_step(BredDbgState* dbg);
bool bred_dbg_daybreak_handle_stop(struct BredEditor* ed);

/* Launch / direct .day build & temp artifact cleanup */
bool bred_dbg_daybreak_on_launch(struct BredEditor*         ed,
                                 const BredDbgLaunchConfig* in_cfg,
                                 BredDbgLaunchConfig*       out_cfg);
void bred_dbg_daybreak_cleanup_temp(BredDbgState* dbg);
void bred_dbg_daybreak_register_scheme_printers(struct BredEditor* ed);

#endif /* BRED_BRED_DBG_DAYBREAK_H */
