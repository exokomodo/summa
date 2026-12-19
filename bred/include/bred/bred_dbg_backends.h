#ifndef BRED_BRED_DBG_BACKENDS_H
#define BRED_BRED_DBG_BACKENDS_H

/*
 * bred/bred_dbg_backends.h — GDB/MI, DAP (lldb-dap / gdb -i dap), and LLDB CLI backends.
 * Zero external dependencies beyond repo's summa/json. C23.
 */

#include <bred/bred_dbg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ── Backend Factory Constructors ────────────────────────────────────────── */

BredDbgBackend* bred_dbg_gdb_mi_backend_create(const char* exe_path);
BredDbgBackend* bred_dbg_dap_backend_create(const char* exe_path, bool is_gdb_dap);
BredDbgBackend* bred_dbg_lldb_cli_backend_create(const char* exe_path);

/* ── Deterministic Parser / Transcript Helpers (exposed for unit tests) ──── */

typedef enum {
    BRED_MI_VAL_CONST = 0,
    BRED_MI_VAL_TUPLE,
    BRED_MI_VAL_LIST,
} BredMiValKind;

typedef struct BredMiValue BredMiValue;

typedef struct {
    char*        key;
    BredMiValue* val;
} BredMiPair;

struct BredMiValue {
    BredMiValKind kind;
    char*         str;
    BredMiPair*   pairs;
    size_t        pair_count;
    BredMiValue** items;
    size_t        item_count;
};

typedef struct {
    char         type; /* '^', '*', '+', '=', '~', '@', '&' */
    uint64_t     token;
    bool         has_token;
    char         rec_class[64];
    char*        stream_text;
    BredMiValue* results; /* tuple root */
} BredMiRecord;

bool               bred_mi_parse_line(const char* line, BredMiRecord* out);
void               bred_mi_record_free(BredMiRecord* rec);
const BredMiValue* bred_mi_get(const BredMiValue* tuple, const char* key);
const char*        bred_mi_get_str(const BredMiValue* tuple, const char* key);

bool bred_dap_extract_frame(char* buf, size_t* buf_len, char** out_json, size_t* out_json_len);
bool bred_dap_parse_stop_reason(const char* reason_str, BredDbgStopReason* out);

bool bred_lldb_parse_frames(const char* text, BredDbgFrame** out_frames, size_t* out_count);
bool bred_lldb_parse_vars(const char* text, BredDbgVar** out_vars, size_t* out_count);
bool bred_lldb_parse_threads(const char* text, BredDbgThread** out_threads, size_t* out_count);
bool bred_lldb_parse_registers(const char* text, BredDbgRegister** out_regs, size_t* out_count);
bool bred_lldb_parse_memory(const char* text, uint8_t** out_bytes, size_t* out_len, uint64_t* out_base);
bool bred_lldb_parse_stop_reason(const char* text, BredDbgStopReason* out);

#endif /* BRED_BRED_DBG_BACKENDS_H */
