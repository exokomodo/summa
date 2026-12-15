# Bred — Graphical Emacs x Scheme Environment

C23 + `summa/scheme` daily-driver Emacs-inspired editor rendered via Komodo (`//komodo:core` and
`//komodo:sdl3`).

## Features

- Multi-buffer line-array editor (`*scratch*`, `*messages*`, `*help*`, `*buffers*`, `*repl*`, `*dired*`,
  `*grep*`, `*compilation*`, file buffers) with delta undo/redo (`C-/`, `C-_`, `C-?`, `M-_`, `Cmd-z`,
  `Cmd-S-z`, `Cmd-y`) and pause/word coalescing.
- Directory browser (`C-x d` / `M-x dired`) with permissions/type/size formatting, navigation (`n`/`p`),
  open/descend (`RET`), parent (`^`), refresh (`g`), mkdir (`+`), and delete (`D` with confirmation), plus
  live fuzzy project file finder (`C-x p f` / `M-x project-find-file`) skipping `.git` and `bazel-*`.
- Project search (`M-x grep`) and compilation runner (`M-x compile`) capturing stdout/stderr into
  read-only `*grep*` / `*compilation*` buffers with diagnostic parsing, inline gutter markers and line
  highlights, echo on point hover, and jump-to-error (`RET`, ``C-x ` ``, `M-n`, `M-p`).
- Cross-project symbol index (`C`/`H`, Scheme, Daybreak, Markdown) powering `M-.` (`xref-find-definitions`)
  with popup disambiguation, `M-,` (`xref-pop-marker-stack`), and `C-c i` / `M-x imenu` fuzzy buffer
  symbol navigation.
- Keyboard macros (`C-x (`, `C-x )`, `C-x e` with `C-u N` repeat counts and clean error/bell abort),
  column rectangle editing (`C-x r k`, `C-x r y`, `C-x r t`), and Emacs registers (`C-x r SPC`, `C-x r j`,
  `C-x r s`, `C-x r i`).
- Binary split-tree window management (`C-x 2`, `C-x 3`, `C-x 0`, `C-x 1`, `C-x o`, `C-x ^/{/}/+`)
  with per-pane cursors and outline inactive cursors.
- Language major modes and stateful multi-line syntax highlighting (Scheme, C/C23, Daybreak, DRON,
  Markdown, Bazel) with `show-paren-mode`, smart mode-aware `TAB` indentation (`indent-for-tab-command`),
  and dark/light themes (`M-x theme-toggle`).
- Incremental search (`C-s`, `C-r`, `Cmd-f`), clickable `*occur*` search (`M-s o` / `M-x occur`), query-replace
  (`M-%`), `M-g g` (`goto-line`), dynamic abbreviation completion (`M-/` `dabbrev-expand`), minibuffer Tab
  completion, history, and OS clipboard shortcuts (`Cmd-c`/`v`/`x`/`a`), mark/region/32-entry kill ring
  (`C-SPC`, `C-w`, `M-w`, `C-y`, `M-y`, `M-;`, OS clipboard, selection replacement on typing/delete/paste),
  common OS shortcuts (`Cmd-c`/`v`/`x`/`a`/`s`/`z`/`y`/`f`/`o`/`p`/`w`/`q`, `Cmd-Arrows`), and mouse
  support (click, double/triple click, drag select, wheel hover scroll, split divider drag).
- Interactive `*repl*` buffer (`M-x repl`) and live Scheme customization loaded from disk
  (`bred/lisp/*.scm`, R7RS `.sld` libraries in `bred/lisp/` and `~/.bred/lib`, including `(bred core)`,
  `(bred helpers)`, and R7RS-large powered `(bred extras)` commands: `sort-lines`,
  `delete-duplicate-lines`, `count-words`, `regex-occur`).
- Crisp system monospace TrueType font auto-loaded by default in windowed mode (override with
  `--font PATH --font-size N` or opt out with `--bitmap-font`), built-in 5x7 bitmap font for headless mode,
  and live zoom scaling with dynamic TTF rebaking (`Cmd-+`/`=`/`-`/`0`, `C-+`/`=`/`-`/`0`,
  `C-x C-+/C--/C-0`).

## Quick Start

```sh
# Launch graphical window or open files directly
bazel run //bred:bred
bazel run //bred:bred -- file.scm other.c

# Launch with custom TrueType font or built-in bitmap font
bazel run //bred:bred -- --font /System/Library/Fonts/Supplemental/Andale\ Mono.ttf --font-size 18
bazel run //bred:bred -- --bitmap-font

# Skip user init or load a custom init file
bazel run //bred:bred -- -q --headless --split-right --eval "(fact 6)" --capture /tmp/bred.png
bazel run //bred:bred -- --init ~/.config/bred/init.scm file.scm

# Run tests
bazel test //bred/...
```

## Keybindings

| Chord                                        | Command                        | Purpose                                    |
| -------------------------------------------- | ------------------------------ | ------------------------------------------ |
| `C-h ?` / `F1`                               | `help-menu`                    | Open categorized help reference            |
| `C-h b` / `k` / `f` / `a`                    | `describe-*` / `apropos`       | Inspect bindings and commands              |
| `C-x d`                                      | `dired`                        | Browse directory (`n`/`p`/`^`/`+`/`D`)     |
| `C-x p f` / `Cmd-p`                          | `project-find-file`            | Fuzzy find file under workspace root       |
| `M-x grep`                                   | `grep`                         | Search project text files into `*grep*`    |
| `M-x compile`                                | `compile`                      | Run shell build command into buffer        |
| ``C-x ` ``                                   | `next-error`                   | Jump to next grep/compile diagnostic       |
| `M-n` / `M-p`                                | `next-error-in-file` / `prev`  | Cycle inline diagnostics cleanly           |
| `M-.` / `M-,`                                | `xref-find-definitions` / `pop`| Jump to symbol definition and return       |
| `C-c i` / `M-x imenu`                        | `imenu`                        | Fuzzy jump to symbol in current buffer     |
| `M-/`                                        | `dabbrev-expand`               | Cycle completions across open buffers      |
| `M-s o` / `M-x occur`                        | `occur`                        | List clickable line matches in `*occur*`   |
| `TAB`                                        | `indent-for-tab-command`       | Smart indent (C/C23, Scheme, region)       |
| `C-x r SPC` / `j` / `s` / `i`                | Register commands              | Save/jump point and copy/insert text       |
| `C-x (` / `C-x )` / `C-x e`                  | `kmacro-*`                     | Record, end, and replay macro (`C-u`)      |
| `C-x r k` / `y` / `t`                        | `*-rectangle`                  | Kill, yank, or replace column text         |
| `C-x C-e`                                    | `eval-last-sexp`               | Evaluate Scheme s-expr before point        |
| `M-x repl`                                   | `repl`                         | Open interactive `*repl*` buffer           |
| `M-x reload-init`                            | `reload-init`                  | Reload `bred/lisp/` and user init          |
| `C-s` / `C-r` / `Cmd-f`                      | `isearch-forward` / `backward` | Incremental search with highlights         |
| `M-%`                                        | `query-replace`                | Interactive search & replace               |
| `M-g g`                                      | `goto-line`                    | Jump to 1-based line number                |
| `C-x 2` / `3` / `0` / `1` / `o`              | Split tree windows             | Split, close, or cycle panes               |
| `C-SPC` / `C-w` / `M-w` / `C-y` / `M-y`      | Mark & kill ring               | Select, cut/copy, yank & cycle             |
| `Cmd-a` / `Cmd-c` / `Cmd-x` / `Cmd-v`        | OS select / clipboard          | Select all, copy, cut, paste (also mini)   |
| `Cmd-o` / `Cmd-s` / `Cmd-w` / `Cmd-q`        | File & buffer shortcuts        | Open file, save, kill buffer, quit Bred    |
| `Cmd-Left` / `Right` / `Up` / `Down`         | OS navigation                  | Line start/end and buffer start/end        |
| `C-/` / `C-?` / `Cmd-z` / `Cmd-S-z` / `Cmd-y`| `undo` / `redo`                | Delta undo and redo                        |
| `Cmd-+`/`=`/`-`/`0`, `C-+`/`=`/`-`/`0`       | `text-scale-*`                 | Zoom font scale & rebake active TTF        |

## Disk Scheme Runtime & Customization

On startup, Bred resolves `bred/lisp/` on disk (`BRED_LISP_DIR`, runfiles, executable-relative, or
workspace root), registers `bred/lisp/` (with runfiles fallbacks) and `$HOME/.bred/lib` as R7RS `.sld`
library search paths via `km_cartridge_add_library_path`, and loads `init.scm`. `init.scm` modularly
loads `helpers.scm`, `theme.scm`, `modes.scm`, `commands.scm`, `keybindings.scm`, and `scratch.scm` via
`(bred/load-file ...)`. User configuration is loaded automatically from `~/.config/bred/init.scm` or
`~/.bred.scm` unless `-q` is passed.

### R7RS `.sld` Modules (`(bred core)`, `(bred helpers)`, `(bred extras)`)

Both `init.scm`, `*scratch*`, `*repl*`, and user `.sld` packages under `~/.bred/lib/` can `(import ...)`
R7RS libraries seamlessly:

- `(bred core)` — native host library exposing Bred's `bred/*` primitives inside isolated R7RS
  `define-library` definitions.
- `(bred helpers)` (defined in `bred/lisp/bred/helpers.sld`) — reusable helpers built on `(scheme base)`
  and `(bred core)`: `bred/status!`, `bred/bind-keys!`, `bred/on-hook!`, `bred/define-simple-command!`,
  and `bred/buffer-summary`.
- `(bred extras)` (defined in `bred/lisp/bred/extras.sld`) — R7RS-large commands powered by
  `(scheme sort)`, `(scheme comparator)`, `(scheme set)`, and `(scheme regex)`: `sort-lines`,
  `delete-duplicate-lines`, `count-words`, and `regex-occur`.

Typed Scheme primitives include `defcmd`, `bred/point-line`, `bred/point-col`, `bred/line-count`,
`bred/buffer-list`, `bred/region-active?`, `bred/region-text`, `bred/replace-region!`,
`bred/bind-key!`, `bred/define-command!`, `bred/set-theme-color!`, `bred/load-file`,
`bred/reload-init!`, and hooks (`after-save-hook`, `find-file-hook`, `mode-hook`) via
`bred/add-hook!`.
