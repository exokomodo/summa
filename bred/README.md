# Bred — Graphical Emacs x Scheme Environment

C23 + `summa/scheme` daily-driver Emacs-inspired editor rendered via Komodo (`//komodo:core` and
`//komodo:sdl3`).

## Features

- Multi-buffer line-array editor (`*scratch*`, `*messages*`, `*help*`, `*buffers*`, `*repl*`, file
  buffers) with delta undo/redo (`C-/`, `C-_`, `C-?`, `M-_`, `Cmd-z`, `Cmd-S-z`) and pause/word
  coalescing.
- Binary split-tree window management (`C-x 2`, `C-x 3`, `C-x 0`, `C-x 1`, `C-x o`, `C-x ^/{/}/+`)
  with per-pane cursors and outline inactive cursors.
- Language major modes and stateful multi-line syntax highlighting (Scheme, C/C23, Daybreak, DRON,
  Markdown, Bazel) with `show-paren-mode` and dark/light themes (`M-x theme-toggle`).
- Incremental search (`C-s`, `C-r`), query-replace (`M-%`), `M-g g` (`goto-line`), minibuffer Tab
  completion and history, mark/region/32-entry kill ring (`C-SPC`, `C-w`, `M-w`, `C-y`, `M-y`, `M-;`,
  OS clipboard), and mouse support (click, double/triple click, drag select, wheel hover scroll,
  split divider drag).
- Interactive `*repl*` buffer (`M-x repl`) and live Scheme customization loaded from disk
  (`bred/lisp/*.scm`, `~/.config/bred/init.scm`, `~/.bred.scm`, `--init`, `-q`, `M-x reload-init`,
  and hygienic `defcmd` macros).
- Built-in bitmap font with zoom scaling (`C-x C-+/C--/C-0`) or optional TrueType font atlas via
  `--font PATH --font-size N`.

## Quick Start

```sh
# Launch graphical window or open files directly
bazel run //bred:bred
bazel run //bred:bred -- file.scm other.c

# Launch with custom TrueType font
bazel run //bred:bred -- --font /System/Library/Fonts/Supplemental/Andale\ Mono.ttf --font-size 18

# Skip user init or load a custom init file
bazel run //bred:bred -- -q --headless --split-right --eval "(fact 6)" --capture /tmp/bred.png
bazel run //bred:bred -- --init ~/.config/bred/init.scm file.scm

# Run tests
bazel test //bred/...
```

## Keybindings

| Chord                                   | Command                        | Purpose                             |
| --------------------------------------- | ------------------------------ | ----------------------------------- |
| `C-h ?` / `F1`                          | `help-menu`                    | Open categorized help reference     |
| `C-h b` / `k` / `f` / `a`               | `describe-*` / `apropos`       | Inspect bindings and commands       |
| `C-x C-e`                               | `eval-last-sexp`               | Evaluate Scheme s-expr before point |
| `M-x repl`                              | `repl`                         | Open interactive `*repl*` buffer    |
| `M-x reload-init`                       | `reload-init`                  | Reload `bred/lisp/` and user init   |
| `C-s` / `C-r`                           | `isearch-forward` / `backward` | Incremental search with highlights  |
| `M-%`                                   | `query-replace`                | Interactive search & replace        |
| `M-g g`                                 | `goto-line`                    | Jump to 1-based line number         |
| `C-x 2` / `3` / `0` / `1` / `o`         | Split tree windows             | Split, close, or cycle panes        |
| `C-SPC` / `C-w` / `M-w` / `C-y` / `M-y` | Mark & kill ring               | Select, cut/copy, yank & cycle      |
| `C-/` / `C-?`                           | `undo` / `redo`                | Delta undo and redo                 |

## Disk Scheme Runtime & Customization

On startup, Bred resolves `bred/lisp/` on disk (`BRED_LISP_DIR`, runfiles, executable-relative, or
workspace root) and loads `init.scm`, which modularly loads `helpers.scm`, `theme.scm`, `modes.scm`,
`commands.scm`, `keybindings.scm`, and `scratch.scm` via `(bred/load-file ...)`. User configuration
is loaded automatically from `~/.config/bred/init.scm` or `~/.bred.scm` unless `-q` is passed.

Typed Scheme primitives include `defcmd`, `bred/point-line`, `bred/point-col`, `bred/line-count`,
`bred/buffer-list`, `bred/region-active?`, `bred/region-text`, `bred/replace-region!`,
`bred/bind-key!`, `bred/define-command!`, `bred/set-theme-color!`, `bred/load-file`,
`bred/reload-init!`, and hooks (`after-save-hook`, `find-file-hook`, `mode-hook`) via
`bred/add-hook!`.
