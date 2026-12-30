#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if defined(__linux__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#define SUMMA_SCHEME_IMPLEMENTATION
#include <sqlite/sqlite_scheme.h>
#include <sqlite/sqlite_scheme.h> /* verify include guard */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <pthread.h>
#include <sqlite3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static SummaSchemeEnvironment make_env(void) {
    const SummaSchemeEnvironment env = summa_scheme_environment_make_global();
    SUMMA_TEST_ASSERT(sqlite_scheme_register(env));
    return env;
}

static void free_env(SummaSchemeEnvironment env) {
    summa_scheme_environment_release(env);
    summa_scheme_collect_cycles();
    sqlite_scheme_close_all();
    SUMMA_TEST_ASSERT_EQ(sqlite3_memory_used(), 0);
}

#define SCOPED_ENV(var) SUMMA_TEST_SCOPED_VALUE(SummaSchemeEnvironment, var, make_env(), free_env)

static void run(SummaSchemeEnvironment env, const char* src) {
    SummaSchemeValue       out = summa_make_scheme_unspecified();
    const SummaSchemeError err = summa_scheme_eval_cstr(env, src, &out);
    SUMMA_TEST_ASSERT_MSG(!err.had, err.had ? err.message : "");
    summa_scheme_value_free(&out);
}

/* Evaluates `expr` and compares how it prints. */
static void expect(SummaSchemeEnvironment env, const char* want, const char* expr) {
    char                   got[1024] = {0};
    SummaSchemeValue       out       = summa_make_scheme_unspecified();
    const SummaSchemeError err       = summa_scheme_eval_cstr(env, expr, &out);
    if (err.had)
        snprintf(got, sizeof(got), "error: %s", err.message);
    else
        summa_scheme_format_value(&out, got, sizeof(got), false);
    if (strcmp(want, got) != 0)
        printf("  %s\n", expr);
    SUMMA_TEST_ASSERT_EQ_STR(want, got);
    summa_scheme_value_free(&out);
}

/* `expr` must raise an error whose message contains `part`. */
static void expect_error(SummaSchemeEnvironment env, const char* part, const char* expr) {
    char src[1024] = {0};
    char got[1024] = {0};
    snprintf(src, sizeof(src), "(guard (e (#t (error-object-message e))) %s)", expr);
    SummaSchemeValue       out = summa_make_scheme_unspecified();
    const SummaSchemeError err = summa_scheme_eval_cstr(env, src, &out);
    SUMMA_TEST_ASSERT(!err.had);
    summa_scheme_format_value(&out, got, sizeof(got), true);
    if (!strstr(got, part))
        printf("  %s\n    want: %s\n    got:  %s\n", expr, part, got);
    SUMMA_TEST_ASSERT(strstr(got, part) != nullptr);
    summa_scheme_value_free(&out);
}

static const char* const SETUP = "(define db (sqlite3-open \":memory:\"))"
                                 "(define (prep sql) (car (sqlite3-prepare-v2 db sql)))"
                                 "(sqlite3-exec db \"CREATE TABLE t (id INTEGER PRIMARY KEY, v)\")";

static void test_query_loop(void) {
    SCOPED_ENV(env) {
        run(env, SETUP);
        run(env,
            "(define ins (prep \"INSERT INTO t (v) VALUES (?)\"))"
            "(define (insert! s)"
            "  (sqlite3-bind-text ins 1 s)"
            "  (let ((rc (sqlite3-step ins))) (sqlite3-reset ins) rc))");
        expect(env, "#t", "(= (insert! \"one\") SQLITE_DONE)");
        expect(env, "#t", "(= (insert! \"two\") SQLITE_DONE)");
        expect(env, "2", "(sqlite3-last-insert-rowid db)");
        expect(env, "1", "(sqlite3-changes db)");
        run(env, "(define sel (prep \"SELECT id, v FROM t ORDER BY id\"))");
        expect(env, "2", "(sqlite3-column-count sel)");
        expect(env, "\"v\"", "(sqlite3-column-name sel 1)");
        expect(env,
               "((1 \"one\") (2 \"two\"))",
               "(let loop ((rows '()))"
               "  (if (= (sqlite3-step sel) SQLITE_ROW)"
               "      (loop (cons (list (sqlite3-column-int64 sel 0) (sqlite3-column-text sel 1)) rows))"
               "      (reverse rows)))");
        expect(env, "0", "(sqlite3-finalize ins)");
        expect(env, "0", "(sqlite3-finalize sel)");
        expect(env, "0", "(sqlite3-close db)");
    }
}

