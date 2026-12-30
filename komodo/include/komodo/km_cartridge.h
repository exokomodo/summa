#ifndef KOMODO_KM_CARTRIDGE_H
#define KOMODO_KM_CARTRIDGE_H

/*
 * komodo/km_cartridge.h — summa/scheme cartridge host FFI for Komodo.
 * Intentionally opaque so callers avoid including summa/scheme/scheme.h directly.
 */

#include <komodo/km_engine.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct KmCartridge KmCartridge;
struct SummaSchemeEnvironment_t;

typedef bool (*KmHostDispatchFn)(const char* cmd, const char* arg, char* out, size_t out_cap, void* userdata);
typedef bool (*KmHostDispatchAllocFn)(
    const char* cmd, const char* arg, char** out_owned, char* err_buf, size_t err_cap, void* userdata);

typedef enum {
    KM_HOST_NIL = 0,
    KM_HOST_BOOL,
    KM_HOST_INT,
    KM_HOST_UINT64,
    KM_HOST_FLOAT,
    KM_HOST_STRING,
    KM_HOST_SYMBOL,
    KM_HOST_PAIR,
    KM_HOST_LIST,
    KM_HOST_VECTOR,
    KM_HOST_BYTEVECTOR,
    KM_HOST_PROC,
    KM_HOST_VALUE, /* any Scheme value, unconverted; see km_cartridge_keep_native_args */
} KmHostValueKind;

typedef struct KmHostValue {
    KmHostValueKind kind;
    union {
        bool     boolean;
        int64_t  integer;
        uint64_t uinteger;
        double   floating;
        char*    string;
        struct {
            struct KmHostValue* car;
            struct KmHostValue* cdr;
        } pair;
        struct {
            struct KmHostValue* items;
            size_t              count;
            size_t              cap;
        } list;
        struct {
            uint8_t* data;
            size_t   len;
        } bytes;
        void* proc; /* KM_HOST_PROC and KM_HOST_VALUE: owned reference that keeps the Scheme value alive */
    } as;
} KmHostValue;

typedef struct {
    const char* name;
    KmHostValue value;
} KmHostBinding;

typedef bool (*KmHostNativeFn)(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata);

typedef struct {
    const char*    name;
    KmHostNativeFn fn;
    void*          userdata;
} KmHostNativeEntry;

KmHostValue km_host_nil(void);
KmHostValue km_host_bool(bool b);
KmHostValue km_host_int(int64_t i);
KmHostValue km_host_uint64(uint64_t u);
KmHostValue km_host_float(double d);
KmHostValue km_host_string_dup(const char* s);
KmHostValue km_host_string_take(char* owned);
KmHostValue km_host_symbol_dup(const char* s);
KmHostValue km_host_pair_new(KmHostValue car, KmHostValue cdr);
KmHostValue km_host_list_new(size_t initial_cap);
bool        km_host_list_push(KmHostValue* list, KmHostValue item);
KmHostValue km_host_vector_new(size_t initial_cap);
bool        km_host_vector_push(KmHostValue* vec, KmHostValue item);
KmHostValue km_host_bytevector_dup(const uint8_t* bytes, size_t len);
KmHostValue km_host_value_clone(const KmHostValue* src);
/* True when both values are the same procedure (eq?); false for any other kind. */
bool km_host_proc_same(const KmHostValue* a, const KmHostValue* b);
/* True when both hold an equal boolean, exact integer, symbol, or string as KM_HOST_VALUE. */
bool km_host_value_same(const KmHostValue* a, const KmHostValue* b);
/* Converts a KM_HOST_VALUE the way native arguments are; clones any other kind. */
KmHostValue km_host_value_convert(const KmHostValue* val);
void        km_host_value_free(KmHostValue* val);

KmCartridge* km_cartridge_create(KmEngine* engine);
void         km_cartridge_destroy(KmCartridge* cart);
void         km_cartridge_set_host_dispatch(KmCartridge* cart, KmHostDispatchFn fn, void* userdata);
void         km_cartridge_set_host_dispatch_alloc(KmCartridge* cart, KmHostDispatchAllocFn fn, void* userdata);
bool         km_cartridge_define_native(KmCartridge* cart, const char* name, KmHostNativeFn fn, void* userdata);
/* Passes the arguments of every native registered as `name`, from index `first` on, as KM_HOST_VALUE: a reference to
 * the Scheme value itself. Returning one, or a clone, hands back the same value. False when there is no such native.
 */
bool km_cartridge_keep_native_args(KmCartridge* cart, const char* name, size_t first);
/* While locked, every host native and km/host-call raises an error, so that Scheme code can run without changing the
 * host. Returns the state it had. */
bool km_cartridge_lock_host(KmCartridge* cart, bool locked);
/* Name of the index-th host native registered on cart, or nullptr past the end. A name registered both
 * globally and in a library is listed twice. */
