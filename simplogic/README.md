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

| Component                                        | Role                                                                                    |
| ------------------------------------------------ | --------------------------------------------------------------------------------------- |
| [kernel.sld](lib/simplogic/kernel.sld)           | Pure R7RS `(simplogic kernel)`: gates, DFF, IC flattening, RAM, tick engine, DRON I/O   |
| [ic.sld](lib/simplogic/ic.sld)                   | Pure R7RS `(simplogic ic)`: reusable built-in IC parts (`HALF-ADDER`, `FULL-ADDER`, …)  |
| [mano.sld](lib/simplogic/mano.sld)               | Pure R7RS `(simplogic mano)`: two-pass Mano assembler, disassembler & CPU/probe helpers |
| [routing.sld](lib/simplogic/routing.sld)         | Pure R7RS `(simplogic routing)`: strictly 90-degree wire routing & handles              |
| [main.scm](cartridges/simplogic/main.scm)        | Interactive Komodo cartridge: infinite pan/zoom canvas, palette, IC drill-down & sim    |
| [simplogic_canvas.c](src/simplogic_canvas.c)     | Native C23 batch canvas renderer, spatial hit-tester & docked waveform timing renderer  |
| [simplogic_waveform.c](src/simplogic_waveform.c) | Zero-steady-state-allocation C23 fixed-capacity ring buffer waveform recorder           |
| [main.c](main.c)                                 | Thin C23 Komodo/SDL3 host executable                                                    |

## Supported Components

- **I/O**: `INPUT` (click to toggle), `CLOCK` (configurable tick period), `OUTPUT` (LED probe)
- **Delay Repeater**: `DELAY` (Redstone-style shift-register repeater, default 2 ticks)
- **Gates**: `NOT`, `BUFFER`, `AND`, `OR`, `NAND`, `NOR`, `XOR`, `XNOR`
- **Sequential**: `DFF` (positive-edge D flip-flop with `D`, `CLK` -> `Q`, `Q~`)
- **MSI**: `MUX2` (2:1), `MUX4` (4:1), `DEC2` (2:4), `DEC3` (3:8)
- **Reusable ICs (`IC`)**: Black-box composite gates packaged from `^simplogic/sheet` DRON files or selected
  subcircuits, supporting nested composition with cycle detection, isolated per-instance flattened simulation, and
  live click-to-inspect drill-down.
- **Memory (`RAM` / `ROM (RO)`)**: Unified addressable memory supporting backward-compatible 8-bit mode (`A0..A7`,
  256 x 16-bit words) and 12-bit mode (`A0..A11`, 4096 x 16-bit words) with `DI0..DI15` data in, `WE` write enable ->
  `DO0..DO15` data out, synchronous tick writes, optional **Read-Only** lock (`ROM` mode), toggleable `BIN` (16-bit) /
  `OCT` (6-digit) / `HEX` (4-digit) views + live Mano disassembly, and raw `.bin` load/dump support.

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

When a `RAM` node is selected in the canvas, the Inspector provides **BIN / OCT / HEX** view toggles, **8-bit / 12-bit**
address mode toggles, live Mano mnemonic disassembly, a **Read-Only** lock checkbox, **Load .bin** / **Dump .bin**
(using `--rom-path`, default `program.bin`), **Load .asm** (using `--mano-asm`), and **Demo Prog**.

## Mano Machine 16-Bit Basic Computer & Assembler

Select **Mano 16-Bit** in the left panel or pass `--preset mano-computer` (or `--mano-asm FILE`) to load M. Morris
Mano's 16-bit Basic Computer built cleanly from native Simplogic gates and 12-bit `'RAM` (`4096 x 16-bit`):

- **Architecture**: `AR` (12-bit), `PC` (12-bit), `DR` (16-bit), `AC` (16-bit), `IR` (16-bit), `TR` (16-bit), `E`
  carry/extend flip-flop, `INPR`/`OUTR` (8-bit I/O), `I`/`IEN`/`R`/`FGI`/`FGO`/`HALT` flip-flops, 16-bit 8:1 common
  bus, and 3-bit sequence counter (`SC` / `T0..T6`) control unit.
- **Full 25-Instruction ISA**:
  - Memory-reference (direct/indirect `I` bit 15): `AND`, `ADD`, `LDA`, `STA`, `BUN`, `BSA`, `ISZ`.
  - Register-reference (`7xxx`): `CLA`, `CLE`, `CMA`, `CME`, `CIR`, `CIL`, `INC`, `SPA`, `SNA`, `SZA`, `SZE`, `HLT`.
  - I/O (`Fxxx`): `INP`, `OUT`, `SKI`, `SKO`, `ION`, `IOF`.
- **Two-Pass Assembler & Live Disassembly**: Supports symbolic labels (`LOOP,`), indirect `I` (`LDA PTR I`),
  pseudo-ops (`ORG`, `END`, `DEC`, `HEX`), `/`-comments, symbol table + listing output, and live `BIN`/`OCT`/`HEX` +
  mnemonic disassembly in the Inspector.

## DRON Sheets & Reusable Parts

Simplogic saves and loads circuits as `summa/dron` (`^simplogic/sheet`) `.dron` files, encoding non-zero memory words
directly as DRON `#x"..."` byte literals:

