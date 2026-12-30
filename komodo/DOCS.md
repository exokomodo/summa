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

## Console

In any cartridge started with `komodo run` or `komodo paint`, the `~` key (left of 1) opens a console over the game.
Enter evaluates the line in the cartridge's global environment, so it can read and redefine anything the game defined.
Results, printed output, and errors go to the log.

- `~` or Escape closes it, and `(km/console-close!)` closes it from Scheme, returning `#f` if it was not open.
- Up and Down recall earlier lines. Page Up and Page Down scroll the log. A half-typed line is still there after closing.
- While it is open, `km-update` is not called, `(km/time)` and `(km/frame)` stand still, and the game gets no keys,
  clicks, or text. `km-draw` still runs. A captured mouse is released until the console closes.
- `(help)` lists the console's commands. `(km/console-help! "(spawn n)" "add n monsters")` in a cartridge adds a line
  for one of its own, and `(km/console-help)` returns the added lines.
- `(editor)` says there is no editor, unless the cartridge defines `editor`.
- An error at the console never stops the game. If a hook fails after a line has been evaluated, the console opens with
  the error, so a bad redefinition can be fixed. `(exit)` does end the run, and a line that never finishes hangs it.
- The key is the console's, so games do not see it, and `` ` `` and `~` cannot be typed. Write `(quasiquote ...)`.
  With Ctrl, Alt, or Command held, the key goes to the game. The console copies text but does not paste it.

A program that embeds cartridges calls `km_cartridge_enable_console(cart)` before loading to get the same console;
without it the key is ordinary input. `--record` stores everything the console reads, so a recorded session replays to
the same result.

### Speed, stepping, and stats

These work at the console and in a cartridge, so a game's own menu can use them.

- `(km/speed! 0.5)` sets how fast the game runs, from 0.1 to 8, and `(km/speed)` returns it. `dt` stays the same;
  `km-update` runs more or less often. At 2 it runs twice for each frame drawn, at 0.5 on every other one. `(km/frame)`
  and `(km/time)` count updates. Each key press, click, wheel turn, and typed character reaches exactly one `km-update`,
  at any speed. `km-draw` runs once for each frame drawn. Sound plays at its normal speed.
- `(km/step! 1)` runs `km-update` that many more times before the next `km-draw`, even while the game is paused or the
  console is open. The game sees no keys or clicks from the console. Speed makes no difference to it. In a running game
  it skips ahead by that much. At most 10000 steps can wait at once.
- `(km/stats)` returns a list about the last finished frame, such as
  `((frame-ms . 16.7) (script-ms . 2.1) (draw-commands . 240) (draw-instances . 0))`. `frame-ms` is the time from one
  frame to the next, and `script-ms` is the time in `km-update` and `km-draw`. The console's own drawing is not counted.
  The times are real, so they differ from run to run: show them, but do not let the game depend on them.

A recording that changes the speed or steps replays to the same result.

### Running a line at launch

`--eval EXPR` runs a line once the cartridge has loaded, as if it were typed at the console. The console stays closed,
and the result goes to its log.

```sh
bazel run //komodo:komodo -- run game.scm --eval "(editor)"
bazel run //komodo:komodo -- run game.scm --headless --eval "(km/step! 60)" --capture /tmp/game.png
```

It can be given more than once, and the lines run in order. An error is printed and the program exits with a failure
before the first frame. If a line breaks a hook, the run stops with that error too. A recording does not store these
lines, so give `--replay` the same `--eval` that `--record` had. `komodo mcp` does not take it. A program that embeds
cartridges calls `km_cartridge_console_eval`.

## Core Bindings

- **Engine**: `(km/width)`, `(km/height)`, `(km/frame)`, `(km/dt)`, `(km/time)`, `(km/seed)`, `(km/speed)`,
  `(km/speed! x)`, `(km/step! n)`, `(km/stats)`
- **Console**: `(km/console-close!)`, `(km/console-help)`, `(km/console-help! command description)`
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
  - `(km/texture tex-id x y w h [r g b [a]])`
  - `(km/sprite tex-id sx sy sw sh dx dy dw dh [rot flip-x flip-y r g b a])`
