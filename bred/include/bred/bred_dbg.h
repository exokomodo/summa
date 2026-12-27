#ifndef BRED_BRED_DBG_H
#define BRED_BRED_DBG_H

/*
 * bred/bred_dbg.h — protocol-agnostic visual debugger core, async POSIX transport,
 * unified IR, backend vtable, and mock backend for Bred.
 * Zero external dependencies. C23.
 */

#include <bred/bred_buffer.h>
#include <komodo/km_types.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct BredEditor;
struct BredDbgState;
struct BredDbgBackend;
struct BredDbgAdapter;

enum {
    BRED_DBG_SHORT_CAP         = 128,
    BRED_DBG_VALUE_CAP         = 256,
    BRED_DBG_MSG_CAP           = 256,
    BRED_DBG_ADAPTER_CAP       = 64,
    BRED_DBG_DEFAULT_PAGE_SIZE = 32,
};

typedef enum {
    BRED_DBG_IDLE = 0,
    BRED_DBG_LAUNCHING,
    BRED_DBG_RUNNING,
    BRED_DBG_STOPPED,
    BRED_DBG_EXITED,
    BRED_DBG_ERROR,
} BredDbgStateKind;

typedef enum {
    BRED_DBG_STOP_NONE = 0,
    BRED_DBG_STOP_BREAKPOINT,
    BRED_DBG_STOP_STEP,
    BRED_DBG_STOP_PAUSE,
    BRED_DBG_STOP_SIGNAL,
    BRED_DBG_STOP_EXCEPTION,
    BRED_DBG_STOP_ENTRY,
    BRED_DBG_STOP_EXITED,
} BredDbgStopReason;

typedef enum {
    BRED_DBG_BACKEND_AUTO = 0,
    BRED_DBG_BACKEND_GDB_MI,   /* the adapter in bred/lisp/bred/debug-gdb-mi.sld */
    BRED_DBG_BACKEND_DAP,      /* debug-dap.sld */
    BRED_DBG_BACKEND_LLDB_CLI, /* debug-lldb-cli.sld */
    BRED_DBG_BACKEND_SCHEME,
    BRED_DBG_BACKEND_MOCK,
    BRED_DBG_BACKEND_ADAPTER, /* registered with dbg/register-adapter! */
} BredDbgBackendKind;

typedef enum {
    BRED_DBG_FMT_AUTO = 0,
    BRED_DBG_FMT_DEC,
    BRED_DBG_FMT_HEX,
    BRED_DBG_FMT_BIN,
    BRED_DBG_FMT_STR,
} BredDbgFormat;

typedef enum {
    BRED_DBG_VAL_UNKNOWN = 0,
    BRED_DBG_VAL_INT,
    BRED_DBG_VAL_UINT,
    BRED_DBG_VAL_FLOAT,
    BRED_DBG_VAL_BOOL,
    BRED_DBG_VAL_STRING,
    BRED_DBG_VAL_POINTER,
    BRED_DBG_VAL_STRUCT,
    BRED_DBG_VAL_ARRAY,
} BredDbgValKind;

typedef enum {
    BRED_DBG_WATCH_NATIVE = 0,
    BRED_DBG_WATCH_SCHEME,
} BredDbgWatchKind;

typedef struct {
    char               program[BRED_PATH_CAP];
    char               args[BRED_PATH_CAP];
    char               cwd[BRED_PATH_CAP];
    char               backend_exe[BRED_PATH_CAP];
    char               env[BRED_PATH_CAP];
    char               daybreak_map[BRED_PATH_CAP];
    char               daybreak_include_dir[BRED_PATH_CAP];
    BredDbgBackendKind backend;
    char               adapter[BRED_DBG_ADAPTER_CAP]; /* for BRED_DBG_BACKEND_ADAPTER */
    int64_t            attach_pid;
    bool               stop_on_entry;
    const char*        inline_source;
} BredDbgLaunchConfig;

typedef struct {
    int64_t           id;
    char              name[BRED_DBG_SHORT_CAP];
    bool              stopped;
    BredDbgStopReason stop_reason;
} BredDbgThread;

typedef struct {
    size_t   index;
    int64_t  id;
    char     func[BRED_DBG_SHORT_CAP];
    char     raw_file[BRED_PATH_CAP];
    char     mapped_file[BRED_PATH_CAP];
    size_t   line;
    size_t   col;
    size_t   end_line;
    size_t   end_col;
    bool     is_tail;
    uint32_t tail_count;
    uint64_t addr;
} BredDbgFrame;

