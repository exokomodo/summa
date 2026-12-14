#ifndef SUMMA_SCHEME_H
#define SUMMA_SCHEME_H

#include <assert.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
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

/* Procedures capture their defining environment, so the handle is needed below. */
typedef struct SummaSchemeEnvironment_t* SummaSchemeEnvironment;

SUMMA_ARRAY_GENERATE_TYPE_DEF(SummaList, list, SummaSchemeValue)

/* Copying a value is a *retain* of whatever it points at, not a walk of it. A
 * list, a vector and a string each carry a reference-counted payload, so two
 * values naming the same list are two handles on one allocation and copying one
 * costs a counter increment whatever its length.
 *
 * The four scalars are copied by value because they are the value; a symbol is
 * an interned pointer and owned by nobody. A procedure is the one arm still
 * copied deep -- see "A value is copied by retaining it" in BUILTINS.md for
 * what that is waiting on.
 *
 * Sharing is only safe because nothing here can mutate a payload in place.
 * `cdr` builds a new list, `set-car!`/`set-cdr!` do not exist, and `set!`
 * replaces a binding's value rather than editing one. Anything added later that
 * writes through a payload becomes visible through every other handle to it,
 * and has to answer for that. */
SummaSchemeError summa_scheme_value_copy(SummaSchemeValue* dest, const SummaSchemeValue* src);
bool             summa_scheme_value_equals(const SummaSchemeValue* left, const SummaSchemeValue* right);

/* Mirrors summa_scheme_value_copy: a release of the payloads that one retains,
 * so the last handle to a list is what walks and frees it. Builtins depend on
 * the pairing -- arguments are released as soon as dispatch returns, and a
 * builtin that hands back something built out of an argument has taken its own
 * reference by then.
 *
 * A procedure's captured environment is released here; its body and parameter
 * list are freed outright, since a procedure value still owns those alone. */
void summa_scheme_value_free(SummaSchemeValue* value);

/* ── Counted payloads ──────────────────────────────────────────────────────
 *
 * The list behind a list or vector value, and the string behind a string value,
 * are reference counted the way an environment is: the counter is carved out of
 * the same allocation, so the handle *is* the payload and `handle - 1` is its
 * `RefCount`. There is no second indirection and no second malloc.
 *
 * The rule, and it is the only one: **a `SummaList` that a `SummaSchemeValue`
 * points at comes from here.** Handing `summa_make_scheme_list` a plain
 * `summa_list_make_empty()` puts a value in front of an allocation with no
 * counter in front of it, and the first release walks off the front of the heap
 * block.
 *
 * Two `SummaList`s in this header are deliberately *not* counted, and neither
 * is ever inside a value: a procedure's `body`, which a procedure value owns
 * outright, and the argument list a call evaluates into, which is a C local for
 * the length of that call. */
SummaList summa_scheme_list_make_empty(void);
SummaList summa_scheme_list_make_with_capacity(size_t capacity);

/* A counted list holding `count` values, *moved* in as they stand: whatever
 * payload each one carries changes hands rather than being retained a second
 * time, so the caller must not free them afterwards. */
SummaList summa_scheme_list_make(const SummaSchemeValue* values, size_t count);
SummaList summa_scheme_list_retain(SummaList list);
void      summa_scheme_list_release(SummaList list);

SummaString summa_scheme_string_make(const char* value);
SummaString summa_scheme_string_retain(SummaString string);
void        summa_scheme_string_release(SummaString string);

/* How many handles a payload has. For tests that want to read sharing directly
 * rather than infer it from a leak, and for nothing else -- a program deciding
 * anything on a reference count is a program with a bug in it. */
size_t summa_scheme_list_ref_count(SummaList list);
size_t summa_scheme_string_ref_count(SummaString string);

