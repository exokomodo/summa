# Komodo Cartridge API Reference

Cartridges define optional lifecycle hooks:

- `(km-init)` — called once after source loads.
- `(km-update dt)` — fixed-timestep simulation hook.
- `(km-draw)` — records draw and immediate-mode UI commands for the current frame.

## Quitting

`(exit [obj])` and `(emergency-exit [obj])` from `(scheme process-context)` end the run, whether called at top level
or from a hook. The current form or hook stops, no later hook runs, and `komodo run` closes its window (if any), shuts
down normally, and returns the status: `(exit)` and `(exit #t)` give 0, `(exit #f)` gives 1, and `(exit n)` gives `n`.
A cartridge embedded in another host, or driven by `komodo mcp`, never ends the host process; the host reads the
request with `km_cartridge_exit_requested(cart, &code)`, and `km_cartridge_step` calls no more hooks afterward.

## Core Bindings

- **Engine**: `(km/width)`, `(km/height)`, `(km/frame)`, `(km/dt)`, `(km/time)`, `(km/seed)`
- **Deterministic RNG**: `(km/rand)`, `(km/rand-range lo hi)`
- **Input**: `(km/mouse-x)`, `(km/mouse-y)`, `(km/mouse-dx)`, `(km/mouse-dy)`, `(km/scroll-y)`, `(km/mouse-down? btn)`,
  `(km/mouse-pressed? btn)`, `(km/mouse-released? btn)`, `(km/key-down? code)`, `(km/key-pressed? code)`,
  `(km/key-released? code)`, `(km/mods)`
- **2D Draw**: `(km/clear r g b [a])`, `(km/rect x y w h r g b [a])`, `(km/rect-lines x y w h t r g b [a])`,
  `(km/circle cx cy rad r g b [a])`, `(km/circle-lines cx cy rad t r g b [a])`, `(km/line x0 y0 x1 y1 t r g b [a])`,
  `(km/triangle x0 y0 x1 y1 x2 y2 r g b [a])`, `(km/push-clip x y w h)`, `(km/pop-clip)`,
  `(km/text str x y scale r g b [a])`
- **Textures & Sprites**:
  - `(km/load-texture path [filter])`, `(km/create-texture width height [filter])`,
    `(km/texture-set-pixel! tex-id x y r g b [a])`, `(km/texture-width tex-id)`, `(km/texture-height tex-id)`
  - `(km/texture-blit-grid! tex-id w h grid grid-width x y step palette)` colors the top left `w` by `h` texels from a
    bytevector holding one byte per cell. Texel (0, 0) is cell (`x`, `y`), and each texel is `step` cells further.
    `palette` is 1,024 bytes: r g b a for each byte value. Texels outside the grid are clear.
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
- **Immediate UI**:
  - `(km/ui-begin-panel title x y w h)`, `(km/ui-end-panel)`, `(km/ui-row h cols)`, `(km/ui-label text)`,
    `(km/ui-button id label)`, `(km/ui-checkbox id label val)`, `(km/ui-slider id label val min max)`,
    `(km/ui-swatch id label r g b selected?)`, `(km/ui-pointer-over?)`
  - `(km/ui-text-focused?)` is true while a text input has the keyboard. Check it before acting on letter keys.
  - All UI widgets automatically fit overflowing text inside widget bounds without extra clip commands: panel titles,
    labels, buttons, checkboxes, and swatches truncate with `"..."` when `ellipsis` is enabled (falling back cleanly to
    `".."`, `"."`, or `""` at very narrow widths); sliders truncate only the label prefix first so the `": <val>"`
    readout remains readable; and `km_ui_text_input` horizontally tail-scrolls long input while keeping the caret inside
    the box.
- **UI Theming & Text Metrics**:
  - `(km/ui-theme-presets)` -> list of built-in preset names: `"midnight"` (default), `"paper"`, `"blueprint"`,
    `"amber"`, `"forest"`, `"high-contrast"`.
  - `(km/ui-theme-preset! name)` -> `#t` if preset was found and applied, `#f` otherwise.
  - `(km/ui-set-theme! alist-or-preset)` -> applies a preset name or an alist of `(key . val)` / `(key val)` overrides
    (symbols or strings). If `preset` is present, it is applied first so explicit field overrides win.
  - `(km/ui-push-theme! [preset-name-or-alist])` -> pushes the current theme onto the 16-entry theme stack, applies the
    optional preset or alist override, and returns `#t` (or `#f` if stack is full / preset unknown).
  - `(km/ui-pop-theme!)` -> pops the top theme from the stack (`#t` on success, `#f` if empty).
  - `(km/ui-get-theme)` -> returns the active theme as an alist (colors returned as `(r g b a)` lists).
  - `(km/ui-measure-text str)` -> `(width height)` using the active UI theme font (`font-id` or bitmap `font-scale`).
  - `(km/ui-fit-text str max-width)` -> returns `str` fitted within `max-width` respecting the active theme `ellipsis`
    setting.
  - Theme alist keys: `preset`, `panel-bg`, `panel-border`, `header-bg`, `header-text`, `widget-bg`, `widget-hover`,
    `widget-active`, `widget-border`, `widget-hover-border`, `accent`, `slider-fill`, `input-bg`,
    `swatch-selected-border`, `text`, `muted-text`, `font-scale`, `font-id`, `padding`, `spacing`, `header-height`,
    `border-width`, `widget-padding-x`, `ellipsis`.
  - Theme color values accept `(r g b)`, `(r g b a)`, `"#RRGGBB"`, or `"#RRGGBBAA"`.
