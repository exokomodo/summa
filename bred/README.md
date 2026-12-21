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
| `M-x bible`                                  | `bible`                        | Open USFM Bible reader & parallel panes    |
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

### Defining Commands & Hooks

`bred/define-command!` takes a name, a procedure of no arguments, and optionally a doc string, a
category, and whether the command prompts for input. The command shows up in `M-x`, `help-menu`,
`describe-command`, and `apropos-command` like a built-in one, and defining the same name again
replaces it in place.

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
reported in the echo area and leaves everything registered. `reload-init` replaces the hooks that
init files added earlier and keeps hooks added any other way.

Two procedures describe the running editor as association lists:

```scheme
(car (bred/list-commands))
;; => ((name . "forward-char") (doc . "Move cursor forward one character")
;;     (category . "Navigation") (keys "C-f" "Right") (prompts . #f) (scheme . #f))
(car (bred/list-bindings))
;; => ((key . "C-f") (command . "forward-char"))
```

`prompts` is true when a command may wait for input before it finishes.

### Running Programs

A program is a list of strings: the executable (looked up in `PATH`) and its arguments. No shell is
involved, so nothing in the arguments is expanded.

```scheme
;; Wait for the result
(define r (bred/process-run '("git" "status" "--short") #:cwd (bred/project-root)))
(cdr (assq 'exit r))   ; 0, or 128 + signal number
(cdr (assq 'stdout r)) ; string
(cdr (assq 'stderr r)) ; string

;; Keep editing while it runs
(define p
  (bred/process-start '("make" "test")
    #:on-output (lambda (text) (bred/insert! text))
    #:on-exit (lambda (code) (bred/message! (number->string code)))))
```

| Procedure                         | Result                                                              |
| --------------------------------- | ------------------------------------------------------------------- |
| `(bred/process-run argv ...)`     | `((exit . int) (stdout . string) (stderr . string))`                |
| `(bred/process-start argv ...)`   | Process handle                                                      |
| `(bred/process-send! p string)`   | `#t`, or `#f` when the process is gone or its input is closed       |
| `(bred/process-close-stdin! p)`   | `#t` if input was open; closes it once everything sent is delivered |
| `(bred/process-kill! p)`          | `#t` if signaled: `SIGTERM`, then `SIGKILL` after two seconds       |
| `(bred/process-alive? p)`         | `#t` until `#:on-exit` is due                                       |
| `(bred/process-list)`             | Handles of all live processes                                       |

Both `bred/process-run` and `bred/process-start` accept these options:

- `#:stdin string` is written to the program, then its input is closed. Without it,
  `bred/process-run` gives the program empty input and `bred/process-start` leaves input open.
- `#:cwd dir` sets the directory to run in.
- `#:env alist` adds or replaces variables, for example `'(("LC_ALL" . "C"))`.
- `#:binary #t` delivers output as bytevectors. In strings, a NUL byte is shown as `U+FFFD`.

`bred/process-start` also accepts `#:on-output`, `#:on-stderr`, and `#:on-exit`. Without
`#:on-stderr`, error output goes to `#:on-output` too. Callbacks run on the main thread during editor
updates (in `bred --mcp`, at the start of each `bred/eval_scheme` call), and a chunk never ends in the
middle of a UTF-8 character. A program that cannot be started raises an error that names it. Processes
still running when the editor exits are killed, so use `bred/process-run` or `--frames N` with
`--headless --eval`.

## Visual Debugger (GDB & LLDB)

Bred includes a zero-dependency, cross-platform visual debugger inspired by
[nakst/gf](https://github.com/nakst/gf) and VS Code:

- **Linux backends**: `gdb-mi` (default when `gdb` is installed) and `dap` (`gdb -i dap`).
- **macOS backends**: `dap` via `xcrun -f lldb-dap` (default when available) and `lldb-cli`
  fallback (`/usr/bin/lldb`).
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
  (lambda (v)
    (string-append "V(" (number->string (dbg/field v 'x)) ", "
                        (number->string (dbg/field v 'y)) ")")))
```

Conditional breakpoints accept Scheme predicates prefixed with `scm:` (for example,
`scm:(> counter 5)`). Load project config anytime with `M-x dbg-load-config` (also
auto-loaded on startup when `-q` is not passed).

### Studio Embedding & MCP Tools

When embedded inside `studio/`, Bred renders the toolbar and sidebar within its pane
bounds, appends `| dbg:<state>` to the pane status line, persists breakpoints/watches/
source maps/sidebar layout in DRON `BredSession`, and registers 8 MCP tools:

- `bred/dbg_launch` (`program`, optional `args`, `backend`, `cwd`, `stop_on_entry`)
- `bred/dbg_stop`
- `bred/dbg_step` (`mode`: `"over"`, `"into"`, or `"out"`)
- `bred/dbg_continue`
- `bred/dbg_toggle_breakpoint` (`file`, `line`)
- `bred/dbg_locals`
- `bred/dbg_stack`
- `bred/dbg_watch_eval` (`expr`, optional `scheme`)
