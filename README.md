# summa

A core toolkit of zero-dependency single-file C23 libraries, plus flagship applications built on top
of them.

## Libraries (`include/summa/`)

Zero external dependencies — only standard C23:

| Library        | Description                                                                                                   |
| -------------- | ------------------------------------------------------------------------------------------------------------- |
| `arena/`       | Chained growing arena, scratch checkpoints, and O(1) fixed-size pool allocator                                |
| `array/`       | Generic dynamic arrays (`SummaArray`, typed macro generators)                                                 |
| `base/`        | RFC 4648 Base16/32/64 (URL/Crockford), Base58, Ascii85/Z85, BIP-173/350 Bech32/Bech32m, and Scheme bindings   |
| `bigint/`      | Arbitrary-precision signed integers                                                                           |
| `bloom/`       | Bloom/Counting Bloom filters, HyperLogLog, Count-Min Sketch, Reservoir sampling, and Scheme bindings          |
| `cbor/`        | Strict RFC 8949 deterministic CBOR encoder/decoder, binary16/32/64, diagnostic notation, and Scheme bindings  |
| `cidr/`        | IPv4/IPv6 RFC 5952 codec, 128-bit CIDR subnet algebra (split, range, coalesce, exclude, LPM), Scheme bindings |
| `cli/`         | Declarative CLI option, positional, subcommand, and `--help` parser                                           |
| `color/`       | sRGB/linear/HSL/HSV/OKLab/OKLCH color spaces, CSS/hex codec, WCAG 2.1 contrast, blend modes, Scheme bindings  |
| `cron/`        | 5/6-field cron parser (`L`, `#`, macros, POSIX DOM/DOW), calendar jumper, ISO-8601 UTC, and Scheme bindings   |
| `crypto/`      | SHA-1/256/512, HMAC, HKDF, ChaCha20-Poly1305, X25519/Ed25519, CSPRNG, X.509, TLS 1.3, and Scheme bindings     |
| `csv/`         | RFC 4180 streaming & DOM CSV/TSV parser, header lookup, formula-safe writer, and Scheme bindings              |
| `daw/`         | Multi-track sequencer, piano roll, synths, mixer, `^DawSong` DRON, and WAV export                             |
| `deflate/`     | Zero-dependency RFC 1951 DEFLATE, RFC 1950 zlib, RFC 1952 gzip, CRC-32, and Adler-32 codec                    |
| `diff/`        | Myers & Patience line diff, unified diff/patch codec (forward & reverse), 3-way merge, and Scheme bindings    |
| `dns/`         | RFC 1035/3596/2782/6891 DNS wire codec, UDP/TCP stub resolver, resolv.conf, and Scheme bindings               |
| `dron/`        | S-expression DRON text & binary (`v1`) codec, checked file saves, and Scheme bindings                         |
| `expr/`        | Pratt-parsed safe expression & formula compiler/VM (short-circuit, pure-C23 math, vars, and Scheme bindings)  |
| `fuzzy/`       | Optimal DP fuzzy matcher/ranker, Levenshtein/Damerau, Jaro-Winkler, trigram similarity, and Scheme bindings   |
| `glob/`        | Polynomial-time glob matcher (doublestar, classes), brace/range expander, `.gitignore`, and Scheme bindings   |
| `graph/`       | BFS/DFS, Dijkstra/A*/Bellman-Ford, toposort, Tarjan SCC, Kruskal MST, Graphviz DOT, and Scheme bindings       |
| `hash_map/`    | Open-addressed hash maps                                                                                      |
| `hash_set/`    | Open-addressed hash sets                                                                                      |
| `hot_reload/`  | Dynamic shared-library hot reloading helpers                                                                  |
| `html/`        | HTML escaping, void/raw-text element tables, tag shorthand, and Hiccup-style `(summa html)` Scheme bindings   |
| `http/`        | HTTP/1.1 & HTTPS/TLS 1.3 server/client (routing, JWT/auth, sessions, rate-limit, SSE, WebSockets, Scheme)     |
| `image/`       | Zero-dependency C23 multi-format image codec (PNG via `summa/png`, QOI, BMP, TGA, Netpbm P2/P3/P5/P6)         |
| `ini/`         | INI & `.env` parser/writer (quotes, escapes, `${VAR}` interpolation, typed getters, merge), Scheme bindings   |
| `json/`        | Strict RFC 8259 JSON parser, UTF-8 DOM/builder, and serializer                                                |
| `kv/`          | Embedded CRC-32 WAL KV store (AVL scans, atomic batches, TTL, ChaCha20-Poly1305 encryption, Scheme bindings)  |
| `log/`         | Thread-safe structured JSON/console logger (child scopes, rotating files, ring sink, and Scheme bindings)     |
| `macros/`      | Token pasting & utility macros                                                                                |
| `markdown/`    | CommonMark & GFM AST parser (tables, task lists, fences), safe HTML5 & ANSI renderers, and Scheme bindings    |
| `mime/`        | MIME registry/sniffer, RFC 2045/2047/5987 headers, QP & multipart/form-data codec, and Scheme bindings        |
| `modeler/`     | Half-edge/n-gon 3D mesh editor, UVs, modifiers, rigging, `.mesh.dron`, `.obj`/`.gltf`/`.glb`                  |
| `msgpack/`     | Zero-dep MessagePack binary codec (DOM, streaming writer, ext types, timestamps 32/64/96, Scheme bindings)    |
| `otp/`         | RFC 4226 HOTP & RFC 6238 TOTP (SHA-1/256/512, Base32, constant-time verify, otpauth:// URI), Scheme bindings  |
| `path/`        | Portable POSIX/Windows path normalization, join, relative, common prefix, sandboxed containment, and Scheme   |
| `pdf/`         | PDF 1.4 writer (multi-page, Bezier paths, 14 Type1 fonts, RGB/gray images, links, xref), and Scheme bindings  |
| `pixelart/`    | Multi-layer sprite studio, blends, dithering, symmetry, animation tags, `^PixelSprite` DRON                   |
| `png/`         | Zero-dependency RFC 2083 PNG encoder & decoder (adaptive filters, PLTE/tRNS, bit depths 1..16, Adam7)         |
| `qrcode/`      | ISO/IEC 18004 QR Code encoder (V1–V40, ECC L/M/Q/H, RS/BCH, SVG/UTF-8/PBM/ASCII), and Scheme bindings         |
| `ref_count/`   | Intrusive atomic/non-atomic reference counting                                                                |
| `regex/`       | Guaranteed linear-time Thompson NFA / PikeVM regular expression engine                                        |
| `rhema/`       | Stratified Datalog fact store (recursion, negation, comparisons), nested rollback, DRON, and Scheme bindings  |
| `scheme/`      | R7RS-small + R7RS-large Scheme interpreter, NaN-boxed bytecode VM, optional ARM64/x86-64 JIT, and native FFI  |
| `semver/`      | Strict SemVer 2.0.0 parser, precedence comparator, bump/sort, npm-style ranges, and Scheme bindings           |
| `sfx/`         | Procedural SFX synthesizer (FM/subtractive/noise, ADSR, SVF, delay), `^SfxPatch` DRON & WAV                   |
| `spirv/`       | Direct Scheme S-expression to SPIR-V 1.3 binary + Metal MSL                                                   |
| `spitball/`    | 3D rigid-body physics (15-axis SAT, GJK/EPA, swept CCD, 4-wide SIMD solver, BVH, joints/limits/motors)        |
| `spitflat/`    | Zero-dep 2D rigid-body physics engine (BVH, SAT, swept CCD, warm-started PGS, joints/limits/motors)           |
| `sql/`         | Embedded SQL engine (lexer/parser, B-tree indexes, JOIN/GROUP BY, transactions, CRC-32 WAL, Scheme bindings)  |
| `stats/`       | Descriptive & streaming statistics (Welford/Pebay, quantiles, Pearson/Spearman, OLS, histograms, and Scheme)  |
| `string/`      | Reference-tracked growable strings (`SummaString`)                                                            |
| `tar/`         | POSIX ustar & PAX extended-header `.tar` / `.tar.gz` archive codec, streaming reader, and Scheme bindings     |
| `template/`    | Mustache/Handlebars-lite HTML-safe template engine (sections, partials, filters, delimiters, Scheme bindings) |
| `terminal/`    | VT100/ANSI/xterm grid kernel, alt screen, scrollback, UTF-8, TrueColor SGR, `^TerminalSession`                |
| `test/`        | Minimal unit test runner + scoped cleanup helpers                                                             |
| `texture/`     | Tileable 23-node procedural PBR texture graph, seamless paint, Cook-Torrance preview, DRON                    |
| `time/`        | Civil calendar, RFC 3339, HTTP-date (RFC 9110), compound durations, monotonic stopwatch, and Scheme bindings  |
| `toml/`        | Strict TOML v1.0.0 parser, typed DOM/builder, round-trip serializer, RFC 3339 datetimes, and Scheme bindings  |
| `trie/`        | Compressed radix/Patricia trie (prefix search, longest-prefix), Aho-Corasick matcher, and Scheme bindings     |
| `ttf/`         | Zero-dependency C23 TrueType (`.ttf`/`.ttc`) parser, AA scanline rasterizer, and glyph atlas baker            |
| `url/`         | RFC 3986 URI/URL parser, normalizer, resolver, percent codec, query builder, and Scheme bindings              |
| `usfm/`        | USFM 3.0 & VPL Bible parser/serializer, reference parser, canon/versification mapping, and search             |
| `utf8/`        | Strict RFC 3629 UTF-8 codec, SWAR validation, UTF-16, and display width                                       |
| `uuid/`        | Zero-dep C23 RFC 9562 UUID (v4, v5, monotonic v7), Crockford Base32 ULID, and Scheme bindings                 |
| `worker_pool/` | Work-stealing thread pool, strands, cancel tokens, futures/fences, IPC (mq/shm), and Scheme bindings          |
| `xml/`         | XML 1.0 DOM/SAX parser, entity codec, W3C canonical serializer, and SXML Scheme bindings                      |
| `yaml/`        | YAML 1.2 Core Schema DOM parser, anchors/aliases, block scalars, multi-doc emitter, and Scheme bindings       |
| `zip/`         | Zero-dependency PKZIP archive reader and writer (`STORE` + `DEFLATE`)                                         |

## SQLite (`sqlite/`)

The one vendored dependency: the SQLite amalgamation, kept current by a scheduled workflow, with generated
`(summa sqlite)` Scheme bindings to its C API. Nothing in `include/summa/` uses it, and `sql/` above is a separate,
zero-dependency engine. See [`sqlite/README.md`](sqlite/README.md).

## Applications

Hardware-facing GUI apps depend on `@sdl3//:sdl3` exclusively for windowing, input, and SDL3 GPU
(Vulkan on Linux X11/Wayland, Metal on macOS).

**Komodo is Summa's unified engine for both games and desktop applications**, and all creative tools
standardize on **tagged `.dron` formats** and **PKZIP `.zip` (`DRON + assets`) bundles**:

- **`studio/`** — Multi-threaded docked creative IDE & workbench (`engine` classic layout with centered **Scene**,
  right **Hierarchy**, and bottom **Assets** + **Terminal**; plus `starter`, `quad`, and workspace presets) with
  universal drag-and-drop tab docking and persistent `~/.config/exokomodo/studio/settings.dron` settings. Unites
  **Scene** (`main.scm` playback), **Bred**, **Terminal**, **Modeler**, **Texture**, **PixelArt**, **SFX**, **DAW**,
  and **Spitball** over isolated `KmPaneSurface` worker strands and `StudioAssetBus` hot-reload, built for both humans
  and AI agents via unified MCP (`--mcp` / `--gui-mcp`) and Scheme REPL (`studio/eval`).
- **`komodo/`** — Unified game and application engine (`km_*`): batched GPU 2D draw lists with
  clip-safe compositing, native immediate-mode UI (`km_ui_*`), SDL3 GPU renderer with Scheme shaders,
  multi-threaded `KmJobSystem` + `KmStrand`, seeded deterministic loop + DRON input recording/replay,
  `km_bundle.h` PKZIP `.zip` codec, `summa/scheme` cartridges, `paint` showcase, and MCP server.
- **`terminal/`** — GPU-rendered VT100/xterm POSIX PTY terminal emulator with `(summa terminal kernel)`,
  loadable as a standalone Scheme cartridge (`--cartridge`), embedded inside `bred` (`*terminal*`), and
  docked in `studio/`.
- **`bred/`** — Graphical Emacs-inspired programmable IDE rendered over `komodo`, with split tree
  management & windmove, cross-project xref (`M-.`/`M-,`) & `imenu`, inline diagnostic overlays
  (`M-n`/`M-p`), `dired`, regex search/replace/project-grep, incremental syntax cache, `*scheme-repl*`
  output capture, non-blocking `*shell*`, and embedded GPU `*terminal*` buffer.
- **`modeler/`**, **`texture/`**, **`pixelart/`**, **`sfx/`**, **`daw/`** — Modular authoring tools
  for 3D meshes, procedural PBR textures, animated sprites, synthesized SFX, and multi-track audio; each
  runnable standalone, in MCP mode (`--mcp`), and inside `studio/`.
- **`simplogic/`** — Interactive digital logic gate simulator, 16-bit Mano Machine Basic Computer preset & two-pass
  assembler (`--mano-asm`), live zero-allocation waveform / logic-analyzer trace view (`BIN`/`OCT`/`HEX` bus decoding),
  and reusable DRON subcircuit IC packaging on pure R7RS Scheme with 90-degree routing, RAM/ROM binary loading, and
  Studio kernel mode.
- **`spitball/`** — Interactive 3D (`Spitball`) and 2D (`Spitflat`) physics sandbox, R7RS Scheme
  physics bindings (`(summa spitball)`, `(summa spitflat)`), and Studio kernel mode.
- **`daybreak/`** — Daybreak-to-C23 compiler and Summa-backed runtime (`//daybreak:daybreak`,
  `//daybreak:runtime`).

## Installing with Homebrew

Every application has a Homebrew formula in [`Formula/`](Formula/), so this repository is its own tap. It works on
macOS (arm64 and x86_64) and Linux (x86_64 and arm64):

```sh
brew tap exokomodo/summa https://github.com/exokomodo/summa
brew install exokomodo/summa/bred      # or daw, daybreak, komodo, modeler, pixelart,
                                       # sfx, simplogic, spitball, studio, terminal, texture
```

Formulas build from source with Bazel, fetched by `bazelisk`. Until a release is tagged, install the latest `main`
with `--HEAD` (`brew install --HEAD exokomodo/summa/bred`). Pushing a `v*` tag opens a pull request that points every
formula at that tag's source tarball. Runtime assets, such as `bred/lisp/`, go in the formula's `libexec/`, so the
installed binaries work outside a Bazel workspace.

`scripts/brew_check.sh [app ...]` (`make brew/check`) builds, tests and audits the formulas from your checkout; CI runs
it on macOS and Linux.

## Building & Testing

```sh
make setup         # Install Bazel / clang-format and git hooks
make build         # bazel build --config=asan //...
make test          # bazel test --config=asan //...
make check         # Format check (clang-format + markdownlint)
make verify-linux  # Run Ubuntu 24.04 Docker ASan/Release + windowed X11 & Wayland GUI smoke tests

# Symlink applications into ~/.local/bin (builds any missing targets first)
make install        # Release symlinks: bred, studio, terminal, ...
make install/debug  # Debug symlinks:   bred-debug, studio-debug, ... (DEBUG_CONFIG=asan or dbg)
make install/all    # Both release and *-debug symlinks (override PREFIX= or APPS=, REBUILD=1)
make uninstall      # Remove symlinks pointing into this repo

# Release mode
make test CONFIG=release

# Without Bazel (see below)
make native         # Build
make native/test    # Build and run every test

# Launch Summa Studio or standalone modular tools
bazel run --config=release //studio:studio -- --layout quad
bazel run --config=release //komodo:komodo -- paint
bazel run --config=release //bred:bred
bazel run --config=release //terminal:terminal
bazel run --config=release //modeler:modeler
bazel run --config=release //texture:texture
bazel run --config=release //pixelart:pixelart
bazel run --config=release //sfx:sfx
bazel run --config=release //daw:daw
bazel run --config=release //simplogic:simplogic
bazel run --config=release //spitball:sandbox
bazel run //daybreak:daybreak -- emit -I daybreak/examples daybreak/examples/euler/001.day

# Run release benchmarks
bazel run --config=release //benchmarks:spitball
bazel run --config=release //benchmarks:spitflat
bazel run --config=release //benchmarks:arena
bazel run --config=release //benchmarks:dron
bazel run --config=release //benchmarks:http
bazel run --config=release //benchmarks:http_client
bazel run --config=release //benchmarks:regex
bazel run --config=release //benchmarks:utf8
bazel run --config=release //benchmarks:worker_pool
make benchmark CONFIG=release
```

### Without Bazel

`make native` builds the same libraries, examples, benchmarks, applications, and tests as Bazel does, using only GNU
make, a C23 compiler, and SDL3:

```sh
brew install sdl3 pkgconf                                       # macOS
sudo apt-get install build-essential libsdl3-dev pkg-config     # Ubuntu 26.04

make native/test CONFIG=release
out/release/_main/bred/bred       # run an application from the repository root
make -f native.mk run/tests/array # one test; `make -f native.mk list` names them all
```

`CONFIG`, `CC`, and `JOBS` can be set on the command line. `SDL=0` leaves out the windowed applications, so SDL3 is not
needed. CI runs this path on every pull request, on Linux and macOS.

## License

MIT No Attribution
