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
    SummaSchemeCharacterType,
    SummaSchemeFloatingType,
    SummaSchemeIntegerType,
    SummaSchemeNullType,
    SummaSchemePairType,
    SummaSchemeProcedureType,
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
    char value;
} SummaSchemeCharacter;

#define summa_make_scheme_character(val) \
    ((SummaSchemeValue){.type = SummaSchemeCharacterType, .value.character = {.value = (val)}})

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
    SummaSchemeBoolean   boolean;
    SummaSchemeCharacter character;
    SummaSchemeFloating  floating;
    SummaSchemeInteger   integer;
    SummaSchemePair      pair;
    SummaSchemeProcedure procedure;
    SummaSchemeString    string;
    SummaSchemeSymbol    symbol;
    SummaSchemeSyntax    syntax;
    SummaSchemeVector    vector;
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

static bool summa_scheme_read_is_delimiter(char c) {
    return c == '\0' || isspace((unsigned char)c) || c == '(' || c == ')' || c == '"' || c == ';' || c == '\'';
}

static size_t summa_scheme_read_skip_atmosphere(const char* input) {
    size_t i = 0;
    for (;;) {
        while (isspace((unsigned char)input[i])) {
            i++;
        }
        if (input[i] != ';') {
            return i;
        }
        while (input[i] && input[i] != '\n') {
            i++;
        }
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

static SummaSchemeError summa_scheme_read_atom(const char* input, const char** rest, SummaSchemeValue* out) {
    SummaSchemeError    err   = summa_success();
    char                c     = '\0';
    size_t              i     = 0;
    SummaSchemeReadMode mode  = SummaSchemeReadModeInitial;
    SummaString         token = summa_string_make_empty();
    for (c = input[0]; c; c = input[++i]) {
        const bool after_character_prefix = token->length == 2 && token->value[0] == '#' && token->value[1] == '\\';
        if (mode != SummaSchemeReadModeInitial && mode != SummaSchemeReadModeString && !after_character_prefix &&
            summa_scheme_read_is_delimiter(c)) {
            break;
        }

        switch (mode) {
        case SummaSchemeReadModeInitial: {
            switch (c) {
            case '+': {
                mode = SummaSchemeReadModePlus;
            } break;
            case '-': {
                mode = SummaSchemeReadModeMinus;
            } break;
            case '.': {
                mode = SummaSchemeReadModeFloating;
            } break;
            case '"': {
                mode = SummaSchemeReadModeString;
                goto skip_string_push;
            } break;
            default: {
                if (isdigit((unsigned char)c)) {
                    mode = SummaSchemeReadModeInteger;
                } else if (!iscntrl((unsigned char)c)) {
                    mode = SummaSchemeReadModeSymbol;
                } else {
                    err = summa_make_error("summa_scheme_read - SummaSchemeReadModeInitial character not yet handled");
                    goto cleanup;
                }
            }
            }
        } break;
        case SummaSchemeReadModePlus: {
            switch (c) {
            case '.': {
                mode = SummaSchemeReadModeFloating;
            } break;
            default: {
                if (isdigit((unsigned char)c)) {
                    mode = SummaSchemeReadModeInteger;
                    break;
                } else {
                    mode = SummaSchemeReadModeSymbol;
                    break;
                }
            }
            }
        } break;
        case SummaSchemeReadModeMinus: {
            switch (c) {
            case '.': {
                mode = SummaSchemeReadModeFloating;
            } break;
            default: {
                if (isdigit((unsigned char)c)) {
                    mode = SummaSchemeReadModeInteger;
                    break;
                } else {
                    mode = SummaSchemeReadModeSymbol;
                    break;
                }
            }
            }
        } break;
        case SummaSchemeReadModePeriod: {
            if (isdigit((unsigned char)c)) {
                mode = SummaSchemeReadModeFloating;
                break;
            }
            err = summa_make_error("summa_scheme_read - SummaSchemeReadModePeriod character not yet handled");
            goto cleanup;
        } break;
        case SummaSchemeReadModeInteger: {
            switch (c) {
            case '.': {
                mode = SummaSchemeReadModeFloating;
            } break;
            default: {
                if (isdigit((unsigned char)c)) {
                    break;
                }
                err = summa_make_error("summa_scheme_read - SummaSchemeReadModeInteger character not yet handled");
                goto cleanup;
            }
            }
        } break;
        case SummaSchemeReadModeFloating: {
            switch (c) {
            case '.': {
                mode = SummaSchemeReadModeSymbol;
            } break;
            default: {
                if (isdigit((unsigned char)c)) {
                    break;
                }
                err = summa_make_error("summa_scheme_read - SummaSchemeReadModeFloating character not yet handled");
                goto cleanup;
            }
            }
        } break;
        case SummaSchemeReadModeSymbol: {
            break;
        }
        case SummaSchemeReadModeString: {
            switch (c) {
            case '\\': {
                const char* escape_rest = nullptr;
                err                     = summa_scheme_read_escape(input + i, &escape_rest, &c);
                if (err.had) {
                    goto cleanup;
                }
                i = (size_t)(escape_rest - input) - 1;
            } break;
            case '"': {
                i++;
                goto token_done;
            } break;
            default:
                break;
            }
        } break;
        default: {
            err = summa_make_error("summa_scheme_read - unhandle read mode");
            goto cleanup;
        }
        }
        if (c) {
            summa_string_push(token, c);
        }
    skip_string_push:
    }
    switch (mode) {
    case SummaSchemeReadModeMinus:
    case SummaSchemeReadModePlus: {
        mode = SummaSchemeReadModeSymbol;
    } break;
    case SummaSchemeReadModeString: {
        err = summa_make_error("summa_scheme_read - string was not closed");
        goto cleanup;
    }
    default:
        break;
    }
token_done:
    switch (mode) {
    case SummaSchemeReadModeInteger: {
        int64_t value = atoll(token->value);
        *out          = summa_make_scheme_integer(value);
        goto cleanup;
    }
    case SummaSchemeReadModeFloating: {
        if (token->length == 1) {
            err = summa_make_error("summa_scheme_read - floating point number cannot be a sole decimal");
            goto cleanup;
        }
        double value = atof(token->value);
        *out         = summa_make_scheme_floating(value);
        goto cleanup;
    }
    case SummaSchemeReadModeString: {
        *out = summa_make_scheme_string(token->value);
        goto cleanup;
    }
    case SummaSchemeReadModeSymbol: {
        if (token->value[0] == '#') {
            if (token->length == 2) {
                if (strncmp(token->value, SUMMA_SCHEME_TRUE, 2) == 0) {
                    *out = summa_make_scheme_boolean(true);
                    goto cleanup;
                } else if (strncmp(token->value, SUMMA_SCHEME_FALSE, 2) == 0) {
                    *out = summa_make_scheme_boolean(false);
                    goto cleanup;
                }
            } else if (token->value[1] == '\\') {
                if (token->length == 3) {
                    *out = summa_make_scheme_character(token->value[2]);
                    goto cleanup;
                } else if (strcmp(token->value, "#\\space") == 0) {
                    *out = summa_make_scheme_character(' ');
                    goto cleanup;
                } else if (strcmp(token->value, "#\\newline") == 0) {
                    *out = summa_make_scheme_character('\n');
                    goto cleanup;
                } else if (strcmp(token->value, "#\\tab") == 0) {
                    *out = summa_make_scheme_character('\t');
                    goto cleanup;
                } else {
                    err = summa_make_error("summa_scheme_read - unknown character name");
                    goto cleanup;
                }
            } else {
                err = summa_make_error("summa_scheme_read - unknown # object");
                goto cleanup;
            }
        }
        *out = summa_make_scheme_symbol(token->value);
        goto cleanup;
    }
    default: {
        err = summa_make_error("summa_scheme_read - UNREACHABLE");
        goto cleanup;
    }
    }

cleanup:
    if (!err.had && rest) {
        *rest = input + i;
    }
    summa_string_free(token);
    return err;
}

static SummaSchemeError
summa_scheme_read_vector_sequence(const char* input, const char** rest, SummaList* out, size_t depth);
static SummaSchemeError
summa_scheme_read_list(const char* input, const char** rest, SummaSchemeValue* out, size_t depth);

static SummaSchemeError summa_scheme_read_datum(
    const char* input, const char** rest, SummaSchemeValue* out, SummaSchemeReadDatumKind* kind, size_t depth) {
    if (depth > SUMMA_SCHEME_READ_MAX_DEPTH) {
        return summa_make_error("summa_scheme_read - nesting is too deep");
    }

    const char* cursor = input + summa_scheme_read_skip_atmosphere(input);

    if (!*cursor) {
        *kind = SummaSchemeReadDatumEnd;
        if (rest) {
            *rest = cursor;
        }
        return summa_success();
    }
    if (*cursor == ')') {
        *kind = SummaSchemeReadDatumClose;
        if (rest) {
            *rest = cursor + 1;
        }
        return summa_success();
    }

    *kind = SummaSchemeReadDatumValue;
    switch (*cursor) {
    case '(': {
        SummaSchemeError err = summa_scheme_read_list(cursor + 1, &cursor, out, depth + 1);
        if (err.had) {
            return err;
        }
    } break;
    case '\'': {
        SummaSchemeValue         quoted      = {};
        SummaSchemeReadDatumKind quoted_kind = SummaSchemeReadDatumValue;
        SummaSchemeError         err = summa_scheme_read_datum(cursor + 1, &cursor, &quoted, &quoted_kind, depth + 1);
        if (err.had) {
            return err;
        }
        if (quoted_kind != SummaSchemeReadDatumValue) {
            return summa_make_error("summa_scheme_read - quote has nothing to quote");
        }
        SummaSchemeValue pair_vals[2] = {summa_make_scheme_symbol("quote"), quoted};
        *out                          = summa_scheme_list_from_array(pair_vals, 2);
    } break;
    default: {
        if (cursor[0] == '#' && cursor[1] == '(') {
            SummaList        items = nullptr;
            SummaSchemeError err   = summa_scheme_read_vector_sequence(cursor + 2, &cursor, &items, depth + 1);
            if (err.had) {
                return err;
            }
            *out = summa_make_scheme_vector(items);
            break;
        }
        SummaSchemeError err = summa_scheme_read_atom(cursor, &cursor, out);
        if (err.had) {
            return err;
        }
    } break;
    }

    if (rest) {
        *rest = cursor + summa_scheme_read_skip_atmosphere(cursor);
    }
    return summa_success();
}

static SummaSchemeError
summa_scheme_read_vector_sequence(const char* input, const char** rest, SummaList* out, size_t depth) {
    SummaSchemeError err    = summa_success();
    SummaList        items  = summa_scheme_list_make_empty();
    const char*      cursor = input;
    for (;;) {
        SummaSchemeValue         item = {};
        SummaSchemeReadDatumKind kind = SummaSchemeReadDatumValue;

        err = summa_scheme_read_datum(cursor, &cursor, &item, &kind, depth);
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
        summa_list_push(items, &item);
    }

    *out  = items;
    items = nullptr;
    if (rest) {
        *rest = cursor;
    }
cleanup:
    summa_scheme_list_release(items);
    return err;
}

static SummaSchemeError
summa_scheme_read_list(const char* input, const char** rest, SummaSchemeValue* out, size_t depth) {
    SummaSchemeError err = summa_success();
    SummaList_t      items;
    summa_list_init_with_capacity(&items, 0);
    SummaSchemeValue tail     = summa_make_scheme_null();
    bool             has_tail = false;
    const char*      cursor   = input;

    for (;;) {
        cursor += summa_scheme_read_skip_atmosphere(cursor);
        if (!*cursor) {
            err = summa_make_error("summa_scheme_read - input ended inside a list");
            goto cleanup;
        }
        if (*cursor == ')') {
            cursor++;
            break;
        }
        if (*cursor == '.' && summa_scheme_read_is_delimiter(cursor[1])) {
            if (items.length == 0) {
                err = summa_make_error("summa_scheme_read - unexpected '.' at start of list");
                goto cleanup;
            }
            cursor++;
            SummaSchemeReadDatumKind tkind = SummaSchemeReadDatumValue;
            err                            = summa_scheme_read_datum(cursor, &cursor, &tail, &tkind, depth);
            if (err.had) {
                goto cleanup;
            }
            if (tkind != SummaSchemeReadDatumValue) {
                err = summa_make_error("summa_scheme_read - expected datum after '.'");
                goto cleanup;
            }
            has_tail = true;
            cursor += summa_scheme_read_skip_atmosphere(cursor);
            if (*cursor != ')') {
                err = summa_make_error("summa_scheme_read - expected ')' after dotted pair tail");
                goto cleanup;
            }
            cursor++;
            break;
        }

        SummaSchemeValue         item = {};
        SummaSchemeReadDatumKind kind = SummaSchemeReadDatumValue;
        err                           = summa_scheme_read_datum(cursor, &cursor, &item, &kind, depth);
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

    SummaSchemeValue acc = has_tail ? tail : summa_make_scheme_null();
    tail                 = summa_make_scheme_null();
    for (size_t k = items.length; k > 0; k--) {
        acc = summa_scheme_pair_make(items.value[k - 1], acc);
    }
    items.length = 0; /* Moved into pairs. */
    *out         = acc;
    if (rest) {
        *rest = cursor;
    }

cleanup:
    summa_scheme_value_free(&tail);
    for (size_t k = 0; k < items.length; k++) {
        summa_scheme_value_free(&items.value[k]);
    }
    summa_list_dispose(&items);
    return err;
}

SummaSchemeError summa_scheme_read([[maybe_unused]] const SummaSchemeEnvironment env,
                                   const char*                                   input,
                                   const char**                                  rest,
                                   SummaSchemeValue*                             out) {
    const char*              cursor = nullptr;
    SummaSchemeValue         value  = {};
    SummaSchemeReadDatumKind kind   = SummaSchemeReadDatumValue;

    const SummaSchemeError err = summa_scheme_read_datum(input, &cursor, &value, &kind, 0);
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

bool summa_scheme_truthy(const SummaSchemeValue* value) {
    return !(value->type == SummaSchemeBooleanType && !value->value.boolean.value);
}

static void summa_scheme_describe(const SummaSchemeValue* value, char* buffer, size_t size) {
    switch (value->type) {
    case SummaSchemeBooleanType: {
        snprintf(buffer, size, "%s", value->value.boolean.value ? SUMMA_SCHEME_TRUE : SUMMA_SCHEME_FALSE);
    } break;
    case SummaSchemeCharacterType: {
        snprintf(buffer, size, "#\\%c", value->value.character.value);
    } break;
    case SummaSchemeFloatingType: {
        snprintf(buffer, size, "%f", value->value.floating.value);
    } break;
    case SummaSchemeIntegerType: {
        snprintf(buffer, size, "%" PRId64, value->value.integer.value);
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
    case SummaSchemeCharacterType:
    case SummaSchemeFloatingType:
    case SummaSchemeIntegerType:
    case SummaSchemeNullType:
    case SummaSchemeProcedureType:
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
    case SummaSchemeCharacterType: {
        const SummaSchemeCharacter val = value.value.character;
        if (!readable) {
            fprintf(out, "%c", val.value);
            break;
        }
        const char* name = nullptr;
        switch (val.value) {
        case ' ': {
            name = "space";
        } break;
        case '\n': {
            name = "newline";
        } break;
        case '\t': {
            name = "tab";
        } break;
        default:
            break;
        }
        if (name) {
            fprintf(out, "#\\%s", name);
        } else {
            fprintf(out, "#\\%c", val.value);
        }
    } break;
    case SummaSchemeFloatingType: {
        fprintf(out, "%f", value.value.floating.value);
    } break;
    case SummaSchemeIntegerType: {
        fprintf(out, "%" PRId64, value.value.integer.value);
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
        SummaString str = value.value.string.value;
        fprintf(out, readable ? "\"%s\"" : "%s", str->value);
    } break;
    case SummaSchemeSymbolType: {
        fprintf(out, "%s", value.value.symbol.value->value);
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
    case SummaSchemeFloatingType:
    case SummaSchemeIntegerType:
    case SummaSchemeNullType:
    case SummaSchemeUnspecifiedType: {
        dest->value = src->value;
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
    case SummaSchemeFloatingType:
    case SummaSchemeIntegerType:
    case SummaSchemeNullType:
    case SummaSchemeSymbolType:
    case SummaSchemeUnspecifiedType: {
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
    case SummaSchemeCharacterType: {
        return left->value.character.value == right->value.character.value;
    }
    case SummaSchemeFloatingType: {
        return left->value.floating.value == right->value.floating.value;
    }
    case SummaSchemeIntegerType: {
        return left->value.integer.value == right->value.integer.value;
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
    case SummaSchemeCharacterType:
    case SummaSchemeFloatingType:
    case SummaSchemeIntegerType:
    case SummaSchemeNullType:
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
    case SummaSchemeCharacterType:
        return "character";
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
    return value->type == SummaSchemeIntegerType || value->type == SummaSchemeFloatingType;
}

static double summa_scheme_number_to_double(const SummaSchemeValue* value) {
    return value->type == SummaSchemeFloatingType ? value->value.floating.value : (double)value->value.integer.value;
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

static bool summa_scheme_has_floating(const SummaList args) {
    for (size_t i = 0; i < args->length; i++) {
        if (args->value[i].type == SummaSchemeFloatingType) {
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

    if (summa_scheme_has_floating(args)) {
        double result = 0.0;
        for (size_t i = 0; i < args->length; i++) {
            result += summa_scheme_number_to_double(&args->value[i]);
        }
        *out = summa_make_scheme_floating(result);
    } else {
        int64_t result = 0;
        for (size_t i = 0; i < args->length; i++) {
            result += args->value[i].value.integer.value;
        }
        *out = summa_make_scheme_integer(result);
    }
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

    if (summa_scheme_has_floating(args)) {
        double result = summa_scheme_number_to_double(&args->value[0]);
        if (args->length == 1) {
            result = -result;
        }
        for (size_t i = 1; i < args->length; i++) {
            result -= summa_scheme_number_to_double(&args->value[i]);
        }
        *out = summa_make_scheme_floating(result);
    } else {
        int64_t result = args->value[0].value.integer.value;
        if (args->length == 1) {
            result = -result;
        }
        for (size_t i = 1; i < args->length; i++) {
            result -= args->value[i].value.integer.value;
        }
        *out = summa_make_scheme_integer(result);
    }
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_multiply([[maybe_unused]] const SummaSchemeEnvironment env,
                                                      const SummaList                               args,
                                                      SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_numbers("*", args);
    if (err.had) {
        return err;
    }

    if (summa_scheme_has_floating(args)) {
        double result = 1.0;
        for (size_t i = 0; i < args->length; i++) {
            result *= summa_scheme_number_to_double(&args->value[i]);
        }
        *out = summa_make_scheme_floating(result);
    } else {
        int64_t result = 1;
        for (size_t i = 0; i < args->length; i++) {
            result *= args->value[i].value.integer.value;
        }
        *out = summa_make_scheme_integer(result);
    }
    return summa_success();
}

static int summa_scheme_number_compare(const SummaSchemeValue* left, const SummaSchemeValue* right) {
    if (left->type == SummaSchemeIntegerType && right->type == SummaSchemeIntegerType) {
        const int64_t a = left->value.integer.value;
        const int64_t b = right->value.integer.value;
        return a < b ? -1 : (a > b ? 1 : 0);
    }
    const double a = summa_scheme_number_to_double(left);
    const double b = summa_scheme_number_to_double(right);
    return a < b ? -1 : (a > b ? 1 : 0);
}

typedef bool (*SummaSchemeOrderFn)(int ordering);

static bool summa_scheme_order_equal(int ordering) {
    return ordering == 0;
}

static bool summa_scheme_order_less(int ordering) {
    return ordering < 0;
}

static bool summa_scheme_order_greater(int ordering) {
    return ordering > 0;
}

static bool summa_scheme_order_less_equal(int ordering) {
    return ordering <= 0;
}

static bool summa_scheme_order_greater_equal(int ordering) {
    return ordering >= 0;
}

static SummaSchemeError
summa_scheme_compare_chain(const char* name, const SummaList args, SummaSchemeOrderFn accept, SummaSchemeValue* out) {
    SummaSchemeError err = summa_scheme_require_min_arity(name, args, 2);
    if (err.had) {
        return err;
    }
    err = summa_scheme_require_numbers(name, args);
    if (err.had) {
        return err;
    }

    for (size_t i = 1; i < args->length; i++) {
        if (!accept(summa_scheme_number_compare(&args->value[i - 1], &args->value[i]))) {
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
    return summa_scheme_compare_chain("=", args, summa_scheme_order_equal, out);
}

static SummaSchemeError summa_scheme_builtin_less([[maybe_unused]] const SummaSchemeEnvironment env,
                                                  const SummaList                               args,
                                                  SummaSchemeValue*                             out) {
    return summa_scheme_compare_chain("<", args, summa_scheme_order_less, out);
}

static SummaSchemeError summa_scheme_builtin_greater([[maybe_unused]] const SummaSchemeEnvironment env,
                                                     const SummaList                               args,
                                                     SummaSchemeValue*                             out) {
    return summa_scheme_compare_chain(">", args, summa_scheme_order_greater, out);
}

static SummaSchemeError summa_scheme_builtin_less_equal([[maybe_unused]] const SummaSchemeEnvironment env,
                                                        const SummaList                               args,
                                                        SummaSchemeValue*                             out) {
    return summa_scheme_compare_chain("<=", args, summa_scheme_order_less_equal, out);
}

static SummaSchemeError summa_scheme_builtin_greater_equal([[maybe_unused]] const SummaSchemeEnvironment env,
                                                           const SummaList                               args,
                                                           SummaSchemeValue*                             out) {
    return summa_scheme_compare_chain(">=", args, summa_scheme_order_greater_equal, out);
}

static SummaSchemeError
summa_scheme_integer_operands(const char* name, const SummaList args, int64_t* left, int64_t* right) {
    const SummaSchemeError err = summa_scheme_require_arity_of_type(name, args, 2, SummaSchemeIntegerType);
    if (err.had) {
        return err;
    }

    const int64_t dividend = args->value[0].value.integer.value;
    const int64_t divisor  = args->value[1].value.integer.value;
    if (divisor == 0) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - division by zero", name);
        return summa_make_error(ERROR_MESSAGE);
    }
    if (dividend == INT64_MIN && divisor == -1) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - result is not representable", name);
        return summa_make_error(ERROR_MESSAGE);
    }

    *left  = dividend;
    *right = divisor;
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_quotient([[maybe_unused]] const SummaSchemeEnvironment env,
                                                      const SummaList                               args,
                                                      SummaSchemeValue*                             out) {
    int64_t                left  = 0;
    int64_t                right = 0;
    const SummaSchemeError err   = summa_scheme_integer_operands("quotient", args, &left, &right);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_integer(left / right);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_remainder([[maybe_unused]] const SummaSchemeEnvironment env,
                                                       const SummaList                               args,
                                                       SummaSchemeValue*                             out) {
    int64_t                left  = 0;
    int64_t                right = 0;
    const SummaSchemeError err   = summa_scheme_integer_operands("remainder", args, &left, &right);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_integer(left % right);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_modulo([[maybe_unused]] const SummaSchemeEnvironment env,
                                                    const SummaList                               args,
                                                    SummaSchemeValue*                             out) {
    int64_t                left  = 0;
    int64_t                right = 0;
    const SummaSchemeError err   = summa_scheme_integer_operands("modulo", args, &left, &right);
    if (err.had) {
        return err;
    }
    int64_t result = left % right;
    if (result != 0 && ((result < 0) != (right < 0))) {
        result += right;
    }
    *out = summa_make_scheme_integer(result);
    return summa_success();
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

    const SummaSchemeValue* value = &args->value[0];
    const bool              zero =
        value->type == SummaSchemeIntegerType ? value->value.integer.value == 0 : value->value.floating.value == 0.0;
    *out = summa_make_scheme_boolean(zero);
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

static SummaSchemeError summa_scheme_builtin_string_length([[maybe_unused]] const SummaSchemeEnvironment env,
                                                           const SummaList                               args,
                                                           SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity_of_type("string-length", args, 1, SummaSchemeStringType);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_integer((int64_t)args->value[0].value.string.value->length);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_string_ref([[maybe_unused]] const SummaSchemeEnvironment env,
                                                        const SummaList                               args,
                                                        SummaSchemeValue*                             out) {
    SummaSchemeError err = summa_scheme_require_arity("string-ref", args, 2);
    if (err.had) {
        return err;
    }
    err = summa_scheme_require_type("string-ref", args, 0, SummaSchemeStringType);
    if (err.had) {
        return err;
    }
    err = summa_scheme_require_type("string-ref", args, 1, SummaSchemeIntegerType);
    if (err.had) {
        return err;
    }

    const SummaString str   = args->value[0].value.string.value;
    const int64_t     index = args->value[1].value.integer.value;
    if (index < 0 || (size_t)index >= str->length) {
        snprintf(ERROR_MESSAGE,
                 ERROR_MESSAGE_LENGTH,
                 "string-ref - index %" PRId64 " is out of range for a string of length %zu",
                 index,
                 str->length);
        return summa_make_error(ERROR_MESSAGE);
    }
    *out = summa_make_scheme_character(str->value[index]);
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
    *out = summa_make_scheme_integer((unsigned char)args->value[0].value.character.value);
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
    return summa_scheme_builtin_is_type("integer?", args, SummaSchemeIntegerType, out);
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
    return summa_scheme_builtin_is_number_impl("real?", args, out);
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
    case SummaSchemeCharacterType:
        return left->value.character.value == right->value.character.value;
    case SummaSchemeIntegerType:
        return left->value.integer.value == right->value.integer.value;
    case SummaSchemeFloatingType:
        return left->value.floating.value == right->value.floating.value;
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

    if (args->length == 1) {
        const SummaSchemeValue* v = &args->value[0];
        if (v->type == SummaSchemeIntegerType) {
            const int64_t iv = v->value.integer.value;
            if (iv == 0) {
                return summa_make_error("/ - division by zero");
            }
            if (iv == 1 || iv == -1) {
                *out = summa_make_scheme_integer(iv);
            } else {
                *out = summa_make_scheme_floating(1.0 / (double)iv);
            }
            return summa_success();
        }
        const double dv = v->value.floating.value;
        if (dv == 0.0) {
            return summa_make_error("/ - division by zero");
        }
        *out = summa_make_scheme_floating(1.0 / dv);
        return summa_success();
    }

    for (size_t i = 1; i < args->length; i++) {
        const SummaSchemeValue* d = &args->value[i];
        const bool              is_zero =
            d->type == SummaSchemeIntegerType ? d->value.integer.value == 0 : d->value.floating.value == 0.0;
        if (is_zero) {
            return summa_make_error("/ - division by zero");
        }
    }

    if (!summa_scheme_has_floating(args)) {
        int64_t acc   = args->value[0].value.integer.value;
        bool    exact = true;
        for (size_t i = 1; i < args->length; i++) {
            const int64_t d = args->value[i].value.integer.value;
            if ((acc == INT64_MIN && d == -1) || (acc % d != 0)) {
                exact = false;
                break;
            }
            acc /= d;
        }
        if (exact) {
            *out = summa_make_scheme_integer(acc);
            return summa_success();
        }
    }

    double acc = summa_scheme_number_to_double(&args->value[0]);
    for (size_t i = 1; i < args->length; i++) {
        acc /= summa_scheme_number_to_double(&args->value[i]);
    }
    *out = summa_make_scheme_floating(acc);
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
    if (err.had) {
        return err;
    }
    if ((err = summa_scheme_require_type("substring", args, 0, SummaSchemeStringType)).had ||
        (err = summa_scheme_require_type("substring", args, 1, SummaSchemeIntegerType)).had ||
        (err = summa_scheme_require_type("substring", args, 2, SummaSchemeIntegerType)).had) {
        return err;
    }
    const SummaString str   = args->value[0].value.string.value;
    const int64_t     start = args->value[1].value.integer.value;
    const int64_t     end   = args->value[2].value.integer.value;
    if (start < 0 || end < start || (size_t)end > str->length) {
        snprintf(ERROR_MESSAGE,
                 ERROR_MESSAGE_LENGTH,
                 "substring - invalid range [%" PRId64 ", %" PRId64 ") for a string of length %zu",
                 start,
                 end,
                 str->length);
        return summa_make_error(ERROR_MESSAGE);
    }
    const size_t span = (size_t)(end - start);
    *out = (SummaSchemeValue){.type         = SummaSchemeStringType,
                              .value.string = {.value = summa_scheme_string_make_n(str->value + start, span)}};
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_string_equal([[maybe_unused]] const SummaSchemeEnvironment env,
                                                          const SummaList                               args,
                                                          SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_min_arity("string=?", args, 2);
    if (err.had) {
        return err;
    }
    for (size_t i = 0; i < args->length; i++) {
        const SummaSchemeError type_err = summa_scheme_require_type("string=?", args, i, SummaSchemeStringType);
        if (type_err.had) {
            return type_err;
        }
    }
    for (size_t i = 1; i < args->length; i++) {
        const SummaString a = args->value[i - 1].value.string.value;
        const SummaString b = args->value[i].value.string.value;
        if (a->length != b->length || (a->length > 0 && memcmp(a->value, b->value, a->length) != 0)) {
            *out = summa_make_scheme_boolean(false);
            return summa_success();
        }
    }
    *out = summa_make_scheme_boolean(true);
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
    if (code < 0 || code > 127) {
        snprintf(
            ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "integer->char - code point %" PRId64 " is out of ASCII range", code);
        return summa_make_error(ERROR_MESSAGE);
    }
    *out = summa_make_scheme_character((char)code);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_number_to_string([[maybe_unused]] const SummaSchemeEnvironment env,
                                                              const SummaList                               args,
                                                              SummaSchemeValue*                             out) {
    SummaSchemeError err = summa_scheme_require_arity("number->string", args, 1);
    if (err.had) {
        return err;
    }
    err = summa_scheme_require_numbers("number->string", args);
    if (err.had) {
        return err;
    }
    char buf[64];
    if (args->value[0].type == SummaSchemeIntegerType) {
        snprintf(buf, sizeof(buf), "%" PRId64, args->value[0].value.integer.value);
    } else {
        snprintf(buf, sizeof(buf), "%.15g", args->value[0].value.floating.value);
    }
    *out = summa_make_scheme_string(buf);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_string_to_number([[maybe_unused]] const SummaSchemeEnvironment env,
                                                              const SummaList                               args,
                                                              SummaSchemeValue*                             out) {
    const SummaSchemeError err = summa_scheme_require_arity_of_type("string->number", args, 1, SummaSchemeStringType);
    if (err.had) {
        return err;
    }
    const char* s = args->value[0].value.string.value->value;
    if (!s || !s[0] || isspace((unsigned char)s[0])) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    const char first = (s[0] == '+' || s[0] == '-') ? s[1] : s[0];
    if (!isdigit((unsigned char)first) && first != '.') {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    if (first == '0' && ((s[0] == '+' || s[0] == '-') ? (s[2] == 'x' || s[2] == 'X') : (s[1] == 'x' || s[1] == 'X'))) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }

    const bool has_float_char = strchr(s, '.') != nullptr || strchr(s, 'e') != nullptr || strchr(s, 'E') != nullptr;
    if (has_float_char) {
        char* end  = nullptr;
        errno      = 0;
        double val = strtod(s, &end);
        if (errno == 0 && end != s && *end == '\0') {
            *out = summa_make_scheme_floating(val);
            return summa_success();
        }
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }

    char* end        = nullptr;
    errno            = 0;
    const int64_t iv = strtoll(s, &end, 10);
    if (errno == 0 && end != s && *end == '\0') {
        *out = summa_make_scheme_integer(iv);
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
    {"quotient", summa_scheme_builtin_quotient},
    {"remainder", summa_scheme_builtin_remainder},
    {"modulo", summa_scheme_builtin_modulo},
    {"zero?", summa_scheme_builtin_is_zero},
    {"not", summa_scheme_builtin_not},
    {"boolean?", summa_scheme_builtin_is_boolean},
    {"char?", summa_scheme_builtin_is_char},
    {"number?", summa_scheme_builtin_is_number},
    {"integer?", summa_scheme_builtin_is_integer},
    {"real?", summa_scheme_builtin_is_real},
    {"string?", summa_scheme_builtin_is_string},
    {"symbol?", summa_scheme_builtin_is_symbol},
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
    {"string-length", summa_scheme_builtin_string_length},
    {"string-ref", summa_scheme_builtin_string_ref},
    {"string-append", summa_scheme_builtin_string_append},
    {"substring", summa_scheme_builtin_substring},
    {"string=?", summa_scheme_builtin_string_equal},
    {"char->integer", summa_scheme_builtin_char_to_integer},
    {"integer->char", summa_scheme_builtin_integer_to_char},
    {"number->string", summa_scheme_builtin_number_to_string},
    {"string->number", summa_scheme_builtin_string_to_number},
    {"symbol->string", summa_scheme_builtin_symbol_to_string},
    {"string->symbol", summa_scheme_builtin_string_to_symbol},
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
    SummaSchemeValue last   = summa_scheme_unspecified();
    const char*      cursor = input;
    while (*cursor) {
        /* Skip leading whitespace/comments so empty trailing text does not error. */
        while (*cursor == ' ' || *cursor == '\t' || *cursor == '\n' || *cursor == '\r' || *cursor == ';') {
            if (*cursor == ';') {
                while (*cursor && *cursor != '\n') {
                    cursor++;
                }
            } else {
                cursor++;
            }
        }
        if (!*cursor) {
            break;
        }
        SummaSchemeValue datum = {};
        SummaSchemeError err   = summa_scheme_read(env, cursor, &cursor, &datum);
        if (err.had) {
            summa_scheme_value_free(&last);
            return err;
        }
        SummaSchemeValue result = {};
        err                     = summa_scheme_evaluate(env, datum, &result);
        summa_scheme_value_free(&datum);
        if (err.had) {
            summa_scheme_value_free(&last);
            return err;
        }
        summa_scheme_value_free(&last);
        last = result;
    }
    *out = last;
    return summa_success();
}

#endif
