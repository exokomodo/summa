# Summa Scheme vs. Chez Scheme 10.4.1 Benchmark Assessment

## 1. Environment & Methodology

All measurements were collected live on the same machine under idle desktop load:

- **Hardware**: Apple M2 Pro (12 CPU cores, 16 GiB RAM)
- **Operating System**: macOS 26.6.2 (Build 25G83, `arm64-apple-darwin25.6.0`)
- **C Compiler & Build**: Apple clang 21.0.0 (`clang-2100.3.34.2`), `-std=c2x`, Bazel 9.2.0 (`--config=release`, `-c opt`
  with `NDEBUG`)
- **Peer Engine**: Chez Scheme `10.4.1` (`/opt/homebrew/bin/chez`), measured at both `--optimize-level 2` and
  `--optimize-level 3`
- **Harness**: [`benchmarks/scheme/main.c`](./main.c) (`--suite all --json -r 5`) driven by
  [`benchmarks/scheme/compare_chez.py`](./compare_chez.py)

Reproduce locally:

```sh
bazel build --config=release //benchmarks:scheme
python3 benchmarks/scheme/compare_chez.py
```

### Timing & Verification Protocol

1. **Exact program parity**: Each of the 23 cases (13 micro + 10 portable R7RS/R6RS macro benchmarks) is generated once
   by `//benchmarks:scheme --dump-case NAME` using only core Scheme primitives (`define`, `lambda`, `let`, `let*`,
   `letrec`, `if`, `cond`, `begin`, `quote`, `cons`/`car`/`cdr`, `make-vector`/`vector-ref`/`vector-set!`, exact
   integer arithmetic). Both engines execute identical Scheme source.
2. **Steady-state isolation (`eval_ms`)**: Setup `define` forms are read and evaluated first; `summa/scheme` times only
   `summa_scheme_evaluate` on the final expression (`eval_ms`), and Chez Scheme wraps the final expression in
   `(__summa_bench_thunk)` timed via `(current-time 'time-monotonic)`.
3. **Auto-calibration**: Chez Scheme repeats each thunk `K` times until a single sample lasts `>= 20.0 ms`, runs one
   warmup sample, and records the minimum of 5 runs (`best of 5`). `summa/scheme` runs 5 iterations per case (with
   pre-warmed symbol interning) and reports the fastest run.
4. **Correctness & leak gates**: Every run verifies `net_allocs == 0` in `summa/scheme` and exact printed
   return-value equality across `summa/scheme`, Chez `-O2`, and Chez `-O3` on all 23 cases.

---

## 2. Measured Results

### Cold Startup (`(+ 1 2)` -> `3`)

| Target                              | Min (ms) | Median (ms) | Mean (ms) | Notes     |
| :---------------------------------- | -------: | ----------: | --------: | :-------- |
| summa/scheme (in-process embed)     |   0.0150 |           - |         - | best of 5 |
| summa/scheme (CLI `--eval`)         |    3.298 |       3.648 |     3.630 | 15 runs   |
| Chez Scheme 10.4.1 (`-O2 --script`) |   37.820 |      39.903 |    39.722 | 15 runs   |
| Chez Scheme 10.4.1 (`-O3 --script`) |   38.231 |      40.911 |    40.718 | 15 runs   |

`summa/scheme` starts **~11x faster** as a standalone CLI process (`3.648 ms` vs `39.903 ms` / `40.911 ms` median) and
initializes an isolated global interpreter environment, parses, evaluates, and tears down `(+ 1 2)` in **15.0
microseconds** (`0.0150 ms`) in-process.

### Micro-Benchmark Suite (13 cases)

| Case                 |  Calls | Summa Eval (ms) | Chez -O2 (ms) | Chez -O3 (ms) | Ratio -O2 | Ratio -O3 | Allocs/call | Bytes/call |      Result |
| :------------------- | -----: | --------------: | ------------: | ------------: | --------: | --------: | ----------: | ---------: | ----------: |
| call/tail-loop       | 200000 |        212.1260 |        0.2607 |        0.2602 |    813.8x |    815.2x |       14.00 |     2360.8 | 20000100000 |
| call/nullary         | 400000 |        301.1999 |        0.4040 |        0.4041 |    745.6x |    745.3x |        9.00 |     1532.4 |      200000 |
| call/ternary         | 400000 |        327.3041 |        0.4124 |        0.4106 |    793.7x |    797.2x |       10.00 |     1820.4 |      200000 |
| args/list-thread-1   | 100000 |        150.7280 |        0.1436 |        0.1294 |   1049.7x |   1165.2x |       20.01 |     3385.8 |      100000 |
| args/list-thread-16  | 100000 |        151.5741 |        0.1436 |        0.1293 |   1055.6x |   1172.2x |       20.01 |     3385.8 |      100000 |
| args/list-thread-128 | 100000 |        153.1050 |        0.1436 |        0.1294 |   1066.3x |   1183.5x |       20.01 |     3386.3 |      100000 |
| args/list-walk-32    | 136000 |        234.1380 |        0.1555 |        0.1189 |   1505.3x |   1968.5x |       19.36 |     2934.2 |         528 |
| args/list-walk-256   | 129000 |        225.7900 |        0.1507 |        0.1184 |   1498.7x |   1907.4x |       19.92 |     3007.4 |       32896 |
| lookup/chain-1       | 100000 |         84.4080 |        0.1043 |        0.1044 |    809.4x |    808.7x |       14.01 |     2361.1 |      100000 |
| lookup/chain-32      | 100000 |        122.5750 |        0.1043 |        0.1045 |   1175.4x |   1172.7x |       14.01 |     2362.6 |      100000 |
| lookup/globals-8     | 100000 |        120.4240 |        0.1435 |        0.1293 |    839.2x |    931.4x |       14.01 |     2361.8 |      800000 |
| lookup/globals-256   | 100000 |        141.5880 |        0.1435 |        0.1292 |    986.6x |   1095.6x |       14.02 |     2366.5 |    25600000 |
| symbols/wide-frame   | 200000 |        289.8080 |        0.6715 |        0.6696 |    431.6x |    432.8x |       21.00 |     3873.0 |          36 |

### Macro-Benchmark Suite (10 cases)

| Case              |  Calls | Summa Eval (ms) | Chez -O2 (ms) | Chez -O3 (ms) | Ratio -O2 | Ratio -O3 | Allocs/call | Bytes/call |      Result |
| :---------------- | -----: | --------------: | ------------: | ------------: | --------: | --------: | ----------: | ---------: | ----------: |
| macro/tail-sum    | 200000 |        216.4679 |        0.2598 |        0.2601 |    833.1x |    832.1x |       14.00 |     2360.8 | 20000100000 |
| macro/fib         | 392835 |        397.5360 |        0.6868 |        0.6857 |    578.8x |    579.7x |       14.00 |     2292.4 |      121393 |
| macro/tak         | 318051 |        379.0781 |        0.4760 |        0.4764 |    796.4x |    795.7x |       16.25 |     2964.6 |           7 |
| macro/ack         | 172233 |        212.9431 |        0.2317 |        0.2316 |    919.0x |    919.5x |       16.00 |     2713.2 |         509 |
| macro/deriv       |  31801 |         55.7249 |        0.0498 |        0.0489 |   1119.5x |   1139.0x |       17.41 |     2727.6 |          43 |
| macro/diviter     |  10301 |         23.6580 |        0.0197 |        0.0193 |   1200.2x |   1222.7x |       26.86 |     4089.9 |         100 |
| macro/divrec      |  10201 |         22.8958 |        0.0249 |        0.0250 |    917.8x |    916.5x |       27.08 |     3933.0 |         100 |
| macro/nqueens     |  62080 |        163.2509 |        0.1553 |        0.1482 |   1051.0x |   1101.3x |       34.08 |     5718.6 |          92 |
| macro/sieve       |   5065 |          8.1499 |        0.0091 |        0.0066 |    898.3x |   1232.7x |       16.61 |     3485.4 |         303 |
| macro/closure-map |  40201 |         45.0830 |        0.0549 |        0.0486 |    821.7x |    928.3x |       13.86 |     2220.5 |     4234800 |

### Aggregate Geometric Mean Slowdown (`summa eval_ms / Chez`)

| Suite | Cases | Geomean vs -O2 | Geomean vs -O3 |
| :---- | ----: | -------------: | -------------: |
| micro |    13 |         938.2x |        1016.1x |
| macro |    10 |         897.1x |         945.0x |
| all   |    23 |         920.1x |         984.6x |

---

## 3. Architectural Root-Cause Analysis

The ~900x–1,000x steady-state gap between `summa/scheme` and Chez Scheme 10.4.1 comes from seven compounding design
choices in [`include/summa/scheme/scheme.h`](../../include/summa/scheme/scheme.h). Every struct size and line
reference below was directly measured against the repository headers.

### 3.1 Per-Call Heap Allocation Explosion (Exact `call/tail-loop` Breakdown)

Even a pure integer tail loop (`call/tail-loop`: `(loop (- i 1) (+ acc i))`) performs **14.00 `malloc` calls and
2,360.8 bytes** per user procedure call. Inspecting `summa_scheme_eval_cek` (`scheme.h:20064-23397`),
`summa_scheme_procedure_frame_impl` (`scheme.h:17888-17958`), and `summa_scheme_value_copy` (`scheme.h:4805-4924`)
accounts for all 14 allocations and 2,360 bytes per iteration:

