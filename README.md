# summa

A core toolkit of zero-dependency single-file C23 libraries, plus flagship applications built on top
of them.

## Libraries (`include/summa/`)

Zero external dependencies — only standard C23:

| Library       | Description                                                                        |
| ------------- | ---------------------------------------------------------------------------------- |
| `arena/`      | Chained growing arena, scratch checkpoints, and O(1) fixed-size pool allocator     |
| `array/`      | Generic dynamic arrays (`SummaArray`, typed macro generators)                      |
| `bigint/`     | Arbitrary-precision signed integers                                                |
| `cli/`        | Declarative CLI option, positional, subcommand, and --help parser                  |
| `dron/`       | S-expression DRON text & binary (`v1`) codec                                       |
| `hash_map/`   | Open-addressed hash maps                                                           |
| `hash_set/`   | Open-addressed hash sets                                                           |
| `hot_reload/` | Dynamic shared-library hot reloading helpers                                       |
| `json/`       | Strict RFC 8259 JSON parser, UTF-8 DOM/builder, and serializer                     |
| `macros/`     | Token pasting & utility macros                                                     |
| `ref_count/`  | Intrusive atomic/non-atomic reference counting                                     |
| `regex/`      | Guaranteed linear-time Thompson NFA / PikeVM regular expression engine             |
| `scheme/`     | R7RS-small + R7RS-large (Red & Tangerine Editions) Scheme interpreter + native FFI |
| `spirv/`      | Direct Scheme S-expression → SPIR-V 1.3 binary + Metal MSL                         |
| `spitball/`   | 3D rigid-body physics (15-axis SAT, GJK/EPA, 4-wide SIMD solver, BVH, joints)      |
| `spitflat/`   | Zero-dep 2D rigid-body physics engine (BVH, SAT, warm-started PGS, joints)         |
| `string/`     | Reference-tracked growable strings (`SummaString`)                                 |
| `test/`       | Minimal unit test runner + scoped cleanup helpers                                  |
| `utf8/`       | Strict RFC 3629 UTF-8 codec, SWAR validation, UTF-16, and display width            |

## Applications

Hardware-facing GUI apps depend on `@sdl3//:sdl3` exclusively for windowing, input, and SDL3 GPU:

- **`komodo/`** — Unified 2D game engine (`km_*`): Love2D/Raylib-style draw API (including native GPU
  triangles `km/triangle`), native immediate-mode UI, SDL3 GPU renderer with Scheme shaders, seeded
  deterministic loop + DRON input recording/replay, `summa/scheme` cartridges, `paint` showcase, and
  stdio MCP server.
- **`bred/`** — Graphical Emacs-inspired programmable IDE rendered over `komodo`, with split panes,
  cross-project xref (`M-.`/`M-,`) & `imenu`, inline diagnostic overlays (`M-n`/`M-p`), `dired`,
  project `grep`/`compile`, keyboard macros & rectangles, live `summa/scheme` evaluation (`C-x C-e`),
  and R7RS-large Scheme extensions.
- **`daybreak/`** — Daybreak-to-C23 compiler and Summa-backed runtime (`//daybreak:daybreak`,
  `//daybreak:runtime`).
- **`simplogic/`** — Interactive digital logic gate simulator and 16-bit stored-program computer preset
  built on a pure R7RS Scheme kernel with strictly 90-degree orthogonal routing, tick-delay pipelines,
  unified RAM/ROM binary loading, `BIN`/`OCT`/`HEX` views, and DRON sheet/part serialization.
- **`spitball/`** — Interactive 3D (`Spitball`) and 2D (`Spitflat`) physics sandbox and R7RS Scheme
  physics library bindings (`(summa spitball)`, `(summa spitflat)`).

## Building & Testing

```sh
make setup      # Install Bazel / clang-format and git hooks
make build      # bazel build --config=asan //...
make test       # bazel test --config=asan //...
make check      # Format check (clang-format + markdownlint)

# Release mode
make test CONFIG=release

# Launch Komodo paint showcase, Bred, Simplogic, Physics Sandbox, or Daybreak
bazel run //komodo:komodo -- paint
bazel run //bred:bred
bazel run //simplogic:simplogic
bazel run //spitball:sandbox
bazel run //daybreak:daybreak -- emit -I daybreak/examples daybreak/examples/euler/001.day

# Run release benchmarks
bazel run --config=release //benchmarks:spitball
bazel run --config=release //benchmarks:spitflat
bazel run --config=release //benchmarks:arena
bazel run --config=release //benchmarks:regex
bazel run --config=release //benchmarks:utf8
make benchmark CONFIG=release
```

## License

MIT No Attribution
