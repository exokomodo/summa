# sqlite

The [SQLite](https://sqlite.org) amalgamation, and `(summa sqlite)`, Scheme bindings generated from its header.

| Path                                          | Contents                                                                |
| --------------------------------------------- | ----------------------------------------------------------------------- |
| `vendor/sqlite3.c`, `vendor/sqlite3.h`        | Unmodified upstream files                                               |
| `src/sqlite3_impl.c`                          | Compile options, then the file above                                    |
| `src/sqlite_bindings.inc`                     | Generated bindings, with the functions that are not bound and why       |
| `src/sqlite_scheme.c`                         | Handles, value conversion, and the bindings that cannot be generated    |
| `update.py`                                   | Vendors a new release and generates the bindings; `--help` lists modes  |

Bazel targets: `//sqlite:sqlite3` for C code, and `//sqlite:scheme` for the bindings.

## Using it from Scheme

`bred` registers the library. Another program calls `sqlite_scheme_register(env)`.

```scheme
(import (summa sqlite))

(define db (sqlite3-open "notes.db"))
(sqlite3-exec db "CREATE TABLE IF NOT EXISTS note (id INTEGER PRIMARY KEY, body TEXT)")

(define insert (car (sqlite3-prepare-v2 db "INSERT INTO note (body) VALUES (?)")))
(sqlite3-bind-text insert 1 "hello")
(sqlite3-step insert)
(sqlite3-finalize insert)

(define query (car (sqlite3-prepare-v2 db "SELECT id, body FROM note")))
(let loop ()
  (when (= (sqlite3-step query) SQLITE_ROW)
    (write (list (sqlite3-column-int64 query 0) (sqlite3-column-text query 1)))
    (loop)))
(sqlite3-finalize query)
(sqlite3-close db)
```

Each procedure is the C function with dashes in its name, so the
[SQLite documentation](https://sqlite.org/c3ref/funclist.html) applies, with these differences:

- A function that writes to pointers takes no arguments for them. It returns what was written: one value, or a list
  when there are several. `sqlite3-prepare-v2` returns the statement and the rest of the SQL. A result code other than
  `SQLITE_OK` raises an error with SQLite's message.
- Any other function that returns a result code returns it as an integer, so check it as in C.
- A string or bytevector carries its own length, so there is no length argument.
- `#f` stands for `NULL`, both ways.
- `(sqlite3-exec db sql)` takes no callback and drops any rows.
- `(sqlite3-blob-read blob n offset)` returns a bytevector.
- Connections always use `SQLITE_OPEN_FULLMUTEX`.

A handle is an integer. Using one that is closed, of the wrong type, or the destination of a running backup raises an
error. Handles are not garbage collected, so close them.

## Updating

`.github/workflows/sqlite-update.yml` runs `update.py` every day. When sqlite.org has a newer release, it opens a pull
request that merges itself once the required checks pass. It stops without one if the release would remove a binding.
Closing the pull request declines that version.

The workflow needs a repository secret named `SQLITE_UPDATE_TOKEN`: a fine-grained personal access token for this
repository with read and write access to Contents and Pull requests.

Since nobody reads those pull requests first, the generator binds a new function only if a rule in `update.py` covers
all of it. To bind one that was skipped, add it to the table there that applies, or write it in `src/sqlite_scheme.c`.