- **Shaders, Host Dispatch & DRON**:
  - `(km/compile-spirv src)`, `(km/compile-msl src)`, `(km/set-shader! vs fs)`
  - `(shader ... (samplers (0 tex)) ... (sample tex uv) ...)` supported by `summa/spirv` (`SPIR-V 1.3` and `MSL`)
  - `(km/set-state! k v)`, `(km/host-call cmd [arg])`
- **R7RS Library Hosting (C & CLI)**:
  - `km_cartridge_add_library_path(cart, dir_path)` or `--lib-path DIR` registers `.sld` library search directories.
  - `km_cartridge_register_library(cart, parts, part_count, entries, entry_count)` exposes native host functions as an
    importable R7RS library `(parts...)`.
  - A library sees only what it imports. `(import (komodo))` gives it every `km/*` procedure above.

## Console

Every cartridge started with `komodo run` or `komodo paint` has a Scheme console. The `~` key (left of 1 on a US
keyboard) opens and closes it, and Escape closes it.

- **Enter** evaluates the line in the cartridge's own global environment, so it can read and redefine anything the
  cartridge defined. Printed output, the result, and errors go to the log. An error never stops the game.
- While it is open, `km-update` is not called and the cartridge sees no keys, clicks, text, or wheel. `km-draw` still
  runs. A captured mouse is released and captured again on closing.
- **Up** and **Down** bring back earlier lines. **Page Up**, **Page Down**, and the wheel scroll the log.
- The `` ` `` key always closes the console, so write `(quasiquote ...)` in full.
- `(help)` lists the basics. `(editor)` opens the cartridge's editor. Without one, it says how to add it. A cartridge
  replaces either by defining it: `(define (editor) (km/console-close!) ...)`.
- `(km/console-close!)` closes the console and returns whether it was open. `(km/console-open?)` tells whether it is.
  Both work, and return `#f`, in cartridges without a console.
- `(exit n)` ends the run, as it does from a hook. It needs `(scheme process-context)`.
- Typing in the console is recorded and replayed like any other input.

Programs that host cartridges turn it on with `km_cartridge_enable_console(cart)`. It is off by default, so hosts that
type `~` themselves, such as Bred, are not affected. Its log and state are in `komodo/km_console.h`.

## World editor

`komodo/lib` holds two Scheme libraries for cartridges. `(komodo world)` keeps a map and the things in it.
`(komodo editor)` edits one while the game runs. Bazel targets can depend on `//komodo:lib`. Try them with:

```sh
komodo run komodo/cartridges/editor/main.scm --lib-path komodo/lib
```

Press `~`, type `(editor)`, and press Enter.

### Worlds

A world has named layers with one printable ASCII character per cell, and entities. `x` grows east and `y` grows south,
in cells. `z` is height, and `angle` is in degrees clockwise from east. The file is DRON, as text or binary:

```clojure
^World {:version 1 :name "Hollow Moor" :w 4 :h 2
        :layers {:tiles ("####" "#..#") :height ("0000" "0110")}
        :next-id 2
        :entities ({:id 1 :kind person :x 1.5 :y 1.5 :z 0.0 :angle 90 :props {:name "Ilsa"}})}
```

- `(make-world name w h '((:tiles . #\.) (:height . #\0)))` makes one filled with each layer's default.
- `(world-load path)` reads either form. `(world-save world path 'binary)` writes one; the format can also be `'text` or
  `'pretty`. A file that is wrong raises an error naming the entity or row. Unknown top-level keys are kept, and
  unknown entity keys are errors, since a game's own data belongs in `:props`. `komodo dron in out` converts files.
- `(world-ref world ':tiles x y)` is the character there, or `#f` outside the map. `(world-set! world ':tiles x y c)`
  changes it. `(world-layer world ':tiles)` is the bytevector itself, row by row.
- `(world-add! world kind x y z angle props)` returns a new entity. `props` is an alist such as `((:name . "Ilsa"))`.
  Entities do not change in place: `(world-put! world (entity-with e 'x 4.5))` replaces one, and
  `(entity-with e ':name "Bren")` sets a property. `(world-remove! world id)` removes one. Ids are not reused, so saved
  games can refer to them.
- `(world-entity world id)`, `(world-entities world)`, `(world-in world x0 y0 x1 y1)`, and
  `(world-near world x y radius)` look entities up. The last two only visit nearby 64 by 64 areas.
- Read an entity with `entity-id`, `entity-kind`, `entity-x`, `entity-y`, `entity-z`, `entity-angle`, `entity-props`, and
  `(entity-prop e ':name [default])`.

### Adding the editor to a game

