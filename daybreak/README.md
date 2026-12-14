# Daybreak

Daybreak compiler implemented in pure C23 inside `exokomodo/summa`, compiling `.day` modules to
portable C23 backed directly by `include/summa/` runtime primitives (`array`, `string`, `dron`).

## Targets

- **`//daybreak:daybreak`**: Compiler CLI (`emit`, `check`).
- **`//daybreak:runtime`**: Header-only runtime library (`db_runtime.h`) backed by `//:summa`.
- **`//daybreak:daybreak_test`**: Compiler unit tests.
- **`//daybreak:prog_*`**: Hermetic Bazel end-to-end tests that compile `.day` examples and Project
  Euler solutions (`001`, `002`) into C23 and execute them under ASan/UBSan and Release.

## Quick Start

```sh
# Emit C23 from a Daybreak module
bazel run //daybreak:daybreak -- emit -I daybreak/examples daybreak/examples/euler/001.day

# Run compiler + compiled program tests
bazel test //daybreak/...
```