const char* km_cartridge_native_name(const KmCartridge* cart, size_t index);
bool        km_cartridge_add_library_path(KmCartridge* cart, const char* dir_path);
bool        km_cartridge_register_library(KmCartridge*             cart,
                                          const char* const*       lib_name_parts,
                                          size_t                   part_count,
                                          const KmHostNativeEntry* entries,
                                          size_t                   entry_count);

/* The signature shared by every summa_*_scheme_register function. */
typedef bool (*KmSchemeRegisterFn)(struct SummaSchemeEnvironment_t* env);
/* Makes what `fn` defines importable as the library `lib_name_parts`, without adding it to the
 * global environment. Set `has_prelude` when `fn` also evaluates Scheme source, which needs the
 * standard bindings in scope; its helpers named '%...' or 'summa-...' are not exported. */
bool km_cartridge_register_binding(
    KmCartridge* cart, const char* const* lib_name_parts, size_t part_count, KmSchemeRegisterFn fn, bool has_prelude);

KmEngine* km_cartridge_engine(KmCartridge* cart);
bool      km_cartridge_load_cstr(KmCartridge* cart, const char* source, char* err_buf, size_t err_cap);
bool      km_cartridge_load_file(KmCartridge* cart, const char* path, char* err_buf, size_t err_cap);
/* Reads the whole file before evaluating any of it, and does not call km-init. On an error, puts back the top-level
 * definitions the file had changed and sets `out_line` to where the failing top-level form starts. */
bool km_cartridge_load_file_atomic(
    KmCartridge* cart, const char* path, size_t* out_line, char* err_buf, size_t err_cap);
bool km_cartridge_eval(
    KmCartridge* cart, const char* expr, char* out_buf, size_t out_cap, char* err_buf, size_t err_cap);
bool km_cartridge_eval_with_bindings(KmCartridge*         cart,
                                     const KmHostBinding* bindings,
                                     size_t               binding_count,
                                     const char*          expr,
                                     char*                out_buf,
                                     size_t               out_cap,
                                     char*                err_buf,
                                     size_t               err_cap);
bool km_cartridge_eval_with_bindings_bool(KmCartridge*         cart,
                                          const KmHostBinding* bindings,
                                          size_t               binding_count,
                                          const char*          expr,
                                          bool*                out_bool,
                                          char*                err_buf,
                                          size_t               err_cap);
bool km_cartridge_eval_with_bindings_value(KmCartridge*         cart,
                                           const KmHostBinding* bindings,
                                           size_t               binding_count,
                                           const char*          expr,
                                           KmHostValue*         out_val,
                                           char*                out_buf,
                                           size_t               out_cap,
                                           char*                err_buf,
                                           size_t               err_cap);
bool km_cartridge_call_expr_with_value(KmCartridge*       cart,
                                       const char*        proc_expr,
                                       const KmHostValue* arg,
                                       char*              out_buf,
                                       size_t             out_cap,
                                       char*              err_buf,
                                       size_t             err_cap);
bool km_cartridge_eval_capture(KmCartridge* cart,
                               const char*  expr,
                               char*        result_buf,
                               size_t       result_cap,
                               char*        stdout_buf,
                               size_t       stdout_cap,
                               char*        stderr_buf,
                               size_t       stderr_cap,
                               char*        err_buf,
                               size_t       err_cap);
/* Runs one frame: km-update as many times as km/speed! and km/step! ask for (once by default), then km-draw. */
bool km_cartridge_step(KmCartridge* cart, float dt, bool rasterize, char* err_buf, size_t err_cap);
/* Gives the cartridge a console, which the `~` key opens over the running game; off by default. Call it before
 * loading, so that the cartridge can replace `help` and `editor`. While it is open, km_cartridge_step pauses the game,
 * hides input from it, and turns engine->mouse_captured off. Once a line has been evaluated, an error in a hook opens
 * the console instead of failing the step. */
bool km_cartridge_enable_console(KmCartridge* cart);
bool km_cartridge_console_is_open(const KmCartridge* cart);
/* The console's log and the line being typed; "" without a console. Valid until the next step. */
const char* km_cartridge_console_log(const KmCartridge* cart);
const char* km_cartridge_console_line(const KmCartridge* cart);
/* Evaluates a line as if it had been typed at the console, which need not be open: the result or error goes to the
 * log. Unlike a typed line, a hook it breaks still fails the step. False on an error, or without a console. */
bool km_cartridge_console_eval(KmCartridge* cart, const char* line, char* err_buf, size_t err_cap);
/* True once the cartridge has called `exit` or `emergency-exit` while loading, from a lifecycle hook, or at the
 * console; `out_code` gets the requested process status. From then on km_cartridge_step calls no more hooks. */
bool km_cartridge_exit_requested(const KmCartridge* cart, int* out_code);
bool km_cartridge_has_custom_shader(const KmCartridge* cart, const char** out_vert_src, const char** out_frag_src);

#endif /* KOMODO_KM_CARTRIDGE_H */