typedef struct {
    uint32_t id;
    int64_t  backend_id;
    char     file[BRED_PATH_CAP];
    char     remote_file[BRED_PATH_CAP];
    char     func[BRED_DBG_SHORT_CAP];
    size_t   line;
    size_t   col;
    char     condition[BRED_DBG_VALUE_CAP];
    bool     is_scheme_cond;
    uint32_t hit_count;
    bool     enabled;
    bool     verified;
    bool     stale;
} BredDbgBreakpoint;

typedef struct BredDbgVar {
    char           name[BRED_DBG_SHORT_CAP];
    char           eval_expr[BRED_DBG_VALUE_CAP];
    char           type_name[BRED_DBG_SHORT_CAP];
    char           raw_val[BRED_DBG_VALUE_CAP];
    char           display_val[BRED_DBG_VALUE_CAP];
    char           prev_val[BRED_DBG_VALUE_CAP];
    BredDbgValKind val_kind;
    union {
        int64_t  i64;
        uint64_t u64;
        double   f64;
        bool     b;
        uint64_t addr;
    } scalar;
    uint64_t           var_ref;
    bool               has_children;
    bool               children_loaded;
    bool               expanded;
    bool               changed;
    BredDbgFormat      fmt;
    struct BredDbgVar* children;
    size_t             child_count;
    size_t             child_cap;
    char               ui_path[BRED_DBG_VALUE_CAP];
    size_t             total_children;
    size_t             page_offset;
    size_t             page_size;
    bool               has_more_pages;
    bool               is_dyn_array;
    uint32_t           dyn_assoc_id;
    char               dyn_len_label[BRED_DBG_SHORT_CAP];
    bool               is_host_scheme;
    void*              host_scheme_val;
} BredDbgVar;

typedef enum {
    BRED_DBG_ARRAY_ASSOC_EXPR = 0,
    BRED_DBG_ARRAY_ASSOC_TYPE,
} BredDbgArrayAssocKind;

typedef struct {
    uint32_t              id;
    BredDbgArrayAssocKind kind;
    char                  parent_type[BRED_DBG_SHORT_CAP];
    char                  ptr_name[BRED_DBG_VALUE_CAP];
    char                  len_name[BRED_DBG_VALUE_CAP];
    char                  scope_func[BRED_DBG_SHORT_CAP];
} BredDbgArrayAssoc;

typedef struct {
    char          path[BRED_DBG_VALUE_CAP];
    bool          expanded;
    BredDbgFormat fmt;
    size_t        page_offset;
    char          last_raw_val[BRED_DBG_VALUE_CAP];
    bool          has_last_raw_val;
} BredDbgVarUiEntry;

typedef struct {
    uint32_t         id;
    BredDbgWatchKind kind;
    char             expr[BRED_PATH_CAP];
    char             value[BRED_DBG_VALUE_CAP];
    char             prev_value[BRED_DBG_VALUE_CAP];
    char             type_name[BRED_DBG_SHORT_CAP];
    char             error_msg[BRED_DBG_MSG_CAP];
    bool             has_error;
    bool             changed;
    BredDbgFormat    fmt;
    BredDbgVar       var;
} BredDbgWatch;

typedef struct {
    char name[32];
    char value[64];
    char prev_value[64];
    bool changed;
} BredDbgRegister;

typedef struct {
    char     addr_expr[BRED_DBG_SHORT_CAP];
    uint64_t base_addr;
    uint8_t* bytes;
    size_t   len;
    bool     valid;
} BredDbgMemView;

typedef struct {
    uint64_t addr;
    char     text[BRED_DBG_VALUE_CAP];
    bool     is_pc;
} BredDbgDisasmLine;

typedef struct {
    char target[BRED_PATH_CAP];
    char local[BRED_PATH_CAP];
} BredDbgSourceMapRule;

/* ── Async POSIX Subprocess Transport ────────────────────────────────────── */

typedef struct {
    int  pid;
    int  pgid;
    int  stdin_fd;
    int  stdout_fd;
    int  stderr_fd;
    int  pty_master_fd;
    char pty_slave_path[128];
    bool running;
    int  exit_code;
} BredDbgProc;

