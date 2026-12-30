/*
 * The hand-written half of (summa sqlite): the handle table, the conversions between C and
 * Scheme values, and the few functions update.py has no rule for. The rest is generated
 * into sqlite_bindings.inc.
 *
 * Scheme code must not be able to corrupt memory through a raw pointer API, so:
 *   - A handle is an integer that names a slot, never a pointer. Slot ids are not reused,
 *     so a stale handle is an error.
 *   - A call holds the handles it was given. A handle cannot be closed while held.
 *   - Whatever SQLite returns by pointer is copied under the connection's mutex, before
 *     another thread can invalidate it.
 */
#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if defined(__linux__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif

#include <sqlite/sqlite_scheme.h>

#include <limits.h>
#include <pthread.h>
#include <sqlite3.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ── Handles ──────────────────────────────────────────────────────────────── */

typedef enum {
    H_DB,
    H_STMT,
    H_BLOB,
    H_BACKUP
} HandleType;

static const char* const HANDLE_NAMES[] = {"database", "statement", "blob", "backup"};

typedef struct {
    int64_t    id; /* 0 when the slot is free */
    HandleType type;
    void*      ptr; /* null while a backup is being set up */
    sqlite3*   db;  /* the connection it belongs to; for a backup, the destination */
    uint32_t   held;
    bool       closing;
} Slot;

enum {
    SLOT_BITS   = 20,
    MAX_HELD    = 4,
    MAX_RESULTS = 8
};

static pthread_mutex_t TABLE_MUTEX = PTHREAD_MUTEX_INITIALIZER; /* guards everything below */
static Slot*           slots       = nullptr;
static size_t          slot_count  = 0;
static int64_t         last_serial = 0; /* never reset, so ids stay unique after a close-all */

static _Thread_local char error_message[512];

typedef struct {
    const char*             name;
    const SummaSchemeValue* args;
    sqlite3*                db; /* connection of the first handle argument */
    sqlite3_mutex*          locked;
    size_t                  held[MAX_HELD];
    size_t                  held_count;
    SummaSchemeValue        results[MAX_RESULTS];
    size_t                  result_count;
    bool                    failed;
} Call;

typedef struct {
    const char* data;
    size_t      length;
} Span;

#define NATIVE(fn)                                                                     \
    static SummaSchemeError fn([[maybe_unused]] const SummaSchemeEnvironment env,      \
                               const SummaList                               args,     \
                               [[maybe_unused]] void*                        userdata, \
                               SummaSchemeValue*                             out)

/* Keeps the first failure. */
static void fail(Call* c, const char* format, ...) {
    if (c->failed)
        return;
    c->failed    = true;
    const int n  = snprintf(error_message, sizeof(error_message), "%s - ", c->name);
    va_list   ap = {};
    va_start(ap, format);
    vsnprintf(error_message + n, sizeof(error_message) - (size_t)n, format, ap);
    va_end(ap);
}

static void fail_code(Call* c, int rc) {
    /* A misuse code leaves the message of an earlier failure in place. */
    const bool current = c->db && (sqlite3_errcode(c->db) & 0xff) == (rc & 0xff);
    fail(c, "%s", current ? sqlite3_errmsg(c->db) : sqlite3_errstr(rc));
}

static bool check(Call* c, int rc) {
    if (rc != SQLITE_OK)
        fail_code(c, rc);
    return rc == SQLITE_OK;
}

static void dispose(HandleType type, void* ptr) {
    switch (type) {
    case H_DB:
        sqlite3_close_v2(ptr);
        return;
    case H_STMT:
        sqlite3_finalize(ptr);
        return;
    case H_BLOB:
        sqlite3_blob_close(ptr);
        return;
    case H_BACKUP:
        sqlite3_backup_finish(ptr);
        return;
    }
}

