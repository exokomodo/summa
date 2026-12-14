# Bred — Graphical Emacs x Scheme Environment

Bootstrapped C23 + `summa/scheme` mini-Emacs rendered via Komodo (`//komodo:core` and `//komodo:sdl3`), with
Scheme-driven command dispatch and keymaps.

## Features

- Multi-buffer line-array editor (`*scratch*`, `*messages*`, file buffers) with undo snapshots and kill ring.
- Split panes (`C-x 2`, `C-x 3`, `C-x 1`, `C-x o`) with scissor-clipped viewports and Emacs modelines.
- Hygienic `defcmd` macro + `*bred-commands*` + `*bred-keymap*` in [`bred/lisp/init.scm`](lisp/init.scm), including
  `describe-bindings` (`C-x h`), `word-count` (`C-x w`), and runtime key rebinding via `(bred/bind-key! spec cmd)`.
- Live `summa/scheme` evaluation at point (`C-x C-e`) and buffer-wide (`M-x eval-buffer`).
- Built-in 5x7 bitmap font or optional TrueType font atlas via `--font PATH --font-size N`.
- SDL3 GPU window rendering plus deterministic `--headless --capture out.png` testing.

## Quick Start

```sh
# Launch graphical window
bazel run //bred:bred

# Launch with custom TrueType font
bazel run //bred:bred -- --font /System/Library/Fonts/Supplemental/Andale\ Mono.ttf --font-size 18

# Headless render smoke test
bazel run //bred:bred -- --headless --split-v --eval "(fact 6)" --capture /tmp/bred.png

# Run tests
bazel test //bred/...
```
