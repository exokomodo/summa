# dron.h

Single-file S-expression DRON (Data Rich Object Notation) text and binary codec.
STB-style C23 header with zero external dependencies.

## Usage

Define `SUMMA_DRON_IMPLEMENTATION` in one translation unit before including the header:

```c
#define SUMMA_DRON_IMPLEMENTATION
#include <summa/dron/dron.h>
```

## Text Grammar

| Type    | Example                          | Notes                                    |
| ------- | -------------------------------- | ---------------------------------------- |
| Nil     | `nil`                            | Null / absent value                      |
| Bool    | `#t`, `#f`                       | Matches `summa/scheme`                   |
| Int     | `42`, `-7`, `0xff`               | Signed 64-bit integer                    |
| Float   | `1.0`, `-0.5`, `1e-3`            | IEEE-754 double (fewest lossless digits) |
| String  | `"hello\n\x00"`                  | Binary-safe UTF-8 with escapes           |
| Bytes   | `#x"deadbeef"`                   | Even-length hex byte literal             |
| Symbol  | `player`, `->`                   | Bare identifier                          |
| Keyword | `:hp`                            | Named key                                |
| Ref     | `@hero/1`                        | Reference identifier                     |
| List    | `(1 2 3)`                        | Ordered sequence                         |
| Map     | `{:id @hero :hp 100}`            | Ordered key-value pairs (even count)     |
| Tagged  | `^Entity {:id @hero}`, `; notes` | Nestable type tag; `;` line comments     |

## Binary Wire Format (`DRON` v1)

- 12-byte little-endian header: magic `"DRON"`, version `0x01`, flags `0x00`, reserved `0x0000`,
  `sym_count` (`uint32_t`).
- Interned symbol table: `sym_count` × (`ULEB128 byte_len` + raw UTF-8 bytes), shared across symbols,
  keywords, refs, and tags.
- Value stream bounded by `SUMMA_DRON_MAX_DEPTH` (`128` by default), using UB-free ZigZag ULEB128
  for signed 64-bit ints and little-endian IEEE-754 float64.

Text errors report a line and column, and binary errors a byte offset. `summa_dron_error_describe` formats either.

## Files

- `summa_dron_read_file(path)` tells text from binary by content. The name does not matter.
- `summa_dron_write_file(path, val, &err)` writes binary to a `.dronb` path and pretty text to a `.dron` path. It writes
  a temporary file beside `path`, reads it back, compares, and then renames it over `path`. A failed save leaves the old
  file as it was.
- Text from `summa_dron_write_file` comes back byte for byte after a trip through binary. Text written by hand keeps its
  values, but its layout is normalized and its comments are dropped.
- Binary can hold names that text cannot, such as a symbol with a space. Writing one as text is an error that gives the
  name.

`komodo dron <in> [out]` converts files from the command line.

## Scheme Bindings

`(import (summa dron))` works in every Komodo cartridge and in bred. Other hosts call `summa_dron_scheme_register` from
`dron_scheme.h`.

| DRON                                   | Scheme                                   |
| -------------------------------------- | ---------------------------------------- |
| Bool, Int, Float, String, Symbol, List | The same Scheme type                     |
| Bytes                                  | Bytevector                               |
| Nil                                    | `(dron-nil)`                             |
| Keyword `:hp`                          | `(dron-keyword 'hp)`                     |
| Ref `@hero/1`                          | `(dron-ref 'hero/1)`                     |
| Map `{:hp 7}`                          | `(dron-map (cons (dron-keyword 'hp) 7))` |
| Tagged `^Vec2 (1 2)`                   | `(dron-tagged 'Vec2 '(1 2))`             |

The last five compare with `equal?`.

- `(dron-parse string)`, `(dron-format value [pretty?])`, `(dron-encode value)`, `(dron-decode bytevector)`
- `(dron-read-file path)`, `(dron-write-file path value)`
- `dron-nil?`, `dron-keyword?`, `dron-ref?`, `dron-map?`, `dron-tagged?`
- `(dron-keyword-name k)`, `(dron-ref-name r)`, `(dron-tagged-tag t)`, `(dron-tagged-value t)`
- `(dron-map-entries m)` returns an alist. `(dron-map-ref m key [default])` returns `#f` for a missing key when no
  default is given.
