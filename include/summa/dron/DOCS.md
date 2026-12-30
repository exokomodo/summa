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

| Type    | Example                          | Notes                                   |
| ------- | -------------------------------- | --------------------------------------- |
| Nil     | `nil`                            | Null / absent value                     |
| Bool    | `#t`, `#f`                       | Matches `summa/scheme`                  |
| Int     | `42`, `-7`, `0xff`               | Signed 64-bit integer                   |
| Float   | `1.0`, `-0.5`, `1e-3`            | IEEE-754 double (`%.17g` lossless text) |
| String  | `"hello\n\x00"`                  | Binary-safe UTF-8 with escapes          |
| Bytes   | `#x"deadbeef"`                   | Even-length hex byte literal            |
| Symbol  | `player`, `->`                   | Bare identifier                         |
| Keyword | `:hp`                            | Named key                               |
| Ref     | `@hero/1`                        | Reference identifier                    |
| List    | `(1 2 3)`                        | Ordered sequence                        |
| Map     | `{:id @hero :hp 100}`            | Ordered key-value pairs (even count)    |
| Tagged  | `^Entity {:id @hero}`, `; notes` | Nestable type tag; `;` line comments    |

## Binary Wire Format (`DRON` v1)

- 12-byte little-endian header: magic `"DRON"`, version `0x01`, flags `0x00`, reserved `0x0000`,
  `sym_count` (`uint32_t`).
- Interned symbol table: `sym_count` × (`ULEB128 byte_len` + raw UTF-8 bytes), shared across symbols,
  keywords, refs, and tags.
- Value stream bounded by `SUMMA_DRON_MAX_DEPTH` (`128` by default), using UB-free ZigZag ULEB128
  for signed 64-bit ints and little-endian IEEE-754 float64.

## Scheme Bindings (`dron_scheme.h`)

`dron_scheme.h` provides the library `(summa dron)`. Define `SUMMA_DRON_SCHEME_IMPLEMENTATION` next to
`SUMMA_SCHEME_IMPLEMENTATION` and register it with `summa_dron_scheme_register`. Komodo registers it for
every cartridge, so there `(import (summa dron))` is enough.

```scheme
(import (summa dron))
(define world (dron-read-file "world.dronb"))
(dron-ref (dron-tag-value world) ':name)          ; => "Ashmoor"
(dron-write-file "world.dron" world 'pretty)
```

Every DRON value has one Scheme form, and reading a value and writing it back changes nothing:

| DRON                            | Scheme                                                   |
| ------------------------------- | -------------------------------------------------------- |
| `nil`                           | the symbol `nil`                                         |
| `#t`, `42`, `1.5`, `"a"`        | the same                                                 |
| `#x"00ff"`                      | `#u8(0 255)`                                             |
| `player`, `:hp`, `@hero/1`      | the symbols `player`, `:hp`, `@hero/1`                   |
| `(1 2)`                         | `(1 2)`                                                  |
| `{:a 1 :b 2}`, `{}`             | `#((:a . 1) (:b . 2))`, `#()`: pairs in the file's order |
| `^Entity {:hp 1}`               | `#(^Entity #((:hp . 1)))`                                |

Anything else is an error that names the problem: characters, procedures, improper or circular lists,
integers beyond 64 bits, exact fractions, infinities and NaN, other vectors, maps with a key twice, symbols
that DRON text cannot hold (such as one with a space), and values nested deeper than `SUMMA_DRON_MAX_DEPTH`.

| Procedure                        | Result                                                                 |
| -------------------------------- | ---------------------------------------------------------------------- |
| `(dron-parse string)`            | The value of DRON text. Errors give line and column.                   |
| `(dron-format value [pretty?])`  | The text of a value, on one line unless `pretty?`                      |
| `(dron-encode value)`            | A bytevector of binary DRON                                            |
| `(dron-decode bytevector)`       | The value of binary DRON. Errors give the byte.                        |
| `(dron-read-file path)`          | The value of a text or binary file, told apart by its first bytes      |
| `(dron-write-file path value f)` | Writes a file. `f` is `'binary`, `'text` (one line), or `'pretty`.     |
| `(dron-ref map key [default])`   | The value of `key`. An error when it is missing without a `default`.   |
| `(dron-map? value)`              | `#t` for a map. `#()` is the empty map.                                |
| `(dron-tag? value)`              | `#t` for a tagged value                                                |
| `(dron-tag-name tagged)`         | The name as a symbol without the `^`                                   |
| `(dron-tag-value tagged)`        | The value under the tag                                                |

`dron-ref` looks at each entry in turn, so index a large map in a hash table if you read it often.

`dron-write-file` writes `path.tmp`, reads it back, and renames it over `path` only when the value is the
same, so a failed write leaves the old file as it was. When `path` is a symbolic link, the rename replaces
the link. Comments are not part of the value: reading a text file and writing it again drops them.

## Command Line

`komodo dron` converts files both ways:

```sh
komodo dron world.dron world.dronb   # text to binary
komodo dron world.dronb world.dron   # binary to text, laid out for reading
komodo dron world.dronb              # print the text
```