void      bred_dbg_proc_init(BredDbgProc* proc);
bool      bred_dbg_proc_spawn(BredDbgProc* proc, const char* const* argv, const char* cwd, bool use_pty);
ptrdiff_t bred_dbg_proc_read_stdout(BredDbgProc* proc, char* out, size_t cap);
ptrdiff_t bred_dbg_proc_read_stderr(BredDbgProc* proc, char* out, size_t cap);
ptrdiff_t bred_dbg_proc_read_pty(BredDbgProc* proc, char* out, size_t cap);
bool      bred_dbg_proc_write_all(BredDbgProc* proc, const char* data, size_t len);
bool      bred_dbg_proc_interrupt(BredDbgProc* proc);
bool      bred_dbg_proc_is_alive(BredDbgProc* proc, int* out_exit_code);
void      bred_dbg_proc_stop(BredDbgProc* proc);

bool bred_dbg_find_in_path(const char* name, char* out, size_t cap);
bool bred_dbg_discover_lldb_dap(char* out, size_t cap);
bool bred_dbg_discover_lldb_cli(char* out, size_t cap);
bool bred_dbg_discover_gdb(char* out, size_t cap, int* out_major_ver);
bool bred_dbg_run_capture(const char* const* argv, char* out, size_t cap);

/* ── Pluggable Backend VTable ────────────────────────────────────────────── */

typedef struct BredDbgBackendVTable {
    const char*        name;
    BredDbgBackendKind kind;
    bool (*launch)(struct BredDbgBackend* be, struct BredDbgState* dbg, const BredDbgLaunchConfig* cfg);
    bool (*attach)(struct BredDbgBackend* be, struct BredDbgState* dbg, const BredDbgLaunchConfig* cfg);
    void (*stop)(struct BredDbgBackend* be, struct BredDbgState* dbg);
    bool (*restart)(struct BredDbgBackend* be, struct BredDbgState* dbg);
    bool (*poll)(struct BredDbgBackend* be, struct BredDbgState* dbg);
    bool (*cont)(struct BredDbgBackend* be, struct BredDbgState* dbg);
    bool (*pause)(struct BredDbgBackend* be, struct BredDbgState* dbg);
    bool (*step_over)(struct BredDbgBackend* be, struct BredDbgState* dbg);
    bool (*step_into)(struct BredDbgBackend* be, struct BredDbgState* dbg);
    bool (*step_out)(struct BredDbgBackend* be, struct BredDbgState* dbg);
    bool (*sync_breakpoints)(struct BredDbgBackend* be, struct BredDbgState* dbg);
    bool (*refresh_threads)(struct BredDbgBackend* be, struct BredDbgState* dbg);
    bool (*refresh_stack)(struct BredDbgBackend* be, struct BredDbgState* dbg, int64_t thread_id);
    bool (*refresh_locals)(struct BredDbgBackend* be, struct BredDbgState* dbg, int64_t frame_id);
    bool (*expand_var)(struct BredDbgBackend* be, struct BredDbgState* dbg, BredDbgVar* var);
    bool (*eval_expr)(struct BredDbgBackend* be,
                      struct BredDbgState*   dbg,
                      int64_t                frame_id,
                      const char*            expr,
                      char*                  out_val,
                      size_t                 val_cap,
                      char*                  out_type,
                      size_t                 type_cap,
                      char*                  out_err,
                      size_t                 err_cap);
    bool (*eval_var)(struct BredDbgBackend* be,
                     struct BredDbgState*   dbg,
                     int64_t                frame_id,
                     const char*            expr,
                     BredDbgVar*            out_var,
                     char*                  out_err,
                     size_t                 err_cap);
    bool (*read_memory)(struct BredDbgBackend* be,
                        struct BredDbgState*   dbg,
                        const char*            addr_expr,
                        size_t                 size,
                        BredDbgMemView*        out_view);
    bool (*refresh_registers)(struct BredDbgBackend* be, struct BredDbgState* dbg);
    bool (*refresh_disasm)(struct BredDbgBackend* be, struct BredDbgState* dbg, uint64_t addr, size_t count);
    bool (*send_console)(struct BredDbgBackend* be, struct BredDbgState* dbg, const char* cmd);
    void (*destroy)(struct BredDbgBackend* be);
} BredDbgBackendVTable;

typedef struct BredDbgBackend {
    const BredDbgBackendVTable* vt;
    void*                       ctx;
} BredDbgBackend;

/* ── Debugger UI & Session State ─────────────────────────────────────────── */

typedef enum {
    BRED_DBG_TAB_INSPECT = 0,
    BRED_DBG_TAB_REGS,
    BRED_DBG_TAB_MEM,
    BRED_DBG_TAB_DISASM,
    BRED_DBG_TAB_COUNT,
} BredDbgSidebarTab;

