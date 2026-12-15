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

| Component                                    | Role                                                                           |
| -------------------------------------------- | ------------------------------------------------------------------------------ |
| [kernel.sld](lib/simplogic/kernel.sld)       | Pure R7RS `(simplogic kernel)`: gates, RAM/ROM, tick engine, DRON & S-expr I/O |
| [routing.sld](lib/simplogic/routing.sld)     | Pure R7RS `(simplogic routing)`: strictly 90-degree wire routing & handles     |
| [main.scm](cartridges/simplogic/main.scm)    | Interactive Komodo cartridge: infinite pan/zoom canvas, palette, sim controls  |
| [simplogic_canvas.c](src/simplogic_canvas.c) | Native C23 batch canvas renderer & spatial hit-tester                          |
| [main.c](main.c)                             | Thin C23 Komodo/SDL3 host executable                                           |

## Supported Components

- **I/O**: `INPUT` (click to toggle), `CLOCK` (configurable tick period), `OUTPUT` (LED probe)
- **Delay Repeater**: `DELAY` (Redstone-style shift-register repeater, default 2 ticks)
- **Gates**: `NOT`, `BUFFER`, `AND`, `OR`, `NAND`, `NOR`, `XOR`, `XNOR`
- **MSI**: `MUX2` (2:1), `MUX4` (4:1), `DEC2` (2:4), `DEC3` (3:8)
- **Memory (`RAM` / `ROM (RO)`)**: Unified 256 x 16-bit addressable memory (`A0..A7` address, `DI0..DI15` data in,
  `WE` write enable -> `DO0..DO15` data out) with synchronous tick writes, an optional **Read-Only** lock (`ROM`
  mode), toggleable `BIN` (16-bit) / `OCT` (6-digit) / `HEX` (4-digit) views, and raw `.bin` load/dump support.

Every gate and wire supports configurable integer tick delays (`d:N`) driven by synchronous double-buffered
`(circuit-tick!)` stepping.

## 16-Bit Stored-Program Computer Preset

Select **16-Bit CPU** in the left panel or pass `--preset 16bit-computer` to load a 16-bit Harvard-style stored-program
computer built entirely from native Simplogic gates (`RAM` locked read-only as `PROG-ROM`, `CLOCK`, `INPUT`,
`OUTPUT`, `DELAY`, `NOT`, `AND`, `OR`, `NOR`, `XOR`, `MUX2`, `MUX4`, `DEC2`):

- **Control Unit**: `CLK` (`period = 2`), `RUN`, `RESET`, and `HALT` decode gating `STEP`.
- **Program Counter**: 4-bit synchronous `PC0..PC3` ripple incrementer addressing `PROG-ROM` (`256 x 16`).
- **Instruction Word (`DO15..DO0`)**: `DO15..DO14` opcode (`00=ADD`, `01=AND`, `10=OR`, `11=XOR` decoded to `OP:*` LEDs),
  `DO13` (`USE_A`, `1` clears operand `A` for `LDI`), `DO12` (`HALT`), and `DO11..DO0` 12-bit immediate `B`.
- **16-Bit ALU & Accumulator**: 16 ripple-carry bit slices feeding a 16-bit `ACC` register (`OUT0..OUT15`) plus `COUT`,
  `SIGN`, and `ZERO` flags.

When a `RAM` node is selected in the canvas, the Inspector provides **BIN / OCT / HEX** view toggles, a **Read-Only**
lock checkbox, **Load .bin** / **Dump .bin** (using `--rom-path`, default `program.bin`), and **Demo Prog** (restores
the built-in 8-instruction demo program).

## DRON Sheets & Reusable Parts

Simplogic saves and loads circuits as `summa/dron` (`^simplogic/sheet`) `.dron` files, encoding non-zero memory words
directly as DRON `#x"..."` byte literals:

- **Save Sheet / Load Sheet**: Persists or restores the full schematic canvas to `--save-path` (default `sheet.dron`;
  `Load Sheet` also remains backward-compatible with legacy S-expression `.logic` files).
- **Save Part**: Marquee- or Shift-select any subset of gates and export only those gates plus internal wires between
  them (normalized to grid-snapped origin) to `--part-path` (default `part.dron`).
- **Add Part**: Merges a saved `.dron` part or sheet additively into the active canvas at the viewport center with fresh
  non-colliding IDs, auto-selection for immediate placement, and full Undo/Redo support.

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
- `--preset NAME` — `half-adder`, `mux4`, `decoder24`, `sr-latch`, `repeater-oscillator`, or `16bit-computer`
- `--save-path FILE` — Default DRON sheet path for Save Sheet / Load Sheet (default: `sheet.dron`)
- `--part-path FILE` — Default DRON part path for Save Part / Add Part (default: `part.dron`)
- `--rom-path FILE` — Default straight-binary `.bin` path for `RAM` Load/Dump `.bin` (default: `program.bin`)
- `--capture FILE` — Write final rasterized framebuffer to PNG
- `--lib-path DIR` — Register additional R7RS `.sld` library search path
