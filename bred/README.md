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
- File tree sidebar (`M-x file-tree`), a docked `*file-tree*` explorer rooted at the project root: expand and
  collapse directories inline (`RET`/`TAB`/click, `l`/`h`), open files in the editing window or a split (`|`/`-`),
  reveal the current file (`R`), create (`a` file, `A`/`+` directory), rename (`r`), delete (`d`, with confirmation),
  refresh (`g`), show dotfiles and `.gitignore`'d entries (`.`/`H`), and change the root (`C`, `^` up). Written in
  Scheme in `bred/lisp/file-tree.scm`.
- Project search (`M-x grep`) and compilation runner (`M-x compile`) capturing stdout/stderr into
  read-only `*grep*` / `*compilation*` buffers with diagnostic parsing, inline gutter markers and line
  highlights, echo on point hover, and jump-to-error (`RET`, ``C-x ` ``, `M-n`, `M-p`). Dired, grep, compile,
  occur, and the project commands are written in Scheme (`bred/lisp/project.scm`, `bred/lisp/bred/results.sld`,
  `bred/lisp/bred/compile.sld`, `bred/lisp/bred/occur.sld`).
- Cross-project symbol index (`C`/`H`, Scheme, Daybreak, Markdown) powering `M-.` (`xref-find-definitions`)
  with popup disambiguation, `M-,` (`xref-pop-marker-stack`), and `C-c i` / `M-x imenu` fuzzy buffer
  symbol navigation.
- Non-blocking `*shell*` (`M-x shell`, with history, `cd`, and `C-c C-c` interrupt), `M-&`
  (`async-shell-command`), and a fuzzy Makefile target picker (`C-c m r`, `C-c m c`, `C-c m v`).
- Keyboard macros (`C-x (`, `C-x )`, `C-x e` with `C-u N` repeat counts and clean error/bell abort),
  column rectangle editing (`C-x r k`, `C-x r y`, `C-x r t`), and Emacs registers (`C-x r SPC`, `C-x r j`,
  `C-x r s`, `C-x r i`).
- Binary split-tree window management (`C-x 2`, `C-x 3`, `C-x 0`, `C-x 1`, `C-x o`, `C-x ^/{/}/+`)
  with per-pane cursors and outline inactive cursors.
- Workspace profiles: save the open buffers and window layout for a directory (`M-x profile-save-for-directory`)
  and Bred restores them when started there, or save named profiles (`profile-save`, `profile-load`,
  `profile-delete`, `profile-list`) and pick a global default for directories without one (`profile-set-default`,
  `profile-clear-default`). Stored as plain data in `~/.config/bred/profiles/`; see
  [Workspace profiles](lisp/EXTENDING.md#workspace-profiles).
- 19 built-in major modes (Fundamental, Scheme, C/C23, Daybreak, DRON, Markdown, Bazel, Clojure, Rust, Go, TypeScript,
  JavaScript, HTML, CSS, JSON, YAML, TOML, Shell, Makefile) with stateful multi-line syntax highlighting defined in
  Scheme (one file per language in [`lisp/modes/`](lisp/modes/)),
  `show-paren-mode`, smart mode-aware `TAB` indentation (`indent-for-tab-command`), and dark/light themes
  (`M-x theme-toggle`). Extensions add modes with their own highlighters, faces, text properties, and overlays from
  Scheme; see [EXTENDING.md](lisp/EXTENDING.md).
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

# Restore the profile saved for a directory, then open a file on top of it
bazel run //bred:bred -- ~/src/app ~/src/app/main.c

# Skip user init (and profiles) or load a custom init file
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
| `M-x file-tree`                              | `file-tree`                    | Toggle the docked file tree sidebar        |
| `M-x grep`                                   | `grep`                         | Search project text files into `*grep*`    |
| `M-x compile`                                | `compile`                      | Run shell build command into buffer        |
| ``C-x ` ``                                   | `next-error`                   | Jump to next grep/compile diagnostic       |
| `M-n` / `M-p`                                | `next-error-in-file` / `prev`  | Cycle inline diagnostics cleanly           |
| `M-.` / `M-,`                                | `xref-find-definitions` / `pop`| Jump to symbol definition and return       |
| `C-c i` / `M-x imenu`                        | `imenu`                        | Fuzzy jump to symbol in current buffer     |
| `M-/`                                        | `dabbrev-expand`               | Cycle completions across open buffers      |
| `M-s o` / `M-x occur`                        | `occur`                        | List clickable line matches in `*occur*`   |
| `M-x bible`                                  | `bible`                        | Open USFM Bible reader & parallel panes    |
| `M-x shell` / `M-&`                          | `shell` / `async-shell-command`| Run shell commands without blocking        |
| `C-c m r` / `c` / `v`                        | `make-run` / `make-set-*`      | Pick a Makefile target, compile, or var    |
| `TAB`                                        | `indent-for-tab-command`       | Smart indent (C/C23, Scheme, region)       |
| `S-TAB`                                      | `dedent-line-or-region`        | Dedent current line or selected region     |
| `C-x r SPC` / `j` / `s` / `i`                | Register commands              | Save/jump point and copy/insert text       |
| `C-x (` / `C-x )` / `C-x e`                  | `kmacro-*`                     | Record, end, and replay macro (`C-u`)      |
| `C-x r k` / `y` / `t`                        | `*-rectangle`                  | Kill, yank, or replace column text         |
| `C-x C-e`                                    | `eval-last-sexp`               | Evaluate Scheme s-expr before point        |
| `M-:`                                        | `eval-expression`              | Evaluate a minibuffer Scheme expression    |
| `M-x repl`                                   | `repl`                         | Open interactive `*repl*` buffer           |
| `M-x reload-init`                            | `reload-init`                  | Reload `bred/lisp/` and user init          |
| `C-s` / `C-r` / `Cmd-f`                      | `isearch-forward` / `backward` | Incremental search with highlights         |
| `M-%`                                        | `query-replace`                | Interactive search & replace               |
| `M-g g`                                      | `goto-line`                    | Jump to 1-based line number                |
| `C-x 2` / `3` / `0` / `1` / `o`              | Split tree windows             | Split, close, or cycle panes               |
| `C-SPC` / `C-w` / `M-w` / `C-y` / `M-y`      | Mark & kill ring               | Select, cut/copy, yank & cycle             |
| `Cmd-a` / `Cmd-c` / `Cmd-x` / `Cmd-v`        | OS select / clipboard          | Select all, copy, cut, paste (also mini)   |
| `Cmd-o` / `Cmd-s` / `Cmd-w` / `Cmd-q`        | File & buffer shortcuts        | Open file, save, close buffer, quit Bred   |
| `Cmd-Left` / `Right` / `Up` / `Down`         | OS navigation                  | Line start/end and buffer start/end        |
| `C-/` / `C-?` / `Cmd-z` / `Cmd-S-z` / `Cmd-y`| `undo` / `redo`                | Delta undo and redo                        |
| `Cmd-+`/`=`/`-`/`0`, `C-+`/`=`/`-`/`0`       | `text-scale-*`                 | Zoom font scale & rebake active TTF        |

## Disk Scheme Runtime & Customization

On startup, Bred resolves `bred/lisp/` on disk (`BRED_LISP_DIR`, runfiles, executable-relative, or
workspace root), registers `bred/lisp/` (with runfiles fallbacks) and `$HOME/.bred/lib` as R7RS `.sld`
library search paths via `km_cartridge_add_library_path`, and loads `init.scm`. `init.scm` modularly
loads `helpers.scm`, `theme.scm`, `modes.scm`, the built-in language modes in `modes/<lang>.scm`, `commands.scm`,
`keybindings.scm`, and `scratch.scm` via `(bred/load-file ...)`. User configuration is loaded automatically from
`~/.config/bred/init.scm` or `~/.bred.scm` unless `-q` is passed, followed by the [extensions](#extensions) directory
and the [workspace profile](lisp/EXTENDING.md#workspace-profiles) for the directory.

### R7RS `.sld` Modules (`(bred core)`, `(bred helpers)`, `(bred extras)`, `(bred panel)`)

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
- `(bred results)` (defined in `bred/lisp/bred/results.sld`) — the location lists behind `RET`, `next-error`,
  and `previous-error` in `*grep*`, `*compilation*`, and `*occur*`.
- `(bred panel)` (defined in `bred/lisp/bred/panel.sld`) — `bred/open-panel!` shows clickable entries in a
  docked side window; `buffer-panel` is built on it.
- `(bred edit)`, `(bred occur)`, `(bred xref)`, `(bred make)`, and `(bred shell)` — the editor features listed in
  [What stays in C](#what-stays-in-c) as written in Scheme, with `(bred text)` for byte-column string helpers.
- `(summa ...)` — every summa binding, such as `(summa json)`, `(summa http client)`, and `(summa regex)`. See
  [Summa libraries](lisp/EXTENDING.md#summa-libraries).

See [`lisp/EXTENDING.md`](lisp/EXTENDING.md) for how to write an extension: commands, key bindings, hooks,
reloading, worked examples, and a reference for every `bred/*` and `dbg/*` primitive.

### Defining Commands & Hooks

`bred/define-command!` takes a name, a procedure of no arguments, and optionally a doc string, a
category, and either whether the command prompts for input or a list of its prompts. The command
shows up in `M-x`, `help-menu`, `describe-command`, and `apropos-command` like a built-in one, and
defining the same name again replaces it in place.

```scheme
(let ((runs 0))
  (bred/define-command! "count-runs"
    (lambda ()
      (set! runs (+ runs 1))
      (bred/message! (number->string runs)))
    "Count how often this command ran" ; doc
    "My Tools"                         ; category (default "Scheme")
    #f))                               ; prompts for input? (default #f)

(define (announce-save) (bred/message! "saved"))
(bred/add-hook! "after-save-hook" announce-save)
(bred/remove-hook! "after-save-hook" announce-save) ; matched by eq?
```

`(defcmd "name" body ...)` is shorthand for a command without a doc string. Both functions still
accept an expression string in place of the procedure. An error raised by a command or hook is
reported in the echo area; a hook or repeating timer that fails three times in a row is removed.
`reload-init` replaces the hooks and timers that init files added earlier and keeps the others.

There are hooks for commands, edits, saving, buffer switches, window changes, and exit, each global
or local to one buffer. `bred/run-at-time` and `bred/run-with-idle-timer` run a procedure later. See
[Hooks](lisp/EXTENDING.md#hooks) and [Timers](lisp/EXTENDING.md#timers).

Two procedures describe the running editor as association lists:

```scheme
(car (bred/list-commands))
;; => ((name . "forward-char") (doc . "Move cursor forward one character")
;;     (category . "Navigation") (keys "C-f" "Right") (prompts . #f) (scheme . #f))
(car (bred/list-bindings))
;; => ((key . "C-f") (command . "forward-char"))
```

`prompts` is true when a command may wait for input before it finishes, or the list of prompts it
declared. The guide covers [prompting for input](lisp/EXTENDING.md#prompts).

### Defining Modes

`bred/define-mode!` and `bred/define-minor-mode!` add modes with their own keymaps, enter and exit procedures, and (for
major modes) file name patterns and shebangs. Keys are looked up in the buffer's minor modes, then its major mode and
that mode's parents, then the global keymap. `bred/create-special-buffer!` makes a read-only buffer that a procedure
fills and `M-x revert-buffer` refreshes. See "Modes" in [`lisp/EXTENDING.md`](lisp/EXTENDING.md).

### Running Programs

`bred/process-run` runs a program and waits for its result; `bred/process-start` runs one in the
background and hands its output to Scheme callbacks. Both take a list of strings and use no shell. See
"Processes" in [`lisp/EXTENDING.md`](lisp/EXTENDING.md).

### HTTP Requests

`(import (bred http))` gives Scheme `http-request` and `http-stream`, which run in the background and hand responses or
Server-Sent Events to callbacks. `https://` URLs need `curl`. See
[HTTP requests](lisp/EXTENDING.md#http-requests) in the guide.

### Extensions

Every `NAME.scm` and `NAME/main.scm` in `~/.config/bred/extensions/` is loaded at startup and reloaded when it changes on
disk. See [Extensions](lisp/EXTENDING.md#extensions) in the guide.

## What stays in C

The C core is buffer storage and undo, rendering, input decoding, the window tree, the Scheme bridge, subprocess
and timer plumbing, and the highlighter rule engine. Everything else belongs in Scheme under `bred/lisp/`. Moving
make, shell, xref and imenu, occur, dabbrev, registers, rectangles, smart indentation, `goto-line`, `load-file`,
the extension commands, the transient project directory, and the 19 mode commands to Scheme took `bred/src/*.c` from
52879 lines to 47587; dired, grep, compile, occur, and `project-find-file` then took it to 45983.

Every command still registered in C (`REGS[]` in `src/bred_editor.c`), and why:

| Category        | Commands                                                                                                                                                                                                                                                                                                                                                                                                                                                                              | Why it stays in C                                                                                                                      |
| --------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- | -------------------------------------------------------------------------------------------------------------------------------------- |
| Navigation      | `forward-char`, `backward-char`, `next-line`, `previous-line`, `move-beginning-of-line`, `move-end-of-line`, `beginning-of-buffer`, `end-of-buffer`, `forward-word`, `backward-word`, `forward-sexp`, `backward-sexp`, `scroll-up-command`, `scroll-down-command`, `recenter-top-bottom`                                                                                                                                                                                              | Hot path: runs on every key, with goal columns, wrapping, and scrolling held in pane state                                             |
| Selection       | `shift-forward-char`, `shift-backward-char`, `shift-next-line`, `shift-previous-line`, `shift-move-bol`, `shift-move-eol`, `set-mark-command`, `exchange-point-and-mark`, `mark-whole-buffer`                                                                                                                                                                                                                                                                                         | Hot path; the mark is pane state that rendering reads                                                                                  |
| Editing         | `delete-char`, `backward-delete-char`, `kill-line`, `kill-region`, `kill-ring-save`, `kill-word`, `backward-kill-word`, `kill-sexp`, `yank`, `yank-pop`, `comment-dwim`, `newline`, `open-line`, `undo`, `redo`                                                                                                                                                                                                                                                                       | Buffer storage and undo: per-key edits, undo grouping, the kill ring, and the OS clipboard                                             |
| Windows         | `split-window-below`, `split-below`, `split-window-right`, `split-right`, `delete-window`, `delete-other-windows`, `other-window`, `enlarge-window`, `shrink-window`, `enlarge-window-horizontally`, `shrink-window-horizontally`, `balance-windows`, `swap-window`, `rotate-window`, `transpose-frame`, `windmove-left`, `windmove-right`, `windmove-up`, `windmove-down`, `windmove-default-keybindings`                                                                            | Window tree                                                                                                                            |
| Buffers & Files | `find-file`, `switch-to-buffer`, `next-tab`, `previous-tab`, `close-tab`, `toggle-tab-bar`, `kill-buffer`, `save-buffer`, `write-file`, `revert-buffer`, `read-only-mode`, `save-buffers-kill-terminal`, `quit-window`                                                                                                                                                                                                                                                                | Buffer storage: the buffer table, file I/O, unsaved-change prompts, and the tab bar                                                    |
| Buffers & Files | `list-buffers`                                                                                                                                                                                                                                                                                                                                                                                                                                                                        | The `*buffers*` list is drawn and keyed in C                                                                                           |
| Project & Build | `next-error-in-file`, `previous-error-in-file`                                                                                                                                                                                                                                                                                                                                                                                                                                        | Step through the diagnostics store, which the gutter and the echo at point read in C                                                   |
| Project & Build | `term`, `ansi-term`                                                                                                                                                                                                                                                                                                                                                                                                                                                                   | Subprocess plumbing: a PTY and the terminal emulator kernel, redrawn per frame                                                         |
| Macros          | `universal-argument`, `kmacro-start-macro`, `kmacro-end-macro`, `kmacro-end-and-call-macro`                                                                                                                                                                                                                                                                                                                                                                                           | Input decoding: records and replays raw key events                                                                                     |
| Scheme          | `eval-last-sexp`, `eval-expression`, `eval-buffer`, `execute-extended-command`, `reload-init`, `list-extensions`, `repl`, `scheme-repl`                                                                                                                                                                                                                                                                                                                                               | The Scheme bridge itself                                                                                                               |
| Search          | `isearch-forward`, `isearch-backward`, `isearch-forward-regexp`, `isearch-backward-regexp`, `query-replace`, `query-replace-regexp`                                                                                                                                                                                                                                                                                                                                                   | Input decoding and rendering: a per-key search state with match highlighting                                                           |
| Help            | `help-menu`, `describe-bindings`, `describe-key`, `describe-command`, `apropos-command`                                                                                                                                                                                                                                                                                                                                                                                               | Read the C command and key tables; `describe-key` decodes the next key                                                                 |
| Help            | `theme-toggle`, `text-scale-increase`, `text-scale-decrease`, `text-scale-reset`, `toggle-word-wrap`                                                                                                                                                                                                                                                                                                                                                                                  | Rendering: theme colors, font rebaking, and line wrapping                                                                              |
| Help            | `keyboard-quit`                                                                                                                                                                                                                                                                                                                                                                                                                                                                       | Input decoding: cancels whatever key sequence, prompt, or search is in progress                                                        |
| Modes           | `show-paren-mode`                                                                                                                                                                                                                                                                                                                                                                                                                                                                     | Rendering and the highlighter: paren matching runs every frame; syntax modes are [#371](https://github.com/exokomodo/summa/issues/371) |
| Debugger        | `dbg-start`, `dbg-attach`, `dbg-continue`, `dbg-pause`, `dbg-step-over`, `dbg-step-into`, `dbg-step-out`, `dbg-restart`, `dbg-stop`, `dbg-toggle-breakpoint`, `dbg-bp-condition`, `dbg-add-watch`, `dbg-add-scheme-watch`, `dbg-eval`, `dbg-toggle-sidebar`, `dbg-toggle-sidebar-side`, `dbg-toggle-toolbar`, `dbg-console`, `dbg-output`, `dbg-mem-view`, `dbg-focus-sidebar`, `dbg-load-config`, `dbg-pair-array`, `dbg-unpair-array`, `dbg-clear-array-pairs`, `dbg-set-page-size` | Tracked in [#376](https://github.com/exokomodo/summa/issues/376)                                                                       |
| Git             | `bagit`, `bagit-status`, `bagit-refresh`, `bagit-log`, `bagit-diff`, `bagit-process`                                                                                                                                                                                                                                                                                                                                                                                                  | Tracked in [#372](https://github.com/exokomodo/summa/issues/372)                                                                       |
| Bible           | `bible`, `bible-goto`, `bible-translation`, `bible-add-translation`, `bible-link`, `bible-unlink`, `bible-download`, `bible-search`, `bible-load-local`                                                                                                                                                                                                                                                                                                                               | Tracked in [#373](https://github.com/exokomodo/summa/issues/373)                                                                       |

## Visual Debugger (GDB & LLDB)

Bred includes a zero-dependency, cross-platform visual debugger inspired by
[nakst/gf](https://github.com/nakst/gf) and VS Code:

- **Linux backends**: `gdb-mi` (default when `gdb` is installed) and `dap` (`gdb -i dap`).
- **macOS backends**: `dap` via `xcrun -f lldb-dap` (default when available) and `lldb-cli`
  fallback (`/usr/bin/lldb`).
- **Your own**: a backend can be written in Scheme and registered with `dbg/register-adapter!`, without recompiling;
  `gdb-mi`, `dap`, and `lldb-cli` are written that way. See "Debug adapters" in `lisp/EXTENDING.md`.
- **Headless / CI backend**: built-in `mock` backend for deterministic UI, Scheme watch,
  DRON, and MCP tests.

### Toolbar & Mouse Ergonomics

When a debug session starts, Bred docks a VS Code-style control bar along the top of the
editor viewport (auto-shown while active, toggleable via `M-x dbg-toggle-toolbar` /
`C-c d t`) with crisp vector icons for **Continue/Pause**, **Step Over**, **Step Into**,
**Step Out**, **Restart**, **Stop**, and **Toggle Sidebar**, plus a live status pill
showing `<backend> | <target> | <state>`.

- **Source gutter**: left-click toggles a breakpoint, `Shift`-click enables/disables it,
  and right-click opens the condition prompt (prefix `scm:` for a Scheme condition).
- **Inspector sidebar**: drag the vertical divider to resize (15%–60%), scroll with the
  mouse wheel, switch tabs (`Inspect`, `Regs`, `Mem`, `Disasm`, `Con`), expand/collapse
  struct locals, promote locals to watches (`+W`), cycle formats (`a`/`d`/`x`/`b`/`s`),
  jump to stack frames, and toggle/delete breakpoints.
- **Hover/point preview**: clicking an identifier while paused echoes its value.

### Debugger Keybindings

| Key / Chord          | Command                           | Action                                |
| -------------------- | --------------------------------- | ------------------------------------- |
| `F5` / `C-c d c`     | `dbg-continue`                    | Continue, pause, or launch target     |
| `F6` / `C-c d p`     | `dbg-pause`                       | Interrupt running target (`SIGINT`)   |
| `F9` / `C-c d b`     | `dbg-toggle-breakpoint`           | Toggle breakpoint at point            |
| `C-c d B`            | `dbg-bp-condition`                | Edit BP condition (`scm:` for Scheme) |
| `F10` / `C-c d n`    | `dbg-step-over`                   | Step over current source line         |
| `F11` / `C-c d i`    | `dbg-step-into`                   | Step into function call               |
| `S-F11` / `C-c d o`  | `dbg-step-out`                    | Step out of current function          |
| `C-S-F5` / `C-c d r` | `dbg-restart`                     | Restart current debug session         |
| `S-F5` / `C-c d k`   | `dbg-stop`                        | Stop and disconnect session           |
| `C-c d s` / `a`      | `dbg-start` / `attach`            | Launch binary or attach to PID        |
| `C-c d w` / `W`      | `dbg-add-watch` / `-scheme-watch` | Add native or Scheme watch            |
| `C-c d e`            | `dbg-eval`                        | Evaluate C or `scm:` expression       |
| `C-c d v` / `t`      | `dbg-toggle-sidebar` / `-toolbar` | Toggle sidebar or toolbar             |
| `C-c d g`            | `dbg-console`                     | Open interactive `*dbg-console*`      |

### Source Mapping

Debug paths (including Bazel `/proc/self/cwd/`, `execroot/_main/`, and `bazel-out/`
prefixes plus DWARF `comp_dir`) map bidirectionally to editable workspace buffers.
Register custom prefix rules in `.bred-debug.scm` or Scheme:

```scheme
(import (bred debug))
(dbg/add-source-map! "/build/remote/src" "/Users/me/repo/src")
```

### `(bred debug)` Scheme Watches & Config

Scheme watch expressions (`C-c d W` or `+Scm` in the sidebar) bind the active frame's
locals directly as typed R7RS values (numbers, booleans, strings, struct alists, vectors,
and pointer descriptors). Names that collide with Scheme special forms (`if`, `let`, `do`,
etc.) are never shadowed — reference them as `$name` or `(dbg/var "name")`.

```scheme
(import (bred debug))

;; Saved target preset & source map (.bred-debug.scm or ~/.config/bred/debug.scm)
(dbg/define-target! "demo" "./bazel-bin/demo" "--verbose" "auto")
(dbg/add-source-map! "/proc/self/cwd" ".")

;; Direct Scheme watch expressions evaluated on every stop or frame switch:
;;   (* vx vy)
;;   (dbg/field pos 'y)
;;   (+ $do (do ((i 0 (+ i 1))) ((= i 3) i)))

;; Custom type pretty-printer shown in the sidebar Locals tree
(dbg/register-printer!
  "Vec2"
  "(lambda (v)
     (string-append \"V(\" (number->string (dbg/field v 'x)) \", \"
                         (number->string (dbg/field v 'y)) \")\"))")
```

Conditional breakpoints accept Scheme predicates prefixed with `scm:` (for example,
`scm:(> counter 5)`). Load project config anytime with `M-x dbg-load-config` (also
auto-loaded on startup when `-q` is not passed).

### Studio Embedding & MCP Tools

When embedded inside `studio/`, Bred renders the toolbar and sidebar within its pane
bounds, appends `| dbg:<state>` to the pane status line, persists breakpoints/watches/
source maps/sidebar layout in DRON `BredSession`, and registers 15 MCP tools. `bred --mcp` serves the same 15 and
nothing else:

| Tool                    | Arguments                                         | Purpose                                         |
| ----------------------- | ------------------------------------------------- | ----------------------------------------------- |
| `bred/list_commands`    | optional `filter`                                 | Name, doc, category, keys, prompts per command  |
| `bred/run_command`      | `name`, optional `inputs`                         | Run any command as `M-x` would                  |
| `bred/describe_command` | `name`                                            | One command's full doc                          |
| `bred/list_buffers`     |                                                   | Open buffers with line counts                   |
| `bred/open_file`        | `path`                                            | Open a file                                     |
| `bred/get_text`         | optional `buffer`, `start_line`, `line_count`     | Read a buffer, or a range of its lines          |
| `bred/set_text`         | `text`, optional `buffer`                         | Replace a buffer's text                         |
| `bred/save`             | optional `path`                                   | Save the active buffer                          |
| `bred/eval_scheme`      | `expr`                                            | Evaluate Scheme in the editor                   |
| `bred/diagnostics`      |                                                   | Count diagnostics                               |
| `bred/extension_guide`  | optional `section`                                | Read `lisp/EXTENDING.md`, or one section        |
| `bred/write_extension`  | `path`, `text`                                    | Write a file in the extension directory         |
| `bred/reload_extension` | `name`                                            | Load or reload an extension                     |
| `bred/list_extensions`  |                                                   | Extensions, their errors and registrations      |
| `bred/get_messages`     | optional `count`                                  | Echo area and recent `*messages*` lines         |

There is no tool per command. Built-in and Scheme-defined commands all run through `bred/run_command`, and anything
that returns data goes through `bred/eval_scheme`.

To add a feature to the running editor, read `bred/extension_guide`, save the code with `bred/write_extension`, load it
with `bred/reload_extension`, and run the new command with `bred/run_command`. A failed load reports the line and keeps
the old version. Writes cannot leave `~/.config/bred/extensions/`, and symlinks inside it are refused. `bred --mcp`
does not load that directory at startup; `bred/list_extensions` shows what is there.

`filter` keeps commands whose name or category contains the text, ignoring case. When a response fills up, `omitted`
says how many matches were left out.

`inputs` answers the command's prompts in order. Each entry replaces the prompt's default text and submits it; yes/no
and register prompts read its first character, and `describe-key` takes a chord such as `"C-x C-f"`:

```json
{ "name": "query-replace", "inputs": ["foo", "bar", "!"] }
```

The result is JSON with the echo area `message`, the `buffer`, and point as a 1-based `line` and 0-based `column` in
bytes. It adds `error` on failure, and `unused_inputs` when the command asked for less than it was given. A command
that asks for more is canceled, with the prompt it stopped at in `unanswered_prompt`. An unknown name returns the
closest matches.

The debugger has no tools of its own:

| To                    | Use                                                                           |
| --------------------- | ----------------------------------------------------------------------------- |
| Open a terminal       | `run_command` `term`                                                          |
| Launch                | `(dbg/launch! program [args [backend [cwd [stop-on-entry?]]]])`               |
| See why it failed     | `(dbg/last-error)`                                                            |
| Step, continue, stop  | `run_command` `dbg-step-over`, `-into`, `-out`, `dbg-continue`, `dbg-stop`    |
| Toggle a breakpoint   | `(dbg/toggle-breakpoint! file line)`                                          |
| Read locals and stack | `(dbg/describe-locals)`, `(dbg/stack)`                                        |
| Evaluate in the frame | `(dbg/eval "count * 2")`, `(dbg/eval-scheme "(* vx vy)")`                     |

Expressions in this table run through `bred/eval_scheme`.