| Step in One `loop` Iteration | Mechanism in `scheme.h`                           | Allocs |    Bytes |
| :--------------------------- | :------------------------------------------------ | -----: | -------: |
| Call frame `env`             | `RefCount_t` (16 B) + `SummaSchemeEnvironment_t`  |      1 |      120 |
| `env->bindings.value`        | 2 × `SummaSchemeBinding` (104 B each)             |      1 |      208 |
| `if` continuation frame      | `SUMMA_CONT_IF` (`RefCount_t` 16 B + 408 B)       |      1 |      424 |
| Builtin `=` binding copy     | `summa_scheme_symbol_list_copy` (32 B + 8×16 B)   |      2 |      160 |
| `(= i 0)` `call_args`        | 2 × `SummaSchemeValue` (88 B each)                |      1 |      176 |
| `loop` call continuation     | `SUMMA_CONT_CALL` (`RefCount_t` 16 B + 408 B)     |      1 |      424 |
| `loop` `cf->list0`           | 2 × `SummaSchemeValue` (88 B each)                |      1 |      176 |
| Builtin `-` binding copy     | `summa_scheme_symbol_list_copy` (32 B + 8×16 B)   |      2 |      160 |
| `(- i 1)` `call_args`        | 2 × `SummaSchemeValue` (88 B each)                |      1 |      176 |
| Builtin `+` binding copy     | `summa_scheme_symbol_list_copy` (32 B + 8×16 B)   |      2 |      160 |
| `(+ acc i)` `call_args`      | 2 × `SummaSchemeValue` (88 B each)                |      1 |      176 |
| **Total per iteration**      | **All 14 allocations freed within the same step** | **14** | **2360** |

In `call/nullary` (`(+ acc (unit))`), leaving the atom fast-path causes `SUMMA_CONT_CALL` (`scheme.h:22110`) to copy
`f->a` into `cur_proc`, performing a *second* `summa_scheme_symbol_list_copy` on `+` (+2 allocs / +160 B), while reusing
`f->list0` as `call_args` (-1 alloc / -176 B). Across 2 calls per outer loop (`loop` + `unit`), this matches the
measured `9.00 allocs/call` and `1,532.4 B/call`; adding 3 bindings in `call/ternary` adds `call_args[3]` (264 B) +
`bindings[3]` (312 B) = 576 B / 2 = `+288.0 B/call` (`1,820.4 B/call`).

### 3.2 Smoking Gun: Copying Empty Parameter Lists on Every Builtin Reference

`summa_scheme_environment_init_global` (`scheme.h:6252-6257`) populates all 295 builtin procedures using:

```c
summa_make_scheme_procedure(name, summa_symbol_list_make_empty(), nullptr)
```

Because `summa_symbol_list_make_empty()` allocates a non-null `SummaSchemeSymbolList` with default capacity 8
(`include/summa/array/array.h:242-245`) and leaves `body_counted = false` (`scheme.h:327`), every single variable
lookup of `+`, `-`, `=`, `car`, `cdr`, etc. executes `summa_scheme_value_copy` (`scheme.h:4867-4870`), calling
`summa_scheme_symbol_list_copy` (`scheme.h:4776-4785`). That allocates and immediately discards a 32-byte header and a
128-byte element array—**6 of the 14 allocations (42.9%)** in `call/tail-loop` and `macro/tail-sum`!

### 3.3 Oversized Inline Value Representation

`SummaSchemeValue` (`scheme.h:493-496`) embeds `SummaSchemeProcedure` (11 fields, **80 B**, `scheme.h:305-317`) and
`SummaSchemeSyntax` (**48 B**, `scheme.h:428-436`) directly inside `SummaSchemeValueUnion`, inflating every tagged
value in the system regardless of type:

- `sizeof(SummaSchemeValue)` = **88 bytes** (even an integer or boolean takes 88 B).
- `sizeof(SummaSchemeBinding)` = **104 bytes** (`name` + `mark` + 88 B inline value).
- `sizeof(struct SummaSchemePair_t)` + `RefCount_t` = **240 bytes** per cons cell (vs. **16 bytes** in Chez Scheme on
  64-bit platforms—a **15x memory density penalty** visible in `macro/nqueens` at `5,718.6 B/call` and `macro/diviter`
  at `4,089.9 B/call`).
- `sizeof(struct SummaSchemeContFrame_t)` + `RefCount_t` = **424 bytes** per CEK continuation frame, embedding three
  32-byte `SummaList_t` structs and two 88-byte `SummaSchemeValue` slots (`scheme.h:3571-3590`).

### 3.4 Heap-Allocated Continuation Frames & Uncached Call Buffers

Every non-tail subexpression (`if`, compound application, `let`) calls `summa_scheme_cont_frame_make`
(`scheme.h:6024-6050`), hitting `malloc` for 424 B, acquiring five refcounted pointers (`env`, `next`, `winds`,
`params`, `handlers`), and doubly-linking the frame into `SUMMA_SCHEME_GC_REGISTRY` (`scheme.h:4400-4415`). Similarly,
the atom fast-path (`scheme.h:21827`) calls `summa_list_init_with_capacity(&call_args, ...)` per builtin application
instead of reusing a stack buffer (`SummaSchemeValue inline_args[8]`).

### 3.5 Repeated Linear Scans Per AST Evaluation

With no bytecode compilation or AST pre-pass, every single expression evaluation repeats four O(N) traversals:

1. **Double environment lookup per call**: `summa_scheme_eval_cek` calls `summa_scheme_resolve_syntax_id`
   (`scheme.h:20427`, `15296-15320`) on the call head—walking the lexical chain and all **341 entries** of the global
   frame (`295` builtins + `43` syntax keywords + `3` ports) to discover it is not syntax—and then immediately calls
   `summa_scheme_eval_atom` (`scheme.h:21807`) to repeat the exact same walk (`lookup/chain-1` `84.4 ms` ->
   `lookup/chain-32` `122.6 ms`, `+45%`; `lookup/globals-8` `120.4 ms` -> `lookup/globals-256` `141.6 ms`).
2. **Floyd cycle check on every call form**: `summa_scheme_proper_list_check` (`scheme.h:21798`, `18095-18125`) runs
   slow/fast cycle detection on every `(fn arg ...)` AST node on every iteration, followed by a second walk checking if
   operands are atoms (`scheme.h:21819-21825`).
3. **Linear builtin & intrinsic dispatch**: `summa_scheme_cek_intrinsic_lookup` (`scheme.h:15329-15336`) scans 28 names
   (`SUMMA_SCHEME_CEK_INTRINSIC_NAMES`, `scheme.h:15230-15259`), then `summa_scheme_procedure_dispatch_global`
   (`scheme.h:13998-14009`) scans the 295-entry `SUMMA_SCHEME_BUILTINS[]` table by pointer equality (`vector-ref` sits
   at index 141, `cons`/`car`/`cdr` at 159–161, `null?`/`pair?` at 207–208).
4. **Body re-scan on every procedure entry**: `summa_scheme_enter_body` (`scheme.h:18575-18590`) calls
   `summa_scheme_form_starts_with_body_head` on every user call to check if the first expression is an internal `define`
   or macro, triggering another `summa_scheme_resolve_syntax_id` walk when the body begins with a compound form.

### 3.6 RefCount Overhead, Cycle-Collector Registration & Global Churn

Every heap container starts with a 16-byte `struct RefCount_t` (`include/summa/ref_count/ref_count.h:38-52`, using a
non-atomic `size_t count` by default unless `SUMMA_REF_COUNT_THREADSAFE` is defined), while every environment frame,
cons cell, and continuation frame additionally embeds a 48-byte `SummaSchemeGCNode` (`scheme.h:94-101`) and registers
in the global doubly-linked `SUMMA_SCHEME_GC_REGISTRY` (`scheme.h:4390-4434`). When live GC nodes hit
`SUMMA_SCHEME_GC_THRESHOLD` (minimum 256, `scheme.h:4394`), `summa_scheme_collect_cycles` (`scheme.h:6182-6235`) runs a
stop-the-world trial-deletion pass across all live nodes—and allocates two temporary worklists (`worklist` and
`condemned`) on each cycle.

### 3.7 Contrast: Why Chez Scheme 10.4.1 Is ~900x Faster (and Where Summa Wins)

- **Chez Scheme 10.4.1** compiles Scheme expressions through its Nanopass compiler directly to AArch64 machine code:
  fixnums live unboxed in 64-bit registers (`fixnum` tag bits), `(car x)` / `(cdr x)` compile to single-instruction
  pointer loads (turning `args/list-walk-32` into a **1,968.5x** gap under `-O3`), closures capture flat lexical
  display vectors, continuations live on a contiguous native stack with lazy heap capture only on `call/cc`, and pairs
  allocate out of a bump-pointer nursery without per-object `malloc`/`free`.
- **Where `summa/scheme` wins**: Chez's compiler and 3.5+ MB boot image incur a ~40 ms CLI startup cost, whereas
  `summa/scheme` compiles in a single zero-dependency C23 header, starts up in **3.6 ms CLI / 15 us in-process**, and
  leaves zero external dependencies or GC state outside a `SummaSchemeEnvironment`.

---

## 4. Prioritized Optimization Roadmap (Single-Header Zero-Dep C23)

Each tier preserves `include/summa/scheme/scheme.h`'s single-header, zero-dependency, C23 design and fast cold startup.

### Tier 1 — Immediate Wins (~2.5x–4x Expected Speedup, Minimal Refactor)

1. **Eliminate builtin `SummaSchemeSymbolList` copies**: Leave `bindings = nullptr` (and `body_counted = true` or a
   `builtin_id` field) on the 295 builtins in `summa_scheme_environment_init_global`. Removes **6 of 14 allocs/call**
   (480 B/call) in `call/tail-loop` immediately with ~5 lines changed.
2. **Inline stack buffer for `call_args` & `SUMMA_CONT_CALL`**: Use a fixed inline `SummaSchemeValue args[8]` buffer
   inside `summa_scheme_eval_cek` and `SummaSchemeContFrame_t` (falling back to heap only for `argc > 8`). Eliminates
   4 more `malloc`/`free` calls per iteration (`call_args` for `=`, `-`, `+`, plus `cf->list0` for `loop` = 704 B/call).