static void test_values_round_trip(void) {
    SCOPED_ENV(env) {
        run(env, SETUP);
        run(env,
            "(define q (prep \"SELECT ?1, typeof(?1), length(CAST(?1 AS BLOB))\"))"
            "(define (trip bind! read . arg)"
            "  (sqlite3-reset q)"
            "  (sqlite3-clear-bindings q)"
            "  (apply bind! q 1 arg)"
            "  (sqlite3-step q)"
            "  (list (read q 0) (sqlite3-column-text q 1) (sqlite3-column-int q 2)))");
        expect(env, "(\"h\xc3\xa9\" \"text\" 3)", "(trip sqlite3-bind-text sqlite3-column-text \"h\xc3\xa9\")");
        expect(env, "(\"\" \"text\" 0)", "(trip sqlite3-bind-text sqlite3-column-text \"\")");
        expect(env, "(#u8(0 1 255) \"blob\" 3)", "(trip sqlite3-bind-blob sqlite3-column-blob (bytevector 0 1 255))");
        expect(
            env, "(#u8(0 1 255) \"blob\" 3)", "(trip sqlite3-bind-blob64 sqlite3-column-blob (bytevector 0 1 255))");
        /* An empty blob must not turn into NULL. */
        expect(env, "\"blob\"", "(cadr (trip sqlite3-bind-blob sqlite3-column-blob (bytevector)))");
        expect(env, "(#u8(0 0 0) \"blob\" 3)", "(trip sqlite3-bind-zeroblob sqlite3-column-blob 3)");
        expect(env,
               "(9223372036854775807 \"integer\" 19)",
               "(trip sqlite3-bind-int64 sqlite3-column-int64 9223372036854775807)");
        expect(env,
               "(-9223372036854775808 \"integer\" 20)",
               "(trip sqlite3-bind-int64 sqlite3-column-int64 (- (expt 2 63)))");
        expect(env, "(1.5 \"real\" 3)", "(trip sqlite3-bind-double sqlite3-column-double 1.5)");
        expect(env, "(2.0 \"real\" 3)", "(trip sqlite3-bind-double sqlite3-column-double 2)");
        expect(env, "(#f \"null\" 0)", "(trip sqlite3-bind-null sqlite3-column-text)");
        expect(env, "(#f \"null\" 0)", "(trip sqlite3-bind-null sqlite3-column-blob)");
        expect(env, "(#f \"null\" 0)", "(trip sqlite3-bind-text sqlite3-column-text #f)");
        /* Embedded NUL bytes survive in both directions. */
        expect(env,
               "((#t 3) \"text\" 3)",
               "(let ((s (string #\\a #\\null #\\b)))"
               "  (trip sqlite3-bind-text"
               "        (lambda (q i) (let ((r (sqlite3-column-text q i))) (list (string=? r s) (string-length r))))"
               "        s))");
    }
}

static void test_out_parameters_become_results(void) {
    SCOPED_ENV(env) {
        run(env, SETUP);
        expect(env, "\" SELECT 2;\"", "(cadr (sqlite3-prepare-v2 db \"SELECT 1; SELECT 2;\"))");
        expect(env, "(#f \"\")", "(sqlite3-prepare-v3 db \"-- nothing\" 0)");
        expect(env, "(\"INTEGER\" \"BINARY\" 0 1 0)", "(sqlite3-table-column-metadata db \"main\" \"t\" \"id\")");
        expect(env, "#t", "(let ((r (sqlite3-db-status db SQLITE_DBSTATUS_SCHEMA_USED 0))) (> (car r) 0))");
        expect(env, "2", "(length (sqlite3-status64 SQLITE_STATUS_MEMORY_USED 0))");
        expect(env, "(-1 -1)", "(sqlite3-wal-checkpoint-v2 db #f SQLITE_CHECKPOINT_PASSIVE)");
        expect(env,
               "\"SELECT 'x'\"",
               "(let ((s (prep \"SELECT ?\"))) (sqlite3-bind-text s 1 \"x\") (sqlite3-expanded-sql s))");
        expect(env, "#t", "(let ((s (prep \"SELECT 1\"))) (= (sqlite3-db-handle s) db))");
        expect(env, "#f", "(sqlite3-db-name db 99)");
        expect(env, "\"main\"", "(sqlite3-db-name db 0)");
    }
}