typedef struct {
    char*  items[32];
    size_t count;
} BredDbgHistory;

typedef struct BredDbgSchemeState BredDbgSchemeState;

typedef struct BredDbgState {
    BredDbgStateKind    state;
    BredDbgStopReason   stop_reason;
    BredDbgLaunchConfig launch_cfg;
    BredDbgBackend*     backend;
    BredDbgBackendKind  active_backend_kind;
    char                backend_label[32];
    int                 exit_code;
    char                last_error[BRED_DBG_MSG_CAP];
    char                status_note[BRED_DBG_MSG_CAP];
    uint64_t            stop_seq;

    BredDbgThread* threads;
    size_t         thread_count;
    size_t         thread_cap;
    int64_t        active_thread_id;

    BredDbgFrame* frames;
    size_t        frame_count;
    size_t        frame_cap;
    size_t        active_frame_idx;

    BredDbgBreakpoint* bps;
    size_t             bp_count;
    size_t             bp_cap;
    uint32_t           next_bp_id;

    BredDbgVar* locals;
    size_t      local_count;
    size_t      local_cap;

    BredDbgWatch* watches;
    size_t        watch_count;
    size_t        watch_cap;
    uint32_t      next_watch_id;

    BredDbgRegister* regs;
    size_t           reg_count;
    size_t           reg_cap;

    BredDbgMemView mem;

    BredDbgDisasmLine* disasm;
    size_t             disasm_count;
    size_t             disasm_cap;

    BredDbgSourceMapRule* source_maps;
    size_t                source_map_count;
    size_t                source_map_cap;
    char                  comp_dir[BRED_PATH_CAP];

    /* *dbg-console* history */
    BredDbgHistory console_hist;
    int            console_hist_pos;
    char           console_hist_draft[BRED_PATH_CAP];

    /* Pending UI flags */
    bool auto_jump_on_stop;
    bool pending_jump_source;
    bool pending_scheme_refresh;
    bool pending_bp_cond_check;

    /* Toolbar / Sidebar UI state */
    bool              toolbar_visible;
    bool              toolbar_manual_override;
    bool              sidebar_visible;
    bool              sidebar_dock_left;
    float             sidebar_ratio;
    bool              sidebar_dragging_divider;
    BredDbgSidebarTab sidebar_tab;
    bool              sec_open_locals;
    bool              sec_open_watch;
    bool              sec_open_stack;
    bool              sec_open_bps;
    float             sidebar_scroll_y;
    int               sidebar_selected_row;
    bool              sidebar_focused;
    KmRect            toolbar_rect;
    KmRect            sidebar_rect;
    KmRect            sidebar_divider_rect;
    int               toolbar_hover_idx;
    int               toolbar_pressed_idx;
    char              last_hover_ident[BRED_DBG_SHORT_CAP];
    int64_t           last_hover_frame_id;
    char              last_hover_value[BRED_DBG_VALUE_CAP];
    bool              last_hover_valid;

    /* Optional Scheme bridge state (opaque; owned by bred_dbg_scheme.c) */
    BredDbgSchemeState* scheme_state;
    BredDbgBackend*     daybreak;    /* Daybreak session, null until needed; owned by bred_dbg_adapter.c */
    void*               host_editor; /* BredEditor* */

    struct BredDbgAdapter* adapters; /* owned by bred_dbg_adapter.c */

    /* Launch config target presets */
    BredDbgLaunchConfig* saved_targets;
    char**               saved_target_names;
    size_t               saved_target_count;
    size_t               saved_target_cap;

    /* Variable inspection persistence, pagination & dynamic array pairing */
    size_t             array_page_size;
    BredDbgVarUiEntry* var_ui;
    size_t             var_ui_count;
    size_t             var_ui_cap;
    BredDbgArrayAssoc* array_assocs;
    size_t             array_assoc_count;
    size_t             array_assoc_cap;
    uint32_t           next_array_assoc_id;

    bool pair_select_active;
    bool pair_has_ptr;
    bool pair_has_len;
    char pair_ptr_expr[BRED_DBG_VALUE_CAP];
    char pair_ptr_name[BRED_DBG_SHORT_CAP];
    char pair_ptr_ui_path[BRED_DBG_VALUE_CAP];
    char pair_ptr_parent_type[BRED_DBG_SHORT_CAP];
    char pair_ptr_parent_path[BRED_DBG_VALUE_CAP];
    char pair_len_expr[BRED_DBG_VALUE_CAP];
    char pair_len_name[BRED_DBG_SHORT_CAP];
    char pair_len_parent_type[BRED_DBG_SHORT_CAP];
    char pair_len_parent_path[BRED_DBG_VALUE_CAP];

    char goto_index_var_path[BRED_DBG_VALUE_CAP];
} BredDbgState;