3. **Combined `resolve_head` + O(1) builtin/syntax dispatch**: Store syntax/builtin dispatch IDs directly or merge
   `summa_scheme_resolve_syntax_id` + `summa_scheme_eval_atom` into a single lookup, replacing the 295-entry linear
   scan in `summa_scheme_procedure_dispatch_global` with a direct `builtin_id` table jump (`BUILTINS[proc.builtin_id].fn`).
4. **Tail-recursive evaluator frame reuse & stack-local CEK frames**: Reuse the caller's `env` storage or a small
   bump-arena / free-list for `SummaSchemeContFrame_t` and short-lived `SummaSchemeEnvironment_t` nodes (bypassing
   `malloc`/`free` and `SUMMA_SCHEME_GC_REGISTRY` registration for transient frames unless `call/cc` captures them).

### Tier 2 — Value & Representation Overhaul (~10x–20x Cumulative Speedup)

1. **Compact 16-byte NaN-boxed or tagged `SummaSchemeValue`**: Move `SummaSchemeProcedure` (80 B) and
   `SummaSchemeSyntax` (48 B) out of the value union onto heap/pool structs. Shrinking `SummaSchemeValue` from **88 B to
   16 B** shrinks `SummaSchemeBinding` (`104 B` -> `32 B`), `SummaSchemePair_t` (`240 B` -> `<= 80 B`, or `24 B` under
   tracing GC), and `call_args` cache footprint by **5.5x**.
2. **Direct hash-indexed global table & `O(1)` syntax caching**: Index the global environment by `SummaSchemeSymbolName`
   hash (`name->hash` is already computed at intern time in `scheme.h:264`) so `lookup/globals-256` matches
   `lookup/globals-8` regardless of how many R7RS libraries are loaded.
3. **Immutable AST annotation pass on `read` / first eval**: Pre-validate proper lists once per AST node and annotate
   `define`/`lambda`/`if`/`let` forms so `summa_scheme_proper_list_check` and `summa_scheme_enter_body` do not re-walk
   immutable source pairs on every call.

### Tier 3 — Lexical-Addressed Bytecode VM (~50x–150x Cumulative Speedup)

1. **Single-pass AST -> compact bytecode compiler**: Lower parsed S-expressions once per `lambda`/top-level form into a
   flat array of 32-bit bytecode instructions (`LOAD_LOCAL depth,slot`, `LOAD_GLOBAL idx`, `TAIL_CALL`, `CALL_BUILTIN`,
   `FIXNUM_ADD`, `JZ`). Eliminates all runtime `strcmp`/symbol-pointer scans (`lookup/chain-32` becomes a 1-instruction
   indexed load), runtime AST traversal, and `SummaSchemeFormView` flattening.
2. **Contiguous C value stack + lazy continuation capture**: Execute calls on a contiguous `SummaSchemeValue stack[]`
   with frame pointers; heap-copy stack slices only when `call/cc` is invoked. Pairs with a compact mark-sweep or
   nursery allocator for cons cells (`16–24 B/pair`), collapsing per-call `malloc` count from **14–34 down to 0** on
   arithmetic/closure loops.
3. **Cold-startup tradeoff**: Keep the compiler single-pass in ~1,000–1,500 lines of C with no SSA/nanopass optimizer so
   `summa/scheme` preserves its **~15 us** in-process embed startup and single-header zero-dependency footprint while
   closing the steady-state gap by roughly two orders of magnitude.

---

## 5. Optimization Results: Tier 1 + Hash-Env (#145)

Implementing the Tier 1 + hash-env optimizations directly inside [`include/summa/scheme/scheme.h`](../../include/summa/scheme/scheme.h)
cut steady-state runtime by **~4.0x** across the full 23-benchmark suite while eliminating transient `malloc`/`free`
churn on tight loops (`14.00 -> 0.00` allocs/call in `call/tail-loop` and `macro/tail-sum`, `2,360.8 -> 0.7` B/call):

- **Zero-alloc global builtins & `O(1)` dispatch**: Replaced `summa_symbol_list_make_empty()` on all 295 builtins with
  null parameter lists plus `builtin_id` / `intrinsic_id` direct table jumps.
- **`O(1)` hash-indexed environment frames & fused head lookup**: Added open-addressing hash slots (`uint32_t*`) for
  frames `>= 16` bindings and fused syntax/variable resolution at call heads into one lookup.
- **Stack args, inline bindings & local `ContFrame` / tail-call reuse**: Stack-buffered `call_args[8]` on atom calls,
  inlined `inline_bindings[4]` on small environments, reused unshared tail-call frames in place (`refcount == 1`), and
  recycled transient `SummaSchemeContFrame`s + small call arg buffers (`<= 4`) via a per-evaluator pool.
- **Single-pass short proper-list check**: Combined proper-list validation and atom detection up to 32 nodes before
  falling back to Floyd cycle detection.

### Aggregate Before vs. After

| Metric                            | Baseline (Before) | Tier 1 + Hash-Env (After) | Improvement vs. Baseline |
| :-------------------------------- | ----------------: | ------------------------: | -----------------------: |
| In-process embed cold start       |         0.0150 ms |                 0.0041 ms |                    3.66x |
| Micro suite (13) geomean vs. -O2  |            938.2x |                    239.0x |                    3.93x |
| Micro suite (13) geomean vs. -O3  |           1016.1x |                    258.7x |                    3.93x |
| Macro suite (10) geomean vs. -O2  |            897.1x |                    224.1x |                    4.00x |
| Macro suite (10) geomean vs. -O3  |            945.0x |                    235.1x |                    4.02x |
| All 23 cases geomean vs. -O2      |            920.1x |                    232.4x |                    3.96x |
| All 23 cases geomean vs. -O3      |            984.6x |                    248.2x |                    3.97x |

### Micro-Benchmark Before vs. After (13 cases)

| Case                 | Before (ms) | After (ms) | Speedup | After -O2 | After -O3 | Allocs/call (Before -> After) | Bytes/call |
| :------------------- | ----------: | ---------: | ------: | --------: | --------: | ----------------------------: | ---------: |
| call/tail-loop       |    212.1260 |    53.7081 |   3.95x |    200.8x |    201.3x |                 14.00 -> 0.00 |        0.7 |
| call/nullary         |    301.1999 |    78.9540 |   3.81x |    189.8x |    191.9x |                  9.00 -> 0.50 |      292.4 |
| call/ternary         |    327.3041 |    87.9741 |   3.72x |    209.2x |    207.5x |                 10.00 -> 0.50 |      292.4 |
| args/list-thread-1   |    150.7280 |    38.4779 |   3.92x |    262.2x |    288.5x |                 20.01 -> 0.00 |        1.4 |
| args/list-thread-16  |    151.5741 |    37.9131 |   4.00x |    255.5x |    284.5x |                 20.01 -> 0.00 |        1.5 |
| args/list-thread-128 |    153.1050 |    38.6410 |   3.96x |    262.1x |    289.7x |                 20.01 -> 0.00 |        2.0 |
| args/list-walk-32    |    234.1380 |    43.3371 |   5.40x |    272.0x |    352.7x |                 19.36 -> 0.03 |       18.4 |
| args/list-walk-256   |    225.7900 |    41.3191 |   5.46x |    266.8x |    339.9x |                 19.92 -> 0.01 |        4.5 |
| lookup/chain-1       |     84.4080 |    29.1660 |   2.89x |    272.8x |    272.9x |                 14.01 -> 0.00 |        0.7 |
| lookup/chain-32      |    122.5750 |    52.1741 |   2.35x |    483.1x |    493.7x |                 14.01 -> 0.01 |        2.3 |
| lookup/globals-8     |    120.4240 |    27.0090 |   4.46x |    183.7x |    202.4x |                 14.01 -> 0.00 |        1.5 |
| lookup/globals-256   |    141.5880 |    27.0679 |   5.23x |    183.2x |    201.9x |                 14.02 -> 0.02 |        7.5 |
| symbols/wide-frame   |    289.8080 |   127.5918 |   2.27x |    184.1x |    184.9x |                 21.00 -> 5.00 |     2388.8 |

### Macro-Benchmark Before vs. After (10 cases)

| Case              | Before (ms) | After (ms) | Speedup | After -O2 | After -O3 | Allocs/call (Before -> After) | Bytes/call |
| :---------------- | ----------: | ---------: | ------: | --------: | --------: | ----------------------------: | ---------: |
| macro/tail-sum    |    216.4679 |    53.9820 |   4.01x |    200.6x |    203.7x |                 14.00 -> 0.00 |        0.7 |
| macro/fib         |    397.5360 |   115.5200 |   3.44x |    163.5x |    162.0x |                 14.00 -> 1.00 |      584.7 |
| macro/tak         |    379.0781 |   111.9978 |   3.38x |    227.0x |    228.1x |                 16.25 -> 0.75 |      438.6 |
| macro/ack         |    212.9431 |    67.1759 |   3.17x |    281.1x |    283.0x |                 16.00 -> 0.96 |      669.3 |
| macro/deriv       |     55.7249 |    11.7009 |   4.76x |    231.4x |    233.5x |                 17.41 -> 1.48 |      720.3 |
| macro/diviter     |     23.6580 |     4.3111 |   5.49x |    211.3x |    209.9x |                 26.86 -> 1.03 |      283.3 |
| macro/divrec      |     22.8958 |     5.0640 |   4.52x |    195.3x |    195.5x |                 27.08 -> 2.87 |     1557.0 |
| macro/nqueens     |    163.2509 |    52.9811 |   3.08x |    330.6x |    349.1x |                 34.08 -> 6.30 |     1675.7 |
| macro/sieve       |      8.1499 |     2.1150 |   3.85x |    222.3x |    290.4x |                 16.61 -> 0.07 |       78.7 |
| macro/closure-map |     45.0830 |    12.2049 |   3.69x |    217.2x |    249.1x |                 13.86 -> 1.27 |      704.5 |