static void test_errors_raise_with_sqlite_message(void) {
    SCOPED_ENV(env) {
        run(env, SETUP);
        expect_error(env, "sqlite3-prepare-v2 - near \"SELEC\": syntax error", "(sqlite3-prepare-v2 db \"SELEC 1\")");
        expect_error(env, "sqlite3-exec - no such table: nope", "(sqlite3-exec db \"DELETE FROM nope\")");
        expect_error(env,
                     "sqlite3-open-v2 - unable to open database file",
                     "(sqlite3-open-v2 \"/nonexistent/dir/x.db\" SQLITE_OPEN_READWRITE #f)");
        expect_error(env, "sqlite3-blob-open - no such column", "(sqlite3-blob-open db \"main\" \"t\" \"zz\" 1 0)");
        /* A misuse code must not be reported with the message of an earlier failure. */
        expect_error(env, "misuse", "(sqlite3-table-column-metadata db #f #f #f)");
        /* Functions without out-parameters hand back the code. */
        run(env,
            "(sqlite3-exec db \"INSERT INTO t VALUES (1, 1)\") (define dup (prep \"INSERT INTO t VALUES (1, 1)\"))");
        expect(env, "#t", "(= (sqlite3-step dup) SQLITE_CONSTRAINT)");
        expect(env, "#t", "(= (sqlite3-extended-errcode db) SQLITE_CONSTRAINT_PRIMARYKEY)");
        expect(env, "\"UNIQUE constraint failed: t.id\"", "(sqlite3-errmsg db)");
        /* A failed exec reports its error and leaves the connection usable. */
        expect(env, "0", "(sqlite3-get-autocommit (begin (sqlite3-exec db \"BEGIN\") db))");
    }
}

static void test_argument_errors(void) {
    SCOPED_ENV(env) {
        run(env, SETUP);
        run(env, "(define q (prep \"SELECT ?\"))");
        expect_error(env, "sqlite3-changes - expected 1 argument, got 0", "(sqlite3-changes)");
        expect_error(env, "sqlite3-bind-int - expected 3 arguments, got 2", "(sqlite3-bind-int q 1)");
        expect_error(
            env, "argument 3 must be an integer from -2147483648 to 2147483647", "(sqlite3-bind-int q 1 2147483648)");
        expect_error(env, "argument 3 must be an integer", "(sqlite3-bind-int64 q 1 (expt 2 63))");
        expect_error(env, "argument 3 must be a string or #f", "(sqlite3-bind-text q 1 'sym)");
        expect_error(env, "argument 3 must be a bytevector or #f", "(sqlite3-bind-blob q 1 \"x\")");
        expect_error(env, "argument 3 must be a real number", "(sqlite3-bind-double q 1 \"x\")");
        expect_error(env, "argument 1 has a NUL byte", "(sqlite3-open (string #\\a #\\null))");
    }
}

static void test_stale_and_mistyped_handles(void) {
    SCOPED_ENV(env) {
        run(env, SETUP);
        run(env, "(define q (prep \"SELECT 1\"))");
        expect_error(env, "argument 1 must be an open statement", "(sqlite3-step db)");
        expect_error(env, "argument 1 must be an open database", "(sqlite3-changes q)");
        expect_error(env, "argument 1 must be an open database", "(sqlite3-changes 0)");
        expect_error(env, "argument 1 must be an open database", "(sqlite3-changes -1)");
        expect_error(env, "argument 1 must be an open database", "(sqlite3-changes \"db\")");
        run(env, "(sqlite3-finalize q)");
        expect_error(env, "argument 1 must be an open statement", "(sqlite3-finalize q)");
        /* The freed slot is reused; the old handle must not reach the new statement. */
        run(env, "(define q2 (prep \"SELECT 2\"))");
        expect_error(env, "argument 1 must be an open statement", "(sqlite3-step q)");
        expect(env, "100", "(sqlite3-step q2)");
        run(env, "(sqlite3-finalize q2) (sqlite3-close db)");
        expect_error(env, "argument 1 must be an open database", "(sqlite3-close db)");
        run(env, "(define db2 (sqlite3-open \":memory:\"))");
        expect_error(env, "argument 1 must be an open database", "(sqlite3-errmsg db)");
        sqlite_scheme_close_all();
        expect_error(env, "argument 1 must be an open database", "(sqlite3-errmsg db2)");
        run(env, "(define db3 (sqlite3-open \":memory:\"))");
        expect_error(env, "argument 1 must be an open database", "(sqlite3-errmsg db2)");
    }
}

