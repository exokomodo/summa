# Simplogic

An interactive digital logic gate simulator built as a pure R7RS Scheme kernel and Komodo cartridge.

## Running

```sh
bazel run //simplogic
```

Headless capture example:

```sh
bazel run //simplogic -- --headless --frames 15 --preset repeater-oscillator --capture /tmp/simplogic.png
```

## Architecture

| Component                                    | Role                                                                          |
| -------------------------------------------- | ----------------------------------------------------------------------------- |
| [kernel.sld](lib/simplogic/kernel.sld)       | Pure R7RS `(simplogic kernel)`: gates, delays, ticks, undo/redo, S-expr I/O   |
| [routing.sld](lib/simplogic/routing.sld)     | Pure R7RS `(simplogic routing)`: strictly 90-degree wire routing & handles    |
| [main.scm](cartridges/simplogic/main.scm)    | Interactive Komodo cartridge: infinite pan/zoom canvas, palette, sim controls |
| [main.c](main.c)                             | Thin C23 Komodo/SDL3 host executable                                          |

## Supported Components

- **I/O**: `INPUT` (click to toggle), `CLOCK` (configurable tick period), `OUTPUT` (LED probe)
- **Delay Repeater**: `DELAY` (Redstone-style shift-register repeater, default 2 ticks)
- **Gates**: `NOT`, `BUFFER`, `AND`, `OR`, `NAND`, `NOR`, `XOR`, `XNOR`
- **MSI**: `MUX2` (2:1), `MUX4` (4:1), `DEC2` (2:4), `DEC3` (3:8)

Every gate and wire supports configurable integer tick delays (`d:N`) driven by synchronous double-buffered
`(circuit-tick!)` stepping.

## Controls

| Input                       | Action                                                                 |
| --------------------------- | ---------------------------------------------------------------------- |
| Left-drag palette card      | Drop gate snapped onto the grid                                        |
| Click `INPUT` gate          | Toggle `0` / `1`                                                       |
| Left-drag output -> input   | Connect pins with strictly 90-degree orthogonal wire                   |
| Left-drag wire H/V handle   | Shift horizontal segments vertically or vertical segments horizontally |
| Left-drag gate / marquee    | Move snapped gates (updates wire ends) or box-select                   |
| Right / Middle / Space+LMB  | Pan the infinite canvas                                                |
| Mouse wheel                 | Zoom around cursor (`25%` to `300%`)                                   |
| `P` / `.` / `R`             | Play/Pause, Step 1 Tick, Fit View                                      |
| `Ctrl/Cmd+Z` / `Ctrl/Cmd+Y` | Undo / Redo                                                            |
| `Delete` / `Backspace`      | Remove selected nodes or wire                                          |

## CLI Options

- `--headless` — Run without opening an SDL3 window
- `--frames N` — Number of frames to step (headless default: `1`)
- `--width W`, `--height H` — Viewport dimensions (default: `1200x760`)
- `--preset NAME` — `half-adder`, `mux4`, `decoder24`, `sr-latch`, or `repeater-oscillator`
- `--save-path FILE` — Default file for Save/Load buttons (default: `circuit.logic`)
- `--capture FILE` — Write final rasterized framebuffer to PNG
- `--lib-path DIR` — Register additional R7RS `.sld` library search path