All 23 cases remain verified equal in return values against Chez Scheme `10.4.1` (`-O2` and `-O3`), with
`net_allocs == 0` across every run and zero leaks under Darwin `leaks --atExit` and ASan/UBSan.

---

## 6. Optimization Results: Tier 2 Compact Values & Fast Paths (#147)

Implementing Tier 2 compact representations and evaluator fast paths inside [`include/summa/scheme/scheme.h`](../../include/summa/scheme/scheme.h)
cut steady-state runtime by another **~1.52x over Tier 1** (**~6.04x cumulative speedup over Baseline** across all 23
cases), eliminated all per-call allocations in non-tail recursion (`macro/fib` `1.00 -> 0.00`, `macro/tak`
`0.75 -> 0.00`, `call/nullary` `0.50 -> 0.00`, `call/ternary` `0.50 -> 0.00`) and 8-binding frames (`symbols/wide-frame`
`5.00 -> 0.00` allocs/call, `2,388.8 -> 0.3` B/call), and reduced in-process cold startup to **0.0029 ms** (**5.17x**
vs. Baseline):

- **Compact 16-byte `SummaSchemeValue` & 32-byte `SummaSchemeGCNode`**: Moved `SummaSchemeProcedure_t` and
  `SummaSchemeSyntax_t` onto refcounted, cycle-GC-traced structs (`SUMMA_GC_PROC`, `SUMMA_GC_SYNTAX`), removed unused
  runtime `.mark` from `SummaSchemeSymbol` (`SummaSchemeMarkedSymbol` retained for symbol lists), enforced
  `static_assert(sizeof(SummaSchemeValue) == 16)` (down from 96 B) and `static_assert(sizeof(SummaSchemeGCNode) == 32)`
  (down from 48 B), and converted the 295 builtins and 43 syntax keywords into zero-cost immortal static singletons.
- **1-branch inline copy/free & fast lexical lookup**: Ordered immediate value types below
  `SUMMA_SCHEME_FIRST_HEAP_TYPE` for 1-branch `summa_scheme_value_copy_fast` / `summa_scheme_value_free_fast`, added a
  tight `summa_scheme_env_lookup_sym_fast` path for un-marked symbols, and inlined `summa_scheme_gc_collect_if_due()`.
- **Per-evaluator `Environment` pool & expanded inline buffers**: Added a stack-local `env_pool[32]` in
  `summa_scheme_eval_cek` alongside `frame_pool[32]`, `inline_bindings[8]`, and `inline_list0/inline_list1[8]`.
- **Inline hot builtins & direct pair AST paths**: Inlined 18 hot primitives (`+`, `-`, `*`, `=`, `<`, `>`, `<=`,
  `>=`, `car`, `cdr`, `null?`, `pair?`, `not`, `eq?`, `zero?`, `cons`, `vector-ref`, `vector-set!`) with safe C23
  overflow/numeric-tower fallback, fast-pathed `quote`, `if`, and small `let`/`let*` (`<= 8` bindings, 1-expr body)
  directly over pairs, and precomputed `body_is_simple` (epoch-guarded) and `params_unique` on closures.

### Aggregate Baseline -> Tier 1 -> Tier 2

| Metric                           | Baseline  |    Tier 1 |    Tier 2 | vs. Base | vs. Tier 1 |
| :------------------------------- | --------: | --------: | --------: | -------: | ---------: |
| In-process embed cold start      | 0.0150 ms | 0.0041 ms | 0.0029 ms |    5.17x |      1.41x |
| Micro suite (13) geomean vs. -O2 |    938.2x |    239.0x |    157.7x |    5.95x |      1.52x |
| Micro suite (13) geomean vs. -O3 |   1016.1x |    258.7x |    170.1x |    5.97x |      1.52x |
| Macro suite (10) geomean vs. -O2 |    897.1x |    224.1x |    145.8x |    6.15x |      1.54x |
| Macro suite (10) geomean vs. -O3 |    945.0x |    235.1x |    154.9x |    6.10x |      1.52x |
| All 23 cases geomean vs. -O2     |    920.1x |    232.4x |    152.4x |    6.04x |      1.52x |
| All 23 cases geomean vs. -O3     |    984.6x |    248.2x |    163.3x |    6.03x |      1.52x |

CLI cold start (`(+ 1 2)` -> `3`): Summa `3.267 ms` min (`3.351 ms` median) vs. Chez `10.4.1` `36.183 ms` (`-O2`) and
`36.260 ms` (`-O3`).

### Micro-Benchmark Baseline -> Tier 1 -> Tier 2 (13 cases)

| Case                 | Base (ms) |   T1 (ms) |  T2 (ms) | vs. Base | vs. T1 | T2 -O2 | T2 -O3 | Allocs/call (Base -> T1 -> T2) | Bytes/call |
| :------------------- | --------: | --------: | -------: | -------: | -----: | -----: | -----: | -----------------------------: | ---------: |
| call/tail-loop       |  212.1260 |   53.7081 |  34.0550 |    6.23x |  1.58x | 130.9x | 131.0x |         14.00 -> 0.00 ->  0.00 |        0.2 |
| call/nullary         |  301.1999 |   78.9540 |  50.4401 |    5.97x |  1.57x | 121.5x | 121.5x |          9.00 -> 0.50 ->  0.00 |        0.1 |
| call/ternary         |  327.3041 |   87.9741 |  51.2991 |    6.38x |  1.71x | 122.1x | 122.4x |         10.00 -> 0.50 ->  0.00 |        0.1 |
| args/list-thread-1   |  150.7280 |   38.4779 |  25.7828 |    5.85x |  1.49x | 179.4x | 198.6x |         20.01 -> 0.00 ->  0.00 |        0.5 |
| args/list-thread-16  |  151.5741 |   37.9131 |  25.7690 |    5.88x |  1.47x | 179.3x | 199.3x |         20.01 -> 0.00 ->  0.00 |        0.5 |
| args/list-thread-128 |  153.1050 |   38.6410 |  25.9919 |    5.89x |  1.49x | 180.8x | 200.6x |         20.01 -> 0.00 ->  0.00 |        0.6 |
| args/list-walk-32    |  234.1380 |   43.3371 |  30.5409 |    7.67x |  1.42x | 191.5x | 250.3x |         19.36 -> 0.03 ->  0.00 |        0.4 |
| args/list-walk-256   |  225.7900 |   41.3191 |  29.4268 |    7.67x |  1.40x | 191.4x | 239.0x |         19.92 -> 0.01 ->  0.00 |        0.7 |
| lookup/chain-1       |   84.4080 |   29.1660 |  18.8320 |    4.48x |  1.55x | 180.3x | 179.8x |         14.01 -> 0.00 ->  0.00 |        0.2 |
| lookup/chain-32      |  122.5750 |   52.1741 |  42.8400 |    2.86x |  1.22x | 410.5x | 410.7x |         14.01 -> 0.01 ->  0.00 |        0.7 |
| lookup/globals-8     |  120.4240 |   27.0090 |  17.0920 |    7.05x |  1.58x | 119.0x | 131.9x |         14.01 -> 0.00 ->  0.00 |        0.5 |
| lookup/globals-256   |  141.5880 |   27.0679 |  17.1621 |    8.25x |  1.58x | 119.5x | 132.9x |         14.02 -> 0.02 ->  0.02 |        2.8 |
| symbols/wide-frame   |  289.8080 |  127.5918 |  57.7662 |    5.02x |  2.21x |  85.5x |  83.7x |         21.00 -> 5.00 ->  0.00 |        0.3 |

### Macro-Benchmark Baseline -> Tier 1 -> Tier 2 (10 cases)

| Case              | Base (ms) |  T1 (ms) | T2 (ms) | vs. Base | vs. T1 | T2 -O2 | T2 -O3 | Allocs/call (Base -> T1 -> T2) | Bytes/call |
| :---------------- | --------: | -------: | ------: | -------: | -----: | -----: | -----: | -----------------------------: | ---------: |
| macro/tail-sum    |  216.4679 |  53.9820 | 35.0070 |    6.18x |  1.54x | 134.1x | 134.7x |          14.00 -> 0.00 -> 0.00 |        0.2 |
| macro/fib         |  397.5360 | 115.5200 | 68.0361 |    5.84x |  1.70x |  99.0x |  99.2x |          14.00 -> 1.00 -> 0.00 |        0.2 |
| macro/tak         |  379.0781 | 111.9978 | 74.8460 |    5.06x |  1.50x | 152.7x | 152.9x |          16.25 -> 0.75 -> 0.00 |        0.2 |
| macro/ack         |  212.9431 |  67.1759 | 42.3849 |    5.02x |  1.58x | 182.5x | 183.0x |          16.00 -> 0.96 -> 0.83 |      373.6 |
| macro/deriv       |   55.7249 |  11.7009 |  7.3879 |    7.54x |  1.58x | 145.2x | 147.5x |          17.41 -> 1.48 -> 0.42 |       33.4 |
| macro/diviter     |   23.6580 |   4.3111 |  2.9850 |    7.93x |  1.44x | 147.5x | 153.0x |          26.86 -> 1.03 -> 1.01 |       85.9 |
| macro/divrec      |   22.8958 |   5.0640 |  3.1981 |    7.16x |  1.58x | 124.3x | 128.0x |          27.08 -> 2.87 -> 2.40 |      707.0 |
| macro/nqueens     |  163.2509 |  52.9811 | 31.3730 |    5.20x |  1.69x | 201.4x | 211.4x |          34.08 -> 6.30 -> 1.35 |      112.1 |
| macro/sieve       |    8.1499 |   2.1150 |  1.4350 |    5.68x |  1.47x | 156.6x | 215.3x |          16.61 -> 0.07 -> 0.06 |       19.0 |
| macro/closure-map |   45.0830 |  12.2049 |  7.8809 |    5.72x |  1.55x | 139.4x | 161.9x |          13.86 -> 1.27 -> 0.70 |      215.0 |