/* With TABLE_MUTEX held. Returns the new slot, or null when the table cannot grow. */
static Slot* add_slot(HandleType type, void* ptr, sqlite3* db) {
    size_t i = 0;
    /* ponytail: linear scan for a free slot, a free list if programs keep thousands of handles open. */
    while (i < slot_count && slots[i].id)
        ++i;
    if (i == slot_count) {
        const size_t grown = slot_count ? slot_count * 2u : 16u;
        Slot* const  next  = grown <= (size_t)1 << SLOT_BITS ? realloc(slots, grown * sizeof(Slot)) : nullptr;
        if (!next)
            return nullptr;
        memset(next + slot_count, 0, (grown - slot_count) * sizeof(Slot));
        slots      = next;
        slot_count = grown;
    }
    const int64_t id = (++last_serial << SLOT_BITS) | (int64_t)i;
    slots[i]         = (Slot){.id = id, .type = type, .ptr = ptr, .db = db};
    return &slots[i];
}

/* With TABLE_MUTEX held. SQLite does not notice when the destination of a running backup is
 * used, or even closed. */
static bool is_backup_destination(const Slot* s) {
    if (s->type == H_BACKUP)
        return false;
    for (size_t i = 0; i < slot_count; ++i)
        if (slots[i].id && slots[i].type == H_BACKUP && slots[i].db == s->db)
            return true;
    return false;
}

/* With TABLE_MUTEX held. Resolves argument `i`, or fails the call. */
static Slot* find_slot(Call* c, size_t i, HandleType type) {
    const SummaSchemeValue* v   = &c->args[i];
    const int64_t           id  = v->type == SummaSchemeIntegerType ? v->value.integer.value : 0;
    const size_t            idx = (size_t)(id & ((1 << SLOT_BITS) - 1));
    if (id <= 0 || idx >= slot_count || slots[idx].id != id || slots[idx].type != type || !slots[idx].ptr ||
        slots[idx].closing) {
        fail(c, "argument %zu must be an open %s", i + 1u, HANDLE_NAMES[type]);
        return nullptr;
    }
    if (is_backup_destination(&slots[idx])) {
        fail(c, "argument %zu is the destination of a running backup", i + 1u);
        return nullptr;
    }
    return &slots[idx];
}

/* ── Calls ────────────────────────────────────────────────────────────────── */

static Call call_begin(const char* name, const SummaList args, size_t count) {
    Call         c   = {.name = name, .args = args ? args->value : nullptr};
    const size_t got = args ? args->length : 0u;
    if (got != count)
        fail(&c, "expected %zu argument%s, got %zu", count, count == 1u ? "" : "s", got);
    return c;
}

/* Keeps other threads off the connection until call_end, so results that point into it can be
 * copied. SQLite's own locking is recursive, so calls made under this still work. */
static void call_lock(Call* c) {
    if (c->db) {
        c->locked = sqlite3_db_mutex(c->db);
        sqlite3_mutex_enter(c->locked);
    }
}

static SummaSchemeError call_end(Call* c, SummaSchemeValue* out) {
    sqlite3_mutex_leave(c->locked);
    if (c->held_count) {
        pthread_mutex_lock(&TABLE_MUTEX);
        for (size_t i = 0; i < c->held_count; ++i)
            slots[c->held[i]].held--;
        pthread_mutex_unlock(&TABLE_MUTEX);
    }
    if (c->failed) {
        for (size_t i = 0; i < c->result_count; ++i)
            summa_scheme_value_free(&c->results[i]);
        return summa_make_error(error_message);
    }
    *out = c->result_count == 0u   ? summa_make_scheme_unspecified()
           : c->result_count == 1u ? c->results[0]
                                   : summa_scheme_list_from_array(c->results, c->result_count);
    return summa_success();
}

/* ── Arguments ────────────────────────────────────────────────────────────── */

/* Each returns zero or null once the call has failed, so generated code checks only once. */

static void* arg_handle(Call* c, size_t i, HandleType type) {
    if (c->failed)
        return nullptr;
    void* ptr = nullptr;
    pthread_mutex_lock(&TABLE_MUTEX);
    Slot* const s = find_slot(c, i, type);
    if (s && c->held_count == MAX_HELD)
        fail(c, "too many handle arguments");
    if (!c->failed) {
        s->held++;
        c->held[c->held_count++] = (size_t)(s - slots);
        ptr                      = s->ptr;
        /* A backup's connection is off limits while the backup runs. */
        if (!c->db && type != H_BACKUP)
            c->db = s->db;
    }
    pthread_mutex_unlock(&TABLE_MUTEX);
    return ptr;
}