- **3D Meshes**: see [3D Scenes](#3d-scenes)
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
  - `(import (summa dron))` reads and writes `.dron` and `.dronb` files. See `include/summa/dron/DOCS.md`.
- **R7RS Library Hosting (C & CLI)**:
  - `(import (komodo))` gives a library of the cartridge's own the `km/` bindings, which it cannot otherwise see.
  - `km_cartridge_add_library_path(cart, dir_path)` or `--lib-path DIR` registers `.sld` library search directories.
  - `km_cartridge_register_library(cart, parts, part_count, entries, entry_count)` exposes native host functions as an
    importable R7RS library `(parts...)`.

## 3D Scenes

Meshes are drawn with a depth buffer, under every 2D command of the frame and over `km/clear`, so 2D calls make the HUD
wherever they come in `km-draw`. The window and `--headless --capture` show the same scene. Clips and `km/set-shader!`
apply to 2D only. `komodo/cartridges/scene3d/main.scm` is a complete example:

```scheme
(define tri (km/create-mesh '(-1 0 0  1 0 0  0 2 0)           ; positions
                            '(0 0 1  0 0 1  0 0 1)            ; normals
                            '(255 80 80  80 255 80  80 80 255) ; colors
                            '(0 1 2)))                         ; indices
(define (km-draw)
  (km/clear 170 190 210)
  (km/camera! 0 1 5  0 0 -1  1.0)
  (km/draw-mesh tri '(0 0 0))
  (km/text "HUD" 10 10 2 255 255 255))
```

World space is right-handed with +Y up; one unit is best thought of as a meter. Angles are in radians. "Numbers" below
means a flat list or vector. Any bad handle, index out of range, or number that is not finite raises an error.

- **Meshes** (last until freed):
  - `(km/create-mesh positions normals colors indices [uvs tex-id])` -> `mesh`. Each vertex has 3 position numbers, 3
    normal numbers, 3 or 4 color numbers (0 to 255), and, if given, 2 texture coordinates. Each triangle has 3 indices,
    in either winding: both sides are drawn. `(0 0)` is the top left of the texture, which repeats outside 0 to 1.
  - `(km/mesh-set! mesh positions normals colors indices [uvs tex-id])` replaces everything in the mesh. Empty lists
    leave a mesh that draws nothing.
  - `(km/free-mesh! mesh)`. A mesh is read at the end of the frame, so one freed after it was drawn does not show.
- **Camera and light** (set again every frame, before or after each other):
  - `(km/camera! x y z dx dy dz fov [ux uy uz])` looks from a position along a direction, with a vertical field of view.
    It has to come before the frame's first mesh. `ux uy uz` is what counts as up, `0 1 0` if left out.
  - `(km/sun! dx dy dz [r g b])` gives the direction *toward* the sun and its color.
  - `(km/ambient! r g b)` is the light that reaches every surface. A surface shows its color times ambient plus sun.
  - `(km/haze! start end r g b)` blends surfaces into a color, from none at `start` to all of it at `end`. Off unless
    called. Use the `km/clear` color to fade into the sky.
- **Drawing**:
  - `(km/draw-mesh mesh transform [r g b [a]])` draws one copy, its colors multiplied by the tint.
  - `(km/draw-meshes mesh copies)` draws many in one call. `copies` is a list or vector of transforms, each optionally
    followed, in the same list, by all four of `r g b a`. A list built once can be passed every frame; that is the
    fastest way to draw things that do not move.
  - A transform is 3, 6, 9, or 12 numbers: `x y z`, then `yaw pitch roll` (about Y, X, and Z), then `sx sy sz`; or the
    12 numbers of a 3x4 matrix, row by row, with the position in the last column.

Positions of the camera and copies keep double precision and are made relative to the camera before anything is
rounded, so a world can be many thousands of kilometers wide: keep the numbers inside a mesh small and put the distance
in the transform. Depth stays accurate from 1 cm in front of the camera, where surfaces are cut off, to the horizon.

A copy is see-through when its tint, or any vertex color of its mesh, has alpha below 255. See-through copies are drawn
after all solid ones, from far to near by their positions, and do not hide each other. Alpha in a texture counts only in
a see-through copy; a tint alpha of 254 is enough to turn it on.

`bazel run --config=release //benchmarks:komodo_mesh` reports the frame rate for 3,000 copies and 204,000 triangles.

## Worlds

`(import (komodo world))` gives a cartridge a grid world it can load, save, and hand to the editor. Cells are bytes in
named layers. Entities have continuous positions, where `(2.5 3.5)` is the middle of cell `(2 3)`.

```scheme
(define w (make-world 64 64 '((ground . #\.) (height . #\0)))) ; each layer and the character that fills it
(world-cell-set! w 'ground 3 4 (char->integer #\#))
(world-add-entity! w 'goblin 10.5 8.5 0.0 90.0 '((hp . 10) (name . "Bob")))
(world-save w "level.dron")
```

- **World**: `(make-world width height layers)`, `(world-load path)`, `(world-save w path)`, `(world->string w)`,
  `(string->world text)`, `(world-width w)`, `(world-height w)`. A side is at most 32,768 cells. `.dron` paths are
  text and `.dronb` paths are binary, as in `(summa dron)`.
- **Cells**: `(world-cell w layer x y)` returns a byte, or `#f` outside the world. `(world-cell-set! w layer x y byte)`.
  `(world-layer w layer)` is the layer's own bytevector, row by row, for loops that read many cells. Fetch it again each
  frame, because loading replaces it, and call `(world-touch! w)` after writing to it.
- **Entities**: `(world-entities w)` is a vector. `(world-entity w id)`, `(world-add-entity! w kind x y z angle props)`,
  `(world-put-entity! w entity)`, `(world-remove-entity! w id)`. Read one with `entity-id`, `entity-kind`, `entity-x`,
  `entity-y`, `entity-z`, `entity-angle`, `entity-props`, and `(entity-prop e name [default])`. Entities are not changed
  in place: `(entity-with e 'x 2.5 'angle 90)` and `(entity-with-prop e 'hp 3)` return a copy to put back.
- **Angles** are in degrees. 0 faces +x and 90 faces +y, which is down the map.
- `(world-revision w)` grows with every change, so a game knows when to rebuild what it draws from the world.

In a file, each row of a layer is a string with one character per cell. A cell's byte is its character's code, up to
U+00FF.

```lisp
^World {
  :width 6
  :height 5
  :layers {
    :ground (
      "######"
      "#....#"
      "#..~.#"
      "#....#"
      "######"
    )
  }
  :entities (
    {
      :id 1
      :kind goblin
      :x 2.5
      :y 1.5
      :z 0.0
      :angle 90.0
      :props {
        :hp 10
        :name "Bob"
      }
    }
  )
}
```

A key the format does not define is an error, because saving would lose it. `:z`, `:angle`, `:props`, and `:entities`
may be left out.

## World Editor

`(import (komodo editor))` edits any such world inside the game. Describe the world, then draw the editor from `km-draw`
while it is open and leave the game's own update out. `komodo/cartridges/editor/main.scm` is a complete example.

```scheme
(define ed
  (make-editor w
    `((path . "level.dron")
      (layers (ground tiles (#\. "Grass" 96 150 84) (#\# "Wall" 120 120 120)) ; character, label, color
              (height heights #\0 #\9))                                      ; lowest and highest
      (kinds (goblin "Goblin" (200 70 60)
                     (hp number 10 0 100)              ; default, lowest, highest
                     (name text "Bob")
                     (mood choice calm angry asleep)   ; the first is the default
                     (boss switch #f)))
      (draw . ,draw-world)                             ; these three are for the fly view
      (screen->world . ,screen->world)
      (world->screen . ,world->screen))))

(define (editor) (km/console-close!) (editor-open! ed)) ; the console's (editor) command
(define (km-update dt) (unless (editor-open? ed) (update-game dt)))
(define (km-draw) (if (editor-open? ed) (editor-draw! ed) (draw-game)))
```

Every layer named must be in the world. Erasing writes a layer's first tile, or its lowest height. A tile color can have
an alpha, so an upper layer can show the ones under it. A height layer shows in the map view while it is selected.

The map view needs no drawing code. The fly view needs three procedures, and the Fly tab does nothing without them. A
camera is a list `(x y z yaw pitch)`, in cells and degrees, and pixels are window coordinates.

- `(draw camera)` draws the world.
- `(screen->world camera px py)` returns `(x y)` or `(x y z)`, or `#f` when nothing is under that pixel. The `z` becomes
  the height of an entity placed there.
- `(world->screen camera x y z)` returns `(px py)`, or `#f` when the point is behind the camera. It is given entity
  heights, so if those are above the ground, add the ground's height here and return 0 for `z` above.

| Input                          | Action                                                         |
| ------------------------------ | -------------------------------------------------------------- |
| `Tab`                          | Switch between the map and fly views                           |
| Right or middle drag           | Pan the map, or look around                                    |
| `W` `A` `S` `D`, arrows        | Pan the map, or fly where the camera looks. `Shift` is faster. |
| `Q` `E`                        | Zoom the map, or fly down and up                               |
| Wheel                          | Zoom at the pointer, or fly forward                            |
| `F`                            | Show the whole world                                           |
| `1` to `5`                     | Paint, erase, rectangle, raise, lower                          |
| `6` `7` `8`                    | Select and move, place, rotate                                 |
| `[` `]`                        | Brush size                                                     |
| `G`                            | Snap to cells, and to 15 degrees when rotating                 |
| `Ctrl`+`D`, `Delete`           | Duplicate or delete the selected entity                        |
| `Ctrl`+`Z`, `Ctrl`+`Shift`+`Z` | Undo, redo                                                     |
| `Ctrl`+`S`                     | Save                                                           |
| `Escape`                       | Cancel the stroke or drag, or clear the selection              |

`Command` works in place of `Ctrl`. Raising and lowering change a cell once per stroke, however often the brush passes.

A `*` in the title marks unsaved changes. Closing the editor keeps them and the undo history. Loading is a step that undo
takes back. Export writes text beside the file: `level.dron` for `level.dronb`, and `level-export.dron` for `level.dron`.

- `(editor-open! ed)`, `(editor-close! ed)`, `(editor-open? ed)`, `(editor-draw! ed)`
- `(editor-undo! ed)`, `(editor-redo! ed)`, `(editor-can-undo? ed)`, `(editor-can-redo? ed)`, `(editor-dirty? ed)`
- `(editor-save! ed [path])`, `(editor-load! ed [path])`, and `(editor-export! ed [path])` return `#t`, or `#f` with the
  reason in `(editor-message ed)`.
- `(editor-world ed)`, `(editor-view ed)`, `(editor-camera ed)`, `(editor-tool ed)`, `(editor-selected ed)`,
  `(editor-path ed)`

Undo expects the world to change only through the editor while there are steps to undo.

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