All 23 cases remain verified equal in return values against Chez Scheme `10.4.1` (`-O2` and `-O3`), with
`net_allocs == 0` across every case, zero leaks under Darwin `leaks --atExit`, and `66/66` tests passing under both
ASan/UBSan and Release configurations.

---

## 7. Tier 3 — Single-Pass Register Bytecode VM, Contiguous Value Stack & Lazy `call/cc` (#149)

Implementing Tier 3 directly inside [`include/summa/scheme/scheme.h`](../../include/summa/scheme/scheme.h) cut
steady-state runtime by another **~6.74x over Tier 2** (**~40.24x cumulative geomean speedup over Baseline**, bringing
overall slowdown vs. Chez `-O2` down from `920.1x` -> `152.4x` -> **`22.6x`**), eliminated heap allocations in deep
non-tail recursion (`macro/ack` `0.83 -> 0.00` allocs/call, `macro/nqueens` `1.35 -> 0.04`, `macro/divrec`
`2.40 -> 1.02`), flattened 32-level lexical lookup (`lookup/chain-32` `42.8400 -> 2.2120 ms`, **19.37x** vs. Tier 2),
and preserved fast cold startup (`0.0072 ms` in-process embed, `3.249 ms` min CLI vs. Chez `35.143 ms`):

- **Single-pass AST -> 32-bit register bytecode compiler**: Lazily lowers Scheme `lambda`s on first call (and top-level
  `let`/`let*`/`letrec`/`letrec*` forms on entry in `summa_scheme_eval_cek`) into immutable refcounted
  `SummaSchemeVmProto` chunks (`uint32_t` instructions `[op:8 | A:8 | B:8 | C:8]` / `sBx` / `sJx`). Pre-scans
  variables in one pass to box only captured-and-mutated or captured `letrec` bindings into cycle-GC-traced
  `SummaSchemeVmBox` cells (`SUMMA_GC_VM_BOX`), emitting unboxed register/upvalue loads (`VM_OP_MOVE`,
  `VM_OP_GET_UPVAL`) for read-only locals and direct self-calls (`VM_OP_CALL_SELF`, `VM_OP_TAIL_SELF`) for unmutated
  recursive procedures and named `let` loops.
- **Fused compare-and-jump & specialized fast-op instructions**: Dispatches purely in ISO C23 (`for (;;) { switch (op)`)
  with checked `int64_t` arithmetic, 1-word short forward compare-branches (`VM_OP_JEQ_RI`..`VM_OP_JNOT_GE_RR` with
  automatic 16-bit fallback for long branches), `VM_OP_CADR`/`VM_OP_CDDR`, `VM_OP_LIST`, and inline epoch-guarded
  global caches (`env_id` + `SUMMA_SCHEME_ENV_STRUCT_EPOCH`). Any numeric-tower overflow, float/rational/complex value,
  or mid-flight `set!` on builtins/self (`SUMMA_SCHEME_FAST_OP_EPOCH`, `SUMMA_SCHEME_PROC_REBIND_EPOCH`) seamlessly
  deoptimizes to the exact full builtin or CEK dispatch without recompiling child closures.
- **Contiguous `SummaSchemeValue` register stack & lazy `SUMMA_CONT_VM_FRAME` reification**: Runs normal and tail
  calls inside stack-local `inline_stack[512]` and `inline_frames[64]` buffers (dynamically grown when deeper),
  materializing right-sized closure environments only at `VM_OP_MAKE_CLOSURE` and reifying live VM frames into
  `SUMMA_CONT_VM_FRAME` continuations lazily only when handing off to `call/cc`, `dynamic-wind`, `parameterize`,
  exception handlers, or CEK macros.

### Aggregate Baseline -> Tier 1 -> Tier 2 -> Tier 3

| Metric                           |  Baseline |    Tier 1 |    Tier 2 |    Tier 3 | vs. Base | vs. T2 |
| :------------------------------- | --------: | --------: | --------: | --------: | -------: | -----: |
| In-process embed cold start      | 0.0150 ms | 0.0041 ms | 0.0029 ms | 0.0072 ms |    2.08x |  0.40x |
| Micro suite (13) geomean vs. -O2 |    938.2x |    239.0x |    157.7x |     21.7x |   43.24x |  7.27x |
| Micro suite (13) geomean vs. -O3 |   1016.1x |    258.7x |    170.1x |     23.5x |   43.24x |  7.24x |
| Macro suite (10) geomean vs. -O2 |    897.1x |    224.1x |    145.8x |     23.8x |   37.69x |  6.13x |
| Macro suite (10) geomean vs. -O3 |    945.0x |    235.1x |    154.9x |     24.9x |   37.95x |  6.22x |
| All 23 cases geomean vs. -O2     |    920.1x |    232.4x |    152.4x |     22.6x |   40.71x |  6.74x |
| All 23 cases geomean vs. -O3     |    984.6x |    248.2x |    163.3x |     24.1x |   40.85x |  6.78x |

CLI cold start (`(+ 1 2)` -> `3`): Summa `3.249 ms` min (`3.400 ms` median) vs. Chez `10.4.1` `35.143 ms` (`-O2`) and
`35.061 ms` (`-O3`).

### Micro-Benchmark Baseline -> Tier 1 -> Tier 2 -> Tier 3 (13 cases)

| Case                 | Base (ms) |  T1 (ms) | T2 (ms) | T3 (ms) | vs. Base | vs. T2 | T3 -O2 | T3 -O3 | Allocs/call (Base -> T1 -> T2 -> T3) | Bytes/call |
| :------------------- | --------: | -------: | ------: | ------: | -------: | -----: | -----: | -----: | -----------------------------------: | ---------: |
| call/tail-loop       |  212.1260 |  53.7081 | 34.0550 |  6.6488 |   31.90x |  5.12x |  25.5x |  25.6x |        14.00 -> 0.00 -> 0.00 -> 0.00 |        0.2 |
| call/nullary         |  301.1999 |  78.9540 | 50.4401 |  9.2041 |   32.72x |  5.48x |  22.2x |  22.2x |         9.00 -> 0.50 -> 0.00 -> 0.00 |        0.1 |
| call/ternary         |  327.3041 |  87.9741 | 51.2991 | 10.2830 |   31.83x |  4.99x |  24.4x |  24.3x |        10.00 -> 0.50 -> 0.00 -> 0.00 |        0.1 |
| args/list-thread-1   |  150.7280 |  38.4779 | 25.7828 |  3.2890 |   45.83x |  7.84x |  22.9x |  25.3x |        20.01 -> 0.00 -> 0.00 -> 0.00 |        0.5 |
| args/list-thread-16  |  151.5741 |  37.9131 | 25.7690 |  3.2871 |   46.11x |  7.84x |  22.9x |  25.4x |        20.01 -> 0.00 -> 0.00 -> 0.00 |        0.5 |
| args/list-thread-128 |  153.1050 |  38.6410 | 25.9919 |  3.2952 |   46.46x |  7.89x |  22.9x |  25.5x |        20.01 -> 0.00 -> 0.00 -> 0.00 |        0.7 |
| args/list-walk-32    |  234.1380 |  43.3371 | 30.5409 |  4.8940 |   47.84x |  6.24x |  30.7x |  40.2x |        19.36 -> 0.03 -> 0.00 -> 0.00 |        0.4 |
| args/list-walk-256   |  225.7900 |  41.3191 | 29.4268 |  4.6539 |   48.52x |  6.32x |  30.0x |  38.6x |        19.92 -> 0.01 -> 0.00 -> 0.00 |        0.8 |
| lookup/chain-1       |   84.4080 |  29.1660 | 18.8320 |  2.1422 |   39.40x |  8.79x |  20.5x |  20.4x |        14.01 -> 0.00 -> 0.00 -> 0.00 |        0.3 |
| lookup/chain-32      |  122.5750 |  52.1741 | 42.8400 |  2.2120 |   55.41x | 19.37x |  21.2x |  21.2x |        14.01 -> 0.01 -> 0.00 -> 0.01 |        0.6 |
| lookup/globals-8     |  120.4240 |  27.0090 | 17.0920 |  2.2330 |   53.93x |  7.65x |  15.6x |  17.2x |        14.01 -> 0.00 -> 0.00 -> 0.00 |        0.5 |
| lookup/globals-256   |  141.5880 |  27.0679 | 17.1621 |  2.2349 |   63.35x |  7.68x |  15.6x |  17.3x |        14.02 -> 0.02 -> 0.02 -> 0.02 |        2.9 |
| symbols/wide-frame   |  289.8080 | 127.5918 | 57.7662 | 10.0172 |   28.93x |  5.77x |  14.9x |  14.5x |        21.00 -> 5.00 -> 0.00 -> 0.00 |        0.3 |

### Macro-Benchmark Baseline -> Tier 1 -> Tier 2 -> Tier 3 (10 cases)

