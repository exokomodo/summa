/*
 * Compiles the vendored SQLite. The options live here rather than in a build file, so
 * every build of it is the same.
 */

/* The bindings call it from any thread. */
#define SQLITE_THREADSAFE 1

/* Turns NULL and out-of-range arguments into SQLITE_MISUSE or SQLITE_RANGE instead of undefined behavior. */
#define SQLITE_ENABLE_API_ARMOR 1

/* "x" is always an identifier, never a string. */
#define SQLITE_DQS 0

#define SQLITE_OMIT_DEPRECATED 1
#define SQLITE_OMIT_LOAD_EXTENSION 1

#define SQLITE_ENABLE_COLUMN_METADATA 1
#define SQLITE_ENABLE_FTS5 1
#define SQLITE_ENABLE_MATH_FUNCTIONS 1

#include "../vendor/sqlite3.c"
