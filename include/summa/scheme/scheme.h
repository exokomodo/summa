#ifndef SUMMA_SCHEME_H
#define SUMMA_SCHEME_H

#include <assert.h>
#include <ctype.h>
#include <errno.h>
#include <float.h>
#include <inttypes.h>
#include <limits.h>
#include <math.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#define SUMMA_ARRAY_IMPLEMENTATION
#include <summa/array/array.h>
#include <summa/bigint/bigint.h>
#define SUMMA_HASH_SET_IMPLEMENTATION
#include <summa/hash_set/hash_set.h>
#define SUMMA_REF_COUNT_IMPLEMENTATION
#include <summa/ref_count/ref_count.h>
#define SUMMA_STRING_IMPLEMENTATION
#include <summa/string/string.h>

#pragma region Error handling

typedef struct {
    bool        had;
    const char* message;
} SummaSchemeError;

typedef enum {
    SUMMA_ERR_GENERAL = 0,
    SUMMA_ERR_READ,
    SUMMA_ERR_FILE,
} SummaSchemeErrorKind;

#define summa_success() ((SummaSchemeError){.had = false})

#define summa_make_error(msg) \
    ((SummaSchemeError){      \
        .had     = true,      \
        .message = (msg),     \
    })

#pragma endregion Error handling

#pragma region Values

typedef struct SummaSchemeValue SummaSchemeValue;

/* Environments and pairs form potentially cyclic reference graphs, so both
 * participate in the unified trial-deletion collector. */
typedef struct SummaSchemeEnvironment_t*  SummaSchemeEnvironment;
typedef struct SummaSchemePair_t*         SummaSchemePair;
typedef struct SummaSchemeContinuation_t* SummaSchemeContinuation;
typedef struct SummaSchemeErrorObj_t*     SummaSchemeErrorObj;
typedef struct SummaSchemeParameter_t*    SummaSchemeParameter;
typedef struct SummaSchemePromise_t*      SummaSchemePromise;
typedef struct SummaSchemeRecordDesc_t*   SummaSchemeRecordDesc;
typedef struct SummaSchemeRecord_t*       SummaSchemeRecord;
typedef struct SummaSchemePort_t*         SummaSchemePort;
typedef struct SummaSchemeEnvSpec_t*      SummaSchemeEnvSpec;
typedef struct SummaSchemeLibRegistry_t*  SummaSchemeLibRegistry;

SUMMA_ARRAY_GENERATE_TYPE_DEF(SummaList, list, SummaSchemeValue)

/* ── Unified cycle collector node ────────────────────────────────────────── */

typedef enum {
    SUMMA_GC_ENV = 0,
    SUMMA_GC_PAIR,
    SUMMA_GC_LIST_PAYLOAD,
    SUMMA_GC_CONT_FRAME,
    SUMMA_GC_CONT,
    SUMMA_GC_WIND,
    SUMMA_GC_PARAM_FRAME,
    SUMMA_GC_HANDLER,
    SUMMA_GC_PROMISE,
    SUMMA_GC_PARAM,
    SUMMA_GC_ERROR_OBJ,
    SUMMA_GC_RECORD_DESC,
    SUMMA_GC_RECORD,
    SUMMA_GC_SYN_ID,
    SUMMA_GC_PORT,
    SUMMA_GC_ENV_SPEC,
    SUMMA_GC_LIB_REGISTRY,
} SummaSchemeGCNodeKind;

typedef struct SummaSchemeGCNode {
    SummaSchemeGCNodeKind     kind;
    void*                     payload_base; /* RefCount + 1 pointer for uniform RefCount lookup */
    struct SummaSchemeGCNode* registry_prev;
    struct SummaSchemeGCNode* registry_next;
    size_t                    trial_count;
    bool                      reachable;
} SummaSchemeGCNode;

/* Copying a value retains reference-counted payloads (pairs, vectors, strings,
 * closures, and counted procedure bodies) instead of deep-walking data spines.
 * Scalars and symbols copy directly. */
SummaSchemeError summa_scheme_value_copy(SummaSchemeValue* dest, const SummaSchemeValue* src);
bool             summa_scheme_value_equals(const SummaSchemeValue* left, const SummaSchemeValue* right);
void             summa_scheme_value_free(SummaSchemeValue* value);

/* ── Counted payloads ──────────────────────────────────────────────────────
 *
 * Vectors, strings, procedure bodies, and macro pattern/template lists use an
 * inline `RefCount` header (`handle - 1`). Counted lists additionally embed a
 * `SummaSchemeGCNode` so trial deletion traces shared containers without
 * losing cycles (GitHub issues #44 and #45).
 *
 * A `SummaList` passed to `summa_make_scheme_vector` must come from
 * `summa_scheme_list_make_*`. Uncounted `SummaList`s (e.g., native call
 * argument lists and manually constructed uncounted bodies) use plain
 * `summa_list_*`. */
SummaList summa_scheme_list_make_empty(void);
SummaList summa_scheme_list_make_with_capacity(size_t capacity);
SummaList summa_scheme_list_make(const SummaSchemeValue* values, size_t count);
SummaList summa_scheme_list_retain(SummaList list);
void      summa_scheme_list_release(SummaList list);

SummaString summa_scheme_string_make(const char* value);
SummaString summa_scheme_string_make_n(const char* value, size_t length);
SummaString summa_scheme_string_retain(SummaString string);
void        summa_scheme_string_release(SummaString string);

/* Pairs (`cons` cells). Both `summa_scheme_pair_make` and `_raw` move
 * ownership of `car` and `cdr` into the new pair. */
SummaSchemeValue summa_scheme_pair_make(SummaSchemeValue car, SummaSchemeValue cdr);
SummaSchemePair  summa_scheme_pair_make_raw(SummaSchemeValue car, SummaSchemeValue cdr);
SummaSchemePair  summa_scheme_pair_retain(SummaSchemePair pair);
void             summa_scheme_pair_release(SummaSchemePair pair);

/* Builds a proper cons list (`Null` when `count == 0`), moving `values[0..count-1]`
 * into the spine. Caller must not free `values` afterwards. */
SummaSchemeValue summa_scheme_list_from_array(const SummaSchemeValue* values, size_t count);

/* Returns true iff `value` is `()` or a finite proper pair chain; writes the
 * element count to `out_length` when non-null. Safe on circular structures. */
bool summa_scheme_is_proper_list(const SummaSchemeValue* value, size_t* out_length);

size_t summa_scheme_list_ref_count(SummaList list);
size_t summa_scheme_string_ref_count(SummaString string);
size_t summa_scheme_pair_ref_count(SummaSchemePair pair);

typedef enum {
    SummaSchemeBigIntType,
    SummaSchemeBooleanType,
    SummaSchemeBytevectorType,
    SummaSchemeCharacterType,
    SummaSchemeComplexType,
    SummaSchemeContinuationType,
    SummaSchemeEnvType,
    SummaSchemeEofType,
    SummaSchemeErrorObjType,
    SummaSchemeFloatingType,
    SummaSchemeIntegerType,
    SummaSchemeNullType,
    SummaSchemePairType,
    SummaSchemeParameterType,
    SummaSchemePortType,
    SummaSchemeProcedureType,
    SummaSchemePromiseType,
    SummaSchemeRationalType,
    SummaSchemeRecordDescType,
    SummaSchemeRecordType,
    SummaSchemeStringType,
    SummaSchemeSymbolType,
    SummaSchemeSynIdType,
    SummaSchemeSyntaxType,
    SummaSchemeUnspecifiedType,
    SummaSchemeValuesType,
    SummaSchemeVectorType,
} SummaSchemeValueType;

typedef struct {
    bool value;
} SummaSchemeBoolean;

#define summa_make_scheme_boolean(val) \
    ((SummaSchemeValue){.type = SummaSchemeBooleanType, .value.boolean = {.value = (val)}})

#define SUMMA_SCHEME_TRUE "#t"
#define SUMMA_SCHEME_FALSE "#f"

typedef struct {
    uint32_t value;
} SummaSchemeCharacter;

#define summa_make_scheme_character(val) \
    ((SummaSchemeValue){.type = SummaSchemeCharacterType, .value.character = {.value = (uint32_t)(val)}})

typedef struct {
    double value;
} SummaSchemeFloating;

#define summa_make_scheme_floating(val) \
    ((SummaSchemeValue){.type = SummaSchemeFloatingType, .value.floating = {.value = (val)}})

typedef struct {
    int64_t value;
} SummaSchemeInteger;

#define summa_make_scheme_integer(val) \
    ((SummaSchemeValue){.type = SummaSchemeIntegerType, .value.integer = {.value = (val)}})

typedef struct SummaSchemeBigIntData_t*   SummaSchemeBigIntData;
typedef struct SummaSchemeRationalData_t* SummaSchemeRationalData;
typedef struct SummaSchemeComplexData_t*  SummaSchemeComplexData;

typedef struct {
    SummaSchemeBigIntData value;
} SummaSchemeBigInt;

typedef struct {
    SummaSchemeRationalData value;
} SummaSchemeRational;

typedef struct {
    SummaSchemeComplexData value;
} SummaSchemeComplex;

SummaSchemeValue summa_scheme_make_rational_i64(int64_t num, int64_t den);
SummaSchemeValue summa_scheme_make_complex_i64(int64_t re_num, int64_t re_den, int64_t im_num, int64_t im_den);
bool             summa_scheme_number_to_double(const SummaSchemeValue* value, double* out);
bool             summa_scheme_number_to_i64(const SummaSchemeValue* value, int64_t* out);
char*            summa_scheme_number_to_cstr(const SummaSchemeValue* value, int radix);

typedef struct {
    uint8_t* data;
    size_t   length;
} SummaSchemeBytevectorData_t;

typedef SummaSchemeBytevectorData_t* SummaSchemeBytevectorData;

typedef struct {
    SummaSchemeBytevectorData value;
} SummaSchemeBytevector;

#define summa_make_scheme_bytevector(val) \
    ((SummaSchemeValue){.type = SummaSchemeBytevectorType, .value.bytevector = {.value = (val)}})

SummaSchemeBytevectorData summa_scheme_bytevector_make(size_t length, uint8_t fill);
SummaSchemeBytevectorData summa_scheme_bytevector_make_from_bytes(const uint8_t* bytes, size_t length);
SummaSchemeBytevectorData summa_scheme_bytevector_retain(SummaSchemeBytevectorData bv);
void                      summa_scheme_bytevector_release(SummaSchemeBytevectorData bv);
size_t                    summa_scheme_bytevector_ref_count(SummaSchemeBytevectorData bv);

#define summa_make_scheme_null() ((SummaSchemeValue){.type = SummaSchemeNullType})
#define summa_make_scheme_unspecified() ((SummaSchemeValue){.type = SummaSchemeUnspecifiedType})
#define summa_scheme_unspecified() summa_make_scheme_unspecified()
#define summa_make_scheme_pair(pair_) ((SummaSchemeValue){.type = SummaSchemePairType, .value.pair = (pair_)})

/* ── Interned names ──────────────────────────────────────────────────────── */
typedef struct SummaSchemeSymbolName_t SummaSchemeSymbolName_t;

struct SummaSchemeSymbolName_t {
    SummaSchemeSymbolName_t* next;
    SummaHashCode            hash;
    size_t                   length;
    char                     value[];
};

typedef const SummaSchemeSymbolName_t* SummaSchemeSymbolName;

SummaSchemeSymbolName summa_scheme_symbol_intern(const char* name);
size_t                summa_scheme_symbol_interned_count(void);

typedef struct SummaSchemeSynId_t* SummaSchemeSynId;

typedef struct {
    SummaSchemeSymbolName value;
    uint64_t              mark;
} SummaSchemeSymbol;

#define summa_make_scheme_symbol(val)                          \
    ((SummaSchemeValue){.type         = SummaSchemeSymbolType, \
                        .value.symbol = {.value = summa_scheme_symbol_intern(val), .mark = 0}})

#define summa_make_scheme_symbol_name(name_) \
    ((SummaSchemeValue){.type = SummaSchemeSymbolType, .value.symbol = {.value = (name_), .mark = 0}})

SUMMA_ARRAY_GENERATE_TYPE(SummaSchemeSymbolList, symbol_list, SummaSchemeSymbol)

typedef SummaSchemeError (*SummaSchemeNativeFn)(const SummaSchemeEnvironment env,
                                                const SummaList              args,
                                                void*                        userdata,
                                                SummaSchemeValue*            out);

typedef enum {
    SUMMA_SCHEME_PROC_NORMAL = 0,
    SUMMA_SCHEME_PROC_CASE_LAMBDA,
    SUMMA_SCHEME_PROC_RECORD_CTOR,
    SUMMA_SCHEME_PROC_RECORD_PRED,
    SUMMA_SCHEME_PROC_RECORD_GET,
    SUMMA_SCHEME_PROC_RECORD_SET,
    SUMMA_SCHEME_PROC_GUARD_HANDLER,
} SummaSchemeProcedureRole;

typedef struct {
    SummaSchemeSymbolName    name;
    SummaSchemeSymbolList    bindings;
    SummaSchemeSymbolName    rest_param;
    uint64_t                 rest_mark;
    SummaList                body;
    bool                     body_counted;
    SummaSchemeProcedureRole role;
    uint64_t                 proc_id;
    SummaSchemeEnvironment   closure;
    SummaSchemeNativeFn      native;
    void*                    native_userdata;
} SummaSchemeProcedure;

#define summa_make_scheme_procedure(name_, bindings_, body_)             \
    ((SummaSchemeValue){.type            = SummaSchemeProcedureType,     \
                        .value.procedure = {                             \
                            .name            = (name_),                  \
                            .bindings        = (bindings_),              \
                            .rest_param      = nullptr,                  \
                            .rest_mark       = 0,                        \
                            .body            = (body_),                  \
                            .body_counted    = false,                    \
                            .role            = SUMMA_SCHEME_PROC_NORMAL, \
                            .proc_id         = 0,                        \
                            .closure         = nullptr,                  \
                            .native          = nullptr,                  \
                            .native_userdata = nullptr,                  \
                        }})

#define summa_make_scheme_closure(name_, bindings_, body_, closure_)     \
    ((SummaSchemeValue){.type            = SummaSchemeProcedureType,     \
                        .value.procedure = {                             \
                            .name            = (name_),                  \
                            .bindings        = (bindings_),              \
                            .rest_param      = nullptr,                  \
                            .rest_mark       = 0,                        \
                            .body            = (body_),                  \
                            .body_counted    = false,                    \
                            .role            = SUMMA_SCHEME_PROC_NORMAL, \
                            .proc_id         = 0,                        \
                            .closure         = (closure_),               \
                            .native          = nullptr,                  \
                            .native_userdata = nullptr,                  \
                        }})

#define summa_make_scheme_native(name_, fn_, userdata_)                  \
    ((SummaSchemeValue){.type            = SummaSchemeProcedureType,     \
                        .value.procedure = {                             \
                            .name            = (name_),                  \
                            .bindings        = nullptr,                  \
                            .rest_param      = nullptr,                  \
                            .rest_mark       = 0,                        \
                            .body            = nullptr,                  \
                            .body_counted    = false,                    \
                            .role            = SUMMA_SCHEME_PROC_NORMAL, \
                            .proc_id         = 0,                        \
                            .closure         = nullptr,                  \
                            .native          = (fn_),                    \
                            .native_userdata = (userdata_),              \
                        }})

typedef struct {
    SummaString value;
} SummaSchemeString;

#define summa_make_scheme_string(val) \
    ((SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = summa_scheme_string_make(val)}})

typedef struct {
    SummaList value;
} SummaSchemeVector;

#define summa_make_scheme_vector(val) \
    ((SummaSchemeValue){.type = SummaSchemeVectorType, .value.vector = {.value = (val)}})

typedef enum {
    SUMMA_SYNTAX_MACRO = 0,
    SUMMA_SYNTAX_QUOTE,
    SUMMA_SYNTAX_QUASIQUOTE,
    SUMMA_SYNTAX_UNQUOTE,
    SUMMA_SYNTAX_UNQUOTE_SPLICING,
    SUMMA_SYNTAX_IF,
    SUMMA_SYNTAX_DEFINE,
    SUMMA_SYNTAX_DEFINE_VALUES,
    SUMMA_SYNTAX_SET,
    SUMMA_SYNTAX_LAMBDA,
    SUMMA_SYNTAX_CASE_LAMBDA,
    SUMMA_SYNTAX_BEGIN,
    SUMMA_SYNTAX_LET,
    SUMMA_SYNTAX_LET_STAR,
    SUMMA_SYNTAX_LETREC,
    SUMMA_SYNTAX_LETREC_STAR,
    SUMMA_SYNTAX_LET_VALUES,
    SUMMA_SYNTAX_LET_STAR_VALUES,
    SUMMA_SYNTAX_COND,
    SUMMA_SYNTAX_CASE,
    SUMMA_SYNTAX_AND,
    SUMMA_SYNTAX_OR,
    SUMMA_SYNTAX_WHEN,
    SUMMA_SYNTAX_UNLESS,
    SUMMA_SYNTAX_DO,
    SUMMA_SYNTAX_DELAY,
    SUMMA_SYNTAX_DELAY_FORCE,
    SUMMA_SYNTAX_PARAMETERIZE,
    SUMMA_SYNTAX_GUARD,
    SUMMA_SYNTAX_DEFINE_RECORD_TYPE,
    SUMMA_SYNTAX_DEFINE_SYNTAX,
    SUMMA_SYNTAX_LET_SYNTAX,
    SUMMA_SYNTAX_LETREC_SYNTAX,
    SUMMA_SYNTAX_SYNTAX_ERROR,
    SUMMA_SYNTAX_SYNTAX_RULES,
    SUMMA_SYNTAX_ELSE,
    SUMMA_SYNTAX_ARROW,
    SUMMA_SYNTAX_UNDERSCORE,
    SUMMA_SYNTAX_ELLIPSIS,
    SUMMA_SYNTAX_COND_EXPAND,
    SUMMA_SYNTAX_INCLUDE,
    SUMMA_SYNTAX_INCLUDE_CI,
    SUMMA_SYNTAX_DEFINE_LIBRARY,
    SUMMA_SYNTAX_IMPORT,
} SummaSchemeBuiltinFormId;

typedef struct {
    SummaSchemeSymbolName    name;
    SummaSchemeEnvironment   def_env;
    SummaList                literals;
    SummaList                patterns;
    SummaList                templates;
    bool                     payloads_counted;
    SummaSchemeBuiltinFormId form_id;
} SummaSchemeSyntax;

#define summa_make_scheme_syntax(name_, def_env_, literals_, patterns_, templates_) \
    ((SummaSchemeValue){.type         = SummaSchemeSyntaxType,                      \
                        .value.syntax = {                                           \
                            .name             = (name_),                            \
                            .def_env          = (def_env_),                         \
                            .literals         = (literals_),                        \
                            .patterns         = (patterns_),                        \
                            .templates        = (templates_),                       \
                            .payloads_counted = false,                              \
                            .form_id          = SUMMA_SYNTAX_MACRO,                 \
                        }})

#define summa_make_scheme_builtin_syntax(name_, id_)           \
    ((SummaSchemeValue){.type         = SummaSchemeSyntaxType, \
                        .value.syntax = {                      \
                            .name             = (name_),       \
                            .def_env          = nullptr,       \
                            .literals         = nullptr,       \
                            .patterns         = nullptr,       \
                            .templates        = nullptr,       \
                            .payloads_counted = false,         \
                            .form_id          = (id_),         \
                        }})

typedef union {
    SummaSchemeBigInt       bigint;
    SummaSchemeBoolean      boolean;
    SummaSchemeBytevector   bytevector;
    SummaSchemeCharacter    character;
    SummaSchemeComplex      complex_value;
    SummaSchemeContinuation continuation;
    SummaSchemeEnvSpec      env_spec;
    SummaSchemeErrorObj     error_obj;
    SummaSchemeFloating     floating;
    SummaSchemeInteger      integer;
    SummaSchemePair         pair;
    SummaSchemeParameter    parameter;
    SummaSchemePort         port;
    SummaSchemeProcedure    procedure;
    SummaSchemePromise      promise;
    SummaSchemeRational     rational;
    SummaSchemeRecordDesc   record_desc;
    SummaSchemeRecord       record;
    SummaSchemeString       string;
    SummaSchemeSymbol       symbol;
    SummaSchemeSynId        syn_id;
    SummaSchemeSyntax       syntax;
    SummaList               values_list;
    SummaSchemeVector       vector;
} SummaSchemeValueUnion;

#define summa_make_scheme_eof() ((SummaSchemeValue){.type = SummaSchemeEofType})
#define summa_make_scheme_port(port_) ((SummaSchemeValue){.type = SummaSchemePortType, .value.port = (port_)})
#define summa_make_scheme_env_spec(spec_) ((SummaSchemeValue){.type = SummaSchemeEnvType, .value.env_spec = (spec_)})

struct SummaSchemeValue {
    SummaSchemeValueType  type;
    SummaSchemeValueUnion value;
};

struct SummaSchemePair_t {
    SummaSchemeGCNode gc;
    SummaSchemeValue  car;
    SummaSchemeValue  cdr;
};

typedef struct {
    SummaList_t       list; /* Must stay first for `(RefCount)(void*)list - 1` layout. */
    SummaSchemeGCNode gc;
} SummaSchemeCountedList_t;

SUMMA_ARRAY_GENERATE_TYPE_IMPL(SummaList, list, SummaSchemeValue)

typedef struct {
    SummaSchemeSymbolName name;
    uint64_t              mark;
    SummaSchemeValue      value;
} SummaSchemeBinding;

#define summa_scheme_binding_make(name_, value_)      \
    (SummaSchemeBinding) {                            \
        .name = (name_), .mark = 0, .value = (value_) \
    }

#define summa_scheme_binding_make_marked(name_, mark_, value_) \
    (SummaSchemeBinding) {                                     \
        .name = (name_), .mark = (mark_), .value = (value_)    \
    }

SUMMA_ARRAY_GENERATE_TYPE(SummaSchemeBindingList, binding_list, SummaSchemeBinding)

struct SummaSchemeEnvironment_t {
    SummaSchemeGCNode        gc;
    SummaSchemeBindingList_t bindings;
    SummaSchemeEnvironment   parent;
    SummaSchemeLibRegistry   lib_registry;
    bool                     immutable;
};

SummaSchemeEnvironment summa_scheme_environment_make(SummaSchemeEnvironment parent);
SummaSchemeEnvironment summa_scheme_environment_make_global(void);
SummaSchemeEnvironment summa_scheme_environment_make_with_capacity(SummaSchemeEnvironment parent, size_t count);
void                   summa_scheme_environment_reserve(SummaSchemeEnvironment env, size_t count);

SummaSchemeEnvironment summa_scheme_environment_acquire(const SummaSchemeEnvironment env);
void                   summa_scheme_environment_release(const SummaSchemeEnvironment env);
void                   summa_scheme_environment_free(const SummaSchemeEnvironment env);

size_t summa_scheme_environment_live_count(void);
size_t summa_scheme_gc_live_count(void);
size_t summa_scheme_collect_cycles(void);

void summa_scheme_environment_init_global(SummaSchemeEnvironment env);
void summa_scheme_environment_add_library_path(SummaSchemeEnvironment env, const char* dir_path);

#define summa_scheme_environment_make_empty() summa_scheme_environment_make(nullptr)

SummaSchemeError summa_scheme_environment_set(const SummaSchemeEnvironment env, SummaSchemeBinding newBinding);

SummaSchemeError summa_scheme_environment_get(const SummaSchemeEnvironment env,
                                              const SummaSchemeSymbol      symbol,
                                              SummaSchemeBinding*          out);

SummaSchemeError summa_scheme_environment_get_name(const SummaSchemeEnvironment env,
                                                   const SummaSchemeSymbolName  name,
                                                   SummaSchemeBinding*          out);

SummaSchemeError summa_scheme_environment_get_owner(const SummaSchemeEnvironment env,
                                                    const SummaSchemeSymbolName  name,
                                                    SummaSchemeBinding*          out,
                                                    SummaSchemeEnvironment*      out_owner);

SummaSchemeError summa_scheme_environment_assign(const SummaSchemeEnvironment env,
                                                 const SummaSchemeSymbolName  name,
                                                 SummaSchemeValue             value);

bool summa_scheme_truthy(const SummaSchemeValue* value);

#pragma endregion Values

#pragma region REPL

SummaSchemeError
summa_scheme_read(const SummaSchemeEnvironment env, const char* input, const char** rest, SummaSchemeValue* out);

SummaSchemeError summa_scheme_read_escape(const char* input, const char** rest, char* out);

SummaSchemeError
summa_scheme_evaluate(const SummaSchemeEnvironment env, const SummaSchemeValue in, SummaSchemeValue* out);

SummaSchemeError summa_scheme_environment_define_native(SummaSchemeEnvironment env,
                                                        const char*            name,
                                                        SummaSchemeNativeFn    fn,
                                                        void*                  userdata);

SummaSchemeError summa_scheme_call_procedure(SummaSchemeEnvironment env,
                                             SummaSchemeProcedure   proc,
                                             const SummaList        args,
                                             SummaSchemeValue*      out);

SummaSchemeError summa_scheme_eval_cstr(SummaSchemeEnvironment env, const char* input, SummaSchemeValue* out);

SummaSchemeError summa_scheme_print(const SummaSchemeValue value, FILE* out);
SummaSchemeError summa_scheme_display(const SummaSchemeValue value, FILE* out);

void summa_scheme_set_output(FILE* out);
void summa_scheme_set_command_line(int argc, const char* const* argv);
void summa_scheme_set_env_vars(const char* const* envp);
bool summa_scheme_did_exit(int* out_code);
void summa_scheme_clear_exit(void);

#define SUMMA_SCHEME_MACRO_MAX_DEPTH 128
#define SUMMA_SCHEME_MAX_DEPTH 2000
#define SUMMA_SCHEME_READ_MAX_DEPTH 200

#pragma endregion REPL

#endif

#ifdef SUMMA_SCHEME_IMPLEMENTATION

#define SUMMA_BIGINT_IMPLEMENTATION
#include <summa/bigint/bigint.h>

#define ERROR_MESSAGE_LENGTH 1024
char ERROR_MESSAGE[ERROR_MESSAGE_LENGTH];

#pragma region Interned names

#define SUMMA_SCHEME_SYMBOL_MIN_BUCKETS 64

static SummaSchemeSymbolName_t** SUMMA_SCHEME_SYMBOL_BUCKETS      = nullptr;
static size_t                    SUMMA_SCHEME_SYMBOL_BUCKET_COUNT = 0;
static size_t                    SUMMA_SCHEME_SYMBOL_COUNT        = 0;

size_t summa_scheme_symbol_interned_count(void) {
    return SUMMA_SCHEME_SYMBOL_COUNT;
}

static void summa_scheme_symbols_ensure(void);

static SummaSchemeSymbolName SUMMA_SCHEME_SYMBOL_LAMBDA     = nullptr;
static SummaSchemeSymbolName SUMMA_SCHEME_SYMBOL_ELLIPSIS   = nullptr;
static SummaSchemeSymbolName SUMMA_SCHEME_SYMBOL_UNDERSCORE = nullptr;

static FILE*                SUMMA_SCHEME_OUTPUT           = nullptr;
static uint64_t             SUMMA_SCHEME_HYG_MARK_COUNTER = 0;
static uint64_t             SUMMA_SCHEME_PROC_ID_COUNTER  = 0;
static int                  SUMMA_SCHEME_CMD_ARGC         = 0;
static const char* const*   SUMMA_SCHEME_CMD_ARGV         = nullptr;
static const char* const*   SUMMA_SCHEME_ENVP             = nullptr;
static bool                 SUMMA_SCHEME_EXITED           = false;
static int                  SUMMA_SCHEME_EXIT_CODE        = 0;
static SummaSchemeErrorKind SUMMA_SCHEME_LAST_ERR_KIND    = SUMMA_ERR_GENERAL;

void summa_scheme_set_output(FILE* out) {
    SUMMA_SCHEME_OUTPUT = out;
}

void summa_scheme_set_command_line(int argc, const char* const* argv) {
    SUMMA_SCHEME_CMD_ARGC = argc;
    SUMMA_SCHEME_CMD_ARGV = argv;
}

void summa_scheme_set_env_vars(const char* const* envp) {
    SUMMA_SCHEME_ENVP = envp;
}

bool summa_scheme_did_exit(int* out_code) {
    if (out_code) {
        *out_code = SUMMA_SCHEME_EXIT_CODE;
    }
    return SUMMA_SCHEME_EXITED;
}

void summa_scheme_clear_exit(void) {
    SUMMA_SCHEME_EXITED    = false;
    SUMMA_SCHEME_EXIT_CODE = 0;
}

static SummaSchemeError summa_make_read_error(const char* msg) {
    SUMMA_SCHEME_LAST_ERR_KIND = SUMMA_ERR_READ;
    return summa_make_error(msg);
}

static SummaSchemeError summa_make_file_error(const char* msg) {
    SUMMA_SCHEME_LAST_ERR_KIND = SUMMA_ERR_FILE;
    return summa_make_error(msg);
}

static void summa_scheme_symbol_table_grow(void) {
    const size_t next_count =
        SUMMA_SCHEME_SYMBOL_BUCKET_COUNT ? SUMMA_SCHEME_SYMBOL_BUCKET_COUNT * 2 : SUMMA_SCHEME_SYMBOL_MIN_BUCKETS;
    SummaSchemeSymbolName_t** const next_buckets = calloc(next_count, sizeof(SummaSchemeSymbolName_t*));
    assert(next_buckets);

    for (size_t i = 0; i < SUMMA_SCHEME_SYMBOL_BUCKET_COUNT; i++) {
        SummaSchemeSymbolName_t* entry = SUMMA_SCHEME_SYMBOL_BUCKETS[i];
        while (entry) {
            SummaSchemeSymbolName_t* const following = entry->next;
            const size_t                   index     = (size_t)entry->hash & (next_count - 1);
            entry->next                              = next_buckets[index];
            next_buckets[index]                      = entry;
            entry                                    = following;
        }
    }

    free(SUMMA_SCHEME_SYMBOL_BUCKETS);
    SUMMA_SCHEME_SYMBOL_BUCKETS      = next_buckets;
    SUMMA_SCHEME_SYMBOL_BUCKET_COUNT = next_count;
}

SummaSchemeSymbolName summa_scheme_symbol_intern(const char* name) {
    summa_scheme_symbols_ensure();

    if (SUMMA_SCHEME_SYMBOL_BUCKET_COUNT == 0) {
        summa_scheme_symbol_table_grow();
    }

    const size_t        length = strlen(name);
    const SummaHashCode hash   = summa_hash(name, length);
    const size_t        index  = (size_t)hash & (SUMMA_SCHEME_SYMBOL_BUCKET_COUNT - 1);

    for (SummaSchemeSymbolName_t* entry = SUMMA_SCHEME_SYMBOL_BUCKETS[index]; entry; entry = entry->next) {
        if (entry->hash == hash && entry->length == length && memcmp(entry->value, name, length) == 0) {
            return entry;
        }
    }

    SummaSchemeSymbolName_t* const entry = malloc(sizeof(SummaSchemeSymbolName_t) + length + 1);
    assert(entry);
    entry->hash   = hash;
    entry->length = length;
    memcpy(entry->value, name, length + 1);
    entry->next                        = SUMMA_SCHEME_SYMBOL_BUCKETS[index];
    SUMMA_SCHEME_SYMBOL_BUCKETS[index] = entry;
    SUMMA_SCHEME_SYMBOL_COUNT++;

    if (SUMMA_SCHEME_SYMBOL_COUNT > SUMMA_SCHEME_SYMBOL_BUCKET_COUNT) {
        summa_scheme_symbol_table_grow();
    }
    return entry;
}

#pragma endregion Interned names

/* Forward declarations for internal helpers. */
static SummaList             summa_scheme_counted_body_retain(SummaList body);
static void                  summa_scheme_counted_body_release(SummaList body);
static SummaSchemeSymbolList summa_scheme_symbol_list_retain(SummaSchemeSymbolList bindings);
static void                  summa_scheme_symbol_list_release(SummaSchemeSymbolList bindings);

SummaSchemeError summa_scheme_procedure_dispatch(SummaSchemeEnvironment env,
                                                 SummaSchemeProcedure   proc,
                                                 const SummaList        args,
                                                 SummaSchemeValue*      out);
SummaSchemeError summa_scheme_procedure_dispatch_global(SummaSchemeEnvironment env,
                                                        SummaSchemeProcedure   proc,
                                                        const SummaList        args,
                                                        SummaSchemeValue*      out);
void             summa_scheme_argument_list_free(SummaList args);
static void      summa_scheme_list_free_deep(SummaList list);

/* ── UTF-8 and Unicode helpers ──────────────────────────────────────────── */

static bool summa_scheme_scalar_valid(uint32_t cp) {
    return cp <= 0x10FFFFu && (cp < 0xD800u || cp > 0xDFFFu);
}

static size_t summa_scheme_utf8_encode(uint32_t cp, char out[4]) {
    if (!summa_scheme_scalar_valid(cp)) {
        return 0;
    }
    if (cp <= 0x7Fu) {
        out[0] = (char)cp;
        return 1;
    }
    if (cp <= 0x7FFu) {
        out[0] = (char)(0xC0u | (cp >> 6));
        out[1] = (char)(0x80u | (cp & 0x3Fu));
        return 2;
    }
    if (cp <= 0xFFFFu) {
        out[0] = (char)(0xE0u | (cp >> 12));
        out[1] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
        out[2] = (char)(0x80u | (cp & 0x3Fu));
        return 3;
    }
    out[0] = (char)(0xF0u | (cp >> 18));
    out[1] = (char)(0x80u | ((cp >> 12) & 0x3Fu));
    out[2] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
    out[3] = (char)(0x80u | (cp & 0x3Fu));
    return 4;
}

static bool summa_scheme_utf8_decode_strict(const char* p, size_t avail, uint32_t* out_cp, size_t* out_len) {
    if (avail == 0) {
        return false;
    }
    const unsigned char b0 = (unsigned char)p[0];
    if (b0 <= 0x7Fu) {
        *out_cp  = b0;
        *out_len = 1;
        return true;
    }
    if ((b0 & 0xE0u) == 0xC0u) {
        if (avail < 2) {
            return false;
        }
        const unsigned char b1 = (unsigned char)p[1];
        if ((b1 & 0xC0u) != 0x80u) {
            return false;
        }
        const uint32_t cp = ((uint32_t)(b0 & 0x1Fu) << 6) | (uint32_t)(b1 & 0x3Fu);
        if (cp < 0x80u) {
            return false;
        }
        *out_cp  = cp;
        *out_len = 2;
        return true;
    }
    if ((b0 & 0xF0u) == 0xE0u) {
        if (avail < 3) {
            return false;
        }
        const unsigned char b1 = (unsigned char)p[1];
        const unsigned char b2 = (unsigned char)p[2];
        if ((b1 & 0xC0u) != 0x80u || (b2 & 0xC0u) != 0x80u) {
            return false;
        }
        const uint32_t cp = ((uint32_t)(b0 & 0x0Fu) << 12) | ((uint32_t)(b1 & 0x3Fu) << 6) | (uint32_t)(b2 & 0x3Fu);
        if (cp < 0x800u || !summa_scheme_scalar_valid(cp)) {
            return false;
        }
        *out_cp  = cp;
        *out_len = 3;
        return true;
    }
    if ((b0 & 0xF8u) == 0xF0u) {
        if (avail < 4) {
            return false;
        }
        const unsigned char b1 = (unsigned char)p[1];
        const unsigned char b2 = (unsigned char)p[2];
        const unsigned char b3 = (unsigned char)p[3];
        if ((b1 & 0xC0u) != 0x80u || (b2 & 0xC0u) != 0x80u || (b3 & 0xC0u) != 0x80u) {
            return false;
        }
        const uint32_t cp = ((uint32_t)(b0 & 0x07u) << 18) | ((uint32_t)(b1 & 0x3Fu) << 12) |
                            ((uint32_t)(b2 & 0x3Fu) << 6) | (uint32_t)(b3 & 0x3Fu);
        if (cp < 0x10000u || !summa_scheme_scalar_valid(cp)) {
            return false;
        }
        *out_cp  = cp;
        *out_len = 4;
        return true;
    }
    return false;
}

static size_t summa_scheme_utf8_decode_one(const char* p, size_t avail, uint32_t* out_cp) {
    size_t clen = 0;
    if (summa_scheme_utf8_decode_strict(p, avail, out_cp, &clen)) {
        return clen;
    }
    *out_cp = avail > 0 ? (unsigned char)p[0] : 0u;
    return avail > 0 ? 1u : 0u;
}

static size_t summa_scheme_utf8_len(const char* s, size_t bytes) {
    size_t count = 0;
    size_t i     = 0;
    while (i < bytes) {
        uint32_t cp = 0;
        i += summa_scheme_utf8_decode_one(s + i, bytes - i, &cp);
        count++;
    }
    return count;
}

static size_t summa_scheme_utf8_offset(const char* s, size_t bytes, size_t cp_index) {
    size_t count = 0;
    size_t i     = 0;
    while (i < bytes && count < cp_index) {
        uint32_t cp = 0;
        i += summa_scheme_utf8_decode_one(s + i, bytes - i, &cp);
        count++;
    }
    return i;
}

typedef struct {
    uint32_t from;
    uint32_t to;
} SummaSchemeCharPair;

/* Single-codepoint lowercase -> uppercase overrides outside uniform blocks. */
static const SummaSchemeCharPair SUMMA_SCHEME_UNICODE_UPPER_EXT[] = {
    {0x00B5u, 0x039Cu}, /* µ -> Μ */
    {0x00FFu, 0x0178u}, /* ÿ -> Ÿ */
    {0x0131u, 0x0049u}, /* ı -> I */
    {0x017Fu, 0x0053u}, /* ſ -> S */
    {0x0192u, 0x0191u}, /* ƒ -> Ƒ */
    {0x03C2u, 0x03A3u}, /* ς -> Σ */
};

/* Single-codepoint uppercase -> lowercase overrides outside uniform blocks. */
static const SummaSchemeCharPair SUMMA_SCHEME_UNICODE_LOWER_EXT[] = {
    {0x0130u, 0x0069u}, /* İ -> i (single-char form) */
    {0x0178u, 0x00FFu}, /* Ÿ -> ÿ */
    {0x0191u, 0x0192u}, /* Ƒ -> ƒ */
    {0x039Cu, 0x03BCu}, /* Μ -> μ */
};

static const struct {
    uint32_t lo;
    uint32_t hi;
} SUMMA_SCHEME_UNICODE_DIGIT_RANGES[] = {
    {0x0030u, 0x0039u}, /* ASCII 0-9 */
    {0x0660u, 0x0669u}, /* Arabic-Indic */
    {0x06F0u, 0x06F9u}, /* Extended Arabic-Indic */
    {0x07C0u, 0x07C9u}, /* NKo */
    {0x0966u, 0x096Fu}, /* Devanagari */
    {0x09E6u, 0x09EFu}, /* Bengali */
    {0x0A66u, 0x0A6Fu}, /* Gurmukhi */
    {0x0AE6u, 0x0AEFu}, /* Gujarati */
    {0x0B66u, 0x0B6Fu}, /* Oriya */
    {0x0BE6u, 0x0BEFu}, /* Tamil */
    {0x0C66u, 0x0C6Fu}, /* Telugu */
    {0x0CE6u, 0x0CEFu}, /* Kannada */
    {0x0D66u, 0x0D6Fu}, /* Malayalam */
    {0x0E50u, 0x0E59u}, /* Thai */
    {0x0ED0u, 0x0ED9u}, /* Lao */
    {0x0F20u, 0x0F29u}, /* Tibetan */
    {0x1040u, 0x1049u}, /* Myanmar */
    {0xFF10u, 0xFF19u}, /* Fullwidth */
};

static int summa_scheme_char_digit_value(uint32_t cp) {
    for (size_t i = 0; i < sizeof(SUMMA_SCHEME_UNICODE_DIGIT_RANGES) / sizeof(SUMMA_SCHEME_UNICODE_DIGIT_RANGES[0]);
         i++) {
        if (cp >= SUMMA_SCHEME_UNICODE_DIGIT_RANGES[i].lo && cp <= SUMMA_SCHEME_UNICODE_DIGIT_RANGES[i].hi) {
            return (int)(cp - SUMMA_SCHEME_UNICODE_DIGIT_RANGES[i].lo);
        }
    }
    return -1;
}

static bool summa_scheme_char_is_whitespace(uint32_t cp) {
    if (cp == 0x20u || (cp >= 0x09u && cp <= 0x0Du)) {
        return true;
    }
    return cp == 0x0085u || cp == 0x00A0u || cp == 0x1680u || (cp >= 0x2000u && cp <= 0x200Au) || cp == 0x2028u ||
           cp == 0x2029u || cp == 0x202Fu || cp == 0x205Fu || cp == 0x3000u;
}

static bool summa_scheme_char_is_upper(uint32_t cp) {
    if (cp >= 'A' && cp <= 'Z') {
        return true;
    }
    if ((cp >= 0x00C0u && cp <= 0x00D6u) || (cp >= 0x00D8u && cp <= 0x00DEu)) {
        return true;
    }
    if (cp >= 0x0100u && cp <= 0x017Eu && (cp & 1u) == 0u && cp != 0x0138u) {
        if (cp < 0x0138u || (cp >= 0x014Au && cp <= 0x0176u)) {
            return true;
        }
    }
    if (cp >= 0x0139u && cp <= 0x0147u && (cp & 1u) == 1u) {
        return true;
    }
    if (cp == 0x0130u || cp == 0x0178u || cp == 0x0179u || cp == 0x017Bu || cp == 0x017Du) {
        return true;
    }
    if ((cp >= 0x0391u && cp <= 0x03A1u) || (cp >= 0x03A3u && cp <= 0x03ABu)) {
        return true;
    }
    if (cp >= 0x0400u && cp <= 0x042Fu) {
        return true;
    }
    return false;
}

static bool summa_scheme_char_is_lower(uint32_t cp) {
    if (cp >= 'a' && cp <= 'z') {
        return true;
    }
    if ((cp >= 0x00E0u && cp <= 0x00F6u) || (cp >= 0x00F8u && cp <= 0x00FEu) || cp == 0x00DFu || cp == 0x00FFu ||
        cp == 0x00B5u) {
        return true;
    }
    if (cp >= 0x0101u && cp <= 0x017Fu) {
        if (cp <= 0x0137u && (cp & 1u) == 1u) {
            return true;
        }
        if (cp == 0x0131u || cp == 0x0138u || cp == 0x017Fu) {
            return true;
        }
        if (cp >= 0x013Au && cp <= 0x0148u && (cp & 1u) == 0u) {
            return true;
        }
        if (cp >= 0x014Bu && cp <= 0x0177u && (cp & 1u) == 1u) {
            return true;
        }
        if (cp == 0x017Au || cp == 0x017Cu || cp == 0x017Eu) {
            return true;
        }
    }
    if (cp >= 0x03B1u && cp <= 0x03CBu && cp != 0x03A2u) {
        return true;
    }
    if (cp >= 0x0430u && cp <= 0x045Fu) {
        return true;
    }
    return false;
}

static bool summa_scheme_char_is_alphabetic(uint32_t cp) {
    if (summa_scheme_char_is_upper(cp) || summa_scheme_char_is_lower(cp)) {
        return true;
    }
    return cp == 0x00AAu || cp == 0x00BAu || (cp >= 0x0180u && cp <= 0x02B8u) || (cp >= 0x0386u && cp <= 0x03CEu) ||
           (cp >= 0x0400u && cp <= 0x04FFu) || (cp >= 0x05D0u && cp <= 0x05EAu) || (cp >= 0x0620u && cp <= 0x064Au) ||
           (cp >= 0x3041u && cp <= 0x3096u) || (cp >= 0x30A1u && cp <= 0x30FAu) || (cp >= 0x4E00u && cp <= 0x9FFFu);
}

static uint32_t summa_scheme_char_upcase(uint32_t cp) {
    if (cp >= 'a' && cp <= 'z') {
        return cp - 32u;
    }
    if ((cp >= 0x00E0u && cp <= 0x00F6u) || (cp >= 0x00F8u && cp <= 0x00FEu)) {
        return cp - 32u;
    }
    for (size_t i = 0; i < sizeof(SUMMA_SCHEME_UNICODE_UPPER_EXT) / sizeof(SUMMA_SCHEME_UNICODE_UPPER_EXT[0]); i++) {
        if (SUMMA_SCHEME_UNICODE_UPPER_EXT[i].from == cp) {
            return SUMMA_SCHEME_UNICODE_UPPER_EXT[i].to;
        }
    }
    if ((cp >= 0x0101u && cp <= 0x0137u && (cp & 1u) == 1u) || (cp >= 0x014Bu && cp <= 0x0177u && (cp & 1u) == 1u)) {
        return cp - 1u;
    }
    if ((cp >= 0x013Au && cp <= 0x0148u && (cp & 1u) == 0u) || cp == 0x017Au || cp == 0x017Cu || cp == 0x017Eu) {
        return cp - 1u;
    }
    if ((cp >= 0x03B1u && cp <= 0x03C1u) || (cp >= 0x03C3u && cp <= 0x03CBu)) {
        return cp - 32u;
    }
    if (cp >= 0x0430u && cp <= 0x044Fu) {
        return cp - 32u;
    }
    if (cp >= 0x0450u && cp <= 0x045Fu) {
        return cp - 80u;
    }
    return cp;
}

static uint32_t summa_scheme_char_downcase(uint32_t cp) {
    if (cp >= 'A' && cp <= 'Z') {
        return cp + 32u;
    }
    if ((cp >= 0x00C0u && cp <= 0x00D6u) || (cp >= 0x00D8u && cp <= 0x00DEu)) {
        return cp + 32u;
    }
    for (size_t i = 0; i < sizeof(SUMMA_SCHEME_UNICODE_LOWER_EXT) / sizeof(SUMMA_SCHEME_UNICODE_LOWER_EXT[0]); i++) {
        if (SUMMA_SCHEME_UNICODE_LOWER_EXT[i].from == cp) {
            return SUMMA_SCHEME_UNICODE_LOWER_EXT[i].to;
        }
    }
    if ((cp >= 0x0100u && cp <= 0x0136u && (cp & 1u) == 0u) || (cp >= 0x014Au && cp <= 0x0176u && (cp & 1u) == 0u)) {
        return cp + 1u;
    }
    if ((cp >= 0x0139u && cp <= 0x0147u && (cp & 1u) == 1u) || cp == 0x0179u || cp == 0x017Bu || cp == 0x017Du) {
        return cp + 1u;
    }
    if ((cp >= 0x0391u && cp <= 0x03A1u) || (cp >= 0x03A3u && cp <= 0x03ABu)) {
        return cp + 32u;
    }
    if (cp >= 0x0410u && cp <= 0x042Fu) {
        return cp + 32u;
    }
    if (cp >= 0x0400u && cp <= 0x040Fu) {
        return cp + 80u;
    }
    return cp;
}

static uint32_t summa_scheme_char_foldcase(uint32_t cp) {
    if (cp == 0x03C2u) { /* ς -> σ */
        return 0x03C3u;
    }
    if (cp == 0x00DFu || cp == 0x0130u) { /* Multi-char folds stay unchanged in single-char char-foldcase per R7RS */
        return cp;
    }
    return summa_scheme_char_downcase(cp);
}

static size_t summa_scheme_char_to_upper_full(uint32_t cp, uint32_t out[3]) {
    if (cp == 0x00DFu) {
        out[0] = 'S';
        out[1] = 'S';
        return 2;
    }
    out[0] = summa_scheme_char_upcase(cp);
    return 1;
}

static size_t summa_scheme_char_to_lower_full(uint32_t cp, bool is_final_sigma, uint32_t out[3]) {
    if (cp == 0x0130u) {
        out[0] = 'i';
        out[1] = 0x0307u;
        return 2;
    }
    if (cp == 0x03A3u && is_final_sigma) {
        out[0] = 0x03C2u;
        return 1;
    }
    out[0] = summa_scheme_char_downcase(cp);
    return 1;
}

static size_t summa_scheme_char_to_fold_full(uint32_t cp, uint32_t out[3]) {
    if (cp == 0x00DFu) {
        out[0] = 's';
        out[1] = 's';
        return 2;
    }
    if (cp == 0x0130u) {
        out[0] = 'i';
        out[1] = 0x0307u;
        return 2;
    }
    out[0] = summa_scheme_char_foldcase(cp);
    return 1;
}

static const char* summa_scheme_char_name(uint32_t cp) {
    switch (cp) {
    case 0x00u:
        return "null";
    case 0x07u:
        return "alarm";
    case 0x08u:
        return "backspace";
    case 0x09u:
        return "tab";
    case 0x0Au:
        return "newline";
    case 0x0Du:
        return "return";
    case 0x1Bu:
        return "escape";
    case 0x20u:
        return "space";
    case 0x7Fu:
        return "delete";
    default:
        return nullptr;
    }
}

/* ── Exact numeric representation & checked helpers ───────────────────── */

typedef struct {
    bool          is_exact;
    SummaBigInt_t num;
    SummaBigInt_t den;
    double        inexact;
} SummaSchemeReal;

struct SummaSchemeBigIntData_t {
    SummaBigInt_t value;
};

struct SummaSchemeRationalData_t {
    SummaBigInt_t num;
    SummaBigInt_t den;
};

struct SummaSchemeComplexData_t {
    SummaSchemeReal real;
    SummaSchemeReal imag;
};

static SummaSchemeValue summa_scheme_make_bigint_move(SummaBigInt val);
static SummaSchemeValue summa_scheme_make_rational_move(SummaBigInt num, SummaBigInt den);
static SummaSchemeValue summa_scheme_make_integer_move(SummaBigInt val);
static SummaSchemeValue summa_scheme_value_from_real_move(SummaSchemeReal* r);
static SummaSchemeValue summa_scheme_make_complex_parts_move(SummaSchemeReal* re, SummaSchemeReal* im);
static SummaSchemeValue summa_scheme_make_inexact_complex(double re, double im);

static uint64_t summa_i64_abs_u64(int64_t x) {
    return x < 0 ? (0ULL - (uint64_t)x) : (uint64_t)x;
}

static bool summa_scheme_i64_add_checked(int64_t a, int64_t b, int64_t* out) {
    if ((b > 0 && a > INT64_MAX - b) || (b < 0 && a < INT64_MIN - b)) {
        return false;
    }
    *out = (int64_t)((uint64_t)a + (uint64_t)b);
    return true;
}

static bool summa_scheme_i64_sub_checked(int64_t a, int64_t b, int64_t* out) {
    if ((b < 0 && a > INT64_MAX + b) || (b > 0 && a < INT64_MIN + b)) {
        return false;
    }
    *out = (int64_t)((uint64_t)a - (uint64_t)b);
    return true;
}

static bool summa_scheme_i64_mul_checked(int64_t a, int64_t b, int64_t* out) {
    const uint64_t ua = summa_i64_abs_u64(a);
    const uint64_t ub = summa_i64_abs_u64(b);
    if (ua == 0ULL || ub == 0ULL) {
        *out = 0;
        return true;
    }
    const bool     neg   = ((a < 0) != (b < 0));
    const uint64_t limit = neg ? ((uint64_t)INT64_MAX + 1ULL) : (uint64_t)INT64_MAX;
    if (ua > limit / ub) {
        return false;
    }
    const uint64_t prod = ua * ub;
    *out                = neg ? ((prod == (uint64_t)INT64_MAX + 1ULL) ? INT64_MIN : -(int64_t)prod) : (int64_t)prod;
    return true;
}

static void summa_scheme_real_dispose(SummaSchemeReal* r) {
    if (r->is_exact) {
        summa_bigint_dispose(&r->num);
        summa_bigint_dispose(&r->den);
        r->is_exact = false;
    }
    r->inexact = 0.0;
}

static SummaSchemeReal summa_scheme_real_from_double(double d) {
    return (SummaSchemeReal){.is_exact = false, .inexact = d};
}

static void summa_scheme_real_init_i64(SummaSchemeReal* out, int64_t x) {
    *out = (SummaSchemeReal){.is_exact = true};
    summa_bigint_init_i64(&out->num, x);
    summa_bigint_init_i64(&out->den, 1);
}

static bool summa_scheme_real_init_copy(SummaSchemeReal* out, const SummaSchemeReal* src) {
    if (!src->is_exact) {
        *out = summa_scheme_real_from_double(src->inexact);
        return true;
    }
    *out = (SummaSchemeReal){.is_exact = true};
    if (!summa_bigint_init_copy(&out->num, &src->num) || !summa_bigint_init_copy(&out->den, &src->den)) {
        summa_scheme_real_dispose(out);
        return false;
    }
    return true;
}

static void summa_scheme_real_move(SummaSchemeReal* dest, SummaSchemeReal* src) {
    if (dest == src) {
        return;
    }
    summa_scheme_real_dispose(dest);
    if (!src->is_exact) {
        dest->is_exact = false;
        dest->inexact  = src->inexact;
        src->inexact   = 0.0;
        return;
    }
    dest->is_exact = true;
    summa_bigint_move(&dest->num, &src->num);
    summa_bigint_move(&dest->den, &src->den);
    src->is_exact = false;
    src->inexact  = 0.0;
}

static bool summa_scheme_real_reduce_move(
    const char* name, SummaBigInt_t* num, SummaBigInt_t* den, SummaSchemeReal* out, SummaSchemeError* err) {
    if (summa_bigint_is_zero(den)) {
        summa_bigint_dispose(num);
        summa_bigint_dispose(den);
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - division by zero", name);
        *err = summa_make_error(ERROR_MESSAGE);
        return false;
    }
    SummaSchemeReal res = {};
    if (summa_bigint_is_zero(num)) {
        summa_bigint_dispose(num);
        summa_bigint_dispose(den);
        summa_scheme_real_init_i64(&res, 0);
        summa_scheme_real_move(out, &res);
        return true;
    }
    const bool neg  = (num->negative != den->negative);
    num->negative   = false;
    den->negative   = false;
    SummaBigInt_t g = {};
    if (!summa_bigint_gcd(&g, num, den)) {
        summa_bigint_dispose(&g);
        summa_bigint_dispose(num);
        summa_bigint_dispose(den);
        *err = summa_make_error("out of memory");
        return false;
    }
    res.is_exact = true;
    if (summa_bigint_is_one(&g)) {
        summa_bigint_move(&res.num, num);
        summa_bigint_move(&res.den, den);
    } else {
        const bool ok = summa_bigint_divmod(num, nullptr, num, &g) && summa_bigint_divmod(den, nullptr, den, &g);
        if (!ok) {
            summa_bigint_dispose(&g);
            summa_bigint_dispose(num);
            summa_bigint_dispose(den);
            summa_scheme_real_dispose(&res);
            *err = summa_make_error("out of memory");
            return false;
        }
        summa_bigint_move(&res.num, num);
        summa_bigint_move(&res.den, den);
    }
    summa_bigint_dispose(&g);
    res.num.negative = neg && !summa_bigint_is_zero(&res.num);
    summa_scheme_real_move(out, &res);
    return true;
}

static bool summa_scheme_real_exact_from_double(double d, SummaSchemeReal* out) {
    if (!isfinite(d)) {
        return false;
    }
    SummaSchemeReal res = {.is_exact = true};
    if (!summa_bigint_from_double_exact(d, &res.num, &res.den)) {
        summa_scheme_real_dispose(&res);
        return false;
    }
    summa_scheme_real_move(out, &res);
    return true;
}

static double summa_scheme_real_to_double(const SummaSchemeReal* r) {
    if (!r->is_exact) {
        return r->inexact;
    }
    return summa_bigint_div_to_double(&r->num, &r->den);
}

static bool summa_scheme_real_is_zero(const SummaSchemeReal* r) {
    return r->is_exact ? summa_bigint_is_zero(&r->num) : (r->inexact == 0.0);
}

static void summa_scheme_real_init_from_value(SummaSchemeReal* out, const SummaSchemeValue* value) {
    if (value->type == SummaSchemeIntegerType) {
        summa_scheme_real_init_i64(out, value->value.integer.value);
        return;
    }
    if (value->type == SummaSchemeBigIntType) {
        *out = (SummaSchemeReal){.is_exact = true};
        summa_bigint_init_copy(&out->num, &value->value.bigint.value->value);
        summa_bigint_init_i64(&out->den, 1);
        return;
    }
    if (value->type == SummaSchemeRationalType) {
        *out = (SummaSchemeReal){.is_exact = true};
        summa_bigint_init_copy(&out->num, &value->value.rational.value->num);
        summa_bigint_init_copy(&out->den, &value->value.rational.value->den);
        return;
    }
    *out = summa_scheme_real_from_double(value->value.floating.value);
}

static void
summa_scheme_value_to_complex(const SummaSchemeValue* value, SummaSchemeReal* out_re, SummaSchemeReal* out_im) {
    if (value->type == SummaSchemeComplexType) {
        summa_scheme_real_init_copy(out_re, &value->value.complex_value.value->real);
        summa_scheme_real_init_copy(out_im, &value->value.complex_value.value->imag);
        return;
    }
    summa_scheme_real_init_from_value(out_re, value);
    summa_scheme_real_init_i64(out_im, 0);
}

static int summa_scheme_real_cmp(const SummaSchemeReal* a, const SummaSchemeReal* b) {
    if (a->is_exact && b->is_exact) {
        if (summa_bigint_is_one(&a->den) && summa_bigint_is_one(&b->den)) {
            return summa_bigint_cmp(&a->num, &b->num);
        }
        SummaBigInt_t lhs = {};
        SummaBigInt_t rhs = {};
        int           c   = 0;
        if (summa_bigint_mul(&lhs, &a->num, &b->den) && summa_bigint_mul(&rhs, &b->num, &a->den)) {
            c = summa_bigint_cmp(&lhs, &rhs);
        }
        summa_bigint_dispose(&lhs);
        summa_bigint_dispose(&rhs);
        return c;
    }
    if (!a->is_exact && !b->is_exact) {
        const double x = a->inexact;
        const double y = b->inexact;
        if (isnan(x) || isnan(y)) {
            return -2;
        }
        return x < y ? -1 : (x > y ? 1 : 0);
    }
    if (a->is_exact) {
        return summa_bigint_rational_cmp_double(&a->num, &a->den, b->inexact);
    }
    const int c = summa_bigint_rational_cmp_double(&b->num, &b->den, a->inexact);
    return c == -2 ? -2 : -c;
}

static uint64_t summa_scheme_exact_isqrt(uint64_t n) {
    uint64_t res = 0;
    uint64_t bit = 1ULL << 62;
    while (bit > n) {
        bit >>= 2;
    }
    while (bit != 0) {
        if (n >= res + bit) {
            n -= res + bit;
            res = (res >> 1) + bit;
        } else {
            res >>= 1;
        }
        bit >>= 2;
    }
    return res;
}

static void summa_scheme_format_double(double d, char* buf, size_t cap) {
    if (isnan(d)) {
        snprintf(buf, cap, "+nan.0");
        return;
    }
    if (isinf(d)) {
        snprintf(buf, cap, d > 0.0 ? "+inf.0" : "-inf.0");
        return;
    }
    if (d == 0.0) {
        snprintf(buf, cap, signbit(d) ? "-0.0" : "0.0");
        return;
    }
    for (int prec = 1; prec <= 17; prec++) {
        snprintf(buf, cap, "%.*g", prec, d);
        char*        end    = nullptr;
        const double parsed = strtod(buf, &end);
        if (parsed == d && signbit(parsed) == signbit(d)) {
            break;
        }
    }
    if (strchr(buf, '.') == nullptr && strchr(buf, 'e') == nullptr && strchr(buf, 'E') == nullptr) {
        const size_t len = strlen(buf);
        if (len + 3 <= cap) {
            buf[len]     = '.';
            buf[len + 1] = '0';
            buf[len + 2] = '\0';
        }
    }
}

static void summa_scheme_format_u64_radix(uint64_t val, int radix, char* buf, size_t cap) {
    char   tmp[72];
    size_t n = 0;
    if (val == 0) {
        tmp[n++] = '0';
    } else {
        while (val > 0 && n < sizeof(tmp)) {
            const unsigned d = (unsigned)(val % (uint64_t)radix);
            tmp[n++]         = (char)(d < 10u ? ('0' + d) : ('a' + (d - 10u)));
            val /= (uint64_t)radix;
        }
    }
    size_t pos = 0;
    while (n > 0 && pos + 1 < cap) {
        buf[pos++] = tmp[--n];
    }
    buf[pos] = '\0';
}

static void summa_scheme_format_i64_radix(int64_t val, int radix, char* buf, size_t cap) {
    size_t pos = 0;
    if (val < 0 && pos + 1 < cap) {
        buf[pos++] = '-';
    }
    summa_scheme_format_u64_radix(summa_i64_abs_u64(val), radix, buf + pos, cap - pos);
}

static char* summa_scheme_cstr_dup(const char* s) {
    const size_t n = strlen(s);
    char*        p = malloc(n + 1u);
    if (p) {
        memcpy(p, s, n + 1u);
    }
    return p;
}

static char* summa_scheme_format_ratio_cstr(const SummaBigInt_t* num, const SummaBigInt_t* den, int radix) {
    char* nstr = summa_bigint_to_string(num, radix);
    if (!nstr) {
        return nullptr;
    }
    if (summa_bigint_is_one(den)) {
        return nstr;
    }
    char* dstr = summa_bigint_to_string(den, radix);
    if (!dstr) {
        free(nstr);
        return nullptr;
    }
    const size_t nlen = strlen(nstr);
    const size_t dlen = strlen(dstr);
    char*        out  = malloc(nlen + 1u + dlen + 1u);
    if (out) {
        memcpy(out, nstr, nlen);
        out[nlen] = '/';
        memcpy(out + nlen + 1u, dstr, dlen + 1u);
    }
    free(nstr);
    free(dstr);
    return out;
}

static char* summa_scheme_real_to_cstr(const SummaSchemeReal* r, int radix) {
    if (!r->is_exact) {
        if (radix != 10) {
            return nullptr;
        }
        char buf[64];
        summa_scheme_format_double(r->inexact, buf, sizeof(buf));
        return summa_scheme_cstr_dup(buf);
    }
    return summa_scheme_format_ratio_cstr(&r->num, &r->den, radix);
}

char* summa_scheme_number_to_cstr(const SummaSchemeValue* v, int radix) {
    if (!v || (radix != 2 && radix != 8 && radix != 10 && radix != 16)) {
        return nullptr;
    }
    switch (v->type) {
    case SummaSchemeIntegerType: {
        char buf[80];
        summa_scheme_format_i64_radix(v->value.integer.value, radix, buf, sizeof(buf));
        return summa_scheme_cstr_dup(buf);
    }
    case SummaSchemeBigIntType: {
        return summa_bigint_to_string(&v->value.bigint.value->value, radix);
    }
    case SummaSchemeRationalType: {
        return summa_scheme_format_ratio_cstr(&v->value.rational.value->num, &v->value.rational.value->den, radix);
    }
    case SummaSchemeFloatingType: {
        if (radix != 10) {
            return nullptr;
        }
        char buf[64];
        summa_scheme_format_double(v->value.floating.value, buf, sizeof(buf));
        return summa_scheme_cstr_dup(buf);
    }
    case SummaSchemeComplexType: {
        const SummaSchemeComplexData c = v->value.complex_value.value;
        if (radix != 10 && (!c->real.is_exact || !c->imag.is_exact)) {
            return nullptr;
        }
        char* re_str = summa_scheme_real_to_cstr(&c->real, radix);
        char* im_str = summa_scheme_real_to_cstr(&c->imag, radix);
        if (!re_str || !im_str) {
            free(re_str);
            free(im_str);
            return nullptr;
        }
        const size_t rlen     = strlen(re_str);
        const size_t ilen     = strlen(im_str);
        const bool   has_sign = (im_str[0] == '+' || im_str[0] == '-');
        const size_t total    = rlen + (has_sign ? 0u : 1u) + ilen + 2u;
        char*        out      = malloc(total);
        if (out) {
            size_t pos = 0u;
            memcpy(out + pos, re_str, rlen);
            pos += rlen;
            if (!has_sign) {
                out[pos++] = '+';
            }
            memcpy(out + pos, im_str, ilen);
            pos += ilen;
            out[pos++] = 'i';
            out[pos]   = '\0';
        }
        free(re_str);
        free(im_str);
        return out;
    }
    default:
        return nullptr;
    }
}

static bool
summa_scheme_parse_number(const char* str, size_t len, int default_radix, bool* out_bad_prefix, SummaSchemeValue* out);

/* ── Proper-list view over cons cells ───────────────────────────────────── */

#define SUMMA_SCHEME_FORM_INLINE_CAP 8

typedef struct {
    const SummaSchemeValue*  inline_ptrs[SUMMA_SCHEME_FORM_INLINE_CAP];
    const SummaSchemeValue** ptrs;
    size_t                   length;
} SummaSchemeFormView;

static void summa_scheme_form_view_dispose(SummaSchemeFormView* view) {
    if (view->ptrs && view->ptrs != view->inline_ptrs) {
        free(view->ptrs);
    }
    view->ptrs   = nullptr;
    view->length = 0;
}

static SummaSchemeError summa_scheme_flatten_list_view(const SummaSchemeValue*  list_val,
                                                       SummaSchemeFormView*     out,
                                                       const SummaSchemeValue** out_tail,
                                                       const char*              cycle_err,
                                                       const char*              improper_err) {
    out->ptrs   = out->inline_ptrs;
    out->length = 0;
    size_t cap  = SUMMA_SCHEME_FORM_INLINE_CAP;

    const SummaSchemeValue* slow         = list_val;
    const SummaSchemeValue* fast         = list_val;
    bool                    advance_slow = false;

    const SummaSchemeValue* cur = list_val;
    while (cur->type == SummaSchemePairType && cur->value.pair) {
        if (out->length == cap) {
            size_t                   next_cap = cap * 2;
            const SummaSchemeValue** grown    = (out->ptrs == out->inline_ptrs)
                                                    ? malloc(next_cap * sizeof(*grown))
                                                    : realloc(out->ptrs, next_cap * sizeof(*grown));
            assert(grown);
            if (out->ptrs == out->inline_ptrs) {
                memcpy(grown, out->inline_ptrs, cap * sizeof(*grown));
            }
            out->ptrs = grown;
            cap       = next_cap;
        }
        out->ptrs[out->length++] = &cur->value.pair->car;
        cur                      = &cur->value.pair->cdr;

        if (fast->type == SummaSchemePairType && fast->value.pair) {
            fast = &fast->value.pair->cdr;
        }
        if (advance_slow) {
            if (slow->type == SummaSchemePairType && slow->value.pair) {
                slow = &slow->value.pair->cdr;
            }
            if (fast->type == SummaSchemePairType && slow->type == SummaSchemePairType &&
                fast->value.pair == slow->value.pair) {
                summa_scheme_form_view_dispose(out);
                return summa_make_error(cycle_err);
            }
        }
        advance_slow = !advance_slow;
    }

    if (out_tail) {
        *out_tail = cur;
        return summa_success();
    }
    if (cur->type != SummaSchemeNullType) {
        summa_scheme_form_view_dispose(out);
        return summa_make_error(improper_err);
    }
    return summa_success();
}

static SummaSchemeError summa_scheme_form_view_init(const SummaSchemeValue* form, SummaSchemeFormView* out) {
    return summa_scheme_flatten_list_view(
        form, out, nullptr, "Circular list in expression position", "Improper list in expression position");
}

static SummaSchemeError summa_scheme_macro_expand(const SummaSchemeEnvironment use_env,
                                                  SummaSchemeSyntax            syntax,
                                                  const SummaSchemeFormView*   form,
                                                  const SummaSchemeValue*      raw_form,
                                                  SummaSchemeValue*            out);

static SummaSchemeError summa_scheme_eval_cek(const SummaSchemeEnvironment env,
                                              const SummaSchemeValue*      entry_expr,
                                              const SummaSchemeProcedure*  entry_proc,
                                              const SummaList              entry_args,
                                              SummaSchemeValue*            out);

typedef enum {
    SummaSchemeReadModeInitial,
    SummaSchemeReadModePlus,
    SummaSchemeReadModeMinus,
    SummaSchemeReadModePeriod,
    SummaSchemeReadModeInteger,
    SummaSchemeReadModeFloating,
    SummaSchemeReadModeSymbol,
    SummaSchemeReadModeString,
} SummaSchemeReadMode;

typedef enum {
    SummaSchemeReadDatumValue, /* `*out` holds the datum. */
    SummaSchemeReadDatumClose, /* A `)`, already consumed. */
    SummaSchemeReadDatumEnd,   /* Input held nothing but atmosphere. */
} SummaSchemeReadDatumKind;

typedef struct {
    int64_t          id;
    SummaSchemeValue val;
} SummaSchemeReadLabel;

typedef struct {
    bool                  fold_case;
    SummaSchemeReadLabel* labels;
    size_t                label_len;
    size_t                label_cap;
    int64_t*              pending;
    size_t                pending_len;
    size_t                pending_cap;
    bool                  any_container_label;
} SummaSchemeReadState;

static void summa_scheme_read_state_clear_labels(SummaSchemeReadState* st, bool collect_if_cycles) {
    for (size_t i = 0; i < st->label_len; i++) {
        summa_scheme_value_free(&st->labels[i].val);
    }
    st->label_len   = 0;
    st->pending_len = 0;
    if (collect_if_cycles && st->any_container_label) {
        summa_scheme_collect_cycles();
    }
    st->any_container_label = false;
}

static void summa_scheme_read_state_dispose(SummaSchemeReadState* st, bool collect_if_cycles) {
    summa_scheme_read_state_clear_labels(st, collect_if_cycles);
    free(st->labels);
    free(st->pending);
    st->labels      = nullptr;
    st->pending     = nullptr;
    st->label_cap   = 0;
    st->pending_cap = 0;
}

static bool summa_scheme_read_state_has_label(const SummaSchemeReadState* st, int64_t id, SummaSchemeValue* out) {
    for (size_t i = 0; i < st->label_len; i++) {
        if (st->labels[i].id == id) {
            if (out) {
                summa_scheme_value_copy(out, &st->labels[i].val);
            }
            return true;
        }
    }
    return false;
}

static SummaSchemeError summa_scheme_read_state_push_pending(SummaSchemeReadState* st, int64_t id) {
    if (summa_scheme_read_state_has_label(st, id, nullptr)) {
        return summa_make_error("summa_scheme_read - duplicate datum label");
    }
    for (size_t i = 0; i < st->pending_len; i++) {
        if (st->pending[i] == id) {
            return summa_make_error("summa_scheme_read - duplicate datum label");
        }
    }
    if (st->pending_len == st->pending_cap) {
        st->pending_cap = st->pending_cap ? st->pending_cap * 2 : 8;
        st->pending     = realloc(st->pending, st->pending_cap * sizeof(*st->pending));
        assert(st->pending);
    }
    st->pending[st->pending_len++] = id;
    return summa_success();
}

static SummaSchemeError summa_scheme_read_state_bind_label(SummaSchemeReadState*   st,
                                                           int64_t                 id,
                                                           const SummaSchemeValue* val,
                                                           bool                    is_container) {
    if (summa_scheme_read_state_has_label(st, id, nullptr)) {
        return summa_make_error("summa_scheme_read - duplicate datum label");
    }
    if (st->label_len == st->label_cap) {
        st->label_cap = st->label_cap ? st->label_cap * 2 : 16;
        st->labels    = realloc(st->labels, st->label_cap * sizeof(*st->labels));
        assert(st->labels);
    }
    SummaSchemeValue copy = {};
    summa_scheme_value_copy(&copy, val);
    st->labels[st->label_len++] = (SummaSchemeReadLabel){.id = id, .val = copy};
    if (is_container) {
        st->any_container_label = true;
    }
    return summa_success();
}

static SummaSchemeError summa_scheme_read_state_flush_pending(SummaSchemeReadState*   st,
                                                              size_t                  mark,
                                                              const SummaSchemeValue* val,
                                                              bool                    is_container) {
    for (size_t i = mark; i < st->pending_len; i++) {
        const SummaSchemeError err = summa_scheme_read_state_bind_label(st, st->pending[i], val, is_container);
        if (err.had) {
            return err;
        }
    }
    st->pending_len = mark;
    return summa_success();
}

static bool summa_scheme_read_is_delimiter(char c) {
    return c == '\0' || isspace((unsigned char)c) || c == '(' || c == ')' || c == '"' || c == ';' || c == '|';
}

static bool summa_scheme_read_is_delimiter_utf8(const char* p) {
    if (summa_scheme_read_is_delimiter(p[0])) {
        return true;
    }
    if ((unsigned char)p[0] >= 0x80u) {
        uint32_t cp   = 0;
        size_t   clen = 0;
        if (summa_scheme_utf8_decode_strict(p, strlen(p), &cp, &clen)) {
            return summa_scheme_char_is_whitespace(cp);
        }
    }
    return false;
}

static bool summa_scheme_read_ieq(const char* a, const char* b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i])) {
            return false;
        }
    }
    return true;
}

static SummaSchemeError summa_scheme_read_datum_state(const char*               input,
                                                      const char**              rest,
                                                      SummaSchemeReadState*     state,
                                                      SummaSchemeValue*         out,
                                                      SummaSchemeReadDatumKind* kind,
                                                      size_t                    depth);

static SummaSchemeError
summa_scheme_read_skip_atmosphere_ex(const char** io_cursor, SummaSchemeReadState* state, size_t depth) {
    const char* p = *io_cursor;
    for (;;) {
        while (*p) {
            if (isspace((unsigned char)*p)) {
                p++;
                continue;
            }
            if ((unsigned char)*p >= 0x80u) {
                uint32_t cp   = 0;
                size_t   clen = 0;
                if (summa_scheme_utf8_decode_strict(p, strlen(p), &cp, &clen) && summa_scheme_char_is_whitespace(cp)) {
                    p += clen;
                    continue;
                }
            }
            break;
        }
        if (*p == ';') {
            while (*p && *p != '\n') {
                p++;
            }
            continue;
        }
        if (p[0] == '#' && p[1] == '|') {
            p += 2;
            size_t nesting = 1;
            while (*p && nesting > 0) {
                if (p[0] == '#' && p[1] == '|') {
                    nesting++;
                    p += 2;
                } else if (p[0] == '|' && p[1] == '#') {
                    nesting--;
                    p += 2;
                } else {
                    p++;
                }
            }
            if (nesting > 0) {
                return summa_make_error("summa_scheme_read - unterminated block comment '#|'");
            }
            continue;
        }
        if (p[0] == '#' && p[1] == ';') {
            p += 2;
            if (depth + 1 > SUMMA_SCHEME_READ_MAX_DEPTH) {
                return summa_make_error("summa_scheme_read - nesting is too deep");
            }
            SummaSchemeValue         skipped = {};
            SummaSchemeReadDatumKind skind   = SummaSchemeReadDatumValue;
            const SummaSchemeError   serr = summa_scheme_read_datum_state(p, &p, state, &skipped, &skind, depth + 1);
            if (serr.had) {
                return serr;
            }
            if (skind != SummaSchemeReadDatumValue) {
                return summa_make_error("summa_scheme_read - expected datum after datum comment '#;'");
            }
            summa_scheme_value_free(&skipped);
            continue;
        }
        if (p[0] == '#' && p[1] == '!') {
            if (summa_scheme_read_ieq(p + 2, "fold-case", 9) && summa_scheme_read_is_delimiter_utf8(p + 11)) {
                state->fold_case = true;
                p += 11;
                continue;
            }
            if (summa_scheme_read_ieq(p + 2, "no-fold-case", 12) && summa_scheme_read_is_delimiter_utf8(p + 14)) {
                state->fold_case = false;
                p += 14;
                continue;
            }
        }
        *io_cursor = p;
        return summa_success();
    }
}

SummaSchemeError summa_scheme_read_escape(const char* input, const char** rest, char* out) {
    if (input[0] != '\\') {
        return summa_make_error("summa_scheme_read_escape - input does not start with an escape");
    }

    size_t i     = 1;
    char   value = input[i];
    switch (value) {
    case '\0': {
        return summa_make_error("summa_scheme_read_escape - escape character had no character beyond");
    }
    case 'a': {
        value = '\a';
    } break;
    case 'b': {
        value = '\b';
    } break;
    case 't': {
        value = '\t';
    } break;
    case 'n': {
        value = '\n';
    } break;
    case 'r': {
        value = '\r';
    } break;
    case '"':
    case '\\':
    case '|': {
    } break;
    case 'x': {
        unsigned code   = 0;
        size_t   digits = 0;
        while (isxdigit((unsigned char)input[i + 1])) {
            const char digit = input[++i];
            code = code * 16 +
                   (unsigned)(isdigit((unsigned char)digit) ? digit - '0' : tolower((unsigned char)digit) - 'a' + 10);
            digits++;
            if (code > 0xFF) {
                return summa_make_error("summa_scheme_read_escape - \\x escape is out of byte range");
            }
        }
        if (digits == 0 || input[i + 1] != ';') {
            return summa_make_error("summa_scheme_read_escape - \\x escape wants hex digits then ';'");
        }
        i++;
        if (code == 0) {
            return summa_make_error("summa_scheme_read_escape - \\x escape cannot produce a null character");
        }
        value = (char)code;
    } break;
    default: {
        return summa_make_error("summa_scheme_read_escape - unknown string escape");
    }
    }

    *out = value;
    if (rest) {
        *rest = input + i + 1;
    }
    return summa_success();
}

static int summa_scheme_digit_in_radix(char c, int radix) {
    if (c >= '0' && c <= '9') {
        const int d = c - '0';
        return d < radix ? d : -1;
    }
    if (radix == 16) {
        if (c >= 'a' && c <= 'f') {
            return c - 'a' + 10;
        }
        if (c >= 'A' && c <= 'F') {
            return c - 'A' + 10;
        }
    }
    return -1;
}

static bool summa_scheme_is_exponent_marker(char c) {
    return c == 'e' || c == 'E' || c == 's' || c == 'S' || c == 'f' || c == 'F' || c == 'd' || c == 'D' || c == 'l' ||
           c == 'L';
}

static bool summa_scheme_parse_real_part(const char*      s,
                                         size_t           len,
                                         size_t*          io_pos,
                                         int              radix,
                                         int              exactness,
                                         bool*            out_has_sign,
                                         bool*            out_any_inexact,
                                         SummaSchemeReal* out_real) {
    size_t p = *io_pos;
    if (p >= len) {
        return false;
    }

    /* Check <infnan>: +inf.0 / -inf.0 / +nan.0 / -nan.0 */
    if (p + 6 <= len && (s[p] == '+' || s[p] == '-')) {
        const bool is_neg = (s[p] == '-');
        const bool is_inf = summa_scheme_read_ieq(s + p + 1, "inf.0", 5);
        const bool is_nan = summa_scheme_read_ieq(s + p + 1, "nan.0", 5);
        if (is_inf || is_nan) {
            const size_t after = p + 6;
            if (after == len || s[after] == '+' || s[after] == '-' || s[after] == '@' || s[after] == 'i' ||
                s[after] == 'I') {
                if (exactness == 1) {
                    return false;
                }
                *out_has_sign    = true;
                *out_any_inexact = true;
                *io_pos          = after;
                *out_real        = summa_scheme_real_from_double(is_nan ? NAN : (is_neg ? -INFINITY : INFINITY));
                return true;
            }
        }
    }

    bool has_sign = false;
    bool neg      = false;
    if (s[p] == '+' || s[p] == '-') {
        has_sign = true;
        neg      = (s[p] == '-');
        p++;
    }
    if (p >= len) {
        return false;
    }

    const size_t int_start = p;
    while (p < len && summa_scheme_digit_in_radix(s[p], radix) >= 0) {
        p++;
    }
    const size_t int_end = p;

    if (p < len && s[p] == '/') {
        if (int_end == int_start) {
            return false;
        }
        p++;
        const size_t den_start = p;
        while (p < len && summa_scheme_digit_in_radix(s[p], radix) >= 0) {
            p++;
        }
        if (p == den_start) {
            return false;
        }
        if (p < len && s[p] != '+' && s[p] != '-' && s[p] != '@' && s[p] != 'i' && s[p] != 'I') {
            return false;
        }

        SummaBigInt_t num_bi = {};
        SummaBigInt_t den_bi = {};
        if (!summa_bigint_from_string(&num_bi, s + int_start, int_end - int_start, radix) ||
            !summa_bigint_from_string(&den_bi, s + den_start, p - den_start, radix) || summa_bigint_is_zero(&den_bi)) {
            summa_bigint_dispose(&num_bi);
            summa_bigint_dispose(&den_bi);
            return false;
        }
        if (neg && !summa_bigint_is_zero(&num_bi)) {
            num_bi.negative = true;
        }
        *out_has_sign = has_sign;
        *io_pos       = p;
        if (exactness == 2) {
            *out_any_inexact = true;
            const double val = summa_bigint_div_to_double(&num_bi, &den_bi);
            summa_bigint_dispose(&num_bi);
            summa_bigint_dispose(&den_bi);
            *out_real = summa_scheme_real_from_double(val);
            return true;
        }
        SummaSchemeError rerr = summa_success();
        if (!summa_scheme_real_reduce_move("read", &num_bi, &den_bi, out_real, &rerr)) {
            return false;
        }
        return true;
    }

    const bool has_dot    = (radix == 10 && p < len && s[p] == '.');
    size_t     frac_start = p;
    size_t     frac_end   = p;
    if (has_dot) {
        p++;
        frac_start = p;
        while (p < len && isdigit((unsigned char)s[p])) {
            p++;
        }
        frac_end = p;
    }
    if (int_end == int_start && frac_end == frac_start) {
        return false;
    }

    const bool has_exp   = (radix == 10 && p < len && summa_scheme_is_exponent_marker(s[p]));
    bool       exp_neg   = false;
    size_t     exp_start = p;
    size_t     exp_end   = p;
    if (has_exp) {
        p++;
        if (p < len && (s[p] == '+' || s[p] == '-')) {
            exp_neg = (s[p] == '-');
            p++;
        }
        exp_start = p;
        while (p < len && isdigit((unsigned char)s[p])) {
            p++;
        }
        exp_end = p;
        if (exp_end == exp_start) {
            return false;
        }
    }

    if (p < len && s[p] != '+' && s[p] != '-' && s[p] != '@' && s[p] != 'i' && s[p] != 'I') {
        return false;
    }

    if (has_dot || has_exp) {
        const size_t need = (neg ? 1u : 0u) + (int_end - int_start) + (has_dot ? (1u + frac_end - frac_start) : 0u) +
                            (has_exp ? (2u + exp_end - exp_start) : 0u) + 1u;
        char         sbuf[256];
        char*        dbuf = need <= sizeof(sbuf) ? sbuf : malloc(need);
        if (!dbuf) {
            return false;
        }
        size_t di = 0;
        if (neg) {
            dbuf[di++] = '-';
        }
        for (size_t k = int_start; k < int_end; k++) {
            dbuf[di++] = s[k];
        }
        if (has_dot) {
            dbuf[di++] = '.';
            for (size_t k = frac_start; k < frac_end; k++) {
                dbuf[di++] = s[k];
            }
        }
        if (has_exp) {
            dbuf[di++] = 'e';
            if (exp_neg) {
                dbuf[di++] = '-';
            }
            for (size_t k = exp_start; k < exp_end; k++) {
                dbuf[di++] = s[k];
            }
        }
        dbuf[di]         = '\0';
        char*        end = nullptr;
        const double dv  = strtod(dbuf, &end);
        const bool   ok  = (end != nullptr && end != dbuf && *end == '\0');
        if (dbuf != sbuf) {
            free(dbuf);
        }
        if (!ok) {
            return false;
        }

        *out_has_sign = has_sign;
        *io_pos       = p;

        if (exactness == 1) {
            int64_t exp_val = 0;
            bool    exp_ok  = true;
            for (size_t k = exp_start; k < exp_end; k++) {
                if (exp_val > 100000) {
                    exp_ok = false;
                    break;
                }
                exp_val = exp_val * 10 + (s[k] - '0');
            }
            if (exp_neg) {
                exp_val = -exp_val;
            }
            const int64_t frac_len = (int64_t)(frac_end - frac_start);
            const int64_t scale10  = exp_val - frac_len;
            SummaBigInt_t mant     = {};
            bool          mant_ok  = exp_ok;
            uint32_t      chunk    = 0u;
            uint32_t      cmul     = 1u;
            for (int pass = 0; pass < 2 && mant_ok; pass++) {
                const size_t sa = (pass == 0) ? int_start : frac_start;
                const size_t sb = (pass == 0) ? int_end : frac_end;
                for (size_t k = sa; k < sb; k++) {
                    const uint32_t dg = (uint32_t)(s[k] - '0');
                    if (cmul <= UINT32_MAX / 10u) {
                        chunk = chunk * 10u + dg;
                        cmul *= 10u;
                    } else {
                        if (!summa_bigint_mul_u32(&mant, &mant, cmul) || !summa_bigint_add_u32(&mant, &mant, chunk)) {
                            mant_ok = false;
                            break;
                        }
                        chunk = dg;
                        cmul  = 10u;
                    }
                }
            }
            if (mant_ok && cmul > 1u) {
                mant_ok = summa_bigint_mul_u32(&mant, &mant, cmul) && summa_bigint_add_u32(&mant, &mant, chunk);
            }
            if (mant_ok && summa_bigint_is_zero(&mant)) {
                summa_bigint_dispose(&mant);
                summa_scheme_real_init_i64(out_real, 0);
                return true;
            }
            if (mant_ok && scale10 >= -100000 && scale10 <= 100000) {
                SummaBigInt_t den_bi = {};
                summa_bigint_init_i64(&den_bi, 1);
                bool scale_ok = true;
                if (scale10 != 0) {
                    SummaBigInt_t  ten   = {};
                    SummaBigInt_t  p10   = {};
                    const uint64_t abs_s = (uint64_t)(scale10 < 0 ? -scale10 : scale10);
                    summa_bigint_init_i64(&ten, 10);
                    if (!summa_bigint_pow_u64(&p10, &ten, abs_s)) {
                        scale_ok = false;
                    } else if (scale10 > 0) {
                        scale_ok = summa_bigint_mul(&mant, &mant, &p10);
                    } else {
                        summa_bigint_move(&den_bi, &p10);
                    }
                    summa_bigint_dispose(&ten);
                    summa_bigint_dispose(&p10);
                }
                if (scale_ok) {
                    if (neg) {
                        mant.negative = true;
                    }
                    SummaSchemeError rerr = summa_success();
                    if (summa_scheme_real_reduce_move("read", &mant, &den_bi, out_real, &rerr)) {
                        return true;
                    }
                }
                summa_bigint_dispose(&den_bi);
            }
            summa_bigint_dispose(&mant);
            return summa_scheme_real_exact_from_double(dv, out_real);
        }

        *out_any_inexact = true;
        *out_real        = summa_scheme_real_from_double(dv);
        return true;
    }

    /* Integer digits only. */
    SummaBigInt_t mag = {};
    if (!summa_bigint_from_string(&mag, s + int_start, int_end - int_start, radix)) {
        summa_bigint_dispose(&mag);
        return false;
    }
    *out_has_sign = has_sign;
    *io_pos       = p;
    if (exactness == 2) {
        *out_any_inexact  = true;
        const double dval = summa_bigint_to_double(&mag);
        summa_bigint_dispose(&mag);
        *out_real = summa_scheme_real_from_double(neg ? -dval : dval);
        return true;
    }
    if (neg && !summa_bigint_is_zero(&mag)) {
        mag.negative = true;
    }
    *out_real = (SummaSchemeReal){.is_exact = true};
    summa_bigint_move(&out_real->num, &mag);
    summa_bigint_init_i64(&out_real->den, 1);
    return true;
}

static bool summa_scheme_parse_number(
    const char* str, size_t len, int default_radix, bool* out_bad_prefix, SummaSchemeValue* out) {
    if (out_bad_prefix) {
        *out_bad_prefix = false;
    }
    if (!str || len == 0) {
        return false;
    }

    /* Fast zero-allocation path for plain decimal fixnums. */
    if (default_radix == 10 && str[0] != '#' && len <= 18u) {
        size_t p   = 0u;
        bool   neg = false;
        if (str[p] == '+' || str[p] == '-') {
            neg = (str[p] == '-');
            p++;
        }
        if (p < len) {
            uint64_t val = 0ULL;
            bool     ok  = true;
            for (; p < len; p++) {
                if (str[p] < '0' || str[p] > '9') {
                    ok = false;
                    break;
                }
                val = val * 10ULL + (uint64_t)(str[p] - '0');
            }
            if (ok) {
                *out = summa_make_scheme_integer(neg ? -(int64_t)val : (int64_t)val);
                return true;
            }
        }
    }

    size_t pos        = 0;
    int    radix      = default_radix;
    bool   radix_set  = false;
    int    exactness  = 0; /* 0 = unspec, 1 = #e, 2 = #i */
    bool   has_prefix = false;

    while (pos < len && str[pos] == '#') {
        has_prefix = true;
        if (pos + 1 >= len) {
            if (out_bad_prefix) {
                *out_bad_prefix = true;
            }
            return false;
        }
        const char tag = (char)tolower((unsigned char)str[pos + 1]);
        if (tag == 'b' || tag == 'o' || tag == 'd' || tag == 'x') {
            if (radix_set) {
                if (out_bad_prefix) {
                    *out_bad_prefix = true;
                }
                return false;
            }
            radix     = (tag == 'b') ? 2 : ((tag == 'o') ? 8 : ((tag == 'd') ? 10 : 16));
            radix_set = true;
            pos += 2;
        } else if (tag == 'e' || tag == 'i') {
            if (exactness != 0) {
                if (out_bad_prefix) {
                    *out_bad_prefix = true;
                }
                return false;
            }
            exactness = (tag == 'e') ? 1 : 2;
            pos += 2;
        } else {
            if (out_bad_prefix) {
                *out_bad_prefix = true;
            }
            return false;
        }
    }
    if (out_bad_prefix) {
        *out_bad_prefix = has_prefix;
    }
    if (pos >= len) {
        return false;
    }

    /* Standalone +i or -i */
    if ((str[pos] == '+' || str[pos] == '-') && pos + 2 == len && (str[pos + 1] == 'i' || str[pos + 1] == 'I')) {
        const int64_t sgn = (str[pos] == '-') ? -1 : 1;
        if (exactness == 2) {
            *out = summa_scheme_make_inexact_complex(0.0, (double)sgn);
            return true;
        }
        SummaSchemeReal re = {};
        SummaSchemeReal im = {};
        summa_scheme_real_init_i64(&re, 0);
        summa_scheme_real_init_i64(&im, sgn);
        *out = summa_scheme_make_complex_parts_move(&re, &im);
        return true;
    }

    SummaSchemeReal re          = {};
    bool            re_sign     = false;
    bool            any_inexact = false;
    size_t          cur         = pos;
    if (!summa_scheme_parse_real_part(str, len, &cur, radix, exactness, &re_sign, &any_inexact, &re)) {
        summa_scheme_real_dispose(&re);
        return false;
    }
    if (cur == len) {
        *out = summa_scheme_value_from_real_move(&re);
        return true;
    }

    if ((str[cur] == 'i' || str[cur] == 'I') && cur + 1 == len) {
        if (!re_sign) {
            summa_scheme_real_dispose(&re);
            return false;
        }
        SummaSchemeReal zero_re = {};
        if (exactness == 2) {
            zero_re = summa_scheme_real_from_double(0.0);
        } else {
            summa_scheme_real_init_i64(&zero_re, 0);
        }
        *out = summa_scheme_make_complex_parts_move(&zero_re, &re);
        return true;
    }

    if (str[cur] == '@') {
        cur++;
        SummaSchemeReal angle    = {};
        bool            ang_sign = false;
        if (!summa_scheme_parse_real_part(str, len, &cur, radix, exactness, &ang_sign, &any_inexact, &angle) ||
            cur != len) {
            summa_scheme_real_dispose(&angle);
            summa_scheme_real_dispose(&re);
            return false;
        }
        if (exactness != 2 && angle.is_exact && summa_scheme_real_is_zero(&angle)) {
            summa_scheme_real_dispose(&angle);
            *out = summa_scheme_value_from_real_move(&re);
            return true;
        }
        if (exactness != 2 && re.is_exact && summa_scheme_real_is_zero(&re) &&
            isfinite(summa_scheme_real_to_double(&angle))) {
            summa_scheme_real_dispose(&angle);
            summa_scheme_real_dispose(&re);
            *out = summa_make_scheme_integer(0);
            return true;
        }
        const double r = summa_scheme_real_to_double(&re);
        const double t = summa_scheme_real_to_double(&angle);
        summa_scheme_real_dispose(&re);
        summa_scheme_real_dispose(&angle);
        const double x = r * cos(t);
        const double y = r * sin(t);
        if (exactness == 1) {
            SummaSchemeReal xr = {};
            SummaSchemeReal yr = {};
            if (!summa_scheme_real_exact_from_double(x, &xr) || !summa_scheme_real_exact_from_double(y, &yr)) {
                summa_scheme_real_dispose(&xr);
                summa_scheme_real_dispose(&yr);
                return false;
            }
            *out = summa_scheme_make_complex_parts_move(&xr, &yr);
            return true;
        }
        *out = summa_scheme_make_inexact_complex(x, y);
        return true;
    }

    if (str[cur] == '+' || str[cur] == '-') {
        SummaSchemeReal im = {};
        if (cur + 2 == len && (str[cur + 1] == 'i' || str[cur + 1] == 'I')) {
            const int64_t sgn = (str[cur] == '-') ? -1 : 1;
            if (exactness == 2) {
                im = summa_scheme_real_from_double((double)sgn);
            } else {
                summa_scheme_real_init_i64(&im, sgn);
            }
            cur += 2;
        } else {
            bool im_sign = false;
            if (!summa_scheme_parse_real_part(str, len, &cur, radix, exactness, &im_sign, &any_inexact, &im)) {
                summa_scheme_real_dispose(&re);
                summa_scheme_real_dispose(&im);
                return false;
            }
            if (cur + 1 != len || (str[cur] != 'i' && str[cur] != 'I')) {
                summa_scheme_real_dispose(&re);
                summa_scheme_real_dispose(&im);
                return false;
            }
        }
        if (exactness == 2) {
            const double dre = summa_scheme_real_to_double(&re);
            const double dim = summa_scheme_real_to_double(&im);
            summa_scheme_real_dispose(&re);
            summa_scheme_real_dispose(&im);
            *out = summa_scheme_make_inexact_complex(dre, dim);
            return true;
        }
        *out = summa_scheme_make_complex_parts_move(&re, &im);
        return true;
    }

    summa_scheme_real_dispose(&re);
    return false;
}

static SummaSchemeError summa_scheme_read_hex_escape(const char* input, size_t* io_pos, uint32_t* out_cp) {
    size_t   i      = *io_pos;
    uint32_t code   = 0;
    size_t   digits = 0;
    while (isxdigit((unsigned char)input[i])) {
        const char d   = input[i++];
        const int  val = isdigit((unsigned char)d) ? (d - '0') : (tolower((unsigned char)d) - 'a' + 10);
        if (code > 0x10FFFFu) {
            return summa_make_error("summa_scheme_read - \\x escape is out of Unicode range");
        }
        code = code * 16u + (uint32_t)val;
        digits++;
    }
    if (digits == 0 || input[i] != ';') {
        return summa_make_error("summa_scheme_read - \\x escape wants hex digits then ';'");
    }
    if (!summa_scheme_scalar_valid(code)) {
        return summa_make_error("summa_scheme_read - \\x escape is not a valid Unicode scalar value");
    }
    *io_pos = i + 1;
    *out_cp = code;
    return summa_success();
}

static void summa_scheme_buf_push(char** buf, size_t* len, size_t* cap, char c) {
    if (*len + 1u >= *cap) {
        *cap = *cap ? (*cap * 2u) : 32u;
        *buf = realloc(*buf, *cap);
        assert(*buf);
    }
    (*buf)[(*len)++] = c;
}

static void summa_scheme_buf_push_cp(char** buf, size_t* len, size_t* cap, uint32_t cp) {
    char   utf8[4];
    size_t n = summa_scheme_utf8_encode(cp, utf8);
    for (size_t i = 0; i < n; i++) {
        summa_scheme_buf_push(buf, len, cap, utf8[i]);
    }
}

static SummaSchemeError summa_scheme_read_string_literal(const char* input, const char** rest, SummaSchemeValue* out) {
    char*  buf = nullptr;
    size_t len = 0;
    size_t cap = 0;
    size_t i   = 1; /* skip opening '"' */

    while (input[i]) {
        const char c = input[i];
        if (c == '"') {
            i++;
            *out = (SummaSchemeValue){
                .type         = SummaSchemeStringType,
                .value.string = {.value = summa_scheme_string_make_n(buf ? buf : "", len)},
            };
            free(buf);
            if (rest) {
                *rest = input + i;
            }
            return summa_success();
        }
        if (c == '\\') {
            i++;
            const char esc = input[i];
            if (!esc) {
                free(buf);
                return summa_make_error("summa_scheme_read - string was not closed");
            }
            if (esc == 'a') {
                summa_scheme_buf_push(&buf, &len, &cap, '\a');
                i++;
            } else if (esc == 'b') {
                summa_scheme_buf_push(&buf, &len, &cap, '\b');
                i++;
            } else if (esc == 't') {
                summa_scheme_buf_push(&buf, &len, &cap, '\t');
                i++;
            } else if (esc == 'n') {
                summa_scheme_buf_push(&buf, &len, &cap, '\n');
                i++;
            } else if (esc == 'r') {
                summa_scheme_buf_push(&buf, &len, &cap, '\r');
                i++;
            } else if (esc == '"' || esc == '\\' || esc == '|') {
                summa_scheme_buf_push(&buf, &len, &cap, esc);
                i++;
            } else if (esc == 'x') {
                i++;
                uint32_t               cp   = 0;
                const SummaSchemeError herr = summa_scheme_read_hex_escape(input, &i, &cp);
                if (herr.had) {
                    free(buf);
                    return herr;
                }
                summa_scheme_buf_push_cp(&buf, &len, &cap, cp);
            } else {
                /* Check R7RS intraline line continuation \<ws>*<line-ending><ws>* */
                size_t j = i;
                while (input[j] == ' ' || input[j] == '\t') {
                    j++;
                }
                if (input[j] == '\n' || input[j] == '\r') {
                    if (input[j] == '\r' && input[j + 1] == '\n') {
                        j += 2;
                    } else {
                        j++;
                    }
                    while (input[j] == ' ' || input[j] == '\t') {
                        j++;
                    }
                    i = j;
                } else {
                    free(buf);
                    return summa_make_error("summa_scheme_read - unknown string escape");
                }
            }
            continue;
        }
        summa_scheme_buf_push(&buf, &len, &cap, c);
        i++;
    }
    free(buf);
    return summa_make_error("summa_scheme_read - string was not closed");
}

static SummaSchemeError summa_scheme_read_pipe_symbol(const char* input, const char** rest, SummaSchemeValue* out) {
    char*  buf = nullptr;
    size_t len = 0;
    size_t cap = 0;
    size_t i   = 1; /* skip opening '|' */

    while (input[i]) {
        const char c = input[i];
        if (c == '|') {
            i++;
            summa_scheme_buf_push(&buf, &len, &cap, '\0');
            *out = summa_make_scheme_symbol(buf);
            free(buf);
            if (rest) {
                *rest = input + i;
            }
            return summa_success();
        }
        if (c == '\\') {
            i++;
            const char esc = input[i];
            if (!esc) {
                free(buf);
                return summa_make_error("summa_scheme_read - unterminated pipe symbol");
            }
            if (esc == 'a') {
                summa_scheme_buf_push(&buf, &len, &cap, '\a');
                i++;
            } else if (esc == 'b') {
                summa_scheme_buf_push(&buf, &len, &cap, '\b');
                i++;
            } else if (esc == 't') {
                summa_scheme_buf_push(&buf, &len, &cap, '\t');
                i++;
            } else if (esc == 'n') {
                summa_scheme_buf_push(&buf, &len, &cap, '\n');
                i++;
            } else if (esc == 'r') {
                summa_scheme_buf_push(&buf, &len, &cap, '\r');
                i++;
            } else if (esc == '|' || esc == '\\' || esc == '"') {
                summa_scheme_buf_push(&buf, &len, &cap, esc);
                i++;
            } else if (esc == 'x') {
                i++;
                uint32_t               cp   = 0;
                const SummaSchemeError herr = summa_scheme_read_hex_escape(input, &i, &cp);
                if (herr.had) {
                    free(buf);
                    return herr;
                }
                if (cp == 0) {
                    free(buf);
                    return summa_make_error("summa_scheme_read - symbol cannot contain null byte");
                }
                summa_scheme_buf_push_cp(&buf, &len, &cap, cp);
            } else {
                free(buf);
                return summa_make_error("summa_scheme_read - unknown escape in symbol identifier");
            }
            continue;
        }
        summa_scheme_buf_push(&buf, &len, &cap, c);
        i++;
    }
    free(buf);
    return summa_make_error("summa_scheme_read - unterminated pipe symbol");
}

static SummaSchemeError summa_scheme_read_char_literal(const char* input, const char** rest, SummaSchemeValue* out) {
    /* `input` starts with `#\` */
    const char* p = input + 2;
    if (!*p) {
        return summa_make_error("summa_scheme_read - unexpected end of character literal");
    }

    uint32_t cp   = 0;
    size_t   clen = 0;
    if (!summa_scheme_utf8_decode_strict(p, strlen(p), &cp, &clen)) {
        return summa_make_error("summa_scheme_read - invalid UTF-8 in character literal");
    }

    if (summa_scheme_read_is_delimiter_utf8(p + clen)) {
        *out = summa_make_scheme_character(cp);
        if (rest) {
            *rest = p + clen;
        }
        return summa_success();
    }

    /* Multi-character name or #\x<hex> */
    size_t n = 0;
    while (p[n] && !summa_scheme_read_is_delimiter_utf8(p + n)) {
        n++;
    }
    if ((p[0] == 'x' || p[0] == 'X') && n > 1) {
        uint32_t hex_cp = 0;
        for (size_t k = 1; k < n; k++) {
            if (!isxdigit((unsigned char)p[k])) {
                return summa_make_error("summa_scheme_read - unknown character name");
            }
            const char d = p[k];
            const int  v = isdigit((unsigned char)d) ? (d - '0') : (tolower((unsigned char)d) - 'a' + 10);
            if (hex_cp > 0x10FFFFu) {
                return summa_make_error("summa_scheme_read - character code point out of Unicode range");
            }
            hex_cp = hex_cp * 16u + (uint32_t)v;
        }
        if (!summa_scheme_scalar_valid(hex_cp)) {
            return summa_make_error("summa_scheme_read - character code point is not a valid Unicode scalar value");
        }
        *out = summa_make_scheme_character(hex_cp);
        if (rest) {
            *rest = p + n;
        }
        return summa_success();
    }

    static const struct {
        const char* name;
        uint32_t    cp;
    } CHAR_NAMES[] = {
        {"alarm", 0x07u},
        {"backspace", 0x08u},
        {"delete", 0x7Fu},
        {"escape", 0x1Bu},
        {"newline", 0x0Au},
        {"null", 0x00u},
        {"return", 0x0Du},
        {"space", 0x20u},
        {"tab", 0x09u},
    };
    for (size_t i = 0; i < sizeof(CHAR_NAMES) / sizeof(CHAR_NAMES[0]); i++) {
        if (strlen(CHAR_NAMES[i].name) == n && summa_scheme_read_ieq(p, CHAR_NAMES[i].name, n)) {
            /* Match strictly lowercase unless exact lowercase matches cleanly; wait: R7RS §2.1 & §7.1.1
             * case-folds character names reliably. */
            *out = summa_make_scheme_character(CHAR_NAMES[i].cp);
            if (rest) {
                *rest = p + n;
            }
            return summa_success();
        }
    }
    return summa_make_error("summa_scheme_read - unknown character name");
}

static SummaSchemeError summa_scheme_read_atom_state(const char*           input,
                                                     const char**          rest,
                                                     SummaSchemeReadState* state,
                                                     SummaSchemeValue*     out) {
    if (input[0] == '"') {
        return summa_scheme_read_string_literal(input, rest, out);
    }
    if (input[0] == '|') {
        return summa_scheme_read_pipe_symbol(input, rest, out);
    }
    if (input[0] == '#' && input[1] == '\\') {
        return summa_scheme_read_char_literal(input, rest, out);
    }

    size_t len = 0;
    while (input[len] && !summa_scheme_read_is_delimiter_utf8(input + len)) {
        if (iscntrl((unsigned char)input[len])) {
            return summa_make_error("summa_scheme_read - control character in atom");
        }
        len++;
    }
    if (len == 0) {
        return summa_make_error("summa_scheme_read - empty atom");
    }

    /* Check bare '.' */
    if (len == 1 && input[0] == '.') {
        return summa_make_error("summa_scheme_read - floating point number cannot be a sole decimal");
    }

    /* Try parsing as R7RS number first */
    bool             bad_prefix = false;
    SummaSchemeValue num_val    = {};
    if (summa_scheme_parse_number(input, len, 10, &bad_prefix, &num_val)) {
        *out = num_val;
        if (rest) {
            *rest = input + len;
        }
        return summa_success();
    }

    if (input[0] == '#') {
        if ((len == 2 && (summa_scheme_read_ieq(input, "#t", 2) || summa_scheme_read_ieq(input, "#f", 2))) ||
            (len == 5 && summa_scheme_read_ieq(input, "#true", 5)) ||
            (len == 6 && summa_scheme_read_ieq(input, "#false", 6))) {
            *out = summa_make_scheme_boolean(tolower((unsigned char)input[1]) == 't');
            if (rest) {
                *rest = input + len;
            }
            return summa_success();
        }
        if (bad_prefix) {
            return summa_make_error("summa_scheme_read - invalid numeric literal");
        }
        return summa_make_error("summa_scheme_read - unknown # object");
    }

    /* Intern symbol (case-folding under #!fold-case) */
    char*  sym_buf = nullptr;
    size_t sym_len = 0;
    size_t sym_cap = 0;
    if (state->fold_case) {
        size_t pos = 0;
        while (pos < len) {
            uint32_t cp = 0;
            pos += summa_scheme_utf8_decode_one(input + pos, len - pos, &cp);
            uint32_t folded[3];
            size_t   fn = summa_scheme_char_to_fold_full(cp, folded);
            for (size_t k = 0; k < fn; k++) {
                summa_scheme_buf_push_cp(&sym_buf, &sym_len, &sym_cap, folded[k]);
            }
        }
        summa_scheme_buf_push(&sym_buf, &sym_len, &sym_cap, '\0');
    } else {
        sym_buf = malloc(len + 1u);
        assert(sym_buf);
        memcpy(sym_buf, input, len);
        sym_buf[len] = '\0';
    }
    *out = summa_make_scheme_symbol(sym_buf);
    free(sym_buf);
    if (rest) {
        *rest = input + len;
    }
    return summa_success();
}

static SummaSchemeError summa_scheme_read_vector_into(
    const char* input, const char** rest, SummaSchemeReadState* state, SummaList items, size_t depth);
static SummaSchemeError summa_scheme_read_list_state(const char*           input,
                                                     const char**          rest,
                                                     SummaSchemeReadState* state,
                                                     size_t                pending_mark,
                                                     SummaSchemeValue*     out,
                                                     size_t                depth);
static SummaSchemeError summa_scheme_read_bytevector(
    const char* input, const char** rest, SummaSchemeReadState* state, SummaSchemeValue* out, size_t depth);

static SummaSchemeError summa_scheme_read_datum_state(const char*               input,
                                                      const char**              rest,
                                                      SummaSchemeReadState*     state,
                                                      SummaSchemeValue*         out,
                                                      SummaSchemeReadDatumKind* kind,
                                                      size_t                    depth) {
    if (depth > SUMMA_SCHEME_READ_MAX_DEPTH) {
        return summa_make_error("summa_scheme_read - nesting is too deep");
    }

    const size_t           pending_mark = state->pending_len;
    const char*            cursor       = input;
    const SummaSchemeError aerr         = summa_scheme_read_skip_atmosphere_ex(&cursor, state, depth);
    if (aerr.had) {
        return aerr;
    }

    if (!*cursor) {
        if (state->pending_len > pending_mark) {
            return summa_make_error("summa_scheme_read - expected datum after datum label");
        }
        *kind = SummaSchemeReadDatumEnd;
        if (rest) {
            *rest = cursor;
        }
        return summa_success();
    }
    if (*cursor == ')') {
        if (state->pending_len > pending_mark) {
            return summa_make_error("summa_scheme_read - expected datum after datum label");
        }
        *kind = SummaSchemeReadDatumClose;
        if (rest) {
            *rest = cursor + 1;
        }
        return summa_success();
    }

    /* Parse #n= and #n# datum labels */
    while (cursor[0] == '#' && isdigit((unsigned char)cursor[1])) {
        const char* p   = cursor + 1;
        uint64_t    id  = 0;
        bool        ovf = false;
        while (isdigit((unsigned char)*p)) {
            if (id > ((uint64_t)INT64_MAX - (uint64_t)(*p - '0')) / 10ULL) {
                ovf = true;
            } else {
                id = id * 10ULL + (uint64_t)(*p - '0');
            }
            p++;
        }
        if (*p == '#') {
            if (ovf) {
                return summa_make_error("summa_scheme_read - datum label out of range");
            }
            SummaSchemeValue ref_val = {};
            if (!summa_scheme_read_state_has_label(state, (int64_t)id, &ref_val)) {
                return summa_make_error("summa_scheme_read - undefined datum label");
            }
            cursor = p + 1;
            if (!summa_scheme_read_is_delimiter_utf8(cursor)) {
                summa_scheme_value_free(&ref_val);
                return summa_make_error("summa_scheme_read - expected delimiter after datum label reference");
            }
            const SummaSchemeError ferr = summa_scheme_read_state_flush_pending(state, pending_mark, &ref_val, false);
            if (ferr.had) {
                summa_scheme_value_free(&ref_val);
                return ferr;
            }
            *kind                       = SummaSchemeReadDatumValue;
            *out                        = ref_val;
            const SummaSchemeError terr = summa_scheme_read_skip_atmosphere_ex(&cursor, state, depth);
            if (terr.had) {
                return terr;
            }
            if (rest) {
                *rest = cursor;
            }
            return summa_success();
        }
        if (*p == '=') {
            if (ovf) {
                return summa_make_error("summa_scheme_read - datum label out of range");
            }
            const SummaSchemeError perr = summa_scheme_read_state_push_pending(state, (int64_t)id);
            if (perr.had) {
                return perr;
            }
            cursor                       = p + 1;
            const SummaSchemeError aerr2 = summa_scheme_read_skip_atmosphere_ex(&cursor, state, depth);
            if (aerr2.had) {
                return aerr2;
            }
            continue;
        }
        return summa_make_error("summa_scheme_read - invalid datum label syntax");
    }

    if (!*cursor || *cursor == ')') {
        return summa_make_error("summa_scheme_read - expected datum after datum label");
    }

    *kind               = SummaSchemeReadDatumValue;
    bool labels_flushed = false;

    if (*cursor == '(') {
        SummaSchemeError err = summa_scheme_read_list_state(cursor + 1, &cursor, state, pending_mark, out, depth + 1);
        if (err.had) {
            return err;
        }
        labels_flushed = true;
    } else if (*cursor == '\'' || *cursor == '`' || *cursor == ',') {
        const char* sym_name = "quote";
        if (*cursor == '`') {
            sym_name = "quasiquote";
            cursor++;
        } else if (*cursor == ',') {
            if (cursor[1] == '@') {
                sym_name = "unquote-splicing";
                cursor += 2;
            } else {
                sym_name = "unquote";
                cursor++;
            }
        } else {
            cursor++;
        }
        SummaSchemePair arg_pair = summa_scheme_pair_make_raw(summa_make_scheme_null(), summa_make_scheme_null());
        SummaSchemePair head_pair =
            summa_scheme_pair_make_raw(summa_make_scheme_symbol(sym_name), summa_make_scheme_pair(arg_pair));
        SummaSchemeValue wrapper = summa_make_scheme_pair(head_pair);
        if (state->pending_len > pending_mark) {
            const SummaSchemeError ferr = summa_scheme_read_state_flush_pending(state, pending_mark, &wrapper, true);
            if (ferr.had) {
                summa_scheme_value_free(&wrapper);
                return ferr;
            }
        }
        labels_flushed = true;

        SummaSchemeValue         quoted      = {};
        SummaSchemeReadDatumKind quoted_kind = SummaSchemeReadDatumValue;
        const SummaSchemeError   err =
            summa_scheme_read_datum_state(cursor, &cursor, state, &quoted, &quoted_kind, depth + 1);
        if (err.had) {
            summa_scheme_value_free(&wrapper);
            return err;
        }
        if (quoted_kind != SummaSchemeReadDatumValue) {
            summa_scheme_value_free(&wrapper);
            return summa_make_error("summa_scheme_read - quote has nothing to quote");
        }
        arg_pair->car = quoted;
        *out          = wrapper;
    } else if (cursor[0] == '#' && cursor[1] == '(') {
        const SummaList  items   = summa_scheme_list_make_empty();
        SummaSchemeValue vec_val = summa_make_scheme_vector(items);
        if (state->pending_len > pending_mark) {
            const SummaSchemeError ferr = summa_scheme_read_state_flush_pending(state, pending_mark, &vec_val, true);
            if (ferr.had) {
                summa_scheme_value_free(&vec_val);
                return ferr;
            }
        }
        labels_flushed             = true;
        const SummaSchemeError err = summa_scheme_read_vector_into(cursor + 2, &cursor, state, items, depth + 1);
        if (err.had) {
            summa_scheme_value_free(&vec_val);
            return err;
        }
        *out = vec_val;
    } else if (cursor[0] == '#' && (cursor[1] == 'u' || cursor[1] == 'U') && cursor[2] == '8' && cursor[3] == '(') {
        const SummaSchemeError err = summa_scheme_read_bytevector(cursor + 4, &cursor, state, out, depth + 1);
        if (err.had) {
            return err;
        }
    } else {
        const SummaSchemeError err = summa_scheme_read_atom_state(cursor, &cursor, state, out);
        if (err.had) {
            return err;
        }
    }

    if (!labels_flushed && state->pending_len > pending_mark) {
        const SummaSchemeError ferr = summa_scheme_read_state_flush_pending(state, pending_mark, out, false);
        if (ferr.had) {
            summa_scheme_value_free(out);
            return ferr;
        }
    }

    const SummaSchemeError terr = summa_scheme_read_skip_atmosphere_ex(&cursor, state, depth);
    if (terr.had) {
        summa_scheme_value_free(out);
        return terr;
    }
    if (rest) {
        *rest = cursor;
    }
    return summa_success();
}

static SummaSchemeError summa_scheme_read_vector_into(
    const char* input, const char** rest, SummaSchemeReadState* state, SummaList items, size_t depth) {
    SummaSchemeError err    = summa_success();
    const char*      cursor = input;
    for (;;) {
        SummaSchemeValue         item = {};
        SummaSchemeReadDatumKind kind = SummaSchemeReadDatumValue;

        err = summa_scheme_read_datum_state(cursor, &cursor, state, &item, &kind, depth);
        if (err.had) {
            return err;
        }
        if (kind == SummaSchemeReadDatumClose) {
            break;
        }
        if (kind == SummaSchemeReadDatumEnd) {
            return summa_make_error("summa_scheme_read - input ended inside a list");
        }
        summa_list_push(items, &item);
    }

    if (rest) {
        *rest = cursor;
    }
    return summa_success();
}

static SummaSchemeError summa_scheme_read_bytevector(
    const char* input, const char** rest, SummaSchemeReadState* state, SummaSchemeValue* out, size_t depth) {
    uint8_t*    bytes  = nullptr;
    size_t      len    = 0;
    size_t      cap    = 0;
    const char* cursor = input;

    for (;;) {
        SummaSchemeValue         item = {};
        SummaSchemeReadDatumKind kind = SummaSchemeReadDatumValue;
        const SummaSchemeError   err  = summa_scheme_read_datum_state(cursor, &cursor, state, &item, &kind, depth);
        if (err.had) {
            free(bytes);
            return err;
        }
        if (kind == SummaSchemeReadDatumClose) {
            break;
        }
        if (kind == SummaSchemeReadDatumEnd) {
            free(bytes);
            return summa_make_error("summa_scheme_read - unterminated bytevector");
        }
        if (item.type != SummaSchemeIntegerType || item.value.integer.value < 0 || item.value.integer.value > 255) {
            summa_scheme_value_free(&item);
            free(bytes);
            return summa_make_error("summa_scheme_read - bytevector elements must be exact integers 0..255");
        }
        if (len == cap) {
            cap   = cap ? cap * 2u : 16u;
            bytes = realloc(bytes, cap);
            assert(bytes);
        }
        bytes[len++] = (uint8_t)item.value.integer.value;
    }

    *out = summa_make_scheme_bytevector(summa_scheme_bytevector_make_from_bytes(bytes, len));
    free(bytes);
    if (rest) {
        *rest = cursor;
    }
    return summa_success();
}

static SummaSchemeError summa_scheme_read_list_state(const char*           input,
                                                     const char**          rest,
                                                     SummaSchemeReadState* state,
                                                     size_t                pending_mark,
                                                     SummaSchemeValue*     out,
                                                     size_t                depth) {
    SummaSchemeError err       = summa_success();
    SummaSchemePair  head_pair = nullptr;
    if (state->pending_len > pending_mark) {
        head_pair                   = summa_scheme_pair_make_raw(summa_make_scheme_null(), summa_make_scheme_null());
        SummaSchemeValue       hv   = summa_make_scheme_pair(head_pair);
        const SummaSchemeError ferr = summa_scheme_read_state_flush_pending(state, pending_mark, &hv, true);
        if (ferr.had) {
            summa_scheme_value_free(&hv);
            return ferr;
        }
    }

    SummaList_t items;
    summa_list_init_with_capacity(&items, 0);
    SummaSchemeValue tail     = summa_make_scheme_null();
    bool             has_tail = false;
    const char*      cursor   = input;

    for (;;) {
        err = summa_scheme_read_skip_atmosphere_ex(&cursor, state, depth);
        if (err.had) {
            goto cleanup;
        }
        if (!*cursor) {
            err = summa_make_error("summa_scheme_read - input ended inside a list");
            goto cleanup;
        }
        if (*cursor == ')') {
            cursor++;
            break;
        }
        if (*cursor == '.' && summa_scheme_read_is_delimiter_utf8(cursor + 1)) {
            if (items.length == 0) {
                err = summa_make_error("summa_scheme_read - unexpected '.' at start of list");
                goto cleanup;
            }
            cursor++;
            SummaSchemeReadDatumKind tkind = SummaSchemeReadDatumValue;
            err = summa_scheme_read_datum_state(cursor, &cursor, state, &tail, &tkind, depth);
            if (err.had) {
                goto cleanup;
            }
            if (tkind != SummaSchemeReadDatumValue) {
                err = summa_make_error("summa_scheme_read - expected datum after '.'");
                goto cleanup;
            }
            has_tail = true;
            err      = summa_scheme_read_skip_atmosphere_ex(&cursor, state, depth);
            if (err.had) {
                goto cleanup;
            }
            if (*cursor != ')') {
                err = summa_make_error("summa_scheme_read - expected ')' after dotted pair tail");
                goto cleanup;
            }
            cursor++;
            break;
        }

        SummaSchemeValue         item = {};
        SummaSchemeReadDatumKind kind = SummaSchemeReadDatumValue;
        err                           = summa_scheme_read_datum_state(cursor, &cursor, state, &item, &kind, depth);
        if (err.had) {
            goto cleanup;
        }
        if (kind == SummaSchemeReadDatumClose) {
            break;
        }
        if (kind == SummaSchemeReadDatumEnd) {
            err = summa_make_error("summa_scheme_read - input ended inside a list");
            goto cleanup;
        }
        summa_list_push(&items, &item);
    }

    if (head_pair) {
        if (items.length == 0 && !has_tail) {
            summa_scheme_pair_release(head_pair);
            head_pair = nullptr;
            *out      = summa_make_scheme_null();
        } else {
            SummaSchemeValue acc = has_tail ? tail : summa_make_scheme_null();
            tail                 = summa_make_scheme_null();
            for (size_t k = items.length; k > 1; k--) {
                acc = summa_scheme_pair_make(items.value[k - 1], acc);
            }
            head_pair->car = items.value[0];
            head_pair->cdr = acc;
            items.length   = 0;
            *out           = summa_make_scheme_pair(head_pair);
            head_pair      = nullptr;
        }
    } else {
        SummaSchemeValue acc = has_tail ? tail : summa_make_scheme_null();
        tail                 = summa_make_scheme_null();
        for (size_t k = items.length; k > 0; k--) {
            acc = summa_scheme_pair_make(items.value[k - 1], acc);
        }
        items.length = 0; /* Moved into pairs. */
        *out         = acc;
    }

    if (rest) {
        *rest = cursor;
    }

cleanup:
    if (head_pair) {
        summa_scheme_pair_release(head_pair);
    }
    summa_scheme_value_free(&tail);
    for (size_t k = 0; k < items.length; k++) {
        summa_scheme_value_free(&items.value[k]);
    }
    summa_list_dispose(&items);
    return err;
}

static SummaSchemeError summa_scheme_read_with_state(const char*           input,
                                                     const char**          rest,
                                                     SummaSchemeReadState* state,
                                                     SummaSchemeValue*     out) {
    const char*              cursor = nullptr;
    SummaSchemeValue         value  = {};
    SummaSchemeReadDatumKind kind   = SummaSchemeReadDatumValue;

    const SummaSchemeError err = summa_scheme_read_datum_state(input, &cursor, state, &value, &kind, 0);
    if (err.had) {
        return err;
    }
    if (kind == SummaSchemeReadDatumEnd) {
        return summa_make_error("summa_scheme_read - input held no datum");
    }
    if (kind == SummaSchemeReadDatumClose) {
        return summa_make_error("summa_scheme_read - unbalanced close paren");
    }

    if (*cursor == ')') {
        summa_scheme_value_free(&value);
        return summa_make_error("summa_scheme_read - unbalanced close paren");
    }

    *out = value;
    if (rest) {
        *rest = cursor;
    }
    return summa_success();
}

SummaSchemeError summa_scheme_read([[maybe_unused]] const SummaSchemeEnvironment env,
                                   const char*                                   input,
                                   const char**                                  rest,
                                   SummaSchemeValue*                             out) {
    SummaSchemeReadState   state = {};
    const SummaSchemeError err   = summa_scheme_read_with_state(input, rest, &state, out);
    summa_scheme_read_state_dispose(&state, err.had);
    return err;
}

static void* summa_scheme_rc_retain(void* ptr) {
    if (ptr) {
        ref_count_acquire((RefCount)ptr - 1);
    }
    return ptr;
}

static void summa_scheme_rc_release(void* ptr) {
    if (ptr) {
        ref_count_release((RefCount)ptr - 1);
    }
}

static void summa_scheme_bigint_destroy(void* payload) {
    const SummaSchemeBigIntData b = (SummaSchemeBigIntData)payload;
    summa_bigint_dispose(&b->value);
}

static void summa_scheme_rational_destroy(void* payload) {
    const SummaSchemeRationalData r = (SummaSchemeRationalData)payload;
    summa_bigint_dispose(&r->num);
    summa_bigint_dispose(&r->den);
}

static void summa_scheme_complex_destroy(void* payload) {
    const SummaSchemeComplexData c = (SummaSchemeComplexData)payload;
    summa_scheme_real_dispose(&c->real);
    summa_scheme_real_dispose(&c->imag);
}

static SummaSchemeValue summa_scheme_make_bigint_move(SummaBigInt val) {
    const RefCount ref = ref_count_make_with_destructor(struct SummaSchemeBigIntData_t, summa_scheme_bigint_destroy);
    assert(ref);
    const SummaSchemeBigIntData b = ref_count_as(ref, SummaSchemeBigIntData);
    *b                            = (struct SummaSchemeBigIntData_t){};
    summa_bigint_move(&b->value, val);
    return (SummaSchemeValue){.type = SummaSchemeBigIntType, .value.bigint.value = b};
}

static SummaSchemeValue summa_scheme_make_integer_move(SummaBigInt val) {
    int64_t iv = 0;
    if (summa_bigint_to_i64(val, &iv)) {
        summa_bigint_dispose(val);
        return summa_make_scheme_integer(iv);
    }
    return summa_scheme_make_bigint_move(val);
}

static SummaSchemeValue summa_scheme_make_rational_move(SummaBigInt num, SummaBigInt den) {
    const RefCount ref =
        ref_count_make_with_destructor(struct SummaSchemeRationalData_t, summa_scheme_rational_destroy);
    assert(ref);
    const SummaSchemeRationalData r = ref_count_as(ref, SummaSchemeRationalData);
    *r                              = (struct SummaSchemeRationalData_t){};
    summa_bigint_move(&r->num, num);
    summa_bigint_move(&r->den, den);
    return (SummaSchemeValue){.type = SummaSchemeRationalType, .value.rational.value = r};
}

static SummaSchemeValue summa_scheme_value_from_real_move(SummaSchemeReal* r) {
    if (!r->is_exact) {
        const double d = r->inexact;
        r->inexact     = 0.0;
        return summa_make_scheme_floating(d);
    }
    r->is_exact = false;
    if (summa_bigint_is_one(&r->den)) {
        summa_bigint_dispose(&r->den);
        return summa_scheme_make_integer_move(&r->num);
    }
    return summa_scheme_make_rational_move(&r->num, &r->den);
}

static SummaSchemeValue summa_scheme_make_complex_parts_move(SummaSchemeReal* re, SummaSchemeReal* im) {
    if (im->is_exact && summa_bigint_is_zero(&im->num)) {
        summa_scheme_real_dispose(im);
        return summa_scheme_value_from_real_move(re);
    }
    const RefCount ref = ref_count_make_with_destructor(struct SummaSchemeComplexData_t, summa_scheme_complex_destroy);
    assert(ref);
    const SummaSchemeComplexData c = ref_count_as(ref, SummaSchemeComplexData);
    *c                             = (struct SummaSchemeComplexData_t){};
    summa_scheme_real_move(&c->real, re);
    summa_scheme_real_move(&c->imag, im);
    return (SummaSchemeValue){.type = SummaSchemeComplexType, .value.complex_value.value = c};
}

static SummaSchemeValue summa_scheme_make_inexact_complex(double re, double im) {
    SummaSchemeReal rr = summa_scheme_real_from_double(re);
    SummaSchemeReal ii = summa_scheme_real_from_double(im);
    return summa_scheme_make_complex_parts_move(&rr, &ii);
}

SummaSchemeValue summa_scheme_make_rational_i64(int64_t num, int64_t den) {
    if (den == 0) {
        return summa_make_scheme_integer(0);
    }
    SummaBigInt_t bn = {};
    SummaBigInt_t bd = {};
    summa_bigint_init_i64(&bn, num);
    summa_bigint_init_i64(&bd, den);
    SummaSchemeReal  r   = {};
    SummaSchemeError err = summa_success();
    if (!summa_scheme_real_reduce_move("make-rational", &bn, &bd, &r, &err)) {
        return summa_make_scheme_integer(0);
    }
    return summa_scheme_value_from_real_move(&r);
}

SummaSchemeValue summa_scheme_make_complex_i64(int64_t re_num, int64_t re_den, int64_t im_num, int64_t im_den) {
    if (re_den == 0 || im_den == 0) {
        return summa_make_scheme_integer(0);
    }
    SummaBigInt_t    rn = {}, rd = {}, in = {}, id = {};
    SummaSchemeReal  re = {}, im = {};
    SummaSchemeError err = summa_success();
    summa_bigint_init_i64(&rn, re_num);
    summa_bigint_init_i64(&rd, re_den);
    summa_bigint_init_i64(&in, im_num);
    summa_bigint_init_i64(&id, im_den);
    if (!summa_scheme_real_reduce_move("make-complex", &rn, &rd, &re, &err) ||
        !summa_scheme_real_reduce_move("make-complex", &in, &id, &im, &err)) {
        summa_scheme_real_dispose(&re);
        summa_scheme_real_dispose(&im);
        return summa_make_scheme_integer(0);
    }
    return summa_scheme_make_complex_parts_move(&re, &im);
}

bool summa_scheme_number_to_double(const SummaSchemeValue* value, double* out) {
    if (!value || !out) {
        return false;
    }
    switch (value->type) {
    case SummaSchemeIntegerType:
        *out = (double)value->value.integer.value;
        return true;
    case SummaSchemeBigIntType:
        *out = summa_bigint_to_double(&value->value.bigint.value->value);
        return true;
    case SummaSchemeRationalType:
        *out = summa_bigint_div_to_double(&value->value.rational.value->num, &value->value.rational.value->den);
        return true;
    case SummaSchemeFloatingType:
        *out = value->value.floating.value;
        return true;
    default:
        return false;
    }
}

bool summa_scheme_number_to_i64(const SummaSchemeValue* value, int64_t* out) {
    if (!value || !out) {
        return false;
    }
    switch (value->type) {
    case SummaSchemeIntegerType:
        *out = value->value.integer.value;
        return true;
    case SummaSchemeBigIntType:
        return summa_bigint_to_i64(&value->value.bigint.value->value, out);
    case SummaSchemeRationalType: {
        SummaBigInt_t q = {};
        bool          ok =
            summa_bigint_divmod(&q, nullptr, &value->value.rational.value->num, &value->value.rational.value->den) &&
            summa_bigint_to_i64(&q, out);
        summa_bigint_dispose(&q);
        return ok;
    }
    case SummaSchemeFloatingType: {
        const double d = value->value.floating.value;
        if (!isfinite(d) || d < -9223372036854775808.0 || d >= 9223372036854775808.0) {
            return false;
        }
        *out = (int64_t)d;
        return true;
    }
    default:
        return false;
    }
}

typedef enum {
    SUMMA_CONT_IF = 0,
    SUMMA_CONT_SEQUENCE,
    SUMMA_CONT_DEFINE_VAR,
    SUMMA_CONT_DEFINE_VALUES,
    SUMMA_CONT_BODY_DEFINE_STEP,
    SUMMA_CONT_SET,
    SUMMA_CONT_CALL,
    SUMMA_CONT_LET_INIT,
    SUMMA_CONT_LET_VALUES,
    SUMMA_CONT_AND,
    SUMMA_CONT_OR,
    SUMMA_CONT_COND_TEST,
    SUMMA_CONT_COND_ARROW,
    SUMMA_CONT_CASE_KEY,
    SUMMA_CONT_CASE_ARROW,
    SUMMA_CONT_DO_INIT,
    SUMMA_CONT_DO_TEST,
    SUMMA_CONT_DO_CMDS,
    SUMMA_CONT_DO_STEP,
    SUMMA_CONT_CWV,
    SUMMA_CONT_DW_BEFORE,
    SUMMA_CONT_DW_THUNK,
    SUMMA_CONT_DW_AFTER,
    SUMMA_CONT_K_SWITCH,
    SUMMA_CONT_RESTORE_PARAMS,
    SUMMA_CONT_RESTORE_HANDLERS,
    SUMMA_CONT_RAISE_NONCONT,
    SUMMA_CONT_GUARD_BODY,
    SUMMA_CONT_GUARD_CLAUSES,
    SUMMA_CONT_GUARD_RERAISE,
    SUMMA_CONT_PROMISE_STEP,
    SUMMA_CONT_MAKE_PARAM,
    SUMMA_CONT_PARAM_SET,
    SUMMA_CONT_PARAM_EVAL,
    SUMMA_CONT_MAP,
    SUMMA_CONT_SEARCH,
    SUMMA_CONT_QQ,
    SUMMA_CONT_CALL_WITH_PORT,
    SUMMA_CONT_EXIT_UNWIND,
} SummaSchemeContKind;

typedef struct SummaSchemeContFrame_t*   SummaSchemeContFrame;
typedef struct SummaSchemeWindNode_t*    SummaSchemeWindNode;
typedef struct SummaSchemeParamFrame_t*  SummaSchemeParamFrame;
typedef struct SummaSchemeHandlerNode_t* SummaSchemeHandlerNode;

struct SummaSchemeWindNode_t {
    SummaSchemeGCNode      gc;
    size_t                 depth;
    SummaSchemeWindNode    parent;
    SummaSchemeParamFrame  outer_params;
    SummaSchemeHandlerNode outer_handlers;
    SummaSchemeValue       before;
    SummaSchemeValue       after;
};

typedef struct {
    SummaSchemeParameter param;
    SummaSchemeValue     value;
} SummaSchemeParamCell;

struct SummaSchemeParamFrame_t {
    SummaSchemeGCNode     gc;
    SummaSchemeParamFrame parent;
    SummaSchemeParamCell* cells;
    size_t                length;
};

struct SummaSchemeHandlerNode_t {
    SummaSchemeGCNode      gc;
    SummaSchemeHandlerNode parent;
    SummaSchemeValue       handler;
};

struct SummaSchemeSynId_t {
    SummaSchemeGCNode      gc;
    SummaSchemeSymbolName  sym;
    SummaSchemeEnvironment def_env;
    uint64_t               mark;
    SummaSchemeSynId       fallback_id;
};

struct SummaSchemeContFrame_t {
    SummaSchemeGCNode      gc;
    SummaSchemeContKind    kind;
    uint32_t               depth;
    uint32_t               substate;
    size_t                 idx;
    size_t                 count;
    bool                   flag;
    SummaSchemeSymbolName  sym;
    SummaSchemeEnvironment env;
    SummaSchemeContFrame   next;
    SummaSchemeWindNode    winds;
    SummaSchemeParamFrame  params;
    SummaSchemeHandlerNode handlers;
    SummaSchemeValue       a;
    SummaSchemeValue       b;
    SummaList_t            list0;
    SummaList_t            list1;
    SummaList_t            list2;
};

struct SummaSchemeContinuation_t {
    SummaSchemeGCNode      gc;
    SummaSchemeContFrame   frame;
    SummaSchemeWindNode    winds;
    SummaSchemeParamFrame  params;
    SummaSchemeHandlerNode handlers;
};

struct SummaSchemePromise_t {
    SummaSchemeGCNode  gc;
    bool               done;
    bool               is_delay_force;
    SummaSchemeValue   content;
    SummaSchemePromise forward;
};

struct SummaSchemeParameter_t {
    SummaSchemeGCNode gc;
    SummaSchemeValue  root_value;
    bool              has_converter;
    SummaSchemeValue  converter;
};

struct SummaSchemeErrorObj_t {
    SummaSchemeGCNode    gc;
    SummaSchemeErrorKind kind;
    SummaString          message;
    SummaSchemeValue     irritants;
};

typedef enum {
    SUMMA_PORT_STD_IN = 0,
    SUMMA_PORT_STD_OUT,
    SUMMA_PORT_STD_ERR,
    SUMMA_PORT_FILE,
    SUMMA_PORT_MEMORY,
} SummaSchemePortKind;

struct SummaSchemePort_t {
    SummaSchemeGCNode   gc;
    SummaSchemePortKind kind;
    bool                is_input;
    bool                is_output;
    bool                is_textual;
    bool                is_binary;
    bool                input_closed;
    bool                output_closed;
    bool                owns_file;
    bool                fold_case;
    FILE*               fp;
    uint8_t*            buf;
    size_t              len;
    size_t              cap;
    size_t              pos;
    uint8_t             peek_buf[4];
    size_t              peek_len;
};

struct SummaSchemeEnvSpec_t {
    SummaSchemeGCNode      gc;
    SummaSchemeEnvironment env;
    bool                   immutable;
};

typedef struct {
    SummaSchemeValue       name;
    SummaSchemeEnvironment exports_env;
    SummaSchemeEnvironment body_env;
} SummaSchemeLibEntry;

struct SummaSchemeLibRegistry_t {
    SummaSchemeGCNode    gc;
    SummaSchemeParameter std_in_param;
    SummaSchemeParameter std_out_param;
    SummaSchemeParameter std_err_param;
    SummaSchemeLibEntry* entries;
    size_t               length;
    size_t               capacity;
    char**               search_paths;
    size_t               search_path_len;
    size_t               search_path_cap;
    SummaSchemeValue*    loading_names;
    size_t               loading_len;
    size_t               loading_cap;
};

struct SummaSchemeRecordDesc_t {
    SummaSchemeGCNode     gc;
    SummaSchemeSymbolName name;
    SummaSchemeSymbolList field_names;
};

struct SummaSchemeRecord_t {
    SummaSchemeGCNode     gc;
    SummaSchemeRecordDesc desc;
    SummaSchemeValue*     fields;
    size_t                field_count;
};

bool summa_scheme_truthy(const SummaSchemeValue* value) {
    return !(value->type == SummaSchemeBooleanType && !value->value.boolean.value);
}

static void summa_scheme_describe(const SummaSchemeValue* value, char* buffer, size_t size) {
    switch (value->type) {
    case SummaSchemeBooleanType: {
        snprintf(buffer, size, "%s", value->value.boolean.value ? SUMMA_SCHEME_TRUE : SUMMA_SCHEME_FALSE);
    } break;
    case SummaSchemeBytevectorType: {
        snprintf(buffer, size, "a bytevector");
    } break;
    case SummaSchemeCharacterType: {
        const uint32_t cp = value->value.character.value;
        if (cp >= 0x20u && cp < 0x7Fu) {
            snprintf(buffer, size, "#\\%c", (char)cp);
        } else {
            snprintf(buffer, size, "#\\x%" PRIx32, cp);
        }
    } break;
    case SummaSchemeBigIntType:
    case SummaSchemeComplexType:
    case SummaSchemeFloatingType:
    case SummaSchemeIntegerType:
    case SummaSchemeRationalType: {
        if (size > 0u) {
            char* ns = summa_scheme_number_to_cstr(value, 10);
            if (ns) {
                snprintf(buffer, size, "%s", ns);
                free(ns);
            } else {
                buffer[0] = '\0';
            }
        }
    } break;
    case SummaSchemeContinuationType: {
        snprintf(buffer, size, "#<continuation>");
    } break;
    case SummaSchemeEnvType: {
        snprintf(buffer, size, "#<environment>");
    } break;
    case SummaSchemeEofType: {
        snprintf(buffer, size, "#<eof>");
    } break;
    case SummaSchemeErrorObjType: {
        const char* msg =
            (value->value.error_obj && value->value.error_obj->message) ? value->value.error_obj->message->value : "";
        snprintf(buffer, size, "#<error-object \"%.96s\">", msg);
    } break;
    case SummaSchemeNullType: {
        snprintf(buffer, size, "()");
    } break;
    case SummaSchemePairType: {
        snprintf(buffer, size, "a pair");
    } break;
    case SummaSchemeParameterType: {
        snprintf(buffer, size, "#<parameter>");
    } break;
    case SummaSchemePortType: {
        snprintf(buffer, size, "#<port>");
    } break;
    case SummaSchemeProcedureType: {
        snprintf(buffer, size, "#<procedure %s>", value->value.procedure.name->value);
    } break;
    case SummaSchemePromiseType: {
        snprintf(buffer, size, "#<promise>");
    } break;
    case SummaSchemeRecordDescType: {
        const char* rname =
            (value->value.record_desc && value->value.record_desc->name) ? value->value.record_desc->name->value : "";
        snprintf(buffer, size, "#<record-type %.96s>", rname);
    } break;
    case SummaSchemeRecordType: {
        const char* rname = (value->value.record && value->value.record->desc && value->value.record->desc->name)
                                ? value->value.record->desc->name->value
                                : "";
        snprintf(buffer, size, "#<record %.96s>", rname);
    } break;
    case SummaSchemeStringType: {
        snprintf(buffer, size, "\"%.100s\"", value->value.string.value->value);
    } break;
    case SummaSchemeSymbolType: {
        snprintf(buffer, size, "%.120s", value->value.symbol.value->value);
    } break;
    case SummaSchemeSynIdType: {
        const char* sn = (value->value.syn_id && value->value.syn_id->sym) ? value->value.syn_id->sym->value : "";
        snprintf(buffer, size, "%.120s", sn);
    } break;
    case SummaSchemeSyntaxType: {
        snprintf(buffer, size, "#<syntax %s>", value->value.syntax.name->value);
    } break;
    case SummaSchemeUnspecifiedType: {
        snprintf(buffer, size, "#<unspecified>");
    } break;
    case SummaSchemeValuesType: {
        snprintf(buffer, size, "#<values>");
    } break;
    case SummaSchemeVectorType: {
        snprintf(buffer, size, "a vector");
    } break;
    }
}

#define SUMMA_SCHEME_DESCRIPTION_LENGTH 128

static SummaSchemeError summa_scheme_wrong_type_to_apply(const SummaSchemeValue* operator_value) {
    char described[SUMMA_SCHEME_DESCRIPTION_LENGTH];
    summa_scheme_describe(operator_value, described, sizeof(described));
    snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "Wrong type to apply: %s", described);
    return summa_make_error(ERROR_MESSAGE);
}

static size_t SUMMA_SCHEME_DEPTH = 0;

SummaSchemeError
summa_scheme_evaluate(const SummaSchemeEnvironment env, const SummaSchemeValue in, SummaSchemeValue* out) {
    if (!out) {
        return summa_make_error("summa_scheme_evaluate - Out file was null");
    }
    *out = summa_scheme_unspecified();

    if (SUMMA_SCHEME_DEPTH >= SUMMA_SCHEME_MAX_DEPTH) {
        return summa_make_error(
            "summa_scheme_evaluate - recursion limit exceeded (non-tail recursion needs a C frame per level)");
    }
    SUMMA_SCHEME_DEPTH++;
    const SummaSchemeError err = summa_scheme_eval_cek(env, &in, nullptr, nullptr, out);
    SUMMA_SCHEME_DEPTH--;
    return err;
}

typedef enum {
    SUMMA_PRINT_WRITE,
    SUMMA_PRINT_WRITE_SHARED,
    SUMMA_PRINT_WRITE_SIMPLE,
    SUMMA_PRINT_DISPLAY,
} SummaSchemePrintMode;

typedef struct {
    const void* ptr;
    uint32_t    visits;
    bool        on_stack;
    bool        is_cyclic;
    bool        emitted;
    int         label;
} SummaSchemePrintEntry;

typedef struct {
    SummaSchemePrintEntry* items;
    size_t                 len;
    size_t                 cap;
    int                    next_label;
    bool                   shared_labels;
} SummaSchemePrintGraph;

static SummaSchemePrintEntry* summa_scheme_print_graph_find(const SummaSchemePrintGraph* g, const void* ptr) {
    for (size_t i = 0; i < g->len; i++) {
        if (g->items[i].ptr == ptr) {
            return &g->items[i];
        }
    }
    return nullptr;
}

static SummaSchemePrintEntry* summa_scheme_print_graph_add(SummaSchemePrintGraph* g, const void* ptr) {
    if (g->len == g->cap) {
        g->cap   = g->cap ? g->cap * 2 : 16;
        g->items = realloc(g->items, g->cap * sizeof(SummaSchemePrintEntry));
        assert(g->items);
    }
    g->items[g->len] = (SummaSchemePrintEntry){
        .ptr = ptr, .visits = 0, .on_stack = false, .is_cyclic = false, .emitted = false, .label = -1};
    return &g->items[g->len++];
}

static void summa_scheme_print_graph_prescan(SummaSchemePrintGraph* g, const SummaSchemeValue* v) {
    const void* key = nullptr;
    if (v->type == SummaSchemePairType && v->value.pair) {
        key = v->value.pair;
    } else if (v->type == SummaSchemeVectorType && v->value.vector.value) {
        key = v->value.vector.value;
    } else {
        return;
    }

    SummaSchemePrintEntry* entry = summa_scheme_print_graph_find(g, key);
    if (entry) {
        entry->visits++;
        if (entry->on_stack) {
            entry->is_cyclic = true;
        }
        return;
    }
    const size_t idx = g->len;
    entry            = summa_scheme_print_graph_add(g, key);
    entry->visits    = 1;
    entry->on_stack  = true;

    if (v->type == SummaSchemePairType) {
        const SummaSchemePair p = v->value.pair;
        summa_scheme_print_graph_prescan(g, &p->car);
        summa_scheme_print_graph_prescan(g, &p->cdr);
    } else if (v->type == SummaSchemeVectorType) {
        const SummaList vec = v->value.vector.value;
        for (size_t i = 0; i < vec->length; i++) {
            summa_scheme_print_graph_prescan(g, &vec->value[i]);
        }
    }

    g->items[idx].on_stack = false;
}

static bool summa_scheme_print_needs_label(const SummaSchemePrintGraph* g,
                                           SummaSchemePrintMode         mode,
                                           const void*                  key,
                                           SummaSchemePrintEntry**      out_entry) {
    if (mode == SUMMA_PRINT_WRITE_SIMPLE || !key) {
        if (out_entry) {
            *out_entry = nullptr;
        }
        return false;
    }
    SummaSchemePrintEntry* e = summa_scheme_print_graph_find(g, key);
    if (out_entry) {
        *out_entry = e;
    }
    if (!e) {
        return false;
    }
    return e->is_cyclic || (mode == SUMMA_PRINT_WRITE_SHARED && e->visits > 1);
}

static bool summa_scheme_symbol_needs_pipe(const char* s, size_t len) {
    if (!s || len == 0) {
        return true;
    }
    if (s[0] == '#' || s[0] == '\'' || s[0] == '`' || s[0] == ',') {
        return true;
    }
    if (len == 1 && s[0] == '.') {
        return true;
    }
    bool             bp  = false;
    SummaSchemeValue tmp = {};
    if (summa_scheme_parse_number(s, len, 10, &bp, &tmp)) {
        summa_scheme_value_free(&tmp);
        return true;
    }
    for (size_t i = 0; i < len; i++) {
        const unsigned char ch = (unsigned char)s[i];
        if (ch < 0x20u || ch == 0x7Fu || summa_scheme_read_is_delimiter((char)ch) || ch == '\\') {
            return true;
        }
        if (ch >= 0x80u) {
            uint32_t cp   = 0;
            size_t   clen = 0;
            if (summa_scheme_utf8_decode_strict(s + i, len - i, &cp, &clen)) {
                if (summa_scheme_char_is_whitespace(cp)) {
                    return true;
                }
                i += clen - 1u;
            }
        }
    }
    return false;
}

typedef struct {
    FILE*           fp;
    SummaSchemePort port;
} SummaSchemeOutSink;

static FILE* summa_scheme_port_resolved_fp(const SummaSchemePort p) {
    if (!p) {
        return nullptr;
    }
    switch (p->kind) {
    case SUMMA_PORT_STD_IN:
        return stdin;
    case SUMMA_PORT_STD_OUT:
        return SUMMA_SCHEME_OUTPUT ? SUMMA_SCHEME_OUTPUT : stdout;
    case SUMMA_PORT_STD_ERR:
        return stderr;
    case SUMMA_PORT_FILE:
        return p->fp;
    case SUMMA_PORT_MEMORY:
        return nullptr;
    }
    return nullptr;
}

static void summa_scheme_port_ensure_mem_cap(SummaSchemePort p, size_t extra) {
    const size_t need = p->len + extra + 1u;
    if (need <= p->cap) {
        return;
    }
    size_t ncap = p->cap ? p->cap * 2u : 64u;
    while (ncap < need) {
        ncap *= 2u;
    }
    uint8_t* nb = realloc(p->buf, ncap);
    assert(nb);
    p->buf = nb;
    p->cap = ncap;
}

static void summa_scheme_sink_write(SummaSchemeOutSink* sink, const void* data, size_t n) {
    if (n == 0) {
        return;
    }
    if (sink->fp) {
        fwrite(data, 1, n, sink->fp);
        return;
    }
    SummaSchemePort p = sink->port;
    if (!p) {
        return;
    }
    FILE* fp = summa_scheme_port_resolved_fp(p);
    if (fp) {
        fwrite(data, 1, n, fp);
        return;
    }
    summa_scheme_port_ensure_mem_cap(p, n);
    memcpy(p->buf + p->len, data, n);
    p->len += n;
    p->buf[p->len] = '\0';
}

static void summa_scheme_sink_putc(SummaSchemeOutSink* sink, int ch) {
    const uint8_t b = (uint8_t)ch;
    summa_scheme_sink_write(sink, &b, 1u);
}

static void summa_scheme_sink_puts(SummaSchemeOutSink* sink, const char* s) {
    if (s) {
        summa_scheme_sink_write(sink, s, strlen(s));
    }
}

static void summa_scheme_sink_printf(SummaSchemeOutSink* sink, const char* fmt, ...) {
    char    stack_buf[512];
    va_list ap;
    va_start(ap, fmt);
    va_list ap2;
    va_copy(ap2, ap);
    const int needed = vsnprintf(stack_buf, sizeof(stack_buf), fmt, ap);
    va_end(ap);
    if (needed >= 0 && (size_t)needed < sizeof(stack_buf)) {
        summa_scheme_sink_write(sink, stack_buf, (size_t)needed);
    } else if (needed >= (int)sizeof(stack_buf)) {
        char* dyn = malloc((size_t)needed + 1u);
        assert(dyn);
        vsnprintf(dyn, (size_t)needed + 1u, fmt, ap2);
        summa_scheme_sink_write(sink, dyn, (size_t)needed);
        free(dyn);
    }
    va_end(ap2);
}

static SummaSchemeError summa_scheme_print_node(const SummaSchemeValue value,
                                                SummaSchemeOutSink*    out,
                                                SummaSchemePrintMode   mode,
                                                SummaSchemePrintGraph* g,
                                                size_t                 depth) {
    if (!out || (!out->fp && !out->port)) {
        return summa_make_error("summa_scheme_print - Out file was null");
    }
    if (mode == SUMMA_PRINT_WRITE_SIMPLE && depth > SUMMA_SCHEME_READ_MAX_DEPTH * 4u) {
        summa_scheme_sink_puts(out, "...");
        return summa_success();
    }
    const bool readable = (mode != SUMMA_PRINT_DISPLAY);

    switch (value.type) {
    case SummaSchemeBooleanType: {
        summa_scheme_sink_puts(out, value.value.boolean.value ? SUMMA_SCHEME_TRUE : SUMMA_SCHEME_FALSE);
    } break;
    case SummaSchemeBytevectorType: {
        const SummaSchemeBytevectorData bv = value.value.bytevector.value;
        summa_scheme_sink_puts(out, "#u8(");
        for (size_t i = 0; bv && i < bv->length; i++) {
            if (i > 0) {
                summa_scheme_sink_putc(out, ' ');
            }
            summa_scheme_sink_printf(out, "%u", (unsigned)bv->data[i]);
        }
        summa_scheme_sink_putc(out, ')');
    } break;
    case SummaSchemeCharacterType: {
        const uint32_t cp = value.value.character.value;
        char           utf8[4];
        const size_t   ulen = summa_scheme_utf8_encode(cp, utf8);
        if (!readable) {
            if (ulen > 0) {
                summa_scheme_sink_write(out, utf8, ulen);
            }
            break;
        }
        const char* name = summa_scheme_char_name(cp);
        if (name) {
            summa_scheme_sink_printf(out, "#\\%s", name);
        } else if (cp < 0x20u || cp == 0x7Fu) {
            summa_scheme_sink_printf(out, "#\\x%" PRIx32, cp);
        } else if (ulen > 0) {
            summa_scheme_sink_puts(out, "#\\");
            summa_scheme_sink_write(out, utf8, ulen);
        } else {
            summa_scheme_sink_printf(out, "#\\x%" PRIx32, cp);
        }
    } break;
    case SummaSchemeBigIntType:
    case SummaSchemeComplexType:
    case SummaSchemeFloatingType:
    case SummaSchemeIntegerType:
    case SummaSchemeRationalType: {
        char* ns = summa_scheme_number_to_cstr(&value, 10);
        if (ns) {
            summa_scheme_sink_puts(out, ns);
            free(ns);
        }
    } break;
    case SummaSchemeNullType: {
        summa_scheme_sink_puts(out, "()");
    } break;
    case SummaSchemePairType: {
        SummaSchemePair        pair  = value.value.pair;
        SummaSchemePrintEntry* entry = nullptr;
        if (summa_scheme_print_needs_label(g, mode, pair, &entry)) {
            if (entry->emitted) {
                summa_scheme_sink_printf(out, "#%d#", entry->label);
                break;
            }
            if (entry->label < 0) {
                entry->label = g->next_label++;
            }
            entry->emitted = true;
            summa_scheme_sink_printf(out, "#%d=", entry->label);
        }
        summa_scheme_sink_putc(out, '(');
        SummaSchemeError err = summa_scheme_print_node(pair->car, out, mode, g, depth + 1);
        if (err.had) {
            return err;
        }
        SummaSchemeValue cur = pair->cdr;
        while (cur.type == SummaSchemePairType && cur.value.pair) {
            SummaSchemePrintEntry* next_entry = nullptr;
            if (summa_scheme_print_needs_label(g, mode, cur.value.pair, &next_entry)) {
                break;
            }
            summa_scheme_sink_putc(out, ' ');
            err = summa_scheme_print_node(cur.value.pair->car, out, mode, g, depth + 1);
            if (err.had) {
                return err;
            }
            cur = cur.value.pair->cdr;
        }
        if (cur.type != SummaSchemeNullType) {
            summa_scheme_sink_puts(out, " . ");
            err = summa_scheme_print_node(cur, out, mode, g, depth + 1);
            if (err.had) {
                return err;
            }
        }
        summa_scheme_sink_putc(out, ')');
    } break;
    case SummaSchemeProcedureType: {
        summa_scheme_sink_printf(out, "#<procedure %s (", value.value.procedure.name->value);
        SummaSchemeSymbolList bindings = value.value.procedure.bindings;
        if (bindings) {
            for (size_t i = 0; i < bindings->length; i++) {
                SummaSchemeSymbol binding = bindings->value[i];
                if (i != 0) {
                    summa_scheme_sink_printf(out, " %s", binding.value->value);
                } else {
                    summa_scheme_sink_puts(out, binding.value->value);
                }
            }
            if (value.value.procedure.rest_param) {
                if (bindings->length > 0) {
                    summa_scheme_sink_printf(out, " . %s", value.value.procedure.rest_param->value);
                } else {
                    summa_scheme_sink_puts(out, value.value.procedure.rest_param->value);
                }
            }
        } else if (value.value.procedure.rest_param) {
            summa_scheme_sink_puts(out, value.value.procedure.rest_param->value);
        } else if (value.value.procedure.native) {
            summa_scheme_sink_puts(out, "native");
        }
        summa_scheme_sink_puts(out, ")>");
    } break;
    case SummaSchemeStringType: {
        const SummaString str = value.value.string.value;
        if (!readable) {
            if (str && str->length > 0) {
                summa_scheme_sink_write(out, str->value, str->length);
            }
            break;
        }
        summa_scheme_sink_putc(out, '"');
        for (size_t i = 0; str && i < str->length; i++) {
            const unsigned char ch = (unsigned char)str->value[i];
            switch (ch) {
            case '\a':
                summa_scheme_sink_puts(out, "\\a");
                break;
            case '\b':
                summa_scheme_sink_puts(out, "\\b");
                break;
            case '\t':
                summa_scheme_sink_puts(out, "\\t");
                break;
            case '\n':
                summa_scheme_sink_puts(out, "\\n");
                break;
            case '\r':
                summa_scheme_sink_puts(out, "\\r");
                break;
            case '"':
                summa_scheme_sink_puts(out, "\\\"");
                break;
            case '\\':
                summa_scheme_sink_puts(out, "\\\\");
                break;
            default:
                if (ch < 0x20u || ch == 0x7Fu) {
                    summa_scheme_sink_printf(out, "\\x%x;", (unsigned)ch);
                } else {
                    summa_scheme_sink_putc(out, (int)ch);
                }
                break;
            }
        }
        summa_scheme_sink_putc(out, '"');
    } break;
    case SummaSchemeSymbolType: {
        const SummaSchemeSymbolName sym = value.value.symbol.value;
        if (!readable || !summa_scheme_symbol_needs_pipe(sym->value, sym->length)) {
            if (sym->length > 0) {
                summa_scheme_sink_write(out, sym->value, sym->length);
            }
            break;
        }
        summa_scheme_sink_putc(out, '|');
        for (size_t i = 0; i < sym->length; i++) {
            const unsigned char ch = (unsigned char)sym->value[i];
            if (ch == '|') {
                summa_scheme_sink_puts(out, "\\|");
            } else if (ch == '\\') {
                summa_scheme_sink_puts(out, "\\\\");
            } else if (ch == '\a') {
                summa_scheme_sink_puts(out, "\\a");
            } else if (ch == '\b') {
                summa_scheme_sink_puts(out, "\\b");
            } else if (ch == '\t') {
                summa_scheme_sink_puts(out, "\\t");
            } else if (ch == '\n') {
                summa_scheme_sink_puts(out, "\\n");
            } else if (ch == '\r') {
                summa_scheme_sink_puts(out, "\\r");
            } else if (ch < 0x20u || ch == 0x7Fu) {
                summa_scheme_sink_printf(out, "\\x%x;", (unsigned)ch);
            } else {
                summa_scheme_sink_putc(out, (int)ch);
            }
        }
        summa_scheme_sink_putc(out, '|');
    } break;
    case SummaSchemeSyntaxType: {
        summa_scheme_sink_printf(out, "#<syntax %s>", value.value.syntax.name->value);
    } break;
    case SummaSchemeSynIdType: {
        const char* sn = (value.value.syn_id && value.value.syn_id->sym) ? value.value.syn_id->sym->value : "";
        summa_scheme_sink_puts(out, sn);
    } break;
    case SummaSchemeContinuationType: {
        summa_scheme_sink_puts(out, "#<continuation>");
    } break;
    case SummaSchemeEnvType: {
        summa_scheme_sink_puts(out, "#<environment>");
    } break;
    case SummaSchemeEofType: {
        summa_scheme_sink_puts(out, "#<eof>");
    } break;
    case SummaSchemeErrorObjType: {
        const char* msg =
            (value.value.error_obj && value.value.error_obj->message) ? value.value.error_obj->message->value : "";
        summa_scheme_sink_printf(out, "#<error-object \"%s\">", msg);
    } break;
    case SummaSchemeParameterType: {
        summa_scheme_sink_puts(out, "#<parameter>");
    } break;
    case SummaSchemePortType: {
        summa_scheme_sink_puts(out, "#<port>");
    } break;
    case SummaSchemePromiseType: {
        summa_scheme_sink_puts(out, "#<promise>");
    } break;
    case SummaSchemeRecordDescType: {
        const char* rname =
            (value.value.record_desc && value.value.record_desc->name) ? value.value.record_desc->name->value : "";
        summa_scheme_sink_printf(out, "#<record-type %s>", rname);
    } break;
    case SummaSchemeRecordType: {
        const char* rname = (value.value.record && value.value.record->desc && value.value.record->desc->name)
                                ? value.value.record->desc->name->value
                                : "";
        summa_scheme_sink_printf(out, "#<record %s>", rname);
    } break;
    case SummaSchemeValuesType: {
        const SummaList vs = value.value.values_list;
        for (size_t i = 0; vs && i < vs->length; i++) {
            if (i > 0) {
                summa_scheme_sink_putc(out, '\n');
            }
            const SummaSchemeError err = summa_scheme_print_node(vs->value[i], out, mode, g, depth + 1);
            if (err.had) {
                return err;
            }
        }
    } break;
    case SummaSchemeUnspecifiedType: {
        summa_scheme_sink_puts(out, "#<unspecified>");
    } break;
    case SummaSchemeVectorType: {
        SummaList              vec   = value.value.vector.value;
        SummaSchemePrintEntry* entry = nullptr;
        if (summa_scheme_print_needs_label(g, mode, vec, &entry)) {
            if (entry->emitted) {
                summa_scheme_sink_printf(out, "#%d#", entry->label);
                break;
            }
            if (entry->label < 0) {
                entry->label = g->next_label++;
            }
            entry->emitted = true;
            summa_scheme_sink_printf(out, "#%d=", entry->label);
        }
        summa_scheme_sink_puts(out, "#(");
        for (size_t i = 0; vec && i < vec->length; i++) {
            if (i != 0) {
                summa_scheme_sink_putc(out, ' ');
            }
            SummaSchemeError err = summa_scheme_print_node(vec->value[i], out, mode, g, depth + 1);
            if (err.had) {
                return err;
            }
        }
        summa_scheme_sink_putc(out, ')');
    } break;
    default: {
        return summa_make_error("summa_scheme_print - Invalid value type");
    }
    }

    return summa_success();
}

static SummaSchemeError
summa_scheme_print_to_sink(const SummaSchemeValue value, SummaSchemeOutSink* sink, SummaSchemePrintMode mode) {
    SummaSchemePrintGraph g = {
        .items = nullptr, .len = 0, .cap = 0, .next_label = 0, .shared_labels = (mode == SUMMA_PRINT_WRITE_SHARED)};
    if (mode != SUMMA_PRINT_WRITE_SIMPLE) {
        summa_scheme_print_graph_prescan(&g, &value);
    }
    const SummaSchemeError err = summa_scheme_print_node(value, sink, mode, &g, 0);
    free(g.items);
    return err;
}

static SummaSchemeError
summa_scheme_print_with_mode(const SummaSchemeValue value, FILE* out, SummaSchemePrintMode mode) {
    if (!out) {
        return summa_make_error("summa_scheme_print - Out file was null");
    }
    SummaSchemeOutSink sink = {.fp = out, .port = nullptr};
    return summa_scheme_print_to_sink(value, &sink, mode);
}

static SummaSchemeError
summa_scheme_port_print_with_mode(const SummaSchemeValue value, SummaSchemePort port, SummaSchemePrintMode mode) {
    if (!port || !port->is_output || port->output_closed || !port->is_textual) {
        return summa_make_error("write - port must be an open textual output port");
    }
    SummaSchemeOutSink sink = {.fp = nullptr, .port = port};
    return summa_scheme_print_to_sink(value, &sink, mode);
}

SummaSchemeError summa_scheme_print(const SummaSchemeValue value, FILE* out) {
    return summa_scheme_print_with_mode(value, out, SUMMA_PRINT_WRITE);
}

SummaSchemeError summa_scheme_display(const SummaSchemeValue value, FILE* out) {
    return summa_scheme_print_with_mode(value, out, SUMMA_PRINT_DISPLAY);
}

#pragma region Unified GC registry and counted payloads

static SummaSchemeGCNode* SUMMA_SCHEME_GC_REGISTRY       = nullptr;
static size_t             SUMMA_SCHEME_LIVE_GC_NODES     = 0;
static size_t             SUMMA_SCHEME_LIVE_ENVIRONMENTS = 0;

#define SUMMA_SCHEME_GC_MIN_THRESHOLD 256
static size_t SUMMA_SCHEME_GC_THRESHOLD = SUMMA_SCHEME_GC_MIN_THRESHOLD;
static bool   SUMMA_SCHEME_GC_RUNNING   = false;

static void summa_scheme_gc_collect_if_due(void);

static void summa_scheme_gc_register(SummaSchemeGCNode* node, SummaSchemeGCNodeKind kind, void* payload_base) {
    node->kind          = kind;
    node->payload_base  = payload_base;
    node->trial_count   = 0;
    node->reachable     = false;
    node->registry_prev = nullptr;
    node->registry_next = SUMMA_SCHEME_GC_REGISTRY;
    if (node->registry_next) {
        node->registry_next->registry_prev = node;
    }
    SUMMA_SCHEME_GC_REGISTRY = node;
    SUMMA_SCHEME_LIVE_GC_NODES++;
    if (kind == SUMMA_GC_ENV) {
        SUMMA_SCHEME_LIVE_ENVIRONMENTS++;
    }
}

static void summa_scheme_gc_unregister(SummaSchemeGCNode* node) {
    if (node->registry_prev) {
        node->registry_prev->registry_next = node->registry_next;
    } else if (SUMMA_SCHEME_GC_REGISTRY == node) {
        SUMMA_SCHEME_GC_REGISTRY = node->registry_next;
    }
    if (node->registry_next) {
        node->registry_next->registry_prev = node->registry_prev;
    }
    node->registry_prev = nullptr;
    node->registry_next = nullptr;
    if (SUMMA_SCHEME_LIVE_GC_NODES > 0) {
        SUMMA_SCHEME_LIVE_GC_NODES--;
    }
    if (node->kind == SUMMA_GC_ENV && SUMMA_SCHEME_LIVE_ENVIRONMENTS > 0) {
        SUMMA_SCHEME_LIVE_ENVIRONMENTS--;
    }
}

static RefCount summa_scheme_gc_node_ref(const SummaSchemeGCNode* node) {
    return (RefCount)node->payload_base - 1;
}

size_t summa_scheme_environment_live_count(void) {
    return SUMMA_SCHEME_LIVE_ENVIRONMENTS;
}

size_t summa_scheme_gc_live_count(void) {
    return SUMMA_SCHEME_LIVE_GC_NODES;
}

static RefCount summa_scheme_list_ref(const SummaList list) {
    return (RefCount)(void*)list - 1;
}

static RefCount summa_scheme_string_ref(const SummaString string) {
    return (RefCount)(void*)string - 1;
}

static RefCount summa_scheme_bytevector_ref(const SummaSchemeBytevectorData bv) {
    return (RefCount)(void*)bv - 1;
}

static void summa_scheme_bytevector_destroy(void* payload) {
    SummaSchemeBytevectorData bv = (SummaSchemeBytevectorData)payload;
    free(bv->data);
    bv->data   = nullptr;
    bv->length = 0;
}

SummaSchemeBytevectorData summa_scheme_bytevector_make(size_t length, uint8_t fill) {
    const RefCount ref = ref_count_make_with_destructor(SummaSchemeBytevectorData_t, summa_scheme_bytevector_destroy);
    assert(ref);
    const SummaSchemeBytevectorData bv = ref_count_as(ref, SummaSchemeBytevectorData);
    bv->data                           = length > 0 ? malloc(length) : nullptr;
    if (length > 0) {
        assert(bv->data);
        memset(bv->data, fill, length);
    }
    bv->length = length;
    return bv;
}

SummaSchemeBytevectorData summa_scheme_bytevector_make_from_bytes(const uint8_t* bytes, size_t length) {
    const RefCount ref = ref_count_make_with_destructor(SummaSchemeBytevectorData_t, summa_scheme_bytevector_destroy);
    assert(ref);
    const SummaSchemeBytevectorData bv = ref_count_as(ref, SummaSchemeBytevectorData);
    bv->data                           = length > 0 ? malloc(length) : nullptr;
    if (length > 0) {
        assert(bv->data);
        if (bytes) {
            memcpy(bv->data, bytes, length);
        } else {
            memset(bv->data, 0, length);
        }
    }
    bv->length = length;
    return bv;
}

SummaSchemeBytevectorData summa_scheme_bytevector_retain(const SummaSchemeBytevectorData bv) {
    if (bv) {
        ref_count_acquire(summa_scheme_bytevector_ref(bv));
    }
    return bv;
}

void summa_scheme_bytevector_release(const SummaSchemeBytevectorData bv) {
    if (bv) {
        ref_count_release(summa_scheme_bytevector_ref(bv));
    }
}

size_t summa_scheme_bytevector_ref_count(const SummaSchemeBytevectorData bv) {
    return bv ? summa_scheme_bytevector_ref(bv)->count : 0;
}

static RefCount summa_scheme_pair_ref(const SummaSchemePair pair) {
    return (RefCount)(void*)pair - 1;
}

static RefCount summa_scheme_symbol_list_ref(const SummaSchemeSymbolList list) {
    return (RefCount)(void*)list - 1;
}

static void summa_scheme_counted_list_destroy(void* payload) {
    SummaSchemeCountedList_t* node = (SummaSchemeCountedList_t*)payload;
    summa_scheme_gc_unregister(&node->gc);
    for (size_t i = 0; i < node->list.length; i++) {
        summa_scheme_value_free(&node->list.value[i]);
    }
    summa_list_dispose(&node->list);
}

static void summa_scheme_string_destroy(void* payload) {
    summa_string_dispose((SummaString)payload);
}

static void summa_scheme_pair_destroy(void* payload) {
    const SummaSchemePair pair = (SummaSchemePair)payload;
    summa_scheme_gc_unregister(&pair->gc);
    SummaSchemeValue car = pair->car;
    SummaSchemeValue cdr = pair->cdr;
    pair->car            = summa_make_scheme_null();
    pair->cdr            = summa_make_scheme_null();
    summa_scheme_value_free(&car);

    while (cdr.type == SummaSchemePairType && cdr.value.pair) {
        const SummaSchemePair next = cdr.value.pair;
        const RefCount        nref = summa_scheme_pair_ref(next);
        if (nref->count != 1) {
            ref_count_release(nref);
            return;
        }
        nref->count = 0;
        summa_scheme_gc_unregister(&next->gc);
        SummaSchemeValue ncar = next->car;
        SummaSchemeValue ncdr = next->cdr;
        free(nref);
        summa_scheme_value_free(&ncar);
        cdr = ncdr;
    }
    summa_scheme_value_free(&cdr);
}

static void summa_scheme_symbol_list_destroy(void* payload) {
    summa_symbol_list_dispose((SummaSchemeSymbolList)payload);
}

SummaList summa_scheme_list_make_with_capacity(const size_t capacity) {
    summa_scheme_gc_collect_if_due();
    const RefCount ref = ref_count_make_with_destructor(SummaSchemeCountedList_t, summa_scheme_counted_list_destroy);
    assert(ref);
    SummaSchemeCountedList_t* const node = ref_count_as(ref, SummaSchemeCountedList_t*);
    summa_list_init_with_capacity(&node->list, capacity);
    summa_scheme_gc_register(&node->gc, SUMMA_GC_LIST_PAYLOAD, node);
    return &node->list;
}

SummaList summa_scheme_list_make_empty(void) {
    return summa_scheme_list_make_with_capacity(0);
}

SummaList summa_scheme_list_make(const SummaSchemeValue* values, const size_t count) {
    const SummaList list = summa_scheme_list_make_with_capacity(count);
    for (size_t i = 0; i < count; i++) {
        summa_list_push(list, (SummaSchemeValue*)&values[i]);
    }
    return list;
}

SummaList summa_scheme_list_retain(const SummaList list) {
    if (list) {
        ref_count_acquire(summa_scheme_list_ref(list));
    }
    return list;
}

void summa_scheme_list_release(const SummaList list) {
    if (list) {
        ref_count_release(summa_scheme_list_ref(list));
    }
}

static SummaList summa_scheme_counted_body_retain(const SummaList body) {
    return summa_scheme_list_retain(body);
}

static void summa_scheme_counted_body_release(const SummaList body) {
    summa_scheme_list_release(body);
}

static SummaSchemeSymbolList summa_scheme_symbol_list_retain(const SummaSchemeSymbolList bindings) {
    if (bindings) {
        ref_count_acquire(summa_scheme_symbol_list_ref(bindings));
    }
    return bindings;
}

static void summa_scheme_symbol_list_release(const SummaSchemeSymbolList bindings) {
    if (bindings) {
        ref_count_release(summa_scheme_symbol_list_ref(bindings));
    }
}

SummaString summa_scheme_string_make_n(const char* value, size_t length) {
    const RefCount ref = ref_count_make_with_destructor(SummaString_t, summa_scheme_string_destroy);
    assert(ref);
    const SummaString string = ref_count_as(ref, SummaString);
    summa_string_init_with_capacity(string, length + 1u);
    if (length > 0 && value) {
        memcpy(string->value, value, length);
    }
    string->value[length] = '\0';
    string->length        = length;
    return string;
}

SummaString summa_scheme_string_make(const char* value) {
    return summa_scheme_string_make_n(value, value ? strlen(value) : 0u);
}

SummaString summa_scheme_string_retain(const SummaString string) {
    if (string) {
        ref_count_acquire(summa_scheme_string_ref(string));
    }
    return string;
}

void summa_scheme_string_release(const SummaString string) {
    if (string) {
        ref_count_release(summa_scheme_string_ref(string));
    }
}

SummaSchemePair summa_scheme_pair_make_raw(SummaSchemeValue car, SummaSchemeValue cdr) {
    summa_scheme_gc_collect_if_due();
    const RefCount ref = ref_count_make_with_destructor(struct SummaSchemePair_t, summa_scheme_pair_destroy);
    assert(ref);
    const SummaSchemePair pair = ref_count_as(ref, SummaSchemePair);
    pair->car                  = car;
    pair->cdr                  = cdr;
    summa_scheme_gc_register(&pair->gc, SUMMA_GC_PAIR, pair);
    return pair;
}

SummaSchemeValue summa_scheme_pair_make(SummaSchemeValue car, SummaSchemeValue cdr) {
    return summa_make_scheme_pair(summa_scheme_pair_make_raw(car, cdr));
}

SummaSchemePair summa_scheme_pair_retain(const SummaSchemePair pair) {
    if (pair) {
        ref_count_acquire(summa_scheme_pair_ref(pair));
    }
    return pair;
}

void summa_scheme_pair_release(const SummaSchemePair pair) {
    if (pair) {
        ref_count_release(summa_scheme_pair_ref(pair));
    }
}

SummaSchemeValue summa_scheme_list_from_array(const SummaSchemeValue* values, size_t count) {
    SummaSchemeValue acc = summa_make_scheme_null();
    for (size_t i = count; i > 0; i--) {
        acc = summa_scheme_pair_make(values[i - 1], acc);
    }
    return acc;
}

bool summa_scheme_is_proper_list(const SummaSchemeValue* value, size_t* out_length) {
    if (!value) {
        if (out_length) {
            *out_length = 0;
        }
        return false;
    }
    const SummaSchemeValue* slow         = value;
    const SummaSchemeValue* fast         = value;
    const SummaSchemeValue* cur          = value;
    bool                    advance_slow = false;
    size_t                  len          = 0;

    while (cur->type == SummaSchemePairType && cur->value.pair) {
        len++;
        cur = &cur->value.pair->cdr;
        if (fast->type == SummaSchemePairType && fast->value.pair) {
            fast = &fast->value.pair->cdr;
        }
        if (advance_slow) {
            if (slow->type == SummaSchemePairType && slow->value.pair) {
                slow = &slow->value.pair->cdr;
            }
            if (fast->type == SummaSchemePairType && slow->type == SummaSchemePairType &&
                fast->value.pair == slow->value.pair) {
                if (out_length) {
                    *out_length = 0;
                }
                return false;
            }
        }
        advance_slow = !advance_slow;
    }

    if (cur->type == SummaSchemeNullType) {
        if (out_length) {
            *out_length = len;
        }
        return true;
    }
    if (out_length) {
        *out_length = 0;
    }
    return false;
}

size_t summa_scheme_list_ref_count(const SummaList list) {
    return list ? summa_scheme_list_ref(list)->count : 0;
}

size_t summa_scheme_string_ref_count(const SummaString string) {
    return string ? summa_scheme_string_ref(string)->count : 0;
}

size_t summa_scheme_pair_ref_count(const SummaSchemePair pair) {
    return pair ? summa_scheme_pair_ref(pair)->count : 0;
}

#pragma endregion Unified GC registry and counted payloads

static void summa_scheme_list_copy_elements(const SummaList dest, const SummaList src) {
    for (size_t i = 0; i < src->length; i++) {
        SummaSchemeValue element;
        summa_scheme_value_copy(&element, &src->value[i]);
        summa_list_push(dest, &element);
    }
}

static SummaList summa_scheme_list_copy_deep(const SummaList src) {
    if (!src) {
        return nullptr;
    }
    const SummaList dest = summa_list_make_with_capacity(src->length);
    summa_scheme_list_copy_elements(dest, src);
    return dest;
}

#ifdef SUMMA_SCHEME_COPY_PAYLOADS
static SummaList summa_scheme_list_copy_deep_counted(const SummaList src) {
    if (!src) {
        return nullptr;
    }
    const SummaList dest = summa_scheme_list_make_with_capacity(src->length);
    summa_scheme_list_copy_elements(dest, src);
    return dest;
}
#endif

static SummaSchemeSymbolList summa_scheme_symbol_list_copy(const SummaSchemeSymbolList src) {
    if (!src) {
        return nullptr;
    }
    SummaSchemeSymbolList dest = summa_symbol_list_make_empty();
    for (size_t i = 0; i < src->length; i++) {
        summa_symbol_list_push(dest, &src->value[i]);
    }
    return dest;
}

static void summa_scheme_list_free_deep(SummaList list) {
    if (!list) {
        return;
    }
    for (size_t i = 0; i < list->length; i++) {
        summa_scheme_value_free(&list->value[i]);
    }
    summa_list_free(list);
}

#ifdef SUMMA_SCHEME_COPY_PAYLOADS
#define SUMMA_SCHEME_VECTOR_SHARE(src) summa_scheme_list_copy_deep_counted(src)
#define SUMMA_SCHEME_STRING_SHARE(src) summa_scheme_string_make_n((src)->value, (src)->length)
#else
#define SUMMA_SCHEME_VECTOR_SHARE(src) summa_scheme_list_retain(src)
#define SUMMA_SCHEME_STRING_SHARE(src) summa_scheme_string_retain(src)
#endif

SummaSchemeError summa_scheme_value_copy(SummaSchemeValue* dest, const SummaSchemeValue* src) {
    SummaSchemeValueType type = src->type;
    dest->type                = type;
    switch (type) {
    case SummaSchemeBooleanType:
    case SummaSchemeCharacterType:
    case SummaSchemeEofType:
    case SummaSchemeFloatingType:
    case SummaSchemeIntegerType:
    case SummaSchemeNullType:
    case SummaSchemeUnspecifiedType: {
        dest->value = src->value;
    } break;
    case SummaSchemeBigIntType: {
        dest->value.bigint.value = summa_scheme_rc_retain(src->value.bigint.value);
    } break;
    case SummaSchemeComplexType: {
        dest->value.complex_value.value = summa_scheme_rc_retain(src->value.complex_value.value);
    } break;
    case SummaSchemeRationalType: {
        dest->value.rational.value = summa_scheme_rc_retain(src->value.rational.value);
    } break;
    case SummaSchemeBytevectorType: {
        dest->value.bytevector.value = summa_scheme_bytevector_retain(src->value.bytevector.value);
    } break;
    case SummaSchemeContinuationType: {
        dest->value.continuation = summa_scheme_rc_retain(src->value.continuation);
    } break;
    case SummaSchemeEnvType: {
        dest->value.env_spec = summa_scheme_rc_retain(src->value.env_spec);
    } break;
    case SummaSchemeErrorObjType: {
        dest->value.error_obj = summa_scheme_rc_retain(src->value.error_obj);
    } break;
    case SummaSchemePairType: {
        dest->value.pair = summa_scheme_pair_retain(src->value.pair);
    } break;
    case SummaSchemeParameterType: {
        dest->value.parameter = summa_scheme_rc_retain(src->value.parameter);
    } break;
    case SummaSchemePortType: {
        dest->value.port = summa_scheme_rc_retain(src->value.port);
    } break;
    case SummaSchemeProcedureType: {
        dest->value.procedure.name            = src->value.procedure.name;
        dest->value.procedure.rest_param      = src->value.procedure.rest_param;
        dest->value.procedure.rest_mark       = src->value.procedure.rest_mark;
        dest->value.procedure.body_counted    = src->value.procedure.body_counted;
        dest->value.procedure.role            = src->value.procedure.role;
        dest->value.procedure.proc_id         = src->value.procedure.proc_id;
        dest->value.procedure.bindings        = nullptr;
        dest->value.procedure.body            = nullptr;
        dest->value.procedure.native          = src->value.procedure.native;
        dest->value.procedure.native_userdata = src->value.procedure.native_userdata;
        dest->value.procedure.closure         = summa_scheme_environment_acquire(src->value.procedure.closure);
        if (src->value.procedure.body_counted) {
            if (src->value.procedure.bindings) {
                dest->value.procedure.bindings = summa_scheme_symbol_list_retain(src->value.procedure.bindings);
            }
            if (src->value.procedure.body) {
                dest->value.procedure.body = summa_scheme_list_retain(src->value.procedure.body);
            }
        } else {
            if (src->value.procedure.bindings) {
                dest->value.procedure.bindings = summa_scheme_symbol_list_copy(src->value.procedure.bindings);
            }
            if (src->value.procedure.body) {
                dest->value.procedure.body = summa_scheme_list_copy_deep(src->value.procedure.body);
            }
        }
    } break;
    case SummaSchemePromiseType: {
        dest->value.promise = summa_scheme_rc_retain(src->value.promise);
    } break;
    case SummaSchemeRecordDescType: {
        dest->value.record_desc = summa_scheme_rc_retain(src->value.record_desc);
    } break;
    case SummaSchemeRecordType: {
        dest->value.record = summa_scheme_rc_retain(src->value.record);
    } break;
    case SummaSchemeStringType: {
        dest->value.string.value = SUMMA_SCHEME_STRING_SHARE(src->value.string.value);
    } break;
    case SummaSchemeSymbolType: {
        dest->value.symbol.value = src->value.symbol.value;
        dest->value.symbol.mark  = src->value.symbol.mark;
    } break;
    case SummaSchemeSynIdType: {
        dest->value.syn_id = summa_scheme_rc_retain(src->value.syn_id);
    } break;
    case SummaSchemeSyntaxType: {
        dest->value.syntax.name             = src->value.syntax.name;
        dest->value.syntax.form_id          = src->value.syntax.form_id;
        dest->value.syntax.payloads_counted = src->value.syntax.payloads_counted;
        dest->value.syntax.def_env          = summa_scheme_environment_acquire(src->value.syntax.def_env);
        dest->value.syntax.literals =
            src->value.syntax.literals ? summa_scheme_list_retain(src->value.syntax.literals) : nullptr;
        if (src->value.syntax.payloads_counted) {
            dest->value.syntax.patterns  = summa_scheme_list_retain(src->value.syntax.patterns);
            dest->value.syntax.templates = summa_scheme_list_retain(src->value.syntax.templates);
        } else {
            dest->value.syntax.patterns =
                src->value.syntax.patterns ? summa_scheme_list_copy_deep(src->value.syntax.patterns) : nullptr;
            dest->value.syntax.templates =
                src->value.syntax.templates ? summa_scheme_list_copy_deep(src->value.syntax.templates) : nullptr;
        }
    } break;
    case SummaSchemeValuesType: {
        dest->value.values_list = summa_scheme_list_retain(src->value.values_list);
    } break;
    case SummaSchemeVectorType: {
        dest->value.vector.value = SUMMA_SCHEME_VECTOR_SHARE(src->value.vector.value);
    } break;
    default: {
        return summa_make_error("summa_scheme_value_copy - Invalid scheme type provided");
    } break;
    }

    return summa_success();
}

#define SUMMA_SCHEME_FREE_HANDLE(handle, free_fn) \
    do {                                          \
        if (handle) {                             \
            free_fn(handle);                      \
            (handle) = nullptr;                   \
        }                                         \
    } while (0)

void summa_scheme_value_free(SummaSchemeValue* value) {
    if (!value) {
        return;
    }
    switch (value->type) {
    case SummaSchemeBooleanType:
    case SummaSchemeCharacterType:
    case SummaSchemeEofType:
    case SummaSchemeFloatingType:
    case SummaSchemeIntegerType:
    case SummaSchemeNullType:
    case SummaSchemeSymbolType:
    case SummaSchemeUnspecifiedType: {
    } break;
    case SummaSchemeBigIntType: {
        SUMMA_SCHEME_FREE_HANDLE(value->value.bigint.value, summa_scheme_rc_release);
    } break;
    case SummaSchemeComplexType: {
        SUMMA_SCHEME_FREE_HANDLE(value->value.complex_value.value, summa_scheme_rc_release);
    } break;
    case SummaSchemeRationalType: {
        SUMMA_SCHEME_FREE_HANDLE(value->value.rational.value, summa_scheme_rc_release);
    } break;
    case SummaSchemeBytevectorType: {
        SUMMA_SCHEME_FREE_HANDLE(value->value.bytevector.value, summa_scheme_bytevector_release);
    } break;
    case SummaSchemeContinuationType: {
        SUMMA_SCHEME_FREE_HANDLE(value->value.continuation, summa_scheme_rc_release);
    } break;
    case SummaSchemeEnvType: {
        SUMMA_SCHEME_FREE_HANDLE(value->value.env_spec, summa_scheme_rc_release);
    } break;
    case SummaSchemeErrorObjType: {
        SUMMA_SCHEME_FREE_HANDLE(value->value.error_obj, summa_scheme_rc_release);
    } break;
    case SummaSchemePairType: {
        SUMMA_SCHEME_FREE_HANDLE(value->value.pair, summa_scheme_pair_release);
    } break;
    case SummaSchemeParameterType: {
        SUMMA_SCHEME_FREE_HANDLE(value->value.parameter, summa_scheme_rc_release);
    } break;
    case SummaSchemePortType: {
        SUMMA_SCHEME_FREE_HANDLE(value->value.port, summa_scheme_rc_release);
    } break;
    case SummaSchemeProcedureType: {
        SUMMA_SCHEME_FREE_HANDLE(value->value.procedure.closure, summa_scheme_environment_release);
        if (value->value.procedure.body_counted) {
            SUMMA_SCHEME_FREE_HANDLE(value->value.procedure.bindings, summa_scheme_symbol_list_release);
            SUMMA_SCHEME_FREE_HANDLE(value->value.procedure.body, summa_scheme_list_release);
        } else {
            SUMMA_SCHEME_FREE_HANDLE(value->value.procedure.bindings, summa_symbol_list_free);
            SUMMA_SCHEME_FREE_HANDLE(value->value.procedure.body, summa_scheme_list_free_deep);
        }
    } break;
    case SummaSchemePromiseType: {
        SUMMA_SCHEME_FREE_HANDLE(value->value.promise, summa_scheme_rc_release);
    } break;
    case SummaSchemeRecordDescType: {
        SUMMA_SCHEME_FREE_HANDLE(value->value.record_desc, summa_scheme_rc_release);
    } break;
    case SummaSchemeRecordType: {
        SUMMA_SCHEME_FREE_HANDLE(value->value.record, summa_scheme_rc_release);
    } break;
    case SummaSchemeStringType: {
        SUMMA_SCHEME_FREE_HANDLE(value->value.string.value, summa_scheme_string_release);
    } break;
    case SummaSchemeSynIdType: {
        SUMMA_SCHEME_FREE_HANDLE(value->value.syn_id, summa_scheme_rc_release);
    } break;
    case SummaSchemeSyntaxType: {
        SUMMA_SCHEME_FREE_HANDLE(value->value.syntax.def_env, summa_scheme_environment_release);
        SUMMA_SCHEME_FREE_HANDLE(value->value.syntax.literals, summa_scheme_list_release);
        if (value->value.syntax.payloads_counted) {
            SUMMA_SCHEME_FREE_HANDLE(value->value.syntax.patterns, summa_scheme_list_release);
            SUMMA_SCHEME_FREE_HANDLE(value->value.syntax.templates, summa_scheme_list_release);
        } else {
            SUMMA_SCHEME_FREE_HANDLE(value->value.syntax.patterns, summa_scheme_list_free_deep);
            SUMMA_SCHEME_FREE_HANDLE(value->value.syntax.templates, summa_scheme_list_free_deep);
        }
    } break;
    case SummaSchemeValuesType: {
        SUMMA_SCHEME_FREE_HANDLE(value->value.values_list, summa_scheme_list_release);
    } break;
    case SummaSchemeVectorType: {
        SUMMA_SCHEME_FREE_HANDLE(value->value.vector.value, summa_scheme_list_release);
    } break;
    }
}

typedef struct {
    const void* a;
    const void* b;
} SummaSchemeEqPair;

typedef struct {
    SummaSchemeEqPair* items;
    size_t             len;
    size_t             cap;
} SummaSchemeEqSeen;

static bool summa_scheme_eq_seen_has(const SummaSchemeEqSeen* seen, const void* a, const void* b) {
    for (size_t i = 0; i < seen->len; i++) {
        if ((seen->items[i].a == a && seen->items[i].b == b) || (seen->items[i].a == b && seen->items[i].b == a)) {
            return true;
        }
    }
    return false;
}

static void summa_scheme_eq_seen_push(SummaSchemeEqSeen* seen, const void* a, const void* b) {
    if (seen->len == seen->cap) {
        seen->cap   = seen->cap ? seen->cap * 2 : 32;
        seen->items = realloc(seen->items, seen->cap * sizeof(SummaSchemeEqPair));
        assert(seen->items);
    }
    seen->items[seen->len++] = (SummaSchemeEqPair){.a = a, .b = b};
}

static bool summa_scheme_double_eqv(double a, double b) {
    if (isnan(a) || isnan(b)) {
        return isnan(a) && isnan(b);
    }
    return a == b && signbit(a) == signbit(b);
}

static bool summa_scheme_real_eqv(const SummaSchemeReal* a, const SummaSchemeReal* b) {
    if (a->is_exact != b->is_exact) {
        return false;
    }
    if (a->is_exact) {
        return summa_bigint_cmp(&a->num, &b->num) == 0 && summa_bigint_cmp(&a->den, &b->den) == 0;
    }
    return summa_scheme_double_eqv(a->inexact, b->inexact);
}

static bool
summa_scheme_value_equals_rec(const SummaSchemeValue* left, const SummaSchemeValue* right, SummaSchemeEqSeen* seen) {
    if (left == right) {
        return true;
    }
    if (left == nullptr || right == nullptr) {
        return false;
    }
    if (left->type != right->type) {
        return false;
    }
    switch (left->type) {
    case SummaSchemeBooleanType: {
        return left->value.boolean.value == right->value.boolean.value;
    }
    case SummaSchemeBytevectorType: {
        const SummaSchemeBytevectorData lb = left->value.bytevector.value;
        const SummaSchemeBytevectorData rb = right->value.bytevector.value;
        if (lb == rb) {
            return true;
        }
        if (!lb || !rb || lb->length != rb->length) {
            return false;
        }
        return lb->length == 0 || memcmp(lb->data, rb->data, lb->length) == 0;
    }
    case SummaSchemeCharacterType: {
        return left->value.character.value == right->value.character.value;
    }
    case SummaSchemeBigIntType: {
        const SummaSchemeBigIntData lb = left->value.bigint.value;
        const SummaSchemeBigIntData rb = right->value.bigint.value;
        return lb == rb || (lb && rb && summa_bigint_cmp(&lb->value, &rb->value) == 0);
    }
    case SummaSchemeComplexType: {
        const SummaSchemeComplexData lc = left->value.complex_value.value;
        const SummaSchemeComplexData rc = right->value.complex_value.value;
        return lc == rc || (lc && rc && summa_scheme_real_eqv(&lc->real, &rc->real) &&
                            summa_scheme_real_eqv(&lc->imag, &rc->imag));
    }
    case SummaSchemeFloatingType: {
        return summa_scheme_double_eqv(left->value.floating.value, right->value.floating.value);
    }
    case SummaSchemeIntegerType: {
        return left->value.integer.value == right->value.integer.value;
    }
    case SummaSchemeRationalType: {
        const SummaSchemeRationalData lr = left->value.rational.value;
        const SummaSchemeRationalData rr = right->value.rational.value;
        return lr == rr ||
               (lr && rr && summa_bigint_cmp(&lr->num, &rr->num) == 0 && summa_bigint_cmp(&lr->den, &rr->den) == 0);
    }
    case SummaSchemeNullType:
    case SummaSchemeUnspecifiedType: {
        return true;
    }
    case SummaSchemePairType: {
        const SummaSchemePair lp = left->value.pair;
        const SummaSchemePair rp = right->value.pair;
        if (lp == rp) {
            return true;
        }
        if (!lp || !rp) {
            return false;
        }
        if (summa_scheme_eq_seen_has(seen, lp, rp)) {
            return true;
        }
        summa_scheme_eq_seen_push(seen, lp, rp);
        return summa_scheme_value_equals_rec(&lp->car, &rp->car, seen) &&
               summa_scheme_value_equals_rec(&lp->cdr, &rp->cdr, seen);
    }
    case SummaSchemeProcedureType: {
        if (left->value.procedure.proc_id != 0 || right->value.procedure.proc_id != 0) {
            return left->value.procedure.proc_id == right->value.procedure.proc_id;
        }
        return left->value.procedure.name == right->value.procedure.name &&
               left->value.procedure.native == right->value.procedure.native &&
               left->value.procedure.native_userdata == right->value.procedure.native_userdata;
    }
    case SummaSchemeStringType: {
        const SummaString ls = left->value.string.value;
        const SummaString rs = right->value.string.value;
        if (ls == rs) {
            return true;
        }
        if (!ls || !rs || ls->length != rs->length) {
            return false;
        }
        return ls->length == 0 || memcmp(ls->value, rs->value, ls->length) == 0;
    }
    case SummaSchemeSymbolType: {
        return left->value.symbol.value == right->value.symbol.value;
    }
    case SummaSchemeSynIdType: {
        return left->value.syn_id == right->value.syn_id;
    }
    case SummaSchemeSyntaxType: {
        return left->value.syntax.form_id == right->value.syntax.form_id &&
               left->value.syntax.name == right->value.syntax.name &&
               left->value.syntax.def_env == right->value.syntax.def_env &&
               left->value.syntax.literals == right->value.syntax.literals &&
               left->value.syntax.patterns == right->value.syntax.patterns &&
               left->value.syntax.templates == right->value.syntax.templates;
    }
    case SummaSchemeContinuationType:
        return left->value.continuation == right->value.continuation;
    case SummaSchemeEnvType:
        return left->value.env_spec == right->value.env_spec;
    case SummaSchemeEofType:
        return true;
    case SummaSchemeErrorObjType:
        return left->value.error_obj == right->value.error_obj;
    case SummaSchemeParameterType:
        return left->value.parameter == right->value.parameter;
    case SummaSchemePortType:
        return left->value.port == right->value.port;
    case SummaSchemePromiseType:
        return left->value.promise == right->value.promise;
    case SummaSchemeRecordDescType:
        return left->value.record_desc == right->value.record_desc;
    case SummaSchemeRecordType:
        return left->value.record == right->value.record;
    case SummaSchemeValuesType:
        return left->value.values_list == right->value.values_list;
    case SummaSchemeVectorType: {
        const SummaList lv = left->value.vector.value;
        const SummaList rv = right->value.vector.value;
        if (lv == rv) {
            return true;
        }
        if (!lv || !rv || lv->length != rv->length) {
            return false;
        }
        if (summa_scheme_eq_seen_has(seen, lv, rv)) {
            return true;
        }
        summa_scheme_eq_seen_push(seen, lv, rv);
        for (size_t i = 0; i < lv->length; i++) {
            if (!summa_scheme_value_equals_rec(&lv->value[i], &rv->value[i], seen)) {
                return false;
            }
        }
        return true;
    }
    default: {
        return false;
    }
    }
}

bool summa_scheme_value_equals(const SummaSchemeValue* left, const SummaSchemeValue* right) {
    SummaSchemeEqSeen seen = {};
    const bool        eq   = summa_scheme_value_equals_rec(left, right, &seen);
    free(seen.items);
    return eq;
}

#pragma region Unified Trial Deletion Collector

SUMMA_ARRAY_GENERATE_TYPE(SummaSchemeGCNodeList, gc_node_list, SummaSchemeGCNode*)

typedef enum {
    SUMMA_GC_EDGE_SUBTRACT = 0,
    SUMMA_GC_EDGE_MARK,
    SUMMA_GC_EDGE_BREAK,
} SummaSchemeGCOp;

static void
summa_scheme_gc_visit_child(SummaSchemeGCNode* target, SummaSchemeGCOp op, SummaSchemeGCNodeList worklist) {
    if (!target) {
        return;
    }
    switch (op) {
    case SUMMA_GC_EDGE_SUBTRACT: {
        assert(target->trial_count > 0);
        target->trial_count--;
    } break;
    case SUMMA_GC_EDGE_MARK: {
        if (!target->reachable) {
            target->reachable = true;
            summa_gc_node_list_push(worklist, &target);
        }
    } break;
    case SUMMA_GC_EDGE_BREAK: {
        ref_count_release(summa_scheme_gc_node_ref(target));
    } break;
    }
}

static void summa_scheme_gc_visit_value(SummaSchemeValue* val, SummaSchemeGCOp op, SummaSchemeGCNodeList worklist);

static void summa_scheme_gc_visit_uncounted_list(SummaList list, SummaSchemeGCOp op, SummaSchemeGCNodeList worklist) {
    for (size_t i = 0; list && i < list->length; i++) {
        summa_scheme_gc_visit_value(&list->value[i], op, worklist);
    }
}

#define SUMMA_SCHEME_GC_VISIT_PTR(ptr_field, gc_expr, op, worklist) \
    do {                                                            \
        if (ptr_field) {                                            \
            SummaSchemeGCNode* gc__ = (gc_expr);                    \
            if ((op) == SUMMA_GC_EDGE_BREAK) {                      \
                (ptr_field) = nullptr;                              \
            }                                                       \
            summa_scheme_gc_visit_child(gc__, (op), (worklist));    \
        }                                                           \
    } while (0)

static void summa_scheme_gc_visit_val_handle(SummaSchemeValue*     val,
                                             SummaSchemeGCNode*    target,
                                             SummaSchemeGCOp       op,
                                             SummaSchemeGCNodeList worklist) {
    if (!target) {
        return;
    }
    if (op == SUMMA_GC_EDGE_BREAK) {
        *val = summa_make_scheme_null();
    }
    summa_scheme_gc_visit_child(target, op, worklist);
}

static void summa_scheme_gc_visit_value(SummaSchemeValue* val, SummaSchemeGCOp op, SummaSchemeGCNodeList worklist) {
    switch (val->type) {
    case SummaSchemePairType: {
        summa_scheme_gc_visit_val_handle(val, val->value.pair ? &val->value.pair->gc : nullptr, op, worklist);
    } break;
    case SummaSchemeVectorType: {
        SummaSchemeGCNode* target =
            val->value.vector.value ? &((SummaSchemeCountedList_t*)val->value.vector.value)->gc : nullptr;
        summa_scheme_gc_visit_val_handle(val, target, op, worklist);
    } break;
    case SummaSchemeValuesType: {
        SummaSchemeGCNode* target =
            val->value.values_list ? &((SummaSchemeCountedList_t*)val->value.values_list)->gc : nullptr;
        summa_scheme_gc_visit_val_handle(val, target, op, worklist);
    } break;
    case SummaSchemeContinuationType: {
        summa_scheme_gc_visit_val_handle(
            val, val->value.continuation ? &val->value.continuation->gc : nullptr, op, worklist);
    } break;
    case SummaSchemeEnvType: {
        summa_scheme_gc_visit_val_handle(val, val->value.env_spec ? &val->value.env_spec->gc : nullptr, op, worklist);
    } break;
    case SummaSchemeErrorObjType: {
        summa_scheme_gc_visit_val_handle(
            val, val->value.error_obj ? &val->value.error_obj->gc : nullptr, op, worklist);
    } break;
    case SummaSchemeParameterType: {
        summa_scheme_gc_visit_val_handle(
            val, val->value.parameter ? &val->value.parameter->gc : nullptr, op, worklist);
    } break;
    case SummaSchemePortType: {
        summa_scheme_gc_visit_val_handle(val, val->value.port ? &val->value.port->gc : nullptr, op, worklist);
    } break;
    case SummaSchemePromiseType: {
        summa_scheme_gc_visit_val_handle(val, val->value.promise ? &val->value.promise->gc : nullptr, op, worklist);
    } break;
    case SummaSchemeRecordDescType: {
        summa_scheme_gc_visit_val_handle(
            val, val->value.record_desc ? &val->value.record_desc->gc : nullptr, op, worklist);
    } break;
    case SummaSchemeRecordType: {
        summa_scheme_gc_visit_val_handle(val, val->value.record ? &val->value.record->gc : nullptr, op, worklist);
    } break;
    case SummaSchemeProcedureType: {
        SUMMA_SCHEME_GC_VISIT_PTR(val->value.procedure.closure, &val->value.procedure.closure->gc, op, worklist);
        if (val->value.procedure.body) {
            if (val->value.procedure.body_counted) {
                SummaSchemeCountedList_t* cl     = (SummaSchemeCountedList_t*)val->value.procedure.body;
                SummaSchemeGCNode*        target = &cl->gc;
                if (op == SUMMA_GC_EDGE_BREAK) {
                    val->value.procedure.body = nullptr;
                }
                summa_scheme_gc_visit_child(target, op, worklist);
            } else {
                summa_scheme_gc_visit_uncounted_list(val->value.procedure.body, op, worklist);
            }
        }
    } break;
    case SummaSchemeSynIdType: {
        if (val->value.syn_id) {
            SummaSchemeGCNode* target = &val->value.syn_id->gc;
            if (op == SUMMA_GC_EDGE_BREAK) {
                val->value.syn_id = nullptr;
            }
            summa_scheme_gc_visit_child(target, op, worklist);
        }
    } break;
    case SummaSchemeSyntaxType: {
        SUMMA_SCHEME_GC_VISIT_PTR(val->value.syntax.def_env, &val->value.syntax.def_env->gc, op, worklist);
        if (val->value.syntax.literals) {
            SummaSchemeGCNode* ltarget = &((SummaSchemeCountedList_t*)val->value.syntax.literals)->gc;
            if (op == SUMMA_GC_EDGE_BREAK) {
                val->value.syntax.literals = nullptr;
            }
            summa_scheme_gc_visit_child(ltarget, op, worklist);
        }
        if (val->value.syntax.payloads_counted) {
            if (val->value.syntax.patterns) {
                SummaSchemeGCNode* ptarget = &((SummaSchemeCountedList_t*)val->value.syntax.patterns)->gc;
                if (op == SUMMA_GC_EDGE_BREAK) {
                    val->value.syntax.patterns = nullptr;
                }
                summa_scheme_gc_visit_child(ptarget, op, worklist);
            }
            if (val->value.syntax.templates) {
                SummaSchemeGCNode* ttarget = &((SummaSchemeCountedList_t*)val->value.syntax.templates)->gc;
                if (op == SUMMA_GC_EDGE_BREAK) {
                    val->value.syntax.templates = nullptr;
                }
                summa_scheme_gc_visit_child(ttarget, op, worklist);
            }
        } else {
            summa_scheme_gc_visit_uncounted_list(val->value.syntax.patterns, op, worklist);
            summa_scheme_gc_visit_uncounted_list(val->value.syntax.templates, op, worklist);
        }
    } break;
    case SummaSchemeBigIntType:
    case SummaSchemeBooleanType:
    case SummaSchemeBytevectorType:
    case SummaSchemeCharacterType:
    case SummaSchemeComplexType:
    case SummaSchemeEofType:
    case SummaSchemeFloatingType:
    case SummaSchemeIntegerType:
    case SummaSchemeNullType:
    case SummaSchemeRationalType:
    case SummaSchemeStringType:
    case SummaSchemeSymbolType:
    case SummaSchemeUnspecifiedType: {
    } break;
    }
}

static void summa_scheme_gc_visit_node(SummaSchemeGCNode* node, SummaSchemeGCOp op, SummaSchemeGCNodeList worklist) {
    switch (node->kind) {
    case SUMMA_GC_ENV: {
        const SummaSchemeEnvironment env = (SummaSchemeEnvironment)node->payload_base;
        SUMMA_SCHEME_GC_VISIT_PTR(env->parent, &env->parent->gc, op, worklist);
        SUMMA_SCHEME_GC_VISIT_PTR(env->lib_registry, &env->lib_registry->gc, op, worklist);
        for (size_t i = 0; i < env->bindings.length; i++) {
            summa_scheme_gc_visit_value(&env->bindings.value[i].value, op, worklist);
        }
    } break;
    case SUMMA_GC_PAIR: {
        const SummaSchemePair pair = (SummaSchemePair)node->payload_base;
        summa_scheme_gc_visit_value(&pair->car, op, worklist);
        summa_scheme_gc_visit_value(&pair->cdr, op, worklist);
    } break;
    case SUMMA_GC_LIST_PAYLOAD: {
        SummaSchemeCountedList_t* cl = (SummaSchemeCountedList_t*)node->payload_base;
        for (size_t i = 0; i < cl->list.length; i++) {
            summa_scheme_gc_visit_value(&cl->list.value[i], op, worklist);
        }
    } break;
    case SUMMA_GC_WIND: {
        const SummaSchemeWindNode w = (SummaSchemeWindNode)node->payload_base;
        SUMMA_SCHEME_GC_VISIT_PTR(w->parent, &w->parent->gc, op, worklist);
        SUMMA_SCHEME_GC_VISIT_PTR(w->outer_params, &w->outer_params->gc, op, worklist);
        SUMMA_SCHEME_GC_VISIT_PTR(w->outer_handlers, &w->outer_handlers->gc, op, worklist);
        summa_scheme_gc_visit_value(&w->before, op, worklist);
        summa_scheme_gc_visit_value(&w->after, op, worklist);
    } break;
    case SUMMA_GC_PARAM_FRAME: {
        const SummaSchemeParamFrame pf = (SummaSchemeParamFrame)node->payload_base;
        SUMMA_SCHEME_GC_VISIT_PTR(pf->parent, &pf->parent->gc, op, worklist);
        for (size_t i = 0; i < pf->length; i++) {
            SUMMA_SCHEME_GC_VISIT_PTR(pf->cells[i].param, &pf->cells[i].param->gc, op, worklist);
            summa_scheme_gc_visit_value(&pf->cells[i].value, op, worklist);
        }
    } break;
    case SUMMA_GC_HANDLER: {
        const SummaSchemeHandlerNode h = (SummaSchemeHandlerNode)node->payload_base;
        SUMMA_SCHEME_GC_VISIT_PTR(h->parent, &h->parent->gc, op, worklist);
        summa_scheme_gc_visit_value(&h->handler, op, worklist);
    } break;
    case SUMMA_GC_CONT_FRAME: {
        const SummaSchemeContFrame f = (SummaSchemeContFrame)node->payload_base;
        SUMMA_SCHEME_GC_VISIT_PTR(f->env, &f->env->gc, op, worklist);
        SUMMA_SCHEME_GC_VISIT_PTR(f->next, &f->next->gc, op, worklist);
        SUMMA_SCHEME_GC_VISIT_PTR(f->winds, &f->winds->gc, op, worklist);
        SUMMA_SCHEME_GC_VISIT_PTR(f->params, &f->params->gc, op, worklist);
        SUMMA_SCHEME_GC_VISIT_PTR(f->handlers, &f->handlers->gc, op, worklist);
        summa_scheme_gc_visit_value(&f->a, op, worklist);
        summa_scheme_gc_visit_value(&f->b, op, worklist);
        summa_scheme_gc_visit_uncounted_list(&f->list0, op, worklist);
        summa_scheme_gc_visit_uncounted_list(&f->list1, op, worklist);
        summa_scheme_gc_visit_uncounted_list(&f->list2, op, worklist);
    } break;
    case SUMMA_GC_CONT: {
        const SummaSchemeContinuation c = (SummaSchemeContinuation)node->payload_base;
        SUMMA_SCHEME_GC_VISIT_PTR(c->frame, &c->frame->gc, op, worklist);
        SUMMA_SCHEME_GC_VISIT_PTR(c->winds, &c->winds->gc, op, worklist);
        SUMMA_SCHEME_GC_VISIT_PTR(c->params, &c->params->gc, op, worklist);
        SUMMA_SCHEME_GC_VISIT_PTR(c->handlers, &c->handlers->gc, op, worklist);
    } break;
    case SUMMA_GC_PROMISE: {
        const SummaSchemePromise p = (SummaSchemePromise)node->payload_base;
        SUMMA_SCHEME_GC_VISIT_PTR(p->forward, &p->forward->gc, op, worklist);
        summa_scheme_gc_visit_value(&p->content, op, worklist);
    } break;
    case SUMMA_GC_PARAM: {
        const SummaSchemeParameter p = (SummaSchemeParameter)node->payload_base;
        summa_scheme_gc_visit_value(&p->root_value, op, worklist);
        if (p->has_converter) {
            summa_scheme_gc_visit_value(&p->converter, op, worklist);
        }
    } break;
    case SUMMA_GC_ERROR_OBJ: {
        const SummaSchemeErrorObj e = (SummaSchemeErrorObj)node->payload_base;
        summa_scheme_gc_visit_value(&e->irritants, op, worklist);
    } break;
    case SUMMA_GC_RECORD_DESC: {
    } break;
    case SUMMA_GC_RECORD: {
        const SummaSchemeRecord r = (SummaSchemeRecord)node->payload_base;
        SUMMA_SCHEME_GC_VISIT_PTR(r->desc, &r->desc->gc, op, worklist);
        for (size_t i = 0; i < r->field_count; i++) {
            summa_scheme_gc_visit_value(&r->fields[i], op, worklist);
        }
    } break;
    case SUMMA_GC_SYN_ID: {
        const SummaSchemeSynId id = (SummaSchemeSynId)node->payload_base;
        SUMMA_SCHEME_GC_VISIT_PTR(id->def_env, &id->def_env->gc, op, worklist);
        SUMMA_SCHEME_GC_VISIT_PTR(id->fallback_id, &id->fallback_id->gc, op, worklist);
    } break;
    case SUMMA_GC_PORT: {
    } break;
    case SUMMA_GC_ENV_SPEC: {
        const SummaSchemeEnvSpec es = (SummaSchemeEnvSpec)node->payload_base;
        SUMMA_SCHEME_GC_VISIT_PTR(es->env, &es->env->gc, op, worklist);
    } break;
    case SUMMA_GC_LIB_REGISTRY: {
        const SummaSchemeLibRegistry r = (SummaSchemeLibRegistry)node->payload_base;
        SUMMA_SCHEME_GC_VISIT_PTR(r->std_in_param, &r->std_in_param->gc, op, worklist);
        SUMMA_SCHEME_GC_VISIT_PTR(r->std_out_param, &r->std_out_param->gc, op, worklist);
        SUMMA_SCHEME_GC_VISIT_PTR(r->std_err_param, &r->std_err_param->gc, op, worklist);
        for (size_t i = 0; i < r->length; i++) {
            summa_scheme_gc_visit_value(&r->entries[i].name, op, worklist);
            SUMMA_SCHEME_GC_VISIT_PTR(r->entries[i].exports_env, &r->entries[i].exports_env->gc, op, worklist);
            SUMMA_SCHEME_GC_VISIT_PTR(r->entries[i].body_env, &r->entries[i].body_env->gc, op, worklist);
        }
    } break;
    }
}

static void summa_scheme_free_values(SummaSchemeValue* vals, size_t n) {
    for (size_t i = 0; i < n; i++) {
        summa_scheme_value_free(&vals[i]);
    }
}

static void summa_scheme_wind_destroy(void* payload) {
    SummaSchemeWindNode cur = (SummaSchemeWindNode)payload;
    while (cur) {
        SummaSchemeWindNode parent = cur->parent;
        cur->parent                = nullptr;
        summa_scheme_gc_unregister(&cur->gc);
        summa_scheme_rc_release(cur->outer_params);
        summa_scheme_rc_release(cur->outer_handlers);
        summa_scheme_value_free(&cur->before);
        summa_scheme_value_free(&cur->after);
        if (cur != payload) {
            free((RefCount)cur - 1);
        }
        if (!parent) {
            return;
        }
        const RefCount pref = (RefCount)parent - 1;
        if (pref->count != 1) {
            ref_count_release(pref);
            return;
        }
        pref->count = 0;
        cur         = parent;
    }
}

static void summa_scheme_param_frame_destroy(void* payload) {
    SummaSchemeParamFrame cur = (SummaSchemeParamFrame)payload;
    while (cur) {
        SummaSchemeParamFrame parent = cur->parent;
        cur->parent                  = nullptr;
        summa_scheme_gc_unregister(&cur->gc);
        for (size_t i = 0; i < cur->length; i++) {
            summa_scheme_rc_release(cur->cells[i].param);
            summa_scheme_value_free(&cur->cells[i].value);
        }
        free(cur->cells);
        cur->cells  = nullptr;
        cur->length = 0;
        if (cur != payload) {
            free((RefCount)cur - 1);
        }
        if (!parent) {
            return;
        }
        const RefCount pref = (RefCount)parent - 1;
        if (pref->count != 1) {
            ref_count_release(pref);
            return;
        }
        pref->count = 0;
        cur         = parent;
    }
}

static void summa_scheme_handler_destroy(void* payload) {
    SummaSchemeHandlerNode cur = (SummaSchemeHandlerNode)payload;
    while (cur) {
        SummaSchemeHandlerNode parent = cur->parent;
        cur->parent                   = nullptr;
        summa_scheme_gc_unregister(&cur->gc);
        summa_scheme_value_free(&cur->handler);
        if (cur != payload) {
            free((RefCount)cur - 1);
        }
        if (!parent) {
            return;
        }
        const RefCount pref = (RefCount)parent - 1;
        if (pref->count != 1) {
            ref_count_release(pref);
            return;
        }
        pref->count = 0;
        cur         = parent;
    }
}

static void summa_scheme_cont_frame_dispose_lists(SummaSchemeContFrame f) {
    summa_scheme_free_values(f->list0.value, f->list0.length);
    summa_list_dispose(&f->list0);
    summa_scheme_free_values(f->list1.value, f->list1.length);
    summa_list_dispose(&f->list1);
    summa_scheme_free_values(f->list2.value, f->list2.length);
    summa_list_dispose(&f->list2);
}

static void summa_scheme_cont_frame_destroy(void* payload) {
    SummaSchemeContFrame cur = (SummaSchemeContFrame)payload;
    while (cur) {
        SummaSchemeContFrame next = cur->next;
        cur->next                 = nullptr;
        summa_scheme_gc_unregister(&cur->gc);
        summa_scheme_environment_release(cur->env);
        summa_scheme_rc_release(cur->winds);
        summa_scheme_rc_release(cur->params);
        summa_scheme_rc_release(cur->handlers);
        summa_scheme_value_free(&cur->a);
        summa_scheme_value_free(&cur->b);
        summa_scheme_cont_frame_dispose_lists(cur);
        if (cur != payload) {
            free((RefCount)cur - 1);
        }
        if (!next) {
            return;
        }
        const RefCount nref = (RefCount)next - 1;
        if (nref->count != 1) {
            ref_count_release(nref);
            return;
        }
        nref->count = 0;
        cur         = next;
    }
}

static void summa_scheme_continuation_destroy(void* payload) {
    SummaSchemeContinuation c = (SummaSchemeContinuation)payload;
    summa_scheme_gc_unregister(&c->gc);
    summa_scheme_rc_release(c->frame);
    summa_scheme_rc_release(c->winds);
    summa_scheme_rc_release(c->params);
    summa_scheme_rc_release(c->handlers);
}

static void summa_scheme_promise_destroy(void* payload) {
    SummaSchemePromise cur = (SummaSchemePromise)payload;
    while (cur) {
        SummaSchemePromise fwd = cur->forward;
        cur->forward           = nullptr;
        summa_scheme_gc_unregister(&cur->gc);
        summa_scheme_value_free(&cur->content);
        if (cur != payload) {
            free((RefCount)cur - 1);
        }
        if (!fwd) {
            return;
        }
        const RefCount fref = (RefCount)fwd - 1;
        if (fref->count != 1) {
            ref_count_release(fref);
            return;
        }
        fref->count = 0;
        cur         = fwd;
    }
}

static void summa_scheme_parameter_destroy(void* payload) {
    SummaSchemeParameter p = (SummaSchemeParameter)payload;
    summa_scheme_gc_unregister(&p->gc);
    summa_scheme_value_free(&p->root_value);
    if (p->has_converter) {
        summa_scheme_value_free(&p->converter);
    }
}

static void summa_scheme_error_obj_destroy(void* payload) {
    SummaSchemeErrorObj e = (SummaSchemeErrorObj)payload;
    summa_scheme_gc_unregister(&e->gc);
    SUMMA_SCHEME_FREE_HANDLE(e->message, summa_scheme_string_release);
    summa_scheme_value_free(&e->irritants);
}

static SummaSchemeParameter
summa_scheme_parameter_make(SummaSchemeValue moved_root, bool has_converter, SummaSchemeValue moved_converter);

static void summa_scheme_port_close(SummaSchemePort p, bool close_in, bool close_out) {
    if (!p) {
        return;
    }
    if (close_in && p->is_input) {
        p->input_closed = true;
    }
    if (close_out && p->is_output) {
        if (!p->output_closed) {
            FILE* fp = summa_scheme_port_resolved_fp(p);
            if (fp) {
                fflush(fp);
            }
        }
        p->output_closed = true;
    }
    const bool in_done  = !p->is_input || p->input_closed;
    const bool out_done = !p->is_output || p->output_closed;
    if (p->owns_file && p->fp && in_done && out_done) {
        fclose(p->fp);
        p->fp = nullptr;
    }
}

static void summa_scheme_port_destroy(void* payload) {
    SummaSchemePort p = (SummaSchemePort)payload;
    summa_scheme_gc_unregister(&p->gc);
    if (p->owns_file && p->fp) {
        fclose(p->fp);
        p->fp = nullptr;
    }
    free(p->buf);
    p->buf = nullptr;
}

static SummaSchemePort summa_scheme_port_alloc_init(const struct SummaSchemePort_t* spec) {
    summa_scheme_gc_collect_if_due();
    const RefCount ref = ref_count_make_with_destructor(struct SummaSchemePort_t, summa_scheme_port_destroy);
    assert(ref);
    const SummaSchemePort p = ref_count_as(ref, SummaSchemePort);
    *p                      = *spec;
    summa_scheme_gc_register(&p->gc, SUMMA_GC_PORT, p);
    return p;
}

static SummaSchemePort summa_scheme_port_make_std(SummaSchemePortKind kind, bool is_in, bool is_out) {
    return summa_scheme_port_alloc_init(
        &(struct SummaSchemePort_t){.kind = kind, .is_input = is_in, .is_output = is_out, .is_textual = true});
}

static SummaSchemePort summa_scheme_port_make_file(FILE* fp, bool is_in, bool is_out, bool is_textual) {
    return summa_scheme_port_alloc_init(&(struct SummaSchemePort_t){
        .kind       = SUMMA_PORT_FILE,
        .is_input   = is_in,
        .is_output  = is_out,
        .is_textual = is_textual,
        .is_binary  = !is_textual,
        .owns_file  = true,
        .fp         = fp,
    });
}

static SummaSchemePort
summa_scheme_port_make_mem(bool is_in, bool is_out, bool is_textual, const uint8_t* init_data, size_t init_len) {
    const size_t cap = init_len + 1u;
    uint8_t*     buf = malloc(cap);
    assert(buf);
    if (init_len > 0 && init_data) {
        memcpy(buf, init_data, init_len);
    }
    buf[init_len] = '\0';
    return summa_scheme_port_alloc_init(&(struct SummaSchemePort_t){
        .kind       = SUMMA_PORT_MEMORY,
        .is_input   = is_in,
        .is_output  = is_out,
        .is_textual = is_textual,
        .is_binary  = !is_textual,
        .buf        = buf,
        .len        = init_len,
        .cap        = cap,
        .pos        = 0,
    });
}

static void summa_scheme_env_spec_destroy(void* payload) {
    SummaSchemeEnvSpec es = (SummaSchemeEnvSpec)payload;
    summa_scheme_gc_unregister(&es->gc);
    SUMMA_SCHEME_FREE_HANDLE(es->env, summa_scheme_environment_release);
}

static SummaSchemeEnvSpec summa_scheme_env_spec_make(SummaSchemeEnvironment env, bool immutable) {
    summa_scheme_gc_collect_if_due();
    const RefCount ref = ref_count_make_with_destructor(struct SummaSchemeEnvSpec_t, summa_scheme_env_spec_destroy);
    assert(ref);
    const SummaSchemeEnvSpec es = ref_count_as(ref, SummaSchemeEnvSpec);
    *es                         = (struct SummaSchemeEnvSpec_t){
        .env       = summa_scheme_environment_acquire(env),
        .immutable = immutable,
    };
    summa_scheme_gc_register(&es->gc, SUMMA_GC_ENV_SPEC, es);
    return es;
}

static void summa_scheme_lib_registry_destroy(void* payload) {
    SummaSchemeLibRegistry r = (SummaSchemeLibRegistry)payload;
    summa_scheme_gc_unregister(&r->gc);
    SUMMA_SCHEME_FREE_HANDLE(r->std_in_param, summa_scheme_rc_release);
    SUMMA_SCHEME_FREE_HANDLE(r->std_out_param, summa_scheme_rc_release);
    SUMMA_SCHEME_FREE_HANDLE(r->std_err_param, summa_scheme_rc_release);
    for (size_t i = 0; i < r->length; i++) {
        summa_scheme_value_free(&r->entries[i].name);
        SUMMA_SCHEME_FREE_HANDLE(r->entries[i].exports_env, summa_scheme_environment_release);
        SUMMA_SCHEME_FREE_HANDLE(r->entries[i].body_env, summa_scheme_environment_release);
    }
    free(r->entries);
    r->entries  = nullptr;
    r->length   = 0;
    r->capacity = 0;
    for (size_t i = 0; i < r->search_path_len; i++) {
        free(r->search_paths[i]);
    }
    free(r->search_paths);
    r->search_paths    = nullptr;
    r->search_path_len = 0;
    r->search_path_cap = 0;
    for (size_t i = 0; i < r->loading_len; i++) {
        summa_scheme_value_free(&r->loading_names[i]);
    }
    free(r->loading_names);
    r->loading_names = nullptr;
    r->loading_len   = 0;
    r->loading_cap   = 0;
}

static void summa_scheme_lib_registry_add_path(SummaSchemeLibRegistry reg, const char* dir_path) {
    if (!reg || !dir_path || !*dir_path) {
        return;
    }
    size_t len = strlen(dir_path);
    while (len > 1u && (dir_path[len - 1u] == '/'
#ifdef _WIN32
                        || dir_path[len - 1u] == '\\'
#endif
                        )) {
        len--;
    }
    for (size_t i = 0; i < reg->search_path_len; i++) {
        if (strlen(reg->search_paths[i]) == len && memcmp(reg->search_paths[i], dir_path, len) == 0) {
            return;
        }
    }
    if (reg->search_path_len == reg->search_path_cap) {
        reg->search_path_cap = reg->search_path_cap ? reg->search_path_cap * 2u : 8u;
        reg->search_paths    = realloc(reg->search_paths, reg->search_path_cap * sizeof(char*));
        assert(reg->search_paths);
    }
    char* copy = malloc(len + 1u);
    assert(copy);
    memcpy(copy, dir_path, len);
    copy[len]                                 = '\0';
    reg->search_paths[reg->search_path_len++] = copy;
}

static SummaSchemeLibRegistry summa_scheme_lib_registry_create_default(void) {
    const RefCount ref =
        ref_count_make_with_destructor(struct SummaSchemeLibRegistry_t, summa_scheme_lib_registry_destroy);
    assert(ref);
    const SummaSchemeLibRegistry r     = ref_count_as(ref, SummaSchemeLibRegistry);
    const SummaSchemePort        in_p  = summa_scheme_port_make_std(SUMMA_PORT_STD_IN, true, false);
    const SummaSchemePort        out_p = summa_scheme_port_make_std(SUMMA_PORT_STD_OUT, false, true);
    const SummaSchemePort        err_p = summa_scheme_port_make_std(SUMMA_PORT_STD_ERR, false, true);
    *r                                 = (struct SummaSchemeLibRegistry_t){
        .std_in_param =
            summa_scheme_parameter_make(summa_make_scheme_port(in_p), false, summa_make_scheme_unspecified()),
        .std_out_param =
            summa_scheme_parameter_make(summa_make_scheme_port(out_p), false, summa_make_scheme_unspecified()),
        .std_err_param =
            summa_scheme_parameter_make(summa_make_scheme_port(err_p), false, summa_make_scheme_unspecified()),
    };
#ifdef _WIN32
    const char path_sep = ';';
#else
    const char path_sep = ':';
#endif
    const char* env_paths = getenv("SUMMA_SCHEME_LIBRARY_PATH");
    if (env_paths && *env_paths) {
        const char* cur = env_paths;
        while (*cur) {
            const char*  next    = strchr(cur, path_sep);
            const size_t seg_len = next ? (size_t)(next - cur) : strlen(cur);
            if (seg_len > 0u) {
                char* seg = malloc(seg_len + 1u);
                assert(seg);
                memcpy(seg, cur, seg_len);
                seg[seg_len] = '\0';
                summa_scheme_lib_registry_add_path(r, seg);
                free(seg);
            }
            if (!next) {
                break;
            }
            cur = next + 1;
        }
    }
    summa_scheme_gc_register(&r->gc, SUMMA_GC_LIB_REGISTRY, r);
    return r;
}

static SummaSchemeLibRegistry summa_scheme_env_get_registry(SummaSchemeEnvironment env) {
    if (!env) {
        return nullptr;
    }
    SummaSchemeEnvironment root = env;
    while (root->parent) {
        root = root->parent;
    }
    if (!root->lib_registry) {
        root->lib_registry = summa_scheme_lib_registry_create_default();
    }
    return root->lib_registry;
}

void summa_scheme_environment_add_library_path(SummaSchemeEnvironment env, const char* dir_path) {
    const SummaSchemeLibRegistry reg = summa_scheme_env_get_registry(env);
    summa_scheme_lib_registry_add_path(reg, dir_path);
}

static void summa_scheme_record_desc_destroy(void* payload) {
    SummaSchemeRecordDesc d = (SummaSchemeRecordDesc)payload;
    summa_scheme_gc_unregister(&d->gc);
    SUMMA_SCHEME_FREE_HANDLE(d->field_names, summa_scheme_symbol_list_release);
}

static void summa_scheme_record_destroy(void* payload) {
    SummaSchemeRecord r = (SummaSchemeRecord)payload;
    summa_scheme_gc_unregister(&r->gc);
    summa_scheme_rc_release(r->desc);
    summa_scheme_free_values(r->fields, r->field_count);
    free(r->fields);
    r->fields      = nullptr;
    r->field_count = 0;
}

static void summa_scheme_syn_id_destroy(void* payload) {
    SummaSchemeSynId cur = (SummaSchemeSynId)payload;
    while (cur) {
        SummaSchemeSynId fb = cur->fallback_id;
        cur->fallback_id    = nullptr;
        summa_scheme_gc_unregister(&cur->gc);
        summa_scheme_environment_release(cur->def_env);
        if (cur != payload) {
            free((RefCount)cur - 1);
        }
        if (!fb) {
            return;
        }
        const RefCount fref = (RefCount)fb - 1;
        if (fref->count != 1) {
            ref_count_release(fref);
            return;
        }
        fref->count = 0;
        cur         = fb;
    }
}

static uint64_t summa_scheme_mix_mark(uint64_t prev_mark, uint64_t step_stamp) {
    if (prev_mark == 0u) {
        return step_stamp;
    }
    uint64_t x = (prev_mark * UINT64_C(0x9e3779b97f4a7c15)) ^ step_stamp;
    x ^= x >> 30;
    x *= UINT64_C(0xbf58476d1ce4e5b9);
    x ^= x >> 27;
    x *= UINT64_C(0x94d049bb133111eb);
    x ^= x >> 31;
    return x ? x : UINT64_C(1);
}

static bool summa_scheme_is_id(const SummaSchemeValue* val) {
    return val && (val->type == SummaSchemeSymbolType || val->type == SummaSchemeSynIdType);
}

static SummaSchemeSymbolName summa_scheme_id_sym(const SummaSchemeValue* val) {
    if (!val) {
        return nullptr;
    }
    if (val->type == SummaSchemeSymbolType) {
        return val->value.symbol.value;
    }
    if (val->type == SummaSchemeSynIdType && val->value.syn_id) {
        return val->value.syn_id->sym;
    }
    return nullptr;
}

static uint64_t summa_scheme_id_mark(const SummaSchemeValue* val) {
    if (!val) {
        return 0u;
    }
    if (val->type == SummaSchemeSymbolType) {
        return val->value.symbol.mark;
    }
    if (val->type == SummaSchemeSynIdType && val->value.syn_id) {
        return val->value.syn_id->mark;
    }
    return 0u;
}

static SummaSchemeValue summa_scheme_syn_id_make(SummaSchemeSymbolName  sym,
                                                 SummaSchemeEnvironment def_env,
                                                 uint64_t               mark,
                                                 SummaSchemeSynId       fallback_id) {
    const RefCount ref = ref_count_make_with_destructor(struct SummaSchemeSynId_t, summa_scheme_syn_id_destroy);
    assert(ref);
    const SummaSchemeSynId id = ref_count_as(ref, SummaSchemeSynId);
    *id                       = (struct SummaSchemeSynId_t){
        .sym         = sym,
        .def_env     = summa_scheme_environment_acquire(def_env),
        .mark        = mark,
        .fallback_id = summa_scheme_rc_retain(fallback_id),
    };
    summa_scheme_gc_register(&id->gc, SUMMA_GC_SYN_ID, id);
    return (SummaSchemeValue){.type = SummaSchemeSynIdType, .value.syn_id = id};
}

static SummaSchemeValue
summa_scheme_syn_id_stamp(const SummaSchemeValue* tmpl_id, const SummaSchemeEnvironment def_env, uint64_t step_stamp) {
    const SummaSchemeSymbolName sym      = summa_scheme_id_sym(tmpl_id);
    const uint64_t              prev     = summa_scheme_id_mark(tmpl_id);
    const uint64_t              new_mark = summa_scheme_mix_mark(prev, step_stamp);
    const SummaSchemeSynId      fb       = (tmpl_id->type == SummaSchemeSynIdType) ? tmpl_id->value.syn_id : nullptr;
    return summa_scheme_syn_id_make(sym, def_env, new_mark, fb);
}

static SummaSchemeContFrame summa_scheme_cont_frame_make(SummaSchemeContKind    kind,
                                                         SummaSchemeContFrame   next,
                                                         SummaSchemeEnvironment env,
                                                         SummaSchemeWindNode    winds,
                                                         SummaSchemeParamFrame  params,
                                                         SummaSchemeHandlerNode handlers) {
    const RefCount ref =
        ref_count_make_with_destructor(struct SummaSchemeContFrame_t, summa_scheme_cont_frame_destroy);
    assert(ref);
    const SummaSchemeContFrame f = ref_count_as(ref, SummaSchemeContFrame);
    *f                           = (struct SummaSchemeContFrame_t){
        .kind     = kind,
        .depth    = next ? (next->depth + 1u) : 1u,
        .env      = summa_scheme_environment_acquire(env),
        .next     = summa_scheme_rc_retain(next),
        .winds    = summa_scheme_rc_retain(winds),
        .params   = summa_scheme_rc_retain(params),
        .handlers = summa_scheme_rc_retain(handlers),
        .a        = summa_make_scheme_unspecified(),
        .b        = summa_make_scheme_unspecified(),
        .list0    = {.element_size = sizeof(SummaSchemeValue)},
        .list1    = {.element_size = sizeof(SummaSchemeValue)},
        .list2    = {.element_size = sizeof(SummaSchemeValue)},
    };
    summa_scheme_gc_register(&f->gc, SUMMA_GC_CONT_FRAME, f);
    return f;
}

static SummaSchemeContFrame summa_scheme_cont_frame_cow(SummaSchemeContFrame* io_frame) {
    SummaSchemeContFrame src = *io_frame;
    if (!src || ((RefCount)src - 1)->count == 1) {
        return src;
    }
    const SummaSchemeContFrame dst =
        summa_scheme_cont_frame_make(src->kind, src->next, src->env, src->winds, src->params, src->handlers);
    dst->depth    = src->depth;
    dst->substate = src->substate;
    dst->idx      = src->idx;
    dst->count    = src->count;
    dst->flag     = src->flag;
    dst->sym      = src->sym;
    summa_scheme_value_copy(&dst->a, &src->a);
    summa_scheme_value_copy(&dst->b, &src->b);
    if (src->list0.capacity > 0) {
        summa_list_init_with_capacity(&dst->list0, src->list0.capacity);
        summa_scheme_list_copy_elements(&dst->list0, &src->list0);
    }
    if (src->list1.capacity > 0) {
        summa_list_init_with_capacity(&dst->list1, src->list1.capacity);
        summa_scheme_list_copy_elements(&dst->list1, &src->list1);
    }
    if (src->list2.capacity > 0) {
        summa_list_init_with_capacity(&dst->list2, src->list2.capacity);
        summa_scheme_list_copy_elements(&dst->list2, &src->list2);
    }
    summa_scheme_rc_release(src);
    *io_frame = dst;
    return dst;
}

static SummaSchemeEnvironment summa_scheme_environment_ref_to_env(SummaSchemeGCNode* n) {
    return (SummaSchemeEnvironment)n->payload_base;
}

static RefCount summa_scheme_environment_ref(const SummaSchemeEnvironment env) {
    return (RefCount)(void*)env - 1;
}

SummaSchemeEnvironment summa_scheme_environment_acquire(const SummaSchemeEnvironment env) {
    if (env) {
        ref_count_acquire(summa_scheme_environment_ref(env));
    }
    return env;
}

void summa_scheme_environment_release(const SummaSchemeEnvironment env) {
    if (env) {
        ref_count_release(summa_scheme_environment_ref(env));
    }
}

static void summa_scheme_environment_destroy(void* payload) {
    const SummaSchemeEnvironment env    = (SummaSchemeEnvironment)payload;
    SummaSchemeEnvironment       parent = env->parent;
    const SummaSchemeLibRegistry reg    = env->lib_registry;
    env->parent                         = nullptr;
    env->lib_registry                   = nullptr;
    summa_scheme_gc_unregister(&env->gc);

    if (reg) {
        summa_scheme_rc_release(reg);
    }
    for (size_t i = 0; i < env->bindings.length; i++) {
        summa_scheme_value_free(&env->bindings.value[i].value);
    }
    summa_binding_list_dispose(&env->bindings);

    while (parent) {
        const RefCount pref = summa_scheme_environment_ref(parent);
        if (pref->count != 1) {
            ref_count_release(pref);
            return;
        }
        pref->count                       = 0;
        SummaSchemeEnvironment       next = parent->parent;
        const SummaSchemeLibRegistry preg = parent->lib_registry;
        parent->parent                    = nullptr;
        parent->lib_registry              = nullptr;
        summa_scheme_gc_unregister(&parent->gc);

        if (preg) {
            summa_scheme_rc_release(preg);
        }
        for (size_t i = 0; i < parent->bindings.length; i++) {
            summa_scheme_value_free(&parent->bindings.value[i].value);
        }
        summa_binding_list_dispose(&parent->bindings);
        free(pref);
        parent = next;
    }
}

SummaSchemeEnvironment summa_scheme_environment_make(SummaSchemeEnvironment parent) {
    return summa_scheme_environment_make_with_capacity(parent, 0);
}

SummaSchemeEnvironment summa_scheme_environment_make_with_capacity(SummaSchemeEnvironment parent, const size_t count) {
    summa_scheme_gc_collect_if_due();

    const RefCount ref =
        ref_count_make_with_destructor(struct SummaSchemeEnvironment_t, summa_scheme_environment_destroy);
    assert(ref);
    const SummaSchemeEnvironment env = ref_count_as(ref, SummaSchemeEnvironment);

    summa_binding_list_init_with_capacity(&env->bindings, count);
    env->parent       = summa_scheme_environment_acquire(parent);
    env->lib_registry = nullptr;
    env->immutable    = false;
    summa_scheme_gc_register(&env->gc, SUMMA_GC_ENV, env);
    (void)summa_scheme_environment_ref_to_env;
    return env;
}

void summa_scheme_environment_reserve(const SummaSchemeEnvironment env, const size_t count) {
    summa_binding_list_reserve(&env->bindings, count);
}

SummaSchemeEnvironment summa_scheme_environment_make_global(void) {
    SummaSchemeEnvironment env = summa_scheme_environment_make(nullptr);
    summa_scheme_environment_init_global(env);
    return env;
}

void summa_scheme_environment_free(const SummaSchemeEnvironment env) {
    summa_scheme_environment_release(env);
    summa_scheme_collect_cycles();
}

size_t summa_scheme_collect_cycles(void) {
    if (SUMMA_SCHEME_GC_RUNNING) {
        return 0;
    }
    SUMMA_SCHEME_GC_RUNNING = true;

    for (SummaSchemeGCNode* node = SUMMA_SCHEME_GC_REGISTRY; node; node = node->registry_next) {
        node->trial_count = summa_scheme_gc_node_ref(node)->count;
        node->reachable   = false;
    }
    for (SummaSchemeGCNode* node = SUMMA_SCHEME_GC_REGISTRY; node; node = node->registry_next) {
        summa_scheme_gc_visit_node(node, SUMMA_GC_EDGE_SUBTRACT, nullptr);
    }

    const SummaSchemeGCNodeList worklist = summa_gc_node_list_make_empty();
    for (SummaSchemeGCNode* node = SUMMA_SCHEME_GC_REGISTRY; node; node = node->registry_next) {
        if (node->trial_count > 0 && !node->reachable) {
            node->reachable = true;
            summa_gc_node_list_push(worklist, &node);
        }
    }
    for (size_t i = 0; i < worklist->length; i++) {
        summa_scheme_gc_visit_node(worklist->value[i], SUMMA_GC_EDGE_MARK, worklist);
    }
    summa_gc_node_list_free(worklist);

    const SummaSchemeGCNodeList condemned = summa_gc_node_list_make_empty();
    for (SummaSchemeGCNode* node = SUMMA_SCHEME_GC_REGISTRY; node; node = node->registry_next) {
        if (!node->reachable) {
            ref_count_acquire(summa_scheme_gc_node_ref(node));
            summa_gc_node_list_push(condemned, &node);
        }
    }
    for (size_t i = 0; i < condemned->length; i++) {
        summa_scheme_gc_visit_node(condemned->value[i], SUMMA_GC_EDGE_BREAK, nullptr);
    }
    const size_t collected = condemned->length;
    for (size_t i = 0; i < collected; i++) {
        ref_count_release(summa_scheme_gc_node_ref(condemned->value[i]));
    }
    summa_gc_node_list_free(condemned);

    const size_t next         = SUMMA_SCHEME_LIVE_GC_NODES * 2;
    SUMMA_SCHEME_GC_THRESHOLD = next > SUMMA_SCHEME_GC_MIN_THRESHOLD ? next : (size_t)SUMMA_SCHEME_GC_MIN_THRESHOLD;

    SUMMA_SCHEME_GC_RUNNING = false;
    return collected;
}

static void summa_scheme_gc_collect_if_due(void) {
    if (!SUMMA_SCHEME_GC_RUNNING && SUMMA_SCHEME_LIVE_GC_NODES >= SUMMA_SCHEME_GC_THRESHOLD) {
        summa_scheme_collect_cycles();
    }
}

#pragma endregion Unified Trial Deletion Collector

static size_t                summa_scheme_builtin_count(void);
static SummaSchemeSymbolName summa_scheme_builtin_symbol(size_t index);
static size_t                summa_scheme_syntax_keyword_count(void);
static SummaSchemeSymbolName summa_scheme_syntax_keyword_symbol(size_t index, SummaSchemeBuiltinFormId* out_id);

void summa_scheme_environment_init_global(SummaSchemeEnvironment env) {
    summa_scheme_symbols_ensure();
    const size_t nbuiltins = summa_scheme_builtin_count();
    const size_t nsyntax   = summa_scheme_syntax_keyword_count();
    summa_scheme_environment_reserve(env, nbuiltins + nsyntax + 3u);

    const SummaSchemeLibRegistry reg      = summa_scheme_env_get_registry(env);
    const SummaSchemeBindingList bindings = &env->bindings;
    for (size_t i = 0; i < nbuiltins; i++) {
        const SummaSchemeSymbolName name = summa_scheme_builtin_symbol(i);
        summa_binding_list_push(bindings,
                                &summa_scheme_binding_make(
                                    name, summa_make_scheme_procedure(name, summa_symbol_list_make_empty(), nullptr)));
    }
    for (size_t i = 0; i < nsyntax; i++) {
        SummaSchemeBuiltinFormId    fid  = SUMMA_SYNTAX_MACRO;
        const SummaSchemeSymbolName name = summa_scheme_syntax_keyword_symbol(i, &fid);
        summa_binding_list_push(bindings,
                                &summa_scheme_binding_make(name, summa_make_scheme_builtin_syntax(name, fid)));
    }
    const SummaSchemeSymbolName in_sym  = summa_scheme_symbol_intern("current-input-port");
    const SummaSchemeSymbolName out_sym = summa_scheme_symbol_intern("current-output-port");
    const SummaSchemeSymbolName err_sym = summa_scheme_symbol_intern("current-error-port");
    const SummaSchemeValue      in_pv   = {.type            = SummaSchemeParameterType,
                                           .value.parameter = summa_scheme_rc_retain(reg->std_in_param)};
    const SummaSchemeValue      out_pv  = {.type            = SummaSchemeParameterType,
                                           .value.parameter = summa_scheme_rc_retain(reg->std_out_param)};
    const SummaSchemeValue      err_pv  = {.type            = SummaSchemeParameterType,
                                           .value.parameter = summa_scheme_rc_retain(reg->std_err_param)};
    summa_binding_list_push(bindings, &summa_scheme_binding_make(in_sym, in_pv));
    summa_binding_list_push(bindings, &summa_scheme_binding_make(out_sym, out_pv));
    summa_binding_list_push(bindings, &summa_scheme_binding_make(err_sym, err_pv));
}

SummaSchemeError summa_scheme_environment_set(const SummaSchemeEnvironment env, SummaSchemeBinding newBinding) {
    for (size_t i = 0; i < env->bindings.length; i++) {
        SummaSchemeBinding* binding = &env->bindings.value[i];
        if (binding->name == newBinding.name && binding->mark == newBinding.mark) {
            summa_scheme_value_free(&binding->value);
            binding->value = newBinding.value;
            return summa_success();
        }
    }
    summa_binding_list_push(&env->bindings, &newBinding);
    return summa_success();
}

SummaSchemeError summa_scheme_environment_get(const SummaSchemeEnvironment env,
                                              const SummaSchemeSymbol      symbol,
                                              SummaSchemeBinding*          out) {
    return summa_scheme_environment_get_name(env, symbol.value, out);
}

SummaSchemeError summa_scheme_environment_get_name(const SummaSchemeEnvironment env,
                                                   const SummaSchemeSymbolName  name,
                                                   SummaSchemeBinding*          out) {
    SummaSchemeEnvironment owner = nullptr;
    return summa_scheme_environment_get_owner(env, name, out, &owner);
}

SummaSchemeError summa_scheme_environment_get_owner(const SummaSchemeEnvironment env,
                                                    const SummaSchemeSymbolName  name,
                                                    SummaSchemeBinding*          out,
                                                    SummaSchemeEnvironment*      out_owner) {
    for (SummaSchemeEnvironment scope = env; scope; scope = scope->parent) {
        const SummaSchemeBindingList bindings = &scope->bindings;
        for (size_t i = 0; i < bindings->length; i++) {
            if (bindings->value[i].name == name && bindings->value[i].mark == 0u) {
                *out       = bindings->value[i];
                *out_owner = scope;
                return summa_success();
            }
        }
    }
    snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "Unbound variable: %.960s", name->value);
    return summa_make_error(ERROR_MESSAGE);
}

SummaSchemeError summa_scheme_environment_assign(const SummaSchemeEnvironment env,
                                                 const SummaSchemeSymbolName  name,
                                                 SummaSchemeValue             value) {
    for (SummaSchemeEnvironment scope = env; scope; scope = scope->parent) {
        for (size_t i = 0; i < scope->bindings.length; i++) {
            SummaSchemeBinding* binding = &scope->bindings.value[i];
            if (binding->name == name && binding->mark == 0u) {
                if (scope->immutable) {
                    snprintf(ERROR_MESSAGE,
                             ERROR_MESSAGE_LENGTH,
                             "set! - cannot mutate immutable binding: %.900s",
                             name->value);
                    return summa_make_error(ERROR_MESSAGE);
                }
                summa_scheme_value_free(&binding->value);
                binding->value = value;
                return summa_success();
            }
        }
    }
    snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "set! - unbound variable: %.960s", name->value);
    return summa_make_error(ERROR_MESSAGE);
}

static SummaSchemeError summa_scheme_environment_set_id(const SummaSchemeEnvironment env,
                                                        const SummaSchemeValue*      id_val,
                                                        SummaSchemeValue             value) {
    const SummaSchemeSymbolName name = summa_scheme_id_sym(id_val);
    const uint64_t              mark = summa_scheme_id_mark(id_val);
    return summa_scheme_environment_set(env, summa_scheme_binding_make_marked(name, mark, value));
}

static SummaSchemeError summa_scheme_environment_get_id_owner(const SummaSchemeEnvironment env,
                                                              const SummaSchemeValue*      id_val,
                                                              SummaSchemeBinding*          out,
                                                              SummaSchemeEnvironment*      out_owner) {
    const SummaSchemeSymbolName name      = summa_scheme_id_sym(id_val);
    uint64_t                    cur_mark  = summa_scheme_id_mark(id_val);
    SummaSchemeEnvironment      scope_env = env;
    SummaSchemeSynId cur_syn = (id_val && id_val->type == SummaSchemeSynIdType) ? id_val->value.syn_id : nullptr;
    size_t           steps   = 0;

    while (scope_env && steps < 4096u) {
        for (SummaSchemeEnvironment s = scope_env; s; s = s->parent) {
            const SummaSchemeBindingList bindings = &s->bindings;
            for (size_t i = 0; i < bindings->length; i++) {
                if (bindings->value[i].name == name && bindings->value[i].mark == cur_mark) {
                    if (out) {
                        *out = bindings->value[i];
                    }
                    if (out_owner) {
                        *out_owner = s;
                    }
                    return summa_success();
                }
            }
        }
        if (cur_syn && cur_syn->def_env) {
            scope_env = cur_syn->def_env;
            if (cur_syn->fallback_id) {
                cur_syn  = cur_syn->fallback_id;
                cur_mark = cur_syn->mark;
            } else {
                cur_syn  = nullptr;
                cur_mark = 0u;
            }
            steps++;
        } else {
            break;
        }
    }
    snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "Unbound variable: %.960s", name ? name->value : "");
    return summa_make_error(ERROR_MESSAGE);
}

static SummaSchemeError summa_scheme_environment_get_id(const SummaSchemeEnvironment env,
                                                        const SummaSchemeValue*      id_val,
                                                        SummaSchemeBinding*          out) {
    SummaSchemeEnvironment owner = nullptr;
    return summa_scheme_environment_get_id_owner(env, id_val, out, &owner);
}

static SummaSchemeError summa_scheme_environment_assign_id(const SummaSchemeEnvironment env,
                                                           const SummaSchemeValue*      id_val,
                                                           SummaSchemeValue             value) {
    const SummaSchemeSymbolName name      = summa_scheme_id_sym(id_val);
    uint64_t                    cur_mark  = summa_scheme_id_mark(id_val);
    SummaSchemeEnvironment      scope_env = env;
    SummaSchemeSynId cur_syn = (id_val && id_val->type == SummaSchemeSynIdType) ? id_val->value.syn_id : nullptr;
    size_t           steps   = 0;

    while (scope_env && steps < 4096u) {
        for (SummaSchemeEnvironment s = scope_env; s; s = s->parent) {
            for (size_t i = 0; i < s->bindings.length; i++) {
                SummaSchemeBinding* binding = &s->bindings.value[i];
                if (binding->name == name && binding->mark == cur_mark) {
                    if (s->immutable) {
                        snprintf(ERROR_MESSAGE,
                                 ERROR_MESSAGE_LENGTH,
                                 "set! - cannot mutate immutable binding: %.900s",
                                 name ? name->value : "");
                        return summa_make_error(ERROR_MESSAGE);
                    }
                    summa_scheme_value_free(&binding->value);
                    binding->value = value;
                    return summa_success();
                }
            }
        }
        if (cur_syn && cur_syn->def_env) {
            scope_env = cur_syn->def_env;
            if (cur_syn->fallback_id) {
                cur_syn  = cur_syn->fallback_id;
                cur_mark = cur_syn->mark;
            } else {
                cur_syn  = nullptr;
                cur_mark = 0u;
            }
            steps++;
        } else {
            break;
        }
    }
    snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "set! - unbound variable: %.960s", name ? name->value : "");
    return summa_make_error(ERROR_MESSAGE);
}

static bool summa_scheme_free_identifier_eq(const SummaSchemeEnvironment env1,
                                            const SummaSchemeValue*      id1,
                                            const SummaSchemeEnvironment env2,
                                            const SummaSchemeValue*      id2) {
    if (!summa_scheme_is_id(id1) || !summa_scheme_is_id(id2)) {
        return false;
    }
    SummaSchemeBinding     b1 = {}, b2 = {};
    SummaSchemeEnvironment o1 = nullptr, o2 = nullptr;
    const bool             unbound1 = summa_scheme_environment_get_id_owner(env1, id1, &b1, &o1).had;
    const bool             unbound2 = summa_scheme_environment_get_id_owner(env2, id2, &b2, &o2).had;
    if (!unbound1 && !unbound2) {
        return o1 == o2 && b1.name == b2.name && b1.mark == b2.mark;
    }
    if (unbound1 && unbound2) {
        return summa_scheme_id_sym(id1) == summa_scheme_id_sym(id2);
    }
    return false;
}

static bool
summa_scheme_contains_syn_id_rec(const SummaSchemeValue* val, const void*** visited, size_t* len, size_t* cap) {
    if (!val) {
        return false;
    }
    if (val->type == SummaSchemeSynIdType) {
        return true;
    }
    if (val->type == SummaSchemePairType && val->value.pair) {
        const void* key = val->value.pair;
        for (size_t i = 0; i < *len; i++) {
            if ((*visited)[i] == key) {
                return false;
            }
        }
        if (*len == *cap) {
            *cap     = *cap ? *cap * 2u : 16u;
            *visited = realloc(*visited, *cap * sizeof(void*));
            assert(*visited);
        }
        (*visited)[(*len)++] = key;
        return summa_scheme_contains_syn_id_rec(&val->value.pair->car, visited, len, cap) ||
               summa_scheme_contains_syn_id_rec(&val->value.pair->cdr, visited, len, cap);
    }
    if (val->type == SummaSchemeVectorType && val->value.vector.value) {
        const SummaList v = val->value.vector.value;
        for (size_t i = 0; i < *len; i++) {
            if ((*visited)[i] == v) {
                return false;
            }
        }
        if (*len == *cap) {
            *cap     = *cap ? *cap * 2u : 16u;
            *visited = realloc(*visited, *cap * sizeof(void*));
            assert(*visited);
        }
        (*visited)[(*len)++] = v;
        for (size_t i = 0; i < v->length; i++) {
            if (summa_scheme_contains_syn_id_rec(&v->value[i], visited, len, cap)) {
                return true;
            }
        }
    }
    return false;
}

typedef struct {
    const void* src;
    void*       dst;
    bool        is_pair;
} SummaSchemeStripMapEntry;

static SummaSchemeError summa_scheme_strip_syntax_rec(
    const SummaSchemeValue* src, SummaSchemeStripMapEntry** map, size_t* len, size_t* cap, SummaSchemeValue* out) {
    if (src->type == SummaSchemeSynIdType) {
        *out = summa_make_scheme_symbol_name(summa_scheme_id_sym(src));
        return summa_success();
    }
    if (src->type == SummaSchemePairType && src->value.pair) {
        const SummaSchemePair sp = src->value.pair;
        for (size_t i = 0; i < *len; i++) {
            if ((*map)[i].is_pair && (*map)[i].src == sp) {
                *out = summa_make_scheme_pair(summa_scheme_pair_retain((SummaSchemePair)(*map)[i].dst));
                return summa_success();
            }
        }
        const SummaSchemePair np = summa_scheme_pair_make_raw(summa_make_scheme_null(), summa_make_scheme_null());
        if (*len == *cap) {
            *cap = *cap ? *cap * 2u : 16u;
            *map = realloc(*map, *cap * sizeof(SummaSchemeStripMapEntry));
            assert(*map);
        }
        (*map)[(*len)++]    = (SummaSchemeStripMapEntry){.src = sp, .dst = np, .is_pair = true};
        SummaSchemeValue ca = {}, cd = {};
        summa_scheme_strip_syntax_rec(&sp->car, map, len, cap, &ca);
        summa_scheme_strip_syntax_rec(&sp->cdr, map, len, cap, &cd);
        np->car = ca;
        np->cdr = cd;
        *out    = summa_make_scheme_pair(np);
        return summa_success();
    }
    if (src->type == SummaSchemeVectorType && src->value.vector.value) {
        const SummaList sv = src->value.vector.value;
        for (size_t i = 0; i < *len; i++) {
            if (!(*map)[i].is_pair && (*map)[i].src == sv) {
                *out = summa_make_scheme_vector(summa_scheme_list_retain((SummaList)(*map)[i].dst));
                return summa_success();
            }
        }
        const SummaList nv = summa_scheme_list_make_with_capacity(sv->length);
        if (*len == *cap) {
            *cap = *cap ? *cap * 2u : 16u;
            *map = realloc(*map, *cap * sizeof(SummaSchemeStripMapEntry));
            assert(*map);
        }
        (*map)[(*len)++] = (SummaSchemeStripMapEntry){.src = sv, .dst = nv, .is_pair = false};
        for (size_t i = 0; i < sv->length; i++) {
            SummaSchemeValue el = {};
            summa_scheme_strip_syntax_rec(&sv->value[i], map, len, cap, &el);
            summa_list_push(nv, &el);
        }
        *out = summa_make_scheme_vector(nv);
        return summa_success();
    }
    return summa_scheme_value_copy(out, src);
}

static SummaSchemeError summa_scheme_strip_syntax(const SummaSchemeValue* src, SummaSchemeValue* out) {
    const void** visited = nullptr;
    size_t       vlen = 0, vcap = 0;
    const bool   has_id = summa_scheme_contains_syn_id_rec(src, &visited, &vlen, &vcap);
    free(visited);
    if (!has_id) {
        return summa_scheme_value_copy(out, src);
    }
    SummaSchemeStripMapEntry* map  = nullptr;
    size_t                    mlen = 0, mcap = 0;
    const SummaSchemeError    err = summa_scheme_strip_syntax_rec(src, &map, &mlen, &mcap, out);
    free(map);
    return err;
}

static void summa_scheme_argument_list_dispose(const SummaList args) {
    for (size_t i = 0; i < args->length; i++) {
        summa_scheme_value_free(&args->value[i]);
    }
    summa_list_dispose(args);
}

void summa_scheme_argument_list_free(SummaList args) {
    if (!args) {
        return;
    }
    summa_scheme_argument_list_dispose(args);
    summa_list_free(args);
}

static SummaSchemeError summa_scheme_procedure_frame_moving(const SummaSchemeEnvironment env,
                                                            const SummaSchemeProcedure   proc,
                                                            const SummaList              args,
                                                            SummaSchemeEnvironment*      out);

#pragma region Builtin procedures

typedef SummaSchemeError (*SummaSchemeBuiltinFn)(const SummaSchemeEnvironment env,
                                                 const SummaList              args,
                                                 SummaSchemeValue*            out);

typedef struct {
    const char*          name;
    SummaSchemeBuiltinFn fn;
} SummaSchemeBuiltin;

static SummaSchemeError summa_scheme_require_arity(const char* name, const SummaList args, size_t expected) {
    if (args->length != expected) {
        snprintf(ERROR_MESSAGE,
                 ERROR_MESSAGE_LENGTH,
                 "%s - expects %zu argument(s), got %zu",
                 name,
                 expected,
                 args->length);
        return summa_make_error(ERROR_MESSAGE);
    }
    return summa_success();
}

static SummaSchemeError summa_scheme_require_min_arity(const char* name, const SummaList args, size_t minimum) {
    if (args->length < minimum) {
        snprintf(ERROR_MESSAGE,
                 ERROR_MESSAGE_LENGTH,
                 "%s - expects at least %zu argument(s), got %zu",
                 name,
                 minimum,
                 args->length);
        return summa_make_error(ERROR_MESSAGE);
    }
    return summa_success();
}

static SummaSchemeError
summa_scheme_require_arity_range(const char* name, const SummaList args, size_t min_a, size_t max_a) {
    if (args->length < min_a || args->length > max_a) {
        snprintf(ERROR_MESSAGE,
                 ERROR_MESSAGE_LENGTH,
                 "%s - expects %zu to %zu argument(s), got %zu",
                 name,
                 min_a,
                 max_a,
                 args->length);
        return summa_make_error(ERROR_MESSAGE);
    }
    return summa_success();
}

static const char* summa_scheme_type_name(SummaSchemeValueType type) {
    switch (type) {
    case SummaSchemeBigIntType:
        return "integer";
    case SummaSchemeBooleanType:
        return "boolean";
    case SummaSchemeBytevectorType:
        return "bytevector";
    case SummaSchemeCharacterType:
        return "character";
    case SummaSchemeComplexType:
        return "complex";
    case SummaSchemeContinuationType:
        return "continuation";
    case SummaSchemeEnvType:
        return "environment";
    case SummaSchemeEofType:
        return "eof-object";
    case SummaSchemeErrorObjType:
        return "error-object";
    case SummaSchemeFloatingType:
        return "floating";
    case SummaSchemeIntegerType:
        return "integer";
    case SummaSchemeNullType:
        return "null";
    case SummaSchemePairType:
        return "pair";
    case SummaSchemeParameterType:
        return "parameter";
    case SummaSchemePortType:
        return "port";
    case SummaSchemeProcedureType:
        return "procedure";
    case SummaSchemePromiseType:
        return "promise";
    case SummaSchemeRationalType:
        return "rational";
    case SummaSchemeRecordDescType:
        return "record-type";
    case SummaSchemeRecordType:
        return "record";
    case SummaSchemeStringType:
        return "string";
    case SummaSchemeSymbolType:
        return "symbol";
    case SummaSchemeSynIdType:
        return "identifier";
    case SummaSchemeSyntaxType:
        return "syntax";
    case SummaSchemeUnspecifiedType:
        return "unspecified";
    case SummaSchemeValuesType:
        return "values";
    case SummaSchemeVectorType:
        return "vector";
    }
    return "value";
}

static SummaSchemeError
summa_scheme_require_type(const char* name, const SummaList args, size_t index, SummaSchemeValueType expected) {
    if (args->value[index].type != expected) {
        snprintf(ERROR_MESSAGE,
                 ERROR_MESSAGE_LENGTH,
                 "%s - argument %zu must be %s, got %s",
                 name,
                 index + 1,
                 summa_scheme_type_name(expected),
                 summa_scheme_type_name(args->value[index].type));
        return summa_make_error(ERROR_MESSAGE);
    }
    return summa_success();
}

static SummaSchemeError summa_scheme_require_arity_of_type(const char*          name,
                                                           const SummaList      args,
                                                           size_t               expected,
                                                           SummaSchemeValueType type) {
    const SummaSchemeError err = summa_scheme_require_arity(name, args, expected);
    if (err.had) {
        return err;
    }
    for (size_t i = 0; i < expected; i++) {
        const SummaSchemeError type_err = summa_scheme_require_type(name, args, i, type);
        if (type_err.had) {
            return type_err;
        }
    }
    return summa_success();
}

static bool summa_scheme_is_number(const SummaSchemeValue* value) {
    return value->type == SummaSchemeIntegerType || value->type == SummaSchemeBigIntType ||
           value->type == SummaSchemeRationalType || value->type == SummaSchemeFloatingType ||
           value->type == SummaSchemeComplexType;
}

static bool summa_scheme_is_real_number(const SummaSchemeValue* value) {
    return value->type == SummaSchemeIntegerType || value->type == SummaSchemeBigIntType ||
           value->type == SummaSchemeRationalType || value->type == SummaSchemeFloatingType;
}

static bool summa_scheme_is_rational_number(const SummaSchemeValue* value) {
    if (value->type == SummaSchemeIntegerType || value->type == SummaSchemeBigIntType ||
        value->type == SummaSchemeRationalType) {
        return true;
    }
    if (value->type == SummaSchemeFloatingType) {
        return isfinite(value->value.floating.value) != 0;
    }
    return false;
}

static bool summa_scheme_is_integer_number(const SummaSchemeValue* value) {
    if (value->type == SummaSchemeIntegerType || value->type == SummaSchemeBigIntType) {
        return true;
    }
    if (value->type == SummaSchemeFloatingType) {
        const double d = value->value.floating.value;
        return isfinite(d) && trunc(d) == d;
    }
    return false;
}

static bool summa_scheme_is_exact_number(const SummaSchemeValue* value) {
    if (value->type == SummaSchemeIntegerType || value->type == SummaSchemeBigIntType ||
        value->type == SummaSchemeRationalType) {
        return true;
    }
    if (value->type == SummaSchemeComplexType) {
        const SummaSchemeComplexData c = value->value.complex_value.value;
        return c->real.is_exact && c->imag.is_exact;
    }
    return false;
}

static SummaSchemeError summa_scheme_require_numbers(const char* name, const SummaList args) {
    for (size_t i = 0; i < args->length; i++) {
        if (!summa_scheme_is_number(&args->value[i])) {
            snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - expects numeric arguments", name);
            return summa_make_error(ERROR_MESSAGE);
        }
    }
    return summa_success();
}

static SummaSchemeError summa_scheme_require_reals(const char* name, const SummaList args) {
    for (size_t i = 0; i < args->length; i++) {
        if (!summa_scheme_is_real_number(&args->value[i])) {
            snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - expects real arguments", name);
            return summa_make_error(ERROR_MESSAGE);
        }
    }
    return summa_success();
}

static SummaSchemeError
summa_scheme_real_add(const char* name, const SummaSchemeReal* a, const SummaSchemeReal* b, SummaSchemeReal* out) {
    if (!a->is_exact || !b->is_exact) {
        SummaSchemeReal res =
            summa_scheme_real_from_double(summa_scheme_real_to_double(a) + summa_scheme_real_to_double(b));
        summa_scheme_real_move(out, &res);
        return summa_success();
    }
    if (summa_bigint_is_one(&a->den) && summa_bigint_is_one(&b->den)) {
        SummaSchemeReal res = {.is_exact = true};
        if (!summa_bigint_add(&res.num, &a->num, &b->num) || !summa_bigint_set_i64(&res.den, 1)) {
            summa_scheme_real_dispose(&res);
            return summa_make_error("out of memory");
        }
        summa_scheme_real_move(out, &res);
        return summa_success();
    }
    SummaBigInt_t    lhs = {}, rhs = {}, num = {}, den = {};
    SummaSchemeError err = summa_success();
    if (!summa_bigint_mul(&lhs, &a->num, &b->den) || !summa_bigint_mul(&rhs, &b->num, &a->den) ||
        !summa_bigint_add(&num, &lhs, &rhs) || !summa_bigint_mul(&den, &a->den, &b->den)) {
        summa_bigint_dispose(&lhs);
        summa_bigint_dispose(&rhs);
        summa_bigint_dispose(&num);
        summa_bigint_dispose(&den);
        return summa_make_error("out of memory");
    }
    summa_bigint_dispose(&lhs);
    summa_bigint_dispose(&rhs);
    summa_scheme_real_reduce_move(name, &num, &den, out, &err);
    return err;
}

static SummaSchemeError
summa_scheme_real_sub(const char* name, const SummaSchemeReal* a, const SummaSchemeReal* b, SummaSchemeReal* out) {
    if (!a->is_exact || !b->is_exact) {
        SummaSchemeReal res =
            summa_scheme_real_from_double(summa_scheme_real_to_double(a) - summa_scheme_real_to_double(b));
        summa_scheme_real_move(out, &res);
        return summa_success();
    }
    if (summa_bigint_is_one(&a->den) && summa_bigint_is_one(&b->den)) {
        SummaSchemeReal res = {.is_exact = true};
        if (!summa_bigint_sub(&res.num, &a->num, &b->num) || !summa_bigint_set_i64(&res.den, 1)) {
            summa_scheme_real_dispose(&res);
            return summa_make_error("out of memory");
        }
        summa_scheme_real_move(out, &res);
        return summa_success();
    }
    SummaBigInt_t    lhs = {}, rhs = {}, num = {}, den = {};
    SummaSchemeError err = summa_success();
    if (!summa_bigint_mul(&lhs, &a->num, &b->den) || !summa_bigint_mul(&rhs, &b->num, &a->den) ||
        !summa_bigint_sub(&num, &lhs, &rhs) || !summa_bigint_mul(&den, &a->den, &b->den)) {
        summa_bigint_dispose(&lhs);
        summa_bigint_dispose(&rhs);
        summa_bigint_dispose(&num);
        summa_bigint_dispose(&den);
        return summa_make_error("out of memory");
    }
    summa_bigint_dispose(&lhs);
    summa_bigint_dispose(&rhs);
    summa_scheme_real_reduce_move(name, &num, &den, out, &err);
    return err;
}

static SummaSchemeError
summa_scheme_real_mul(const char* name, const SummaSchemeReal* a, const SummaSchemeReal* b, SummaSchemeReal* out) {
    if (!a->is_exact || !b->is_exact) {
        SummaSchemeReal res =
            summa_scheme_real_from_double(summa_scheme_real_to_double(a) * summa_scheme_real_to_double(b));
        summa_scheme_real_move(out, &res);
        return summa_success();
    }
    if (summa_bigint_is_one(&a->den) && summa_bigint_is_one(&b->den)) {
        SummaSchemeReal res = {.is_exact = true};
        if (!summa_bigint_mul(&res.num, &a->num, &b->num) || !summa_bigint_set_i64(&res.den, 1)) {
            summa_scheme_real_dispose(&res);
            return summa_make_error("out of memory");
        }
        summa_scheme_real_move(out, &res);
        return summa_success();
    }
    SummaBigInt_t    num = {}, den = {};
    SummaSchemeError err = summa_success();
    if (!summa_bigint_mul(&num, &a->num, &b->num) || !summa_bigint_mul(&den, &a->den, &b->den)) {
        summa_bigint_dispose(&num);
        summa_bigint_dispose(&den);
        return summa_make_error("out of memory");
    }
    summa_scheme_real_reduce_move(name, &num, &den, out, &err);
    return err;
}

static SummaSchemeError
summa_scheme_real_div(const char* name, const SummaSchemeReal* a, const SummaSchemeReal* b, SummaSchemeReal* out) {
    if (b->is_exact && summa_bigint_is_zero(&b->num)) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - division by zero", name);
        return summa_make_error(ERROR_MESSAGE);
    }
    if (a->is_exact && b->is_exact) {
        SummaBigInt_t    num = {}, den = {};
        SummaSchemeError err = summa_success();
        if (!summa_bigint_mul(&num, &a->num, &b->den) || !summa_bigint_mul(&den, &a->den, &b->num)) {
            summa_bigint_dispose(&num);
            summa_bigint_dispose(&den);
            return summa_make_error("out of memory");
        }
        summa_scheme_real_reduce_move(name, &num, &den, out, &err);
        return err;
    }
    const double db = summa_scheme_real_to_double(b);
    if (!b->is_exact && db == 0.0) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - division by zero", name);
        return summa_make_error(ERROR_MESSAGE);
    }
    SummaSchemeReal res = summa_scheme_real_from_double(summa_scheme_real_to_double(a) / db);
    summa_scheme_real_move(out, &res);
    return summa_success();
}

static SummaSchemeError summa_scheme_real_neg(const SummaSchemeReal* a, SummaSchemeReal* out) {
    if (!a->is_exact) {
        SummaSchemeReal res = summa_scheme_real_from_double(-a->inexact);
        summa_scheme_real_move(out, &res);
        return summa_success();
    }
    SummaSchemeReal res = {};
    if (!summa_scheme_real_init_copy(&res, a)) {
        return summa_make_error("out of memory");
    }
    if (!summa_bigint_is_zero(&res.num)) {
        res.num.negative = !res.num.negative;
    }
    summa_scheme_real_move(out, &res);
    return summa_success();
}

static SummaSchemeError summa_scheme_complex_add(const char*            name,
                                                 const SummaSchemeReal* ar,
                                                 const SummaSchemeReal* ai,
                                                 const SummaSchemeReal* br,
                                                 const SummaSchemeReal* bi,
                                                 SummaSchemeReal*       or_out,
                                                 SummaSchemeReal*       oi_out) {
    SummaSchemeReal  tr = {}, ti = {};
    SummaSchemeError err = summa_scheme_real_add(name, ar, br, &tr);
    if (!err.had) {
        err = summa_scheme_real_add(name, ai, bi, &ti);
    }
    if (!err.had) {
        summa_scheme_real_move(or_out, &tr);
        summa_scheme_real_move(oi_out, &ti);
    }
    summa_scheme_real_dispose(&tr);
    summa_scheme_real_dispose(&ti);
    return err;
}

static SummaSchemeError summa_scheme_complex_sub(const char*            name,
                                                 const SummaSchemeReal* ar,
                                                 const SummaSchemeReal* ai,
                                                 const SummaSchemeReal* br,
                                                 const SummaSchemeReal* bi,
                                                 SummaSchemeReal*       or_out,
                                                 SummaSchemeReal*       oi_out) {
    SummaSchemeReal  tr = {}, ti = {};
    SummaSchemeError err = summa_scheme_real_sub(name, ar, br, &tr);
    if (!err.had) {
        err = summa_scheme_real_sub(name, ai, bi, &ti);
    }
    if (!err.had) {
        summa_scheme_real_move(or_out, &tr);
        summa_scheme_real_move(oi_out, &ti);
    }
    summa_scheme_real_dispose(&tr);
    summa_scheme_real_dispose(&ti);
    return err;
}

static SummaSchemeError summa_scheme_complex_mul(const char*            name,
                                                 const SummaSchemeReal* ar,
                                                 const SummaSchemeReal* ai,
                                                 const SummaSchemeReal* br,
                                                 const SummaSchemeReal* bi,
                                                 SummaSchemeReal*       or_out,
                                                 SummaSchemeReal*       oi_out) {
    if (ar->is_exact && ai->is_exact && br->is_exact && bi->is_exact) {
        SummaSchemeReal  t1 = {}, t2 = {}, t3 = {}, t4 = {}, tr = {}, ti = {};
        SummaSchemeError err = summa_scheme_real_mul(name, ar, br, &t1);
        if (!err.had) {
            err = summa_scheme_real_mul(name, ai, bi, &t2);
        }
        if (!err.had) {
            err = summa_scheme_real_sub(name, &t1, &t2, &tr);
        }
        if (!err.had) {
            err = summa_scheme_real_mul(name, ar, bi, &t3);
        }
        if (!err.had) {
            err = summa_scheme_real_mul(name, ai, br, &t4);
        }
        if (!err.had) {
            err = summa_scheme_real_add(name, &t3, &t4, &ti);
        }
        if (!err.had) {
            summa_scheme_real_move(or_out, &tr);
            summa_scheme_real_move(oi_out, &ti);
        }
        summa_scheme_real_dispose(&t1);
        summa_scheme_real_dispose(&t2);
        summa_scheme_real_dispose(&t3);
        summa_scheme_real_dispose(&t4);
        summa_scheme_real_dispose(&tr);
        summa_scheme_real_dispose(&ti);
        return err;
    }
    const double    x1 = summa_scheme_real_to_double(ar);
    const double    y1 = summa_scheme_real_to_double(ai);
    const double    x2 = summa_scheme_real_to_double(br);
    const double    y2 = summa_scheme_real_to_double(bi);
    SummaSchemeReal tr = summa_scheme_real_from_double(x1 * x2 - y1 * y2);
    SummaSchemeReal ti = summa_scheme_real_from_double(x1 * y2 + y1 * x2);
    summa_scheme_real_move(or_out, &tr);
    summa_scheme_real_move(oi_out, &ti);
    return summa_success();
}

static SummaSchemeError summa_scheme_complex_div(const char*            name,
                                                 const SummaSchemeReal* ar,
                                                 const SummaSchemeReal* ai,
                                                 const SummaSchemeReal* br,
                                                 const SummaSchemeReal* bi,
                                                 SummaSchemeReal*       or_out,
                                                 SummaSchemeReal*       oi_out) {
    if (summa_scheme_real_is_zero(br) && summa_scheme_real_is_zero(bi)) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - division by zero", name);
        return summa_make_error(ERROR_MESSAGE);
    }
    if (ar->is_exact && ai->is_exact && br->is_exact && bi->is_exact) {
        SummaSchemeReal  b2 = {}, i2 = {}, norm = {}, t1 = {}, t2 = {}, num_r = {}, t3 = {}, t4 = {}, num_i = {};
        SummaSchemeReal  tr = {}, ti = {};
        SummaSchemeError err = summa_scheme_real_mul(name, br, br, &b2);
        if (!err.had) {
            err = summa_scheme_real_mul(name, bi, bi, &i2);
        }
        if (!err.had) {
            err = summa_scheme_real_add(name, &b2, &i2, &norm);
        }
        if (!err.had) {
            err = summa_scheme_real_mul(name, ar, br, &t1);
        }
        if (!err.had) {
            err = summa_scheme_real_mul(name, ai, bi, &t2);
        }
        if (!err.had) {
            err = summa_scheme_real_add(name, &t1, &t2, &num_r);
        }
        if (!err.had) {
            err = summa_scheme_real_mul(name, ai, br, &t3);
        }
        if (!err.had) {
            err = summa_scheme_real_mul(name, ar, bi, &t4);
        }
        if (!err.had) {
            err = summa_scheme_real_sub(name, &t3, &t4, &num_i);
        }
        if (!err.had) {
            err = summa_scheme_real_div(name, &num_r, &norm, &tr);
        }
        if (!err.had) {
            err = summa_scheme_real_div(name, &num_i, &norm, &ti);
        }
        if (!err.had) {
            summa_scheme_real_move(or_out, &tr);
            summa_scheme_real_move(oi_out, &ti);
        }
        summa_scheme_real_dispose(&b2);
        summa_scheme_real_dispose(&i2);
        summa_scheme_real_dispose(&norm);
        summa_scheme_real_dispose(&t1);
        summa_scheme_real_dispose(&t2);
        summa_scheme_real_dispose(&num_r);
        summa_scheme_real_dispose(&t3);
        summa_scheme_real_dispose(&t4);
        summa_scheme_real_dispose(&num_i);
        summa_scheme_real_dispose(&tr);
        summa_scheme_real_dispose(&ti);
        return err;
    }
    const double    a  = summa_scheme_real_to_double(ar);
    const double    b  = summa_scheme_real_to_double(ai);
    const double    c  = summa_scheme_real_to_double(br);
    const double    d  = summa_scheme_real_to_double(bi);
    SummaSchemeReal tr = {}, ti = {};
    if (fabs(d) <= fabs(c)) {
        const double r     = d / c;
        const double denom = c + d * r;
        tr                 = summa_scheme_real_from_double((a + b * r) / denom);
        ti                 = summa_scheme_real_from_double((b - a * r) / denom);
    } else {
        const double r     = c / d;
        const double denom = d + c * r;
        tr                 = summa_scheme_real_from_double((a * r + b) / denom);
        ti                 = summa_scheme_real_from_double((b * r - a) / denom);
    }
    summa_scheme_real_move(or_out, &tr);
    summa_scheme_real_move(oi_out, &ti);
    return summa_success();
}

static bool summa_scheme_args_have_complex(const SummaList args) {
    for (size_t i = 0; i < args->length; i++) {
        if (args->value[i].type == SummaSchemeComplexType) {
            return true;
        }
    }
    return false;
}

static SummaSchemeError summa_scheme_builtin_add([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_numbers("+", args);
    if (err.had) {
        return err;
    }
    bool    all_i64 = true;
    int64_t iacc    = 0;
    for (size_t i = 0; i < args->length; i++) {
        if (args->value[i].type != SummaSchemeIntegerType ||
            !summa_scheme_i64_add_checked(iacc, args->value[i].value.integer.value, &iacc)) {
            all_i64 = false;
            break;
        }
    }
    if (all_i64) {
        *out = summa_make_scheme_integer(iacc);
        return summa_success();
    }

    if (!summa_scheme_args_have_complex(args)) {
        SummaSchemeReal acc = {};
        summa_scheme_real_init_i64(&acc, 0);
        for (size_t i = 0; i < args->length; i++) {
            SummaSchemeReal rhs = {};
            summa_scheme_real_init_from_value(&rhs, &args->value[i]);
            const SummaSchemeError aerr = summa_scheme_real_add("+", &acc, &rhs, &acc);
            summa_scheme_real_dispose(&rhs);
            if (aerr.had) {
                summa_scheme_real_dispose(&acc);
                return aerr;
            }
        }
        *out = summa_scheme_value_from_real_move(&acc);
        return summa_success();
    }
    SummaSchemeReal re = {}, im = {};
    summa_scheme_real_init_i64(&re, 0);
    summa_scheme_real_init_i64(&im, 0);
    for (size_t i = 0; i < args->length; i++) {
        SummaSchemeReal br = {}, bi = {};
        summa_scheme_value_to_complex(&args->value[i], &br, &bi);
        const SummaSchemeError aerr = summa_scheme_complex_add("+", &re, &im, &br, &bi, &re, &im);
        summa_scheme_real_dispose(&br);
        summa_scheme_real_dispose(&bi);
        if (aerr.had) {
            summa_scheme_real_dispose(&re);
            summa_scheme_real_dispose(&im);
            return aerr;
        }
    }
    *out = summa_scheme_make_complex_parts_move(&re, &im);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_subtract([[maybe_unused]] const SummaSchemeEnvironment env,
                                                      const SummaList                               args,
                                                      SummaSchemeValue*                             out) {
    SummaSchemeError err = summa_scheme_require_min_arity("-", args, 1);
    if (err.had) {
        return err;
    }
    err = summa_scheme_require_numbers("-", args);
    if (err.had) {
        return err;
    }
    if (args->value[0].type == SummaSchemeIntegerType) {
        if (args->length == 1) {
            const int64_t v = args->value[0].value.integer.value;
            if (v != INT64_MIN) {
                *out = summa_make_scheme_integer(-v);
                return summa_success();
            }
        } else {
            bool    all_i64 = true;
            int64_t iacc    = args->value[0].value.integer.value;
            for (size_t i = 1; i < args->length; i++) {
                if (args->value[i].type != SummaSchemeIntegerType ||
                    !summa_scheme_i64_sub_checked(iacc, args->value[i].value.integer.value, &iacc)) {
                    all_i64 = false;
                    break;
                }
            }
            if (all_i64) {
                *out = summa_make_scheme_integer(iacc);
                return summa_success();
            }
        }
    }

    if (!summa_scheme_args_have_complex(args)) {
        SummaSchemeReal acc = {};
        summa_scheme_real_init_from_value(&acc, &args->value[0]);
        if (args->length == 1) {
            err = summa_scheme_real_neg(&acc, &acc);
            if (err.had) {
                summa_scheme_real_dispose(&acc);
                return err;
            }
            *out = summa_scheme_value_from_real_move(&acc);
            return summa_success();
        }
        for (size_t i = 1; i < args->length; i++) {
            SummaSchemeReal rhs = {};
            summa_scheme_real_init_from_value(&rhs, &args->value[i]);
            err = summa_scheme_real_sub("-", &acc, &rhs, &acc);
            summa_scheme_real_dispose(&rhs);
            if (err.had) {
                summa_scheme_real_dispose(&acc);
                return err;
            }
        }
        *out = summa_scheme_value_from_real_move(&acc);
        return summa_success();
    }
    SummaSchemeReal re = {}, im = {};
    summa_scheme_value_to_complex(&args->value[0], &re, &im);
    if (args->length == 1) {
        err = summa_scheme_real_neg(&re, &re);
        if (!err.had) {
            err = summa_scheme_real_neg(&im, &im);
        }
        if (err.had) {
            summa_scheme_real_dispose(&re);
            summa_scheme_real_dispose(&im);
            return err;
        }
        *out = summa_scheme_make_complex_parts_move(&re, &im);
        return summa_success();
    }
    for (size_t i = 1; i < args->length; i++) {
        SummaSchemeReal br = {}, bi = {};
        summa_scheme_value_to_complex(&args->value[i], &br, &bi);
        err = summa_scheme_complex_sub("-", &re, &im, &br, &bi, &re, &im);
        summa_scheme_real_dispose(&br);
        summa_scheme_real_dispose(&bi);
        if (err.had) {
            summa_scheme_real_dispose(&re);
            summa_scheme_real_dispose(&im);
            return err;
        }
    }
    *out = summa_scheme_make_complex_parts_move(&re, &im);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_multiply([[maybe_unused]] const SummaSchemeEnvironment env,
                                                      const SummaList                               args,
                                                      SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_numbers("*", args);
    if (err.had) {
        return err;
    }
    bool    all_i64 = true;
    int64_t iacc    = 1;
    for (size_t i = 0; i < args->length; i++) {
        if (args->value[i].type != SummaSchemeIntegerType ||
            !summa_scheme_i64_mul_checked(iacc, args->value[i].value.integer.value, &iacc)) {
            all_i64 = false;
            break;
        }
    }
    if (all_i64) {
        *out = summa_make_scheme_integer(iacc);
        return summa_success();
    }

    if (!summa_scheme_args_have_complex(args)) {
        SummaSchemeReal acc = {};
        summa_scheme_real_init_i64(&acc, 1);
        for (size_t i = 0; i < args->length; i++) {
            SummaSchemeReal rhs = {};
            summa_scheme_real_init_from_value(&rhs, &args->value[i]);
            const SummaSchemeError merr = summa_scheme_real_mul("*", &acc, &rhs, &acc);
            summa_scheme_real_dispose(&rhs);
            if (merr.had) {
                summa_scheme_real_dispose(&acc);
                return merr;
            }
        }
        *out = summa_scheme_value_from_real_move(&acc);
        return summa_success();
    }
    SummaSchemeReal re = {}, im = {};
    summa_scheme_real_init_i64(&re, 1);
    summa_scheme_real_init_i64(&im, 0);
    for (size_t i = 0; i < args->length; i++) {
        SummaSchemeReal br = {}, bi = {};
        summa_scheme_value_to_complex(&args->value[i], &br, &bi);
        const SummaSchemeError merr = summa_scheme_complex_mul("*", &re, &im, &br, &bi, &re, &im);
        summa_scheme_real_dispose(&br);
        summa_scheme_real_dispose(&bi);
        if (merr.had) {
            summa_scheme_real_dispose(&re);
            summa_scheme_real_dispose(&im);
            return merr;
        }
    }
    *out = summa_scheme_make_complex_parts_move(&re, &im);
    return summa_success();
}

typedef enum {
    SUMMA_SCHEME_ORDER_EQ,
    SUMMA_SCHEME_ORDER_LT,
    SUMMA_SCHEME_ORDER_GT,
    SUMMA_SCHEME_ORDER_LE,
    SUMMA_SCHEME_ORDER_GE,
} SummaSchemeOrderOp;

static SummaSchemeError
summa_scheme_compare_chain(const char* name, const SummaList args, SummaSchemeOrderOp op, SummaSchemeValue* out) {
    SummaSchemeError err = summa_scheme_require_min_arity(name, args, 2);
    if (err.had) {
        return err;
    }
    err = (op == SUMMA_SCHEME_ORDER_EQ) ? summa_scheme_require_numbers(name, args)
                                        : summa_scheme_require_reals(name, args);
    if (err.had) {
        return err;
    }

    if (args->value[0].type == SummaSchemeIntegerType) {
        bool all_i64 = true;
        bool ok      = true;
        for (size_t i = 1; i < args->length; i++) {
            if (args->value[i].type != SummaSchemeIntegerType) {
                all_i64 = false;
                break;
            }
            const int64_t a = args->value[i - 1].value.integer.value;
            const int64_t b = args->value[i].value.integer.value;
            switch (op) {
            case SUMMA_SCHEME_ORDER_EQ:
                ok = (a == b);
                break;
            case SUMMA_SCHEME_ORDER_LT:
                ok = (a < b);
                break;
            case SUMMA_SCHEME_ORDER_GT:
                ok = (a > b);
                break;
            case SUMMA_SCHEME_ORDER_LE:
                ok = (a <= b);
                break;
            case SUMMA_SCHEME_ORDER_GE:
                ok = (a >= b);
                break;
            }
            if (!ok) {
                break;
            }
        }
        if (all_i64) {
            *out = summa_make_scheme_boolean(ok);
            return summa_success();
        }
    }

    if (op == SUMMA_SCHEME_ORDER_EQ) {
        bool eq = true;
        for (size_t i = 1; i < args->length && eq; i++) {
            SummaSchemeReal ar = {}, ai = {}, br = {}, bi = {};
            summa_scheme_value_to_complex(&args->value[i - 1], &ar, &ai);
            summa_scheme_value_to_complex(&args->value[i], &br, &bi);
            if (summa_scheme_real_cmp(&ar, &br) != 0 || summa_scheme_real_cmp(&ai, &bi) != 0) {
                eq = false;
            }
            summa_scheme_real_dispose(&ar);
            summa_scheme_real_dispose(&ai);
            summa_scheme_real_dispose(&br);
            summa_scheme_real_dispose(&bi);
        }
        *out = summa_make_scheme_boolean(eq);
        return summa_success();
    }

    bool ok = true;
    for (size_t i = 1; i < args->length && ok; i++) {
        SummaSchemeReal a = {}, b = {};
        summa_scheme_real_init_from_value(&a, &args->value[i - 1]);
        summa_scheme_real_init_from_value(&b, &args->value[i]);
        const int c = summa_scheme_real_cmp(&a, &b);
        summa_scheme_real_dispose(&a);
        summa_scheme_real_dispose(&b);
        if (c == -2) {
            ok = false;
            break;
        }
        switch (op) {
        case SUMMA_SCHEME_ORDER_LT:
            ok = (c < 0);
            break;
        case SUMMA_SCHEME_ORDER_GT:
            ok = (c > 0);
            break;
        case SUMMA_SCHEME_ORDER_LE:
            ok = (c <= 0);
            break;
        case SUMMA_SCHEME_ORDER_GE:
            ok = (c >= 0);
            break;
        default:
            break;
        }
    }
    *out = summa_make_scheme_boolean(ok);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_numeric_equal([[maybe_unused]] const SummaSchemeEnvironment env,
                                                           const SummaList                               args,
                                                           SummaSchemeValue*                             out) {
    return summa_scheme_compare_chain("=", args, SUMMA_SCHEME_ORDER_EQ, out);
}

static SummaSchemeError summa_scheme_builtin_less([[maybe_unused]] const SummaSchemeEnvironment env,
                                                  const SummaList                               args,
                                                  SummaSchemeValue*                             out) {
    return summa_scheme_compare_chain("<", args, SUMMA_SCHEME_ORDER_LT, out);
}

static SummaSchemeError summa_scheme_builtin_greater([[maybe_unused]] const SummaSchemeEnvironment env,
                                                     const SummaList                               args,
                                                     SummaSchemeValue*                             out) {
    return summa_scheme_compare_chain(">", args, SUMMA_SCHEME_ORDER_GT, out);
}

static SummaSchemeError summa_scheme_builtin_less_equal([[maybe_unused]] const SummaSchemeEnvironment env,
                                                        const SummaList                               args,
                                                        SummaSchemeValue*                             out) {
    return summa_scheme_compare_chain("<=", args, SUMMA_SCHEME_ORDER_LE, out);
}

static SummaSchemeError summa_scheme_builtin_greater_equal([[maybe_unused]] const SummaSchemeEnvironment env,
                                                           const SummaList                               args,
                                                           SummaSchemeValue*                             out) {
    return summa_scheme_compare_chain(">=", args, SUMMA_SCHEME_ORDER_GE, out);
}

static SummaSchemeError summa_scheme_extract_int_operand(const char*             name,
                                                         const SummaSchemeValue* val,
                                                         size_t                  arg_idx,
                                                         bool*                   out_exact,
                                                         SummaBigInt_t*          out_bi,
                                                         double*                 out_d) {
    if (val->type == SummaSchemeIntegerType) {
        *out_exact = true;
        summa_bigint_init_i64(out_bi, val->value.integer.value);
        *out_d = (double)val->value.integer.value;
        return summa_success();
    }
    if (val->type == SummaSchemeBigIntType) {
        *out_exact = true;
        if (!summa_bigint_init_copy(out_bi, &val->value.bigint.value->value)) {
            return summa_make_error("out of memory");
        }
        *out_d = summa_bigint_to_double(out_bi);
        return summa_success();
    }
    if (val->type == SummaSchemeFloatingType && isfinite(val->value.floating.value) &&
        trunc(val->value.floating.value) == val->value.floating.value) {
        *out_exact = false;
        summa_bigint_init(out_bi);
        *out_d = val->value.floating.value;
        return summa_success();
    }
    snprintf(ERROR_MESSAGE,
             ERROR_MESSAGE_LENGTH,
             "%s - argument %zu must be integer, got %s",
             name,
             arg_idx + 1,
             summa_scheme_type_name(val->type));
    return summa_make_error(ERROR_MESSAGE);
}

typedef enum {
    SUMMA_DIV_TRUNC_Q,
    SUMMA_DIV_TRUNC_R,
    SUMMA_DIV_FLOOR_Q,
    SUMMA_DIV_FLOOR_R,
} SummaSchemeIntDivOp;

static SummaSchemeValue summa_scheme_make_values(const SummaSchemeValue* elems, size_t count) {
    if (count == 1) {
        SummaSchemeValue v = {};
        summa_scheme_value_copy(&v, &elems[0]);
        return v;
    }
    const SummaList list = summa_scheme_list_make_with_capacity(count);
    for (size_t i = 0; i < count; i++) {
        SummaSchemeValue v = {};
        summa_scheme_value_copy(&v, &elems[i]);
        summa_list_push(list, &v);
    }
    return (SummaSchemeValue){.type = SummaSchemeValuesType, .value.values_list = list};
}

static SummaSchemeError summa_scheme_int_div_pair(
    const char* name, bool truncate_mode, const SummaList args, SummaSchemeValue* out_q, SummaSchemeValue* out_r) {
    const SummaSchemeError err = summa_scheme_require_arity(name, args, 2);
    if (err.had) {
        return err;
    }
    if (args->value[0].type == SummaSchemeIntegerType && args->value[1].type == SummaSchemeIntegerType) {
        const int64_t i0 = args->value[0].value.integer.value;
        const int64_t i1 = args->value[1].value.integer.value;
        if (i1 == 0) {
            snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - division by zero", name);
            return summa_make_error(ERROR_MESSAGE);
        }
        if (i0 == INT64_MIN && i1 == -1) {
            SummaBigInt_t qbi = {};
            summa_bigint_init_u64(&qbi, (uint64_t)INT64_MAX + 1ULL);
            *out_q = summa_scheme_make_integer_move(&qbi);
            *out_r = summa_make_scheme_integer(0);
            return summa_success();
        }
        const int64_t tq = i0 / i1;
        const int64_t tr = i0 % i1;
        if (truncate_mode) {
            *out_q = summa_make_scheme_integer(tq);
            *out_r = summa_make_scheme_integer(tr);
            return summa_success();
        }
        int64_t fq = tq;
        int64_t fr = tr;
        if (fr != 0 && ((fr < 0) != (i1 < 0))) {
            fq -= 1;
            fr += i1;
        }
        *out_q = summa_make_scheme_integer(fq);
        *out_r = summa_make_scheme_integer(fr);
        return summa_success();
    }

    bool             ex0 = false, ex1 = false;
    SummaBigInt_t    b0 = {}, b1 = {};
    double           d0 = 0.0, d1 = 0.0;
    SummaSchemeError e = summa_scheme_extract_int_operand(name, &args->value[0], 0, &ex0, &b0, &d0);
    if (e.had) {
        return e;
    }
    e = summa_scheme_extract_int_operand(name, &args->value[1], 1, &ex1, &b1, &d1);
    if (e.had) {
        summa_bigint_dispose(&b0);
        return e;
    }
    if ((ex1 && summa_bigint_is_zero(&b1)) || (!ex1 && d1 == 0.0)) {
        summa_bigint_dispose(&b0);
        summa_bigint_dispose(&b1);
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - division by zero", name);
        return summa_make_error(ERROR_MESSAGE);
    }

    if (ex0 && ex1) {
        SummaBigInt_t q  = {};
        SummaBigInt_t r  = {};
        bool          ok = summa_bigint_divmod(&q, &r, &b0, &b1);
        if (ok && !truncate_mode && !summa_bigint_is_zero(&r) && (r.negative != b1.negative)) {
            SummaBigInt_t one = {};
            summa_bigint_init_i64(&one, 1);
            ok = summa_bigint_sub(&q, &q, &one) && summa_bigint_add(&r, &r, &b1);
            summa_bigint_dispose(&one);
        }
        summa_bigint_dispose(&b0);
        summa_bigint_dispose(&b1);
        if (!ok) {
            summa_bigint_dispose(&q);
            summa_bigint_dispose(&r);
            return summa_make_error("out of memory");
        }
        *out_q = summa_scheme_make_integer_move(&q);
        *out_r = summa_scheme_make_integer_move(&r);
        return summa_success();
    }

    summa_bigint_dispose(&b0);
    summa_bigint_dispose(&b1);
    double q = truncate_mode ? trunc(d0 / d1) : floor(d0 / d1);
    double r = d0 - q * d1;
    if (q == 0.0) {
        q = 0.0;
    }
    if (r == 0.0) {
        r = 0.0;
    }
    *out_q = summa_make_scheme_floating(q);
    *out_r = summa_make_scheme_floating(r);
    return summa_success();
}

static SummaSchemeError
summa_scheme_int_div_impl(const char* name, SummaSchemeIntDivOp op, const SummaList args, SummaSchemeValue* out) {
    SummaSchemeValue       q = {}, r = {};
    const bool             tr  = (op == SUMMA_DIV_TRUNC_Q || op == SUMMA_DIV_TRUNC_R);
    const SummaSchemeError err = summa_scheme_int_div_pair(name, tr, args, &q, &r);
    if (err.had) {
        return err;
    }
    if (op == SUMMA_DIV_TRUNC_Q || op == SUMMA_DIV_FLOOR_Q) {
        *out = q;
        summa_scheme_value_free(&r);
    } else {
        *out = r;
        summa_scheme_value_free(&q);
    }
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_floor_slash([[maybe_unused]] const SummaSchemeEnvironment env,
                                                         const SummaList                               args,
                                                         SummaSchemeValue*                             out) {
    SummaSchemeValue       pair[2] = {};
    const SummaSchemeError err     = summa_scheme_int_div_pair("floor/", false, args, &pair[0], &pair[1]);
    if (err.had) {
        return err;
    }
    *out = summa_scheme_make_values(pair, 2);
    summa_scheme_value_free(&pair[0]);
    summa_scheme_value_free(&pair[1]);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_truncate_slash([[maybe_unused]] const SummaSchemeEnvironment env,
                                                            const SummaList                               args,
                                                            SummaSchemeValue*                             out) {
    SummaSchemeValue       pair[2] = {};
    const SummaSchemeError err     = summa_scheme_int_div_pair("truncate/", true, args, &pair[0], &pair[1]);
    if (err.had) {
        return err;
    }
    *out = summa_scheme_make_values(pair, 2);
    summa_scheme_value_free(&pair[0]);
    summa_scheme_value_free(&pair[1]);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_exact_integer_sqrt([[maybe_unused]] const SummaSchemeEnvironment env,
                                                                const SummaList                               args,
                                                                SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity("exact-integer-sqrt", args, 1);
    if (err.had) {
        return err;
    }
    const SummaSchemeValue* arg = &args->value[0];
    if (arg->type == SummaSchemeIntegerType) {
        const int64_t k = arg->value.integer.value;
        if (k < 0) {
            return summa_make_error("exact-integer-sqrt - argument must be a non-negative exact integer");
        }
        const uint64_t   s       = summa_scheme_exact_isqrt((uint64_t)k);
        const int64_t    rem     = k - (int64_t)(s * s);
        SummaSchemeValue pair[2] = {summa_make_scheme_integer((int64_t)s), summa_make_scheme_integer(rem)};
        *out                     = summa_scheme_make_values(pair, 2);
        return summa_success();
    }
    if (arg->type != SummaSchemeBigIntType) {
        snprintf(ERROR_MESSAGE,
                 ERROR_MESSAGE_LENGTH,
                 "exact-integer-sqrt - argument 1 must be exact-integer, got %s",
                 summa_scheme_type_name(arg->type));
        return summa_make_error(ERROR_MESSAGE);
    }
    const SummaBigInt_t* kbi = &arg->value.bigint.value->value;
    if (summa_bigint_is_negative(kbi)) {
        return summa_make_error("exact-integer-sqrt - argument must be a non-negative exact integer");
    }
    SummaBigInt_t s = {}, rem = {};
    if (!summa_bigint_isqrt(&s, &rem, kbi)) {
        summa_bigint_dispose(&s);
        summa_bigint_dispose(&rem);
        return summa_make_error("out of memory");
    }
    SummaSchemeValue pair[2] = {summa_scheme_make_integer_move(&s), summa_scheme_make_integer_move(&rem)};
    *out                     = summa_scheme_make_values(pair, 2);
    summa_scheme_value_free(&pair[0]);
    summa_scheme_value_free(&pair[1]);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_quotient([[maybe_unused]] const SummaSchemeEnvironment env,
                                                      const SummaList                               args,
                                                      SummaSchemeValue*                             out) {
    return summa_scheme_int_div_impl("quotient", SUMMA_DIV_TRUNC_Q, args, out);
}

static SummaSchemeError summa_scheme_builtin_remainder([[maybe_unused]] const SummaSchemeEnvironment env,
                                                       const SummaList                               args,
                                                       SummaSchemeValue*                             out) {
    return summa_scheme_int_div_impl("remainder", SUMMA_DIV_TRUNC_R, args, out);
}

static SummaSchemeError summa_scheme_builtin_modulo([[maybe_unused]] const SummaSchemeEnvironment env,
                                                    const SummaList                               args,
                                                    SummaSchemeValue*                             out) {
    return summa_scheme_int_div_impl("modulo", SUMMA_DIV_FLOOR_R, args, out);
}

static SummaSchemeError summa_scheme_builtin_floor_quotient([[maybe_unused]] const SummaSchemeEnvironment env,
                                                            const SummaList                               args,
                                                            SummaSchemeValue*                             out) {
    return summa_scheme_int_div_impl("floor-quotient", SUMMA_DIV_FLOOR_Q, args, out);
}

static SummaSchemeError summa_scheme_builtin_floor_remainder([[maybe_unused]] const SummaSchemeEnvironment env,
                                                             const SummaList                               args,
                                                             SummaSchemeValue*                             out) {
    return summa_scheme_int_div_impl("floor-remainder", SUMMA_DIV_FLOOR_R, args, out);
}

static SummaSchemeError summa_scheme_builtin_truncate_quotient([[maybe_unused]] const SummaSchemeEnvironment env,
                                                               const SummaList                               args,
                                                               SummaSchemeValue*                             out) {
    return summa_scheme_int_div_impl("truncate-quotient", SUMMA_DIV_TRUNC_Q, args, out);
}

static SummaSchemeError summa_scheme_builtin_truncate_remainder([[maybe_unused]] const SummaSchemeEnvironment env,
                                                                const SummaList                               args,
                                                                SummaSchemeValue*                             out) {
    return summa_scheme_int_div_impl("truncate-remainder", SUMMA_DIV_TRUNC_R, args, out);
}

static SummaSchemeError summa_scheme_builtin_is_zero([[maybe_unused]] const SummaSchemeEnvironment env,
                                                     const SummaList                               args,
                                                     SummaSchemeValue*                             out) {
    SummaSchemeError err = summa_scheme_require_arity("zero?", args, 1);
    if (err.had) {
        return err;
    }
    err = summa_scheme_require_numbers("zero?", args);
    if (err.had) {
        return err;
    }
    const SummaSchemeValue* v = &args->value[0];
    if (v->type == SummaSchemeIntegerType) {
        *out = summa_make_scheme_boolean(v->value.integer.value == 0);
        return summa_success();
    }
    if (v->type == SummaSchemeBigIntType) {
        *out = summa_make_scheme_boolean(summa_bigint_is_zero(&v->value.bigint.value->value));
        return summa_success();
    }
    if (v->type == SummaSchemeRationalType) {
        *out = summa_make_scheme_boolean(summa_bigint_is_zero(&v->value.rational.value->num));
        return summa_success();
    }
    if (v->type == SummaSchemeFloatingType) {
        *out = summa_make_scheme_boolean(v->value.floating.value == 0.0);
        return summa_success();
    }
    const SummaSchemeComplexData c = v->value.complex_value.value;
    *out = summa_make_scheme_boolean(summa_scheme_real_is_zero(&c->real) && summa_scheme_real_is_zero(&c->imag));
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_not([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity("not", args, 1);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_boolean(!summa_scheme_truthy(&args->value[0]));
    return summa_success();
}

static SummaSchemeError summa_scheme_slice_range(
    const char* name, const SummaList args, size_t start_idx, size_t len, size_t* out_start, size_t* out_end) {
    int64_t start = 0;
    int64_t end   = (int64_t)len;
    if (args->length > start_idx) {
        const SummaSchemeError err = summa_scheme_require_type(name, args, start_idx, SummaSchemeIntegerType);
        if (err.had) {
            return err;
        }
        start = args->value[start_idx].value.integer.value;
    }
    if (args->length > start_idx + 1u) {
        const SummaSchemeError err = summa_scheme_require_type(name, args, start_idx + 1u, SummaSchemeIntegerType);
        if (err.had) {
            return err;
        }
        end = args->value[start_idx + 1u].value.integer.value;
    }
    if (start < 0 || end < start || (size_t)end > len) {
        snprintf(ERROR_MESSAGE,
                 ERROR_MESSAGE_LENGTH,
                 "%s - invalid range [%" PRId64 ", %" PRId64 ") for length %zu",
                 name,
                 start,
                 end,
                 len);
        return summa_make_error(ERROR_MESSAGE);
    }
    *out_start = (size_t)start;
    *out_end   = (size_t)end;
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_string_length([[maybe_unused]] const SummaSchemeEnvironment env,
                                                           const SummaList                               args,
                                                           SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity_of_type("string-length", args, 1, SummaSchemeStringType);
    if (err.had) {
        return err;
    }
    const SummaString s = args->value[0].value.string.value;
    *out                = summa_make_scheme_integer((int64_t)summa_scheme_utf8_len(s->value, s->length));
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_string_ref([[maybe_unused]] const SummaSchemeEnvironment env,
                                                        const SummaList                               args,
                                                        SummaSchemeValue*                             out) {
    SummaSchemeError err = summa_scheme_require_arity("string-ref", args, 2);
    if (!err.had) {
        err = summa_scheme_require_type("string-ref", args, 0, SummaSchemeStringType);
    }
    if (!err.had) {
        err = summa_scheme_require_type("string-ref", args, 1, SummaSchemeIntegerType);
    }
    if (err.had) {
        return err;
    }

    const SummaString str    = args->value[0].value.string.value;
    const size_t      cp_len = summa_scheme_utf8_len(str->value, str->length);
    const int64_t     index  = args->value[1].value.integer.value;
    if (index < 0 || (size_t)index >= cp_len) {
        snprintf(ERROR_MESSAGE,
                 ERROR_MESSAGE_LENGTH,
                 "string-ref - index %" PRId64 " is out of range for a string of length %zu",
                 index,
                 cp_len);
        return summa_make_error(ERROR_MESSAGE);
    }
    const size_t off = summa_scheme_utf8_offset(str->value, str->length, (size_t)index);
    uint32_t     cp  = 0;
    summa_scheme_utf8_decode_one(str->value + off, str->length - off, &cp);
    *out = summa_make_scheme_character(cp);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_char_to_integer([[maybe_unused]] const SummaSchemeEnvironment env,
                                                             const SummaList                               args,
                                                             SummaSchemeValue*                             out) {
    const SummaSchemeError err =
        summa_scheme_require_arity_of_type("char->integer", args, 1, SummaSchemeCharacterType);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_integer((int64_t)args->value[0].value.character.value);
    return summa_success();
}

static SummaSchemeError summa_scheme_require_nonempty_pair(const char* name, const SummaList args) {
    const SummaSchemeError err = summa_scheme_require_arity(name, args, 1);
    if (err.had) {
        return err;
    }
    if (args->value[0].type == SummaSchemeNullType) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - expects a non-empty list", name);
        return summa_make_error(ERROR_MESSAGE);
    }
    if (args->value[0].type != SummaSchemePairType || !args->value[0].value.pair) {
        snprintf(ERROR_MESSAGE,
                 ERROR_MESSAGE_LENGTH,
                 "%s - argument 1 must be pair, got %s",
                 name,
                 summa_scheme_type_name(args->value[0].type));
        return summa_make_error(ERROR_MESSAGE);
    }
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_cons([[maybe_unused]] const SummaSchemeEnvironment env,
                                                  const SummaList                               args,
                                                  SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity("cons", args, 2);
    if (err.had) {
        return err;
    }
    SummaSchemeValue head = {};
    SummaSchemeValue tail = {};
    summa_scheme_value_copy(&head, &args->value[0]);
    summa_scheme_value_copy(&tail, &args->value[1]);
    *out = summa_scheme_pair_make(head, tail);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_car([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_nonempty_pair("car", args);
    if (err.had) {
        return err;
    }
    return summa_scheme_value_copy(out, &args->value[0].value.pair->car);
}

static SummaSchemeError summa_scheme_builtin_cdr([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_nonempty_pair("cdr", args);
    if (err.had) {
        return err;
    }
    return summa_scheme_value_copy(out, &args->value[0].value.pair->cdr);
}

static SummaSchemeError summa_scheme_builtin_set_car([[maybe_unused]] const SummaSchemeEnvironment env,
                                                     const SummaList                               args,
                                                     SummaSchemeValue*                             out) {
    SummaSchemeError err = summa_scheme_require_arity("set-car!", args, 2);
    if (err.had) {
        return err;
    }
    err = summa_scheme_require_type("set-car!", args, 0, SummaSchemePairType);
    if (err.had) {
        return err;
    }
    SummaSchemeValue copy = {};
    summa_scheme_value_copy(&copy, &args->value[1]);
    summa_scheme_value_free(&args->value[0].value.pair->car);
    args->value[0].value.pair->car = copy;
    *out                           = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_set_cdr([[maybe_unused]] const SummaSchemeEnvironment env,
                                                     const SummaList                               args,
                                                     SummaSchemeValue*                             out) {
    SummaSchemeError err = summa_scheme_require_arity("set-cdr!", args, 2);
    if (err.had) {
        return err;
    }
    err = summa_scheme_require_type("set-cdr!", args, 0, SummaSchemePairType);
    if (err.had) {
        return err;
    }
    SummaSchemeValue copy = {};
    summa_scheme_value_copy(&copy, &args->value[1]);
    summa_scheme_value_free(&args->value[0].value.pair->cdr);
    args->value[0].value.pair->cdr = copy;
    *out                           = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_list([[maybe_unused]] const SummaSchemeEnvironment env,
                                                  const SummaList                               args,
                                                  SummaSchemeValue*                             out) {
    SummaSchemeValue acc = summa_make_scheme_null();
    for (size_t i = args->length; i > 0; i--) {
        SummaSchemeValue el = {};
        summa_scheme_value_copy(&el, &args->value[i - 1]);
        acc = summa_scheme_pair_make(el, acc);
    }
    *out = acc;
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_make_list([[maybe_unused]] const SummaSchemeEnvironment env,
                                                       const SummaList                               args,
                                                       SummaSchemeValue*                             out) {
    if (args->length < 1 || args->length > 2) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "make-list - expects 1 or 2 argument(s), got %zu", args->length);
        return summa_make_error(ERROR_MESSAGE);
    }
    const SummaSchemeError err = summa_scheme_require_type("make-list", args, 0, SummaSchemeIntegerType);
    if (err.had) {
        return err;
    }
    const int64_t k = args->value[0].value.integer.value;
    if (k < 0) {
        return summa_make_error("make-list - length must be non-negative");
    }
    const SummaSchemeValue fill = (args->length == 2) ? args->value[1] : summa_scheme_unspecified();
    SummaSchemeValue       acc  = summa_make_scheme_null();
    for (int64_t i = 0; i < k; i++) {
        SummaSchemeValue el = {};
        summa_scheme_value_copy(&el, &fill);
        acc = summa_scheme_pair_make(el, acc);
    }
    *out = acc;
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_is_null([[maybe_unused]] const SummaSchemeEnvironment env,
                                                     const SummaList                               args,
                                                     SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity("null?", args, 1);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_boolean(args->value[0].type == SummaSchemeNullType);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_is_pair([[maybe_unused]] const SummaSchemeEnvironment env,
                                                     const SummaList                               args,
                                                     SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity("pair?", args, 1);
    if (err.had) {
        return err;
    }
    *out =
        summa_make_scheme_boolean(args->value[0].type == SummaSchemePairType && args->value[0].value.pair != nullptr);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_is_list([[maybe_unused]] const SummaSchemeEnvironment env,
                                                     const SummaList                               args,
                                                     SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity("list?", args, 1);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_boolean(summa_scheme_is_proper_list(&args->value[0], nullptr));
    return summa_success();
}

static SummaSchemeError
summa_scheme_builtin_cxr_impl(const char* name, const char* ops, const SummaList args, SummaSchemeValue* out) {
    const SummaSchemeError err = summa_scheme_require_arity(name, args, 1);
    if (err.had) {
        return err;
    }
    const SummaSchemeValue* cur = &args->value[0];
    const size_t            n   = strlen(ops);
    for (size_t i = n; i > 0; i--) {
        if (cur->type != SummaSchemePairType || !cur->value.pair) {
            snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - expected pair along path", name);
            return summa_make_error(ERROR_MESSAGE);
        }
        cur = (ops[i - 1] == 'a') ? &cur->value.pair->car : &cur->value.pair->cdr;
    }
    return summa_scheme_value_copy(out, cur);
}

#define SUMMA_DEFINE_CXR(fn_name, ops_str)                                                                \
    static SummaSchemeError summa_scheme_builtin_##fn_name(                                               \
        [[maybe_unused]] const SummaSchemeEnvironment env, const SummaList args, SummaSchemeValue* out) { \
        return summa_scheme_builtin_cxr_impl(#fn_name, ops_str, args, out);                               \
    }

SUMMA_DEFINE_CXR(caar, "aa")
SUMMA_DEFINE_CXR(cadr, "ad")
SUMMA_DEFINE_CXR(cdar, "da")
SUMMA_DEFINE_CXR(cddr, "dd")
SUMMA_DEFINE_CXR(caaar, "aaa")
SUMMA_DEFINE_CXR(caadr, "aad")
SUMMA_DEFINE_CXR(cadar, "ada")
SUMMA_DEFINE_CXR(caddr, "add")
SUMMA_DEFINE_CXR(cdaar, "daa")
SUMMA_DEFINE_CXR(cdadr, "dad")
SUMMA_DEFINE_CXR(cddar, "dda")
SUMMA_DEFINE_CXR(cdddr, "ddd")
SUMMA_DEFINE_CXR(caaaar, "aaaa")
SUMMA_DEFINE_CXR(caaadr, "aaad")
SUMMA_DEFINE_CXR(caadar, "aada")
SUMMA_DEFINE_CXR(caaddr, "aadd")
SUMMA_DEFINE_CXR(cadaar, "adaa")
SUMMA_DEFINE_CXR(cadadr, "adad")
SUMMA_DEFINE_CXR(caddar, "adda")
SUMMA_DEFINE_CXR(cadddr, "addd")
SUMMA_DEFINE_CXR(cdaaar, "daaa")
SUMMA_DEFINE_CXR(cdaadr, "daad")
SUMMA_DEFINE_CXR(cdadar, "dada")
SUMMA_DEFINE_CXR(cdaddr, "dadd")
SUMMA_DEFINE_CXR(cddaar, "ddaa")
SUMMA_DEFINE_CXR(cddadr, "ddad")
SUMMA_DEFINE_CXR(cdddar, "ddda")
SUMMA_DEFINE_CXR(cddddr, "dddd")

static SummaSchemeError summa_scheme_builtin_is_type(const char*          name,
                                                     const SummaList      args,
                                                     SummaSchemeValueType expected,
                                                     SummaSchemeValue*    out) {
    const SummaSchemeError err = summa_scheme_require_arity(name, args, 1);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_boolean(args->value[0].type == expected);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_is_boolean([[maybe_unused]] const SummaSchemeEnvironment env,
                                                        const SummaList                               args,
                                                        SummaSchemeValue*                             out) {
    return summa_scheme_builtin_is_type("boolean?", args, SummaSchemeBooleanType, out);
}

static SummaSchemeError summa_scheme_builtin_is_char([[maybe_unused]] const SummaSchemeEnvironment env,
                                                     const SummaList                               args,
                                                     SummaSchemeValue*                             out) {
    return summa_scheme_builtin_is_type("char?", args, SummaSchemeCharacterType, out);
}

static SummaSchemeError summa_scheme_builtin_is_integer([[maybe_unused]] const SummaSchemeEnvironment env,
                                                        const SummaList                               args,
                                                        SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity("integer?", args, 1);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_boolean(summa_scheme_is_integer_number(&args->value[0]));
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_is_rational([[maybe_unused]] const SummaSchemeEnvironment env,
                                                         const SummaList                               args,
                                                         SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity("rational?", args, 1);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_boolean(summa_scheme_is_rational_number(&args->value[0]));
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_is_exact([[maybe_unused]] const SummaSchemeEnvironment env,
                                                      const SummaList                               args,
                                                      SummaSchemeValue*                             out) {
    SummaSchemeError err = summa_scheme_require_arity("exact?", args, 1);
    if (!err.had) {
        err = summa_scheme_require_numbers("exact?", args);
    }
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_boolean(summa_scheme_is_exact_number(&args->value[0]));
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_is_inexact([[maybe_unused]] const SummaSchemeEnvironment env,
                                                        const SummaList                               args,
                                                        SummaSchemeValue*                             out) {
    SummaSchemeError err = summa_scheme_require_arity("inexact?", args, 1);
    if (!err.had) {
        err = summa_scheme_require_numbers("inexact?", args);
    }
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_boolean(!summa_scheme_is_exact_number(&args->value[0]));
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_is_exact_integer([[maybe_unused]] const SummaSchemeEnvironment env,
                                                              const SummaList                               args,
                                                              SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity("exact-integer?", args, 1);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_boolean(args->value[0].type == SummaSchemeIntegerType ||
                                     args->value[0].type == SummaSchemeBigIntType);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_is_bytevector([[maybe_unused]] const SummaSchemeEnvironment env,
                                                           const SummaList                               args,
                                                           SummaSchemeValue*                             out) {
    return summa_scheme_builtin_is_type("bytevector?", args, SummaSchemeBytevectorType, out);
}

static SummaSchemeError summa_scheme_builtin_is_string([[maybe_unused]] const SummaSchemeEnvironment env,
                                                       const SummaList                               args,
                                                       SummaSchemeValue*                             out) {
    return summa_scheme_builtin_is_type("string?", args, SummaSchemeStringType, out);
}

static SummaSchemeError summa_scheme_builtin_is_symbol([[maybe_unused]] const SummaSchemeEnvironment env,
                                                       const SummaList                               args,
                                                       SummaSchemeValue*                             out) {
    return summa_scheme_builtin_is_type("symbol?", args, SummaSchemeSymbolType, out);
}

static SummaSchemeError summa_scheme_builtin_is_vector([[maybe_unused]] const SummaSchemeEnvironment env,
                                                       const SummaList                               args,
                                                       SummaSchemeValue*                             out) {
    return summa_scheme_builtin_is_type("vector?", args, SummaSchemeVectorType, out);
}

static SummaSchemeError
summa_scheme_builtin_is_number_impl(const char* name, const SummaList args, SummaSchemeValue* out) {
    const SummaSchemeError err = summa_scheme_require_arity(name, args, 1);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_boolean(summa_scheme_is_number(&args->value[0]));
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_is_number([[maybe_unused]] const SummaSchemeEnvironment env,
                                                       const SummaList                               args,
                                                       SummaSchemeValue*                             out) {
    return summa_scheme_builtin_is_number_impl("number?", args, out);
}

static SummaSchemeError summa_scheme_builtin_is_real([[maybe_unused]] const SummaSchemeEnvironment env,
                                                     const SummaList                               args,
                                                     SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity("real?", args, 1);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_boolean(summa_scheme_is_real_number(&args->value[0]));
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_is_complex([[maybe_unused]] const SummaSchemeEnvironment env,
                                                        const SummaList                               args,
                                                        SummaSchemeValue*                             out) {
    return summa_scheme_builtin_is_number_impl("complex?", args, out);
}

static bool summa_scheme_value_eq(const SummaSchemeValue* left, const SummaSchemeValue* right) {
    if (left == right) {
        return true;
    }
    if (!left || !right || left->type != right->type) {
        return false;
    }
    switch (left->type) {
    case SummaSchemeBooleanType:
        return left->value.boolean.value == right->value.boolean.value;
    case SummaSchemeBytevectorType:
        return left->value.bytevector.value == right->value.bytevector.value;
    case SummaSchemeCharacterType:
        return left->value.character.value == right->value.character.value;
    case SummaSchemeBigIntType: {
        const SummaSchemeBigIntData lb = left->value.bigint.value;
        const SummaSchemeBigIntData rb = right->value.bigint.value;
        return lb == rb || (lb && rb && summa_bigint_cmp(&lb->value, &rb->value) == 0);
    }
    case SummaSchemeComplexType: {
        const SummaSchemeComplexData lc = left->value.complex_value.value;
        const SummaSchemeComplexData rc = right->value.complex_value.value;
        return lc == rc || (lc && rc && summa_scheme_real_eqv(&lc->real, &rc->real) &&
                            summa_scheme_real_eqv(&lc->imag, &rc->imag));
    }
    case SummaSchemeIntegerType:
        return left->value.integer.value == right->value.integer.value;
    case SummaSchemeRationalType: {
        const SummaSchemeRationalData lr = left->value.rational.value;
        const SummaSchemeRationalData rr = right->value.rational.value;
        return lr == rr ||
               (lr && rr && summa_bigint_cmp(&lr->num, &rr->num) == 0 && summa_bigint_cmp(&lr->den, &rr->den) == 0);
    }
    case SummaSchemeFloatingType:
        return summa_scheme_double_eqv(left->value.floating.value, right->value.floating.value);
    case SummaSchemeNullType:
    case SummaSchemeUnspecifiedType:
        return true;
    case SummaSchemePairType:
        return left->value.pair == right->value.pair;
    case SummaSchemeSymbolType:
        return left->value.symbol.value == right->value.symbol.value;
    case SummaSchemeSynIdType:
        return left->value.syn_id == right->value.syn_id;
    case SummaSchemeStringType:
        return left->value.string.value == right->value.string.value;
    case SummaSchemeVectorType:
        return left->value.vector.value == right->value.vector.value;
    case SummaSchemeProcedureType: {
        const SummaSchemeProcedure* lp = &left->value.procedure;
        const SummaSchemeProcedure* rp = &right->value.procedure;
        if (lp->proc_id != 0 || rp->proc_id != 0) {
            return lp->proc_id == rp->proc_id;
        }
        return lp->closure == rp->closure && lp->name == rp->name && lp->native == rp->native &&
               lp->native_userdata == rp->native_userdata && lp->body == rp->body;
    }
    case SummaSchemeSyntaxType:
        return left->value.syntax.form_id == right->value.syntax.form_id &&
               left->value.syntax.name == right->value.syntax.name &&
               left->value.syntax.def_env == right->value.syntax.def_env &&
               left->value.syntax.literals == right->value.syntax.literals &&
               left->value.syntax.patterns == right->value.syntax.patterns &&
               left->value.syntax.templates == right->value.syntax.templates;
    case SummaSchemeContinuationType:
        return left->value.continuation == right->value.continuation;
    case SummaSchemeEnvType:
        return left->value.env_spec == right->value.env_spec;
    case SummaSchemeEofType:
        return true;
    case SummaSchemeErrorObjType:
        return left->value.error_obj == right->value.error_obj;
    case SummaSchemeParameterType:
        return left->value.parameter == right->value.parameter;
    case SummaSchemePortType:
        return left->value.port == right->value.port;
    case SummaSchemePromiseType:
        return left->value.promise == right->value.promise;
    case SummaSchemeRecordDescType:
        return left->value.record_desc == right->value.record_desc;
    case SummaSchemeRecordType:
        return left->value.record == right->value.record;
    case SummaSchemeValuesType:
        return left->value.values_list == right->value.values_list;
    }
    return false;
}

static SummaSchemeError summa_scheme_builtin_eq_impl(const char* name, const SummaList args, SummaSchemeValue* out) {
    const SummaSchemeError err = summa_scheme_require_arity(name, args, 2);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_boolean(summa_scheme_value_eq(&args->value[0], &args->value[1]));
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_eq([[maybe_unused]] const SummaSchemeEnvironment env,
                                                const SummaList                               args,
                                                SummaSchemeValue*                             out) {
    return summa_scheme_builtin_eq_impl("eq?", args, out);
}

static SummaSchemeError summa_scheme_builtin_eqv([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 SummaSchemeValue*                             out) {
    return summa_scheme_builtin_eq_impl("eqv?", args, out);
}

static SummaSchemeError summa_scheme_builtin_equal([[maybe_unused]] const SummaSchemeEnvironment env,
                                                   const SummaList                               args,
                                                   SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity("equal?", args, 2);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_boolean(summa_scheme_value_equals(&args->value[0], &args->value[1]));
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_divide([[maybe_unused]] const SummaSchemeEnvironment env,
                                                    const SummaList                               args,
                                                    SummaSchemeValue*                             out) {
    SummaSchemeError err = summa_scheme_require_min_arity("/", args, 1);
    if (err.had) {
        return err;
    }
    err = summa_scheme_require_numbers("/", args);
    if (err.had) {
        return err;
    }

    if (!summa_scheme_args_have_complex(args)) {
        if (args->length == 1) {
            SummaSchemeReal one = {}, arg = {}, acc = {};
            summa_scheme_real_init_i64(&one, 1);
            summa_scheme_real_init_from_value(&arg, &args->value[0]);
            err = summa_scheme_real_div("/", &one, &arg, &acc);
            summa_scheme_real_dispose(&one);
            summa_scheme_real_dispose(&arg);
            if (err.had) {
                summa_scheme_real_dispose(&acc);
                return err;
            }
            *out = summa_scheme_value_from_real_move(&acc);
            return summa_success();
        }
        SummaSchemeReal acc = {};
        summa_scheme_real_init_from_value(&acc, &args->value[0]);
        for (size_t i = 1; i < args->length; i++) {
            SummaSchemeReal rhs = {};
            summa_scheme_real_init_from_value(&rhs, &args->value[i]);
            err = summa_scheme_real_div("/", &acc, &rhs, &acc);
            summa_scheme_real_dispose(&rhs);
            if (err.had) {
                summa_scheme_real_dispose(&acc);
                return err;
            }
        }
        *out = summa_scheme_value_from_real_move(&acc);
        return summa_success();
    }

    if (args->length == 1) {
        SummaSchemeReal one = {}, zero = {}, br = {}, bi = {}, re = {}, im = {};
        summa_scheme_real_init_i64(&one, 1);
        summa_scheme_real_init_i64(&zero, 0);
        summa_scheme_value_to_complex(&args->value[0], &br, &bi);
        err = summa_scheme_complex_div("/", &one, &zero, &br, &bi, &re, &im);
        summa_scheme_real_dispose(&one);
        summa_scheme_real_dispose(&zero);
        summa_scheme_real_dispose(&br);
        summa_scheme_real_dispose(&bi);
        if (err.had) {
            summa_scheme_real_dispose(&re);
            summa_scheme_real_dispose(&im);
            return err;
        }
        *out = summa_scheme_make_complex_parts_move(&re, &im);
        return summa_success();
    }

    SummaSchemeReal re = {}, im = {};
    summa_scheme_value_to_complex(&args->value[0], &re, &im);
    for (size_t i = 1; i < args->length; i++) {
        SummaSchemeReal br = {}, bi = {};
        summa_scheme_value_to_complex(&args->value[i], &br, &bi);
        err = summa_scheme_complex_div("/", &re, &im, &br, &bi, &re, &im);
        summa_scheme_real_dispose(&br);
        summa_scheme_real_dispose(&bi);
        if (err.had) {
            summa_scheme_real_dispose(&re);
            summa_scheme_real_dispose(&im);
            return err;
        }
    }
    *out = summa_scheme_make_complex_parts_move(&re, &im);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_is_finite([[maybe_unused]] const SummaSchemeEnvironment env,
                                                       const SummaList                               args,
                                                       SummaSchemeValue*                             out) {
    SummaSchemeError err = summa_scheme_require_arity("finite?", args, 1);
    if (!err.had) {
        err = summa_scheme_require_numbers("finite?", args);
    }
    if (err.had) {
        return err;
    }
    const SummaSchemeValue* v = &args->value[0];
    if (v->type == SummaSchemeFloatingType) {
        *out = summa_make_scheme_boolean(isfinite(v->value.floating.value) != 0);
        return summa_success();
    }
    if (v->type == SummaSchemeComplexType) {
        const SummaSchemeComplexData c    = v->value.complex_value.value;
        const bool                   rfin = c->real.is_exact || isfinite(c->real.inexact) != 0;
        const bool                   ifin = c->imag.is_exact || isfinite(c->imag.inexact) != 0;
        *out                              = summa_make_scheme_boolean(rfin && ifin);
        return summa_success();
    }
    *out = summa_make_scheme_boolean(true);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_is_infinite([[maybe_unused]] const SummaSchemeEnvironment env,
                                                         const SummaList                               args,
                                                         SummaSchemeValue*                             out) {
    SummaSchemeError err = summa_scheme_require_arity("infinite?", args, 1);
    if (!err.had) {
        err = summa_scheme_require_numbers("infinite?", args);
    }
    if (err.had) {
        return err;
    }
    const SummaSchemeValue* v = &args->value[0];
    if (v->type == SummaSchemeFloatingType) {
        *out = summa_make_scheme_boolean(isinf(v->value.floating.value) != 0);
        return summa_success();
    }
    if (v->type == SummaSchemeComplexType) {
        const SummaSchemeComplexData c    = v->value.complex_value.value;
        const bool                   rinf = !c->real.is_exact && isinf(c->real.inexact) != 0;
        const bool                   iinf = !c->imag.is_exact && isinf(c->imag.inexact) != 0;
        *out                              = summa_make_scheme_boolean(rinf || iinf);
        return summa_success();
    }
    *out = summa_make_scheme_boolean(false);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_is_nan([[maybe_unused]] const SummaSchemeEnvironment env,
                                                    const SummaList                               args,
                                                    SummaSchemeValue*                             out) {
    SummaSchemeError err = summa_scheme_require_arity("nan?", args, 1);
    if (!err.had) {
        err = summa_scheme_require_numbers("nan?", args);
    }
    if (err.had) {
        return err;
    }
    const SummaSchemeValue* v = &args->value[0];
    if (v->type == SummaSchemeFloatingType) {
        *out = summa_make_scheme_boolean(isnan(v->value.floating.value) != 0);
        return summa_success();
    }
    if (v->type == SummaSchemeComplexType) {
        const SummaSchemeComplexData c    = v->value.complex_value.value;
        const bool                   rnan = !c->real.is_exact && isnan(c->real.inexact) != 0;
        const bool                   inan = !c->imag.is_exact && isnan(c->imag.inexact) != 0;
        *out                              = summa_make_scheme_boolean(rnan || inan);
        return summa_success();
    }
    *out = summa_make_scheme_boolean(false);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_is_positive([[maybe_unused]] const SummaSchemeEnvironment env,
                                                         const SummaList                               args,
                                                         SummaSchemeValue*                             out) {
    SummaSchemeError err = summa_scheme_require_arity("positive?", args, 1);
    if (!err.had) {
        err = summa_scheme_require_reals("positive?", args);
    }
    if (err.had) {
        return err;
    }
    const SummaSchemeValue* v = &args->value[0];
    if (v->type == SummaSchemeIntegerType) {
        *out = summa_make_scheme_boolean(v->value.integer.value > 0);
    } else if (v->type == SummaSchemeBigIntType) {
        *out = summa_make_scheme_boolean(summa_bigint_is_positive(&v->value.bigint.value->value));
    } else if (v->type == SummaSchemeRationalType) {
        *out = summa_make_scheme_boolean(summa_bigint_is_positive(&v->value.rational.value->num));
    } else {
        const double d = v->value.floating.value;
        *out           = summa_make_scheme_boolean(!isnan(d) && d > 0.0);
    }
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_is_negative([[maybe_unused]] const SummaSchemeEnvironment env,
                                                         const SummaList                               args,
                                                         SummaSchemeValue*                             out) {
    SummaSchemeError err = summa_scheme_require_arity("negative?", args, 1);
    if (!err.had) {
        err = summa_scheme_require_reals("negative?", args);
    }
    if (err.had) {
        return err;
    }
    const SummaSchemeValue* v = &args->value[0];
    if (v->type == SummaSchemeIntegerType) {
        *out = summa_make_scheme_boolean(v->value.integer.value < 0);
    } else if (v->type == SummaSchemeBigIntType) {
        *out = summa_make_scheme_boolean(summa_bigint_is_negative(&v->value.bigint.value->value));
    } else if (v->type == SummaSchemeRationalType) {
        *out = summa_make_scheme_boolean(summa_bigint_is_negative(&v->value.rational.value->num));
    } else {
        const double d = v->value.floating.value;
        *out           = summa_make_scheme_boolean(!isnan(d) && d < 0.0);
    }
    return summa_success();
}

static SummaSchemeError
summa_scheme_builtin_is_odd_even(const char* name, bool want_odd, const SummaList args, SummaSchemeValue* out) {
    const SummaSchemeError err = summa_scheme_require_arity(name, args, 1);
    if (err.had) {
        return err;
    }
    const SummaSchemeValue* v      = &args->value[0];
    bool                    is_odd = false;
    if (v->type == SummaSchemeIntegerType) {
        is_odd = ((v->value.integer.value & 1) != 0);
    } else if (v->type == SummaSchemeBigIntType) {
        is_odd = summa_bigint_is_odd(&v->value.bigint.value->value);
    } else if (v->type == SummaSchemeFloatingType && isfinite(v->value.floating.value) &&
               trunc(v->value.floating.value) == v->value.floating.value) {
        is_odd = (fmod(fabs(v->value.floating.value), 2.0) == 1.0);
    } else {
        snprintf(ERROR_MESSAGE,
                 ERROR_MESSAGE_LENGTH,
                 "%s - argument 1 must be integer, got %s",
                 name,
                 summa_scheme_type_name(v->type));
        return summa_make_error(ERROR_MESSAGE);
    }
    *out = summa_make_scheme_boolean(want_odd ? is_odd : !is_odd);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_is_odd([[maybe_unused]] const SummaSchemeEnvironment env,
                                                    const SummaList                               args,
                                                    SummaSchemeValue*                             out) {
    return summa_scheme_builtin_is_odd_even("odd?", true, args, out);
}

static SummaSchemeError summa_scheme_builtin_is_even([[maybe_unused]] const SummaSchemeEnvironment env,
                                                     const SummaList                               args,
                                                     SummaSchemeValue*                             out) {
    return summa_scheme_builtin_is_odd_even("even?", false, args, out);
}

static SummaSchemeError summa_scheme_builtin_abs([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 SummaSchemeValue*                             out) {
    SummaSchemeError err = summa_scheme_require_arity("abs", args, 1);
    if (!err.had) {
        err = summa_scheme_require_reals("abs", args);
    }
    if (err.had) {
        return err;
    }
    const SummaSchemeValue* v = &args->value[0];
    if (v->type == SummaSchemeIntegerType) {
        const int64_t iv = v->value.integer.value;
        if (iv == INT64_MIN) {
            SummaBigInt_t mag = {};
            summa_bigint_init_u64(&mag, (uint64_t)INT64_MAX + 1ULL);
            *out = summa_scheme_make_integer_move(&mag);
        } else {
            *out = summa_make_scheme_integer(iv < 0 ? -iv : iv);
        }
        return summa_success();
    }
    if (v->type == SummaSchemeFloatingType) {
        *out = summa_make_scheme_floating(fabs(v->value.floating.value));
        return summa_success();
    }
    if (v->type == SummaSchemeBigIntType) {
        if (!summa_bigint_is_negative(&v->value.bigint.value->value)) {
            return summa_scheme_value_copy(out, v);
        }
        SummaBigInt_t copy = {};
        if (!summa_bigint_init_copy(&copy, &v->value.bigint.value->value)) {
            return summa_make_error("out of memory");
        }
        copy.negative = false;
        *out          = summa_scheme_make_integer_move(&copy);
        return summa_success();
    }
    const SummaSchemeRationalData rat = v->value.rational.value;
    if (!summa_bigint_is_negative(&rat->num)) {
        return summa_scheme_value_copy(out, v);
    }
    SummaBigInt_t n = {}, d = {};
    if (!summa_bigint_init_copy(&n, &rat->num) || !summa_bigint_init_copy(&d, &rat->den)) {
        summa_bigint_dispose(&n);
        summa_bigint_dispose(&d);
        return summa_make_error("out of memory");
    }
    n.negative = false;
    *out       = summa_scheme_make_rational_move(&n, &d);
    return summa_success();
}

static SummaSchemeError
summa_scheme_minmax_impl(const char* name, bool take_max, const SummaList args, SummaSchemeValue* out) {
    SummaSchemeError err = summa_scheme_require_min_arity(name, args, 1);
    if (!err.had) {
        err = summa_scheme_require_reals(name, args);
    }
    if (err.had) {
        return err;
    }
    if (args->value[0].type == SummaSchemeIntegerType) {
        bool    all_i64 = true;
        int64_t best_i  = args->value[0].value.integer.value;
        for (size_t i = 1; i < args->length; i++) {
            if (args->value[i].type != SummaSchemeIntegerType) {
                all_i64 = false;
                break;
            }
            const int64_t iv = args->value[i].value.integer.value;
            if ((take_max && iv > best_i) || (!take_max && iv < best_i)) {
                best_i = iv;
            }
        }
        if (all_i64) {
            *out = summa_make_scheme_integer(best_i);
            return summa_success();
        }
    }

    bool            any_inexact = (args->value[0].type == SummaSchemeFloatingType);
    SummaSchemeReal best        = {};
    summa_scheme_real_init_from_value(&best, &args->value[0]);
    if (!best.is_exact && isnan(best.inexact)) {
        *out = summa_make_scheme_floating(NAN);
        return summa_success();
    }
    for (size_t i = 1; i < args->length; i++) {
        SummaSchemeReal cand = {};
        summa_scheme_real_init_from_value(&cand, &args->value[i]);
        if (!cand.is_exact) {
            any_inexact = true;
            if (isnan(cand.inexact)) {
                summa_scheme_real_dispose(&cand);
                summa_scheme_real_dispose(&best);
                *out = summa_make_scheme_floating(NAN);
                return summa_success();
            }
        }
        const int c = summa_scheme_real_cmp(&cand, &best);
        if ((take_max && c > 0) || (!take_max && c < 0)) {
            summa_scheme_real_move(&best, &cand);
        } else {
            summa_scheme_real_dispose(&cand);
        }
    }
    if (any_inexact) {
        const double d = summa_scheme_real_to_double(&best);
        summa_scheme_real_dispose(&best);
        *out = summa_make_scheme_floating(d);
    } else {
        *out = summa_scheme_value_from_real_move(&best);
    }
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_max([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 SummaSchemeValue*                             out) {
    return summa_scheme_minmax_impl("max", true, args, out);
}

static SummaSchemeError summa_scheme_builtin_min([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 SummaSchemeValue*                             out) {
    return summa_scheme_minmax_impl("min", false, args, out);
}

static SummaSchemeError summa_scheme_builtin_gcd([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 SummaSchemeValue*                             out) {
    bool          all_exact = true;
    SummaBigInt_t acc       = {};
    summa_bigint_init_i64(&acc, 0);
    for (size_t i = 0; i < args->length; i++) {
        bool                   ex  = false;
        SummaBigInt_t          bi  = {};
        double                 dv  = 0.0;
        const SummaSchemeError err = summa_scheme_extract_int_operand("gcd", &args->value[i], i, &ex, &bi, &dv);
        if (err.had) {
            summa_bigint_dispose(&bi);
            summa_bigint_dispose(&acc);
            return err;
        }
        if (!ex) {
            all_exact         = false;
            SummaBigInt_t den = {};
            const bool    ok  = summa_bigint_from_double_exact(dv, &bi, &den);
            summa_bigint_dispose(&den);
            if (!ok) {
                summa_bigint_dispose(&bi);
                summa_bigint_dispose(&acc);
                return summa_make_error("gcd - result is not representable");
            }
        }
        bi.negative = false;
        if (!summa_bigint_gcd(&acc, &acc, &bi)) {
            summa_bigint_dispose(&bi);
            summa_bigint_dispose(&acc);
            return summa_make_error("out of memory");
        }
        summa_bigint_dispose(&bi);
    }
    if (all_exact) {
        *out = summa_scheme_make_integer_move(&acc);
    } else {
        const double d = summa_bigint_to_double(&acc);
        summa_bigint_dispose(&acc);
        *out = summa_make_scheme_floating(d);
    }
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_lcm([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 SummaSchemeValue*                             out) {
    bool          all_exact = true;
    SummaBigInt_t acc       = {};
    summa_bigint_init_i64(&acc, 1);
    for (size_t i = 0; i < args->length; i++) {
        bool                   ex  = false;
        SummaBigInt_t          bi  = {};
        double                 dv  = 0.0;
        const SummaSchemeError err = summa_scheme_extract_int_operand("lcm", &args->value[i], i, &ex, &bi, &dv);
        if (err.had) {
            summa_bigint_dispose(&bi);
            summa_bigint_dispose(&acc);
            return err;
        }
        if (!ex) {
            all_exact         = false;
            SummaBigInt_t den = {};
            const bool    ok  = summa_bigint_from_double_exact(dv, &bi, &den);
            summa_bigint_dispose(&den);
            if (!ok) {
                summa_bigint_dispose(&bi);
                summa_bigint_dispose(&acc);
                return summa_make_error("lcm - result is not representable");
            }
        }
        bi.negative = false;
        if (!summa_bigint_lcm(&acc, &acc, &bi)) {
            summa_bigint_dispose(&bi);
            summa_bigint_dispose(&acc);
            return summa_make_error("out of memory");
        }
        summa_bigint_dispose(&bi);
    }
    if (all_exact) {
        *out = summa_scheme_make_integer_move(&acc);
    } else {
        const double d = summa_bigint_to_double(&acc);
        summa_bigint_dispose(&acc);
        *out = summa_make_scheme_floating(d);
    }
    return summa_success();
}

static SummaSchemeError
summa_scheme_numerator_denominator_impl(const char* name, bool want_den, const SummaList args, SummaSchemeValue* out) {
    const SummaSchemeError err = summa_scheme_require_arity(name, args, 1);
    if (err.had) {
        return err;
    }
    if (!summa_scheme_is_rational_number(&args->value[0])) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - expects rational number", name);
        return summa_make_error(ERROR_MESSAGE);
    }
    const SummaSchemeValue* v = &args->value[0];
    if (v->type == SummaSchemeIntegerType) {
        *out = summa_make_scheme_integer(want_den ? 1 : v->value.integer.value);
        return summa_success();
    }
    if (v->type == SummaSchemeBigIntType) {
        if (want_den) {
            *out = summa_make_scheme_integer(1);
            return summa_success();
        }
        return summa_scheme_value_copy(out, v);
    }
    if (v->type == SummaSchemeRationalType) {
        const SummaSchemeRationalData rat  = v->value.rational.value;
        SummaBigInt_t                 copy = {};
        if (!summa_bigint_init_copy(&copy, want_den ? &rat->den : &rat->num)) {
            return summa_make_error("out of memory");
        }
        *out = summa_scheme_make_integer_move(&copy);
        return summa_success();
    }
    const double d = v->value.floating.value;
    if (d == 0.0) {
        *out = summa_make_scheme_floating(want_den ? 1.0 : d);
        return summa_success();
    }
    SummaBigInt_t n = {}, den_bi = {};
    if (!summa_bigint_from_double_exact(d, &n, &den_bi)) {
        summa_bigint_dispose(&n);
        summa_bigint_dispose(&den_bi);
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - floating number is outside representable range", name);
        return summa_make_error(ERROR_MESSAGE);
    }
    const double res = summa_bigint_to_double(want_den ? &den_bi : &n);
    summa_bigint_dispose(&n);
    summa_bigint_dispose(&den_bi);
    *out = summa_make_scheme_floating(res);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_numerator([[maybe_unused]] const SummaSchemeEnvironment env,
                                                       const SummaList                               args,
                                                       SummaSchemeValue*                             out) {
    return summa_scheme_numerator_denominator_impl("numerator", false, args, out);
}

static SummaSchemeError summa_scheme_builtin_denominator([[maybe_unused]] const SummaSchemeEnvironment env,
                                                         const SummaList                               args,
                                                         SummaSchemeValue*                             out) {
    return summa_scheme_numerator_denominator_impl("denominator", true, args, out);
}

typedef enum {
    SUMMA_ROUND_FLOOR,
    SUMMA_ROUND_CEILING,
    SUMMA_ROUND_TRUNCATE,
    SUMMA_ROUND_EVEN,
} SummaSchemeRoundMode;

static SummaSchemeError
summa_scheme_round_impl(const char* name, SummaSchemeRoundMode mode, const SummaList args, SummaSchemeValue* out) {
    SummaSchemeError err = summa_scheme_require_arity(name, args, 1);
    if (!err.had) {
        err = summa_scheme_require_reals(name, args);
    }
    if (err.had) {
        return err;
    }
    const SummaSchemeValue* v = &args->value[0];
    if (v->type == SummaSchemeIntegerType || v->type == SummaSchemeBigIntType) {
        return summa_scheme_value_copy(out, v);
    }
    if (v->type == SummaSchemeRationalType) {
        const SummaSchemeRationalData rat = v->value.rational.value;
        SummaBigInt_t                 q = {}, r = {};
        if (!summa_bigint_divmod(&q, &r, &rat->num, &rat->den)) {
            summa_bigint_dispose(&q);
            summa_bigint_dispose(&r);
            return summa_make_error("out of memory");
        }
        if (!summa_bigint_is_zero(&r)) {
            int64_t adj = 0;
            if (mode == SUMMA_ROUND_FLOOR && summa_bigint_is_negative(&rat->num)) {
                adj = -1;
            } else if (mode == SUMMA_ROUND_CEILING && summa_bigint_is_positive(&rat->num)) {
                adj = 1;
            } else if (mode == SUMMA_ROUND_EVEN) {
                SummaBigInt_t twice_r = {};
                if (!summa_bigint_shl(&twice_r, &r, 1u)) {
                    summa_bigint_dispose(&twice_r);
                    summa_bigint_dispose(&q);
                    summa_bigint_dispose(&r);
                    return summa_make_error("out of memory");
                }
                const int tie = summa_bigint_cmp_abs(&twice_r, &rat->den);
                summa_bigint_dispose(&twice_r);
                if (tie > 0 || (tie == 0 && summa_bigint_is_odd(&q))) {
                    adj = summa_bigint_is_negative(&rat->num) ? -1 : 1;
                }
            }
            if (adj != 0) {
                SummaBigInt_t one = {};
                summa_bigint_init_i64(&one, adj);
                const bool aok = summa_bigint_add(&q, &q, &one);
                summa_bigint_dispose(&one);
                if (!aok) {
                    summa_bigint_dispose(&q);
                    summa_bigint_dispose(&r);
                    return summa_make_error("out of memory");
                }
            }
        }
        summa_bigint_dispose(&r);
        *out = summa_scheme_make_integer_move(&q);
        return summa_success();
    }
    const double x = v->value.floating.value;
    if (!isfinite(x)) {
        *out = summa_make_scheme_floating(x);
        return summa_success();
    }
    double res = x;
    if (mode == SUMMA_ROUND_FLOOR) {
        res = floor(x);
    } else if (mode == SUMMA_ROUND_CEILING) {
        res = ceil(x);
    } else if (mode == SUMMA_ROUND_TRUNCATE) {
        res = trunc(x);
    } else {
        const double fl   = floor(x);
        const double diff = x - fl;
        if (diff > 0.5) {
            res = fl + 1.0;
        } else if (diff < 0.5) {
            res = fl;
        } else {
            res = (fmod(fabs(fl), 2.0) == 0.0) ? fl : (fl + 1.0);
        }
        if (x < 0.0 && res == 0.0) {
            res = -0.0;
        }
    }
    *out = summa_make_scheme_floating(res);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_floor([[maybe_unused]] const SummaSchemeEnvironment env,
                                                   const SummaList                               args,
                                                   SummaSchemeValue*                             out) {
    return summa_scheme_round_impl("floor", SUMMA_ROUND_FLOOR, args, out);
}

static SummaSchemeError summa_scheme_builtin_ceiling([[maybe_unused]] const SummaSchemeEnvironment env,
                                                     const SummaList                               args,
                                                     SummaSchemeValue*                             out) {
    return summa_scheme_round_impl("ceiling", SUMMA_ROUND_CEILING, args, out);
}

static SummaSchemeError summa_scheme_builtin_truncate([[maybe_unused]] const SummaSchemeEnvironment env,
                                                      const SummaList                               args,
                                                      SummaSchemeValue*                             out) {
    return summa_scheme_round_impl("truncate", SUMMA_ROUND_TRUNCATE, args, out);
}

static SummaSchemeError summa_scheme_builtin_round([[maybe_unused]] const SummaSchemeEnvironment env,
                                                   const SummaList                               args,
                                                   SummaSchemeValue*                             out) {
    return summa_scheme_round_impl("round", SUMMA_ROUND_EVEN, args, out);
}

static bool summa_scheme_simplest_between(const SummaBigInt_t* ln,
                                          const SummaBigInt_t* ld,
                                          const SummaBigInt_t* rn,
                                          const SummaBigInt_t* rd,
                                          SummaBigInt_t*       out_n,
                                          SummaBigInt_t*       out_d) {
    /* Stern-Brocot continued fraction step finds simplest p/q in [ln/ld, rn/rd]. */
    bool          ok = true;
    SummaBigInt_t p0 = {}, q0 = {}, p1 = {}, q1 = {};
    SummaBigInt_t an = {}, ad = {}, bn = {}, bd = {};
    SummaBigInt_t qa = {}, ra = {}, qb = {}, rb = {}, k = {}, one = {}, prod = {}, np = {}, nq = {};

    summa_bigint_init_i64(&p0, 0);
    summa_bigint_init_i64(&q0, 1);
    summa_bigint_init_i64(&p1, 1);
    summa_bigint_init_i64(&q1, 0);
    summa_bigint_init_i64(&one, 1);
    if (!summa_bigint_init_copy(&an, ln) || !summa_bigint_init_copy(&ad, ld) || !summa_bigint_init_copy(&bn, rn) ||
        !summa_bigint_init_copy(&bd, rd)) {
        ok = false;
    }

    while (ok) {
        if (!summa_bigint_divmod(&qa, &ra, &an, &ad) || !summa_bigint_divmod(&qb, &rb, &bn, &bd)) {
            ok = false;
            break;
        }
        const int cmp_q = summa_bigint_cmp(&qa, &qb);
        if (cmp_q != 0) {
            if (!summa_bigint_set_copy(&k, cmp_q < 0 ? &qa : &qb)) {
                ok = false;
                break;
            }
            if ((summa_bigint_cmp(&qa, &k) == 0 && summa_bigint_is_zero(&ra)) ||
                (summa_bigint_cmp(&qb, &k) == 0 && summa_bigint_is_zero(&rb))) {
                /* Endpoint itself */
            } else if (!summa_bigint_add(&k, &k, &one)) {
                ok = false;
                break;
            }
            if (!summa_bigint_mul(&prod, &k, &p1) || !summa_bigint_add(&np, &prod, &p0) ||
                !summa_bigint_mul(&prod, &k, &q1) || !summa_bigint_add(&nq, &prod, &q0)) {
                ok = false;
                break;
            }
            summa_bigint_move(out_n, &np);
            summa_bigint_move(out_d, &nq);
            break;
        }
        if (!summa_bigint_mul(&prod, &qa, &p1) || !summa_bigint_add(&np, &prod, &p0) ||
            !summa_bigint_mul(&prod, &qa, &q1) || !summa_bigint_add(&nq, &prod, &q0)) {
            ok = false;
            break;
        }
        summa_bigint_move(&p0, &p1);
        summa_bigint_move(&q0, &q1);
        summa_bigint_move(&p1, &np);
        summa_bigint_move(&q1, &nq);
        if (summa_bigint_is_zero(&ra) || summa_bigint_is_zero(&rb)) {
            summa_bigint_move(out_n, &p1);
            summa_bigint_move(out_d, &q1);
            break;
        }
        summa_bigint_move(&an, &ad);
        summa_bigint_move(&ad, &ra);
        summa_bigint_move(&bn, &bd);
        summa_bigint_move(&bd, &rb);
    }

    summa_bigint_dispose(&p0);
    summa_bigint_dispose(&q0);
    summa_bigint_dispose(&p1);
    summa_bigint_dispose(&q1);
    summa_bigint_dispose(&an);
    summa_bigint_dispose(&ad);
    summa_bigint_dispose(&bn);
    summa_bigint_dispose(&bd);
    summa_bigint_dispose(&qa);
    summa_bigint_dispose(&ra);
    summa_bigint_dispose(&qb);
    summa_bigint_dispose(&rb);
    summa_bigint_dispose(&k);
    summa_bigint_dispose(&one);
    summa_bigint_dispose(&prod);
    summa_bigint_dispose(&np);
    summa_bigint_dispose(&nq);
    return ok;
}

static SummaSchemeError summa_scheme_builtin_rationalize([[maybe_unused]] const SummaSchemeEnvironment env,
                                                         const SummaList                               args,
                                                         SummaSchemeValue*                             out) {
    SummaSchemeError err = summa_scheme_require_arity("rationalize", args, 2);
    if (!err.had) {
        err = summa_scheme_require_reals("rationalize", args);
    }
    if (err.had) {
        return err;
    }

    SummaSchemeReal rx = {}, re = {};
    summa_scheme_real_init_from_value(&rx, &args->value[0]);
    summa_scheme_real_init_from_value(&re, &args->value[1]);
    const bool   all_exact = rx.is_exact && re.is_exact;
    const double dx        = summa_scheme_real_to_double(&rx);
    const double de        = fabs(summa_scheme_real_to_double(&re));

    if (isnan(dx) || isnan(de)) {
        summa_scheme_real_dispose(&rx);
        summa_scheme_real_dispose(&re);
        *out = summa_make_scheme_floating(NAN);
        return summa_success();
    }
    if (isinf(de)) {
        summa_scheme_real_dispose(&rx);
        summa_scheme_real_dispose(&re);
        *out = isinf(dx) ? summa_make_scheme_floating(NAN) : summa_make_scheme_floating(0.0);
        return summa_success();
    }
    if (isinf(dx)) {
        summa_scheme_real_dispose(&rx);
        summa_scheme_real_dispose(&re);
        *out = summa_make_scheme_floating(dx);
        return summa_success();
    }

    SummaSchemeReal x_ex = {}, e_ex = {}, lo = {}, hi = {};
    bool            ok = true;
    if (rx.is_exact) {
        summa_scheme_real_move(&x_ex, &rx);
    } else {
        ok = summa_scheme_real_exact_from_double(dx, &x_ex);
    }
    if (ok) {
        if (re.is_exact) {
            summa_scheme_real_move(&e_ex, &re);
            e_ex.num.negative = false;
        } else {
            ok = summa_scheme_real_exact_from_double(de, &e_ex);
        }
    }
    summa_scheme_real_dispose(&rx);
    summa_scheme_real_dispose(&re);

    if (!ok || summa_scheme_real_sub("rationalize", &x_ex, &e_ex, &lo).had ||
        summa_scheme_real_add("rationalize", &x_ex, &e_ex, &hi).had) {
        summa_scheme_real_dispose(&x_ex);
        summa_scheme_real_dispose(&e_ex);
        summa_scheme_real_dispose(&lo);
        summa_scheme_real_dispose(&hi);
        *out = summa_make_scheme_floating(dx);
        return summa_success();
    }
    summa_scheme_real_dispose(&e_ex);

    if ((summa_bigint_is_negative(&lo.num) || summa_bigint_is_zero(&lo.num)) && !summa_bigint_is_negative(&hi.num)) {
        summa_scheme_real_dispose(&x_ex);
        summa_scheme_real_dispose(&lo);
        summa_scheme_real_dispose(&hi);
        *out = all_exact ? summa_make_scheme_integer(0) : summa_make_scheme_floating(0.0);
        return summa_success();
    }

    const bool    neg = summa_bigint_is_negative(&hi.num);
    SummaBigInt_t rn = {}, rd = {};
    bool          sok = false;
    if (neg) {
        hi.num.negative = false;
        lo.num.negative = false;
        sok             = summa_scheme_simplest_between(&hi.num, &hi.den, &lo.num, &lo.den, &rn, &rd);
        if (sok && !summa_bigint_is_zero(&rn)) {
            rn.negative = true;
        }
    } else {
        sok = summa_scheme_simplest_between(&lo.num, &lo.den, &hi.num, &hi.den, &rn, &rd);
    }
    summa_scheme_real_dispose(&lo);
    summa_scheme_real_dispose(&hi);

    if (!sok) {
        summa_bigint_dispose(&rn);
        summa_bigint_dispose(&rd);
        if (all_exact) {
            *out = summa_scheme_value_from_real_move(&x_ex);
        } else {
            summa_scheme_real_dispose(&x_ex);
            *out = summa_make_scheme_floating(dx);
        }
        return summa_success();
    }
    summa_scheme_real_dispose(&x_ex);

    if (all_exact) {
        SummaSchemeReal res = {.is_exact = true};
        summa_bigint_move(&res.num, &rn);
        summa_bigint_move(&res.den, &rd);
        *out = summa_scheme_value_from_real_move(&res);
    } else {
        const double rd_val = summa_bigint_div_to_double(&rn, &rd);
        summa_bigint_dispose(&rn);
        summa_bigint_dispose(&rd);
        *out = summa_make_scheme_floating(rd_val);
    }
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_square([[maybe_unused]] const SummaSchemeEnvironment env,
                                                    const SummaList                               args,
                                                    SummaSchemeValue*                             out) {
    SummaSchemeError err = summa_scheme_require_arity("square", args, 1);
    if (!err.had) {
        err = summa_scheme_require_numbers("square", args);
    }
    if (err.had) {
        return err;
    }
    SummaSchemeReal re = {}, im = {}, ore = {}, oim = {};
    summa_scheme_value_to_complex(&args->value[0], &re, &im);
    err = summa_scheme_complex_mul("square", &re, &im, &re, &im, &ore, &oim);
    summa_scheme_real_dispose(&re);
    summa_scheme_real_dispose(&im);
    if (err.had) {
        summa_scheme_real_dispose(&ore);
        summa_scheme_real_dispose(&oim);
        return err;
    }
    *out = summa_scheme_make_complex_parts_move(&ore, &oim);
    return summa_success();
}

#define SUMMA_SCHEME_MAX_EXPT_BITS (UINT64_C(1) << 20)

static SummaSchemeError summa_scheme_builtin_expt([[maybe_unused]] const SummaSchemeEnvironment env,
                                                  const SummaList                               args,
                                                  SummaSchemeValue*                             out) {
    SummaSchemeError err = summa_scheme_require_arity("expt", args, 2);
    if (!err.had) {
        err = summa_scheme_require_numbers("expt", args);
    }
    if (err.had) {
        return err;
    }

    const SummaSchemeValue* base = &args->value[0];
    const SummaSchemeValue* expv = &args->value[1];

    if (summa_scheme_is_exact_number(base) &&
        (expv->type == SummaSchemeIntegerType || expv->type == SummaSchemeBigIntType)) {
        SummaBigInt_t e_bi = {};
        if (expv->type == SummaSchemeIntegerType) {
            summa_bigint_init_i64(&e_bi, expv->value.integer.value);
        } else if (!summa_bigint_init_copy(&e_bi, &expv->value.bigint.value->value)) {
            return summa_make_error("out of memory");
        }
        if (summa_bigint_is_zero(&e_bi)) {
            summa_bigint_dispose(&e_bi);
            *out = summa_make_scheme_integer(1);
            return summa_success();
        }
        const bool      inv = summa_bigint_is_negative(&e_bi);
        SummaSchemeReal br = {}, bi = {};
        summa_scheme_value_to_complex(base, &br, &bi);
        if (summa_scheme_real_is_zero(&br) && summa_scheme_real_is_zero(&bi)) {
            summa_bigint_dispose(&e_bi);
            summa_scheme_real_dispose(&br);
            summa_scheme_real_dispose(&bi);
            if (inv) {
                return summa_make_error("expt - division by zero");
            }
            *out = summa_make_scheme_integer(0);
            return summa_success();
        }
        if (br.is_exact && bi.is_exact && summa_bigint_is_zero(&bi.num) && br.num.length == 1u &&
            br.num.limbs[0] == 1u && summa_bigint_is_one(&br.den)) {
            const bool base_neg = br.num.negative;
            const bool odd_exp  = summa_bigint_is_odd(&e_bi);
            summa_bigint_dispose(&e_bi);
            summa_scheme_real_dispose(&br);
            summa_scheme_real_dispose(&bi);
            *out = summa_make_scheme_integer((base_neg && odd_exp) ? -1 : 1);
            return summa_success();
        }

        e_bi.negative = false;
        uint64_t ue   = 0;
        if (!summa_bigint_to_u64(&e_bi, &ue)) {
            summa_bigint_dispose(&e_bi);
            summa_scheme_real_dispose(&br);
            summa_scheme_real_dispose(&bi);
            return summa_make_error("expt - result exceeds maximum size");
        }
        summa_bigint_dispose(&e_bi);

        size_t base_bits = summa_bigint_bit_length(&br.num);
        if (summa_bigint_bit_length(&br.den) > base_bits) {
            base_bits = summa_bigint_bit_length(&br.den);
        }
        if (summa_bigint_bit_length(&bi.num) > base_bits) {
            base_bits = summa_bigint_bit_length(&bi.num);
        }
        if (summa_bigint_bit_length(&bi.den) > base_bits) {
            base_bits = summa_bigint_bit_length(&bi.den);
        }
        if (base_bits > 0u && ue > SUMMA_SCHEME_MAX_EXPT_BITS / (uint64_t)base_bits) {
            summa_scheme_real_dispose(&br);
            summa_scheme_real_dispose(&bi);
            return summa_make_error("expt - result exceeds maximum size");
        }

        SummaSchemeReal res_r = {}, res_i = {}, cur_r = {}, cur_i = {};
        summa_scheme_real_init_i64(&res_r, 1);
        summa_scheme_real_init_i64(&res_i, 0);
        summa_scheme_real_move(&cur_r, &br);
        summa_scheme_real_move(&cur_i, &bi);
        while (ue > 0ULL && !err.had) {
            if (ue & 1ULL) {
                err = summa_scheme_complex_mul("expt", &res_r, &res_i, &cur_r, &cur_i, &res_r, &res_i);
            }
            ue >>= 1;
            if (ue > 0ULL && !err.had) {
                err = summa_scheme_complex_mul("expt", &cur_r, &cur_i, &cur_r, &cur_i, &cur_r, &cur_i);
            }
        }
        summa_scheme_real_dispose(&cur_r);
        summa_scheme_real_dispose(&cur_i);
        if (!err.had && inv) {
            SummaSchemeReal one = {}, zero = {};
            summa_scheme_real_init_i64(&one, 1);
            summa_scheme_real_init_i64(&zero, 0);
            err = summa_scheme_complex_div("expt", &one, &zero, &res_r, &res_i, &res_r, &res_i);
            summa_scheme_real_dispose(&one);
            summa_scheme_real_dispose(&zero);
        }
        if (err.had) {
            summa_scheme_real_dispose(&res_r);
            summa_scheme_real_dispose(&res_i);
            return err;
        }
        *out = summa_scheme_make_complex_parts_move(&res_r, &res_i);
        return summa_success();
    }

    SummaSchemeReal r1 = {}, i1 = {}, r2 = {}, i2 = {};
    summa_scheme_value_to_complex(base, &r1, &i1);
    summa_scheme_value_to_complex(expv, &r2, &i2);
    const double a1 = summa_scheme_real_to_double(&r1);
    const double b1 = summa_scheme_real_to_double(&i1);
    const double a2 = summa_scheme_real_to_double(&r2);
    const double b2 = summa_scheme_real_to_double(&i2);
    summa_scheme_real_dispose(&r1);
    summa_scheme_real_dispose(&i1);
    summa_scheme_real_dispose(&r2);
    summa_scheme_real_dispose(&i2);

    if (a2 == 0.0 && b2 == 0.0) {
        *out = summa_make_scheme_floating(1.0);
        return summa_success();
    }
    if (a1 == 0.0 && b1 == 0.0) {
        if (a2 <= 0.0) {
            return summa_make_error("expt - division by zero");
        }
        *out = summa_make_scheme_floating(0.0);
        return summa_success();
    }
    if (b1 == 0.0 && b2 == 0.0 && a1 > 0.0) {
        *out = summa_make_scheme_floating(pow(a1, a2));
        return summa_success();
    }
    const double mag     = hypot(a1, b1);
    const double arg     = atan2(b1, a1);
    const double lr      = log(mag);
    const double out_arg = a2 * arg + b2 * lr;
    const double out_mag = exp(a2 * lr - b2 * arg);
    *out                 = summa_scheme_make_inexact_complex(out_mag * cos(out_arg), out_mag * sin(out_arg));
    return summa_success();
}

static SummaSchemeError
summa_scheme_builtin_exact_impl(const char* name, const SummaList args, SummaSchemeValue* out) {
    SummaSchemeError err = summa_scheme_require_arity(name, args, 1);
    if (!err.had) {
        err = summa_scheme_require_numbers(name, args);
    }
    if (err.had) {
        return err;
    }
    SummaSchemeReal re = {}, im = {};
    summa_scheme_value_to_complex(&args->value[0], &re, &im);
    if (!re.is_exact && !summa_scheme_real_exact_from_double(re.inexact, &re)) {
        summa_scheme_real_dispose(&re);
        summa_scheme_real_dispose(&im);
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - number has no exact representation", name);
        return summa_make_error(ERROR_MESSAGE);
    }
    if (!im.is_exact && !summa_scheme_real_exact_from_double(im.inexact, &im)) {
        summa_scheme_real_dispose(&re);
        summa_scheme_real_dispose(&im);
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - number has no exact representation", name);
        return summa_make_error(ERROR_MESSAGE);
    }
    *out = summa_scheme_make_complex_parts_move(&re, &im);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_exact([[maybe_unused]] const SummaSchemeEnvironment env,
                                                   const SummaList                               args,
                                                   SummaSchemeValue*                             out) {
    return summa_scheme_builtin_exact_impl("exact", args, out);
}

static SummaSchemeError summa_scheme_builtin_inexact_to_exact([[maybe_unused]] const SummaSchemeEnvironment env,
                                                              const SummaList                               args,
                                                              SummaSchemeValue*                             out) {
    return summa_scheme_builtin_exact_impl("inexact->exact", args, out);
}

static SummaSchemeError
summa_scheme_builtin_inexact_impl(const char* name, const SummaList args, SummaSchemeValue* out) {
    SummaSchemeError err = summa_scheme_require_arity(name, args, 1);
    if (!err.had) {
        err = summa_scheme_require_numbers(name, args);
    }
    if (err.had) {
        return err;
    }
    SummaSchemeReal re = {}, im = {};
    summa_scheme_value_to_complex(&args->value[0], &re, &im);
    const double dre = summa_scheme_real_to_double(&re);
    const double dim = summa_scheme_real_to_double(&im);
    summa_scheme_real_dispose(&re);
    summa_scheme_real_dispose(&im);
    if (args->value[0].type == SummaSchemeComplexType) {
        *out = summa_scheme_make_inexact_complex(dre, dim);
    } else {
        *out = summa_make_scheme_floating(dre);
    }
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_inexact([[maybe_unused]] const SummaSchemeEnvironment env,
                                                     const SummaList                               args,
                                                     SummaSchemeValue*                             out) {
    return summa_scheme_builtin_inexact_impl("inexact", args, out);
}

static SummaSchemeError summa_scheme_builtin_exact_to_inexact([[maybe_unused]] const SummaSchemeEnvironment env,
                                                              const SummaList                               args,
                                                              SummaSchemeValue*                             out) {
    return summa_scheme_builtin_inexact_impl("exact->inexact", args, out);
}

/* ── (scheme complex) ──────────────────────────────────────────────────── */

static SummaSchemeError summa_scheme_builtin_make_rectangular([[maybe_unused]] const SummaSchemeEnvironment env,
                                                              const SummaList                               args,
                                                              SummaSchemeValue*                             out) {
    SummaSchemeError err = summa_scheme_require_arity("make-rectangular", args, 2);
    if (!err.had) {
        err = summa_scheme_require_reals("make-rectangular", args);
    }
    if (err.had) {
        return err;
    }
    SummaSchemeReal re = {}, im = {};
    summa_scheme_real_init_from_value(&re, &args->value[0]);
    summa_scheme_real_init_from_value(&im, &args->value[1]);
    *out = summa_scheme_make_complex_parts_move(&re, &im);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_make_polar([[maybe_unused]] const SummaSchemeEnvironment env,
                                                        const SummaList                               args,
                                                        SummaSchemeValue*                             out) {
    SummaSchemeError err = summa_scheme_require_arity("make-polar", args, 2);
    if (!err.had) {
        err = summa_scheme_require_reals("make-polar", args);
    }
    if (err.had) {
        return err;
    }
    SummaSchemeReal rr = {}, rt = {};
    summa_scheme_real_init_from_value(&rr, &args->value[0]);
    summa_scheme_real_init_from_value(&rt, &args->value[1]);
    if (rt.is_exact && summa_scheme_real_is_zero(&rt)) {
        summa_scheme_real_dispose(&rt);
        *out = summa_scheme_value_from_real_move(&rr);
        return summa_success();
    }
    const double r = summa_scheme_real_to_double(&rr);
    const double t = summa_scheme_real_to_double(&rt);
    summa_scheme_real_dispose(&rr);
    summa_scheme_real_dispose(&rt);
    *out = summa_scheme_make_inexact_complex(r * cos(t), r * sin(t));
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_real_part([[maybe_unused]] const SummaSchemeEnvironment env,
                                                       const SummaList                               args,
                                                       SummaSchemeValue*                             out) {
    SummaSchemeError err = summa_scheme_require_arity("real-part", args, 1);
    if (!err.had) {
        err = summa_scheme_require_numbers("real-part", args);
    }
    if (err.had) {
        return err;
    }
    SummaSchemeReal re = {}, im = {};
    summa_scheme_value_to_complex(&args->value[0], &re, &im);
    summa_scheme_real_dispose(&im);
    *out = summa_scheme_value_from_real_move(&re);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_imag_part([[maybe_unused]] const SummaSchemeEnvironment env,
                                                       const SummaList                               args,
                                                       SummaSchemeValue*                             out) {
    SummaSchemeError err = summa_scheme_require_arity("imag-part", args, 1);
    if (!err.had) {
        err = summa_scheme_require_numbers("imag-part", args);
    }
    if (err.had) {
        return err;
    }
    SummaSchemeReal re = {}, im = {};
    summa_scheme_value_to_complex(&args->value[0], &re, &im);
    summa_scheme_real_dispose(&re);
    *out = summa_scheme_value_from_real_move(&im);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_magnitude([[maybe_unused]] const SummaSchemeEnvironment env,
                                                       const SummaList                               args,
                                                       SummaSchemeValue*                             out) {
    SummaSchemeError err = summa_scheme_require_arity("magnitude", args, 1);
    if (!err.had) {
        err = summa_scheme_require_numbers("magnitude", args);
    }
    if (err.had) {
        return err;
    }
    if (summa_scheme_is_real_number(&args->value[0])) {
        return summa_scheme_builtin_abs(env, args, out);
    }
    SummaSchemeReal re = {}, im = {};
    summa_scheme_value_to_complex(&args->value[0], &re, &im);
    if (re.is_exact && im.is_exact) {
        SummaSchemeReal r2 = {}, i2 = {}, s2 = {};
        if (!summa_scheme_real_mul("magnitude", &re, &re, &r2).had &&
            !summa_scheme_real_mul("magnitude", &im, &im, &i2).had &&
            !summa_scheme_real_add("magnitude", &r2, &i2, &s2).had) {
            SummaBigInt_t rn = {}, rem_n = {}, rd = {}, rem_d = {};
            if (summa_bigint_isqrt(&rn, &rem_n, &s2.num) && summa_bigint_isqrt(&rd, &rem_d, &s2.den) &&
                summa_bigint_is_zero(&rem_n) && summa_bigint_is_zero(&rem_d)) {
                SummaSchemeReal mag = {.is_exact = true};
                summa_bigint_move(&mag.num, &rn);
                summa_bigint_move(&mag.den, &rd);
                summa_bigint_dispose(&rem_n);
                summa_bigint_dispose(&rem_d);
                summa_scheme_real_dispose(&r2);
                summa_scheme_real_dispose(&i2);
                summa_scheme_real_dispose(&s2);
                summa_scheme_real_dispose(&re);
                summa_scheme_real_dispose(&im);
                *out = summa_scheme_value_from_real_move(&mag);
                return summa_success();
            }
            summa_bigint_dispose(&rn);
            summa_bigint_dispose(&rem_n);
            summa_bigint_dispose(&rd);
            summa_bigint_dispose(&rem_d);
        }
        summa_scheme_real_dispose(&r2);
        summa_scheme_real_dispose(&i2);
        summa_scheme_real_dispose(&s2);
    }
    const double dr = summa_scheme_real_to_double(&re);
    const double di = summa_scheme_real_to_double(&im);
    summa_scheme_real_dispose(&re);
    summa_scheme_real_dispose(&im);
    *out = summa_make_scheme_floating(hypot(dr, di));
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_angle([[maybe_unused]] const SummaSchemeEnvironment env,
                                                   const SummaList                               args,
                                                   SummaSchemeValue*                             out) {
    SummaSchemeError err = summa_scheme_require_arity("angle", args, 1);
    if (!err.had) {
        err = summa_scheme_require_numbers("angle", args);
    }
    if (err.had) {
        return err;
    }
    SummaSchemeReal re = {}, im = {};
    summa_scheme_value_to_complex(&args->value[0], &re, &im);
    if (re.is_exact && im.is_exact && summa_scheme_real_is_zero(&re) && summa_scheme_real_is_zero(&im)) {
        summa_scheme_real_dispose(&re);
        summa_scheme_real_dispose(&im);
        return summa_make_error("angle - argument must be non-zero");
    }
    const double dr = summa_scheme_real_to_double(&re);
    const double di = summa_scheme_real_to_double(&im);
    summa_scheme_real_dispose(&re);
    summa_scheme_real_dispose(&im);
    *out = summa_make_scheme_floating(atan2(di, dr));
    return summa_success();
}

/* ── (scheme inexact) ──────────────────────────────────────────────────── */

static void summa_scheme_c_sqrt(double a, double b, double* out_r, double* out_i) {
    if (b == 0.0) {
        if (a >= 0.0) {
            *out_r = sqrt(a);
            *out_i = b;
        } else {
            *out_r = 0.0;
            *out_i = sqrt(-a);
        }
        return;
    }
    const double r = hypot(a, b);
    if (a >= 0.0) {
        const double u = sqrt(0.5 * (r + a));
        *out_r         = u;
        *out_i         = b / (2.0 * u);
    } else {
        const double v = copysign(sqrt(0.5 * (r - a)), b);
        *out_r         = b / (2.0 * v);
        *out_i         = v;
    }
}

static void summa_scheme_c_log(double a, double b, double* out_r, double* out_i) {
    *out_r = log(hypot(a, b));
    *out_i = atan2(b, a);
}

static void summa_scheme_c_exp(double a, double b, double* out_r, double* out_i) {
    const double ea = exp(a);
    *out_r          = ea * cos(b);
    *out_i          = ea * sin(b);
}

static SummaSchemeError summa_scheme_builtin_sqrt([[maybe_unused]] const SummaSchemeEnvironment env,
                                                  const SummaList                               args,
                                                  SummaSchemeValue*                             out) {
    SummaSchemeError err = summa_scheme_require_arity("sqrt", args, 1);
    if (!err.had) {
        err = summa_scheme_require_numbers("sqrt", args);
    }
    if (err.had) {
        return err;
    }
    const SummaSchemeValue* v = &args->value[0];
    if (v->type == SummaSchemeIntegerType || v->type == SummaSchemeBigIntType || v->type == SummaSchemeRationalType) {
        SummaSchemeReal xr = {};
        summa_scheme_real_init_from_value(&xr, v);
        const bool    neg = summa_bigint_is_negative(&xr.num);
        SummaBigInt_t an = {}, rn = {}, rem_n = {}, rd = {}, rem_d = {};
        if (summa_bigint_init_copy(&an, &xr.num)) {
            an.negative = false;
            if (summa_bigint_isqrt(&rn, &rem_n, &an) && summa_bigint_isqrt(&rd, &rem_d, &xr.den) &&
                summa_bigint_is_zero(&rem_n) && summa_bigint_is_zero(&rem_d)) {
                SummaSchemeReal mag = {.is_exact = true};
                summa_bigint_move(&mag.num, &rn);
                summa_bigint_move(&mag.den, &rd);
                summa_bigint_dispose(&an);
                summa_bigint_dispose(&rem_n);
                summa_bigint_dispose(&rem_d);
                summa_scheme_real_dispose(&xr);
                if (!neg) {
                    *out = summa_scheme_value_from_real_move(&mag);
                } else {
                    SummaSchemeReal zero = {};
                    summa_scheme_real_init_i64(&zero, 0);
                    *out = summa_scheme_make_complex_parts_move(&zero, &mag);
                }
                return summa_success();
            }
        }
        summa_bigint_dispose(&an);
        summa_bigint_dispose(&rn);
        summa_bigint_dispose(&rem_n);
        summa_bigint_dispose(&rd);
        summa_bigint_dispose(&rem_d);
        const double d = summa_scheme_real_to_double(&xr);
        summa_scheme_real_dispose(&xr);
        if (d >= 0.0 || isnan(d)) {
            *out = summa_make_scheme_floating(sqrt(d));
        } else {
            *out = summa_scheme_make_inexact_complex(0.0, sqrt(-d));
        }
        return summa_success();
    }
    if (v->type == SummaSchemeFloatingType) {
        const double x = v->value.floating.value;
        if (x >= 0.0 || isnan(x)) {
            *out = summa_make_scheme_floating(sqrt(x));
        } else {
            *out = summa_scheme_make_inexact_complex(0.0, sqrt(-x));
        }
        return summa_success();
    }
    SummaSchemeReal re = {}, im = {};
    summa_scheme_value_to_complex(v, &re, &im);
    double sr = 0.0, si = 0.0;
    summa_scheme_c_sqrt(summa_scheme_real_to_double(&re), summa_scheme_real_to_double(&im), &sr, &si);
    summa_scheme_real_dispose(&re);
    summa_scheme_real_dispose(&im);
    *out = summa_scheme_make_inexact_complex(sr, si);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_exp([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 SummaSchemeValue*                             out) {
    SummaSchemeError err = summa_scheme_require_arity("exp", args, 1);
    if (!err.had) {
        err = summa_scheme_require_numbers("exp", args);
    }
    if (err.had) {
        return err;
    }
    if (summa_scheme_is_real_number(&args->value[0])) {
        SummaSchemeReal r = {};
        summa_scheme_real_init_from_value(&r, &args->value[0]);
        const double d = summa_scheme_real_to_double(&r);
        summa_scheme_real_dispose(&r);
        *out = summa_make_scheme_floating(exp(d));
        return summa_success();
    }
    SummaSchemeReal re = {}, im = {};
    summa_scheme_value_to_complex(&args->value[0], &re, &im);
    double or_v = 0.0, oi_v = 0.0;
    summa_scheme_c_exp(summa_scheme_real_to_double(&re), summa_scheme_real_to_double(&im), &or_v, &oi_v);
    summa_scheme_real_dispose(&re);
    summa_scheme_real_dispose(&im);
    *out = summa_scheme_make_inexact_complex(or_v, oi_v);
    return summa_success();
}

static SummaSchemeError summa_scheme_log1(const SummaSchemeValue* z, double* out_r, double* out_i, bool* out_real) {
    SummaSchemeReal re = {}, im = {};
    summa_scheme_value_to_complex(z, &re, &im);
    const double a = summa_scheme_real_to_double(&re);
    const double b = summa_scheme_real_to_double(&im);
    summa_scheme_real_dispose(&re);
    summa_scheme_real_dispose(&im);
    if (summa_scheme_is_real_number(z) && a > 0.0) {
        *out_r    = log(a);
        *out_i    = 0.0;
        *out_real = true;
        return summa_success();
    }
    if (a == 0.0 && b == 0.0) {
        *out_r    = -INFINITY;
        *out_i    = 0.0;
        *out_real = summa_scheme_is_real_number(z);
        return summa_success();
    }
    summa_scheme_c_log(a, b, out_r, out_i);
    *out_real = false;
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_log([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 SummaSchemeValue*                             out) {
    if (args->length < 1 || args->length > 2) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "log - expects 1 or 2 argument(s), got %zu", args->length);
        return summa_make_error(ERROR_MESSAGE);
    }
    const SummaSchemeError err = summa_scheme_require_numbers("log", args);
    if (err.had) {
        return err;
    }
    double r1 = 0.0, i1 = 0.0;
    bool   is_r1 = false;
    summa_scheme_log1(&args->value[0], &r1, &i1, &is_r1);
    if (args->length == 1) {
        *out = is_r1 ? summa_make_scheme_floating(r1) : summa_scheme_make_inexact_complex(r1, i1);
        return summa_success();
    }
    double r2 = 0.0, i2 = 0.0;
    bool   is_r2 = false;
    summa_scheme_log1(&args->value[1], &r2, &i2, &is_r2);
    if (is_r1 && is_r2) {
        *out = summa_make_scheme_floating(r1 / r2);
        return summa_success();
    }
    const SummaSchemeReal  a1 = summa_scheme_real_from_double(r1), b1 = summa_scheme_real_from_double(i1);
    const SummaSchemeReal  a2 = summa_scheme_real_from_double(r2), b2 = summa_scheme_real_from_double(i2);
    SummaSchemeReal        ore = {}, oim = {};
    const SummaSchemeError derr = summa_scheme_complex_div("log", &a1, &b1, &a2, &b2, &ore, &oim);
    if (derr.had) {
        return derr;
    }
    *out = summa_scheme_make_complex_parts_move(&ore, &oim);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_sin([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 SummaSchemeValue*                             out) {
    SummaSchemeError err = summa_scheme_require_arity("sin", args, 1);
    if (!err.had) {
        err = summa_scheme_require_numbers("sin", args);
    }
    if (err.had) {
        return err;
    }
    SummaSchemeReal re = {}, im = {};
    summa_scheme_value_to_complex(&args->value[0], &re, &im);
    const double x = summa_scheme_real_to_double(&re);
    const double y = summa_scheme_real_to_double(&im);
    summa_scheme_real_dispose(&re);
    summa_scheme_real_dispose(&im);
    if (summa_scheme_is_real_number(&args->value[0])) {
        *out = summa_make_scheme_floating(sin(x));
        return summa_success();
    }
    *out = summa_scheme_make_inexact_complex(sin(x) * cosh(y), cos(x) * sinh(y));
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_cos([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 SummaSchemeValue*                             out) {
    SummaSchemeError err = summa_scheme_require_arity("cos", args, 1);
    if (!err.had) {
        err = summa_scheme_require_numbers("cos", args);
    }
    if (err.had) {
        return err;
    }
    SummaSchemeReal re = {}, im = {};
    summa_scheme_value_to_complex(&args->value[0], &re, &im);
    const double x = summa_scheme_real_to_double(&re);
    const double y = summa_scheme_real_to_double(&im);
    summa_scheme_real_dispose(&re);
    summa_scheme_real_dispose(&im);
    if (summa_scheme_is_real_number(&args->value[0])) {
        *out = summa_make_scheme_floating(cos(x));
        return summa_success();
    }
    *out = summa_scheme_make_inexact_complex(cos(x) * cosh(y), -sin(x) * sinh(y));
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_tan([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 SummaSchemeValue*                             out) {
    SummaSchemeError err = summa_scheme_require_arity("tan", args, 1);
    if (!err.had) {
        err = summa_scheme_require_numbers("tan", args);
    }
    if (err.had) {
        return err;
    }
    SummaSchemeReal re = {}, im = {};
    summa_scheme_value_to_complex(&args->value[0], &re, &im);
    const double x = summa_scheme_real_to_double(&re);
    const double y = summa_scheme_real_to_double(&im);
    summa_scheme_real_dispose(&re);
    summa_scheme_real_dispose(&im);
    if (summa_scheme_is_real_number(&args->value[0])) {
        *out = summa_make_scheme_floating(tan(x));
        return summa_success();
    }
    const SummaSchemeReal sr  = summa_scheme_real_from_double(sin(x) * cosh(y));
    const SummaSchemeReal si  = summa_scheme_real_from_double(cos(x) * sinh(y));
    const SummaSchemeReal cr  = summa_scheme_real_from_double(cos(x) * cosh(y));
    const SummaSchemeReal ci  = summa_scheme_real_from_double(-sin(x) * sinh(y));
    SummaSchemeReal       ore = {}, oim = {};
    err = summa_scheme_complex_div("tan", &sr, &si, &cr, &ci, &ore, &oim);
    if (err.had) {
        return err;
    }
    *out = summa_scheme_make_complex_parts_move(&ore, &oim);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_asin([[maybe_unused]] const SummaSchemeEnvironment env,
                                                  const SummaList                               args,
                                                  SummaSchemeValue*                             out) {
    SummaSchemeError err = summa_scheme_require_arity("asin", args, 1);
    if (!err.had) {
        err = summa_scheme_require_numbers("asin", args);
    }
    if (err.had) {
        return err;
    }
    SummaSchemeReal re = {}, im = {};
    summa_scheme_value_to_complex(&args->value[0], &re, &im);
    const double x = summa_scheme_real_to_double(&re);
    const double y = summa_scheme_real_to_double(&im);
    summa_scheme_real_dispose(&re);
    summa_scheme_real_dispose(&im);
    if (summa_scheme_is_real_number(&args->value[0]) && x >= -1.0 && x <= 1.0) {
        *out = summa_make_scheme_floating(asin(x));
        return summa_success();
    }
    /* asin(z) = -i * log(i*z + sqrt(1 - z^2)) */
    const double z2r = x * x - y * y;
    const double z2i = 2.0 * x * y;
    double       sr = 0.0, si = 0.0;
    summa_scheme_c_sqrt(1.0 - z2r, -z2i, &sr, &si);
    double lr = 0.0, li = 0.0;
    summa_scheme_c_log(sr - y, si + x, &lr, &li);
    *out = summa_scheme_make_inexact_complex(li, -lr);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_acos([[maybe_unused]] const SummaSchemeEnvironment env,
                                                  const SummaList                               args,
                                                  SummaSchemeValue*                             out) {
    SummaSchemeError err = summa_scheme_require_arity("acos", args, 1);
    if (!err.had) {
        err = summa_scheme_require_numbers("acos", args);
    }
    if (err.had) {
        return err;
    }
    SummaSchemeReal re = {}, im = {};
    summa_scheme_value_to_complex(&args->value[0], &re, &im);
    const double x = summa_scheme_real_to_double(&re);
    const double y = summa_scheme_real_to_double(&im);
    summa_scheme_real_dispose(&re);
    summa_scheme_real_dispose(&im);
    if (summa_scheme_is_real_number(&args->value[0]) && x >= -1.0 && x <= 1.0) {
        *out = summa_make_scheme_floating(acos(x));
        return summa_success();
    }
    /* acos(z) = -i * log(z + i * sqrt(1 - z^2)) */
    const double z2r = x * x - y * y;
    const double z2i = 2.0 * x * y;
    double       sr = 0.0, si = 0.0;
    summa_scheme_c_sqrt(1.0 - z2r, -z2i, &sr, &si);
    double lr = 0.0, li = 0.0;
    summa_scheme_c_log(x - si, y + sr, &lr, &li);
    *out = summa_scheme_make_inexact_complex(li, -lr);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_atan([[maybe_unused]] const SummaSchemeEnvironment env,
                                                  const SummaList                               args,
                                                  SummaSchemeValue*                             out) {
    if (args->length < 1 || args->length > 2) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "atan - expects 1 or 2 argument(s), got %zu", args->length);
        return summa_make_error(ERROR_MESSAGE);
    }
    if (args->length == 2) {
        const SummaSchemeError err = summa_scheme_require_reals("atan", args);
        if (err.had) {
            return err;
        }
        SummaSchemeReal ry = {}, rx = {};
        summa_scheme_real_init_from_value(&ry, &args->value[0]);
        summa_scheme_real_init_from_value(&rx, &args->value[1]);
        const double y = summa_scheme_real_to_double(&ry);
        const double x = summa_scheme_real_to_double(&rx);
        summa_scheme_real_dispose(&ry);
        summa_scheme_real_dispose(&rx);
        *out = summa_make_scheme_floating(atan2(y, x));
        return summa_success();
    }
    const SummaSchemeError err = summa_scheme_require_numbers("atan", args);
    if (err.had) {
        return err;
    }
    if (summa_scheme_is_real_number(&args->value[0])) {
        SummaSchemeReal r = {};
        summa_scheme_real_init_from_value(&r, &args->value[0]);
        const double x = summa_scheme_real_to_double(&r);
        summa_scheme_real_dispose(&r);
        *out = summa_make_scheme_floating(atan(x));
        return summa_success();
    }
    SummaSchemeReal re = {}, im = {};
    summa_scheme_value_to_complex(&args->value[0], &re, &im);
    const double x = summa_scheme_real_to_double(&re);
    const double y = summa_scheme_real_to_double(&im);
    summa_scheme_real_dispose(&re);
    summa_scheme_real_dispose(&im);
    /* atan(z) = (i/2) * log((1 - i*z) / (1 + i*z)) */
    const SummaSchemeReal  nr = summa_scheme_real_from_double(1.0 + y), ni = summa_scheme_real_from_double(-x);
    const SummaSchemeReal  dr = summa_scheme_real_from_double(1.0 - y), di = summa_scheme_real_from_double(x);
    SummaSchemeReal        qre = {}, qim = {};
    const SummaSchemeError derr = summa_scheme_complex_div("atan", &nr, &ni, &dr, &di, &qre, &qim);
    if (derr.had) {
        return derr;
    }
    double lr = 0.0, li = 0.0;
    summa_scheme_c_log(summa_scheme_real_to_double(&qre), summa_scheme_real_to_double(&qim), &lr, &li);
    *out = summa_scheme_make_inexact_complex(-0.5 * li, 0.5 * lr);
    return summa_success();
}

static SummaSchemeParamFrame SUMMA_SCHEME_ACTIVE_PARAMS = nullptr;

static SummaSchemePort summa_scheme_default_port(SummaSchemeEnvironment env, int which) {
    const SummaSchemeLibRegistry reg = summa_scheme_env_get_registry(env);
    if (!reg) {
        return nullptr;
    }
    const SummaSchemeParameter pm =
        (which == 0) ? reg->std_in_param : ((which == 1) ? reg->std_out_param : reg->std_err_param);
    if (!pm) {
        return nullptr;
    }
    for (SummaSchemeParamFrame pf = SUMMA_SCHEME_ACTIVE_PARAMS; pf; pf = pf->parent) {
        for (size_t i = 0; i < pf->length; i++) {
            if (pf->cells[i].param == pm) {
                return (pf->cells[i].value.type == SummaSchemePortType) ? pf->cells[i].value.value.port : nullptr;
            }
        }
    }
    return (pm->root_value.type == SummaSchemePortType) ? pm->root_value.value.port : nullptr;
}

static SummaSchemeError summa_scheme_require_open_port(
    const char* name, SummaSchemePort p, bool need_in, bool need_out, bool need_text, bool need_bin) {
    if (!p) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - expected port", name);
        return summa_make_error(ERROR_MESSAGE);
    }
    if (need_in && (!p->is_input || p->input_closed)) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - port is not an open input port", name);
        return summa_make_error(ERROR_MESSAGE);
    }
    if (need_out && (!p->is_output || p->output_closed)) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - port is not an open output port", name);
        return summa_make_error(ERROR_MESSAGE);
    }
    if (need_text && !p->is_textual) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - port must be a textual port", name);
        return summa_make_error(ERROR_MESSAGE);
    }
    if (need_bin && !p->is_binary) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - port must be a binary port", name);
        return summa_make_error(ERROR_MESSAGE);
    }
    return summa_success();
}

static SummaSchemeError summa_scheme_port_arg(const char*            name,
                                              SummaSchemeEnvironment env,
                                              const SummaList        args,
                                              size_t                 idx,
                                              int                    default_which,
                                              bool                   need_in,
                                              bool                   need_out,
                                              bool                   need_text,
                                              bool                   need_bin,
                                              SummaSchemePort*       out_port) {
    SummaSchemePort p = nullptr;
    if (args && idx < args->length) {
        const SummaSchemeError err = summa_scheme_require_type(name, args, idx, SummaSchemePortType);
        if (err.had) {
            return err;
        }
        p = args->value[idx].value.port;
    } else {
        p = summa_scheme_default_port(env, default_which);
    }
    const SummaSchemeError oerr = summa_scheme_require_open_port(name, p, need_in, need_out, need_text, need_bin);
    if (oerr.had) {
        return oerr;
    }
    *out_port = p;
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_print_mode_helper(const SummaSchemeEnvironment env,
                                                               const char*                  name,
                                                               SummaSchemePrintMode         mode,
                                                               const SummaList              args,
                                                               SummaSchemeValue*            out) {
    const SummaSchemeError err = summa_scheme_require_arity_range(name, args, 1, 2);
    if (err.had) {
        return err;
    }
    SummaSchemePort        port = nullptr;
    const SummaSchemeError perr = summa_scheme_port_arg(name, env, args, 1, 1, false, true, true, false, &port);
    if (perr.had) {
        return perr;
    }
    const SummaSchemeError p_err = summa_scheme_port_print_with_mode(args->value[0], port, mode);
    if (p_err.had) {
        return p_err;
    }
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError
summa_scheme_builtin_display(const SummaSchemeEnvironment env, const SummaList args, SummaSchemeValue* out) {
    return summa_scheme_builtin_print_mode_helper(env, "display", SUMMA_PRINT_DISPLAY, args, out);
}

static SummaSchemeError
summa_scheme_builtin_write(const SummaSchemeEnvironment env, const SummaList args, SummaSchemeValue* out) {
    return summa_scheme_builtin_print_mode_helper(env, "write", SUMMA_PRINT_WRITE, args, out);
}

static SummaSchemeError
summa_scheme_builtin_write_shared(const SummaSchemeEnvironment env, const SummaList args, SummaSchemeValue* out) {
    return summa_scheme_builtin_print_mode_helper(env, "write-shared", SUMMA_PRINT_WRITE_SHARED, args, out);
}

static SummaSchemeError
summa_scheme_builtin_write_simple(const SummaSchemeEnvironment env, const SummaList args, SummaSchemeValue* out) {
    return summa_scheme_builtin_print_mode_helper(env, "write-simple", SUMMA_PRINT_WRITE_SIMPLE, args, out);
}

static SummaSchemeError
summa_scheme_builtin_newline(const SummaSchemeEnvironment env, const SummaList args, SummaSchemeValue* out) {
    const SummaSchemeError err = summa_scheme_require_arity_range("newline", args, 0, 1);
    if (err.had) {
        return err;
    }
    SummaSchemePort        port = nullptr;
    const SummaSchemeError perr = summa_scheme_port_arg("newline", env, args, 0, 1, false, true, true, false, &port);
    if (perr.had) {
        return perr;
    }
    SummaSchemeOutSink sink = {.fp = nullptr, .port = port};
    summa_scheme_sink_putc(&sink, '\n');
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_string_append([[maybe_unused]] const SummaSchemeEnvironment env,
                                                           const SummaList                               args,
                                                           SummaSchemeValue*                             out) {
    size_t total = 0;
    for (size_t i = 0; i < args->length; i++) {
        const SummaSchemeError err = summa_scheme_require_type("string-append", args, i, SummaSchemeStringType);
        if (err.had) {
            return err;
        }
        total += args->value[i].value.string.value->length;
    }
    char* buf = malloc(total + 1u);
    assert(buf);
    size_t off = 0;
    for (size_t i = 0; i < args->length; i++) {
        const SummaString s = args->value[i].value.string.value;
        if (s->length > 0) {
            memcpy(buf + off, s->value, s->length);
            off += s->length;
        }
    }
    buf[off] = '\0';
    *out     = (SummaSchemeValue){.type         = SummaSchemeStringType,
                                  .value.string = {.value = summa_scheme_string_make_n(buf, total)}};
    free(buf);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_substring([[maybe_unused]] const SummaSchemeEnvironment env,
                                                       const SummaList                               args,
                                                       SummaSchemeValue*                             out) {
    SummaSchemeError err = summa_scheme_require_arity("substring", args, 3);
    if (!err.had) {
        err = summa_scheme_require_type("substring", args, 0, SummaSchemeStringType);
    }
    if (!err.had) {
        err = summa_scheme_require_type("substring", args, 1, SummaSchemeIntegerType);
    }
    if (!err.had) {
        err = summa_scheme_require_type("substring", args, 2, SummaSchemeIntegerType);
    }
    if (err.had) {
        return err;
    }
    const SummaString str    = args->value[0].value.string.value;
    const size_t      cp_len = summa_scheme_utf8_len(str->value, str->length);
    const int64_t     start  = args->value[1].value.integer.value;
    const int64_t     end    = args->value[2].value.integer.value;
    if (start < 0 || end < start || (size_t)end > cp_len) {
        snprintf(ERROR_MESSAGE,
                 ERROR_MESSAGE_LENGTH,
                 "substring - invalid range [%" PRId64 ", %" PRId64 ") for a string of length %zu",
                 start,
                 end,
                 cp_len);
        return summa_make_error(ERROR_MESSAGE);
    }
    const size_t b_start = summa_scheme_utf8_offset(str->value, str->length, (size_t)start);
    const size_t b_end =
        b_start + summa_scheme_utf8_offset(str->value + b_start, str->length - b_start, (size_t)(end - start));
    *out = (SummaSchemeValue){
        .type         = SummaSchemeStringType,
        .value.string = {.value = summa_scheme_string_make_n(str->value + b_start, b_end - b_start)}};
    return summa_success();
}

static void summa_scheme_string_splice_bytes(
    SummaString dest, size_t byte_start, size_t byte_end, const char* src_bytes, size_t src_len) {
    const size_t old_span = byte_end - byte_start;
    const size_t new_len  = dest->length - old_span + src_len;
    char*        saved    = nullptr;
    if (src_len > 0 && src_bytes >= dest->value && src_bytes < dest->value + dest->length) {
        saved = malloc(src_len);
        assert(saved);
        memcpy(saved, src_bytes, src_len);
        src_bytes = saved;
    }
    summa_string_reserve(dest, new_len + 1u);
    const size_t tail_len = dest->length - byte_end;
    if (tail_len > 0 && new_len != dest->length) {
        memmove(dest->value + byte_start + src_len, dest->value + byte_end, tail_len);
    }
    if (src_len > 0 && src_bytes) {
        memcpy(dest->value + byte_start, src_bytes, src_len);
    }
    dest->length         = new_len;
    dest->value[new_len] = '\0';
    free(saved);
}

static SummaSchemeError summa_scheme_builtin_make_string([[maybe_unused]] const SummaSchemeEnvironment env,
                                                         const SummaList                               args,
                                                         SummaSchemeValue*                             out) {
    if (args->length < 1 || args->length > 2) {
        snprintf(
            ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "make-string - expects 1 or 2 argument(s), got %zu", args->length);
        return summa_make_error(ERROR_MESSAGE);
    }
    const SummaSchemeError kerr = summa_scheme_require_type("make-string", args, 0, SummaSchemeIntegerType);
    if (kerr.had) {
        return kerr;
    }
    const int64_t k = args->value[0].value.integer.value;
    if (k < 0) {
        return summa_make_error("make-string - length must be non-negative");
    }
    uint32_t fill = ' ';
    if (args->length == 2) {
        const SummaSchemeError cerr = summa_scheme_require_type("make-string", args, 1, SummaSchemeCharacterType);
        if (cerr.had) {
            return cerr;
        }
        fill = args->value[1].value.character.value;
    }
    char         utf8[4];
    const size_t clen  = summa_scheme_utf8_encode(fill, utf8);
    const size_t total = (size_t)k * clen;
    char*        buf   = total > 0 ? malloc(total) : nullptr;
    if (total > 0) {
        assert(buf);
        for (int64_t i = 0; i < k; i++) {
            memcpy(buf + (size_t)i * clen, utf8, clen);
        }
    }
    *out = (SummaSchemeValue){.type         = SummaSchemeStringType,
                              .value.string = {.value = summa_scheme_string_make_n(buf ? buf : "", total)}};
    free(buf);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_string([[maybe_unused]] const SummaSchemeEnvironment env,
                                                    const SummaList                               args,
                                                    SummaSchemeValue*                             out) {
    char*  buf = nullptr;
    size_t len = 0;
    size_t cap = 0;
    for (size_t i = 0; i < args->length; i++) {
        const SummaSchemeError err = summa_scheme_require_type("string", args, i, SummaSchemeCharacterType);
        if (err.had) {
            free(buf);
            return err;
        }
        summa_scheme_buf_push_cp(&buf, &len, &cap, args->value[i].value.character.value);
    }
    *out = (SummaSchemeValue){.type         = SummaSchemeStringType,
                              .value.string = {.value = summa_scheme_string_make_n(buf ? buf : "", len)}};
    free(buf);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_string_set([[maybe_unused]] const SummaSchemeEnvironment env,
                                                        const SummaList                               args,
                                                        SummaSchemeValue*                             out) {
    SummaSchemeError err = summa_scheme_require_arity("string-set!", args, 3);
    if (!err.had) {
        err = summa_scheme_require_type("string-set!", args, 0, SummaSchemeStringType);
    }
    if (!err.had) {
        err = summa_scheme_require_type("string-set!", args, 1, SummaSchemeIntegerType);
    }
    if (!err.had) {
        err = summa_scheme_require_type("string-set!", args, 2, SummaSchemeCharacterType);
    }
    if (err.had) {
        return err;
    }

    const SummaString str    = args->value[0].value.string.value;
    const size_t      cp_len = summa_scheme_utf8_len(str->value, str->length);
    const int64_t     idx    = args->value[1].value.integer.value;
    if (idx < 0 || (size_t)idx >= cp_len) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "string-set! - index %" PRId64 " out of range", idx);
        return summa_make_error(ERROR_MESSAGE);
    }
    const size_t b_off    = summa_scheme_utf8_offset(str->value, str->length, (size_t)idx);
    uint32_t     old_cp   = 0;
    const size_t old_clen = summa_scheme_utf8_decode_one(str->value + b_off, str->length - b_off, &old_cp);
    char         utf8[4];
    const size_t new_clen = summa_scheme_utf8_encode(args->value[2].value.character.value, utf8);
    summa_scheme_string_splice_bytes(str, b_off, b_off + old_clen, utf8, new_clen);
    *out = summa_scheme_unspecified();
    return summa_success();
}

typedef struct {
    const char* s;
    size_t      len;
    size_t      byte_pos;
    uint32_t    buf[3];
    size_t      buf_len;
    size_t      buf_idx;
} SummaSchemeFoldCursor;

static bool summa_scheme_fold_cursor_next(SummaSchemeFoldCursor* c, bool fold, uint32_t* out_cp) {
    if (c->buf_idx < c->buf_len) {
        *out_cp = c->buf[c->buf_idx++];
        return true;
    }
    if (c->byte_pos >= c->len) {
        return false;
    }
    uint32_t cp = 0;
    c->byte_pos += summa_scheme_utf8_decode_one(c->s + c->byte_pos, c->len - c->byte_pos, &cp);
    if (!fold) {
        *out_cp = cp;
        return true;
    }
    c->buf_len = summa_scheme_char_to_fold_full(cp, c->buf);
    c->buf_idx = 1;
    *out_cp    = c->buf[0];
    return true;
}

static int summa_scheme_string_cmp_pair(const SummaString a, const SummaString b, bool ci) {
    SummaSchemeFoldCursor ca = {.s = a->value, .len = a->length};
    SummaSchemeFoldCursor cb = {.s = b->value, .len = b->length};
    for (;;) {
        uint32_t   x = 0, y = 0;
        const bool hx = summa_scheme_fold_cursor_next(&ca, ci, &x);
        const bool hy = summa_scheme_fold_cursor_next(&cb, ci, &y);
        if (!hx && !hy) {
            return 0;
        }
        if (!hx) {
            return -1;
        }
        if (!hy) {
            return 1;
        }
        if (x != y) {
            return x < y ? -1 : 1;
        }
    }
}

static SummaSchemeError summa_scheme_string_cmp_impl(
    const char* name, SummaSchemeOrderOp op, bool ci, const SummaList args, SummaSchemeValue* out) {
    SummaSchemeError err = summa_scheme_require_min_arity(name, args, 2);
    if (err.had) {
        return err;
    }
    for (size_t i = 0; i < args->length; i++) {
        err = summa_scheme_require_type(name, args, i, SummaSchemeStringType);
        if (err.had) {
            return err;
        }
    }
    for (size_t i = 1; i < args->length; i++) {
        const int c =
            summa_scheme_string_cmp_pair(args->value[i - 1].value.string.value, args->value[i].value.string.value, ci);
        bool ok = false;
        switch (op) {
        case SUMMA_SCHEME_ORDER_EQ:
            ok = (c == 0);
            break;
        case SUMMA_SCHEME_ORDER_LT:
            ok = (c < 0);
            break;
        case SUMMA_SCHEME_ORDER_GT:
            ok = (c > 0);
            break;
        case SUMMA_SCHEME_ORDER_LE:
            ok = (c <= 0);
            break;
        case SUMMA_SCHEME_ORDER_GE:
            ok = (c >= 0);
            break;
        }
        if (!ok) {
            *out = summa_make_scheme_boolean(false);
            return summa_success();
        }
    }
    *out = summa_make_scheme_boolean(true);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_string_equal([[maybe_unused]] const SummaSchemeEnvironment env,
                                                          const SummaList                               args,
                                                          SummaSchemeValue*                             out) {
    return summa_scheme_string_cmp_impl("string=?", SUMMA_SCHEME_ORDER_EQ, false, args, out);
}
static SummaSchemeError summa_scheme_builtin_string_lt([[maybe_unused]] const SummaSchemeEnvironment env,
                                                       const SummaList                               args,
                                                       SummaSchemeValue*                             out) {
    return summa_scheme_string_cmp_impl("string<?", SUMMA_SCHEME_ORDER_LT, false, args, out);
}
static SummaSchemeError summa_scheme_builtin_string_gt([[maybe_unused]] const SummaSchemeEnvironment env,
                                                       const SummaList                               args,
                                                       SummaSchemeValue*                             out) {
    return summa_scheme_string_cmp_impl("string>?", SUMMA_SCHEME_ORDER_GT, false, args, out);
}
static SummaSchemeError summa_scheme_builtin_string_le([[maybe_unused]] const SummaSchemeEnvironment env,
                                                       const SummaList                               args,
                                                       SummaSchemeValue*                             out) {
    return summa_scheme_string_cmp_impl("string<=?", SUMMA_SCHEME_ORDER_LE, false, args, out);
}
static SummaSchemeError summa_scheme_builtin_string_ge([[maybe_unused]] const SummaSchemeEnvironment env,
                                                       const SummaList                               args,
                                                       SummaSchemeValue*                             out) {
    return summa_scheme_string_cmp_impl("string>=?", SUMMA_SCHEME_ORDER_GE, false, args, out);
}
static SummaSchemeError summa_scheme_builtin_string_ci_eq([[maybe_unused]] const SummaSchemeEnvironment env,
                                                          const SummaList                               args,
                                                          SummaSchemeValue*                             out) {
    return summa_scheme_string_cmp_impl("string-ci=?", SUMMA_SCHEME_ORDER_EQ, true, args, out);
}
static SummaSchemeError summa_scheme_builtin_string_ci_lt([[maybe_unused]] const SummaSchemeEnvironment env,
                                                          const SummaList                               args,
                                                          SummaSchemeValue*                             out) {
    return summa_scheme_string_cmp_impl("string-ci<?", SUMMA_SCHEME_ORDER_LT, true, args, out);
}
static SummaSchemeError summa_scheme_builtin_string_ci_gt([[maybe_unused]] const SummaSchemeEnvironment env,
                                                          const SummaList                               args,
                                                          SummaSchemeValue*                             out) {
    return summa_scheme_string_cmp_impl("string-ci>?", SUMMA_SCHEME_ORDER_GT, true, args, out);
}
static SummaSchemeError summa_scheme_builtin_string_ci_le([[maybe_unused]] const SummaSchemeEnvironment env,
                                                          const SummaList                               args,
                                                          SummaSchemeValue*                             out) {
    return summa_scheme_string_cmp_impl("string-ci<=?", SUMMA_SCHEME_ORDER_LE, true, args, out);
}
static SummaSchemeError summa_scheme_builtin_string_ci_ge([[maybe_unused]] const SummaSchemeEnvironment env,
                                                          const SummaList                               args,
                                                          SummaSchemeValue*                             out) {
    return summa_scheme_string_cmp_impl("string-ci>=?", SUMMA_SCHEME_ORDER_GE, true, args, out);
}

static bool summa_scheme_is_word_cased_next(const char* s, size_t len, size_t next_byte) {
    if (next_byte >= len) {
        return false;
    }
    uint32_t ncp = 0;
    summa_scheme_utf8_decode_one(s + next_byte, len - next_byte, &ncp);
    return summa_scheme_char_is_alphabetic(ncp);
}

static SummaSchemeError
summa_scheme_string_casemap_impl(const char* name, int mode, const SummaList args, SummaSchemeValue* out) {
    /* mode: 0 = upcase, 1 = downcase, 2 = foldcase */
    const SummaSchemeError err = summa_scheme_require_arity_of_type(name, args, 1, SummaSchemeStringType);
    if (err.had) {
        return err;
    }
    const SummaString s          = args->value[0].value.string.value;
    char*             buf        = nullptr;
    size_t            len        = 0;
    size_t            cap        = 0;
    bool              prev_alpha = false;
    size_t            i          = 0;
    while (i < s->length) {
        uint32_t     cp   = 0;
        const size_t clen = summa_scheme_utf8_decode_one(s->value + i, s->length - i, &cp);
        i += clen;
        uint32_t mapped[3];
        size_t   mn = 0;
        if (mode == 0) {
            mn = summa_scheme_char_to_upper_full(cp, mapped);
        } else if (mode == 1) {
            const bool final_sigma = prev_alpha && !summa_scheme_is_word_cased_next(s->value, s->length, i);
            mn                     = summa_scheme_char_to_lower_full(cp, final_sigma, mapped);
        } else {
            mn = summa_scheme_char_to_fold_full(cp, mapped);
        }
        for (size_t k = 0; k < mn; k++) {
            summa_scheme_buf_push_cp(&buf, &len, &cap, mapped[k]);
        }
        prev_alpha = summa_scheme_char_is_alphabetic(cp);
    }
    *out = (SummaSchemeValue){.type         = SummaSchemeStringType,
                              .value.string = {.value = summa_scheme_string_make_n(buf ? buf : "", len)}};
    free(buf);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_string_upcase([[maybe_unused]] const SummaSchemeEnvironment env,
                                                           const SummaList                               args,
                                                           SummaSchemeValue*                             out) {
    return summa_scheme_string_casemap_impl("string-upcase", 0, args, out);
}
static SummaSchemeError summa_scheme_builtin_string_downcase([[maybe_unused]] const SummaSchemeEnvironment env,
                                                             const SummaList                               args,
                                                             SummaSchemeValue*                             out) {
    return summa_scheme_string_casemap_impl("string-downcase", 1, args, out);
}
static SummaSchemeError summa_scheme_builtin_string_foldcase([[maybe_unused]] const SummaSchemeEnvironment env,
                                                             const SummaList                               args,
                                                             SummaSchemeValue*                             out) {
    return summa_scheme_string_casemap_impl("string-foldcase", 2, args, out);
}

static SummaSchemeError summa_scheme_builtin_string_copy([[maybe_unused]] const SummaSchemeEnvironment env,
                                                         const SummaList                               args,
                                                         SummaSchemeValue*                             out) {
    if (args->length < 1 || args->length > 3) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "string-copy - expects 1 to 3 arguments, got %zu", args->length);
        return summa_make_error(ERROR_MESSAGE);
    }
    const SummaSchemeError err = summa_scheme_require_type("string-copy", args, 0, SummaSchemeStringType);
    if (err.had) {
        return err;
    }
    const SummaString      str    = args->value[0].value.string.value;
    const size_t           cp_len = summa_scheme_utf8_len(str->value, str->length);
    size_t                 start = 0, end = cp_len;
    const SummaSchemeError rerr = summa_scheme_slice_range("string-copy", args, 1u, cp_len, &start, &end);
    if (rerr.had) {
        return rerr;
    }
    const size_t bs = summa_scheme_utf8_offset(str->value, str->length, start);
    const size_t be = bs + summa_scheme_utf8_offset(str->value + bs, str->length - bs, end - start);
    *out = (SummaSchemeValue){.type         = SummaSchemeStringType,
                              .value.string = {.value = summa_scheme_string_make_n(str->value + bs, be - bs)}};
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_string_copy_bang([[maybe_unused]] const SummaSchemeEnvironment env,
                                                              const SummaList                               args,
                                                              SummaSchemeValue*                             out) {
    if (args->length < 3 || args->length > 5) {
        snprintf(
            ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "string-copy! - expects 3 to 5 arguments, got %zu", args->length);
        return summa_make_error(ERROR_MESSAGE);
    }
    SummaSchemeError err = summa_scheme_require_type("string-copy!", args, 0, SummaSchemeStringType);
    if (!err.had) {
        err = summa_scheme_require_type("string-copy!", args, 1, SummaSchemeIntegerType);
    }
    if (!err.had) {
        err = summa_scheme_require_type("string-copy!", args, 2, SummaSchemeStringType);
    }
    if (err.had) {
        return err;
    }

    const SummaString to      = args->value[0].value.string.value;
    const int64_t     at_i    = args->value[1].value.integer.value;
    const SummaString from    = args->value[2].value.string.value;
    const size_t      to_cp   = summa_scheme_utf8_len(to->value, to->length);
    const size_t      from_cp = summa_scheme_utf8_len(from->value, from->length);
    size_t            start = 0, end = from_cp;
    err = summa_scheme_slice_range("string-copy!", args, 3u, from_cp, &start, &end);
    if (err.had) {
        return err;
    }
    const size_t count = end - start;
    if (at_i < 0 || (size_t)at_i + count > to_cp) {
        return summa_make_error("string-copy! - destination range out of bounds");
    }
    const size_t at     = (size_t)at_i;
    const size_t from_b = summa_scheme_utf8_offset(from->value, from->length, start);
    const size_t from_e = from_b + summa_scheme_utf8_offset(from->value + from_b, from->length - from_b, count);
    const size_t to_b   = summa_scheme_utf8_offset(to->value, to->length, at);
    const size_t to_e   = to_b + summa_scheme_utf8_offset(to->value + to_b, to->length - to_b, count);
    summa_scheme_string_splice_bytes(to, to_b, to_e, from->value + from_b, from_e - from_b);
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_string_fill([[maybe_unused]] const SummaSchemeEnvironment env,
                                                         const SummaList                               args,
                                                         SummaSchemeValue*                             out) {
    if (args->length < 2 || args->length > 4) {
        snprintf(
            ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "string-fill! - expects 2 to 4 arguments, got %zu", args->length);
        return summa_make_error(ERROR_MESSAGE);
    }
    SummaSchemeError err = summa_scheme_require_type("string-fill!", args, 0, SummaSchemeStringType);
    if (!err.had) {
        err = summa_scheme_require_type("string-fill!", args, 1, SummaSchemeCharacterType);
    }
    if (err.had) {
        return err;
    }
    const SummaString s      = args->value[0].value.string.value;
    const size_t      cp_len = summa_scheme_utf8_len(s->value, s->length);
    size_t            start = 0, end = cp_len;
    err = summa_scheme_slice_range("string-fill!", args, 2u, cp_len, &start, &end);
    if (err.had) {
        return err;
    }
    char         utf8[4];
    const size_t clen  = summa_scheme_utf8_encode(args->value[1].value.character.value, utf8);
    const size_t count = end - start;
    char*        fill  = (count * clen) > 0 ? malloc(count * clen) : nullptr;
    for (size_t i = 0; i < count; i++) {
        memcpy(fill + i * clen, utf8, clen);
    }
    const size_t bs = summa_scheme_utf8_offset(s->value, s->length, start);
    const size_t be = bs + summa_scheme_utf8_offset(s->value + bs, s->length - bs, count);
    summa_scheme_string_splice_bytes(s, bs, be, fill, count * clen);
    free(fill);
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_string_to_list([[maybe_unused]] const SummaSchemeEnvironment env,
                                                            const SummaList                               args,
                                                            SummaSchemeValue*                             out) {
    if (args->length < 1 || args->length > 3) {
        snprintf(
            ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "string->list - expects 1 to 3 arguments, got %zu", args->length);
        return summa_make_error(ERROR_MESSAGE);
    }
    const SummaSchemeError err = summa_scheme_require_type("string->list", args, 0, SummaSchemeStringType);
    if (err.had) {
        return err;
    }
    const SummaString      s      = args->value[0].value.string.value;
    const size_t           cp_len = summa_scheme_utf8_len(s->value, s->length);
    size_t                 start = 0, end = cp_len;
    const SummaSchemeError rerr = summa_scheme_slice_range("string->list", args, 1u, cp_len, &start, &end);
    if (rerr.had) {
        return rerr;
    }
    const size_t      count = end - start;
    SummaSchemeValue* items = count > 0 ? malloc(count * sizeof(SummaSchemeValue)) : nullptr;
    size_t            pos   = summa_scheme_utf8_offset(s->value, s->length, start);
    for (size_t i = 0; i < count; i++) {
        uint32_t cp = 0;
        pos += summa_scheme_utf8_decode_one(s->value + pos, s->length - pos, &cp);
        items[i] = summa_make_scheme_character(cp);
    }
    *out = summa_scheme_list_from_array(items, count);
    free(items);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_list_to_string([[maybe_unused]] const SummaSchemeEnvironment env,
                                                            const SummaList                               args,
                                                            SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity("list->string", args, 1);
    if (err.had) {
        return err;
    }
    SummaSchemeFormView    view = {};
    const SummaSchemeError verr = summa_scheme_flatten_list_view(&args->value[0],
                                                                 &view,
                                                                 nullptr,
                                                                 "list->string - circular list",
                                                                 "list->string - argument must be a proper list");
    if (verr.had) {
        return verr;
    }
    char*  buf = nullptr;
    size_t len = 0;
    size_t cap = 0;
    for (size_t i = 0; i < view.length; i++) {
        if (view.ptrs[i]->type != SummaSchemeCharacterType) {
            summa_scheme_form_view_dispose(&view);
            free(buf);
            return summa_make_error("list->string - list elements must be characters");
        }
        summa_scheme_buf_push_cp(&buf, &len, &cap, view.ptrs[i]->value.character.value);
    }
    summa_scheme_form_view_dispose(&view);
    *out = (SummaSchemeValue){.type         = SummaSchemeStringType,
                              .value.string = {.value = summa_scheme_string_make_n(buf ? buf : "", len)}};
    free(buf);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_string_to_utf8([[maybe_unused]] const SummaSchemeEnvironment env,
                                                            const SummaList                               args,
                                                            SummaSchemeValue*                             out) {
    if (args->length < 1 || args->length > 3) {
        snprintf(
            ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "string->utf8 - expects 1 to 3 arguments, got %zu", args->length);
        return summa_make_error(ERROR_MESSAGE);
    }
    const SummaSchemeError err = summa_scheme_require_type("string->utf8", args, 0, SummaSchemeStringType);
    if (err.had) {
        return err;
    }
    const SummaString      s      = args->value[0].value.string.value;
    const size_t           cp_len = summa_scheme_utf8_len(s->value, s->length);
    size_t                 start = 0, end = cp_len;
    const SummaSchemeError rerr = summa_scheme_slice_range("string->utf8", args, 1u, cp_len, &start, &end);
    if (rerr.had) {
        return rerr;
    }
    const size_t bs = summa_scheme_utf8_offset(s->value, s->length, start);
    const size_t be = bs + summa_scheme_utf8_offset(s->value + bs, s->length - bs, end - start);
    *out            = summa_make_scheme_bytevector(
        summa_scheme_bytevector_make_from_bytes((const uint8_t*)(s->value + bs), be - bs));
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_utf8_to_string([[maybe_unused]] const SummaSchemeEnvironment env,
                                                            const SummaList                               args,
                                                            SummaSchemeValue*                             out) {
    if (args->length < 1 || args->length > 3) {
        snprintf(
            ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "utf8->string - expects 1 to 3 arguments, got %zu", args->length);
        return summa_make_error(ERROR_MESSAGE);
    }
    const SummaSchemeError err = summa_scheme_require_type("utf8->string", args, 0, SummaSchemeBytevectorType);
    if (err.had) {
        return err;
    }
    const SummaSchemeBytevectorData bv    = args->value[0].value.bytevector.value;
    size_t                          start = 0, end = bv->length;
    const SummaSchemeError rerr = summa_scheme_slice_range("utf8->string", args, 1u, bv->length, &start, &end);
    if (rerr.had) {
        return rerr;
    }
    const char*  bytes = (const char*)(bv->data + start);
    const size_t len   = end - start;
    size_t       pos   = 0;
    while (pos < len) {
        uint32_t cp   = 0;
        size_t   clen = 0;
        if (!summa_scheme_utf8_decode_strict(bytes + pos, len - pos, &cp, &clen)) {
            return summa_make_error("utf8->string - invalid UTF-8 byte sequence");
        }
        pos += clen;
    }
    *out = (SummaSchemeValue){.type         = SummaSchemeStringType,
                              .value.string = {.value = summa_scheme_string_make_n(bytes, len)}};
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_boolean_eq([[maybe_unused]] const SummaSchemeEnvironment env,
                                                        const SummaList                               args,
                                                        SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_min_arity("boolean=?", args, 2);
    if (err.had) {
        return err;
    }
    for (size_t i = 0; i < args->length; i++) {
        const SummaSchemeError terr = summa_scheme_require_type("boolean=?", args, i, SummaSchemeBooleanType);
        if (terr.had) {
            return terr;
        }
    }
    const bool first = args->value[0].value.boolean.value;
    for (size_t i = 1; i < args->length; i++) {
        if (args->value[i].value.boolean.value != first) {
            *out = summa_make_scheme_boolean(false);
            return summa_success();
        }
    }
    *out = summa_make_scheme_boolean(true);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_symbol_eq([[maybe_unused]] const SummaSchemeEnvironment env,
                                                       const SummaList                               args,
                                                       SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_min_arity("symbol=?", args, 2);
    if (err.had) {
        return err;
    }
    for (size_t i = 0; i < args->length; i++) {
        const SummaSchemeError terr = summa_scheme_require_type("symbol=?", args, i, SummaSchemeSymbolType);
        if (terr.had) {
            return terr;
        }
    }
    const SummaSchemeSymbolName first = args->value[0].value.symbol.value;
    for (size_t i = 1; i < args->length; i++) {
        if (args->value[i].value.symbol.value != first) {
            *out = summa_make_scheme_boolean(false);
            return summa_success();
        }
    }
    *out = summa_make_scheme_boolean(true);
    return summa_success();
}

static SummaSchemeError summa_scheme_char_cmp_impl(
    const char* name, SummaSchemeOrderOp op, bool ci, const SummaList args, SummaSchemeValue* out) {
    SummaSchemeError err = summa_scheme_require_min_arity(name, args, 2);
    if (err.had) {
        return err;
    }
    for (size_t i = 0; i < args->length; i++) {
        err = summa_scheme_require_type(name, args, i, SummaSchemeCharacterType);
        if (err.had) {
            return err;
        }
    }
    for (size_t i = 1; i < args->length; i++) {
        uint32_t a = args->value[i - 1].value.character.value;
        uint32_t b = args->value[i].value.character.value;
        if (ci) {
            a = summa_scheme_char_foldcase(a);
            b = summa_scheme_char_foldcase(b);
        }
        bool ok = false;
        switch (op) {
        case SUMMA_SCHEME_ORDER_EQ:
            ok = (a == b);
            break;
        case SUMMA_SCHEME_ORDER_LT:
            ok = (a < b);
            break;
        case SUMMA_SCHEME_ORDER_GT:
            ok = (a > b);
            break;
        case SUMMA_SCHEME_ORDER_LE:
            ok = (a <= b);
            break;
        case SUMMA_SCHEME_ORDER_GE:
            ok = (a >= b);
            break;
        }
        if (!ok) {
            *out = summa_make_scheme_boolean(false);
            return summa_success();
        }
    }
    *out = summa_make_scheme_boolean(true);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_char_eq([[maybe_unused]] const SummaSchemeEnvironment env,
                                                     const SummaList                               args,
                                                     SummaSchemeValue*                             out) {
    return summa_scheme_char_cmp_impl("char=?", SUMMA_SCHEME_ORDER_EQ, false, args, out);
}
static SummaSchemeError summa_scheme_builtin_char_lt([[maybe_unused]] const SummaSchemeEnvironment env,
                                                     const SummaList                               args,
                                                     SummaSchemeValue*                             out) {
    return summa_scheme_char_cmp_impl("char<?", SUMMA_SCHEME_ORDER_LT, false, args, out);
}
static SummaSchemeError summa_scheme_builtin_char_gt([[maybe_unused]] const SummaSchemeEnvironment env,
                                                     const SummaList                               args,
                                                     SummaSchemeValue*                             out) {
    return summa_scheme_char_cmp_impl("char>?", SUMMA_SCHEME_ORDER_GT, false, args, out);
}
static SummaSchemeError summa_scheme_builtin_char_le([[maybe_unused]] const SummaSchemeEnvironment env,
                                                     const SummaList                               args,
                                                     SummaSchemeValue*                             out) {
    return summa_scheme_char_cmp_impl("char<=?", SUMMA_SCHEME_ORDER_LE, false, args, out);
}
static SummaSchemeError summa_scheme_builtin_char_ge([[maybe_unused]] const SummaSchemeEnvironment env,
                                                     const SummaList                               args,
                                                     SummaSchemeValue*                             out) {
    return summa_scheme_char_cmp_impl("char>=?", SUMMA_SCHEME_ORDER_GE, false, args, out);
}
static SummaSchemeError summa_scheme_builtin_char_ci_eq([[maybe_unused]] const SummaSchemeEnvironment env,
                                                        const SummaList                               args,
                                                        SummaSchemeValue*                             out) {
    return summa_scheme_char_cmp_impl("char-ci=?", SUMMA_SCHEME_ORDER_EQ, true, args, out);
}
static SummaSchemeError summa_scheme_builtin_char_ci_lt([[maybe_unused]] const SummaSchemeEnvironment env,
                                                        const SummaList                               args,
                                                        SummaSchemeValue*                             out) {
    return summa_scheme_char_cmp_impl("char-ci<?", SUMMA_SCHEME_ORDER_LT, true, args, out);
}
static SummaSchemeError summa_scheme_builtin_char_ci_gt([[maybe_unused]] const SummaSchemeEnvironment env,
                                                        const SummaList                               args,
                                                        SummaSchemeValue*                             out) {
    return summa_scheme_char_cmp_impl("char-ci>?", SUMMA_SCHEME_ORDER_GT, true, args, out);
}
static SummaSchemeError summa_scheme_builtin_char_ci_le([[maybe_unused]] const SummaSchemeEnvironment env,
                                                        const SummaList                               args,
                                                        SummaSchemeValue*                             out) {
    return summa_scheme_char_cmp_impl("char-ci<=?", SUMMA_SCHEME_ORDER_LE, true, args, out);
}
static SummaSchemeError summa_scheme_builtin_char_ci_ge([[maybe_unused]] const SummaSchemeEnvironment env,
                                                        const SummaList                               args,
                                                        SummaSchemeValue*                             out) {
    return summa_scheme_char_cmp_impl("char-ci>=?", SUMMA_SCHEME_ORDER_GE, true, args, out);
}

static SummaSchemeError
summa_scheme_builtin_char_pred(const char* name, bool (*pred)(uint32_t), const SummaList args, SummaSchemeValue* out) {
    const SummaSchemeError err = summa_scheme_require_arity_of_type(name, args, 1, SummaSchemeCharacterType);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_boolean(pred(args->value[0].value.character.value));
    return summa_success();
}

static bool summa_scheme_char_is_numeric_pred(uint32_t cp) {
    return summa_scheme_char_digit_value(cp) >= 0;
}

static SummaSchemeError summa_scheme_builtin_char_alphabetic([[maybe_unused]] const SummaSchemeEnvironment env,
                                                             const SummaList                               args,
                                                             SummaSchemeValue*                             out) {
    return summa_scheme_builtin_char_pred("char-alphabetic?", summa_scheme_char_is_alphabetic, args, out);
}
static SummaSchemeError summa_scheme_builtin_char_numeric([[maybe_unused]] const SummaSchemeEnvironment env,
                                                          const SummaList                               args,
                                                          SummaSchemeValue*                             out) {
    return summa_scheme_builtin_char_pred("char-numeric?", summa_scheme_char_is_numeric_pred, args, out);
}
static SummaSchemeError summa_scheme_builtin_char_whitespace([[maybe_unused]] const SummaSchemeEnvironment env,
                                                             const SummaList                               args,
                                                             SummaSchemeValue*                             out) {
    return summa_scheme_builtin_char_pred("char-whitespace?", summa_scheme_char_is_whitespace, args, out);
}
static SummaSchemeError summa_scheme_builtin_char_upper([[maybe_unused]] const SummaSchemeEnvironment env,
                                                        const SummaList                               args,
                                                        SummaSchemeValue*                             out) {
    return summa_scheme_builtin_char_pred("char-upper-case?", summa_scheme_char_is_upper, args, out);
}
static SummaSchemeError summa_scheme_builtin_char_lower([[maybe_unused]] const SummaSchemeEnvironment env,
                                                        const SummaList                               args,
                                                        SummaSchemeValue*                             out) {
    return summa_scheme_builtin_char_pred("char-lower-case?", summa_scheme_char_is_lower, args, out);
}

static SummaSchemeError summa_scheme_builtin_char_map(const char* name,
                                                      uint32_t (*fn)(uint32_t),
                                                      const SummaList   args,
                                                      SummaSchemeValue* out) {
    const SummaSchemeError err = summa_scheme_require_arity_of_type(name, args, 1, SummaSchemeCharacterType);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_character(fn(args->value[0].value.character.value));
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_char_upcase([[maybe_unused]] const SummaSchemeEnvironment env,
                                                         const SummaList                               args,
                                                         SummaSchemeValue*                             out) {
    return summa_scheme_builtin_char_map("char-upcase", summa_scheme_char_upcase, args, out);
}
static SummaSchemeError summa_scheme_builtin_char_downcase([[maybe_unused]] const SummaSchemeEnvironment env,
                                                           const SummaList                               args,
                                                           SummaSchemeValue*                             out) {
    return summa_scheme_builtin_char_map("char-downcase", summa_scheme_char_downcase, args, out);
}
static SummaSchemeError summa_scheme_builtin_char_foldcase([[maybe_unused]] const SummaSchemeEnvironment env,
                                                           const SummaList                               args,
                                                           SummaSchemeValue*                             out) {
    return summa_scheme_builtin_char_map("char-foldcase", summa_scheme_char_foldcase, args, out);
}

static SummaSchemeError summa_scheme_builtin_digit_value([[maybe_unused]] const SummaSchemeEnvironment env,
                                                         const SummaList                               args,
                                                         SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity_of_type("digit-value", args, 1, SummaSchemeCharacterType);
    if (err.had) {
        return err;
    }
    const int d = summa_scheme_char_digit_value(args->value[0].value.character.value);
    *out        = d >= 0 ? summa_make_scheme_integer(d) : summa_make_scheme_boolean(false);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_integer_to_char([[maybe_unused]] const SummaSchemeEnvironment env,
                                                             const SummaList                               args,
                                                             SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity_of_type("integer->char", args, 1, SummaSchemeIntegerType);
    if (err.had) {
        return err;
    }
    const int64_t code = args->value[0].value.integer.value;
    if (code < 0 || !summa_scheme_scalar_valid((uint32_t)code)) {
        snprintf(ERROR_MESSAGE,
                 ERROR_MESSAGE_LENGTH,
                 "integer->char - code point %" PRId64 " is not a valid Unicode scalar value",
                 code);
        return summa_make_error(ERROR_MESSAGE);
    }
    *out = summa_make_scheme_character((uint32_t)code);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_number_to_string([[maybe_unused]] const SummaSchemeEnvironment env,
                                                              const SummaList                               args,
                                                              SummaSchemeValue*                             out) {
    if (args->length < 1 || args->length > 2) {
        snprintf(
            ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "number->string - expects 1 or 2 argument(s), got %zu", args->length);
        return summa_make_error(ERROR_MESSAGE);
    }
    if (!summa_scheme_is_number(&args->value[0])) {
        return summa_make_error("number->string - expects numeric argument");
    }
    int radix = 10;
    if (args->length == 2) {
        const SummaSchemeError rerr = summa_scheme_require_type("number->string", args, 1, SummaSchemeIntegerType);
        if (rerr.had) {
            return rerr;
        }
        const int64_t rv = args->value[1].value.integer.value;
        if (rv != 2 && rv != 8 && rv != 10 && rv != 16) {
            return summa_make_error("number->string - radix must be 2, 8, 10, or 16");
        }
        radix = (int)rv;
    }
    char* ns = summa_scheme_number_to_cstr(&args->value[0], radix);
    if (!ns) {
        return summa_make_error("number->string - non-decimal radix requires exact number");
    }
    *out = summa_make_scheme_string(ns);
    free(ns);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_string_to_number([[maybe_unused]] const SummaSchemeEnvironment env,
                                                              const SummaList                               args,
                                                              SummaSchemeValue*                             out) {
    if (args->length < 1 || args->length > 2) {
        snprintf(
            ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "string->number - expects 1 or 2 argument(s), got %zu", args->length);
        return summa_make_error(ERROR_MESSAGE);
    }
    const SummaSchemeError err = summa_scheme_require_type("string->number", args, 0, SummaSchemeStringType);
    if (err.had) {
        return err;
    }
    int radix = 10;
    if (args->length == 2) {
        const SummaSchemeError rerr = summa_scheme_require_type("string->number", args, 1, SummaSchemeIntegerType);
        if (rerr.had) {
            return rerr;
        }
        const int64_t rv = args->value[1].value.integer.value;
        if (rv != 2 && rv != 8 && rv != 10 && rv != 16) {
            return summa_make_error("string->number - radix must be 2, 8, 10, or 16");
        }
        radix = (int)rv;
    }
    const SummaString s = args->value[0].value.string.value;
    if (!s || memchr(s->value, '\0', s->length) != nullptr) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    bool             bp  = false;
    SummaSchemeValue val = {};
    if (summa_scheme_parse_number(s->value, s->length, radix, &bp, &val)) {
        *out = val;
    } else {
        *out = summa_make_scheme_boolean(false);
    }
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_symbol_to_string([[maybe_unused]] const SummaSchemeEnvironment env,
                                                              const SummaList                               args,
                                                              SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity_of_type("symbol->string", args, 1, SummaSchemeSymbolType);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_string(args->value[0].value.symbol.value->value);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_string_to_symbol([[maybe_unused]] const SummaSchemeEnvironment env,
                                                              const SummaList                               args,
                                                              SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity_of_type("string->symbol", args, 1, SummaSchemeStringType);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_symbol(args->value[0].value.string.value->value);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_length([[maybe_unused]] const SummaSchemeEnvironment env,
                                                    const SummaList                               args,
                                                    SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity("length", args, 1);
    if (err.had) {
        return err;
    }
    size_t len = 0;
    if (!summa_scheme_is_proper_list(&args->value[0], &len)) {
        if (args->value[0].type != SummaSchemePairType && args->value[0].type != SummaSchemeNullType) {
            snprintf(ERROR_MESSAGE,
                     ERROR_MESSAGE_LENGTH,
                     "length - argument 1 must be list, got %s",
                     summa_scheme_type_name(args->value[0].type));
            return summa_make_error(ERROR_MESSAGE);
        }
        return summa_make_error("length - argument 1 must be a proper non-circular list");
    }
    *out = summa_make_scheme_integer((int64_t)len);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_append([[maybe_unused]] const SummaSchemeEnvironment env,
                                                    const SummaList                               args,
                                                    SummaSchemeValue*                             out) {
    if (args->length == 0) {
        *out = summa_make_scheme_null();
        return summa_success();
    }
    if (args->length == 1) {
        return summa_scheme_value_copy(out, &args->value[0]);
    }

    SummaList_t collected;
    summa_list_init_with_capacity(&collected, 0);
    for (size_t i = 0; i + 1 < args->length; i++) {
        SummaSchemeFormView view = {};
        SummaSchemeError    verr = summa_scheme_flatten_list_view(
            &args->value[i], &view, nullptr, "append - circular list", "append - expected proper list");
        if (verr.had) {
            if (args->value[i].type != SummaSchemePairType && args->value[i].type != SummaSchemeNullType) {
                snprintf(ERROR_MESSAGE,
                         ERROR_MESSAGE_LENGTH,
                         "append - argument %zu must be list, got %s",
                         i + 1,
                         summa_scheme_type_name(args->value[i].type));
                for (size_t k = 0; k < collected.length; k++) {
                    summa_scheme_value_free(&collected.value[k]);
                }
                summa_list_dispose(&collected);
                return summa_make_error(ERROR_MESSAGE);
            }
            for (size_t k = 0; k < collected.length; k++) {
                summa_scheme_value_free(&collected.value[k]);
            }
            summa_list_dispose(&collected);
            return verr;
        }
        for (size_t j = 0; j < view.length; j++) {
            SummaSchemeValue el = {};
            summa_scheme_value_copy(&el, view.ptrs[j]);
            summa_list_push(&collected, &el);
        }
        summa_scheme_form_view_dispose(&view);
    }

    SummaSchemeValue acc = {};
    summa_scheme_value_copy(&acc, &args->value[args->length - 1]);
    for (size_t i = collected.length; i > 0; i--) {
        acc = summa_scheme_pair_make(collected.value[i - 1], acc);
    }
    summa_list_dispose(&collected);
    *out = acc;
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_list_tail([[maybe_unused]] const SummaSchemeEnvironment env,
                                                       const SummaList                               args,
                                                       SummaSchemeValue*                             out) {
    SummaSchemeError err = summa_scheme_require_arity("list-tail", args, 2);
    if (err.had) {
        return err;
    }
    if ((err = summa_scheme_require_type("list-tail", args, 1, SummaSchemeIntegerType)).had) {
        return err;
    }
    const int64_t k = args->value[1].value.integer.value;
    if (k < 0) {
        return summa_make_error("list-tail - index must be non-negative");
    }
    const SummaSchemeValue* cur = &args->value[0];
    for (int64_t i = 0; i < k; i++) {
        if (cur->type != SummaSchemePairType || !cur->value.pair) {
            snprintf(ERROR_MESSAGE,
                     ERROR_MESSAGE_LENGTH,
                     "list-tail - index %" PRId64 " is out of range for a list of length %" PRId64,
                     k,
                     i);
            return summa_make_error(ERROR_MESSAGE);
        }
        cur = &cur->value.pair->cdr;
    }
    return summa_scheme_value_copy(out, cur);
}

static SummaSchemeError summa_scheme_builtin_list_ref([[maybe_unused]] const SummaSchemeEnvironment env,
                                                      const SummaList                               args,
                                                      SummaSchemeValue*                             out) {
    SummaSchemeError err = summa_scheme_require_arity("list-ref", args, 2);
    if (err.had) {
        return err;
    }
    if ((err = summa_scheme_require_type("list-ref", args, 1, SummaSchemeIntegerType)).had) {
        return err;
    }
    const int64_t idx = args->value[1].value.integer.value;
    if (idx < 0) {
        size_t len = 0;
        summa_scheme_is_proper_list(&args->value[0], &len);
        snprintf(ERROR_MESSAGE,
                 ERROR_MESSAGE_LENGTH,
                 "list-ref - index %" PRId64 " is out of range for a list of length %zu",
                 idx,
                 len);
        return summa_make_error(ERROR_MESSAGE);
    }
    const SummaSchemeValue* cur = &args->value[0];
    int64_t                 pos = 0;
    while (cur->type == SummaSchemePairType && cur->value.pair) {
        if (pos == idx) {
            return summa_scheme_value_copy(out, &cur->value.pair->car);
        }
        cur = &cur->value.pair->cdr;
        pos++;
    }
    if (cur->type != SummaSchemeNullType && pos == 0) {
        snprintf(ERROR_MESSAGE,
                 ERROR_MESSAGE_LENGTH,
                 "list-ref - argument 1 must be list, got %s",
                 summa_scheme_type_name(args->value[0].type));
        return summa_make_error(ERROR_MESSAGE);
    }
    snprintf(ERROR_MESSAGE,
             ERROR_MESSAGE_LENGTH,
             "list-ref - index %" PRId64 " is out of range for a list of length %" PRId64,
             idx,
             pos);
    return summa_make_error(ERROR_MESSAGE);
}

static SummaSchemeError summa_scheme_builtin_list_set([[maybe_unused]] const SummaSchemeEnvironment env,
                                                      const SummaList                               args,
                                                      SummaSchemeValue*                             out) {
    SummaSchemeError err = summa_scheme_require_arity("list-set!", args, 3);
    if (err.had) {
        return err;
    }
    if ((err = summa_scheme_require_type("list-set!", args, 1, SummaSchemeIntegerType)).had) {
        return err;
    }
    const int64_t idx = args->value[1].value.integer.value;
    if (idx < 0) {
        return summa_make_error("list-set! - index must be non-negative");
    }
    const SummaSchemeValue* cur = &args->value[0];
    int64_t                 pos = 0;
    while (cur->type == SummaSchemePairType && cur->value.pair) {
        if (pos == idx) {
            SummaSchemeValue copy = {};
            summa_scheme_value_copy(&copy, &args->value[2]);
            summa_scheme_value_free(&cur->value.pair->car);
            cur->value.pair->car = copy;
            *out                 = summa_scheme_unspecified();
            return summa_success();
        }
        cur = &cur->value.pair->cdr;
        pos++;
    }
    return summa_make_error("list-set! - index out of range");
}

static SummaSchemeError summa_scheme_builtin_list_copy([[maybe_unused]] const SummaSchemeEnvironment env,
                                                       const SummaList                               args,
                                                       SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity("list-copy", args, 1);
    if (err.had) {
        return err;
    }
    if (args->value[0].type != SummaSchemePairType) {
        return summa_scheme_value_copy(out, &args->value[0]);
    }
    SummaSchemeFormView     view = {};
    const SummaSchemeValue* tail = nullptr;
    const SummaSchemeError  verr = summa_scheme_flatten_list_view(
        &args->value[0], &view, &tail, "list-copy - circular list", "list-copy - invalid list");
    if (verr.had) {
        return verr;
    }
    SummaSchemeValue acc = {};
    summa_scheme_value_copy(&acc, tail);
    for (size_t i = view.length; i > 0; i--) {
        SummaSchemeValue el = {};
        summa_scheme_value_copy(&el, view.ptrs[i - 1]);
        acc = summa_scheme_pair_make(el, acc);
    }
    summa_scheme_form_view_dispose(&view);
    *out = acc;
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_reverse([[maybe_unused]] const SummaSchemeEnvironment env,
                                                     const SummaList                               args,
                                                     SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity("reverse", args, 1);
    if (err.had) {
        return err;
    }
    SummaSchemeFormView    view = {};
    const SummaSchemeError verr = summa_scheme_flatten_list_view(
        &args->value[0], &view, nullptr, "reverse - circular list", "reverse - argument 1 must be a proper list");
    if (verr.had) {
        if (args->value[0].type != SummaSchemePairType && args->value[0].type != SummaSchemeNullType) {
            snprintf(ERROR_MESSAGE,
                     ERROR_MESSAGE_LENGTH,
                     "reverse - argument 1 must be list, got %s",
                     summa_scheme_type_name(args->value[0].type));
            return summa_make_error(ERROR_MESSAGE);
        }
        return verr;
    }
    SummaSchemeValue acc = summa_make_scheme_null();
    for (size_t i = 0; i < view.length; i++) {
        SummaSchemeValue el = {};
        summa_scheme_value_copy(&el, view.ptrs[i]);
        acc = summa_scheme_pair_make(el, acc);
    }
    summa_scheme_form_view_dispose(&view);
    *out = acc;
    return summa_success();
}

typedef enum {
    SUMMA_MATCH_EQ,
    SUMMA_MATCH_EQV,
    SUMMA_MATCH_EQUAL,
    SUMMA_MATCH_CUSTOM,
} SummaSchemeMatchKind;

static SummaSchemeError summa_scheme_match_values(const SummaSchemeEnvironment env,
                                                  SummaSchemeMatchKind         kind,
                                                  const SummaSchemeProcedure*  cmp_proc,
                                                  const SummaSchemeValue*      target,
                                                  const SummaSchemeValue*      cand,
                                                  bool*                        out_matched) {
    switch (kind) {
    case SUMMA_MATCH_EQ:
    case SUMMA_MATCH_EQV:
        *out_matched = summa_scheme_value_eq(target, cand);
        return summa_success();
    case SUMMA_MATCH_EQUAL:
        *out_matched = summa_scheme_value_equals(target, cand);
        return summa_success();
    case SUMMA_MATCH_CUSTOM: {
        SummaList_t cargs;
        summa_list_init_with_capacity(&cargs, 2);
        SummaSchemeValue a0 = {};
        SummaSchemeValue a1 = {};
        summa_scheme_value_copy(&a0, target);
        summa_scheme_value_copy(&a1, cand);
        summa_list_push(&cargs, &a0);
        summa_list_push(&cargs, &a1);
        SummaSchemeValue       res = {};
        const SummaSchemeError err = summa_scheme_call_procedure(env, *cmp_proc, &cargs, &res);
        summa_scheme_argument_list_dispose(&cargs);
        if (err.had) {
            return err;
        }
        *out_matched = summa_scheme_truthy(&res);
        summa_scheme_value_free(&res);
        return summa_success();
    }
    }
    *out_matched = false;
    return summa_success();
}

static SummaSchemeError summa_scheme_member_impl(const char*                  name,
                                                 SummaSchemeMatchKind         default_kind,
                                                 bool                         allow_custom,
                                                 const SummaSchemeEnvironment env,
                                                 const SummaList              args,
                                                 SummaSchemeValue*            out) {
    if (allow_custom) {
        if (args->length < 2 || args->length > 3) {
            snprintf(
                ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - expects 2 or 3 argument(s), got %zu", name, args->length);
            return summa_make_error(ERROR_MESSAGE);
        }
    } else {
        const SummaSchemeError err = summa_scheme_require_arity(name, args, 2);
        if (err.had) {
            return err;
        }
    }

    const SummaSchemeProcedure* cmp = nullptr;
    if (args->length == 3) {
        if (args->value[2].type != SummaSchemeProcedureType) {
            snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - compare argument must be a procedure", name);
            return summa_make_error(ERROR_MESSAGE);
        }
        default_kind = SUMMA_MATCH_CUSTOM;
        cmp          = &args->value[2].value.procedure;
    }

    const SummaSchemeValue* slow         = &args->value[1];
    const SummaSchemeValue* fast         = &args->value[1];
    const SummaSchemeValue* cur          = &args->value[1];
    bool                    advance_slow = false;

    while (cur->type == SummaSchemePairType && cur->value.pair) {
        bool                   matched = false;
        const SummaSchemeError merr =
            summa_scheme_match_values(env, default_kind, cmp, &args->value[0], &cur->value.pair->car, &matched);
        if (merr.had) {
            return merr;
        }
        if (matched) {
            return summa_scheme_value_copy(out, cur);
        }
        cur = &cur->value.pair->cdr;
        if (fast->type == SummaSchemePairType && fast->value.pair) {
            fast = &fast->value.pair->cdr;
        }
        if (advance_slow) {
            if (slow->type == SummaSchemePairType && slow->value.pair) {
                slow = &slow->value.pair->cdr;
            }
            if (fast->type == SummaSchemePairType && slow->type == SummaSchemePairType &&
                fast->value.pair == slow->value.pair) {
                snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - circular list", name);
                return summa_make_error(ERROR_MESSAGE);
            }
        }
        advance_slow = !advance_slow;
    }

    if (cur->type != SummaSchemeNullType) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - expected proper list", name);
        return summa_make_error(ERROR_MESSAGE);
    }
    *out = summa_make_scheme_boolean(false);
    return summa_success();
}

static SummaSchemeError summa_scheme_assoc_impl(const char*                  name,
                                                SummaSchemeMatchKind         default_kind,
                                                bool                         allow_custom,
                                                const SummaSchemeEnvironment env,
                                                const SummaList              args,
                                                SummaSchemeValue*            out) {
    if (allow_custom) {
        if (args->length < 2 || args->length > 3) {
            snprintf(
                ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - expects 2 or 3 argument(s), got %zu", name, args->length);
            return summa_make_error(ERROR_MESSAGE);
        }
    } else {
        const SummaSchemeError err = summa_scheme_require_arity(name, args, 2);
        if (err.had) {
            return err;
        }
    }

    const SummaSchemeProcedure* cmp = nullptr;
    if (args->length == 3) {
        if (args->value[2].type != SummaSchemeProcedureType) {
            snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - compare argument must be a procedure", name);
            return summa_make_error(ERROR_MESSAGE);
        }
        default_kind = SUMMA_MATCH_CUSTOM;
        cmp          = &args->value[2].value.procedure;
    }

    const SummaSchemeValue* slow         = &args->value[1];
    const SummaSchemeValue* fast         = &args->value[1];
    const SummaSchemeValue* cur          = &args->value[1];
    bool                    advance_slow = false;

    while (cur->type == SummaSchemePairType && cur->value.pair) {
        const SummaSchemeValue* entry = &cur->value.pair->car;
        if (entry->type != SummaSchemePairType || !entry->value.pair) {
            snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - alist element must be a pair", name);
            return summa_make_error(ERROR_MESSAGE);
        }
        bool                   matched = false;
        const SummaSchemeError merr =
            summa_scheme_match_values(env, default_kind, cmp, &args->value[0], &entry->value.pair->car, &matched);
        if (merr.had) {
            return merr;
        }
        if (matched) {
            return summa_scheme_value_copy(out, entry);
        }
        cur = &cur->value.pair->cdr;
        if (fast->type == SummaSchemePairType && fast->value.pair) {
            fast = &fast->value.pair->cdr;
        }
        if (advance_slow) {
            if (slow->type == SummaSchemePairType && slow->value.pair) {
                slow = &slow->value.pair->cdr;
            }
            if (fast->type == SummaSchemePairType && slow->type == SummaSchemePairType &&
                fast->value.pair == slow->value.pair) {
                snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - circular list", name);
                return summa_make_error(ERROR_MESSAGE);
            }
        }
        advance_slow = !advance_slow;
    }

    if (cur->type != SummaSchemeNullType) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - expected proper alist", name);
        return summa_make_error(ERROR_MESSAGE);
    }
    *out = summa_make_scheme_boolean(false);
    return summa_success();
}

static SummaSchemeError
summa_scheme_builtin_memq(const SummaSchemeEnvironment env, const SummaList args, SummaSchemeValue* out) {
    return summa_scheme_member_impl("memq", SUMMA_MATCH_EQ, false, env, args, out);
}

static SummaSchemeError
summa_scheme_builtin_memv(const SummaSchemeEnvironment env, const SummaList args, SummaSchemeValue* out) {
    return summa_scheme_member_impl("memv", SUMMA_MATCH_EQV, false, env, args, out);
}

static SummaSchemeError
summa_scheme_builtin_member(const SummaSchemeEnvironment env, const SummaList args, SummaSchemeValue* out) {
    return summa_scheme_member_impl("member", SUMMA_MATCH_EQUAL, true, env, args, out);
}

static SummaSchemeError
summa_scheme_builtin_assq(const SummaSchemeEnvironment env, const SummaList args, SummaSchemeValue* out) {
    return summa_scheme_assoc_impl("assq", SUMMA_MATCH_EQ, false, env, args, out);
}

static SummaSchemeError
summa_scheme_builtin_assv(const SummaSchemeEnvironment env, const SummaList args, SummaSchemeValue* out) {
    return summa_scheme_assoc_impl("assv", SUMMA_MATCH_EQV, false, env, args, out);
}

static SummaSchemeError
summa_scheme_builtin_assoc(const SummaSchemeEnvironment env, const SummaList args, SummaSchemeValue* out) {
    return summa_scheme_assoc_impl("assoc", SUMMA_MATCH_EQUAL, true, env, args, out);
}

/* ── Vectors and bytevectors ────────────────────────────────────────────── */

static SummaSchemeError summa_scheme_builtin_make_vector([[maybe_unused]] const SummaSchemeEnvironment env,
                                                         const SummaList                               args,
                                                         SummaSchemeValue*                             out) {
    if (args->length < 1 || args->length > 2) {
        snprintf(
            ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "make-vector - expects 1 or 2 argument(s), got %zu", args->length);
        return summa_make_error(ERROR_MESSAGE);
    }
    const SummaSchemeError err = summa_scheme_require_type("make-vector", args, 0, SummaSchemeIntegerType);
    if (err.had) {
        return err;
    }
    const int64_t k = args->value[0].value.integer.value;
    if (k < 0) {
        return summa_make_error("make-vector - length must be non-negative");
    }
    const SummaSchemeValue fill = (args->length == 2) ? args->value[1] : summa_scheme_unspecified();
    const SummaList        vec  = summa_scheme_list_make_with_capacity((size_t)k);
    for (int64_t i = 0; i < k; i++) {
        SummaSchemeValue elem = {};
        summa_scheme_value_copy(&elem, &fill);
        summa_list_push(vec, &elem);
    }
    *out = summa_make_scheme_vector(vec);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_vector([[maybe_unused]] const SummaSchemeEnvironment env,
                                                    const SummaList                               args,
                                                    SummaSchemeValue*                             out) {
    const SummaList vec = summa_scheme_list_make_with_capacity(args->length);
    for (size_t i = 0; i < args->length; i++) {
        SummaSchemeValue elem = {};
        summa_scheme_value_copy(&elem, &args->value[i]);
        summa_list_push(vec, &elem);
    }
    *out = summa_make_scheme_vector(vec);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_vector_length([[maybe_unused]] const SummaSchemeEnvironment env,
                                                           const SummaList                               args,
                                                           SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity_of_type("vector-length", args, 1, SummaSchemeVectorType);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_integer(
        (int64_t)(args->value[0].value.vector.value ? args->value[0].value.vector.value->length : 0u));
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_vector_ref([[maybe_unused]] const SummaSchemeEnvironment env,
                                                        const SummaList                               args,
                                                        SummaSchemeValue*                             out) {
    SummaSchemeError err = summa_scheme_require_arity("vector-ref", args, 2);
    if (!err.had) {
        err = summa_scheme_require_type("vector-ref", args, 0, SummaSchemeVectorType);
    }
    if (!err.had) {
        err = summa_scheme_require_type("vector-ref", args, 1, SummaSchemeIntegerType);
    }
    if (err.had) {
        return err;
    }
    const SummaList vec = args->value[0].value.vector.value;
    const size_t    len = vec ? vec->length : 0u;
    const int64_t   k   = args->value[1].value.integer.value;
    if (k < 0 || (size_t)k >= len) {
        snprintf(
            ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "vector-ref - index %" PRId64 " out of range for length %zu", k, len);
        return summa_make_error(ERROR_MESSAGE);
    }
    return summa_scheme_value_copy(out, &vec->value[k]);
}

static SummaSchemeError summa_scheme_builtin_vector_set([[maybe_unused]] const SummaSchemeEnvironment env,
                                                        const SummaList                               args,
                                                        SummaSchemeValue*                             out) {
    SummaSchemeError err = summa_scheme_require_arity("vector-set!", args, 3);
    if (!err.had) {
        err = summa_scheme_require_type("vector-set!", args, 0, SummaSchemeVectorType);
    }
    if (!err.had) {
        err = summa_scheme_require_type("vector-set!", args, 1, SummaSchemeIntegerType);
    }
    if (err.had) {
        return err;
    }
    const SummaList vec = args->value[0].value.vector.value;
    const size_t    len = vec ? vec->length : 0u;
    const int64_t   k   = args->value[1].value.integer.value;
    if (k < 0 || (size_t)k >= len) {
        snprintf(ERROR_MESSAGE,
                 ERROR_MESSAGE_LENGTH,
                 "vector-set! - index %" PRId64 " out of range for length %zu",
                 k,
                 len);
        return summa_make_error(ERROR_MESSAGE);
    }
    SummaSchemeValue copy = {};
    summa_scheme_value_copy(&copy, &args->value[2]);
    summa_scheme_value_free(&vec->value[k]);
    vec->value[k] = copy;
    *out          = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_vector_to_list([[maybe_unused]] const SummaSchemeEnvironment env,
                                                            const SummaList                               args,
                                                            SummaSchemeValue*                             out) {
    if (args->length < 1 || args->length > 3) {
        snprintf(
            ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "vector->list - expects 1 to 3 arguments, got %zu", args->length);
        return summa_make_error(ERROR_MESSAGE);
    }
    const SummaSchemeError err = summa_scheme_require_type("vector->list", args, 0, SummaSchemeVectorType);
    if (err.had) {
        return err;
    }
    const SummaList        vec   = args->value[0].value.vector.value;
    const size_t           len   = vec ? vec->length : 0u;
    size_t                 start = 0, end = len;
    const SummaSchemeError rerr = summa_scheme_slice_range("vector->list", args, 1u, len, &start, &end);
    if (rerr.had) {
        return rerr;
    }
    SummaSchemeValue acc = summa_make_scheme_null();
    for (size_t i = end; i > start; i--) {
        SummaSchemeValue elem = {};
        summa_scheme_value_copy(&elem, &vec->value[i - 1]);
        acc = summa_scheme_pair_make(elem, acc);
    }
    *out = acc;
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_list_to_vector([[maybe_unused]] const SummaSchemeEnvironment env,
                                                            const SummaList                               args,
                                                            SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity("list->vector", args, 1);
    if (err.had) {
        return err;
    }
    SummaSchemeFormView    view = {};
    const SummaSchemeError verr = summa_scheme_flatten_list_view(&args->value[0],
                                                                 &view,
                                                                 nullptr,
                                                                 "list->vector - circular list",
                                                                 "list->vector - argument must be a proper list");
    if (verr.had) {
        return verr;
    }
    const SummaList vec = summa_scheme_list_make_with_capacity(view.length);
    for (size_t i = 0; i < view.length; i++) {
        SummaSchemeValue elem = {};
        summa_scheme_value_copy(&elem, view.ptrs[i]);
        summa_list_push(vec, &elem);
    }
    summa_scheme_form_view_dispose(&view);
    *out = summa_make_scheme_vector(vec);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_vector_to_string([[maybe_unused]] const SummaSchemeEnvironment env,
                                                              const SummaList                               args,
                                                              SummaSchemeValue*                             out) {
    if (args->length < 1 || args->length > 3) {
        snprintf(
            ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "vector->string - expects 1 to 3 arguments, got %zu", args->length);
        return summa_make_error(ERROR_MESSAGE);
    }
    const SummaSchemeError err = summa_scheme_require_type("vector->string", args, 0, SummaSchemeVectorType);
    if (err.had) {
        return err;
    }
    const SummaList        vec   = args->value[0].value.vector.value;
    const size_t           len   = vec ? vec->length : 0u;
    size_t                 start = 0, end = len;
    const SummaSchemeError rerr = summa_scheme_slice_range("vector->string", args, 1u, len, &start, &end);
    if (rerr.had) {
        return rerr;
    }
    char*  buf  = nullptr;
    size_t slen = 0;
    size_t scap = 0;
    for (size_t i = start; i < end; i++) {
        if (vec->value[i].type != SummaSchemeCharacterType) {
            free(buf);
            return summa_make_error("vector->string - vector elements must be characters");
        }
        summa_scheme_buf_push_cp(&buf, &slen, &scap, vec->value[i].value.character.value);
    }
    *out = (SummaSchemeValue){.type         = SummaSchemeStringType,
                              .value.string = {.value = summa_scheme_string_make_n(buf ? buf : "", slen)}};
    free(buf);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_string_to_vector([[maybe_unused]] const SummaSchemeEnvironment env,
                                                              const SummaList                               args,
                                                              SummaSchemeValue*                             out) {
    if (args->length < 1 || args->length > 3) {
        snprintf(
            ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "string->vector - expects 1 to 3 arguments, got %zu", args->length);
        return summa_make_error(ERROR_MESSAGE);
    }
    const SummaSchemeError err = summa_scheme_require_type("string->vector", args, 0, SummaSchemeStringType);
    if (err.had) {
        return err;
    }
    const SummaString      str    = args->value[0].value.string.value;
    const size_t           cp_len = summa_scheme_utf8_len(str->value, str->length);
    size_t                 start = 0, end = cp_len;
    const SummaSchemeError rerr = summa_scheme_slice_range("string->vector", args, 1u, cp_len, &start, &end);
    if (rerr.had) {
        return rerr;
    }
    const size_t    count = end - start;
    const SummaList vec   = summa_scheme_list_make_with_capacity(count);
    size_t          pos   = summa_scheme_utf8_offset(str->value, str->length, start);
    for (size_t i = 0; i < count; i++) {
        uint32_t cp = 0;
        pos += summa_scheme_utf8_decode_one(str->value + pos, str->length - pos, &cp);
        SummaSchemeValue ch = summa_make_scheme_character(cp);
        summa_list_push(vec, &ch);
    }
    *out = summa_make_scheme_vector(vec);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_vector_copy([[maybe_unused]] const SummaSchemeEnvironment env,
                                                         const SummaList                               args,
                                                         SummaSchemeValue*                             out) {
    if (args->length < 1 || args->length > 3) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "vector-copy - expects 1 to 3 arguments, got %zu", args->length);
        return summa_make_error(ERROR_MESSAGE);
    }
    const SummaSchemeError err = summa_scheme_require_type("vector-copy", args, 0, SummaSchemeVectorType);
    if (err.had) {
        return err;
    }
    const SummaList        vec   = args->value[0].value.vector.value;
    const size_t           len   = vec ? vec->length : 0u;
    size_t                 start = 0, end = len;
    const SummaSchemeError rerr = summa_scheme_slice_range("vector-copy", args, 1u, len, &start, &end);
    if (rerr.had) {
        return rerr;
    }
    const SummaList dest = summa_scheme_list_make_with_capacity(end - start);
    for (size_t i = start; i < end; i++) {
        SummaSchemeValue elem = {};
        summa_scheme_value_copy(&elem, &vec->value[i]);
        summa_list_push(dest, &elem);
    }
    *out = summa_make_scheme_vector(dest);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_vector_copy_bang([[maybe_unused]] const SummaSchemeEnvironment env,
                                                              const SummaList                               args,
                                                              SummaSchemeValue*                             out) {
    if (args->length < 3 || args->length > 5) {
        snprintf(
            ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "vector-copy! - expects 3 to 5 arguments, got %zu", args->length);
        return summa_make_error(ERROR_MESSAGE);
    }
    SummaSchemeError err = summa_scheme_require_type("vector-copy!", args, 0, SummaSchemeVectorType);
    if (!err.had) {
        err = summa_scheme_require_type("vector-copy!", args, 1, SummaSchemeIntegerType);
    }
    if (!err.had) {
        err = summa_scheme_require_type("vector-copy!", args, 2, SummaSchemeVectorType);
    }
    if (err.had) {
        return err;
    }
    const SummaList to       = args->value[0].value.vector.value;
    const int64_t   at_i     = args->value[1].value.integer.value;
    const SummaList from     = args->value[2].value.vector.value;
    const size_t    to_len   = to ? to->length : 0u;
    const size_t    from_len = from ? from->length : 0u;
    size_t          start = 0, end = from_len;
    err = summa_scheme_slice_range("vector-copy!", args, 3u, from_len, &start, &end);
    if (err.had) {
        return err;
    }
    const size_t count = end - start;
    if (at_i < 0 || (size_t)at_i + count > to_len) {
        return summa_make_error("vector-copy! - destination range out of bounds");
    }
    const size_t at = (size_t)at_i;
    if (to == from && at > start) {
        for (size_t i = count; i > 0; i--) {
            SummaSchemeValue copy = {};
            summa_scheme_value_copy(&copy, &from->value[start + i - 1]);
            summa_scheme_value_free(&to->value[at + i - 1]);
            to->value[at + i - 1] = copy;
        }
    } else {
        for (size_t i = 0; i < count; i++) {
            SummaSchemeValue copy = {};
            summa_scheme_value_copy(&copy, &from->value[start + i]);
            summa_scheme_value_free(&to->value[at + i]);
            to->value[at + i] = copy;
        }
    }
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_vector_append([[maybe_unused]] const SummaSchemeEnvironment env,
                                                           const SummaList                               args,
                                                           SummaSchemeValue*                             out) {
    size_t total = 0;
    for (size_t i = 0; i < args->length; i++) {
        const SummaSchemeError err = summa_scheme_require_type("vector-append", args, i, SummaSchemeVectorType);
        if (err.had) {
            return err;
        }
        total += args->value[i].value.vector.value ? args->value[i].value.vector.value->length : 0u;
    }
    const SummaList dest = summa_scheme_list_make_with_capacity(total);
    for (size_t i = 0; i < args->length; i++) {
        const SummaList src = args->value[i].value.vector.value;
        for (size_t k = 0; src && k < src->length; k++) {
            SummaSchemeValue copy = {};
            summa_scheme_value_copy(&copy, &src->value[k]);
            summa_list_push(dest, &copy);
        }
    }
    *out = summa_make_scheme_vector(dest);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_vector_fill([[maybe_unused]] const SummaSchemeEnvironment env,
                                                         const SummaList                               args,
                                                         SummaSchemeValue*                             out) {
    if (args->length < 2 || args->length > 4) {
        snprintf(
            ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "vector-fill! - expects 2 to 4 arguments, got %zu", args->length);
        return summa_make_error(ERROR_MESSAGE);
    }
    const SummaSchemeError err = summa_scheme_require_type("vector-fill!", args, 0, SummaSchemeVectorType);
    if (err.had) {
        return err;
    }
    const SummaList        vec   = args->value[0].value.vector.value;
    const size_t           len   = vec ? vec->length : 0u;
    size_t                 start = 0, end = len;
    const SummaSchemeError rerr = summa_scheme_slice_range("vector-fill!", args, 2u, len, &start, &end);
    if (rerr.had) {
        return rerr;
    }
    SummaSchemeValue fill_kept = {};
    summa_scheme_value_copy(&fill_kept, &args->value[1]);
    for (size_t i = start; i < end; i++) {
        SummaSchemeValue copy = {};
        summa_scheme_value_copy(&copy, &fill_kept);
        summa_scheme_value_free(&vec->value[i]);
        vec->value[i] = copy;
    }
    summa_scheme_value_free(&fill_kept);
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError
summa_scheme_require_byte(const char* name, const SummaList args, size_t idx, uint8_t* out_byte) {
    const SummaSchemeError err = summa_scheme_require_type(name, args, idx, SummaSchemeIntegerType);
    if (err.had) {
        return err;
    }
    const int64_t v = args->value[idx].value.integer.value;
    if (v < 0 || v > 255) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - byte value %" PRId64 " out of range [0, 255]", name, v);
        return summa_make_error(ERROR_MESSAGE);
    }
    *out_byte = (uint8_t)v;
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_make_bytevector([[maybe_unused]] const SummaSchemeEnvironment env,
                                                             const SummaList                               args,
                                                             SummaSchemeValue*                             out) {
    if (args->length < 1 || args->length > 2) {
        snprintf(ERROR_MESSAGE,
                 ERROR_MESSAGE_LENGTH,
                 "make-bytevector - expects 1 or 2 argument(s), got %zu",
                 args->length);
        return summa_make_error(ERROR_MESSAGE);
    }
    const SummaSchemeError err = summa_scheme_require_type("make-bytevector", args, 0, SummaSchemeIntegerType);
    if (err.had) {
        return err;
    }
    const int64_t k = args->value[0].value.integer.value;
    if (k < 0) {
        return summa_make_error("make-bytevector - length must be non-negative");
    }
    uint8_t fill = 0;
    if (args->length == 2) {
        const SummaSchemeError berr = summa_scheme_require_byte("make-bytevector", args, 1, &fill);
        if (berr.had) {
            return berr;
        }
    }
    *out = summa_make_scheme_bytevector(summa_scheme_bytevector_make((size_t)k, fill));
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_bytevector([[maybe_unused]] const SummaSchemeEnvironment env,
                                                        const SummaList                               args,
                                                        SummaSchemeValue*                             out) {
    const SummaSchemeBytevectorData bv = summa_scheme_bytevector_make(args->length, 0);
    for (size_t i = 0; i < args->length; i++) {
        uint8_t                b   = 0;
        const SummaSchemeError err = summa_scheme_require_byte("bytevector", args, i, &b);
        if (err.had) {
            summa_scheme_bytevector_release(bv);
            return err;
        }
        bv->data[i] = b;
    }
    *out = summa_make_scheme_bytevector(bv);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_bytevector_length([[maybe_unused]] const SummaSchemeEnvironment env,
                                                               const SummaList                               args,
                                                               SummaSchemeValue*                             out) {
    const SummaSchemeError err =
        summa_scheme_require_arity_of_type("bytevector-length", args, 1, SummaSchemeBytevectorType);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_integer((int64_t)args->value[0].value.bytevector.value->length);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_bytevector_u8_ref([[maybe_unused]] const SummaSchemeEnvironment env,
                                                               const SummaList                               args,
                                                               SummaSchemeValue*                             out) {
    SummaSchemeError err = summa_scheme_require_arity("bytevector-u8-ref", args, 2);
    if (!err.had) {
        err = summa_scheme_require_type("bytevector-u8-ref", args, 0, SummaSchemeBytevectorType);
    }
    if (!err.had) {
        err = summa_scheme_require_type("bytevector-u8-ref", args, 1, SummaSchemeIntegerType);
    }
    if (err.had) {
        return err;
    }
    const SummaSchemeBytevectorData bv = args->value[0].value.bytevector.value;
    const int64_t                   k  = args->value[1].value.integer.value;
    if (k < 0 || (size_t)k >= bv->length) {
        snprintf(ERROR_MESSAGE,
                 ERROR_MESSAGE_LENGTH,
                 "bytevector-u8-ref - index %" PRId64 " out of range for length %zu",
                 k,
                 bv->length);
        return summa_make_error(ERROR_MESSAGE);
    }
    *out = summa_make_scheme_integer((int64_t)bv->data[k]);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_bytevector_u8_set([[maybe_unused]] const SummaSchemeEnvironment env,
                                                               const SummaList                               args,
                                                               SummaSchemeValue*                             out) {
    SummaSchemeError err = summa_scheme_require_arity("bytevector-u8-set!", args, 3);
    if (!err.had) {
        err = summa_scheme_require_type("bytevector-u8-set!", args, 0, SummaSchemeBytevectorType);
    }
    if (!err.had) {
        err = summa_scheme_require_type("bytevector-u8-set!", args, 1, SummaSchemeIntegerType);
    }
    uint8_t b = 0;
    if (!err.had) {
        err = summa_scheme_require_byte("bytevector-u8-set!", args, 2, &b);
    }
    if (err.had) {
        return err;
    }
    const SummaSchemeBytevectorData bv = args->value[0].value.bytevector.value;
    const int64_t                   k  = args->value[1].value.integer.value;
    if (k < 0 || (size_t)k >= bv->length) {
        snprintf(ERROR_MESSAGE,
                 ERROR_MESSAGE_LENGTH,
                 "bytevector-u8-set! - index %" PRId64 " out of range for length %zu",
                 k,
                 bv->length);
        return summa_make_error(ERROR_MESSAGE);
    }
    bv->data[k] = b;
    *out        = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_bytevector_copy([[maybe_unused]] const SummaSchemeEnvironment env,
                                                             const SummaList                               args,
                                                             SummaSchemeValue*                             out) {
    if (args->length < 1 || args->length > 3) {
        snprintf(
            ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "bytevector-copy - expects 1 to 3 arguments, got %zu", args->length);
        return summa_make_error(ERROR_MESSAGE);
    }
    const SummaSchemeError err = summa_scheme_require_type("bytevector-copy", args, 0, SummaSchemeBytevectorType);
    if (err.had) {
        return err;
    }
    const SummaSchemeBytevectorData bv    = args->value[0].value.bytevector.value;
    size_t                          start = 0, end = bv->length;
    const SummaSchemeError rerr = summa_scheme_slice_range("bytevector-copy", args, 1u, bv->length, &start, &end);
    if (rerr.had) {
        return rerr;
    }
    *out = summa_make_scheme_bytevector(summa_scheme_bytevector_make_from_bytes(bv->data + start, end - start));
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_bytevector_copy_bang([[maybe_unused]] const SummaSchemeEnvironment env,
                                                                  const SummaList                               args,
                                                                  SummaSchemeValue*                             out) {
    if (args->length < 3 || args->length > 5) {
        snprintf(
            ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "bytevector-copy! - expects 3 to 5 arguments, got %zu", args->length);
        return summa_make_error(ERROR_MESSAGE);
    }
    SummaSchemeError err = summa_scheme_require_type("bytevector-copy!", args, 0, SummaSchemeBytevectorType);
    if (!err.had) {
        err = summa_scheme_require_type("bytevector-copy!", args, 1, SummaSchemeIntegerType);
    }
    if (!err.had) {
        err = summa_scheme_require_type("bytevector-copy!", args, 2, SummaSchemeBytevectorType);
    }
    if (err.had) {
        return err;
    }
    const SummaSchemeBytevectorData to    = args->value[0].value.bytevector.value;
    const int64_t                   at_i  = args->value[1].value.integer.value;
    const SummaSchemeBytevectorData from  = args->value[2].value.bytevector.value;
    size_t                          start = 0, end = from->length;
    err = summa_scheme_slice_range("bytevector-copy!", args, 3u, from->length, &start, &end);
    if (err.had) {
        return err;
    }
    const size_t count = end - start;
    if (at_i < 0 || (size_t)at_i + count > to->length) {
        return summa_make_error("bytevector-copy! - destination range out of bounds");
    }
    if (count > 0) {
        memmove(to->data + (size_t)at_i, from->data + start, count);
    }
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_bytevector_append([[maybe_unused]] const SummaSchemeEnvironment env,
                                                               const SummaList                               args,
                                                               SummaSchemeValue*                             out) {
    size_t total = 0;
    for (size_t i = 0; i < args->length; i++) {
        const SummaSchemeError err =
            summa_scheme_require_type("bytevector-append", args, i, SummaSchemeBytevectorType);
        if (err.had) {
            return err;
        }
        total += args->value[i].value.bytevector.value->length;
    }
    const SummaSchemeBytevectorData dest = summa_scheme_bytevector_make(total, 0);
    size_t                          off  = 0;
    for (size_t i = 0; i < args->length; i++) {
        const SummaSchemeBytevectorData src = args->value[i].value.bytevector.value;
        if (src->length > 0) {
            memcpy(dest->data + off, src->data, src->length);
            off += src->length;
        }
    }
    *out = summa_make_scheme_bytevector(dest);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_is_procedure([[maybe_unused]] const SummaSchemeEnvironment env,
                                                          const SummaList                               args,
                                                          SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity("procedure?", args, 1);
    if (err.had) {
        return err;
    }
    const SummaSchemeValueType t = args->value[0].type;
    *out = summa_make_scheme_boolean(t == SummaSchemeProcedureType || t == SummaSchemeContinuationType ||
                                     t == SummaSchemeParameterType);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_values([[maybe_unused]] const SummaSchemeEnvironment env,
                                                    const SummaList                               args,
                                                    SummaSchemeValue*                             out) {
    *out = summa_scheme_make_values(args->value, args->length);
    return summa_success();
}

static SummaSchemePromise summa_scheme_promise_deref(SummaSchemePromise p) {
    SummaSchemePromise slow = p;
    SummaSchemePromise fast = p;
    while (fast && fast->forward) {
        fast = fast->forward;
        if (fast && fast->forward) {
            fast = fast->forward;
            slow = slow->forward;
            if (fast == slow) {
                return slow;
            }
        }
    }
    return fast;
}

static SummaSchemePromise summa_scheme_promise_make(bool done, bool is_delay_force, SummaSchemeValue moved_content) {
    summa_scheme_gc_collect_if_due();
    const RefCount ref = ref_count_make_with_destructor(struct SummaSchemePromise_t, summa_scheme_promise_destroy);
    assert(ref);
    const SummaSchemePromise p = ref_count_as(ref, SummaSchemePromise);
    *p                         = (struct SummaSchemePromise_t){
        .done           = done,
        .is_delay_force = is_delay_force,
        .content        = moved_content,
        .forward        = nullptr,
    };
    summa_scheme_gc_register(&p->gc, SUMMA_GC_PROMISE, p);
    return p;
}

static SummaSchemeError summa_scheme_builtin_is_promise([[maybe_unused]] const SummaSchemeEnvironment env,
                                                        const SummaList                               args,
                                                        SummaSchemeValue*                             out) {
    return summa_scheme_builtin_is_type("promise?", args, SummaSchemePromiseType, out);
}

static SummaSchemeError summa_scheme_builtin_make_promise([[maybe_unused]] const SummaSchemeEnvironment env,
                                                          const SummaList                               args,
                                                          SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity("make-promise", args, 1);
    if (err.had) {
        return err;
    }
    if (args->value[0].type == SummaSchemePromiseType) {
        return summa_scheme_value_copy(out, &args->value[0]);
    }
    SummaSchemeValue content = {};
    summa_scheme_value_copy(&content, &args->value[0]);
    *out = (SummaSchemeValue){.type          = SummaSchemePromiseType,
                              .value.promise = summa_scheme_promise_make(true, false, content)};
    return summa_success();
}

static SummaSchemeParameter
summa_scheme_parameter_make(SummaSchemeValue moved_root, bool has_converter, SummaSchemeValue moved_converter) {
    summa_scheme_gc_collect_if_due();
    const RefCount ref = ref_count_make_with_destructor(struct SummaSchemeParameter_t, summa_scheme_parameter_destroy);
    assert(ref);
    const SummaSchemeParameter p = ref_count_as(ref, SummaSchemeParameter);
    *p                           = (struct SummaSchemeParameter_t){
        .root_value    = moved_root,
        .has_converter = has_converter,
        .converter     = has_converter ? moved_converter : summa_make_scheme_unspecified(),
    };
    summa_scheme_gc_register(&p->gc, SUMMA_GC_PARAM, p);
    return p;
}

static SummaSchemeErrorObj
summa_scheme_make_error_obj(SummaSchemeErrorKind kind, const char* msg, SummaSchemeValue moved_irritants) {
    summa_scheme_gc_collect_if_due();
    const RefCount ref = ref_count_make_with_destructor(struct SummaSchemeErrorObj_t, summa_scheme_error_obj_destroy);
    assert(ref);
    const SummaSchemeErrorObj e = ref_count_as(ref, SummaSchemeErrorObj);
    *e                          = (struct SummaSchemeErrorObj_t){
        .kind      = kind,
        .message   = summa_scheme_string_make(msg ? msg : ""),
        .irritants = moved_irritants,
    };
    summa_scheme_gc_register(&e->gc, SUMMA_GC_ERROR_OBJ, e);
    return e;
}

static SummaSchemeError summa_scheme_builtin_is_error_object([[maybe_unused]] const SummaSchemeEnvironment env,
                                                             const SummaList                               args,
                                                             SummaSchemeValue*                             out) {
    return summa_scheme_builtin_is_type("error-object?", args, SummaSchemeErrorObjType, out);
}

static SummaSchemeError summa_scheme_builtin_error_object_message([[maybe_unused]] const SummaSchemeEnvironment env,
                                                                  const SummaList                               args,
                                                                  SummaSchemeValue*                             out) {
    const SummaSchemeError err =
        summa_scheme_require_arity_of_type("error-object-message", args, 1, SummaSchemeErrorObjType);
    if (err.had) {
        return err;
    }
    const SummaSchemeErrorObj eo = args->value[0].value.error_obj;
    *out = (SummaSchemeValue){.type         = SummaSchemeStringType,
                              .value.string = {.value = SUMMA_SCHEME_STRING_SHARE(eo->message)}};
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_error_object_irritants([[maybe_unused]] const SummaSchemeEnvironment env,
                                                                    const SummaList                               args,
                                                                    SummaSchemeValue* out) {
    const SummaSchemeError err =
        summa_scheme_require_arity_of_type("error-object-irritants", args, 1, SummaSchemeErrorObjType);
    if (err.had) {
        return err;
    }
    return summa_scheme_value_copy(out, &args->value[0].value.error_obj->irritants);
}

static SummaSchemeError summa_scheme_builtin_is_read_error([[maybe_unused]] const SummaSchemeEnvironment env,
                                                           const SummaList                               args,
                                                           SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity("read-error?", args, 1);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_boolean(args->value[0].type == SummaSchemeErrorObjType &&
                                     args->value[0].value.error_obj->kind == SUMMA_ERR_READ);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_is_file_error([[maybe_unused]] const SummaSchemeEnvironment env,
                                                           const SummaList                               args,
                                                           SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity("file-error?", args, 1);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_boolean(args->value[0].type == SummaSchemeErrorObjType &&
                                     args->value[0].value.error_obj->kind == SUMMA_ERR_FILE);
    return summa_success();
}

static SummaSchemeError summa_scheme_lib_resolve(SummaSchemeLibRegistry  reg,
                                                 const SummaSchemeValue* lib_name,
                                                 SummaSchemeEnvironment* out_exports);
static SummaSchemeError summa_scheme_eval_import_set(SummaSchemeLibRegistry  reg,
                                                     const SummaSchemeValue* set_expr,
                                                     SummaSchemeBindingList  out_bindings);
static bool             summa_scheme_lib_exists(SummaSchemeLibRegistry reg, const SummaSchemeValue* lib_name);
static SummaSchemeError
summa_scheme_eval_feature_req(SummaSchemeLibRegistry reg, const SummaSchemeValue* req, bool* out);
static SummaSchemeError summa_scheme_read_file_datums(const char* path, bool fold_case, SummaList out_list);
static SummaSchemeError summa_scheme_null_env_populate(SummaSchemeEnvironment target);

static SummaSchemeError summa_scheme_require_cstr_no_nul(const char*             op_name,
                                                         const SummaSchemeValue* arg,
                                                         bool                    as_file_err,
                                                         const char**            out_str) {
    if (arg->type != SummaSchemeStringType || !arg->value.string.value) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - expected string", op_name);
        return summa_make_error(ERROR_MESSAGE);
    }
    const SummaString s = arg->value.string.value;
    if (strlen(s->value) != s->length) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - string contains embedded NUL byte", op_name);
        return as_file_err ? summa_make_file_error(ERROR_MESSAGE) : summa_make_error(ERROR_MESSAGE);
    }
    *out_str = s->value;
    return summa_success();
}

static bool summa_scheme_port_get_byte(SummaSchemePort p, int* out_byte) {
    if (!p) {
        return false;
    }
    if (p->peek_len > 0) {
        *out_byte = (int)p->peek_buf[--p->peek_len];
        return true;
    }
    if (p->kind == SUMMA_PORT_MEMORY) {
        if (p->pos < p->len) {
            *out_byte = (int)p->buf[p->pos++];
            return true;
        }
        return false;
    }
    FILE* fp = summa_scheme_port_resolved_fp(p);
    if (!fp) {
        return false;
    }
    const int ch = fgetc(fp);
    if (ch == EOF) {
        return false;
    }
    *out_byte = ch;
    return true;
}

static void summa_scheme_port_unget_byte(SummaSchemePort p, uint8_t b) {
    if (p && p->peek_len < sizeof(p->peek_buf)) {
        p->peek_buf[p->peek_len++] = b;
    }
}

static SummaSchemeError
summa_scheme_port_read_char_raw(SummaSchemePort p, bool peek, uint32_t* out_cp, bool* out_eof) {
    *out_eof                   = false;
    const size_t saved_pos     = p->pos;
    const size_t saved_plen    = p->peek_len;
    uint8_t      saved_pbuf[4] = {};
    if (p->kind == SUMMA_PORT_MEMORY && peek) {
        memcpy(saved_pbuf, p->peek_buf, sizeof(saved_pbuf));
    }

    int b0 = 0;
    if (!summa_scheme_port_get_byte(p, &b0)) {
        if (p->kind == SUMMA_PORT_MEMORY && peek) {
            p->pos      = saved_pos;
            p->peek_len = saved_plen;
            memcpy(p->peek_buf, saved_pbuf, sizeof(saved_pbuf));
        }
        *out_eof = true;
        return summa_success();
    }

    uint8_t bytes[4] = {(uint8_t)b0, 0, 0, 0};
    size_t  need     = 1u;
    if ((bytes[0] & 0xE0u) == 0xC0u) {
        need = 2u;
    } else if ((bytes[0] & 0xF0u) == 0xE0u) {
        need = 3u;
    } else if ((bytes[0] & 0xF8u) == 0xF0u) {
        need = 4u;
    }

    size_t actual = 1u;
    while (actual < need) {
        int bx = 0;
        if (!summa_scheme_port_get_byte(p, &bx)) {
            break;
        }
        bytes[actual++] = (uint8_t)bx;
    }

    uint32_t cp   = 0xFFFDu;
    size_t   used = 1u;
    if (bytes[0] < 0x80u) {
        cp   = (uint32_t)bytes[0];
        used = 1u;
    } else if (summa_scheme_utf8_decode_strict((const char*)bytes, actual, &cp, &used)) {
        /* decoded valid scalar of `used` bytes */
    } else {
        cp   = 0xFFFDu;
        used = 1u;
    }

    if (peek) {
        if (p->kind == SUMMA_PORT_MEMORY) {
            p->pos      = saved_pos;
            p->peek_len = saved_plen;
            memcpy(p->peek_buf, saved_pbuf, sizeof(saved_pbuf));
        } else {
            for (size_t i = actual; i > 0; i--) {
                summa_scheme_port_unget_byte(p, bytes[i - 1u]);
            }
        }
    } else if (actual > used) {
        for (size_t i = actual; i > used; i--) {
            summa_scheme_port_unget_byte(p, bytes[i - 1u]);
        }
    }
    *out_cp = cp;
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_is_port([[maybe_unused]] const SummaSchemeEnvironment env,
                                                     const SummaList                               args,
                                                     SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity("port?", args, 1);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_boolean(args->value[0].type == SummaSchemePortType);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_is_input_port([[maybe_unused]] const SummaSchemeEnvironment env,
                                                           const SummaList                               args,
                                                           SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity("input-port?", args, 1);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_boolean(args->value[0].type == SummaSchemePortType && args->value[0].value.port &&
                                     args->value[0].value.port->is_input);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_is_output_port([[maybe_unused]] const SummaSchemeEnvironment env,
                                                            const SummaList                               args,
                                                            SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity("output-port?", args, 1);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_boolean(args->value[0].type == SummaSchemePortType && args->value[0].value.port &&
                                     args->value[0].value.port->is_output);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_is_textual_port([[maybe_unused]] const SummaSchemeEnvironment env,
                                                             const SummaList                               args,
                                                             SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity("textual-port?", args, 1);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_boolean(args->value[0].type == SummaSchemePortType && args->value[0].value.port &&
                                     args->value[0].value.port->is_textual);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_is_binary_port([[maybe_unused]] const SummaSchemeEnvironment env,
                                                            const SummaList                               args,
                                                            SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity("binary-port?", args, 1);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_boolean(args->value[0].type == SummaSchemePortType && args->value[0].value.port &&
                                     args->value[0].value.port->is_binary);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_is_input_port_open([[maybe_unused]] const SummaSchemeEnvironment env,
                                                                const SummaList                               args,
                                                                SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity_of_type("input-port-open?", args, 1, SummaSchemePortType);
    if (err.had) {
        return err;
    }
    const SummaSchemePort p = args->value[0].value.port;
    *out                    = summa_make_scheme_boolean(p && p->is_input && !p->input_closed);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_is_output_port_open([[maybe_unused]] const SummaSchemeEnvironment env,
                                                                 const SummaList                               args,
                                                                 SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity_of_type("output-port-open?", args, 1, SummaSchemePortType);
    if (err.had) {
        return err;
    }
    const SummaSchemePort p = args->value[0].value.port;
    *out                    = summa_make_scheme_boolean(p && p->is_output && !p->output_closed);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_eof_object([[maybe_unused]] const SummaSchemeEnvironment env,
                                                        const SummaList                               args,
                                                        SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity("eof-object", args, 0);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_eof();
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_is_eof_object([[maybe_unused]] const SummaSchemeEnvironment env,
                                                           const SummaList                               args,
                                                           SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity("eof-object?", args, 1);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_boolean(args->value[0].type == SummaSchemeEofType);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_close_port([[maybe_unused]] const SummaSchemeEnvironment env,
                                                        const SummaList                               args,
                                                        SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity_of_type("close-port", args, 1, SummaSchemePortType);
    if (err.had) {
        return err;
    }
    summa_scheme_port_close(args->value[0].value.port, true, true);
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_close_input_port([[maybe_unused]] const SummaSchemeEnvironment env,
                                                              const SummaList                               args,
                                                              SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity_of_type("close-input-port", args, 1, SummaSchemePortType);
    if (err.had) {
        return err;
    }
    const SummaSchemePort p = args->value[0].value.port;
    if (!p->is_input) {
        return summa_make_error("close-input-port - expected input port");
    }
    summa_scheme_port_close(p, true, false);
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_close_output_port([[maybe_unused]] const SummaSchemeEnvironment env,
                                                               const SummaList                               args,
                                                               SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity_of_type("close-output-port", args, 1, SummaSchemePortType);
    if (err.had) {
        return err;
    }
    const SummaSchemePort p = args->value[0].value.port;
    if (!p->is_output) {
        return summa_make_error("close-output-port - expected output port");
    }
    summa_scheme_port_close(p, false, true);
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_open_input_string([[maybe_unused]] const SummaSchemeEnvironment env,
                                                               const SummaList                               args,
                                                               SummaSchemeValue*                             out) {
    const SummaSchemeError err =
        summa_scheme_require_arity_of_type("open-input-string", args, 1, SummaSchemeStringType);
    if (err.had) {
        return err;
    }
    const SummaString s = args->value[0].value.string.value;
    *out = summa_make_scheme_port(summa_scheme_port_make_mem(true, false, true, (const uint8_t*)s->value, s->length));
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_open_output_string([[maybe_unused]] const SummaSchemeEnvironment env,
                                                                const SummaList                               args,
                                                                SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity("open-output-string", args, 0);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_port(summa_scheme_port_make_mem(false, true, true, nullptr, 0));
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_get_output_string([[maybe_unused]] const SummaSchemeEnvironment env,
                                                               const SummaList                               args,
                                                               SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity_of_type("get-output-string", args, 1, SummaSchemePortType);
    if (err.had) {
        return err;
    }
    const SummaSchemePort p = args->value[0].value.port;
    if (!p || p->kind != SUMMA_PORT_MEMORY || !p->is_output || !p->is_textual) {
        return summa_make_error("get-output-string - expected string output port");
    }
    const SummaString str = summa_scheme_string_make_n(p->buf ? (const char*)p->buf : "", p->len);
    *out                  = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = str}};
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_open_input_bytevector([[maybe_unused]] const SummaSchemeEnvironment env,
                                                                   const SummaList                               args,
                                                                   SummaSchemeValue*                             out) {
    const SummaSchemeError err =
        summa_scheme_require_arity_of_type("open-input-bytevector", args, 1, SummaSchemeBytevectorType);
    if (err.had) {
        return err;
    }
    const SummaSchemeBytevectorData bv = args->value[0].value.bytevector.value;
    *out = summa_make_scheme_port(summa_scheme_port_make_mem(true, false, false, bv->data, bv->length));
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_open_output_bytevector([[maybe_unused]] const SummaSchemeEnvironment env,
                                                                    const SummaList                               args,
                                                                    SummaSchemeValue* out) {
    const SummaSchemeError err = summa_scheme_require_arity("open-output-bytevector", args, 0);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_port(summa_scheme_port_make_mem(false, true, false, nullptr, 0));
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_get_output_bytevector([[maybe_unused]] const SummaSchemeEnvironment env,
                                                                   const SummaList                               args,
                                                                   SummaSchemeValue*                             out) {
    const SummaSchemeError err =
        summa_scheme_require_arity_of_type("get-output-bytevector", args, 1, SummaSchemePortType);
    if (err.had) {
        return err;
    }
    const SummaSchemePort p = args->value[0].value.port;
    if (!p || p->kind != SUMMA_PORT_MEMORY || !p->is_output || !p->is_binary) {
        return summa_make_error("get-output-bytevector - expected bytevector output port");
    }
    const SummaSchemeBytevectorData bv = summa_scheme_bytevector_make(p->len, 0);
    if (p->len > 0 && p->buf) {
        memcpy(bv->data, p->buf, p->len);
    }
    *out = summa_make_scheme_bytevector(bv);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_char_read_impl(
    const char* name, bool peek, const SummaSchemeEnvironment env, const SummaList args, SummaSchemeValue* out) {
    const SummaSchemeError err = summa_scheme_require_arity_range(name, args, 0, 1);
    if (err.had) {
        return err;
    }
    SummaSchemePort        p    = nullptr;
    const SummaSchemeError perr = summa_scheme_port_arg(name, env, args, 0, 0, true, false, true, false, &p);
    if (perr.had) {
        return perr;
    }
    uint32_t               cp   = 0;
    bool                   eof  = false;
    const SummaSchemeError rerr = summa_scheme_port_read_char_raw(p, peek, &cp, &eof);
    if (rerr.had) {
        return rerr;
    }
    *out = eof ? summa_make_scheme_eof() : summa_make_scheme_character(cp);
    return summa_success();
}

static SummaSchemeError
summa_scheme_builtin_read_char(const SummaSchemeEnvironment env, const SummaList args, SummaSchemeValue* out) {
    return summa_scheme_builtin_char_read_impl("read-char", false, env, args, out);
}

static SummaSchemeError
summa_scheme_builtin_peek_char(const SummaSchemeEnvironment env, const SummaList args, SummaSchemeValue* out) {
    return summa_scheme_builtin_char_read_impl("peek-char", true, env, args, out);
}

static SummaSchemeError
summa_scheme_builtin_char_ready(const SummaSchemeEnvironment env, const SummaList args, SummaSchemeValue* out) {
    const SummaSchemeError err = summa_scheme_require_arity_range("char-ready?", args, 0, 1);
    if (err.had) {
        return err;
    }
    SummaSchemePort        p    = nullptr;
    const SummaSchemeError perr = summa_scheme_port_arg("char-ready?", env, args, 0, 0, true, false, true, false, &p);
    if (perr.had) {
        return perr;
    }
    (void)p;
    *out = summa_make_scheme_boolean(true);
    return summa_success();
}

static SummaSchemeError
summa_scheme_builtin_read_line(const SummaSchemeEnvironment env, const SummaList args, SummaSchemeValue* out) {
    const SummaSchemeError err = summa_scheme_require_arity_range("read-line", args, 0, 1);
    if (err.had) {
        return err;
    }
    SummaSchemePort        p    = nullptr;
    const SummaSchemeError perr = summa_scheme_port_arg("read-line", env, args, 0, 0, true, false, true, false, &p);
    if (perr.had) {
        return perr;
    }
    char*  buf = nullptr;
    size_t len = 0;
    size_t cap = 0;
    for (;;) {
        uint32_t               cp  = 0;
        bool                   eof = false;
        const SummaSchemeError re  = summa_scheme_port_read_char_raw(p, false, &cp, &eof);
        if (re.had) {
            free(buf);
            return re;
        }
        if (eof) {
            if (len == 0) {
                free(buf);
                *out = summa_make_scheme_eof();
                return summa_success();
            }
            break;
        }
        if (cp == '\n') {
            break;
        }
        if (cp == '\r') {
            uint32_t next_cp  = 0;
            bool     next_eof = false;
            (void)summa_scheme_port_read_char_raw(p, true, &next_cp, &next_eof);
            if (!next_eof && next_cp == '\n') {
                (void)summa_scheme_port_read_char_raw(p, false, &next_cp, &next_eof);
            }
            break;
        }
        char         utf8[4];
        const size_t ulen = summa_scheme_utf8_encode(cp, utf8);
        if (len + ulen >= cap) {
            cap = cap ? cap * 2u : 64u;
            while (cap <= len + ulen) {
                cap *= 2u;
            }
            buf = realloc(buf, cap);
            assert(buf);
        }
        memcpy(buf + len, utf8, ulen);
        len += ulen;
    }
    const SummaString s = summa_scheme_string_make_n(buf ? buf : "", len);
    free(buf);
    *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = s}};
    return summa_success();
}

static SummaSchemeError
summa_scheme_builtin_read_string(const SummaSchemeEnvironment env, const SummaList args, SummaSchemeValue* out) {
    SummaSchemeError err = summa_scheme_require_arity_range("read-string", args, 1, 2);
    if (!err.had) {
        err = summa_scheme_require_type("read-string", args, 0, SummaSchemeIntegerType);
    }
    if (err.had) {
        return err;
    }
    const int64_t k = args->value[0].value.integer.value;
    if (k < 0) {
        return summa_make_error("read-string - count must be non-negative");
    }
    SummaSchemePort        p    = nullptr;
    const SummaSchemeError perr = summa_scheme_port_arg("read-string", env, args, 1, 0, true, false, true, false, &p);
    if (perr.had) {
        return perr;
    }
    if (k == 0) {
        *out = (SummaSchemeValue){.type         = SummaSchemeStringType,
                                  .value.string = {.value = summa_scheme_string_make_n("", 0)}};
        return summa_success();
    }
    char*  buf = nullptr;
    size_t len = 0;
    size_t cap = 0;
    for (int64_t i = 0; i < k; i++) {
        uint32_t               cp  = 0;
        bool                   eof = false;
        const SummaSchemeError re  = summa_scheme_port_read_char_raw(p, false, &cp, &eof);
        if (re.had) {
            free(buf);
            return re;
        }
        if (eof) {
            if (len == 0) {
                free(buf);
                *out = summa_make_scheme_eof();
                return summa_success();
            }
            break;
        }
        char         utf8[4];
        const size_t ulen = summa_scheme_utf8_encode(cp, utf8);
        if (len + ulen >= cap) {
            cap = cap ? cap * 2u : 64u;
            while (cap <= len + ulen) {
                cap *= 2u;
            }
            buf = realloc(buf, cap);
            assert(buf);
        }
        memcpy(buf + len, utf8, ulen);
        len += ulen;
    }
    const SummaString s = summa_scheme_string_make_n(buf ? buf : "", len);
    free(buf);
    *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = s}};
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_u8_read_impl(
    const char* name, bool peek, const SummaSchemeEnvironment env, const SummaList args, SummaSchemeValue* out) {
    const SummaSchemeError err = summa_scheme_require_arity_range(name, args, 0, 1);
    if (err.had) {
        return err;
    }
    SummaSchemePort        p    = nullptr;
    const SummaSchemeError perr = summa_scheme_port_arg(name, env, args, 0, 0, true, false, false, true, &p);
    if (perr.had) {
        return perr;
    }
    int b = 0;
    if (!summa_scheme_port_get_byte(p, &b)) {
        *out = summa_make_scheme_eof();
        return summa_success();
    }
    if (peek) {
        if (p->kind == SUMMA_PORT_MEMORY && p->peek_len == 0 && p->pos > 0) {
            p->pos--;
        } else {
            summa_scheme_port_unget_byte(p, (uint8_t)b);
        }
    }
    *out = summa_make_scheme_integer((int64_t)(unsigned char)b);
    return summa_success();
}

static SummaSchemeError
summa_scheme_builtin_read_u8(const SummaSchemeEnvironment env, const SummaList args, SummaSchemeValue* out) {
    return summa_scheme_builtin_u8_read_impl("read-u8", false, env, args, out);
}

static SummaSchemeError
summa_scheme_builtin_peek_u8(const SummaSchemeEnvironment env, const SummaList args, SummaSchemeValue* out) {
    return summa_scheme_builtin_u8_read_impl("peek-u8", true, env, args, out);
}

static SummaSchemeError
summa_scheme_builtin_u8_ready(const SummaSchemeEnvironment env, const SummaList args, SummaSchemeValue* out) {
    const SummaSchemeError err = summa_scheme_require_arity_range("u8-ready?", args, 0, 1);
    if (err.had) {
        return err;
    }
    SummaSchemePort        p    = nullptr;
    const SummaSchemeError perr = summa_scheme_port_arg("u8-ready?", env, args, 0, 0, true, false, false, true, &p);
    if (perr.had) {
        return perr;
    }
    (void)p;
    *out = summa_make_scheme_boolean(true);
    return summa_success();
}

static SummaSchemeError
summa_scheme_builtin_read_bytevector(const SummaSchemeEnvironment env, const SummaList args, SummaSchemeValue* out) {
    SummaSchemeError err = summa_scheme_require_arity_range("read-bytevector", args, 1, 2);
    if (!err.had) {
        err = summa_scheme_require_type("read-bytevector", args, 0, SummaSchemeIntegerType);
    }
    if (err.had) {
        return err;
    }
    const int64_t k = args->value[0].value.integer.value;
    if (k < 0) {
        return summa_make_error("read-bytevector - count must be non-negative");
    }
    SummaSchemePort        p = nullptr;
    const SummaSchemeError perr =
        summa_scheme_port_arg("read-bytevector", env, args, 1, 0, true, false, false, true, &p);
    if (perr.had) {
        return perr;
    }
    if (k == 0) {
        *out = summa_make_scheme_bytevector(summa_scheme_bytevector_make(0, 0));
        return summa_success();
    }
    uint8_t* tmp = malloc((size_t)k);
    assert(tmp);
    size_t actual = 0;
    for (int64_t i = 0; i < k; i++) {
        int b = 0;
        if (!summa_scheme_port_get_byte(p, &b)) {
            break;
        }
        tmp[actual++] = (uint8_t)b;
    }
    if (actual == 0) {
        free(tmp);
        *out = summa_make_scheme_eof();
        return summa_success();
    }
    const SummaSchemeBytevectorData bv = summa_scheme_bytevector_make(actual, 0);
    memcpy(bv->data, tmp, actual);
    free(tmp);
    *out = summa_make_scheme_bytevector(bv);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_read_bytevector_bang(const SummaSchemeEnvironment env,
                                                                  const SummaList              args,
                                                                  SummaSchemeValue*            out) {
    SummaSchemeError err = summa_scheme_require_arity_range("read-bytevector!", args, 1, 4);
    if (!err.had) {
        err = summa_scheme_require_type("read-bytevector!", args, 0, SummaSchemeBytevectorType);
    }
    if (err.had) {
        return err;
    }
    const SummaSchemeBytevectorData bv = args->value[0].value.bytevector.value;
    SummaSchemePort                 p  = nullptr;
    const SummaSchemeError          perr =
        summa_scheme_port_arg("read-bytevector!", env, args, 1, 0, true, false, false, true, &p);
    if (perr.had) {
        return perr;
    }
    size_t start = 0;
    size_t end   = 0;
    err          = summa_scheme_slice_range("read-bytevector!", args, 2, bv->length, &start, &end);
    if (err.had) {
        return err;
    }
    if (start == end) {
        *out = summa_make_scheme_integer(0);
        return summa_success();
    }
    size_t count = 0;
    for (size_t i = start; i < end; i++) {
        int b = 0;
        if (!summa_scheme_port_get_byte(p, &b)) {
            break;
        }
        bv->data[i] = (uint8_t)b;
        count++;
    }
    *out = (count == 0) ? summa_make_scheme_eof() : summa_make_scheme_integer((int64_t)count);
    return summa_success();
}

static SummaSchemeError
summa_scheme_builtin_write_char(const SummaSchemeEnvironment env, const SummaList args, SummaSchemeValue* out) {
    SummaSchemeError err = summa_scheme_require_arity_range("write-char", args, 1, 2);
    if (!err.had) {
        err = summa_scheme_require_type("write-char", args, 0, SummaSchemeCharacterType);
    }
    if (err.had) {
        return err;
    }
    SummaSchemePort        p    = nullptr;
    const SummaSchemeError perr = summa_scheme_port_arg("write-char", env, args, 1, 1, false, true, true, false, &p);
    if (perr.had) {
        return perr;
    }
    char               utf8[4];
    const size_t       ulen = summa_scheme_utf8_encode(args->value[0].value.character.value, utf8);
    SummaSchemeOutSink sink = {.fp = nullptr, .port = p};
    summa_scheme_sink_write(&sink, utf8, ulen);
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError
summa_scheme_builtin_write_string(const SummaSchemeEnvironment env, const SummaList args, SummaSchemeValue* out) {
    SummaSchemeError err = summa_scheme_require_arity_range("write-string", args, 1, 4);
    if (!err.had) {
        err = summa_scheme_require_type("write-string", args, 0, SummaSchemeStringType);
    }
    if (err.had) {
        return err;
    }
    SummaSchemePort        p    = nullptr;
    const SummaSchemeError perr = summa_scheme_port_arg("write-string", env, args, 1, 1, false, true, true, false, &p);
    if (perr.had) {
        return perr;
    }
    const SummaString s     = args->value[0].value.string.value;
    const size_t      clen  = summa_scheme_utf8_len(s->value, s->length);
    size_t            start = 0;
    size_t            end   = 0;
    err                     = summa_scheme_slice_range("write-string", args, 2, clen, &start, &end);
    if (err.had) {
        return err;
    }
    const size_t       bstart = summa_scheme_utf8_offset(s->value, s->length, start);
    const size_t       bend   = summa_scheme_utf8_offset(s->value, s->length, end);
    SummaSchemeOutSink sink   = {.fp = nullptr, .port = p};
    summa_scheme_sink_write(&sink, s->value + bstart, bend - bstart);
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError
summa_scheme_builtin_write_u8(const SummaSchemeEnvironment env, const SummaList args, SummaSchemeValue* out) {
    uint8_t          b   = 0;
    SummaSchemeError err = summa_scheme_require_arity_range("write-u8", args, 1, 2);
    if (!err.had) {
        err = summa_scheme_require_byte("write-u8", args, 0, &b);
    }
    if (err.had) {
        return err;
    }
    SummaSchemePort        p    = nullptr;
    const SummaSchemeError perr = summa_scheme_port_arg("write-u8", env, args, 1, 1, false, true, false, true, &p);
    if (perr.had) {
        return perr;
    }
    SummaSchemeOutSink sink = {.fp = nullptr, .port = p};
    summa_scheme_sink_write(&sink, &b, 1u);
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError
summa_scheme_builtin_write_bytevector(const SummaSchemeEnvironment env, const SummaList args, SummaSchemeValue* out) {
    SummaSchemeError err = summa_scheme_require_arity_range("write-bytevector", args, 1, 4);
    if (!err.had) {
        err = summa_scheme_require_type("write-bytevector", args, 0, SummaSchemeBytevectorType);
    }
    if (err.had) {
        return err;
    }
    SummaSchemePort        p = nullptr;
    const SummaSchemeError perr =
        summa_scheme_port_arg("write-bytevector", env, args, 1, 1, false, true, false, true, &p);
    if (perr.had) {
        return perr;
    }
    const SummaSchemeBytevectorData bv    = args->value[0].value.bytevector.value;
    size_t                          start = 0;
    size_t                          end   = 0;
    err = summa_scheme_slice_range("write-bytevector", args, 2, bv->length, &start, &end);
    if (err.had) {
        return err;
    }
    SummaSchemeOutSink sink = {.fp = nullptr, .port = p};
    summa_scheme_sink_write(&sink, bv->data + start, end - start);
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError
summa_scheme_builtin_flush_output_port(const SummaSchemeEnvironment env, const SummaList args, SummaSchemeValue* out) {
    const SummaSchemeError err = summa_scheme_require_arity_range("flush-output-port", args, 0, 1);
    if (err.had) {
        return err;
    }
    SummaSchemePort        p = nullptr;
    const SummaSchemeError perr =
        summa_scheme_port_arg("flush-output-port", env, args, 0, 1, false, true, false, false, &p);
    if (perr.had) {
        return perr;
    }
    FILE* fp = summa_scheme_port_resolved_fp(p);
    if (fp) {
        fflush(fp);
    }
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError summa_scheme_port_read_nonseekable_datum(SummaSchemePort p, SummaSchemeValue* out) {
    size_t len = 0;
    size_t cap = 256;
    char*  buf = malloc(cap);
    assert(buf);

    int  depth      = 0;
    bool in_str     = false;
    bool escaped    = false;
    bool in_comment = false;
    bool in_pipe    = false;
    bool started    = false;
    for (;;) {
        int ch = 0;
        if (!summa_scheme_port_get_byte(p, &ch)) {
            break;
        }
        if (!started && depth == 0 && !in_str && !in_pipe) {
            if (in_comment) {
                if (ch == '\n') {
                    in_comment = false;
                }
                continue;
            }
            if (isspace((unsigned char)ch)) {
                continue;
            }
            if (ch == ';') {
                in_comment = true;
                continue;
            }
            started = true;
        }
        if (started && depth == 0 && !in_str && !in_pipe && !in_comment &&
            (isspace((unsigned char)ch) || summa_scheme_read_is_delimiter((char)ch)) && len > 0) {
            const bool keep_close = (buf[0] != '(' && buf[0] != '#');
            if (!keep_close || ch != ')') {
                summa_scheme_port_unget_byte(p, (uint8_t)ch);
                break;
            }
        }
        if (len + 2u >= cap) {
            cap *= 2u;
            buf = realloc(buf, cap);
            assert(buf);
        }
        buf[len++] = (char)ch;
        if (in_comment) {
            if (ch == '\n') {
                in_comment = false;
            }
            continue;
        }
        if (escaped) {
            escaped = false;
            continue;
        }
        if (in_str) {
            if (ch == '\\') {
                escaped = true;
            } else if (ch == '"') {
                in_str = false;
                if (depth == 0) {
                    break;
                }
            }
            continue;
        }
        if (in_pipe) {
            if (ch == '\\') {
                escaped = true;
            } else if (ch == '|') {
                in_pipe = false;
                if (depth == 0) {
                    break;
                }
            }
            continue;
        }
        if (ch == ';') {
            in_comment = true;
        } else if (ch == '"') {
            in_str = true;
        } else if (ch == '|') {
            in_pipe = true;
        } else if (ch == '(') {
            depth++;
        } else if (ch == ')' && depth > 0) {
            depth--;
            if (depth == 0) {
                break;
            }
        }
    }
    buf[len] = '\0';

    SummaSchemeReadState rstate = {.fold_case = p->fold_case};
    const char*          cursor = buf;
    SummaSchemeError     err    = summa_scheme_read_skip_atmosphere_ex(&cursor, &rstate, 0);
    p->fold_case                = rstate.fold_case;
    if (err.had) {
        summa_scheme_read_state_dispose(&rstate, true);
        free(buf);
        return summa_make_read_error(err.message);
    }
    if (!*cursor) {
        summa_scheme_read_state_dispose(&rstate, false);
        free(buf);
        *out = summa_make_scheme_eof();
        return summa_success();
    }
    SummaSchemeValue datum = {};
    err                    = summa_scheme_read_with_state(cursor, &cursor, &rstate, &datum);
    p->fold_case           = rstate.fold_case;
    summa_scheme_read_state_dispose(&rstate, err.had);
    free(buf);
    if (err.had) {
        return summa_make_read_error(err.message);
    }
    *out = datum;
    return summa_success();
}

static SummaSchemeError
summa_scheme_builtin_read(const SummaSchemeEnvironment env, const SummaList args, SummaSchemeValue* out) {
    const SummaSchemeError err = summa_scheme_require_arity_range("read", args, 0, 1);
    if (err.had) {
        return err;
    }
    SummaSchemePort        p    = nullptr;
    const SummaSchemeError perr = summa_scheme_port_arg("read", env, args, 0, 0, true, false, true, false, &p);
    if (perr.had) {
        return perr;
    }

    if (p->kind == SUMMA_PORT_MEMORY) {
        SummaSchemeReadState rstate = {.fold_case = p->fold_case};
        const char*          start  = (const char*)(p->buf ? p->buf : (const uint8_t*)"");
        const char*          cursor = start + p->pos;
        SummaSchemeError     re     = summa_scheme_read_skip_atmosphere_ex(&cursor, &rstate, 0);
        p->fold_case                = rstate.fold_case;
        p->pos                      = (size_t)(cursor - start);
        if (re.had) {
            summa_scheme_read_state_dispose(&rstate, true);
            return summa_make_read_error(re.message);
        }
        if (!*cursor) {
            summa_scheme_read_state_dispose(&rstate, false);
            *out = summa_make_scheme_eof();
            return summa_success();
        }
        SummaSchemeValue datum = {};
        re                     = summa_scheme_read_with_state(cursor, &cursor, &rstate, &datum);
        p->fold_case           = rstate.fold_case;
        p->pos                 = (size_t)(cursor - start);
        summa_scheme_read_state_dispose(&rstate, re.had);
        if (re.had) {
            return summa_make_read_error(re.message);
        }
        *out = datum;
        return summa_success();
    }

    FILE* fp = summa_scheme_port_resolved_fp(p);
    if (!fp) {
        *out = summa_make_scheme_eof();
        return summa_success();
    }
    const long file_start = ftell(fp);
    if (file_start < 0) {
        return summa_scheme_port_read_nonseekable_datum(p, out);
    }

    uint8_t      prefix[4]  = {};
    const size_t prefix_len = p->peek_len;
    for (size_t i = 0; i < prefix_len; i++) {
        prefix[i] = p->peek_buf[p->peek_len - 1u - i];
    }
    p->peek_len = 0;

    size_t cap = prefix_len + 256u;
    size_t len = prefix_len;
    char*  buf = malloc(cap);
    assert(buf);
    if (prefix_len > 0) {
        memcpy(buf, prefix, prefix_len);
    }
    for (;;) {
        if (len + 4096u >= cap) {
            cap = (cap * 2u > len + 4096u + 1u) ? (cap * 2u) : (len + 4096u + 1u);
            buf = realloc(buf, cap);
            assert(buf);
        }
        const size_t n = fread(buf + len, 1u, 4096u, fp);
        len += n;
        if (n < 4096u) {
            break;
        }
    }
    buf[len] = '\0';

    SummaSchemeReadState rstate = {.fold_case = p->fold_case};
    const char*          cursor = buf;
    SummaSchemeError     re     = summa_scheme_read_skip_atmosphere_ex(&cursor, &rstate, 0);
    p->fold_case                = rstate.fold_case;
    if (re.had) {
        summa_scheme_read_state_dispose(&rstate, true);
        free(buf);
        return summa_make_read_error(re.message);
    }
    if (!*cursor) {
        summa_scheme_read_state_dispose(&rstate, false);
        free(buf);
        *out = summa_make_scheme_eof();
        return summa_success();
    }
    SummaSchemeValue datum = {};
    re                     = summa_scheme_read_with_state(cursor, &cursor, &rstate, &datum);
    const size_t consumed  = (size_t)(cursor - buf);
    p->fold_case           = rstate.fold_case;
    summa_scheme_read_state_dispose(&rstate, re.had);
    free(buf);

    if (consumed >= prefix_len) {
        (void)fseek(fp, file_start + (long)(consumed - prefix_len), SEEK_SET);
    } else {
        (void)fseek(fp, file_start, SEEK_SET);
        for (size_t i = prefix_len; i > consumed; i--) {
            summa_scheme_port_unget_byte(p, prefix[i - 1u]);
        }
    }
    if (re.had) {
        return summa_make_read_error(re.message);
    }
    *out = datum;
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_open_file_impl(
    const char* name, bool is_input, bool is_textual, const SummaList args, SummaSchemeValue* out) {
    const char*      path = nullptr;
    SummaSchemeError err  = summa_scheme_require_arity(name, args, 1);
    if (!err.had) {
        err = summa_scheme_require_cstr_no_nul(name, &args->value[0], true, &path);
    }
    if (err.had) {
        return err;
    }
    FILE* fp = fopen(path, is_input ? "rb" : "wb");
    if (!fp) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - cannot open file: %.900s", name, path);
        return summa_make_file_error(ERROR_MESSAGE);
    }
    *out = summa_make_scheme_port(summa_scheme_port_make_file(fp, is_input, !is_input, is_textual));
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_open_input_file([[maybe_unused]] const SummaSchemeEnvironment env,
                                                             const SummaList                               args,
                                                             SummaSchemeValue*                             out) {
    return summa_scheme_builtin_open_file_impl("open-input-file", true, true, args, out);
}

static SummaSchemeError summa_scheme_builtin_open_binary_input_file([[maybe_unused]] const SummaSchemeEnvironment env,
                                                                    const SummaList                               args,
                                                                    SummaSchemeValue* out) {
    return summa_scheme_builtin_open_file_impl("open-binary-input-file", true, false, args, out);
}

static SummaSchemeError summa_scheme_builtin_open_output_file([[maybe_unused]] const SummaSchemeEnvironment env,
                                                              const SummaList                               args,
                                                              SummaSchemeValue*                             out) {
    return summa_scheme_builtin_open_file_impl("open-output-file", false, true, args, out);
}

static SummaSchemeError summa_scheme_builtin_open_binary_output_file([[maybe_unused]] const SummaSchemeEnvironment env,
                                                                     const SummaList   args,
                                                                     SummaSchemeValue* out) {
    return summa_scheme_builtin_open_file_impl("open-binary-output-file", false, false, args, out);
}

static SummaSchemeError summa_scheme_builtin_file_exists([[maybe_unused]] const SummaSchemeEnvironment env,
                                                         const SummaList                               args,
                                                         SummaSchemeValue*                             out) {
    const char*      path = nullptr;
    SummaSchemeError err  = summa_scheme_require_arity("file-exists?", args, 1);
    if (!err.had) {
        err = summa_scheme_require_cstr_no_nul("file-exists?", &args->value[0], true, &path);
    }
    if (err.had) {
        return err;
    }
    FILE* fp = fopen(path, "rb");
    if (fp) {
        fclose(fp);
        *out = summa_make_scheme_boolean(true);
    } else {
        *out = summa_make_scheme_boolean(false);
    }
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_delete_file([[maybe_unused]] const SummaSchemeEnvironment env,
                                                         const SummaList                               args,
                                                         SummaSchemeValue*                             out) {
    const char*      path = nullptr;
    SummaSchemeError err  = summa_scheme_require_arity("delete-file", args, 1);
    if (!err.had) {
        err = summa_scheme_require_cstr_no_nul("delete-file", &args->value[0], true, &path);
    }
    if (err.had) {
        return err;
    }
    if (remove(path) != 0) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "delete-file - cannot remove file: %.900s", path);
        return summa_make_file_error(ERROR_MESSAGE);
    }
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_current_second([[maybe_unused]] const SummaSchemeEnvironment env,
                                                            const SummaList                               args,
                                                            SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity("current-second", args, 0);
    if (err.had) {
        return err;
    }
    struct timespec ts = {};
    (void)timespec_get(&ts, TIME_UTC);
    *out = summa_make_scheme_floating((double)ts.tv_sec + (double)ts.tv_nsec * 1e-9);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_current_jiffy([[maybe_unused]] const SummaSchemeEnvironment env,
                                                           const SummaList                               args,
                                                           SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity("current-jiffy", args, 0);
    if (err.had) {
        return err;
    }
    struct timespec ts = {};
    (void)timespec_get(&ts, TIME_UTC);
    const int64_t j = (int64_t)ts.tv_sec * INT64_C(1000000) + (int64_t)(ts.tv_nsec / 1000L);
    *out            = summa_make_scheme_integer(j);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_jiffies_per_second([[maybe_unused]] const SummaSchemeEnvironment env,
                                                                const SummaList                               args,
                                                                SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity("jiffies-per-second", args, 0);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_integer(1000000);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_command_line([[maybe_unused]] const SummaSchemeEnvironment env,
                                                          const SummaList                               args,
                                                          SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity("command-line", args, 0);
    if (err.had) {
        return err;
    }
    if (!SUMMA_SCHEME_CMD_ARGV || SUMMA_SCHEME_CMD_ARGC <= 0) {
        const SummaSchemeValue s = summa_make_scheme_string("summa");
        *out                     = summa_scheme_pair_make(s, summa_make_scheme_null());
        return summa_success();
    }
    SummaSchemeValue list = summa_make_scheme_null();
    for (int i = SUMMA_SCHEME_CMD_ARGC; i > 0; i--) {
        const char*            arg = SUMMA_SCHEME_CMD_ARGV[i - 1];
        const SummaSchemeValue s   = summa_make_scheme_string(arg ? arg : "");
        list                       = summa_scheme_pair_make(s, list);
    }
    *out = list;
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_get_env_var([[maybe_unused]] const SummaSchemeEnvironment env,
                                                         const SummaList                               args,
                                                         SummaSchemeValue*                             out) {
    const char*      key = nullptr;
    SummaSchemeError err = summa_scheme_require_arity("get-environment-variable", args, 1);
    if (!err.had) {
        err = summa_scheme_require_cstr_no_nul("get-environment-variable", &args->value[0], false, &key);
    }
    if (err.had) {
        return err;
    }
    if (SUMMA_SCHEME_ENVP) {
        const size_t klen = strlen(key);
        for (size_t i = 0; SUMMA_SCHEME_ENVP[i]; i++) {
            const char* e = SUMMA_SCHEME_ENVP[i];
            if (strncmp(e, key, klen) == 0 && e[klen] == '=') {
                *out = summa_make_scheme_string(e + klen + 1u);
                return summa_success();
            }
        }
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    const char* val = getenv(key);
    *out            = val ? summa_make_scheme_string(val) : summa_make_scheme_boolean(false);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_get_env_vars([[maybe_unused]] const SummaSchemeEnvironment env,
                                                          const SummaList                               args,
                                                          SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity("get-environment-variables", args, 0);
    if (err.had) {
        return err;
    }
    if (!SUMMA_SCHEME_ENVP) {
        *out = summa_make_scheme_null();
        return summa_success();
    }
    size_t count = 0;
    while (SUMMA_SCHEME_ENVP[count]) {
        count++;
    }
    SummaSchemeValue alist = summa_make_scheme_null();
    for (size_t i = count; i > 0; i--) {
        const char*            entry = SUMMA_SCHEME_ENVP[i - 1u];
        const char*            eq    = strchr(entry, '=');
        const size_t           klen  = eq ? (size_t)(eq - entry) : strlen(entry);
        const SummaSchemeValue k     = {.type         = SummaSchemeStringType,
                                        .value.string = {.value = summa_scheme_string_make_n(entry, klen)}};
        const SummaSchemeValue v     = summa_make_scheme_string(eq ? (eq + 1) : "");
        const SummaSchemeValue pair  = summa_scheme_pair_make(k, v);
        alist                        = summa_scheme_pair_make(pair, alist);
    }
    *out = alist;
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_features([[maybe_unused]] const SummaSchemeEnvironment env,
                                                      const SummaList                               args,
                                                      SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity("features", args, 0);
    if (err.had) {
        return err;
    }
    const uint16_t endian_test   = 1u;
    const bool     little_endian = (*((const uint8_t*)&endian_test) == 1u);
    const char*    feats[]       = {
        "r7rs",
        "exact-closed",
        "exact-complex",
        "ieee-float",
        "full-unicode",
        "ratios",
        little_endian ? "little-endian" : "big-endian",
        "summa",
    };
    const size_t     n    = sizeof(feats) / sizeof(feats[0]);
    SummaSchemeValue list = summa_make_scheme_null();
    for (size_t i = n; i > 0; i--) {
        list = summa_scheme_pair_make(summa_make_scheme_symbol(feats[i - 1u]), list);
    }
    *out = list;
    return summa_success();
}

static SummaSchemeError
summa_scheme_builtin_environment(const SummaSchemeEnvironment env, const SummaList args, SummaSchemeValue* out) {
    const SummaSchemeLibRegistry reg    = summa_scheme_env_get_registry(env);
    const SummaSchemeEnvironment target = summa_scheme_environment_make(nullptr);
    target->lib_registry                = summa_scheme_rc_retain(reg);
    for (size_t i = 0; i < args->length; i++) {
        SummaSchemeBindingList_t imported = {};
        summa_binding_list_init_with_capacity(&imported, 0);
        const SummaSchemeError ierr = summa_scheme_eval_import_set(reg, &args->value[i], &imported);
        if (ierr.had) {
            for (size_t j = 0; j < imported.length; j++) {
                summa_scheme_value_free(&imported.value[j].value);
            }
            summa_binding_list_dispose(&imported);
            summa_scheme_environment_release(target);
            return ierr;
        }
        for (size_t j = 0; j < imported.length; j++) {
            summa_scheme_environment_set(target, imported.value[j]);
        }
        summa_binding_list_dispose(&imported);
    }
    target->immutable           = true;
    const SummaSchemeEnvSpec es = summa_scheme_env_spec_make(target, true);
    summa_scheme_environment_release(target);
    *out = summa_make_scheme_env_spec(es);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_interaction_environment(const SummaSchemeEnvironment env,
                                                                     const SummaList              args,
                                                                     SummaSchemeValue*            out) {
    const SummaSchemeError err = summa_scheme_require_arity("interaction-environment", args, 0);
    if (err.had) {
        return err;
    }
    SummaSchemeEnvironment root = env;
    while (root && root->parent) {
        root = root->parent;
    }
    *out = summa_make_scheme_env_spec(summa_scheme_env_spec_make(root, false));
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_report_env_impl(
    const char* name, bool null_only, const SummaSchemeEnvironment env, const SummaList args, SummaSchemeValue* out) {
    SummaSchemeError err = summa_scheme_require_arity(name, args, 1);
    if (!err.had) {
        err = summa_scheme_require_type(name, args, 0, SummaSchemeIntegerType);
    }
    if (err.had) {
        return err;
    }
    if (args->value[0].value.integer.value != 5) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - only version 5 is supported", name);
        return summa_make_error(ERROR_MESSAGE);
    }
    const SummaSchemeLibRegistry reg    = summa_scheme_env_get_registry(env);
    const SummaSchemeEnvironment target = summa_scheme_environment_make(nullptr);
    target->lib_registry                = summa_scheme_rc_retain(reg);
    if (null_only) {
        err = summa_scheme_null_env_populate(target);
    } else {
        SummaSchemeValue r5rs_name =
            summa_scheme_pair_make(summa_make_scheme_symbol("scheme"),
                                   summa_scheme_pair_make(summa_make_scheme_symbol("r5rs"), summa_make_scheme_null()));
        SummaSchemeBindingList_t imported = {};
        summa_binding_list_init_with_capacity(&imported, 0);
        err = summa_scheme_eval_import_set(reg, &r5rs_name, &imported);
        summa_scheme_value_free(&r5rs_name);
        for (size_t i = 0; !err.had && i < imported.length; i++) {
            summa_scheme_environment_set(target, imported.value[i]);
        }
        if (err.had) {
            for (size_t i = 0; i < imported.length; i++) {
                summa_scheme_value_free(&imported.value[i].value);
            }
        }
        summa_binding_list_dispose(&imported);
    }
    if (err.had) {
        summa_scheme_environment_release(target);
        return err;
    }
    target->immutable           = true;
    const SummaSchemeEnvSpec es = summa_scheme_env_spec_make(target, true);
    summa_scheme_environment_release(target);
    *out = summa_make_scheme_env_spec(es);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_scheme_report_environment(const SummaSchemeEnvironment env,
                                                                       const SummaList              args,
                                                                       SummaSchemeValue*            out) {
    return summa_scheme_builtin_report_env_impl("scheme-report-environment", false, env, args, out);
}

static SummaSchemeError
summa_scheme_builtin_null_environment(const SummaSchemeEnvironment env, const SummaList args, SummaSchemeValue* out) {
    return summa_scheme_builtin_report_env_impl("null-environment", true, env, args, out);
}

static SummaSchemeError summa_scheme_builtin_cek_only([[maybe_unused]] const SummaSchemeEnvironment env,
                                                      [[maybe_unused]] const SummaList              args,
                                                      [[maybe_unused]] SummaSchemeValue*            out) {
    return summa_make_error("internal: procedure must run inside CEK evaluator");
}

static const SummaSchemeBuiltin SUMMA_SCHEME_BUILTINS[] = {
    {"+", summa_scheme_builtin_add},
    {"-", summa_scheme_builtin_subtract},
    {"*", summa_scheme_builtin_multiply},
    {"/", summa_scheme_builtin_divide},
    {"=", summa_scheme_builtin_numeric_equal},
    {"<", summa_scheme_builtin_less},
    {">", summa_scheme_builtin_greater},
    {"<=", summa_scheme_builtin_less_equal},
    {">=", summa_scheme_builtin_greater_equal},
    {"max", summa_scheme_builtin_max},
    {"min", summa_scheme_builtin_min},
    {"abs", summa_scheme_builtin_abs},
    {"quotient", summa_scheme_builtin_quotient},
    {"remainder", summa_scheme_builtin_remainder},
    {"modulo", summa_scheme_builtin_modulo},
    {"floor/", summa_scheme_builtin_floor_slash},
    {"floor-quotient", summa_scheme_builtin_floor_quotient},
    {"floor-remainder", summa_scheme_builtin_floor_remainder},
    {"truncate/", summa_scheme_builtin_truncate_slash},
    {"truncate-quotient", summa_scheme_builtin_truncate_quotient},
    {"truncate-remainder", summa_scheme_builtin_truncate_remainder},
    {"exact-integer-sqrt", summa_scheme_builtin_exact_integer_sqrt},
    {"gcd", summa_scheme_builtin_gcd},
    {"lcm", summa_scheme_builtin_lcm},
    {"numerator", summa_scheme_builtin_numerator},
    {"denominator", summa_scheme_builtin_denominator},
    {"floor", summa_scheme_builtin_floor},
    {"ceiling", summa_scheme_builtin_ceiling},
    {"truncate", summa_scheme_builtin_truncate},
    {"round", summa_scheme_builtin_round},
    {"rationalize", summa_scheme_builtin_rationalize},
    {"square", summa_scheme_builtin_square},
    {"expt", summa_scheme_builtin_expt},
    {"exact", summa_scheme_builtin_exact},
    {"inexact", summa_scheme_builtin_inexact},
    {"exact->inexact", summa_scheme_builtin_exact_to_inexact},
    {"inexact->exact", summa_scheme_builtin_inexact_to_exact},
    {"zero?", summa_scheme_builtin_is_zero},
    {"positive?", summa_scheme_builtin_is_positive},
    {"negative?", summa_scheme_builtin_is_negative},
    {"odd?", summa_scheme_builtin_is_odd},
    {"even?", summa_scheme_builtin_is_even},
    {"finite?", summa_scheme_builtin_is_finite},
    {"infinite?", summa_scheme_builtin_is_infinite},
    {"nan?", summa_scheme_builtin_is_nan},
    {"not", summa_scheme_builtin_not},
    {"boolean?", summa_scheme_builtin_is_boolean},
    {"boolean=?", summa_scheme_builtin_boolean_eq},
    {"bytevector?", summa_scheme_builtin_is_bytevector},
    {"char?", summa_scheme_builtin_is_char},
    {"char=?", summa_scheme_builtin_char_eq},
    {"char<?", summa_scheme_builtin_char_lt},
    {"char>?", summa_scheme_builtin_char_gt},
    {"char<=?", summa_scheme_builtin_char_le},
    {"char>=?", summa_scheme_builtin_char_ge},
    {"char-ci=?", summa_scheme_builtin_char_ci_eq},
    {"char-ci<?", summa_scheme_builtin_char_ci_lt},
    {"char-ci>?", summa_scheme_builtin_char_ci_gt},
    {"char-ci<=?", summa_scheme_builtin_char_ci_le},
    {"char-ci>=?", summa_scheme_builtin_char_ci_ge},
    {"char-alphabetic?", summa_scheme_builtin_char_alphabetic},
    {"char-numeric?", summa_scheme_builtin_char_numeric},
    {"char-whitespace?", summa_scheme_builtin_char_whitespace},
    {"char-upper-case?", summa_scheme_builtin_char_upper},
    {"char-lower-case?", summa_scheme_builtin_char_lower},
    {"char-upcase", summa_scheme_builtin_char_upcase},
    {"char-downcase", summa_scheme_builtin_char_downcase},
    {"char-foldcase", summa_scheme_builtin_char_foldcase},
    {"digit-value", summa_scheme_builtin_digit_value},
    {"number?", summa_scheme_builtin_is_number},
    {"complex?", summa_scheme_builtin_is_complex},
    {"real?", summa_scheme_builtin_is_real},
    {"rational?", summa_scheme_builtin_is_rational},
    {"integer?", summa_scheme_builtin_is_integer},
    {"exact?", summa_scheme_builtin_is_exact},
    {"inexact?", summa_scheme_builtin_is_inexact},
    {"exact-integer?", summa_scheme_builtin_is_exact_integer},
    {"make-rectangular", summa_scheme_builtin_make_rectangular},
    {"make-polar", summa_scheme_builtin_make_polar},
    {"real-part", summa_scheme_builtin_real_part},
    {"imag-part", summa_scheme_builtin_imag_part},
    {"magnitude", summa_scheme_builtin_magnitude},
    {"angle", summa_scheme_builtin_angle},
    {"exp", summa_scheme_builtin_exp},
    {"log", summa_scheme_builtin_log},
    {"sin", summa_scheme_builtin_sin},
    {"cos", summa_scheme_builtin_cos},
    {"tan", summa_scheme_builtin_tan},
    {"asin", summa_scheme_builtin_asin},
    {"acos", summa_scheme_builtin_acos},
    {"atan", summa_scheme_builtin_atan},
    {"sqrt", summa_scheme_builtin_sqrt},
    {"string?", summa_scheme_builtin_is_string},
    {"symbol?", summa_scheme_builtin_is_symbol},
    {"symbol=?", summa_scheme_builtin_symbol_eq},
    {"vector?", summa_scheme_builtin_is_vector},
    {"list?", summa_scheme_builtin_is_list},
    {"eq?", summa_scheme_builtin_eq},
    {"eqv?", summa_scheme_builtin_eqv},
    {"equal?", summa_scheme_builtin_equal},
    {"display", summa_scheme_builtin_display},
    {"write", summa_scheme_builtin_write},
    {"write-shared", summa_scheme_builtin_write_shared},
    {"write-simple", summa_scheme_builtin_write_simple},
    {"newline", summa_scheme_builtin_newline},
    {"make-string", summa_scheme_builtin_make_string},
    {"string", summa_scheme_builtin_string},
    {"string-length", summa_scheme_builtin_string_length},
    {"string-ref", summa_scheme_builtin_string_ref},
    {"string-set!", summa_scheme_builtin_string_set},
    {"string-append", summa_scheme_builtin_string_append},
    {"substring", summa_scheme_builtin_substring},
    {"string=?", summa_scheme_builtin_string_equal},
    {"string<?", summa_scheme_builtin_string_lt},
    {"string>?", summa_scheme_builtin_string_gt},
    {"string<=?", summa_scheme_builtin_string_le},
    {"string>=?", summa_scheme_builtin_string_ge},
    {"string-ci=?", summa_scheme_builtin_string_ci_eq},
    {"string-ci<?", summa_scheme_builtin_string_ci_lt},
    {"string-ci>?", summa_scheme_builtin_string_ci_gt},
    {"string-ci<=?", summa_scheme_builtin_string_ci_le},
    {"string-ci>=?", summa_scheme_builtin_string_ci_ge},
    {"string-upcase", summa_scheme_builtin_string_upcase},
    {"string-downcase", summa_scheme_builtin_string_downcase},
    {"string-foldcase", summa_scheme_builtin_string_foldcase},
    {"string-copy", summa_scheme_builtin_string_copy},
    {"string-copy!", summa_scheme_builtin_string_copy_bang},
    {"string-fill!", summa_scheme_builtin_string_fill},
    {"string->list", summa_scheme_builtin_string_to_list},
    {"list->string", summa_scheme_builtin_list_to_string},
    {"string->utf8", summa_scheme_builtin_string_to_utf8},
    {"utf8->string", summa_scheme_builtin_utf8_to_string},
    {"char->integer", summa_scheme_builtin_char_to_integer},
    {"integer->char", summa_scheme_builtin_integer_to_char},
    {"number->string", summa_scheme_builtin_number_to_string},
    {"string->number", summa_scheme_builtin_string_to_number},
    {"symbol->string", summa_scheme_builtin_symbol_to_string},
    {"string->symbol", summa_scheme_builtin_string_to_symbol},
    {"make-vector", summa_scheme_builtin_make_vector},
    {"vector", summa_scheme_builtin_vector},
    {"vector-length", summa_scheme_builtin_vector_length},
    {"vector-ref", summa_scheme_builtin_vector_ref},
    {"vector-set!", summa_scheme_builtin_vector_set},
    {"vector->list", summa_scheme_builtin_vector_to_list},
    {"list->vector", summa_scheme_builtin_list_to_vector},
    {"vector->string", summa_scheme_builtin_vector_to_string},
    {"string->vector", summa_scheme_builtin_string_to_vector},
    {"vector-copy", summa_scheme_builtin_vector_copy},
    {"vector-copy!", summa_scheme_builtin_vector_copy_bang},
    {"vector-append", summa_scheme_builtin_vector_append},
    {"vector-fill!", summa_scheme_builtin_vector_fill},
    {"make-bytevector", summa_scheme_builtin_make_bytevector},
    {"bytevector", summa_scheme_builtin_bytevector},
    {"bytevector-length", summa_scheme_builtin_bytevector_length},
    {"bytevector-u8-ref", summa_scheme_builtin_bytevector_u8_ref},
    {"bytevector-u8-set!", summa_scheme_builtin_bytevector_u8_set},
    {"bytevector-copy", summa_scheme_builtin_bytevector_copy},
    {"bytevector-copy!", summa_scheme_builtin_bytevector_copy_bang},
    {"bytevector-append", summa_scheme_builtin_bytevector_append},
    {"cons", summa_scheme_builtin_cons},
    {"car", summa_scheme_builtin_car},
    {"cdr", summa_scheme_builtin_cdr},
    {"set-car!", summa_scheme_builtin_set_car},
    {"set-cdr!", summa_scheme_builtin_set_cdr},
    {"caar", summa_scheme_builtin_caar},
    {"cadr", summa_scheme_builtin_cadr},
    {"cdar", summa_scheme_builtin_cdar},
    {"cddr", summa_scheme_builtin_cddr},
    {"caaar", summa_scheme_builtin_caaar},
    {"caadr", summa_scheme_builtin_caadr},
    {"cadar", summa_scheme_builtin_cadar},
    {"caddr", summa_scheme_builtin_caddr},
    {"cdaar", summa_scheme_builtin_cdaar},
    {"cdadr", summa_scheme_builtin_cdadr},
    {"cddar", summa_scheme_builtin_cddar},
    {"cdddr", summa_scheme_builtin_cdddr},
    {"caaaar", summa_scheme_builtin_caaaar},
    {"caaadr", summa_scheme_builtin_caaadr},
    {"caadar", summa_scheme_builtin_caadar},
    {"caaddr", summa_scheme_builtin_caaddr},
    {"cadaar", summa_scheme_builtin_cadaar},
    {"cadadr", summa_scheme_builtin_cadadr},
    {"caddar", summa_scheme_builtin_caddar},
    {"cadddr", summa_scheme_builtin_cadddr},
    {"cdaaar", summa_scheme_builtin_cdaaar},
    {"cdaadr", summa_scheme_builtin_cdaadr},
    {"cdadar", summa_scheme_builtin_cdadar},
    {"cdaddr", summa_scheme_builtin_cdaddr},
    {"cddaar", summa_scheme_builtin_cddaar},
    {"cddadr", summa_scheme_builtin_cddadr},
    {"cdddar", summa_scheme_builtin_cdddar},
    {"cddddr", summa_scheme_builtin_cddddr},
    {"list", summa_scheme_builtin_list},
    {"make-list", summa_scheme_builtin_make_list},
    {"length", summa_scheme_builtin_length},
    {"append", summa_scheme_builtin_append},
    {"list-tail", summa_scheme_builtin_list_tail},
    {"list-ref", summa_scheme_builtin_list_ref},
    {"list-set!", summa_scheme_builtin_list_set},
    {"list-copy", summa_scheme_builtin_list_copy},
    {"reverse", summa_scheme_builtin_reverse},
    {"memq", summa_scheme_builtin_memq},
    {"memv", summa_scheme_builtin_memv},
    {"member", summa_scheme_builtin_member},
    {"assq", summa_scheme_builtin_assq},
    {"assv", summa_scheme_builtin_assv},
    {"assoc", summa_scheme_builtin_assoc},
    {"null?", summa_scheme_builtin_is_null},
    {"pair?", summa_scheme_builtin_is_pair},
    {"procedure?", summa_scheme_builtin_is_procedure},
    {"values", summa_scheme_builtin_values},
    {"call/cc", summa_scheme_builtin_cek_only},
    {"call-with-current-continuation", summa_scheme_builtin_cek_only},
    {"call-with-values", summa_scheme_builtin_cek_only},
    {"dynamic-wind", summa_scheme_builtin_cek_only},
    {"apply", summa_scheme_builtin_cek_only},
    {"map", summa_scheme_builtin_cek_only},
    {"for-each", summa_scheme_builtin_cek_only},
    {"vector-map", summa_scheme_builtin_cek_only},
    {"vector-for-each", summa_scheme_builtin_cek_only},
    {"string-map", summa_scheme_builtin_cek_only},
    {"string-for-each", summa_scheme_builtin_cek_only},
    {"promise?", summa_scheme_builtin_is_promise},
    {"make-promise", summa_scheme_builtin_make_promise},
    {"force", summa_scheme_builtin_cek_only},
    {"make-parameter", summa_scheme_builtin_cek_only},
    {"with-exception-handler", summa_scheme_builtin_cek_only},
    {"raise", summa_scheme_builtin_cek_only},
    {"raise-continuable", summa_scheme_builtin_cek_only},
    {"error", summa_scheme_builtin_cek_only},
    {"error-object?", summa_scheme_builtin_is_error_object},
    {"error-object-message", summa_scheme_builtin_error_object_message},
    {"error-object-irritants", summa_scheme_builtin_error_object_irritants},
    {"read-error?", summa_scheme_builtin_is_read_error},
    {"file-error?", summa_scheme_builtin_is_file_error},
    {"port?", summa_scheme_builtin_is_port},
    {"input-port?", summa_scheme_builtin_is_input_port},
    {"output-port?", summa_scheme_builtin_is_output_port},
    {"textual-port?", summa_scheme_builtin_is_textual_port},
    {"binary-port?", summa_scheme_builtin_is_binary_port},
    {"input-port-open?", summa_scheme_builtin_is_input_port_open},
    {"output-port-open?", summa_scheme_builtin_is_output_port_open},
    {"eof-object", summa_scheme_builtin_eof_object},
    {"eof-object?", summa_scheme_builtin_is_eof_object},
    {"close-port", summa_scheme_builtin_close_port},
    {"close-input-port", summa_scheme_builtin_close_input_port},
    {"close-output-port", summa_scheme_builtin_close_output_port},
    {"open-input-string", summa_scheme_builtin_open_input_string},
    {"open-output-string", summa_scheme_builtin_open_output_string},
    {"get-output-string", summa_scheme_builtin_get_output_string},
    {"open-input-bytevector", summa_scheme_builtin_open_input_bytevector},
    {"open-output-bytevector", summa_scheme_builtin_open_output_bytevector},
    {"get-output-bytevector", summa_scheme_builtin_get_output_bytevector},
    {"read-char", summa_scheme_builtin_read_char},
    {"peek-char", summa_scheme_builtin_peek_char},
    {"char-ready?", summa_scheme_builtin_char_ready},
    {"read-line", summa_scheme_builtin_read_line},
    {"read-string", summa_scheme_builtin_read_string},
    {"read-u8", summa_scheme_builtin_read_u8},
    {"peek-u8", summa_scheme_builtin_peek_u8},
    {"u8-ready?", summa_scheme_builtin_u8_ready},
    {"read-bytevector", summa_scheme_builtin_read_bytevector},
    {"read-bytevector!", summa_scheme_builtin_read_bytevector_bang},
    {"write-char", summa_scheme_builtin_write_char},
    {"write-string", summa_scheme_builtin_write_string},
    {"write-u8", summa_scheme_builtin_write_u8},
    {"write-bytevector", summa_scheme_builtin_write_bytevector},
    {"flush-output-port", summa_scheme_builtin_flush_output_port},
    {"call-with-port", summa_scheme_builtin_cek_only},
    {"read", summa_scheme_builtin_read},
    {"open-input-file", summa_scheme_builtin_open_input_file},
    {"open-binary-input-file", summa_scheme_builtin_open_binary_input_file},
    {"open-output-file", summa_scheme_builtin_open_output_file},
    {"open-binary-output-file", summa_scheme_builtin_open_binary_output_file},
    {"file-exists?", summa_scheme_builtin_file_exists},
    {"delete-file", summa_scheme_builtin_delete_file},
    {"call-with-input-file", summa_scheme_builtin_cek_only},
    {"call-with-output-file", summa_scheme_builtin_cek_only},
    {"with-input-from-file", summa_scheme_builtin_cek_only},
    {"with-output-to-file", summa_scheme_builtin_cek_only},
    {"current-second", summa_scheme_builtin_current_second},
    {"current-jiffy", summa_scheme_builtin_current_jiffy},
    {"jiffies-per-second", summa_scheme_builtin_jiffies_per_second},
    {"command-line", summa_scheme_builtin_command_line},
    {"get-environment-variable", summa_scheme_builtin_get_env_var},
    {"get-environment-variables", summa_scheme_builtin_get_env_vars},
    {"exit", summa_scheme_builtin_cek_only},
    {"emergency-exit", summa_scheme_builtin_cek_only},
    {"features", summa_scheme_builtin_features},
    {"load", summa_scheme_builtin_cek_only},
    {"eval", summa_scheme_builtin_cek_only},
    {"environment", summa_scheme_builtin_environment},
    {"interaction-environment", summa_scheme_builtin_interaction_environment},
    {"scheme-report-environment", summa_scheme_builtin_scheme_report_environment},
    {"null-environment", summa_scheme_builtin_null_environment},
};

#define SUMMA_SCHEME_BUILTIN_COUNT (sizeof(SUMMA_SCHEME_BUILTINS) / sizeof(SUMMA_SCHEME_BUILTINS[0]))

static SummaSchemeSymbolName SUMMA_SCHEME_BUILTIN_SYMBOLS[SUMMA_SCHEME_BUILTIN_COUNT];

static size_t summa_scheme_builtin_count(void) {
    return SUMMA_SCHEME_BUILTIN_COUNT;
}

static SummaSchemeSymbolName summa_scheme_builtin_symbol(size_t index) {
    return SUMMA_SCHEME_BUILTIN_SYMBOLS[index];
}

SummaSchemeError summa_scheme_procedure_dispatch_global(const SummaSchemeEnvironment env,
                                                        SummaSchemeProcedure         proc,
                                                        const SummaList              args,
                                                        SummaSchemeValue*            out) {
    for (size_t i = 0; i < SUMMA_SCHEME_BUILTIN_COUNT; i++) {
        if (proc.name == SUMMA_SCHEME_BUILTIN_SYMBOLS[i]) {
            return SUMMA_SCHEME_BUILTINS[i].fn(env, args, out);
        }
    }
    snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "Unknown builtin procedure: %.960s", proc.name->value);
    return summa_make_error(ERROR_MESSAGE);
}

#pragma endregion Builtin procedures

#pragma region Special forms

static SummaSchemeError summa_scheme_parse_formals(const char*             name,
                                                   const SummaSchemeValue* formals,
                                                   SummaSchemeSymbolList*  out_bindings,
                                                   SummaSchemeSymbolName*  out_rest,
                                                   uint64_t*               out_rest_mark) {
    SummaSchemeFormView     view = {};
    const SummaSchemeValue* tail = nullptr;
    const SummaSchemeError  verr = summa_scheme_flatten_list_view(
        formals, &view, &tail, "lambda - circular parameter list", "lambda - invalid parameter list");
    if (verr.had) {
        return verr;
    }

    SummaSchemeSymbolName rest      = nullptr;
    uint64_t              rest_mark = 0u;
    if (summa_scheme_is_id(tail)) {
        rest      = summa_scheme_id_sym(tail);
        rest_mark = summa_scheme_id_mark(tail);
    } else if (tail->type != SummaSchemeNullType) {
        summa_scheme_form_view_dispose(&view);
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%.900s - parameter list must be a list or symbol", name);
        return summa_make_error(ERROR_MESSAGE);
    }

    for (size_t i = 0; i < view.length; i++) {
        if (!summa_scheme_is_id(view.ptrs[i])) {
            summa_scheme_form_view_dispose(&view);
            snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%.900s - parameter names must be symbols", name);
            return summa_make_error(ERROR_MESSAGE);
        }
    }

    const RefCount ref = ref_count_make_with_destructor(SummaSchemeSymbolList_t, summa_scheme_symbol_list_destroy);
    assert(ref);
    const SummaSchemeSymbolList bindings = ref_count_as(ref, SummaSchemeSymbolList);
    summa_symbol_list_init_with_capacity(bindings, view.length);
    for (size_t i = 0; i < view.length; i++) {
        SummaSchemeSymbol sym = {
            .value = summa_scheme_id_sym(view.ptrs[i]),
            .mark  = summa_scheme_id_mark(view.ptrs[i]),
        };
        summa_symbol_list_push(bindings, &sym);
    }
    summa_scheme_form_view_dispose(&view);

    *out_bindings = bindings;
    *out_rest     = rest;
    if (out_rest_mark) {
        *out_rest_mark = rest_mark;
    }
    return summa_success();
}

static SummaSchemeError summa_scheme_make_closure(const SummaSchemeEnvironment env,
                                                  const SummaSchemeSymbolName  name,
                                                  const SummaSchemeValue*      formals,
                                                  const SummaSchemeFormView*   form,
                                                  size_t                       body_start,
                                                  SummaSchemeValue*            out) {
    if (form->length <= body_start) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%.900s - expects at least one body expression", name->value);
        return summa_make_error(ERROR_MESSAGE);
    }

    SummaSchemeSymbolList  bindings  = nullptr;
    SummaSchemeSymbolName  rest      = nullptr;
    uint64_t               rest_mark = 0u;
    const SummaSchemeError perr      = summa_scheme_parse_formals(name->value, formals, &bindings, &rest, &rest_mark);
    if (perr.had) {
        return perr;
    }

    const size_t    body_len = form->length - body_start;
    const SummaList body     = summa_scheme_list_make_with_capacity(body_len);
    for (size_t i = body_start; i < form->length; i++) {
        SummaSchemeValue expression;
        summa_scheme_value_copy(&expression, form->ptrs[i]);
        summa_list_push(body, &expression);
    }

    SummaSchemeValue closure = summa_make_scheme_closure(name, bindings, body, summa_scheme_environment_acquire(env));
    closure.value.procedure.rest_param   = rest;
    closure.value.procedure.rest_mark    = rest_mark;
    closure.value.procedure.body_counted = true;
    closure.value.procedure.proc_id      = ++SUMMA_SCHEME_PROC_ID_COUNTER;
    *out                                 = closure;
    return summa_success();
}

#pragma region Macros (define-syntax / syntax-rules)

typedef struct SummaSchemeMacroVal {
    const SummaSchemeValue*     leaf;
    struct SummaSchemeMacroVal* items;
    size_t                      count;
    size_t                      depth;
} SummaSchemeMacroVal;

typedef struct {
    SummaSchemeSymbolName name;
    uint64_t              mark;
    SummaSchemeMacroVal   val;
} SummaSchemeMacroBinding;

typedef struct {
    SummaSchemeMacroBinding* items;
    size_t                   len;
    size_t                   cap;
} SummaSchemeMacroEnv;

typedef struct {
    SummaSchemeSymbolName name;
    uint64_t              mark;
} SummaSchemeMacroIdKey;

typedef struct {
    SummaSchemeMacroIdKey* items;
    size_t                 len;
    size_t                 cap;
} SummaSchemeMacroSymSet;

static void summa_scheme_macro_vector_view(const SummaList vec, SummaSchemeFormView* out) {
    *out        = (SummaSchemeFormView){};
    out->length = vec ? vec->length : 0u;
    if (out->length == 0u) {
        return;
    }
    const size_t inline_cap = sizeof(out->inline_ptrs) / sizeof(out->inline_ptrs[0]);
    out->ptrs = (out->length <= inline_cap) ? out->inline_ptrs : malloc(out->length * sizeof(const SummaSchemeValue*));
    assert(out->ptrs);
    for (size_t i = 0; i < out->length; i++) {
        out->ptrs[i] = &vec->value[i];
    }
}

static void summa_scheme_macro_val_free(SummaSchemeMacroVal* val) {
    if (!val) {
        return;
    }
    for (size_t i = 0; i < val->count; i++) {
        summa_scheme_macro_val_free(&val->items[i]);
    }
    free(val->items);
    val->items = nullptr;
    val->count = 0;
    val->leaf  = nullptr;
}

static void summa_scheme_macro_env_free(SummaSchemeMacroEnv* env) {
    if (!env) {
        return;
    }
    for (size_t i = 0; i < env->len; i++) {
        summa_scheme_macro_val_free(&env->items[i].val);
    }
    free(env->items);
    env->items = nullptr;
    env->len   = 0;
    env->cap   = 0;
}

static const SummaSchemeMacroBinding*
summa_scheme_macro_env_find(const SummaSchemeMacroEnv* env, const SummaSchemeSymbolName name, uint64_t mark) {
    for (size_t i = 0; env && i < env->len; i++) {
        if (env->items[i].name == name && env->items[i].mark == mark) {
            return &env->items[i];
        }
    }
    return nullptr;
}

static void summa_scheme_macro_env_push(SummaSchemeMacroEnv*        env,
                                        const SummaSchemeSymbolName name,
                                        uint64_t                    mark,
                                        SummaSchemeMacroVal         val) {
    for (size_t i = 0; i < env->len; i++) {
        if (env->items[i].name == name && env->items[i].mark == mark) {
            summa_scheme_macro_val_free(&env->items[i].val);
            env->items[i].val = val;
            return;
        }
    }
    if (env->len == env->cap) {
        env->cap   = env->cap ? env->cap * 2 : 8;
        env->items = realloc(env->items, env->cap * sizeof(SummaSchemeMacroBinding));
        assert(env->items);
    }
    env->items[env->len++] = (SummaSchemeMacroBinding){.name = name, .mark = mark, .val = val};
}

static bool summa_scheme_is_syntax_id(const SummaSchemeEnvironment env,
                                      const SummaSchemeValue*      node,
                                      SummaSchemeBuiltinFormId     expected);

static bool summa_scheme_macro_is_ellipsis(const SummaSchemeSyntax* syn, const SummaSchemeValue* node) {
    if (!syn || !syn->literals || syn->literals->length < 1u || !summa_scheme_is_id(node)) {
        return false;
    }
    const SummaSchemeValue* el_spec = &syn->literals->value[0];
    if (el_spec->type == SummaSchemeNullType) {
        return false;
    }
    if (el_spec->type == SummaSchemeBooleanType) {
        return summa_scheme_is_syntax_id(syn->def_env, node, SUMMA_SYNTAX_ELLIPSIS);
    }
    return summa_scheme_free_identifier_eq(syn->def_env, el_spec, syn->def_env, node);
}

static bool summa_scheme_macro_is_literal_in(const SummaSchemeSyntax*     syn,
                                             const SummaSchemeEnvironment env,
                                             const SummaSchemeValue*      node,
                                             size_t*                      out_index) {
    if (!syn || !syn->literals || !summa_scheme_is_id(node)) {
        return false;
    }
    for (size_t i = 1; i < syn->literals->length; i++) {
        if (summa_scheme_free_identifier_eq(syn->def_env, &syn->literals->value[i], env, node)) {
            if (out_index) {
                *out_index = i;
            }
            return true;
        }
    }
    return false;
}

static bool summa_scheme_macro_is_wildcard(const SummaSchemeSyntax* syn, const SummaSchemeValue* node) {
    return summa_scheme_is_id(node) && summa_scheme_id_sym(node) == SUMMA_SCHEME_SYMBOL_UNDERSCORE &&
           !summa_scheme_macro_is_literal_in(syn, syn->def_env, node, nullptr);
}

static bool summa_scheme_macro_is_patvar(const SummaSchemeSyntax* syn, const SummaSchemeValue* node) {
    return summa_scheme_is_id(node) && !summa_scheme_macro_is_ellipsis(syn, node) &&
           !summa_scheme_macro_is_wildcard(syn, node) &&
           !summa_scheme_macro_is_literal_in(syn, syn->def_env, node, nullptr);
}

static bool
summa_scheme_macro_symset_add(SummaSchemeMacroSymSet* set, const SummaSchemeSymbolName sym, uint64_t mark) {
    for (size_t i = 0; i < set->len; i++) {
        if (set->items[i].name == sym && set->items[i].mark == mark) {
            return false;
        }
    }
    if (set->len == set->cap) {
        set->cap   = set->cap ? set->cap * 2 : 8;
        set->items = realloc(set->items, set->cap * sizeof(SummaSchemeMacroIdKey));
        assert(set->items);
    }
    set->items[set->len++] = (SummaSchemeMacroIdKey){.name = sym, .mark = mark};
    return true;
}

static void summa_scheme_macro_collect_patvars_rec(const SummaSchemeSyntax* syn,
                                                   const SummaSchemeValue*  pat,
                                                   bool                     is_top,
                                                   SummaSchemeMacroSymSet*  out,
                                                   bool*                    out_dup) {
    if (!pat) {
        return;
    }
    if (pat->type == SummaSchemePairType && pat->value.pair) {
        if (is_top) {
            summa_scheme_macro_collect_patvars_rec(syn, &pat->value.pair->cdr, false, out, out_dup);
            return;
        }
        while (pat->type == SummaSchemePairType && pat->value.pair) {
            summa_scheme_macro_collect_patvars_rec(syn, &pat->value.pair->car, false, out, out_dup);
            pat = &pat->value.pair->cdr;
        }
        summa_scheme_macro_collect_patvars_rec(syn, pat, false, out, out_dup);
        return;
    }
    if (pat->type == SummaSchemeVectorType && pat->value.vector.value) {
        const SummaList v = pat->value.vector.value;
        for (size_t i = 0; i < v->length; i++) {
            summa_scheme_macro_collect_patvars_rec(syn, &v->value[i], false, out, out_dup);
        }
        return;
    }
    if (summa_scheme_macro_is_patvar(syn, pat)) {
        if (!summa_scheme_macro_symset_add(out, summa_scheme_id_sym(pat), summa_scheme_id_mark(pat)) && out_dup) {
            *out_dup = true;
        }
    }
}

static size_t summa_scheme_macro_var_depth_in_pat(const SummaSchemeSyntax*    syn,
                                                  const SummaSchemeValue*     pat,
                                                  const SummaSchemeSymbolName target,
                                                  uint64_t                    target_mark) {
    if (!pat || summa_scheme_is_id(pat)) {
        return 0u;
    }
    if (pat->type == SummaSchemePairType && pat->value.pair) {
        SummaSchemeFormView     view = {};
        const SummaSchemeValue* tail = nullptr;
        if (summa_scheme_flatten_list_view(
                pat, &view, &tail, "syntax-rules - circular pattern", "syntax-rules - invalid pattern")
                .had) {
            return 0u;
        }
        for (size_t i = 0; i < view.length; i++) {
            const bool is_el = (i + 1u < view.length) && summa_scheme_macro_is_ellipsis(syn, view.ptrs[i + 1u]);
            SummaSchemeMacroSymSet vars = {};
            summa_scheme_macro_collect_patvars_rec(syn, view.ptrs[i], false, &vars, nullptr);
            bool found = false;
            for (size_t v = 0; v < vars.len; v++) {
                if (vars.items[v].name == target && vars.items[v].mark == target_mark) {
                    found = true;
                    break;
                }
            }
            free(vars.items);
            if (found) {
                const SummaSchemeValue* elem = view.ptrs[i];
                summa_scheme_form_view_dispose(&view);
                return summa_scheme_macro_var_depth_in_pat(syn, elem, target, target_mark) + (is_el ? 1u : 0u);
            }
            if (is_el) {
                i++;
            }
        }
        summa_scheme_form_view_dispose(&view);
        return summa_scheme_macro_var_depth_in_pat(syn, tail, target, target_mark);
    }
    if (pat->type == SummaSchemeVectorType && pat->value.vector.value) {
        const SummaList v = pat->value.vector.value;
        for (size_t i = 0; i < v->length; i++) {
            const bool is_el = (i + 1u < v->length) && summa_scheme_macro_is_ellipsis(syn, &v->value[i + 1u]);
            SummaSchemeMacroSymSet vars = {};
            summa_scheme_macro_collect_patvars_rec(syn, &v->value[i], false, &vars, nullptr);
            bool found = false;
            for (size_t j = 0; j < vars.len; j++) {
                if (vars.items[j].name == target && vars.items[j].mark == target_mark) {
                    found = true;
                    break;
                }
            }
            free(vars.items);
            if (found) {
                return summa_scheme_macro_var_depth_in_pat(syn, &v->value[i], target, target_mark) + (is_el ? 1u : 0u);
            }
            if (is_el) {
                i++;
            }
        }
    }
    return 0u;
}

static bool summa_scheme_macro_match_node(const SummaSchemeEnvironment use_env,
                                          const SummaSchemeSyntax*     syn,
                                          const SummaSchemeValue*      pat,
                                          const SummaSchemeValue*      input,
                                          SummaSchemeMacroEnv*         env,
                                          bool                         is_top);

static bool summa_scheme_macro_match_sequence(const SummaSchemeEnvironment use_env,
                                              const SummaSchemeSyntax*     syn,
                                              const SummaSchemeFormView*   p_view,
                                              const SummaSchemeValue*      p_tail,
                                              const SummaSchemeFormView*   f_view,
                                              const SummaSchemeValue*      f_tail,
                                              const SummaSchemeValue*      raw_input,
                                              SummaSchemeMacroEnv*         env,
                                              bool                         is_top) {
    const size_t p_len = p_view->length;
    const size_t f_len = f_view->length;
    const size_t start = is_top ? 1u : 0u;
    if (f_len < start || p_len < start) {
        return false;
    }

    size_t ellipsis_pos = SIZE_MAX;
    for (size_t i = start; i + 1u < p_len; i++) {
        if (summa_scheme_macro_is_ellipsis(syn, p_view->ptrs[i + 1u])) {
            ellipsis_pos = i;
            break;
        }
    }

    const SummaSchemeValue* cur = raw_input;
    for (size_t i = 0; i < start; i++) {
        if (!cur || cur->type != SummaSchemePairType || !cur->value.pair) {
            return false;
        }
        cur = &cur->value.pair->cdr;
    }

    if (ellipsis_pos == SIZE_MAX) {
        if (p_tail->type == SummaSchemeNullType) {
            if (f_tail->type != SummaSchemeNullType || p_len != f_len) {
                return false;
            }
            for (size_t i = start; i < p_len; i++) {
                if (!summa_scheme_macro_match_node(use_env, syn, p_view->ptrs[i], f_view->ptrs[i], env, false)) {
                    return false;
                }
            }
            return true;
        }
        if (f_len < p_len) {
            return false;
        }
        for (size_t i = start; i < p_len; i++) {
            if (!cur || cur->type != SummaSchemePairType || !cur->value.pair) {
                return false;
            }
            if (!summa_scheme_macro_match_node(use_env, syn, p_view->ptrs[i], &cur->value.pair->car, env, false)) {
                return false;
            }
            cur = &cur->value.pair->cdr;
        }
        return summa_scheme_macro_match_node(use_env, syn, p_tail, cur, env, false);
    }

    if (p_tail->type == SummaSchemeNullType && f_tail->type != SummaSchemeNullType) {
        return false;
    }

    const size_t pre_len = ellipsis_pos - start;
    const size_t suf_len = p_len - (ellipsis_pos + 2u);
    const size_t avail   = f_len - start;
    if (avail < pre_len + suf_len) {
        return false;
    }
    const size_t rep_count = avail - pre_len - suf_len;

    for (size_t i = 0; i < pre_len; i++) {
        if (!summa_scheme_macro_match_node(
                use_env, syn, p_view->ptrs[start + i], f_view->ptrs[start + i], env, false)) {
            return false;
        }
    }

    const SummaSchemeValue* subpat  = p_view->ptrs[ellipsis_pos];
    SummaSchemeMacroSymSet  subvars = {};
    summa_scheme_macro_collect_patvars_rec(syn, subpat, false, &subvars, nullptr);

    SummaSchemeMacroEnv* sub_envs = rep_count ? calloc(rep_count, sizeof(SummaSchemeMacroEnv)) : nullptr;
    for (size_t r = 0; r < rep_count; r++) {
        if (!summa_scheme_macro_match_node(
                use_env, syn, subpat, f_view->ptrs[start + pre_len + r], &sub_envs[r], false)) {
            for (size_t j = 0; j < rep_count; j++) {
                summa_scheme_macro_env_free(&sub_envs[j]);
            }
            free(sub_envs);
            free(subvars.items);
            return false;
        }
    }

    for (size_t v = 0; v < subvars.len; v++) {
        const SummaSchemeSymbolName vname = subvars.items[v].name;
        const uint64_t              vmark = subvars.items[v].mark;
        if (rep_count == 0u) {
            const size_t sub_d = summa_scheme_macro_var_depth_in_pat(syn, subpat, vname, vmark);
            summa_scheme_macro_env_push(
                env,
                vname,
                vmark,
                (SummaSchemeMacroVal){.leaf = nullptr, .items = nullptr, .count = 0, .depth = sub_d + 1u});
        } else {
            SummaSchemeMacroVal* slices = calloc(rep_count, sizeof(SummaSchemeMacroVal));
            assert(slices);
            size_t sub_d = 0;
            for (size_t r = 0; r < rep_count; r++) {
                for (size_t k = 0; k < sub_envs[r].len; k++) {
                    if (sub_envs[r].items[k].name == vname && sub_envs[r].items[k].mark == vmark) {
                        slices[r]                = sub_envs[r].items[k].val;
                        sub_d                    = slices[r].depth;
                        sub_envs[r].items[k].val = (SummaSchemeMacroVal){};
                        break;
                    }
                }
            }
            summa_scheme_macro_env_push(
                env,
                vname,
                vmark,
                (SummaSchemeMacroVal){.leaf = nullptr, .items = slices, .count = rep_count, .depth = sub_d + 1u});
        }
    }
    for (size_t j = 0; j < rep_count; j++) {
        summa_scheme_macro_env_free(&sub_envs[j]);
    }
    free(sub_envs);
    free(subvars.items);

    for (size_t s = 0; s < suf_len; s++) {
        if (!summa_scheme_macro_match_node(use_env,
                                           syn,
                                           p_view->ptrs[ellipsis_pos + 2u + s],
                                           f_view->ptrs[start + pre_len + rep_count + s],
                                           env,
                                           false)) {
            return false;
        }
    }
    if (p_tail->type != SummaSchemeNullType) {
        return summa_scheme_macro_match_node(use_env, syn, p_tail, f_tail, env, false);
    }
    return true;
}

static bool summa_scheme_macro_match_node(const SummaSchemeEnvironment use_env,
                                          const SummaSchemeSyntax*     syn,
                                          const SummaSchemeValue*      pat,
                                          const SummaSchemeValue*      input,
                                          SummaSchemeMacroEnv*         env,
                                          bool                         is_top) {
    if (summa_scheme_is_id(pat)) {
        if (summa_scheme_macro_is_wildcard(syn, pat)) {
            return true;
        }
        if (summa_scheme_macro_is_ellipsis(syn, pat)) {
            return false;
        }
        if (summa_scheme_macro_is_literal_in(syn, syn->def_env, pat, nullptr)) {
            return summa_scheme_is_id(input) && summa_scheme_free_identifier_eq(syn->def_env, pat, use_env, input);
        }
        summa_scheme_macro_env_push(env,
                                    summa_scheme_id_sym(pat),
                                    summa_scheme_id_mark(pat),
                                    (SummaSchemeMacroVal){.leaf = input, .items = nullptr, .count = 0, .depth = 0});
        return true;
    }

    if (pat->type == SummaSchemeNullType) {
        return input->type == SummaSchemeNullType;
    }

    if (pat->type == SummaSchemePairType) {
        if (input->type != SummaSchemePairType && input->type != SummaSchemeNullType) {
            return false;
        }
        SummaSchemeFormView     p_view = {};
        const SummaSchemeValue* p_tail = nullptr;
        if (summa_scheme_flatten_list_view(
                pat, &p_view, &p_tail, "syntax-rules - circular pattern", "syntax-rules - invalid pattern")
                .had) {
            return false;
        }
        SummaSchemeFormView     f_view = {};
        const SummaSchemeValue* f_tail = nullptr;
        if (summa_scheme_flatten_list_view(
                input, &f_view, &f_tail, "syntax-rules - circular input", "syntax-rules - invalid input")
                .had) {
            summa_scheme_form_view_dispose(&p_view);
            return false;
        }
        const bool ok =
            summa_scheme_macro_match_sequence(use_env, syn, &p_view, p_tail, &f_view, f_tail, input, env, is_top);
        summa_scheme_form_view_dispose(&f_view);
        summa_scheme_form_view_dispose(&p_view);
        return ok;
    }

    if (pat->type == SummaSchemeVectorType) {
        if (input->type != SummaSchemeVectorType) {
            return false;
        }
        SummaSchemeFormView p_view = {}, f_view = {};
        summa_scheme_macro_vector_view(pat->value.vector.value, &p_view);
        summa_scheme_macro_vector_view(input->value.vector.value, &f_view);
        const SummaSchemeValue null_tail = summa_make_scheme_null();
        const bool             ok        = summa_scheme_macro_match_sequence(
            use_env, syn, &p_view, &null_tail, &f_view, &null_tail, nullptr, env, false);
        summa_scheme_form_view_dispose(&f_view);
        summa_scheme_form_view_dispose(&p_view);
        return ok;
    }

    return summa_scheme_value_equals(pat, input);
}

static SummaSchemeError summa_scheme_macro_ellipsis_count(const SummaSchemeSyntax*   syn,
                                                          const SummaSchemeValue*    tmpl,
                                                          const SummaSchemeMacroEnv* env,
                                                          const size_t*              idx_stack,
                                                          size_t                     idx_depth,
                                                          bool                       ellipsis_disabled,
                                                          bool*                      found_driving,
                                                          size_t*                    out_count) {
    if (!ellipsis_disabled && tmpl->type == SummaSchemePairType && tmpl->value.pair) {
        SummaSchemeFormView     list = {};
        const SummaSchemeValue* tail = nullptr;
        if (!summa_scheme_flatten_list_view(tmpl, &list, &tail, "", "").had) {
            const bool is_esc = (tail->type == SummaSchemeNullType && list.length == 2u &&
                                 summa_scheme_macro_is_ellipsis(syn, list.ptrs[0]));
            if (is_esc) {
                const SummaSchemeValue* inner = list.ptrs[1];
                summa_scheme_form_view_dispose(&list);
                return summa_scheme_macro_ellipsis_count(
                    syn, inner, env, idx_stack, idx_depth, true, found_driving, out_count);
            }
            summa_scheme_form_view_dispose(&list);
        }
    }
    while (tmpl->type == SummaSchemePairType && tmpl->value.pair) {
        const SummaSchemeError err = summa_scheme_macro_ellipsis_count(
            syn, &tmpl->value.pair->car, env, idx_stack, idx_depth, ellipsis_disabled, found_driving, out_count);
        if (err.had) {
            return err;
        }
        tmpl = &tmpl->value.pair->cdr;
    }
    if (tmpl->type == SummaSchemeVectorType && tmpl->value.vector.value) {
        const SummaList v = tmpl->value.vector.value;
        for (size_t i = 0; i < v->length; i++) {
            const SummaSchemeError err = summa_scheme_macro_ellipsis_count(
                syn, &v->value[i], env, idx_stack, idx_depth, ellipsis_disabled, found_driving, out_count);
            if (err.had) {
                return err;
            }
        }
        return summa_success();
    }
    if (summa_scheme_is_id(tmpl)) {
        if (!ellipsis_disabled && summa_scheme_macro_is_ellipsis(syn, tmpl)) {
            return summa_success();
        }
        const SummaSchemeMacroBinding* b =
            summa_scheme_macro_env_find(env, summa_scheme_id_sym(tmpl), summa_scheme_id_mark(tmpl));
        if (!b) {
            return summa_success();
        }
        const SummaSchemeMacroVal* v = &b->val;
        for (size_t d = 0; d < idx_depth && v->depth > 0; d++) {
            if (idx_stack[d] >= v->count) {
                return summa_make_error("syntax-rules - ellipsis index out of bounds");
            }
            v = &v->items[idx_stack[d]];
        }
        if (v->depth > 0) {
            if (!*found_driving) {
                *found_driving = true;
                *out_count     = v->count;
            } else if (*out_count != v->count) {
                return summa_make_error("syntax-rules - incompatible ellipsis counts in template");
            }
        }
        return summa_success();
    }
    return summa_success();
}

static SummaSchemeError summa_scheme_macro_expand_tmpl(const SummaSchemeSyntax*   syn,
                                                       const SummaSchemeValue*    tmpl,
                                                       const SummaSchemeMacroEnv* env,
                                                       size_t*                    idx_stack,
                                                       size_t                     idx_depth,
                                                       uint64_t                   step_stamp,
                                                       bool                       ellipsis_disabled,
                                                       SummaSchemeValue*          out);

static SummaSchemeError summa_scheme_macro_expand_repeated(const SummaSchemeSyntax*   syn,
                                                           const SummaSchemeValue*    elem,
                                                           const SummaSchemeMacroEnv* env,
                                                           size_t*                    idx_stack,
                                                           size_t                     idx_depth,
                                                           size_t                     rem_ellipses,
                                                           uint64_t                   step_stamp,
                                                           bool                       ellipsis_disabled,
                                                           const SummaList            dest) {
    bool             found = false;
    size_t           count = 0;
    SummaSchemeError err =
        summa_scheme_macro_ellipsis_count(syn, elem, env, idx_stack, idx_depth, ellipsis_disabled, &found, &count);
    if (err.had) {
        return err;
    }
    if (!found) {
        return summa_make_error("syntax-rules - too many ellipses in template");
    }
    if (idx_depth >= SUMMA_SCHEME_READ_MAX_DEPTH) {
        return summa_make_error("syntax-rules - template ellipsis depth limit exceeded");
    }
    for (size_t k = 0; k < count; k++) {
        idx_stack[idx_depth] = k;
        if (rem_ellipses == 1u) {
            SummaSchemeValue item = {};
            err                   = summa_scheme_macro_expand_tmpl(
                syn, elem, env, idx_stack, idx_depth + 1u, step_stamp, ellipsis_disabled, &item);
            if (err.had) {
                return err;
            }
            summa_list_push(dest, &item);
        } else {
            err = summa_scheme_macro_expand_repeated(
                syn, elem, env, idx_stack, idx_depth + 1u, rem_ellipses - 1u, step_stamp, ellipsis_disabled, dest);
            if (err.had) {
                return err;
            }
        }
    }
    return summa_success();
}

static SummaSchemeError summa_scheme_macro_expand_seq(const SummaSchemeSyntax*   syn,
                                                      const SummaSchemeFormView* seq,
                                                      size_t                     start,
                                                      const SummaSchemeMacroEnv* env,
                                                      size_t*                    idx_stack,
                                                      size_t                     idx_depth,
                                                      uint64_t                   step_stamp,
                                                      bool                       ellipsis_disabled,
                                                      const SummaList            dest) {
    for (size_t i = start; i < seq->length; i++) {
        if (!ellipsis_disabled && summa_scheme_macro_is_ellipsis(syn, seq->ptrs[i])) {
            return summa_make_error("syntax-rules - misplaced ellipsis in template");
        }
        size_t el_depth = 0;
        while (!ellipsis_disabled && (i + 1u + el_depth < seq->length) &&
               summa_scheme_macro_is_ellipsis(syn, seq->ptrs[i + 1u + el_depth])) {
            el_depth++;
        }
        if (el_depth > 0u) {
            const SummaSchemeError err = summa_scheme_macro_expand_repeated(
                syn, seq->ptrs[i], env, idx_stack, idx_depth, el_depth, step_stamp, ellipsis_disabled, dest);
            if (err.had) {
                return err;
            }
            i += el_depth;
        } else {
            SummaSchemeValue       item = {};
            const SummaSchemeError err  = summa_scheme_macro_expand_tmpl(
                syn, seq->ptrs[i], env, idx_stack, idx_depth, step_stamp, ellipsis_disabled, &item);
            if (err.had) {
                return err;
            }
            summa_list_push(dest, &item);
        }
    }
    return summa_success();
}

static SummaSchemeError summa_scheme_macro_expand_tmpl(const SummaSchemeSyntax*   syn,
                                                       const SummaSchemeValue*    tmpl,
                                                       const SummaSchemeMacroEnv* env,
                                                       size_t*                    idx_stack,
                                                       size_t                     idx_depth,
                                                       uint64_t                   step_stamp,
                                                       bool                       ellipsis_disabled,
                                                       SummaSchemeValue*          out) {
    if (summa_scheme_is_id(tmpl)) {
        const SummaSchemeSymbolName    sym  = summa_scheme_id_sym(tmpl);
        const uint64_t                 mark = summa_scheme_id_mark(tmpl);
        const SummaSchemeMacroBinding* b    = summa_scheme_macro_env_find(env, sym, mark);
        if (b) {
            const SummaSchemeMacroVal* v = &b->val;
            for (size_t d = 0; d < idx_depth && v->depth > 0; d++) {
                if (idx_stack[d] >= v->count) {
                    return summa_make_error("syntax-rules - ellipsis index out of bounds");
                }
                v = &v->items[idx_stack[d]];
            }
            if (v->depth > 0 || !v->leaf) {
                return summa_make_error("syntax-rules - missing ellipsis in template");
            }
            return summa_scheme_value_copy(out, v->leaf);
        }
        if (!ellipsis_disabled && summa_scheme_macro_is_ellipsis(syn, tmpl)) {
            return summa_make_error("syntax-rules - misplaced ellipsis in template");
        }
        *out = summa_scheme_syn_id_stamp(tmpl, syn->def_env, step_stamp);
        return summa_success();
    }

    if (tmpl->type == SummaSchemeNullType) {
        *out = summa_make_scheme_null();
        return summa_success();
    }

    if (tmpl->type == SummaSchemePairType) {
        SummaSchemeFormView     list = {};
        const SummaSchemeValue* tail = nullptr;
        SummaSchemeError        err  = summa_scheme_flatten_list_view(
            tmpl, &list, &tail, "syntax-rules - circular template", "syntax-rules - invalid template");
        if (err.had) {
            return err;
        }

        if (!ellipsis_disabled && tail->type == SummaSchemeNullType && list.length == 2u &&
            summa_scheme_macro_is_ellipsis(syn, list.ptrs[0])) {
            const SummaSchemeValue* escaped = list.ptrs[1];
            summa_scheme_form_view_dispose(&list);
            return summa_scheme_macro_expand_tmpl(syn, escaped, env, idx_stack, idx_depth, step_stamp, true, out);
        }

        SummaList_t items = {};
        summa_list_init_with_capacity(&items, list.length);
        err = summa_scheme_macro_expand_seq(
            syn, &list, 0u, env, idx_stack, idx_depth, step_stamp, ellipsis_disabled, &items);

        SummaSchemeValue exp_tail = summa_make_scheme_null();
        if (!err.had && tail->type != SummaSchemeNullType) {
            err = summa_scheme_macro_expand_tmpl(
                syn, tail, env, idx_stack, idx_depth, step_stamp, ellipsis_disabled, &exp_tail);
        }
        summa_scheme_form_view_dispose(&list);

        if (err.had) {
            for (size_t i = 0; i < items.length; i++) {
                summa_scheme_value_free(&items.value[i]);
            }
            summa_list_dispose(&items);
            summa_scheme_value_free(&exp_tail);
            return err;
        }

        SummaSchemeValue acc = exp_tail;
        for (size_t i = items.length; i > 0; i--) {
            acc = summa_scheme_pair_make(items.value[i - 1], acc);
        }
        summa_list_dispose(&items);
        *out = acc;
        return summa_success();
    }

    if (tmpl->type == SummaSchemeVectorType) {
        SummaSchemeFormView vview = {};
        summa_scheme_macro_vector_view(tmpl->value.vector.value, &vview);
        SummaList_t items = {};
        summa_list_init_with_capacity(&items, vview.length);
        const SummaSchemeError err = summa_scheme_macro_expand_seq(
            syn, &vview, 0u, env, idx_stack, idx_depth, step_stamp, ellipsis_disabled, &items);
        summa_scheme_form_view_dispose(&vview);
        if (err.had) {
            for (size_t i = 0; i < items.length; i++) {
                summa_scheme_value_free(&items.value[i]);
            }
            summa_list_dispose(&items);
            return err;
        }
        const SummaList vec = summa_scheme_list_make_with_capacity(items.length);
        for (size_t i = 0; i < items.length; i++) {
            summa_list_push(vec, &items.value[i]);
        }
        summa_list_dispose(&items);
        *out = summa_make_scheme_vector(vec);
        return summa_success();
    }

    return summa_scheme_value_copy(out, tmpl);
}

static SummaSchemeError summa_scheme_macro_expand(const SummaSchemeEnvironment use_env,
                                                  const SummaSchemeSyntax      syntax,
                                                  const SummaSchemeFormView*   form,
                                                  const SummaSchemeValue*      raw_form,
                                                  SummaSchemeValue*            out) {
    const SummaSchemeValue null_tail = summa_make_scheme_null();
    const size_t           rcount    = syntax.patterns ? syntax.patterns->length : 0u;
    for (size_t i = 0; i < rcount; i++) {
        const SummaSchemeValue* pat = &syntax.patterns->value[i];
        if (pat->type != SummaSchemePairType || !pat->value.pair) {
            continue;
        }
        SummaSchemeFormView     p_view = {};
        const SummaSchemeValue* p_tail = nullptr;
        if (summa_scheme_flatten_list_view(
                pat, &p_view, &p_tail, "syntax-rules - circular pattern", "syntax-rules - invalid pattern")
                .had) {
            continue;
        }

        SummaSchemeMacroEnv env     = {};
        const bool          matched = summa_scheme_macro_match_sequence(
            use_env, &syntax, &p_view, p_tail, form, &null_tail, raw_form, &env, true);
        summa_scheme_form_view_dispose(&p_view);

        if (matched) {
            size_t                 idx_stack[SUMMA_SCHEME_READ_MAX_DEPTH] = {0};
            const uint64_t         step_stamp                             = ++SUMMA_SCHEME_HYG_MARK_COUNTER;
            const SummaSchemeError err                                    = summa_scheme_macro_expand_tmpl(
                &syntax, &syntax.templates->value[i], &env, idx_stack, 0u, step_stamp, false, out);
            summa_scheme_macro_env_free(&env);
            return err;
        }
        summa_scheme_macro_env_free(&env);
    }
    snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%.900s - no matching syntax-rules clause", syntax.name->value);
    return summa_make_error(ERROR_MESSAGE);
}

static SummaSchemeError summa_scheme_macro_validate_pattern_seq(const SummaSchemeSyntax*   syn,
                                                                const SummaSchemeFormView* view,
                                                                size_t                     start,
                                                                const SummaSchemeValue*    tail,
                                                                bool*                      out_ok,
                                                                const char**               out_err) {
    bool saw_el = false;
    for (size_t i = start; i < view->length; i++) {
        if (summa_scheme_macro_is_ellipsis(syn, view->ptrs[i])) {
            *out_ok  = false;
            *out_err = saw_el ? "syntax-rules - consecutive ellipsis in pattern"
                              : "syntax-rules - misplaced ellipsis in pattern";
            return summa_success();
        }
        if (view->ptrs[i]->type == SummaSchemePairType && view->ptrs[i]->value.pair) {
            SummaSchemeFormView     sv = {};
            const SummaSchemeValue* st = nullptr;
            const SummaSchemeError  e  = summa_scheme_flatten_list_view(
                view->ptrs[i], &sv, &st, "syntax-rules - circular pattern", "syntax-rules - invalid pattern");
            if (e.had) {
                return e;
            }
            const SummaSchemeError ve = summa_scheme_macro_validate_pattern_seq(syn, &sv, 0u, st, out_ok, out_err);
            summa_scheme_form_view_dispose(&sv);
            if (ve.had || !*out_ok) {
                return ve;
            }
        } else if (view->ptrs[i]->type == SummaSchemeVectorType && view->ptrs[i]->value.vector.value) {
            SummaSchemeFormView sv = {};
            summa_scheme_macro_vector_view(view->ptrs[i]->value.vector.value, &sv);
            const SummaSchemeValue null_v = summa_make_scheme_null();
            const SummaSchemeError ve =
                summa_scheme_macro_validate_pattern_seq(syn, &sv, 0u, &null_v, out_ok, out_err);
            summa_scheme_form_view_dispose(&sv);
            if (ve.had || !*out_ok) {
                return ve;
            }
        }
        if (i + 1u < view->length && summa_scheme_macro_is_ellipsis(syn, view->ptrs[i + 1u])) {
            if (saw_el) {
                *out_ok  = false;
                *out_err = "syntax-rules - multiple ellipses at same pattern level";
                return summa_success();
            }
            saw_el = true;
            i++;
        }
    }
    if (tail && summa_scheme_macro_is_ellipsis(syn, tail)) {
        *out_ok  = false;
        *out_err = "syntax-rules - misplaced ellipsis in improper pattern tail";
        return summa_success();
    }
    if (tail && tail->type == SummaSchemeVectorType && tail->value.vector.value) {
        SummaSchemeFormView sv = {};
        summa_scheme_macro_vector_view(tail->value.vector.value, &sv);
        const SummaSchemeValue null_v = summa_make_scheme_null();
        const SummaSchemeError ve = summa_scheme_macro_validate_pattern_seq(syn, &sv, 0u, &null_v, out_ok, out_err);
        summa_scheme_form_view_dispose(&sv);
        return ve;
    }
    return summa_success();
}

static SummaSchemeError summa_scheme_parse_syntax_rules(const SummaSchemeEnvironment env,
                                                        SummaSchemeSymbolName        macro_name,
                                                        const SummaSchemeValue*      transformer,
                                                        SummaSchemeValue*            out) {
    SummaSchemeFormView    sr = {};
    const SummaSchemeError ser =
        summa_scheme_flatten_list_view(transformer,
                                       &sr,
                                       nullptr,
                                       "define-syntax - circular transformer",
                                       "define-syntax - transformer must be (syntax-rules ...)");
    if (ser.had) {
        return ser;
    }
    if (sr.length < 2u || !summa_scheme_is_syntax_id(env, sr.ptrs[0], SUMMA_SYNTAX_SYNTAX_RULES)) {
        summa_scheme_form_view_dispose(&sr);
        return summa_make_error("define-syntax - expects (syntax-rules (literals ...) (pattern template) ...)");
    }

    const bool has_custom_el = (sr.length >= 3u && summa_scheme_is_id(sr.ptrs[1]));
    if ((!has_custom_el && sr.length < 3u) || (has_custom_el && sr.length < 4u)) {
        summa_scheme_form_view_dispose(&sr);
        return summa_make_error("define-syntax - expects (syntax-rules (literals ...) (pattern template) ...)");
    }
    const size_t lit_idx   = has_custom_el ? 2u : 1u;
    const size_t rules_idx = lit_idx + 1u;

    SummaSchemeFormView    lit_view = {};
    const SummaSchemeError ler      = summa_scheme_flatten_list_view(sr.ptrs[lit_idx],
                                                                     &lit_view,
                                                                     nullptr,
                                                                     "syntax-rules - circular literals",
                                                                     "syntax-rules - literals must be a list");
    if (ler.had) {
        summa_scheme_form_view_dispose(&sr);
        return ler;
    }

    const SummaList  literals    = summa_scheme_list_make_with_capacity(1u + lit_view.length);
    SummaSchemeValue placeholder = summa_make_scheme_boolean(true);
    summa_list_push(literals, &placeholder);
    bool ellipsis_disabled = false;
    for (size_t i = 0; i < lit_view.length; i++) {
        if (!summa_scheme_is_id(lit_view.ptrs[i])) {
            summa_scheme_list_release(literals);
            summa_scheme_form_view_dispose(&lit_view);
            summa_scheme_form_view_dispose(&sr);
            return summa_make_error("syntax-rules - literals must be symbols");
        }
        if (has_custom_el) {
            if (summa_scheme_free_identifier_eq(env, sr.ptrs[1], env, lit_view.ptrs[i])) {
                ellipsis_disabled = true;
            }
        } else {
            const SummaSchemeValue def_el = summa_make_scheme_symbol_name(SUMMA_SCHEME_SYMBOL_ELLIPSIS);
            if (summa_scheme_free_identifier_eq(env, &def_el, env, lit_view.ptrs[i])) {
                ellipsis_disabled = true;
            }
        }
        SummaSchemeValue lcp = {};
        summa_scheme_value_copy(&lcp, lit_view.ptrs[i]);
        summa_list_push(literals, &lcp);
    }
    summa_scheme_form_view_dispose(&lit_view);

    if (ellipsis_disabled) {
        literals->value[0] = summa_make_scheme_null();
    } else if (has_custom_el) {
        summa_scheme_value_free(&literals->value[0]);
        summa_scheme_value_copy(&literals->value[0], sr.ptrs[1]);
    }

    const SummaSchemeSyntax syn_meta = {
        .name     = macro_name,
        .def_env  = env,
        .literals = literals,
        .form_id  = SUMMA_SYNTAX_MACRO,
    };

    const size_t rule_count = sr.length - rules_idx;
    SummaList    patterns   = summa_scheme_list_make_with_capacity(rule_count);
    SummaList    templates  = summa_scheme_list_make_with_capacity(rule_count);
    for (size_t i = rules_idx; i < sr.length; i++) {
        SummaSchemeFormView    rule = {};
        const SummaSchemeError rer =
            summa_scheme_flatten_list_view(sr.ptrs[i],
                                           &rule,
                                           nullptr,
                                           "syntax-rules - circular rule",
                                           "syntax-rules - each rule must be (pattern template)");
        if (rer.had || rule.length != 2) {
            summa_scheme_form_view_dispose(&rule);
            summa_scheme_list_release(literals);
            summa_scheme_list_release(patterns);
            summa_scheme_list_release(templates);
            summa_scheme_form_view_dispose(&sr);
            return summa_make_error("syntax-rules - each rule must be (pattern template)");
        }
        if (rule.ptrs[0]->type != SummaSchemePairType || !rule.ptrs[0]->value.pair) {
            summa_scheme_form_view_dispose(&rule);
            summa_scheme_list_release(literals);
            summa_scheme_list_release(patterns);
            summa_scheme_list_release(templates);
            summa_scheme_form_view_dispose(&sr);
            return summa_make_error("syntax-rules - rule pattern must be a non-empty list");
        }

        SummaSchemeFormView     pv = {};
        const SummaSchemeValue* pt = nullptr;
        SummaSchemeError        pe = summa_scheme_flatten_list_view(
            rule.ptrs[0], &pv, &pt, "syntax-rules - circular pattern", "syntax-rules - invalid pattern");
        bool        pat_ok  = true;
        const char* pat_err = nullptr;
        if (!pe.had) {
            pe = summa_scheme_macro_validate_pattern_seq(&syn_meta, &pv, 1u, pt, &pat_ok, &pat_err);
        }
        summa_scheme_form_view_dispose(&pv);
        if (pe.had || !pat_ok) {
            summa_scheme_form_view_dispose(&rule);
            summa_scheme_list_release(literals);
            summa_scheme_list_release(patterns);
            summa_scheme_list_release(templates);
            summa_scheme_form_view_dispose(&sr);
            return pe.had ? pe : summa_make_error(pat_err ? pat_err : "syntax-rules - invalid pattern");
        }

        SummaSchemeMacroSymSet pvars = {};
        bool                   dup   = false;
        summa_scheme_macro_collect_patvars_rec(&syn_meta, rule.ptrs[0], true, &pvars, &dup);
        free(pvars.items);
        if (dup) {
            summa_scheme_form_view_dispose(&rule);
            summa_scheme_list_release(literals);
            summa_scheme_list_release(patterns);
            summa_scheme_list_release(templates);
            summa_scheme_form_view_dispose(&sr);
            return summa_make_error("syntax-rules - duplicate pattern variable");
        }

        SummaSchemeValue p = {};
        SummaSchemeValue t = {};
        summa_scheme_value_copy(&p, rule.ptrs[0]);
        summa_scheme_value_copy(&t, rule.ptrs[1]);
        summa_list_push(patterns, &p);
        summa_list_push(templates, &t);
        summa_scheme_form_view_dispose(&rule);
    }
    summa_scheme_form_view_dispose(&sr);

    SummaSchemeValue syn_val =
        summa_make_scheme_syntax(macro_name, summa_scheme_environment_acquire(env), literals, patterns, templates);
    syn_val.value.syntax.payloads_counted = true;
    *out                                  = syn_val;
    return summa_success();
}

static SummaSchemeError summa_scheme_special_define_syntax(const SummaSchemeEnvironment env,
                                                           const SummaSchemeFormView*   form,
                                                           SummaSchemeValue*            out) {
    if (form->length != 3 || !summa_scheme_is_id(form->ptrs[1])) {
        return summa_make_error("define-syntax - expects (define-syntax name (syntax-rules (literals ...) rule ...))");
    }
    const SummaSchemeSymbolName macro_name = summa_scheme_id_sym(form->ptrs[1]);
    SummaSchemeValue            syn_val    = {};
    const SummaSchemeError      perr       = summa_scheme_parse_syntax_rules(env, macro_name, form->ptrs[2], &syn_val);
    if (perr.had) {
        return perr;
    }
    const SummaSchemeError err = summa_scheme_environment_set_id(env, form->ptrs[1], syn_val);
    *out                       = summa_scheme_unspecified();
    return err;
}

#pragma endregion Macros(define - syntax / syntax - rules)

typedef struct {
    const char*              name;
    SummaSchemeBuiltinFormId id;
} SummaSchemeSyntaxKeywordDef;

static const SummaSchemeSyntaxKeywordDef SUMMA_SCHEME_SYNTAX_KEYWORDS[] = {
    {"quote", SUMMA_SYNTAX_QUOTE},
    {"quasiquote", SUMMA_SYNTAX_QUASIQUOTE},
    {"unquote", SUMMA_SYNTAX_UNQUOTE},
    {"unquote-splicing", SUMMA_SYNTAX_UNQUOTE_SPLICING},
    {"if", SUMMA_SYNTAX_IF},
    {"define", SUMMA_SYNTAX_DEFINE},
    {"define-values", SUMMA_SYNTAX_DEFINE_VALUES},
    {"set!", SUMMA_SYNTAX_SET},
    {"lambda", SUMMA_SYNTAX_LAMBDA},
    {"case-lambda", SUMMA_SYNTAX_CASE_LAMBDA},
    {"begin", SUMMA_SYNTAX_BEGIN},
    {"let", SUMMA_SYNTAX_LET},
    {"let*", SUMMA_SYNTAX_LET_STAR},
    {"letrec", SUMMA_SYNTAX_LETREC},
    {"letrec*", SUMMA_SYNTAX_LETREC_STAR},
    {"let-values", SUMMA_SYNTAX_LET_VALUES},
    {"let*-values", SUMMA_SYNTAX_LET_STAR_VALUES},
    {"cond", SUMMA_SYNTAX_COND},
    {"case", SUMMA_SYNTAX_CASE},
    {"and", SUMMA_SYNTAX_AND},
    {"or", SUMMA_SYNTAX_OR},
    {"when", SUMMA_SYNTAX_WHEN},
    {"unless", SUMMA_SYNTAX_UNLESS},
    {"do", SUMMA_SYNTAX_DO},
    {"delay", SUMMA_SYNTAX_DELAY},
    {"delay-force", SUMMA_SYNTAX_DELAY_FORCE},
    {"parameterize", SUMMA_SYNTAX_PARAMETERIZE},
    {"guard", SUMMA_SYNTAX_GUARD},
    {"define-record-type", SUMMA_SYNTAX_DEFINE_RECORD_TYPE},
    {"define-syntax", SUMMA_SYNTAX_DEFINE_SYNTAX},
    {"let-syntax", SUMMA_SYNTAX_LET_SYNTAX},
    {"letrec-syntax", SUMMA_SYNTAX_LETREC_SYNTAX},
    {"syntax-error", SUMMA_SYNTAX_SYNTAX_ERROR},
    {"syntax-rules", SUMMA_SYNTAX_SYNTAX_RULES},
    {"else", SUMMA_SYNTAX_ELSE},
    {"=>", SUMMA_SYNTAX_ARROW},
    {"_", SUMMA_SYNTAX_UNDERSCORE},
    {"...", SUMMA_SYNTAX_ELLIPSIS},
    {"cond-expand", SUMMA_SYNTAX_COND_EXPAND},
    {"include", SUMMA_SYNTAX_INCLUDE},
    {"include-ci", SUMMA_SYNTAX_INCLUDE_CI},
    {"define-library", SUMMA_SYNTAX_DEFINE_LIBRARY},
    {"import", SUMMA_SYNTAX_IMPORT},
};

#define SUMMA_SCHEME_SYNTAX_KEYWORD_COUNT \
    (sizeof(SUMMA_SCHEME_SYNTAX_KEYWORDS) / sizeof(SUMMA_SCHEME_SYNTAX_KEYWORDS[0]))

static SummaSchemeSymbolName SUMMA_SCHEME_SYNTAX_KEYWORD_SYMBOLS[SUMMA_SCHEME_SYNTAX_KEYWORD_COUNT];

typedef enum {
    SUMMA_CEK_INTR_NONE    = -1,
    SUMMA_CEK_INTR_CALL_CC = 0,
    SUMMA_CEK_INTR_CALL_WITH_CC,
    SUMMA_CEK_INTR_DYNAMIC_WIND,
    SUMMA_CEK_INTR_CALL_WITH_VALUES,
    SUMMA_CEK_INTR_APPLY,
    SUMMA_CEK_INTR_MAP,
    SUMMA_CEK_INTR_FOR_EACH,
    SUMMA_CEK_INTR_VECTOR_MAP,
    SUMMA_CEK_INTR_VECTOR_FOR_EACH,
    SUMMA_CEK_INTR_STRING_MAP,
    SUMMA_CEK_INTR_STRING_FOR_EACH,
    SUMMA_CEK_INTR_MEMBER,
    SUMMA_CEK_INTR_ASSOC,
    SUMMA_CEK_INTR_FORCE,
    SUMMA_CEK_INTR_MAKE_PARAMETER,
    SUMMA_CEK_INTR_WITH_EXCEPTION_HANDLER,
    SUMMA_CEK_INTR_RAISE,
    SUMMA_CEK_INTR_RAISE_CONTINUABLE,
    SUMMA_CEK_INTR_ERROR,
    SUMMA_CEK_INTR_CALL_WITH_PORT,
    SUMMA_CEK_INTR_CALL_WITH_INPUT_FILE,
    SUMMA_CEK_INTR_CALL_WITH_OUTPUT_FILE,
    SUMMA_CEK_INTR_WITH_INPUT_FROM_FILE,
    SUMMA_CEK_INTR_WITH_OUTPUT_TO_FILE,
    SUMMA_CEK_INTR_EVAL,
    SUMMA_CEK_INTR_LOAD,
    SUMMA_CEK_INTR_EXIT,
    SUMMA_CEK_INTR_EMERGENCY_EXIT,
    SUMMA_CEK_INTR_COUNT,
} SummaSchemeCekIntrinsic;

static const char* const SUMMA_SCHEME_CEK_INTRINSIC_NAMES[SUMMA_CEK_INTR_COUNT] = {
    "call/cc",
    "call-with-current-continuation",
    "dynamic-wind",
    "call-with-values",
    "apply",
    "map",
    "for-each",
    "vector-map",
    "vector-for-each",
    "string-map",
    "string-for-each",
    "member",
    "assoc",
    "force",
    "make-parameter",
    "with-exception-handler",
    "raise",
    "raise-continuable",
    "error",
    "call-with-port",
    "call-with-input-file",
    "call-with-output-file",
    "with-input-from-file",
    "with-output-to-file",
    "eval",
    "load",
    "exit",
    "emergency-exit",
};

static SummaSchemeSymbolName SUMMA_SCHEME_CEK_INTRINSIC_SYMBOLS[SUMMA_CEK_INTR_COUNT];

static size_t summa_scheme_syntax_keyword_count(void) {
    return SUMMA_SCHEME_SYNTAX_KEYWORD_COUNT;
}

static SummaSchemeSymbolName summa_scheme_syntax_keyword_symbol(size_t index, SummaSchemeBuiltinFormId* out_id) {
    if (out_id) {
        *out_id = SUMMA_SCHEME_SYNTAX_KEYWORDS[index].id;
    }
    return SUMMA_SCHEME_SYNTAX_KEYWORD_SYMBOLS[index];
}

static bool SUMMA_SCHEME_SYMBOLS_READY = false;

static void summa_scheme_symbols_ensure(void) {
    if (SUMMA_SCHEME_SYMBOLS_READY) {
        return;
    }
    SUMMA_SCHEME_SYMBOLS_READY = true;

    for (size_t i = 0; i < SUMMA_SCHEME_SYNTAX_KEYWORD_COUNT; i++) {
        SUMMA_SCHEME_SYNTAX_KEYWORD_SYMBOLS[i] = summa_scheme_symbol_intern(SUMMA_SCHEME_SYNTAX_KEYWORDS[i].name);
    }
    for (size_t i = 0; i < SUMMA_SCHEME_BUILTIN_COUNT; i++) {
        SUMMA_SCHEME_BUILTIN_SYMBOLS[i] = summa_scheme_symbol_intern(SUMMA_SCHEME_BUILTINS[i].name);
    }
    for (size_t i = 0; i < (size_t)SUMMA_CEK_INTR_COUNT; i++) {
        SUMMA_SCHEME_CEK_INTRINSIC_SYMBOLS[i] = summa_scheme_symbol_intern(SUMMA_SCHEME_CEK_INTRINSIC_NAMES[i]);
    }
    SUMMA_SCHEME_SYMBOL_LAMBDA     = summa_scheme_symbol_intern("lambda");
    SUMMA_SCHEME_SYMBOL_ELLIPSIS   = summa_scheme_symbol_intern("...");
    SUMMA_SCHEME_SYMBOL_UNDERSCORE = summa_scheme_symbol_intern("_");
}

static bool summa_scheme_resolve_syntax_id(const SummaSchemeEnvironment env,
                                           const SummaSchemeValue*      node,
                                           int*                         out_id,
                                           SummaSchemeSyntax*           out_syntax) {
    if (!summa_scheme_is_id(node)) {
        if (out_id) {
            *out_id = -1;
        }
        return false;
    }
    SummaSchemeBinding b = {};
    if (summa_scheme_environment_get_id(env, node, &b).had || b.value.type != SummaSchemeSyntaxType) {
        if (out_id) {
            *out_id = -1;
        }
        return false;
    }
    if (out_id) {
        *out_id = (int)b.value.value.syntax.form_id;
    }
    if (out_syntax) {
        *out_syntax = b.value.value.syntax;
    }
    return true;
}

static bool summa_scheme_is_syntax_id(const SummaSchemeEnvironment env,
                                      const SummaSchemeValue*      node,
                                      SummaSchemeBuiltinFormId     expected) {
    int id = -1;
    return summa_scheme_resolve_syntax_id(env, node, &id, nullptr) && id == (int)expected;
}

static SummaSchemeCekIntrinsic summa_scheme_cek_intrinsic_lookup(SummaSchemeSymbolName sym) {
    for (size_t i = 0; i < (size_t)SUMMA_CEK_INTR_COUNT; i++) {
        if (sym == SUMMA_SCHEME_CEK_INTRINSIC_SYMBOLS[i]) {
            return (SummaSchemeCekIntrinsic)i;
        }
    }
    return SUMMA_CEK_INTR_NONE;
}

#pragma region Standard Libraries, Features, Include, and Modules

static SummaSchemeError summa_scheme_read_file_datums(const char* path, bool fold_case, SummaList out_list) {
    if (!path || !out_list) {
        return summa_make_error("include - invalid argument");
    }
    FILE* fp = fopen(path, "rb");
    if (!fp) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "include - cannot open file: %.900s", path);
        return summa_make_file_error(ERROR_MESSAGE);
    }
    size_t len = 0;
    size_t cap = 4096u;
    char*  src = malloc(cap);
    assert(src);
    for (;;) {
        if (len + 4096u >= cap) {
            cap *= 2u;
            src = realloc(src, cap);
            assert(src);
        }
        const size_t n = fread(src + len, 1u, 4096u, fp);
        len += n;
        if (n < 4096u) {
            break;
        }
    }
    if (ferror(fp)) {
        fclose(fp);
        free(src);
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "include - failed to read file: %.900s", path);
        return summa_make_file_error(ERROR_MESSAGE);
    }
    fclose(fp);
    src[len] = '\0';

    SummaSchemeReadState rstate = {.fold_case = fold_case};
    const char*          cursor = src;
    SummaSchemeError     err    = summa_success();
    while (*cursor && !err.had) {
        err = summa_scheme_read_skip_atmosphere_ex(&cursor, &rstate, 0);
        if (err.had || !*cursor) {
            break;
        }
        SummaSchemeValue datum = {};
        err                    = summa_scheme_read_with_state(cursor, &cursor, &rstate, &datum);
        summa_scheme_read_state_clear_labels(&rstate, err.had);
        if (!err.had) {
            summa_list_push(out_list, &datum);
        }
    }
    summa_scheme_read_state_dispose(&rstate, err.had);
    free(src);
    if (err.had) {
        summa_scheme_free_values(out_list->value, out_list->length);
        out_list->length = 0;
        return summa_make_read_error(err.message);
    }
    return summa_success();
}

static const char* const SUMMA_SCHEME_LIB_BASE_SYMS[] = {
    "*",
    "+",
    "-",
    "...",
    "/",
    "<",
    "<=",
    "=",
    "=>",
    ">",
    ">=",
    "_",
    "abs",
    "and",
    "append",
    "apply",
    "assoc",
    "assq",
    "assv",
    "begin",
    "binary-port?",
    "boolean=?",
    "boolean?",
    "bytevector",
    "bytevector-append",
    "bytevector-copy",
    "bytevector-copy!",
    "bytevector-length",
    "bytevector-u8-ref",
    "bytevector-u8-set!",
    "bytevector?",
    "caar",
    "cadr",
    "call-with-current-continuation",
    "call-with-port",
    "call-with-values",
    "call/cc",
    "car",
    "case",
    "cdar",
    "cddr",
    "cdr",
    "ceiling",
    "char->integer",
    "char-ready?",
    "char<=?",
    "char<?",
    "char=?",
    "char>=?",
    "char>?",
    "char?",
    "close-input-port",
    "close-output-port",
    "close-port",
    "complex?",
    "cond",
    "cond-expand",
    "cons",
    "current-error-port",
    "current-input-port",
    "current-output-port",
    "define",
    "define-record-type",
    "define-syntax",
    "define-values",
    "denominator",
    "do",
    "dynamic-wind",
    "else",
    "eof-object",
    "eof-object?",
    "eq?",
    "equal?",
    "eqv?",
    "error",
    "error-object-irritants",
    "error-object-message",
    "error-object?",
    "even?",
    "exact",
    "exact-integer-sqrt",
    "exact-integer?",
    "exact?",
    "expt",
    "features",
    "file-error?",
    "floor",
    "floor-quotient",
    "floor-remainder",
    "floor/",
    "flush-output-port",
    "for-each",
    "gcd",
    "get-output-bytevector",
    "get-output-string",
    "guard",
    "if",
    "include",
    "include-ci",
    "inexact",
    "inexact?",
    "input-port-open?",
    "input-port?",
    "integer->char",
    "integer?",
    "lambda",
    "lcm",
    "length",
    "let",
    "let*",
    "let*-values",
    "let-syntax",
    "let-values",
    "letrec",
    "letrec*",
    "letrec-syntax",
    "list",
    "list->string",
    "list->vector",
    "list-copy",
    "list-ref",
    "list-set!",
    "list-tail",
    "list?",
    "make-bytevector",
    "make-list",
    "make-parameter",
    "make-string",
    "make-vector",
    "map",
    "max",
    "member",
    "memq",
    "memv",
    "min",
    "modulo",
    "negative?",
    "newline",
    "not",
    "null?",
    "number->string",
    "number?",
    "numerator",
    "odd?",
    "open-input-bytevector",
    "open-input-string",
    "open-output-bytevector",
    "open-output-string",
    "or",
    "output-port-open?",
    "output-port?",
    "pair?",
    "parameterize",
    "peek-char",
    "peek-u8",
    "port?",
    "positive?",
    "procedure?",
    "quasiquote",
    "quote",
    "quotient",
    "raise",
    "raise-continuable",
    "rational?",
    "rationalize",
    "read-bytevector",
    "read-bytevector!",
    "read-char",
    "read-error?",
    "read-line",
    "read-string",
    "read-u8",
    "real?",
    "remainder",
    "reverse",
    "round",
    "set!",
    "set-car!",
    "set-cdr!",
    "square",
    "string",
    "string->list",
    "string->number",
    "string->symbol",
    "string->utf8",
    "string->vector",
    "string-append",
    "string-copy",
    "string-copy!",
    "string-fill!",
    "string-for-each",
    "string-length",
    "string-map",
    "string-ref",
    "string-set!",
    "string<=?",
    "string<?",
    "string=?",
    "string>=?",
    "string>?",
    "string?",
    "substring",
    "symbol->string",
    "symbol=?",
    "symbol?",
    "syntax-error",
    "syntax-rules",
    "textual-port?",
    "truncate",
    "truncate-quotient",
    "truncate-remainder",
    "truncate/",
    "u8-ready?",
    "unless",
    "unquote",
    "unquote-splicing",
    "utf8->string",
    "values",
    "vector",
    "vector->list",
    "vector->string",
    "vector-append",
    "vector-copy",
    "vector-copy!",
    "vector-fill!",
    "vector-for-each",
    "vector-length",
    "vector-map",
    "vector-ref",
    "vector-set!",
    "vector?",
    "when",
    "with-exception-handler",
    "write-bytevector",
    "write-char",
    "write-string",
    "write-u8",
    "zero?",
};

static const char* const SUMMA_SCHEME_LIB_CASE_LAMBDA_SYMS[] = {"case-lambda"};

static const char* const SUMMA_SCHEME_LIB_CHAR_SYMS[] = {
    "char-alphabetic?", "char-ci<=?",      "char-ci<?",        "char-ci=?",     "char-ci>=?",  "char-ci>?",
    "char-downcase",    "char-foldcase",   "char-lower-case?", "char-numeric?", "char-upcase", "char-upper-case?",
    "char-whitespace?", "digit-value",     "string-ci<=?",     "string-ci<?",   "string-ci=?", "string-ci>=?",
    "string-ci>?",      "string-downcase", "string-foldcase",  "string-upcase",
};

static const char* const SUMMA_SCHEME_LIB_COMPLEX_SYMS[] = {
    "angle",
    "imag-part",
    "magnitude",
    "make-polar",
    "make-rectangular",
    "real-part",
};

static const char* const SUMMA_SCHEME_LIB_CXR_SYMS[] = {
    "caaaar", "caaadr", "caaar", "caadar", "caaddr", "caadr", "cadaar", "cadadr", "cadar", "caddar", "cadddr", "caddr",
    "cdaaar", "cdaadr", "cdaar", "cdadar", "cdaddr", "cdadr", "cddaar", "cddadr", "cddar", "cdddar", "cddddr", "cdddr",
};

static const char* const SUMMA_SCHEME_LIB_EVAL_SYMS[] = {"environment", "eval"};

static const char* const SUMMA_SCHEME_LIB_FILE_SYMS[] = {
    "call-with-input-file",
    "call-with-output-file",
    "delete-file",
    "file-exists?",
    "open-binary-input-file",
    "open-binary-output-file",
    "open-input-file",
    "open-output-file",
    "with-input-from-file",
    "with-output-to-file",
};

static const char* const SUMMA_SCHEME_LIB_INEXACT_SYMS[] = {
    "acos",
    "asin",
    "atan",
    "cos",
    "exp",
    "finite?",
    "infinite?",
    "log",
    "nan?",
    "sin",
    "sqrt",
    "tan",
};

static const char* const SUMMA_SCHEME_LIB_LAZY_SYMS[] = {
    "delay",
    "delay-force",
    "force",
    "make-promise",
    "promise?",
};

static const char* const SUMMA_SCHEME_LIB_LOAD_SYMS[] = {"load"};

static const char* const SUMMA_SCHEME_LIB_PROCESS_CONTEXT_SYMS[] = {
    "command-line",
    "emergency-exit",
    "exit",
    "get-environment-variable",
    "get-environment-variables",
};

static const char* const SUMMA_SCHEME_LIB_R5RS_SYMS[] = {
    "*",
    "+",
    "-",
    "...",
    "/",
    "<",
    "<=",
    "=",
    "=>",
    ">",
    ">=",
    "_",
    "abs",
    "acos",
    "and",
    "angle",
    "append",
    "apply",
    "asin",
    "assoc",
    "assq",
    "assv",
    "atan",
    "begin",
    "boolean?",
    "caaaar",
    "caaadr",
    "caaar",
    "caadar",
    "caaddr",
    "caadr",
    "caar",
    "cadaar",
    "cadadr",
    "cadar",
    "caddar",
    "cadddr",
    "caddr",
    "cadr",
    "call-with-current-continuation",
    "call-with-input-file",
    "call-with-output-file",
    "call-with-values",
    "car",
    "case",
    "cdaaar",
    "cdaadr",
    "cdaar",
    "cdadar",
    "cdaddr",
    "cdadr",
    "cdar",
    "cddaar",
    "cddadr",
    "cddar",
    "cdddar",
    "cddddr",
    "cdddr",
    "cddr",
    "cdr",
    "ceiling",
    "char->integer",
    "char-alphabetic?",
    "char-ci<=?",
    "char-ci<?",
    "char-ci=?",
    "char-ci>=?",
    "char-ci>?",
    "char-downcase",
    "char-lower-case?",
    "char-numeric?",
    "char-ready?",
    "char-upcase",
    "char-upper-case?",
    "char-whitespace?",
    "char<=?",
    "char<?",
    "char=?",
    "char>=?",
    "char>?",
    "char?",
    "close-input-port",
    "close-output-port",
    "complex?",
    "cond",
    "cons",
    "cos",
    "current-input-port",
    "current-output-port",
    "define",
    "define-syntax",
    "delay",
    "denominator",
    "display",
    "do",
    "dynamic-wind",
    "else",
    "eof-object?",
    "eq?",
    "equal?",
    "eqv?",
    "eval",
    "even?",
    "exact->inexact",
    "exact?",
    "exp",
    "expt",
    "floor",
    "for-each",
    "force",
    "gcd",
    "if",
    "imag-part",
    "inexact->exact",
    "inexact?",
    "input-port?",
    "integer->char",
    "integer?",
    "interaction-environment",
    "lambda",
    "lcm",
    "length",
    "let",
    "let*",
    "let-syntax",
    "letrec",
    "letrec-syntax",
    "list",
    "list->string",
    "list->vector",
    "list-ref",
    "list-tail",
    "list?",
    "load",
    "log",
    "magnitude",
    "make-polar",
    "make-rectangular",
    "make-string",
    "make-vector",
    "map",
    "max",
    "member",
    "memq",
    "memv",
    "min",
    "modulo",
    "negative?",
    "newline",
    "not",
    "null-environment",
    "null?",
    "number->string",
    "number?",
    "numerator",
    "odd?",
    "open-input-file",
    "open-output-file",
    "or",
    "output-port?",
    "pair?",
    "peek-char",
    "positive?",
    "procedure?",
    "quasiquote",
    "quote",
    "quotient",
    "rational?",
    "rationalize",
    "read",
    "read-char",
    "real-part",
    "real?",
    "remainder",
    "reverse",
    "round",
    "scheme-report-environment",
    "set!",
    "set-car!",
    "set-cdr!",
    "sin",
    "sqrt",
    "string",
    "string->list",
    "string->number",
    "string->symbol",
    "string-append",
    "string-ci<=?",
    "string-ci<?",
    "string-ci=?",
    "string-ci>=?",
    "string-ci>?",
    "string-copy",
    "string-fill!",
    "string-length",
    "string-ref",
    "string-set!",
    "string<=?",
    "string<?",
    "string=?",
    "string>=?",
    "string>?",
    "string?",
    "substring",
    "symbol->string",
    "symbol?",
    "syntax-rules",
    "tan",
    "truncate",
    "unquote",
    "unquote-splicing",
    "values",
    "vector",
    "vector->list",
    "vector-fill!",
    "vector-length",
    "vector-ref",
    "vector-set!",
    "vector?",
    "with-input-from-file",
    "with-output-to-file",
    "write",
    "write-char",
    "zero?",
};

static const char* const SUMMA_SCHEME_LIB_READ_SYMS[] = {"read"};

static const char* const SUMMA_SCHEME_LIB_REPL_SYMS[] = {"interaction-environment"};

static const char* const SUMMA_SCHEME_LIB_TIME_SYMS[] = {
    "current-jiffy",
    "current-second",
    "jiffies-per-second",
};

static const char* const SUMMA_SCHEME_LIB_WRITE_SYMS[] = {
    "display",
    "write",
    "write-shared",
    "write-simple",
};

static const char* const SUMMA_SCHEME_NULL_ENV_SYMS[] = {
    "...",
    "=>",
    "_",
    "and",
    "begin",
    "case",
    "cond",
    "define",
    "define-syntax",
    "delay",
    "do",
    "else",
    "if",
    "lambda",
    "let",
    "let*",
    "let-syntax",
    "letrec",
    "letrec-syntax",
    "or",
    "quasiquote",
    "quote",
    "set!",
    "syntax-rules",
    "unquote",
    "unquote-splicing",
};

typedef struct {
    const char*        subname;
    const char* const* syms;
    size_t             count;
} SummaSchemeStdLibSpec;

#define SUMMA_STD_LIB_SPEC(sub_, arr_) {sub_, arr_, sizeof(arr_) / sizeof((arr_)[0])}

static const SummaSchemeStdLibSpec SUMMA_SCHEME_STD_LIBS[] = {
    SUMMA_STD_LIB_SPEC("base", SUMMA_SCHEME_LIB_BASE_SYMS),
    SUMMA_STD_LIB_SPEC("case-lambda", SUMMA_SCHEME_LIB_CASE_LAMBDA_SYMS),
    SUMMA_STD_LIB_SPEC("char", SUMMA_SCHEME_LIB_CHAR_SYMS),
    SUMMA_STD_LIB_SPEC("complex", SUMMA_SCHEME_LIB_COMPLEX_SYMS),
    SUMMA_STD_LIB_SPEC("cxr", SUMMA_SCHEME_LIB_CXR_SYMS),
    SUMMA_STD_LIB_SPEC("eval", SUMMA_SCHEME_LIB_EVAL_SYMS),
    SUMMA_STD_LIB_SPEC("file", SUMMA_SCHEME_LIB_FILE_SYMS),
    SUMMA_STD_LIB_SPEC("inexact", SUMMA_SCHEME_LIB_INEXACT_SYMS),
    SUMMA_STD_LIB_SPEC("lazy", SUMMA_SCHEME_LIB_LAZY_SYMS),
    SUMMA_STD_LIB_SPEC("load", SUMMA_SCHEME_LIB_LOAD_SYMS),
    SUMMA_STD_LIB_SPEC("process-context", SUMMA_SCHEME_LIB_PROCESS_CONTEXT_SYMS),
    SUMMA_STD_LIB_SPEC("r5rs", SUMMA_SCHEME_LIB_R5RS_SYMS),
    SUMMA_STD_LIB_SPEC("read", SUMMA_SCHEME_LIB_READ_SYMS),
    SUMMA_STD_LIB_SPEC("repl", SUMMA_SCHEME_LIB_REPL_SYMS),
    SUMMA_STD_LIB_SPEC("time", SUMMA_SCHEME_LIB_TIME_SYMS),
    SUMMA_STD_LIB_SPEC("write", SUMMA_SCHEME_LIB_WRITE_SYMS),
};

#define SUMMA_SCHEME_STD_LIB_COUNT (sizeof(SUMMA_SCHEME_STD_LIBS) / sizeof(SUMMA_SCHEME_STD_LIBS[0]))

static SummaSchemeError
summa_scheme_canonical_binding(SummaSchemeLibRegistry reg, SummaSchemeSymbolName sym, SummaSchemeBinding* out) {
    summa_scheme_symbols_ensure();
    if (reg) {
        if (strcmp(sym->value, "current-input-port") == 0) {
            const SummaSchemeValue v = {.type            = SummaSchemeParameterType,
                                        .value.parameter = summa_scheme_rc_retain(reg->std_in_param)};
            *out                     = summa_scheme_binding_make(sym, v);
            return summa_success();
        }
        if (strcmp(sym->value, "current-output-port") == 0) {
            const SummaSchemeValue v = {.type            = SummaSchemeParameterType,
                                        .value.parameter = summa_scheme_rc_retain(reg->std_out_param)};
            *out                     = summa_scheme_binding_make(sym, v);
            return summa_success();
        }
        if (strcmp(sym->value, "current-error-port") == 0) {
            const SummaSchemeValue v = {.type            = SummaSchemeParameterType,
                                        .value.parameter = summa_scheme_rc_retain(reg->std_err_param)};
            *out                     = summa_scheme_binding_make(sym, v);
            return summa_success();
        }
    }
    for (size_t i = 0; i < SUMMA_SCHEME_SYNTAX_KEYWORD_COUNT; i++) {
        if (sym == SUMMA_SCHEME_SYNTAX_KEYWORD_SYMBOLS[i]) {
            *out = summa_scheme_binding_make(
                sym, summa_make_scheme_builtin_syntax(sym, SUMMA_SCHEME_SYNTAX_KEYWORDS[i].id));
            return summa_success();
        }
    }
    for (size_t i = 0; i < SUMMA_SCHEME_BUILTIN_COUNT; i++) {
        if (sym == SUMMA_SCHEME_BUILTIN_SYMBOLS[i]) {
            *out = summa_scheme_binding_make(
                sym, summa_make_scheme_procedure(sym, summa_symbol_list_make_empty(), nullptr));
            return summa_success();
        }
    }
    snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "internal: unknown standard binding %.900s", sym->value);
    return summa_make_error(ERROR_MESSAGE);
}

static SummaSchemeError summa_scheme_null_env_populate(SummaSchemeEnvironment target) {
    summa_scheme_symbols_ensure();
    const size_t n = sizeof(SUMMA_SCHEME_NULL_ENV_SYMS) / sizeof(SUMMA_SCHEME_NULL_ENV_SYMS[0]);
    summa_scheme_environment_reserve(target, n);
    for (size_t i = 0; i < n; i++) {
        const SummaSchemeSymbolName sym = summa_scheme_symbol_intern(SUMMA_SCHEME_NULL_ENV_SYMS[i]);
        SummaSchemeBinding          b   = {};
        const SummaSchemeError      err = summa_scheme_canonical_binding(nullptr, sym, &b);
        if (err.had) {
            return err;
        }
        summa_scheme_environment_set(target, b);
    }
    return summa_success();
}

static SummaSchemeError summa_scheme_normalize_lib_name(const SummaSchemeValue* raw, SummaSchemeValue* out_stripped) {
    summa_scheme_strip_syntax(raw, out_stripped);
    SummaSchemeFormView fv  = {};
    SummaSchemeError    err = summa_scheme_flatten_list_view(
        out_stripped, &fv, nullptr, "library name cannot be circular", "library name must be a non-empty proper list");
    if (!err.had && fv.length == 0) {
        err = summa_make_error("library name cannot be empty");
    }
    for (size_t i = 0; !err.had && i < fv.length; i++) {
        const SummaSchemeValue* part   = fv.ptrs[i];
        const bool              ok_sym = (part->type == SummaSchemeSymbolType);
        const bool              ok_int =
            (part->type == SummaSchemeIntegerType && part->value.integer.value >= 0) ||
            (part->type == SummaSchemeBigIntType && !summa_bigint_is_negative(&part->value.bigint.value->value));
        if (!ok_sym && !ok_int) {
            err = summa_make_error("library name components must be symbols or non-negative exact integers");
        }
    }
    summa_scheme_form_view_dispose(&fv);
    if (err.had) {
        summa_scheme_value_free(out_stripped);
    }
    return err;
}

static void summa_scheme_lib_registry_put(SummaSchemeLibRegistry  reg,
                                          const SummaSchemeValue* name,
                                          SummaSchemeEnvironment  exports_env,
                                          SummaSchemeEnvironment  body_env) {
    for (size_t i = 0; i < reg->length; i++) {
        if (summa_scheme_value_equals(&reg->entries[i].name, name)) {
            SUMMA_SCHEME_FREE_HANDLE(reg->entries[i].exports_env, summa_scheme_environment_release);
            SUMMA_SCHEME_FREE_HANDLE(reg->entries[i].body_env, summa_scheme_environment_release);
            reg->entries[i].exports_env = summa_scheme_environment_acquire(exports_env);
            reg->entries[i].body_env    = summa_scheme_environment_acquire(body_env);
            return;
        }
    }
    if (reg->length == reg->capacity) {
        reg->capacity = reg->capacity ? reg->capacity * 2u : 8u;
        reg->entries  = realloc(reg->entries, reg->capacity * sizeof(SummaSchemeLibEntry));
        assert(reg->entries);
    }
    SummaSchemeValue name_copy = {};
    summa_scheme_value_copy(&name_copy, name);
    reg->entries[reg->length++] = (SummaSchemeLibEntry){
        .name        = name_copy,
        .exports_env = summa_scheme_environment_acquire(exports_env),
        .body_env    = summa_scheme_environment_acquire(body_env),
    };
}

static const SummaSchemeStdLibSpec* summa_scheme_find_std_lib(const SummaSchemeValue* stripped_name) {
    if (!stripped_name || stripped_name->type != SummaSchemePairType || !stripped_name->value.pair) {
        return nullptr;
    }
    const SummaSchemePair first = stripped_name->value.pair;
    if (first->car.type != SummaSchemeSymbolType || strcmp(first->car.value.symbol.value->value, "scheme") != 0 ||
        first->cdr.type != SummaSchemePairType || !first->cdr.value.pair) {
        return nullptr;
    }
    const SummaSchemePair second = first->cdr.value.pair;
    if (second->cdr.type != SummaSchemeNullType || second->car.type != SummaSchemeSymbolType) {
        return nullptr;
    }
    const char* sub = second->car.value.symbol.value->value;
    for (size_t i = 0; i < SUMMA_SCHEME_STD_LIB_COUNT; i++) {
        if (strcmp(SUMMA_SCHEME_STD_LIBS[i].subname, sub) == 0) {
            return &SUMMA_SCHEME_STD_LIBS[i];
        }
    }
    return nullptr;
}

static bool summa_scheme_is_abs_path(const char* p) {
    if (!p || !*p) {
        return false;
    }
    if (p[0] == '/') {
        return true;
    }
#ifdef _WIN32
    if (p[0] == '\\') {
        return true;
    }
    if (((p[0] >= 'A' && p[0] <= 'Z') || (p[0] >= 'a' && p[0] <= 'z')) && p[1] == ':' &&
        (p[2] == '/' || p[2] == '\\')) {
        return true;
    }
#endif
    return false;
}

static char* summa_scheme_path_dir(const char* filepath) {
    if (!filepath) {
        return nullptr;
    }
    const char* last = strrchr(filepath, '/');
#ifdef _WIN32
    const char* bsep = strrchr(filepath, '\\');
    if (bsep && (!last || bsep > last)) {
        last = bsep;
    }
#endif
    if (!last) {
        return nullptr;
    }
    const size_t len = (last == filepath) ? 1u : (size_t)(last - filepath);
    char*        dir = malloc(len + 1u);
    assert(dir);
    memcpy(dir, filepath, len);
    dir[len] = '\0';
    return dir;
}

static char* summa_scheme_resolve_rel_path(const char* base_dir, const char* path) {
    if (!base_dir || !*base_dir || !path || !*path || summa_scheme_is_abs_path(path)) {
        return nullptr;
    }
    const size_t blen    = strlen(base_dir);
    const size_t plen    = strlen(path);
    const bool   has_sep = (base_dir[blen - 1u] == '/'
#ifdef _WIN32
                          || base_dir[blen - 1u] == '\\'
#endif
    );
    char* full = malloc(blen + (has_sep ? 0u : 1u) + plen + 1u);
    assert(full);
    memcpy(full, base_dir, blen);
    size_t pos = blen;
    if (!has_sep) {
        full[pos++] = '/';
    }
    memcpy(full + pos, path, plen + 1u);
    return full;
}

static char* summa_scheme_lib_find_sld_file(SummaSchemeLibRegistry reg, const SummaSchemeValue* stripped_name) {
    if (!reg || reg->search_path_len == 0u || !stripped_name) {
        return nullptr;
    }
    SummaSchemeFormView fv = {};
    if (summa_scheme_flatten_list_view(stripped_name, &fv, nullptr, "lib", "lib").had || fv.length == 0u) {
        summa_scheme_form_view_dispose(&fv);
        return nullptr;
    }
    const size_t n     = fv.length;
    char**       comps = calloc(n, sizeof(char*));
    assert(comps);
    bool   valid   = true;
    size_t rel_len = 4u; /* ".sld" */
    for (size_t i = 0; i < n; i++) {
        const SummaSchemeValue* part = fv.ptrs[i];
        char*                   seg  = nullptr;
        if (part->type == SummaSchemeSymbolType) {
            const SummaSchemeSymbolName sym = part->value.symbol.value;
            if (!sym || sym->length == 0u || strlen(sym->value) != sym->length || strcmp(sym->value, ".") == 0 ||
                strcmp(sym->value, "..") == 0 || strchr(sym->value, '/') != nullptr ||
                strchr(sym->value, '\\') != nullptr) {
                valid = false;
                break;
            }
            seg = summa_scheme_cstr_dup(sym->value);
        } else if (part->type == SummaSchemeIntegerType || part->type == SummaSchemeBigIntType) {
            seg = summa_scheme_number_to_cstr(part, 10);
        } else {
            valid = false;
            break;
        }
        if (!seg || !*seg) {
            free(seg);
            valid = false;
            break;
        }
        comps[i] = seg;
        rel_len += (i > 0u ? 1u : 0u) + strlen(seg);
    }
    summa_scheme_form_view_dispose(&fv);

    char* found = nullptr;
    if (valid) {
        char* rel = malloc(rel_len + 1u);
        assert(rel);
        size_t pos = 0u;
        for (size_t i = 0; i < n; i++) {
            if (i > 0u) {
                rel[pos++] = '/';
            }
            const size_t sl = strlen(comps[i]);
            memcpy(rel + pos, comps[i], sl);
            pos += sl;
        }
        memcpy(rel + pos, ".sld", 5u);
        for (size_t i = 0; i < reg->search_path_len; i++) {
            char* cand = summa_scheme_resolve_rel_path(reg->search_paths[i], rel);
            if (!cand) {
                continue;
            }
            FILE* fp = fopen(cand, "rb");
            if (fp) {
                fclose(fp);
                found = cand;
                break;
            }
            free(cand);
        }
        free(rel);
    }
    for (size_t i = 0; i < n; i++) {
        free(comps[i]);
    }
    free(comps);
    return found;
}

static SummaSchemeError summa_scheme_define_library_exec_at(const SummaSchemeEnvironment env,
                                                            const SummaSchemeFormView*   fv,
                                                            const char*                  base_dir);

static SummaSchemeError summa_scheme_lib_resolve(SummaSchemeLibRegistry  reg,
                                                 const SummaSchemeValue* lib_name,
                                                 SummaSchemeEnvironment* out_exports) {
    SummaSchemeValue       stripped = {};
    const SummaSchemeError nerr     = summa_scheme_normalize_lib_name(lib_name, &stripped);
    if (nerr.had) {
        return nerr;
    }
    for (size_t i = 0; reg && i < reg->length; i++) {
        if (summa_scheme_value_equals(&reg->entries[i].name, &stripped)) {
            summa_scheme_value_free(&stripped);
            *out_exports = reg->entries[i].exports_env;
            return summa_success();
        }
    }
    const SummaSchemeStdLibSpec* spec = summa_scheme_find_std_lib(&stripped);
    if (!spec) {
        for (size_t i = 0; reg && i < reg->loading_len; i++) {
            if (summa_scheme_value_equals(&reg->loading_names[i], &stripped)) {
                char desc[SUMMA_SCHEME_DESCRIPTION_LENGTH];
                summa_scheme_describe(&stripped, desc, sizeof(desc));
                summa_scheme_value_free(&stripped);
                snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "import - circular library dependency: %s", desc);
                return summa_make_error(ERROR_MESSAGE);
            }
        }
        char* sld_path = summa_scheme_lib_find_sld_file(reg, &stripped);
        if (!sld_path) {
            char desc[SUMMA_SCHEME_DESCRIPTION_LENGTH];
            summa_scheme_describe(&stripped, desc, sizeof(desc));
            summa_scheme_value_free(&stripped);
            snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "import - unknown library: %s", desc);
            return summa_make_error(ERROR_MESSAGE);
        }

        if (reg->loading_len == reg->loading_cap) {
            reg->loading_cap   = reg->loading_cap ? reg->loading_cap * 2u : 8u;
            reg->loading_names = realloc(reg->loading_names, reg->loading_cap * sizeof(SummaSchemeValue));
            assert(reg->loading_names);
        }
        SummaSchemeValue load_copy = {};
        summa_scheme_value_copy(&load_copy, &stripped);
        reg->loading_names[reg->loading_len++] = load_copy;

        SummaList_t forms = {};
        summa_list_init_with_capacity(&forms, 0);
        SummaSchemeError             lerr       = summa_scheme_read_file_datums(sld_path, false, &forms);
        char*                        base_dir   = summa_scheme_path_dir(sld_path);
        const SummaSchemeEnvironment loader_env = summa_scheme_environment_make(nullptr);
        loader_env->lib_registry                = summa_scheme_rc_retain(reg);
        if (!lerr.had && forms.length == 0u) {
            snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "import - empty library file: %.900s", sld_path);
            lerr = summa_make_error(ERROR_MESSAGE);
        }
        for (size_t i = 0; !lerr.had && i < forms.length; i++) {
            SummaSchemeFormView fv = {};
            lerr                   = summa_scheme_flatten_list_view(
                &forms.value[i], &fv, nullptr, "import - circular form", "import - expected (define-library ...)");
            if (!lerr.had && (fv.length < 2u || fv.ptrs[0]->type != SummaSchemeSymbolType ||
                              strcmp(fv.ptrs[0]->value.symbol.value->value, "define-library") != 0)) {
                lerr = summa_make_error("import - library file must contain (define-library ...) forms");
            }
            if (!lerr.had) {
                lerr = summa_scheme_define_library_exec_at(loader_env, &fv, base_dir);
            }
            summa_scheme_form_view_dispose(&fv);
        }
        summa_scheme_environment_release(loader_env);
        summa_scheme_free_values(forms.value, forms.length);
        summa_list_dispose(&forms);
        free(base_dir);
        free(sld_path);

        if (reg->loading_len > 0u) {
            reg->loading_len--;
            summa_scheme_value_free(&reg->loading_names[reg->loading_len]);
        }
        if (lerr.had) {
            summa_scheme_value_free(&stripped);
            return lerr;
        }
        for (size_t i = 0; i < reg->length; i++) {
            if (summa_scheme_value_equals(&reg->entries[i].name, &stripped)) {
                summa_scheme_value_free(&stripped);
                *out_exports = reg->entries[i].exports_env;
                return summa_success();
            }
        }
        char desc[SUMMA_SCHEME_DESCRIPTION_LENGTH];
        summa_scheme_describe(&stripped, desc, sizeof(desc));
        summa_scheme_value_free(&stripped);
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "import - library file did not define %s", desc);
        return summa_make_error(ERROR_MESSAGE);
    }
    const SummaSchemeEnvironment exp_env = summa_scheme_environment_make_with_capacity(nullptr, spec->count);
    for (size_t i = 0; i < spec->count; i++) {
        const SummaSchemeSymbolName sym  = summa_scheme_symbol_intern(spec->syms[i]);
        SummaSchemeBinding          b    = {};
        const SummaSchemeError      berr = summa_scheme_canonical_binding(reg, sym, &b);
        if (berr.had) {
            summa_scheme_environment_release(exp_env);
            summa_scheme_value_free(&stripped);
            return berr;
        }
        summa_scheme_environment_set(exp_env, b);
    }
    exp_env->immutable = true;
    summa_scheme_lib_registry_put(reg, &stripped, exp_env, nullptr);
    summa_scheme_value_free(&stripped);
    summa_scheme_environment_release(exp_env);
    *out_exports = reg->entries[reg->length - 1u].exports_env;
    return summa_success();
}

static bool summa_scheme_lib_exists(SummaSchemeLibRegistry reg, const SummaSchemeValue* lib_name) {
    SummaSchemeValue       stripped = {};
    const SummaSchemeError nerr     = summa_scheme_normalize_lib_name(lib_name, &stripped);
    if (nerr.had) {
        return false;
    }
    bool found = false;
    for (size_t i = 0; reg && i < reg->length; i++) {
        if (summa_scheme_value_equals(&reg->entries[i].name, &stripped)) {
            found = true;
            break;
        }
    }
    if (!found && summa_scheme_find_std_lib(&stripped) != nullptr) {
        found = true;
    }
    if (!found) {
        char* sld = summa_scheme_lib_find_sld_file(reg, &stripped);
        if (sld) {
            found = true;
            free(sld);
        }
    }
    summa_scheme_value_free(&stripped);
    return found;
}

static void summa_scheme_binding_list_free_all(SummaSchemeBindingList list) {
    for (size_t i = 0; i < list->length; i++) {
        summa_scheme_value_free(&list->value[i].value);
    }
    summa_binding_list_dispose(list);
}

static SummaSchemeError summa_scheme_eval_import_set_stripped(SummaSchemeLibRegistry  reg,
                                                              const SummaSchemeValue* set_expr,
                                                              SummaSchemeBindingList  out_bindings) {
    SummaSchemeFormView fv = {};
    SummaSchemeError    err =
        summa_scheme_flatten_list_view(set_expr, &fv, nullptr, "import - circular set", "import - invalid set");
    if (err.had) {
        return err;
    }
    if (fv.length >= 2u && fv.ptrs[0]->type == SummaSchemeSymbolType) {
        const char* head = fv.ptrs[0]->value.symbol.value->value;
        if (strcmp(head, "only") == 0 || strcmp(head, "except") == 0) {
            const bool               is_only = (strcmp(head, "only") == 0);
            SummaSchemeBindingList_t base    = {};
            summa_binding_list_init_with_capacity(&base, 0);
            err = summa_scheme_eval_import_set_stripped(reg, fv.ptrs[1], &base);
            if (!err.had) {
                for (size_t k = 2; k < fv.length; k++) {
                    if (fv.ptrs[k]->type != SummaSchemeSymbolType) {
                        err = summa_make_error("import - identifier expected in only/except");
                        break;
                    }
                    const SummaSchemeSymbolName sym   = fv.ptrs[k]->value.symbol.value;
                    bool                        found = false;
                    for (size_t b = 0; b < base.length; b++) {
                        if (base.value[b].name == sym) {
                            found = true;
                            break;
                        }
                    }
                    if (!found) {
                        snprintf(ERROR_MESSAGE,
                                 ERROR_MESSAGE_LENGTH,
                                 "import - %s identifier not exported: %.900s",
                                 head,
                                 sym->value);
                        err = summa_make_error(ERROR_MESSAGE);
                        break;
                    }
                }
            }
            for (size_t b = 0; !err.had && b < base.length; b++) {
                bool listed = false;
                for (size_t k = 2; k < fv.length; k++) {
                    if (fv.ptrs[k]->value.symbol.value == base.value[b].name) {
                        listed = true;
                        break;
                    }
                }
                if ((is_only && listed) || (!is_only && !listed)) {
                    SummaSchemeValue cp = {};
                    summa_scheme_value_copy(&cp, &base.value[b].value);
                    SummaSchemeBinding nb = summa_scheme_binding_make(base.value[b].name, cp);
                    summa_binding_list_push(out_bindings, &nb);
                }
            }
            summa_scheme_binding_list_free_all(&base);
            summa_scheme_form_view_dispose(&fv);
            return err;
        }
        if (strcmp(head, "prefix") == 0) {
            if (fv.length != 3u || fv.ptrs[2]->type != SummaSchemeSymbolType) {
                summa_scheme_form_view_dispose(&fv);
                return summa_make_error("import - prefix expects (prefix import-set identifier)");
            }
            const char*              pfx  = fv.ptrs[2]->value.symbol.value->value;
            const size_t             plen = fv.ptrs[2]->value.symbol.value->length;
            SummaSchemeBindingList_t base = {};
            summa_binding_list_init_with_capacity(&base, 0);
            err = summa_scheme_eval_import_set_stripped(reg, fv.ptrs[1], &base);
            for (size_t b = 0; !err.had && b < base.length; b++) {
                const SummaSchemeSymbolName orig  = base.value[b].name;
                char*                       cname = malloc(plen + orig->length + 1u);
                assert(cname);
                memcpy(cname, pfx, plen);
                memcpy(cname + plen, orig->value, orig->length + 1u);
                const SummaSchemeSymbolName nsym = summa_scheme_symbol_intern(cname);
                free(cname);
                SummaSchemeValue cp = {};
                summa_scheme_value_copy(&cp, &base.value[b].value);
                SummaSchemeBinding nb = summa_scheme_binding_make(nsym, cp);
                summa_binding_list_push(out_bindings, &nb);
            }
            summa_scheme_binding_list_free_all(&base);
            summa_scheme_form_view_dispose(&fv);
            return err;
        }
        if (strcmp(head, "rename") == 0) {
            SummaSchemeBindingList_t base = {};
            summa_binding_list_init_with_capacity(&base, 0);
            err = summa_scheme_eval_import_set_stripped(reg, fv.ptrs[1], &base);
            for (size_t k = 2; !err.had && k < fv.length; k++) {
                SummaSchemeFormView pair_v = {};
                err                        = summa_scheme_flatten_list_view(fv.ptrs[k],
                                                                            &pair_v,
                                                                            nullptr,
                                                                            "import - circular rename pair",
                                                                            "import - rename expects (old new)");
                if (!err.had && (pair_v.length != 2u || pair_v.ptrs[0]->type != SummaSchemeSymbolType ||
                                 pair_v.ptrs[1]->type != SummaSchemeSymbolType)) {
                    err = summa_make_error("import - rename pair must be (identifier identifier)");
                }
                if (!err.had) {
                    const SummaSchemeSymbolName old_s = pair_v.ptrs[0]->value.symbol.value;
                    bool                        found = false;
                    for (size_t b = 0; b < base.length; b++) {
                        if (base.value[b].name == old_s) {
                            found = true;
                            break;
                        }
                    }
                    if (!found) {
                        snprintf(ERROR_MESSAGE,
                                 ERROR_MESSAGE_LENGTH,
                                 "import - rename identifier not exported: %.900s",
                                 old_s->value);
                        err = summa_make_error(ERROR_MESSAGE);
                    }
                }
                summa_scheme_form_view_dispose(&pair_v);
            }
            for (size_t b = 0; !err.had && b < base.length; b++) {
                SummaSchemeSymbolName new_s = base.value[b].name;
                for (size_t k = 2; k < fv.length; k++) {
                    const SummaSchemePair pr = fv.ptrs[k]->value.pair;
                    if (pr->car.value.symbol.value == base.value[b].name) {
                        new_s = pr->cdr.value.pair->car.value.symbol.value;
                        break;
                    }
                }
                SummaSchemeValue cp = {};
                summa_scheme_value_copy(&cp, &base.value[b].value);
                SummaSchemeBinding nb = summa_scheme_binding_make(new_s, cp);
                summa_binding_list_push(out_bindings, &nb);
            }
            summa_scheme_binding_list_free_all(&base);
            summa_scheme_form_view_dispose(&fv);
            return err;
        }
    }
    summa_scheme_form_view_dispose(&fv);
    SummaSchemeEnvironment exports_env = nullptr;
    err                                = summa_scheme_lib_resolve(reg, set_expr, &exports_env);
    if (err.had) {
        return err;
    }
    summa_binding_list_reserve(out_bindings, out_bindings->length + exports_env->bindings.length);
    for (size_t i = 0; i < exports_env->bindings.length; i++) {
        SummaSchemeValue cp = {};
        summa_scheme_value_copy(&cp, &exports_env->bindings.value[i].value);
        SummaSchemeBinding nb = summa_scheme_binding_make(exports_env->bindings.value[i].name, cp);
        summa_binding_list_push(out_bindings, &nb);
    }
    return summa_success();
}

static SummaSchemeError summa_scheme_eval_import_set(SummaSchemeLibRegistry  reg,
                                                     const SummaSchemeValue* set_expr,
                                                     SummaSchemeBindingList  out_bindings) {
    SummaSchemeValue stripped = {};
    summa_scheme_strip_syntax(set_expr, &stripped);
    const SummaSchemeError err = summa_scheme_eval_import_set_stripped(reg, &stripped, out_bindings);
    summa_scheme_value_free(&stripped);
    return err;
}

static bool summa_scheme_has_feature(const char* name) {
    const uint16_t endian_test   = 1u;
    const bool     little_endian = (*((const uint8_t*)&endian_test) == 1u);
    if (strcmp(name, "r7rs") == 0 || strcmp(name, "exact-closed") == 0 || strcmp(name, "exact-complex") == 0 ||
        strcmp(name, "ieee-float") == 0 || strcmp(name, "full-unicode") == 0 || strcmp(name, "ratios") == 0 ||
        strcmp(name, "summa") == 0) {
        return true;
    }
    if (little_endian && strcmp(name, "little-endian") == 0) {
        return true;
    }
    if (!little_endian && strcmp(name, "big-endian") == 0) {
        return true;
    }
    return false;
}

static SummaSchemeError
summa_scheme_eval_feature_req(SummaSchemeLibRegistry reg, const SummaSchemeValue* req, bool* out) {
    if (summa_scheme_is_id(req)) {
        *out = summa_scheme_has_feature(summa_scheme_id_sym(req)->value);
        return summa_success();
    }
    if (req->type != SummaSchemePairType) {
        return summa_make_error("cond-expand - invalid feature requirement");
    }
    SummaSchemeFormView fv  = {};
    SummaSchemeError    err = summa_scheme_flatten_list_view(
        req, &fv, nullptr, "cond-expand - circular", "cond-expand - invalid requirement");
    if (err.had) {
        return err;
    }
    if (fv.length < 1u || !summa_scheme_is_id(fv.ptrs[0])) {
        summa_scheme_form_view_dispose(&fv);
        return summa_make_error("cond-expand - invalid feature requirement");
    }
    const char* head = summa_scheme_id_sym(fv.ptrs[0])->value;
    if (strcmp(head, "library") == 0) {
        if (fv.length != 2u) {
            err = summa_make_error("cond-expand - (library ...) expects 1 library name");
        } else {
            *out = summa_scheme_lib_exists(reg, fv.ptrs[1]);
        }
    } else if (strcmp(head, "and") == 0) {
        bool all = true;
        for (size_t i = 1; i < fv.length && all && !err.had; i++) {
            bool sub = false;
            err      = summa_scheme_eval_feature_req(reg, fv.ptrs[i], &sub);
            if (!sub) {
                all = false;
            }
        }
        *out = all;
    } else if (strcmp(head, "or") == 0) {
        bool any = false;
        for (size_t i = 1; i < fv.length && !any && !err.had; i++) {
            bool sub = false;
            err      = summa_scheme_eval_feature_req(reg, fv.ptrs[i], &sub);
            if (sub) {
                any = true;
            }
        }
        *out = any;
    } else if (strcmp(head, "not") == 0) {
        if (fv.length != 2u) {
            err = summa_make_error("cond-expand - (not ...) expects 1 requirement");
        } else {
            bool sub = false;
            err      = summa_scheme_eval_feature_req(reg, fv.ptrs[1], &sub);
            *out     = !sub;
        }
    } else {
        err = summa_make_error("cond-expand - unknown feature combinator");
    }
    summa_scheme_form_view_dispose(&fv);
    return err;
}

static SummaSchemeError summa_scheme_select_cond_expand(const SummaSchemeEnvironment env,
                                                        SummaSchemeLibRegistry       reg,
                                                        const SummaSchemeFormView*   ce_fv,
                                                        SummaList                    out_forms) {
    for (size_t i = 1; i < ce_fv->length; i++) {
        SummaSchemeFormView cl  = {};
        SummaSchemeError    err = summa_scheme_flatten_list_view(
            ce_fv->ptrs[i], &cl, nullptr, "cond-expand - circular clause", "cond-expand - clause must be list");
        if (err.had) {
            return err;
        }
        if (cl.length < 1u) {
            summa_scheme_form_view_dispose(&cl);
            return summa_make_error("cond-expand - empty clause");
        }
        bool matched = false;
        if (summa_scheme_is_id(cl.ptrs[0]) &&
            ((env && summa_scheme_is_syntax_id(env, cl.ptrs[0], SUMMA_SYNTAX_ELSE)) ||
             strcmp(summa_scheme_id_sym(cl.ptrs[0])->value, "else") == 0)) {
            if (i + 1u != ce_fv->length) {
                summa_scheme_form_view_dispose(&cl);
                return summa_make_error("cond-expand - else clause must be last");
            }
            matched = true;
        } else {
            err = summa_scheme_eval_feature_req(reg, cl.ptrs[0], &matched);
            if (err.had) {
                summa_scheme_form_view_dispose(&cl);
                return err;
            }
        }
        if (matched) {
            for (size_t j = 1; j < cl.length; j++) {
                SummaSchemeValue cp = {};
                summa_scheme_value_copy(&cp, cl.ptrs[j]);
                summa_list_push(out_forms, &cp);
            }
            summa_scheme_form_view_dispose(&cl);
            return summa_success();
        }
        summa_scheme_form_view_dispose(&cl);
    }
    return summa_make_error("cond-expand - no matching clause");
}

static SummaSchemeError summa_scheme_read_include_list(const char*                op_name,
                                                       bool                       fold_case,
                                                       const char*                base_dir,
                                                       const SummaSchemeFormView* fv,
                                                       size_t                     start_idx,
                                                       SummaList                  out_datums) {
    if (fv->length <= start_idx) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - expects at least one filename", op_name);
        return summa_make_error(ERROR_MESSAGE);
    }
    for (size_t i = start_idx; i < fv->length; i++) {
        const char*            path = nullptr;
        const SummaSchemeError perr = summa_scheme_require_cstr_no_nul(op_name, fv->ptrs[i], true, &path);
        if (perr.had) {
            summa_scheme_free_values(out_datums->value, out_datums->length);
            out_datums->length = 0;
            return perr;
        }
        char*       resolved = summa_scheme_resolve_rel_path(base_dir, path);
        const char* use_path = path;
        if (resolved) {
            FILE* fp = fopen(resolved, "rb");
            if (fp) {
                fclose(fp);
                use_path = resolved;
            }
        }
        const SummaSchemeError rerr = summa_scheme_read_file_datums(use_path, fold_case, out_datums);
        free(resolved);
        if (rerr.had) {
            summa_scheme_free_values(out_datums->value, out_datums->length);
            out_datums->length = 0;
            return rerr;
        }
    }
    return summa_success();
}

typedef struct {
    SummaSchemeSymbolName internal_name;
    SummaSchemeSymbolName external_name;
} SummaSchemeLibExportSpec;

typedef struct {
    SummaSchemeLibExportSpec* items;
    size_t                    len;
    size_t                    cap;
} SummaSchemeLibExportList;

static SummaSchemeError summa_scheme_lib_collect_decls(SummaSchemeLibRegistry    reg,
                                                       const char*               base_dir,
                                                       const SummaSchemeValue*   decl,
                                                       SummaSchemeLibExportList* exports,
                                                       SummaList                 import_sets,
                                                       SummaList                 body_forms,
                                                       int                       depth) {
    if (depth > SUMMA_SCHEME_MACRO_MAX_DEPTH) {
        return summa_make_error("define-library - include nesting depth exceeded");
    }
    SummaSchemeFormView fv = {};
    SummaSchemeError    err =
        summa_scheme_flatten_list_view(decl, &fv, nullptr, "define-library - circular decl", "define-library - decl");
    if (err.had) {
        return err;
    }
    if (fv.length < 1u || !summa_scheme_is_id(fv.ptrs[0])) {
        summa_scheme_form_view_dispose(&fv);
        return summa_make_error("define-library - invalid library declaration");
    }
    const char* head = summa_scheme_id_sym(fv.ptrs[0])->value;
    if (strcmp(head, "export") == 0) {
        for (size_t i = 1; i < fv.length && !err.had; i++) {
            SummaSchemeSymbolName internal_s = nullptr;
            SummaSchemeSymbolName external_s = nullptr;
            if (summa_scheme_is_id(fv.ptrs[i])) {
                internal_s = summa_scheme_id_sym(fv.ptrs[i]);
                external_s = internal_s;
            } else {
                SummaSchemeFormView rfv = {};
                err                     = summa_scheme_flatten_list_view(
                    fv.ptrs[i], &rfv, nullptr, "export - circular", "export - invalid export spec");
                if (!err.had && (rfv.length != 3u || !summa_scheme_is_id(rfv.ptrs[0]) ||
                                 strcmp(summa_scheme_id_sym(rfv.ptrs[0])->value, "rename") != 0 ||
                                 !summa_scheme_is_id(rfv.ptrs[1]) || !summa_scheme_is_id(rfv.ptrs[2]))) {
                    err = summa_make_error("export - expected identifier or (rename id1 id2)");
                }
                if (!err.had) {
                    internal_s = summa_scheme_id_sym(rfv.ptrs[1]);
                    external_s = summa_scheme_id_sym(rfv.ptrs[2]);
                }
                summa_scheme_form_view_dispose(&rfv);
            }
            if (!err.had) {
                if (exports->len == exports->cap) {
                    exports->cap   = exports->cap ? exports->cap * 2u : 16u;
                    exports->items = realloc(exports->items, exports->cap * sizeof(SummaSchemeLibExportSpec));
                    assert(exports->items);
                }
                exports->items[exports->len++] =
                    (SummaSchemeLibExportSpec){.internal_name = internal_s, .external_name = external_s};
            }
        }
    } else if (strcmp(head, "import") == 0) {
        for (size_t i = 1; i < fv.length; i++) {
            SummaSchemeValue cp = {};
            summa_scheme_value_copy(&cp, fv.ptrs[i]);
            summa_list_push(import_sets, &cp);
        }
    } else if (strcmp(head, "begin") == 0) {
        for (size_t i = 1; i < fv.length; i++) {
            SummaSchemeValue cp = {};
            summa_scheme_value_copy(&cp, fv.ptrs[i]);
            summa_list_push(body_forms, &cp);
        }
    } else if (strcmp(head, "include") == 0 || strcmp(head, "include-ci") == 0) {
        err = summa_scheme_read_include_list(head, strcmp(head, "include-ci") == 0, base_dir, &fv, 1u, body_forms);
    } else if (strcmp(head, "include-library-declarations") == 0) {
        SummaList_t decls = {};
        summa_list_init_with_capacity(&decls, 0);
        err = summa_scheme_read_include_list(head, false, base_dir, &fv, 1u, &decls);
        for (size_t i = 0; !err.had && i < decls.length; i++) {
            err = summa_scheme_lib_collect_decls(
                reg, base_dir, &decls.value[i], exports, import_sets, body_forms, depth + 1);
        }
        summa_scheme_free_values(decls.value, decls.length);
        summa_list_dispose(&decls);
    } else if (strcmp(head, "cond-expand") == 0) {
        SummaList_t subdecls = {};
        summa_list_init_with_capacity(&subdecls, 0);
        err = summa_scheme_select_cond_expand(nullptr, reg, &fv, &subdecls);
        for (size_t i = 0; !err.had && i < subdecls.length; i++) {
            err = summa_scheme_lib_collect_decls(
                reg, base_dir, &subdecls.value[i], exports, import_sets, body_forms, depth + 1);
        }
        summa_scheme_free_values(subdecls.value, subdecls.length);
        summa_list_dispose(&subdecls);
    } else {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "define-library - unknown declaration: %.900s", head);
        err = summa_make_error(ERROR_MESSAGE);
    }
    summa_scheme_form_view_dispose(&fv);
    return err;
}

static SummaSchemeError summa_scheme_apply_import_sets(SummaSchemeEnvironment  target,
                                                       SummaSchemeLibRegistry  reg,
                                                       const SummaSchemeValue* sets,
                                                       size_t                  count) {
    if (target->immutable) {
        return summa_make_error("import - cannot import into immutable environment");
    }
    for (size_t i = 0; i < count; i++) {
        SummaSchemeBindingList_t imported = {};
        summa_binding_list_init_with_capacity(&imported, 0);
        const SummaSchemeError err = summa_scheme_eval_import_set(reg, &sets[i], &imported);
        if (err.had) {
            summa_scheme_binding_list_free_all(&imported);
            return err;
        }
        for (size_t j = 0; j < imported.length; j++) {
            summa_scheme_environment_set(target, imported.value[j]);
        }
        summa_binding_list_dispose(&imported);
    }
    return summa_success();
}

static SummaSchemeError summa_scheme_define_library_exec_at(const SummaSchemeEnvironment env,
                                                            const SummaSchemeFormView*   fv,
                                                            const char*                  base_dir) {
    if (fv->length < 2u) {
        return summa_make_error("define-library - expects (define-library name declaration ...)");
    }
    SummaSchemeValue norm_name = {};
    SummaSchemeError err       = summa_scheme_normalize_lib_name(fv->ptrs[1], &norm_name);
    if (err.had) {
        return err;
    }
    const SummaSchemeLibRegistry reg         = summa_scheme_env_get_registry(env);
    SummaSchemeLibExportList     exports     = {};
    SummaList_t                  import_sets = {};
    SummaList_t                  body_forms  = {};
    summa_list_init_with_capacity(&import_sets, 0);
    summa_list_init_with_capacity(&body_forms, 0);

    for (size_t i = 2; !err.had && i < fv->length; i++) {
        err = summa_scheme_lib_collect_decls(reg, base_dir, fv->ptrs[i], &exports, &import_sets, &body_forms, 0);
    }

    const SummaSchemeEnvironment body_env = summa_scheme_environment_make(nullptr);
    body_env->lib_registry                = summa_scheme_rc_retain(reg);
    if (!err.had) {
        err = summa_scheme_apply_import_sets(body_env, reg, import_sets.value, import_sets.length);
    }
    for (size_t i = 0; !err.had && i < body_forms.length; i++) {
        SummaSchemeValue ignored = {};
        err                      = summa_scheme_evaluate(body_env, body_forms.value[i], &ignored);
        summa_scheme_value_free(&ignored);
    }

    SummaSchemeEnvironment exports_env = nullptr;
    if (!err.had) {
        exports_env               = summa_scheme_environment_make_with_capacity(nullptr, exports.len);
        exports_env->lib_registry = summa_scheme_rc_retain(reg);
        for (size_t i = 0; !err.had && i < exports.len; i++) {
            SummaSchemeBinding b = {};
            err                  = summa_scheme_environment_get_name(body_env, exports.items[i].internal_name, &b);
            if (!err.had) {
                SummaSchemeValue cp = {};
                summa_scheme_value_copy(&cp, &b.value);
                summa_scheme_environment_set(exports_env,
                                             summa_scheme_binding_make(exports.items[i].external_name, cp));
            }
        }
        if (!err.had) {
            exports_env->immutable = true;
            summa_scheme_lib_registry_put(reg, &norm_name, exports_env, body_env);
        }
    }

    summa_scheme_environment_release(exports_env);
    summa_scheme_environment_release(body_env);
    free(exports.items);
    summa_scheme_free_values(import_sets.value, import_sets.length);
    summa_list_dispose(&import_sets);
    summa_scheme_free_values(body_forms.value, body_forms.length);
    summa_list_dispose(&body_forms);
    summa_scheme_value_free(&norm_name);
    return err;
}

static SummaSchemeError summa_scheme_define_library_exec(const SummaSchemeEnvironment env,
                                                         const SummaSchemeFormView*   fv) {
    return summa_scheme_define_library_exec_at(env, fv, nullptr);
}

#pragma endregion Standard Libraries, Features, Include, and Modules

#pragma endregion Special forms

/* Checks the arity and builds the call frame, and stops there. The body is the
 * caller's to run, because a call in tail position runs it in the trampoline
 * rather than under this function. `*out` receives the only reference.
 *
 * `move` decides who owns the arguments afterwards, and it is the whole of the
 * difference between the two entry points below. Moving empties `args` on
 * success, so the caller's teardown reaches nothing the frame now holds; the
 * arity check is the only thing here that can fail, and it runs before the
 * first value changes hands, so the frame takes all of them or none. */
static SummaSchemeError summa_scheme_procedure_frame_impl(const SummaSchemeEnvironment env,
                                                          const SummaSchemeProcedure   proc,
                                                          const SummaList              args,
                                                          const bool                   move,
                                                          SummaSchemeEnvironment*      out) {
    const size_t fixed     = proc.bindings ? proc.bindings->length : 0;
    const size_t arg_count = args ? args->length : 0;

    if (proc.rest_param) {
        if (arg_count < fixed) {
            snprintf(ERROR_MESSAGE,
                     ERROR_MESSAGE_LENGTH,
                     "%.900s - expects at least %zu argument(s), got %zu",
                     proc.name->value,
                     fixed,
                     arg_count);
            return summa_make_error(ERROR_MESSAGE);
        }
    } else if (arg_count != fixed) {
        snprintf(ERROR_MESSAGE,
                 ERROR_MESSAGE_LENGTH,
                 "%.900s - expects %zu argument(s), got %zu",
                 proc.name->value,
                 fixed,
                 arg_count);
        return summa_make_error(ERROR_MESSAGE);
    }

    const size_t slot_count = fixed + (proc.rest_param ? 1u : 0u);

    /* Lexical scoping: the parent is where the procedure was defined, not
     * where it is called. The fallback only ever covers a builtin.
     *
     * Exact capacity keeps nullary calls at zero capacity and avoids growth
     * reallocations on procedures taking > 8 parameters. */
    const SummaSchemeEnvironment frame =
        summa_scheme_environment_make_with_capacity(proc.closure ? proc.closure : env, slot_count);

    /* Emptied before the first value moves rather than after the last, so there
     * is no instant at which the list and the frame would both free the same
     * value. */
    if (move && args) {
        args->length = 0;
    }

    for (size_t i = 0; i < fixed; i++) {
        SummaSchemeValue argument = args->value[i];
        if (!move) {
            summa_scheme_value_copy(&argument, &args->value[i]);
        }
        summa_scheme_environment_set(
            frame,
            summa_scheme_binding_make_marked(proc.bindings->value[i].value, proc.bindings->value[i].mark, argument));
    }

    if (proc.rest_param) {
        SummaSchemeValue rest_list = summa_make_scheme_null();
        for (size_t i = arg_count; i > fixed; i--) {
            SummaSchemeValue elem = args->value[i - 1];
            if (!move) {
                summa_scheme_value_copy(&elem, &args->value[i - 1]);
            }
            rest_list = summa_scheme_pair_make(elem, rest_list);
        }
        summa_scheme_environment_set(frame,
                                     summa_scheme_binding_make_marked(proc.rest_param, proc.rest_mark, rest_list));
    }

    *out = frame;
    return summa_success();
}

/* Takes ownership of every argument, and empties `args` to say so. For the
 * evaluator's own calls: the operands were evaluated a moment ago for this call
 * alone, so nothing else can be looking at them and a copy buys nothing.
 *
 * A duplicated parameter name is still handled by `environment_set`, which
 * frees the value it is replacing -- so each moved value is released exactly
 * once, by the frame, whether or not it survived to the end of the call. */
static SummaSchemeError summa_scheme_procedure_frame_moving(const SummaSchemeEnvironment env,
                                                            const SummaSchemeProcedure   proc,
                                                            const SummaList              args,
                                                            SummaSchemeEnvironment*      out) {
    return summa_scheme_procedure_frame_impl(env, proc, args, true, out);
}

/* Calls a procedure and runs it to a value -- the entry point for a host that
 * has the arguments already. The evaluator's own calls go through
 * `summa_scheme_apply`, which stops one step short of this so the trampoline
 * can take the body over. */
static SummaSchemeWindNode summa_scheme_wind_push(SummaSchemeWindNode    parent,
                                                  SummaSchemeParamFrame  outer_params,
                                                  SummaSchemeHandlerNode outer_handlers,
                                                  SummaSchemeValue       moved_before,
                                                  SummaSchemeValue       moved_after) {
    const RefCount ref = ref_count_make_with_destructor(struct SummaSchemeWindNode_t, summa_scheme_wind_destroy);
    assert(ref);
    const SummaSchemeWindNode w = ref_count_as(ref, SummaSchemeWindNode);
    *w                          = (struct SummaSchemeWindNode_t){
        .depth          = parent ? (parent->depth + 1u) : 1u,
        .parent         = summa_scheme_rc_retain(parent),
        .outer_params   = summa_scheme_rc_retain(outer_params),
        .outer_handlers = summa_scheme_rc_retain(outer_handlers),
        .before         = moved_before,
        .after          = moved_after,
    };
    summa_scheme_gc_register(&w->gc, SUMMA_GC_WIND, w);
    return w;
}

static SummaSchemeParamFrame
summa_scheme_param_frame_push(SummaSchemeParamFrame parent, SummaSchemeParamCell* moved_cells, size_t count) {
    const RefCount ref =
        ref_count_make_with_destructor(struct SummaSchemeParamFrame_t, summa_scheme_param_frame_destroy);
    assert(ref);
    const SummaSchemeParamFrame pf = ref_count_as(ref, SummaSchemeParamFrame);
    *pf                            = (struct SummaSchemeParamFrame_t){
        .parent = summa_scheme_rc_retain(parent),
        .cells  = moved_cells,
        .length = count,
    };
    summa_scheme_gc_register(&pf->gc, SUMMA_GC_PARAM_FRAME, pf);
    return pf;
}

static SummaSchemeHandlerNode summa_scheme_handler_push(SummaSchemeHandlerNode parent,
                                                        SummaSchemeValue       moved_handler) {
    const RefCount ref = ref_count_make_with_destructor(struct SummaSchemeHandlerNode_t, summa_scheme_handler_destroy);
    assert(ref);
    const SummaSchemeHandlerNode h = ref_count_as(ref, SummaSchemeHandlerNode);
    *h                             = (struct SummaSchemeHandlerNode_t){
        .parent  = summa_scheme_rc_retain(parent),
        .handler = moved_handler,
    };
    summa_scheme_gc_register(&h->gc, SUMMA_GC_HANDLER, h);
    return h;
}

static SummaSchemeContinuation summa_scheme_cont_make(SummaSchemeContFrame   frame,
                                                      SummaSchemeWindNode    winds,
                                                      SummaSchemeParamFrame  params,
                                                      SummaSchemeHandlerNode handlers) {
    summa_scheme_gc_collect_if_due();
    const RefCount ref =
        ref_count_make_with_destructor(struct SummaSchemeContinuation_t, summa_scheme_continuation_destroy);
    assert(ref);
    const SummaSchemeContinuation c = ref_count_as(ref, SummaSchemeContinuation);
    *c                              = (struct SummaSchemeContinuation_t){
        .frame    = summa_scheme_rc_retain(frame),
        .winds    = summa_scheme_rc_retain(winds),
        .params   = summa_scheme_rc_retain(params),
        .handlers = summa_scheme_rc_retain(handlers),
    };
    summa_scheme_gc_register(&c->gc, SUMMA_GC_CONT, c);
    return c;
}

static SummaSchemeRecordDesc summa_scheme_record_desc_make(SummaSchemeSymbolName name, SummaSchemeSymbolList fnames) {
    summa_scheme_gc_collect_if_due();
    const RefCount ref =
        ref_count_make_with_destructor(struct SummaSchemeRecordDesc_t, summa_scheme_record_desc_destroy);
    assert(ref);
    const SummaSchemeRecordDesc d = ref_count_as(ref, SummaSchemeRecordDesc);
    *d                            = (struct SummaSchemeRecordDesc_t){
        .name        = name,
        .field_names = fnames,
    };
    summa_scheme_gc_register(&d->gc, SUMMA_GC_RECORD_DESC, d);
    return d;
}

static SummaSchemeRecord summa_scheme_record_make(SummaSchemeRecordDesc desc, size_t field_count) {
    summa_scheme_gc_collect_if_due();
    const RefCount ref = ref_count_make_with_destructor(struct SummaSchemeRecord_t, summa_scheme_record_destroy);
    assert(ref);
    const SummaSchemeRecord r = ref_count_as(ref, SummaSchemeRecord);
    SummaSchemeValue*       f = field_count ? calloc(field_count, sizeof(SummaSchemeValue)) : nullptr;
    if (field_count) {
        assert(f);
        for (size_t i = 0; i < field_count; i++) {
            f[i] = summa_make_scheme_unspecified();
        }
    }
    *r = (struct SummaSchemeRecord_t){
        .desc        = summa_scheme_rc_retain(desc),
        .fields      = f,
        .field_count = field_count,
    };
    summa_scheme_gc_register(&r->gc, SUMMA_GC_RECORD, r);
    return r;
}

static SummaSchemeError summa_scheme_require_single_value(const SummaSchemeValue* v) {
    if (v->type == SummaSchemeValuesType) {
        const size_t n = v->value.values_list ? v->value.values_list->length : 0;
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "expected 1 value, got %zu", n);
        return summa_make_error(ERROR_MESSAGE);
    }
    return summa_success();
}

static bool summa_scheme_is_callable(const SummaSchemeValue* v) {
    return v->type == SummaSchemeProcedureType || v->type == SummaSchemeContinuationType ||
           v->type == SummaSchemeParameterType;
}

static SummaSchemeError
summa_scheme_proper_list_check(const SummaSchemeValue* v, const char* circ_err, const char* imp_err, size_t* out_len) {
    const SummaSchemeValue* slow = v;
    const SummaSchemeValue* fast = v;
    const SummaSchemeValue* cur  = v;
    bool                    adv  = false;
    size_t                  len  = 0;
    while (cur->type == SummaSchemePairType && cur->value.pair) {
        len++;
        cur = &cur->value.pair->cdr;
        if (fast->type == SummaSchemePairType && fast->value.pair) {
            fast = &fast->value.pair->cdr;
        }
        if (adv) {
            if (slow->type == SummaSchemePairType && slow->value.pair) {
                slow = &slow->value.pair->cdr;
            }
            if (fast->type == SummaSchemePairType && slow->type == SummaSchemePairType &&
                fast->value.pair == slow->value.pair) {
                return summa_make_error(circ_err);
            }
        }
        adv = !adv;
    }
    if (cur->type != SummaSchemeNullType) {
        return summa_make_error(imp_err);
    }
    if (out_len) {
        *out_len = len;
    }
    return summa_success();
}

static SummaSchemeError
summa_scheme_eval_atom(const SummaSchemeEnvironment env, const SummaSchemeValue* in, SummaSchemeValue* out) {
    if (summa_scheme_is_id(in)) {
        SummaSchemeBinding     binding = {};
        const SummaSchemeError err     = summa_scheme_environment_get_id(env, in, &binding);
        if (err.had) {
            return err;
        }
        if (binding.value.type == SummaSchemeSyntaxType) {
            snprintf(ERROR_MESSAGE,
                     ERROR_MESSAGE_LENGTH,
                     "Syntax keyword used as expression: %.960s",
                     summa_scheme_id_sym(in)->value);
            return summa_make_error(ERROR_MESSAGE);
        }
        return summa_scheme_value_copy(out, &binding.value);
    }
    return summa_scheme_value_copy(out, in);
}

static SummaSchemeValue summa_scheme_make_closure_from_expr(const SummaSchemeEnvironment env,
                                                            SummaSchemeSymbolName        name,
                                                            const SummaSchemeValue*      expr) {
    const RefCount ref = ref_count_make_with_destructor(SummaSchemeSymbolList_t, summa_scheme_symbol_list_destroy);
    assert(ref);
    const SummaSchemeSymbolList bindings = ref_count_as(ref, SummaSchemeSymbolList);
    summa_symbol_list_init_with_capacity(bindings, 0);

    const SummaList  body = summa_scheme_list_make_with_capacity(1);
    SummaSchemeValue cp   = {};
    summa_scheme_value_copy(&cp, expr);
    summa_list_push(body, &cp);

    SummaSchemeValue closure = summa_make_scheme_closure(name, bindings, body, summa_scheme_environment_acquire(env));
    closure.value.procedure.body_counted = true;
    closure.value.procedure.proc_id      = ++SUMMA_SCHEME_PROC_ID_COUNTER;
    return closure;
}

static SummaSchemeValue
summa_scheme_make_role_proc(SummaSchemeSymbolName name, SummaSchemeProcedureRole role, SummaList moved_payload) {
    const RefCount ref = ref_count_make_with_destructor(SummaSchemeSymbolList_t, summa_scheme_symbol_list_destroy);
    assert(ref);
    const SummaSchemeSymbolList bindings = ref_count_as(ref, SummaSchemeSymbolList);
    summa_symbol_list_init_with_capacity(bindings, 0);

    SummaSchemeValue p             = summa_make_scheme_closure(name, bindings, moved_payload, nullptr);
    p.value.procedure.body_counted = true;
    p.value.procedure.role         = role;
    p.value.procedure.proc_id      = ++SUMMA_SCHEME_PROC_ID_COUNTER;
    return p;
}

static SummaSchemeError summa_scheme_define_record_type_exec(const SummaSchemeEnvironment env,
                                                             const SummaSchemeFormView*   form) {
    if (form->length < 4 || !summa_scheme_is_id(form->ptrs[1]) || !summa_scheme_is_id(form->ptrs[3])) {
        return summa_make_error(
            "define-record-type - expects (define-record-type name (ctor field ...) pred (field acc [mut]) ...)");
    }

    const SummaSchemeSymbolName type_name = summa_scheme_id_sym(form->ptrs[1]);
    const SummaSchemeSymbolName pred_name = summa_scheme_id_sym(form->ptrs[3]);

    SummaSchemeFormView    ctor_view = {};
    const SummaSchemeError cerr      = summa_scheme_flatten_list_view(form->ptrs[2],
                                                                      &ctor_view,
                                                                      nullptr,
                                                                      "define-record-type - circular constructor",
                                                                      "define-record-type - invalid constructor spec");
    if (cerr.had) {
        return cerr;
    }
    if (ctor_view.length < 1 || !summa_scheme_is_id(ctor_view.ptrs[0])) {
        summa_scheme_form_view_dispose(&ctor_view);
        return summa_make_error("define-record-type - constructor name must be a symbol");
    }
    const SummaSchemeSymbolName ctor_name = summa_scheme_id_sym(ctor_view.ptrs[0]);

    const size_t   field_count = form->length - 4u;
    const RefCount fref = ref_count_make_with_destructor(SummaSchemeSymbolList_t, summa_scheme_symbol_list_destroy);
    assert(fref);
    const SummaSchemeSymbolList fnames = ref_count_as(fref, SummaSchemeSymbolList);
    summa_symbol_list_init_with_capacity(fnames, field_count);

    SummaSchemeValue* acc_nodes = field_count ? calloc(field_count, sizeof(SummaSchemeValue)) : nullptr;
    SummaSchemeValue* mut_nodes = field_count ? calloc(field_count, sizeof(SummaSchemeValue)) : nullptr;

    SummaSchemeError err = summa_success();
    for (size_t i = 0; i < field_count; i++) {
        SummaSchemeFormView fs = {};
        err                    = summa_scheme_flatten_list_view(form->ptrs[4u + i],
                                                                &fs,
                                                                nullptr,
                                                                "define-record-type - circular field spec",
                                                                "define-record-type - invalid field spec");
        if (err.had) {
            break;
        }
        if (fs.length < 2 || fs.length > 3 || !summa_scheme_is_id(fs.ptrs[0]) || !summa_scheme_is_id(fs.ptrs[1]) ||
            (fs.length == 3 && !summa_scheme_is_id(fs.ptrs[2]))) {
            summa_scheme_form_view_dispose(&fs);
            err = summa_make_error("define-record-type - field spec must be (field accessor [mutator])");
            break;
        }
        const SummaSchemeSymbolName fn    = summa_scheme_id_sym(fs.ptrs[0]);
        const uint64_t              fmark = summa_scheme_id_mark(fs.ptrs[0]);
        for (size_t j = 0; j < fnames->length; j++) {
            if (fnames->value[j].value == fn && fnames->value[j].mark == fmark) {
                err = summa_make_error("define-record-type - duplicate field name");
                break;
            }
        }
        if (!err.had) {
            SummaSchemeSymbol s = {.value = fn, .mark = fmark};
            summa_symbol_list_push(fnames, &s);
            summa_scheme_value_copy(&acc_nodes[i], fs.ptrs[1]);
            if (fs.length == 3) {
                summa_scheme_value_copy(&mut_nodes[i], fs.ptrs[2]);
            }
        }
        summa_scheme_form_view_dispose(&fs);
        if (err.had) {
            break;
        }
    }

    const size_t ctor_argc    = ctor_view.length - 1u;
    size_t*      ctor_indices = ctor_argc ? calloc(ctor_argc, sizeof(size_t)) : nullptr;
    for (size_t i = 0; !err.had && i < ctor_argc; i++) {
        if (!summa_scheme_is_id(ctor_view.ptrs[i + 1])) {
            err = summa_make_error("define-record-type - constructor field tags must be symbols");
            break;
        }
        const SummaSchemeSymbolName tag   = summa_scheme_id_sym(ctor_view.ptrs[i + 1]);
        const uint64_t              tmark = summa_scheme_id_mark(ctor_view.ptrs[i + 1]);
        bool                        found = false;
        for (size_t j = 0; j < field_count; j++) {
            if (fnames->value[j].value == tag && fnames->value[j].mark == tmark) {
                ctor_indices[i] = j;
                found           = true;
                break;
            }
        }
        if (!found) {
            err = summa_make_error("define-record-type - constructor refers to unknown field");
            break;
        }
        for (size_t j = 0; j < i; j++) {
            if (ctor_indices[j] == ctor_indices[i]) {
                err = summa_make_error("define-record-type - duplicate field in constructor");
                break;
            }
        }
    }

    if (err.had) {
        free(ctor_indices);
        summa_scheme_free_values(acc_nodes, field_count);
        summa_scheme_free_values(mut_nodes, field_count);
        free(acc_nodes);
        free(mut_nodes);
        summa_scheme_symbol_list_release(fnames);
        summa_scheme_form_view_dispose(&ctor_view);
        return err;
    }

    const SummaSchemeRecordDesc desc     = summa_scheme_record_desc_make(type_name, fnames);
    const SummaSchemeValue      desc_val = {.type = SummaSchemeRecordDescType, .value.record_desc = desc};

    /* Constructor */
    const SummaList  ctor_pay = summa_scheme_list_make_with_capacity(1u + ctor_argc);
    SummaSchemeValue dv       = {};
    summa_scheme_value_copy(&dv, &desc_val);
    summa_list_push(ctor_pay, &dv);
    for (size_t i = 0; i < ctor_argc; i++) {
        SummaSchemeValue idxv = summa_make_scheme_integer((int64_t)ctor_indices[i]);
        summa_list_push(ctor_pay, &idxv);
    }
    summa_scheme_environment_set_id(
        env, ctor_view.ptrs[0], summa_scheme_make_role_proc(ctor_name, SUMMA_SCHEME_PROC_RECORD_CTOR, ctor_pay));

    /* Predicate */
    const SummaList pred_pay = summa_scheme_list_make_with_capacity(1);
    dv                       = (SummaSchemeValue){};
    summa_scheme_value_copy(&dv, &desc_val);
    summa_list_push(pred_pay, &dv);
    summa_scheme_environment_set_id(
        env, form->ptrs[3], summa_scheme_make_role_proc(pred_name, SUMMA_SCHEME_PROC_RECORD_PRED, pred_pay));

    /* Accessors & Mutators */
    for (size_t i = 0; i < field_count; i++) {
        const SummaList apay = summa_scheme_list_make_with_capacity(2);
        dv                   = (SummaSchemeValue){};
        summa_scheme_value_copy(&dv, &desc_val);
        summa_list_push(apay, &dv);
        SummaSchemeValue iv = summa_make_scheme_integer((int64_t)i);
        summa_list_push(apay, &iv);
        summa_scheme_environment_set_id(
            env,
            &acc_nodes[i],
            summa_scheme_make_role_proc(summa_scheme_id_sym(&acc_nodes[i]), SUMMA_SCHEME_PROC_RECORD_GET, apay));

        if (summa_scheme_is_id(&mut_nodes[i])) {
            const SummaList mpay = summa_scheme_list_make_with_capacity(2);
            dv                   = (SummaSchemeValue){};
            summa_scheme_value_copy(&dv, &desc_val);
            summa_list_push(mpay, &dv);
            iv = summa_make_scheme_integer((int64_t)i);
            summa_list_push(mpay, &iv);
            summa_scheme_environment_set_id(
                env,
                &mut_nodes[i],
                summa_scheme_make_role_proc(summa_scheme_id_sym(&mut_nodes[i]), SUMMA_SCHEME_PROC_RECORD_SET, mpay));
        }
    }

    summa_scheme_rc_release(desc);
    free(ctor_indices);
    summa_scheme_free_values(acc_nodes, field_count);
    summa_scheme_free_values(mut_nodes, field_count);
    free(acc_nodes);
    free(mut_nodes);
    summa_scheme_form_view_dispose(&ctor_view);
    return summa_success();
}

static SummaSchemeError
summa_scheme_apply_record_proc(const SummaSchemeProcedure proc, const SummaList args, SummaSchemeValue* out) {
    const SummaList             pay  = proc.body;
    const SummaSchemeRecordDesc desc = pay->value[0].value.record_desc;

    switch (proc.role) {
    case SUMMA_SCHEME_PROC_RECORD_CTOR: {
        const size_t need = pay->length - 1u;
        if (args->length != need) {
            snprintf(ERROR_MESSAGE,
                     ERROR_MESSAGE_LENGTH,
                     "%.900s - expects %zu argument(s), got %zu",
                     proc.name->value,
                     need,
                     args->length);
            return summa_make_error(ERROR_MESSAGE);
        }
        const SummaSchemeRecord rec = summa_scheme_record_make(desc, desc->field_names->length);
        for (size_t i = 0; i < need; i++) {
            const size_t fidx = (size_t)pay->value[1u + i].value.integer.value;
            summa_scheme_value_free(&rec->fields[fidx]);
            summa_scheme_value_copy(&rec->fields[fidx], &args->value[i]);
        }
        *out = (SummaSchemeValue){.type = SummaSchemeRecordType, .value.record = rec};
        return summa_success();
    }
    case SUMMA_SCHEME_PROC_RECORD_PRED: {
        const SummaSchemeError err = summa_scheme_require_arity(proc.name->value, args, 1);
        if (err.had) {
            return err;
        }
        const bool match = (args->value[0].type == SummaSchemeRecordType && args->value[0].value.record->desc == desc);
        *out             = summa_make_scheme_boolean(match);
        return summa_success();
    }
    case SUMMA_SCHEME_PROC_RECORD_GET: {
        const SummaSchemeError err = summa_scheme_require_arity(proc.name->value, args, 1);
        if (err.had) {
            return err;
        }
        if (args->value[0].type != SummaSchemeRecordType || args->value[0].value.record->desc != desc) {
            snprintf(ERROR_MESSAGE,
                     ERROR_MESSAGE_LENGTH,
                     "%.400s - expected record of type %.400s",
                     proc.name->value,
                     desc->name->value);
            return summa_make_error(ERROR_MESSAGE);
        }
        const size_t fidx = (size_t)pay->value[1].value.integer.value;
        return summa_scheme_value_copy(out, &args->value[0].value.record->fields[fidx]);
    }
    case SUMMA_SCHEME_PROC_RECORD_SET: {
        const SummaSchemeError err = summa_scheme_require_arity(proc.name->value, args, 2);
        if (err.had) {
            return err;
        }
        if (args->value[0].type != SummaSchemeRecordType || args->value[0].value.record->desc != desc) {
            snprintf(ERROR_MESSAGE,
                     ERROR_MESSAGE_LENGTH,
                     "%.400s - expected record of type %.400s",
                     proc.name->value,
                     desc->name->value);
            return summa_make_error(ERROR_MESSAGE);
        }
        const size_t fidx = (size_t)pay->value[1].value.integer.value;
        summa_scheme_value_free(&args->value[0].value.record->fields[fidx]);
        summa_scheme_value_copy(&args->value[0].value.record->fields[fidx], &args->value[1]);
        *out = summa_scheme_unspecified();
        return summa_success();
    }
    default:
        return summa_make_error("internal: unexpected record role");
    }
}

static SummaSchemeError
summa_scheme_cek_pack_formals(const char* name, const SummaSchemeValue* formals, SummaSchemeValue* out_spec) {
    SummaSchemeSymbolList  bindings  = nullptr;
    SummaSchemeSymbolName  rest      = nullptr;
    uint64_t               rest_mark = 0u;
    const SummaSchemeError err       = summa_scheme_parse_formals(name, formals, &bindings, &rest, &rest_mark);
    if (err.had) {
        return err;
    }
    const SummaList  vec = summa_scheme_list_make_with_capacity(bindings->length + 1u);
    SummaSchemeValue rv =
        rest ? ((SummaSchemeValue){.type = SummaSchemeSymbolType, .value.symbol = {.value = rest, .mark = rest_mark}})
             : summa_make_scheme_null();
    summa_list_push(vec, &rv);
    for (size_t i = 0; i < bindings->length; i++) {
        SummaSchemeValue sv = {.type = SummaSchemeSymbolType, .value.symbol = bindings->value[i]};
        summa_list_push(vec, &sv);
    }
    summa_scheme_symbol_list_release(bindings);
    *out_spec = summa_make_scheme_vector(vec);
    return summa_success();
}

static SummaSchemeError summa_scheme_cek_bind_formals_spec(const SummaSchemeEnvironment env,
                                                           const char*                  name,
                                                           const SummaSchemeValue*      spec_vec,
                                                           const SummaSchemeValue*      val) {
    const SummaList             spec = spec_vec->value.vector.value;
    const SummaSchemeSymbolName rest =
        summa_scheme_is_id(&spec->value[0]) ? summa_scheme_id_sym(&spec->value[0]) : nullptr;
    const uint64_t          rest_mark = rest ? summa_scheme_id_mark(&spec->value[0]) : 0u;
    const size_t            need      = spec->length - 1u;
    const SummaSchemeValue* src       = val;
    size_t                  count     = 1;
    if (val->type == SummaSchemeValuesType) {
        count = val->value.values_list ? val->value.values_list->length : 0;
        src   = count ? val->value.values_list->value : nullptr;
    }
    if (rest) {
        if (count < need) {
            snprintf(ERROR_MESSAGE,
                     ERROR_MESSAGE_LENGTH,
                     "%.900s - expected at least %zu value(s), got %zu",
                     name,
                     need,
                     count);
            return summa_make_error(ERROR_MESSAGE);
        }
    } else if (count != need) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%.900s - expected %zu value(s), got %zu", name, need, count);
        return summa_make_error(ERROR_MESSAGE);
    }
    for (size_t i = 0; i < need; i++) {
        SummaSchemeValue cp = {};
        summa_scheme_value_copy(&cp, &src[i]);
        summa_scheme_environment_set_id(env, &spec->value[1u + i], cp);
    }
    if (rest) {
        SummaSchemeValue rl = summa_make_scheme_null();
        for (size_t i = count; i > need; i--) {
            SummaSchemeValue cp = {};
            summa_scheme_value_copy(&cp, &src[i - 1u]);
            rl = summa_scheme_pair_make(cp, rl);
        }
        summa_scheme_environment_set(env, summa_scheme_binding_make_marked(rest, rest_mark, rl));
    }
    return summa_success();
}

static bool summa_scheme_form_starts_with_body_head(const SummaSchemeEnvironment env, const SummaSchemeValue* v) {
    if (!v || v->type != SummaSchemePairType || !v->value.pair) {
        return false;
    }
    int sid = -1;
    if (!summa_scheme_resolve_syntax_id(env, &v->value.pair->car, &sid, nullptr)) {
        return false;
    }
    return sid == (int)SUMMA_SYNTAX_MACRO || sid == (int)SUMMA_SYNTAX_BEGIN || sid == (int)SUMMA_SYNTAX_COND_EXPAND ||
           sid == (int)SUMMA_SYNTAX_INCLUDE || sid == (int)SUMMA_SYNTAX_INCLUDE_CI ||
           sid == (int)SUMMA_SYNTAX_DEFINE || sid == (int)SUMMA_SYNTAX_DEFINE_VALUES ||
           sid == (int)SUMMA_SYNTAX_DEFINE_RECORD_TYPE || sid == (int)SUMMA_SYNTAX_DEFINE_SYNTAX;
}

static void summa_scheme_splice_body_work(
    SummaList work, size_t pos, const SummaSchemeValue* vals, const SummaSchemeValue* const* ptrs, size_t splice_n) {
    SummaList_t  nwork = {};
    const size_t rem   = work->length - (pos + 1u);
    summa_list_init_with_capacity(&nwork, splice_n + rem);
    for (size_t i = 0; i < splice_n; i++) {
        SummaSchemeValue cp = {};
        summa_scheme_value_copy(&cp, ptrs ? ptrs[i] : &vals[i]);
        summa_list_push(&nwork, &cp);
    }
    for (size_t i = pos + 1u; i < work->length; i++) {
        summa_list_push(&nwork, &work->value[i]);
    }
    for (size_t i = 0; i <= pos; i++) {
        summa_scheme_value_free(&work->value[i]);
    }
    summa_list_dispose(work);
    *work = nwork;
}

static SummaSchemeError summa_scheme_enter_sequence(const SummaSchemeEnvironment env,
                                                    const SummaSchemeValue*      exprs,
                                                    size_t                       count,
                                                    SummaSchemeContFrame*        io_k,
                                                    SummaSchemeWindNode          winds,
                                                    SummaSchemeParamFrame        params,
                                                    SummaSchemeHandlerNode       handlers,
                                                    SummaSchemeEnvironment*      io_env,
                                                    SummaSchemeValue*            io_expr,
                                                    bool*                        io_eval) {
    if (count == 0) {
        summa_scheme_value_free(io_expr);
        *io_expr = summa_scheme_unspecified();
        *io_eval = false;
        return summa_success();
    }
    if (count > 1) {
        if (*io_k && (*io_k)->depth + SUMMA_SCHEME_DEPTH >= SUMMA_SCHEME_MAX_DEPTH) {
            return summa_make_error(
                "summa_scheme_evaluate - recursion limit exceeded (non-tail recursion needs a C frame per level)");
        }
        const SummaSchemeContFrame f =
            summa_scheme_cont_frame_make(SUMMA_CONT_SEQUENCE, *io_k, env, winds, params, handlers);
        summa_list_init_with_capacity(&f->list0, count - 1u);
        for (size_t i = 1; i < count; i++) {
            SummaSchemeValue cp = {};
            summa_scheme_value_copy(&cp, &exprs[i]);
            summa_list_push(&f->list0, &cp);
        }
        f->idx = 0;
        summa_scheme_rc_release(*io_k);
        *io_k = f;
    }
    SummaSchemeValue next_expr = {};
    summa_scheme_value_copy(&next_expr, &exprs[0]);
    summa_scheme_value_free(io_expr);
    *io_expr                             = next_expr;
    const SummaSchemeEnvironment new_env = summa_scheme_environment_acquire(env);
    summa_scheme_environment_release(*io_env);
    *io_env  = new_env;
    *io_eval = true;
    return summa_success();
}

static SummaSchemeError summa_scheme_enter_body(const SummaSchemeEnvironment env,
                                                const SummaSchemeValue*      exprs,
                                                size_t                       count,
                                                SummaSchemeContFrame*        io_k,
                                                SummaSchemeWindNode          winds,
                                                SummaSchemeParamFrame        params,
                                                SummaSchemeHandlerNode       handlers,
                                                SummaSchemeEnvironment*      io_env,
                                                SummaSchemeValue*            io_expr,
                                                bool*                        io_eval) {
    if (count == 0) {
        return summa_make_error("body - expects at least one expression");
    }
    if (!summa_scheme_form_starts_with_body_head(env, &exprs[0])) {
        return summa_scheme_enter_sequence(env, exprs, count, io_k, winds, params, handlers, io_env, io_expr, io_eval);
    }

    SummaList_t work = {};
    summa_list_init_with_capacity(&work, count);
    for (size_t i = 0; i < count; i++) {
        SummaSchemeValue cp = {};
        summa_scheme_value_copy(&cp, &exprs[i]);
        summa_list_push(&work, &cp);
    }

    SummaList_t init_rhs   = {};
    SummaList_t init_specs = {};
    summa_list_init_with_capacity(&init_rhs, 0);
    summa_list_init_with_capacity(&init_specs, 0);
    size_t           pos    = 0;
    size_t           msteps = 0;
    SummaSchemeError err    = summa_success();

    while (pos < work.length && !err.had) {
        const SummaSchemeValue* item = &work.value[pos];
        if (item->type != SummaSchemePairType || !item->value.pair) {
            break;
        }
        int               sid = -1;
        SummaSchemeSyntax syn = {};
        if (!summa_scheme_resolve_syntax_id(env, &item->value.pair->car, &sid, &syn)) {
            break;
        }
        if (sid == (int)SUMMA_SYNTAX_MACRO) {
            msteps++;
            if (msteps > SUMMA_SCHEME_MACRO_MAX_DEPTH) {
                err = summa_make_error("define-syntax - macro expansion depth limit exceeded");
                break;
            }
            SummaSchemeFormView fv = {};
            err                    = summa_scheme_form_view_init(item, &fv);
            if (!err.had) {
                SummaSchemeValue exp_val = {};
                err                      = summa_scheme_macro_expand(env, syn, &fv, item, &exp_val);
                summa_scheme_form_view_dispose(&fv);
                if (!err.had) {
                    summa_scheme_value_free(&work.value[pos]);
                    work.value[pos] = exp_val;
                }
            }
            continue;
        }
        msteps = 0;

        SummaSchemeFormView fv = {};
        err                    = summa_scheme_form_view_init(item, &fv);
        if (err.had) {
            break;
        }

        if (sid == (int)SUMMA_SYNTAX_BEGIN) {
            summa_scheme_splice_body_work(&work, pos, nullptr, fv.ptrs + 1u, fv.length - 1u);
            pos = 0;
            summa_scheme_form_view_dispose(&fv);
            continue;
        }

        if (sid == (int)SUMMA_SYNTAX_COND_EXPAND) {
            SummaList_t sel = {};
            summa_list_init_with_capacity(&sel, 0);
            err = summa_scheme_select_cond_expand(env, summa_scheme_env_get_registry(env), &fv, &sel);
            if (!err.had) {
                summa_scheme_splice_body_work(&work, pos, sel.value, nullptr, sel.length);
                pos = 0;
            }
            summa_scheme_free_values(sel.value, sel.length);
            summa_list_dispose(&sel);
            summa_scheme_form_view_dispose(&fv);
            continue;
        }

        if (sid == (int)SUMMA_SYNTAX_INCLUDE || sid == (int)SUMMA_SYNTAX_INCLUDE_CI) {
            const char* op_name = (sid == (int)SUMMA_SYNTAX_INCLUDE_CI) ? "include-ci" : "include";
            SummaList_t datums  = {};
            summa_list_init_with_capacity(&datums, 0);
            err = summa_scheme_read_include_list(
                op_name, sid == (int)SUMMA_SYNTAX_INCLUDE_CI, nullptr, &fv, 1u, &datums);
            if (!err.had) {
                summa_scheme_splice_body_work(&work, pos, datums.value, nullptr, datums.length);
                pos = 0;
            }
            summa_scheme_free_values(datums.value, datums.length);
            summa_list_dispose(&datums);
            summa_scheme_form_view_dispose(&fv);
            continue;
        }

        if (sid == (int)SUMMA_SYNTAX_DEFINE) {
            if (fv.length < 3) {
                err = summa_make_error("define - expects (define name value) or (define (name ...) body ...)");
                summa_scheme_form_view_dispose(&fv);
                break;
            }
            if (fv.ptrs[1]->type == SummaSchemePairType) {
                const SummaSchemePair sig = fv.ptrs[1]->value.pair;
                if (!sig || !summa_scheme_is_id(&sig->car)) {
                    err = summa_make_error("define - procedure name must be a symbol");
                    summa_scheme_form_view_dispose(&fv);
                    break;
                }
                const SummaSchemeSymbolName fname   = summa_scheme_id_sym(&sig->car);
                SummaSchemeValue            closure = {};
                err = summa_scheme_make_closure(env, fname, &sig->cdr, &fv, 2, &closure);
                if (!err.had) {
                    summa_scheme_environment_set_id(env, &sig->car, closure);
                }
                pos++;
                summa_scheme_form_view_dispose(&fv);
                continue;
            }
            if (!summa_scheme_is_id(fv.ptrs[1]) || fv.length != 3) {
                err = summa_make_error("define - invalid internal definition");
                summa_scheme_form_view_dispose(&fv);
                break;
            }
            summa_scheme_environment_set_id(env, fv.ptrs[1], summa_scheme_unspecified());
            SummaSchemeValue rhs = {};
            summa_scheme_value_copy(&rhs, fv.ptrs[2]);
            summa_list_push(&init_rhs, &rhs);
            SummaSchemeValue spec = {
                .type         = SummaSchemeSymbolType,
                .value.symbol = {.value = summa_scheme_id_sym(fv.ptrs[1]), .mark = summa_scheme_id_mark(fv.ptrs[1])},
            };
            summa_list_push(&init_specs, &spec);
            pos++;
            summa_scheme_form_view_dispose(&fv);
            continue;
        }

        if (sid == (int)SUMMA_SYNTAX_DEFINE_VALUES) {
            if (fv.length != 3) {
                err = summa_make_error("define-values - expects (define-values formals expr)");
                summa_scheme_form_view_dispose(&fv);
                break;
            }
            SummaSchemeValue spec = {};
            err                   = summa_scheme_cek_pack_formals("define-values", fv.ptrs[1], &spec);
            if (!err.had) {
                const SummaList svec = spec.value.vector.value;
                for (size_t i = 1; i < svec->length; i++) {
                    summa_scheme_environment_set_id(env, &svec->value[i], summa_scheme_unspecified());
                }
                if (summa_scheme_is_id(&svec->value[0])) {
                    summa_scheme_environment_set_id(env, &svec->value[0], summa_scheme_unspecified());
                }
                SummaSchemeValue rhs = {};
                summa_scheme_value_copy(&rhs, fv.ptrs[2]);
                summa_list_push(&init_rhs, &rhs);
                summa_list_push(&init_specs, &spec);
            }
            pos++;
            summa_scheme_form_view_dispose(&fv);
            continue;
        }

        if (sid == (int)SUMMA_SYNTAX_DEFINE_RECORD_TYPE) {
            err = summa_scheme_define_record_type_exec(env, &fv);
            pos++;
            summa_scheme_form_view_dispose(&fv);
            continue;
        }

        if (sid == (int)SUMMA_SYNTAX_DEFINE_SYNTAX) {
            SummaSchemeValue ignored = summa_scheme_unspecified();
            err                      = summa_scheme_special_define_syntax(env, &fv, &ignored);
            summa_scheme_value_free(&ignored);
            pos++;
            summa_scheme_form_view_dispose(&fv);
            continue;
        }

        summa_scheme_form_view_dispose(&fv);
        break;
    }

    if (!err.had && pos >= work.length) {
        err = summa_make_error("body - no expressions after internal definitions");
    }
    if (!err.had) {
        if (init_rhs.length == 0) {
            err = summa_scheme_enter_sequence(
                env, work.value + pos, work.length - pos, io_k, winds, params, handlers, io_env, io_expr, io_eval);
        } else {
            if (*io_k && (*io_k)->depth + SUMMA_SCHEME_DEPTH >= SUMMA_SCHEME_MAX_DEPTH) {
                err = summa_make_error(
                    "summa_scheme_evaluate - recursion limit exceeded (non-tail recursion needs a C frame per level)");
            } else {
                const SummaSchemeContFrame f =
                    summa_scheme_cont_frame_make(SUMMA_CONT_BODY_DEFINE_STEP, *io_k, env, winds, params, handlers);
                f->idx = 0;
                summa_list_init_with_capacity(&f->list0, init_rhs.length);
                for (size_t i = 0; i < init_rhs.length; i++) {
                    summa_list_push(&f->list0, &init_rhs.value[i]);
                }
                init_rhs.length = 0;
                summa_list_init_with_capacity(&f->list2, init_specs.length);
                for (size_t i = 0; i < init_specs.length; i++) {
                    summa_list_push(&f->list2, &init_specs.value[i]);
                }
                init_specs.length = 0;
                summa_list_init_with_capacity(&f->list1, work.length - pos);
                for (size_t i = pos; i < work.length; i++) {
                    SummaSchemeValue cp = {};
                    summa_scheme_value_copy(&cp, &work.value[i]);
                    summa_list_push(&f->list1, &cp);
                }
                summa_scheme_rc_release(*io_k);
                *io_k = f;

                SummaSchemeValue first = {};
                summa_scheme_value_copy(&first, &f->list0.value[0]);
                summa_scheme_value_free(io_expr);
                *io_expr                        = first;
                const SummaSchemeEnvironment ne = summa_scheme_environment_acquire(env);
                summa_scheme_environment_release(*io_env);
                *io_env  = ne;
                *io_eval = true;
            }
        }
    }

    summa_scheme_free_values(init_rhs.value, init_rhs.length);
    summa_list_dispose(&init_rhs);
    summa_scheme_free_values(init_specs.value, init_specs.length);
    summa_list_dispose(&init_specs);
    summa_scheme_free_values(work.value, work.length);
    summa_list_dispose(&work);
    return err;
}

/* ── Quasiquote CEK stepper ────────────────────────────────────────────── */

static bool summa_scheme_qq_match_tag(const SummaSchemeEnvironment env,
                                      const SummaSchemeValue*      node,
                                      SummaSchemeBuiltinFormId     tag_id,
                                      size_t                       exact_argc,
                                      SummaSchemeFormView*         out_view) {
    if (!node || node->type != SummaSchemePairType || !node->value.pair) {
        return false;
    }
    if (!summa_scheme_is_syntax_id(env, &node->value.pair->car, tag_id)) {
        return false;
    }
    SummaSchemeFormView  local_fv = {};
    SummaSchemeFormView* target   = out_view ? out_view : &local_fv;
    *target                       = (SummaSchemeFormView){};
    if (summa_scheme_flatten_list_view(node, target, nullptr, "", "").had) {
        return false;
    }
    if (exact_argc != SIZE_MAX && target->length != exact_argc + 1u) {
        summa_scheme_form_view_dispose(target);
        return false;
    }
    if (!out_view) {
        summa_scheme_form_view_dispose(&local_fv);
    }
    return true;
}

static SummaSchemeError summa_scheme_qq_start(const SummaSchemeEnvironment env,
                                              const SummaSchemeValue*      tmpl,
                                              size_t                       qq_depth,
                                              SummaSchemeContFrame*        io_k,
                                              SummaSchemeWindNode          winds,
                                              SummaSchemeParamFrame        params,
                                              SummaSchemeHandlerNode       handlers,
                                              SummaSchemeEnvironment*      io_env,
                                              SummaSchemeValue*            io_expr,
                                              SummaSchemeValue*            io_val,
                                              bool*                        io_eval);

static SummaSchemeError summa_scheme_qq_advance_container(SummaSchemeContFrame*   io_k,
                                                          SummaSchemeWindNode     winds,
                                                          SummaSchemeParamFrame   params,
                                                          SummaSchemeHandlerNode  handlers,
                                                          SummaSchemeEnvironment* io_env,
                                                          SummaSchemeValue*       io_expr,
                                                          SummaSchemeValue*       io_val,
                                                          bool*                   io_eval) {
    SummaSchemeContFrame f = summa_scheme_cont_frame_cow(io_k);
    for (;;) {
        if (f->substate == 1u || f->substate == 2u) {
            const size_t l2i = (f->b.type == SummaSchemeIntegerType) ? (size_t)f->b.value.integer.value : 0u;
            if (l2i < f->list2.length) {
                SummaSchemeValue sub = {};
                summa_scheme_value_copy(&sub, &f->list2.value[l2i]);
                f->b = summa_make_scheme_integer((int64_t)(l2i + 1u));
                summa_scheme_value_free(io_expr);
                *io_expr                        = sub;
                const SummaSchemeEnvironment ne = summa_scheme_environment_acquire(f->env);
                summa_scheme_environment_release(*io_env);
                *io_env  = ne;
                *io_eval = true;
                return summa_success();
            }
            f->substate = 0;
            summa_scheme_free_values(f->list2.value, f->list2.length);
            summa_list_dispose(&f->list2);
            f->b = summa_make_scheme_unspecified();
        }

        if (f->flag) {
            /* Vector quasiquote */
            if (f->idx >= f->list1.length) {
                const SummaList vec = summa_scheme_list_make_with_capacity(f->list0.length);
                for (size_t i = 0; i < f->list0.length; i++) {
                    SummaSchemeValue cp = {};
                    summa_scheme_value_copy(&cp, &f->list0.value[i]);
                    summa_list_push(vec, &cp);
                }
                const SummaSchemeContFrame next = summa_scheme_rc_retain(f->next);
                summa_scheme_rc_release(*io_k);
                *io_k = next;
                summa_scheme_value_free(io_val);
                *io_val  = summa_make_scheme_vector(vec);
                *io_eval = false;
                return summa_success();
            }
            const SummaSchemeValue elem = f->list1.value[f->idx++];
            SummaSchemeFormView    fv   = {};
            if (f->count == 1u &&
                summa_scheme_qq_match_tag(f->env, &elem, SUMMA_SYNTAX_UNQUOTE_SPLICING, SIZE_MAX, &fv)) {
                if (fv.length < 2) {
                    summa_scheme_form_view_dispose(&fv);
                    return summa_make_error("unquote-splicing - expects expression");
                }
                summa_list_init_with_capacity(&f->list2, fv.length - 1u);
                for (size_t i = 1; i < fv.length; i++) {
                    SummaSchemeValue cp = {};
                    summa_scheme_value_copy(&cp, fv.ptrs[i]);
                    summa_list_push(&f->list2, &cp);
                }
                summa_scheme_form_view_dispose(&fv);
                f->substate            = 1u;
                f->b                   = summa_make_scheme_integer(1);
                SummaSchemeValue first = {};
                summa_scheme_value_copy(&first, &f->list2.value[0]);
                summa_scheme_value_free(io_expr);
                *io_expr                        = first;
                const SummaSchemeEnvironment ne = summa_scheme_environment_acquire(f->env);
                summa_scheme_environment_release(*io_env);
                *io_env  = ne;
                *io_eval = true;
                return summa_success();
            }
            if (f->count == 1u && summa_scheme_qq_match_tag(f->env, &elem, SUMMA_SYNTAX_UNQUOTE, SIZE_MAX, &fv) &&
                fv.length != 2u) {
                if (fv.length == 1u) {
                    summa_scheme_form_view_dispose(&fv);
                    continue;
                }
                summa_list_init_with_capacity(&f->list2, fv.length - 1u);
                for (size_t i = 1; i < fv.length; i++) {
                    SummaSchemeValue cp = {};
                    summa_scheme_value_copy(&cp, fv.ptrs[i]);
                    summa_list_push(&f->list2, &cp);
                }
                summa_scheme_form_view_dispose(&fv);
                f->substate            = 2u;
                f->b                   = summa_make_scheme_integer(1);
                SummaSchemeValue first = {};
                summa_scheme_value_copy(&first, &f->list2.value[0]);
                summa_scheme_value_free(io_expr);
                *io_expr                        = first;
                const SummaSchemeEnvironment ne = summa_scheme_environment_acquire(f->env);
                summa_scheme_environment_release(*io_env);
                *io_env  = ne;
                *io_eval = true;
                return summa_success();
            }
            f->substate                = 0;
            const SummaSchemeError err = summa_scheme_qq_start(
                f->env, &elem, f->count, io_k, winds, params, handlers, io_env, io_expr, io_val, io_eval);
            if (err.had) {
                return err;
            }
            if (!*io_eval) {
                SummaSchemeValue pushed = {};
                summa_scheme_value_copy(&pushed, io_val);
                summa_list_push(&f->list0, &pushed);
                f = summa_scheme_cont_frame_cow(io_k);
                continue;
            }
            return summa_success();
        }

        /* List quasiquote: `f->a` holds current cursor */
        if (f->a.type != SummaSchemePairType || !f->a.value.pair) {
            SummaSchemeValue tail = {};
            if (f->a.type == SummaSchemeVectorType) {
                f->substate                  = 3u;
                const SummaSchemeValue vec_t = f->a;
                const SummaSchemeError err   = summa_scheme_qq_start(
                    f->env, &vec_t, f->count, io_k, winds, params, handlers, io_env, io_expr, io_val, io_eval);
                if (err.had || *io_eval) {
                    return err;
                }
                f       = summa_scheme_cont_frame_cow(io_k);
                tail    = *io_val;
                *io_val = summa_make_scheme_unspecified();
            } else {
                summa_scheme_strip_syntax(&f->a, &tail);
            }
            SummaSchemeValue acc = tail;
            for (size_t i = f->list0.length; i > 0; i--) {
                SummaSchemeValue el = {};
                summa_scheme_value_copy(&el, &f->list0.value[i - 1u]);
                acc = summa_scheme_pair_make(el, acc);
            }
            const SummaSchemeContFrame next = summa_scheme_rc_retain(f->next);
            summa_scheme_rc_release(*io_k);
            *io_k = next;
            summa_scheme_value_free(io_val);
            *io_val  = acc;
            *io_eval = false;
            return summa_success();
        }

        /* Dotted-tail `(a . ,expr)` or `(a . (unquote expr))` at qq_depth == 1 */
        SummaSchemeFormView tail_uq = {};
        if (f->count == 1u && summa_scheme_qq_match_tag(f->env, &f->a, SUMMA_SYNTAX_UNQUOTE, 1u, &tail_uq)) {
            f->substate          = 3u;
            SummaSchemeValue arg = {};
            summa_scheme_value_copy(&arg, tail_uq.ptrs[1]);
            summa_scheme_form_view_dispose(&tail_uq);
            summa_scheme_value_free(io_expr);
            *io_expr                        = arg;
            const SummaSchemeEnvironment ne = summa_scheme_environment_acquire(f->env);
            summa_scheme_environment_release(*io_env);
            *io_env  = ne;
            *io_eval = true;
            return summa_success();
        }

        const SummaSchemePair pair = f->a.value.pair;
        SummaSchemeValue      elem = {};
        summa_scheme_value_copy(&elem, &pair->car);
        SummaSchemeValue next_cur = {};
        summa_scheme_value_copy(&next_cur, &pair->cdr);
        summa_scheme_value_free(&f->a);
        f->a = next_cur;

        SummaSchemeFormView sp = {};
        if (f->count == 1u && summa_scheme_qq_match_tag(f->env, &elem, SUMMA_SYNTAX_UNQUOTE_SPLICING, SIZE_MAX, &sp)) {
            if (sp.length < 2) {
                summa_scheme_form_view_dispose(&sp);
                summa_scheme_value_free(&elem);
                return summa_make_error("unquote-splicing - expects expression");
            }
            summa_list_init_with_capacity(&f->list2, sp.length - 1u);
            for (size_t i = 1; i < sp.length; i++) {
                SummaSchemeValue cp = {};
                summa_scheme_value_copy(&cp, sp.ptrs[i]);
                summa_list_push(&f->list2, &cp);
            }
            summa_scheme_form_view_dispose(&sp);
            summa_scheme_value_free(&elem);
            f->substate            = 1u;
            f->b                   = summa_make_scheme_integer(1);
            SummaSchemeValue first = {};
            summa_scheme_value_copy(&first, &f->list2.value[0]);
            summa_scheme_value_free(io_expr);
            *io_expr                        = first;
            const SummaSchemeEnvironment ne = summa_scheme_environment_acquire(f->env);
            summa_scheme_environment_release(*io_env);
            *io_env  = ne;
            *io_eval = true;
            return summa_success();
        }
        if (f->count == 1u && summa_scheme_qq_match_tag(f->env, &elem, SUMMA_SYNTAX_UNQUOTE, SIZE_MAX, &sp) &&
            sp.length != 2u) {
            if (sp.length == 1u) {
                summa_scheme_form_view_dispose(&sp);
                summa_scheme_value_free(&elem);
                continue;
            }
            summa_list_init_with_capacity(&f->list2, sp.length - 1u);
            for (size_t i = 1; i < sp.length; i++) {
                SummaSchemeValue cp = {};
                summa_scheme_value_copy(&cp, sp.ptrs[i]);
                summa_list_push(&f->list2, &cp);
            }
            summa_scheme_form_view_dispose(&sp);
            summa_scheme_value_free(&elem);
            f->substate            = 2u;
            f->b                   = summa_make_scheme_integer(1);
            SummaSchemeValue first = {};
            summa_scheme_value_copy(&first, &f->list2.value[0]);
            summa_scheme_value_free(io_expr);
            *io_expr                        = first;
            const SummaSchemeEnvironment ne = summa_scheme_environment_acquire(f->env);
            summa_scheme_environment_release(*io_env);
            *io_env  = ne;
            *io_eval = true;
            return summa_success();
        }

        f->substate                = 0;
        const SummaSchemeError err = summa_scheme_qq_start(
            f->env, &elem, f->count, io_k, winds, params, handlers, io_env, io_expr, io_val, io_eval);
        summa_scheme_value_free(&elem);
        if (err.had) {
            return err;
        }
        if (!*io_eval) {
            SummaSchemeValue pushed = {};
            summa_scheme_value_copy(&pushed, io_val);
            summa_list_push(&f->list0, &pushed);
            f = summa_scheme_cont_frame_cow(io_k);
            continue;
        }
        return summa_success();
    }
}

static SummaSchemeError summa_scheme_qq_start(const SummaSchemeEnvironment env,
                                              const SummaSchemeValue*      tmpl,
                                              size_t                       qq_depth,
                                              SummaSchemeContFrame*        io_k,
                                              SummaSchemeWindNode          winds,
                                              SummaSchemeParamFrame        params,
                                              SummaSchemeHandlerNode       handlers,
                                              SummaSchemeEnvironment*      io_env,
                                              SummaSchemeValue*            io_expr,
                                              SummaSchemeValue*            io_val,
                                              bool*                        io_eval) {
    if (tmpl->type != SummaSchemePairType && tmpl->type != SummaSchemeVectorType) {
        summa_scheme_value_free(io_val);
        if (tmpl->type == SummaSchemeSynIdType) {
            *io_val = summa_make_scheme_symbol_name(summa_scheme_id_sym(tmpl));
        } else {
            summa_scheme_value_copy(io_val, tmpl);
        }
        *io_eval = false;
        return summa_success();
    }

    if (*io_k && (*io_k)->depth + SUMMA_SCHEME_DEPTH >= SUMMA_SCHEME_MAX_DEPTH) {
        return summa_make_error(
            "summa_scheme_evaluate - recursion limit exceeded (non-tail recursion needs a C frame per level)");
    }

    SummaSchemeFormView fv = {};
    if (tmpl->type == SummaSchemePairType) {
        if (!tmpl->value.pair) {
            summa_scheme_value_free(io_val);
            *io_val  = summa_make_scheme_null();
            *io_eval = false;
            return summa_success();
        }
        if (summa_scheme_qq_match_tag(env, tmpl, SUMMA_SYNTAX_UNQUOTE, 1u, &fv)) {
            if (qq_depth == 1u) {
                SummaSchemeValue arg = {};
                summa_scheme_value_copy(&arg, fv.ptrs[1]);
                summa_scheme_form_view_dispose(&fv);
                summa_scheme_value_free(io_expr);
                *io_expr                        = arg;
                const SummaSchemeEnvironment ne = summa_scheme_environment_acquire(env);
                summa_scheme_environment_release(*io_env);
                *io_env  = ne;
                *io_eval = true;
                return summa_success();
            }
            const SummaSchemeContFrame wf =
                summa_scheme_cont_frame_make(SUMMA_CONT_QQ, *io_k, env, winds, params, handlers);
            wf->substate = 4u;
            summa_scheme_value_copy(&wf->a, fv.ptrs[0]);
            SummaSchemeValue sub = {};
            summa_scheme_value_copy(&sub, fv.ptrs[1]);
            summa_scheme_form_view_dispose(&fv);
            summa_scheme_rc_release(*io_k);
            *io_k                      = wf;
            const SummaSchemeError err = summa_scheme_qq_start(
                env, &sub, qq_depth - 1u, io_k, winds, params, handlers, io_env, io_expr, io_val, io_eval);
            summa_scheme_value_free(&sub);
            if (!err.had && !*io_eval && *io_k == wf) {
                const SummaSchemeValue tag   = summa_make_scheme_symbol_name(summa_scheme_id_sym(&wf->a));
                const SummaSchemeValue inner = *io_val;
                summa_scheme_value_free(&wf->a);
                wf->a                           = summa_make_scheme_unspecified();
                const SummaSchemeContFrame next = summa_scheme_rc_retain(wf->next);
                summa_scheme_rc_release(*io_k);
                *io_k   = next;
                *io_val = summa_scheme_pair_make(tag, summa_scheme_pair_make(inner, summa_make_scheme_null()));
            }
            return err;
        }
        if (summa_scheme_qq_match_tag(env, tmpl, SUMMA_SYNTAX_QUASIQUOTE, 1u, &fv)) {
            const SummaSchemeContFrame wf =
                summa_scheme_cont_frame_make(SUMMA_CONT_QQ, *io_k, env, winds, params, handlers);
            wf->substate = 4u;
            summa_scheme_value_copy(&wf->a, fv.ptrs[0]);
            SummaSchemeValue sub = {};
            summa_scheme_value_copy(&sub, fv.ptrs[1]);
            summa_scheme_form_view_dispose(&fv);
            summa_scheme_rc_release(*io_k);
            *io_k                      = wf;
            const SummaSchemeError err = summa_scheme_qq_start(
                env, &sub, qq_depth + 1u, io_k, winds, params, handlers, io_env, io_expr, io_val, io_eval);
            summa_scheme_value_free(&sub);
            if (!err.had && !*io_eval && *io_k == wf) {
                const SummaSchemeValue tag   = summa_make_scheme_symbol_name(summa_scheme_id_sym(&wf->a));
                const SummaSchemeValue inner = *io_val;
                summa_scheme_value_free(&wf->a);
                wf->a                           = summa_make_scheme_unspecified();
                const SummaSchemeContFrame next = summa_scheme_rc_retain(wf->next);
                summa_scheme_rc_release(*io_k);
                *io_k   = next;
                *io_val = summa_scheme_pair_make(tag, summa_scheme_pair_make(inner, summa_make_scheme_null()));
            }
            return err;
        }
        if (qq_depth > 1u && summa_scheme_qq_match_tag(env, tmpl, SUMMA_SYNTAX_UNQUOTE_SPLICING, SIZE_MAX, &fv)) {
            /* Nested `,@` inside outer `` `: decrease depth on args and wrap */
            const SummaSchemeContFrame wf =
                summa_scheme_cont_frame_make(SUMMA_CONT_QQ, *io_k, env, winds, params, handlers);
            wf->substate = 4u;
            summa_scheme_value_copy(&wf->a, fv.ptrs[0]);
            summa_scheme_form_view_dispose(&fv);
            summa_scheme_rc_release(*io_k);
            *io_k                   = wf;
            SummaSchemeValue cdr_cp = {};
            summa_scheme_value_copy(&cdr_cp, &tmpl->value.pair->cdr);
            const SummaSchemeError err = summa_scheme_qq_start(
                env, &cdr_cp, qq_depth - 1u, io_k, winds, params, handlers, io_env, io_expr, io_val, io_eval);
            summa_scheme_value_free(&cdr_cp);
            if (!err.had && !*io_eval && *io_k == wf) {
                const SummaSchemeValue tag   = summa_make_scheme_symbol_name(summa_scheme_id_sym(&wf->a));
                const SummaSchemeValue inner = *io_val;
                summa_scheme_value_free(&wf->a);
                wf->a                           = summa_make_scheme_unspecified();
                const SummaSchemeContFrame next = summa_scheme_rc_retain(wf->next);
                summa_scheme_rc_release(*io_k);
                *io_k   = next;
                *io_val = summa_scheme_pair_make(tag, inner);
            }
            return err;
        }

        /* Validate non-circular spine before iterating */
        const SummaSchemeValue* slow = tmpl;
        const SummaSchemeValue* fast = tmpl;
        bool                    adv  = false;
        while (fast->type == SummaSchemePairType && fast->value.pair) {
            fast = &fast->value.pair->cdr;
            if (fast->type == SummaSchemePairType && fast->value.pair) {
                fast = &fast->value.pair->cdr;
                slow = &slow->value.pair->cdr;
                if (fast->type == SummaSchemePairType && fast->value.pair == slow->value.pair) {
                    return summa_make_error("quasiquote - circular template");
                }
            }
            adv = !adv;
        }

        const SummaSchemeContFrame f =
            summa_scheme_cont_frame_make(SUMMA_CONT_QQ, *io_k, env, winds, params, handlers);
        f->flag  = false;
        f->count = qq_depth;
        summa_scheme_value_copy(&f->a, tmpl);
        summa_scheme_rc_release(*io_k);
        *io_k = f;
        return summa_scheme_qq_advance_container(io_k, winds, params, handlers, io_env, io_expr, io_val, io_eval);
    }

    /* Vector template */
    const SummaList            v = tmpl->value.vector.value;
    const SummaSchemeContFrame f = summa_scheme_cont_frame_make(SUMMA_CONT_QQ, *io_k, env, winds, params, handlers);
    f->flag                      = true;
    f->count                     = qq_depth;
    summa_list_init_with_capacity(&f->list1, v ? v->length : 0);
    for (size_t i = 0; v && i < v->length; i++) {
        SummaSchemeValue cp = {};
        summa_scheme_value_copy(&cp, &v->value[i]);
        summa_list_push(&f->list1, &cp);
    }
    summa_scheme_rc_release(*io_k);
    *io_k = f;
    return summa_scheme_qq_advance_container(io_k, winds, params, handlers, io_env, io_expr, io_val, io_eval);
}

/* ── Higher-order CEK starters (map / search / promise / guard) ────────── */

typedef enum {
    SUMMA_MAP_LIST = 0,
    SUMMA_MAP_FOR_EACH,
    SUMMA_MAP_VEC,
    SUMMA_MAP_VEC_FOR_EACH,
    SUMMA_MAP_STR,
    SUMMA_MAP_STR_FOR_EACH,
} SummaSchemeMapMode;

static SummaSchemeError summa_scheme_cek_start_map(const char*                  name,
                                                   SummaSchemeMapMode           mode,
                                                   const SummaSchemeEnvironment env,
                                                   const SummaList              args,
                                                   SummaSchemeContFrame*        io_k,
                                                   SummaSchemeWindNode          winds,
                                                   SummaSchemeParamFrame        params,
                                                   SummaSchemeHandlerNode       handlers,
                                                   SummaSchemeValue*            io_proc_out,
                                                   SummaList                    out_call_args,
                                                   SummaSchemeValue*            io_val,
                                                   bool*                        io_ready_result) {
    SummaSchemeError err = summa_scheme_require_min_arity(name, args, 2);
    if (err.had) {
        return err;
    }
    if (!summa_scheme_is_callable(&args->value[0])) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - argument 1 must be procedure", name);
        return summa_make_error(ERROR_MESSAGE);
    }

    const size_t nseqs    = args->length - 1u;
    size_t       min_len  = SIZE_MAX;
    bool         all_circ = true;
    SummaList_t  seq_vecs = {};
    summa_list_init_with_capacity(&seq_vecs, nseqs);

    for (size_t s = 0; s < nseqs; s++) {
        const SummaSchemeValue* seq = &args->value[1u + s];
        if (mode == SUMMA_MAP_VEC || mode == SUMMA_MAP_VEC_FOR_EACH) {
            err = summa_scheme_require_type(name, args, 1u + s, SummaSchemeVectorType);
            if (err.had) {
                break;
            }
            all_circ       = false;
            const size_t l = seq->value.vector.value ? seq->value.vector.value->length : 0;
            if (l < min_len) {
                min_len = l;
            }
            SummaSchemeValue cp = {};
            summa_scheme_value_copy(&cp, seq);
            summa_list_push(&seq_vecs, &cp);
        } else if (mode == SUMMA_MAP_STR || mode == SUMMA_MAP_STR_FOR_EACH) {
            err = summa_scheme_require_type(name, args, 1u + s, SummaSchemeStringType);
            if (err.had) {
                break;
            }
            all_circ             = false;
            const SummaString st = seq->value.string.value;
            const size_t      cl = summa_scheme_utf8_len(st->value, st->length);
            if (cl < min_len) {
                min_len = cl;
            }
            const SummaList vec = summa_scheme_list_make_with_capacity(cl);
            size_t          off = 0;
            while (off < st->length) {
                uint32_t     cp   = 0;
                const size_t step = summa_scheme_utf8_decode_one(st->value + off, st->length - off, &cp);
                if (step == 0u) {
                    break;
                }
                SummaSchemeValue ch = summa_make_scheme_character(cp);
                summa_list_push(vec, &ch);
                off += step;
            }
            SummaSchemeValue vv = summa_make_scheme_vector(vec);
            summa_list_push(&seq_vecs, &vv);
        } else {
            const SummaSchemeValue* slow = seq;
            const SummaSchemeValue* fast = seq;
            const SummaSchemeValue* cur  = seq;
            bool                    adv  = false;
            size_t                  len  = 0;
            bool                    circ = false;
            while (cur->type == SummaSchemePairType && cur->value.pair) {
                len++;
                cur = &cur->value.pair->cdr;
                if (fast->type == SummaSchemePairType && fast->value.pair) {
                    fast = &fast->value.pair->cdr;
                }
                if (adv) {
                    if (slow->type == SummaSchemePairType && slow->value.pair) {
                        slow = &slow->value.pair->cdr;
                    }
                    if (fast->type == SummaSchemePairType && slow->type == SummaSchemePairType &&
                        fast->value.pair == slow->value.pair) {
                        circ = true;
                        break;
                    }
                }
                adv = !adv;
            }
            if (!circ && cur->type != SummaSchemeNullType) {
                snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - argument %zu must be a proper list", name, s + 2u);
                err = summa_make_error(ERROR_MESSAGE);
                break;
            }
            if (!circ) {
                all_circ = false;
                if (len < min_len) {
                    min_len = len;
                }
            } else if (len < min_len) {
                /* Wait: R7RS allows circular lists as long as one list ends! */
            }
            /* Extract placeholder; trim after min_len known */
            SummaSchemeValue sv = {};
            summa_scheme_value_copy(&sv, seq);
            summa_list_push(&seq_vecs, &sv);
        }
    }

    if (!err.had && all_circ) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - circular list", name);
        err = summa_make_error(ERROR_MESSAGE);
    }
    if (err.had) {
        summa_scheme_free_values(seq_vecs.value, seq_vecs.length);
        summa_list_dispose(&seq_vecs);
        return err;
    }

    if (min_len == 0) {
        summa_scheme_free_values(seq_vecs.value, seq_vecs.length);
        summa_list_dispose(&seq_vecs);
        *io_ready_result = true;
        if (mode == SUMMA_MAP_LIST) {
            *io_val = summa_make_scheme_null();
        } else if (mode == SUMMA_MAP_VEC) {
            *io_val = summa_make_scheme_vector(summa_scheme_list_make_empty());
        } else if (mode == SUMMA_MAP_STR) {
            *io_val = summa_make_scheme_string("");
        } else {
            *io_val = summa_scheme_unspecified();
        }
        return summa_success();
    }

    /* Convert any list values into exact min_len vectors for fast O(1) indexing */
    if (mode == SUMMA_MAP_LIST || mode == SUMMA_MAP_FOR_EACH) {
        for (size_t s = 0; s < nseqs; s++) {
            const SummaList         vec = summa_scheme_list_make_with_capacity(min_len);
            const SummaSchemeValue* c   = &seq_vecs.value[s];
            for (size_t i = 0; i < min_len; i++) {
                SummaSchemeValue cp = {};
                summa_scheme_value_copy(&cp, &c->value.pair->car);
                summa_list_push(vec, &cp);
                c = &c->value.pair->cdr;
            }
            summa_scheme_value_free(&seq_vecs.value[s]);
            seq_vecs.value[s] = summa_make_scheme_vector(vec);
        }
    }

    const SummaSchemeContFrame f = summa_scheme_cont_frame_make(SUMMA_CONT_MAP, *io_k, env, winds, params, handlers);
    f->substate                  = (uint32_t)mode;
    f->idx                       = 0;
    f->count                     = min_len;
    summa_scheme_value_copy(&f->a, &args->value[0]);
    f->list0 = seq_vecs;
    summa_scheme_rc_release(*io_k);
    *io_k = f;

    *io_ready_result = false;
    summa_scheme_value_copy(io_proc_out, &f->a);
    summa_list_init_with_capacity(out_call_args, nseqs);
    for (size_t s = 0; s < nseqs; s++) {
        SummaSchemeValue el = {};
        summa_scheme_value_copy(&el, &f->list0.value[s].value.vector.value->value[0]);
        summa_list_push(out_call_args, &el);
    }
    return summa_success();
}

static SummaSchemeError summa_scheme_cek_eval_intrinsic(SummaSchemeCekIntrinsic      intr,
                                                        const SummaSchemeEnvironment env,
                                                        const SummaList              args,
                                                        SummaSchemeContFrame*        io_k,
                                                        SummaSchemeWindNode*         io_winds,
                                                        SummaSchemeParamFrame*       io_params,
                                                        SummaSchemeHandlerNode*      io_handlers,
                                                        SummaSchemeEnvironment*      io_env,
                                                        SummaSchemeValue*            io_expr,
                                                        SummaSchemeValue*            io_val,
                                                        bool*                        io_eval,
                                                        SummaSchemeValue*            out_tail_proc,
                                                        SummaList                    out_tail_args,
                                                        bool*                        out_tail_apply,
                                                        bool*                        out_enter_k_switch,
                                                        SummaSchemeContinuation*     out_switch_target,
                                                        SummaSchemeValue*            out_switch_val,
                                                        bool*                        out_raise_exc,
                                                        bool*                        out_raise_noncont) {
    *out_tail_apply     = false;
    *out_enter_k_switch = false;
    *out_raise_exc      = false;

    switch (intr) {
    case SUMMA_CEK_INTR_CALL_CC:
    case SUMMA_CEK_INTR_CALL_WITH_CC: {
        const char*            nm  = SUMMA_SCHEME_CEK_INTRINSIC_NAMES[intr];
        const SummaSchemeError err = summa_scheme_require_arity(nm, args, 1);
        if (err.had) {
            return err;
        }
        if (!summa_scheme_is_callable(&args->value[0])) {
            snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - argument 1 must be procedure", nm);
            return summa_make_error(ERROR_MESSAGE);
        }
        const SummaSchemeContinuation c  = summa_scheme_cont_make(*io_k, *io_winds, *io_params, *io_handlers);
        const SummaSchemeValue        cv = {.type = SummaSchemeContinuationType, .value.continuation = c};
        summa_scheme_value_copy(out_tail_proc, &args->value[0]);
        summa_list_init_with_capacity(out_tail_args, 1);
        summa_list_push(out_tail_args, (SummaSchemeValue*)&cv);
        *out_tail_apply = true;
        return summa_success();
    }
    case SUMMA_CEK_INTR_DYNAMIC_WIND: {
        const SummaSchemeError err = summa_scheme_require_arity("dynamic-wind", args, 3);
        if (err.had) {
            return err;
        }
        for (size_t i = 0; i < 3; i++) {
            if (!summa_scheme_is_callable(&args->value[i])) {
                snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "dynamic-wind - argument %zu must be procedure", i + 1u);
                return summa_make_error(ERROR_MESSAGE);
            }
        }
        const SummaSchemeContFrame f =
            summa_scheme_cont_frame_make(SUMMA_CONT_DW_BEFORE, *io_k, env, *io_winds, *io_params, *io_handlers);
        summa_scheme_value_copy(&f->a, &args->value[1]); /* thunk */
        summa_scheme_value_copy(&f->b, &args->value[2]); /* after */
        summa_list_init_with_capacity(&f->list0, 1);
        SummaSchemeValue bef = {};
        summa_scheme_value_copy(&bef, &args->value[0]);
        summa_list_push(&f->list0, &bef);
        summa_scheme_rc_release(*io_k);
        *io_k = f;

        summa_scheme_value_copy(out_tail_proc, &args->value[0]);
        summa_list_init_with_capacity(out_tail_args, 0);
        *out_tail_apply = true;
        return summa_success();
    }
    case SUMMA_CEK_INTR_CALL_WITH_VALUES: {
        const SummaSchemeError err = summa_scheme_require_arity("call-with-values", args, 2);
        if (err.had) {
            return err;
        }
        for (size_t i = 0; i < 2; i++) {
            if (!summa_scheme_is_callable(&args->value[i])) {
                snprintf(
                    ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "call-with-values - argument %zu must be procedure", i + 1u);
                return summa_make_error(ERROR_MESSAGE);
            }
        }
        const SummaSchemeContFrame f =
            summa_scheme_cont_frame_make(SUMMA_CONT_CWV, *io_k, env, *io_winds, *io_params, *io_handlers);
        summa_scheme_value_copy(&f->a, &args->value[1]);
        summa_scheme_rc_release(*io_k);
        *io_k = f;

        summa_scheme_value_copy(out_tail_proc, &args->value[0]);
        summa_list_init_with_capacity(out_tail_args, 0);
        *out_tail_apply = true;
        return summa_success();
    }
    case SUMMA_CEK_INTR_APPLY: {
        SummaSchemeError err = summa_scheme_require_min_arity("apply", args, 2);
        if (err.had) {
            return err;
        }
        if (!summa_scheme_is_callable(&args->value[0])) {
            return summa_make_error("apply - argument 1 must be procedure");
        }
        size_t tail_len = 0;
        err             = summa_scheme_proper_list_check(&args->value[args->length - 1u],
                                                         "apply - circular argument list",
                                                         "apply - last argument must be a proper list",
                                                         &tail_len);
        if (err.had) {
            return err;
        }
        const size_t prefix = args->length - 2u;
        summa_list_init_with_capacity(out_tail_args, prefix + tail_len);
        for (size_t i = 0; i < prefix; i++) {
            SummaSchemeValue cp = {};
            summa_scheme_value_copy(&cp, &args->value[1u + i]);
            summa_list_push(out_tail_args, &cp);
        }
        const SummaSchemeValue* cur = &args->value[args->length - 1u];
        while (cur->type == SummaSchemePairType && cur->value.pair) {
            SummaSchemeValue cp = {};
            summa_scheme_value_copy(&cp, &cur->value.pair->car);
            summa_list_push(out_tail_args, &cp);
            cur = &cur->value.pair->cdr;
        }
        summa_scheme_value_copy(out_tail_proc, &args->value[0]);
        *out_tail_apply = true;
        return summa_success();
    }
    case SUMMA_CEK_INTR_MAP:
    case SUMMA_CEK_INTR_FOR_EACH:
    case SUMMA_CEK_INTR_VECTOR_MAP:
    case SUMMA_CEK_INTR_VECTOR_FOR_EACH:
    case SUMMA_CEK_INTR_STRING_MAP:
    case SUMMA_CEK_INTR_STRING_FOR_EACH: {
        const SummaSchemeMapMode mode = (SummaSchemeMapMode)(intr - SUMMA_CEK_INTR_MAP);
        bool                     done = false;
        SummaSchemeValue         rval = {};
        const SummaSchemeError   err  = summa_scheme_cek_start_map(SUMMA_SCHEME_CEK_INTRINSIC_NAMES[intr],
                                                                   mode,
                                                                   env,
                                                                   args,
                                                                   io_k,
                                                                   *io_winds,
                                                                   *io_params,
                                                                   *io_handlers,
                                                                   out_tail_proc,
                                                                   out_tail_args,
                                                                   &rval,
                                                                   &done);
        if (err.had) {
            return err;
        }
        if (done) {
            summa_scheme_value_free(io_val);
            *io_val  = rval;
            *io_eval = false;
        } else {
            *out_tail_apply = true;
        }
        return summa_success();
    }
    case SUMMA_CEK_INTR_MEMBER:
    case SUMMA_CEK_INTR_ASSOC: {
        const bool is_assoc = (intr == SUMMA_CEK_INTR_ASSOC);
        if (args->length != 3u) {
            SummaSchemeValue       res = {};
            const SummaSchemeError err =
                is_assoc ? summa_scheme_builtin_assoc(env, args, &res) : summa_scheme_builtin_member(env, args, &res);
            if (err.had) {
                return err;
            }
            summa_scheme_value_free(io_val);
            *io_val  = res;
            *io_eval = false;
            return summa_success();
        }
        const char* nm = is_assoc ? "assoc" : "member";
        if (!summa_scheme_is_callable(&args->value[2])) {
            snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - compare argument must be a procedure", nm);
            return summa_make_error(ERROR_MESSAGE);
        }
        size_t                 llen = 0;
        const SummaSchemeError lerr = summa_scheme_proper_list_check(&args->value[1],
                                                                     "circular list",
                                                                     is_assoc ? "assoc - expected proper alist"
                                                                              : "member - expected proper list",
                                                                     &llen);
        if (lerr.had) {
            return lerr;
        }
        if (llen == 0) {
            summa_scheme_value_free(io_val);
            *io_val  = summa_make_scheme_boolean(false);
            *io_eval = false;
            return summa_success();
        }
        const SummaSchemePair p0 = args->value[1].value.pair;
        if (is_assoc && (p0->car.type != SummaSchemePairType || !p0->car.value.pair)) {
            return summa_make_error("assoc - alist element must be a pair");
        }
        const SummaSchemeContFrame f =
            summa_scheme_cont_frame_make(SUMMA_CONT_SEARCH, *io_k, env, *io_winds, *io_params, *io_handlers);
        f->flag = is_assoc;
        summa_scheme_value_copy(&f->a, &args->value[2]); /* compare proc */
        summa_scheme_value_copy(&f->b, &args->value[0]); /* key */
        summa_list_init_with_capacity(&f->list0, 1);
        SummaSchemeValue cur = {};
        summa_scheme_value_copy(&cur, &args->value[1]);
        summa_list_push(&f->list0, &cur);
        summa_scheme_rc_release(*io_k);
        *io_k = f;

        summa_scheme_value_copy(out_tail_proc, &args->value[2]);
        summa_list_init_with_capacity(out_tail_args, 2);
        SummaSchemeValue kcp = {}, ccp = {};
        summa_scheme_value_copy(&kcp, &args->value[0]);
        summa_scheme_value_copy(&ccp, is_assoc ? &p0->car.value.pair->car : &p0->car);
        summa_list_push(out_tail_args, &kcp);
        summa_list_push(out_tail_args, &ccp);
        *out_tail_apply = true;
        return summa_success();
    }
    case SUMMA_CEK_INTR_FORCE: {
        const SummaSchemeError err = summa_scheme_require_arity("force", args, 1);
        if (err.had) {
            return err;
        }
        if (args->value[0].type != SummaSchemePromiseType) {
            summa_scheme_value_free(io_val);
            summa_scheme_value_copy(io_val, &args->value[0]);
            *io_eval = false;
            return summa_success();
        }
        SummaSchemePromise p = summa_scheme_promise_deref(args->value[0].value.promise);
        if (p->done) {
            summa_scheme_value_free(io_val);
            summa_scheme_value_copy(io_val, &p->content);
            *io_eval = false;
            return summa_success();
        }
        const SummaSchemeContFrame f =
            summa_scheme_cont_frame_make(SUMMA_CONT_PROMISE_STEP, *io_k, env, *io_winds, *io_params, *io_handlers);
        f->flag = p->is_delay_force;
        f->a    = (SummaSchemeValue){.type = SummaSchemePromiseType, .value.promise = summa_scheme_rc_retain(p)};
        summa_scheme_rc_release(*io_k);
        *io_k = f;

        summa_scheme_value_copy(out_tail_proc, &p->content);
        summa_list_init_with_capacity(out_tail_args, 0);
        *out_tail_apply = true;
        return summa_success();
    }
    case SUMMA_CEK_INTR_MAKE_PARAMETER: {
        if (args->length < 1 || args->length > 2) {
            snprintf(ERROR_MESSAGE,
                     ERROR_MESSAGE_LENGTH,
                     "make-parameter - expects 1 or 2 argument(s), got %zu",
                     args->length);
            return summa_make_error(ERROR_MESSAGE);
        }
        if (args->length == 1) {
            SummaSchemeValue init_cp = {};
            summa_scheme_value_copy(&init_cp, &args->value[0]);
            const SummaSchemeParameter pm =
                summa_scheme_parameter_make(init_cp, false, summa_make_scheme_unspecified());
            summa_scheme_value_free(io_val);
            *io_val  = (SummaSchemeValue){.type = SummaSchemeParameterType, .value.parameter = pm};
            *io_eval = false;
            return summa_success();
        }
        if (!summa_scheme_is_callable(&args->value[1])) {
            return summa_make_error("make-parameter - converter must be procedure");
        }
        const SummaSchemeContFrame f =
            summa_scheme_cont_frame_make(SUMMA_CONT_MAKE_PARAM, *io_k, env, *io_winds, *io_params, *io_handlers);
        summa_scheme_value_copy(&f->a, &args->value[1]);
        summa_scheme_rc_release(*io_k);
        *io_k = f;

        summa_scheme_value_copy(out_tail_proc, &args->value[1]);
        summa_list_init_with_capacity(out_tail_args, 1);
        SummaSchemeValue icp = {};
        summa_scheme_value_copy(&icp, &args->value[0]);
        summa_list_push(out_tail_args, &icp);
        *out_tail_apply = true;
        return summa_success();
    }
    case SUMMA_CEK_INTR_WITH_EXCEPTION_HANDLER: {
        const SummaSchemeError err = summa_scheme_require_arity("with-exception-handler", args, 2);
        if (err.had) {
            return err;
        }
        for (size_t i = 0; i < 2; i++) {
            if (!summa_scheme_is_callable(&args->value[i])) {
                snprintf(ERROR_MESSAGE,
                         ERROR_MESSAGE_LENGTH,
                         "with-exception-handler - argument %zu must be procedure",
                         i + 1u);
                return summa_make_error(ERROR_MESSAGE);
            }
        }
        const SummaSchemeContFrame rf =
            summa_scheme_cont_frame_make(SUMMA_CONT_RESTORE_HANDLERS, *io_k, env, *io_winds, *io_params, *io_handlers);
        summa_scheme_rc_release(*io_k);
        *io_k = rf;

        SummaSchemeValue hcp = {};
        summa_scheme_value_copy(&hcp, &args->value[0]);
        const SummaSchemeHandlerNode nh = summa_scheme_handler_push(*io_handlers, hcp);
        summa_scheme_rc_release(*io_handlers);
        *io_handlers = nh;

        summa_scheme_value_copy(out_tail_proc, &args->value[1]);
        summa_list_init_with_capacity(out_tail_args, 0);
        *out_tail_apply = true;
        return summa_success();
    }
    case SUMMA_CEK_INTR_RAISE:
    case SUMMA_CEK_INTR_RAISE_CONTINUABLE: {
        const char*            nm  = SUMMA_SCHEME_CEK_INTRINSIC_NAMES[intr];
        const SummaSchemeError err = summa_scheme_require_arity(nm, args, 1);
        if (err.had) {
            return err;
        }
        summa_scheme_value_free(io_val);
        summa_scheme_value_copy(io_val, &args->value[0]);
        *out_raise_exc     = true;
        *out_raise_noncont = (intr == SUMMA_CEK_INTR_RAISE);
        (void)io_expr;
        (void)io_env;
        (void)out_switch_target;
        (void)out_switch_val;
        return summa_success();
    }
    case SUMMA_CEK_INTR_ERROR: {
        SummaSchemeError err = summa_scheme_require_min_arity("error", args, 1);
        if (!err.had) {
            err = summa_scheme_require_type("error", args, 0, SummaSchemeStringType);
        }
        if (err.had) {
            return err;
        }
        SummaSchemeValue irrs = summa_make_scheme_null();
        for (size_t i = args->length; i > 1; i--) {
            SummaSchemeValue cp = {};
            summa_scheme_value_copy(&cp, &args->value[i - 1u]);
            irrs = summa_scheme_pair_make(cp, irrs);
        }
        const SummaSchemeErrorObj eo =
            summa_scheme_make_error_obj(SUMMA_ERR_GENERAL, args->value[0].value.string.value->value, irrs);
        summa_scheme_value_free(io_val);
        *io_val            = (SummaSchemeValue){.type = SummaSchemeErrorObjType, .value.error_obj = eo};
        *out_raise_exc     = true;
        *out_raise_noncont = true;
        return summa_success();
    }
    case SUMMA_CEK_INTR_CALL_WITH_PORT: {
        SummaSchemeError err = summa_scheme_require_arity("call-with-port", args, 2);
        if (!err.had) {
            err = summa_scheme_require_type("call-with-port", args, 0, SummaSchemePortType);
        }
        if (!err.had && !summa_scheme_is_callable(&args->value[1])) {
            err = summa_make_error("call-with-port - second argument must be procedure");
        }
        if (err.had) {
            return err;
        }
        if (*io_k && (*io_k)->depth + SUMMA_SCHEME_DEPTH >= SUMMA_SCHEME_MAX_DEPTH) {
            return summa_make_error("summa_scheme_evaluate - recursion limit exceeded");
        }
        const SummaSchemeContFrame cf =
            summa_scheme_cont_frame_make(SUMMA_CONT_CALL_WITH_PORT, *io_k, env, *io_winds, *io_params, *io_handlers);
        summa_scheme_value_copy(&cf->a, &args->value[0]);
        summa_scheme_rc_release(*io_k);
        *io_k = cf;
        summa_scheme_value_copy(out_tail_proc, &args->value[1]);
        summa_list_init_with_capacity(out_tail_args, 1);
        SummaSchemeValue parg = {};
        summa_scheme_value_copy(&parg, &args->value[0]);
        summa_list_push(out_tail_args, &parg);
        *out_tail_apply = true;
        return summa_success();
    }
    case SUMMA_CEK_INTR_CALL_WITH_INPUT_FILE:
    case SUMMA_CEK_INTR_CALL_WITH_OUTPUT_FILE: {
        const bool       is_in = (intr == SUMMA_CEK_INTR_CALL_WITH_INPUT_FILE);
        const char*      nm    = is_in ? "call-with-input-file" : "call-with-output-file";
        const char*      path  = nullptr;
        SummaSchemeError err   = summa_scheme_require_arity(nm, args, 2);
        if (!err.had) {
            err = summa_scheme_require_cstr_no_nul(nm, &args->value[0], true, &path);
        }
        if (!err.had && !summa_scheme_is_callable(&args->value[1])) {
            err = summa_make_error("call-with-*-file - second argument must be procedure");
        }
        if (err.had) {
            return err;
        }
        if (*io_k && (*io_k)->depth + SUMMA_SCHEME_DEPTH >= SUMMA_SCHEME_MAX_DEPTH) {
            return summa_make_error("summa_scheme_evaluate - recursion limit exceeded");
        }
        FILE* fp = fopen(path, is_in ? "rb" : "wb");
        if (!fp) {
            snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - cannot open file: %.900s", nm, path);
            return summa_make_file_error(ERROR_MESSAGE);
        }
        const SummaSchemePort      port = summa_scheme_port_make_file(fp, is_in, !is_in, true);
        SummaSchemeValue           pval = summa_make_scheme_port(port);
        const SummaSchemeContFrame cf =
            summa_scheme_cont_frame_make(SUMMA_CONT_CALL_WITH_PORT, *io_k, env, *io_winds, *io_params, *io_handlers);
        cf->a = pval;
        summa_scheme_rc_release(*io_k);
        *io_k = cf;
        summa_scheme_value_copy(out_tail_proc, &args->value[1]);
        summa_list_init_with_capacity(out_tail_args, 1);
        SummaSchemeValue parg = {};
        summa_scheme_value_copy(&parg, &pval);
        summa_list_push(out_tail_args, &parg);
        *out_tail_apply = true;
        return summa_success();
    }
    case SUMMA_CEK_INTR_WITH_INPUT_FROM_FILE:
    case SUMMA_CEK_INTR_WITH_OUTPUT_TO_FILE: {
        const bool       is_in = (intr == SUMMA_CEK_INTR_WITH_INPUT_FROM_FILE);
        const char*      nm    = is_in ? "with-input-from-file" : "with-output-to-file";
        const char*      path  = nullptr;
        SummaSchemeError err   = summa_scheme_require_arity(nm, args, 2);
        if (!err.had) {
            err = summa_scheme_require_cstr_no_nul(nm, &args->value[0], true, &path);
        }
        if (!err.had && !summa_scheme_is_callable(&args->value[1])) {
            err = summa_make_error("with-*-file - second argument must be procedure");
        }
        if (err.had) {
            return err;
        }
        if (*io_k && (*io_k)->depth + SUMMA_SCHEME_DEPTH >= SUMMA_SCHEME_MAX_DEPTH) {
            return summa_make_error("summa_scheme_evaluate - recursion limit exceeded");
        }
        FILE* fp = fopen(path, is_in ? "rb" : "wb");
        if (!fp) {
            snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - cannot open file: %.900s", nm, path);
            return summa_make_file_error(ERROR_MESSAGE);
        }
        const SummaSchemeLibRegistry reg  = summa_scheme_env_get_registry(env);
        const SummaSchemeParameter   pm   = is_in ? reg->std_in_param : reg->std_out_param;
        const SummaSchemePort        port = summa_scheme_port_make_file(fp, is_in, !is_in, true);
        SummaSchemeValue             pval = summa_make_scheme_port(port);
        const SummaSchemeContFrame   cf =
            summa_scheme_cont_frame_make(SUMMA_CONT_CALL_WITH_PORT, *io_k, env, *io_winds, *io_params, *io_handlers);
        cf->a                      = pval;
        SummaSchemeParamCell* cell = malloc(sizeof(SummaSchemeParamCell));
        assert(cell);
        cell->param = summa_scheme_rc_retain(pm);
        summa_scheme_value_copy(&cell->value, &pval);
        const SummaSchemeParamFrame npf = summa_scheme_param_frame_push(*io_params, cell, 1u);
        const SummaSchemeContFrame  rf =
            summa_scheme_cont_frame_make(SUMMA_CONT_RESTORE_PARAMS, cf, env, *io_winds, *io_params, *io_handlers);
        summa_scheme_rc_release(cf);
        summa_scheme_rc_release(*io_k);
        *io_k = rf;
        summa_scheme_rc_release(*io_params);
        *io_params = npf;
        summa_scheme_value_copy(out_tail_proc, &args->value[1]);
        summa_list_init_with_capacity(out_tail_args, 0);
        *out_tail_apply = true;
        return summa_success();
    }
    case SUMMA_CEK_INTR_EVAL: {
        SummaSchemeError err = summa_scheme_require_arity("eval", args, 2);
        if (!err.had) {
            err = summa_scheme_require_type("eval", args, 1, SummaSchemeEnvType);
        }
        if (err.had) {
            return err;
        }
        const SummaSchemeEnvironment target_env = summa_scheme_environment_acquire(args->value[1].value.env_spec->env);
        SummaSchemeValue             expr_copy  = {};
        summa_scheme_value_copy(&expr_copy, &args->value[0]);
        summa_scheme_environment_release(*io_env);
        *io_env = target_env;
        summa_scheme_value_free(io_expr);
        *io_expr = expr_copy;
        *io_eval = true;
        return summa_success();
    }
    case SUMMA_CEK_INTR_LOAD: {
        const char*      path = nullptr;
        SummaSchemeError err  = summa_scheme_require_arity_range("load", args, 1, 2);
        if (!err.had) {
            err = summa_scheme_require_cstr_no_nul("load", &args->value[0], true, &path);
        }
        if (!err.had && args->length == 2u) {
            err = summa_scheme_require_type("load", args, 1, SummaSchemeEnvType);
        }
        if (err.had) {
            return err;
        }
        SummaSchemeEnvironment target = nullptr;
        if (args->length == 2u) {
            target = summa_scheme_environment_acquire(args->value[1].value.env_spec->env);
        } else {
            SummaSchemeEnvironment root = env;
            while (root && root->parent) {
                root = root->parent;
            }
            target = summa_scheme_environment_acquire(root);
        }
        SummaList_t forms = {};
        summa_list_init_with_capacity(&forms, 0);
        err = summa_scheme_read_file_datums(path, false, &forms);
        if (!err.had) {
            if (forms.length == 0) {
                summa_scheme_value_free(io_val);
                *io_val  = summa_scheme_unspecified();
                *io_eval = false;
            } else {
                err = summa_scheme_enter_sequence(target,
                                                  forms.value,
                                                  forms.length,
                                                  io_k,
                                                  *io_winds,
                                                  *io_params,
                                                  *io_handlers,
                                                  io_env,
                                                  io_expr,
                                                  io_eval);
            }
        }
        summa_scheme_free_values(forms.value, forms.length);
        summa_list_dispose(&forms);
        summa_scheme_environment_release(target);
        return err;
    }
    case SUMMA_CEK_INTR_EXIT:
    case SUMMA_CEK_INTR_EMERGENCY_EXIT: {
        const bool             normal = (intr == SUMMA_CEK_INTR_EXIT);
        const char*            nm     = normal ? "exit" : "emergency-exit";
        const SummaSchemeError err    = summa_scheme_require_arity_range(nm, args, 0, 1);
        if (err.had) {
            return err;
        }
        SummaSchemeValue exit_val = summa_make_scheme_boolean(true);
        if (args->length == 1u) {
            summa_scheme_value_copy(&exit_val, &args->value[0]);
        }
        int code = 0;
        if (exit_val.type == SummaSchemeBooleanType) {
            code = exit_val.value.boolean.value ? 0 : 1;
        } else if (exit_val.type == SummaSchemeIntegerType) {
            code = (int)exit_val.value.integer.value;
        }
        if (!normal || !*io_winds) {
            SUMMA_SCHEME_EXITED    = true;
            SUMMA_SCHEME_EXIT_CODE = code;
            summa_scheme_value_free(io_val);
            *io_val = exit_val;
            summa_scheme_rc_release(*io_k);
            *io_k    = nullptr;
            *io_eval = false;
            return summa_success();
        }
        const SummaSchemeContFrame ef =
            summa_scheme_cont_frame_make(SUMMA_CONT_EXIT_UNWIND, nullptr, env, nullptr, *io_params, *io_handlers);
        ef->a = exit_val;
        ef->b = summa_make_scheme_integer(code);
        summa_scheme_rc_release(*io_k);
        *io_k = ef;
        summa_scheme_value_free(io_val);
        *io_val  = summa_make_scheme_unspecified();
        *io_eval = false;
        return summa_success();
    }
    default:
        return summa_make_error("internal: unknown CEK intrinsic");
    }
}

static size_t summa_scheme_wind_lca_depth(SummaSchemeWindNode a, SummaSchemeWindNode b) {
    while (a && b && a->depth > b->depth) {
        a = a->parent;
    }
    while (a && b && b->depth > a->depth) {
        b = b->parent;
    }
    while (a != b) {
        a = a ? a->parent : nullptr;
        b = b ? b->parent : nullptr;
    }
    return a ? a->depth : 0u;
}

static SummaSchemeError summa_scheme_format_uncaught_error(const SummaSchemeValue* exc) {
    if (exc->type == SummaSchemeErrorObjType && exc->value.error_obj) {
        const char* msg = exc->value.error_obj->message ? exc->value.error_obj->message->value : "error";
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%.1000s", msg);
        return summa_make_error(ERROR_MESSAGE);
    }
    char desc[SUMMA_SCHEME_DESCRIPTION_LENGTH];
    summa_scheme_describe(exc, desc, sizeof(desc));
    snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "Unhandled exception: %.900s", desc);
    return summa_make_error(ERROR_MESSAGE);
}

static SummaSchemeError summa_scheme_eval_cek(const SummaSchemeEnvironment entry_env,
                                              const SummaSchemeValue*      entry_expr,
                                              const SummaSchemeProcedure*  entry_proc,
                                              const SummaList              entry_args,
                                              SummaSchemeValue*            out) {
    SummaSchemeContFrame   k           = nullptr;
    SummaSchemeWindNode    winds       = nullptr;
    SummaSchemeParamFrame  params      = nullptr;
    SummaSchemeHandlerNode handlers    = nullptr;
    SummaSchemeEnvironment cur_env     = summa_scheme_environment_acquire(entry_env);
    SummaSchemeValue       cur_expr    = summa_make_scheme_unspecified();
    SummaSchemeValue       cur_val     = summa_make_scheme_unspecified();
    bool                   evaluating  = true;
    size_t                 macro_steps = 0;
    SummaSchemeError       result_err  = summa_success();
    SUMMA_SCHEME_LAST_ERR_KIND         = SUMMA_ERR_GENERAL;
    if (SUMMA_SCHEME_DEPTH <= 1u) {
        SUMMA_SCHEME_EXITED    = false;
        SUMMA_SCHEME_EXIT_CODE = 0;
    }

    SummaSchemeValue cur_proc      = summa_make_scheme_unspecified();
    SummaList_t      call_args     = {.element_size = sizeof(SummaSchemeValue)};
    bool             do_apply      = false;
    bool             noncont_raise = true;

    if (entry_proc) {
        const SummaSchemeValue src_proc = {.type = SummaSchemeProcedureType, .value.procedure = *entry_proc};
        summa_scheme_value_copy(&cur_proc, &src_proc);
        summa_list_init_with_capacity(&call_args, entry_args ? entry_args->length : 0);
        for (size_t i = 0; entry_args && i < entry_args->length; i++) {
            SummaSchemeValue cp = {};
            summa_scheme_value_copy(&cp, &entry_args->value[i]);
            summa_list_push(&call_args, &cp);
        }
        do_apply   = true;
        evaluating = false;
    } else if (entry_expr) {
        summa_scheme_value_copy(&cur_expr, entry_expr);
        evaluating = true;
    } else {
        result_err = summa_make_error("summa_scheme_evaluate - missing entry");
        goto cleanup_exit;
    }

    for (;;) {
        if (do_apply) {
        apply_proc_label:
            do_apply = false;
            if (cur_proc.type == SummaSchemeContinuationType) {
                const SummaSchemeContinuation tc   = cur_proc.value.continuation;
                SummaSchemeValue              rval = (call_args.length == 1u)
                                                         ? call_args.value[0]
                                                         : summa_scheme_make_values(call_args.value, call_args.length);
                if (call_args.length == 1u) {
                    call_args.length = 0;
                } else {
                    summa_scheme_free_values(call_args.value, call_args.length);
                    call_args.length = 0;
                }
                summa_list_dispose(&call_args);

                if (winds == tc->winds) {
                    summa_scheme_rc_release(k);
                    k = summa_scheme_rc_retain(tc->frame);
                    summa_scheme_rc_release(winds);
                    winds = summa_scheme_rc_retain(tc->winds);
                    summa_scheme_rc_release(params);
                    params = summa_scheme_rc_retain(tc->params);
                    summa_scheme_rc_release(handlers);
                    handlers = summa_scheme_rc_retain(tc->handlers);
                    summa_scheme_value_free(&cur_val);
                    cur_val    = rval;
                    evaluating = false;
                    summa_scheme_value_free(&cur_proc);
                    continue;
                }

                const size_t               lca_depth = summa_scheme_wind_lca_depth(winds, tc->winds);
                const SummaSchemeContFrame sf =
                    summa_scheme_cont_frame_make(SUMMA_CONT_K_SWITCH, nullptr, cur_env, winds, params, handlers);
                sf->count    = lca_depth;
                sf->a        = rval;
                sf->b        = cur_proc;
                cur_proc     = summa_make_scheme_unspecified();
                sf->substate = 0;
                summa_scheme_rc_release(k);
                k = sf;
                goto step_k_switch_label;
            }

            if (cur_proc.type == SummaSchemeParameterType) {
                const SummaSchemeParameter pm = cur_proc.value.parameter;
                if (call_args.length == 0) {
                    summa_list_dispose(&call_args);
                    const SummaSchemeValue* found = nullptr;
                    for (SummaSchemeParamFrame pf = params; pf && !found; pf = pf->parent) {
                        for (size_t i = 0; i < pf->length; i++) {
                            if (pf->cells[i].param == pm) {
                                found = &pf->cells[i].value;
                                break;
                            }
                        }
                    }
                    summa_scheme_value_free(&cur_val);
                    summa_scheme_value_copy(&cur_val, found ? found : &pm->root_value);
                    summa_scheme_value_free(&cur_proc);
                    evaluating = false;
                    continue;
                }
                if (call_args.length != 1u) {
                    snprintf(ERROR_MESSAGE,
                             ERROR_MESSAGE_LENGTH,
                             "parameter - expects 0 or 1 argument(s), got %zu",
                             call_args.length);
                    result_err = summa_make_error(ERROR_MESSAGE);
                    goto raise_err_label;
                }
                if (!pm->has_converter) {
                    SummaSchemeParamCell* cell = nullptr;
                    for (SummaSchemeParamFrame pf = params; pf && !cell; pf = pf->parent) {
                        for (size_t i = 0; i < pf->length; i++) {
                            if (pf->cells[i].param == pm) {
                                cell = &pf->cells[i];
                                break;
                            }
                        }
                    }
                    SummaSchemeValue* slot = cell ? &cell->value : &pm->root_value;
                    summa_scheme_value_free(slot);
                    *slot            = call_args.value[0];
                    call_args.length = 0;
                    summa_list_dispose(&call_args);
                    summa_scheme_value_free(&cur_val);
                    cur_val = summa_scheme_unspecified();
                    summa_scheme_value_free(&cur_proc);
                    evaluating = false;
                    continue;
                }
                const SummaSchemeContFrame f =
                    summa_scheme_cont_frame_make(SUMMA_CONT_PARAM_SET, k, cur_env, winds, params, handlers);
                f->a = cur_proc;
                summa_scheme_value_copy(&cur_proc, &pm->converter);
                summa_scheme_rc_release(k);
                k = f;
                goto apply_proc_label;
            }

            if (cur_proc.type != SummaSchemeProcedureType) {
                result_err = summa_scheme_wrong_type_to_apply(&cur_proc);
                goto raise_err_label;
            }

            SummaSchemeProcedure proc = cur_proc.value.procedure;
            if (proc.role == SUMMA_SCHEME_PROC_CASE_LAMBDA) {
                const SummaList clauses = proc.body;
                bool            matched = false;
                for (size_t i = 0; clauses && i < clauses->length; i++) {
                    const SummaSchemeProcedure* cp    = &clauses->value[i].value.procedure;
                    const size_t                fixed = cp->bindings ? cp->bindings->length : 0;
                    if (cp->rest_param ? (call_args.length >= fixed) : (call_args.length == fixed)) {
                        SummaSchemeValue chosen = {};
                        summa_scheme_value_copy(&chosen, &clauses->value[i]);
                        summa_scheme_value_free(&cur_proc);
                        cur_proc = chosen;
                        proc     = cur_proc.value.procedure;
                        matched  = true;
                        break;
                    }
                }
                if (!matched) {
                    result_err = summa_make_error("case-lambda - no matching clause for arguments");
                    goto raise_err_label;
                }
            }

            if (proc.role == SUMMA_SCHEME_PROC_GUARD_HANDLER) {
                if (call_args.length != 1u) {
                    result_err = summa_make_error("guard-handler - expects 1 condition");
                    goto raise_err_label;
                }
                SummaSchemeContinuation orig_gk = proc.body->value[0].value.continuation;
                SummaSchemeValue        condv   = call_args.value[0];
                call_args.length                = 0;
                summa_list_dispose(&call_args);

                /* Capture raise continuation on caller stack (`handlers` already popped past h_guard!) */
                const SummaSchemeContFrame rf =
                    summa_scheme_cont_frame_make(SUMMA_CONT_GUARD_RERAISE, k, cur_env, winds, params, handlers);
                const SummaSchemeContinuation rc = summa_scheme_cont_make(rf, winds, params, handlers);
                summa_scheme_rc_release(rf);
                const SummaSchemeValue rc_val = {.type = SummaSchemeContinuationType, .value.continuation = rc};

                const SummaSchemeContFrame gf2 = summa_scheme_cont_frame_make(SUMMA_CONT_GUARD_CLAUSES,
                                                                              orig_gk->frame->next,
                                                                              orig_gk->frame->env,
                                                                              orig_gk->winds,
                                                                              orig_gk->params,
                                                                              orig_gk->handlers);
                summa_scheme_value_copy(&gf2->a, &orig_gk->frame->a);
                summa_list_init_with_capacity(&gf2->list0, orig_gk->frame->list0.length);
                summa_scheme_list_copy_elements(&gf2->list0, &orig_gk->frame->list0);
                summa_list_init_with_capacity(&gf2->list2, 2);
                SummaSchemeValue rcc = rc_val;
                SummaSchemeValue cvc = {};
                summa_scheme_value_copy(&cvc, &condv);
                summa_list_push(&gf2->list2, &rcc);
                summa_list_push(&gf2->list2, &cvc);
                const SummaSchemeContinuation target =
                    summa_scheme_cont_make(gf2, orig_gk->winds, orig_gk->params, orig_gk->handlers);
                summa_scheme_rc_release(gf2);

                summa_scheme_value_free(&cur_proc);
                cur_proc = (SummaSchemeValue){.type = SummaSchemeContinuationType, .value.continuation = target};
                summa_list_init_with_capacity(&call_args, 1);
                summa_list_push(&call_args, &condv);
                goto apply_proc_label;
            }

            if (proc.role == SUMMA_SCHEME_PROC_RECORD_CTOR || proc.role == SUMMA_SCHEME_PROC_RECORD_PRED ||
                proc.role == SUMMA_SCHEME_PROC_RECORD_GET || proc.role == SUMMA_SCHEME_PROC_RECORD_SET) {
                summa_scheme_value_free(&cur_val);
                result_err = summa_scheme_apply_record_proc(proc, &call_args, &cur_val);
                summa_scheme_argument_list_dispose(&call_args);
                summa_scheme_value_free(&cur_proc);
                if (result_err.had) {
                    goto raise_err_label;
                }
                evaluating = false;
                continue;
            }

            if (proc.native) {
                summa_scheme_value_free(&cur_val);
                cur_val                          = summa_scheme_unspecified();
                const SummaSchemeParamFrame prev = SUMMA_SCHEME_ACTIVE_PARAMS;
                SUMMA_SCHEME_ACTIVE_PARAMS       = params;
                result_err                       = proc.native(cur_env, &call_args, proc.native_userdata, &cur_val);
                SUMMA_SCHEME_ACTIVE_PARAMS       = prev;
                summa_scheme_argument_list_dispose(&call_args);
                summa_scheme_value_free(&cur_proc);
                if (result_err.had) {
                    goto raise_err_label;
                }
                evaluating = false;
                continue;
            }

            if (!proc.body) {
                const SummaSchemeCekIntrinsic intr = summa_scheme_cek_intrinsic_lookup(proc.name);
                if (intr != SUMMA_CEK_INTR_NONE) {
                    SummaSchemeValue        tail_proc  = summa_make_scheme_unspecified();
                    SummaList_t             tail_args  = {};
                    bool                    tail_apply = false;
                    bool                    do_switch  = false;
                    SummaSchemeContinuation sw_target  = nullptr;
                    SummaSchemeValue        sw_val     = {};
                    bool                    raise_exc  = false;
                    bool                    noncont    = false;
                    result_err                         = summa_scheme_cek_eval_intrinsic(intr,
                                                                                         cur_env,
                                                                                         &call_args,
                                                                                         &k,
                                                                                         &winds,
                                                                                         &params,
                                                                                         &handlers,
                                                                                         &cur_env,
                                                                                         &cur_expr,
                                                                                         &cur_val,
                                                                                         &evaluating,
                                                                                         &tail_proc,
                                                                                         &tail_args,
                                                                                         &tail_apply,
                                                                                         &do_switch,
                                                                                         &sw_target,
                                                                                         &sw_val,
                                                                                         &raise_exc,
                                                                                         &noncont);
                    summa_scheme_argument_list_dispose(&call_args);
                    summa_scheme_value_free(&cur_proc);
                    if (result_err.had) {
                        goto raise_err_label;
                    }
                    if (raise_exc) {
                        if (noncont) {
                            goto raise_val_noncont_label;
                        }
                        goto raise_val_noncont_false_label;
                    }
                    if (tail_apply) {
                        cur_proc  = tail_proc;
                        call_args = tail_args;
                        goto apply_proc_label;
                    }
                    continue;
                }

                summa_scheme_value_free(&cur_val);
                cur_val                          = summa_scheme_unspecified();
                const SummaSchemeParamFrame prev = SUMMA_SCHEME_ACTIVE_PARAMS;
                SUMMA_SCHEME_ACTIVE_PARAMS       = params;
                result_err = summa_scheme_procedure_dispatch_global(cur_env, proc, &call_args, &cur_val);
                SUMMA_SCHEME_ACTIVE_PARAMS = prev;
                summa_scheme_argument_list_dispose(&call_args);
                summa_scheme_value_free(&cur_proc);
                if (result_err.had) {
                    goto raise_err_label;
                }
                evaluating = false;
                continue;
            }

            /* User Scheme procedure with body */
            SummaSchemeEnvironment call_frame = nullptr;
            result_err = summa_scheme_procedure_frame_moving(cur_env, proc, &call_args, &call_frame);
            summa_scheme_argument_list_dispose(&call_args);
            if (result_err.had) {
                summa_scheme_value_free(&cur_proc);
                goto raise_err_label;
            }
            const SummaList keep_body = proc.body_counted ? summa_scheme_counted_body_retain(proc.body) : proc.body;
            result_err                = summa_scheme_enter_body(call_frame,
                                                                keep_body->value,
                                                                keep_body->length,
                                                                &k,
                                                                winds,
                                                                params,
                                                                handlers,
                                                                &cur_env,
                                                                &cur_expr,
                                                                &evaluating);
            if (proc.body_counted) {
                summa_scheme_counted_body_release(keep_body);
            }
            summa_scheme_environment_release(call_frame);
            summa_scheme_value_free(&cur_proc);
            if (result_err.had) {
                goto raise_err_label;
            }
            macro_steps = 0;
            continue;
        }

        if (evaluating) {
            if (cur_expr.type != SummaSchemePairType) {
                macro_steps = 0;
                summa_scheme_value_free(&cur_val);
                result_err = summa_scheme_eval_atom(cur_env, &cur_expr, &cur_val);
                if (result_err.had) {
                    goto raise_err_label;
                }
                evaluating = false;
                continue;
            }

            if (!cur_expr.value.pair) {
                result_err = summa_make_error("Illegal empty combination: ()");
                goto raise_err_label;
            }

            const SummaSchemeValue* head_node = &cur_expr.value.pair->car;
            int                     sid       = -1;
            SummaSchemeSyntax       syn       = {};
            if (summa_scheme_is_id(head_node) && summa_scheme_resolve_syntax_id(cur_env, head_node, &sid, &syn)) {
                if (sid == (int)SUMMA_SYNTAX_MACRO) {
                    macro_steps++;
                    if (macro_steps > SUMMA_SCHEME_MACRO_MAX_DEPTH) {
                        result_err = summa_make_error("define-syntax - macro expansion depth limit exceeded");
                        goto cleanup_exit;
                    }
                    SummaSchemeFormView fv = {};
                    result_err             = summa_scheme_form_view_init(&cur_expr, &fv);
                    if (result_err.had) {
                        goto raise_err_label;
                    }
                    SummaSchemeValue exp_val = {};
                    result_err               = summa_scheme_macro_expand(cur_env, syn, &fv, &cur_expr, &exp_val);
                    summa_scheme_form_view_dispose(&fv);
                    if (result_err.had) {
                        goto raise_err_label;
                    }
                    summa_scheme_value_free(&cur_expr);
                    cur_expr = exp_val;
                    continue;
                }

                macro_steps            = 0;
                SummaSchemeFormView fv = {};
                result_err             = summa_scheme_form_view_init(&cur_expr, &fv);
                if (result_err.had) {
                    goto raise_err_label;
                }

                switch ((SummaSchemeBuiltinFormId)sid) {
                case SUMMA_SYNTAX_QUOTE: {
                    if (fv.length != 2u) {
                        summa_scheme_form_view_dispose(&fv);
                        result_err = summa_make_error("quote - expects exactly one operand");
                        goto raise_err_label;
                    }
                    summa_scheme_value_free(&cur_val);
                    result_err = summa_scheme_strip_syntax(fv.ptrs[1], &cur_val);
                    summa_scheme_form_view_dispose(&fv);
                    if (result_err.had) {
                        goto raise_err_label;
                    }
                    evaluating = false;
                    continue;
                }
                case SUMMA_SYNTAX_QUASIQUOTE: {
                    if (fv.length != 2u) {
                        summa_scheme_form_view_dispose(&fv);
                        result_err = summa_make_error("quasiquote - expects (quasiquote template)");
                        goto raise_err_label;
                    }
                    SummaSchemeValue tmpl = {};
                    summa_scheme_value_copy(&tmpl, fv.ptrs[1]);
                    summa_scheme_form_view_dispose(&fv);
                    result_err = summa_scheme_qq_start(
                        cur_env, &tmpl, 1u, &k, winds, params, handlers, &cur_env, &cur_expr, &cur_val, &evaluating);
                    summa_scheme_value_free(&tmpl);
                    if (result_err.had) {
                        goto raise_err_label;
                    }
                    continue;
                }
                case SUMMA_SYNTAX_IF: {
                    if (fv.length < 3u || fv.length > 4u) {
                        summa_scheme_form_view_dispose(&fv);
                        result_err = summa_make_error("if - expects (if test consequent [alternate])");
                        goto raise_err_label;
                    }
                    if (k && k->depth + SUMMA_SCHEME_DEPTH >= SUMMA_SCHEME_MAX_DEPTH) {
                        summa_scheme_form_view_dispose(&fv);
                        result_err = summa_make_error("summa_scheme_evaluate - recursion limit exceeded (non-tail "
                                                      "recursion needs a C frame per level)");
                        goto cleanup_exit;
                    }
                    const SummaSchemeContFrame f =
                        summa_scheme_cont_frame_make(SUMMA_CONT_IF, k, cur_env, winds, params, handlers);
                    summa_scheme_value_copy(&f->a, fv.ptrs[2]);
                    if (fv.length == 4u) {
                        f->flag = true;
                        summa_scheme_value_copy(&f->b, fv.ptrs[3]);
                    }
                    SummaSchemeValue test_e = {};
                    summa_scheme_value_copy(&test_e, fv.ptrs[1]);
                    summa_scheme_form_view_dispose(&fv);
                    summa_scheme_rc_release(k);
                    k = f;
                    summa_scheme_value_free(&cur_expr);
                    cur_expr = test_e;
                    continue;
                }
                case SUMMA_SYNTAX_LAMBDA: {
                    if (fv.length < 3u) {
                        summa_scheme_form_view_dispose(&fv);
                        result_err = summa_make_error("lambda - expects (lambda (parameters ...) body ...)");
                        goto raise_err_label;
                    }
                    summa_scheme_value_free(&cur_val);
                    result_err =
                        summa_scheme_make_closure(cur_env, SUMMA_SCHEME_SYMBOL_LAMBDA, fv.ptrs[1], &fv, 2, &cur_val);
                    summa_scheme_form_view_dispose(&fv);
                    if (result_err.had) {
                        goto raise_err_label;
                    }
                    evaluating = false;
                    continue;
                }
                case SUMMA_SYNTAX_CASE_LAMBDA: {
                    const size_t    nc = fv.length - 1u;
                    const SummaList cs = summa_scheme_list_make_with_capacity(nc);
                    for (size_t i = 1; i < fv.length && !result_err.had; i++) {
                        SummaSchemeFormView cv = {};
                        result_err = summa_scheme_flatten_list_view(fv.ptrs[i],
                                                                    &cv,
                                                                    nullptr,
                                                                    "case-lambda - circular clause",
                                                                    "case-lambda - clause must be (formals body ...)");
                        if (!result_err.had) {
                            if (cv.length < 2u) {
                                result_err = summa_make_error("case-lambda - expects (formals body ...)");
                            } else {
                                SummaSchemeValue cl = {};
                                result_err          = summa_scheme_make_closure(
                                    cur_env, SUMMA_SCHEME_SYMBOL_LAMBDA, cv.ptrs[0], &cv, 1, &cl);
                                if (!result_err.had) {
                                    summa_list_push(cs, &cl);
                                }
                            }
                            summa_scheme_form_view_dispose(&cv);
                        }
                    }
                    summa_scheme_form_view_dispose(&fv);
                    if (result_err.had) {
                        summa_scheme_list_release(cs);
                        goto raise_err_label;
                    }
                    summa_scheme_value_free(&cur_val);
                    cur_val =
                        summa_scheme_make_role_proc(SUMMA_SCHEME_SYMBOL_LAMBDA, SUMMA_SCHEME_PROC_CASE_LAMBDA, cs);
                    evaluating = false;
                    continue;
                }
                case SUMMA_SYNTAX_DEFINE: {
                    if (cur_env->immutable) {
                        summa_scheme_form_view_dispose(&fv);
                        result_err = summa_make_error("define - cannot define in immutable environment");
                        goto raise_err_label;
                    }
                    if (fv.length < 3u) {
                        summa_scheme_form_view_dispose(&fv);
                        result_err = summa_make_error(
                            "define - expects (define name value) or (define (name parameters ...) body ...)");
                        goto raise_err_label;
                    }
                    const SummaSchemeValue* target = fv.ptrs[1];
                    if (target->type == SummaSchemePairType) {
                        const SummaSchemePair sig = target->value.pair;
                        if (!sig || !summa_scheme_is_id(&sig->car)) {
                            summa_scheme_form_view_dispose(&fv);
                            result_err = summa_make_error("define - procedure name must be a symbol");
                            goto raise_err_label;
                        }
                        const SummaSchemeSymbolName fname = summa_scheme_id_sym(&sig->car);
                        SummaSchemeValue            p     = {};
                        result_err = summa_scheme_make_closure(cur_env, fname, &sig->cdr, &fv, 2, &p);
                        if (!result_err.had) {
                            summa_scheme_environment_set_id(cur_env, &sig->car, p);
                        }
                        summa_scheme_form_view_dispose(&fv);
                        if (result_err.had) {
                            goto raise_err_label;
                        }
                        summa_scheme_value_free(&cur_val);
                        cur_val    = summa_make_scheme_symbol_name(fname);
                        evaluating = false;
                        continue;
                    }
                    if (target->type == SummaSchemeNullType) {
                        summa_scheme_form_view_dispose(&fv);
                        result_err = summa_make_error("define - procedure name must be a symbol");
                        goto raise_err_label;
                    }
                    if (!summa_scheme_is_id(target)) {
                        summa_scheme_form_view_dispose(&fv);
                        result_err = summa_make_error("define - name must be a symbol");
                        goto raise_err_label;
                    }
                    if (fv.length != 3u) {
                        summa_scheme_form_view_dispose(&fv);
                        result_err = summa_make_error("define - expects exactly one value expression");
                        goto raise_err_label;
                    }
                    if (k && k->depth + SUMMA_SCHEME_DEPTH >= SUMMA_SCHEME_MAX_DEPTH) {
                        summa_scheme_form_view_dispose(&fv);
                        result_err = summa_make_error("summa_scheme_evaluate - recursion limit exceeded (non-tail "
                                                      "recursion needs a C frame per level)");
                        goto cleanup_exit;
                    }
                    const SummaSchemeContFrame f =
                        summa_scheme_cont_frame_make(SUMMA_CONT_DEFINE_VAR, k, cur_env, winds, params, handlers);
                    summa_scheme_value_copy(&f->a, target);
                    SummaSchemeValue rhs = {};
                    summa_scheme_value_copy(&rhs, fv.ptrs[2]);
                    summa_scheme_form_view_dispose(&fv);
                    summa_scheme_rc_release(k);
                    k = f;
                    summa_scheme_value_free(&cur_expr);
                    cur_expr = rhs;
                    continue;
                }
                case SUMMA_SYNTAX_DEFINE_VALUES: {
                    if (cur_env->immutable) {
                        summa_scheme_form_view_dispose(&fv);
                        result_err = summa_make_error("define-values - cannot define in immutable environment");
                        goto raise_err_label;
                    }
                    if (fv.length != 3u) {
                        summa_scheme_form_view_dispose(&fv);
                        result_err = summa_make_error("define-values - expects (define-values formals expr)");
                        goto raise_err_label;
                    }
                    SummaSchemeValue spec = {};
                    result_err            = summa_scheme_cek_pack_formals("define-values", fv.ptrs[1], &spec);
                    if (result_err.had) {
                        summa_scheme_form_view_dispose(&fv);
                        goto raise_err_label;
                    }
                    if (k && k->depth + SUMMA_SCHEME_DEPTH >= SUMMA_SCHEME_MAX_DEPTH) {
                        summa_scheme_value_free(&spec);
                        summa_scheme_form_view_dispose(&fv);
                        result_err = summa_make_error("summa_scheme_evaluate - recursion limit exceeded (non-tail "
                                                      "recursion needs a C frame per level)");
                        goto cleanup_exit;
                    }
                    const SummaSchemeContFrame f =
                        summa_scheme_cont_frame_make(SUMMA_CONT_DEFINE_VALUES, k, cur_env, winds, params, handlers);
                    f->a                 = spec;
                    SummaSchemeValue rhs = {};
                    summa_scheme_value_copy(&rhs, fv.ptrs[2]);
                    summa_scheme_form_view_dispose(&fv);
                    summa_scheme_rc_release(k);
                    k = f;
                    summa_scheme_value_free(&cur_expr);
                    cur_expr = rhs;
                    continue;
                }
                case SUMMA_SYNTAX_SET: {
                    if (fv.length != 3u) {
                        summa_scheme_form_view_dispose(&fv);
                        result_err = summa_make_error("set! - expects (set! name value)");
                        goto raise_err_label;
                    }
                    if (!summa_scheme_is_id(fv.ptrs[1])) {
                        summa_scheme_form_view_dispose(&fv);
                        result_err = summa_make_error("set! - name must be a symbol");
                        goto raise_err_label;
                    }
                    if (k && k->depth + SUMMA_SCHEME_DEPTH >= SUMMA_SCHEME_MAX_DEPTH) {
                        summa_scheme_form_view_dispose(&fv);
                        result_err = summa_make_error("summa_scheme_evaluate - recursion limit exceeded (non-tail "
                                                      "recursion needs a C frame per level)");
                        goto cleanup_exit;
                    }
                    const SummaSchemeContFrame f =
                        summa_scheme_cont_frame_make(SUMMA_CONT_SET, k, cur_env, winds, params, handlers);
                    summa_scheme_value_copy(&f->a, fv.ptrs[1]);
                    SummaSchemeValue rhs = {};
                    summa_scheme_value_copy(&rhs, fv.ptrs[2]);
                    summa_scheme_form_view_dispose(&fv);
                    summa_scheme_rc_release(k);
                    k = f;
                    summa_scheme_value_free(&cur_expr);
                    cur_expr = rhs;
                    continue;
                }
                case SUMMA_SYNTAX_BEGIN: {
                    const size_t sc  = fv.length - 1u;
                    SummaList_t  seq = {};
                    summa_list_init_with_capacity(&seq, sc);
                    for (size_t i = 1; i < fv.length; i++) {
                        SummaSchemeValue cp = {};
                        summa_scheme_value_copy(&cp, fv.ptrs[i]);
                        summa_list_push(&seq, &cp);
                    }
                    summa_scheme_form_view_dispose(&fv);
                    result_err = summa_scheme_enter_sequence(
                        cur_env, seq.value, seq.length, &k, winds, params, handlers, &cur_env, &cur_expr, &evaluating);
                    summa_scheme_free_values(seq.value, seq.length);
                    summa_list_dispose(&seq);
                    if (result_err.had) {
                        goto raise_err_label;
                    }
                    continue;
                }
                case SUMMA_SYNTAX_LET:
                case SUMMA_SYNTAX_LET_STAR:
                case SUMMA_SYNTAX_LETREC:
                case SUMMA_SYNTAX_LETREC_STAR: {
                    const SummaSchemeBuiltinFormId fid = (SummaSchemeBuiltinFormId)sid;
                    const bool  named = (fid == SUMMA_SYNTAX_LET && fv.length >= 4u && summa_scheme_is_id(fv.ptrs[1]));
                    const char* lname =
                        (fid == SUMMA_SYNTAX_LET)
                            ? "let"
                            : ((fid == SUMMA_SYNTAX_LET_STAR) ? "let*"
                                                              : ((fid == SUMMA_SYNTAX_LETREC) ? "letrec" : "letrec*"));
                    const size_t clauses_idx = named ? 2u : 1u;
                    const size_t body_idx    = named ? 3u : 2u;
                    if (fv.length <= body_idx) {
                        summa_scheme_form_view_dispose(&fv);
                        snprintf(ERROR_MESSAGE,
                                 ERROR_MESSAGE_LENGTH,
                                 "%.400s - expects (%.400s ((name value) ...) body ...)",
                                 lname,
                                 lname);
                        result_err = summa_make_error(ERROR_MESSAGE);
                        goto raise_err_label;
                    }
                    SummaSchemeFormView clauses_v = {};
                    result_err                    = summa_scheme_flatten_list_view(fv.ptrs[clauses_idx],
                                                                                   &clauses_v,
                                                                                   nullptr,
                                                                                   "let - circular binding list",
                                                                                   "let - bindings must be a list");
                    if (result_err.had) {
                        summa_scheme_form_view_dispose(&fv);
                        goto raise_err_label;
                    }

                    const size_t cn    = clauses_v.length;
                    SummaList_t  inits = {};
                    SummaList_t  names = {};
                    summa_list_init_with_capacity(&inits, cn);
                    summa_list_init_with_capacity(&names, cn);
                    for (size_t i = 0; i < cn && !result_err.had; i++) {
                        SummaSchemeFormView cv = {};
                        result_err = summa_scheme_flatten_list_view(clauses_v.ptrs[i],
                                                                    &cv,
                                                                    nullptr,
                                                                    "let - circular binding",
                                                                    "let - each binding must be (name value)");
                        if (!result_err.had) {
                            if (cv.length != 2u || !summa_scheme_is_id(cv.ptrs[0])) {
                                snprintf(ERROR_MESSAGE,
                                         ERROR_MESSAGE_LENGTH,
                                         "%.900s - each binding must be (name value)",
                                         lname);
                                result_err = summa_make_error(ERROR_MESSAGE);
                            } else {
                                SummaSchemeValue nsv = {
                                    .type         = SummaSchemeSymbolType,
                                    .value.symbol = {.value = summa_scheme_id_sym(cv.ptrs[0]),
                                                     .mark  = summa_scheme_id_mark(cv.ptrs[0])},
                                };
                                SummaSchemeValue ev = {};
                                summa_scheme_value_copy(&ev, cv.ptrs[1]);
                                summa_list_push(&names, &nsv);
                                summa_list_push(&inits, &ev);
                            }
                            summa_scheme_form_view_dispose(&cv);
                        }
                    }
                    summa_scheme_form_view_dispose(&clauses_v);

                    if (result_err.had) {
                        summa_scheme_free_values(inits.value, inits.length);
                        summa_list_dispose(&inits);
                        summa_scheme_free_values(names.value, names.length);
                        summa_list_dispose(&names);
                        summa_scheme_form_view_dispose(&fv);
                        goto raise_err_label;
                    }

                    /* Collect body expressions into a counted vector */
                    const SummaList body_vec = summa_scheme_list_make_with_capacity(fv.length - body_idx);
                    for (size_t i = body_idx; i < fv.length; i++) {
                        SummaSchemeValue cp = {};
                        summa_scheme_value_copy(&cp, fv.ptrs[i]);
                        summa_list_push(body_vec, &cp);
                    }

                    if (named) {
                        const SummaSchemeSymbolName  tag      = summa_scheme_id_sym(fv.ptrs[1]);
                        const uint64_t               tag_mark = summa_scheme_id_mark(fv.ptrs[1]);
                        const SummaSchemeEnvironment tenv = summa_scheme_environment_make_with_capacity(cur_env, 1);
                        const RefCount               bref =
                            ref_count_make_with_destructor(SummaSchemeSymbolList_t, summa_scheme_symbol_list_destroy);
                        assert(bref);
                        const SummaSchemeSymbolList bl = ref_count_as(bref, SummaSchemeSymbolList);
                        summa_symbol_list_init_with_capacity(bl, cn);
                        for (size_t i = 0; i < cn; i++) {
                            SummaSchemeSymbol s = names.value[i].value.symbol;
                            summa_symbol_list_push(bl, &s);
                        }
                        SummaSchemeValue loop_proc =
                            summa_make_scheme_closure(tag, bl, body_vec, summa_scheme_environment_acquire(tenv));
                        loop_proc.value.procedure.body_counted = true;
                        loop_proc.value.procedure.proc_id      = ++SUMMA_SCHEME_PROC_ID_COUNTER;
                        SummaSchemeValue proc_copy             = {};
                        summa_scheme_value_copy(&proc_copy, &loop_proc);
                        summa_scheme_environment_set(tenv, summa_scheme_binding_make_marked(tag, tag_mark, loop_proc));
                        summa_scheme_form_view_dispose(&fv);
                        summa_scheme_environment_release(tenv);
                        summa_scheme_free_values(names.value, names.length);
                        summa_list_dispose(&names);

                        if (cn == 0) {
                            summa_scheme_free_values(inits.value, inits.length);
                            summa_list_dispose(&inits);
                            cur_proc = proc_copy;
                            summa_list_init_with_capacity(&call_args, 0);
                            goto apply_proc_label;
                        }
                        /* Evaluate inits in cur_env via CONT_CALL with has_op = true! */
                        if (k && k->depth + SUMMA_SCHEME_DEPTH >= SUMMA_SCHEME_MAX_DEPTH) {
                            summa_scheme_free_values(inits.value, inits.length);
                            summa_list_dispose(&inits);
                            summa_scheme_value_free(&proc_copy);
                            result_err = summa_make_error("summa_scheme_evaluate - recursion limit exceeded (non-tail "
                                                          "recursion needs a C frame per level)");
                            goto cleanup_exit;
                        }
                        const SummaSchemeContFrame cf =
                            summa_scheme_cont_frame_make(SUMMA_CONT_CALL, k, cur_env, winds, params, handlers);
                        cf->flag             = true;
                        cf->a                = proc_copy;
                        SummaSchemeValue rem = summa_make_scheme_null();
                        for (size_t i = cn; i > 1u; i--) {
                            rem = summa_scheme_pair_make(inits.value[i - 1u], rem);
                        }
                        cf->b = rem;
                        summa_list_init_with_capacity(&cf->list0, cn);
                        SummaSchemeValue first = inits.value[0];
                        inits.length           = 0;
                        summa_list_dispose(&inits);
                        summa_scheme_rc_release(k);
                        k = cf;
                        summa_scheme_value_free(&cur_expr);
                        cur_expr = first;
                        continue;
                    }

                    summa_scheme_form_view_dispose(&fv);

                    if (cn == 0) {
                        const SummaSchemeEnvironment frame = summa_scheme_environment_make_with_capacity(cur_env, 0);
                        summa_scheme_free_values(inits.value, inits.length);
                        summa_list_dispose(&inits);
                        summa_scheme_free_values(names.value, names.length);
                        summa_list_dispose(&names);
                        result_err = summa_scheme_enter_body(frame,
                                                             body_vec->value,
                                                             body_vec->length,
                                                             &k,
                                                             winds,
                                                             params,
                                                             handlers,
                                                             &cur_env,
                                                             &cur_expr,
                                                             &evaluating);
                        summa_scheme_list_release(body_vec);
                        summa_scheme_environment_release(frame);
                        if (result_err.had) {
                            goto raise_err_label;
                        }
                        continue;
                    }

                    if (k && k->depth + SUMMA_SCHEME_DEPTH >= SUMMA_SCHEME_MAX_DEPTH) {
                        summa_scheme_list_release(body_vec);
                        summa_scheme_free_values(inits.value, inits.length);
                        summa_list_dispose(&inits);
                        summa_scheme_free_values(names.value, names.length);
                        summa_list_dispose(&names);
                        result_err = summa_make_error("summa_scheme_evaluate - recursion limit exceeded (non-tail "
                                                      "recursion needs a C frame per level)");
                        goto cleanup_exit;
                    }

                    SummaSchemeEnvironment target_env = cur_env;
                    if (fid == SUMMA_SYNTAX_LETREC || fid == SUMMA_SYNTAX_LETREC_STAR) {
                        target_env = summa_scheme_environment_make_with_capacity(cur_env, cn);
                        for (size_t i = 0; i < cn; i++) {
                            summa_scheme_environment_set_id(target_env, &names.value[i], summa_scheme_unspecified());
                        }
                    } else {
                        summa_scheme_environment_acquire(target_env);
                    }

                    const SummaSchemeContFrame lf =
                        summa_scheme_cont_frame_make(SUMMA_CONT_LET_INIT, k, target_env, winds, params, handlers);
                    lf->substate = (uint32_t)fid;
                    lf->idx      = 0;
                    lf->a        = summa_make_scheme_vector(body_vec);
                    lf->list0    = inits;
                    lf->list1    = names;
                    if (fid == SUMMA_SYNTAX_LET || fid == SUMMA_SYNTAX_LETREC) {
                        summa_list_init_with_capacity(&lf->list2, cn);
                    }
                    summa_scheme_rc_release(k);
                    k = lf;

                    SummaSchemeValue first = {};
                    summa_scheme_value_copy(&first, &lf->list0.value[0]);
                    summa_scheme_value_free(&cur_expr);
                    cur_expr = first;
                    summa_scheme_environment_release(cur_env);
                    cur_env = target_env; /* takes ownership */
                    continue;
                }
                case SUMMA_SYNTAX_LET_VALUES:
                case SUMMA_SYNTAX_LET_STAR_VALUES: {
                    const bool  is_star = (sid == (int)SUMMA_SYNTAX_LET_STAR_VALUES);
                    const char* lvname  = is_star ? "let*-values" : "let-values";
                    if (fv.length < 3u) {
                        summa_scheme_form_view_dispose(&fv);
                        snprintf(ERROR_MESSAGE,
                                 ERROR_MESSAGE_LENGTH,
                                 "%s - expects (%s ((formals expr) ...) body ...)",
                                 lvname,
                                 lvname);
                        result_err = summa_make_error(ERROR_MESSAGE);
                        goto raise_err_label;
                    }
                    SummaSchemeFormView cv = {};
                    result_err             = summa_scheme_flatten_list_view(fv.ptrs[1],
                                                                            &cv,
                                                                            nullptr,
                                                                            "let-values - circular binding list",
                                                                            "let-values - bindings must be a list");
                    if (result_err.had) {
                        summa_scheme_form_view_dispose(&fv);
                        goto raise_err_label;
                    }
                    const size_t cn    = cv.length;
                    SummaList_t  specs = {}, inits = {};
                    summa_list_init_with_capacity(&specs, cn);
                    summa_list_init_with_capacity(&inits, cn);
                    for (size_t i = 0; i < cn && !result_err.had; i++) {
                        SummaSchemeFormView cl = {};
                        result_err = summa_scheme_flatten_list_view(cv.ptrs[i],
                                                                    &cl,
                                                                    nullptr,
                                                                    "let-values - circular binding",
                                                                    "let-values - clause must be (formals init)");
                        if (!result_err.had) {
                            if (cl.length != 2u) {
                                result_err = summa_make_error("let-values - clause must be (formals init)");
                            } else {
                                SummaSchemeValue spec = {};
                                result_err            = summa_scheme_cek_pack_formals(lvname, cl.ptrs[0], &spec);
                                if (!result_err.had) {
                                    SummaSchemeValue ev = {};
                                    summa_scheme_value_copy(&ev, cl.ptrs[1]);
                                    summa_list_push(&specs, &spec);
                                    summa_list_push(&inits, &ev);
                                }
                            }
                            summa_scheme_form_view_dispose(&cl);
                        }
                    }
                    summa_scheme_form_view_dispose(&cv);
                    if (result_err.had) {
                        summa_scheme_form_view_dispose(&fv);
                        summa_scheme_free_values(specs.value, specs.length);
                        summa_list_dispose(&specs);
                        summa_scheme_free_values(inits.value, inits.length);
                        summa_list_dispose(&inits);
                        goto raise_err_label;
                    }
                    const SummaList bvec = summa_scheme_list_make_with_capacity(fv.length - 2u);
                    for (size_t i = 2; i < fv.length; i++) {
                        SummaSchemeValue cp = {};
                        summa_scheme_value_copy(&cp, fv.ptrs[i]);
                        summa_list_push(bvec, &cp);
                    }
                    summa_scheme_form_view_dispose(&fv);
                    if (cn == 0) {
                        const SummaSchemeEnvironment frame = summa_scheme_environment_make_with_capacity(cur_env, 0);
                        summa_list_dispose(&specs);
                        summa_list_dispose(&inits);
                        result_err = summa_scheme_enter_body(frame,
                                                             bvec->value,
                                                             bvec->length,
                                                             &k,
                                                             winds,
                                                             params,
                                                             handlers,
                                                             &cur_env,
                                                             &cur_expr,
                                                             &evaluating);
                        summa_scheme_list_release(bvec);
                        summa_scheme_environment_release(frame);
                        if (result_err.had) {
                            goto raise_err_label;
                        }
                        continue;
                    }
                    if (k && k->depth + SUMMA_SCHEME_DEPTH >= SUMMA_SCHEME_MAX_DEPTH) {
                        summa_scheme_list_release(bvec);
                        summa_scheme_free_values(specs.value, specs.length);
                        summa_list_dispose(&specs);
                        summa_scheme_free_values(inits.value, inits.length);
                        summa_list_dispose(&inits);
                        result_err = summa_make_error("summa_scheme_evaluate - recursion limit exceeded (non-tail "
                                                      "recursion needs a C frame per level)");
                        goto cleanup_exit;
                    }
                    const SummaSchemeContFrame lf =
                        summa_scheme_cont_frame_make(SUMMA_CONT_LET_VALUES, k, cur_env, winds, params, handlers);
                    lf->flag  = is_star;
                    lf->idx   = 0;
                    lf->a     = summa_make_scheme_vector(bvec);
                    lf->list0 = inits;
                    lf->list1 = specs;
                    if (!is_star) {
                        summa_list_init_with_capacity(&lf->list2, cn);
                    }
                    summa_scheme_rc_release(k);
                    k                      = lf;
                    SummaSchemeValue first = {};
                    summa_scheme_value_copy(&first, &lf->list0.value[0]);
                    summa_scheme_value_free(&cur_expr);
                    cur_expr = first;
                    continue;
                }
                case SUMMA_SYNTAX_AND:
                case SUMMA_SYNTAX_OR: {
                    const bool is_or = (sid == (int)SUMMA_SYNTAX_OR);
                    if (fv.length == 1u) {
                        summa_scheme_form_view_dispose(&fv);
                        summa_scheme_value_free(&cur_val);
                        cur_val    = summa_make_scheme_boolean(!is_or);
                        evaluating = false;
                        continue;
                    }
                    if (fv.length == 2u) {
                        SummaSchemeValue tail = {};
                        summa_scheme_value_copy(&tail, fv.ptrs[1]);
                        summa_scheme_form_view_dispose(&fv);
                        summa_scheme_value_free(&cur_expr);
                        cur_expr = tail;
                        continue;
                    }
                    if (k && k->depth + SUMMA_SCHEME_DEPTH >= SUMMA_SCHEME_MAX_DEPTH) {
                        summa_scheme_form_view_dispose(&fv);
                        result_err = summa_make_error("summa_scheme_evaluate - recursion limit exceeded (non-tail "
                                                      "recursion needs a C frame per level)");
                        goto cleanup_exit;
                    }
                    const SummaSchemeContFrame af = summa_scheme_cont_frame_make(
                        is_or ? SUMMA_CONT_OR : SUMMA_CONT_AND, k, cur_env, winds, params, handlers);
                    SummaSchemeValue rem = summa_make_scheme_null();
                    for (size_t i = fv.length; i > 2u; i--) {
                        SummaSchemeValue cp = {};
                        summa_scheme_value_copy(&cp, fv.ptrs[i - 1u]);
                        rem = summa_scheme_pair_make(cp, rem);
                    }
                    af->a                  = rem;
                    SummaSchemeValue first = {};
                    summa_scheme_value_copy(&first, fv.ptrs[1]);
                    summa_scheme_form_view_dispose(&fv);
                    summa_scheme_rc_release(k);
                    k = af;
                    summa_scheme_value_free(&cur_expr);
                    cur_expr = first;
                    continue;
                }
                case SUMMA_SYNTAX_WHEN:
                case SUMMA_SYNTAX_UNLESS: {
                    const bool  is_when = (sid == (int)SUMMA_SYNTAX_WHEN);
                    const char* wname   = is_when ? "when" : "unless";
                    if (fv.length < 2u) {
                        summa_scheme_form_view_dispose(&fv);
                        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - expects (%s test body ...)", wname, wname);
                        result_err = summa_make_error(ERROR_MESSAGE);
                        goto raise_err_label;
                    }
                    if (k && k->depth + SUMMA_SCHEME_DEPTH >= SUMMA_SCHEME_MAX_DEPTH) {
                        summa_scheme_form_view_dispose(&fv);
                        result_err = summa_make_error("summa_scheme_evaluate - recursion limit exceeded (non-tail "
                                                      "recursion needs a C frame per level)");
                        goto cleanup_exit;
                    }
                    const SummaSchemeContFrame f =
                        summa_scheme_cont_frame_make(SUMMA_CONT_IF, k, cur_env, winds, params, handlers);
                    const SummaList bvec = summa_scheme_list_make_with_capacity(fv.length - 2u);
                    for (size_t i = 2; i < fv.length; i++) {
                        SummaSchemeValue cp = {};
                        summa_scheme_value_copy(&cp, fv.ptrs[i]);
                        summa_list_push(bvec, &cp);
                    }
                    /* Store flag + substate = 1 (sequence branch) or 2 (unless)! */
                    f->substate             = is_when ? 1u : 2u;
                    f->a                    = summa_make_scheme_vector(bvec);
                    SummaSchemeValue test_e = {};
                    summa_scheme_value_copy(&test_e, fv.ptrs[1]);
                    summa_scheme_form_view_dispose(&fv);
                    summa_scheme_rc_release(k);
                    k = f;
                    summa_scheme_value_free(&cur_expr);
                    cur_expr = test_e;
                    continue;
                }
                case SUMMA_SYNTAX_COND: {
                    if (fv.length == 1u) {
                        summa_scheme_form_view_dispose(&fv);
                        summa_scheme_value_free(&cur_val);
                        cur_val    = summa_scheme_unspecified();
                        evaluating = false;
                        continue;
                    }
                    if (k && k->depth + SUMMA_SCHEME_DEPTH >= SUMMA_SCHEME_MAX_DEPTH) {
                        summa_scheme_form_view_dispose(&fv);
                        result_err = summa_make_error("summa_scheme_evaluate - recursion limit exceeded (non-tail "
                                                      "recursion needs a C frame per level)");
                        goto cleanup_exit;
                    }
                    const SummaSchemeContFrame cf =
                        summa_scheme_cont_frame_make(SUMMA_CONT_COND_TEST, k, cur_env, winds, params, handlers);
                    summa_list_init_with_capacity(&cf->list0, fv.length - 1u);
                    for (size_t i = 1; i < fv.length; i++) {
                        SummaSchemeValue cp = {};
                        summa_scheme_value_copy(&cp, fv.ptrs[i]);
                        summa_list_push(&cf->list0, &cp);
                    }
                    summa_scheme_form_view_dispose(&fv);
                    cf->idx = 0;
                    summa_scheme_rc_release(k);
                    k = cf;
                    goto cond_dispatch_clause_label;
                }
                case SUMMA_SYNTAX_CASE: {
                    if (fv.length < 3u) {
                        summa_scheme_form_view_dispose(&fv);
                        result_err = summa_make_error("case - expects (case key clause ...)");
                        goto raise_err_label;
                    }
                    if (k && k->depth + SUMMA_SCHEME_DEPTH >= SUMMA_SCHEME_MAX_DEPTH) {
                        summa_scheme_form_view_dispose(&fv);
                        result_err = summa_make_error("summa_scheme_evaluate - recursion limit exceeded (non-tail "
                                                      "recursion needs a C frame per level)");
                        goto cleanup_exit;
                    }
                    const SummaSchemeContFrame cf =
                        summa_scheme_cont_frame_make(SUMMA_CONT_CASE_KEY, k, cur_env, winds, params, handlers);
                    summa_list_init_with_capacity(&cf->list0, fv.length - 2u);
                    for (size_t i = 2; i < fv.length; i++) {
                        SummaSchemeValue cp = {};
                        summa_scheme_value_copy(&cp, fv.ptrs[i]);
                        summa_list_push(&cf->list0, &cp);
                    }
                    SummaSchemeValue ke = {};
                    summa_scheme_value_copy(&ke, fv.ptrs[1]);
                    summa_scheme_form_view_dispose(&fv);
                    summa_scheme_rc_release(k);
                    k = cf;
                    summa_scheme_value_free(&cur_expr);
                    cur_expr = ke;
                    continue;
                }
                case SUMMA_SYNTAX_DO: {
                    if (fv.length < 3u) {
                        summa_scheme_form_view_dispose(&fv);
                        result_err =
                            summa_make_error("do - expects (do ((var init [step]) ...) (test expr ...) cmd ...)");
                        goto raise_err_label;
                    }
                    SummaSchemeFormView bspecs = {}, tspecs = {};
                    result_err = summa_scheme_flatten_list_view(
                        fv.ptrs[1], &bspecs, nullptr, "do - circular bindings", "do - invalid bindings");
                    if (!result_err.had) {
                        result_err = summa_scheme_flatten_list_view(
                            fv.ptrs[2], &tspecs, nullptr, "do - circular test", "do - test must be (test expr ...)");
                    }
                    if (result_err.had || tspecs.length < 1u) {
                        if (!result_err.had) {
                            result_err = summa_make_error("do - test clause cannot be empty");
                        }
                        summa_scheme_form_view_dispose(&bspecs);
                        summa_scheme_form_view_dispose(&tspecs);
                        summa_scheme_form_view_dispose(&fv);
                        goto raise_err_label;
                    }

                    const size_t nvars  = bspecs.length;
                    SummaList_t  vnames = {}, inits = {}, steps = {};
                    summa_list_init_with_capacity(&vnames, nvars);
                    summa_list_init_with_capacity(&inits, nvars);
                    summa_list_init_with_capacity(&steps, nvars);
                    for (size_t i = 0; i < nvars && !result_err.had; i++) {
                        SummaSchemeFormView bv = {};
                        result_err             = summa_scheme_flatten_list_view(
                            bspecs.ptrs[i], &bv, nullptr, "do - circular var", "do - var must be (var init [step])");
                        if (!result_err.had) {
                            if (bv.length < 2u || bv.length > 3u || !summa_scheme_is_id(bv.ptrs[0])) {
                                result_err = summa_make_error("do - var clause must be (var init [step])");
                            } else {
                                const SummaSchemeSymbolName vn    = summa_scheme_id_sym(bv.ptrs[0]);
                                const uint64_t              vmark = summa_scheme_id_mark(bv.ptrs[0]);
                                for (size_t j = 0; j < vnames.length; j++) {
                                    if (vnames.value[j].value.symbol.value == vn &&
                                        vnames.value[j].value.symbol.mark == vmark) {
                                        result_err = summa_make_error("do - duplicate loop variable");
                                        break;
                                    }
                                }
                                if (!result_err.had) {
                                    SummaSchemeValue s = {
                                        .type         = SummaSchemeSymbolType,
                                        .value.symbol = {.value = vn, .mark = vmark},
                                    };
                                    SummaSchemeValue iv = {}, stv = {};
                                    summa_scheme_value_copy(&iv, bv.ptrs[1]);
                                    if (bv.length == 3u) {
                                        summa_scheme_value_copy(&stv, bv.ptrs[2]);
                                    } else {
                                        summa_scheme_value_copy(&stv, bv.ptrs[0]);
                                    }
                                    summa_list_push(&vnames, &s);
                                    summa_list_push(&inits, &iv);
                                    summa_list_push(&steps, &stv);
                                }
                            }
                            summa_scheme_form_view_dispose(&bv);
                        }
                    }
                    summa_scheme_form_view_dispose(&bspecs);
                    if (result_err.had) {
                        summa_scheme_form_view_dispose(&tspecs);
                        summa_scheme_form_view_dispose(&fv);
                        summa_scheme_free_values(vnames.value, vnames.length);
                        summa_list_dispose(&vnames);
                        summa_scheme_free_values(inits.value, inits.length);
                        summa_list_dispose(&inits);
                        summa_scheme_free_values(steps.value, steps.length);
                        summa_list_dispose(&steps);
                        goto raise_err_label;
                    }

                    if (k && k->depth + SUMMA_SCHEME_DEPTH >= SUMMA_SCHEME_MAX_DEPTH) {
                        summa_scheme_form_view_dispose(&tspecs);
                        summa_scheme_form_view_dispose(&fv);
                        summa_scheme_free_values(vnames.value, vnames.length);
                        summa_list_dispose(&vnames);
                        summa_scheme_free_values(inits.value, inits.length);
                        summa_list_dispose(&inits);
                        summa_scheme_free_values(steps.value, steps.length);
                        summa_list_dispose(&steps);
                        result_err = summa_make_error("summa_scheme_evaluate - recursion limit exceeded (non-tail "
                                                      "recursion needs a C frame per level)");
                        goto cleanup_exit;
                    }

                    const SummaList test_vec = summa_scheme_list_make_with_capacity(tspecs.length);
                    for (size_t i = 0; i < tspecs.length; i++) {
                        SummaSchemeValue cp = {};
                        summa_scheme_value_copy(&cp, tspecs.ptrs[i]);
                        summa_list_push(test_vec, &cp);
                    }
                    summa_scheme_form_view_dispose(&tspecs);

                    const SummaList cmd_vec = summa_scheme_list_make_with_capacity(fv.length - 3u);
                    for (size_t i = 3; i < fv.length; i++) {
                        SummaSchemeValue cp = {};
                        summa_scheme_value_copy(&cp, fv.ptrs[i]);
                        summa_list_push(cmd_vec, &cp);
                    }
                    summa_scheme_form_view_dispose(&fv);

                    /* Pack persistent meta info in a 4-elem vector in `f->a`: [vnames_vec, steps_vec, test_vec,
                     * cmd_vec] Store outer_env in closure box in `f->b`! */
                    const SummaList vvec = summa_scheme_list_make_with_capacity(nvars);
                    for (size_t i = 0; i < nvars; i++) {
                        summa_list_push(vvec, &vnames.value[i]);
                    }
                    vnames.length = 0;
                    summa_list_dispose(&vnames);

                    const SummaList svec = summa_scheme_list_make_with_capacity(nvars);
                    for (size_t i = 0; i < nvars; i++) {
                        summa_list_push(svec, &steps.value[i]);
                    }
                    steps.length = 0;
                    summa_list_dispose(&steps);

                    const SummaList  meta = summa_scheme_list_make_with_capacity(4);
                    SummaSchemeValue m0 = summa_make_scheme_vector(vvec), m1 = summa_make_scheme_vector(svec),
                                     m2 = summa_make_scheme_vector(test_vec), m3 = summa_make_scheme_vector(cmd_vec);
                    summa_list_push(meta, &m0);
                    summa_list_push(meta, &m1);
                    summa_list_push(meta, &m2);
                    summa_list_push(meta, &m3);

                    const SummaSchemeContFrame df =
                        summa_scheme_cont_frame_make(SUMMA_CONT_DO_INIT, k, cur_env, winds, params, handlers);
                    df->a = summa_make_scheme_vector(meta);
                    df->b = summa_make_scheme_closure(
                        SUMMA_SCHEME_SYMBOL_LAMBDA, nullptr, nullptr, summa_scheme_environment_acquire(cur_env));
                    summa_scheme_rc_release(k);
                    k = df;

                    if (nvars == 0) {
                        summa_list_dispose(&inits);
                        df->kind                          = SUMMA_CONT_DO_TEST;
                        const SummaSchemeEnvironment ienv = summa_scheme_environment_make_with_capacity(cur_env, 0);
                        summa_scheme_environment_release(df->env);
                        df->env = summa_scheme_environment_acquire(ienv);
                        summa_scheme_environment_release(cur_env);
                        cur_env             = ienv;
                        SummaSchemeValue te = {};
                        summa_scheme_value_copy(&te, &test_vec->value[0]);
                        summa_scheme_value_free(&cur_expr);
                        cur_expr = te;
                        continue;
                    }

                    df->list0 = inits;
                    summa_list_init_with_capacity(&df->list1, nvars);
                    df->idx             = 0;
                    SummaSchemeValue fi = {};
                    summa_scheme_value_copy(&fi, &df->list0.value[0]);
                    summa_scheme_value_free(&cur_expr);
                    cur_expr = fi;
                    continue;
                }
                case SUMMA_SYNTAX_DELAY:
                case SUMMA_SYNTAX_DELAY_FORCE: {
                    const bool is_df = (sid == (int)SUMMA_SYNTAX_DELAY_FORCE);
                    if (fv.length != 2u) {
                        summa_scheme_form_view_dispose(&fv);
                        snprintf(ERROR_MESSAGE,
                                 ERROR_MESSAGE_LENGTH,
                                 "%s - expects (%s expr)",
                                 is_df ? "delay-force" : "delay",
                                 is_df ? "delay-force" : "delay");
                        result_err = summa_make_error(ERROR_MESSAGE);
                        goto raise_err_label;
                    }
                    const SummaSchemeValue thunk =
                        summa_scheme_make_closure_from_expr(cur_env, SUMMA_SCHEME_SYMBOL_LAMBDA, fv.ptrs[1]);
                    summa_scheme_form_view_dispose(&fv);
                    const SummaSchemePromise p = summa_scheme_promise_make(false, is_df, thunk);
                    summa_scheme_value_free(&cur_val);
                    cur_val    = (SummaSchemeValue){.type = SummaSchemePromiseType, .value.promise = p};
                    evaluating = false;
                    continue;
                }
                case SUMMA_SYNTAX_PARAMETERIZE: {
                    if (fv.length < 3u) {
                        summa_scheme_form_view_dispose(&fv);
                        result_err =
                            summa_make_error("parameterize - expects (parameterize ((param val) ...) body ...)");
                        goto raise_err_label;
                    }
                    SummaSchemeFormView cv = {};
                    result_err             = summa_scheme_flatten_list_view(fv.ptrs[1],
                                                                            &cv,
                                                                            nullptr,
                                                                            "parameterize - circular bindings",
                                                                            "parameterize - bindings must be a list");
                    if (result_err.had) {
                        summa_scheme_form_view_dispose(&fv);
                        goto raise_err_label;
                    }
                    const size_t cn  = cv.length;
                    SummaList_t  pes = {}, ves = {};
                    summa_list_init_with_capacity(&pes, cn);
                    summa_list_init_with_capacity(&ves, cn);
                    for (size_t i = 0; i < cn && !result_err.had; i++) {
                        SummaSchemeFormView cl = {};
                        result_err =
                            summa_scheme_flatten_list_view(cv.ptrs[i],
                                                           &cl,
                                                           nullptr,
                                                           "parameterize - circular clause",
                                                           "parameterize - each clause must be (param value)");
                        if (!result_err.had) {
                            if (cl.length != 2u) {
                                result_err = summa_make_error("parameterize - each clause must be (param value)");
                            } else {
                                SummaSchemeValue pcp = {}, vcp = {};
                                summa_scheme_value_copy(&pcp, cl.ptrs[0]);
                                summa_scheme_value_copy(&vcp, cl.ptrs[1]);
                                summa_list_push(&pes, &pcp);
                                summa_list_push(&ves, &vcp);
                            }
                            summa_scheme_form_view_dispose(&cl);
                        }
                    }
                    summa_scheme_form_view_dispose(&cv);
                    if (result_err.had) {
                        summa_scheme_form_view_dispose(&fv);
                        summa_scheme_free_values(pes.value, pes.length);
                        summa_list_dispose(&pes);
                        summa_scheme_free_values(ves.value, ves.length);
                        summa_list_dispose(&ves);
                        goto raise_err_label;
                    }
                    const SummaList bvec = summa_scheme_list_make_with_capacity(fv.length - 2u);
                    for (size_t i = 2; i < fv.length; i++) {
                        SummaSchemeValue cp = {};
                        summa_scheme_value_copy(&cp, fv.ptrs[i]);
                        summa_list_push(bvec, &cp);
                    }
                    summa_scheme_form_view_dispose(&fv);

                    if (cn == 0) {
                        const SummaSchemeEnvironment frame = summa_scheme_environment_make_with_capacity(cur_env, 0);
                        summa_list_dispose(&pes);
                        summa_list_dispose(&ves);
                        result_err = summa_scheme_enter_body(frame,
                                                             bvec->value,
                                                             bvec->length,
                                                             &k,
                                                             winds,
                                                             params,
                                                             handlers,
                                                             &cur_env,
                                                             &cur_expr,
                                                             &evaluating);
                        summa_scheme_list_release(bvec);
                        summa_scheme_environment_release(frame);
                        if (result_err.had) {
                            goto raise_err_label;
                        }
                        continue;
                    }
                    if (k && k->depth + SUMMA_SCHEME_DEPTH >= SUMMA_SCHEME_MAX_DEPTH) {
                        summa_scheme_list_release(bvec);
                        summa_scheme_free_values(pes.value, pes.length);
                        summa_list_dispose(&pes);
                        summa_scheme_free_values(ves.value, ves.length);
                        summa_list_dispose(&ves);
                        result_err = summa_make_error("summa_scheme_evaluate - recursion limit exceeded (non-tail "
                                                      "recursion needs a C frame per level)");
                        goto cleanup_exit;
                    }

                    const SummaSchemeContFrame pf =
                        summa_scheme_cont_frame_make(SUMMA_CONT_PARAM_EVAL, k, cur_env, winds, params, handlers);
                    pf->substate = 0;
                    pf->idx      = 0;
                    pf->b        = summa_make_scheme_vector(bvec);
                    pf->list0    = pes;
                    pf->list1    = ves;
                    summa_list_init_with_capacity(&pf->list2, cn * 2u);
                    summa_scheme_rc_release(k);
                    k = pf;

                    SummaSchemeValue first_p = {};
                    summa_scheme_value_copy(&first_p, &pf->list0.value[0]);
                    summa_scheme_value_free(&cur_expr);
                    cur_expr = first_p;
                    continue;
                }
                case SUMMA_SYNTAX_GUARD: {
                    if (fv.length < 3u) {
                        summa_scheme_form_view_dispose(&fv);
                        result_err = summa_make_error("guard - expects (guard (var clause ...) body ...)");
                        goto raise_err_label;
                    }
                    SummaSchemeFormView gv = {};
                    result_err             = summa_scheme_flatten_list_view(
                        fv.ptrs[1], &gv, nullptr, "guard - circular clause list", "guard - expects (var clause ...)");
                    if (result_err.had) {
                        summa_scheme_form_view_dispose(&fv);
                        goto raise_err_label;
                    }
                    if (gv.length < 1u || !summa_scheme_is_id(gv.ptrs[0])) {
                        summa_scheme_form_view_dispose(&gv);
                        summa_scheme_form_view_dispose(&fv);
                        result_err = summa_make_error("guard - variable must be a symbol");
                        goto raise_err_label;
                    }
                    if (k && k->depth + SUMMA_SCHEME_DEPTH >= SUMMA_SCHEME_MAX_DEPTH) {
                        summa_scheme_form_view_dispose(&gv);
                        summa_scheme_form_view_dispose(&fv);
                        result_err = summa_make_error("summa_scheme_evaluate - recursion limit exceeded (non-tail "
                                                      "recursion needs a C frame per level)");
                        goto cleanup_exit;
                    }

                    const SummaSchemeContFrame gf =
                        summa_scheme_cont_frame_make(SUMMA_CONT_GUARD_BODY, k, cur_env, winds, params, handlers);
                    gf->a = (SummaSchemeValue){
                        .type         = SummaSchemeSymbolType,
                        .value.symbol = {.value = summa_scheme_id_sym(gv.ptrs[0]),
                                         .mark  = summa_scheme_id_mark(gv.ptrs[0])},
                    };
                    summa_list_init_with_capacity(&gf->list0, gv.length - 1u);
                    for (size_t i = 1; i < gv.length; i++) {
                        SummaSchemeValue cp = {};
                        summa_scheme_value_copy(&cp, gv.ptrs[i]);
                        summa_list_push(&gf->list0, &cp);
                    }
                    summa_scheme_form_view_dispose(&gv);

                    const SummaSchemeContinuation gk   = summa_scheme_cont_make(gf, winds, params, handlers);
                    const SummaList               hpay = summa_scheme_list_make_with_capacity(1);
                    SummaSchemeValue gk_val = {.type = SummaSchemeContinuationType, .value.continuation = gk};
                    summa_list_push(hpay, &gk_val);
                    const SummaSchemeValue gproc =
                        summa_scheme_make_role_proc(SUMMA_SCHEME_SYMBOL_LAMBDA, SUMMA_SCHEME_PROC_GUARD_HANDLER, hpay);

                    summa_scheme_rc_release(k);
                    k = gf;

                    const SummaSchemeHandlerNode nh = summa_scheme_handler_push(handlers, gproc);
                    summa_scheme_rc_release(handlers);
                    handlers = nh;

                    SummaList_t body_e = {};
                    summa_list_init_with_capacity(&body_e, fv.length - 2u);
                    for (size_t i = 2; i < fv.length; i++) {
                        SummaSchemeValue cp = {};
                        summa_scheme_value_copy(&cp, fv.ptrs[i]);
                        summa_list_push(&body_e, &cp);
                    }
                    summa_scheme_form_view_dispose(&fv);
                    result_err = summa_scheme_enter_sequence(cur_env,
                                                             body_e.value,
                                                             body_e.length,
                                                             &k,
                                                             winds,
                                                             params,
                                                             handlers,
                                                             &cur_env,
                                                             &cur_expr,
                                                             &evaluating);
                    summa_scheme_free_values(body_e.value, body_e.length);
                    summa_list_dispose(&body_e);
                    if (result_err.had) {
                        goto raise_err_label;
                    }
                    continue;
                }
                case SUMMA_SYNTAX_DEFINE_RECORD_TYPE: {
                    if (cur_env->immutable) {
                        summa_scheme_form_view_dispose(&fv);
                        result_err = summa_make_error("define-record-type - cannot define in immutable environment");
                        goto raise_err_label;
                    }
                    result_err = summa_scheme_define_record_type_exec(cur_env, &fv);
                    summa_scheme_form_view_dispose(&fv);
                    if (result_err.had) {
                        goto raise_err_label;
                    }
                    summa_scheme_value_free(&cur_val);
                    cur_val    = summa_scheme_unspecified();
                    evaluating = false;
                    continue;
                }
                case SUMMA_SYNTAX_DEFINE_SYNTAX: {
                    if (cur_env->immutable) {
                        summa_scheme_form_view_dispose(&fv);
                        result_err = summa_make_error("define-syntax - cannot define in immutable environment");
                        goto raise_err_label;
                    }
                    summa_scheme_value_free(&cur_val);
                    result_err = summa_scheme_special_define_syntax(cur_env, &fv, &cur_val);
                    summa_scheme_form_view_dispose(&fv);
                    if (result_err.had) {
                        goto raise_err_label;
                    }
                    evaluating = false;
                    continue;
                }
                case SUMMA_SYNTAX_COND_EXPAND: {
                    SummaList_t forms = {};
                    summa_list_init_with_capacity(&forms, 0);
                    result_err =
                        summa_scheme_select_cond_expand(cur_env, summa_scheme_env_get_registry(cur_env), &fv, &forms);
                    summa_scheme_form_view_dispose(&fv);
                    if (!result_err.had) {
                        if (forms.length == 0) {
                            summa_scheme_value_free(&cur_val);
                            cur_val    = summa_scheme_unspecified();
                            evaluating = false;
                        } else {
                            result_err = summa_scheme_enter_sequence(cur_env,
                                                                     forms.value,
                                                                     forms.length,
                                                                     &k,
                                                                     winds,
                                                                     params,
                                                                     handlers,
                                                                     &cur_env,
                                                                     &cur_expr,
                                                                     &evaluating);
                        }
                    }
                    summa_scheme_free_values(forms.value, forms.length);
                    summa_list_dispose(&forms);
                    if (result_err.had) {
                        goto raise_err_label;
                    }
                    continue;
                }
                case SUMMA_SYNTAX_INCLUDE:
                case SUMMA_SYNTAX_INCLUDE_CI: {
                    const bool  ci      = (sid == (int)SUMMA_SYNTAX_INCLUDE_CI);
                    const char* op_name = ci ? "include-ci" : "include";
                    SummaList_t datums  = {};
                    summa_list_init_with_capacity(&datums, 0);
                    result_err = summa_scheme_read_include_list(op_name, ci, nullptr, &fv, 1u, &datums);
                    summa_scheme_form_view_dispose(&fv);
                    if (!result_err.had) {
                        if (datums.length == 0) {
                            summa_scheme_value_free(&cur_val);
                            cur_val    = summa_scheme_unspecified();
                            evaluating = false;
                        } else {
                            result_err = summa_scheme_enter_sequence(cur_env,
                                                                     datums.value,
                                                                     datums.length,
                                                                     &k,
                                                                     winds,
                                                                     params,
                                                                     handlers,
                                                                     &cur_env,
                                                                     &cur_expr,
                                                                     &evaluating);
                        }
                    }
                    summa_scheme_free_values(datums.value, datums.length);
                    summa_list_dispose(&datums);
                    if (result_err.had) {
                        goto raise_err_label;
                    }
                    continue;
                }
                case SUMMA_SYNTAX_DEFINE_LIBRARY: {
                    result_err = summa_scheme_define_library_exec(cur_env, &fv);
                    summa_scheme_form_view_dispose(&fv);
                    if (result_err.had) {
                        goto raise_err_label;
                    }
                    summa_scheme_value_free(&cur_val);
                    cur_val    = summa_scheme_unspecified();
                    evaluating = false;
                    continue;
                }
                case SUMMA_SYNTAX_IMPORT: {
                    if (fv.length < 2u) {
                        summa_scheme_form_view_dispose(&fv);
                        result_err = summa_make_error("import - expects at least one import set");
                        goto raise_err_label;
                    }
                    SummaList_t sets = {};
                    summa_list_init_with_capacity(&sets, fv.length - 1u);
                    for (size_t i = 1; i < fv.length; i++) {
                        SummaSchemeValue cp = {};
                        summa_scheme_value_copy(&cp, fv.ptrs[i]);
                        summa_list_push(&sets, &cp);
                    }
                    summa_scheme_form_view_dispose(&fv);
                    result_err = summa_scheme_apply_import_sets(
                        cur_env, summa_scheme_env_get_registry(cur_env), sets.value, sets.length);
                    summa_scheme_free_values(sets.value, sets.length);
                    summa_list_dispose(&sets);
                    if (result_err.had) {
                        goto raise_err_label;
                    }
                    summa_scheme_value_free(&cur_val);
                    cur_val    = summa_scheme_unspecified();
                    evaluating = false;
                    continue;
                }
                case SUMMA_SYNTAX_LET_SYNTAX:
                case SUMMA_SYNTAX_LETREC_SYNTAX: {
                    const bool is_rec = (sid == (int)SUMMA_SYNTAX_LETREC_SYNTAX);
                    if (fv.length < 3u) {
                        summa_scheme_form_view_dispose(&fv);
                        result_err = summa_make_error(
                            is_rec ? "letrec-syntax - expects (letrec-syntax ((kw (syntax-rules ...)) ...) body ...)"
                                   : "let-syntax - expects (let-syntax ((kw (syntax-rules ...)) ...) body ...)");
                        goto raise_err_label;
                    }
                    SummaSchemeFormView specs_v = {};
                    result_err                  = summa_scheme_flatten_list_view(fv.ptrs[1],
                                                                                 &specs_v,
                                                                                 nullptr,
                                                                                 "let-syntax - circular bindings",
                                                                                 "let-syntax - invalid bindings");
                    if (result_err.had) {
                        summa_scheme_form_view_dispose(&fv);
                        goto raise_err_label;
                    }
                    const size_t                 cn        = specs_v.length;
                    const SummaSchemeEnvironment m_env     = summa_scheme_environment_make_with_capacity(cur_env, cn);
                    const SummaSchemeEnvironment parse_env = is_rec ? m_env : cur_env;
                    for (size_t i = 0; i < cn && !result_err.had; i++) {
                        SummaSchemeFormView sp = {};
                        result_err = summa_scheme_flatten_list_view(specs_v.ptrs[i],
                                                                    &sp,
                                                                    nullptr,
                                                                    "let-syntax - circular binding",
                                                                    "let-syntax - binding must be (kw spec)");
                        if (!result_err.had) {
                            if (sp.length != 2u || !summa_scheme_is_id(sp.ptrs[0])) {
                                result_err = summa_make_error("let-syntax - binding must be (keyword transformer)");
                            } else {
                                SummaSchemeValue syn_v = {};
                                result_err             = summa_scheme_parse_syntax_rules(
                                    parse_env, summa_scheme_id_sym(sp.ptrs[0]), sp.ptrs[1], &syn_v);
                                if (!result_err.had) {
                                    summa_scheme_environment_set_id(m_env, sp.ptrs[0], syn_v);
                                }
                            }
                            summa_scheme_form_view_dispose(&sp);
                        }
                    }
                    summa_scheme_form_view_dispose(&specs_v);
                    if (result_err.had) {
                        summa_scheme_environment_release(m_env);
                        summa_scheme_form_view_dispose(&fv);
                        goto raise_err_label;
                    }
                    SummaList_t body = {};
                    summa_list_init_with_capacity(&body, fv.length - 2u);
                    for (size_t i = 2; i < fv.length; i++) {
                        SummaSchemeValue cp = {};
                        summa_scheme_value_copy(&cp, fv.ptrs[i]);
                        summa_list_push(&body, &cp);
                    }
                    summa_scheme_form_view_dispose(&fv);
                    result_err = summa_scheme_enter_body(
                        m_env, body.value, body.length, &k, winds, params, handlers, &cur_env, &cur_expr, &evaluating);
                    summa_scheme_free_values(body.value, body.length);
                    summa_list_dispose(&body);
                    summa_scheme_environment_release(m_env);
                    if (result_err.had) {
                        goto raise_err_label;
                    }
                    continue;
                }
                case SUMMA_SYNTAX_SYNTAX_ERROR: {
                    if (fv.length < 2u || fv.ptrs[1]->type != SummaSchemeStringType) {
                        summa_scheme_form_view_dispose(&fv);
                        result_err = summa_make_error("syntax-error - expects (syntax-error message obj ...)");
                        goto raise_err_label;
                    }
                    SummaSchemeValue irrs = summa_make_scheme_null();
                    for (size_t i = fv.length; i > 2u; i--) {
                        SummaSchemeValue s = {};
                        summa_scheme_strip_syntax(fv.ptrs[i - 1u], &s);
                        irrs = summa_scheme_pair_make(s, irrs);
                    }
                    const SummaSchemeErrorObj eo =
                        summa_scheme_make_error_obj(SUMMA_ERR_GENERAL, fv.ptrs[1]->value.string.value->value, irrs);
                    summa_scheme_form_view_dispose(&fv);
                    summa_scheme_value_free(&cur_val);
                    cur_val = (SummaSchemeValue){.type = SummaSchemeErrorObjType, .value.error_obj = eo};
                    goto raise_val_noncont_label;
                }
                default: {
                    summa_scheme_form_view_dispose(&fv);
                    snprintf(ERROR_MESSAGE,
                             ERROR_MESSAGE_LENGTH,
                             "Syntax keyword used in invalid position: %.900s",
                             summa_scheme_id_sym(head_node)->value);
                    result_err = summa_make_error(ERROR_MESSAGE);
                    goto raise_err_label;
                }
                }
            }

            macro_steps = 0;

            /* Normal procedure call: validate proper list upfront */
            size_t argc_all = 0;
            result_err      = summa_scheme_proper_list_check(
                &cur_expr, "Circular list in expression position", "Improper list in expression position", &argc_all);
            if (result_err.had) {
                goto raise_err_label;
            }

            /* Fast path: head resolves directly (identifier), AND all operands are atoms/identifiers */
            if (summa_scheme_is_id(head_node)) {
                SummaSchemeValue head_val = {};
                result_err                = summa_scheme_eval_atom(cur_env, head_node, &head_val);
                if (result_err.had) {
                    goto raise_err_label;
                }
                if (!summa_scheme_is_callable(&head_val)) {
                    result_err = summa_scheme_wrong_type_to_apply(&head_val);
                    summa_scheme_value_free(&head_val);
                    goto raise_err_label;
                }

                bool                    any_pair = false;
                const SummaSchemeValue* ap       = &cur_expr.value.pair->cdr;
                while (ap->type == SummaSchemePairType && ap->value.pair) {
                    if (ap->value.pair->car.type == SummaSchemePairType) {
                        any_pair = true;
                        break;
                    }
                    ap = &ap->value.pair->cdr;
                }
                if (!any_pair) {
                    summa_list_init_with_capacity(&call_args, argc_all - 1u);
                    ap = &cur_expr.value.pair->cdr;
                    while (ap->type == SummaSchemePairType && ap->value.pair) {
                        SummaSchemeValue av = {};
                        result_err          = summa_scheme_eval_atom(cur_env, &ap->value.pair->car, &av);
                        if (result_err.had) {
                            summa_scheme_argument_list_dispose(&call_args);
                            summa_scheme_value_free(&head_val);
                            goto raise_err_label;
                        }
                        summa_list_push(&call_args, &av);
                        ap = &ap->value.pair->cdr;
                    }
                    cur_proc = head_val;
                    do_apply = true;
                    continue;
                }

                if (k && k->depth + SUMMA_SCHEME_DEPTH >= SUMMA_SCHEME_MAX_DEPTH) {
                    summa_scheme_value_free(&head_val);
                    result_err = summa_make_error("summa_scheme_evaluate - recursion limit exceeded (non-tail "
                                                  "recursion needs a C frame per level)");
                    goto cleanup_exit;
                }
                const SummaSchemeContFrame cf =
                    summa_scheme_cont_frame_make(SUMMA_CONT_CALL, k, cur_env, winds, params, handlers);
                cf->flag = true;
                cf->a    = head_val;
                summa_list_init_with_capacity(&cf->list0, argc_all - 1u);
                const SummaSchemePair first_arg_pair = cur_expr.value.pair->cdr.value.pair;
                summa_scheme_value_copy(&cf->b, &first_arg_pair->cdr);
                SummaSchemeValue first_arg = {};
                summa_scheme_value_copy(&first_arg, &first_arg_pair->car);
                summa_scheme_rc_release(k);
                k = cf;
                summa_scheme_value_free(&cur_expr);
                cur_expr = first_arg;
                continue;
            }

            /* Compound head expression: push CONT_CALL with flag = false */
            if (k && k->depth + SUMMA_SCHEME_DEPTH >= SUMMA_SCHEME_MAX_DEPTH) {
                result_err = summa_make_error(
                    "summa_scheme_evaluate - recursion limit exceeded (non-tail recursion needs a C frame per level)");
                goto cleanup_exit;
            }
            const SummaSchemeContFrame cf =
                summa_scheme_cont_frame_make(SUMMA_CONT_CALL, k, cur_env, winds, params, handlers);
            cf->flag = false;
            summa_list_init_with_capacity(&cf->list0, argc_all - 1u);
            summa_scheme_value_copy(&cf->b, &cur_expr.value.pair->cdr);
            SummaSchemeValue head_e = {};
            summa_scheme_value_copy(&head_e, head_node);
            summa_scheme_rc_release(k);
            k = cf;
            summa_scheme_value_free(&cur_expr);
            cur_expr = head_e;
            continue;
        }

        /* ── Deliver `cur_val` to continuation `k` (`evaluating == false`) ── */
        if (!k) {
            summa_scheme_value_copy(out, &cur_val);
            goto cleanup_exit;
        }

        switch (k->kind) {
        case SUMMA_CONT_SEQUENCE: {
            SummaSchemeContFrame f = summa_scheme_cont_frame_cow(&k);
            const size_t         i = f->idx++;
            const size_t         n = f->list0.length;
            if (i + 1u == n) {
                SummaSchemeValue last = {};
                summa_scheme_value_copy(&last, &f->list0.value[i]);
                const SummaSchemeEnvironment e    = summa_scheme_environment_acquire(f->env);
                const SummaSchemeContFrame   next = summa_scheme_rc_retain(f->next);
                summa_scheme_rc_release(k);
                k = next;
                summa_scheme_environment_release(cur_env);
                cur_env = e;
                summa_scheme_value_free(&cur_expr);
                cur_expr   = last;
                evaluating = true;
            } else {
                SummaSchemeValue nx = {};
                summa_scheme_value_copy(&nx, &f->list0.value[i]);
                const SummaSchemeEnvironment e = summa_scheme_environment_acquire(f->env);
                summa_scheme_environment_release(cur_env);
                cur_env = e;
                summa_scheme_value_free(&cur_expr);
                cur_expr   = nx;
                evaluating = true;
            }
            continue;
        }
        case SUMMA_CONT_IF: {
            result_err = summa_scheme_require_single_value(&cur_val);
            if (result_err.had) {
                goto raise_err_label;
            }
            const bool truthy = summa_scheme_truthy(&cur_val);
            if (k->substate != 0) {
                /* when (1) / unless (2) */
                const bool run = (k->substate == 1u) ? truthy : !truthy;
                if (!run) {
                    const SummaSchemeContFrame next = summa_scheme_rc_retain(k->next);
                    summa_scheme_rc_release(k);
                    k = next;
                    summa_scheme_value_free(&cur_val);
                    cur_val = summa_scheme_unspecified();
                    continue;
                }
                const SummaList              bvec = summa_scheme_list_retain(k->a.value.vector.value);
                const SummaSchemeEnvironment e    = summa_scheme_environment_acquire(k->env);
                const SummaSchemeContFrame   next = summa_scheme_rc_retain(k->next);
                summa_scheme_rc_release(k);
                k          = next;
                result_err = summa_scheme_enter_sequence(
                    e, bvec->value, bvec->length, &k, winds, params, handlers, &cur_env, &cur_expr, &evaluating);
                summa_scheme_list_release(bvec);
                summa_scheme_environment_release(e);
                if (result_err.had) {
                    goto raise_err_label;
                }
                continue;
            }
            if (!truthy && !k->flag) {
                const SummaSchemeContFrame next = summa_scheme_rc_retain(k->next);
                summa_scheme_rc_release(k);
                k = next;
                summa_scheme_value_free(&cur_val);
                cur_val = summa_scheme_unspecified();
                continue;
            }
            SummaSchemeValue branch = {};
            summa_scheme_value_copy(&branch, truthy ? &k->a : &k->b);
            const SummaSchemeEnvironment e    = summa_scheme_environment_acquire(k->env);
            const SummaSchemeContFrame   next = summa_scheme_rc_retain(k->next);
            summa_scheme_rc_release(k);
            k = next;
            summa_scheme_environment_release(cur_env);
            cur_env = e;
            summa_scheme_value_free(&cur_expr);
            cur_expr   = branch;
            evaluating = true;
            continue;
        }
        case SUMMA_CONT_DEFINE_VAR: {
            result_err = summa_scheme_require_single_value(&cur_val);
            if (result_err.had) {
                goto raise_err_label;
            }
            SummaSchemeValue v = {};
            summa_scheme_value_copy(&v, &cur_val);
            summa_scheme_environment_set_id(k->env, &k->a, v);
            const SummaSchemeSymbolName nm   = summa_scheme_id_sym(&k->a);
            const SummaSchemeContFrame  next = summa_scheme_rc_retain(k->next);
            summa_scheme_rc_release(k);
            k = next;
            summa_scheme_value_free(&cur_val);
            cur_val = summa_make_scheme_symbol_name(nm);
            continue;
        }
        case SUMMA_CONT_DEFINE_VALUES: {
            const SummaList              spec = k->a.value.vector.value;
            const SummaSchemeEnvironment e    = k->env;
            (void)spec;
            result_err = summa_scheme_cek_bind_formals_spec(e, "define-values", &k->a, &cur_val);
            if (result_err.had) {
                goto raise_err_label;
            }
            const SummaSchemeContFrame next = summa_scheme_rc_retain(k->next);
            summa_scheme_rc_release(k);
            k = next;
            summa_scheme_value_free(&cur_val);
            cur_val = summa_scheme_unspecified();
            continue;
        }
        case SUMMA_CONT_BODY_DEFINE_STEP: {
            SummaSchemeContFrame    f   = summa_scheme_cont_frame_cow(&k);
            const size_t            idx = f->idx;
            const SummaSchemeValue* sp  = &f->list2.value[idx];
            if (summa_scheme_is_id(sp)) {
                result_err = summa_scheme_require_single_value(&cur_val);
                if (result_err.had) {
                    goto raise_err_label;
                }
                SummaSchemeValue cp = {};
                summa_scheme_value_copy(&cp, &cur_val);
                summa_scheme_environment_set_id(f->env, sp, cp);
            } else {
                result_err = summa_scheme_cek_bind_formals_spec(f->env, "define-values", sp, &cur_val);
                if (result_err.had) {
                    goto raise_err_label;
                }
            }
            f->idx++;
            if (f->idx < f->list0.length) {
                SummaSchemeValue next_rhs = {};
                summa_scheme_value_copy(&next_rhs, &f->list0.value[f->idx]);
                const SummaSchemeEnvironment e = summa_scheme_environment_acquire(f->env);
                summa_scheme_environment_release(cur_env);
                cur_env = e;
                summa_scheme_value_free(&cur_expr);
                cur_expr   = next_rhs;
                evaluating = true;
                continue;
            }
            const SummaSchemeEnvironment e    = summa_scheme_environment_acquire(f->env);
            SummaList_t                  bseq = {};
            summa_list_init_with_capacity(&bseq, f->list1.length);
            for (size_t i = 0; i < f->list1.length; i++) {
                SummaSchemeValue cp = {};
                summa_scheme_value_copy(&cp, &f->list1.value[i]);
                summa_list_push(&bseq, &cp);
            }
            const SummaSchemeContFrame next = summa_scheme_rc_retain(f->next);
            summa_scheme_rc_release(k);
            k          = next;
            result_err = summa_scheme_enter_sequence(
                e, bseq.value, bseq.length, &k, winds, params, handlers, &cur_env, &cur_expr, &evaluating);
            summa_scheme_free_values(bseq.value, bseq.length);
            summa_list_dispose(&bseq);
            summa_scheme_environment_release(e);
            if (result_err.had) {
                goto raise_err_label;
            }
            continue;
        }
        case SUMMA_CONT_SET: {
            result_err = summa_scheme_require_single_value(&cur_val);
            if (result_err.had) {
                goto raise_err_label;
            }
            SummaSchemeValue cp = {};
            summa_scheme_value_copy(&cp, &cur_val);
            result_err = summa_scheme_environment_assign_id(k->env, &k->a, cp);
            if (result_err.had) {
                summa_scheme_value_free(&cp);
                goto raise_err_label;
            }
            const SummaSchemeContFrame next = summa_scheme_rc_retain(k->next);
            summa_scheme_rc_release(k);
            k = next;
            summa_scheme_value_free(&cur_val);
            cur_val = summa_scheme_unspecified();
            continue;
        }
        case SUMMA_CONT_CALL: {
            result_err = summa_scheme_require_single_value(&cur_val);
            if (result_err.had) {
                goto raise_err_label;
            }
            SummaSchemeContFrame f = summa_scheme_cont_frame_cow(&k);
            if (!f->flag) {
                if (!summa_scheme_is_callable(&cur_val)) {
                    result_err = summa_scheme_wrong_type_to_apply(&cur_val);
                    goto raise_err_label;
                }
                f->flag = true;
                summa_scheme_value_free(&f->a);
                summa_scheme_value_copy(&f->a, &cur_val);
            } else {
                SummaSchemeValue cp = {};
                summa_scheme_value_copy(&cp, &cur_val);
                summa_list_push(&f->list0, &cp);
            }
            if (f->b.type == SummaSchemePairType && f->b.value.pair) {
                const SummaSchemePair ap = f->b.value.pair;
                SummaSchemeValue      nx = {};
                summa_scheme_value_copy(&nx, &ap->car);
                SummaSchemeValue nx_rem = {};
                summa_scheme_value_copy(&nx_rem, &ap->cdr);
                summa_scheme_value_free(&f->b);
                f->b                           = nx_rem;
                const SummaSchemeEnvironment e = summa_scheme_environment_acquire(f->env);
                summa_scheme_environment_release(cur_env);
                cur_env = e;
                summa_scheme_value_free(&cur_expr);
                cur_expr   = nx;
                evaluating = true;
                continue;
            }
            summa_scheme_value_copy(&cur_proc, &f->a);
            call_args                         = f->list0;
            f->list0                          = (SummaList_t){.element_size = sizeof(SummaSchemeValue)};
            const SummaSchemeEnvironment e    = summa_scheme_environment_acquire(f->env);
            const SummaSchemeContFrame   next = summa_scheme_rc_retain(f->next);
            summa_scheme_rc_release(k);
            k = next;
            summa_scheme_environment_release(cur_env);
            cur_env = e;
            goto apply_proc_label;
        }
        case SUMMA_CONT_LET_INIT: {
            result_err = summa_scheme_require_single_value(&cur_val);
            if (result_err.had) {
                goto raise_err_label;
            }
            SummaSchemeContFrame           f   = summa_scheme_cont_frame_cow(&k);
            const SummaSchemeBuiltinFormId fid = (SummaSchemeBuiltinFormId)f->substate;
            const size_t                   cn  = f->list0.length;
            if (fid == SUMMA_SYNTAX_LET_STAR) {
                const SummaSchemeEnvironment child = summa_scheme_environment_make_with_capacity(f->env, 1);
                SummaSchemeValue             cp    = {};
                summa_scheme_value_copy(&cp, &cur_val);
                summa_scheme_environment_set_id(child, &f->list1.value[f->idx], cp);
                summa_scheme_environment_release(f->env);
                f->env = child;
            } else if (fid == SUMMA_SYNTAX_LETREC_STAR) {
                SummaSchemeValue cp = {};
                summa_scheme_value_copy(&cp, &cur_val);
                summa_scheme_environment_set_id(f->env, &f->list1.value[f->idx], cp);
            } else {
                SummaSchemeValue cp = {};
                summa_scheme_value_copy(&cp, &cur_val);
                summa_list_push(&f->list2, &cp);
            }
            f->idx++;
            if (f->idx < cn) {
                SummaSchemeValue nx = {};
                summa_scheme_value_copy(&nx, &f->list0.value[f->idx]);
                const SummaSchemeEnvironment e = summa_scheme_environment_acquire(f->env);
                summa_scheme_environment_release(cur_env);
                cur_env = e;
                summa_scheme_value_free(&cur_expr);
                cur_expr   = nx;
                evaluating = true;
                continue;
            }

            SummaSchemeEnvironment body_env = nullptr;
            if (fid == SUMMA_SYNTAX_LET) {
                body_env = summa_scheme_environment_make_with_capacity(f->env, cn);
                for (size_t i = 0; i < cn; i++) {
                    SummaSchemeValue cp = {};
                    summa_scheme_value_copy(&cp, &f->list2.value[i]);
                    summa_scheme_environment_set_id(body_env, &f->list1.value[i], cp);
                }
            } else if (fid == SUMMA_SYNTAX_LETREC) {
                body_env = summa_scheme_environment_acquire(f->env);
                for (size_t i = 0; i < cn; i++) {
                    SummaSchemeValue cp = {};
                    summa_scheme_value_copy(&cp, &f->list2.value[i]);
                    summa_scheme_environment_set_id(body_env, &f->list1.value[i], cp);
                }
            } else {
                body_env = summa_scheme_environment_acquire(f->env);
            }
            const SummaList            bvec = summa_scheme_list_retain(f->a.value.vector.value);
            const SummaSchemeContFrame next = summa_scheme_rc_retain(f->next);
            summa_scheme_rc_release(k);
            k          = next;
            result_err = summa_scheme_enter_body(
                body_env, bvec->value, bvec->length, &k, winds, params, handlers, &cur_env, &cur_expr, &evaluating);
            summa_scheme_list_release(bvec);
            summa_scheme_environment_release(body_env);
            if (result_err.had) {
                goto raise_err_label;
            }
            continue;
        }
        case SUMMA_CONT_LET_VALUES: {
            SummaSchemeContFrame f  = summa_scheme_cont_frame_cow(&k);
            const size_t         cn = f->list0.length;
            if (f->flag) {
                const SummaList sp    = f->list1.value[f->idx].value.vector.value;
                const size_t    slots = sp->length - 1u + (sp->value[0].type == SummaSchemeSymbolType ? 1u : 0u);
                const SummaSchemeEnvironment child = summa_scheme_environment_make_with_capacity(f->env, slots);
                result_err =
                    summa_scheme_cek_bind_formals_spec(child, "let*-values", &f->list1.value[f->idx], &cur_val);
                if (result_err.had) {
                    summa_scheme_environment_release(child);
                    goto raise_err_label;
                }
                summa_scheme_environment_release(f->env);
                f->env = child;
            } else {
                SummaSchemeValue cp = {};
                summa_scheme_value_copy(&cp, &cur_val);
                summa_list_push(&f->list2, &cp);
            }
            f->idx++;
            if (f->idx < cn) {
                SummaSchemeValue nx = {};
                summa_scheme_value_copy(&nx, &f->list0.value[f->idx]);
                const SummaSchemeEnvironment e = summa_scheme_environment_acquire(f->env);
                summa_scheme_environment_release(cur_env);
                cur_env = e;
                summa_scheme_value_free(&cur_expr);
                cur_expr   = nx;
                evaluating = true;
                continue;
            }

            SummaSchemeEnvironment body_env = nullptr;
            if (!f->flag) {
                size_t total = 0;
                for (size_t i = 0; i < cn; i++) {
                    const SummaList sp = f->list1.value[i].value.vector.value;
                    total += (sp->length - 1u) + (sp->value[0].type == SummaSchemeSymbolType ? 1u : 0u);
                }
                body_env = summa_scheme_environment_make_with_capacity(f->env, total);
                for (size_t i = 0; i < cn; i++) {
                    result_err = summa_scheme_cek_bind_formals_spec(
                        body_env, "let-values", &f->list1.value[i], &f->list2.value[i]);
                    if (result_err.had) {
                        summa_scheme_environment_release(body_env);
                        goto raise_err_label;
                    }
                }
            } else {
                body_env = summa_scheme_environment_acquire(f->env);
            }
            const SummaList            bvec = summa_scheme_list_retain(f->a.value.vector.value);
            const SummaSchemeContFrame next = summa_scheme_rc_retain(f->next);
            summa_scheme_rc_release(k);
            k          = next;
            result_err = summa_scheme_enter_body(
                body_env, bvec->value, bvec->length, &k, winds, params, handlers, &cur_env, &cur_expr, &evaluating);
            summa_scheme_list_release(bvec);
            summa_scheme_environment_release(body_env);
            if (result_err.had) {
                goto raise_err_label;
            }
            continue;
        }
        case SUMMA_CONT_AND:
        case SUMMA_CONT_OR: {
            result_err = summa_scheme_require_single_value(&cur_val);
            if (result_err.had) {
                goto raise_err_label;
            }
            const bool is_or = (k->kind == SUMMA_CONT_OR);
            if (summa_scheme_truthy(&cur_val) == is_or) {
                const SummaSchemeContFrame next = summa_scheme_rc_retain(k->next);
                summa_scheme_rc_release(k);
                k = next;
                continue;
            }
            SummaSchemeContFrame  f  = summa_scheme_cont_frame_cow(&k);
            const SummaSchemePair ap = f->a.value.pair;
            SummaSchemeValue      nx = {};
            summa_scheme_value_copy(&nx, &ap->car);
            const SummaSchemeEnvironment e = summa_scheme_environment_acquire(f->env);
            if (ap->cdr.type == SummaSchemeNullType) {
                const SummaSchemeContFrame next = summa_scheme_rc_retain(f->next);
                summa_scheme_rc_release(k);
                k = next;
            } else {
                SummaSchemeValue nr = {};
                summa_scheme_value_copy(&nr, &ap->cdr);
                summa_scheme_value_free(&f->a);
                f->a = nr;
            }
            summa_scheme_environment_release(cur_env);
            cur_env = e;
            summa_scheme_value_free(&cur_expr);
            cur_expr   = nx;
            evaluating = true;
            continue;
        }
        case SUMMA_CONT_COND_TEST: {
            result_err = summa_scheme_require_single_value(&cur_val);
            if (result_err.had) {
                goto raise_err_label;
            }
            SummaSchemeFormView cl = {};
            result_err = summa_scheme_flatten_list_view(&k->list0.value[k->idx],
                                                        &cl,
                                                        nullptr,
                                                        "cond - circular clause",
                                                        "cond - each clause must be (test expression ...)");
            if (result_err.had) {
                goto raise_err_label;
            }
            if (!summa_scheme_truthy(&cur_val)) {
                summa_scheme_form_view_dispose(&cl);
                SummaSchemeContFrame f = summa_scheme_cont_frame_cow(&k);
                f->idx++;
            cond_dispatch_clause_label:
                if (k->idx >= k->list0.length) {
                    if (k->list2.length >= 2u && k->list2.value[0].type == SummaSchemeContinuationType) {
                        SummaSchemeValue reraise_val = {};
                        summa_scheme_value_free(&cur_proc);
                        summa_scheme_value_copy(&cur_proc, &k->list2.value[0]);
                        summa_scheme_value_copy(&reraise_val, &k->list2.value[1]);
                        const SummaSchemeContFrame next = summa_scheme_rc_retain(k->next);
                        summa_scheme_rc_release(k);
                        k = next;
                        summa_list_init_with_capacity(&call_args, 1);
                        summa_list_push(&call_args, &reraise_val);
                        summa_scheme_value_free(&cur_val);
                        cur_val = summa_make_scheme_unspecified();
                        goto apply_proc_label;
                    }
                    const SummaSchemeContFrame next = summa_scheme_rc_retain(k->next);
                    summa_scheme_rc_release(k);
                    k = next;
                    summa_scheme_value_free(&cur_val);
                    cur_val    = summa_scheme_unspecified();
                    evaluating = false;
                    continue;
                }
                SummaSchemeFormView ncl = {};
                result_err = summa_scheme_flatten_list_view(&k->list0.value[k->idx],
                                                            &ncl,
                                                            nullptr,
                                                            "cond - circular clause",
                                                            "cond - each clause must be (test expression ...)");
                if (result_err.had) {
                    goto raise_err_label;
                }
                if (ncl.length == 0u) {
                    summa_scheme_form_view_dispose(&ncl);
                    result_err = summa_make_error("cond - each clause must be (test expression ...)");
                    goto raise_err_label;
                }
                if (summa_scheme_is_syntax_id(k->env, ncl.ptrs[0], SUMMA_SYNTAX_ELSE)) {
                    if (k->idx + 1u != k->list0.length || ncl.length < 2u) {
                        summa_scheme_form_view_dispose(&ncl);
                        result_err = summa_make_error("cond - invalid else clause");
                        goto raise_err_label;
                    }
                    SummaList_t seq = {};
                    summa_list_init_with_capacity(&seq, ncl.length - 1u);
                    for (size_t i = 1; i < ncl.length; i++) {
                        SummaSchemeValue cp = {};
                        summa_scheme_value_copy(&cp, ncl.ptrs[i]);
                        summa_list_push(&seq, &cp);
                    }
                    summa_scheme_form_view_dispose(&ncl);
                    const SummaSchemeEnvironment e    = summa_scheme_environment_acquire(k->env);
                    const SummaSchemeContFrame   next = summa_scheme_rc_retain(k->next);
                    summa_scheme_rc_release(k);
                    k          = next;
                    result_err = summa_scheme_enter_sequence(
                        e, seq.value, seq.length, &k, winds, params, handlers, &cur_env, &cur_expr, &evaluating);
                    summa_scheme_free_values(seq.value, seq.length);
                    summa_list_dispose(&seq);
                    summa_scheme_environment_release(e);
                    if (result_err.had) {
                        goto raise_err_label;
                    }
                    continue;
                }
                SummaSchemeValue te = {};
                summa_scheme_value_copy(&te, ncl.ptrs[0]);
                summa_scheme_form_view_dispose(&ncl);
                const SummaSchemeEnvironment e = summa_scheme_environment_acquire(k->env);
                summa_scheme_environment_release(cur_env);
                cur_env = e;
                summa_scheme_value_free(&cur_expr);
                cur_expr   = te;
                evaluating = true;
                continue;
            }
            if (cl.length == 1u) {
                summa_scheme_form_view_dispose(&cl);
                const SummaSchemeContFrame next = summa_scheme_rc_retain(k->next);
                summa_scheme_rc_release(k);
                k = next;
                continue;
            }
            if (summa_scheme_is_syntax_id(k->env, cl.ptrs[1], SUMMA_SYNTAX_ARROW)) {
                if (cl.length != 3u) {
                    summa_scheme_form_view_dispose(&cl);
                    result_err = summa_make_error("cond - => clause expects (test => procedure)");
                    goto raise_err_label;
                }
                SummaSchemeValue pe = {};
                summa_scheme_value_copy(&pe, cl.ptrs[2]);
                summa_scheme_form_view_dispose(&cl);
                SummaSchemeContFrame f = summa_scheme_cont_frame_cow(&k);
                f->kind                = SUMMA_CONT_COND_ARROW;
                summa_scheme_value_free(&f->a);
                summa_scheme_value_copy(&f->a, &cur_val);
                const SummaSchemeEnvironment e = summa_scheme_environment_acquire(f->env);
                summa_scheme_environment_release(cur_env);
                cur_env = e;
                summa_scheme_value_free(&cur_expr);
                cur_expr   = pe;
                evaluating = true;
                continue;
            }
            SummaList_t seq = {};
            summa_list_init_with_capacity(&seq, cl.length - 1u);
            for (size_t i = 1; i < cl.length; i++) {
                SummaSchemeValue cp = {};
                summa_scheme_value_copy(&cp, cl.ptrs[i]);
                summa_list_push(&seq, &cp);
            }
            summa_scheme_form_view_dispose(&cl);
            const SummaSchemeEnvironment e    = summa_scheme_environment_acquire(k->env);
            const SummaSchemeContFrame   next = summa_scheme_rc_retain(k->next);
            summa_scheme_rc_release(k);
            k          = next;
            result_err = summa_scheme_enter_sequence(
                e, seq.value, seq.length, &k, winds, params, handlers, &cur_env, &cur_expr, &evaluating);
            summa_scheme_free_values(seq.value, seq.length);
            summa_list_dispose(&seq);
            summa_scheme_environment_release(e);
            if (result_err.had) {
                goto raise_err_label;
            }
            continue;
        }
        case SUMMA_CONT_COND_ARROW:
        case SUMMA_CONT_CASE_ARROW: {
            result_err = summa_scheme_require_single_value(&cur_val);
            if (result_err.had) {
                goto raise_err_label;
            }
            if (!summa_scheme_is_callable(&cur_val)) {
                result_err = summa_scheme_wrong_type_to_apply(&cur_val);
                goto raise_err_label;
            }
            SummaSchemeValue arg = {};
            summa_scheme_value_copy(&arg, &k->a);
            const SummaSchemeEnvironment e    = summa_scheme_environment_acquire(k->env);
            const SummaSchemeContFrame   next = summa_scheme_rc_retain(k->next);
            summa_scheme_rc_release(k);
            k = next;
            summa_scheme_environment_release(cur_env);
            cur_env  = e;
            cur_proc = cur_val;
            cur_val  = summa_make_scheme_unspecified();
            summa_list_init_with_capacity(&call_args, 1);
            summa_list_push(&call_args, &arg);
            goto apply_proc_label;
        }
        case SUMMA_CONT_CASE_KEY: {
            result_err = summa_scheme_require_single_value(&cur_val);
            if (result_err.had) {
                goto raise_err_label;
            }
            bool matched = false;
            for (size_t i = 0; i < k->list0.length; i++) {
                SummaSchemeFormView cl = {};
                result_err             = summa_scheme_flatten_list_view(
                    &k->list0.value[i], &cl, nullptr, "case - circular clause", "case - invalid clause");
                if (result_err.had) {
                    goto raise_err_label;
                }
                if (cl.length < 2u) {
                    summa_scheme_form_view_dispose(&cl);
                    result_err = summa_make_error("case - each clause must have expression(s)");
                    goto raise_err_label;
                }
                bool hit = false;
                if (summa_scheme_is_syntax_id(k->env, cl.ptrs[0], SUMMA_SYNTAX_ELSE)) {
                    if (i + 1u != k->list0.length) {
                        summa_scheme_form_view_dispose(&cl);
                        result_err = summa_make_error("case - else clause must be last");
                        goto raise_err_label;
                    }
                    hit = true;
                } else {
                    SummaSchemeFormView dv = {};
                    result_err             = summa_scheme_flatten_list_view(
                        cl.ptrs[0], &dv, nullptr, "case - circular datums", "case - datum list must be proper");
                    if (result_err.had) {
                        summa_scheme_form_view_dispose(&cl);
                        goto raise_err_label;
                    }
                    for (size_t j = 0; j < dv.length; j++) {
                        if (summa_scheme_value_eq(&cur_val, dv.ptrs[j]) ||
                            (dv.ptrs[j]->type == SummaSchemeSynIdType && cur_val.type == SummaSchemeSymbolType &&
                             cur_val.value.symbol.value == dv.ptrs[j]->value.syn_id->sym)) {
                            hit = true;
                            break;
                        }
                    }
                    summa_scheme_form_view_dispose(&dv);
                }
                if (hit) {
                    matched = true;
                    if (summa_scheme_is_syntax_id(k->env, cl.ptrs[1], SUMMA_SYNTAX_ARROW)) {
                        if (cl.length != 3u) {
                            summa_scheme_form_view_dispose(&cl);
                            result_err = summa_make_error("case - => clause expects (datums => proc)");
                            goto raise_err_label;
                        }
                        SummaSchemeValue pe = {};
                        summa_scheme_value_copy(&pe, cl.ptrs[2]);
                        summa_scheme_form_view_dispose(&cl);
                        SummaSchemeContFrame f = summa_scheme_cont_frame_cow(&k);
                        f->kind                = SUMMA_CONT_CASE_ARROW;
                        summa_scheme_value_free(&f->a);
                        summa_scheme_value_copy(&f->a, &cur_val);
                        const SummaSchemeEnvironment e = summa_scheme_environment_acquire(f->env);
                        summa_scheme_environment_release(cur_env);
                        cur_env = e;
                        summa_scheme_value_free(&cur_expr);
                        cur_expr   = pe;
                        evaluating = true;
                        break;
                    }
                    SummaList_t seq = {};
                    summa_list_init_with_capacity(&seq, cl.length - 1u);
                    for (size_t j = 1; j < cl.length; j++) {
                        SummaSchemeValue cp = {};
                        summa_scheme_value_copy(&cp, cl.ptrs[j]);
                        summa_list_push(&seq, &cp);
                    }
                    summa_scheme_form_view_dispose(&cl);
                    const SummaSchemeEnvironment e    = summa_scheme_environment_acquire(k->env);
                    const SummaSchemeContFrame   next = summa_scheme_rc_retain(k->next);
                    summa_scheme_rc_release(k);
                    k          = next;
                    result_err = summa_scheme_enter_sequence(
                        e, seq.value, seq.length, &k, winds, params, handlers, &cur_env, &cur_expr, &evaluating);
                    summa_scheme_free_values(seq.value, seq.length);
                    summa_list_dispose(&seq);
                    summa_scheme_environment_release(e);
                    if (result_err.had) {
                        goto raise_err_label;
                    }
                    break;
                }
                summa_scheme_form_view_dispose(&cl);
            }
            if (!matched) {
                const SummaSchemeContFrame next = summa_scheme_rc_retain(k->next);
                summa_scheme_rc_release(k);
                k = next;
                summa_scheme_value_free(&cur_val);
                cur_val    = summa_scheme_unspecified();
                evaluating = false;
            }
            continue;
        }
        case SUMMA_CONT_DO_INIT: {
            result_err = summa_scheme_require_single_value(&cur_val);
            if (result_err.had) {
                goto raise_err_label;
            }
            SummaSchemeContFrame f  = summa_scheme_cont_frame_cow(&k);
            SummaSchemeValue     cp = {};
            summa_scheme_value_copy(&cp, &cur_val);
            summa_list_push(&f->list1, &cp);
            f->idx++;
            if (f->idx < f->list0.length) {
                SummaSchemeValue nx = {};
                summa_scheme_value_copy(&nx, &f->list0.value[f->idx]);
                summa_scheme_value_free(&cur_expr);
                cur_expr   = nx;
                evaluating = true;
                continue;
            }
            const SummaList              meta   = f->a.value.vector.value;
            const SummaList              vnames = meta->value[0].value.vector.value;
            const SummaList              tvec   = meta->value[2].value.vector.value;
            const SummaSchemeEnvironment oenv   = f->b.value.procedure.closure;
            const SummaSchemeEnvironment ienv   = summa_scheme_environment_make_with_capacity(oenv, vnames->length);
            for (size_t i = 0; i < vnames->length; i++) {
                summa_scheme_environment_set_id(ienv, &vnames->value[i], f->list1.value[i]);
            }
            f->list1.length = 0;
            summa_list_dispose(&f->list1);
            summa_scheme_free_values(f->list0.value, f->list0.length);
            summa_list_dispose(&f->list0);
            summa_scheme_environment_release(f->env);
            f->env  = summa_scheme_environment_acquire(ienv);
            f->kind = SUMMA_CONT_DO_TEST;
            f->idx  = 0;
            summa_scheme_environment_release(cur_env);
            cur_env             = ienv;
            SummaSchemeValue te = {};
            summa_scheme_value_copy(&te, &tvec->value[0]);
            summa_scheme_value_free(&cur_expr);
            cur_expr   = te;
            evaluating = true;
            continue;
        }
        case SUMMA_CONT_DO_TEST: {
            result_err = summa_scheme_require_single_value(&cur_val);
            if (result_err.had) {
                goto raise_err_label;
            }
            const SummaList meta = k->a.value.vector.value;
            const SummaList tvec = meta->value[2].value.vector.value;
            if (summa_scheme_truthy(&cur_val)) {
                const SummaSchemeEnvironment ienv = summa_scheme_environment_acquire(k->env);
                const SummaList              tv_r = summa_scheme_list_retain(tvec);
                const SummaSchemeContFrame   next = summa_scheme_rc_retain(k->next);
                summa_scheme_rc_release(k);
                k          = next;
                result_err = summa_scheme_enter_sequence(ienv,
                                                         tv_r->value + 1,
                                                         tv_r->length - 1u,
                                                         &k,
                                                         winds,
                                                         params,
                                                         handlers,
                                                         &cur_env,
                                                         &cur_expr,
                                                         &evaluating);
                summa_scheme_list_release(tv_r);
                summa_scheme_environment_release(ienv);
                if (result_err.had) {
                    goto raise_err_label;
                }
                continue;
            }
            const SummaList      cvec = meta->value[3].value.vector.value;
            SummaSchemeContFrame f    = summa_scheme_cont_frame_cow(&k);
            if (cvec->length > 0) {
                f->kind             = SUMMA_CONT_DO_CMDS;
                f->idx              = 0;
                SummaSchemeValue ce = {};
                summa_scheme_value_copy(&ce, &cvec->value[0]);
                summa_scheme_value_free(&cur_expr);
                cur_expr   = ce;
                evaluating = true;
                continue;
            }
            const SummaList svec = meta->value[1].value.vector.value;
            if (svec->length == 0) {
                f->kind             = SUMMA_CONT_DO_TEST;
                SummaSchemeValue te = {};
                summa_scheme_value_copy(&te, &tvec->value[0]);
                summa_scheme_value_free(&cur_expr);
                cur_expr   = te;
                evaluating = true;
                continue;
            }
            f->kind = SUMMA_CONT_DO_STEP;
            f->idx  = 0;
            summa_list_init_with_capacity(&f->list1, svec->length);
            SummaSchemeValue se = {};
            summa_scheme_value_copy(&se, &svec->value[0]);
            summa_scheme_value_free(&cur_expr);
            cur_expr   = se;
            evaluating = true;
            continue;
        }
        case SUMMA_CONT_DO_CMDS: {
            SummaSchemeContFrame f    = summa_scheme_cont_frame_cow(&k);
            const SummaList      meta = f->a.value.vector.value;
            const SummaList      cvec = meta->value[3].value.vector.value;
            f->idx++;
            if (f->idx < cvec->length) {
                SummaSchemeValue ce = {};
                summa_scheme_value_copy(&ce, &cvec->value[f->idx]);
                summa_scheme_value_free(&cur_expr);
                cur_expr   = ce;
                evaluating = true;
                continue;
            }
            const SummaList svec = meta->value[1].value.vector.value;
            const SummaList tvec = meta->value[2].value.vector.value;
            if (svec->length == 0) {
                f->kind             = SUMMA_CONT_DO_TEST;
                SummaSchemeValue te = {};
                summa_scheme_value_copy(&te, &tvec->value[0]);
                summa_scheme_value_free(&cur_expr);
                cur_expr   = te;
                evaluating = true;
                continue;
            }
            f->kind = SUMMA_CONT_DO_STEP;
            f->idx  = 0;
            summa_list_init_with_capacity(&f->list1, svec->length);
            SummaSchemeValue se = {};
            summa_scheme_value_copy(&se, &svec->value[0]);
            summa_scheme_value_free(&cur_expr);
            cur_expr   = se;
            evaluating = true;
            continue;
        }
        case SUMMA_CONT_DO_STEP: {
            result_err = summa_scheme_require_single_value(&cur_val);
            if (result_err.had) {
                goto raise_err_label;
            }
            SummaSchemeContFrame f    = summa_scheme_cont_frame_cow(&k);
            const SummaList      meta = f->a.value.vector.value;
            const SummaList      vvec = meta->value[0].value.vector.value;
            const SummaList      svec = meta->value[1].value.vector.value;
            const SummaList      tvec = meta->value[2].value.vector.value;
            SummaSchemeValue     cp   = {};
            summa_scheme_value_copy(&cp, &cur_val);
            summa_list_push(&f->list1, &cp);
            f->idx++;
            if (f->idx < svec->length) {
                SummaSchemeValue se = {};
                summa_scheme_value_copy(&se, &svec->value[f->idx]);
                summa_scheme_value_free(&cur_expr);
                cur_expr   = se;
                evaluating = true;
                continue;
            }
            const SummaSchemeEnvironment oenv = f->b.value.procedure.closure;
            const SummaSchemeEnvironment nenv = summa_scheme_environment_make_with_capacity(oenv, vvec->length);
            for (size_t i = 0; i < vvec->length; i++) {
                summa_scheme_environment_set_id(nenv, &vvec->value[i], f->list1.value[i]);
            }
            f->list1.length = 0;
            summa_list_dispose(&f->list1);
            summa_scheme_environment_release(f->env);
            f->env  = summa_scheme_environment_acquire(nenv);
            f->kind = SUMMA_CONT_DO_TEST;
            f->idx  = 0;
            summa_scheme_environment_release(cur_env);
            cur_env             = nenv;
            SummaSchemeValue te = {};
            summa_scheme_value_copy(&te, &tvec->value[0]);
            summa_scheme_value_free(&cur_expr);
            cur_expr   = te;
            evaluating = true;
            continue;
        }
        case SUMMA_CONT_CWV: {
            summa_scheme_value_copy(&cur_proc, &k->a);
            if (cur_val.type == SummaSchemeValuesType) {
                const SummaList vl = cur_val.value.values_list;
                const size_t    n  = vl ? vl->length : 0;
                summa_list_init_with_capacity(&call_args, n);
                for (size_t i = 0; i < n; i++) {
                    SummaSchemeValue cp = {};
                    summa_scheme_value_copy(&cp, &vl->value[i]);
                    summa_list_push(&call_args, &cp);
                }
            } else {
                summa_list_init_with_capacity(&call_args, 1);
                summa_list_push(&call_args, &cur_val);
                cur_val = summa_make_scheme_unspecified();
            }
            summa_scheme_value_free(&cur_val);
            const SummaSchemeEnvironment e    = summa_scheme_environment_acquire(k->env);
            const SummaSchemeContFrame   next = summa_scheme_rc_retain(k->next);
            summa_scheme_rc_release(k);
            k = next;
            summa_scheme_environment_release(cur_env);
            cur_env = e;
            goto apply_proc_label;
        }
        case SUMMA_CONT_DW_BEFORE: {
            SummaSchemeValue thunk = {}, after = {};
            summa_scheme_value_copy(&thunk, &k->a);
            summa_scheme_value_copy(&after, &k->b);
            SummaSchemeValue before = {};
            summa_scheme_value_copy(&before, &k->list0.value[0]);

            const SummaSchemeWindNode  nw = summa_scheme_wind_push(k->winds, k->params, k->handlers, before, after);
            const SummaSchemeContFrame tf =
                summa_scheme_cont_frame_make(SUMMA_CONT_DW_THUNK, k->next, k->env, k->winds, k->params, k->handlers);
            summa_scheme_value_copy(&tf->a, &after);
            summa_scheme_rc_release(k);
            k = tf;
            summa_scheme_rc_release(winds);
            winds = nw;
            summa_scheme_rc_release(params);
            params = summa_scheme_rc_retain(tf->params);
            summa_scheme_rc_release(handlers);
            handlers = summa_scheme_rc_retain(tf->handlers);

            cur_proc = thunk;
            summa_list_init_with_capacity(&call_args, 0);
            goto apply_proc_label;
        }
        case SUMMA_CONT_DW_THUNK: {
            SummaSchemeValue after = {};
            summa_scheme_value_copy(&after, &k->a);
            const SummaSchemeContFrame af =
                summa_scheme_cont_frame_make(SUMMA_CONT_DW_AFTER, k->next, k->env, k->winds, k->params, k->handlers);
            af->a   = cur_val;
            cur_val = summa_make_scheme_unspecified();
            summa_scheme_rc_release(winds);
            winds = summa_scheme_rc_retain(k->winds);
            summa_scheme_rc_release(params);
            params = summa_scheme_rc_retain(k->params);
            summa_scheme_rc_release(handlers);
            handlers = summa_scheme_rc_retain(k->handlers);
            summa_scheme_rc_release(k);
            k        = af;
            cur_proc = after;
            summa_list_init_with_capacity(&call_args, 0);
            goto apply_proc_label;
        }
        case SUMMA_CONT_DW_AFTER: {
            SummaSchemeValue saved = {};
            summa_scheme_value_copy(&saved, &k->a);
            const SummaSchemeContFrame next = summa_scheme_rc_retain(k->next);
            summa_scheme_rc_release(k);
            k = next;
            summa_scheme_value_free(&cur_val);
            cur_val    = saved;
            evaluating = false;
            continue;
        }
        case SUMMA_CONT_K_SWITCH: {
            SummaSchemeContFrame sf = summa_scheme_cont_frame_cow(&k);
            if (sf->substate == 1u) {
                /* Returned from a rewind `before()` thunk -> push the node we just entered! */
                const SummaSchemeContinuation tc    = sf->b.value.continuation;
                SummaSchemeWindNode           nextw = tc->winds;
                while (nextw && nextw->parent != winds) {
                    nextw = nextw->parent;
                }
                summa_scheme_rc_release(winds);
                winds = summa_scheme_rc_retain(nextw);
            }
        step_k_switch_label:
            sf                                      = k;
            const SummaSchemeContinuation tc        = sf->b.value.continuation;
            const size_t                  lca_depth = sf->count;
            if (sf->substate == 0 && winds && winds->depth > lca_depth) {
                const SummaSchemeWindNode cw = summa_scheme_rc_retain(winds);
                summa_scheme_rc_release(winds);
                winds = summa_scheme_rc_retain(cw->parent);
                summa_scheme_rc_release(params);
                params = summa_scheme_rc_retain(cw->outer_params);
                summa_scheme_rc_release(handlers);
                handlers = summa_scheme_rc_retain(cw->outer_handlers);
                summa_scheme_value_copy(&cur_proc, &cw->after);
                summa_scheme_rc_release(cw);
                summa_list_init_with_capacity(&call_args, 0);
                goto apply_proc_label;
            }
            if (winds != tc->winds) {
                SummaSchemeWindNode nextw = tc->winds;
                while (nextw && nextw->parent != winds) {
                    nextw = nextw->parent;
                }
                if (!nextw) {
                    result_err = summa_make_error("dynamic-wind - invalid wind stack during continuation switch");
                    goto cleanup_exit;
                }
                sf           = summa_scheme_cont_frame_cow(&k);
                sf->substate = 1u;
                summa_scheme_rc_release(params);
                params = summa_scheme_rc_retain(nextw->outer_params);
                summa_scheme_rc_release(handlers);
                handlers = summa_scheme_rc_retain(nextw->outer_handlers);
                summa_scheme_value_copy(&cur_proc, &nextw->before);
                summa_list_init_with_capacity(&call_args, 0);
                goto apply_proc_label;
            }
            /* Reached target winds! Reinstate target cont cleanly */
            SummaSchemeValue rval = {};
            summa_scheme_value_copy(&rval, &sf->a);
            const SummaSchemeContinuation tkeep = summa_scheme_rc_retain(tc);
            summa_scheme_rc_release(k);
            k = summa_scheme_rc_retain(tkeep->frame);
            summa_scheme_rc_release(winds);
            winds = summa_scheme_rc_retain(tkeep->winds);
            summa_scheme_rc_release(params);
            params = summa_scheme_rc_retain(tkeep->params);
            summa_scheme_rc_release(handlers);
            handlers = summa_scheme_rc_retain(tkeep->handlers);
            summa_scheme_rc_release(tkeep);
            summa_scheme_value_free(&cur_val);
            cur_val    = rval;
            evaluating = false;
            continue;
        }
        case SUMMA_CONT_RESTORE_PARAMS: {
            summa_scheme_rc_release(params);
            params                          = summa_scheme_rc_retain(k->params);
            const SummaSchemeContFrame next = summa_scheme_rc_retain(k->next);
            summa_scheme_rc_release(k);
            k = next;
            continue;
        }
        case SUMMA_CONT_CALL_WITH_PORT: {
            if (k->a.type == SummaSchemePortType && k->a.value.port) {
                summa_scheme_port_close(k->a.value.port, true, true);
            }
            const SummaSchemeContFrame next = summa_scheme_rc_retain(k->next);
            summa_scheme_rc_release(k);
            k          = next;
            evaluating = false;
            continue;
        }
        case SUMMA_CONT_EXIT_UNWIND: {
            if (winds) {
                const SummaSchemeWindNode cw = summa_scheme_rc_retain(winds);
                summa_scheme_rc_release(winds);
                winds = summa_scheme_rc_retain(cw->parent);
                summa_scheme_rc_release(params);
                params = summa_scheme_rc_retain(cw->outer_params);
                summa_scheme_rc_release(handlers);
                handlers = summa_scheme_rc_retain(cw->outer_handlers);
                summa_scheme_value_free(&cur_proc);
                summa_scheme_value_copy(&cur_proc, &cw->after);
                summa_scheme_rc_release(cw);
                summa_list_init_with_capacity(&call_args, 0);
                goto apply_proc_label;
            }
            SUMMA_SCHEME_EXITED    = true;
            SUMMA_SCHEME_EXIT_CODE = (int)k->b.value.integer.value;
            summa_scheme_value_free(&cur_val);
            summa_scheme_value_copy(&cur_val, &k->a);
            summa_scheme_rc_release(k);
            k          = nullptr;
            evaluating = false;
            continue;
        }
        case SUMMA_CONT_RESTORE_HANDLERS: {
            summa_scheme_rc_release(handlers);
            handlers                        = summa_scheme_rc_retain(k->handlers);
            const SummaSchemeContFrame next = summa_scheme_rc_retain(k->next);
            summa_scheme_rc_release(k);
            k = next;
            continue;
        }
        case SUMMA_CONT_RAISE_NONCONT: {
            const SummaSchemeContFrame next = summa_scheme_rc_retain(k->next);
            summa_scheme_rc_release(k);
            k          = next;
            result_err = summa_make_error("exception handler returned");
            goto raise_err_label;
        }
        case SUMMA_CONT_GUARD_BODY: {
            /* Normal exit from guard body -> restore outer handlers and deliver value(s) */
            summa_scheme_rc_release(handlers);
            handlers                        = summa_scheme_rc_retain(k->handlers);
            const SummaSchemeContFrame next = summa_scheme_rc_retain(k->next);
            summa_scheme_rc_release(k);
            k = next;
            continue;
        }
        case SUMMA_CONT_GUARD_CLAUSES: {
            const SummaSchemeEnvironment cenv = summa_scheme_environment_make_with_capacity(k->env, 1);
            SummaSchemeValue             ev   = {};
            summa_scheme_value_copy(&ev, &cur_val);
            summa_scheme_environment_set_id(cenv, &k->a, ev);

            if (k->list0.length == 0) {
                SummaSchemeValue reraise_val = {};
                summa_scheme_environment_release(cenv);
                summa_scheme_value_copy(&cur_proc, &k->list2.value[0]);
                summa_scheme_value_copy(&reraise_val, &k->list2.value[1]);
                const SummaSchemeContFrame next = summa_scheme_rc_retain(k->next);
                summa_scheme_rc_release(k);
                k = next;
                summa_list_init_with_capacity(&call_args, 1);
                summa_list_push(&call_args, &reraise_val);
                summa_scheme_value_free(&cur_val);
                cur_val = summa_make_scheme_unspecified();
                goto apply_proc_label;
            }
            SummaSchemeContFrame f = summa_scheme_cont_frame_cow(&k);
            f->kind                = SUMMA_CONT_COND_TEST;
            summa_scheme_environment_release(f->env);
            f->env = cenv;
            f->idx = 0;
            goto cond_dispatch_clause_label;
        }
        case SUMMA_CONT_GUARD_RERAISE: {
            const SummaSchemeContFrame next = summa_scheme_rc_retain(k->next);
            summa_scheme_rc_release(k);
            k = next;
            goto raise_val_noncont_false_label;
        }
        case SUMMA_CONT_PROMISE_STEP: {
            result_err = summa_scheme_require_single_value(&cur_val);
            if (result_err.had) {
                goto raise_err_label;
            }
            const SummaSchemePromise orig = summa_scheme_promise_deref(k->a.value.promise);
            if (orig->done) {
                const SummaSchemeContFrame next = summa_scheme_rc_retain(k->next);
                summa_scheme_rc_release(k);
                k = next;
                summa_scheme_value_free(&cur_val);
                summa_scheme_value_copy(&cur_val, &orig->content);
                continue;
            }
            if (k->flag && cur_val.type == SummaSchemePromiseType) {
                const SummaSchemePromise target = summa_scheme_promise_deref(cur_val.value.promise);
                if (target == orig) {
                    result_err = summa_make_error("force - cyclic lazy promise");
                    goto raise_err_label;
                }
                if (target->done) {
                    orig->done = true;
                    summa_scheme_value_free(&orig->content);
                    summa_scheme_value_copy(&orig->content, &target->content);
                    const SummaSchemeContFrame next = summa_scheme_rc_retain(k->next);
                    summa_scheme_rc_release(k);
                    k = next;
                    summa_scheme_value_free(&cur_val);
                    summa_scheme_value_copy(&cur_val, &orig->content);
                    continue;
                }
                /* Iterative SRFI-45 aliasing: forward `orig` to `target` and loop in same frame `k`! */
                summa_scheme_value_free(&orig->content);
                orig->content          = summa_make_scheme_unspecified();
                orig->forward          = summa_scheme_rc_retain(target);
                SummaSchemeContFrame f = summa_scheme_cont_frame_cow(&k);
                f->flag                = target->is_delay_force;
                summa_scheme_value_free(&f->a);
                f->a = (SummaSchemeValue){.type          = SummaSchemePromiseType,
                                          .value.promise = summa_scheme_rc_retain(target)};
                summa_scheme_value_copy(&cur_proc, &target->content);
                summa_list_init_with_capacity(&call_args, 0);
                summa_scheme_value_free(&cur_val);
                goto apply_proc_label;
            }
            orig->done = true;
            summa_scheme_value_free(&orig->content);
            summa_scheme_value_copy(&orig->content, &cur_val);
            const SummaSchemeContFrame next = summa_scheme_rc_retain(k->next);
            summa_scheme_rc_release(k);
            k = next;
            continue;
        }
        case SUMMA_CONT_MAKE_PARAM: {
            result_err = summa_scheme_require_single_value(&cur_val);
            if (result_err.had) {
                goto raise_err_label;
            }
            SummaSchemeValue rv = {}, conv = {};
            summa_scheme_value_copy(&rv, &cur_val);
            summa_scheme_value_copy(&conv, &k->a);
            const SummaSchemeParameter pm   = summa_scheme_parameter_make(rv, true, conv);
            const SummaSchemeContFrame next = summa_scheme_rc_retain(k->next);
            summa_scheme_rc_release(k);
            k = next;
            summa_scheme_value_free(&cur_val);
            cur_val = (SummaSchemeValue){.type = SummaSchemeParameterType, .value.parameter = pm};
            continue;
        }
        case SUMMA_CONT_PARAM_SET: {
            result_err = summa_scheme_require_single_value(&cur_val);
            if (result_err.had) {
                goto raise_err_label;
            }
            const SummaSchemeParameter pm   = k->a.value.parameter;
            SummaSchemeParamCell*      cell = nullptr;
            for (SummaSchemeParamFrame pf = params; pf && !cell; pf = pf->parent) {
                for (size_t i = 0; i < pf->length; i++) {
                    if (pf->cells[i].param == pm) {
                        cell = &pf->cells[i];
                        break;
                    }
                }
            }
            SummaSchemeValue* slot = cell ? &cell->value : &pm->root_value;
            summa_scheme_value_free(slot);
            summa_scheme_value_copy(slot, &cur_val);
            const SummaSchemeContFrame next = summa_scheme_rc_retain(k->next);
            summa_scheme_rc_release(k);
            k = next;
            summa_scheme_value_free(&cur_val);
            cur_val = summa_scheme_unspecified();
            continue;
        }
        case SUMMA_CONT_PARAM_EVAL: {
            result_err = summa_scheme_require_single_value(&cur_val);
            if (result_err.had) {
                goto raise_err_label;
            }
            SummaSchemeContFrame f = summa_scheme_cont_frame_cow(&k);
            if (f->substate == 0) {
                if (cur_val.type != SummaSchemeParameterType) {
                    result_err = summa_make_error("parameterize - expected parameter object");
                    goto raise_err_label;
                }
                summa_scheme_value_free(&f->a);
                summa_scheme_value_copy(&f->a, &cur_val);
                f->substate         = 1u;
                SummaSchemeValue ve = {};
                summa_scheme_value_copy(&ve, &f->list1.value[f->idx]);
                summa_scheme_value_free(&cur_expr);
                cur_expr   = ve;
                evaluating = true;
                continue;
            }
            if (f->substate == 1u) {
                const SummaSchemeParameter pm = f->a.value.parameter;
                if (pm->has_converter) {
                    f->substate = 2u;
                    summa_scheme_value_copy(&cur_proc, &pm->converter);
                    summa_list_init_with_capacity(&call_args, 1);
                    summa_list_push(&call_args, &cur_val);
                    cur_val = summa_make_scheme_unspecified();
                    goto apply_proc_label;
                }
            }
            /* Store `(param, converted_val)` */
            SummaSchemeValue pv = {}, vv = {};
            summa_scheme_value_copy(&pv, &f->a);
            summa_scheme_value_copy(&vv, &cur_val);
            summa_list_push(&f->list2, &pv);
            summa_list_push(&f->list2, &vv);
            f->idx++;
            if (f->idx < f->list0.length) {
                f->substate         = 0;
                SummaSchemeValue pe = {};
                summa_scheme_value_copy(&pe, &f->list0.value[f->idx]);
                summa_scheme_value_free(&cur_expr);
                cur_expr   = pe;
                evaluating = true;
                continue;
            }
            const size_t          nc    = f->list0.length;
            SummaSchemeParamCell* cells = calloc(nc, sizeof(SummaSchemeParamCell));
            assert(cells);
            for (size_t i = 0; i < nc; i++) {
                cells[i].param = summa_scheme_rc_retain(f->list2.value[i * 2u].value.parameter);
                summa_scheme_value_copy(&cells[i].value, &f->list2.value[i * 2u + 1u]);
            }
            const SummaSchemeParamFrame npf = summa_scheme_param_frame_push(params, cells, nc);
            const SummaSchemeContFrame  rf =
                summa_scheme_cont_frame_make(SUMMA_CONT_RESTORE_PARAMS, f->next, f->env, winds, params, handlers);
            summa_scheme_rc_release(params);
            params = npf;

            const SummaList              bvec  = summa_scheme_list_retain(f->b.value.vector.value);
            const SummaSchemeEnvironment frame = summa_scheme_environment_make_with_capacity(f->env, 0);
            summa_scheme_rc_release(k);
            k          = rf;
            result_err = summa_scheme_enter_body(
                frame, bvec->value, bvec->length, &k, winds, params, handlers, &cur_env, &cur_expr, &evaluating);
            summa_scheme_list_release(bvec);
            summa_scheme_environment_release(frame);
            if (result_err.had) {
                goto raise_err_label;
            }
            continue;
        }
        case SUMMA_CONT_MAP: {
            SummaSchemeContFrame     f    = summa_scheme_cont_frame_cow(&k);
            const SummaSchemeMapMode mode = (SummaSchemeMapMode)f->substate;
            if (mode == SUMMA_MAP_LIST || mode == SUMMA_MAP_VEC || mode == SUMMA_MAP_STR) {
                result_err = summa_scheme_require_single_value(&cur_val);
                if (result_err.had) {
                    goto raise_err_label;
                }
                if (mode == SUMMA_MAP_STR && cur_val.type != SummaSchemeCharacterType) {
                    result_err = summa_make_error("string-map - procedure must return a character");
                    goto raise_err_label;
                }
                SummaSchemeValue cp = {};
                summa_scheme_value_copy(&cp, &cur_val);
                summa_list_push(&f->list1, &cp);
            }
            f->idx++;
            if (f->idx < f->count) {
                summa_scheme_value_copy(&cur_proc, &f->a);
                const size_t nseqs = f->list0.length;
                summa_list_init_with_capacity(&call_args, nseqs);
                for (size_t s = 0; s < nseqs; s++) {
                    SummaSchemeValue el = {};
                    summa_scheme_value_copy(&el, &f->list0.value[s].value.vector.value->value[f->idx]);
                    summa_list_push(&call_args, &el);
                }
                goto apply_proc_label;
            }
            SummaSchemeValue ans = summa_scheme_unspecified();
            if (mode == SUMMA_MAP_LIST) {
                ans = summa_make_scheme_null();
                for (size_t i = f->list1.length; i > 0; i--) {
                    SummaSchemeValue cp = {};
                    summa_scheme_value_copy(&cp, &f->list1.value[i - 1u]);
                    ans = summa_scheme_pair_make(cp, ans);
                }
            } else if (mode == SUMMA_MAP_VEC) {
                ans = summa_make_scheme_vector(summa_scheme_list_make(f->list1.value, f->list1.length));
            } else if (mode == SUMMA_MAP_STR) {
                char*  buf = nullptr;
                size_t len = 0, cap = 0;
                for (size_t i = 0; i < f->list1.length; i++) {
                    summa_scheme_buf_push_cp(&buf, &len, &cap, f->list1.value[i].value.character.value);
                }
                ans = (SummaSchemeValue){
                    .type         = SummaSchemeStringType,
                    .value.string = {.value = summa_scheme_string_make_n(buf ? buf : "", len)},
                };
                free(buf);
            }
            const SummaSchemeContFrame next = summa_scheme_rc_retain(f->next);
            summa_scheme_rc_release(k);
            k = next;
            summa_scheme_value_free(&cur_val);
            cur_val    = ans;
            evaluating = false;
            continue;
        }
        case SUMMA_CONT_SEARCH: {
            result_err = summa_scheme_require_single_value(&cur_val);
            if (result_err.had) {
                goto raise_err_label;
            }
            SummaSchemeContFrame  f  = summa_scheme_cont_frame_cow(&k);
            const SummaSchemePair cp = f->list0.value[0].value.pair;
            if (summa_scheme_truthy(&cur_val)) {
                SummaSchemeValue ans = {};
                summa_scheme_value_copy(&ans, f->flag ? &cp->car : &f->list0.value[0]);
                const SummaSchemeContFrame next = summa_scheme_rc_retain(f->next);
                summa_scheme_rc_release(k);
                k = next;
                summa_scheme_value_free(&cur_val);
                cur_val = ans;
                continue;
            }
            const SummaSchemeValue next_node = cp->cdr;
            if (next_node.type != SummaSchemePairType || !next_node.value.pair) {
                const SummaSchemeContFrame next = summa_scheme_rc_retain(f->next);
                summa_scheme_rc_release(k);
                k = next;
                summa_scheme_value_free(&cur_val);
                cur_val = summa_make_scheme_boolean(false);
                continue;
            }
            SummaSchemeValue nc = {};
            summa_scheme_value_copy(&nc, &next_node);
            summa_scheme_value_free(&f->list0.value[0]);
            f->list0.value[0]        = nc;
            const SummaSchemePair np = nc.value.pair;
            if (f->flag && (np->car.type != SummaSchemePairType || !np->car.value.pair)) {
                result_err = summa_make_error("assoc - alist element must be a pair");
                goto raise_err_label;
            }
            summa_scheme_value_copy(&cur_proc, &f->a);
            summa_list_init_with_capacity(&call_args, 2);
            SummaSchemeValue kcp = {}, ccp = {};
            summa_scheme_value_copy(&kcp, &f->b);
            summa_scheme_value_copy(&ccp, f->flag ? &np->car.value.pair->car : &np->car);
            summa_list_push(&call_args, &kcp);
            summa_list_push(&call_args, &ccp);
            goto apply_proc_label;
        }
        case SUMMA_CONT_QQ: {
            result_err = summa_scheme_require_single_value(&cur_val);
            if (result_err.had) {
                goto raise_err_label;
            }
            SummaSchemeContFrame f = summa_scheme_cont_frame_cow(&k);
            if (f->substate == 4u) {
                const SummaSchemeValue tag  = summa_make_scheme_symbol_name(summa_scheme_id_sym(&f->a));
                const bool             is_s = summa_scheme_is_syntax_id(f->env, &f->a, SUMMA_SYNTAX_UNQUOTE_SPLICING);
                const SummaSchemeValue cell =
                    is_s ? summa_scheme_pair_make(tag, cur_val)
                         : summa_scheme_pair_make(tag, summa_scheme_pair_make(cur_val, summa_make_scheme_null()));
                summa_scheme_value_free(&f->a);
                f->a                            = summa_make_scheme_unspecified();
                cur_val                         = summa_make_scheme_unspecified();
                const SummaSchemeContFrame next = summa_scheme_rc_retain(f->next);
                summa_scheme_rc_release(k);
                k          = next;
                cur_val    = cell;
                evaluating = false;
                continue;
            }
            if (f->substate == 3u) {
                SummaSchemeValue acc = cur_val;
                cur_val              = summa_make_scheme_unspecified();
                for (size_t i = f->list0.length; i > 0; i--) {
                    SummaSchemeValue el = {};
                    summa_scheme_value_copy(&el, &f->list0.value[i - 1u]);
                    acc = summa_scheme_pair_make(el, acc);
                }
                const SummaSchemeContFrame next = summa_scheme_rc_retain(f->next);
                summa_scheme_rc_release(k);
                k       = next;
                cur_val = acc;
                continue;
            }
            if (f->substate == 1u) {
                size_t                 slen = 0;
                const SummaSchemeError serr =
                    summa_scheme_proper_list_check(&cur_val,
                                                   "quasiquote - circular unquote-splicing",
                                                   "unquote-splicing - requires a proper list",
                                                   &slen);
                if (serr.had) {
                    result_err = serr;
                    goto raise_err_label;
                }
                const SummaSchemeValue* sp = &cur_val;
                while (sp->type == SummaSchemePairType && sp->value.pair) {
                    SummaSchemeValue el = {};
                    summa_scheme_value_copy(&el, &sp->value.pair->car);
                    summa_list_push(&f->list0, &el);
                    sp = &sp->value.pair->cdr;
                }
                result_err = summa_scheme_qq_advance_container(
                    &k, winds, params, handlers, &cur_env, &cur_expr, &cur_val, &evaluating);
                if (result_err.had) {
                    goto raise_err_label;
                }
                continue;
            }
            if (f->substate == 2u) {
                SummaSchemeValue el = {};
                summa_scheme_value_copy(&el, &cur_val);
                summa_list_push(&f->list0, &el);
                result_err = summa_scheme_qq_advance_container(
                    &k, winds, params, handlers, &cur_env, &cur_expr, &cur_val, &evaluating);
                if (result_err.had) {
                    goto raise_err_label;
                }
                continue;
            }
            /* substate == 0: element result */
            SummaSchemeValue el = {};
            summa_scheme_value_copy(&el, &cur_val);
            summa_list_push(&f->list0, &el);
            result_err = summa_scheme_qq_advance_container(
                &k, winds, params, handlers, &cur_env, &cur_expr, &cur_val, &evaluating);
            if (result_err.had) {
                goto raise_err_label;
            }
            continue;
        }
        }

    raise_err_label:
        summa_scheme_argument_list_dispose(&call_args);
        summa_scheme_value_free(&cur_proc);
        if (!handlers) {
            SUMMA_SCHEME_LAST_ERR_KIND = SUMMA_ERR_GENERAL;
            goto cleanup_exit;
        }
        {
            const SummaSchemeErrorKind ek = SUMMA_SCHEME_LAST_ERR_KIND;
            SUMMA_SCHEME_LAST_ERR_KIND    = SUMMA_ERR_GENERAL;
            const SummaSchemeErrorObj eo =
                summa_scheme_make_error_obj(ek, result_err.message, summa_make_scheme_null());
            result_err = summa_success();
            summa_scheme_value_free(&cur_val);
            cur_val = (SummaSchemeValue){.type = SummaSchemeErrorObjType, .value.error_obj = eo};
        }
    raise_val_noncont_label:
        noncont_raise = true;
        goto raise_val_dispatch_label;
    raise_val_noncont_false_label:
        noncont_raise = false;
    raise_val_dispatch_label:
        if (!handlers) {
            result_err = summa_scheme_format_uncaught_error(&cur_val);
            goto cleanup_exit;
        }
        {
            const SummaSchemeHandlerNode top = handlers;
            SummaSchemeValue             hp  = {};
            summa_scheme_value_copy(&hp, &top->handler);
            handlers = summa_scheme_rc_retain(top->parent);
            summa_scheme_rc_release(top);
            if (noncont_raise) {
                const SummaSchemeContFrame ncf =
                    summa_scheme_cont_frame_make(SUMMA_CONT_RAISE_NONCONT, k, cur_env, winds, params, handlers);
                summa_scheme_rc_release(k);
                k = ncf;
            }
            cur_proc = hp;
            summa_list_init_with_capacity(&call_args, 1);
            summa_list_push(&call_args, &cur_val);
            cur_val = summa_make_scheme_unspecified();
            goto apply_proc_label;
        }
    }

cleanup_exit:
    SUMMA_SCHEME_LAST_ERR_KIND = SUMMA_ERR_GENERAL;
    summa_scheme_argument_list_dispose(&call_args);
    summa_scheme_value_free(&cur_proc);
    summa_scheme_environment_release(cur_env);
    summa_scheme_value_free(&cur_expr);
    summa_scheme_value_free(&cur_val);
    summa_scheme_rc_release(k);
    summa_scheme_rc_release(winds);
    summa_scheme_rc_release(params);
    summa_scheme_rc_release(handlers);
    return result_err;
}

SummaSchemeError summa_scheme_procedure_dispatch(SummaSchemeEnvironment env,
                                                 SummaSchemeProcedure   proc,
                                                 const SummaList        args,
                                                 SummaSchemeValue*      out) {
    if (!out) {
        return summa_make_error("summa_scheme_procedure_dispatch - Out file was null");
    }
    *out = summa_scheme_unspecified();
    if (proc.native) {
        return proc.native(env, args, proc.native_userdata, out);
    }
    if (!proc.body && proc.role == SUMMA_SCHEME_PROC_NORMAL &&
        summa_scheme_cek_intrinsic_lookup(proc.name) == SUMMA_CEK_INTR_NONE) {
        return summa_scheme_procedure_dispatch_global(env, proc, args, out);
    }
    if (SUMMA_SCHEME_DEPTH >= SUMMA_SCHEME_MAX_DEPTH) {
        return summa_make_error(
            "summa_scheme_evaluate - recursion limit exceeded (non-tail recursion needs a C frame per level)");
    }
    SUMMA_SCHEME_DEPTH++;
    const SummaSchemeError err = summa_scheme_eval_cek(env, nullptr, &proc, args, out);
    SUMMA_SCHEME_DEPTH--;
    return err;
}

SummaSchemeError summa_scheme_environment_define_native(SummaSchemeEnvironment env,
                                                        const char*            name,
                                                        SummaSchemeNativeFn    fn,
                                                        void*                  userdata) {
    if (!env || !name || !fn) {
        return summa_make_error("summa_scheme_environment_define_native - invalid argument");
    }
    const SummaSchemeSymbolName sym = summa_scheme_symbol_intern(name);
    return summa_scheme_environment_set(env,
                                        summa_scheme_binding_make(sym, summa_make_scheme_native(sym, fn, userdata)));
}

SummaSchemeError summa_scheme_call_procedure(SummaSchemeEnvironment env,
                                             SummaSchemeProcedure   proc,
                                             const SummaList        args,
                                             SummaSchemeValue*      out) {
    return summa_scheme_procedure_dispatch(env, proc, args, out);
}

SummaSchemeError summa_scheme_eval_cstr(SummaSchemeEnvironment env, const char* input, SummaSchemeValue* out) {
    if (!env || !input || !out) {
        return summa_make_error("summa_scheme_eval_cstr - invalid argument");
    }
    SummaSchemeValue     last   = summa_scheme_unspecified();
    SummaSchemeReadState rstate = {};
    const char*          cursor = input;
    while (*cursor) {
        const SummaSchemeError aerr = summa_scheme_read_skip_atmosphere_ex(&cursor, &rstate, 0);
        if (aerr.had) {
            summa_scheme_read_state_dispose(&rstate, true);
            summa_scheme_value_free(&last);
            return aerr;
        }
        if (!*cursor) {
            break;
        }
        SummaSchemeValue datum = {};
        SummaSchemeError err   = summa_scheme_read_with_state(cursor, &cursor, &rstate, &datum);
        summa_scheme_read_state_clear_labels(&rstate, err.had);
        if (err.had) {
            summa_scheme_read_state_dispose(&rstate, true);
            summa_scheme_value_free(&last);
            return err;
        }
        SummaSchemeValue result = {};
        err                     = summa_scheme_evaluate(env, datum, &result);
        summa_scheme_value_free(&datum);
        if (err.had) {
            summa_scheme_read_state_dispose(&rstate, false);
            summa_scheme_value_free(&last);
            return err;
        }
        summa_scheme_value_free(&last);
        last = result;
        if (SUMMA_SCHEME_EXITED) {
            break;
        }
    }
    summa_scheme_read_state_dispose(&rstate, false);
    *out = last;
    return summa_success();
}

#endif
