# Komodo (`km_*`)

Unified 2D game engine inside **summa**, distilling lessons from pre-AI prototypes (`komodo`, `openwomb`, `warpaint`,
and `SDL-Game-Engine`) into a Raylib/Love2D-style C23 + `summa/scheme` runtime.

## Architecture

- **`//komodo:core`**: Zero-leak C23 draw list, 5x7 bitmap font + TrueType font atlas (`km_ttf` backed by
  `summa/ttf`), RGBA8 textures and sprite-sheet atlas (`km_texture`), deterministic software audio mixer/synth/WAV
  loader (`km_audio`), immediate-mode UI (`km_ui`), OpenWomb-style deterministic RNG/state/input-replay engine
  (`km_engine`), software rasterizer + zero-dep PNG writer (`km_raster`), and DRON snapshots.
- **`//komodo:stb_impl`**: Strictly isolated `@stb` (`stb_image`) translation unit so third-party
  warnings and headers never leak into `include/summa/` or first-party `SUMMA_COPTS` code.
- **`//komodo:scheme`**: Embedded `summa/scheme` cartridge host (`km/*` FFI bindings), live shader compilation via
  `summa/spirv`, generic `km/host-call` embedding hook, and stdio JSON-RPC 2.0 MCP server (`km_mcp`).
- **`//komodo:sdl3`**: SDL3 windowing, `SDL_AudioStream` output, and `SDL_GPUDevice` renderer compiling Scheme
  vertex/fragment shaders (including samplers and uniform buffers) into SPIR-V 1.3 or Metal Shading Language (`MSL`).
- **`//komodo:komodo`**: CLI supporting `paint`, `run`, `mcp`, `--headless --seed --frames --capture --dump-dron`, and
  deterministic `--record`/`--replay`.

## Quick Start

```sh
# Headless deterministic paint showcase capture
bazel run //komodo:komodo -- paint --headless --seed 42 --frames 10 --capture /tmp/paint.png --dump-dron

# Record and replay inputs deterministically
bazel run //komodo:komodo -- paint --headless --frames 10 --record /tmp/in.dron
bazel run //komodo:komodo -- paint --headless --frames 10 --replay /tmp/in.dron --capture /tmp/replay.png

# Interactive SDL3 GPU window
bazel run //komodo:komodo -- paint

# Run headless tests
bazel test //komodo/...
```