typedef enum {
    SummaSchemeBooleanType,
    SummaSchemeCharacterType,
    SummaSchemeFloatingType,
    SummaSchemeIntegerType,
    SummaSchemeListType,
    SummaSchemeProcedureType,
    SummaSchemeStringType,
    SummaSchemeSymbolType,
    SummaSchemeSyntaxType,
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

/* ── Interned names ────────────────────────────────────────────────────────
 *
 * A name -- a symbol, a binding, a procedure's own name -- is one canonical
 * record for the life of the process, and every value that uses it borrows a
 * pointer to that record. Two consequences, and both are the point:
 *
 * - **A name is compared by identity.** `left == right` decides two symbols,
 *   where a `SummaString` needed `strcmp` down every frame in the chain.
 * - **A name is never allocated twice.** Binding a parameter used to allocate a
 *   fresh string for a name that already existed in the source; now it copies a
 *   pointer.
 *
 * Nothing owns a name, so nothing frees one: `summa_scheme_value_copy` copies
 * the pointer and `summa_scheme_value_free` has nothing to give back. That is
 * the one rule to keep in mind when adding a value type that carries a name.
 *
 * The record's characters live in the same allocation, so `name->value` reads
 * as a C string exactly as `SummaString::value` did, and a name costs one
 * malloc rather than the two a `SummaString` handle plus buffer cost. */
typedef struct SummaSchemeSymbolName_t SummaSchemeSymbolName_t;

struct SummaSchemeSymbolName_t {
    /* The next name in this bucket. A growth rewires these; a record's own
     * address never moves, which is what makes an interned pointer safe to
     * hold for as long as the process lives. */
    SummaSchemeSymbolName_t* next;
    /* djb2 over the characters, computed once at intern time. A hash-based
     * binding lookup has nothing left to recompute. */
    SummaHashCode hash;
    size_t        length;
    char          value[];
};

typedef const SummaSchemeSymbolName_t* SummaSchemeSymbolName;

/* The canonical record for `name`, making it if this is the first time it has
 * been seen. Interning the same characters twice hands back the same pointer
 * and allocates nothing the second time. */
SummaSchemeSymbolName summa_scheme_symbol_intern(const char* name);

/* Distinct names interned so far. The table only ever grows, so a test pins
 * "interning twice allocates once" by reading this either side of the second
 * intern rather than by counting mallocs. */
size_t summa_scheme_symbol_interned_count(void);

typedef struct {
    SummaSchemeSymbolName value;
} SummaSchemeSymbol;

#define summa_make_scheme_symbol(val) \
    ((SummaSchemeValue){.type = SummaSchemeSymbolType, .value.symbol = {.value = summa_scheme_symbol_intern(val)}})

/* The same, for a name already interned -- which by the time the evaluator is
 * running is every name it has. */
#define summa_make_scheme_symbol_name(name_) \
    ((SummaSchemeValue){.type = SummaSchemeSymbolType, .value.symbol = {.value = (name_)}})

SUMMA_ARRAY_GENERATE_TYPE(SummaSchemeSymbolList, symbol_list, SummaSchemeSymbol)

typedef SummaSchemeError (*SummaSchemeNativeFn)(const SummaSchemeEnvironment env,
                                                const SummaList              args,
                                                void*                        userdata,
                                                SummaSchemeValue*            out);

/* A null `body` marks a builtin or native host procedure; `native` is checked
 * before the builtin dispatch table.
 *
 * `closure` is the defining environment, retained like
 * SummaSchemeEnvironment_t::parent: a procedure holds the frame it was defined
 * in up for as long as the procedure itself lives, which is what lets a closure
 * outlive the call that made it. summa_scheme_value_copy acquires it and
 * summa_scheme_value_free releases it -- see BUILTINS.md. */
typedef struct {
    SummaSchemeSymbolName  name;
    SummaSchemeSymbolList  bindings;
    SummaList              body;
    SummaSchemeEnvironment closure;
    SummaSchemeNativeFn    native;
    void*                  native_userdata;
} SummaSchemeProcedure;

#define summa_make_scheme_procedure(name_, bindings_, body_)         \
    ((SummaSchemeValue){.type            = SummaSchemeProcedureType, \
                        .value.procedure = {                         \
                            .name            = (name_),              \
                            .bindings        = (bindings_),          \
                            .body            = (body_),              \
                            .closure         = nullptr,              \
                            .native          = nullptr,              \
                            .native_userdata = nullptr,              \
                        }})

#define summa_make_scheme_closure(name_, bindings_, body_, closure_) \
    ((SummaSchemeValue){.type            = SummaSchemeProcedureType, \
                        .value.procedure = {                         \
                            .name            = (name_),              \
                            .bindings        = (bindings_),          \
                            .body            = (body_),              \
                            .closure         = (closure_),           \
                            .native          = nullptr,              \
                            .native_userdata = nullptr,              \
                        }})

#define summa_make_scheme_native(name_, fn_, userdata_)              \
    ((SummaSchemeValue){.type            = SummaSchemeProcedureType, \
                        .value.procedure = {                         \
                            .name            = (name_),              \
                            .bindings        = nullptr,              \
                            .body            = nullptr,              \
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
} SummaSchemeList;

/* `val` is a counted list -- summa_scheme_list_make_empty or
 * summa_scheme_list_make_with_capacity -- and the value takes the reference it
 * was handed. See "Counted payloads" above. */
#define summa_make_scheme_list(val) ((SummaSchemeValue){.type = SummaSchemeListType, .value.list = {.value = (val)}})

typedef struct {
    SummaList value;
} SummaSchemeVector;

/* Counted, exactly as summa_make_scheme_list is. */
#define summa_make_scheme_vector(val) \
    ((SummaSchemeValue){.type = SummaSchemeVectorType, .value.vector = {.value = (val)}})

typedef struct {
    SummaSchemeSymbolName name;
    SummaSchemeSymbolList literals;
    SummaList             patterns;
    SummaList             templates;
} SummaSchemeSyntax;

#define summa_make_scheme_syntax(name_, literals_, patterns_, templates_) \
    ((SummaSchemeValue){.type         = SummaSchemeSyntaxType,            \
                        .value.syntax = {                                 \
                            .name      = (name_),                         \
                            .literals  = (literals_),                     \
                            .patterns  = (patterns_),                     \
                            .templates = (templates_),                    \
                        }})

typedef union {
    SummaSchemeBoolean   boolean;
    SummaSchemeCharacter character;
    SummaSchemeFloating  floating;
    SummaSchemeInteger   integer;
    SummaSchemeList      list;
    SummaSchemeProcedure procedure;
    SummaSchemeString    string;
    SummaSchemeSymbol    symbol;
    SummaSchemeSyntax    syntax;
    SummaSchemeValueType type;
    SummaSchemeVector    vector;
} SummaSchemeValueUnion;

struct SummaSchemeValue {
    SummaSchemeValueType  type;
    SummaSchemeValueUnion value;
};

SUMMA_ARRAY_GENERATE_TYPE_IMPL(SummaList, list, SummaSchemeValue)

/* `name` is interned and therefore borrowed: the environment owns the value and
 * nothing else. */
typedef struct {
    SummaSchemeSymbolName name;
    SummaSchemeValue      value;
} SummaSchemeBinding;

#define summa_scheme_binding_make(name_, value_) \
    (SummaSchemeBinding) {                       \
        .name = name_, .value = value_           \
    }

SUMMA_ARRAY_GENERATE_TYPE(SummaSchemeBindingList, binding_list, SummaSchemeBinding)

/* `bindings` is the array *header*, by value rather than by pointer: a frame is
 * one allocation for the environment and one for its binding storage, where it
 * used to be three. See "A frame is two allocations" in BUILTINS.md.
 *
 * The trailing four fields are the cycle collector's, not the evaluator's: the
 * registry links every live environment into one intrusive list, and the two
 * scratch fields are written and read within a single collection pass. See
 * "Cycle collection" in the implementation section. */
struct SummaSchemeEnvironment_t {
    SummaSchemeBindingList_t bindings;
    SummaSchemeEnvironment   parent;

    SummaSchemeEnvironment registry_previous;
    SummaSchemeEnvironment registry_next;
    size_t                 trial_count;
    bool                   reachable;
};

/* Environments are heap-allocated and reference counted, so they outlive the
 * block that built them exactly as long as something still points at them --
 * which is what lets a procedure capture its defining environment.
 *
 * The count lives in a `RefCount` header carved out of the same allocation, so
 * the handle a caller holds is the payload and `env - 1` is its counter. `make`
 * hands back the only reference, at a count of one.
 *
 * `parent` is retained, not borrowed: a child holds its parent up, so freeing a
 * parent while a child still points at it is safe rather than a dangling
 * chain. */
SummaSchemeEnvironment summa_scheme_environment_make(SummaSchemeEnvironment parent);
SummaSchemeEnvironment summa_scheme_environment_make_global(void);

/* The same, with room for exactly `count` bindings.
 *
 * `make` is this with a count of zero, and zero allocates no binding storage at
 * all. That is deliberate: whoever makes an environment almost always knows how
 * many bindings are about to go in it -- a call knows its arity, a `let` knows
 * its clause count -- and the old default guess of eight was wrong for nearly
 * every frame. A frame that binds more later, a body with an internal `define`,
 * grows the ordinary way from whatever it was given. */
SummaSchemeEnvironment summa_scheme_environment_make_with_capacity(SummaSchemeEnvironment parent, size_t count);

/* Grows an existing environment's binding storage to hold at least `count`, and
 * never shrinks it. For a frame whose size is learned after it is made. */
void summa_scheme_environment_reserve(SummaSchemeEnvironment env, size_t count);

/* One more reference, and one fewer. `acquire` returns its argument so a slot
 * can be filled and retained in one expression; both take null and do nothing
 * with it.
 *
 * The last release runs the environment's teardown: its parent and every
 * environment its bindings reach are released in turn, then the binding list
 * and every name and value in it are freed. */
SummaSchemeEnvironment summa_scheme_environment_acquire(const SummaSchemeEnvironment env);
void                   summa_scheme_environment_release(const SummaSchemeEnvironment env);

/* Drops a reference the way `release` does, and then collects cycles.
 *
 * This is the caller-facing end of an environment's life -- the call that
 * matches `make_global` at the end of a program -- rather than the one the
 * evaluator uses per frame. A program's last act leaves nothing behind even if
 * it never made enough environments to reach the automatic threshold, which is
 * what makes `live_count` an honest reading once a run is over. */
void summa_scheme_environment_free(const SummaSchemeEnvironment env);

/* Environments made but not yet freed -- the length of the registry the
 * collector walks. An evaluation that has run to completion and had its global
 * environment torn down leaves this back at whatever it was beforehand;
 * anything else is an environment nobody can reach and nobody will free.
 *
 * That is not a hypothetical now that environments are reference counted: a
 * procedure captures the environment it was defined in, so a `letrec` or an
 * internal `define` binding a procedure into the very frame it closes over
 * makes a cycle, and a cycle's count never reaches zero. This is the instrument
 * those leaks are visible through. Single-threaded, like SUMMA_SCHEME_DEPTH. */
size_t summa_scheme_environment_live_count(void);

/* Runs a trial-deletion pass over every live environment and returns how many
 * it reclaimed. Collection is automatic -- see SUMMA_SCHEME_GC_MIN_THRESHOLD --
 * so this is for a host that wants a pass at a moment of its own choosing, and
 * for tests that want to observe one. */
size_t summa_scheme_collect_cycles(void);

void summa_scheme_environment_init_global(SummaSchemeEnvironment env);

#define summa_scheme_environment_make_empty() summa_scheme_environment_make(nullptr)

/* Binds `newBinding` in `env`, replacing any binding of the same name. The
 * environment takes ownership of the binding's *value* -- the name is interned
 * and belongs to nobody -- so the caller must not free the value after the
 * call, on either path. */
SummaSchemeError summa_scheme_environment_set(const SummaSchemeEnvironment env, SummaSchemeBinding newBinding);

SummaSchemeError summa_scheme_environment_get(const SummaSchemeEnvironment env,
                                              const SummaSchemeSymbol      symbol,
                                              SummaSchemeBinding*          out);

SummaSchemeError summa_scheme_environment_get_name(const SummaSchemeEnvironment env,
                                                   const SummaSchemeSymbolName  name,
                                                   SummaSchemeBinding*          out);

/* The same lookup, and also reports *which* environment in the chain held the
 * binding. `*out_owner` is borrowed -- it is an ancestor of `env`, so it lives
 * at least as long as `env` does, and outliving `env` takes an acquire.
 *
 * That is what the tail-call trampoline needs it for. A tail call releases the
 * frame it is leaving, and the procedure it is calling may be bound in that
 * very frame -- `(define (twice f x) (f (f x)))`, where `f` is a parameter --
 * so the frame's own binding owns the body about to run. Retaining the holder
 * for the duration of the call is the cheap fix; deep-copying the body per
 * iteration is the expensive one. */
SummaSchemeError summa_scheme_environment_get_owner(const SummaSchemeEnvironment env,
                                                    const SummaSchemeSymbolName  name,
                                                    SummaSchemeBinding*          out,
                                                    SummaSchemeEnvironment*      out_owner);

/* Rebinds a name wherever the chain already holds it, which environment_set
 * deliberately does not do. Takes ownership of `value` only on success; an
 * unbound name is an error and leaves it with the caller. */
SummaSchemeError summa_scheme_environment_assign(const SummaSchemeEnvironment env,
                                                 const SummaSchemeSymbolName  name,
                                                 SummaSchemeValue             value);

/* #f alone is false. Zero and the empty list are both true. */
bool summa_scheme_truthy(const SummaSchemeValue* value);

#pragma endregion Values

#pragma region REPL

/* Reads one datum from `input`.
 *
 * `rest`, when not null, is set past the datum and past any whitespace or
 * comment following it, so it lands either on the next datum's first character
 * or on the terminating NUL. That makes the driver loop `while (*cursor)`:
 *
 *     const char* cursor = line;
 *     while (*cursor) {
 *         err = summa_scheme_read(env, cursor, &cursor, &value);
 *     }
 *
 * `*rest` is untouched on error. Input holding no datum at all is an error, so
 * the loop above never calls in with nothing left to read. */
SummaSchemeError
summa_scheme_read(const SummaSchemeEnvironment env, const char* input, const char** rest, SummaSchemeValue* out);

/* Translates one R7RS string escape (7.1.1). `input` points at the backslash;
 * `*out` receives the single byte the sequence denotes and `rest`, when not
 * null, is set just past the sequence. Both are untouched on error.
 *
 * `\a \b \t \n \r` are the named control characters; `\" \\ \|` stand for
 * themselves; `\x<hex>;` is a byte in hex. Everything else -- including the
 * line-continuation escape, which spans a newline and yields no byte at all --
 * is an error. */
SummaSchemeError summa_scheme_read_escape(const char* input, const char** rest, char* out);

SummaSchemeError
summa_scheme_evaluate(const SummaSchemeEnvironment env, const SummaSchemeValue in, SummaSchemeValue* out);

/* Binds a C callback under `name` in `env` as a first-class Scheme procedure. */
SummaSchemeError summa_scheme_environment_define_native(SummaSchemeEnvironment env,
                                                        const char*            name,
                                                        SummaSchemeNativeFn    fn,
                                                        void*                  userdata);

/* Invokes a Scheme or native procedure directly from C with pre-evaluated `args`. */
SummaSchemeError summa_scheme_call_procedure(SummaSchemeEnvironment env,
                                             SummaSchemeProcedure   proc,
                                             const SummaList        args,
                                             SummaSchemeValue*      out);

/* Reads and evaluates every top-level expression in `input` in order, writing
 * the final expression's value (or unspecified if `input` has no datums) to `out`. */
SummaSchemeError summa_scheme_eval_cstr(SummaSchemeEnvironment env, const char* input, SummaSchemeValue* out);

/* `print` is R7RS `write`: output reads back as source, so strings are quoted
 * and characters carry their `#\` prefix. `display` is the same traversal
 * rendered for a human -- strings raw and characters as themselves, nested ones
 * included. */
SummaSchemeError summa_scheme_print(const SummaSchemeValue value, FILE* out);
SummaSchemeError summa_scheme_display(const SummaSchemeValue value, FILE* out);

/* Redirects `display` and `newline` builtin output to `out` (`nullptr` restores stdout). */
void summa_scheme_set_output(FILE* out);

/* Maximum consecutive macro expansion steps before reporting a cycle. */
#define SUMMA_SCHEME_MACRO_MAX_DEPTH 128

/* The ceiling on *non-tail* recursion -- an error beats walking off the C
 * stack. Tail calls cost no depth at all: the trampoline in
 * `summa_scheme_evaluate_inner` loops instead of recursing, so a tail loop runs
 * as long as its own arithmetic says it should. Non-tail recursion genuinely
 * needs a C frame per level, which is what this bounds. */
#define SUMMA_SCHEME_MAX_DEPTH 2000

/* The same guard for reading, which recurses once per level of nesting. Far
 * lower than the evaluate limit because source that nests this deep is a
 * runaway `(((((...`, not a program someone wrote. */
#define SUMMA_SCHEME_READ_MAX_DEPTH 200

#pragma endregion REPL

#endif

#ifdef SUMMA_SCHEME_IMPLEMENTATION

#define ERROR_MESSAGE_LENGTH 1024
char ERROR_MESSAGE[ERROR_MESSAGE_LENGTH];

#pragma region Interned names

/* ── The intern table ──────────────────────────────────────────────────────
 *
 * Chained buckets, doubling once the population passes the bucket count. A
 * record is allocated once and never moves -- a growth rewires `next` and
 * nothing else -- so a pointer handed out by an earlier intern stays good
 * across every later one. That is the whole reason a value can hold a bare
 * pointer to a name.
 *
 * There is no way to empty this table, and that is deliberate rather than an
 * omission. Every symbol in every live value points into it, so releasing it
 * would invalidate all of them at once, and a table that can be emptied invites
 * exactly that call. It is the bargain a process already makes with its string
 * literals, and its size is bounded by the distinct identifiers a program
 * *mentions* rather than by how long the program runs: the euler suites reach a
 * few dozen names and stay there through 10^8 calls.
 *
 * `summa_hash` is the one summa already has -- djb2, from
 * `summa/hash_set/hash_set.h`. `SummaHashMap` was the other candidate for
 * storage and is not usable here: it keys on the hash code alone, so two names
 * that collide would be the same entry, and its key must be a fixed size that a
 * name does not have.
 *
 * Single-threaded, like SUMMA_SCHEME_ENVIRONMENT_REGISTRY and
 * SUMMA_SCHEME_DEPTH. */
#define SUMMA_SCHEME_SYMBOL_MIN_BUCKETS 64

static SummaSchemeSymbolName_t** SUMMA_SCHEME_SYMBOL_BUCKETS      = nullptr;
static size_t                    SUMMA_SCHEME_SYMBOL_BUCKET_COUNT = 0;
static size_t                    SUMMA_SCHEME_SYMBOL_COUNT        = 0;

size_t summa_scheme_symbol_interned_count(void) {
    return SUMMA_SCHEME_SYMBOL_COUNT;
}

/* Interns the names the evaluator itself compares against -- the special forms,
 * the builtins, `else`, `lambda` -- so those comparisons are pointer equality
 * too. Defined once both tables are in scope; called from
 * summa_scheme_symbol_intern, which is the choke point every name goes through,
 * so anything holding a SummaSchemeSymbolName is running after it. */
static void summa_scheme_symbols_ensure(void);

/* The two names the evaluator compares against outside of a table: `lambda`,
 * which every anonymous procedure is called, and `else`, which `cond` looks for
 * at the head of a clause. */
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

static FILE*    SUMMA_SCHEME_OUTPUT         = nullptr;
static uint64_t SUMMA_SCHEME_GENSYM_COUNTER = 0;

void summa_scheme_set_output(FILE* out) {
    SUMMA_SCHEME_OUTPUT = out;
}

/* Power of two, so the bucket index is a mask rather than a modulo. */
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
        /* The hash and the length first: both are one comparison, and together
         * they leave the memcmp running only on a genuine candidate. */
        if (entry->hash == hash && entry->length == length && memcmp(entry->value, name, length) == 0) {
            return entry;
        }
    }

    /* One allocation, characters included -- against the two a SummaString
     * costs for its handle and its buffer. */
    SummaSchemeSymbolName_t* const entry = malloc(sizeof(SummaSchemeSymbolName_t) + length + 1);
    assert(entry);
    entry->hash   = hash;
    entry->length = length;
    memcpy(entry->value, name, length + 1);
    entry->next                        = SUMMA_SCHEME_SYMBOL_BUCKETS[index];
    SUMMA_SCHEME_SYMBOL_BUCKETS[index] = entry;
    SUMMA_SCHEME_SYMBOL_COUNT++;

    /* One name per bucket on average. Interning is a read-time cost paid once
     * per distinct name, so the load factor is chosen for lookup rather than
     * for how often the table is rebuilt. */
    if (SUMMA_SCHEME_SYMBOL_COUNT > SUMMA_SCHEME_SYMBOL_BUCKET_COUNT) {
        summa_scheme_symbol_table_grow();
    }
    return entry;
}

#pragma endregion Interned names

SummaSchemeError summa_scheme_procedure_dispatch(SummaSchemeEnvironment env,
                                                 SummaSchemeProcedure   proc,
                                                 const SummaList        args,
                                                 SummaSchemeValue*      out);
SummaSchemeError
summa_scheme_procedure_dispatch_global(SummaSchemeProcedure proc, const SummaList args, SummaSchemeValue* out);
SummaSchemeError
summa_scheme_evaluate_arguments(const SummaSchemeEnvironment env, const SummaList form, SummaList* out);

/* Frees the list and whatever it still owns. "Still" is load-bearing: a call
 * frame moves the arguments out rather than copying them, and takes the list's
 * length to zero on the way, so after one of those this frees the array and
 * nothing in it. A builtin borrows instead, and then this frees everything.
 *
 * The pair to `summa_scheme_evaluate_arguments`, and for a host: the
 * evaluator's own argument list has its header on the C stack and is torn down
 * without ever being freed. */
void summa_scheme_argument_list_free(SummaList args);

/* Frees an *uncounted* list and every value in it -- a procedure body, or a
 * list a caller built by hand. A counted payload is released, not freed. */
static void summa_scheme_list_free_deep(SummaList list);

/* What one step of evaluation produced: either the value itself, or an
 * expression the trampoline has to go on and evaluate. The second is what makes
 * tail calls proper -- the step returns rather than recursing, and
 * `summa_scheme_evaluate_inner` loops with the new (environment, expression).
 *
 * Everything in here is owned by whoever holds the step. The trampoline adopts
 * the fields it keeps and calls `summa_scheme_step_release` on the rest.
 *
 * Two of the fields exist only because releasing the frame a tail call leaves
 * can free the expression it is about to evaluate. A procedure body belongs
 * either to a binding -- in which case `body_owner` is the environment holding
 * it, retained -- or to a procedure value the evaluator produced itself, from
 * an operator like `((lambda (x) x) 1)`, in which case `body_operator` is that
 * value, owned outright. `enters_body` says the step moved into a new body and
 * both are the trampoline's now; a step from a special form stays inside the
 * body it was already running and leaves them alone. */
typedef enum {
    SummaSchemeStepValue, /* `*out` holds the answer. */
    SummaSchemeStepTail,  /* Evaluate `expression` in `environment`. */
} SummaSchemeStepKind;

typedef struct {
    SummaSchemeStepKind kind;
    /* Borrowed, and valid only while the body anchors below are held. */
    const SummaSchemeValue* expression;
    SummaSchemeEnvironment  environment;
    bool                    enters_body;
    SummaSchemeEnvironment  body_owner;
    SummaSchemeValue        body_operator;
} SummaSchemeStep;

/* Evaluates form[1..] and either dispatches a builtin or builds the call frame
 * and hands the body's last expression back as a tail step. Every call goes
 * through here. */
static SummaSchemeError summa_scheme_apply(const SummaSchemeEnvironment env,
                                           const SummaSchemeProcedure   proc,
                                           const SummaList              form,
                                           SummaSchemeValue*            out,
                                           SummaSchemeStep*             step);

/* Dispatched before the operands are touched -- a special form decides for
 * itself which of them get evaluated.
 *
 * `step` arrives as a value step and stays one unless the form has a tail
 * position: `if` hands back the taken branch, `let` its last body expression,
 * `and` its last operand, and so on. Handing the expression back rather than
 * evaluating it is the whole of the tail-call optimization -- a form that calls
 * `summa_scheme_evaluate` on a sub-expression in tail position is spending a C
 * frame it does not have to. */
typedef SummaSchemeError (*SummaSchemeSpecialFormFn)(const SummaSchemeEnvironment env,
                                                     const SummaList              form,
                                                     SummaSchemeValue*            out,
                                                     SummaSchemeStep*             step);

static SummaSchemeSpecialFormFn summa_scheme_special_form_lookup(SummaSchemeSymbolName name);

/* Evaluates form[start..] for effect and leaves the last expression to the
 * trampoline. The body rule shared by lambda, begin, let, cond, when and
 * unless, and the reason a procedure body's last expression is a tail
 * position. */
static SummaSchemeError summa_scheme_evaluate_sequence_tail(const SummaSchemeEnvironment env,
                                                            const SummaList              form,
                                                            size_t                       start,
                                                            SummaSchemeValue*            out,
                                                            SummaSchemeStep*             step);

/* The same, run to a value -- for the callers that are not the trampoline. */
static SummaSchemeError summa_scheme_evaluate_sequence(const SummaSchemeEnvironment env,
                                                       const SummaList              form,
                                                       size_t                       start,
                                                       SummaSchemeValue*            out);

#define summa_scheme_step_value() \
    ((SummaSchemeStep){           \
        .kind = SummaSchemeStepValue, .expression = nullptr, .environment = nullptr, .enters_body = false})

/* Both setters acquire, so the step always hands its holder a reference of its
 * own -- including the forms that continue in the environment they were already
 * in, which keeps the trampoline's bookkeeping one shape rather than two. */
static void summa_scheme_step_set_tail(SummaSchemeStep*             step,
                                       const SummaSchemeValue*      expression,
                                       const SummaSchemeEnvironment environment) {
    step->kind        = SummaSchemeStepTail;
    step->expression  = expression;
    step->environment = summa_scheme_environment_acquire(environment);
}

static void summa_scheme_step_release(SummaSchemeStep* step) {
    summa_scheme_environment_release(step->environment);
    summa_scheme_environment_release(step->body_owner);
    summa_scheme_value_free(&step->body_operator);
    *step = summa_scheme_step_value();
}

/* The value R7RS leaves unspecified: `(if #f #f)`, `set!`, `display`. */
#define summa_scheme_unspecified() summa_make_scheme_boolean(false)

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

/* What a single read turned up. A close paren and an exhausted input are both
 * ordinary outcomes inside a list -- one ends it, the other means it was never
 * closed -- and both are errors when the top-level read is what met them, so
 * the decision belongs to the caller rather than to the frame that saw them. */
typedef enum {
    SummaSchemeReadDatumValue, /* `*out` holds the datum. */
    SummaSchemeReadDatumClose, /* A `)`, already consumed. */
    SummaSchemeReadDatumEnd,   /* Input held nothing but atmosphere. */
} SummaSchemeReadDatumKind;

#include <ctype.h>

/* A datum's text ends wherever the next one could begin, so these characters
 * terminate an atom without being part of it. */
static bool summa_scheme_read_is_delimiter(char c) {
    return c == '\0' || isspace(c) || c == '(' || c == ')' || c == '"' || c == ';' || c == '\'';
}

/* Whitespace and `;` line comments carry no datum. Every read skips them
 * first and consumes them afterwards, which is what makes `rest` land on the
 * next datum rather than in the gap before it. Returns the offset of the first
 * character that could start one. */
static size_t summa_scheme_read_skip_atmosphere(const char* input) {
    size_t i = 0;
    for (;;) {
        while (isspace(input[i])) {
            i++;
        }
        if (input[i] != ';') {
            return i;
        }
        /* A line comment runs to the newline, or to the end of input if the
         * last line has none. */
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
        /* Stands for itself. */
    } break;
    case 'x': {
        /* `\x<hex>;` -- at least one digit, terminated by a semicolon. */
        unsigned code   = 0;
        size_t   digits = 0;
        while (isxdigit(input[i + 1])) {
            const char digit = input[++i];
            code             = code * 16 + (unsigned)(isdigit(digit) ? digit - '0' : tolower(digit) - 'a' + 10);
            digits++;
            if (code > 0xFF) {
                return summa_make_error("summa_scheme_read_escape - \\x escape is out of byte range");
            }
        }
        if (digits == 0 || input[i + 1] != ';') {
            return summa_make_error("summa_scheme_read_escape - \\x escape wants hex digits then ';'");
        }
        i++; /* The ';' terminator. */
        if (code == 0) {
            /* Tokens are C strings underneath, so an embedded NUL would
             * truncate everything after it. */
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

/* Reads one atom -- a number, symbol, boolean, character or string. `input`
 * must start on the atom's first character, since skipping atmosphere is the
 * caller's job, and `*rest` is left on the first character the atom did not
 * consume. `*rest` is untouched on error. */
static SummaSchemeError summa_scheme_read_atom(const char* input, const char** rest, SummaSchemeValue* out) {
    /* `token` is owned for the whole function, so nothing here returns
     * directly -- a bare `return` leaks it. Every exit sets `err` and jumps to
     * `cleanup`, which frees the token and returns. `err` starts out
     * successful and is only ever assigned on failure, so a success path just
     * fills in `*out` and jumps. */
    SummaSchemeError    err   = summa_success();
    char                c     = '\0';
    size_t              i     = 0;
    SummaSchemeReadMode mode  = SummaSchemeReadModeInitial;
    SummaString         token = summa_string_make_empty();
    for (c = input[0]; c; c = input[++i]) {
        /* Whatever follows `#\` is data, however much it looks like
         * punctuation: `#\(` and `#\;` are characters. */
        const bool after_character_prefix = token->length == 2 && token->value[0] == '#' && token->value[1] == '\\';
        /* Nothing delimits an atom at its first character -- a leading `"`
         * opens a string rather than ending an empty token. */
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
                if (isdigit(c)) {
                    mode = SummaSchemeReadModeInteger;
                } else if (!iscntrl(c)) {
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
                if (isdigit(c)) {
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
                if (isdigit(c)) {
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
            switch (c) {
            default: {
                if (isdigit(c)) {
                    mode = SummaSchemeReadModeFloating;
                    break;
                }
                err = summa_make_error("summa_scheme_read - SummaSchemeReadModePeriod character not yet handled");
                goto cleanup;
            }
            }
        } break;
        case SummaSchemeReadModeInteger: {
            switch (c) {
            case '.': {
                mode = SummaSchemeReadModeFloating;
            } break;
            default: {
                if (isdigit(c)) {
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
                if (isdigit(c)) {
                    break;
                }
                err = summa_make_error("summa_scheme_read - SummaSchemeReadModeFloating character not yet handled");
                goto cleanup;
            }
            }
        } break;
        case SummaSchemeReadModeSymbol: {
            // No-op
            break;
        }
        case SummaSchemeReadModeString: {
            switch (c) {
            case '\\': {
                /* The escape is translated, not pushed verbatim, so `\n` in
                 * the source becomes one newline byte in the string. */
                const char* escape_rest = nullptr;
                err                     = summa_scheme_read_escape(input + i, &escape_rest, &c);
                if (err.had) {
                    goto cleanup;
                }
                /* Leave `i` on the escape's last character so the loop's `++i`
                 * steps to whatever follows it. */
                i = (size_t)(escape_rest - input) - 1;
            } break;
            case '"': {
                /* Step past the closing quote so `rest` resumes after it
                 * rather than on it. */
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
    // summa_scheme_read_handle_token_finish:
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
        if (token->value[0] == '#') { // Special object parsing
            if (token->length == 2) { // Boolean parsing
                if (strncmp(token->value, SUMMA_SCHEME_TRUE, 2) == 0) {
                    *out = summa_make_scheme_boolean(true);
                    goto cleanup;
                } else if (strncmp(token->value, SUMMA_SCHEME_FALSE, 2) == 0) {
                    *out = summa_make_scheme_boolean(false);
                    goto cleanup;
                }
            } else if (token->value[1] == '\\') { // Character parsing
                if (token->length == 3) {         // Normal character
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

/* Reads datums up to the closing paren, which is the shared body of a list and
 * a vector. `input` starts just past the opening bracket. */
static SummaSchemeError summa_scheme_read_sequence(const char* input, const char** rest, SummaList* out, size_t depth);

/* Reads one datum. `kind` reports what was found, since a `)` and an exhausted
 * input are both ordinary outcomes one frame down and errors at the top. */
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
        SummaList        items = nullptr;
        SummaSchemeError err   = summa_scheme_read_sequence(cursor + 1, &cursor, &items, depth + 1);
        if (err.had) {
            return err;
        }
        *out = summa_make_scheme_list(items);
    } break;
    case '\'': {
        /* `'x` expands to `(quote x)` here, so the shorthand never reaches the
         * evaluator as a form of its own. */
        SummaSchemeValue         quoted      = {};
        SummaSchemeReadDatumKind quoted_kind = SummaSchemeReadDatumValue;
        SummaSchemeError         err = summa_scheme_read_datum(cursor + 1, &cursor, &quoted, &quoted_kind, depth + 1);
        if (err.had) {
            return err;
        }
        if (quoted_kind != SummaSchemeReadDatumValue) {
            return summa_make_error("summa_scheme_read - quote has nothing to quote");
        }
        const SummaList form = summa_scheme_list_make_with_capacity(2);
        summa_list_push(form, &summa_make_scheme_symbol("quote"));
        summa_list_push(form, &quoted);
        *out = summa_make_scheme_list(form);
    } break;
    default: {
        /* `#` starts a vector only when a bracket follows; otherwise it is the
         * first character of `#t`, `#f` or `#\c`. */
        if (cursor[0] == '#' && cursor[1] == '(') {
            SummaList        items = nullptr;
            SummaSchemeError err   = summa_scheme_read_sequence(cursor + 2, &cursor, &items, depth + 1);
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
summa_scheme_read_sequence(const char* input, const char** rest, SummaList* out, size_t depth) {
    /* `items` is owned until it is handed over, so the error paths unwind it
     * along with every datum already pushed into it. */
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
    items = nullptr; /* Handed to the caller; no longer ours to free. */
    if (rest) {
        *rest = cursor;
    }
cleanup:
    summa_scheme_list_release(items);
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

    /* Nothing else in the grammar can start with `)`, so one sitting where the
     * next datum would go is unbalanced no matter what preceded it. Caught
     * here rather than left for the next call, so `(1))` fails as a whole. */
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

/* Renders a value short enough to sit inside an error message. Atoms print
 * themselves; the containers name their type rather than dumping their
 * contents, since the operator is what the reader needs to see. */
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
    case SummaSchemeListType: {
        snprintf(buffer, size, "a list");
    } break;
    case SummaSchemeProcedureType: {
        snprintf(buffer, size, "#<procedure %s>", value->value.procedure.name->value);
    } break;
    case SummaSchemeStringType: {
        snprintf(buffer, size, "\"%s\"", value->value.string.value->value);
    } break;
    case SummaSchemeSymbolType: {
        snprintf(buffer, size, "%s", value->value.symbol.value->value);
    } break;
    case SummaSchemeSyntaxType: {
        snprintf(buffer, size, "#<syntax %s>", value->value.syntax.name->value);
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

static SummaSchemeError summa_scheme_macro_expand(SummaSchemeSyntax syntax, SummaList form, SummaSchemeValue* out);

static SummaSchemeError
summa_scheme_evaluate_inner(const SummaSchemeEnvironment env, const SummaSchemeValue in, SummaSchemeValue* out);

/* Every *non-tail* recursion re-enters here, so the depth guard is written
 * once. A tail call never gets this far -- it loops inside
 * `summa_scheme_evaluate_inner` and costs no depth. */
SummaSchemeError
summa_scheme_evaluate(const SummaSchemeEnvironment env, const SummaSchemeValue in, SummaSchemeValue* out) {
    if (!out) {
        return summa_make_error("summa_scheme_evaluate - Out file was null");
    }
    /* Seeded before anything can fail, so every path out has written *out and
     * no error path has to remember to. */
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

/* One step: either the answer, or the expression the trampoline goes round
 * again with. Nothing here recurses in tail position. */
static SummaSchemeError summa_scheme_evaluate_step(const SummaSchemeEnvironment env,
                                                   const SummaSchemeValue*      in,
                                                   SummaSchemeValue*            out,
                                                   SummaSchemeStep*             step) {
    switch (in->type) {
    case SummaSchemeBooleanType: {
        *out = summa_make_scheme_boolean(in->value.boolean.value);
    } break;
    case SummaSchemeCharacterType: {
        *out = summa_make_scheme_character(in->value.character.value);
    } break;
    case SummaSchemeFloatingType: {
        *out = summa_make_scheme_floating(in->value.floating.value);
    } break;
    case SummaSchemeIntegerType: {
        *out = summa_make_scheme_integer(in->value.integer.value);
    } break;
    case SummaSchemeListType: {
        /* A list in evaluated position is a combination, never data. `(1 2 3)`
         * is an error, and the way to get the list itself is to quote it. */
        const SummaList form = in->value.list.value;
        if (!form || form->length == 0) {
            return summa_make_error("Illegal empty combination: ()");
        }

        if (form->value[0].type == SummaSchemeSymbolType) {
            /* Ahead of the binding lookup, deliberately. `if` routed through
             * the application path would evaluate both branches and turn every
             * recursive base case into a loop. */
            const SummaSchemeSpecialFormFn special =
                summa_scheme_special_form_lookup(form->value[0].value.symbol.value);
            if (special) {
                return special(env, form, out, step);
            }

            /* Resolved through the binding rather than by evaluating the
             * symbol, which would deep-copy the procedure on every call. */
            SummaSchemeBinding     head;
            SummaSchemeEnvironment owner = nullptr;
            const SummaSchemeError lookup =
                summa_scheme_environment_get_owner(env, form->value[0].value.symbol.value, &head, &owner);
            if (lookup.had) {
                return lookup;
            }
            if (head.value.type == SummaSchemeSyntaxType) {
                SummaSchemeValue       expanded = {};
                const SummaSchemeError exp_err  = summa_scheme_macro_expand(head.value.value.syntax, form, &expanded);
                if (exp_err.had) {
                    return exp_err;
                }
                step->kind          = SummaSchemeStepTail;
                step->expression    = nullptr;
                step->environment   = summa_scheme_environment_acquire(env);
                step->enters_body   = true;
                step->body_owner    = nullptr;
                step->body_operator = expanded;
                return summa_success();
            }
            if (head.value.type != SummaSchemeProcedureType) {
                return summa_scheme_wrong_type_to_apply(&head.value);
            }

            /* Retained across the call, because the call may be a tail call and
             * the trampoline is about to release the frame this binding lives
             * in -- which would free the very body it is about to run. A
             * refcount bump, not a copy of the body. */
            const SummaSchemeEnvironment holder = summa_scheme_environment_acquire(owner);
            const SummaSchemeError       err    = summa_scheme_apply(env, head.value.value.procedure, form, out, step);
            if (!err.had && step->kind == SummaSchemeStepTail) {
                step->enters_body = true;
                step->body_owner  = holder;
            } else {
                summa_scheme_environment_release(holder);
            }
            return err;
        }

        /* Any other operator is an expression: `((lambda (x) x) 1)`, and also
         * `(1 2 3)`, where the 1 evaluates to itself and then fails to apply.
         * The operator is not a tail position, so this one recurses. */
        SummaSchemeValue operator_value;
        SummaSchemeError err = summa_scheme_evaluate(env, form->value[0], &operator_value);
        if (err.had) {
            return err;
        }
        if (operator_value.type != SummaSchemeProcedureType) {
            err = summa_scheme_wrong_type_to_apply(&operator_value);
            summa_scheme_value_free(&operator_value);
            return err;
        }
        err = summa_scheme_apply(env, operator_value.value.procedure, form, out, step);
        if (!err.had && step->kind == SummaSchemeStepTail) {
            /* No binding owns this one, so the value itself is what holds the
             * body up. Moved into the step rather than freed. */
            step->enters_body   = true;
            step->body_operator = operator_value;
        } else {
            summa_scheme_value_free(&operator_value);
        }
        return err;
    } break;
    case SummaSchemeProcedureType: {
        return summa_scheme_value_copy(out, in);
    } break;
    case SummaSchemeStringType: {
        /* Self-evaluating, and now a retain rather than a second copy of the
         * characters -- the same move the vector arm below already made. */
        return summa_scheme_value_copy(out, in);
    }
    case SummaSchemeSymbolType: {
        /* A symbol in evaluated position is a variable reference, so an unbound
         * one is an error rather than a value. Quoting is what yields the
         * symbol itself. */
        SummaSchemeBinding     binding;
        const SummaSchemeError err = summa_scheme_environment_get(env, in->value.symbol, &binding);
        if (err.had) {
            return err;
        }
        /* A copy the caller owns; the binding's value stays the environment's. */
        return summa_scheme_value_copy(out, &binding.value);
    } break;
    case SummaSchemeSyntaxType: {
        return summa_scheme_value_copy(out, in);
    } break;
    case SummaSchemeVectorType: {
        /* Self-evaluating, unlike a list. */
        return summa_scheme_value_copy(out, in);
    } break;
    default: {
        return summa_make_error("summa_scheme_evaluate - Invalid in type");
    }
    }

    return summa_success();
}

/* The trampoline. A step that lands in tail position hands back
 * (environment, expression) instead of recursing, and this loops with them --
 * so a tail call costs one iteration here rather than a C frame, and a tail
 * loop runs forever without growing the stack.
 *
 * Three references are held across an iteration, and the order they are swapped
 * in is the whole correctness argument:
 *
 * - `environment` is where the next expression is evaluated. Every step hands
 *   back a reference of its own, so the frame being left is released *after*
 *   the one replacing it is in hand.
 * - `body_owner` and `body_value` keep the expression itself alive. It is
 *   borrowed -- a pointer into some procedure's body -- and the frame this loop
 *   is releasing may be that body's only owner. See `SummaSchemeStep`.
 *
 * Nothing accumulates: one reference in, one out, per iteration. A million-step
 * tail loop leaves the live environment count exactly where it found it. */
static SummaSchemeError
summa_scheme_evaluate_inner(const SummaSchemeEnvironment env, const SummaSchemeValue in, SummaSchemeValue* out) {
    const SummaSchemeValue* expression  = &in;
    SummaSchemeEnvironment  environment = summa_scheme_environment_acquire(env);
    SummaSchemeEnvironment  body_owner  = nullptr;
    SummaSchemeValue        body_value  = {};
    SummaSchemeError        err         = summa_success();
    size_t                  macro_steps = 0;

    for (;;) {
        SummaSchemeStep step = summa_scheme_step_value();

        err = summa_scheme_evaluate_step(environment, expression, out, &step);
        if (err.had || step.kind == SummaSchemeStepValue) {
            summa_scheme_step_release(&step);
            break;
        }

        if (step.enters_body) {
            /* The step already acquired what replaces these, so releasing them
             * here cannot pull the new body out from under itself. */
            summa_scheme_environment_release(body_owner);
            summa_scheme_value_free(&body_value);
            body_owner = step.body_owner;
            body_value = step.body_operator;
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
    summa_scheme_environment_release(body_owner);
    summa_scheme_value_free(&body_value);
    return err;
}

static SummaSchemeError summa_scheme_print_styled(const SummaSchemeValue value, FILE* out, bool readable);

SummaSchemeError summa_scheme_print(const SummaSchemeValue value, FILE* out) {
    return summa_scheme_print_styled(value, out, true);
}

SummaSchemeError summa_scheme_display(const SummaSchemeValue value, FILE* out) {
    return summa_scheme_print_styled(value, out, false);
}

static SummaSchemeError summa_scheme_print_styled(const SummaSchemeValue value, FILE* out, bool readable) {
    if (!out) {
        return summa_make_error("summa_scheme_print - Out file was null");
    }

    switch (value.type) {
    case SummaSchemeBooleanType: {
        SummaSchemeBoolean val = value.value.boolean;
        if (val.value) {
            fprintf(out, SUMMA_SCHEME_TRUE);
        } else {
            fprintf(out, SUMMA_SCHEME_FALSE);
        }
    } break;
    case SummaSchemeCharacterType: {
        const SummaSchemeCharacter val = value.value.character;
        if (!readable) {
            /* `display` puts the character itself in the stream -- writing a
             * newline means a line break, not the six letters of its name. */
            fprintf(out, "%c", val.value);
            break;
        }
        /* `write` has to read back, and the three the reader spells by name
         * are exactly the three whose glyph would not survive the round trip.
         * R7RS names more of them -- `#\null`, `#\return`, `#\alarm`,
         * `#\delete` -- but summa_scheme_read_atom accepts only these, so
         * emitting the others would produce source it could not read. */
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
        SummaSchemeFloating val = value.value.floating;
        fprintf(out, "%f", val.value);
    } break;
    case SummaSchemeIntegerType: {
        SummaSchemeInteger val = value.value.integer;
        fprintf(out, "%" PRId64, val.value);
    } break;
    case SummaSchemeListType: {
        SummaSchemeList val = value.value.list;
        fprintf(out, "(");
        for (size_t i = 0; i < val.value->length; i++) {
            if (i != 0) {
                fprintf(out, " ");
            }
            SummaSchemeValue next_value = val.value->value[i];
            summa_scheme_print_styled(next_value, out, readable);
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
        } else if (value.value.procedure.native) {
            fprintf(out, "native");
        }
        fprintf(out, ")>");
    } break;
    case SummaSchemeStringType: {
        SummaSchemeString val = value.value.string;
        SummaString       str = val.value;
        fprintf(out, readable ? "\"%s\"" : "%s", str->value);
    } break;
    case SummaSchemeSymbolType: {
        fprintf(out, "%s", value.value.symbol.value->value);
    } break;
    case SummaSchemeSyntaxType: {
        fprintf(out, "#<syntax %s>", value.value.syntax.name->value);
    } break;
    case SummaSchemeVectorType: {
        SummaSchemeVector val = value.value.vector;
        fprintf(out, "#(");
        for (size_t i = 0; i < val.value->length; i++) {
            if (i != 0) {
                fprintf(out, " ");
            }
            SummaSchemeValue next_value = val.value->value[i];
            summa_scheme_print_styled(next_value, out, readable);
        }
        fprintf(out, ")");
    } break;
    default: {
        return summa_make_error("summa_scheme_print - Invalid value type");
    }
    }

    return summa_success();
}

#pragma region Counted payloads

/* The counter sits one header ahead of the handle, exactly as it does for an
 * environment: `ref_count` carves the payload out of the same allocation, so
 * `ref_count_as(rc, SummaList)` is `rc + 1` and this is the way back. */
static RefCount summa_scheme_list_ref(const SummaList list) {
    return (RefCount)(void*)list - 1;
}

static RefCount summa_scheme_string_ref(const SummaString string) {
    return (RefCount)(void*)string - 1;
}

/* Runs on the release that reaches zero. Reentrant, like the environment
 * destructor and for the same reason: an element may hold the last handle to a
 * list of its own. The recursion is the value's own nesting, which
 * SUMMA_SCHEME_READ_MAX_DEPTH bounds for anything that came from source. */
static void summa_scheme_list_destroy(void* payload) {
    const SummaList list = payload;
    for (size_t i = 0; i < list->length; i++) {
        summa_scheme_value_free(&list->value[i]);
    }
    /* Disposed rather than freed: the header is the payload of the block
     * ref_count is about to free, so only the element storage was ever a
     * separate allocation. */
    summa_list_dispose(list);
}

static void summa_scheme_string_destroy(void* payload) {
    summa_string_dispose((SummaString)payload);
}

SummaList summa_scheme_list_make_with_capacity(const size_t capacity) {
    const RefCount ref = ref_count_make_with_destructor(SummaList_t, summa_scheme_list_destroy);
    assert(ref);
    const SummaList list = ref_count_as(ref, SummaList);
    summa_list_init_with_capacity(list, capacity);
    return list;
}

/* Capacity zero, not SUMMA_ARRAY_DEFAULT_CAPACITY: `()` is a value programs
 * produce constantly -- every `cdr` that exhausts a list makes one -- and an
 * empty list has no business owning eight slots. The first push grows it the
 * ordinary way. */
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

SummaString summa_scheme_string_make(const char* value) {
    const RefCount ref = ref_count_make_with_destructor(SummaString_t, summa_scheme_string_destroy);
    assert(ref);
    const SummaString string = ref_count_as(ref, SummaString);
    summa_string_init(string, value);
    return string;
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

size_t summa_scheme_list_ref_count(const SummaList list) {
    return list ? summa_scheme_list_ref(list)->count : 0;
}

size_t summa_scheme_string_ref_count(const SummaString string) {
    return string ? summa_scheme_string_ref(string)->count : 0;
}

#pragma endregion Counted payloads

/* summa_list_copy moves elements as raw bytes, leaving the copy sharing every
 * handle inside them. These walk instead.
 *
 * Only two callers are left, and both are places a payload genuinely has to be
 * duplicated rather than shared: a procedure's body, which is not counted, and
 * `list`, whose whole job is to build a new one out of its operands. Copying a
 * *value* stopped walking anything when payloads became counted.
 *
 * The length is known before the first element is copied, so the destination is
 * one exact allocation. */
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

/* The same, into a payload a value can hold. */
static SummaList summa_scheme_list_copy_deep_counted(const SummaList src) {
    if (!src) {
        return nullptr;
    }
    const SummaList dest = summa_scheme_list_make_with_capacity(src->length);
    summa_scheme_list_copy_elements(dest, src);
    return dest;
}

/* Shallow, unlike its list counterpart, and that is what interning bought: a
 * parameter name is a pointer into the intern table, so copying a procedure's
 * parameter list copies pointers rather than allocating a string per name. */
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

/* The control build the measurement needed, and the only thing it changes is
 * whether a payload is shared or duplicated. Everything else -- the counter in
 * front of every payload, the allocation shape, the call graph -- is identical,
 * because a freshly built payload starts at a count of one and the release in
 * summa_scheme_value_free reclaims it either way. Defining this makes copying a
 * value walk it again, which is what the evaluator did before #40.
 *
 * Not a supported configuration. It exists so a benchmark can answer "is this
 * the sharing, or is it the compiler?" without comparing two different
 * binaries' worth of code. */
#ifdef SUMMA_SCHEME_COPY_PAYLOADS
#define SUMMA_SCHEME_LIST_SHARE(src) summa_scheme_list_copy_deep_counted(src)
#define SUMMA_SCHEME_STRING_SHARE(src) summa_scheme_string_make((src)->value)
#else
#define SUMMA_SCHEME_LIST_SHARE(src) summa_scheme_list_retain(src)
#define SUMMA_SCHEME_STRING_SHARE(src) summa_scheme_string_retain(src)
#endif

SummaSchemeError summa_scheme_value_copy(SummaSchemeValue* dest, const SummaSchemeValue* src) {
    SummaSchemeValueType type = src->type;
    dest->type                = type;
    switch (type) {
    case SummaSchemeBooleanType: {
        dest->value = src->value;
    } break;
    case SummaSchemeCharacterType: {
        dest->value = src->value;
    } break;
    case SummaSchemeFloatingType: {
        dest->value = src->value;
    } break;
    case SummaSchemeIntegerType: {
        dest->value = src->value;
    } break;
    case SummaSchemeListType: {
        /* One counter increment, whatever the list's length. This is the whole
         * of #40: a variable reference used to walk and reallocate the value it
         * named, once per mention. */
        dest->value.list.value = SUMMA_SCHEME_LIST_SHARE(src->value.list.value);
    } break;
    case SummaSchemeProcedureType: {
        /* dest's handles are whatever the caller happened to have there, so
         * each one is built fresh before being copied into -- the same shape
         * the list and vector branches use. A procedure may legitimately carry
         * no bindings or no body, and a null handle stays null. */
        dest->value.procedure.name            = src->value.procedure.name; /* Interned; borrowed. */
        dest->value.procedure.bindings        = nullptr;
        dest->value.procedure.body            = nullptr;
        dest->value.procedure.native          = src->value.procedure.native;
        dest->value.procedure.native_userdata = src->value.procedure.native_userdata;
        /* Retained: the copy is another thing pointing at that environment, and
         * the count is what keeps the environment there for it. Released again
         * by summa_scheme_value_free -- the two are the counted edge set, and
         * summa_scheme_environment_for_each_edge has to enumerate exactly it. */
        dest->value.procedure.closure = summa_scheme_environment_acquire(src->value.procedure.closure);
        if (src->value.procedure.bindings) {
            dest->value.procedure.bindings = summa_scheme_symbol_list_copy(src->value.procedure.bindings);
        }
        if (src->value.procedure.body) {
            dest->value.procedure.body = summa_scheme_list_copy_deep(src->value.procedure.body);
        }
    } break;
    case SummaSchemeStringType: {
        dest->value.string.value = SUMMA_SCHEME_STRING_SHARE(src->value.string.value);
    } break;
    case SummaSchemeSymbolType: {
        /* Interned, so the copy is the pointer. Nothing to allocate here and
         * nothing for summa_scheme_value_free to give back. */
        dest->value.symbol.value = src->value.symbol.value;
    } break;
    case SummaSchemeSyntaxType: {
        dest->value.syntax.name      = src->value.syntax.name;
        dest->value.syntax.literals  = summa_scheme_symbol_list_copy(src->value.syntax.literals);
        dest->value.syntax.patterns  = summa_scheme_list_copy_deep(src->value.syntax.patterns);
        dest->value.syntax.templates = summa_scheme_list_copy_deep(src->value.syntax.templates);
    } break;
    case SummaSchemeVectorType: {
        dest->value.vector.value = SUMMA_SCHEME_LIST_SHARE(src->value.vector.value);
    } break;
    default: {
        return summa_make_error("summa_scheme_value_copy - Invalid scheme type provided");
    } break;
    }

    return summa_success();
}

/* Releases a handle and nulls it, so a double free through the same value is a
 * no-op rather than a crash. The name is older than the counting: for the three
 * counted payloads `free_fn` gives back one reference, and the free is whatever
 * the last one triggers. */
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
    case SummaSchemeIntegerType: {
        /* Stored inline in the union; nothing was allocated. */
    } break;
    case SummaSchemeSymbolType: {
        /* The name is the intern table's, for the life of the process. A value
         * naming it borrowed it, so there is nothing to give back -- the
         * mirror of summa_scheme_value_copy's symbol case. */
    } break;
    case SummaSchemeListType: {
        SUMMA_SCHEME_FREE_HANDLE(value->value.list.value, summa_scheme_list_release);
    } break;
    case SummaSchemeProcedureType: {
        /* A procedure can carry no bindings or no body, so each handle is
         * checked before release. `closure` is one of them: the procedure held
         * a reference from the moment it was made or copied, and this gives it
         * back. An environment tearing itself down has already nulled the slot
         * through summa_scheme_environment_for_each_edge, so that path releases
         * it once rather than twice.
         *
         * `name` is interned and so is every entry of `bindings`, which is why
         * only the list itself is freed and the name is not touched at all. */
        SUMMA_SCHEME_FREE_HANDLE(value->value.procedure.closure, summa_scheme_environment_release);
        SUMMA_SCHEME_FREE_HANDLE(value->value.procedure.bindings, summa_symbol_list_free);
        SUMMA_SCHEME_FREE_HANDLE(value->value.procedure.body, summa_scheme_list_free_deep);
    } break;
    case SummaSchemeStringType: {
        SUMMA_SCHEME_FREE_HANDLE(value->value.string.value, summa_scheme_string_release);
    } break;
    case SummaSchemeSyntaxType: {
        SUMMA_SCHEME_FREE_HANDLE(value->value.syntax.literals, summa_symbol_list_free);
        SUMMA_SCHEME_FREE_HANDLE(value->value.syntax.patterns, summa_scheme_list_free_deep);
        SUMMA_SCHEME_FREE_HANDLE(value->value.syntax.templates, summa_scheme_list_free_deep);
    } break;
    case SummaSchemeVectorType: {
        SUMMA_SCHEME_FREE_HANDLE(value->value.vector.value, summa_scheme_list_release);
    } break;
    }
}

bool summa_scheme_value_equals(const SummaSchemeValue* left, const SummaSchemeValue* right) {
    if (left == right) {
        return true;
    }
    if (left == nullptr || right == nullptr) {
        return false;
    }
    if (left->type != right->type) {
        return false;
    }
    const SummaSchemeValueType type = left->type;
    switch (type) {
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
    case SummaSchemeListType: {
        SummaList left_list  = left->value.list.value;
        SummaList right_list = right->value.list.value;
        if (left_list->length != right_list->length) {
            return false;
        }
        for (size_t i = 0; i < left_list->length; i++) {
            if (!summa_scheme_value_equals(left_list->value + i, right_list->value + i)) {
                return false;
            }
        }
        return true;
    }
    case SummaSchemeProcedureType: {
        return left->value.procedure.name == right->value.procedure.name &&
               left->value.procedure.native == right->value.procedure.native &&
               left->value.procedure.native_userdata == right->value.procedure.native_userdata;
    }
    case SummaSchemeStringType: {
        /* Strings are values rather than names, so this one stays a compare of
         * contents: `(string-ref s 0)` builds them at runtime and two equal
         * strings are two allocations. */
        return summa_string_cmp(left->value.string.value, right->value.string.value) == 0;
    }
    case SummaSchemeSymbolType: {
        /* Interning is what makes this a pointer compare. Two symbols are the
         * same symbol exactly when they name the same record. */
        return left->value.symbol.value == right->value.symbol.value;
    }
    case SummaSchemeSyntaxType: {
        return left->value.syntax.name == right->value.syntax.name &&
               left->value.syntax.patterns == right->value.syntax.patterns &&
               left->value.syntax.templates == right->value.syntax.templates;
    }
    case SummaSchemeVectorType: {
        SummaList leftVector  = left->value.vector.value;
        SummaList rightVector = right->value.vector.value;
        if (leftVector->length != rightVector->length) {
            return false;
        }
        for (size_t i = 0; i < leftVector->length; i++) {
            if (!summa_scheme_value_equals(leftVector->value + i, rightVector->value + i)) {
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

#pragma region Environment lifetime

SUMMA_ARRAY_GENERATE_TYPE(SummaSchemeEnvironmentList, environment_list, SummaSchemeEnvironment)

/* ── The counted edge set ──────────────────────────────────────────────────
 *
 * An environment's outgoing references to other environments are its `parent`
 * and the `closure` of every procedure its bindings can reach -- including
 * procedures nested inside a bound list or vector, and inside another
 * procedure's body, because summa_scheme_value_copy acquires those too.
 *
 * Exactly one function walks that set, and both sides of the design call it.
 * Teardown releases what it enumerates; the collector subtracts, marks and
 * breaks what it enumerates. That is deliberate. Trial deletion's one failure
 * mode is edge-set drift -- a reference the destructor releases but the
 * collector does not walk (or the reverse) makes the collector's arithmetic
 * wrong, and wrong arithmetic frees live data whose corruption then surfaces
 * somewhere else entirely. Two traversals that must agree will eventually stop
 * agreeing; one traversal cannot disagree with itself.
 *
 * The visitor receives the *slot*, not the value, so a visitor that releases
 * can null the slot in the same step. That is what keeps teardown from
 * double-releasing: once a closure slot is null, the ordinary
 * summa_scheme_value_free that follows has nothing left to give back.
 *
 * The invariant, stated once: a reference this enumerates is a reference
 * summa_scheme_value_copy acquired and summa_scheme_value_free would release,
 * and it enumerates each such reference exactly once. Adding a value type that
 * can carry an environment means adding it here in the same commit.
 *
 * ── What a shared payload does to that ─────────────────────────────────────
 *
 * "Exactly once" is what counted payloads put under pressure. A list holds one
 * reference to the closure of a procedure inside it, however many values name
 * that list -- so two environments binding the same list would each enumerate
 * the same single reference, and step 2 of trial deletion would subtract two
 * for a count of one. That is edge-set drift by another route, and it frees
 * live environments.
 *
 * The rule that fixes it is one line in
 * summa_scheme_counted_list_for_each_environment_edge: **descend into a payload
 * only when this is its sole handle.** A payload with one handle belongs to
 * whoever is enumerating -- nothing else can reach it, so its references are
 * theirs and counting them once is exact. A payload with more is nobody's in
 * particular, so it is not descended into at all, and the environments it
 * points at keep the references it holds. They then look held-from-outside,
 * which is the conservative answer: they are marked as roots and survive.
 *
 * What that costs is a cycle that runs through a *shared* payload -- a list
 * bound under two names, holding a procedure whose closure binds it. That one
 * is not reclaimed. It is not reachable by counting either, and the alternative
 * is making a payload a node of the collector's graph in its own right, which
 * is a larger change than #40 and wants its own issue. The two traversals stay
 * one traversal, which is the property that was worth protecting.
 *
 * The condition is stable across a pass: nothing between the subtract step and
 * the break step changes a payload's count. */
typedef void (*SummaSchemeEnvironmentEdgeFn)(SummaSchemeEnvironment* slot, void* context);

static void
summa_scheme_list_for_each_environment_edge(SummaList list, SummaSchemeEnvironmentEdgeFn visit, void* context);

static void
summa_scheme_counted_list_for_each_environment_edge(SummaList list, SummaSchemeEnvironmentEdgeFn visit, void* context);

static void summa_scheme_value_for_each_environment_edge(SummaSchemeValue*            value,
                                                         SummaSchemeEnvironmentEdgeFn visit,
                                                         void*                        context) {
    switch (value->type) {
    case SummaSchemeProcedureType: {
        visit(&value->value.procedure.closure, context);
        /* The body is the one list inside a value that is *not* counted -- a
         * procedure value owns its body outright and copying one still walks
         * it -- so it is descended into unconditionally, as it always was. */
        summa_scheme_list_for_each_environment_edge(value->value.procedure.body, visit, context);
    } break;
    case SummaSchemeListType: {
        summa_scheme_counted_list_for_each_environment_edge(value->value.list.value, visit, context);
    } break;
    case SummaSchemeVectorType: {
        summa_scheme_counted_list_for_each_environment_edge(value->value.vector.value, visit, context);
    } break;
    case SummaSchemeSyntaxType: {
        summa_scheme_list_for_each_environment_edge(value->value.syntax.patterns, visit, context);
        summa_scheme_list_for_each_environment_edge(value->value.syntax.templates, visit, context);
    } break;
    case SummaSchemeBooleanType:
    case SummaSchemeCharacterType:
    case SummaSchemeFloatingType:
    case SummaSchemeIntegerType:
    case SummaSchemeStringType:
    case SummaSchemeSymbolType: {
        /* Nothing that can point at an environment. A symbol names an interned
         * record, which is not counted and not owned, so it is not an edge. */
    } break;
    }
}

static void
summa_scheme_list_for_each_environment_edge(SummaList list, SummaSchemeEnvironmentEdgeFn visit, void* context) {
    for (size_t i = 0; list && i < list->length; i++) {
        summa_scheme_value_for_each_environment_edge(&list->value[i], visit, context);
    }
}

/* Sole handle or nothing -- see "What a shared payload does to that" above.
 * This is also what keeps teardown honest: nulling a closure slot inside a
 * payload that somebody else still holds would take that procedure's captured
 * environment away from them. */
static void summa_scheme_counted_list_for_each_environment_edge(SummaList                    list,
                                                                SummaSchemeEnvironmentEdgeFn visit,
                                                                void*                        context) {
    if (!list || summa_scheme_list_ref(list)->count != 1) {
        return;
    }
    summa_scheme_list_for_each_environment_edge(list, visit, context);
}

static void summa_scheme_environment_for_each_edge(const SummaSchemeEnvironment env,
                                                   SummaSchemeEnvironmentEdgeFn visit,
                                                   void*                        context) {
    visit(&env->parent, context);
    /* No null check on the storage: an environment being torn down has already
     * had its bindings disposed, and `dispose` leaves a zero-length array
     * behind rather than a dangling one, so this loop simply does not run. */
    for (size_t i = 0; i < env->bindings.length; i++) {
        summa_scheme_value_for_each_environment_edge(&env->bindings.value[i].value, visit, context);
    }
}

/* ── The registry ──────────────────────────────────────────────────────────
 *
 * Every live environment, in one intrusive doubly linked list. Trial deletion
 * has no roots to start from, so it starts from all of them; the list is what
 * "all of them" means, and its length is what live_count reports. Intrusive so
 * that linking and unlinking are O(1) on a path -- environment_make and the
 * destructor -- that runs once per call frame.
 *
 * Single-threaded, like SUMMA_SCHEME_DEPTH. */
static SummaSchemeEnvironment SUMMA_SCHEME_ENVIRONMENT_REGISTRY = nullptr;
static size_t                 SUMMA_SCHEME_LIVE_ENVIRONMENTS    = 0;

/* ── When collection runs ──────────────────────────────────────────────────
 *
 * A collector nobody triggers is not a collector, so there are three ways in
 * and the automatic one carries the load:
 *
 *  - summa_scheme_environment_make runs a pass once the registry reaches
 *    SUMMA_SCHEME_GC_THRESHOLD entries. Allocation is the only moment the
 *    garbage can grow, so it is the only moment worth checking, and doing it
 *    before the new environment exists keeps a half-built one out of the pass.
 *  - summa_scheme_environment_free runs one unconditionally. A program that
 *    never made 64 environments would otherwise end with its cycles still
 *    counted, and live_count would read as a leak for the rest of the process.
 *  - summa_scheme_collect_cycles is public for a host that wants a pass at a
 *    moment of its own choosing.
 *
 * Every pass retunes the threshold to twice what survived it, never below the
 * floor. A pass costs time proportional to the registry, so scaling the gap to
 * the live set keeps the amortized cost per environment constant and bounds the
 * garbage in flight to a constant factor of what is genuinely alive. Retuning
 * on every pass rather than only on the automatic ones is what lets the
 * threshold come back *down*: a program that briefly held thousands of frames
 * must not leave the next one collecting only once in thousands. The floor
 * stops a program with a handful of environments from collecting on every
 * frame. */
#define SUMMA_SCHEME_GC_MIN_THRESHOLD 64
static size_t SUMMA_SCHEME_GC_THRESHOLD = SUMMA_SCHEME_GC_MIN_THRESHOLD;
static bool   SUMMA_SCHEME_GC_RUNNING   = false;

size_t summa_scheme_environment_live_count(void) {
    return SUMMA_SCHEME_LIVE_ENVIRONMENTS;
}

/* The counter sits one header ahead of the handle: ref_count carves the payload
 * out of the same allocation, so `ref_count_as(rc, SummaSchemeEnvironment)` is
 * `rc + 1` and this is the way back. */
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

/* Give back one edge and null the slot, so whatever frees the value afterwards
 * sees nothing left to release. Used by teardown and by the collector's
 * breaking step -- the same operation in both, which is the point. */
static void summa_scheme_environment_edge_release(SummaSchemeEnvironment* slot, [[maybe_unused]] void* context) {
    if (*slot) {
        const SummaSchemeEnvironment target = *slot;
        *slot                               = nullptr;
        summa_scheme_environment_release(target);
    }
}

/* ref_count runs this on the release that reaches zero, on the payload rather
 * than the header. Reentrant by design: releasing the parent, or a binding
 * holding the last reference to some other environment, lands back here for
 * that one. The recursion is the program's own environment chain, which the
 * evaluator's depth guard already bounds. */
static void summa_scheme_environment_destroy(void* payload) {
    const SummaSchemeEnvironment env = payload;

    if (env->registry_previous) {
        env->registry_previous->registry_next = env->registry_next;
    } else {
        SUMMA_SCHEME_ENVIRONMENT_REGISTRY = env->registry_next;
    }
    if (env->registry_next) {
        env->registry_next->registry_previous = env->registry_previous;
    }
    env->registry_previous = nullptr;
    env->registry_next     = nullptr;
    SUMMA_SCHEME_LIVE_ENVIRONMENTS--;

    /* Every outgoing reference, through the one enumeration the collector also
     * uses -- released and nulled before anything below can free the value it
     * was reached through. */
    summa_scheme_environment_for_each_edge(env, summa_scheme_environment_edge_release, nullptr);

    /* The value only: a binding's name is interned, so the environment never
     * owned it. */
    for (size_t i = 0; i < env->bindings.length; i++) {
        summa_scheme_value_free(&env->bindings.value[i].value);
    }
    /* Disposed rather than freed: the header is a field of this environment, so
     * only the element storage was ever its own allocation. */
    summa_binding_list_dispose(&env->bindings);
    /* The block itself is ref_count's to free, immediately after this returns. */
}

static void summa_scheme_environment_collect_if_due(void);

SummaSchemeEnvironment summa_scheme_environment_make(SummaSchemeEnvironment parent) {
    return summa_scheme_environment_make_with_capacity(parent, 0);
}

SummaSchemeEnvironment summa_scheme_environment_make_with_capacity(SummaSchemeEnvironment parent, const size_t count) {
    /* Ahead of the allocation rather than after it, so the new environment is
     * never a half-built candidate. Everything a caller is holding at this
     * point is holding a count, which is what makes it a root the pass cannot
     * take away. */
    summa_scheme_environment_collect_if_due();

    const RefCount ref =
        ref_count_make_with_destructor(struct SummaSchemeEnvironment_t, summa_scheme_environment_destroy);
    assert(ref);
    const SummaSchemeEnvironment env = ref_count_as(ref, SummaSchemeEnvironment);

    /* Exactly `count` slots, in one allocation -- and none at all for a frame
     * that binds nothing, which is what a call to a nullary procedure is. The
     * header itself is already here, inside the block ref_count just handed
     * back, so this is the frame's second and last allocation. */
    summa_binding_list_init_with_capacity(&env->bindings, count);
    env->parent      = summa_scheme_environment_acquire(parent);
    env->trial_count = 0;
    env->reachable   = false;

    env->registry_previous = nullptr;
    env->registry_next     = SUMMA_SCHEME_ENVIRONMENT_REGISTRY;
    if (env->registry_next) {
        env->registry_next->registry_previous = env;
    }
    SUMMA_SCHEME_ENVIRONMENT_REGISTRY = env;
    SUMMA_SCHEME_LIVE_ENVIRONMENTS++;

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

/* ── Trial deletion ────────────────────────────────────────────────────────
 *
 * Counting reclaims everything except a cycle, and closures make cycles the
 * moment a procedure is bound into the frame it closes over -- `letrec`, an
 * internal `define`, a top-level recursive `define`. This is what reclaims
 * those.
 *
 * Mark-and-sweep is not an option here: it needs root enumeration, and the
 * roots are `SummaSchemeEnvironment` values held in C locals across
 * summa_scheme_evaluate_inner, summa_scheme_let, summa_scheme_procedure_frame
 * and summa_scheme_apply, where no collector can see them. Trial deletion needs
 * no roots. It works from the counts:
 *
 *   1. give every live environment a trial count equal to its real one;
 *   2. subtract one for every reference held by another live environment;
 *   3. whatever still has a trial count left is held from outside the registry
 *      -- a C local, or a value in flight -- so it is a root. Mark it, and
 *      everything reachable from it, as live;
 *   4. the unmarked remainder was alive only because it pointed at itself.
 *
 * Step 3 is not optional. A call frame reached only from a root's parent chain
 * has every one of its references subtracted in step 2, and would be collected
 * out from under the evaluator without the marking pass to put it back.
 *
 * Collecting is CPython's clearing step: hold a reference on each condemned
 * environment, break every edge out of the condemned set, then let go. Holding
 * first is what makes the breaking safe in any order. An environment outside
 * the condemned set can lose references here but cannot reach zero -- if the
 * condemned held its last reference, it would not have been marked. */

static void summa_scheme_environment_edge_subtract(SummaSchemeEnvironment* slot, [[maybe_unused]] void* context) {
    if (*slot) {
        /* An edge with no count behind it is edge-set drift -- the enumeration
         * and the counting have stopped agreeing, and the arithmetic below is
         * no longer sound. */
        assert((*slot)->trial_count > 0);
        (*slot)->trial_count--;
    }
}

static void summa_scheme_environment_edge_mark(SummaSchemeEnvironment* slot, void* context) {
    const SummaSchemeEnvironmentList worklist = context;
    if (*slot && !(*slot)->reachable) {
        (*slot)->reachable = true;
        summa_environment_list_push(worklist, slot);
    }
}

size_t summa_scheme_collect_cycles(void) {
    /* A destructor reached from the breaking step must not start a second pass
     * over a registry the first one is in the middle of. */
    if (SUMMA_SCHEME_GC_RUNNING) {
        return 0;
    }
    SUMMA_SCHEME_GC_RUNNING = true;

    for (SummaSchemeEnvironment env = SUMMA_SCHEME_ENVIRONMENT_REGISTRY; env; env = env->registry_next) {
        env->trial_count = summa_scheme_environment_ref(env)->count;
        env->reachable   = false;
    }
    for (SummaSchemeEnvironment env = SUMMA_SCHEME_ENVIRONMENT_REGISTRY; env; env = env->registry_next) {
        summa_scheme_environment_for_each_edge(env, summa_scheme_environment_edge_subtract, nullptr);
    }

    /* Iterated by index rather than popped, so pushes made while marking are
     * picked up and `value` is re-read after a growth reallocates it. */
    const SummaSchemeEnvironmentList worklist = summa_environment_list_make_empty();
    for (SummaSchemeEnvironment env = SUMMA_SCHEME_ENVIRONMENT_REGISTRY; env; env = env->registry_next) {
        if (env->trial_count > 0 && !env->reachable) {
            env->reachable = true;
            summa_environment_list_push(worklist, &env);
        }
    }
    for (size_t i = 0; i < worklist->length; i++) {
        summa_scheme_environment_for_each_edge(worklist->value[i], summa_scheme_environment_edge_mark, worklist);
    }
    summa_environment_list_free(worklist);

    const SummaSchemeEnvironmentList condemned = summa_environment_list_make_empty();
    for (SummaSchemeEnvironment env = SUMMA_SCHEME_ENVIRONMENT_REGISTRY; env; env = env->registry_next) {
        if (!env->reachable) {
            summa_scheme_environment_acquire(env);
            summa_environment_list_push(condemned, &env);
        }
    }
    for (size_t i = 0; i < condemned->length; i++) {
        summa_scheme_environment_for_each_edge(condemned->value[i], summa_scheme_environment_edge_release, nullptr);
    }
    const size_t collected = condemned->length;
    for (size_t i = 0; i < collected; i++) {
        summa_scheme_environment_release(condemned->value[i]);
    }
    summa_environment_list_free(condemned);

    const size_t next         = SUMMA_SCHEME_LIVE_ENVIRONMENTS * 2;
    SUMMA_SCHEME_GC_THRESHOLD = next > SUMMA_SCHEME_GC_MIN_THRESHOLD ? next : (size_t)SUMMA_SCHEME_GC_MIN_THRESHOLD;

    SUMMA_SCHEME_GC_RUNNING = false;
    return collected;
}

static void summa_scheme_environment_collect_if_due(void) {
    if (SUMMA_SCHEME_LIVE_ENVIRONMENTS >= SUMMA_SCHEME_GC_THRESHOLD) {
        summa_scheme_collect_cycles();
    }
}

#pragma endregion Environment lifetime

/* The table lives with the builtins; this only needs the names. */
static size_t                summa_scheme_builtin_count(void);
static SummaSchemeSymbolName summa_scheme_builtin_symbol(size_t index);

void summa_scheme_environment_init_global(SummaSchemeEnvironment env) {
    /* The builtin names are interned by this, and the dispatch below compares
     * against them by pointer. */
    summa_scheme_symbols_ensure();

    /* The one frame whose size is learned after it is made -- the caller hands
     * in an environment and this fills it. Exactly the builtins, in one
     * allocation; anything a program goes on to `define` at the top level grows
     * it the ordinary way. */
    summa_scheme_environment_reserve(env, summa_scheme_builtin_count());

    const SummaSchemeBindingList bindings = &env->bindings;
    for (size_t i = 0; i < summa_scheme_builtin_count(); i++) {
        /* The binding's name and the procedure's name are now deliberately the
         * *same* record. They used to be separate strings so that freeing one
         * did not free the other; an interned name is freed by nobody. */
        const SummaSchemeSymbolName name = summa_scheme_builtin_symbol(i);
        summa_binding_list_push(bindings,
                                &summa_scheme_binding_make(
                                    name, summa_make_scheme_procedure(name, summa_symbol_list_make_empty(), nullptr)));
    }
}

SummaSchemeError summa_scheme_environment_set(const SummaSchemeEnvironment env, SummaSchemeBinding newBinding) {
    for (size_t i = 0; i < env->bindings.length; i++) {
        /* By reference: a copy of the element would take the rebinding with it
         * when it went out of scope, leaving the environment untouched. */
        SummaSchemeBinding* binding = &env->bindings.value[i];
        if (binding->name == newBinding.name) {
            /* The old value is being replaced, so it goes before the overwrite
             * rather than after it. The incoming value is moved in rather than
             * copied. The two names are the same interned record -- there is no
             * duplicate left to release, which is what this branch used to have
             * to remember. */
            summa_scheme_value_free(&binding->value);
            binding->value = newBinding.value;
            return summa_success();
        }
    }
    /* Pushed by value: the environment takes ownership of the binding's value
     * from here on. */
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
    /* Iterative rather than recursive over the chain: the owner is what the
     * loop already has to carry, and a deep lexical nesting costs no stack.
     *
     * Still a linear scan per frame -- that is #33's to fix -- but the
     * comparison inside it is now one pointer against another rather than a
     * strcmp, so the walk pays for its length and not for its names. */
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
    snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "Unbound variable: %s", name->value);
    return summa_make_error(ERROR_MESSAGE);
}

SummaSchemeError summa_scheme_environment_assign(const SummaSchemeEnvironment env,
                                                 const SummaSchemeSymbolName  name,
                                                 SummaSchemeValue             value) {
    for (size_t i = 0; i < env->bindings.length; i++) {
        /* By reference: a copy would carry the rebinding out of scope. */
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
    /* Nothing took ownership, so `value` is still the caller's to release. */
    snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "set! - unbound variable: %s", name->value);
    return summa_make_error(ERROR_MESSAGE);
}

/* Fills a header the caller already has. The evaluator's own is a C local, so
 * the only thing a call allocates for its arguments is the element storage.
 *
 * On failure `args` holds whatever evaluated before the one that did not, and
 * disposing it is the caller's -- which is what it was going to do anyway. */
static SummaSchemeError
summa_scheme_evaluate_arguments_into(const SummaSchemeEnvironment env, const SummaList form, const SummaList args) {
    /* The operator is `form->value[0]`, so the rest of the form is the arity --
     * known before the first argument is evaluated, which is what lets this be
     * one exact allocation rather than the default eight slots plus a doubling
     * for anything wider than that. */
    summa_list_init_with_capacity(args, form->length > 0 ? form->length - 1 : 0);
    for (size_t i = 1; i < form->length; i++) {
        SummaSchemeValue arg;
        SummaSchemeError err = summa_scheme_evaluate(env, form->value[i], &arg);
        if (err.had) {
            return err;
        }
        summa_list_push(args, &arg);
    }
    return summa_success();
}

/* Frees every value still in the list and releases its storage, leaving the
 * header where it is. */
static void summa_scheme_argument_list_dispose(const SummaList args) {
    for (size_t i = 0; i < args->length; i++) {
        summa_scheme_value_free(&args->value[i]);
    }
    summa_list_dispose(args);
}

SummaSchemeError
summa_scheme_evaluate_arguments(const SummaSchemeEnvironment env, const SummaList form, SummaList* out) {
    /* A host asked for the list, so the header is heap and the host frees it.
     * The `_into` form beneath is what the evaluator calls. */
    const SummaList        args = summa_list_make_with_capacity(0);
    const SummaSchemeError err  = summa_scheme_evaluate_arguments_into(env, form, args);
    if (err.had) {
        summa_scheme_argument_list_free(args);
        *out = nullptr;
        return err;
    }
    *out = args;
    return summa_success();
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
                                           const SummaList              form,
                                           SummaSchemeValue*            out,
                                           SummaSchemeStep*             step) {
    /* The header is a local, not an allocation: an argument list is wanted for
     * exactly the length of the call that made it, which is the lifetime a C
     * local already has. Only its element storage is malloc'd. */
    SummaList_t      args = {};
    SummaSchemeError err  = summa_scheme_evaluate_arguments_into(env, form, &args);
    if (!err.had) {
        if (proc.native) {
            err = proc.native(env, &args, proc.native_userdata, out);
        } else if (!proc.body) {
            /* A builtin runs to a value here and now -- there is no body to
             * continue into, so nothing to hand back. It *borrows* the list:
             * every builtin that returns something built out of an argument
             * copies it, because the teardown below is unconditional. */
            err = summa_scheme_procedure_dispatch_global(proc, &args, out);
        } else {
            SummaSchemeEnvironment frame = nullptr;
            /* These arguments were evaluated for this call and nothing else
             * holds them, so the frame takes them rather than copying them --
             * and `args` is left empty, which is what keeps the teardown below
             * from reaching what it gave away. */
            err = summa_scheme_procedure_frame_moving(env, proc, &args, &frame);
            if (!err.had) {
                /* The body's last expression is a tail position, so the call
                 * ends here rather than nesting: the trampoline picks it up
                 * with the frame this built. `make_closure` guarantees at least
                 * one body expression, so this always yields a tail step. */
                err = summa_scheme_evaluate_sequence_tail(frame, proc.body, 0, out, step);
                /* Only this function's reference -- the step took one of its
                 * own, and so does anything the body defined. */
                summa_scheme_environment_release(frame);
            }
        }
    }
    /* Whatever the list still owns dies with the call. After a user procedure
     * that is nothing at all -- the frame took every value -- and after a
     * builtin, or after an arity failure, or after an operand that errored, it
     * is all of them. */
    summa_scheme_argument_list_dispose(&args);
    return err;
}

#pragma region Builtin procedures

/* Arguments already evaluated, one value out. Anything needing an unevaluated
 * operand is a special form, not a builtin. */
typedef SummaSchemeError (*SummaSchemeBuiltinFn)(const SummaList args, SummaSchemeValue* out);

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

/* The variadic counterpart. `-` needs one operand to negate, and a chained
 * comparison needs a pair before there is anything to compare. */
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

/* For error messages only -- what a user calling the wrong procedure needs to
 * read, not a Scheme-level type name. */
static const char* summa_scheme_type_name(SummaSchemeValueType type) {
    switch (type) {
    case SummaSchemeBooleanType: {
        return "boolean";
    }
    case SummaSchemeCharacterType: {
        return "character";
    }
    case SummaSchemeFloatingType: {
        return "floating";
    }
    case SummaSchemeIntegerType: {
        return "integer";
    }
    case SummaSchemeListType: {
        return "list";
    }
    case SummaSchemeProcedureType: {
        return "procedure";
    }
    case SummaSchemeStringType: {
        return "string";
    }
    case SummaSchemeSymbolType: {
        return "symbol";
    }
    case SummaSchemeSyntaxType: {
        return "syntax";
    }
    case SummaSchemeVectorType: {
        return "vector";
    }
    }
    return "value";
}

/* The position is named as well as the type, so a two-argument builtin says
 * which operand was wrong. One-based, the way a caller counts them. */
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

/* The common shape for a fixed-arity builtin whose operands are all one type:
 * count them, then check each. Saves every such builtin repeating both. */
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

/* One inexact operand makes the result inexact. */
static bool summa_scheme_has_floating(const SummaList args) {
    for (size_t i = 0; i < args->length; i++) {
        if (args->value[i].type == SummaSchemeFloatingType) {
            return true;
        }
    }
    return false;
}

static SummaSchemeError summa_scheme_builtin_add(const SummaList args, SummaSchemeValue* out) {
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

/* One argument negates; two or more fold left. Zero would have no identity to
 * return -- R7RS makes `(-)` an error, and so does this. */
static SummaSchemeError summa_scheme_builtin_subtract(const SummaList args, SummaSchemeValue* out) {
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

static SummaSchemeError summa_scheme_builtin_multiply(const SummaList args, SummaSchemeValue* out) {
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

/* -1, 0 or 1. Two integers are compared as integers rather than through
 * `double`, so magnitudes past 2^53 still order correctly. */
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

/* Decides one adjacent pair from its ordering -- the only thing the five
 * comparisons differ by. */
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

/* R7RS chaining: every adjacent pair must hold, so `(< 1 2 3)` is #t. Stops at
 * the first pair that fails. Two operands minimum -- a one-operand comparison
 * is vacuously true and almost certainly a mistake. */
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

static SummaSchemeError summa_scheme_builtin_numeric_equal(const SummaList args, SummaSchemeValue* out) {
    return summa_scheme_compare_chain("=", args, summa_scheme_order_equal, out);
}

static SummaSchemeError summa_scheme_builtin_less(const SummaList args, SummaSchemeValue* out) {
    return summa_scheme_compare_chain("<", args, summa_scheme_order_less, out);
}

static SummaSchemeError summa_scheme_builtin_greater(const SummaList args, SummaSchemeValue* out) {
    return summa_scheme_compare_chain(">", args, summa_scheme_order_greater, out);
}

static SummaSchemeError summa_scheme_builtin_less_equal(const SummaList args, SummaSchemeValue* out) {
    return summa_scheme_compare_chain("<=", args, summa_scheme_order_less_equal, out);
}

static SummaSchemeError summa_scheme_builtin_greater_equal(const SummaList args, SummaSchemeValue* out) {
    return summa_scheme_compare_chain(">=", args, summa_scheme_order_greater_equal, out);
}

/* Shared front end for `quotient`, `remainder` and `modulo`: two integers, a
 * nonzero divisor, and a representable result.
 *
 * R7RS admits integral floats here -- `(modulo 7.0 2)` is 1.0 -- but
 * SummaSchemeValue tracks no exactness, so an integral float is
 * indistinguishable from one that merely rounded to look integral. Nothing in
 * the euler suites wants it, so a float is rejected outright rather than
 * silently truncated. */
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
    /* INT64_MIN / -1 is +2^63, which does not fit an int64_t. C leaves both
     * `/` and `%` undefined for it rather than wrapping, and UBSan traps it in
     * CI -- so it is an error here, not a value. */
    if (dividend == INT64_MIN && divisor == -1) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - result is not representable", name);
        return summa_make_error(ERROR_MESSAGE);
    }

    *left  = dividend;
    *right = divisor;
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_quotient(const SummaList args, SummaSchemeValue* out) {
    int64_t                left  = 0;
    int64_t                right = 0;
    const SummaSchemeError err   = summa_scheme_integer_operands("quotient", args, &left, &right);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_integer(left / right);
    return summa_success();
}

/* C's `%` truncates toward zero, which is exactly `remainder`: the sign of the
 * result follows the dividend. */
static SummaSchemeError summa_scheme_builtin_remainder(const SummaList args, SummaSchemeValue* out) {
    int64_t                left  = 0;
    int64_t                right = 0;
    const SummaSchemeError err   = summa_scheme_integer_operands("remainder", args, &left, &right);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_integer(left % right);
    return summa_success();
}

/* `modulo` takes the sign of the divisor instead, so a remainder that
 * disagrees with it is pulled one divisor across. The correction cannot
 * overflow: the remainder is smaller in magnitude than the divisor and points
 * the other way, so the sum lies strictly between zero and the divisor. */
static SummaSchemeError summa_scheme_builtin_modulo(const SummaList args, SummaSchemeValue* out) {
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

static SummaSchemeError summa_scheme_builtin_is_zero(const SummaList args, SummaSchemeValue* out) {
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

/* The one place `#f` is singled out: everything else is true, so `not` gives
 * back #f for it. */
static SummaSchemeError summa_scheme_builtin_not(const SummaList args, SummaSchemeValue* out) {
    const SummaSchemeError err = summa_scheme_require_arity("not", args, 1);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_boolean(!summa_scheme_truthy(&args->value[0]));
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_string_length(const SummaList args, SummaSchemeValue* out) {
    const SummaSchemeError err = summa_scheme_require_arity_of_type("string-length", args, 1, SummaSchemeStringType);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_integer((int64_t)args->value[0].value.string.value->length);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_string_ref(const SummaList args, SummaSchemeValue* out) {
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
    /* Both bounds in one message: which index was asked for, and what the
     * string could have answered. */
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

static SummaSchemeError summa_scheme_builtin_char_to_integer(const SummaList args, SummaSchemeValue* out) {
    const SummaSchemeError err =
        summa_scheme_require_arity_of_type("char->integer", args, 1, SummaSchemeCharacterType);
    if (err.had) {
        return err;
    }
    /* Through `unsigned char`: plain `char` is signed on most targets, and a
     * byte past 127 must not come back as a negative code point. */
    *out = summa_make_scheme_integer((unsigned char)args->value[0].value.character.value);
    return summa_success();
}

/* A list value carries a null handle as readily as a zero-length one -- the
 * reader only ever builds the second, but a value assembled in C can hold the
 * first -- so both are the empty list here rather than one of them a segfault. */
static size_t summa_scheme_list_length(const SummaSchemeValue* value) {
    return value->value.list.value ? value->value.list.value->length : 0;
}

/* What `car` and `cdr` both want: one operand, a list, and not the empty one.
 * `(car '())` has no element to hand back, so it is an error rather than a
 * value -- unlike `(cdr '(1))`, whose tail is legitimately `()`. */
static SummaSchemeError summa_scheme_require_nonempty_list(const char* name, const SummaList args) {
    const SummaSchemeError err = summa_scheme_require_arity_of_type(name, args, 1, SummaSchemeListType);
    if (err.had) {
        return err;
    }
    if (summa_scheme_list_length(&args->value[0]) == 0) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - expects a non-empty list", name);
        return summa_make_error(ERROR_MESSAGE);
    }
    return summa_success();
}

/* Lists are dynamic arrays rather than cons cells, so the tail has to be a
 * list: `(cons 1 2)` is an improper pair and has no representation here.
 * Coercing it to `(1 2)` would be a different answer wearing the same name.
 *
 * Prepending is therefore a new list of length n+1, not a cell pointing at the
 * old one -- which is also what makes the result outlive the arguments. */
static SummaSchemeError summa_scheme_builtin_cons(const SummaList args, SummaSchemeValue* out) {
    const SummaSchemeError err = summa_scheme_require_arity("cons", args, 2);
    if (err.had) {
        return err;
    }
    if (args->value[1].type != SummaSchemeListType) {
        snprintf(ERROR_MESSAGE,
                 ERROR_MESSAGE_LENGTH,
                 "cons - argument 2 must be list, got %s (there are no improper pairs)",
                 summa_scheme_type_name(args->value[1].type));
        return summa_make_error(ERROR_MESSAGE);
    }

    const SummaList  tail  = args->value[1].value.list.value;
    const SummaList  items = summa_scheme_list_make_with_capacity(1 + (tail ? tail->length : 0));
    SummaSchemeValue head;
    summa_scheme_value_copy(&head, &args->value[0]);
    summa_list_push(items, &head);
    for (size_t i = 0; tail && i < tail->length; i++) {
        SummaSchemeValue element;
        summa_scheme_value_copy(&element, &tail->value[i]);
        summa_list_push(items, &element);
    }
    *out = summa_make_scheme_list(items);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_car(const SummaList args, SummaSchemeValue* out) {
    const SummaSchemeError err = summa_scheme_require_nonempty_list("car", args);
    if (err.had) {
        return err;
    }
    /* A copy, never a pointer into the argument: `summa_scheme_apply` releases
     * the argument list the instant dispatch returns. */
    return summa_scheme_value_copy(out, &args->value[0].value.list.value->value[0]);
}

/* The tail copied element by element, so no two values ever observe the same
 * one. `(cdr '(1))` is `()` -- a list with nothing left in it, which is a
 * value, not the error `(car '())` is. */
static SummaSchemeError summa_scheme_builtin_cdr(const SummaList args, SummaSchemeValue* out) {
    const SummaSchemeError err = summa_scheme_require_nonempty_list("cdr", args);
    if (err.had) {
        return err;
    }

    const SummaList source = args->value[0].value.list.value;
    const SummaList items  = summa_scheme_list_make_with_capacity(source->length - 1);
    for (size_t i = 1; i < source->length; i++) {
        SummaSchemeValue element;
        summa_scheme_value_copy(&element, &source->value[i]);
        summa_list_push(items, &element);
    }
    *out = summa_make_scheme_list(items);
    return summa_success();
}

/* Variadic all the way down: `(list)` is `()`. Every operand is deep-copied,
 * so a list built out of other lists owns its elements outright. */
static SummaSchemeError summa_scheme_builtin_list(const SummaList args, SummaSchemeValue* out) {
    *out = summa_make_scheme_list(summa_scheme_list_copy_deep_counted(args));
    return summa_success();
}

/* The empty list alone. `#()` is an empty *vector* -- a distinct type, and not
 * null, which is the distinction a length check on its own would lose. */
static SummaSchemeError summa_scheme_builtin_is_null(const SummaList args, SummaSchemeValue* out) {
    const SummaSchemeError err = summa_scheme_require_arity("null?", args, 1);
    if (err.had) {
        return err;
    }
    const SummaSchemeValue* value = &args->value[0];
    *out = summa_make_scheme_boolean(value->type == SummaSchemeListType && summa_scheme_list_length(value) == 0);
    return summa_success();
}

/* Anything with a car, which without cons cells means a list of at least one
 * element. The exact complement of `null?` over lists, and #f for every other
 * type -- neither predicate is an error on one. */
static SummaSchemeError summa_scheme_builtin_is_pair(const SummaList args, SummaSchemeValue* out) {
    const SummaSchemeError err = summa_scheme_require_arity("pair?", args, 1);
    if (err.had) {
        return err;
    }
    const SummaSchemeValue* value = &args->value[0];
    *out = summa_make_scheme_boolean(value->type == SummaSchemeListType && summa_scheme_list_length(value) > 0);
    return summa_success();
}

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

static SummaSchemeError summa_scheme_builtin_is_boolean(const SummaList args, SummaSchemeValue* out) {
    return summa_scheme_builtin_is_type("boolean?", args, SummaSchemeBooleanType, out);
}

static SummaSchemeError summa_scheme_builtin_is_char(const SummaList args, SummaSchemeValue* out) {
    return summa_scheme_builtin_is_type("char?", args, SummaSchemeCharacterType, out);
}

static SummaSchemeError summa_scheme_builtin_is_integer(const SummaList args, SummaSchemeValue* out) {
    return summa_scheme_builtin_is_type("integer?", args, SummaSchemeIntegerType, out);
}

static SummaSchemeError summa_scheme_builtin_is_string(const SummaList args, SummaSchemeValue* out) {
    return summa_scheme_builtin_is_type("string?", args, SummaSchemeStringType, out);
}

static SummaSchemeError summa_scheme_builtin_is_symbol(const SummaList args, SummaSchemeValue* out) {
    return summa_scheme_builtin_is_type("symbol?", args, SummaSchemeSymbolType, out);
}

static SummaSchemeError summa_scheme_builtin_is_vector(const SummaList args, SummaSchemeValue* out) {
    return summa_scheme_builtin_is_type("vector?", args, SummaSchemeVectorType, out);
}

static SummaSchemeError summa_scheme_builtin_is_list(const SummaList args, SummaSchemeValue* out) {
    return summa_scheme_builtin_is_type("list?", args, SummaSchemeListType, out);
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

static SummaSchemeError summa_scheme_builtin_is_number(const SummaList args, SummaSchemeValue* out) {
    return summa_scheme_builtin_is_number_impl("number?", args, out);
}

static SummaSchemeError summa_scheme_builtin_is_real(const SummaList args, SummaSchemeValue* out) {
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
    case SummaSchemeSymbolType:
        return left->value.symbol.value == right->value.symbol.value;
    case SummaSchemeStringType:
        return left->value.string.value == right->value.string.value;
    case SummaSchemeVectorType:
        return left->value.vector.value == right->value.vector.value;
    case SummaSchemeListType:
        return (summa_scheme_list_length(left) == 0 && summa_scheme_list_length(right) == 0) ||
               (left->value.list.value == right->value.list.value);
    case SummaSchemeProcedureType: {
        const SummaSchemeProcedure* lp = &left->value.procedure;
        const SummaSchemeProcedure* rp = &right->value.procedure;
        if (lp->closure != rp->closure || lp->name != rp->name || lp->native != rp->native ||
            lp->native_userdata != rp->native_userdata) {
            return false;
        }
        if (lp->body == rp->body) {
            return true;
        }
        if (!lp->body || !rp->body || lp->body->length != rp->body->length) {
            return false;
        }
        for (size_t i = 0; i < lp->body->length; i++) {
            if (!summa_scheme_value_equals(&lp->body->value[i], &rp->body->value[i])) {
                return false;
            }
        }
        return true;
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

static SummaSchemeError summa_scheme_builtin_eq(const SummaList args, SummaSchemeValue* out) {
    return summa_scheme_builtin_eq_impl("eq?", args, out);
}

static SummaSchemeError summa_scheme_builtin_eqv(const SummaList args, SummaSchemeValue* out) {
    return summa_scheme_builtin_eq_impl("eqv?", args, out);
}

static SummaSchemeError summa_scheme_builtin_equal(const SummaList args, SummaSchemeValue* out) {
    const SummaSchemeError err = summa_scheme_require_arity("equal?", args, 2);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_boolean(summa_scheme_value_equals(&args->value[0], &args->value[1]));
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_divide(const SummaList args, SummaSchemeValue* out) {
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

static SummaSchemeError summa_scheme_builtin_display(const SummaList args, SummaSchemeValue* out) {
    const SummaSchemeError err = summa_scheme_require_arity("display", args, 1);
    if (err.had) {
        return err;
    }
    FILE*                  dest  = SUMMA_SCHEME_OUTPUT ? SUMMA_SCHEME_OUTPUT : stdout;
    const SummaSchemeError p_err = summa_scheme_display(args->value[0], dest);
    if (p_err.had) {
        return p_err;
    }
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_newline(const SummaList args, SummaSchemeValue* out) {
    const SummaSchemeError err = summa_scheme_require_arity("newline", args, 0);
    if (err.had) {
        return err;
    }
    FILE* dest = SUMMA_SCHEME_OUTPUT ? SUMMA_SCHEME_OUTPUT : stdout;
    fputc('\n', dest);
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_string_append(const SummaList args, SummaSchemeValue* out) {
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
    *out     = summa_make_scheme_string(buf);
    free(buf);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_substring(const SummaList args, SummaSchemeValue* out) {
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
    char*        buf  = malloc(span + 1u);
    assert(buf);
    if (span > 0) {
        memcpy(buf, str->value + start, span);
    }
    buf[span] = '\0';
    *out      = summa_make_scheme_string(buf);
    free(buf);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_string_equal(const SummaList args, SummaSchemeValue* out) {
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
        if (summa_string_cmp(args->value[i - 1].value.string.value, args->value[i].value.string.value) != 0) {
            *out = summa_make_scheme_boolean(false);
            return summa_success();
        }
    }
    *out = summa_make_scheme_boolean(true);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_integer_to_char(const SummaList args, SummaSchemeValue* out) {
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

static SummaSchemeError summa_scheme_builtin_number_to_string(const SummaList args, SummaSchemeValue* out) {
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

static SummaSchemeError summa_scheme_builtin_string_to_number(const SummaList args, SummaSchemeValue* out) {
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
    /* Reject hex-float prefixes ("0x...") per standard decimal Scheme parsing. */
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

static SummaSchemeError summa_scheme_builtin_symbol_to_string(const SummaList args, SummaSchemeValue* out) {
    const SummaSchemeError err = summa_scheme_require_arity_of_type("symbol->string", args, 1, SummaSchemeSymbolType);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_string(args->value[0].value.symbol.value->value);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_string_to_symbol(const SummaList args, SummaSchemeValue* out) {
    const SummaSchemeError err = summa_scheme_require_arity_of_type("string->symbol", args, 1, SummaSchemeStringType);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_symbol(args->value[0].value.string.value->value);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_length(const SummaList args, SummaSchemeValue* out) {
    const SummaSchemeError err = summa_scheme_require_arity_of_type("length", args, 1, SummaSchemeListType);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_integer((int64_t)summa_scheme_list_length(&args->value[0]));
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_append(const SummaList args, SummaSchemeValue* out) {
    size_t total = 0;
    for (size_t i = 0; i < args->length; i++) {
        const SummaSchemeError err = summa_scheme_require_type("append", args, i, SummaSchemeListType);
        if (err.had) {
            return err;
        }
        total += summa_scheme_list_length(&args->value[i]);
    }
    const SummaList items = summa_scheme_list_make_with_capacity(total);
    for (size_t i = 0; i < args->length; i++) {
        const SummaList part = args->value[i].value.list.value;
        for (size_t j = 0; part && j < part->length; j++) {
            SummaSchemeValue el;
            summa_scheme_value_copy(&el, &part->value[j]);
            summa_list_push(items, &el);
        }
    }
    *out = summa_make_scheme_list(items);
    return summa_success();
}

static SummaSchemeError summa_scheme_builtin_list_ref(const SummaList args, SummaSchemeValue* out) {
    SummaSchemeError err = summa_scheme_require_arity("list-ref", args, 2);
    if (err.had) {
        return err;
    }
    if ((err = summa_scheme_require_type("list-ref", args, 0, SummaSchemeListType)).had ||
        (err = summa_scheme_require_type("list-ref", args, 1, SummaSchemeIntegerType)).had) {
        return err;
    }
    const size_t  len = summa_scheme_list_length(&args->value[0]);
    const int64_t idx = args->value[1].value.integer.value;
    if (idx < 0 || (size_t)idx >= len) {
        snprintf(ERROR_MESSAGE,
                 ERROR_MESSAGE_LENGTH,
                 "list-ref - index %" PRId64 " is out of range for a list of length %zu",
                 idx,
                 len);
        return summa_make_error(ERROR_MESSAGE);
    }
    return summa_scheme_value_copy(out, &args->value[0].value.list.value->value[idx]);
}

static SummaSchemeError summa_scheme_builtin_reverse(const SummaList args, SummaSchemeValue* out) {
    const SummaSchemeError err = summa_scheme_require_arity_of_type("reverse", args, 1, SummaSchemeListType);
    if (err.had) {
        return err;
    }
    const SummaList src   = args->value[0].value.list.value;
    const size_t    len   = src ? src->length : 0;
    const SummaList items = summa_scheme_list_make_with_capacity(len);
    for (size_t i = len; i > 0; i--) {
        SummaSchemeValue el;
        summa_scheme_value_copy(&el, &src->value[i - 1]);
        summa_list_push(items, &el);
    }
    *out = summa_make_scheme_list(items);
    return summa_success();
}

/* The first of the type predicates. It is here rather than with the rest of
 * that family because environment lifetime needs it: a closure stored into the
 * frame it captured can only be checked from Scheme by asking what came back
 * out. */
static SummaSchemeError summa_scheme_builtin_is_procedure(const SummaList args, SummaSchemeValue* out) {
    return summa_scheme_builtin_is_type("procedure?", args, SummaSchemeProcedureType, out);
}

/* One function plus one row: the global environment binds a procedure per row
 * at startup, and dispatch finds it by name. */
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
    {"list", summa_scheme_builtin_list},
    {"length", summa_scheme_builtin_length},
    {"append", summa_scheme_builtin_append},
    {"list-ref", summa_scheme_builtin_list_ref},
    {"reverse", summa_scheme_builtin_reverse},
    {"null?", summa_scheme_builtin_is_null},
    {"pair?", summa_scheme_builtin_is_pair},
    {"procedure?", summa_scheme_builtin_is_procedure},
};

#define SUMMA_SCHEME_BUILTIN_COUNT (sizeof(SUMMA_SCHEME_BUILTINS) / sizeof(SUMMA_SCHEME_BUILTINS[0]))

/* Row i's name, interned. Filled in by summa_scheme_symbols_ensure, which is
 * what turns the dispatch below from twenty-three strcmps per builtin call into
 * twenty-three pointer compares. */
static SummaSchemeSymbolName SUMMA_SCHEME_BUILTIN_SYMBOLS[SUMMA_SCHEME_BUILTIN_COUNT];

static size_t summa_scheme_builtin_count(void) {
    return SUMMA_SCHEME_BUILTIN_COUNT;
}

static SummaSchemeSymbolName summa_scheme_builtin_symbol(size_t index) {
    return SUMMA_SCHEME_BUILTIN_SYMBOLS[index];
}

SummaSchemeError
summa_scheme_procedure_dispatch_global(SummaSchemeProcedure proc, const SummaList args, SummaSchemeValue* out) {
    for (size_t i = 0; i < SUMMA_SCHEME_BUILTIN_COUNT; i++) {
        if (proc.name == SUMMA_SCHEME_BUILTIN_SYMBOLS[i]) {
            return SUMMA_SCHEME_BUILTINS[i].fn(args, out);
        }
    }
    snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "Unknown builtin procedure: %s", proc.name->value);
    return summa_make_error(ERROR_MESSAGE);
}

#pragma endregion Builtin procedures

#pragma region Special forms

/* Everything but the last expression is evaluated here, for effect; the last
 * one is the tail position and goes back to the trampoline. An empty range is
 * not an error -- it is the unspecified value, and no tail step at all. */
static SummaSchemeError summa_scheme_evaluate_sequence_tail(const SummaSchemeEnvironment env,
                                                            const SummaList              form,
                                                            size_t                       start,
                                                            SummaSchemeValue*            out,
                                                            SummaSchemeStep*             step) {
    if (start >= form->length) {
        *out = summa_scheme_unspecified();
        return summa_success();
    }

    for (size_t i = start; i + 1 < form->length; i++) {
        SummaSchemeValue       next;
        const SummaSchemeError err = summa_scheme_evaluate(env, form->value[i], &next);
        if (err.had) {
            return err;
        }
        /* Evaluated only for its effect: a body expression that is not the last
         * one has nowhere for its value to go. */
        summa_scheme_value_free(&next);
    }

    summa_scheme_step_set_tail(step, &form->value[form->length - 1], env);
    return summa_success();
}

static SummaSchemeError summa_scheme_evaluate_sequence(const SummaSchemeEnvironment env,
                                                       const SummaList              form,
                                                       size_t                       start,
                                                       SummaSchemeValue*            out) {
    SummaSchemeStep  step = summa_scheme_step_value();
    SummaSchemeError err  = summa_scheme_evaluate_sequence_tail(env, form, start, out, &step);
    if (!err.had && step.kind == SummaSchemeStepTail) {
        err = summa_scheme_evaluate(step.environment, *step.expression, out);
    }
    summa_scheme_step_release(&step);
    return err;
}

static SummaSchemeError summa_scheme_special_quote([[maybe_unused]] const SummaSchemeEnvironment env,
                                                   const SummaList                               form,
                                                   SummaSchemeValue*                             out,
                                                   [[maybe_unused]] SummaSchemeStep*             step) {
    if (form->length != 2) {
        return summa_make_error("quote - expects exactly one operand");
    }
    /* The point of the form: copied, never evaluated. */
    return summa_scheme_value_copy(out, &form->value[1]);
}

static SummaSchemeError summa_scheme_special_if(const SummaSchemeEnvironment env,
                                                const SummaList              form,
                                                SummaSchemeValue*            out,
                                                SummaSchemeStep*             step) {
    if (form->length < 3 || form->length > 4) {
        return summa_make_error("if - expects (if test consequent [alternate])");
    }

    /* The test is not a tail position -- its value decides something here, so
     * this one recurses. */
    SummaSchemeValue       test;
    const SummaSchemeError err = summa_scheme_evaluate(env, form->value[1], &test);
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
        summa_scheme_step_set_tail(step, &form->value[2], env);
        return summa_success();
    }
    if (form->length == 4) {
        summa_scheme_step_set_tail(step, &form->value[3], env);
        return summa_success();
    }
    *out = summa_scheme_unspecified();
    return summa_success();
}

/* Parameter names and body copied out; defining environment captured by
 * handle. `params` is only read -- its elements stay the caller's. */
static SummaSchemeError summa_scheme_make_closure(const SummaSchemeEnvironment env,
                                                  const SummaSchemeSymbolName  name,
                                                  const SummaList              params,
                                                  const SummaList              form,
                                                  size_t                       body_start,
                                                  SummaSchemeValue*            out) {
    if (form->length <= body_start) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - expects at least one body expression", name->value);
        return summa_make_error(ERROR_MESSAGE);
    }

    SummaSchemeSymbolList bindings = summa_symbol_list_make_empty();
    for (size_t i = 0; params && i < params->length; i++) {
        if (params->value[i].type != SummaSchemeSymbolType) {
            summa_symbol_list_free(bindings);
            snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - parameter names must be symbols", name->value);
            return summa_make_error(ERROR_MESSAGE);
        }
        /* The parameter name is already interned -- it came out of the reader
         * that way -- so this is the pointer, not a copy of the characters. */
        summa_symbol_list_push(bindings, &params->value[i].value.symbol);
    }

    SummaList body = summa_list_make_empty();
    for (size_t i = body_start; i < form->length; i++) {
        SummaSchemeValue expression;
        summa_scheme_value_copy(&expression, &form->value[i]);
        summa_list_push(body, &expression);
    }

    /* The capture is a reference, not a borrow: the procedure now holds its
     * defining environment up, which is what lets it be called after the frame
     * it was written in has returned. */
    *out = summa_make_scheme_closure(name, bindings, body, summa_scheme_environment_acquire(env));
    return summa_success();
}

static SummaSchemeError summa_scheme_special_lambda(const SummaSchemeEnvironment      env,
                                                    const SummaList                   form,
                                                    SummaSchemeValue*                 out,
                                                    [[maybe_unused]] SummaSchemeStep* step) {
    if (form->length < 3) {
        return summa_make_error("lambda - expects (lambda (parameters ...) body ...)");
    }
    if (form->value[1].type != SummaSchemeListType) {
        return summa_make_error("lambda - parameter list must be a list");
    }
    return summa_scheme_make_closure(env, SUMMA_SCHEME_SYMBOL_LAMBDA, form->value[1].value.list.value, form, 2, out);
}

/* `define` has no tail position: the value expression's result is bound rather
 * than returned, so there is still work to do after it. */
static SummaSchemeError summa_scheme_special_define(const SummaSchemeEnvironment      env,
                                                    const SummaList                   form,
                                                    SummaSchemeValue*                 out,
                                                    [[maybe_unused]] SummaSchemeStep* step) {
    if (form->length < 3) {
        return summa_make_error("define - expects (define name value) or (define (name parameters ...) body ...)");
    }

    const SummaSchemeValue target = form->value[1];

    /* (define (name parameters ...) body ...) -- the procedure shorthand. */
    if (target.type == SummaSchemeListType) {
        const SummaList signature = target.value.list.value;
        if (!signature || signature->length == 0 || signature->value[0].type != SummaSchemeSymbolType) {
            return summa_make_error("define - procedure name must be a symbol");
        }
        const SummaSchemeSymbolName name = signature->value[0].value.symbol.value;

        /* The signature minus its head. Elements are borrowed, so this list is
         * released shallowly. */
        SummaList params = summa_list_make_empty();
        for (size_t i = 1; i < signature->length; i++) {
            summa_list_push(params, &signature->value[i]);
        }
        SummaSchemeValue       procedure;
        const SummaSchemeError err = summa_scheme_make_closure(env, name, params, form, 2, &procedure);
        summa_list_free(params);
        if (err.had) {
            return err;
        }
        summa_scheme_environment_set(env, summa_scheme_binding_make(name, procedure));
        *out = summa_make_scheme_symbol_name(name);
        return summa_success();
    }

    if (target.type != SummaSchemeSymbolType) {
        return summa_make_error("define - name must be a symbol");
    }
    if (form->length != 3) {
        return summa_make_error("define - expects exactly one value expression");
    }

    SummaSchemeValue       value;
    const SummaSchemeError err = summa_scheme_evaluate(env, form->value[2], &value);
    if (err.had) {
        return err;
    }
    /* One interned record, named by both the binding and the symbol handed
     * back. Where this needed three separate strings with three owners, there
     * is now nothing here to own. */
    const SummaSchemeSymbolName name = target.value.symbol.value;
    summa_scheme_environment_set(env, summa_scheme_binding_make(name, value));
    *out = summa_make_scheme_symbol_name(name);
    return summa_success();
}

static SummaSchemeError summa_scheme_special_set(const SummaSchemeEnvironment      env,
                                                 const SummaList                   form,
                                                 SummaSchemeValue*                 out,
                                                 [[maybe_unused]] SummaSchemeStep* step) {
    if (form->length != 3) {
        return summa_make_error("set! - expects (set! name value)");
    }
    if (form->value[1].type != SummaSchemeSymbolType) {
        return summa_make_error("set! - name must be a symbol");
    }

    SummaSchemeValue value;
    SummaSchemeError err = summa_scheme_evaluate(env, form->value[2], &value);
    if (err.had) {
        return err;
    }

    /* assign, not set: mutate where the chain holds it, do not shadow. */
    err = summa_scheme_environment_assign(env, form->value[1].value.symbol.value, value);
    if (err.had) {
        /* Rejected, so ownership never transferred. */
        summa_scheme_value_free(&value);
        return err;
    }
    *out = summa_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError summa_scheme_special_begin(const SummaSchemeEnvironment env,
                                                   const SummaList              form,
                                                   SummaSchemeValue*            out,
                                                   SummaSchemeStep*             step) {
    return summa_scheme_evaluate_sequence_tail(env, form, 1, out, step);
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
    if (clause->type != SummaSchemeListType || !clause->value.list.value || clause->value.list.value->length != 2 ||
        clause->value.list.value->value[0].type != SummaSchemeSymbolType) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - each binding must be (name value)", name);
        return summa_make_error(ERROR_MESSAGE);
    }
    *out_name       = clause->value.list.value->value[0].value.symbol.value;
    *out_expression = &clause->value.list.value->value[1];
    return summa_success();
}

static SummaSchemeError summa_scheme_let(const char*                  name,
                                         const SummaSchemeLetKind     kind,
                                         const SummaSchemeEnvironment env,
                                         const SummaList              form,
                                         SummaSchemeValue*            out,
                                         SummaSchemeStep*             step) {
    if (form->length < 3) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - expects (%s ((name value) ...) body ...)", name, name);
        return summa_make_error(ERROR_MESSAGE);
    }
    if (form->value[1].type != SummaSchemeListType) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - bindings must be a list", name);
        return summa_make_error(ERROR_MESSAGE);
    }

    /* One clause is one binding on every one of the three paths -- `letrec`
     * binds each name twice, but the second is a rebind of the first rather
     * than a push. */
    const SummaList              clauses = form->value[1].value.list.value;
    const SummaSchemeEnvironment frame =
        summa_scheme_environment_make_with_capacity(env, clauses ? clauses->length : 0);
    SummaSchemeError err = summa_success();

    if (kind == SUMMA_SCHEME_LET_RECURSIVE) {
        /* Names first, values second -- the gap is the point of letrec. */
        for (size_t i = 0; clauses && i < clauses->length; i++) {
            SummaSchemeSymbolName   binding_name = nullptr;
            const SummaSchemeValue* expression   = nullptr;
            err = summa_scheme_let_clause(name, &clauses->value[i], &binding_name, &expression);
            if (err.had) {
                break;
            }
            summa_scheme_environment_set(frame, summa_scheme_binding_make(binding_name, summa_scheme_unspecified()));
        }
    }

    for (size_t i = 0; !err.had && clauses && i < clauses->length; i++) {
        SummaSchemeSymbolName   binding_name = nullptr;
        const SummaSchemeValue* expression   = nullptr;
        err = summa_scheme_let_clause(name, &clauses->value[i], &binding_name, &expression);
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

    if (!err.had) {
        /* The last body expression is a tail position, evaluated in the frame.
         * The step acquires its own reference to it, which is what lets the
         * release below happen before the body has run. */
        err = summa_scheme_evaluate_sequence_tail(frame, form, 2, out, step);
    }
    /* Only this function's own reference. A lambda made in the body kept one of
     * its own, so `(let ((n 7)) (lambda () n))` outlives the form; a letrec
     * bound into its own frame kept one that points back here, which is the
     * cycle the collector exists for. */
    summa_scheme_environment_release(frame);
    return err;
}

static SummaSchemeError summa_scheme_special_let(const SummaSchemeEnvironment env,
                                                 const SummaList              form,
                                                 SummaSchemeValue*            out,
                                                 SummaSchemeStep*             step) {
    return summa_scheme_let("let", SUMMA_SCHEME_LET_PARALLEL, env, form, out, step);
}

static SummaSchemeError summa_scheme_special_let_star(const SummaSchemeEnvironment env,
                                                      const SummaList              form,
                                                      SummaSchemeValue*            out,
                                                      SummaSchemeStep*             step) {
    return summa_scheme_let("let*", SUMMA_SCHEME_LET_SEQUENTIAL, env, form, out, step);
}

static SummaSchemeError summa_scheme_special_letrec(const SummaSchemeEnvironment env,
                                                    const SummaList              form,
                                                    SummaSchemeValue*            out,
                                                    SummaSchemeStep*             step) {
    return summa_scheme_let("letrec", SUMMA_SCHEME_LET_RECURSIVE, env, form, out, step);
}

static SummaSchemeError summa_scheme_special_cond(const SummaSchemeEnvironment env,
                                                  const SummaList              form,
                                                  SummaSchemeValue*            out,
                                                  SummaSchemeStep*             step) {
    for (size_t i = 1; i < form->length; i++) {
        const SummaSchemeValue clause = form->value[i];
        if (clause.type != SummaSchemeListType || !clause.value.list.value || clause.value.list.value->length == 0) {
            return summa_make_error("cond - each clause must be (test expression ...)");
        }
        const SummaList body = clause.value.list.value;

        const bool is_else = body->value[0].type == SummaSchemeSymbolType &&
                             body->value[0].value.symbol.value == SUMMA_SCHEME_SYMBOL_ELSE;
        if (is_else) {
            return summa_scheme_evaluate_sequence_tail(env, body, 1, out, step);
        }

        /* The test decides which clause runs, so it is not a tail position. */
        SummaSchemeValue       test;
        const SummaSchemeError err = summa_scheme_evaluate(env, body->value[0], &test);
        if (err.had) {
            return err;
        }
        if (!summa_scheme_truthy(&test)) {
            summa_scheme_value_free(&test);
            continue;
        }
        /* A clause that is nothing but a test yields the test's own value. */
        if (body->length == 1) {
            *out = test;
            return summa_success();
        }
        summa_scheme_value_free(&test);
        /* The selected clause's last expression is the tail position. */
        return summa_scheme_evaluate_sequence_tail(env, body, 1, out, step);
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
                                                    const SummaList              form,
                                                    SummaSchemeValue*            out,
                                                    SummaSchemeStep*             step) {
    if (form->length == 1) {
        /* `(and)` is #t and `(or)` is #f -- the identity of each. */
        *out = summa_make_scheme_boolean(!stop_on_truthy);
        return summa_success();
    }

    for (size_t i = 1; i + 1 < form->length; i++) {
        SummaSchemeValue       next;
        const SummaSchemeError err = summa_scheme_evaluate(env, form->value[i], &next);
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

    summa_scheme_step_set_tail(step, &form->value[form->length - 1], env);
    return summa_success();
}

static SummaSchemeError summa_scheme_special_and(const SummaSchemeEnvironment env,
                                                 const SummaList              form,
                                                 SummaSchemeValue*            out,
                                                 SummaSchemeStep*             step) {
    return summa_scheme_special_and_or(false, env, form, out, step);
}

static SummaSchemeError summa_scheme_special_or(const SummaSchemeEnvironment env,
                                                const SummaList              form,
                                                SummaSchemeValue*            out,
                                                SummaSchemeStep*             step) {
    return summa_scheme_special_and_or(true, env, form, out, step);
}

static SummaSchemeError summa_scheme_when_unless(const char*                  name,
                                                 const bool                   run_when_truthy,
                                                 const SummaSchemeEnvironment env,
                                                 const SummaList              form,
                                                 SummaSchemeValue*            out,
                                                 SummaSchemeStep*             step) {
    if (form->length < 2) {
        snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - expects (%s test body ...)", name, name);
        return summa_make_error(ERROR_MESSAGE);
    }

    SummaSchemeValue       test;
    const SummaSchemeError err = summa_scheme_evaluate(env, form->value[1], &test);
    if (err.had) {
        return err;
    }
    const bool truthy = summa_scheme_truthy(&test);
    summa_scheme_value_free(&test);

    if (truthy != run_when_truthy) {
        *out = summa_scheme_unspecified();
        return summa_success();
    }
    return summa_scheme_evaluate_sequence_tail(env, form, 2, out, step);
}

static SummaSchemeError summa_scheme_special_when(const SummaSchemeEnvironment env,
                                                  const SummaList              form,
                                                  SummaSchemeValue*            out,
                                                  SummaSchemeStep*             step) {
    return summa_scheme_when_unless("when", true, env, form, out, step);
}

static SummaSchemeError summa_scheme_special_unless(const SummaSchemeEnvironment env,
                                                    const SummaList              form,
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
    if (pat->type == SummaSchemeSymbolType) {
        const SummaSchemeSymbolName sym = pat->value.symbol.value;
        if (summa_scheme_macro_is_patvar(literals, sym)) {
            summa_scheme_macro_symset_add(out, sym);
        }
    } else if (pat->type == SummaSchemeListType && pat->value.list.value) {
        const SummaList list = pat->value.list.value;
        for (size_t i = 0; i < list->length; i++) {
            summa_scheme_macro_collect_patvars(&list->value[i], literals, out);
        }
    }
}

static size_t summa_scheme_macro_var_depth_in_pat(const SummaSchemeValue*     pat,
                                                  const SummaSchemeSymbolName target,
                                                  const SummaSchemeSymbolList literals) {
    if (pat->type == SummaSchemeSymbolType) {
        return pat->value.symbol.value == target ? 0u : 0u;
    }
    if (pat->type == SummaSchemeListType && pat->value.list.value) {
        const SummaList list = pat->value.list.value;
        for (size_t i = 0; i < list->length; i++) {
            const bool is_el = (i + 1 < list->length) && (list->value[i + 1].type == SummaSchemeSymbolType) &&
                               (list->value[i + 1].value.symbol.value == SUMMA_SCHEME_SYMBOL_ELLIPSIS);
            SummaSchemeMacroSymSet vars = {};
            summa_scheme_macro_collect_patvars(&list->value[i], literals, &vars);
            bool found = false;
            for (size_t v = 0; v < vars.len; v++) {
                if (vars.items[v] == target) {
                    found = true;
                    break;
                }
            }
            free(vars.items);
            if (found) {
                return summa_scheme_macro_var_depth_in_pat(&list->value[i], target, literals) + (is_el ? 1u : 0u);
            }
            if (is_el) {
                i++;
            }
        }
    }
    return 0u;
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

    if (pat->type == SummaSchemeListType) {
        if (input->type != SummaSchemeListType) {
            return false;
        }
        const SummaList p_list = pat->value.list.value;
        const SummaList f_list = input->value.list.value;
        const size_t    p_len  = p_list ? p_list->length : 0u;
        const size_t    f_len  = f_list ? f_list->length : 0u;
        const size_t    start  = is_top ? 1u : 0u;
        if (f_len < start || p_len < start) {
            return false;
        }

        size_t ellipsis_pos = SIZE_MAX;
        for (size_t i = start; i + 1 < p_len; i++) {
            if (p_list->value[i + 1].type == SummaSchemeSymbolType &&
                p_list->value[i + 1].value.symbol.value == SUMMA_SCHEME_SYMBOL_ELLIPSIS) {
                ellipsis_pos = i;
                break;
            }
        }

        if (ellipsis_pos == SIZE_MAX) {
            if (p_len != f_len) {
                return false;
            }
            for (size_t i = start; i < p_len; i++) {
                if (!summa_scheme_macro_match_node(&p_list->value[i], &f_list->value[i], literals, env, false)) {
                    return false;
                }
            }
            return true;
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
                    &p_list->value[start + i], &f_list->value[start + i], literals, env, false)) {
                return false;
            }
        }

        const SummaSchemeValue* subpat  = &p_list->value[ellipsis_pos];
        SummaSchemeMacroSymSet  subvars = {};
        summa_scheme_macro_collect_patvars(subpat, literals, &subvars);

        SummaSchemeMacroEnv* sub_envs = rep_count ? calloc(rep_count, sizeof(SummaSchemeMacroEnv)) : nullptr;
        for (size_t r = 0; r < rep_count; r++) {
            if (!summa_scheme_macro_match_node(
                    subpat, &f_list->value[start + pre_len + r], literals, &sub_envs[r], false)) {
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
                    env,
                    vname,
                    (SummaSchemeMacroVal){.leaf = nullptr, .items = nullptr, .count = 0, .depth = sub_d + 1u});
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
            if (!summa_scheme_macro_match_node(&p_list->value[ellipsis_pos + 2u + s],
                                               &f_list->value[start + pre_len + rep_count + s],
                                               literals,
                                               env,
                                               false)) {
                return false;
            }
        }
        return true;
    }

    return summa_scheme_value_equals(pat, input);
}

static SummaSchemeError summa_scheme_macro_ellipsis_count(const SummaSchemeValue*    tmpl,
                                                          const SummaSchemeMacroEnv* env,
                                                          const size_t*              idx_stack,
                                                          size_t                     idx_depth,
                                                          bool*                      found_driving,
                                                          size_t*                    out_count) {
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
    if (tmpl->type == SummaSchemeListType && tmpl->value.list.value) {
        const SummaList list = tmpl->value.list.value;
        for (size_t i = 0; i < list->length; i++) {
            const SummaSchemeError err = summa_scheme_macro_ellipsis_count(
                &list->value[i], env, idx_stack, idx_depth, found_driving, out_count);
            if (err.had) {
                return err;
            }
        }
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
    snprintf(buf, sizeof(buf), "__summa_hyg_%" PRIu64 "_%s", SUMMA_SCHEME_GENSYM_COUNTER, orig->value);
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

static SummaSchemeError summa_scheme_macro_collect_internal_defines(const SummaList            seq,
                                                                    size_t                     start,
                                                                    const SummaSchemeMacroEnv* env,
                                                                    SummaSchemeMacroHygMap*    hyg) {
    for (size_t i = start; i < seq->length; i++) {
        if (seq->value[i].type != SummaSchemeListType || !seq->value[i].value.list.value) {
            continue;
        }
        const SummaList       stmt     = seq->value[i].value.list.value;
        SummaSchemeSymbolName head_sym = nullptr;
        if (stmt->length >= 3 && summa_scheme_macro_is_tmpl_lit(&stmt->value[0], env, &head_sym) &&
            head_sym == SUMMA_SCHEME_SYMBOL_DEFINE_KW) {
            SummaSchemeSymbolName binder = nullptr;
            if (summa_scheme_macro_is_tmpl_lit(&stmt->value[1], env, &binder)) {
                summa_scheme_macro_hyg_push(hyg, binder, summa_scheme_macro_gensym(binder));
            } else if (stmt->value[1].type == SummaSchemeListType && stmt->value[1].value.list.value &&
                       stmt->value[1].value.list.value->length >= 1 &&
                       summa_scheme_macro_is_tmpl_lit(&stmt->value[1].value.list.value->value[0], env, &binder)) {
                summa_scheme_macro_hyg_push(hyg, binder, summa_scheme_macro_gensym(binder));
            }
        }
    }
    return summa_success();
}

static SummaSchemeError summa_scheme_macro_expand_seq(const SummaList            seq,
                                                      size_t                     start,
                                                      const SummaSchemeMacroEnv* env,
                                                      size_t*                    idx_stack,
                                                      size_t                     idx_depth,
                                                      SummaSchemeMacroHygMap*    hyg,
                                                      bool                       in_quote,
                                                      bool                       in_local,
                                                      const SummaList            dest) {
    for (size_t i = start; i < seq->length; i++) {
        const bool is_el = (i + 1 < seq->length) && (seq->value[i + 1].type == SummaSchemeSymbolType) &&
                           (seq->value[i + 1].value.symbol.value == SUMMA_SCHEME_SYMBOL_ELLIPSIS) &&
                           !summa_scheme_macro_env_find(env, SUMMA_SCHEME_SYMBOL_ELLIPSIS);
        if (is_el) {
            bool             found = false;
            size_t           count = 0;
            SummaSchemeError err =
                summa_scheme_macro_ellipsis_count(&seq->value[i], env, idx_stack, idx_depth, &found, &count);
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
                    &seq->value[i], env, idx_stack, idx_depth + 1u, hyg, in_quote, in_local, &item);
                if (err.had) {
                    return err;
                }
                summa_list_push(dest, &item);
            }
            i++;
        } else {
            SummaSchemeValue       item = {};
            const SummaSchemeError err  = summa_scheme_macro_expand_tmpl(
                &seq->value[i], env, idx_stack, idx_depth, hyg, in_quote, in_local, &item);
            if (err.had) {
                return err;
            }
            summa_list_push(dest, &item);
        }
    }
    return summa_success();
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

    if (tmpl->type == SummaSchemeListType) {
        const SummaList list = tmpl->value.list.value;
        if (!list || list->length == 0) {
            *out = summa_make_scheme_list(summa_scheme_list_make_empty());
            return summa_success();
        }

        const SummaList       items    = summa_scheme_list_make_with_capacity(list->length);
        SummaSchemeError      err      = summa_success();
        SummaSchemeSymbolName head     = nullptr;
        const bool            lit_head = !in_quote && summa_scheme_macro_is_tmpl_lit(&list->value[0], env, &head);

        if (lit_head && head == SUMMA_SCHEME_SYMBOL_QUOTE) {
            SummaSchemeValue qhead = summa_make_scheme_symbol_name(head);
            summa_list_push(items, &qhead);
            err = summa_scheme_macro_expand_seq(list, 1u, env, idx_stack, idx_depth, hyg, true, false, items);
        } else if (lit_head && head == SUMMA_SCHEME_SYMBOL_LAMBDA_KW && list->length >= 3 &&
                   list->value[1].type == SummaSchemeListType && list->value[1].value.list.value) {
            const size_t    saved_hyg = hyg->len;
            const SummaList params    = list->value[1].value.list.value;
            for (size_t i = 0; i < params->length; i++) {
                SummaSchemeSymbolName psym = nullptr;
                if (summa_scheme_macro_is_tmpl_lit(&params->value[i], env, &psym)) {
                    summa_scheme_macro_hyg_push(hyg, psym, summa_scheme_macro_gensym(psym));
                }
            }
            SummaSchemeValue lhead = summa_make_scheme_symbol_name(head);
            summa_list_push(items, &lhead);
            SummaSchemeValue exp_params = {};
            err                         = summa_scheme_macro_expand_tmpl(
                &list->value[1], env, idx_stack, idx_depth, hyg, false, false, &exp_params);
            if (!err.had) {
                summa_list_push(items, &exp_params);
                summa_scheme_macro_collect_internal_defines(list, 2u, env, hyg);
                err = summa_scheme_macro_expand_seq(list, 2u, env, idx_stack, idx_depth, hyg, false, true, items);
            }
            hyg->len = saved_hyg;
        } else if (lit_head &&
                   (head == SUMMA_SCHEME_SYMBOL_LET || head == SUMMA_SCHEME_SYMBOL_LET_STAR ||
                    head == SUMMA_SCHEME_SYMBOL_LETREC) &&
                   list->length >= 3 && list->value[1].type == SummaSchemeListType &&
                   list->value[1].value.list.value) {
            const size_t    saved_hyg = hyg->len;
            const SummaList binds     = list->value[1].value.list.value;
            const bool      is_let    = (head == SUMMA_SCHEME_SYMBOL_LET);
            const bool      is_star   = (head == SUMMA_SCHEME_SYMBOL_LET_STAR);

            SummaSchemeValue lhead = summa_make_scheme_symbol_name(head);
            summa_list_push(items, &lhead);

            const SummaList exp_binds = summa_scheme_list_make_with_capacity(binds->length);
            if (is_let || head == SUMMA_SCHEME_SYMBOL_LETREC) {
                const size_t pre_init_hyg = hyg->len;
                for (size_t i = 0; i < binds->length; i++) {
                    if (binds->value[i].type == SummaSchemeListType && binds->value[i].value.list.value &&
                        binds->value[i].value.list.value->length >= 1) {
                        SummaSchemeSymbolName bsym = nullptr;
                        if (summa_scheme_macro_is_tmpl_lit(&binds->value[i].value.list.value->value[0], env, &bsym)) {
                            summa_scheme_macro_hyg_push(hyg, bsym, summa_scheme_macro_gensym(bsym));
                        }
                    }
                }
                const size_t full_bind_hyg = hyg->len;
                for (size_t i = 0; i < binds->length && !err.had; i++) {
                    const bool is_el = (i + 1 < binds->length) &&
                                       (binds->value[i + 1].type == SummaSchemeSymbolType) &&
                                       (binds->value[i + 1].value.symbol.value == SUMMA_SCHEME_SYMBOL_ELLIPSIS) &&
                                       !summa_scheme_macro_env_find(env, SUMMA_SCHEME_SYMBOL_ELLIPSIS);
                    if (is_el) {
                        bool   found = false;
                        size_t count = 0;
                        err          = summa_scheme_macro_ellipsis_count(
                            &binds->value[i], env, idx_stack, idx_depth, &found, &count);
                        if (!err.had && !found) {
                            err = summa_make_error("syntax-rules - too many ellipses in template");
                        }
                        for (size_t k = 0; k < count && !err.had; k++) {
                            idx_stack[idx_depth]  = k;
                            SummaSchemeValue pair = {};
                            hyg->len              = is_let ? pre_init_hyg : full_bind_hyg;
                            err                   = summa_scheme_macro_expand_tmpl(
                                &binds->value[i], env, idx_stack, idx_depth + 1u, hyg, false, false, &pair);
                            hyg->len = full_bind_hyg;
                            if (!err.had) {
                                summa_list_push(exp_binds, &pair);
                            }
                        }
                        i++;
                    } else if (binds->value[i].type == SummaSchemeListType && binds->value[i].value.list.value &&
                               binds->value[i].value.list.value->length == 2) {
                        const SummaList  bpair  = binds->value[i].value.list.value;
                        SummaSchemeValue b_name = {};
                        SummaSchemeValue b_init = {};
                        err                     = summa_scheme_macro_expand_tmpl(
                            &bpair->value[0], env, idx_stack, idx_depth, hyg, false, false, &b_name);
                        if (!err.had) {
                            hyg->len = is_let ? pre_init_hyg : full_bind_hyg;
                            err      = summa_scheme_macro_expand_tmpl(
                                &bpair->value[1], env, idx_stack, idx_depth, hyg, false, false, &b_init);
                            hyg->len = full_bind_hyg;
                        }
                        if (!err.had) {
                            const SummaList new_pair = summa_scheme_list_make_with_capacity(2u);
                            summa_list_push(new_pair, &b_name);
                            summa_list_push(new_pair, &b_init);
                            SummaSchemeValue pv = summa_make_scheme_list(new_pair);
                            summa_list_push(exp_binds, &pv);
                        } else {
                            summa_scheme_value_free(&b_name);
                            summa_scheme_value_free(&b_init);
                        }
                    } else {
                        SummaSchemeValue item = {};
                        hyg->len              = is_let ? pre_init_hyg : full_bind_hyg;
                        err                   = summa_scheme_macro_expand_tmpl(
                            &binds->value[i], env, idx_stack, idx_depth, hyg, false, false, &item);
                        hyg->len = full_bind_hyg;
                        if (!err.had) {
                            summa_list_push(exp_binds, &item);
                        }
                    }
                }
                hyg->len = full_bind_hyg;
            } else if (is_star) {
                for (size_t i = 0; i < binds->length && !err.had; i++) {
                    if (binds->value[i].type == SummaSchemeListType && binds->value[i].value.list.value &&
                        binds->value[i].value.list.value->length == 2) {
                        const SummaList  bpair  = binds->value[i].value.list.value;
                        SummaSchemeValue b_init = {};
                        err                     = summa_scheme_macro_expand_tmpl(
                            &bpair->value[1], env, idx_stack, idx_depth, hyg, false, false, &b_init);
                        SummaSchemeSymbolName bsym = nullptr;
                        if (!err.had && summa_scheme_macro_is_tmpl_lit(&bpair->value[0], env, &bsym)) {
                            summa_scheme_macro_hyg_push(hyg, bsym, summa_scheme_macro_gensym(bsym));
                        }
                        SummaSchemeValue b_name = {};
                        if (!err.had) {
                            err = summa_scheme_macro_expand_tmpl(
                                &bpair->value[0], env, idx_stack, idx_depth, hyg, false, false, &b_name);
                        }
                        if (!err.had) {
                            const SummaList new_pair = summa_scheme_list_make_with_capacity(2u);
                            summa_list_push(new_pair, &b_name);
                            summa_list_push(new_pair, &b_init);
                            SummaSchemeValue pv = summa_make_scheme_list(new_pair);
                            summa_list_push(exp_binds, &pv);
                        } else {
                            summa_scheme_value_free(&b_name);
                            summa_scheme_value_free(&b_init);
                        }
                    } else {
                        SummaSchemeValue item = {};
                        err                   = summa_scheme_macro_expand_tmpl(
                            &binds->value[i], env, idx_stack, idx_depth, hyg, false, false, &item);
                        if (!err.had) {
                            summa_list_push(exp_binds, &item);
                        }
                    }
                }
            }
            SummaSchemeValue binds_val = summa_make_scheme_list(exp_binds);
            summa_list_push(items, &binds_val);
            if (!err.had) {
                summa_scheme_macro_collect_internal_defines(list, 2u, env, hyg);
                err = summa_scheme_macro_expand_seq(list, 2u, env, idx_stack, idx_depth, hyg, false, true, items);
            }
            hyg->len = saved_hyg;
        } else if (lit_head && head == SUMMA_SCHEME_SYMBOL_DEFINE_KW && in_local && list->length >= 3 &&
                   list->value[1].type == SummaSchemeListType && list->value[1].value.list.value) {
            const size_t    saved_hyg = hyg->len;
            const SummaList sig       = list->value[1].value.list.value;
            for (size_t i = 1; i < sig->length; i++) {
                SummaSchemeSymbolName psym = nullptr;
                if (summa_scheme_macro_is_tmpl_lit(&sig->value[i], env, &psym)) {
                    summa_scheme_macro_hyg_push(hyg, psym, summa_scheme_macro_gensym(psym));
                }
            }
            SummaSchemeValue dhead = summa_make_scheme_symbol_name(head);
            summa_list_push(items, &dhead);
            SummaSchemeValue exp_sig = {};
            err                      = summa_scheme_macro_expand_tmpl(
                &list->value[1], env, idx_stack, idx_depth, hyg, false, false, &exp_sig);
            if (!err.had) {
                summa_list_push(items, &exp_sig);
                summa_scheme_macro_collect_internal_defines(list, 2u, env, hyg);
                err = summa_scheme_macro_expand_seq(list, 2u, env, idx_stack, idx_depth, hyg, false, true, items);
            }
            hyg->len = saved_hyg;
        } else {
            err = summa_scheme_macro_expand_seq(list, 0u, env, idx_stack, idx_depth, hyg, in_quote, in_local, items);
        }

        if (err.had) {
            summa_scheme_list_release(items);
            return err;
        }
        *out = summa_make_scheme_list(items);
        return summa_success();
    }

    return summa_scheme_value_copy(out, tmpl);
}

static SummaSchemeError
summa_scheme_macro_expand(const SummaSchemeSyntax syntax, const SummaList form, SummaSchemeValue* out) {
    SummaSchemeValue call_val = {.type = SummaSchemeListType, .value.list.value = form};
    const size_t     rcount   = syntax.patterns ? syntax.patterns->length : 0u;
    for (size_t i = 0; i < rcount; i++) {
        SummaSchemeMacroEnv env = {};
        if (summa_scheme_macro_match_node(&syntax.patterns->value[i], &call_val, syntax.literals, &env, true)) {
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
    snprintf(ERROR_MESSAGE, ERROR_MESSAGE_LENGTH, "%s - no matching syntax-rules clause", syntax.name->value);
    return summa_make_error(ERROR_MESSAGE);
}

static SummaSchemeError summa_scheme_special_define_syntax(const SummaSchemeEnvironment      env,
                                                           const SummaList                   form,
                                                           SummaSchemeValue*                 out,
                                                           [[maybe_unused]] SummaSchemeStep* step) {
    if (form->length != 3 || form->value[1].type != SummaSchemeSymbolType) {
        return summa_make_error("define-syntax - expects (define-syntax name (syntax-rules (literals ...) rule ...))");
    }
    if (form->value[2].type != SummaSchemeListType || !form->value[2].value.list.value) {
        return summa_make_error("define-syntax - transformer must be (syntax-rules ...)");
    }
    const SummaList sr = form->value[2].value.list.value;
    if (sr->length < 3 || sr->value[0].type != SummaSchemeSymbolType ||
        sr->value[0].value.symbol.value != SUMMA_SCHEME_SYMBOL_SYNTAX_RULES ||
        sr->value[1].type != SummaSchemeListType || !sr->value[1].value.list.value) {
        return summa_make_error("define-syntax - expects (syntax-rules (literals ...) (pattern template) ...)");
    }

    const SummaSchemeSymbolName macro_name = form->value[1].value.symbol.value;
    const SummaList             lit_list   = sr->value[1].value.list.value;
    SummaSchemeSymbolList       literals   = summa_symbol_list_make_empty();
    for (size_t i = 0; i < lit_list->length; i++) {
        if (lit_list->value[i].type != SummaSchemeSymbolType) {
            summa_symbol_list_free(literals);
            return summa_make_error("syntax-rules - literals must be symbols");
        }
        summa_symbol_list_push(literals, &lit_list->value[i].value.symbol);
    }

    const size_t rule_count = sr->length - 2u;
    SummaList    patterns   = summa_list_make_with_capacity(rule_count);
    SummaList    templates  = summa_list_make_with_capacity(rule_count);
    for (size_t i = 2; i < sr->length; i++) {
        if (sr->value[i].type != SummaSchemeListType || !sr->value[i].value.list.value ||
            sr->value[i].value.list.value->length != 2) {
            summa_symbol_list_free(literals);
            summa_scheme_list_free_deep(patterns);
            summa_scheme_list_free_deep(templates);
            return summa_make_error("syntax-rules - each rule must be (pattern template)");
        }
        const SummaList rule = sr->value[i].value.list.value;
        if (rule->value[0].type != SummaSchemeListType || !rule->value[0].value.list.value ||
            rule->value[0].value.list.value->length == 0) {
            summa_symbol_list_free(literals);
            summa_scheme_list_free_deep(patterns);
            summa_scheme_list_free_deep(templates);
            return summa_make_error("syntax-rules - rule pattern must be a non-empty list");
        }
        SummaSchemeValue p = {};
        SummaSchemeValue t = {};
        summa_scheme_value_copy(&p, &rule->value[0]);
        summa_scheme_value_copy(&t, &rule->value[1]);
        summa_list_push(patterns, &p);
        summa_list_push(templates, &t);
    }

    const SummaSchemeError err = summa_scheme_environment_set(
        env,
        summa_scheme_binding_make(macro_name, summa_make_scheme_syntax(macro_name, literals, patterns, templates)));
    *out = summa_scheme_unspecified();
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
    const size_t expected = proc.bindings ? proc.bindings->length : 0;
    if (expected != args->length) {
        snprintf(ERROR_MESSAGE,
                 ERROR_MESSAGE_LENGTH,
                 "%s - expects %zu argument(s), got %zu",
                 proc.name->value,
                 expected,
                 args->length);
        return summa_make_error(ERROR_MESSAGE);
    }

    /* Lexical scoping: the parent is where the procedure was defined, not
     * where it is called. The fallback only ever covers a builtin.
     *
     * The arity was checked above, so `expected` is exactly what this frame
     * needs -- nothing at all for a call that binds nothing, and no doubling on
     * the way up for a procedure taking more than eight parameters. */
    const SummaSchemeEnvironment frame =
        summa_scheme_environment_make_with_capacity(proc.closure ? proc.closure : env, expected);

    /* Emptied before the first value moves rather than after the last, so there
     * is no instant at which the list and the frame would both free the same
     * value. The storage stays exactly where it is -- only who owns what is in
     * it changes. */
    if (move) {
        args->length = 0;
    }

    for (size_t i = 0; i < expected; i++) {
        /* The name costs nothing either way -- it is the same interned record
         * the procedure's parameter list already holds, where it used to be a
         * fresh string allocated per binding per call. */
        SummaSchemeValue argument = args->value[i];
        if (!move) {
            summa_scheme_value_copy(&argument, &args->value[i]);
        }
        summa_scheme_environment_set(frame, summa_scheme_binding_make(proc.bindings->value[i].value, argument));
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
        return summa_scheme_procedure_dispatch_global(proc, args, out);
    }

    SummaSchemeEnvironment frame = nullptr;
    const SummaSchemeError built = summa_scheme_procedure_frame(env, proc, args, &frame);
    if (built.had) {
        return built;
    }

    const SummaSchemeError err = summa_scheme_evaluate_sequence(frame, proc.body, 0, out);

    /* Evaluation deep-copies, so the result survives the frame -- and a
     * procedure created here holds a reference of its own, so the frame
     * survives with it rather than being freed under it. */
    summa_scheme_environment_release(frame);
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