| Case              | Base (ms) |  T1 (ms) | T2 (ms) | T3 (ms) | vs. Base | vs. T2 | T3 -O2 | T3 -O3 | Allocs/call (Base -> T1 -> T2 -> T3) | Bytes/call |
| :---------------- | --------: | -------: | ------: | ------: | -------: | -----: | -----: | -----: | -----------------------------------: | ---------: |
| macro/tail-sum    |  216.4679 |  53.9820 | 35.0070 |  3.7920 |   57.09x |  9.23x |  14.6x |  14.6x |        14.00 -> 0.00 -> 0.00 -> 0.00 |        0.2 |
| macro/fib         |  397.5360 | 115.5200 | 68.0361 | 14.0350 |   28.32x |  4.85x |  20.4x |  19.9x |        14.00 -> 1.00 -> 0.00 -> 0.00 |        0.1 |
| macro/tak         |  379.0781 | 111.9978 | 74.8460 | 11.1051 |   34.14x |  6.74x |  22.7x |  22.6x |        16.25 -> 0.75 -> 0.00 -> 0.00 |        0.2 |
| macro/ack         |  212.9431 |  67.1759 | 42.3849 |  4.7560 |   44.77x |  8.91x |  20.5x |  20.3x |        16.00 -> 0.96 -> 0.83 -> 0.00 |        1.2 |
| macro/deriv       |   55.7249 |  11.7009 |  7.3879 |  1.6849 |   33.07x |  4.38x |  33.4x |  33.6x |        17.41 -> 1.48 -> 0.42 -> 0.37 |       38.2 |
| macro/diviter     |   23.6580 |   4.3111 |  2.9850 |  0.5751 |   41.14x |  5.19x |  28.4x |  28.7x |        26.86 -> 1.03 -> 1.01 -> 1.02 |       87.0 |
| macro/divrec      |   22.8958 |   5.0640 |  3.1981 |  0.6120 |   37.41x |  5.23x |  23.8x |  23.9x |        27.08 -> 2.87 -> 2.40 -> 1.02 |       89.4 |
| macro/nqueens     |  163.2509 |  52.9811 | 31.3730 |  4.0288 |   40.52x |  7.79x |  25.5x |  26.3x |        34.08 -> 6.30 -> 1.35 -> 0.04 |        4.0 |
| macro/sieve       |    8.1499 |   2.1150 |  1.4350 |  0.2041 |   39.93x |  7.03x |  21.7x |  29.7x |        16.61 -> 0.07 -> 0.06 -> 0.07 |       21.2 |
| macro/closure-map |   45.0830 |  12.2049 |  7.8809 |  1.8609 |   24.23x |  4.23x |  32.9x |  38.3x |        13.86 -> 1.27 -> 0.70 -> 0.27 |       25.9 |

All 23 cases remain verified equal in return values against Chez Scheme `10.4.1` (`-O2` and `-O3`), with
`net_allocs == 0` across every case, zero leaks under Darwin `leaks --atExit`, zero warnings under Apple Clang 21 and
Homebrew GCC 13 (`-std=c2x -O2 -D_FORTIFY_SOURCE=1 -Wall -Wextra -Wpedantic -Werror`), and `67/67` tests passing under
both `--config=asan` and `--config=release`.

---

## 8. Tier 4A — VM Micro-Architecture Optimizations (#151)

Implementing Tier 4A directly inside [`include/summa/scheme/scheme.h`](../../include/summa/scheme/scheme.h) cut
steady-state runtime by another **~3.14x over Tier 3** (**~127.8x cumulative geomean speedup over Baseline**, bringing
overall slowdown vs. Chez `-O2` down from `920.1x` -> `152.4x` -> `22.6x` -> **`7.2x`**, with the 13-case micro suite at
**`4.9x`** vs. Chez `-O2`), restored in-process cold startup to **0.0029 ms** (**5.17x** faster than Baseline), and
kept `net_allocs == 0` and exact return-value parity across all 23 cases:

- **Non-owning VM call frames & lazy reification**: `SummaSchemeVmFrame` borrows `proc`, `proto`, and `base_env` from
  caller frames and the global environment (`owns_proc` / `owns_proto` flags), retaining only lazily inside
  `summa_scheme_vm_reify_frames` (or via `summa_scheme_vm_pin_borrowed_frames` before global `set!` / native C calls)
  and deferring mid-flight `vm_proto` invalidation until VM exit. Eliminates all per-call refcount traffic on
  `VM_OP_CALL_SELF`, `VM_OP_CALL_KNOWN`, `VM_OP_TAIL_CALL_KNOWN`, and `VM_OP_RET`.
- **Direct fixed-arity self-tail lowering + operand register reuse**: Lowers fixed-arity self-tail calls into in-place
  parameter updates (skipping identity-passed arguments, moving overlapping temps with `VM_OP_MOVE_TAKE`, and jumping
  via `VM_OP_JMP` for immutable `letrec`/named-`let` loops or 1-instruction `VM_OP_JMP_SELF` for global loops), paired
  with `vm_compile_operand` to operate directly on unboxed local registers without redundant `VM_OP_MOVE` instructions.
- **Epoch-guarded call-site inline caches & tiny 1-expression leaf inlining**: Added `VM_OP_CALL_KNOWN` /
  `VM_OP_TAIL_CALL_KNOWN` backed by per-call-site `SummaSchemeVmCallSite` entries guarded by a unified
  `SUMMA_SCHEME_IC_EPOCH`, plus hygienic 1-expression pure-leaf inlining guarded by `VM_OP_JMP_NOT_EPOCH` with
  out-of-line cold `CALL_KNOWN` stubs for mid-flight `set!` rebinding.
- **Feature-guarded computed-goto threaded dispatch**: Dispatches via `__extension__` label-address table on GCC/Clang
  with a pure ISO C23 `for (;;) { switch (op) }` fallback (`-DSUMMA_SCHEME_VM_NO_COMPUTED_GOTO` or non-GNU compilers).
- **Non-escaping closure environment elision**: Skips `SummaSchemeEnvironment` materialization on non-escaping /
  internal `VM_OP_MAKE_CLOSURE` sites (named `let`, non-escaping internal `define` / `letrec`, and non-tail `lambda`s)
  while preserving right-sized closure environment materialization on tail-escaping closures (`scheme.environment.test.c`).

### Aggregate Baseline -> Tier 1 -> Tier 2 -> Tier 3 -> Tier 4A

| Metric                           |  Baseline |    Tier 1 |    Tier 2 |    Tier 3 |   Tier 4A | vs. Base | vs. T3 |
| :------------------------------- | --------: | --------: | --------: | --------: | --------: | -------: | -----: |
| In-process embed cold start      | 0.0150 ms | 0.0041 ms | 0.0029 ms | 0.0072 ms | 0.0029 ms |    5.17x |  2.48x |
| Micro suite (13) geomean vs. -O2 |    938.2x |    239.0x |    157.7x |     21.7x |      4.9x |  191.47x |  4.43x |
| Micro suite (13) geomean vs. -O3 |   1016.1x |    258.7x |    170.1x |     23.5x |      5.4x |  188.17x |  4.35x |
| Macro suite (10) geomean vs. -O2 |    897.1x |    224.1x |    145.8x |     23.8x |     11.8x |   76.03x |  2.02x |
| Macro suite (10) geomean vs. -O3 |    945.0x |    235.1x |    154.9x |     24.9x |     12.4x |   76.21x |  2.01x |
| All 23 cases geomean vs. -O2     |    920.1x |    232.4x |    152.4x |     22.6x |      7.2x |  127.79x |  3.14x |
| All 23 cases geomean vs. -O3     |    984.6x |    248.2x |    163.3x |     24.1x |      7.7x |  127.87x |  3.13x |

### Micro-Benchmark Tier 3 -> Tier 4A (13 cases)

| Case                 | Base (ms) | T3 (ms) | T4A (ms) | vs. Base | vs. T3 | T4A -O2 | T4A -O3 | Allocs/call | Bytes/call |
| :------------------- | --------: | ------: | -------: | -------: | -----: | ------: | ------: | ----------: | ---------: |
| call/tail-loop       |  212.1260 |  6.6488 |   1.1930 |  177.81x |  5.57x |    3.9x |    4.1x |        0.00 |        0.2 |
| call/nullary         |  301.1999 |  9.2041 |   1.2319 |  244.50x |  7.47x |    2.7x |    2.8x |        0.00 |        0.1 |
| call/ternary         |  327.3041 | 10.2830 |   1.9181 |  170.64x |  5.36x |    4.3x |    4.4x |        0.00 |        0.1 |
| args/list-thread-1   |  150.7280 |  3.2890 |   0.6149 |  245.13x |  5.35x |    4.0x |    4.4x |        0.00 |        0.5 |
| args/list-thread-16  |  151.5741 |  3.2871 |   0.6089 |  248.93x |  5.40x |    3.8x |    4.4x |        0.00 |        0.5 |
| args/list-thread-128 |  153.1050 |  3.2952 |   0.6130 |  249.76x |  5.38x |    4.0x |    4.5x |        0.00 |        0.7 |
| args/list-walk-32    |  234.1380 |  4.8940 |   2.1331 |  109.76x |  2.29x |   13.0x |   16.8x |        0.00 |        0.4 |
| args/list-walk-256   |  225.7900 |  4.6539 |   1.5230 |  148.25x |  3.06x |    9.5x |   11.9x |        0.00 |        0.8 |
| lookup/chain-1       |   84.4080 |  2.1422 |   0.6101 |  138.35x |  3.51x |    5.5x |    5.5x |        0.00 |        0.3 |
| lookup/chain-32      |  122.5750 |  2.2120 |   0.6170 |  198.66x |  3.59x |    5.5x |    5.5x |        0.01 |        0.6 |
| lookup/globals-8     |  120.4240 |  2.2330 |   0.7291 |  165.17x |  3.06x |    4.7x |    5.3x |        0.00 |        0.5 |
| lookup/globals-256   |  141.5880 |  2.2349 |   0.7181 |  197.17x |  3.11x |    4.7x |    5.2x |        0.02 |        2.9 |
| symbols/wide-frame   |  289.8080 | 10.0172 |   2.9850 |   97.09x |  3.36x |    4.2x |    4.3x |        0.00 |        0.3 |

