# Komodo (`km_*`)

Unified 2D game engine inside **summa**, distilling lessons from pre-AI prototypes (`komodo`, `openwomb`, `warpaint`,
and `SDL-Game-Engine`) into a Raylib/Love2D-style C23 + `summa/scheme` runtime.

## Architecture

- **`//komodo:core`**: Zero-external-dep C23 draw list, 5x7 font, immediate-mode UI (`km_ui`), OpenWomb-style
  deterministic RNG/state engine (`km_engine`), software rasterizer + zero-dep PNG writer (`km_raster`), and DRON state
  snapshots.
- **`//komodo:scheme`**: Embedded `summa/scheme` cartridge host (`km/*` FFI bindings), live shader compilation check via
  `summa/spirv`, and stdio JSON-RPC 2.0 MCP server (`km_mcp`).
- **`//komodo:sdl3`**: SDL3 windowing + `SDL_GPUDevice` renderer compiling Scheme vertex/fragment shaders into SPIR-V 1.3
  or Metal Shading Language (`MSL`).
- **`//komodo:komodo`**: CLI supporting `paint`, `run`, `mcp`, `--headless --seed --frames --capture`.

## Quick Start

```sh
# Headless deterministic paint showcase capture
bazel run //komodo:komodo -- paint --headless --seed 42 --frames 10 --capture /tmp/paint.png --dump-dron

# Interactive SDL3 GPU window
bazel run //komodo:komodo -- paint

# Run headless tests
bazel test //komodo/...
```
