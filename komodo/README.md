# Komodo (`km_*`)

Unified 2D and 3D game engine inside **summa**, distilling lessons from pre-AI prototypes (`komodo`, `openwomb`, `warpaint`,
and `SDL-Game-Engine`) into a Raylib/Love2D-style C23 + `summa/scheme` runtime.

## Architecture

- **`//komodo:core`**: Zero-leak C23 draw list, 5x7 bitmap font + TrueType font atlas (`km_ttf` backed by
  `summa/ttf`), RGBA8 textures (`km_texture` backed by `summa/image`) and sprite-sheet atlas, deterministic software
  audio mixer/synth/WAV loader (`km_audio`), immediate-mode UI (`km_ui`), OpenWomb-style deterministic RNG/state/input-replay
  engine (`km_engine`), 3D meshes with camera, sun, and haze (`km_mesh`), software rasterizer + zero-dep PNG writer
  (`km_raster`), and DRON snapshots.
- **`//komodo:scheme`**: Embedded `summa/scheme` cartridge host (`km/*` FFI bindings), live shader compilation via
  `summa/spirv`, generic `km/host-call` embedding hook, and stdio JSON-RPC 2.0 MCP server (`km_mcp`).
- **`(komodo world)`** and **`(komodo editor)`**: Scheme libraries built into every cartridge, from `lisp/komodo/`. The
  first holds, loads, and saves a grid world with entities. The second edits one inside the game. See
  [DOCS.md](DOCS.md) and the example in `cartridges/editor/`.
- **`//komodo:sdl3`**: SDL3 windowing, `SDL_AudioStream` output, and `SDL_GPUDevice` renderer compiling Scheme
  vertex/fragment shaders (including samplers and uniform buffers) into SPIR-V 1.3 or Metal Shading Language (`MSL`).
- **`//komodo:komodo`**: CLI supporting `paint`, `run`, `mcp`, `--headless --seed --frames --capture --dump-dron --eval`,
  and deterministic `--record`/`--replay`. `komodo dron <in> [out]` converts between DRON text (`.dron`) and binary
  (`.dronb`), and prints text when there is no `out`.

## Quick Start

```sh
# Headless deterministic paint showcase capture
bazel run //komodo:komodo -- paint --headless --seed 42 --frames 10 --capture /tmp/paint.png --dump-dron

# Record and replay inputs deterministically
bazel run //komodo:komodo -- paint --headless --frames 10 --record /tmp/in.dron
bazel run //komodo:komodo -- paint --headless --frames 10 --replay /tmp/in.dron --capture /tmp/replay.png

# Interactive SDL3 GPU window
bazel run //komodo:komodo -- paint

# 3D scene with a HUD
bazel run //komodo:komodo -- run "$PWD/komodo/cartridges/scene3d/main.scm"

# World editor example (press E)
bazel build //komodo:komodo
bazel-bin/komodo/komodo run komodo/cartridges/editor/main.scm

# Script time of the world editor on a large world
bazel run --config=release //benchmarks:komodo_editor

# Run headless tests
bazel test //komodo/...
```