### Macro-Benchmark Tier 3 -> Tier 4A (10 cases)

| Case              | Base (ms) | T3 (ms) | T4A (ms) | vs. Base | vs. T3 | T4A -O2 | T4A -O3 | Allocs/call | Bytes/call |
| :---------------- | --------: | ------: | -------: | -------: | -----: | ------: | ------: | ----------: | ---------: |
| macro/tail-sum    |  216.4679 |  3.7920 |   1.1902 |  181.88x |  3.19x |    4.3x |    4.2x |        0.00 |        0.2 |
| macro/fib         |  397.5360 | 14.0350 |   8.4651 |   46.96x |  1.66x |   11.6x |   11.1x |        0.00 |        0.1 |
| macro/tak         |  379.0781 | 11.1051 |   6.7430 |   56.22x |  1.65x |   12.8x |   13.1x |        0.00 |        0.2 |
| macro/ack         |  212.9431 |  4.7560 |   2.2540 |   94.47x |  2.11x |    9.1x |    9.1x |        0.00 |        1.2 |
| macro/deriv       |   55.7249 |  1.6849 |   1.0171 |   54.79x |  1.66x |   19.1x |   19.3x |        0.35 |       31.0 |
| macro/diviter     |   23.6580 |  0.5751 |   0.3350 |   70.62x |  1.72x |   15.3x |   15.9x |        1.02 |       87.1 |
| macro/divrec      |   22.8958 |  0.6120 |   0.4039 |   56.69x |  1.52x |   15.1x |   15.1x |        1.02 |       87.9 |
| macro/nqueens     |  163.2509 |  4.0288 |   2.5258 |   64.63x |  1.60x |   15.4x |   15.8x |        0.04 |        3.7 |
| macro/sieve       |    8.1499 |  0.2041 |   0.0739 |  110.28x |  2.76x |    7.6x |   10.3x |        0.07 |       21.4 |
| macro/closure-map |   45.0830 |  1.8609 |   1.0359 |   43.52x |  1.80x |   17.5x |   20.7x |        0.27 |       25.4 |

---

## 9. Tier 4B — 8-Byte NaN-Boxed VM Values & Bump-Pointer Slab Allocator (#152)

Implementing Tier 4B directly inside [`include/summa/scheme/scheme.h`](../../include/summa/scheme/scheme.h) cut the
allocation-heavy macro benchmark geomean from `11.8x` to **`9.3x`** vs. Chez `-O2` (bringing overall geomean across all
23 cases from `7.2x` -> **`6.6x`** vs. `-O2`, **`7.0x`** vs. `-O3`, **~139.4x** cumulative geomean speedup over
Baseline), while preserving `100%` C API compatibility (`SummaSchemeValue` remains 16 B) and `net_allocs == 0`:

- **8-byte NaN-boxed `SummaVmVal` (`uint64_t`) inside the VM**: VM registers (`vm->stack`), constants, upvalues, and hot
  opcodes operate directly on 8-byte `SummaVmVal` values with biased IEEE-754 double encoding, zero-tag 48-bit signed
  fixnums (`-(1<<47) .. (1<<47)-1`), unboxed booleans/chars/symbols/singletons, and tagged heap pointers, converting at
  C native boundaries via `summa_vm_box_*` and `summa_vm_unbox_*`.
- **Thread-local bump-pointer slab/freelist pools**: `SummaSchemePair_t` (`512`-slot slabs), `SummaSchemeProcedure_t`
  (`64`-slot slabs), and `SummaSchemeVmBox_t` (`128`-slot slabs) allocate in O(1) via `SUMMA_SCHEME_DEFINE_SLAB_POOL`,
  retaining up to 2 warm empty slabs to prevent thrashing and reclaiming excess empty slabs on collection.
- **Lazy cyclic GC registration**: `summa_scheme_pair_make_raw_fast` allocates pairs outside `SUMMA_SCHEME_GC_REGISTRY`
  and promotes only mutated pairs (`set-car!`, `set-cdr!`, `list-set!`, reader cyclic patch-up) via
  `summa_scheme_pair_ensure_gc_registered`, slashing `allocs/call` on pair-heavy workloads (`diviter`: `1.02` -> `0.02`,
  `divrec`: `1.02` -> `0.01`, `deriv`: `0.35` -> `0.01`, `closure-map`: `0.27` -> `0.01`).

### Aggregate Baseline -> Tier 1 -> Tier 2 -> Tier 3 -> Tier 4A -> Tier 4B

| Metric                           |  Baseline |    Tier 1 |    Tier 2 |    Tier 3 |   Tier 4A |   Tier 4B | vs. Base | vs. T4A |
| :------------------------------- | --------: | --------: | --------: | --------: | --------: | --------: | -------: | ------: |
| In-process embed cold start      | 0.0150 ms | 0.0041 ms | 0.0029 ms | 0.0072 ms | 0.0029 ms | 0.0069 ms |    2.17x |   0.42x |
| Micro suite (13) geomean vs. -O2 |    938.2x |    239.0x |    157.7x |     21.7x |      4.9x |      5.0x |  187.64x |   0.98x |
| Micro suite (13) geomean vs. -O3 |   1016.1x |    258.7x |    170.1x |     23.5x |      5.4x |      5.4x |  188.17x |   1.00x |
| Macro suite (10) geomean vs. -O2 |    897.1x |    224.1x |    145.8x |     23.8x |     11.8x |      9.3x |   96.46x |   1.27x |
| Macro suite (10) geomean vs. -O3 |    945.0x |    235.1x |    154.9x |     24.9x |     12.4x |      9.8x |   96.43x |   1.27x |
| All 23 cases geomean vs. -O2     |    920.1x |    232.4x |    152.4x |     22.6x |      7.2x |      6.6x |  139.41x |   1.09x |
| All 23 cases geomean vs. -O3     |    984.6x |    248.2x |    163.3x |     24.1x |      7.7x |      7.0x |  140.66x |   1.10x |

### Micro-Benchmark Tier 4A -> Tier 4B (13 cases)

| Case                 | Base (ms) | T4A (ms) | T4B (ms) | vs. Base | vs. T4A | T4B -O2 | T4B -O3 | Allocs/call | Bytes/call |
| :------------------- | --------: | -------: | -------: | -------: | ------: | ------: | ------: | ----------: | ---------: |
| call/tail-loop       |  212.1260 |   1.1930 |   2.1949 |   96.64x |   0.54x |    8.2x |    8.1x |        0.00 |        0.5 |
| call/nullary         |  301.1999 |   1.2319 |   1.3890 |  216.85x |   0.89x |    3.3x |    3.3x |        0.00 |        0.2 |
| call/ternary         |  327.3041 |   1.9181 |   3.3052 |   99.03x |   0.58x |    7.7x |    7.7x |        0.00 |        0.2 |
| args/list-thread-1   |  150.7280 |   0.6149 |   0.6368 |  236.70x |   0.97x |    4.3x |    4.8x |        0.00 |        1.0 |
| args/list-thread-16  |  151.5741 |   0.6089 |   0.6011 |  252.16x |   1.01x |    4.0x |    4.6x |        0.00 |        1.0 |
| args/list-thread-128 |  153.1050 |   0.6130 |   0.6001 |  255.13x |   1.02x |    4.1x |    4.6x |        0.00 |        1.1 |
| args/list-walk-32    |  234.1380 |   2.1331 |   1.6470 |  142.16x |   1.30x |   10.3x |   13.4x |        0.00 |        0.8 |
| args/list-walk-256   |  225.7900 |   1.5230 |   1.1170 |  202.14x |   1.36x |    7.1x |    9.0x |        0.00 |        1.0 |
| lookup/chain-1       |   84.4080 |   0.6101 |   0.4590 |  183.90x |   1.33x |    4.4x |    4.4x |        0.00 |        0.8 |
| lookup/chain-32      |  122.5750 |   0.6170 |   0.4470 |  274.22x |   1.38x |    4.2x |    4.2x |        0.00 |        0.9 |
| lookup/globals-8     |  120.4240 |   0.7291 |   0.6452 |  186.65x |   1.13x |    4.4x |    4.9x |        0.00 |        1.0 |
| lookup/globals-256   |  141.5880 |   0.7181 |   0.6471 |  218.80x |   1.11x |    4.4x |    4.8x |        0.01 |        2.8 |
| symbols/wide-frame   |  289.8080 |   2.9850 |   2.3592 |  122.84x |   1.27x |    3.4x |    3.4x |        0.00 |        0.5 |

### Macro-Benchmark Tier 4A -> Tier 4B (10 cases)

| Case              | Base (ms) | T4A (ms) | T4B (ms) | vs. Base | vs. T4A | T4B -O2 | T4B -O3 | Allocs/call | Bytes/call |
| :---------------- | --------: | -------: | -------: | -------: | ------: | ------: | ------: | ----------: | ---------: |
| macro/tail-sum    |  216.4679 |   1.1902 |   1.0312 |  209.92x |   1.15x |    3.9x |    3.9x |        0.00 |        0.5 |
| macro/fib         |  397.5360 |   8.4651 |   8.5149 |   46.69x |   0.99x |   12.0x |   12.0x |        0.00 |        0.2 |
| macro/tak         |  379.0781 |   6.7430 |   6.1901 |   61.24x |   1.09x |   12.5x |   12.4x |        0.00 |        0.3 |
| macro/ack         |  212.9431 |   2.2540 |   1.8771 |  113.44x |   1.20x |    7.8x |    7.9x |        0.00 |        1.1 |
| macro/deriv       |   55.7249 |   1.0171 |   0.7801 |   71.43x |   1.30x |   15.2x |   15.6x |        0.01 |        4.2 |
| macro/diviter     |   23.6580 |   0.3350 |   0.1490 |  158.78x |   2.25x |    7.3x |    7.4x |        0.02 |       12.7 |
| macro/divrec      |   22.8958 |   0.4039 |   0.2291 |   99.94x |   1.76x |    8.8x |    8.8x |        0.01 |       12.8 |
| macro/nqueens     |  163.2509 |   2.5258 |   2.1279 |   76.72x |   1.19x |   13.2x |   13.9x |        0.00 |        1.8 |
| macro/sieve       |    8.1499 |   0.0739 |   0.0632 |  128.95x |   1.17x |    6.7x |    9.1x |        0.04 |       30.0 |
| macro/closure-map |   45.0830 |   1.0359 |   0.7110 |   63.41x |   1.46x |   12.4x |   14.5x |        0.01 |        4.8 |