/* ── Session Lifecycle & API ─────────────────────────────────────────────── */

BredDbgState* bred_dbg_ensure(struct BredEditor* ed);
void          bred_dbg_free(struct BredEditor* ed);
bool          bred_dbg_poll(struct BredEditor* ed);
bool          bred_dbg_is_active(const struct BredEditor* ed);

const char*   bred_dbg_state_name(BredDbgStateKind st);
const char*   bred_dbg_stop_reason_name(BredDbgStopReason r);
const char*   bred_dbg_backend_name(BredDbgBackendKind k);
const char*   bred_dbg_format_name(BredDbgFormat fmt);
BredDbgFormat bred_dbg_format_cycle(BredDbgFormat fmt);
bool          bred_dbg_backend_from_name(const char* name, BredDbgBackendKind* out);
/* Any name that is not a built-in backend is taken as a Scheme adapter's, looked up when the target is launched. */
void bred_dbg_config_set_backend(BredDbgLaunchConfig* cfg, const char* name);

BredDbgBackendKind bred_dbg_select_backend(BredDbgBackendKind requested, char* out_exe, size_t exe_cap);
bool               bred_dbg_launch(struct BredEditor* ed, const BredDbgLaunchConfig* cfg);
bool               bred_dbg_attach(struct BredEditor* ed, const BredDbgLaunchConfig* cfg);
bool               bred_dbg_stop(struct BredEditor* ed);
bool               bred_dbg_restart(struct BredEditor* ed);
bool               bred_dbg_continue(struct BredEditor* ed);
bool               bred_dbg_pause(struct BredEditor* ed);
bool               bred_dbg_step_over(struct BredEditor* ed);
bool               bred_dbg_step_into(struct BredEditor* ed);
bool               bred_dbg_step_out(struct BredEditor* ed);

/* Breakpoints */
uint32_t bred_dbg_add_breakpoint(struct BredEditor* ed, const char* file, size_t line, const char* cond);
uint32_t
bred_dbg_add_breakpoint_col(struct BredEditor* ed, const char* file, size_t line, size_t col, const char* cond);
bool bred_dbg_remove_breakpoint(struct BredEditor* ed, uint32_t bp_id);
bool bred_dbg_toggle_breakpoint(struct BredEditor* ed, const char* file, size_t line);
bool bred_dbg_set_breakpoint_enabled(struct BredEditor* ed, uint32_t bp_id, bool enabled);
bool bred_dbg_set_breakpoint_condition(struct BredEditor* ed, uint32_t bp_id, const char* cond, bool is_scheme);
const BredDbgBreakpoint* bred_dbg_breakpoint_at_line(const BredDbgState* dbg, const char* path, size_t line_1based);
void                     bred_dbg_sync_breakpoints(struct BredEditor* ed);

/* Inspection */
bool        bred_dbg_select_thread(struct BredEditor* ed, int64_t thread_id);
bool        bred_dbg_select_frame(struct BredEditor* ed, size_t frame_idx);
bool        bred_dbg_refresh_all(struct BredEditor* ed);
bool        bred_dbg_expand_var(struct BredEditor* ed, BredDbgVar* var);
bool        bred_dbg_toggle_var_expand(struct BredEditor* ed, BredDbgVar* var);
size_t      bred_dbg_page_size(const BredDbgState* dbg);
void        bred_dbg_set_page_size(struct BredEditor* ed, size_t page_size);
bool        bred_dbg_var_set_page(struct BredEditor* ed, BredDbgVar* var, size_t new_offset);
bool        bred_dbg_var_next_page(struct BredEditor* ed, BredDbgVar* var);
bool        bred_dbg_var_prev_page(struct BredEditor* ed, BredDbgVar* var);
bool        bred_dbg_var_cycle_format(struct BredEditor* ed, BredDbgVar* var);
BredDbgVar* bred_dbg_find_var_by_path(BredDbgState* dbg, const char* ui_path);
bool        bred_dbg_eval_var_native(
    struct BredEditor* ed, const char* expr, BredDbgVar* out_var, char* out_err, size_t err_cap);
