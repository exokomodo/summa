#ifndef SQLITE_SCHEME_H
#define SQLITE_SCHEME_H

/*
 * sqlite/sqlite_scheme.h — (summa sqlite) R7RS Scheme bindings for the vendored SQLite.
 *
 * Every bound C function keeps its name with dashes: sqlite3_open_v2 is sqlite3-open-v2.
 * Constants keep their C names: SQLITE_ROW. sqlite/README.md describes the calling
 * conventions, and sqlite/src/sqlite_bindings.inc lists what is bound and what is not.
 */

#ifndef SUMMA_SCHEME_THREADSAFE
#define SUMMA_SCHEME_THREADSAFE
#endif

#include <stdbool.h>
#include <summa/scheme/scheme.h>

/* Registers the (summa sqlite) procedures and constants into `env`. */
bool sqlite_scheme_register(SummaSchemeEnvironment env);

/* Closes every handle Scheme code left open. Call it at shutdown, when no other thread is
 * still running Scheme code. Handles from before the call stay invalid after it. */
void sqlite_scheme_close_all(void);

#endif /* SQLITE_SCHEME_H */
