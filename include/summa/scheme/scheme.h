#ifndef SUMMA_SCHEME_H
#define SUMMA_SCHEME_H

#include <assert.h>
#include <ctype.h>
#include <errno.h>
#include <float.h>
#include <inttypes.h>
#include <limits.h>
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#define SUMMA_ARRAY_IMPLEMENTATION
#include <summa/array/array.h>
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
typedef struct SummaSchemeEnvironment_t* SummaSchemeEnvironment;
typedef struct SummaSchemePair_t*        SummaSchemePair;

SUMMA_ARRAY_GENERATE_TYPE_DEF(SummaList, list, SummaSchemeValue)

/* ── Unified cycle collector node ────────────────────────────────────────── */

typedef enum {
    SUMMA_GC_ENV = 0,
    SUMMA_GC_PAIR,
    SUMMA_GC_LIST_PAYLOAD,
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
    SummaSchemeBooleanType,
    SummaSchemeBytevectorType,
    SummaSchemeCharacterType,
    SummaSchemeComplexType,
    SummaSchemeFloatingType,
    SummaSchemeIntegerType,
    SummaSchemeNullType,
    SummaSchemePairType,
    SummaSchemeProcedureType,
    SummaSchemeRationalType,
    SummaSchemeStringType,
    SummaSchemeSymbolType,
    SummaSchemeSyntaxType,
    SummaSchemeUnspecifiedType,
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

typedef struct {
    int64_t numerator;
    int64_t denominator;
} SummaSchemeRational;

#define summa_make_scheme_rational_raw(num_, den_)                 \
    ((SummaSchemeValue){.type           = SummaSchemeRationalType, \
                        .value.rational = {.numerator = (num_), .denominator = (den_)}})

typedef struct {
    bool is_exact;
    union {
        struct {
            int64_t num;
            int64_t den;
        } exact;
        double inexact;
    } as;
} SummaSchemeReal;

typedef struct {
    SummaSchemeReal real;
    SummaSchemeReal imag;
} SummaSchemeComplex;

#define summa_make_scheme_complex(re_, im_) \
    ((SummaSchemeValue){.type = SummaSchemeComplexType, .value.complex_value = {.real = (re_), .imag = (im_)}})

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

typedef struct {
    SummaSchemeSymbolName value;
} SummaSchemeSymbol;

#define summa_make_scheme_symbol(val) \
    ((SummaSchemeValue){.type = SummaSchemeSymbolType, .value.symbol = {.value = summa_scheme_symbol_intern(val)}})

#define summa_make_scheme_symbol_name(name_) \
    ((SummaSchemeValue){.type = SummaSchemeSymbolType, .value.symbol = {.value = (name_)}})

SUMMA_ARRAY_GENERATE_TYPE(SummaSchemeSymbolList, symbol_list, SummaSchemeSymbol)

typedef SummaSchemeError (*SummaSchemeNativeFn)(const SummaSchemeEnvironment env,
                                                const SummaList              args,
                                                void*                        userdata,
                                                SummaSchemeValue*            out);

typedef struct {
    SummaSchemeSymbolName  name;
    SummaSchemeSymbolList  bindings;
    SummaSchemeSymbolName  rest_param;
    SummaList              body;
    bool                   body_counted;
    uint64_t               proc_id;
    SummaSchemeEnvironment closure;
    SummaSchemeNativeFn    native;
    void*                  native_userdata;
} SummaSchemeProcedure;

#define summa_make_scheme_procedure(name_, bindings_, body_)         \
    ((SummaSchemeValue){.type            = SummaSchemeProcedureType, \
                        .value.procedure = {                         \
                            .name            = (name_),              \
                            .bindings        = (bindings_),          \
                            .rest_param      = nullptr,              \
                            .body            = (body_),              \
                            .body_counted    = false,                \
                            .proc_id         = 0,                    \
                            .closure         = nullptr,              \
                            .native          = nullptr,              \
                            .native_userdata = nullptr,              \
                        }})

#define summa_make_scheme_closure(name_, bindings_, body_, closure_) \
    ((SummaSchemeValue){.type            = SummaSchemeProcedureType, \
                        .value.procedure = {                         \
                            .name            = (name_),              \
                            .bindings        = (bindings_),          \
                            .rest_param      = nullptr,              \
                            .body            = (body_),              \
                            .body_counted    = false,                \
                            .proc_id         = 0,                    \
                            .closure         = (closure_),           \
                            .native          = nullptr,              \
                            .native_userdata = nullptr,              \
                        }})

#define summa_make_scheme_native(name_, fn_, userdata_)              \
    ((SummaSchemeValue){.type            = SummaSchemeProcedureType, \
                        .value.procedure = {                         \
                            .name            = (name_),              \
                            .bindings        = nullptr,              \
                            .rest_param      = nullptr,              \
                            .body            = nullptr,              \
                            .body_counted    = false,                \
                            .proc_id         = 0,                    \
                            .closure         = nullptr,              \
                            .native          = (fn_),                \
                            .native_userdata = (userdata_),          \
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

typedef struct {
    SummaSchemeSymbolName name;
    SummaSchemeSymbolList literals;
    SummaList             patterns;
    SummaList             templates;
    bool                  payloads_counted;
} SummaSchemeSyntax;

#define summa_make_scheme_syntax(name_, literals_, patterns_, templates_) \
    ((SummaSchemeValue){.type         = SummaSchemeSyntaxType,            \
                        .value.syntax = {                                 \
                            .name             = (name_),                  \
                            .literals         = (literals_),              \
                            .patterns         = (patterns_),              \
                            .templates        = (templates_),             \
                            .payloads_counted = false,                    \
                        }})

typedef union {
    SummaSchemeBoolean    boolean;
    SummaSchemeBytevector bytevector;
    SummaSchemeCharacter  character;
    SummaSchemeComplex    complex_value;
    SummaSchemeFloating   floating;
    SummaSchemeInteger    integer;
    SummaSchemePair       pair;
    SummaSchemeProcedure  procedure;
    SummaSchemeRational   rational;
    SummaSchemeString     string;
    SummaSchemeSymbol     symbol;
    SummaSchemeSyntax     syntax;
    SummaSchemeVector     vector;
} SummaSchemeValueUnion;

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
    SummaSchemeValue      value;
} SummaSchemeBinding;

#define summa_scheme_binding_make(name_, value_) \
    (SummaSchemeBinding) {                       \
        .name = name_, .value = value_           \
    }

SUMMA_ARRAY_GENERATE_TYPE(SummaSchemeBindingList, binding_list, SummaSchemeBinding)

struct SummaSchemeEnvironment_t {
    SummaSchemeGCNode        gc;
    SummaSchemeBindingList_t bindings;
    SummaSchemeEnvironment   parent;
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

#define SUMMA_SCHEME_MACRO_MAX_DEPTH 128
#define SUMMA_SCHEME_MAX_DEPTH 2000
#define SUMMA_SCHEME_READ_MAX_DEPTH 200

#pragma endregion REPL

#endif

#ifdef SUMMA_SCHEME_IMPLEMENTATION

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

static SummaSchemeSymbolName SUMMA_SCHEME_SYMBOL_LAMBDA       = nullptr;
static SummaSchemeSymbolName SUMMA_SCHEME_SYMBOL_ELSE         = nullptr;
static SummaSchemeSymbolName SUMMA_SCHEME_SYMBOL_SYNTAX_RULES = nullptr;
static SummaSchemeSymbolName SUMMA_SCHEME_SYMBOL_ELLIPSIS     = nullptr;
static SummaSchemeSymbolName SUMMA_SCHEME_SYMBOL_UNDERSCORE   = nullptr;
static SummaSchemeSymbolName SUMMA_SCHEME_SYMBOL_QUOTE        = nullptr;
static SummaSchemeSymbolName SUMMA_SCHEME_SYMBOL_LET          = nullptr;
static SummaSchemeSymbolName SUMMA_SCHEME_SYMBOL_LET_STAR     = nullptr;
static SummaSchemeSymbolName SUMMA_SCHEME_SYMBOL_LETREC       = nullptr;
static SummaSchemeSymbolName SUMMA_SCHEME_SYMBOL_LAMBDA_KW    = nullptr;
static SummaSchemeSymbolName SUMMA_SCHEME_SYMBOL_DEFINE_KW    = nullptr;

static FILE*    SUMMA_SCHEME_OUTPUT          = nullptr;
static uint64_t SUMMA_SCHEME_GENSYM_COUNTER  = 0;
static uint64_t SUMMA_SCHEME_PROC_ID_COUNTER = 0;

void summa_scheme_set_output(FILE* out) {
    SUMMA_SCHEME_OUTPUT = out;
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

/* ── Portable C23 128-bit & exact numeric helpers ───────────────────────── */

typedef struct {
    uint64_t hi;
    uint64_t lo;
} SummaSchemeU128;

typedef struct {
    bool            neg;
    SummaSchemeU128 mag;
} SummaSchemeI128;

static SummaSchemeU128 summa_u128_from_u64(uint64_t x) {
    return (SummaSchemeU128){.hi = 0, .lo = x};
}

static int summa_u128_cmp(SummaSchemeU128 a, SummaSchemeU128 b) {
    if (a.hi != b.hi) {
        return a.hi < b.hi ? -1 : 1;
    }
    if (a.lo != b.lo) {
        return a.lo < b.lo ? -1 : 1;
    }
    return 0;
}

static SummaSchemeU128 summa_u128_add(SummaSchemeU128 a, SummaSchemeU128 b) {
    const uint64_t lo    = a.lo + b.lo;
    const uint64_t carry = lo < a.lo ? 1ULL : 0ULL;
    return (SummaSchemeU128){.hi = a.hi + b.hi + carry, .lo = lo};
}

static SummaSchemeU128 summa_u128_sub(SummaSchemeU128 a, SummaSchemeU128 b) {
    const uint64_t borrow = a.lo < b.lo ? 1ULL : 0ULL;
    return (SummaSchemeU128){.hi = a.hi - b.hi - borrow, .lo = a.lo - b.lo};
}

static SummaSchemeU128 summa_u128_mul_u64(uint64_t a, uint64_t b) {
    const uint64_t a0 = a & 0xFFFFFFFFULL;
    const uint64_t a1 = a >> 32;
    const uint64_t b0 = b & 0xFFFFFFFFULL;
    const uint64_t b1 = b >> 32;

    const uint64_t p00 = a0 * b0;
    const uint64_t p01 = a0 * b1;
    const uint64_t p10 = a1 * b0;
    const uint64_t p11 = a1 * b1;

    const uint64_t mid = (p00 >> 32) + (p01 & 0xFFFFFFFFULL) + (p10 & 0xFFFFFFFFULL);
    const uint64_t hi  = p11 + (p01 >> 32) + (p10 >> 32) + (mid >> 32);
    const uint64_t lo  = (p00 & 0xFFFFFFFFULL) | (mid << 32);
    return (SummaSchemeU128){.hi = hi, .lo = lo};
}

static void
summa_u128_divmod(SummaSchemeU128 num, SummaSchemeU128 den, SummaSchemeU128* out_q, SummaSchemeU128* out_r) {
    SummaSchemeU128 q = {0, 0};
    SummaSchemeU128 r = {0, 0};
    for (int bit = 127; bit >= 0; bit--) {
        r                      = (SummaSchemeU128){.hi = (r.hi << 1) | (r.lo >> 63), .lo = r.lo << 1};
        const uint64_t bit_val = bit >= 64 ? ((num.hi >> (bit - 64)) & 1ULL) : ((num.lo >> bit) & 1ULL);
        r.lo |= bit_val;
        if (summa_u128_cmp(r, den) >= 0) {
            r = summa_u128_sub(r, den);
            if (bit >= 64) {
                q.hi |= (1ULL << (bit - 64));
            } else {
                q.lo |= (1ULL << bit);
            }
        }
    }
    if (out_q) {
        *out_q = q;
    }
    if (out_r) {
        *out_r = r;
    }
}

static SummaSchemeU128 summa_u128_gcd(SummaSchemeU128 a, SummaSchemeU128 b) {
    while (b.hi != 0 || b.lo != 0) {
        if (a.hi == 0 && b.hi == 0) {
            uint64_t x = a.lo;
            uint64_t y = b.lo;
            while (y != 0) {
                const uint64_t t = x % y;
                x                = y;
                y                = t;
            }
            return summa_u128_from_u64(x);
        }
        SummaSchemeU128 r = {0, 0};
        summa_u128_divmod(a, b, nullptr, &r);
        a = b;
        b = r;
    }
    return a;
}

static uint64_t summa_i64_abs_u64(int64_t x) {
    return x < 0 ? (0ULL - (uint64_t)x) : (uint64_t)x;
}

static SummaSchemeI128 summa_i128_from_u128(bool neg, SummaSchemeU128 mag) {
    if (mag.hi == 0 && mag.lo == 0) {
        return (SummaSchemeI128){.neg = false, .mag = {0, 0}};
    }
    return (SummaSchemeI128){.neg = neg, .mag = mag};
}

static SummaSchemeI128 summa_i128_add(SummaSchemeI128 a, SummaSchemeI128 b) {
    if (a.neg == b.neg) {
        return summa_i128_from_u128(a.neg, summa_u128_add(a.mag, b.mag));
    }
    const int c = summa_u128_cmp(a.mag, b.mag);
    if (c == 0) {
        return (SummaSchemeI128){.neg = false, .mag = {0, 0}};
    }
    if (c > 0) {
        return summa_i128_from_u128(a.neg, summa_u128_sub(a.mag, b.mag));
    }
    return summa_i128_from_u128(b.neg, summa_u128_sub(b.mag, a.mag));
}

static SummaSchemeI128 summa_i128_sub(SummaSchemeI128 a, SummaSchemeI128 b) {
    b.neg = !b.neg;
    return summa_i128_add(a, b);
}

static SummaSchemeI128 summa_i128_mul_i64(int64_t a, int64_t b) {
    if (a == 0 || b == 0) {
        return (SummaSchemeI128){.neg = false, .mag = {0, 0}};
    }
    return (SummaSchemeI128){.neg = ((a < 0) != (b < 0)),
                             .mag = summa_u128_mul_u64(summa_i64_abs_u64(a), summa_i64_abs_u64(b))};
}

static int summa_i128_cmp(SummaSchemeI128 a, SummaSchemeI128 b) {
    const bool az = (a.mag.hi == 0 && a.mag.lo == 0);
    const bool bz = (b.mag.hi == 0 && b.mag.lo == 0);
    if (az && bz) {
        return 0;
    }
    if (!az && a.neg && (bz || !b.neg)) {
        return -1;
    }
    if ((az || !a.neg) && !bz && b.neg) {
        return 1;
    }
    const int mc = summa_u128_cmp(a.mag, b.mag);
    return a.neg ? -mc : mc;
}

static bool summa_i128_to_i64(SummaSchemeI128 a, int64_t* out) {
    if (a.mag.hi != 0) {
        return false;
    }
    if (!a.neg) {
        if (a.mag.lo > (uint64_t)INT64_MAX) {
            return false;
        }
        *out = (int64_t)a.mag.lo;
        return true;
    }
    const uint64_t min_mag = (uint64_t)INT64_MAX + 1ULL;
    if (a.mag.lo > min_mag) {
        return false;
    }
    *out = (a.mag.lo == min_mag) ? INT64_MIN : -(int64_t)a.mag.lo;
    return true;
}

static bool summa_scheme_rational_reduce_i128(const char*       name,
                                              SummaSchemeI128   num,
                                              SummaSchemeI128   den,
                                              int64_t*          out_num,
                                              int64_t*          out_den,
                                              SummaSchemeError* err) {
    if (den.mag.hi == 0 && den.mag.lo == 0) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - division by zero", name);
        *err = summa_make_error(ERROR_MESSAGE);
        return false;
    }
    if (num.mag.hi == 0 && num.mag.lo == 0) {
        *out_num = 0;
        *out_den = 1;
        return true;
    }
    const bool            neg = (num.neg != den.neg);
    const SummaSchemeU128 g   = summa_u128_gcd(num.mag, den.mag);
    SummaSchemeU128       rn  = {0, 0};
    SummaSchemeU128       rd  = {0, 0};
    summa_u128_divmod(num.mag, g, &rn, nullptr);
    summa_u128_divmod(den.mag, g, &rd, nullptr);
    if (!summa_i128_to_i64(summa_i128_from_u128(neg, rn), out_num) ||
        !summa_i128_to_i64(summa_i128_from_u128(false, rd), out_den)) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - exact rational overflow", name);
        *err = summa_make_error(ERROR_MESSAGE);
        return false;
    }
    return true;
}

static SummaSchemeValue summa_scheme_value_from_real(SummaSchemeReal r) {
    if (!r.is_exact) {
        return summa_make_scheme_floating(r.as.inexact);
    }
    if (r.as.exact.den == 1) {
        return summa_make_scheme_integer(r.as.exact.num);
    }
    return summa_make_scheme_rational_raw(r.as.exact.num, r.as.exact.den);
}

static SummaSchemeValue summa_scheme_make_complex_parts(SummaSchemeReal re, SummaSchemeReal im) {
    if (im.is_exact && im.as.exact.num == 0) {
        return summa_scheme_value_from_real(re);
    }
    return summa_make_scheme_complex(re, im);
}

static SummaSchemeReal summa_scheme_real_from_i64(int64_t x) {
    return (SummaSchemeReal){.is_exact = true, .as.exact = {.num = x, .den = 1}};
}

static SummaSchemeReal summa_scheme_real_from_double(double d) {
    return (SummaSchemeReal){.is_exact = false, .as.inexact = d};
}

static double summa_scheme_real_to_double(SummaSchemeReal r) {
    if (!r.is_exact) {
        return r.as.inexact;
    }
    return (double)r.as.exact.num / (double)r.as.exact.den;
}

static bool summa_scheme_real_is_zero(SummaSchemeReal r) {
    return r.is_exact ? (r.as.exact.num == 0) : (r.as.inexact == 0.0);
}

static bool summa_scheme_real_exact_from_double(double d, int64_t* out_num, int64_t* out_den) {
    if (!isfinite(d)) {
        return false;
    }
    if (d == 0.0) {
        *out_num = 0;
        *out_den = 1;
        return true;
    }
    const bool   neg  = signbit(d);
    int          exp  = 0;
    const double m    = frexp(fabs(d), &exp);
    uint64_t     mant = (uint64_t)ldexp(m, 53);
    int          sh   = exp - 53;
    while (sh < 0 && (mant & 1ULL) == 0) {
        mant >>= 1;
        sh++;
    }
    if (sh >= 0) {
        if (sh >= 64) {
            return false;
        }
        if (sh > 0 && (mant >> (64 - sh)) != 0) {
            return false;
        }
        const uint64_t mag = mant << sh;
        if (!neg && mag > (uint64_t)INT64_MAX) {
            return false;
        }
        if (neg && mag > (uint64_t)INT64_MAX + 1ULL) {
            return false;
        }
        *out_num = neg ? ((mag == (uint64_t)INT64_MAX + 1ULL) ? INT64_MIN : -(int64_t)mag) : (int64_t)mag;
        *out_den = 1;
        return true;
    }
    const int denom_bits = -sh;
    if (denom_bits > 62 || mant > (uint64_t)INT64_MAX) {
        return false;
    }
    *out_num = neg ? -(int64_t)mant : (int64_t)mant;
    *out_den = (int64_t)(1ULL << denom_bits);
    return true;
}

/* Exact comparison between exact rational (a/b, b >= 1) and arbitrary double d.
 * Returns -2 on NaN, else -1 / 0 / +1. */
static int summa_scheme_exact_cmp_double(int64_t a, int64_t b, double d) {
    if (isnan(d)) {
        return -2;
    }
    if (isinf(d)) {
        return d > 0.0 ? -1 : 1;
    }
    if (a == 0) {
        return d > 0.0 ? -1 : (d < 0.0 ? 1 : 0);
    }
    if (d == 0.0) {
        return a < 0 ? -1 : 1;
    }
    const bool aneg = a < 0;
    const bool dneg = signbit(d);
    if (aneg != dneg) {
        return aneg ? -1 : 1;
    }

    const uint64_t au = summa_i64_abs_u64(a);
    const uint64_t bu = (uint64_t)b;
    const double   ad = fabs(d);

    const uint64_t q = au / bu;
    uint64_t       r = au % bu;

    /* Maximum magnitude of a/b is 2^63 when a == INT64_MIN, b == 1. */
    if (ad >= 9223372036854775808.0) {
        if (ad > 9223372036854775808.0) {
            return aneg ? 1 : -1;
        }
        const int mc = (q == (uint64_t)INT64_MAX + 1ULL) ? 0 : -1;
        return aneg ? -mc : mc;
    }

    double         d_int_f = 0.0;
    const double   d_frac  = modf(ad, &d_int_f);
    const uint64_t d_int   = (uint64_t)d_int_f;
    if (q != d_int) {
        const int mc = q < d_int ? -1 : 1;
        return aneg ? -mc : mc;
    }

    if (r == 0) {
        if (d_frac == 0.0) {
            return 0;
        }
        return aneg ? 1 : -1;
    }
    if (d_frac == 0.0) {
        return aneg ? -1 : 1;
    }

    /* Compare r/bu in (0, 1) with d_frac in (0, 1) bit-by-bit. Since 1/bu >= 2^-63,
     * any d_frac < 2^-64 is strictly smaller than r/bu. */
    int          fexp  = 0;
    const double fmant = frexp(d_frac, &fexp);
    if (fexp < -64) {
        return aneg ? -1 : 1;
    }
    const uint64_t mant53 = (uint64_t)ldexp(fmant, 53);
    const int      total  = 53 - fexp;
    for (int i = 0; i < total; i++) {
        r *= 2ULL;
        const uint64_t rbit = r >= bu ? 1ULL : 0ULL;
        if (rbit) {
            r -= bu;
        }
        const int      shift_idx = i + fexp;
        const uint64_t dbit      = (shift_idx >= 0 && shift_idx < 53) ? ((mant53 >> (52 - shift_idx)) & 1ULL) : 0ULL;
        if (rbit != dbit) {
            const int mc = rbit < dbit ? -1 : 1;
            return aneg ? -mc : mc;
        }
    }
    if (r != 0) {
        return aneg ? -1 : 1;
    }
    return 0;
}

static int summa_scheme_real_cmp(SummaSchemeReal a, SummaSchemeReal b) {
    if (a.is_exact && b.is_exact) {
        if (a.as.exact.den == 1 && b.as.exact.den == 1) {
            const int64_t x = a.as.exact.num;
            const int64_t y = b.as.exact.num;
            return x < y ? -1 : (x > y ? 1 : 0);
        }
        const SummaSchemeI128 lhs = summa_i128_mul_i64(a.as.exact.num, b.as.exact.den);
        const SummaSchemeI128 rhs = summa_i128_mul_i64(b.as.exact.num, a.as.exact.den);
        return summa_i128_cmp(lhs, rhs);
    }
    if (!a.is_exact && !b.is_exact) {
        const double x = a.as.inexact;
        const double y = b.as.inexact;
        if (isnan(x) || isnan(y)) {
            return -2;
        }
        return x < y ? -1 : (x > y ? 1 : 0);
    }
    if (a.is_exact) {
        return summa_scheme_exact_cmp_double(a.as.exact.num, a.as.exact.den, b.as.inexact);
    }
    const int c = summa_scheme_exact_cmp_double(b.as.exact.num, b.as.exact.den, a.as.inexact);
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

static void summa_scheme_format_real_into(SummaSchemeReal r, int radix, char* buf, size_t cap) {
    if (!r.is_exact) {
        summa_scheme_format_double(r.as.inexact, buf, cap);
        return;
    }
    if (r.as.exact.den == 1) {
        summa_scheme_format_i64_radix(r.as.exact.num, radix, buf, cap);
        return;
    }
    char num_buf[80];
    char den_buf[80];
    summa_scheme_format_i64_radix(r.as.exact.num, radix, num_buf, sizeof(num_buf));
    summa_scheme_format_i64_radix(r.as.exact.den, radix, den_buf, sizeof(den_buf));
    snprintf(buf, cap, "%.70s/%.70s", num_buf, den_buf);
}

static bool summa_scheme_format_number_value(const SummaSchemeValue* v, int radix, char* buf, size_t cap) {
    switch (v->type) {
    case SummaSchemeIntegerType: {
        summa_scheme_format_i64_radix(v->value.integer.value, radix, buf, cap);
        return true;
    }
    case SummaSchemeRationalType: {
        const SummaSchemeReal r = {
            .is_exact = true, .as.exact = {.num = v->value.rational.numerator, .den = v->value.rational.denominator}};
        summa_scheme_format_real_into(r, radix, buf, cap);
        return true;
    }
    case SummaSchemeFloatingType: {
        if (radix != 10) {
            return false;
        }
        summa_scheme_format_double(v->value.floating.value, buf, cap);
        return true;
    }
    case SummaSchemeComplexType: {
        if (radix != 10 && (!v->value.complex_value.real.is_exact || !v->value.complex_value.imag.is_exact)) {
            return false;
        }
        char re_buf[160];
        char im_buf[160];
        summa_scheme_format_real_into(v->value.complex_value.real, radix, re_buf, sizeof(re_buf));
        summa_scheme_format_real_into(v->value.complex_value.imag, radix, im_buf, sizeof(im_buf));
        if (im_buf[0] == '+' || im_buf[0] == '-') {
            snprintf(buf, cap, "%.140s%.140si", re_buf, im_buf);
        } else {
            snprintf(buf, cap, "%.140s+%.140si", re_buf, im_buf);
        }
        return true;
    }
    default:
        return false;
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

typedef enum {
    SummaSchemeStepValue, /* `*out` holds the answer. */
    SummaSchemeStepTail,  /* Evaluate `expression` in `environment`. */
} SummaSchemeStepKind;

typedef struct {
    SummaSchemeStepKind     kind;
    const SummaSchemeValue* expression;
    SummaSchemeEnvironment  environment;
    bool                    enters_body;
    SummaList               body_list;
    bool                    body_list_counted;
    SummaSchemeValue        body_operator;
} SummaSchemeStep;

static SummaSchemeError summa_scheme_apply(const SummaSchemeEnvironment env,
                                           const SummaSchemeProcedure   proc,
                                           const SummaSchemeFormView*   form,
                                           SummaSchemeValue*            out,
                                           SummaSchemeStep*             step);

typedef SummaSchemeError (*SummaSchemeSpecialFormFn)(const SummaSchemeEnvironment env,
                                                     const SummaSchemeFormView*   form,
                                                     SummaSchemeValue*            out,
                                                     SummaSchemeStep*             step);

static SummaSchemeSpecialFormFn summa_scheme_special_form_lookup(SummaSchemeSymbolName name);

static SummaSchemeError summa_scheme_evaluate_sequence_tail(const SummaSchemeEnvironment env,
                                                            const SummaSchemeValue*      items,
                                                            size_t                       count,
                                                            size_t                       start,
                                                            SummaSchemeValue*            out,
                                                            SummaSchemeStep*             step);

static SummaSchemeError summa_scheme_evaluate_sequence_tail_view(const SummaSchemeEnvironment env,
                                                                 const SummaSchemeFormView*   form,
                                                                 size_t                       start,
                                                                 SummaSchemeValue*            out,
                                                                 SummaSchemeStep*             step);

static SummaSchemeError summa_scheme_evaluate_sequence(
    const SummaSchemeEnvironment env, const SummaList items, bool items_counted, size_t start, SummaSchemeValue* out);

#define summa_scheme_step_value()                                 \
    ((SummaSchemeStep){.kind              = SummaSchemeStepValue, \
                       .expression        = nullptr,              \
                       .environment       = nullptr,              \
                       .enters_body       = false,                \
                       .body_list         = nullptr,              \
                       .body_list_counted = false,                \
                       .body_operator     = {0}})

static void summa_scheme_step_set_tail(SummaSchemeStep*             step,
                                       const SummaSchemeValue*      expression,
                                       const SummaSchemeEnvironment environment) {
    step->kind        = SummaSchemeStepTail;
    step->expression  = expression;
    step->environment = summa_scheme_environment_acquire(environment);
}

static void summa_scheme_step_release(SummaSchemeStep* step) {
    summa_scheme_environment_release(step->environment);
    if (step->body_list_counted) {
        summa_scheme_counted_body_release(step->body_list);
    }
    summa_scheme_value_free(&step->body_operator);
    *step = summa_scheme_step_value();
}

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

static bool summa_scheme_u128_mul_add_digit(SummaSchemeU128* acc, unsigned base, unsigned digit) {
    const uint64_t hi_max = UINT64_MAX / base;
    if (acc->hi > hi_max) {
        return false;
    }
    const SummaSchemeU128 lo_prod = summa_u128_mul_u64(acc->lo, base);
    const uint64_t        hi_term = acc->hi * base;
    if (hi_term > UINT64_MAX - lo_prod.hi) {
        return false;
    }
    const SummaSchemeU128 scaled = {.hi = hi_term + lo_prod.hi, .lo = lo_prod.lo};
    const SummaSchemeU128 sum    = summa_u128_add(scaled, summa_u128_from_u64(digit));
    if (sum.hi < scaled.hi) {
        return false;
    }
    *acc = sum;
    return true;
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

        SummaSchemeU128 num_mag = {0, 0};
        SummaSchemeU128 den_mag = {0, 0};
        double          dnum    = 0.0;
        double          dden    = 0.0;
        bool            fits_u  = true;
        for (size_t k = int_start; k < int_end; k++) {
            const int dg = summa_scheme_digit_in_radix(s[k], radix);
            dnum         = dnum * (double)radix + (double)dg;
            if (fits_u && !summa_scheme_u128_mul_add_digit(&num_mag, (unsigned)radix, (unsigned)dg)) {
                fits_u = false;
            }
        }
        for (size_t k = den_start; k < p; k++) {
            const int dg = summa_scheme_digit_in_radix(s[k], radix);
            dden         = dden * (double)radix + (double)dg;
            if (fits_u && !summa_scheme_u128_mul_add_digit(&den_mag, (unsigned)radix, (unsigned)dg)) {
                fits_u = false;
            }
        }
        if (dden == 0.0) {
            return false;
        }
        *out_has_sign = has_sign;
        *io_pos       = p;
        if (exactness == 2) {
            *out_any_inexact = true;
            const double val = (neg ? -dnum : dnum) / dden;
            *out_real        = summa_scheme_real_from_double(val);
            return true;
        }
        if (!fits_u) {
            return false;
        }
        int64_t          rn   = 0;
        int64_t          rd   = 1;
        SummaSchemeError rerr = summa_success();
        if (!summa_scheme_rational_reduce_i128(
                "read", summa_i128_from_u128(neg, num_mag), summa_i128_from_u128(false, den_mag), &rn, &rd, &rerr)) {
            return false;
        }
        *out_real = (SummaSchemeReal){.is_exact = true, .as.exact = {.num = rn, .den = rd}};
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
        char   dbuf[256];
        size_t di = 0;
        if (neg) {
            dbuf[di++] = '-';
        }
        for (size_t k = int_start; k < int_end && di + 2 < sizeof(dbuf); k++) {
            dbuf[di++] = s[k];
        }
        if (has_dot && di + 2 < sizeof(dbuf)) {
            dbuf[di++] = '.';
            for (size_t k = frac_start; k < frac_end && di + 2 < sizeof(dbuf); k++) {
                dbuf[di++] = s[k];
            }
        }
        if (has_exp && di + 4 < sizeof(dbuf)) {
            dbuf[di++] = 'e';
            if (exp_neg) {
                dbuf[di++] = '-';
            }
            for (size_t k = exp_start; k < exp_end && di + 2 < sizeof(dbuf); k++) {
                dbuf[di++] = s[k];
            }
        }
        dbuf[di]         = '\0';
        char*        end = nullptr;
        const double dv  = strtod(dbuf, &end);
        if (!end || end == dbuf || *end != '\0') {
            return false;
        }

        *out_has_sign = has_sign;
        *io_pos       = p;

        if (exactness == 1) {
            int64_t exp_val = 0;
            bool    exp_ok  = true;
            for (size_t k = exp_start; k < exp_end; k++) {
                if (exp_val > 1000) {
                    exp_ok = false;
                    break;
                }
                exp_val = exp_val * 10 + (s[k] - '0');
            }
            if (exp_neg) {
                exp_val = -exp_val;
            }
            const int64_t   frac_len = (int64_t)(frac_end - frac_start);
            const int64_t   scale10  = exp_val - frac_len;
            SummaSchemeU128 mant     = {0, 0};
            bool            mant_ok  = exp_ok;
            for (size_t k = int_start; k < int_end && mant_ok; k++) {
                if (!summa_scheme_u128_mul_add_digit(&mant, 10u, (unsigned)(s[k] - '0'))) {
                    mant_ok = false;
                }
            }
            for (size_t k = frac_start; k < frac_end && mant_ok; k++) {
                if (!summa_scheme_u128_mul_add_digit(&mant, 10u, (unsigned)(s[k] - '0'))) {
                    mant_ok = false;
                }
            }
            if (mant_ok && scale10 >= -38 && scale10 <= 38) {
                SummaSchemeU128 den_u = summa_u128_from_u64(1ULL);
                if (scale10 > 0) {
                    for (int64_t s10 = 0; s10 < scale10 && mant_ok; s10++) {
                        mant_ok = summa_scheme_u128_mul_add_digit(&mant, 10u, 0u);
                    }
                } else if (scale10 < 0) {
                    for (int64_t s10 = 0; s10 < -scale10 && mant_ok; s10++) {
                        mant_ok = summa_scheme_u128_mul_add_digit(&den_u, 10u, 0u);
                    }
                }
                if (mant_ok) {
                    int64_t          rn   = 0;
                    int64_t          rd   = 1;
                    SummaSchemeError rerr = summa_success();
                    if (summa_scheme_rational_reduce_i128("read",
                                                          summa_i128_from_u128(neg, mant),
                                                          summa_i128_from_u128(false, den_u),
                                                          &rn,
                                                          &rd,
                                                          &rerr)) {
                        *out_real = (SummaSchemeReal){.is_exact = true, .as.exact = {.num = rn, .den = rd}};
                        return true;
                    }
                }
            }
            int64_t rn = 0;
            int64_t rd = 1;
            if (!summa_scheme_real_exact_from_double(dv, &rn, &rd)) {
                return false;
            }
            *out_real = (SummaSchemeReal){.is_exact = true, .as.exact = {.num = rn, .den = rd}};
            return true;
        }

        *out_any_inexact = true;
        *out_real        = summa_scheme_real_from_double(dv);
        return true;
    }

    /* Integer digits only. */
    SummaSchemeU128 mag    = {0, 0};
    double          dval   = 0.0;
    bool            fits_u = true;
    for (size_t k = int_start; k < int_end; k++) {
        const int dg = summa_scheme_digit_in_radix(s[k], radix);
        dval         = dval * (double)radix + (double)dg;
        if (fits_u && !summa_scheme_u128_mul_add_digit(&mag, (unsigned)radix, (unsigned)dg)) {
            fits_u = false;
        }
    }
    *out_has_sign = has_sign;
    *io_pos       = p;
    if (exactness == 2) {
        *out_any_inexact = true;
        *out_real        = summa_scheme_real_from_double(neg ? -dval : dval);
        return true;
    }
    int64_t iv = 0;
    if (!fits_u || !summa_i128_to_i64(summa_i128_from_u128(neg, mag), &iv)) {
        return false;
    }
    *out_real = summa_scheme_real_from_i64(iv);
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
        const SummaSchemeReal re =
            (exactness == 2) ? summa_scheme_real_from_double(0.0) : summa_scheme_real_from_i64(0);
        const int64_t         sgn = (str[pos] == '-') ? -1 : 1;
        const SummaSchemeReal im =
            (exactness == 2) ? summa_scheme_real_from_double((double)sgn) : summa_scheme_real_from_i64(sgn);
        *out = summa_scheme_make_complex_parts(re, im);
        return true;
    }

    SummaSchemeReal re          = {0};
    bool            re_sign     = false;
    bool            any_inexact = false;
    size_t          cur         = pos;
    if (!summa_scheme_parse_real_part(str, len, &cur, radix, exactness, &re_sign, &any_inexact, &re)) {
        return false;
    }
    if (cur == len) {
        *out = summa_scheme_value_from_real(re);
        return true;
    }

    if ((str[cur] == 'i' || str[cur] == 'I') && cur + 1 == len) {
        if (!re_sign) {
            return false;
        }
        const SummaSchemeReal zero_re =
            (exactness == 2) ? summa_scheme_real_from_double(0.0) : summa_scheme_real_from_i64(0);
        *out = summa_scheme_make_complex_parts(zero_re, re);
        return true;
    }

    if (str[cur] == '@') {
        cur++;
        SummaSchemeReal angle    = {0};
        bool            ang_sign = false;
        if (!summa_scheme_parse_real_part(str, len, &cur, radix, exactness, &ang_sign, &any_inexact, &angle) ||
            cur != len) {
            return false;
        }
        if (exactness != 2 && angle.is_exact && summa_scheme_real_is_zero(angle)) {
            *out = summa_scheme_value_from_real(re);
            return true;
        }
        if (exactness != 2 && re.is_exact && summa_scheme_real_is_zero(re) &&
            isfinite(summa_scheme_real_to_double(angle))) {
            *out = summa_make_scheme_integer(0);
            return true;
        }
        const double r = summa_scheme_real_to_double(re);
        const double t = summa_scheme_real_to_double(angle);
        const double x = r * cos(t);
        const double y = r * sin(t);
        if (exactness == 1) {
            int64_t xn = 0, xd = 1, yn = 0, yd = 1;
            if (!summa_scheme_real_exact_from_double(x, &xn, &xd) ||
                !summa_scheme_real_exact_from_double(y, &yn, &yd)) {
                return false;
            }
            *out = summa_scheme_make_complex_parts(
                (SummaSchemeReal){.is_exact = true, .as.exact = {.num = xn, .den = xd}},
                (SummaSchemeReal){.is_exact = true, .as.exact = {.num = yn, .den = yd}});
            return true;
        }
        *out = summa_scheme_make_complex_parts(summa_scheme_real_from_double(x), summa_scheme_real_from_double(y));
        return true;
    }

    if (str[cur] == '+' || str[cur] == '-') {
        SummaSchemeReal im = {0};
        if (cur + 2 == len && (str[cur + 1] == 'i' || str[cur + 1] == 'I')) {
            const int64_t sgn = (str[cur] == '-') ? -1 : 1;
            im = (exactness == 2) ? summa_scheme_real_from_double((double)sgn) : summa_scheme_real_from_i64(sgn);
            cur += 2;
        } else {
            bool im_sign = false;
            if (!summa_scheme_parse_real_part(str, len, &cur, radix, exactness, &im_sign, &any_inexact, &im)) {
                return false;
            }
            if (cur + 1 != len || (str[cur] != 'i' && str[cur] != 'I')) {
                return false;
            }
        }
        if (exactness == 2) {
            re = summa_scheme_real_from_double(summa_scheme_real_to_double(re));
            im = summa_scheme_real_from_double(summa_scheme_real_to_double(im));
        }
        *out = summa_scheme_make_complex_parts(re, im);
        return true;
    }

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
    case SummaSchemeComplexType:
    case SummaSchemeFloatingType:
    case SummaSchemeIntegerType:
    case SummaSchemeRationalType: {
        summa_scheme_format_number_value(value, 10, buffer, size);
    } break;
    case SummaSchemeNullType: {
        snprintf(buffer, size, "()");
    } break;
    case SummaSchemePairType: {
        snprintf(buffer, size, "a pair");
    } break;
    case SummaSchemeProcedureType: {
        snprintf(buffer, size, "#<procedure %s>", value->value.procedure.name->value);
    } break;
    case SummaSchemeStringType: {
        snprintf(buffer, size, "\"%.100s\"", value->value.string.value->value);
    } break;
    case SummaSchemeSymbolType: {
        snprintf(buffer, size, "%.120s", value->value.symbol.value->value);
    } break;
    case SummaSchemeSyntaxType: {
        snprintf(buffer, size, "#<syntax %s>", value->value.syntax.name->value);
    } break;
    case SummaSchemeUnspecifiedType: {
        snprintf(buffer, size, "#<unspecified>");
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

static SummaSchemeError summa_scheme_macro_expand(SummaSchemeSyntax          syntax,
                                                  const SummaSchemeFormView* form,
                                                  const SummaSchemeValue*    raw_form,
                                                  SummaSchemeValue*          out);

static SummaSchemeError
summa_scheme_evaluate_inner(const SummaSchemeEnvironment env, const SummaSchemeValue in, SummaSchemeValue* out);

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
    const SummaSchemeError err = summa_scheme_evaluate_inner(env, in, out);
    SUMMA_SCHEME_DEPTH--;
    return err;
}

static SummaSchemeError summa_scheme_evaluate_step(const SummaSchemeEnvironment env,
                                                   const SummaSchemeValue*      in,
                                                   SummaSchemeValue*            out,
                                                   SummaSchemeStep*             step) {
    switch (in->type) {
    case SummaSchemeBooleanType:
    case SummaSchemeBytevectorType:
    case SummaSchemeCharacterType:
    case SummaSchemeComplexType:
    case SummaSchemeFloatingType:
    case SummaSchemeIntegerType:
    case SummaSchemeNullType:
    case SummaSchemeProcedureType:
    case SummaSchemeRationalType:
    case SummaSchemeStringType:
    case SummaSchemeSyntaxType:
    case SummaSchemeUnspecifiedType:
    case SummaSchemeVectorType: {
        return summa_scheme_value_copy(out, in);
    } break;
    case SummaSchemePairType: {
        if (!in->value.pair) {
            return summa_make_error("Illegal empty combination: ()");
        }
        SummaSchemeFormView form = {};
        SummaSchemeError    ferr = summa_scheme_form_view_init(in, &form);
        if (ferr.had) {
            return ferr;
        }

        if (form.ptrs[0]->type == SummaSchemeSymbolType) {
            const SummaSchemeSpecialFormFn special =
                summa_scheme_special_form_lookup(form.ptrs[0]->value.symbol.value);
            if (special) {
                const SummaSchemeError err = special(env, &form, out, step);
                summa_scheme_form_view_dispose(&form);
                return err;
            }

            SummaSchemeBinding     head;
            SummaSchemeEnvironment owner = nullptr;
            const SummaSchemeError lookup =
                summa_scheme_environment_get_owner(env, form.ptrs[0]->value.symbol.value, &head, &owner);
            if (lookup.had) {
                summa_scheme_form_view_dispose(&form);
                return lookup;
            }
            if (head.value.type == SummaSchemeSyntaxType) {
                SummaSchemeValue       expanded = {};
                const SummaSchemeError exp_err =
                    summa_scheme_macro_expand(head.value.value.syntax, &form, in, &expanded);
                summa_scheme_form_view_dispose(&form);
                if (exp_err.had) {
                    return exp_err;
                }
                step->kind              = SummaSchemeStepTail;
                step->expression        = nullptr;
                step->environment       = summa_scheme_environment_acquire(env);
                step->enters_body       = true;
                step->body_list         = nullptr;
                step->body_list_counted = false;
                step->body_operator     = expanded;
                return summa_success();
            }
            if (head.value.type != SummaSchemeProcedureType) {
                summa_scheme_form_view_dispose(&form);
                return summa_scheme_wrong_type_to_apply(&head.value);
            }

            const SummaSchemeProcedure proc = head.value.value.procedure;
            const SummaSchemeError     err  = summa_scheme_apply(env, proc, &form, out, step);
            summa_scheme_form_view_dispose(&form);
            return err;
        }

        SummaSchemeValue operator_value;
        SummaSchemeError err = summa_scheme_evaluate(env, *form.ptrs[0], &operator_value);
        if (err.had) {
            summa_scheme_form_view_dispose(&form);
            return err;
        }
        if (operator_value.type != SummaSchemeProcedureType) {
            err = summa_scheme_wrong_type_to_apply(&operator_value);
            summa_scheme_form_view_dispose(&form);
            summa_scheme_value_free(&operator_value);
            return err;
        }
        err = summa_scheme_apply(env, operator_value.value.procedure, &form, out, step);
        summa_scheme_form_view_dispose(&form);
        summa_scheme_value_free(&operator_value);
        return err;
    } break;
    case SummaSchemeSymbolType: {
        SummaSchemeBinding     binding;
        const SummaSchemeError err = summa_scheme_environment_get(env, in->value.symbol, &binding);
        if (err.had) {
            return err;
        }
        return summa_scheme_value_copy(out, &binding.value);
    } break;
    default: {
        return summa_make_error("summa_scheme_evaluate - Invalid in type");
    }
    }
}

static SummaSchemeError
summa_scheme_evaluate_inner(const SummaSchemeEnvironment env, const SummaSchemeValue in, SummaSchemeValue* out) {
    const SummaSchemeValue* expression        = &in;
    SummaSchemeEnvironment  environment       = summa_scheme_environment_acquire(env);
    SummaList               body_list         = nullptr;
    bool                    body_list_counted = false;
    SummaSchemeValue        body_value        = {};
    SummaSchemeError        err               = summa_success();
    size_t                  macro_steps       = 0;

    for (;;) {
        SummaSchemeStep step = summa_scheme_step_value();

        err = summa_scheme_evaluate_step(environment, expression, out, &step);
        if (err.had || step.kind == SummaSchemeStepValue) {
            summa_scheme_step_release(&step);
            break;
        }

        if (step.enters_body) {
            if (body_list_counted) {
                summa_scheme_counted_body_release(body_list);
            }
            summa_scheme_value_free(&body_value);
            body_list         = step.body_list;
            body_list_counted = step.body_list_counted;
            body_value        = step.body_operator;
        }
        summa_scheme_environment_release(environment);
        environment = step.environment;
        if (step.expression) {
            macro_steps = 0;
            expression  = step.expression;
        } else {
            macro_steps++;
            if (macro_steps > SUMMA_SCHEME_MACRO_MAX_DEPTH) {
                err = summa_make_error("define-syntax - macro expansion depth limit exceeded");
                break;
            }
            expression = &body_value;
        }
    }

    summa_scheme_environment_release(environment);
    if (body_list_counted) {
        summa_scheme_counted_body_release(body_list);
    }
    summa_scheme_value_free(&body_value);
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

static SummaSchemeError summa_scheme_print_node(
    const SummaSchemeValue value, FILE* out, SummaSchemePrintMode mode, SummaSchemePrintGraph* g, size_t depth) {
    if (!out) {
        return summa_make_error("summa_scheme_print - Out file was null");
    }
    if (mode == SUMMA_PRINT_WRITE_SIMPLE && depth > SUMMA_SCHEME_READ_MAX_DEPTH * 4u) {
        fprintf(out, "...");
        return summa_success();
    }
    const bool readable = (mode != SUMMA_PRINT_DISPLAY);

    switch (value.type) {
    case SummaSchemeBooleanType: {
        fprintf(out, "%s", value.value.boolean.value ? SUMMA_SCHEME_TRUE : SUMMA_SCHEME_FALSE);
    } break;
    case SummaSchemeBytevectorType: {
        const SummaSchemeBytevectorData bv = value.value.bytevector.value;
        fprintf(out, "#u8(");
        for (size_t i = 0; bv && i < bv->length; i++) {
            if (i > 0) {
                fputc(' ', out);
            }
            fprintf(out, "%u", (unsigned)bv->data[i]);
        }
        fputc(')', out);
    } break;
    case SummaSchemeCharacterType: {
        const uint32_t cp = value.value.character.value;
        char           utf8[4];
        const size_t   ulen = summa_scheme_utf8_encode(cp, utf8);
        if (!readable) {
            if (ulen > 0) {
                fwrite(utf8, 1, ulen, out);
            }
            break;
        }
        const char* name = summa_scheme_char_name(cp);
        if (name) {
            fprintf(out, "#\\%s", name);
        } else if (cp < 0x20u || cp == 0x7Fu) {
            fprintf(out, "#\\x%" PRIx32, cp);
        } else if (ulen > 0) {
            fprintf(out, "#\\");
            fwrite(utf8, 1, ulen, out);
        } else {
            fprintf(out, "#\\x%" PRIx32, cp);
        }
    } break;
    case SummaSchemeComplexType:
    case SummaSchemeFloatingType:
    case SummaSchemeIntegerType:
    case SummaSchemeRationalType: {
        char nbuf[360];
        summa_scheme_format_number_value(&value, 10, nbuf, sizeof(nbuf));
        fputs(nbuf, out);
    } break;
    case SummaSchemeNullType: {
        fprintf(out, "()");
    } break;
    case SummaSchemePairType: {
        SummaSchemePair        pair  = value.value.pair;
        SummaSchemePrintEntry* entry = nullptr;
        if (summa_scheme_print_needs_label(g, mode, pair, &entry)) {
            if (entry->emitted) {
                fprintf(out, "#%d#", entry->label);
                break;
            }
            if (entry->label < 0) {
                entry->label = g->next_label++;
            }
            entry->emitted = true;
            fprintf(out, "#%d=", entry->label);
        }
        fprintf(out, "(");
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
            fprintf(out, " ");
            err = summa_scheme_print_node(cur.value.pair->car, out, mode, g, depth + 1);
            if (err.had) {
                return err;
            }
            cur = cur.value.pair->cdr;
        }
        if (cur.type != SummaSchemeNullType) {
            fprintf(out, " . ");
            err = summa_scheme_print_node(cur, out, mode, g, depth + 1);
            if (err.had) {
                return err;
            }
        }
        fprintf(out, ")");
    } break;
    case SummaSchemeProcedureType: {
        fprintf(out, "#<procedure %s (", value.value.procedure.name->value);
        SummaSchemeSymbolList bindings = value.value.procedure.bindings;
        if (bindings) {
            for (size_t i = 0; i < bindings->length; i++) {
                SummaSchemeSymbol binding = bindings->value[i];
                if (i != 0) {
                    fprintf(out, " %s", binding.value->value);
                } else {
                    fprintf(out, "%s", binding.value->value);
                }
            }
            if (value.value.procedure.rest_param) {
                if (bindings->length > 0) {
                    fprintf(out, " . %s", value.value.procedure.rest_param->value);
                } else {
                    fprintf(out, "%s", value.value.procedure.rest_param->value);
                }
            }
        } else if (value.value.procedure.rest_param) {
            fprintf(out, "%s", value.value.procedure.rest_param->value);
        } else if (value.value.procedure.native) {
            fprintf(out, "native");
        }
        fprintf(out, ")>");
    } break;
    case SummaSchemeStringType: {
        const SummaString str = value.value.string.value;
        if (!readable) {
            if (str && str->length > 0) {
                fwrite(str->value, 1, str->length, out);
            }
            break;
        }
        fputc('"', out);
        for (size_t i = 0; str && i < str->length; i++) {
            const unsigned char ch = (unsigned char)str->value[i];
            switch (ch) {
            case '\a':
                fputs("\\a", out);
                break;
            case '\b':
                fputs("\\b", out);
                break;
            case '\t':
                fputs("\\t", out);
                break;
            case '\n':
                fputs("\\n", out);
                break;
            case '\r':
                fputs("\\r", out);
                break;
            case '"':
                fputs("\\\"", out);
                break;
            case '\\':
                fputs("\\\\", out);
                break;
            default:
                if (ch < 0x20u || ch == 0x7Fu) {
                    fprintf(out, "\\x%x;", (unsigned)ch);
                } else {
                    fputc((int)ch, out);
                }
                break;
            }
        }
        fputc('"', out);
    } break;
    case SummaSchemeSymbolType: {
        const SummaSchemeSymbolName sym = value.value.symbol.value;
        if (!readable || !summa_scheme_symbol_needs_pipe(sym->value, sym->length)) {
            if (sym->length > 0) {
                fwrite(sym->value, 1, sym->length, out);
            }
            break;
        }
        fputc('|', out);
        for (size_t i = 0; i < sym->length; i++) {
            const unsigned char ch = (unsigned char)sym->value[i];
            if (ch == '|') {
                fputs("\\|", out);
            } else if (ch == '\\') {
                fputs("\\\\", out);
            } else if (ch == '\a') {
                fputs("\\a", out);
            } else if (ch == '\b') {
                fputs("\\b", out);
            } else if (ch == '\t') {
                fputs("\\t", out);
            } else if (ch == '\n') {
                fputs("\\n", out);
            } else if (ch == '\r') {
                fputs("\\r", out);
            } else if (ch < 0x20u || ch == 0x7Fu) {
                fprintf(out, "\\x%x;", (unsigned)ch);
            } else {
                fputc((int)ch, out);
            }
        }
        fputc('|', out);
    } break;
    case SummaSchemeSyntaxType: {
        fprintf(out, "#<syntax %s>", value.value.syntax.name->value);
    } break;
    case SummaSchemeUnspecifiedType: {
        fprintf(out, "#<unspecified>");
    } break;
    case SummaSchemeVectorType: {
        SummaList              vec   = value.value.vector.value;
        SummaSchemePrintEntry* entry = nullptr;
        if (summa_scheme_print_needs_label(g, mode, vec, &entry)) {
            if (entry->emitted) {
                fprintf(out, "#%d#", entry->label);
                break;
            }
            if (entry->label < 0) {
                entry->label = g->next_label++;
            }
            entry->emitted = true;
            fprintf(out, "#%d=", entry->label);
        }
        fprintf(out, "#(");
        for (size_t i = 0; vec && i < vec->length; i++) {
            if (i != 0) {
                fprintf(out, " ");
            }
            SummaSchemeError err = summa_scheme_print_node(vec->value[i], out, mode, g, depth + 1);
            if (err.had) {
                return err;
            }
        }
        fprintf(out, ")");
    } break;
    default: {
        return summa_make_error("summa_scheme_print - Invalid value type");
    }
    }

    return summa_success();
}

static SummaSchemeError
summa_scheme_print_with_mode(const SummaSchemeValue value, FILE* out, SummaSchemePrintMode mode) {
    if (!out) {
        return summa_make_error("summa_scheme_print - Out file was null");
    }
    SummaSchemePrintGraph g = {
        .items = nullptr, .len = 0, .cap = 0, .next_label = 0, .shared_labels = (mode == SUMMA_PRINT_WRITE_SHARED)};
    if (mode != SUMMA_PRINT_WRITE_SIMPLE) {
        summa_scheme_print_graph_prescan(&g, &value);
    }
    const SummaSchemeError err = summa_scheme_print_node(value, out, mode, &g, 0);
    free(g.items);
    return err;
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
    summa_array_init_with_capacity((SummaArray)string, sizeof(char), length + 1u);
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
    case SummaSchemeComplexType:
    case SummaSchemeFloatingType:
    case SummaSchemeIntegerType:
    case SummaSchemeNullType:
    case SummaSchemeRationalType:
    case SummaSchemeUnspecifiedType: {
        dest->value = src->value;
    } break;
    case SummaSchemeBytevectorType: {
        dest->value.bytevector.value = summa_scheme_bytevector_retain(src->value.bytevector.value);
    } break;
    case SummaSchemePairType: {
        dest->value.pair = summa_scheme_pair_retain(src->value.pair);
    } break;
    case SummaSchemeProcedureType: {
        dest->value.procedure.name            = src->value.procedure.name;
        dest->value.procedure.rest_param      = src->value.procedure.rest_param;
        dest->value.procedure.body_counted    = src->value.procedure.body_counted;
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
    case SummaSchemeStringType: {
        dest->value.string.value = SUMMA_SCHEME_STRING_SHARE(src->value.string.value);
    } break;
    case SummaSchemeSymbolType: {
        dest->value.symbol.value = src->value.symbol.value;
    } break;
    case SummaSchemeSyntaxType: {
        dest->value.syntax.name             = src->value.syntax.name;
        dest->value.syntax.payloads_counted = src->value.syntax.payloads_counted;
        dest->value.syntax.literals         = summa_scheme_symbol_list_copy(src->value.syntax.literals);
        if (src->value.syntax.payloads_counted) {
            dest->value.syntax.patterns  = summa_scheme_list_retain(src->value.syntax.patterns);
            dest->value.syntax.templates = summa_scheme_list_retain(src->value.syntax.templates);
        } else {
            dest->value.syntax.patterns  = summa_scheme_list_copy_deep(src->value.syntax.patterns);
            dest->value.syntax.templates = summa_scheme_list_copy_deep(src->value.syntax.templates);
        }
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
    case SummaSchemeComplexType:
    case SummaSchemeFloatingType:
    case SummaSchemeIntegerType:
    case SummaSchemeNullType:
    case SummaSchemeRationalType:
    case SummaSchemeSymbolType:
    case SummaSchemeUnspecifiedType: {
    } break;
    case SummaSchemeBytevectorType: {
        SUMMA_SCHEME_FREE_HANDLE(value->value.bytevector.value, summa_scheme_bytevector_release);
    } break;
    case SummaSchemePairType: {
        SUMMA_SCHEME_FREE_HANDLE(value->value.pair, summa_scheme_pair_release);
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
    case SummaSchemeStringType: {
        SUMMA_SCHEME_FREE_HANDLE(value->value.string.value, summa_scheme_string_release);
    } break;
    case SummaSchemeSyntaxType: {
        SUMMA_SCHEME_FREE_HANDLE(value->value.syntax.literals, summa_symbol_list_free);
        if (value->value.syntax.payloads_counted) {
            SUMMA_SCHEME_FREE_HANDLE(value->value.syntax.patterns, summa_scheme_list_release);
            SUMMA_SCHEME_FREE_HANDLE(value->value.syntax.templates, summa_scheme_list_release);
        } else {
            SUMMA_SCHEME_FREE_HANDLE(value->value.syntax.patterns, summa_scheme_list_free_deep);
            SUMMA_SCHEME_FREE_HANDLE(value->value.syntax.templates, summa_scheme_list_free_deep);
        }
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

static bool summa_scheme_real_eqv(SummaSchemeReal a, SummaSchemeReal b) {
    if (a.is_exact != b.is_exact) {
        return false;
    }
    if (a.is_exact) {
        return a.as.exact.num == b.as.exact.num && a.as.exact.den == b.as.exact.den;
    }
    return summa_scheme_double_eqv(a.as.inexact, b.as.inexact);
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
    case SummaSchemeComplexType: {
        return summa_scheme_real_eqv(left->value.complex_value.real, right->value.complex_value.real) &&
               summa_scheme_real_eqv(left->value.complex_value.imag, right->value.complex_value.imag);
    }
    case SummaSchemeFloatingType: {
        return summa_scheme_double_eqv(left->value.floating.value, right->value.floating.value);
    }
    case SummaSchemeIntegerType: {
        return left->value.integer.value == right->value.integer.value;
    }
    case SummaSchemeRationalType: {
        return left->value.rational.numerator == right->value.rational.numerator &&
               left->value.rational.denominator == right->value.rational.denominator;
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
    case SummaSchemeSyntaxType: {
        return left->value.syntax.name == right->value.syntax.name &&
               left->value.syntax.patterns == right->value.syntax.patterns &&
               left->value.syntax.templates == right->value.syntax.templates;
    }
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

static void summa_scheme_gc_visit_value(SummaSchemeValue* val, SummaSchemeGCOp op, SummaSchemeGCNodeList worklist) {
    switch (val->type) {
    case SummaSchemePairType: {
        if (val->value.pair) {
            SummaSchemeGCNode* target = &val->value.pair->gc;
            if (op == SUMMA_GC_EDGE_BREAK) {
                *val = summa_make_scheme_null();
            }
            summa_scheme_gc_visit_child(target, op, worklist);
        }
    } break;
    case SummaSchemeVectorType: {
        if (val->value.vector.value) {
            SummaSchemeCountedList_t* cl     = (SummaSchemeCountedList_t*)val->value.vector.value;
            SummaSchemeGCNode*        target = &cl->gc;
            if (op == SUMMA_GC_EDGE_BREAK) {
                *val = summa_make_scheme_null();
            }
            summa_scheme_gc_visit_child(target, op, worklist);
        }
    } break;
    case SummaSchemeProcedureType: {
        if (val->value.procedure.closure) {
            SummaSchemeGCNode* target = &val->value.procedure.closure->gc;
            if (op == SUMMA_GC_EDGE_BREAK) {
                val->value.procedure.closure = nullptr;
            }
            summa_scheme_gc_visit_child(target, op, worklist);
        }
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
    case SummaSchemeSyntaxType: {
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
    case SummaSchemeBooleanType:
    case SummaSchemeBytevectorType:
    case SummaSchemeCharacterType:
    case SummaSchemeComplexType:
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
        if (env->parent) {
            SummaSchemeGCNode* parent_node = &env->parent->gc;
            if (op == SUMMA_GC_EDGE_BREAK) {
                env->parent = nullptr;
            }
            summa_scheme_gc_visit_child(parent_node, op, worklist);
        }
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
    }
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
    env->parent                         = nullptr;
    summa_scheme_gc_unregister(&env->gc);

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
        pref->count                 = 0;
        SummaSchemeEnvironment next = parent->parent;
        parent->parent              = nullptr;
        summa_scheme_gc_unregister(&parent->gc);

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
    env->parent = summa_scheme_environment_acquire(parent);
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

void summa_scheme_environment_init_global(SummaSchemeEnvironment env) {
    summa_scheme_symbols_ensure();
    summa_scheme_environment_reserve(env, summa_scheme_builtin_count());

    const SummaSchemeBindingList bindings = &env->bindings;
    for (size_t i = 0; i < summa_scheme_builtin_count(); i++) {
        const SummaSchemeSymbolName name = summa_scheme_builtin_symbol(i);
        summa_binding_list_push(bindings,
                                &summa_scheme_binding_make(
                                    name, summa_make_scheme_procedure(name, summa_symbol_list_make_empty(), nullptr)));
    }
}

SummaSchemeError summa_scheme_environment_set(const SummaSchemeEnvironment env, SummaSchemeBinding newBinding) {
    for (size_t i = 0; i < env->bindings.length; i++) {
        SummaSchemeBinding* binding = &env->bindings.value[i];
        if (binding->name == newBinding.name) {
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
            if (bindings->value[i].name == name) {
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
    for (size_t i = 0; i < env->bindings.length; i++) {
        SummaSchemeBinding* binding = &env->bindings.value[i];
        if (binding->name == name) {
            summa_scheme_value_free(&binding->value);
            binding->value = value;
            return summa_success();
        }
    }
    if (env->parent) {
        return summa_scheme_environment_assign(env->parent, name, value);
    }
    snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "set! - unbound variable: %.960s", name->value);
    return summa_make_error(ERROR_MESSAGE);
}

static SummaSchemeError summa_scheme_evaluate_arguments_into(const SummaSchemeEnvironment env,
                                                             const SummaSchemeFormView*   form,
                                                             const SummaList              args) {
    summa_list_init_with_capacity(args, form->length > 0 ? form->length - 1 : 0);
    for (size_t i = 1; i < form->length; i++) {
        SummaSchemeValue arg;
        SummaSchemeError err = summa_scheme_evaluate(env, *form->ptrs[i], &arg);
        if (err.had) {
            return err;
        }
        summa_list_push(args, &arg);
    }
    return summa_success();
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

static SummaSchemeError summa_scheme_apply(const SummaSchemeEnvironment env,
                                           const SummaSchemeProcedure   proc,
                                           const SummaSchemeFormView*   form,
                                           SummaSchemeValue*            out,
                                           SummaSchemeStep*             step) {
    SummaSchemeSymbolList  keep_bindings = nullptr;
    SummaList              keep_body     = nullptr;
    SummaSchemeEnvironment keep_closure  = nullptr;
    if (proc.body_counted) {
        keep_bindings = summa_scheme_symbol_list_retain(proc.bindings);
        keep_body     = summa_scheme_counted_body_retain(proc.body);
        keep_closure  = summa_scheme_environment_acquire(proc.closure);
    }

    SummaList_t      args = {};
    SummaSchemeError err  = summa_scheme_evaluate_arguments_into(env, form, &args);
    if (!err.had) {
        if (proc.native) {
            err = proc.native(env, &args, proc.native_userdata, out);
        } else if (!proc.body) {
            err = summa_scheme_procedure_dispatch_global(env, proc, &args, out);
        } else {
            SummaSchemeEnvironment frame = nullptr;
            err                          = summa_scheme_procedure_frame_moving(env, proc, &args, &frame);
            if (!err.had) {
                err = summa_scheme_evaluate_sequence_tail(frame, proc.body->value, proc.body->length, 0, out, step);
                summa_scheme_environment_release(frame);
                if (!err.had && step->kind == SummaSchemeStepTail && proc.body_counted) {
                    step->enters_body       = true;
                    step->body_list         = keep_body;
                    step->body_list_counted = true;
                    keep_body               = nullptr;
                }
            }
        }
    }
    summa_scheme_argument_list_dispose(&args);
    summa_scheme_environment_release(keep_closure);
    if (keep_body) {
        summa_scheme_counted_body_release(keep_body);
    }
    if (keep_bindings) {
        summa_scheme_symbol_list_release(keep_bindings);
    }
    return err;
}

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

static const char* summa_scheme_type_name(SummaSchemeValueType type) {
    switch (type) {
    case SummaSchemeBooleanType:
        return "boolean";
    case SummaSchemeBytevectorType:
        return "bytevector";
    case SummaSchemeCharacterType:
        return "character";
    case SummaSchemeComplexType:
        return "complex";
    case SummaSchemeFloatingType:
        return "floating";
    case SummaSchemeIntegerType:
        return "integer";
    case SummaSchemeNullType:
        return "null";
    case SummaSchemePairType:
        return "pair";
    case SummaSchemeProcedureType:
        return "procedure";
    case SummaSchemeRationalType:
        return "rational";
    case SummaSchemeStringType:
        return "string";
    case SummaSchemeSymbolType:
        return "symbol";
    case SummaSchemeSyntaxType:
        return "syntax";
    case SummaSchemeUnspecifiedType:
        return "unspecified";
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
    return value->type == SummaSchemeIntegerType || value->type == SummaSchemeRationalType ||
           value->type == SummaSchemeFloatingType || value->type == SummaSchemeComplexType;
}

static bool summa_scheme_is_real_number(const SummaSchemeValue* value) {
    return value->type == SummaSchemeIntegerType || value->type == SummaSchemeRationalType ||
           value->type == SummaSchemeFloatingType;
}

static bool summa_scheme_is_rational_number(const SummaSchemeValue* value) {
    if (value->type == SummaSchemeIntegerType || value->type == SummaSchemeRationalType) {
        return true;
    }
    if (value->type == SummaSchemeFloatingType) {
        return isfinite(value->value.floating.value) != 0;
    }
    return false;
}

static bool summa_scheme_is_integer_number(const SummaSchemeValue* value) {
    if (value->type == SummaSchemeIntegerType) {
        return true;
    }
    if (value->type == SummaSchemeFloatingType) {
        const double d = value->value.floating.value;
        return isfinite(d) && trunc(d) == d;
    }
    return false;
}

static bool summa_scheme_is_exact_number(const SummaSchemeValue* value) {
    if (value->type == SummaSchemeIntegerType || value->type == SummaSchemeRationalType) {
        return true;
    }
    if (value->type == SummaSchemeComplexType) {
        return value->value.complex_value.real.is_exact && value->value.complex_value.imag.is_exact;
    }
    return false;
}

static SummaSchemeReal summa_scheme_real_from_value(const SummaSchemeValue* value) {
    if (value->type == SummaSchemeIntegerType) {
        return summa_scheme_real_from_i64(value->value.integer.value);
    }
    if (value->type == SummaSchemeRationalType) {
        return (SummaSchemeReal){
            .is_exact = true,
            .as.exact = {.num = value->value.rational.numerator, .den = value->value.rational.denominator}};
    }
    return summa_scheme_real_from_double(value->value.floating.value);
}

static void
summa_scheme_value_to_complex(const SummaSchemeValue* value, SummaSchemeReal* out_re, SummaSchemeReal* out_im) {
    if (value->type == SummaSchemeComplexType) {
        *out_re = value->value.complex_value.real;
        *out_im = value->value.complex_value.imag;
        return;
    }
    *out_re = summa_scheme_real_from_value(value);
    *out_im = summa_scheme_real_from_i64(0);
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
summa_scheme_real_add(const char* name, SummaSchemeReal a, SummaSchemeReal b, SummaSchemeReal* out) {
    if (a.is_exact && b.is_exact) {
        const SummaSchemeI128 lhs = summa_i128_mul_i64(a.as.exact.num, b.as.exact.den);
        const SummaSchemeI128 rhs = summa_i128_mul_i64(b.as.exact.num, a.as.exact.den);
        const SummaSchemeI128 num = summa_i128_add(lhs, rhs);
        const SummaSchemeI128 den = summa_i128_mul_i64(a.as.exact.den, b.as.exact.den);
        int64_t               rn  = 0;
        int64_t               rd  = 1;
        SummaSchemeError      err = summa_success();
        if (!summa_scheme_rational_reduce_i128(name, num, den, &rn, &rd, &err)) {
            return err;
        }
        *out = (SummaSchemeReal){.is_exact = true, .as.exact = {.num = rn, .den = rd}};
        return summa_success();
    }
    *out = summa_scheme_real_from_double(summa_scheme_real_to_double(a) + summa_scheme_real_to_double(b));
    return summa_success();
}

static SummaSchemeError
summa_scheme_real_sub(const char* name, SummaSchemeReal a, SummaSchemeReal b, SummaSchemeReal* out) {
    if (a.is_exact && b.is_exact) {
        const SummaSchemeI128 lhs = summa_i128_mul_i64(a.as.exact.num, b.as.exact.den);
        const SummaSchemeI128 rhs = summa_i128_mul_i64(b.as.exact.num, a.as.exact.den);
        const SummaSchemeI128 num = summa_i128_sub(lhs, rhs);
        const SummaSchemeI128 den = summa_i128_mul_i64(a.as.exact.den, b.as.exact.den);
        int64_t               rn  = 0;
        int64_t               rd  = 1;
        SummaSchemeError      err = summa_success();
        if (!summa_scheme_rational_reduce_i128(name, num, den, &rn, &rd, &err)) {
            return err;
        }
        *out = (SummaSchemeReal){.is_exact = true, .as.exact = {.num = rn, .den = rd}};
        return summa_success();
    }
    *out = summa_scheme_real_from_double(summa_scheme_real_to_double(a) - summa_scheme_real_to_double(b));
    return summa_success();
}

static SummaSchemeError
summa_scheme_real_mul(const char* name, SummaSchemeReal a, SummaSchemeReal b, SummaSchemeReal* out) {
    if (a.is_exact && b.is_exact) {
        const SummaSchemeI128 num = summa_i128_mul_i64(a.as.exact.num, b.as.exact.num);
        const SummaSchemeI128 den = summa_i128_mul_i64(a.as.exact.den, b.as.exact.den);
        int64_t               rn  = 0;
        int64_t               rd  = 1;
        SummaSchemeError      err = summa_success();
        if (!summa_scheme_rational_reduce_i128(name, num, den, &rn, &rd, &err)) {
            return err;
        }
        *out = (SummaSchemeReal){.is_exact = true, .as.exact = {.num = rn, .den = rd}};
        return summa_success();
    }
    *out = summa_scheme_real_from_double(summa_scheme_real_to_double(a) * summa_scheme_real_to_double(b));
    return summa_success();
}

static SummaSchemeError
summa_scheme_real_div(const char* name, SummaSchemeReal a, SummaSchemeReal b, SummaSchemeReal* out) {
    if (a.is_exact && b.is_exact) {
        if (b.as.exact.num == 0) {
            snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - division by zero", name);
            return summa_make_error(ERROR_MESSAGE);
        }
        const SummaSchemeI128 num = summa_i128_mul_i64(a.as.exact.num, b.as.exact.den);
        const SummaSchemeI128 den = summa_i128_mul_i64(a.as.exact.den, b.as.exact.num);
        int64_t               rn  = 0;
        int64_t               rd  = 1;
        SummaSchemeError      err = summa_success();
        if (!summa_scheme_rational_reduce_i128(name, num, den, &rn, &rd, &err)) {
            return err;
        }
        *out = (SummaSchemeReal){.is_exact = true, .as.exact = {.num = rn, .den = rd}};
        return summa_success();
    }
    const double db = summa_scheme_real_to_double(b);
    if (b.is_exact && b.as.exact.num == 0) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - division by zero", name);
        return summa_make_error(ERROR_MESSAGE);
    }
    if (!b.is_exact && db == 0.0) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - division by zero", name);
        return summa_make_error(ERROR_MESSAGE);
    }
    *out = summa_scheme_real_from_double(summa_scheme_real_to_double(a) / db);
    return summa_success();
}

static SummaSchemeError summa_scheme_real_neg(const char* name, SummaSchemeReal a, SummaSchemeReal* out) {
    if (!a.is_exact) {
        *out = summa_scheme_real_from_double(-a.as.inexact);
        return summa_success();
    }
    if (a.as.exact.num == INT64_MIN) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - result is not representable", name);
        return summa_make_error(ERROR_MESSAGE);
    }
    *out = (SummaSchemeReal){.is_exact = true, .as.exact = {.num = -a.as.exact.num, .den = a.as.exact.den}};
    return summa_success();
}

static SummaSchemeError summa_scheme_complex_add(const char*      name,
                                                 SummaSchemeReal  ar,
                                                 SummaSchemeReal  ai,
                                                 SummaSchemeReal  br,
                                                 SummaSchemeReal  bi,
                                                 SummaSchemeReal* or_out,
                                                 SummaSchemeReal* oi_out) {
    SummaSchemeError err = summa_scheme_real_add(name, ar, br, or_out);
    if (err.had) {
        return err;
    }
    return summa_scheme_real_add(name, ai, bi, oi_out);
}

static SummaSchemeError summa_scheme_complex_sub(const char*      name,
                                                 SummaSchemeReal  ar,
                                                 SummaSchemeReal  ai,
                                                 SummaSchemeReal  br,
                                                 SummaSchemeReal  bi,
                                                 SummaSchemeReal* or_out,
                                                 SummaSchemeReal* oi_out) {
    SummaSchemeError err = summa_scheme_real_sub(name, ar, br, or_out);
    if (err.had) {
        return err;
    }
    return summa_scheme_real_sub(name, ai, bi, oi_out);
}

static SummaSchemeError summa_scheme_complex_mul(const char*      name,
                                                 SummaSchemeReal  ar,
                                                 SummaSchemeReal  ai,
                                                 SummaSchemeReal  br,
                                                 SummaSchemeReal  bi,
                                                 SummaSchemeReal* or_out,
                                                 SummaSchemeReal* oi_out) {
    if (ar.is_exact && ai.is_exact && br.is_exact && bi.is_exact) {
        SummaSchemeReal  t1 = {0}, t2 = {0}, t3 = {0}, t4 = {0};
        SummaSchemeError err = summa_scheme_real_mul(name, ar, br, &t1);
        if (!err.had) {
            err = summa_scheme_real_mul(name, ai, bi, &t2);
        }
        if (!err.had) {
            err = summa_scheme_real_sub(name, t1, t2, or_out);
        }
        if (!err.had) {
            err = summa_scheme_real_mul(name, ar, bi, &t3);
        }
        if (!err.had) {
            err = summa_scheme_real_mul(name, ai, br, &t4);
        }
        if (!err.had) {
            err = summa_scheme_real_add(name, t3, t4, oi_out);
        }
        return err;
    }
    const double x1 = summa_scheme_real_to_double(ar);
    const double y1 = summa_scheme_real_to_double(ai);
    const double x2 = summa_scheme_real_to_double(br);
    const double y2 = summa_scheme_real_to_double(bi);
    *or_out         = summa_scheme_real_from_double(x1 * x2 - y1 * y2);
    *oi_out         = summa_scheme_real_from_double(x1 * y2 + y1 * x2);
    return summa_success();
}

static SummaSchemeError summa_scheme_complex_div(const char*      name,
                                                 SummaSchemeReal  ar,
                                                 SummaSchemeReal  ai,
                                                 SummaSchemeReal  br,
                                                 SummaSchemeReal  bi,
                                                 SummaSchemeReal* or_out,
                                                 SummaSchemeReal* oi_out) {
    if (br.is_exact && bi.is_exact && br.as.exact.num == 0 && bi.as.exact.num == 0) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - division by zero", name);
        return summa_make_error(ERROR_MESSAGE);
    }
    if (summa_scheme_real_is_zero(br) && summa_scheme_real_is_zero(bi)) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - division by zero", name);
        return summa_make_error(ERROR_MESSAGE);
    }
    if (ar.is_exact && ai.is_exact && br.is_exact && bi.is_exact) {
        SummaSchemeReal  b2 = {0}, i2 = {0}, norm = {0};
        SummaSchemeError err = summa_scheme_real_mul(name, br, br, &b2);
        if (!err.had) {
            err = summa_scheme_real_mul(name, bi, bi, &i2);
        }
        if (!err.had) {
            err = summa_scheme_real_add(name, b2, i2, &norm);
        }
        SummaSchemeReal t1 = {0}, t2 = {0}, num_r = {0}, t3 = {0}, t4 = {0}, num_i = {0};
        if (!err.had) {
            err = summa_scheme_real_mul(name, ar, br, &t1);
        }
        if (!err.had) {
            err = summa_scheme_real_mul(name, ai, bi, &t2);
        }
        if (!err.had) {
            err = summa_scheme_real_add(name, t1, t2, &num_r);
        }
        if (!err.had) {
            err = summa_scheme_real_mul(name, ai, br, &t3);
        }
        if (!err.had) {
            err = summa_scheme_real_mul(name, ar, bi, &t4);
        }
        if (!err.had) {
            err = summa_scheme_real_sub(name, t3, t4, &num_i);
        }
        if (!err.had) {
            err = summa_scheme_real_div(name, num_r, norm, or_out);
        }
        if (!err.had) {
            err = summa_scheme_real_div(name, num_i, norm, oi_out);
        }
        return err;
    }
    const double a = summa_scheme_real_to_double(ar);
    const double b = summa_scheme_real_to_double(ai);
    const double c = summa_scheme_real_to_double(br);
    const double d = summa_scheme_real_to_double(bi);
    if (fabs(d) <= fabs(c)) {
        const double r     = d / c;
        const double denom = c + d * r;
        *or_out            = summa_scheme_real_from_double((a + b * r) / denom);
        *oi_out            = summa_scheme_real_from_double((b - a * r) / denom);
    } else {
        const double r     = c / d;
        const double denom = d + c * r;
        *or_out            = summa_scheme_real_from_double((a * r + b) / denom);
        *oi_out            = summa_scheme_real_from_double((b * r - a) / denom);
    }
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
    if (!summa_scheme_args_have_complex(args)) {
        SummaSchemeReal acc = summa_scheme_real_from_i64(0);
        for (size_t i = 0; i < args->length; i++) {
            const SummaSchemeError aerr =
                summa_scheme_real_add("+", acc, summa_scheme_real_from_value(&args->value[i]), &acc);
            if (aerr.had) {
                return aerr;
            }
        }
        *out = summa_scheme_value_from_real(acc);
        return summa_success();
    }
    SummaSchemeReal re = summa_scheme_real_from_i64(0);
    SummaSchemeReal im = summa_scheme_real_from_i64(0);
    for (size_t i = 0; i < args->length; i++) {
        SummaSchemeReal br = {0}, bi = {0};
        summa_scheme_value_to_complex(&args->value[i], &br, &bi);
        const SummaSchemeError aerr = summa_scheme_complex_add("+", re, im, br, bi, &re, &im);
        if (aerr.had) {
            return aerr;
        }
    }
    *out = summa_scheme_make_complex_parts(re, im);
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
    if (!summa_scheme_args_have_complex(args)) {
        SummaSchemeReal acc = summa_scheme_real_from_value(&args->value[0]);
        if (args->length == 1) {
            err = summa_scheme_real_neg("-", acc, &acc);
            if (err.had) {
                return err;
            }
            *out = summa_scheme_value_from_real(acc);
            return summa_success();
        }
        for (size_t i = 1; i < args->length; i++) {
            err = summa_scheme_real_sub("-", acc, summa_scheme_real_from_value(&args->value[i]), &acc);
            if (err.had) {
                return err;
            }
        }
        *out = summa_scheme_value_from_real(acc);
        return summa_success();
    }
    SummaSchemeReal re = {0}, im = {0};
    summa_scheme_value_to_complex(&args->value[0], &re, &im);
    if (args->length == 1) {
        err = summa_scheme_real_neg("-", re, &re);
        if (!err.had) {
            err = summa_scheme_real_neg("-", im, &im);
        }
        if (err.had) {
            return err;
        }
        *out = summa_scheme_make_complex_parts(re, im);
        return summa_success();
    }
    for (size_t i = 1; i < args->length; i++) {
        SummaSchemeReal br = {0}, bi = {0};
        summa_scheme_value_to_complex(&args->value[i], &br, &bi);
        err = summa_scheme_complex_sub("-", re, im, br, bi, &re, &im);
        if (err.had) {
            return err;
        }
    }
    *out = summa_scheme_make_complex_parts(re, im);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_multiply([[maybe_unused]] const SummaSchemeEnvironment env,
                                                      const SummaList                               args,
                                                      SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_numbers("*", args);
    if (err.had) {
        return err;
    }
    if (!summa_scheme_args_have_complex(args)) {
        SummaSchemeReal acc = summa_scheme_real_from_i64(1);
        for (size_t i = 0; i < args->length; i++) {
            const SummaSchemeError merr =
                summa_scheme_real_mul("*", acc, summa_scheme_real_from_value(&args->value[i]), &acc);
            if (merr.had) {
                return merr;
            }
        }
        *out = summa_scheme_value_from_real(acc);
        return summa_success();
    }
    SummaSchemeReal re = summa_scheme_real_from_i64(1);
    SummaSchemeReal im = summa_scheme_real_from_i64(0);
    for (size_t i = 0; i < args->length; i++) {
        SummaSchemeReal br = {0}, bi = {0};
        summa_scheme_value_to_complex(&args->value[i], &br, &bi);
        const SummaSchemeError merr = summa_scheme_complex_mul("*", re, im, br, bi, &re, &im);
        if (merr.had) {
            return merr;
        }
    }
    *out = summa_scheme_make_complex_parts(re, im);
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

    if (op == SUMMA_SCHEME_ORDER_EQ) {
        for (size_t i = 1; i < args->length; i++) {
            SummaSchemeReal ar = {0}, ai = {0}, br = {0}, bi = {0};
            summa_scheme_value_to_complex(&args->value[i - 1], &ar, &ai);
            summa_scheme_value_to_complex(&args->value[i], &br, &bi);
            if (summa_scheme_real_cmp(ar, br) != 0 || summa_scheme_real_cmp(ai, bi) != 0) {
                *out = summa_make_scheme_boolean(false);
                return summa_success();
            }
        }
        *out = summa_make_scheme_boolean(true);
        return summa_success();
    }

    for (size_t i = 1; i < args->length; i++) {
        const SummaSchemeReal a = summa_scheme_real_from_value(&args->value[i - 1]);
        const SummaSchemeReal b = summa_scheme_real_from_value(&args->value[i]);
        const int             c = summa_scheme_real_cmp(a, b);
        if (c == -2) {
            *out = summa_make_scheme_boolean(false);
            return summa_success();
        }
        bool ok = false;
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
        if (!ok) {
            *out = summa_make_scheme_boolean(false);
            return summa_success();
        }
    }
    *out = summa_make_scheme_boolean(true);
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

static SummaSchemeError summa_scheme_extract_int_operand(
    const char* name, const SummaSchemeValue* val, size_t arg_idx, bool* out_exact, int64_t* out_i, double* out_d) {
    if (val->type == SummaSchemeIntegerType) {
        *out_exact = true;
        *out_i     = val->value.integer.value;
        *out_d     = (double)val->value.integer.value;
        return summa_success();
    }
    if (val->type == SummaSchemeFloatingType && isfinite(val->value.floating.value) &&
        trunc(val->value.floating.value) == val->value.floating.value) {
        *out_exact = false;
        *out_i     = 0;
        *out_d     = val->value.floating.value;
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

static SummaSchemeError
summa_scheme_int_div_impl(const char* name, SummaSchemeIntDivOp op, const SummaList args, SummaSchemeValue* out) {
    const SummaSchemeError err = summa_scheme_require_arity(name, args, 2);
    if (err.had) {
        return err;
    }
    bool             ex0 = false, ex1 = false;
    int64_t          i0 = 0, i1 = 0;
    double           d0 = 0.0, d1 = 0.0;
    SummaSchemeError e = summa_scheme_extract_int_operand(name, &args->value[0], 0, &ex0, &i0, &d0);
    if (e.had) {
        return e;
    }
    e = summa_scheme_extract_int_operand(name, &args->value[1], 1, &ex1, &i1, &d1);
    if (e.had) {
        return e;
    }
    if ((ex1 && i1 == 0) || (!ex1 && d1 == 0.0)) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - division by zero", name);
        return summa_make_error(ERROR_MESSAGE);
    }

    if (ex0 && ex1) {
        if (i0 == INT64_MIN && i1 == -1) {
            snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - result is not representable", name);
            return summa_make_error(ERROR_MESSAGE);
        }
        const int64_t tq = i0 / i1;
        const int64_t tr = i0 % i1;
        if (op == SUMMA_DIV_TRUNC_Q) {
            *out = summa_make_scheme_integer(tq);
            return summa_success();
        }
        if (op == SUMMA_DIV_TRUNC_R) {
            *out = summa_make_scheme_integer(tr);
            return summa_success();
        }
        int64_t fq = tq;
        int64_t fr = tr;
        if (fr != 0 && ((fr < 0) != (i1 < 0))) {
            fq -= 1;
            fr += i1;
        }
        *out = summa_make_scheme_integer(op == SUMMA_DIV_FLOOR_Q ? fq : fr);
        return summa_success();
    }

    double res = 0.0;
    if (op == SUMMA_DIV_TRUNC_Q) {
        res = trunc(d0 / d1);
    } else if (op == SUMMA_DIV_TRUNC_R) {
        res = d0 - trunc(d0 / d1) * d1;
    } else if (op == SUMMA_DIV_FLOOR_Q) {
        res = floor(d0 / d1);
    } else {
        res = d0 - floor(d0 / d1) * d1;
    }
    if (res == 0.0) {
        res = 0.0;
    }
    *out = summa_make_scheme_floating(res);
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
    SummaSchemeReal re = {0}, im = {0};
    summa_scheme_value_to_complex(&args->value[0], &re, &im);
    *out = summa_make_scheme_boolean(summa_scheme_real_is_zero(re) && summa_scheme_real_is_zero(im));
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
    *out = summa_make_scheme_boolean(args->value[0].type == SummaSchemeIntegerType);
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
    case SummaSchemeComplexType:
        return summa_scheme_real_eqv(left->value.complex_value.real, right->value.complex_value.real) &&
               summa_scheme_real_eqv(left->value.complex_value.imag, right->value.complex_value.imag);
    case SummaSchemeIntegerType:
        return left->value.integer.value == right->value.integer.value;
    case SummaSchemeRationalType:
        return left->value.rational.numerator == right->value.rational.numerator &&
               left->value.rational.denominator == right->value.rational.denominator;
    case SummaSchemeFloatingType:
        return summa_scheme_double_eqv(left->value.floating.value, right->value.floating.value);
    case SummaSchemeNullType:
    case SummaSchemeUnspecifiedType:
        return true;
    case SummaSchemePairType:
        return left->value.pair == right->value.pair;
    case SummaSchemeSymbolType:
        return left->value.symbol.value == right->value.symbol.value;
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
        return left->value.syntax.name == right->value.syntax.name &&
               left->value.syntax.patterns == right->value.syntax.patterns &&
               left->value.syntax.templates == right->value.syntax.templates;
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
            SummaSchemeReal acc = {0};
            err                 = summa_scheme_real_div(
                "/", summa_scheme_real_from_i64(1), summa_scheme_real_from_value(&args->value[0]), &acc);
            if (err.had) {
                return err;
            }
            *out = summa_scheme_value_from_real(acc);
            return summa_success();
        }
        SummaSchemeReal acc = summa_scheme_real_from_value(&args->value[0]);
        for (size_t i = 1; i < args->length; i++) {
            err = summa_scheme_real_div("/", acc, summa_scheme_real_from_value(&args->value[i]), &acc);
            if (err.had) {
                return err;
            }
        }
        *out = summa_scheme_value_from_real(acc);
        return summa_success();
    }

    if (args->length == 1) {
        SummaSchemeReal br = {0}, bi = {0}, re = {0}, im = {0};
        summa_scheme_value_to_complex(&args->value[0], &br, &bi);
        err = summa_scheme_complex_div(
            "/", summa_scheme_real_from_i64(1), summa_scheme_real_from_i64(0), br, bi, &re, &im);
        if (err.had) {
            return err;
        }
        *out = summa_scheme_make_complex_parts(re, im);
        return summa_success();
    }

    SummaSchemeReal re = {0}, im = {0};
    summa_scheme_value_to_complex(&args->value[0], &re, &im);
    for (size_t i = 1; i < args->length; i++) {
        SummaSchemeReal br = {0}, bi = {0};
        summa_scheme_value_to_complex(&args->value[i], &br, &bi);
        err = summa_scheme_complex_div("/", re, im, br, bi, &re, &im);
        if (err.had) {
            return err;
        }
    }
    *out = summa_scheme_make_complex_parts(re, im);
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
    SummaSchemeReal re = {0}, im = {0};
    summa_scheme_value_to_complex(&args->value[0], &re, &im);
    const bool rfin = re.is_exact || isfinite(re.as.inexact) != 0;
    const bool ifin = im.is_exact || isfinite(im.as.inexact) != 0;
    *out            = summa_make_scheme_boolean(rfin && ifin);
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
    SummaSchemeReal re = {0}, im = {0};
    summa_scheme_value_to_complex(&args->value[0], &re, &im);
    const bool rinf = !re.is_exact && isinf(re.as.inexact) != 0;
    const bool iinf = !im.is_exact && isinf(im.as.inexact) != 0;
    *out            = summa_make_scheme_boolean(rinf || iinf);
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
    SummaSchemeReal re = {0}, im = {0};
    summa_scheme_value_to_complex(&args->value[0], &re, &im);
    const bool rnan = !re.is_exact && isnan(re.as.inexact) != 0;
    const bool inan = !im.is_exact && isnan(im.as.inexact) != 0;
    *out            = summa_make_scheme_boolean(rnan || inan);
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
    const SummaSchemeReal r = summa_scheme_real_from_value(&args->value[0]);
    *out                    = summa_make_scheme_boolean(summa_scheme_real_cmp(r, summa_scheme_real_from_i64(0)) > 0);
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
    const SummaSchemeReal r = summa_scheme_real_from_value(&args->value[0]);
    *out                    = summa_make_scheme_boolean(summa_scheme_real_cmp(r, summa_scheme_real_from_i64(0)) == -1);
    return summa_success();
}

static SummaSchemeError
summa_scheme_builtin_is_odd_even(const char* name, bool want_odd, const SummaList args, SummaSchemeValue* out) {
    SummaSchemeError err = summa_scheme_require_arity(name, args, 1);
    if (err.had) {
        return err;
    }
    bool    exact = false;
    int64_t iv    = 0;
    double  dv    = 0.0;
    err           = summa_scheme_extract_int_operand(name, &args->value[0], 0, &exact, &iv, &dv);
    if (err.had) {
        return err;
    }
    bool is_odd = false;
    if (exact) {
        is_odd = ((iv & 1) != 0);
    } else {
        const double r = fmod(fabs(dv), 2.0);
        is_odd         = (r == 1.0);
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
    const SummaSchemeReal r = summa_scheme_real_from_value(&args->value[0]);
    if (!r.is_exact) {
        *out = summa_make_scheme_floating(fabs(r.as.inexact));
        return summa_success();
    }
    if (r.as.exact.num >= 0) {
        *out = summa_scheme_value_from_real(r);
        return summa_success();
    }
    if (r.as.exact.num == INT64_MIN) {
        return summa_make_error("abs - result is not representable");
    }
    *out = summa_scheme_value_from_real(
        (SummaSchemeReal){.is_exact = true, .as.exact = {.num = -r.as.exact.num, .den = r.as.exact.den}});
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
    bool            any_inexact = (args->value[0].type == SummaSchemeFloatingType);
    SummaSchemeReal best        = summa_scheme_real_from_value(&args->value[0]);
    if (!best.is_exact && isnan(best.as.inexact)) {
        *out = summa_make_scheme_floating(NAN);
        return summa_success();
    }
    for (size_t i = 1; i < args->length; i++) {
        const SummaSchemeReal cand = summa_scheme_real_from_value(&args->value[i]);
        if (!cand.is_exact) {
            any_inexact = true;
            if (isnan(cand.as.inexact)) {
                *out = summa_make_scheme_floating(NAN);
                return summa_success();
            }
        }
        const int c = summa_scheme_real_cmp(cand, best);
        if ((take_max && c > 0) || (!take_max && c < 0)) {
            best = cand;
        }
    }
    if (any_inexact) {
        *out = summa_make_scheme_floating(summa_scheme_real_to_double(best));
    } else {
        *out = summa_scheme_value_from_real(best);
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
    bool            all_exact = true;
    SummaSchemeU128 acc       = {0, 0};
    double          dacc      = 0.0;
    for (size_t i = 0; i < args->length; i++) {
        bool                   ex  = false;
        int64_t                iv  = 0;
        double                 dv  = 0.0;
        const SummaSchemeError err = summa_scheme_extract_int_operand("gcd", &args->value[i], i, &ex, &iv, &dv);
        if (err.had) {
            return err;
        }
        if (ex) {
            const SummaSchemeU128 mag = summa_u128_from_u64(summa_i64_abs_u64(iv));
            if (all_exact) {
                acc = (i == 0) ? mag : summa_u128_gcd(acc, mag);
            } else {
                dacc = (double)iv;
                /* Compute exact gcd against previous inexact? If mixed, treat all via u128 when within u64 else fmod
                 */
                acc = summa_u128_gcd(acc, mag);
            }
        } else {
            all_exact       = false;
            const double ad = fabs(dv);
            if (ad <= 9223372036854775808.0) {
                const SummaSchemeU128 mag = summa_u128_from_u64((uint64_t)ad);
                acc                       = (i == 0) ? mag : summa_u128_gcd(acc, mag);
            } else {
                dacc     = fabs(dv);
                double x = (double)acc.lo;
                while (dacc != 0.0) {
                    const double t = fmod(x, dacc);
                    x              = dacc;
                    dacc           = t;
                }
                acc = summa_u128_from_u64((uint64_t)x);
            }
        }
    }
    if (all_exact) {
        int64_t res = 0;
        if (!summa_i128_to_i64(summa_i128_from_u128(false, acc), &res)) {
            return summa_make_error("gcd - result is not representable");
        }
        *out = summa_make_scheme_integer(res);
    } else {
        *out = summa_make_scheme_floating((double)acc.lo + (double)acc.hi * 18446744073709551616.0);
    }
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_lcm([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 SummaSchemeValue*                             out) {
    bool            all_exact = true;
    SummaSchemeU128 acc       = summa_u128_from_u64(1ULL);
    for (size_t i = 0; i < args->length; i++) {
        bool                   ex  = false;
        int64_t                iv  = 0;
        double                 dv  = 0.0;
        const SummaSchemeError err = summa_scheme_extract_int_operand("lcm", &args->value[i], i, &ex, &iv, &dv);
        if (err.had) {
            return err;
        }
        SummaSchemeU128 mag = {0, 0};
        if (ex) {
            mag = summa_u128_from_u64(summa_i64_abs_u64(iv));
        } else {
            all_exact       = false;
            const double ad = fabs(dv);
            if (ad > 9223372036854775808.0) {
                return summa_make_error("lcm - result is not representable");
            }
            mag = summa_u128_from_u64((uint64_t)ad);
        }
        if ((acc.hi == 0 && acc.lo == 0) || (mag.hi == 0 && mag.lo == 0)) {
            acc = (SummaSchemeU128){0, 0};
        } else {
            const SummaSchemeU128 g = summa_u128_gcd(acc, mag);
            SummaSchemeU128       q = {0, 0};
            summa_u128_divmod(acc, g, &q, nullptr);
            if (q.hi != 0 || mag.hi != 0) {
                return summa_make_error("lcm - exact integer overflow");
            }
            acc = summa_u128_mul_u64(q.lo, mag.lo);
        }
    }
    if (all_exact) {
        int64_t res = 0;
        if (!summa_i128_to_i64(summa_i128_from_u128(false, acc), &res)) {
            return summa_make_error("lcm - exact integer overflow");
        }
        *out = summa_make_scheme_integer(res);
    } else {
        *out = summa_make_scheme_floating((double)acc.lo + (double)acc.hi * 18446744073709551616.0);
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
    if (v->type == SummaSchemeRationalType) {
        *out = summa_make_scheme_integer(want_den ? v->value.rational.denominator : v->value.rational.numerator);
        return summa_success();
    }
    int64_t n = 0, d = 1;
    if (!summa_scheme_real_exact_from_double(v->value.floating.value, &n, &d)) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - floating number is outside representable range", name);
        return summa_make_error(ERROR_MESSAGE);
    }
    *out = summa_make_scheme_floating(want_den ? (double)d : (double)n);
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
    if (v->type == SummaSchemeIntegerType) {
        *out = *v;
        return summa_success();
    }
    if (v->type == SummaSchemeRationalType) {
        const int64_t n = v->value.rational.numerator;
        const int64_t d = v->value.rational.denominator;
        int64_t       q = n / d;
        const int64_t r = n % d;
        if (r != 0) {
            if (mode == SUMMA_ROUND_FLOOR && n < 0) {
                q -= 1;
            } else if (mode == SUMMA_ROUND_CEILING && n > 0) {
                q += 1;
            } else if (mode == SUMMA_ROUND_EVEN) {
                const uint64_t twice_r = summa_i64_abs_u64(r) * 2ULL;
                const uint64_t ud      = (uint64_t)d;
                if (twice_r > ud || (twice_r == ud && (summa_i64_abs_u64(q) & 1ULL) != 0)) {
                    q += (n >= 0) ? 1 : -1;
                }
            }
        }
        *out = summa_make_scheme_integer(q);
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

static bool
summa_scheme_simplest_between(int64_t ln, int64_t ld, int64_t rn, int64_t rd, int64_t* out_n, int64_t* out_d) {
    /* Stern-Brocot continued fraction step finds simplest p/q in [ln/ld, rn/rd]. */
    SummaSchemeU128 p0 = {0, 0}, q0 = {0, 1};
    SummaSchemeU128 p1 = {0, 1}, q1 = {0, 0};

    SummaSchemeU128 an = summa_u128_from_u64(summa_i64_abs_u64(ln));
    SummaSchemeU128 ad = summa_u128_from_u64((uint64_t)ld);
    SummaSchemeU128 bn = summa_u128_from_u64(summa_i64_abs_u64(rn));
    SummaSchemeU128 bd = summa_u128_from_u64((uint64_t)rd);

    for (;;) {
        SummaSchemeU128 qa = {0, 0}, ra = {0, 0};
        SummaSchemeU128 qb = {0, 0}, rb = {0, 0};
        summa_u128_divmod(an, ad, &qa, &ra);
        summa_u128_divmod(bn, bd, &qb, &rb);

        if (summa_u128_cmp(qa, qb) != 0) {
            SummaSchemeU128 k = summa_u128_cmp(qa, qb) < 0 ? qa : qb;
            if ((summa_u128_cmp(qa, k) == 0 && (ra.hi == 0 && ra.lo == 0)) ||
                (summa_u128_cmp(qb, k) == 0 && (rb.hi == 0 && rb.lo == 0))) {
                /* Endpoint itself */
            } else {
                k = summa_u128_add(k, summa_u128_from_u64(1ULL));
            }
            if (k.hi != 0 || p1.hi != 0 || q1.hi != 0) {
                return false;
            }
            const SummaSchemeU128 np = summa_u128_add(summa_u128_mul_u64(k.lo, p1.lo), p0);
            const SummaSchemeU128 nq = summa_u128_add(summa_u128_mul_u64(k.lo, q1.lo), q0);
            return summa_i128_to_i64(summa_i128_from_u128(false, np), out_n) &&
                   summa_i128_to_i64(summa_i128_from_u128(false, nq), out_d);
        }
        if (qa.hi != 0 || p1.hi != 0 || q1.hi != 0) {
            return false;
        }
        const SummaSchemeU128 np = summa_u128_add(summa_u128_mul_u64(qa.lo, p1.lo), p0);
        const SummaSchemeU128 nq = summa_u128_add(summa_u128_mul_u64(qa.lo, q1.lo), q0);
        p0                       = p1;
        q0                       = q1;
        p1                       = np;
        q1                       = nq;
        if ((ra.hi == 0 && ra.lo == 0) || (rb.hi == 0 && rb.lo == 0)) {
            return summa_i128_to_i64(summa_i128_from_u128(false, p1), out_n) &&
                   summa_i128_to_i64(summa_i128_from_u128(false, q1), out_d);
        }
        an = ad;
        ad = ra;
        bn = bd;
        bd = rb;
    }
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

    const SummaSchemeReal rx        = summa_scheme_real_from_value(&args->value[0]);
    const SummaSchemeReal re        = summa_scheme_real_from_value(&args->value[1]);
    const bool            all_exact = rx.is_exact && re.is_exact;
    const double          dx        = summa_scheme_real_to_double(rx);
    const double          de        = fabs(summa_scheme_real_to_double(re));

    if (isnan(dx) || isnan(de)) {
        *out = summa_make_scheme_floating(NAN);
        return summa_success();
    }
    if (isinf(de)) {
        *out = isinf(dx) ? summa_make_scheme_floating(NAN) : summa_make_scheme_floating(0.0);
        return summa_success();
    }
    if (isinf(dx)) {
        *out = summa_make_scheme_floating(dx);
        return summa_success();
    }

    int64_t xn = 0, xd = 1, en = 0, ed = 1;
    if (rx.is_exact) {
        xn = rx.as.exact.num;
        xd = rx.as.exact.den;
    } else if (!summa_scheme_real_exact_from_double(dx, &xn, &xd)) {
        *out = summa_make_scheme_floating(dx);
        return summa_success();
    }
    if (re.is_exact) {
        en = summa_i64_abs_u64(re.as.exact.num) <= (uint64_t)INT64_MAX ? llabs(re.as.exact.num) : INT64_MAX;
        ed = re.as.exact.den;
    } else if (!summa_scheme_real_exact_from_double(de, &en, &ed)) {
        *out = summa_make_scheme_floating(dx);
        return summa_success();
    }

    const SummaSchemeReal x_ex = {.is_exact = true, .as.exact = {.num = xn, .den = xd}};
    const SummaSchemeReal e_ex = {.is_exact = true, .as.exact = {.num = en, .den = ed}};
    SummaSchemeReal       lo = {0}, hi = {0};
    if (summa_scheme_real_sub("rationalize", x_ex, e_ex, &lo).had ||
        summa_scheme_real_add("rationalize", x_ex, e_ex, &hi).had) {
        *out = summa_make_scheme_floating(dx);
        return summa_success();
    }
    if (lo.as.exact.num <= 0 && hi.as.exact.num >= 0) {
        *out = all_exact ? summa_make_scheme_integer(0) : summa_make_scheme_floating(0.0);
        return summa_success();
    }
    const bool neg = hi.as.exact.num < 0;
    int64_t    rn = 0, rd = 1;
    bool       ok = false;
    if (neg) {
        ok = summa_scheme_simplest_between(
            -hi.as.exact.num, hi.as.exact.den, -lo.as.exact.num, lo.as.exact.den, &rn, &rd);
        rn = -rn;
    } else {
        ok = summa_scheme_simplest_between(
            lo.as.exact.num, lo.as.exact.den, hi.as.exact.num, hi.as.exact.den, &rn, &rd);
    }
    if (!ok) {
        *out = all_exact ? summa_scheme_value_from_real(x_ex) : summa_make_scheme_floating(dx);
        return summa_success();
    }
    if (all_exact) {
        *out = summa_scheme_value_from_real((SummaSchemeReal){.is_exact = true, .as.exact = {.num = rn, .den = rd}});
    } else {
        *out = summa_make_scheme_floating((double)rn / (double)rd);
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
    SummaSchemeReal re = {0}, im = {0}, ore = {0}, oim = {0};
    summa_scheme_value_to_complex(&args->value[0], &re, &im);
    err = summa_scheme_complex_mul("square", re, im, re, im, &ore, &oim);
    if (err.had) {
        return err;
    }
    *out = summa_scheme_make_complex_parts(ore, oim);
    return summa_success();
}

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

    if (summa_scheme_is_exact_number(base) && expv->type == SummaSchemeIntegerType) {
        int64_t         e  = expv->value.integer.value;
        SummaSchemeReal br = {0}, bi = {0};
        summa_scheme_value_to_complex(base, &br, &bi);
        if (e == 0) {
            *out = summa_make_scheme_integer(1);
            return summa_success();
        }
        bool inv = false;
        if (e < 0) {
            if (summa_scheme_real_is_zero(br) && summa_scheme_real_is_zero(bi)) {
                return summa_make_error("expt - division by zero");
            }
            inv = true;
            if (e == INT64_MIN) {
                return summa_make_error("expt - exact integer overflow");
            }
            e = -e;
        }
        SummaSchemeReal res_r = summa_scheme_real_from_i64(1);
        SummaSchemeReal res_i = summa_scheme_real_from_i64(0);
        SummaSchemeReal cur_r = br;
        SummaSchemeReal cur_i = bi;
        uint64_t        ue    = (uint64_t)e;
        while (ue > 0) {
            if (ue & 1ULL) {
                err = summa_scheme_complex_mul("expt", res_r, res_i, cur_r, cur_i, &res_r, &res_i);
                if (err.had) {
                    return err;
                }
            }
            ue >>= 1;
            if (ue > 0) {
                err = summa_scheme_complex_mul("expt", cur_r, cur_i, cur_r, cur_i, &cur_r, &cur_i);
                if (err.had) {
                    return err;
                }
            }
        }
        if (inv) {
            err = summa_scheme_complex_div(
                "expt", summa_scheme_real_from_i64(1), summa_scheme_real_from_i64(0), res_r, res_i, &res_r, &res_i);
            if (err.had) {
                return err;
            }
        }
        *out = summa_scheme_make_complex_parts(res_r, res_i);
        return summa_success();
    }

    SummaSchemeReal r1 = {0}, i1 = {0}, r2 = {0}, i2 = {0};
    summa_scheme_value_to_complex(base, &r1, &i1);
    summa_scheme_value_to_complex(expv, &r2, &i2);
    const double a1 = summa_scheme_real_to_double(r1);
    const double b1 = summa_scheme_real_to_double(i1);
    const double a2 = summa_scheme_real_to_double(r2);
    const double b2 = summa_scheme_real_to_double(i2);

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
    *out                 = summa_scheme_make_complex_parts(summa_scheme_real_from_double(out_mag * cos(out_arg)),
                                                           summa_scheme_real_from_double(out_mag * sin(out_arg)));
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
    SummaSchemeReal re = {0}, im = {0};
    summa_scheme_value_to_complex(&args->value[0], &re, &im);
    if (!re.is_exact) {
        int64_t rn = 0, rd = 1;
        if (!summa_scheme_real_exact_from_double(re.as.inexact, &rn, &rd)) {
            snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - number has no exact representation", name);
            return summa_make_error(ERROR_MESSAGE);
        }
        re = (SummaSchemeReal){.is_exact = true, .as.exact = {.num = rn, .den = rd}};
    }
    if (!im.is_exact) {
        int64_t in = 0, id = 1;
        if (!summa_scheme_real_exact_from_double(im.as.inexact, &in, &id)) {
            snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - number has no exact representation", name);
            return summa_make_error(ERROR_MESSAGE);
        }
        im = (SummaSchemeReal){.is_exact = true, .as.exact = {.num = in, .den = id}};
    }
    *out = summa_scheme_make_complex_parts(re, im);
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
    SummaSchemeReal re = {0}, im = {0};
    summa_scheme_value_to_complex(&args->value[0], &re, &im);
    if (args->value[0].type == SummaSchemeComplexType) {
        *out = summa_make_scheme_complex(summa_scheme_real_from_double(summa_scheme_real_to_double(re)),
                                         summa_scheme_real_from_double(summa_scheme_real_to_double(im)));
    } else {
        *out = summa_make_scheme_floating(summa_scheme_real_to_double(re));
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
    const SummaSchemeReal re = summa_scheme_real_from_value(&args->value[0]);
    const SummaSchemeReal im = summa_scheme_real_from_value(&args->value[1]);
    *out                     = summa_scheme_make_complex_parts(re, im);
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
    const SummaSchemeReal rr = summa_scheme_real_from_value(&args->value[0]);
    const SummaSchemeReal rt = summa_scheme_real_from_value(&args->value[1]);
    if (rt.is_exact && summa_scheme_real_is_zero(rt)) {
        *out = summa_scheme_value_from_real(rr);
        return summa_success();
    }
    const double r = summa_scheme_real_to_double(rr);
    const double t = summa_scheme_real_to_double(rt);
    *out           = summa_scheme_make_complex_parts(summa_scheme_real_from_double(r * cos(t)),
                                                     summa_scheme_real_from_double(r * sin(t)));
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
    SummaSchemeReal re = {0}, im = {0};
    summa_scheme_value_to_complex(&args->value[0], &re, &im);
    *out = summa_scheme_value_from_real(re);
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
    SummaSchemeReal re = {0}, im = {0};
    summa_scheme_value_to_complex(&args->value[0], &re, &im);
    *out = summa_scheme_value_from_real(im);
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
    SummaSchemeReal re = {0}, im = {0};
    summa_scheme_value_to_complex(&args->value[0], &re, &im);
    if (re.is_exact && im.is_exact) {
        SummaSchemeReal r2 = {0}, i2 = {0}, s2 = {0};
        if (!summa_scheme_real_mul("magnitude", re, re, &r2).had &&
            !summa_scheme_real_mul("magnitude", im, im, &i2).had &&
            !summa_scheme_real_add("magnitude", r2, i2, &s2).had) {
            const uint64_t sn = summa_i64_abs_u64(s2.as.exact.num);
            const uint64_t sd = (uint64_t)s2.as.exact.den;
            const uint64_t rn = summa_scheme_exact_isqrt(sn);
            const uint64_t rd = summa_scheme_exact_isqrt(sd);
            if (rn * rn == sn && rd * rd == sd && rn <= (uint64_t)INT64_MAX && rd <= (uint64_t)INT64_MAX) {
                *out = summa_scheme_value_from_real(
                    (SummaSchemeReal){.is_exact = true, .as.exact = {.num = (int64_t)rn, .den = (int64_t)rd}});
                return summa_success();
            }
        }
    }
    *out = summa_make_scheme_floating(hypot(summa_scheme_real_to_double(re), summa_scheme_real_to_double(im)));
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
    SummaSchemeReal re = {0}, im = {0};
    summa_scheme_value_to_complex(&args->value[0], &re, &im);
    if (re.is_exact && im.is_exact && re.as.exact.num == 0 && im.as.exact.num == 0) {
        return summa_make_error("angle - argument must be non-zero");
    }
    *out = summa_make_scheme_floating(atan2(summa_scheme_real_to_double(im), summa_scheme_real_to_double(re)));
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
    if (v->type == SummaSchemeIntegerType || v->type == SummaSchemeRationalType) {
        const int64_t  n  = (v->type == SummaSchemeIntegerType) ? v->value.integer.value : v->value.rational.numerator;
        const int64_t  d  = (v->type == SummaSchemeIntegerType) ? 1 : v->value.rational.denominator;
        const uint64_t an = summa_i64_abs_u64(n);
        const uint64_t ad = (uint64_t)d;
        const uint64_t rn = summa_scheme_exact_isqrt(an);
        const uint64_t rd = summa_scheme_exact_isqrt(ad);
        if (rn * rn == an && rd * rd == ad && rn <= (uint64_t)INT64_MAX && rd <= (uint64_t)INT64_MAX) {
            const SummaSchemeReal mag = {.is_exact = true, .as.exact = {.num = (int64_t)rn, .den = (int64_t)rd}};
            if (n >= 0) {
                *out = summa_scheme_value_from_real(mag);
            } else {
                *out = summa_scheme_make_complex_parts(summa_scheme_real_from_i64(0), mag);
            }
            return summa_success();
        }
    }
    SummaSchemeReal re = {0}, im = {0};
    summa_scheme_value_to_complex(v, &re, &im);
    if (v->type == SummaSchemeFloatingType) {
        const double x = v->value.floating.value;
        if (x >= 0.0 || isnan(x)) {
            *out = summa_make_scheme_floating(sqrt(x));
        } else {
            *out =
                summa_make_scheme_complex(summa_scheme_real_from_double(0.0), summa_scheme_real_from_double(sqrt(-x)));
        }
        return summa_success();
    }
    double sr = 0.0, si = 0.0;
    summa_scheme_c_sqrt(summa_scheme_real_to_double(re), summa_scheme_real_to_double(im), &sr, &si);
    if (si == 0.0 && v->type != SummaSchemeComplexType) {
        *out = summa_make_scheme_floating(sr);
    } else {
        *out = summa_make_scheme_complex(summa_scheme_real_from_double(sr), summa_scheme_real_from_double(si));
    }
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
        *out = summa_make_scheme_floating(
            exp(summa_scheme_real_to_double(summa_scheme_real_from_value(&args->value[0]))));
        return summa_success();
    }
    SummaSchemeReal re = {0}, im = {0};
    summa_scheme_value_to_complex(&args->value[0], &re, &im);
    double or_v = 0.0, oi_v = 0.0;
    summa_scheme_c_exp(summa_scheme_real_to_double(re), summa_scheme_real_to_double(im), &or_v, &oi_v);
    *out = summa_make_scheme_complex(summa_scheme_real_from_double(or_v), summa_scheme_real_from_double(oi_v));
    return summa_success();
}

static SummaSchemeError summa_scheme_log1(const SummaSchemeValue* z, double* out_r, double* out_i, bool* out_real) {
    SummaSchemeReal re = {0}, im = {0};
    summa_scheme_value_to_complex(z, &re, &im);
    const double a = summa_scheme_real_to_double(re);
    const double b = summa_scheme_real_to_double(im);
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
        *out = is_r1 ? summa_make_scheme_floating(r1)
                     : summa_make_scheme_complex(summa_scheme_real_from_double(r1), summa_scheme_real_from_double(i1));
        return summa_success();
    }
    double r2 = 0.0, i2 = 0.0;
    bool   is_r2 = false;
    summa_scheme_log1(&args->value[1], &r2, &i2, &is_r2);
    if (is_r1 && is_r2) {
        *out = summa_make_scheme_floating(r1 / r2);
        return summa_success();
    }
    SummaSchemeReal        ore = {0}, oim = {0};
    const SummaSchemeError derr = summa_scheme_complex_div("log",
                                                           summa_scheme_real_from_double(r1),
                                                           summa_scheme_real_from_double(i1),
                                                           summa_scheme_real_from_double(r2),
                                                           summa_scheme_real_from_double(i2),
                                                           &ore,
                                                           &oim);
    if (derr.had) {
        return derr;
    }
    *out = summa_make_scheme_complex(ore, oim);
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
    SummaSchemeReal re = {0}, im = {0};
    summa_scheme_value_to_complex(&args->value[0], &re, &im);
    const double x = summa_scheme_real_to_double(re);
    if (summa_scheme_is_real_number(&args->value[0])) {
        *out = summa_make_scheme_floating(sin(x));
        return summa_success();
    }
    const double y = summa_scheme_real_to_double(im);
    *out           = summa_make_scheme_complex(summa_scheme_real_from_double(sin(x) * cosh(y)),
                                               summa_scheme_real_from_double(cos(x) * sinh(y)));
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
    SummaSchemeReal re = {0}, im = {0};
    summa_scheme_value_to_complex(&args->value[0], &re, &im);
    const double x = summa_scheme_real_to_double(re);
    if (summa_scheme_is_real_number(&args->value[0])) {
        *out = summa_make_scheme_floating(cos(x));
        return summa_success();
    }
    const double y = summa_scheme_real_to_double(im);
    *out           = summa_make_scheme_complex(summa_scheme_real_from_double(cos(x) * cosh(y)),
                                               summa_scheme_real_from_double(-sin(x) * sinh(y)));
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
    SummaSchemeReal re = {0}, im = {0};
    summa_scheme_value_to_complex(&args->value[0], &re, &im);
    const double x = summa_scheme_real_to_double(re);
    if (summa_scheme_is_real_number(&args->value[0])) {
        *out = summa_make_scheme_floating(tan(x));
        return summa_success();
    }
    const double    y   = summa_scheme_real_to_double(im);
    const double    s   = sin(x) * cosh(y);
    const double    c   = cos(x) * cosh(y);
    const double    si  = cos(x) * sinh(y);
    const double    ci  = -sin(x) * sinh(y);
    SummaSchemeReal ore = {0}, oim = {0};
    err = summa_scheme_complex_div("tan",
                                   summa_scheme_real_from_double(s),
                                   summa_scheme_real_from_double(si),
                                   summa_scheme_real_from_double(c),
                                   summa_scheme_real_from_double(ci),
                                   &ore,
                                   &oim);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_complex(ore, oim);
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
    SummaSchemeReal re = {0}, im = {0};
    summa_scheme_value_to_complex(&args->value[0], &re, &im);
    const double x = summa_scheme_real_to_double(re);
    const double y = summa_scheme_real_to_double(im);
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
    *out = summa_make_scheme_complex(summa_scheme_real_from_double(li), summa_scheme_real_from_double(-lr));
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
    SummaSchemeReal re = {0}, im = {0};
    summa_scheme_value_to_complex(&args->value[0], &re, &im);
    const double x = summa_scheme_real_to_double(re);
    const double y = summa_scheme_real_to_double(im);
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
    *out = summa_make_scheme_complex(summa_scheme_real_from_double(li), summa_scheme_real_from_double(-lr));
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
        const double y = summa_scheme_real_to_double(summa_scheme_real_from_value(&args->value[0]));
        const double x = summa_scheme_real_to_double(summa_scheme_real_from_value(&args->value[1]));
        *out           = summa_make_scheme_floating(atan2(y, x));
        return summa_success();
    }
    const SummaSchemeError err = summa_scheme_require_numbers("atan", args);
    if (err.had) {
        return err;
    }
    if (summa_scheme_is_real_number(&args->value[0])) {
        *out = summa_make_scheme_floating(
            atan(summa_scheme_real_to_double(summa_scheme_real_from_value(&args->value[0]))));
        return summa_success();
    }
    SummaSchemeReal re = {0}, im = {0};
    summa_scheme_value_to_complex(&args->value[0], &re, &im);
    const double x = summa_scheme_real_to_double(re);
    const double y = summa_scheme_real_to_double(im);
    /* atan(z) = (i/2) * log((1 - i*z) / (1 + i*z)) */
    SummaSchemeReal        qre = {0}, qim = {0};
    const SummaSchemeError derr = summa_scheme_complex_div("atan",
                                                           summa_scheme_real_from_double(1.0 + y),
                                                           summa_scheme_real_from_double(-x),
                                                           summa_scheme_real_from_double(1.0 - y),
                                                           summa_scheme_real_from_double(x),
                                                           &qre,
                                                           &qim);
    if (derr.had) {
        return derr;
    }
    double lr = 0.0, li = 0.0;
    summa_scheme_c_log(summa_scheme_real_to_double(qre), summa_scheme_real_to_double(qim), &lr, &li);
    *out =
        summa_make_scheme_complex(summa_scheme_real_from_double(-0.5 * li), summa_scheme_real_from_double(0.5 * lr));
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_print_mode_helper(const char*          name,
                                                               SummaSchemePrintMode mode,
                                                               const SummaList      args,
                                                               SummaSchemeValue*    out) {
    const SummaSchemeError err = summa_scheme_require_arity(name, args, 1);
    if (err.had) {
        return err;
    }
    FILE*                  dest  = SUMMA_SCHEME_OUTPUT ? SUMMA_SCHEME_OUTPUT : stdout;
    const SummaSchemeError p_err = summa_scheme_print_with_mode(args->value[0], dest, mode);
    if (p_err.had) {
        return p_err;
    }
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_display([[maybe_unused]] const SummaSchemeEnvironment env,
                                                     const SummaList                               args,
                                                     SummaSchemeValue*                             out) {
    return summa_scheme_builtin_print_mode_helper("display", SUMMA_PRINT_DISPLAY, args, out);
}

static SummaSchemeError summa_scheme_builtin_write([[maybe_unused]] const SummaSchemeEnvironment env,
                                                   const SummaList                               args,
                                                   SummaSchemeValue*                             out) {
    return summa_scheme_builtin_print_mode_helper("write", SUMMA_PRINT_WRITE, args, out);
}

static SummaSchemeError summa_scheme_builtin_write_shared([[maybe_unused]] const SummaSchemeEnvironment env,
                                                          const SummaList                               args,
                                                          SummaSchemeValue*                             out) {
    return summa_scheme_builtin_print_mode_helper("write-shared", SUMMA_PRINT_WRITE_SHARED, args, out);
}

static SummaSchemeError summa_scheme_builtin_write_simple([[maybe_unused]] const SummaSchemeEnvironment env,
                                                          const SummaList                               args,
                                                          SummaSchemeValue*                             out) {
    return summa_scheme_builtin_print_mode_helper("write-simple", SUMMA_PRINT_WRITE_SIMPLE, args, out);
}

static SummaSchemeError summa_scheme_builtin_newline([[maybe_unused]] const SummaSchemeEnvironment env,
                                                     const SummaList                               args,
                                                     SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity("newline", args, 0);
    if (err.had) {
        return err;
    }
    FILE* dest = SUMMA_SCHEME_OUTPUT ? SUMMA_SCHEME_OUTPUT : stdout;
    fputc('\n', dest);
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
    summa_array_reserve((SummaArray)dest, new_len + 1u);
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
    char buf[360];
    if (!summa_scheme_format_number_value(&args->value[0], radix, buf, sizeof(buf))) {
        return summa_make_error("number->string - non-decimal radix requires exact number");
    }
    *out = summa_make_scheme_string(buf);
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
    return summa_scheme_builtin_is_type("procedure?", args, SummaSchemeProcedureType, out);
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
    {"floor-quotient", summa_scheme_builtin_floor_quotient},
    {"floor-remainder", summa_scheme_builtin_floor_remainder},
    {"truncate-quotient", summa_scheme_builtin_truncate_quotient},
    {"truncate-remainder", summa_scheme_builtin_truncate_remainder},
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

static SummaSchemeError summa_scheme_evaluate_sequence_tail(const SummaSchemeEnvironment env,
                                                            const SummaSchemeValue*      items,
                                                            size_t                       count,
                                                            size_t                       start,
                                                            SummaSchemeValue*            out,
                                                            SummaSchemeStep*             step) {
    if (start >= count) {
        *out = summa_scheme_unspecified();
        return summa_success();
    }

    for (size_t i = start; i + 1 < count; i++) {
        SummaSchemeValue       next;
        const SummaSchemeError err = summa_scheme_evaluate(env, items[i], &next);
        if (err.had) {
            return err;
        }
        summa_scheme_value_free(&next);
    }

    summa_scheme_step_set_tail(step, &items[count - 1], env);
    return summa_success();
}

static SummaSchemeError summa_scheme_evaluate_sequence_tail_view(const SummaSchemeEnvironment env,
                                                                 const SummaSchemeFormView*   form,
                                                                 size_t                       start,
                                                                 SummaSchemeValue*            out,
                                                                 SummaSchemeStep*             step) {
    if (start >= form->length) {
        *out = summa_scheme_unspecified();
        return summa_success();
    }

    for (size_t i = start; i + 1 < form->length; i++) {
        SummaSchemeValue       next;
        const SummaSchemeError err = summa_scheme_evaluate(env, *form->ptrs[i], &next);
        if (err.had) {
            return err;
        }
        summa_scheme_value_free(&next);
    }

    summa_scheme_step_set_tail(step, form->ptrs[form->length - 1], env);
    return summa_success();
}

static SummaSchemeError summa_scheme_evaluate_sequence(
    const SummaSchemeEnvironment env, const SummaList items, bool items_counted, size_t start, SummaSchemeValue* out) {
    SummaList        keep = items_counted ? summa_scheme_counted_body_retain(items) : nullptr;
    SummaSchemeStep  step = summa_scheme_step_value();
    SummaSchemeError err  = summa_scheme_evaluate_sequence_tail(
        env, items ? items->value : nullptr, items ? items->length : 0, start, out, &step);
    if (!err.had && step.kind == SummaSchemeStepTail) {
        err = summa_scheme_evaluate(step.environment, *step.expression, out);
    }
    summa_scheme_step_release(&step);
    if (keep) {
        summa_scheme_counted_body_release(keep);
    }
    return err;
}

static SummaSchemeError summa_scheme_special_quote([[maybe_unused]] const SummaSchemeEnvironment env,
                                                   const SummaSchemeFormView*                    form,
                                                   SummaSchemeValue*                             out,
                                                   [[maybe_unused]] SummaSchemeStep*             step) {
    if (form->length != 2) {
        return summa_make_error("quote - expects exactly one operand");
    }
    /* The point of the form: copied, never evaluated. */
    return summa_scheme_value_copy(out, form->ptrs[1]);
}

static SummaSchemeError summa_scheme_special_if(const SummaSchemeEnvironment env,
                                                const SummaSchemeFormView*   form,
                                                SummaSchemeValue*            out,
                                                SummaSchemeStep*             step) {
    if (form->length < 3 || form->length > 4) {
        return summa_make_error("if - expects (if test consequent [alternate])");
    }

    /* The test is not a tail position -- its value decides something here, so
     * this one recurses. */
    SummaSchemeValue       test;
    const SummaSchemeError err = summa_scheme_evaluate(env, *form->ptrs[1], &test);
    if (err.had) {
        return err;
    }
    const bool truthy = summa_scheme_truthy(&test);
    summa_scheme_value_free(&test);

    /* Exactly one branch, and it is a tail position: handed back rather than
     * evaluated, which is what makes `(if done acc (loop (- n 1) ...))` a loop
     * rather than a stack. Recursion terminating rests on the first half of
     * that; recursion being unbounded rests on the second. */
    if (truthy) {
        summa_scheme_step_set_tail(step, form->ptrs[2], env);
        return summa_success();
    }
    if (form->length == 4) {
        summa_scheme_step_set_tail(step, form->ptrs[3], env);
        return summa_success();
    }
    *out = summa_scheme_unspecified();
    return summa_success();
}

/* Parses fixed and optional dotted/symbol rest formals into a counted
 * parameter list + optional rest symbol name. Duplicate names remain valid
 * so inner parameters shadow outer ones cleanly. */
static SummaSchemeError summa_scheme_parse_formals(const char*             name,
                                                   const SummaSchemeValue* formals,
                                                   SummaSchemeSymbolList*  out_bindings,
                                                   SummaSchemeSymbolName*  out_rest) {
    SummaSchemeFormView     view = {};
    const SummaSchemeValue* tail = nullptr;
    const SummaSchemeError  verr = summa_scheme_flatten_list_view(
        formals, &view, &tail, "lambda - circular parameter list", "lambda - invalid parameter list");
    if (verr.had) {
        return verr;
    }

    SummaSchemeSymbolName rest = nullptr;
    if (tail->type == SummaSchemeSymbolType) {
        rest = tail->value.symbol.value;
    } else if (tail->type != SummaSchemeNullType) {
        summa_scheme_form_view_dispose(&view);
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%.900s - parameter list must be a list or symbol", name);
        return summa_make_error(ERROR_MESSAGE);
    }

    for (size_t i = 0; i < view.length; i++) {
        if (view.ptrs[i]->type != SummaSchemeSymbolType) {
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
        SummaSchemeSymbol sym = view.ptrs[i]->value.symbol;
        summa_symbol_list_push(bindings, &sym);
    }
    summa_scheme_form_view_dispose(&view);

    *out_bindings = bindings;
    *out_rest     = rest;
    return summa_success();
}

/* Parameter names and body copied out; defining environment captured by
 * handle. `formals` and `form` are only read -- their elements stay the caller's. */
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

    SummaSchemeSymbolList  bindings = nullptr;
    SummaSchemeSymbolName  rest     = nullptr;
    const SummaSchemeError perr     = summa_scheme_parse_formals(name->value, formals, &bindings, &rest);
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

    /* The capture is a reference, not a borrow: the procedure now holds its
     * defining environment up, which is what lets it be called after the frame
     * it was written in has returned. Both `bindings` and `body` are counted so
     * evaluating arguments or running the body stays safe across `set!`. */
    SummaSchemeValue closure = summa_make_scheme_closure(name, bindings, body, summa_scheme_environment_acquire(env));
    closure.value.procedure.rest_param   = rest;
    closure.value.procedure.body_counted = true;
    closure.value.procedure.proc_id      = ++SUMMA_SCHEME_PROC_ID_COUNTER;
    *out                                 = closure;
    return summa_success();
}

static SummaSchemeError summa_scheme_special_lambda(const SummaSchemeEnvironment      env,
                                                    const SummaSchemeFormView*        form,
                                                    SummaSchemeValue*                 out,
                                                    [[maybe_unused]] SummaSchemeStep* step) {
    if (form->length < 3) {
        return summa_make_error("lambda - expects (lambda (parameters ...) body ...)");
    }
    return summa_scheme_make_closure(env, SUMMA_SCHEME_SYMBOL_LAMBDA, form->ptrs[1], form, 2, out);
}

/* `define` has no tail position: the value expression's result is bound rather
 * than returned, so there is still work to do after it. */
static SummaSchemeError summa_scheme_special_define(const SummaSchemeEnvironment      env,
                                                    const SummaSchemeFormView*        form,
                                                    SummaSchemeValue*                 out,
                                                    [[maybe_unused]] SummaSchemeStep* step) {
    if (form->length < 3) {
        return summa_make_error("define - expects (define name value) or (define (name parameters ...) body ...)");
    }

    const SummaSchemeValue* target = form->ptrs[1];

    /* (define (name parameters ...) body ...), (define (name . rest) ...), etc. */
    if (target->type == SummaSchemePairType) {
        const SummaSchemePair sig = target->value.pair;
        if (!sig || sig->car.type != SummaSchemeSymbolType) {
            return summa_make_error("define - procedure name must be a symbol");
        }
        const SummaSchemeSymbolName name = sig->car.value.symbol.value;
        SummaSchemeValue            procedure;
        const SummaSchemeError      err = summa_scheme_make_closure(env, name, &sig->cdr, form, 2, &procedure);
        if (err.had) {
            return err;
        }
        summa_scheme_environment_set(env, summa_scheme_binding_make(name, procedure));
        *out = summa_make_scheme_symbol_name(name);
        return summa_success();
    }

    if (target->type == SummaSchemeNullType) {
        return summa_make_error("define - procedure name must be a symbol");
    }
    if (target->type != SummaSchemeSymbolType) {
        return summa_make_error("define - name must be a symbol");
    }
    if (form->length != 3) {
        return summa_make_error("define - expects exactly one value expression");
    }

    SummaSchemeValue       value;
    const SummaSchemeError err = summa_scheme_evaluate(env, *form->ptrs[2], &value);
    if (err.had) {
        return err;
    }
    /* One interned record, named by both the binding and the symbol handed
     * back. Where this needed three separate strings with three owners, there
     * is now nothing here to own. */
    const SummaSchemeSymbolName name = target->value.symbol.value;
    summa_scheme_environment_set(env, summa_scheme_binding_make(name, value));
    *out = summa_make_scheme_symbol_name(name);
    return summa_success();
}

static SummaSchemeError summa_scheme_special_set(const SummaSchemeEnvironment      env,
                                                 const SummaSchemeFormView*        form,
                                                 SummaSchemeValue*                 out,
                                                 [[maybe_unused]] SummaSchemeStep* step) {
    if (form->length != 3) {
        return summa_make_error("set! - expects (set! name value)");
    }
    if (form->ptrs[1]->type != SummaSchemeSymbolType) {
        return summa_make_error("set! - name must be a symbol");
    }

    SummaSchemeValue value;
    SummaSchemeError err = summa_scheme_evaluate(env, *form->ptrs[2], &value);
    if (err.had) {
        return err;
    }

    /* assign, not set: mutate where the chain holds it, do not shadow. */
    err = summa_scheme_environment_assign(env, form->ptrs[1]->value.symbol.value, value);
    if (err.had) {
        /* Rejected, so ownership never transferred. */
        summa_scheme_value_free(&value);
        return err;
    }
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError summa_scheme_special_begin(const SummaSchemeEnvironment env,
                                                   const SummaSchemeFormView*   form,
                                                   SummaSchemeValue*            out,
                                                   SummaSchemeStep*             step) {
    return summa_scheme_evaluate_sequence_tail_view(env, form, 1, out, step);
}

/* The three flavours differ only in which environment the initializers see. */
typedef enum {
    /* `let`: initializers see the outer environment -- bindings are simultaneous. */
    SUMMA_SCHEME_LET_PARALLEL,
    /* `let*`: each initializer sees the bindings made before it. */
    SUMMA_SCHEME_LET_SEQUENTIAL,
    /* `letrec`: every name bound before any initializer runs, so the
     * procedures defined can refer to each other. */
    SUMMA_SCHEME_LET_RECURSIVE,
} SummaSchemeLetKind;

static SummaSchemeError summa_scheme_let_clause(const char*              name,
                                                const SummaSchemeValue*  clause,
                                                SummaSchemeSymbolName*   out_name,
                                                const SummaSchemeValue** out_expression) {
    SummaSchemeFormView    clause_view = {};
    const SummaSchemeError verr        = summa_scheme_flatten_list_view(
        clause, &clause_view, nullptr, "let - circular binding", "let - each binding must be (name value)");
    if (verr.had) {
        return verr;
    }
    if (clause_view.length != 2 || clause_view.ptrs[0]->type != SummaSchemeSymbolType) {
        summa_scheme_form_view_dispose(&clause_view);
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%.900s - each binding must be (name value)", name);
        return summa_make_error(ERROR_MESSAGE);
    }
    *out_name       = clause_view.ptrs[0]->value.symbol.value;
    *out_expression = clause_view.ptrs[1];
    summa_scheme_form_view_dispose(&clause_view);
    return summa_success();
}

static SummaSchemeError summa_scheme_let(const char*                  name,
                                         const SummaSchemeLetKind     kind,
                                         const SummaSchemeEnvironment env,
                                         const SummaSchemeFormView*   form,
                                         SummaSchemeValue*            out,
                                         SummaSchemeStep*             step) {
    if (form->length < 3) {
        snprintf(
            ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%.400s - expects (%.400s ((name value) ...) body ...)", name, name);
        return summa_make_error(ERROR_MESSAGE);
    }

    SummaSchemeFormView    clauses_view = {};
    const SummaSchemeError cerr         = summa_scheme_flatten_list_view(
        form->ptrs[1], &clauses_view, nullptr, "let - circular binding list", "let - bindings must be a list");
    if (cerr.had) {
        return cerr;
    }

    /* One clause is one binding on every one of the three paths -- `letrec`
     * binds each name twice, but the second is a rebind of the first rather
     * than a push. */
    const SummaSchemeEnvironment frame = summa_scheme_environment_make_with_capacity(env, clauses_view.length);
    SummaSchemeError             err   = summa_success();

    if (kind == SUMMA_SCHEME_LET_RECURSIVE) {
        /* Names first, values second -- the gap is the point of letrec. */
        for (size_t i = 0; i < clauses_view.length; i++) {
            SummaSchemeSymbolName   binding_name = nullptr;
            const SummaSchemeValue* expression   = nullptr;
            err = summa_scheme_let_clause(name, clauses_view.ptrs[i], &binding_name, &expression);
            if (err.had) {
                break;
            }
            summa_scheme_environment_set(frame, summa_scheme_binding_make(binding_name, summa_scheme_unspecified()));
        }
    }

    for (size_t i = 0; !err.had && i < clauses_view.length; i++) {
        SummaSchemeSymbolName   binding_name = nullptr;
        const SummaSchemeValue* expression   = nullptr;
        err = summa_scheme_let_clause(name, clauses_view.ptrs[i], &binding_name, &expression);
        if (err.had) {
            break;
        }

        /* Parallel evaluates against the outer environment, so an initializer
         * cannot see its siblings; the other two use the frame. */
        SummaSchemeValue value;
        err = summa_scheme_evaluate(kind == SUMMA_SCHEME_LET_PARALLEL ? env : frame, *expression, &value);
        if (err.had) {
            break;
        }
        summa_scheme_environment_set(frame, summa_scheme_binding_make(binding_name, value));
    }
    summa_scheme_form_view_dispose(&clauses_view);

    if (!err.had) {
        /* The last body expression is a tail position, evaluated in the frame.
         * The step acquires its own reference to it, which is what lets the
         * release below happen before the body has run. */
        err = summa_scheme_evaluate_sequence_tail_view(frame, form, 2, out, step);
    }
    /* Only this function's own reference. A lambda made in the body kept one of
     * its own, so `(let ((n 7)) (lambda () n))` outlives the form; a letrec
     * bound into its own frame kept one that points back here, which is the
     * cycle the collector exists for. */
    summa_scheme_environment_release(frame);
    return err;
}

static SummaSchemeError summa_scheme_special_let(const SummaSchemeEnvironment env,
                                                 const SummaSchemeFormView*   form,
                                                 SummaSchemeValue*            out,
                                                 SummaSchemeStep*             step) {
    return summa_scheme_let("let", SUMMA_SCHEME_LET_PARALLEL, env, form, out, step);
}

static SummaSchemeError summa_scheme_special_let_star(const SummaSchemeEnvironment env,
                                                      const SummaSchemeFormView*   form,
                                                      SummaSchemeValue*            out,
                                                      SummaSchemeStep*             step) {
    return summa_scheme_let("let*", SUMMA_SCHEME_LET_SEQUENTIAL, env, form, out, step);
}

static SummaSchemeError summa_scheme_special_letrec(const SummaSchemeEnvironment env,
                                                    const SummaSchemeFormView*   form,
                                                    SummaSchemeValue*            out,
                                                    SummaSchemeStep*             step) {
    return summa_scheme_let("letrec", SUMMA_SCHEME_LET_RECURSIVE, env, form, out, step);
}

static SummaSchemeError summa_scheme_special_cond(const SummaSchemeEnvironment env,
                                                  const SummaSchemeFormView*   form,
                                                  SummaSchemeValue*            out,
                                                  SummaSchemeStep*             step) {
    for (size_t i = 1; i < form->length; i++) {
        SummaSchemeFormView    clause = {};
        const SummaSchemeError cerr =
            summa_scheme_flatten_list_view(form->ptrs[i],
                                           &clause,
                                           nullptr,
                                           "cond - circular clause",
                                           "cond - each clause must be (test expression ...)");
        if (cerr.had) {
            return cerr;
        }
        if (clause.length == 0) {
            summa_scheme_form_view_dispose(&clause);
            return summa_make_error("cond - each clause must be (test expression ...)");
        }

        const bool is_else = clause.ptrs[0]->type == SummaSchemeSymbolType &&
                             clause.ptrs[0]->value.symbol.value == SUMMA_SCHEME_SYMBOL_ELSE;
        if (is_else) {
            const SummaSchemeError rerr = summa_scheme_evaluate_sequence_tail_view(env, &clause, 1, out, step);
            summa_scheme_form_view_dispose(&clause);
            return rerr;
        }

        /* The test decides which clause runs, so it is not a tail position. */
        SummaSchemeValue       test;
        const SummaSchemeError err = summa_scheme_evaluate(env, *clause.ptrs[0], &test);
        if (err.had) {
            summa_scheme_form_view_dispose(&clause);
            return err;
        }
        if (!summa_scheme_truthy(&test)) {
            summa_scheme_value_free(&test);
            summa_scheme_form_view_dispose(&clause);
            continue;
        }
        /* A clause that is nothing but a test yields the test's own value. */
        if (clause.length == 1) {
            summa_scheme_form_view_dispose(&clause);
            *out = test;
            return summa_success();
        }
        summa_scheme_value_free(&test);
        /* The selected clause's last expression is the tail position. */
        const SummaSchemeError rerr = summa_scheme_evaluate_sequence_tail_view(env, &clause, 1, out, step);
        summa_scheme_form_view_dispose(&clause);
        return rerr;
    }

    /* No clause matched. */
    *out = summa_scheme_unspecified();
    return summa_success();
}

/* Both return the operand that decided them, not a boolean, and stop early --
 * which is why neither can be a builtin.
 *
 * The last operand is a tail position in both: whatever it evaluates to is the
 * form's own answer, with nothing left to test. Every operand before it has its
 * truthiness read here, so those recurse. */
static SummaSchemeError summa_scheme_special_and_or(const bool                   stop_on_truthy,
                                                    const SummaSchemeEnvironment env,
                                                    const SummaSchemeFormView*   form,
                                                    SummaSchemeValue*            out,
                                                    SummaSchemeStep*             step) {
    if (form->length == 1) {
        /* `(and)` is #t and `(or)` is #f -- the identity of each. */
        *out = summa_make_scheme_boolean(!stop_on_truthy);
        return summa_success();
    }

    for (size_t i = 1; i + 1 < form->length; i++) {
        SummaSchemeValue       next;
        const SummaSchemeError err = summa_scheme_evaluate(env, *form->ptrs[i], &next);
        if (err.had) {
            return err;
        }
        if (summa_scheme_truthy(&next) == stop_on_truthy) {
            /* Decided early, and the deciding operand is the answer. */
            *out = next;
            return summa_success();
        }
        summa_scheme_value_free(&next);
    }

    summa_scheme_step_set_tail(step, form->ptrs[form->length - 1], env);
    return summa_success();
}

static SummaSchemeError summa_scheme_special_and(const SummaSchemeEnvironment env,
                                                 const SummaSchemeFormView*   form,
                                                 SummaSchemeValue*            out,
                                                 SummaSchemeStep*             step) {
    return summa_scheme_special_and_or(false, env, form, out, step);
}

static SummaSchemeError summa_scheme_special_or(const SummaSchemeEnvironment env,
                                                const SummaSchemeFormView*   form,
                                                SummaSchemeValue*            out,
                                                SummaSchemeStep*             step) {
    return summa_scheme_special_and_or(true, env, form, out, step);
}

static SummaSchemeError summa_scheme_when_unless(const char*                  name,
                                                 const bool                   run_when_truthy,
                                                 const SummaSchemeEnvironment env,
                                                 const SummaSchemeFormView*   form,
                                                 SummaSchemeValue*            out,
                                                 SummaSchemeStep*             step) {
    if (form->length < 2) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%.400s - expects (%.400s test body ...)", name, name);
        return summa_make_error(ERROR_MESSAGE);
    }

    SummaSchemeValue       test;
    const SummaSchemeError err = summa_scheme_evaluate(env, *form->ptrs[1], &test);
    if (err.had) {
        return err;
    }
    const bool truthy = summa_scheme_truthy(&test);
    summa_scheme_value_free(&test);

    if (truthy != run_when_truthy) {
        *out = summa_scheme_unspecified();
        return summa_success();
    }
    return summa_scheme_evaluate_sequence_tail_view(env, form, 2, out, step);
}

static SummaSchemeError summa_scheme_special_when(const SummaSchemeEnvironment env,
                                                  const SummaSchemeFormView*   form,
                                                  SummaSchemeValue*            out,
                                                  SummaSchemeStep*             step) {
    return summa_scheme_when_unless("when", true, env, form, out, step);
}

static SummaSchemeError summa_scheme_special_unless(const SummaSchemeEnvironment env,
                                                    const SummaSchemeFormView*   form,
                                                    SummaSchemeValue*            out,
                                                    SummaSchemeStep*             step) {
    return summa_scheme_when_unless("unless", false, env, form, out, step);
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
    SummaSchemeMacroVal   val;
} SummaSchemeMacroBinding;

typedef struct {
    SummaSchemeMacroBinding* items;
    size_t                   len;
    size_t                   cap;
} SummaSchemeMacroEnv;

typedef struct {
    SummaSchemeSymbolName* items;
    size_t                 len;
    size_t                 cap;
} SummaSchemeMacroSymSet;

typedef struct {
    SummaSchemeSymbolName orig;
    SummaSchemeSymbolName renamed;
} SummaSchemeMacroHygEntry;

typedef struct {
    SummaSchemeMacroHygEntry* items;
    size_t                    len;
    size_t                    cap;
} SummaSchemeMacroHygMap;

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

static const SummaSchemeMacroBinding* summa_scheme_macro_env_find(const SummaSchemeMacroEnv*  env,
                                                                  const SummaSchemeSymbolName name) {
    for (size_t i = 0; env && i < env->len; i++) {
        if (env->items[i].name == name) {
            return &env->items[i];
        }
    }
    return nullptr;
}

static void
summa_scheme_macro_env_push(SummaSchemeMacroEnv* env, const SummaSchemeSymbolName name, SummaSchemeMacroVal val) {
    for (size_t i = 0; i < env->len; i++) {
        if (env->items[i].name == name) {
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
    env->items[env->len++] = (SummaSchemeMacroBinding){.name = name, .val = val};
}

static bool summa_scheme_macro_is_literal(const SummaSchemeSymbolList literals, const SummaSchemeSymbolName sym) {
    for (size_t i = 0; literals && i < literals->length; i++) {
        if (literals->value[i].value == sym) {
            return true;
        }
    }
    return false;
}

static bool summa_scheme_macro_is_patvar(const SummaSchemeSymbolList literals, const SummaSchemeSymbolName sym) {
    return sym != SUMMA_SCHEME_SYMBOL_ELLIPSIS && sym != SUMMA_SCHEME_SYMBOL_UNDERSCORE &&
           !summa_scheme_macro_is_literal(literals, sym);
}

static void summa_scheme_macro_symset_add(SummaSchemeMacroSymSet* set, const SummaSchemeSymbolName sym) {
    for (size_t i = 0; i < set->len; i++) {
        if (set->items[i] == sym) {
            return;
        }
    }
    if (set->len == set->cap) {
        set->cap   = set->cap ? set->cap * 2 : 8;
        set->items = realloc(set->items, set->cap * sizeof(SummaSchemeSymbolName));
        assert(set->items);
    }
    set->items[set->len++] = sym;
}

static void summa_scheme_macro_collect_patvars(const SummaSchemeValue*     pat,
                                               const SummaSchemeSymbolList literals,
                                               SummaSchemeMacroSymSet*     out) {
    while (pat->type == SummaSchemePairType && pat->value.pair) {
        summa_scheme_macro_collect_patvars(&pat->value.pair->car, literals, out);
        pat = &pat->value.pair->cdr;
    }
    if (pat->type == SummaSchemeSymbolType) {
        const SummaSchemeSymbolName sym = pat->value.symbol.value;
        if (summa_scheme_macro_is_patvar(literals, sym)) {
            summa_scheme_macro_symset_add(out, sym);
        }
    }
}

static size_t summa_scheme_macro_var_depth_in_pat(const SummaSchemeValue*     pat,
                                                  const SummaSchemeSymbolName target,
                                                  const SummaSchemeSymbolList literals) {
    if (pat->type == SummaSchemeSymbolType) {
        return 0u;
    }
    if (pat->type == SummaSchemePairType && pat->value.pair) {
        SummaSchemeFormView     view = {};
        const SummaSchemeValue* tail = nullptr;
        const SummaSchemeError  verr = summa_scheme_flatten_list_view(
            pat, &view, &tail, "syntax-rules - circular pattern", "syntax-rules - invalid pattern");
        if (verr.had) {
            return 0u;
        }
        for (size_t i = 0; i < view.length; i++) {
            const bool is_el            = (i + 1 < view.length) && (view.ptrs[i + 1]->type == SummaSchemeSymbolType) &&
                                          (view.ptrs[i + 1]->value.symbol.value == SUMMA_SCHEME_SYMBOL_ELLIPSIS);
            SummaSchemeMacroSymSet vars = {};
            summa_scheme_macro_collect_patvars(view.ptrs[i], literals, &vars);
            bool found = false;
            for (size_t v = 0; v < vars.len; v++) {
                if (vars.items[v] == target) {
                    found = true;
                    break;
                }
            }
            free(vars.items);
            if (found) {
                const SummaSchemeValue* elem = view.ptrs[i];
                summa_scheme_form_view_dispose(&view);
                return summa_scheme_macro_var_depth_in_pat(elem, target, literals) + (is_el ? 1u : 0u);
            }
            if (is_el) {
                i++;
            }
        }
        summa_scheme_form_view_dispose(&view);
        return summa_scheme_macro_var_depth_in_pat(tail, target, literals);
    }
    return 0u;
}

static bool summa_scheme_macro_match_node(const SummaSchemeValue*     pat,
                                          const SummaSchemeValue*     input,
                                          const SummaSchemeSymbolList literals,
                                          SummaSchemeMacroEnv*        env,
                                          bool                        is_top);

static bool summa_scheme_macro_match_sequence(const SummaSchemeFormView*  p_view,
                                              const SummaSchemeValue*     p_tail,
                                              const SummaSchemeFormView*  f_view,
                                              const SummaSchemeValue*     f_tail,
                                              const SummaSchemeValue*     raw_input,
                                              const SummaSchemeSymbolList literals,
                                              SummaSchemeMacroEnv*        env,
                                              bool                        is_top) {
    const size_t p_len = p_view->length;
    const size_t f_len = f_view->length;
    const size_t start = is_top ? 1u : 0u;
    if (f_len < start || p_len < start) {
        return false;
    }

    size_t ellipsis_pos = SIZE_MAX;
    for (size_t i = start; i + 1 < p_len; i++) {
        if (p_view->ptrs[i + 1]->type == SummaSchemeSymbolType &&
            p_view->ptrs[i + 1]->value.symbol.value == SUMMA_SCHEME_SYMBOL_ELLIPSIS) {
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
                if (!summa_scheme_macro_match_node(p_view->ptrs[i], f_view->ptrs[i], literals, env, false)) {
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
            if (!summa_scheme_macro_match_node(p_view->ptrs[i], &cur->value.pair->car, literals, env, false)) {
                return false;
            }
            cur = &cur->value.pair->cdr;
        }
        return summa_scheme_macro_match_node(p_tail, cur, literals, env, false);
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
        if (!summa_scheme_macro_match_node(p_view->ptrs[start + i], f_view->ptrs[start + i], literals, env, false)) {
            return false;
        }
    }

    const SummaSchemeValue* subpat  = p_view->ptrs[ellipsis_pos];
    SummaSchemeMacroSymSet  subvars = {};
    summa_scheme_macro_collect_patvars(subpat, literals, &subvars);

    SummaSchemeMacroEnv* sub_envs = rep_count ? calloc(rep_count, sizeof(SummaSchemeMacroEnv)) : nullptr;
    for (size_t r = 0; r < rep_count; r++) {
        if (!summa_scheme_macro_match_node(subpat, f_view->ptrs[start + pre_len + r], literals, &sub_envs[r], false)) {
            for (size_t j = 0; j < rep_count; j++) {
                summa_scheme_macro_env_free(&sub_envs[j]);
            }
            free(sub_envs);
            free(subvars.items);
            return false;
        }
    }

    for (size_t v = 0; v < subvars.len; v++) {
        const SummaSchemeSymbolName vname = subvars.items[v];
        if (rep_count == 0) {
            const size_t sub_d = summa_scheme_macro_var_depth_in_pat(subpat, vname, literals);
            summa_scheme_macro_env_push(
                env, vname, (SummaSchemeMacroVal){.leaf = nullptr, .items = nullptr, .count = 0, .depth = sub_d + 1u});
        } else {
            SummaSchemeMacroVal* slices = calloc(rep_count, sizeof(SummaSchemeMacroVal));
            assert(slices);
            size_t sub_d = 0;
            for (size_t r = 0; r < rep_count; r++) {
                for (size_t k = 0; k < sub_envs[r].len; k++) {
                    if (sub_envs[r].items[k].name == vname) {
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
                (SummaSchemeMacroVal){.leaf = nullptr, .items = slices, .count = rep_count, .depth = sub_d + 1u});
        }
    }
    for (size_t j = 0; j < rep_count; j++) {
        summa_scheme_macro_env_free(&sub_envs[j]);
    }
    free(sub_envs);
    free(subvars.items);

    for (size_t s = 0; s < suf_len; s++) {
        if (!summa_scheme_macro_match_node(p_view->ptrs[ellipsis_pos + 2u + s],
                                           f_view->ptrs[start + pre_len + rep_count + s],
                                           literals,
                                           env,
                                           false)) {
            return false;
        }
    }
    if (p_tail->type != SummaSchemeNullType) {
        return summa_scheme_macro_match_node(p_tail, f_tail, literals, env, false);
    }
    return true;
}

static bool summa_scheme_macro_match_node(const SummaSchemeValue*     pat,
                                          const SummaSchemeValue*     input,
                                          const SummaSchemeSymbolList literals,
                                          SummaSchemeMacroEnv*        env,
                                          bool                        is_top) {
    if (pat->type == SummaSchemeSymbolType) {
        const SummaSchemeSymbolName sym = pat->value.symbol.value;
        if (sym == SUMMA_SCHEME_SYMBOL_UNDERSCORE) {
            return true;
        }
        if (sym == SUMMA_SCHEME_SYMBOL_ELLIPSIS) {
            return false;
        }
        if (summa_scheme_macro_is_literal(literals, sym)) {
            return input->type == SummaSchemeSymbolType && input->value.symbol.value == sym;
        }
        summa_scheme_macro_env_push(
            env, sym, (SummaSchemeMacroVal){.leaf = input, .items = nullptr, .count = 0, .depth = 0});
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
            summa_scheme_macro_match_sequence(&p_view, p_tail, &f_view, f_tail, input, literals, env, is_top);
        summa_scheme_form_view_dispose(&f_view);
        summa_scheme_form_view_dispose(&p_view);
        return ok;
    }

    return summa_scheme_value_equals(pat, input);
}

static SummaSchemeError summa_scheme_macro_ellipsis_count(const SummaSchemeValue*    tmpl,
                                                          const SummaSchemeMacroEnv* env,
                                                          const size_t*              idx_stack,
                                                          size_t                     idx_depth,
                                                          bool*                      found_driving,
                                                          size_t*                    out_count) {
    while (tmpl->type == SummaSchemePairType && tmpl->value.pair) {
        const SummaSchemeError err = summa_scheme_macro_ellipsis_count(
            &tmpl->value.pair->car, env, idx_stack, idx_depth, found_driving, out_count);
        if (err.had) {
            return err;
        }
        tmpl = &tmpl->value.pair->cdr;
    }
    if (tmpl->type == SummaSchemeSymbolType) {
        const SummaSchemeSymbolName sym = tmpl->value.symbol.value;
        if (sym == SUMMA_SCHEME_SYMBOL_ELLIPSIS) {
            return summa_success();
        }
        const SummaSchemeMacroBinding* b = summa_scheme_macro_env_find(env, sym);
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

static SummaSchemeSymbolName summa_scheme_macro_hyg_lookup(const SummaSchemeMacroHygMap* hyg,
                                                           const SummaSchemeSymbolName   sym) {
    for (size_t i = hyg->len; i > 0; i--) {
        if (hyg->items[i - 1].orig == sym) {
            return hyg->items[i - 1].renamed;
        }
    }
    return sym;
}

static void summa_scheme_macro_hyg_push(SummaSchemeMacroHygMap*     hyg,
                                        const SummaSchemeSymbolName orig,
                                        const SummaSchemeSymbolName renamed) {
    if (hyg->len == hyg->cap) {
        hyg->cap   = hyg->cap ? hyg->cap * 2 : 16;
        hyg->items = realloc(hyg->items, hyg->cap * sizeof(SummaSchemeMacroHygEntry));
        assert(hyg->items);
    }
    hyg->items[hyg->len++] = (SummaSchemeMacroHygEntry){.orig = orig, .renamed = renamed};
}

static SummaSchemeSymbolName summa_scheme_macro_gensym(const SummaSchemeSymbolName orig) {
    char buf[128];
    SUMMA_SCHEME_GENSYM_COUNTER++;
    snprintf(buf, sizeof(buf), "__summa_hyg_%" PRIu64 "_%.90s", SUMMA_SCHEME_GENSYM_COUNTER, orig->value);
    return summa_scheme_symbol_intern(buf);
}

static bool summa_scheme_macro_is_tmpl_lit(const SummaSchemeValue*    node,
                                           const SummaSchemeMacroEnv* env,
                                           SummaSchemeSymbolName*     out_sym) {
    if (node->type != SummaSchemeSymbolType) {
        return false;
    }
    const SummaSchemeSymbolName sym = node->value.symbol.value;
    if (sym == SUMMA_SCHEME_SYMBOL_ELLIPSIS || summa_scheme_macro_env_find(env, sym) != nullptr) {
        return false;
    }
    if (out_sym) {
        *out_sym = sym;
    }
    return true;
}

static SummaSchemeError summa_scheme_macro_expand_tmpl(const SummaSchemeValue*    tmpl,
                                                       const SummaSchemeMacroEnv* env,
                                                       size_t*                    idx_stack,
                                                       size_t                     idx_depth,
                                                       SummaSchemeMacroHygMap*    hyg,
                                                       bool                       in_quote,
                                                       bool                       in_local,
                                                       SummaSchemeValue*          out);

static SummaSchemeError summa_scheme_macro_collect_internal_defines(const SummaSchemeFormView* seq,
                                                                    size_t                     start,
                                                                    const SummaSchemeMacroEnv* env,
                                                                    SummaSchemeMacroHygMap*    hyg) {
    for (size_t i = start; i < seq->length; i++) {
        if (seq->ptrs[i]->type != SummaSchemePairType || !seq->ptrs[i]->value.pair) {
            continue;
        }
        SummaSchemeFormView     stmt = {};
        const SummaSchemeValue* tail = nullptr;
        if (summa_scheme_flatten_list_view(seq->ptrs[i], &stmt, &tail, "define - circular", "define - invalid").had) {
            continue;
        }
        SummaSchemeSymbolName head_sym = nullptr;
        if (stmt.length >= 3 && summa_scheme_macro_is_tmpl_lit(stmt.ptrs[0], env, &head_sym) &&
            head_sym == SUMMA_SCHEME_SYMBOL_DEFINE_KW) {
            SummaSchemeSymbolName binder = nullptr;
            if (summa_scheme_macro_is_tmpl_lit(stmt.ptrs[1], env, &binder)) {
                summa_scheme_macro_hyg_push(hyg, binder, summa_scheme_macro_gensym(binder));
            } else if (stmt.ptrs[1]->type == SummaSchemePairType && stmt.ptrs[1]->value.pair &&
                       summa_scheme_macro_is_tmpl_lit(&stmt.ptrs[1]->value.pair->car, env, &binder)) {
                summa_scheme_macro_hyg_push(hyg, binder, summa_scheme_macro_gensym(binder));
            }
        }
        summa_scheme_form_view_dispose(&stmt);
    }
    return summa_success();
}

static SummaSchemeError summa_scheme_macro_expand_seq(const SummaSchemeFormView* seq,
                                                      size_t                     start,
                                                      const SummaSchemeMacroEnv* env,
                                                      size_t*                    idx_stack,
                                                      size_t                     idx_depth,
                                                      SummaSchemeMacroHygMap*    hyg,
                                                      bool                       in_quote,
                                                      bool                       in_local,
                                                      const SummaList            dest) {
    for (size_t i = start; i < seq->length; i++) {
        const bool is_el = (i + 1 < seq->length) && (seq->ptrs[i + 1]->type == SummaSchemeSymbolType) &&
                           (seq->ptrs[i + 1]->value.symbol.value == SUMMA_SCHEME_SYMBOL_ELLIPSIS) &&
                           !summa_scheme_macro_env_find(env, SUMMA_SCHEME_SYMBOL_ELLIPSIS);
        if (is_el) {
            bool             found = false;
            size_t           count = 0;
            SummaSchemeError err =
                summa_scheme_macro_ellipsis_count(seq->ptrs[i], env, idx_stack, idx_depth, &found, &count);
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
                idx_stack[idx_depth]  = k;
                SummaSchemeValue item = {};
                err                   = summa_scheme_macro_expand_tmpl(
                    seq->ptrs[i], env, idx_stack, idx_depth + 1u, hyg, in_quote, in_local, &item);
                if (err.had) {
                    return err;
                }
                summa_list_push(dest, &item);
            }
            i++;
        } else {
            SummaSchemeValue       item = {};
            const SummaSchemeError err  = summa_scheme_macro_expand_tmpl(
                seq->ptrs[i], env, idx_stack, idx_depth, hyg, in_quote, in_local, &item);
            if (err.had) {
                return err;
            }
            summa_list_push(dest, &item);
        }
    }
    return summa_success();
}

static void summa_scheme_macro_hyg_push_formals(const SummaSchemeValue*    formals,
                                                const SummaSchemeMacroEnv* env,
                                                SummaSchemeMacroHygMap*    hyg) {
    const SummaSchemeValue* cur = formals;
    while (cur->type == SummaSchemePairType && cur->value.pair) {
        SummaSchemeSymbolName psym = nullptr;
        if (summa_scheme_macro_is_tmpl_lit(&cur->value.pair->car, env, &psym)) {
            summa_scheme_macro_hyg_push(hyg, psym, summa_scheme_macro_gensym(psym));
        }
        cur = &cur->value.pair->cdr;
    }
    SummaSchemeSymbolName rsym = nullptr;
    if (summa_scheme_macro_is_tmpl_lit(cur, env, &rsym)) {
        summa_scheme_macro_hyg_push(hyg, rsym, summa_scheme_macro_gensym(rsym));
    }
}

static SummaSchemeError summa_scheme_macro_expand_tmpl(const SummaSchemeValue*    tmpl,
                                                       const SummaSchemeMacroEnv* env,
                                                       size_t*                    idx_stack,
                                                       size_t                     idx_depth,
                                                       SummaSchemeMacroHygMap*    hyg,
                                                       bool                       in_quote,
                                                       bool                       in_local,
                                                       SummaSchemeValue*          out) {
    if (tmpl->type == SummaSchemeSymbolType) {
        const SummaSchemeSymbolName    sym = tmpl->value.symbol.value;
        const SummaSchemeMacroBinding* b   = summa_scheme_macro_env_find(env, sym);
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
        const SummaSchemeSymbolName resolved = in_quote ? sym : summa_scheme_macro_hyg_lookup(hyg, sym);
        *out                                 = summa_make_scheme_symbol_name(resolved);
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

        SummaList_t items = {};
        summa_list_init_with_capacity(&items, list.length);

        SummaSchemeSymbolName head     = nullptr;
        const bool            lit_head = !in_quote && summa_scheme_macro_is_tmpl_lit(list.ptrs[0], env, &head);

        if (lit_head && head == SUMMA_SCHEME_SYMBOL_QUOTE && tail->type == SummaSchemeNullType) {
            SummaSchemeValue qhead = summa_make_scheme_symbol_name(head);
            summa_list_push(&items, &qhead);
            err = summa_scheme_macro_expand_seq(&list, 1u, env, idx_stack, idx_depth, hyg, true, false, &items);
        } else if (lit_head && head == SUMMA_SCHEME_SYMBOL_LAMBDA_KW && tail->type == SummaSchemeNullType &&
                   list.length >= 3 &&
                   (list.ptrs[1]->type == SummaSchemePairType || list.ptrs[1]->type == SummaSchemeNullType ||
                    list.ptrs[1]->type == SummaSchemeSymbolType)) {
            const size_t saved_hyg = hyg->len;
            summa_scheme_macro_hyg_push_formals(list.ptrs[1], env, hyg);
            SummaSchemeValue lhead = summa_make_scheme_symbol_name(head);
            summa_list_push(&items, &lhead);
            SummaSchemeValue exp_params = {};
            err                         = summa_scheme_macro_expand_tmpl(
                list.ptrs[1], env, idx_stack, idx_depth, hyg, false, false, &exp_params);
            if (!err.had) {
                summa_list_push(&items, &exp_params);
                summa_scheme_macro_collect_internal_defines(&list, 2u, env, hyg);
                err = summa_scheme_macro_expand_seq(&list, 2u, env, idx_stack, idx_depth, hyg, false, true, &items);
            }
            hyg->len = saved_hyg;
        } else if (lit_head &&
                   (head == SUMMA_SCHEME_SYMBOL_LET || head == SUMMA_SCHEME_SYMBOL_LET_STAR ||
                    head == SUMMA_SCHEME_SYMBOL_LETREC) &&
                   tail->type == SummaSchemeNullType && list.length >= 3 &&
                   (list.ptrs[1]->type == SummaSchemePairType || list.ptrs[1]->type == SummaSchemeNullType)) {
            const size_t saved_hyg = hyg->len;
            const bool   is_let    = (head == SUMMA_SCHEME_SYMBOL_LET);
            const bool   is_star   = (head == SUMMA_SCHEME_SYMBOL_LET_STAR);

            SummaSchemeValue lhead = summa_make_scheme_symbol_name(head);
            summa_list_push(&items, &lhead);

            SummaSchemeFormView     binds = {};
            const SummaSchemeValue* btail = nullptr;
            err                           = summa_scheme_flatten_list_view(
                list.ptrs[1], &binds, &btail, "syntax-rules - circular let bindings", "syntax-rules - invalid let");
            if (!err.had && btail->type != SummaSchemeNullType) {
                err = summa_make_error("syntax-rules - improper let bindings");
            }

            if (!err.had) {
                SummaList_t exp_binds = {};
                summa_list_init_with_capacity(&exp_binds, binds.length);

                if (is_let || head == SUMMA_SCHEME_SYMBOL_LETREC) {
                    const size_t pre_init_hyg = hyg->len;
                    for (size_t i = 0; i < binds.length; i++) {
                        if (binds.ptrs[i]->type == SummaSchemePairType && binds.ptrs[i]->value.pair) {
                            SummaSchemeSymbolName bsym = nullptr;
                            if (summa_scheme_macro_is_tmpl_lit(&binds.ptrs[i]->value.pair->car, env, &bsym)) {
                                summa_scheme_macro_hyg_push(hyg, bsym, summa_scheme_macro_gensym(bsym));
                            }
                        }
                    }
                    const size_t full_bind_hyg = hyg->len;
                    for (size_t i = 0; i < binds.length && !err.had; i++) {
                        const bool is_el = (i + 1 < binds.length) &&
                                           (binds.ptrs[i + 1]->type == SummaSchemeSymbolType) &&
                                           (binds.ptrs[i + 1]->value.symbol.value == SUMMA_SCHEME_SYMBOL_ELLIPSIS) &&
                                           !summa_scheme_macro_env_find(env, SUMMA_SCHEME_SYMBOL_ELLIPSIS);
                        if (is_el) {
                            bool   found = false;
                            size_t count = 0;
                            err          = summa_scheme_macro_ellipsis_count(
                                binds.ptrs[i], env, idx_stack, idx_depth, &found, &count);
                            if (!err.had && !found) {
                                err = summa_make_error("syntax-rules - too many ellipses in template");
                            }
                            for (size_t k = 0; k < count && !err.had; k++) {
                                idx_stack[idx_depth]  = k;
                                SummaSchemeValue pair = {};
                                hyg->len              = is_let ? pre_init_hyg : full_bind_hyg;
                                err                   = summa_scheme_macro_expand_tmpl(
                                    binds.ptrs[i], env, idx_stack, idx_depth + 1u, hyg, false, false, &pair);
                                hyg->len = full_bind_hyg;
                                if (!err.had) {
                                    summa_list_push(&exp_binds, &pair);
                                }
                            }
                            i++;
                        } else {
                            SummaSchemeFormView     bpair     = {};
                            const SummaSchemeValue* pair_tail = nullptr;
                            const bool              is_two =
                                (binds.ptrs[i]->type == SummaSchemePairType &&
                                 !summa_scheme_flatten_list_view(binds.ptrs[i], &bpair, &pair_tail, "", "").had &&
                                 pair_tail->type == SummaSchemeNullType && bpair.length == 2);
                            if (is_two) {
                                SummaSchemeValue b_name = {};
                                SummaSchemeValue b_init = {};
                                err                     = summa_scheme_macro_expand_tmpl(
                                    bpair.ptrs[0], env, idx_stack, idx_depth, hyg, false, false, &b_name);
                                if (!err.had) {
                                    hyg->len = is_let ? pre_init_hyg : full_bind_hyg;
                                    err      = summa_scheme_macro_expand_tmpl(
                                        bpair.ptrs[1], env, idx_stack, idx_depth, hyg, false, false, &b_init);
                                    hyg->len = full_bind_hyg;
                                }
                                if (!err.had) {
                                    SummaSchemeValue pv = summa_scheme_pair_make(
                                        b_name, summa_scheme_pair_make(b_init, summa_make_scheme_null()));
                                    summa_list_push(&exp_binds, &pv);
                                } else {
                                    summa_scheme_value_free(&b_name);
                                    summa_scheme_value_free(&b_init);
                                }
                            } else {
                                SummaSchemeValue item = {};
                                hyg->len              = is_let ? pre_init_hyg : full_bind_hyg;
                                err                   = summa_scheme_macro_expand_tmpl(
                                    binds.ptrs[i], env, idx_stack, idx_depth, hyg, false, false, &item);
                                hyg->len = full_bind_hyg;
                                if (!err.had) {
                                    summa_list_push(&exp_binds, &item);
                                }
                            }
                            summa_scheme_form_view_dispose(&bpair);
                        }
                    }
                    hyg->len = full_bind_hyg;
                } else if (is_star) {
                    for (size_t i = 0; i < binds.length && !err.had; i++) {
                        SummaSchemeFormView     bpair     = {};
                        const SummaSchemeValue* pair_tail = nullptr;
                        const bool              is_two =
                            (binds.ptrs[i]->type == SummaSchemePairType &&
                             !summa_scheme_flatten_list_view(binds.ptrs[i], &bpair, &pair_tail, "", "").had &&
                             pair_tail->type == SummaSchemeNullType && bpair.length == 2);
                        if (is_two) {
                            SummaSchemeValue b_init = {};
                            err                     = summa_scheme_macro_expand_tmpl(
                                bpair.ptrs[1], env, idx_stack, idx_depth, hyg, false, false, &b_init);
                            SummaSchemeSymbolName bsym = nullptr;
                            if (!err.had && summa_scheme_macro_is_tmpl_lit(bpair.ptrs[0], env, &bsym)) {
                                summa_scheme_macro_hyg_push(hyg, bsym, summa_scheme_macro_gensym(bsym));
                            }
                            SummaSchemeValue b_name = {};
                            if (!err.had) {
                                err = summa_scheme_macro_expand_tmpl(
                                    bpair.ptrs[0], env, idx_stack, idx_depth, hyg, false, false, &b_name);
                            }
                            if (!err.had) {
                                SummaSchemeValue pv = summa_scheme_pair_make(
                                    b_name, summa_scheme_pair_make(b_init, summa_make_scheme_null()));
                                summa_list_push(&exp_binds, &pv);
                            } else {
                                summa_scheme_value_free(&b_name);
                                summa_scheme_value_free(&b_init);
                            }
                        } else {
                            SummaSchemeValue item = {};
                            err                   = summa_scheme_macro_expand_tmpl(
                                binds.ptrs[i], env, idx_stack, idx_depth, hyg, false, false, &item);
                            if (!err.had) {
                                summa_list_push(&exp_binds, &item);
                            }
                        }
                        summa_scheme_form_view_dispose(&bpair);
                    }
                }

                if (!err.had) {
                    SummaSchemeValue binds_val = summa_scheme_list_from_array(exp_binds.value, exp_binds.length);
                    summa_list_push(&items, &binds_val);
                } else {
                    for (size_t i = 0; i < exp_binds.length; i++) {
                        summa_scheme_value_free(&exp_binds.value[i]);
                    }
                }
                summa_list_dispose(&exp_binds);
            }
            summa_scheme_form_view_dispose(&binds);

            if (!err.had) {
                summa_scheme_macro_collect_internal_defines(&list, 2u, env, hyg);
                err = summa_scheme_macro_expand_seq(&list, 2u, env, idx_stack, idx_depth, hyg, false, true, &items);
            }
            hyg->len = saved_hyg;
        } else if (lit_head && head == SUMMA_SCHEME_SYMBOL_DEFINE_KW && tail->type == SummaSchemeNullType &&
                   in_local && list.length >= 3 && list.ptrs[1]->type == SummaSchemePairType &&
                   list.ptrs[1]->value.pair) {
            const size_t saved_hyg = hyg->len;
            summa_scheme_macro_hyg_push_formals(&list.ptrs[1]->value.pair->cdr, env, hyg);
            SummaSchemeValue dhead = summa_make_scheme_symbol_name(head);
            summa_list_push(&items, &dhead);
            SummaSchemeValue exp_sig = {};
            err = summa_scheme_macro_expand_tmpl(list.ptrs[1], env, idx_stack, idx_depth, hyg, false, false, &exp_sig);
            if (!err.had) {
                summa_list_push(&items, &exp_sig);
                summa_scheme_macro_collect_internal_defines(&list, 2u, env, hyg);
                err = summa_scheme_macro_expand_seq(&list, 2u, env, idx_stack, idx_depth, hyg, false, true, &items);
            }
            hyg->len = saved_hyg;
        } else {
            err = summa_scheme_macro_expand_seq(&list, 0u, env, idx_stack, idx_depth, hyg, in_quote, in_local, &items);
        }

        SummaSchemeValue exp_tail = summa_make_scheme_null();
        if (!err.had && tail->type != SummaSchemeNullType) {
            err = summa_scheme_macro_expand_tmpl(tail, env, idx_stack, idx_depth, hyg, in_quote, in_local, &exp_tail);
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

    return summa_scheme_value_copy(out, tmpl);
}

static SummaSchemeError summa_scheme_macro_expand(const SummaSchemeSyntax    syntax,
                                                  const SummaSchemeFormView* form,
                                                  const SummaSchemeValue*    raw_form,
                                                  SummaSchemeValue*          out) {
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
            &p_view, p_tail, form, &null_tail, raw_form, syntax.literals, &env, true);
        summa_scheme_form_view_dispose(&p_view);

        if (matched) {
            size_t                 idx_stack[SUMMA_SCHEME_READ_MAX_DEPTH] = {0};
            SummaSchemeMacroHygMap hyg                                    = {};
            const SummaSchemeError err                                    = summa_scheme_macro_expand_tmpl(
                &syntax.templates->value[i], &env, idx_stack, 0u, &hyg, false, false, out);
            free(hyg.items);
            summa_scheme_macro_env_free(&env);
            return err;
        }
        summa_scheme_macro_env_free(&env);
    }
    snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%.900s - no matching syntax-rules clause", syntax.name->value);
    return summa_make_error(ERROR_MESSAGE);
}

static SummaSchemeError summa_scheme_special_define_syntax(const SummaSchemeEnvironment      env,
                                                           const SummaSchemeFormView*        form,
                                                           SummaSchemeValue*                 out,
                                                           [[maybe_unused]] SummaSchemeStep* step) {
    if (form->length != 3 || form->ptrs[1]->type != SummaSchemeSymbolType) {
        return summa_make_error("define-syntax - expects (define-syntax name (syntax-rules (literals ...) rule ...))");
    }

    SummaSchemeFormView    sr = {};
    const SummaSchemeError ser =
        summa_scheme_flatten_list_view(form->ptrs[2],
                                       &sr,
                                       nullptr,
                                       "define-syntax - circular transformer",
                                       "define-syntax - transformer must be (syntax-rules ...)");
    if (ser.had) {
        return ser;
    }
    if (sr.length < 3 || sr.ptrs[0]->type != SummaSchemeSymbolType ||
        sr.ptrs[0]->value.symbol.value != SUMMA_SCHEME_SYMBOL_SYNTAX_RULES) {
        summa_scheme_form_view_dispose(&sr);
        return summa_make_error("define-syntax - expects (syntax-rules (literals ...) (pattern template) ...)");
    }

    SummaSchemeFormView    lit_view = {};
    const SummaSchemeError ler      = summa_scheme_flatten_list_view(
        sr.ptrs[1], &lit_view, nullptr, "syntax-rules - circular literals", "syntax-rules - literals must be a list");
    if (ler.had) {
        summa_scheme_form_view_dispose(&sr);
        return ler;
    }

    const SummaSchemeSymbolName macro_name = form->ptrs[1]->value.symbol.value;
    SummaSchemeSymbolList       literals   = summa_symbol_list_make_empty();
    for (size_t i = 0; i < lit_view.length; i++) {
        if (lit_view.ptrs[i]->type != SummaSchemeSymbolType) {
            summa_symbol_list_free(literals);
            summa_scheme_form_view_dispose(&lit_view);
            summa_scheme_form_view_dispose(&sr);
            return summa_make_error("syntax-rules - literals must be symbols");
        }
        SummaSchemeSymbol sym = lit_view.ptrs[i]->value.symbol;
        summa_symbol_list_push(literals, &sym);
    }
    summa_scheme_form_view_dispose(&lit_view);

    const size_t rule_count = sr.length - 2u;
    SummaList    patterns   = summa_scheme_list_make_with_capacity(rule_count);
    SummaList    templates  = summa_scheme_list_make_with_capacity(rule_count);
    for (size_t i = 2; i < sr.length; i++) {
        SummaSchemeFormView    rule = {};
        const SummaSchemeError rer =
            summa_scheme_flatten_list_view(sr.ptrs[i],
                                           &rule,
                                           nullptr,
                                           "syntax-rules - circular rule",
                                           "syntax-rules - each rule must be (pattern template)");
        if (rer.had || rule.length != 2) {
            summa_scheme_form_view_dispose(&rule);
            summa_symbol_list_free(literals);
            summa_scheme_list_release(patterns);
            summa_scheme_list_release(templates);
            summa_scheme_form_view_dispose(&sr);
            return summa_make_error("syntax-rules - each rule must be (pattern template)");
        }
        if (rule.ptrs[0]->type != SummaSchemePairType || !rule.ptrs[0]->value.pair) {
            summa_scheme_form_view_dispose(&rule);
            summa_symbol_list_free(literals);
            summa_scheme_list_release(patterns);
            summa_scheme_list_release(templates);
            summa_scheme_form_view_dispose(&sr);
            return summa_make_error("syntax-rules - rule pattern must be a non-empty list");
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

    SummaSchemeValue syn_val              = summa_make_scheme_syntax(macro_name, literals, patterns, templates);
    syn_val.value.syntax.payloads_counted = true;
    const SummaSchemeError err = summa_scheme_environment_set(env, summa_scheme_binding_make(macro_name, syn_val));
    *out                       = summa_scheme_unspecified();
    return err;
}

#pragma endregion Macros(define - syntax / syntax - rules)

typedef struct {
    const char*              name;
    SummaSchemeSpecialFormFn fn;
} SummaSchemeSpecialForm;

/* The six above the line are irreducible. The rest are conveniences a macro
 * expander could rewrite into them, and are cases here only because there is
 * no define-syntax yet. */
static const SummaSchemeSpecialForm SUMMA_SCHEME_SPECIAL_FORMS[] = {
    {"quote", summa_scheme_special_quote},
    {"if", summa_scheme_special_if},
    {"define", summa_scheme_special_define},
    {"lambda", summa_scheme_special_lambda},
    {"set!", summa_scheme_special_set},
    {"begin", summa_scheme_special_begin},

    {"let", summa_scheme_special_let},
    {"let*", summa_scheme_special_let_star},
    {"letrec", summa_scheme_special_letrec},
    {"cond", summa_scheme_special_cond},
    {"and", summa_scheme_special_and},
    {"or", summa_scheme_special_or},
    {"when", summa_scheme_special_when},
    {"unless", summa_scheme_special_unless},
    {"define-syntax", summa_scheme_special_define_syntax},
};

#define SUMMA_SCHEME_SPECIAL_FORM_COUNT (sizeof(SUMMA_SCHEME_SPECIAL_FORMS) / sizeof(SUMMA_SCHEME_SPECIAL_FORMS[0]))

static SummaSchemeSymbolName SUMMA_SCHEME_SPECIAL_FORM_SYMBOLS[SUMMA_SCHEME_SPECIAL_FORM_COUNT];

/* Runs once, on the first intern of anything. Every name below is a name the
 * evaluator compares an incoming symbol against, and the comparison is only a
 * pointer compare if both sides came out of the same table -- so they are
 * interned here rather than at each use, where a literal would have to be
 * hashed again on every combination evaluated.
 *
 * The flag is set before the interning rather than after it, because
 * summa_scheme_symbol_intern calls this and the calls below call it back. */
static bool SUMMA_SCHEME_SYMBOLS_READY = false;

static void summa_scheme_symbols_ensure(void) {
    if (SUMMA_SCHEME_SYMBOLS_READY) {
        return;
    }
    SUMMA_SCHEME_SYMBOLS_READY = true;

    for (size_t i = 0; i < SUMMA_SCHEME_SPECIAL_FORM_COUNT; i++) {
        SUMMA_SCHEME_SPECIAL_FORM_SYMBOLS[i] = summa_scheme_symbol_intern(SUMMA_SCHEME_SPECIAL_FORMS[i].name);
    }
    for (size_t i = 0; i < SUMMA_SCHEME_BUILTIN_COUNT; i++) {
        SUMMA_SCHEME_BUILTIN_SYMBOLS[i] = summa_scheme_symbol_intern(SUMMA_SCHEME_BUILTINS[i].name);
    }
    SUMMA_SCHEME_SYMBOL_LAMBDA       = summa_scheme_symbol_intern("lambda");
    SUMMA_SCHEME_SYMBOL_ELSE         = summa_scheme_symbol_intern("else");
    SUMMA_SCHEME_SYMBOL_SYNTAX_RULES = summa_scheme_symbol_intern("syntax-rules");
    SUMMA_SCHEME_SYMBOL_ELLIPSIS     = summa_scheme_symbol_intern("...");
    SUMMA_SCHEME_SYMBOL_UNDERSCORE   = summa_scheme_symbol_intern("_");
    SUMMA_SCHEME_SYMBOL_QUOTE        = summa_scheme_symbol_intern("quote");
    SUMMA_SCHEME_SYMBOL_LET          = summa_scheme_symbol_intern("let");
    SUMMA_SCHEME_SYMBOL_LET_STAR     = summa_scheme_symbol_intern("let*");
    SUMMA_SCHEME_SYMBOL_LETREC       = summa_scheme_symbol_intern("letrec");
    SUMMA_SCHEME_SYMBOL_LAMBDA_KW    = summa_scheme_symbol_intern("lambda");
    SUMMA_SCHEME_SYMBOL_DEFINE_KW    = summa_scheme_symbol_intern("define");
}

/* Fourteen pointer compares, where this was fourteen strcmps on the head of
 * every combination the evaluator met. */
static SummaSchemeSpecialFormFn summa_scheme_special_form_lookup(SummaSchemeSymbolName name) {
    for (size_t i = 0; i < SUMMA_SCHEME_SPECIAL_FORM_COUNT; i++) {
        if (name == SUMMA_SCHEME_SPECIAL_FORM_SYMBOLS[i]) {
            return SUMMA_SCHEME_SPECIAL_FORMS[i].fn;
        }
    }
    return nullptr;
}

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
        summa_scheme_environment_set(frame, summa_scheme_binding_make(proc.bindings->value[i].value, argument));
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
        summa_scheme_environment_set(frame, summa_scheme_binding_make(proc.rest_param, rest_list));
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

/* Leaves `args` exactly as it found it, for a caller that still owns them --
 * `summa_scheme_procedure_dispatch`, whose arguments belong to a host. */
static SummaSchemeError summa_scheme_procedure_frame(const SummaSchemeEnvironment env,
                                                     const SummaSchemeProcedure   proc,
                                                     const SummaList              args,
                                                     SummaSchemeEnvironment*      out) {
    return summa_scheme_procedure_frame_impl(env, proc, args, false, out);
}

/* Calls a procedure and runs it to a value -- the entry point for a host that
 * has the arguments already. The evaluator's own calls go through
 * `summa_scheme_apply`, which stops one step short of this so the trampoline
 * can take the body over. */
SummaSchemeError summa_scheme_procedure_dispatch(SummaSchemeEnvironment env,
                                                 SummaSchemeProcedure   proc,
                                                 const SummaList        args,
                                                 SummaSchemeValue*      out) {
    if (proc.native) {
        return proc.native(env, args, proc.native_userdata, out);
    }
    /* No body means the table owns the behavior. */
    if (!proc.body) {
        return summa_scheme_procedure_dispatch_global(env, proc, args, out);
    }

    SummaSchemeSymbolList  keep_bindings = nullptr;
    SummaList              keep_body     = nullptr;
    SummaSchemeEnvironment keep_closure  = nullptr;
    if (proc.body_counted) {
        keep_bindings = summa_scheme_symbol_list_retain(proc.bindings);
        keep_body     = summa_scheme_counted_body_retain(proc.body);
        keep_closure  = summa_scheme_environment_acquire(proc.closure);
    }

    SummaSchemeEnvironment frame = nullptr;
    SummaSchemeError       err   = summa_scheme_procedure_frame(env, proc, args, &frame);
    if (!err.had) {
        err = summa_scheme_evaluate_sequence(frame, proc.body, proc.body_counted, 0, out);
        summa_scheme_environment_release(frame);
    }

    summa_scheme_environment_release(keep_closure);
    if (keep_body) {
        summa_scheme_counted_body_release(keep_body);
    }
    if (keep_bindings) {
        summa_scheme_symbol_list_release(keep_bindings);
    }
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
    }
    summa_scheme_read_state_dispose(&rstate, false);
    *out = last;
    return summa_success();
}

#endif