uint32_t
bred_dbg_pair_array_expr(struct BredEditor* ed, const char* ptr_expr, const char* len_expr, const char* scope_func);
uint32_t bred_dbg_pair_array_fields(struct BredEditor* ed,
                                    const char*        parent_type,
                                    const char*        ptr_field,
                                    const char*        len_field);
bool     bred_dbg_unpair_array(struct BredEditor* ed, uint32_t assoc_id);
bool     bred_dbg_unpair_array_by_ptr(struct BredEditor* ed, const char* ptr_name);
void     bred_dbg_clear_array_pairs(struct BredEditor* ed);
void     bred_dbg_pair_select_cancel(struct BredEditor* ed);
bool     bred_dbg_pair_select_var(struct BredEditor* ed, const BredDbgVar* var, const BredDbgVar* parent);
bool     bred_dbg_eval_native(struct BredEditor* ed,
                              const char*        expr,
                              char*              out_val,
                              size_t             val_cap,
                              char*              out_type,
                              size_t             type_cap,
                              char*              out_err,
                              size_t             err_cap);
bool     bred_dbg_read_memory(struct BredEditor* ed, const char* addr_expr, size_t size);
bool     bred_dbg_refresh_registers(struct BredEditor* ed);
bool     bred_dbg_refresh_disasm(struct BredEditor* ed, uint64_t addr, size_t count);

/* Watches */
uint32_t bred_dbg_add_watch(struct BredEditor* ed, BredDbgWatchKind kind, const char* expr);
bool     bred_dbg_remove_watch(struct BredEditor* ed, uint32_t watch_id);
bool     bred_dbg_set_watch_expr(struct BredEditor* ed, uint32_t watch_id, const char* expr);
bool     bred_dbg_cycle_watch_format(struct BredEditor* ed, uint32_t watch_id);
void     bred_dbg_refresh_watches(struct BredEditor* ed);

/* Console / Output */
bool bred_dbg_open_console(struct BredEditor* ed);
bool bred_dbg_open_output(struct BredEditor* ed);
void bred_dbg_console_append(struct BredEditor* ed, const char* text, size_t len);
void bred_dbg_output_append(struct BredEditor* ed, const char* text, size_t len);
bool bred_dbg_send_console(struct BredEditor* ed, const char* cmd);
bool bred_dbg_console_handle_key(struct BredEditor* ed, const KmInputState* input);

/* Value classification & formatting */
void   bred_dbg_var_cleanup(BredDbgVar* var);
void   bred_dbg_var_free_children(BredDbgVar* var);
void   bred_dbg_vars_free(BredDbgVar* vars, size_t count);
size_t bred_dbg_parse_array_type_len(const char* type_name);
void   bred_dbg_parse_value_meta(BredDbgVar* var);
void   bred_dbg_format_var(BredDbgVar* var);
void   bred_dbg_restore_vars_state(struct BredEditor* ed,
                                   BredDbgVar*        vars,
                                   size_t             count,
                                   const BredDbgVar*  parent,
                                   const char*        parent_path,
                                   int                depth,
                                   size_t*            expand_budget);
void   bred_dbg_set_state(BredDbgState* dbg, BredDbgStateKind st, BredDbgStopReason reason);
void   bred_dbg_notify_stopped(BredDbgState* dbg, BredDbgStopReason reason);
void   bred_dbg_notify_exited(BredDbgState* dbg, int exit_code);
void bred_dbg_record_prev_locals(const BredDbgVar* old_vars, size_t old_count, BredDbgVar* new_vars, size_t new_count);
void bred_dbg_record_prev_regs(const BredDbgRegister* old_regs,
                               size_t                 old_count,
                               BredDbgRegister*       new_regs,
                               size_t                 new_count);
void bred_dbg_clear_lists_for_stop(BredDbgState* dbg);

/* Deterministic mock backend for CI tests */
BredDbgBackend* bred_dbg_mock_backend_create(void);
void            bred_dbg_use_mock_backend(struct BredEditor* ed);

/* Backend hooks (implemented in bred_dbg_sourcemap.c / bred_dbg_scheme.c when linked) */
void bred_dbg_on_buffer_lines_changed(
    struct BredEditor* ed, const char* path, size_t before_lines, size_t before_line, size_t after_lines);
void bred_dbg_jump_to_active_frame(struct BredEditor* ed);
bool bred_dbg_load_project_config(struct BredEditor* ed);

#endif /* BRED_BRED_DBG_H */