static int64_t arg_ranged(Call* c, size_t i, int64_t min, int64_t max) {
    int64_t n = 0;
    if (c->failed)
        return 0;
    const SummaSchemeValue* v = &c->args[i];
    if ((v->type != SummaSchemeIntegerType && v->type != SummaSchemeBigIntType) ||
        !summa_scheme_number_to_i64(v, &n) || n < min || n > max) {
        fail(c, "argument %zu must be an integer from %" PRId64 " to %" PRId64, i + 1u, min, max);
        return 0;
    }
    return n;
}

static int arg_int(Call* c, size_t i) {
    return (int)arg_ranged(c, i, INT_MIN, INT_MAX);
}

static unsigned int arg_uint(Call* c, size_t i) {
    return (unsigned int)arg_ranged(c, i, 0, UINT_MAX);
}

static sqlite3_int64 arg_int64(Call* c, size_t i) {
    return arg_ranged(c, i, INT64_MIN, INT64_MAX);
}

static sqlite3_uint64 arg_uint64(Call* c, size_t i) {
    return (sqlite3_uint64)arg_ranged(c, i, 0, INT64_MAX);
}

static double arg_double(Call* c, size_t i) {
    double d = 0.0;
    if (!c->failed && !summa_scheme_number_to_double(&c->args[i], &d))
        fail(c, "argument %zu must be a real number", i + 1u);
    return d;
}

static bool arg_is_false(const Call* c, size_t i) {
    return c->args[i].type == SummaSchemeBooleanType && !c->args[i].value.boolean.value;
}

/* A string or bytevector whose length is passed along, or a null pointer for #f. */
static Span arg_span(Call* c, size_t i, SummaSchemeValueType type) {
    Span span = {};
    if (c->failed || arg_is_false(c, i))
        return span;
    const SummaSchemeValue* v = &c->args[i];
    if (v->type != type) {
        fail(c, "argument %zu must be a %s or #f", i + 1u, type == SummaSchemeStringType ? "string" : "bytevector");
        return span;
    }
    if (type == SummaSchemeStringType)
        span = (Span){.data = v->value.string.value->value, .length = v->value.string.value->length};
    else
        span =
            (Span){.data = (const char*)v->value.bytevector.value->data, .length = v->value.bytevector.value->length};
    if (span.length > INT_MAX)
        fail(c, "argument %zu is too long", i + 1u);
    /* A null pointer means NULL to SQLite, and an empty value is not NULL. */
    if (!span.data)
        span.data = "";
    return span;
}

static Span arg_text(Call* c, size_t i) {
    return arg_span(c, i, SummaSchemeStringType);
}

static Span arg_bytes(Call* c, size_t i) {
    return arg_span(c, i, SummaSchemeBytevectorType);
}

/* A NUL-terminated string, or null for #f. */
static const char* arg_string(Call* c, size_t i) {
    const Span span = arg_text(c, i);
    if (!c->failed && span.data && strlen(span.data) != span.length)
        fail(c, "argument %zu has a NUL byte", i + 1u);
    return span.data;
}

/* ── Results ──────────────────────────────────────────────────────────────── */

static void push(Call* c, SummaSchemeValue v) {
    if (c->result_count < MAX_RESULTS) {
        c->results[c->result_count++] = v;
    } else {
        summa_scheme_value_free(&v);
        fail(c, "too many results");
    }
}

static void push_int(Call* c, sqlite3_int64 n) {
    push(c, summa_make_scheme_integer(n));
}

static void push_double(Call* c, double d) {
    push(c, summa_make_scheme_floating(d));
}

static void push_text(Call* c, const char* text, size_t length) {
    if (!text) {
        push(c, summa_make_scheme_boolean(false));
        return;
    }
    const SummaString s = summa_scheme_string_make_n(text, length);
    if (s)
        push(c, (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = s}});
    else
        fail(c, "out of memory");
}

static void push_string(Call* c, const char* text) {
    push_text(c, text, text ? strlen(text) : 0u);
}

