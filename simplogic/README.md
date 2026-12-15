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
- **Memory**: `ROM` (256 x 16-bit read-only memory, `A0..A7` address -> `D0..D15` data, loadable from words, raw
  `.bin` bytes, or hex/binary text)

Every gate and wire supports configurable integer tick delays (`d:N`) driven by synchronous double-buffered
`(circuit-tick!)` stepping.

## 16-Bit Stored-Program Computer Preset

Select **16-Bit CPU** in the left panel or pass `--preset 16bit-computer` to load a 16-bit Harvard-style stored-program
computer built entirely from native Simplogic gates (`ROM`, `CLOCK`, `INPUT`, `OUTPUT`, `DELAY`, `NOT`, `AND`, `OR`,
`NOR`, `XOR`, `MUX2`, `MUX4`, `DEC2`):

- **Control Unit**: `CLK` (`period = 2`), `RUN`, `RESET`, and `HALT` decode gating `STEP`.
- **Program Counter**: 4-bit synchronous `PC0..PC3` ripple incrementer addressing `PROG-ROM` (`256 x 16`).
- **Instruction Word (`D15..D0`)**: `D15..D14` opcode (`00=ADD`, `01=AND`, `10=OR`, `11=XOR` decoded to `OP:*` LEDs),
  `D13` (`USE_A`, `1` clears operand `A` for `LDI`), `D12` (`HALT`), and `D11..D0` 12-bit immediate `B`.
- **16-Bit ALU & Accumulator**: 16 ripple-carry bit slices feeding a 16-bit `ACC` register (`OUT0..OUT15`) plus `COUT`,
  `SIGN`, and `ZERO` flags.

When a `ROM` node is selected in the canvas, the Inspector lets you click **Load .bin** (loads `--rom-path`, default
`program.bin`) or **Demo Prog** (restores the built-in 8-instruction demo program).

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
- `--save-path FILE` — Default file for Save/Load buttons (default: `circuit.logic`)
- `--rom-path FILE` — Default binary `.bin` file for `ROM` Inspector loading (default: `program.bin`)
- `--capture FILE` — Write final rasterized framebuffer to PNG
- `--lib-path DIR` — Register additional R7RS `.sld` library search path
