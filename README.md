# summa

A core toolkit of zero-dependency single-file C23 libraries, plus flagship applications built on top
of them.

## Libraries (`include/summa/`)

Zero external dependencies — only standard C23:

| Library           | Description                                                      |
| ----------------- | ---------------------------------------------------------------- |
| `array/`          | Generic dynamic arrays (`SummaArray`, typed macro generators)    |
| `dron/`           | S-expression DRON text & binary (`v1`) codec                     |
| `hash_map/`       | Open-addressed hash maps                                         |
| `hash_set/`       | Open-addressed hash sets                                         |
| `macros/`         | Token pasting & utility macros                                   |
| `ref_count/`      | Intrusive atomic/non-atomic reference counting                   |
| `scheme/`         | R7RS-inspired Scheme interpreter + native host FFI               |
| `spirv/`          | Direct Scheme S-expression → SPIR-V 1.3 binary + Metal MSL       |
| `string/`         | Reference-tracked growable strings (`SummaString`)               |
| `test/`           | Minimal unit test runner + scoped cleanup helpers                |

## Applications

Hardware-facing GUI apps depend on `@sdl3//:sdl3` exclusively for windowing, input, and SDL3 GPU:

- **`komodo/`** — Unified 2D game engine (`km_*`): Love2D/Raylib-style draw API, native
  immediate-mode UI, SDL3 GPU renderer with Scheme shaders, seeded deterministic loop + DRON input
  recording/replay, `summa/scheme` cartridges, `paint` showcase, and stdio MCP server.
- **`bred/`** — Graphical Emacs-inspired programmable editor rendered over `komodo`, with split
  panes, live `summa/scheme` evaluation (`C-x C-e`), and Scheme-defined commands/keybinds.
- **`daybreak/`** — Daybreak-to-C23 compiler and Summa-backed runtime (`//daybreak:daybreak`,
  `//daybreak:runtime`).

## Building & Testing

```sh
make setup      # Install Bazel / clang-format and git hooks
make build      # bazel build --config=asan //...
make test       # bazel test --config=asan //...
make check      # Format check (clang-format + markdownlint)

# Release mode
make test CONFIG=release

# Launch Komodo paint showcase, Bred, or Daybreak
bazel run //komodo:komodo -- paint
bazel run //bred:bred
bazel run //daybreak:daybreak -- emit -I daybreak/examples daybreak/examples/euler/001.day
```

## License

MIT No Attribution
