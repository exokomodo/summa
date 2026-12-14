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