---

## 10. Tier 5 — Optional Single-Pass Baseline Native JIT (#153)

Implementing Tier 5 directly inside [`include/summa/scheme/scheme.h`](../../include/summa/scheme/scheme.h) with zero
external dependencies cuts the overall 23-case geometric mean slowdown against Chez Scheme `10.4.1` in half from
`6.6x` -> **`3.3x`** vs. `-O2` (**`3.6x`** vs. `-O3`, **~278.8x** cumulative geomean speedup over Baseline, **`2.4x`**
on the 13-case micro suite, **`5.0x`** on the 10-case macro suite), while preserving `0.0069 ms` in-process cold start,
exact return-value parity, and `net_allocs == 0` on all 23 cases:

- **Opt-in feature flag with portable ISO C23 bytecode default**: Controlled via `summa_scheme_jit_set_enabled(bool)`,
  `SUMMA_SCHEME_JIT=1`, or `-DSUMMA_SCHEME_JIT_DEFAULT=1` (and cleanly disabled via `-DSUMMA_SCHEME_NO_JIT` or
  `-DSUMMA_SCHEME_COPY_PAYLOADS`). Per-proto executable pages attach to `SummaSchemeVmProto` and automatically `munmap`
  inside `summa_scheme_vm_proto_release`.
- **Single-pass ARM64 (`AArch64`) and x86-64 (`System V AMD64`) baseline template JIT**: Compiles each
  `SummaSchemeVmProto` lazily after crossing a 2-hit call/back-edge threshold (keeping one-shot cold startup untouched),
  using `MAP_JIT` + `pthread_jit_write_protect_np` + `sys_icache_invalidate` on macOS ARM64 and strict W^X
  (`mmap(RW)` -> `mprotect(RX)`) on Linux.
- **Pinned VM registers, inline NaN-boxed fast paths, and hardware RSB calls**: Pins `ctx`, `vm`, `fr`, `base`,
  `consts`, and `SUMMA_VM_HEAP_MIN` in callee-saved registers, lowers moves, 48-bit fixnum arithmetic/comparisons,
  fused compare-and-branches, inline `car`/`cdr`/`cadr`/`cddr`/`vector-ref`/`vector-set!`/global IC/upvalues/boxes, and
  native-to-native `CALL_SELF`/`TAIL_SELF`/`CALL_KNOWN`/`TAIL_CALL_KNOWN`/`CALL`/`RET` with exact per-PC deoptimization
  on overflow, non-fixnums, `set!` epoch invalidation, rest args, `call/cc`, and exceptions.

Reproduce locally:

```sh
bazel build --config=release //benchmarks:scheme
python3 benchmarks/scheme/compare_chez.py --jit
```

### Aggregate Baseline -> Tier 1 -> Tier 2 -> Tier 3 -> Tier 4A -> Tier 4B -> Tier 5

| Metric                           |  Baseline |    Tier 1 |    Tier 2 |    Tier 3 |   Tier 4A |   Tier 4B |    Tier 5 | vs. Base | vs. T4B |
| :------------------------------- | --------: | --------: | --------: | --------: | --------: | --------: | --------: | -------: | ------: |
| In-process embed cold start      | 0.0150 ms | 0.0041 ms | 0.0029 ms | 0.0072 ms | 0.0029 ms | 0.0069 ms | 0.0069 ms |    2.17x |   1.00x |
| Micro suite (13) geomean vs. -O2 |    938.2x |    239.0x |    157.7x |     21.7x |      4.9x |      5.0x |      2.4x |  390.92x |   2.08x |
| Micro suite (13) geomean vs. -O3 |   1016.1x |    258.7x |    170.1x |     23.5x |      5.4x |      5.4x |      2.6x |  390.81x |   2.08x |
| Macro suite (10) geomean vs. -O2 |    897.1x |    224.1x |    145.8x |     23.8x |     11.8x |      9.3x |      5.0x |  179.42x |   1.86x |
| Macro suite (10) geomean vs. -O3 |    945.0x |    235.1x |    154.9x |     24.9x |     12.4x |      9.8x |      5.3x |  178.30x |   1.85x |
| All 23 cases geomean vs. -O2     |    920.1x |    232.4x |    152.4x |     22.6x |      7.2x |      6.6x |      3.3x |  278.82x |   2.00x |
| All 23 cases geomean vs. -O3     |    984.6x |    248.2x |    163.3x |     24.1x |      7.7x |      7.0x |      3.6x |  273.50x |   1.94x |

### Micro-Benchmark Tier 4B -> Tier 5 (13 cases)

| Case                 | Base (ms) | T4B (ms) | T5 (ms) | vs. Base | vs. T4B | T5 -O2 | T5 -O3 | Allocs/call | Bytes/call |
| :------------------- | --------: | -------: | ------: | -------: | ------: | -----: | -----: | ----------: | ---------: |
| call/tail-loop       |  212.1260 |   2.1949 |  0.7100 |  298.77x |   3.09x |   2.6x |   2.6x |        0.00 |        0.5 |
| call/nullary         |  301.1999 |   1.3890 |  0.5791 |  520.12x |   2.40x |   1.4x |   1.4x |        0.00 |        0.3 |
| call/ternary         |  327.3041 |   3.3052 |  0.9491 |  344.86x |   3.48x |   2.2x |   2.2x |        0.00 |        0.3 |
| args/list-thread-1   |  150.7280 |   0.6368 |  0.3538 |  426.03x |   1.80x |   2.4x |   2.6x |        0.00 |        1.0 |
| args/list-thread-16  |  151.5741 |   0.6011 |  0.3541 |  428.05x |   1.70x |   2.4x |   2.6x |        0.00 |        1.0 |
| args/list-thread-128 |  153.1050 |   0.6001 |  0.3071 |  498.55x |   1.95x |   2.1x |   2.3x |        0.00 |        1.1 |
| args/list-walk-32    |  234.1380 |   1.6470 |  1.0800 |  216.79x |   1.52x |   6.8x |   8.8x |        0.00 |        0.8 |
| args/list-walk-256   |  225.7900 |   1.1170 |  0.8500 |  265.64x |   1.31x |   5.4x |   6.8x |        0.00 |        1.1 |
| lookup/chain-1       |   84.4080 |   0.4590 |  0.2158 |  391.14x |   2.13x |   2.0x |   2.0x |        0.00 |        0.8 |
| lookup/chain-32      |  122.5750 |   0.4470 |  0.2289 |  535.50x |   1.95x |   2.1x |   2.1x |        0.00 |        1.0 |
| lookup/globals-8     |  120.4240 |   0.6452 |  0.3531 |  341.05x |   1.83x |   2.4x |   2.6x |        0.00 |        1.1 |
| lookup/globals-256   |  141.5880 |   0.6471 |  0.3250 |  435.66x |   1.99x |   2.2x |   2.4x |        0.01 |        2.8 |
| symbols/wide-frame   |  289.8080 |   2.3592 |  1.0052 |  288.31x |   2.35x |   1.4x |   1.4x |        0.00 |        0.5 |

### Macro-Benchmark Tier 4B -> Tier 5 (10 cases)

| Case              | Base (ms) | T4B (ms) | T5 (ms) | vs. Base | vs. T4B | T5 -O2 | T5 -O3 | Allocs/call | Bytes/call |
| :---------------- | --------: | -------: | ------: | -------: | ------: | -----: | -----: | ----------: | ---------: |
| macro/tail-sum    |  216.4679 |   1.0312 |  0.3970 |  545.26x |   2.60x |   1.5x |   1.5x |        0.00 |        0.5 |
| macro/fib         |  397.5360 |   8.5149 |  2.1110 |  188.32x |   4.03x |   3.0x |   3.0x |        0.00 |        0.3 |
| macro/tak         |  379.0781 |   6.1901 |  1.9891 |  190.58x |   3.11x |   4.0x |   4.0x |        0.00 |        0.4 |
| macro/ack         |  212.9431 |   1.8771 |  1.0500 |  202.80x |   1.79x |   4.4x |   4.4x |        0.00 |        1.1 |
| macro/deriv       |   55.7249 |   0.7801 |  0.4570 |  121.94x |   1.71x |   8.9x |   9.0x |        0.01 |        6.0 |
| macro/diviter     |   23.6580 |   0.1490 |  0.1571 |  150.59x |   0.95x |   7.7x |   7.7x |        0.02 |       13.7 |
| macro/divrec      |   22.8958 |   0.2291 |  0.2329 |   98.31x |   0.98x |   8.9x |   9.0x |        0.02 |       13.8 |
| macro/nqueens     |  163.2509 |   2.1279 |  0.7119 |  229.32x |   2.99x |   4.4x |   4.7x |        0.00 |        2.1 |
| macro/sieve       |    8.1499 |   0.0632 |  0.0472 |  172.67x |   1.34x |   5.0x |   7.0x |        0.05 |       31.8 |
| macro/closure-map |   45.0830 |   0.7110 |  0.5121 |   88.04x |   1.39x |   9.0x |  10.5x |        0.01 |        5.5 |