static void test_close_with_open_statements(void) {
    SCOPED_ENV(env) {
        run(env, SETUP);
        run(env, "(define q (prep \"SELECT 1\"))");
        /* close refuses and the handle keeps working. */
        expect(env, "#t", "(= (sqlite3-close db) SQLITE_BUSY)");
        expect(env, "1", "(sqlite3-get-autocommit db)");
        /* close_v2 always succeeds; the statement outlives the database handle. */
        expect(env, "0", "(sqlite3-close-v2 db)");
        expect_error(env, "argument 1 must be an open database", "(sqlite3-get-autocommit db)");
        expect(env, "100", "(sqlite3-step q)");
        expect(env, "#f", "(sqlite3-db-handle q)");
        expect(env, "0", "(sqlite3-finalize q)");
    }
}

static void test_backup(void) {
    SCOPED_ENV(env) {
        run(env, SETUP);
        run(env,
            "(sqlite3-exec db \"INSERT INTO t VALUES (7, 'kept')\")"
            "(define dest (sqlite3-open \":memory:\"))"
            "(define dest-q (car (sqlite3-prepare-v2 dest \"SELECT 1\")))"
            "(define b (sqlite3-backup-init dest \"main\" db \"main\"))");
        /* SQLite does not check this itself: closing the destination now would free it under the backup. */
        expect_error(env, "is the destination of a running backup", "(sqlite3-close dest)");
        expect_error(env, "is the destination of a running backup", "(sqlite3-close-v2 dest)");
        expect_error(env, "is the destination of a running backup", "(sqlite3-exec dest \"SELECT 1\")");
        expect_error(env, "is the destination of a running backup", "(sqlite3-step dest-q)");
        expect_error(env, "is the destination of a running backup", "(sqlite3-finalize dest-q)");
        expect_error(env, "is the destination of a running backup", "(sqlite3-backup-init dest \"main\" db \"main\")");
        expect(env, "#t", "(= (sqlite3-close db) SQLITE_BUSY)");
        expect(env, "#t", "(= (sqlite3-backup-step b -1) SQLITE_DONE)");
        expect(env, "#t", "(> (sqlite3-backup-pagecount b) 0)");
        expect(env, "0", "(sqlite3-backup-remaining b)");
        expect(env, "0", "(sqlite3-backup-finish b)");
        expect_error(env, "argument 1 must be an open backup", "(sqlite3-backup-finish b)");
        run(env,
            "(sqlite3-finalize dest-q) (define c (car (sqlite3-prepare-v2 dest \"SELECT v FROM t WHERE id = 7\")))");
        expect(env, "\"kept\"", "(begin (sqlite3-step c) (sqlite3-column-text c 0))");
        /* A failed init unlocks the destination. */
        expect_error(
            env, "sqlite3-backup-init - unknown database nope", "(sqlite3-backup-init dest \"nope\" db \"main\")");
        expect_error(env, "source and destination must be distinct", "(sqlite3-backup-init db \"main\" db \"main\")");
        expect(env, "0", "(sqlite3-finalize c)");
        expect(env, "0", "(sqlite3-close dest)");
    }
}

/* The source is dropped while a backup still reads it, and close-all runs with the backup open. */
static void test_backup_outlives_source_handle(void) {
    SCOPED_ENV(env) {
        run(env, SETUP);
        run(env,
            "(define dest (sqlite3-open \":memory:\"))"
            "(define b (sqlite3-backup-init dest \"main\" db \"main\"))"
            "(sqlite3-close-v2 db)");
        expect(env, "#t", "(= (sqlite3-backup-step b -1) SQLITE_DONE)");
    }
}

