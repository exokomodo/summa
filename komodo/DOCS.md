# Komodo Cartridge API Reference

Cartridges define optional lifecycle hooks:

- `(km-init)` — called once after source loads.
- `(km-update dt)` — fixed-timestep simulation hook.
- `(km-draw)` — records draw and immediate-mode UI commands for the current frame.

## Core Bindings

- **Engine**: `(km/width)`, `(km/height)`, `(km/frame)`, `(km/dt)`, `(km/time)`, `(km/seed)`
- **Deterministic RNG**: `(km/rand)`, `(km/rand-range lo hi)`
- **Input**: `(km/mouse-x)`, `(km/mouse-y)`, `(km/mouse-dx)`, `(km/mouse-dy)`, `(km/scroll-y)`, `(km/mouse-down? btn)`,
  `(km/mouse-pressed? btn)`, `(km/mouse-released? btn)`, `(km/key-down? code)`, `(km/key-pressed? code)`,
  `(km/key-released? code)`, `(km/mods)`
- **2D Draw**: `(km/clear r g b [a])`, `(km/rect x y w h r g b [a])`, `(km/rect-lines x y w h t r g b [a])`,
  `(km/circle cx cy rad r g b [a])`, `(km/circle-lines cx cy rad t r g b [a])`, `(km/line x0 y0 x1 y1 t r g b [a])`,
  `(km/push-clip x y w h)`, `(km/pop-clip)`, `(km/text str x y scale r g b [a])`
- **Textures & Sprites**:
  - `(km/load-texture path [filter])`, `(km/create-texture width height [filter])`,
    `(km/texture-set-pixel! tex-id x y r g b [a])`, `(km/texture-width tex-id)`, `(km/texture-height tex-id)`
  - `(km/texture tex-id x y w h [r g b [a]])`
  - `(km/sprite tex-id sx sy sw sh dx dy dw dh [rot flip-x flip-y r g b a])`
- **TrueType Fonts**:
  - `(km/load-font path pixel-height)`
  - `(km/text-font font-id str x y [r g b [a]])`
  - `(km/measure-text-font font-id str)` -> `(width height)`
- **Audio & Synth**:
  - `(km/load-sound path)` (WAV)
  - `(km/play-sound sound-id [vol pan pitch loop?])` -> `voice-id`
  - `(km/play-tone wave freq-hz duration-sec [vol pan])` -> `voice-id` (`wave`: `'sine`, `'square`, `'triangle`,
    `'saw`, `'noise`)
  - `(km/stop-sound voice-id)` (`0` stops all), `(km/audio-volume! vol)`, `(km/audio-voices)`
- **Immediate UI**: `(km/ui-begin-panel title x y w h)`, `(km/ui-end-panel)`, `(km/ui-row h cols)`, `(km/ui-label text)`,
  `(km/ui-button id label)`, `(km/ui-checkbox id label val)`, `(km/ui-slider id label val min max)`,
  `(km/ui-swatch id label r g b selected?)`, `(km/ui-pointer-over?)`
- **Shaders, Host Dispatch & DRON**:
  - `(km/compile-spirv src)`, `(km/compile-msl src)`, `(km/set-shader! vs fs)`
  - `(shader ... (samplers (0 tex)) ... (sample tex uv) ...)` supported by `summa/spirv` (`SPIR-V 1.3` and `MSL`)
  - `(km/set-state! k v)`, `(km/host-call cmd [arg])`
- **R7RS Library Hosting (C & CLI)**:
  - `km_cartridge_add_library_path(cart, dir_path)` or `--lib-path DIR` registers `.sld` library search directories.
  - `km_cartridge_register_library(cart, parts, part_count, entries, entry_count)` exposes native host functions as an
    importable R7RS library `(parts...)`.

## Paint Showcase Controls (`komodo/cartridges/paint/main.scm`)

- **Brush**: Freehand continuous strokes connecting consecutive pointer positions (`'seg` with rounded caps), plus
  initial click `'dab`.
- **Line**: Click, drag rubber-band preview, release to commit a full line segment.
- **Rect**: Click, drag rubber-band preview, release to commit a framed rectangle.
- **Spray**: Randomized multi-dab scatter driven by Komodo's seeded RNG.
- **Mirror / Grid / Undo / Seed / Clear**: Horizontal canvas symmetry, 32px grid overlay, single-step undo, orbital
  constellation generator, and canvas clear.