```scheme
(define ed
  (make-editor
    `((world . ,world)
      (path . "moor.dronb")
      (layers (:tiles tiles (#\. "Grass" 86 124 66) (#\# "Wall" 128 126 134))
              (:height height #\0 #\9))
      (kinds (person "Person" 235 196 120 (:name string "Someone") (:role choice "guard" "guard" "smith"))
             (dungeon "Dungeon entrance" 190 90 200 (:seed int 1) (:locked bool #f)))
      (draw-view . ,(lambda (camera) (draw-my-game-from camera)))
      (on-change . ,(lambda (what . details) (refresh! what details)))
      (on-close . ,(lambda (camera) (move-player-to! camera))))))

(define (editor) (editor-open! ed player-x player-y player-yaw) (km/console-close!))
(define (km-update dt) (if (editor-open? ed) (editor-update! ed dt) (play! dt)))
(define (km-draw) (if (editor-open? ed) (editor-draw ed) (draw-game)))
```

Only `world` and `layers` are required.

| Key         | Value                                                                                                                                                            |
| ----------- | ---------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `world`     | A world. Layers it lacks are added.                                                                                                                              |
| `path`      | Where Save writes binary. Export writes text beside it, `moor.dron` for `moor.dronb`.                                                                            |
| `layers`    | `(name tiles (char label r g b) ...)`, where the first tile is what Erase leaves, or `(name height lowest highest)`. The first layer is always shown on the map. |
| `kinds`     | `(kind label r g b (prop type default option ...) ...)`. Types are `int`, `number`, `string`, `choice`, and `bool`.                                              |
| `draw-view` | `(lambda (camera) ...)` draws the game for fly view, over the whole window. Without it there is only the map.                                                    |
| `project`   | `(lambda (camera x y z) ...)` returns `(screen-x screen-y depth)`, or `#f` behind the camera.                                                                    |
| `unproject` | `(lambda (camera screen-x screen-y) ...)` returns the `(x . y)` on the ground under a point, or `#f`.                                                            |
| `on-change` | Called with `'cells x0 y0 x1 y1`, `'entity id`, or `'world` after a load. Undo and redo call it too.                                                             |
| `on-close`  | Called with the camera.                                                                                                                                          |

A camera is `#(x y z yaw pitch)`, with yaw and pitch in radians. The defaults for `project` and `unproject` are
`camera-project` and `camera-unproject`: a 60 degree vertical view over flat ground. A game that draws another way passes
its own, so that clicks land on what is drawn. The example cartridge does this for raised ground.

### Using it

| Input                | Map view                                | Fly view                                                     |
| -------------------- | --------------------------------------- | ------------------------------------------------------------ |
| W A S D              | Move; so do the arrows. Shift is faster | Move where you look; Q and E go down and up. Shift is faster |
| Wheel                | Zoom about the cursor                   | Change speed                                                 |
| Middle or right drag | Move the map                            | Right: look around                                           |
| Tab                  | Switch to fly view at the same place    | Switch to the map                                            |

- **1 to 8** pick a tool: Select (drag to move), Place, Paint, Fill, Erase, Raise, Lower, and Pick.
- **[** and **]** change the brush size. **I** picks the tile under the cursor. **G** switches snapping.
- **R** turns the selected entity 15 degrees, or 1 with Shift. **F** goes to it. **Delete** removes it.
- **Ctrl** or **Cmd** with **D** duplicates, **Z** undoes, **Shift Z** redoes, and **S** saves.
- **Escape** leaves a text field, or closes the editor. Closing keeps unsaved changes in the world.

One drag is one undo step. A `*` in the title means there are unsaved changes, and Load asks before discarding them.

Everything above is also a procedure, for tests and for the console: `editor-paint!`, `editor-erase!`, `editor-raise!`,
`editor-fill!`, `editor-pick!`, `editor-place!`, `editor-select!`, `editor-move!`, `editor-rotate!`, `editor-set!`,
`editor-duplicate!`, `editor-delete!`, `editor-undo!`, `editor-redo!`, `editor-save!`, `editor-export!`, and
`editor-load!`. Commands between `(editor-begin! ed)` and `(editor-end! ed)` undo together. For example,
`(begin (editor-char! ed #\#) (editor-fill! ed 10 10 20 20))` walls in a square.

## Paint Showcase Controls (`komodo/cartridges/paint/main.scm`)

- **Theme**: Configured in `(km-init)` with a warm `"paper"` studio UI panel palette (`#e0d6c3` header, `#c85a32`
  terracotta accent) paired with a dark charcoal drawing canvas.
- **Brush**: Freehand continuous strokes connecting consecutive pointer positions (`'seg` with rounded caps), plus
  initial click `'dab`.
- **Line**: Click, drag rubber-band preview, release to commit a full line segment.
- **Rect**: Click, drag rubber-band preview, release to commit a framed rectangle.
- **Spray**: Randomized multi-dab scatter driven by Komodo's seeded RNG.
- **Mirror / Grid / Undo / Seed / Clear**: Horizontal canvas symmetry, 32px grid overlay, single-step undo, orbital
  constellation generator, and canvas clear.