static void test_incremental_blob(void) {
    SCOPED_ENV(env) {
        run(env, SETUP);
        run(env,
            "(sqlite3-exec db \"INSERT INTO t VALUES (1, zeroblob(8)), (2, x'0102')\")"
            "(define b (sqlite3-blob-open db \"main\" \"t\" \"v\" 1 1))");
        expect(env, "8", "(sqlite3-blob-bytes b)");
        expect(env, "0", "(sqlite3-blob-write b (bytevector 9 8 7) 5)");
        expect(env, "#u8(0 9 8 7)", "(sqlite3-blob-read b 4 4)");
        expect(env, "#u8()", "(sqlite3-blob-read b 0 0)");
        expect(env, "#t", "(= (sqlite3-blob-write b (bytevector 1 1) 7) SQLITE_ERROR)");
        expect_error(env, "sqlite3-blob-read - ", "(sqlite3-blob-read b 2 7)");
        expect_error(env, "sqlite3-blob-read - ", "(sqlite3-blob-read b -1 0)");
        expect_error(env, "sqlite3-blob-read - ", "(sqlite3-blob-read b 2147483647 2147483647)");
        expect(env, "0", "(sqlite3-blob-reopen b 2)");
        expect(env, "#u8(1 2)", "(sqlite3-blob-read b 2 0)");
        expect(env, "0", "(sqlite3-blob-close b)");
        expect_error(env, "argument 1 must be an open blob", "(sqlite3-blob-bytes b)");
    }
}

static void test_constants_and_features(void) {
    SCOPED_ENV(env) {
        expect(env, "(0 100 101 3 1)", "(list SQLITE_OK SQLITE_ROW SQLITE_DONE SQLITE_TEXT SQLITE_INTEGER)");
        expect(env, "2067", "SQLITE_CONSTRAINT_UNIQUE");
        expect(env, "-1", "SQLITE_CHECKPOINT_NOOP");
        expect(env, "#t", "(string=? SQLITE_VERSION (sqlite3-libversion))");
        expect(env, "#t", "(= SQLITE_VERSION_NUMBER (sqlite3-libversion-number))");
        expect(env, "1", "(sqlite3-threadsafe)");
        run(env, SETUP);
        run(env, "(sqlite3-exec db \"CREATE VIRTUAL TABLE f USING fts5(body); INSERT INTO f VALUES ('a red fox')\")");
        run(env, "(define m (prep \"SELECT body, sqrt(16), json('[1]') FROM f('fox')\"))");
        expect(env,
               "(\"a red fox\" 4.0 \"[1]\")",
               "(begin (sqlite3-step m)"
               "  (list (sqlite3-column-text m 0) (sqlite3-column-double m 1) (sqlite3-column-text m 2)))");
        /* Double-quoted strings are off, so a misspelled column is an error. */
        expect_error(env, "no such column: \"oops\"", "(sqlite3-exec db \"SELECT \\\"oops\\\"\")");
    }
}

/* ── Threads ──────────────────────────────────────────────────────────────── */

static SummaSchemeNativeFn native(SummaSchemeEnvironment env, const char* name) {
    SummaSchemeBinding b = {};
    SUMMA_TEST_ASSERT(!summa_scheme_environment_get_name(env, summa_scheme_symbol_intern(name), &b).had);
    return b.value.value.procedure->native;
}

/* Returns the error message, or null on success. */
static const char* call(SummaSchemeNativeFn fn, SummaSchemeValue* argv, size_t argc, SummaSchemeValue* out) {
    SummaList_t            args = {.value = argv, .length = argc, .capacity = argc};
    const SummaSchemeError err  = fn(nullptr, &args, nullptr, out);
    return err.had ? err.message : nullptr;
}

typedef struct {
    SummaSchemeNativeFn step, text, reset, finalize;
    SummaSchemeValue    stmt;
    bool                finalizer;
} Worker;

/* Workers share one statement while another keeps trying to finalize it. */
static void* hammer(void* arg) {
    Worker* w = arg;
    for (int i = 0; i < 4000; ++i) {
        SummaSchemeValue out = summa_make_scheme_unspecified();
        if (w->finalizer) {
            if (i > 2000)
                call(w->finalize, &w->stmt, 1u, &out);
            continue;
        }
        call(w->step, &w->stmt, 1u, &out);
        SummaSchemeValue argv[2] = {w->stmt, summa_make_scheme_integer(0)};
        if (!call(w->text, argv, 2u, &out))
            summa_scheme_value_free(&out);
        call(w->reset, &w->stmt, 1u, &out);
    }
    return nullptr;
}