/* Hands a new SQLite object to Scheme code, or #f for a null one. */
static void push_handle(Call* c, HandleType type, void* ptr) {
    if (!ptr) {
        push(c, summa_make_scheme_boolean(false));
        return;
    }
    pthread_mutex_lock(&TABLE_MUTEX);
    const Slot* const s  = add_slot(type, ptr, type == H_DB ? ptr : c->db);
    const int64_t     id = s ? s->id : 0;
    pthread_mutex_unlock(&TABLE_MUTEX);
    if (id) {
        push_int(c, id);
    } else {
        dispose(type, ptr);
        fail(c, "too many open handles");
    }
}

/* The existing handle for a connection, or #f when Scheme code has already closed it. */
static void push_known_database(Call* c, const sqlite3* db) {
    int64_t id = 0;
    pthread_mutex_lock(&TABLE_MUTEX);
    for (size_t i = 0; i < slot_count && !id; ++i)
        if (slots[i].id && slots[i].type == H_DB && slots[i].ptr == db && !slots[i].closing)
            id = slots[i].id;
    pthread_mutex_unlock(&TABLE_MUTEX);
    push(c, id ? summa_make_scheme_integer(id) : summa_make_scheme_boolean(false));
}

/* ── Functions without a rule ─────────────────────────────────────────────── */

static void open_database(Call* c, const char* filename, int flags, const char* vfs) {
    if (c->failed)
        return;
    sqlite3* db = nullptr;
    /* NOMUTEX would let two threads corrupt the connection. */
    const int rc = sqlite3_open_v2(filename, &db, (flags & ~SQLITE_OPEN_NOMUTEX) | SQLITE_OPEN_FULLMUTEX, vfs);
    if (rc == SQLITE_OK) {
        push_handle(c, H_DB, db);
        return;
    }
    /* A failed open still returns a connection, which holds the message. */
    c->db = db;
    fail_code(c, rc);
    c->db = nullptr;
    sqlite3_close(db);
}

NATIVE(scm_sqlite3_open) {
    Call              c        = call_begin("sqlite3-open", args, 1u);
    const char* const filename = arg_string(&c, 0);
    open_database(&c, filename, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr);
    return call_end(&c, out);
}

NATIVE(scm_sqlite3_open_v2) {
    Call              c        = call_begin("sqlite3-open-v2", args, 3u);
    const char* const filename = arg_string(&c, 0);
    const int         flags    = arg_int(&c, 1);
    const char* const vfs      = arg_string(&c, 2);
    open_database(&c, filename, flags, vfs);
    return call_end(&c, out);
}

/* Runs a function that frees its handle, and drops the handle unless SQLite answers SQLITE_BUSY,
 * which only sqlite3_close does, to say that it freed nothing. */
static SummaSchemeError
close_handle(const char* name, const SummaList args, HandleType type, int (*fn)(void*), SummaSchemeValue* out) {
    Call   c   = call_begin(name, args, 1u);
    void*  ptr = nullptr;
    size_t idx = 0;
    if (!c.failed) {
        pthread_mutex_lock(&TABLE_MUTEX);
        Slot* const s = find_slot(&c, 0, type);
        if (s && s->held) {
            fail(&c, "argument 1 is in use by another thread");
        } else if (s) {
            s->closing = true;
            ptr        = s->ptr;
            idx        = (size_t)(s - slots);
        }
        pthread_mutex_unlock(&TABLE_MUTEX);
    }
    if (!c.failed) {
        const int  rc    = fn(ptr);
        const bool freed = !(type == H_DB && rc == SQLITE_BUSY);
        pthread_mutex_lock(&TABLE_MUTEX);
        if (freed)
            slots[idx] = (Slot){};
        else
            slots[idx].closing = false;
        pthread_mutex_unlock(&TABLE_MUTEX);
        push_int(&c, rc);
    }
    return call_end(&c, out);
}

