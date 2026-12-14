# Komodo Cartridge API Reference

Cartridges define optional lifecycle hooks:

- `(km-init)` — called once after source loads.
- `(km-update dt)` — fixed-timestep simulation hook.
- `(km-draw)` — records draw and immediate-mode UI commands for the current frame.

## Core Bindings

- **Engine**: `(km/width)`, `(km/height)`, `(km/frame)`, `(km/dt)`, `(km/time)`, `(km/seed)`
- **Deterministic RNG**: `(km/rand)`, `(km/rand-range lo hi)`
- **Input**: `(km/mouse-x)`, `(km/mouse-y)`, `(km/mouse-down? btn)`, `(km/mouse-pressed? btn)`, `(km/key-down? code)`,
  `(km/key-pressed? code)`
- **2D Draw**: `(km/clear r g b [a])`, `(km/rect x y w h r g b [a])`, `(km/rect-lines x y w h t r g b [a])`,
  `(km/circle cx cy r rad_g_b ...)`, `(km/line x0 y0 x1 y1 t r g b [a])`, `(km/text str x y scale r g b [a])`
- **Immediate UI**: `(km/ui-begin-panel title x y w h)`, `(km/ui-end-panel)`, `(km/ui-row h cols)`, `(km/ui-label text)`,
  `(km/ui-button id label)`, `(km/ui-checkbox id label val)`, `(km/ui-slider id label val min max)`,
  `(km/ui-swatch id label r g b selected?)`, `(km/ui-pointer-over?)`
- **Shaders & DRON**: `(km/compile-spirv src)`, `(km/compile-msl src)`, `(km/set-shader! vs fs)`, `(km/set-state! k v)`