- **Save Sheet / Load Sheet**: Persists or restores the full schematic canvas to `--save-path` (default `sheet.dron`;
  `Load Sheet` also remains backward-compatible with legacy S-expression `.logic` files).
- **Save Part**: Marquee- or Shift-select any subset of gates and export only those gates plus internal wires between
  them (normalized to grid-snapped origin) to `--part-path` (default `part.dron`).
- **Add Part**: Merges a saved `.dron` part or sheet additively into the active canvas at the viewport center with fresh
  non-colliding IDs, auto-selection for immediate placement, and full Undo/Redo support.
- **Package IC / Package Selection as IC**: Packages the selected subcircuit in-place into a single reusable `'IC`
  instance (reconnecting crossing external wires orthogonally with full Undo/Redo support) and registers the definition
  in the left **IC PARTS** palette.
- **Import IC**: Packages any saved `^simplogic/sheet` DRON file (`--ic-path`, default `part.dron`) into a reusable
  `'IC` definition using its labeled `INPUT`/`OUTPUT` nodes as deterministically ordered named boundary pins.
- **Click-to-Inspect Drill-Down**: Double-click any `'IC` instance on the canvas (or click **Inspect IC** in the
  Inspector) to inspect its live internal schematic and signal states; use **< Back** or the breadcrumb bar to return.

## Controls

| Input                       | Action                                                                 |
| --------------------------- | ---------------------------------------------------------------------- |
| Left-drag palette card      | Drop gate or IC snapped onto the grid                                  |
| Double-click `IC` gate      | Drill down into the IC instance's live internal schematic              |
| Click `INPUT` gate          | Toggle `0` / `1`                                                       |
| Left-drag output -> input   | Connect pins with strictly 90-degree orthogonal wire                   |
| Left-drag wire H/V handle   | Shift horizontal segments vertically or vertical segments horizontally |
| Left-drag gate / marquee    | Move snapped gates (updates wire ends) or box-select                   |
| Right / Middle / Space+LMB  | Pan the infinite canvas                                                |
| Mouse wheel                 | Zoom around cursor (`25%` to `300%`)                                   |
| `P` / `.` / `R`             | Play/Pause, Step 1 Tick, Fit View                                      |
| `W` / `[` / `]`             | Toggle Waveform View, Step Waveform Cursor -1 / +1 Tick                |
| `Ctrl/Cmd+Z` / `Ctrl/Cmd+Y` | Undo / Redo                                                            |
| `Delete` / `Backspace`      | Remove selected nodes or wire                                          |

## CLI Options

- `--headless` — Run without opening an SDL3 window
- `--frames N` — Number of frames to step (headless default: `1`)
- `--width W`, `--height H` — Viewport dimensions (default: `1200x760`)
- `--preset NAME` — `half-adder`, `full-adder-ic`, `mux4`, `decoder24`, `sr-latch`, `repeater-oscillator`,
  `16bit-computer`, or `mano-computer`
- `--mano-asm FILE` — Assemble and load a Mano assembly source file into the Mano 16-bit Basic Computer preset
- `--waveform` — Open the docked bottom waveform / logic-analyzer trace panel on startup
- `--save-path FILE` — Default DRON sheet path for Save Sheet / Load Sheet (default: `sheet.dron`)
- `--part-path FILE` — Default DRON part path for Save Part / Add Part (default: `part.dron`)
- `--ic-path FILE` — Default DRON sheet path for Import IC (default: `part.dron`)
- `--rom-path FILE` — Default straight-binary `.bin` path for `RAM` Load/Dump `.bin` (default: `program.bin`)
- `--capture FILE` — Write final rasterized framebuffer to PNG
- `--lib-path DIR` — Register additional R7RS `.sld` library search path