#define NATIVE_CLOSE(fn, scheme_name, type)                            \
    static int close_##fn(void* ptr) {                                 \
        return fn(ptr);                                                \
    }                                                                  \
    NATIVE(scm_##fn) {                                                 \
        return close_handle(scheme_name, args, type, close_##fn, out); \
    }

NATIVE_CLOSE(sqlite3_close, "sqlite3-close", H_DB)
NATIVE_CLOSE(sqlite3_close_v2, "sqlite3-close-v2", H_DB)
NATIVE_CLOSE(sqlite3_finalize, "sqlite3-finalize", H_STMT)
NATIVE_CLOSE(sqlite3_blob_close, "sqlite3-blob-close", H_BLOB)
NATIVE_CLOSE(sqlite3_backup_finish, "sqlite3-backup-finish", H_BACKUP)

/* (sqlite3-exec db sql): runs every statement and drops any rows. */
NATIVE(scm_sqlite3_exec) {
    Call              c   = call_begin("sqlite3-exec", args, 2u);
    sqlite3* const    db  = arg_handle(&c, 0, H_DB);
    const char* const sql = arg_string(&c, 1);
    if (!c.failed) {
        char*     message = nullptr;
        const int rc      = sqlite3_exec(db, sql, nullptr, nullptr, &message);
        if (rc != SQLITE_OK)
            fail(&c, "%s", message ? message : sqlite3_errstr(rc));
        sqlite3_free(message);
    }
    return call_end(&c, out);
}

NATIVE(scm_sqlite3_column_text) {
    Call                c    = call_begin("sqlite3-column-text", args, 2u);
    sqlite3_stmt* const stmt = arg_handle(&c, 0, H_STMT);
    const int           col  = arg_int(&c, 1);
    if (!c.failed) {
        call_lock(&c);
        const char* const text = (const char*)sqlite3_column_text(stmt, col);
        push_text(&c, text, (size_t)sqlite3_column_bytes(stmt, col));
    }
    return call_end(&c, out);
}

static void push_bytes(Call* c, const void* data, size_t length) {
    const SummaSchemeBytevectorData bv = summa_scheme_bytevector_make_from_bytes(data ? data : "", length);
    if (bv)
        push(c, summa_make_scheme_bytevector(bv));
    else
        fail(c, "out of memory");
}

NATIVE(scm_sqlite3_column_blob) {
    Call                c    = call_begin("sqlite3-column-blob", args, 2u);
    sqlite3_stmt* const stmt = arg_handle(&c, 0, H_STMT);
    const int           col  = arg_int(&c, 1);
    if (!c.failed) {
        call_lock(&c);
        /* SQLite returns a null pointer for an empty blob too, so ask for the type first. */
        const bool        null = sqlite3_column_type(stmt, col) == SQLITE_NULL;
        const void* const data = sqlite3_column_blob(stmt, col);
        if (null)
            push(&c, summa_make_scheme_boolean(false));
        else
            push_bytes(&c, data, (size_t)sqlite3_column_bytes(stmt, col));
    }
    return call_end(&c, out);
}

/* (sqlite3-blob-read blob n offset): a bytevector of n bytes. */
NATIVE(scm_sqlite3_blob_read) {
    Call                c      = call_begin("sqlite3-blob-read", args, 3u);
    sqlite3_blob* const blob   = arg_handle(&c, 0, H_BLOB);
    const int           n      = arg_int(&c, 1);
    const int           offset = arg_int(&c, 2);
    if (!c.failed) {
        call_lock(&c);
        const int size = sqlite3_blob_bytes(blob);
        if (n < 0 || offset < 0 || offset > size || n > size - offset) {
            fail(&c, "the range is outside the blob, which has %d bytes", size);
        } else {
            const SummaSchemeBytevectorData bv = summa_scheme_bytevector_make((size_t)n, 0u);
            if (!bv) {
                fail(&c, "out of memory");
            } else {
                push(&c, summa_make_scheme_bytevector(bv));
                if (n > 0)
                    check(&c, sqlite3_blob_read(blob, bv->data, n, offset));
            }
        }
    }
    return call_end(&c, out);
}

/* (sqlite3-blob-write blob bytevector offset): the result code. */
NATIVE(scm_sqlite3_blob_write) {
    Call                c      = call_begin("sqlite3-blob-write", args, 3u);
    sqlite3_blob* const blob   = arg_handle(&c, 0, H_BLOB);
    const Span          bytes  = arg_bytes(&c, 1);
    const int           offset = arg_int(&c, 2);
    if (!c.failed)
        push_int(&c, sqlite3_blob_write(blob, bytes.data, (int)bytes.length, offset));
    return call_end(&c, out);
}

/* Sets aside the backup's slot, which locks the destination, or returns 0. No other thread may
 * be inside a call on the destination at that moment. */
static int64_t reserve_backup(Call* c, sqlite3* dest) {
    int64_t id   = 0;
    bool    busy = false;
    pthread_mutex_lock(&TABLE_MUTEX);
    for (size_t i = 0; i < slot_count; ++i) {
        if (!slots[i].id || slots[i].db != dest)
            continue;
        uint32_t ours = 0;
        for (size_t h = 0; h < c->held_count; ++h)
            ours += c->held[h] == i;
        busy = busy || slots[i].closing || slots[i].held > ours;
    }
    const Slot* const s = busy ? nullptr : add_slot(H_BACKUP, nullptr, dest);
    id                  = s ? s->id : 0;
    pthread_mutex_unlock(&TABLE_MUTEX);
    if (!id)
        fail(c, busy ? "the destination is in use by another thread" : "too many open handles");
    return id;
}

NATIVE(scm_sqlite3_backup_init) {
    Call              c         = call_begin("sqlite3-backup-init", args, 4u);
    sqlite3* const    dest      = arg_handle(&c, 0, H_DB);
    const char* const dest_name = arg_string(&c, 1);
    sqlite3* const    src       = arg_handle(&c, 2, H_DB);
    const char* const src_name  = arg_string(&c, 3);
    const int64_t     id        = c.failed ? 0 : reserve_backup(&c, dest);
    if (id) {
        sqlite3_backup* const backup = sqlite3_backup_init(dest, dest_name, src, src_name);
        if (!backup)
            fail_code(&c, sqlite3_errcode(dest));
        else
            push_int(&c, id);
        pthread_mutex_lock(&TABLE_MUTEX);
        Slot* const s = &slots[id & ((1 << SLOT_BITS) - 1)];
        if (backup)
            s->ptr = backup;
        else
            *s = (Slot){};
        pthread_mutex_unlock(&TABLE_MUTEX);
    }
    return call_end(&c, out);
}

/* ── Registration ─────────────────────────────────────────────────────────── */

#include "sqlite_bindings.inc"

bool sqlite_scheme_register(SummaSchemeEnvironment env) {
    if (!env)
        return false;
    for (size_t i = 0; i < sizeof(PROCEDURES) / sizeof(PROCEDURES[0]); ++i)
        if (summa_scheme_environment_define_native(env, PROCEDURES[i].name, PROCEDURES[i].fn, nullptr).had)
            return false;
    for (size_t i = 0; i < sizeof(INTEGERS) / sizeof(INTEGERS[0]); ++i) {
        const SummaSchemeSymbolName name = summa_scheme_symbol_intern(INTEGERS[i].name);
        if (summa_scheme_environment_set(env,
                                         summa_scheme_binding_make(name, summa_make_scheme_integer(INTEGERS[i].value)))
                .had)
            return false;
    }
    for (size_t i = 0; i < sizeof(STRINGS) / sizeof(STRINGS[0]); ++i) {
        const SummaSchemeSymbolName name = summa_scheme_symbol_intern(STRINGS[i].name);
        if (summa_scheme_environment_set(env,
                                         summa_scheme_binding_make(name, summa_make_scheme_string(STRINGS[i].value)))
                .had)
            return false;
    }
    return true;
}

void sqlite_scheme_close_all(void) {
    static const HandleType ORDER[] = {H_BACKUP, H_BLOB, H_STMT, H_DB};
    pthread_mutex_lock(&TABLE_MUTEX);
    for (size_t t = 0; t < sizeof(ORDER) / sizeof(ORDER[0]); ++t)
        for (size_t i = 0; i < slot_count; ++i)
            if (slots[i].id && slots[i].type == ORDER[t])
                dispose(slots[i].type, slots[i].ptr);
    free(slots);
    slots      = nullptr;
    slot_count = 0;
    pthread_mutex_unlock(&TABLE_MUTEX);
}