static void test_threads_share_a_statement(void) {
    SCOPED_ENV(env) {
        /* NOMUTEX must be ignored: it would let these threads corrupt the connection. */
        run(env,
            "(define db (sqlite3-open-v2 \":memory:\""
            "  (+ SQLITE_OPEN_READWRITE SQLITE_OPEN_CREATE SQLITE_OPEN_NOMUTEX) #f))"
            "(define (prep sql) (car (sqlite3-prepare-v2 db sql)))");
        SummaSchemeValue stmt = summa_make_scheme_unspecified();
        SUMMA_TEST_ASSERT(!summa_scheme_eval_cstr(
                               env, "(prep \"SELECT hex(randomblob(200)) FROM (SELECT 1 UNION SELECT 2)\")", &stmt)
                               .had);
        Worker    base       = {.step     = native(env, "sqlite3-step"),
                                .text     = native(env, "sqlite3-column-text"),
                                .reset    = native(env, "sqlite3-reset"),
                                .finalize = native(env, "sqlite3-finalize"),
                                .stmt     = stmt};
        Worker    workers[4] = {base, base, base, base};
        pthread_t threads[4];
        workers[3].finalizer = true;
        for (size_t i = 0; i < 4u; ++i)
            SUMMA_TEST_ASSERT_EQ(pthread_create(&threads[i], nullptr, hammer, &workers[i]), 0);
        for (size_t i = 0; i < 4u; ++i)
            pthread_join(threads[i], nullptr);
    }
}

/* ── Sweep ────────────────────────────────────────────────────────────────── */

enum {
    SWEEP_MAX_ARGS = 6,
    SWEEP_CALLS    = 3000
};

static uint32_t next_random(uint32_t* state) {
    *state = *state * 1664525u + 1013904223u;
    return *state >> 8u;
}

static SummaSchemeValue eval_int(SummaSchemeEnvironment env, const char* src) {
    SummaSchemeValue       out = summa_make_scheme_unspecified();
    const SummaSchemeError err = summa_scheme_eval_cstr(env, src, &out);
    SUMMA_TEST_ASSERT_MSG(!err.had, err.had ? err.message : src);
    return out;
}

static const char* const SWEEP_SETUP =
    "(define db (sqlite3-open \":memory:\"))"
    "(sqlite3-exec db \"CREATE TABLE t (id INTEGER PRIMARY KEY, v); INSERT INTO t VALUES (1, x'0102'), (2, 'b')\")"
    "(define q (car (sqlite3-prepare-v2 db \"SELECT id, v FROM t WHERE id > ?\")))"
    "(sqlite3-bind-int q 1 0) (sqlite3-step q)"
    "(define bl (sqlite3-blob-open db \"main\" \"t\" \"v\" 1 1))"
    "(define dest (sqlite3-open \":memory:\"))"
    "(define bk (sqlite3-backup-init dest \"main\" db \"main\"))";

/* Calls every bound procedure with every argument count and a random mix of good and bad
 * values. When an argument is refused, only that one is drawn again, so the calls work their
 * way into SQLite. Only surviving is checked, so this needs the sanitizers. */
static void test_no_argument_can_crash(void) {
    /* Opening a database by one of the names below creates a file. */
    const char* const tmp = getenv("TEST_TMPDIR");
    char              cwd[4096];
    char              dir[4096];
    snprintf(dir, sizeof(dir), "%s/sqlite_sweep_XXXXXX", tmp ? tmp : "/tmp");
    SUMMA_TEST_ASSERT(getcwd(cwd, sizeof(cwd)) != nullptr && mkdtemp(dir) != nullptr && chdir(dir) == 0);
    SCOPED_ENV(env) {
        const SummaSchemeEnvironment bound = summa_scheme_environment_make_empty();
        SUMMA_TEST_ASSERT(sqlite_scheme_register(bound));
        SummaSchemeValue fixed[] = {
            summa_make_scheme_boolean(false),
            summa_make_scheme_null(),
            summa_make_scheme_integer(-1),
            summa_make_scheme_integer(0),
            summa_make_scheme_integer(1),
            summa_make_scheme_integer(INT32_MAX),
            summa_make_scheme_integer(INT32_MIN),
            summa_make_scheme_integer(INT64_MAX),
            summa_make_scheme_integer(INT64_MIN),
            summa_make_scheme_floating(1e300),
            summa_make_scheme_string(""),
            summa_make_scheme_string("main"),
            summa_make_scheme_string(":memory:"),
            summa_make_scheme_string("t"),
            summa_make_scheme_string("v"),
            summa_make_scheme_string("SELECT v FROM t; SELECT 2"),
            eval_int(env, "(bytevector 1 2 3)"),
            eval_int(env, "(bytevector)"),
        };
        enum {
            FIXED = sizeof(fixed) / sizeof(fixed[0]),
            LIVE  = 5
        };
        uint32_t rng   = 1u;
        size_t   procs = 0;
        for (size_t p = 0; p < bound->bindings.length; ++p) {
            const SummaSchemeBinding* b = &bound->bindings.value[p];
            /* sleep would honor the big numbers. */
            if (b->value.type != SummaSchemeProcedureType || strcmp(b->name->value, "sqlite3-sleep") == 0)
                continue;
            ++procs;
            size_t reached = 0;
            for (size_t argc = 0; argc <= SWEEP_MAX_ARGS; ++argc) {
                run(env, SWEEP_SETUP);
                const SummaSchemeValue live[LIVE]           = {eval_int(env, "db"),
                                                               eval_int(env, "q"),
                                                               eval_int(env, "bl"),
                                                               eval_int(env, "dest"),
                                                               eval_int(env, "bk")};
                SummaSchemeValue       argv[SWEEP_MAX_ARGS] = {};
                size_t                 redraw               = 0; /* 1-based; 0 draws them all */
                for (int i = 0; i < SWEEP_CALLS; ++i) {
                    for (size_t a = 0; a < argc; ++a) {
                        const uint32_t pick = next_random(&rng) % (FIXED + 2u * LIVE);
                        if (redraw == 0u || redraw == a + 1u)
                            argv[a] = pick < FIXED ? fixed[pick] : live[(pick - FIXED) % LIVE];
                    }
                    SummaSchemeValue  out     = summa_make_scheme_unspecified();
                    const char* const message = call(b->value.value.procedure->native, argv, argc, &out);
                    if (!message)
                        summa_scheme_value_free(&out);
                    if (message && strstr(message, " - expected "))
                        break;
                    const char* const refused = message ? strstr(message, " - argument ") : nullptr;
                    redraw                    = refused ? (size_t)atoi(refused + strlen(" - argument ")) : 0u;
                    reached += redraw == 0u;
                }
                sqlite3_hard_heap_limit64(0);
                sqlite3_soft_heap_limit64(0);
                sqlite_scheme_close_all();
            }
            /* The sweep means nothing for a procedure it never got past the argument checks of. */
            if (!reached)
                printf("  never reached: %s\n", b->name->value);
            SUMMA_TEST_ASSERT(reached > 0u);
        }
        SUMMA_TEST_ASSERT(procs > 90u);
        for (size_t i = 0; i < FIXED; ++i) {
            if (fixed[i].type == SummaSchemeStringType)
                unlink(fixed[i].value.string.value->value);
            summa_scheme_value_free(&fixed[i]);
        }
        summa_scheme_environment_release(bound);
    }
    SUMMA_TEST_ASSERT_EQ(chdir(cwd), 0);
    SUMMA_TEST_ASSERT_EQ(rmdir(dir), 0);
}

int main(int argc, char** argv) {
    summa_test_begin("sqlite_scheme", argc, argv);
    SUMMA_TEST_RUN(test_query_loop);
    SUMMA_TEST_RUN(test_values_round_trip);
    SUMMA_TEST_RUN(test_out_parameters_become_results);
    SUMMA_TEST_RUN(test_errors_raise_with_sqlite_message);
    SUMMA_TEST_RUN(test_argument_errors);
    SUMMA_TEST_RUN(test_stale_and_mistyped_handles);
    SUMMA_TEST_RUN(test_close_with_open_statements);
    SUMMA_TEST_RUN(test_backup);
    SUMMA_TEST_RUN(test_backup_outlives_source_handle);
    SUMMA_TEST_RUN(test_incremental_blob);
    SUMMA_TEST_RUN(test_constants_and_features);
    SUMMA_TEST_RUN(test_threads_share_a_statement);
    SUMMA_TEST_RUN(test_no_argument_can_crash);
    return summa_test_end();
}
