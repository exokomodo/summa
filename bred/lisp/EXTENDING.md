# Extending Bred in Scheme

How to add commands, key bindings, hooks, timers, and libraries to Bred at runtime, plus a reference for every host primitive.
Extensions are R7RS Scheme running in the editor's own interpreter; nothing needs to be recompiled.

`bred/tests/bred.test.c` checks this file. A primitive registered in C without a reference entry here fails
`//bred:bred_test`, as does an entry for something that no longer exists or a `scheme` block that does not evaluate.

## Quick start

Put this in `~/.config/bred/init.scm`, then run `M-x reload-init`. `C-c u` now upcases the buffer.

```scheme
(import (scheme char))

(define (my/upcase-buffer!)
  (bred/set-buffer-text! (string-upcase (bred/buffer-text)))
  (bred/message! "Upcased buffer"))

(bred/define-command! "upcase-buffer" my/upcase-buffer! "Upcase the whole buffer")
(bred/bind-key! "C-c u" "upcase-buffer")
```

Everything shares one global environment, so prefix your own names (`my/...`) and leave `bred/` and `dbg/` to Bred.

## Where code loads from

Startup order:

1. The runtime `init.scm` in `bred/lisp/`, which loads `helpers.scm`, `theme.scm`, `modes.scm`, `commands.scm`,
   `keybindings.scm`, `scratch.scm`, `bagit/main.scm`, and `profile.scm`. The directory comes from `--lisp-dir`, then
   `BRED_LISP_DIR`, then the Bazel runfiles or a path relative to the executable, then `bred/lisp` in the workspace.
2. One user init file: the `--init PATH` file if given, otherwise `~/.config/bred/init.scm`, otherwise `~/.bred.scm`.
   Only the first that exists is loaded.
3. Every [extension](#extensions) in `~/.config/bred/extensions/`.
4. Debugger config: `.bred-debug.scm` in the project root and working directory, then `~/.config/bred/debug.scm`.

5. The [workspace profile](#workspace-profiles) for the working directory, or the default profile.

`-q` skips steps 2 to 5.

`(import (my tools))` looks for `my/tools.sld` in `bred/lisp/`, then `~/.bred/lib/`, then any directory added with
`bred/add-load-path!`. `bred/load-file` searches `(bred/load-path)`, which starts as just `bred/lisp/`, and then the
working directory. It also accepts absolute, `./`, `../`, and `~/` paths, and the `.scm` suffix is optional.

## Available libraries

Init files, `*scratch*`, and the REPL see the primitives below without importing anything. Code inside a
`define-library` must import what it uses:

| Library                                           | Contents                                                       |
| ------------------------------------------------- | -------------------------------------------------------------- |
| `(bred core)`                                     | Every `bred/*` primitive registered in C                       |
| `(bred helpers)`, `(bred extras)`, `(bred panel)` | See [Scheme helpers](#scheme-helpers)                          |
| `(bred http)`                                     | See [HTTP requests](#http-requests)                            |
| `(bred text)`, `(bred edit)`, `(bred occur)`      | See [Editor features in Scheme](#editor-features-in-scheme)    |
| `(bred xref)`, `(bred make)`, `(bred shell)`      | See [Editor features in Scheme](#editor-features-in-scheme)    |
| `(agent provider)`, `(agent window)`              | See [AI agent](#ai-agent)                                      |
| `(agent tools)`                                   | See [Agent tools](#agent-tools)                                |
| `(bred debug)`                                    | Every `dbg/*` procedure; the C-registered ones are also global |
| `(bible reader)`                                  | See [Bible reader](#bible-reader)                              |
| `(scheme ...)`                                    | All of R7RS-small, and the R7RS-large libraries below          |

R7RS-large: `list`, `vector`, `sort`, `set`, `charset`, `hash-table`, `ilist`, `rlist`, `ideque`, `text`, `generator`,
`lseq`, `stream`, `box`, `ephemeron`, `comparator`, `regex`, `mapping`, `division`, `bitwise`, `fixnum`, `flonum`,
`bytevector`, and `show`, each imported as `(scheme name)`.

### Summa libraries

Every summa Scheme binding is registered at startup and can be imported from init files, `*repl*`,
`eval-buffer`, `.sld` libraries, and the MCP `eval_scheme` tool. Nothing is added to the global
environment until you import it. The header of each binding (`include/summa/<name>/<name>_scheme.h`)
documents its procedures.

```scheme
(import (summa json) (prefix (summa regex) re:))
(cdr (assoc "name" (string->json "{\"name\": \"bred\"}")))  ; => "bred"
(re:regex-find-all "TODO\\((\\w+)\\)" (bred/buffer-text))   ; => (("TODO(ann)" "ann") ...)
```

| Library               | Provides                                                                   |
| --------------------- | -------------------------------------------------------------------------- |
| `(summa base)`        | base16, base32, base64, base58, base85, z85, and bech32 encoding           |
| `(summa bloom)`       | Bloom filters, HyperLogLog, and count-min sketches                         |
| `(summa cbor)`        | CBOR encode and decode                                                     |
| `(summa cidr)`        | IP address and CIDR range checks                                           |
| `(summa color)`       | Color parsing, conversion, contrast, and mixing                            |
| `(summa cron)`        | Cron expression matching and next/previous run                             |
| `(summa crypto cose)` | COSE and CWT signing, MAC, and encryption                                  |
| `(summa crypto)`      | SHA-1/256/512, HMAC, HKDF, PBKDF2, ChaCha20-Poly1305, X25519, Ed25519, hex |
| `(summa csv)`         | CSV and TSV                                                                |
| `(summa diff)`        | Line diffs, unified patches, and three-way merge                           |
| `(summa dns)`         | DNS messages and `dns-resolve`                                             |
| `(summa dron)`        | DRON text and binary, and `.dron`/`.dronb` files                           |
| `(summa expr)`        | Arithmetic expression evaluator                                            |
| `(summa fuzzy)`       | Fuzzy matching, ranking, and edit distance                                 |
| `(summa glob)`        | Glob and gitignore matching                                                |
| `(summa graph)`       | Graph search, ordering, and spanning trees                                 |
| `(summa http client)` | HTTP requests, SSE, and WebSocket clients                                  |
| `(summa http)`        | HTTP/HTTPS server, router, middleware, auth, forms, SSE, and WebSockets    |
| `(summa ini)`         | INI and dotenv                                                             |
| `(summa json)`        | `string->json` and `json->string`                                          |
| `(summa kv)`          | Key-value store, in memory or on disk                                      |
| `(summa log)`         | Structured logging                                                         |
| `(summa markdown)`    | Markdown to HTML, ANSI, plain text, or AST                                 |
| `(summa mime)`        | MIME types, multipart, and header words                                    |
| `(summa msgpack)`     | MessagePack encode and decode                                              |
| `(summa otp)`         | HOTP and TOTP codes                                                        |
| `(summa path)`        | Path cleaning, joining, and splitting                                      |
| `(summa pdf)`         | PDF rendering                                                              |
| `(summa qrcode)`      | QR codes as SVG, text, or PBM                                              |
| `(summa regex)`       | Linear-time regular expressions                                            |
| `(summa rhema)`       | Datalog queries                                                            |
| `(summa semver)`      | Semantic version parsing and ranges                                        |
| `(summa sql)`         | Embedded SQL database                                                      |
| `(summa sqlite)`      | SQLite, through its C API (`sqlite/README.md`)                             |
| `(summa stats)`       | Descriptive statistics and regression                                      |
| `(summa tar)`         | tar and tar.gz archives                                                    |
| `(summa template)`    | Mustache-style templates                                                   |
| `(summa time)`        | Clocks, RFC 3339 and HTTP dates, and durations                             |
| `(summa toml)`        | TOML                                                                       |
| `(summa trie)`        | Prefix lookup and multi-pattern search                                     |
| `(summa url)`         | URL parsing, building, and escaping                                        |
| `(summa usfm)`        | USFM and VPL Bible text: books, chapters, references, and versification    |
| `(summa uuid)`        | UUIDs and ULIDs                                                            |
| `(summa worker-pool)` | Background threads and futures                                             |
| `(summa xml)`         | XML                                                                        |
| `(summa yaml)`        | YAML                                                                       |
| `(summa zip)`         | ZIP archive listing and extraction                                         |

For strings, use `(scheme base)` and `(scheme char)`. For files, use `(scheme file)` with
`(summa path)`, and `bred/directory-files` to list a directory.

`(summa base)` and `(summa crypto)` both export `base64-encode` and `base64-decode`. Import one of
them with `prefix` or `only` when you need both.

### Calls that block

Scheme runs on the UI thread, so these freeze the editor until they return:

| Library               | Blocking calls                                                                                                                                                                                                                                              |
| --------------------- | ----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `(summa http client)` | `http-fetch`, `http-get`, `http-head`, `http-post`, `http-put`, `http-delete`, `http-query`, their `-json` and `-form` variants, `http-download`, `http-sse-subscribe`, `ws-connect`, `ws-client-recv`, and `http-client-wait!` before the request is ready |
| `(summa dns)`         | `dns-resolve`                                                                                                                                                                                                                                               |
| `(summa worker-pool)` | `future-get`, `worker-pool-wait`, `worker-pool-drain`, `worker-pool-shutdown!`                                                                                                                                                                              |
| `(summa time)`        | `time-sleep-ms`                                                                                                                                                                                                                                             |

HTTP requests and `dns-resolve` take a `timeout-ms` option to bound the wait.

To keep the editor responsive, use [`(bred http)`](#http-requests) instead. It also reaches `https://` hosts that
`(summa http client)` cannot: that one only accepts Ed25519 certificates, which rules out most public hosts.

Worker-pool tasks run in a separate interpreter that has the standard libraries and
`(summa worker-pool)`, but no `bred/*` primitives and no other `(summa ...)` library.

## Commands and keys

A command is a name, a procedure of no arguments, and an optional doc string (up to 255 bytes), category, and list of
prompts. An expression string still works in place of the procedure; it is evaluated in the global environment on each
call.

`defcmd`, a macro from `commands.scm`, wraps a body in a procedure and registers it for you, without a doc string:

```scheme
(defcmd "insert-todo"
  (bred/insert! "TODO: ")
  (bred/message! "Inserted TODO"))
```

Defining a command again under the same name replaces it, including built-in commands. Scheme commands appear in `M-x`,
`describe-command`, and `apropos-command`.

A chord is one to four strokes separated by spaces, such as `"C-c u"` or `"C-x r k"`. Modifiers are `C-`, `M-`, `S-`,
and `Cmd-`. Named keys are `SPC`, `TAB`, `RET`, `ESC`, `BACKSPACE`, `DELETE`, `LEFT`, `RIGHT`, `UP`, `DOWN`, `HOME`,
`END`, `PGUP`, `PGDN`, and `F1` to `F12`. An uppercase letter implies `S-`. `bred/bind-key!` binds globally, the last
binding wins, and nothing checks that the command exists. `C-h b` lists the keys that apply to the active buffer,
grouped by the mode they come from.

To bind keys in some buffers only, put them in the keymap of a [mode](#modes). A key is looked up in:

1. the buffer's minor modes, the latest enabled first
2. its major mode
3. the parents of that mode, nearest first
4. the global bindings

The first keymap that knows the key decides, also when the key only starts a longer chord there: if a mode binds
`C-c C-c` and the global keymap binds `C-c` itself, `C-c` waits for a second key. Different chords with the same start
combine, so `C-c z` still reaches the global binding. A mode can bind plain letters. The global keymap can too, but
those letters insert themselves instead.

## Prompts

A prompt returns at once. The answer goes to a procedure later, when the user presses `RET`, so the rest of the command
belongs in that procedure. It can open the next prompt.

```scheme
(define (my/greet)
  (bred/read-string "Name: "
    (lambda (name)
      (bred/completing-read "Greeting: " '("hello" "hi" "good evening")
        (lambda (greeting) (bred/message "~a, ~a" greeting name))))
    #:history 'my/names
    #:on-cancel (lambda () (bred/message "Never mind"))))

(bred/define-command! "my-greet" my/greet "Greet someone" "My Tools" '("Name: " "Greeting: "))
```

Options go after the other arguments, each a `#:keyword` and a value. `#f` as a value means the default.

| Option               | Meaning                                                                               |
| -------------------- | ------------------------------------------------------------------------------------- |
| `#:initial string`   | Text to start with                                                                    |
| `#:history symbol`   | History that `Up` and `Down` recall; prompts that name the same one share it          |
| `#:on-cancel proc`   | Called with no arguments on `C-g`, `ESC`, or when another prompt replaces this one    |
| `#:fuzzy boolean`    | List candidates only: show the ones that fuzzy-match the input, best first, and pass  |
|                      | the highlighted one to `proc` on `RET`                                                |
| `#:keys alist`       | Candidates only: `(chord . proc)` entries; the chord closes the prompt and calls      |
|                      | `proc` with the highlighted candidate (or `#f`) and the input                         |

`TAB` completes. A list of candidates is filtered by prefix. A fuzzy list may also hold `(label . text)` pairs: the
user sees `label`, the match is scored against `text`, and `proc` gets `label`. A procedure is called with the current
input on `TAB` and returns the candidates to offer, in order, with no further filtering. The user can still enter
something that is not a candidate. An error in any of these procedures is reported in the echo area.

The last argument of `my-greet` declares its prompts, so that a caller who cannot wait for a user knows what to supply:
`(bred/exec-command! "my-greet" '("Ada" "hello"))`. Answers go to the prompts in order.
MCP `bred/run_command` does the same with its `inputs`. A declared prompt cannot contain `|`.

## Hooks

A hook takes a procedure that accepts the arguments listed here. Lines count from 1.

| Hook                 | Arguments                | Runs                                                                                 |
| -------------------- | ------------------------ | ------------------------------------------------------------------------------------ |
| `find-file-hook`     | none                     | After a file that was not already open is opened, existing or new                    |
| `mode-hook`          | none                     | After a major mode is set, and after `find-file-hook` on an open                     |
| `before-save-hook`   | `name`                   | Before the active buffer is written; its edits are saved too                         |
| `after-save-hook`    | none                     | After the active buffer is saved                                                     |
| `pre-command-hook`   | `command`                | Before a command, by key, `M-x`, or `bred/exec-command!`                             |
| `post-command-hook`  | `command`                | After it, even if it failed                                                          |
| `after-change-hook`  | `name start end old-end` | After text changed: lines `start` to `old-end` became `start` to `end`               |
| `buffer-switch-hook` | `name`                   | After another buffer became the active one                                           |
| `kill-buffer-hook`   | `name`                   | Before a buffer is killed                                                            |
| `window-change-hook` | none                     | After a window opened, closed, moved, resized, was selected, or shows another buffer |
| `window-scroll-hook` | none                     | After a window scrolled to another first line                                        |
| `click-hook`         | `name line col button`   | After a click on text, or in the gutter, of a buffer; see below                      |
| `after-init-hook`    | none                     | Once init files and extensions are loaded, and after `reload-init`; not with `-q`    |
| `exit-hook`          | none                     | Before Bred exits; nothing can cancel the exit                                       |

```scheme
(define (my/greet-mode)
  (bred/message! (string-append "Mode: " (bred/buffer-mode))))

(bred/add-hook! "mode-hook" my/greet-mode)

(define (my/log-change name start end old-end)
  (bred/message! (string-append name " changed from line " (number->string start))))

(bred/add-hook! "after-change-hook" my/log-change #t) ; #t: only for the active buffer
```

Timing:

- `after-change-hook`, `buffer-switch-hook`, and `window-change-hook` run in that order at the end of the command or
  update that caused them, before `post-command-hook`. Each runs once per step however much happened, and
  `after-change-hook` once per changed buffer with a range that covers every edit.
- The buffer named by `after-change-hook` or `kill-buffer-hook` may not be the active one, since panels and process
  output change too. Opening a file and logging to `*messages*` are not reported as changes.
- What an `after-change-hook` procedure edits is not reported, so it cannot set itself off. A `buffer-switch-hook` or
  `window-change-hook` procedure that switches or moves something does cause another run in the next step.
- Typing plain text is not a command; use `after-change-hook`. Commands run from another command, a hook, or a keyboard
  macro do not run the command hooks again.
- Saving modified buffers as part of `compile` runs neither save hook.
- `click-hook` gets the byte column, or `#f` for the gutter, and `'left`, `'right`, or `'shift-left`. Left clicks run it
  once point has moved, but not the second click of a double click, a drag, or a click on a button, link, or panel.

A hook is global unless `bred/add-hook!` gets a true third argument, which ties it to the active buffer. A local hook
runs when its buffer is the one concerned: the one saved, changed, killed, or active. `exit-hook` runs them all. Killing
the buffer removes them.

Hooks run in the order they were added. A mode's own `#:on-enter` runs before `find-file-hook` and `mode-hook`. Adding
the same procedure (`eq?`) twice in the same scope keeps one copy. `reload-init` and reloading an extension replace the
hooks and timers that their files added, so a `lambda` does not pile up. An expression string also works in place of the
procedure, and gets no arguments.

An error in a hook is shown in the echo area and logged to `*messages*`, and the remaining hooks still run. Further
errors in a row are silent, and the third removes the hook and says so.

## Timers

`bred/run-at-time` calls a procedure of no arguments after some seconds, and `bred/run-with-idle-timer` once there has
been no key, click, or scroll for that long. Both return a handle for `bred/cancel-timer!`.

```scheme
(define my/clock
  (bred/run-at-time 60 60 (lambda () (bred/message! "Another minute"))))

(bred/run-with-idle-timer 300 #f (lambda () (bred/message! "Still there?")))

(bred/cancel-timer! my/clock)
```

Timers run between frames on the UI thread, so they are never early, may be a little late, and block the editor while
they run. A repeating timer that falls behind skips the calls it missed. A repeating idle timer runs once per idle period.
Under `bred --mcp`, which has no frames, timers run once per request. Errors are handled as for hooks.

## Extensions

An extension is a Scheme file that Bred tracks, so it can be reloaded or removed while the editor runs:

```plaintext
~/.config/bred/extensions/
├── greet.scm        # extension "greet"
└── notes/
    ├── main.scm     # extension "notes"
    └── render.scm   # loaded by main.scm with (bred/load-file "render.scm")
```

Every `NAME.scm` and `NAME/main.scm` is loaded in alphabetical order after the user init file; `-q` skips them. Bred
checks loaded files about once a second and reloads the ones that changed. Saving a loaded extension from Bred reloads
it right away. Only the main file is watched, so after editing `render.scm` above run `M-x reload-extension`.
Under `bred --mcp` the check advances once per request, so call `bred/reload-extension!` instead of waiting for it.
MCP clients have `bred/write_extension`, `bred/reload_extension`, `bred/list_extensions`, and `bred/get_messages`. That
server does not load the directory at startup, so load what you need by name. `M-x agent` has the same tools; see
[Agent tools](#agent-tools).

| Command            | Primitive                                    | Purpose                                         |
| ------------------ | -------------------------------------------- | ----------------------------------------------- |
| `list-extensions`  | `(bred/list-extensions)`                     | Path, last error, and what it registered        |
| `load-extension`   | `(bred/load-extension! name-or-path)`        | Load by name, by `.scm` file, or by directory   |
| `reload-extension` | `(bred/reload-extension! name)`              | Load the file again, or for the first time      |
|                    | `(bred/write-extension! path text)`          | Create or replace a file in the directory       |
| `unload-extension` | `(bred/unload-extension! name)`              | Remove everything the extension registered      |
|                    | `(bred/set-extension-auto-reload! #f)`       | Turn the periodic check off (on by default)     |

- Reloading first removes the commands, key bindings, hooks, timers, modes, faces, and highlighters that loading the
  file registered, so nothing is duplicated and nothing is left over from the old version. Whatever the extension had
  replaced, such as a built-in key binding, comes back when it is unloaded.
- Only registrations made while the file loads are tracked. Top-level definitions, theme colors, debugger hooks,
  background processes, windows, buttons, status lines, text properties, overlays, and anything registered later from
  inside a command, hook, or timer stay after an unload.
- Buffers stay in a mode while its extension reloads, and `#:on-enter` does not run again. When the mode is gone
  afterwards, they go to `Fundamental`, minor modes are switched off, and `#:on-exit` does not run. Special buffers, their
  variables, and their revert procedures stay. An extension that redefines a mode, built-in ones included, uncovers the
  previous definition when it is unloaded. The same goes for keys it adds to a keymap made elsewhere.
- When a file fails to load, the version that was running stays in place, including the definitions it uses. The file,
  line, and message go to `*messages*`. The line is where the failing top-level form starts. Fixing the file loads it.
- `reload-init` reloads every extension after the init files and picks up new files in the directory.
- An extension cannot load another one while it is loading. Share code with `bred/load-file` or a library.

## Evaluate and reload

| How                    | What it does                                               |
| ---------------------- | ---------------------------------------------------------- |
| `C-x C-e`              | Evaluate the expression before point                       |
| `M-:`                  | Evaluate an expression typed in the minibuffer             |
| `M-x eval-buffer`      | Evaluate the whole active buffer                           |
| `M-x repl`             | Open `*repl*`; it also shows `display` output              |
| `M-x load-file`        | Load one `.scm` file                                       |
| `M-x reload-init`      | Load the init files again, then every extension            |
| `M-x reload-extension` | Load one [extension](#extensions) again                    |
| `--eval EXPR`          | Evaluate at startup; combine with `--headless` for scripts |
| MCP `bred/eval_scheme` | Evaluate `expr` in the running editor                      |

- `load-file` and `reload-init` re-evaluate into the same environment. Removed definitions, commands, bindings, and
  modes stay until restart. Extensions do not have this problem for commands, bindings, hooks, timers,
  and modes.
- A mode defined again is replaced in place. Buffers already in it use the new keymap at once.
- An imported `.sld` library is cached. Editing the file and importing it again has no effect until Bred restarts, so
  develop in a `.scm` file and move it into a library once it settles.
- Loading stops at the first error, and definitions before it remain, except that a failed extension is rolled back.
  Load, eval, and hook errors are logged to `*messages*`, with a line number only for extensions. Command
  errors only appear in the echo area.
- Printed results are cut at 240 bytes in the echo area and `*messages*`. MCP `bred/eval_scheme` returns them whole, up
  to the response size limit.
- Outside the REPL, `display` and `write` go to the process's stdout, not to a buffer. Under `bred --mcp` that is the
  protocol stream, so use `bred/message!` or return a value instead.
- Everything runs on the UI thread. A long loop freezes the editor.

## Conventions

- Lines count from 1 and columns from 0. **Columns are byte offsets**, while `string-length` counts characters.
- "Active" means the focused window and its buffer. Apart from `bred/revert-buffer!`, no
  primitive edits another buffer by name; switch to it first.
- Entries marked "→ ok" return `#t` on success and `#f` when the action could not be done.
- A wrong argument type raises an error, as does editing a read-only buffer. Catch either with `guard`.
- Older `bred-foo` spellings exist for the `bred/foo` primitives under fonts, make, and project.
  Use the `bred/` names.
- `[x]` is optional. For an optional directory, `#f` means the default.

## Primitive reference

### Text and point

- `(bred/buffer-text [name])` → the whole text of the active buffer, or of the one named.
- `(bred/set-buffer-text! text [clean?])` → ok. Replaces everything, moves point to the start, and **discards undo
  history**. A true `clean?` also marks the buffer unmodified.
- `(bred/insert! text)` → ok. Inserts at point and moves point after it.
- `(bred/current-line)` → text of the line at point, without its newline.
- `(bred/line-count [name])` → number of lines.
- `(bred/range-text line col end-line end-col [name])` → the text between two positions. Lines count from 1 and columns
  are bytes from 0; both positions are moved into the buffer.
- `(bred/replace-range! line col end-line end-col text)` → ok. Replaces that range of the active buffer as one undoable
  edit. Raises for a read-only buffer.
- `(bred/append-to-buffer! name text)` → ok. Adds text at the end of a buffer without undo or marking it modified, as
  process output does; windows that showed its end keep showing it. `#f` when there is no such buffer.
- `(bred/point-line)` → line of point.
- `(bred/point-col)` → column of point.
- `(bred/set-point! line col)` → ok. Clamps to the buffer.
- `(bred/goto-line! line)` → the line moved to, after clamping. Column becomes 0.
- `(bred/move-eol!)` → the new column, at the end of the line.

### Region

- `(bred/region-active?)` → `#t` when a region is selected.
- `(bred/region-text)` → selected text, or `#f` when there is no region.
- `(bred/replace-region! text)` → ok. Undoable; clears the region.
- `(bred/delete-region!)` → ok. Undoable; clears the region.
- `(bred/set-mark! [active? [line col]])` → ok. Sets the mark at point, or at the position given, and activates it
  unless `active?` is `#f`.
- `(bred/region-bounds)` → `(line col end-line end-col)` of the selected region in order, or `#f`. Same units as
  `bred/range-text`.

### Buffers, files, and windows

- `(bred/buffer-name)` → name of the active buffer.
- `(bred/buffer-path [name])` → its file path, or `""`.
- `(bred/buffer-language [name])` → the language its major mode highlights as, such as `"C"`; derived modes report
  their built-in ancestor.
- `(bred/file-language path)` → the language a file of that name would open in.
- `(bred/buffer-special? [name])` → `#t` for special buffers, the REPL, and other buffers Bred fills itself.
- `(bred/buffer-read-only? [name])` → `#t` when edits are refused.
- `(bred/expand-file-name path [dir])` → absolute, normalized path. A relative `path` is taken from `dir`, else the
  working directory; `~` is expanded.
- `(bred/project-files [dir])` → paths of the project's files relative to `dir`, the project root by default. Skips
  version control, build output, and ignored directories.
- `(bred/jump-to-location! text [dir])` → `#t` after opening the `file:line[:col]` location found in `text`. A
  relative file is taken from `dir`, else the project root.
- `(bred/buffer-list)` → list of all buffer names.
- `(bred/switch-buffer! name)` → ok. Creates the buffer if it does not exist.
- `(bred/create-buffer! name)` → ok. Creates it without switching.
- `(bred/kill-buffer! [name])` → ok. Defaults to the active buffer; **does not ask about unsaved changes**.
- `(bred/close-tab! [name-or-index])` → ok. Like `bred/kill-buffer!`, but prompts when a file has unsaved changes.
  Index counts from 0.
- `(bred/next-tab!)` → ok. Shows the next buffer tab.
- `(bred/previous-tab!)` → ok. Shows the previous buffer tab.
- `(bred/find-file! path)` → ok. Opens or switches to a file; a directory opens in dired (`bred/dired`).
- `(bred/save-buffer! [path])` → ok. `#f` when the buffer has no path and none is given.
- `(bred/mark-clean!)` → ok. Marks the active buffer unmodified.
- `(bred/directory-files dir)` → sorted list of the names in `dir`, without `.` and `..`, or `#f` when it cannot be read.
- `(bred/kill-new! text)` → ok. Puts `text` on the kill ring, as if it was cut.
- `(bred/split! direction)` → ok. `"right"` or `"below"`; any other string closes the other windows.

### Windows

A window handle is an integer from `(bred/window-list)`. `[window]` defaults to the selected window, and an unknown
handle raises. Sizes count text columns and lines.

- `(bred/window-list)` → list of windows in layout order, side windows included.
- `(bred/selected-window)` → the selected window.
- `(bred/select-window! window)` → ok.
- `(bred/window-buffer [window])` → name of the buffer it shows.
- `(bred/set-window-buffer! window name)` → ok. Creates the buffer if needed; does not select the window.
- `(bred/delete-window! [window])` → ok. `#f` for the last ordinary window.
- `(bred/delete-other-windows! [window])` → ok. Keeps side windows; `#f` when `window` is one.
- `(bred/window-size [window])` → pair `(columns . lines)`.
- `(bred/window-start [window])` → the line shown at its top.
- `(bred/set-window-start! window line)` → ok. Scrolls so `line` is at the top, without moving point.
- `(bred/window-tree)` → the layout: a window, `(split dir ratio first second)` with `dir` `right` or `below`, or
  `(dock side ratio window main)` for a side window docked around the `main` layout. `ratio` is the first child's share.
  [Profiles](#workspace-profiles) save this.
- `(bred/set-window-ratio! window ratio)` → ok. Sets the ratio of the split or dock that `window` is a direct child of,
  as in `(bred/window-tree)`; `#f` for the only window or a ratio outside 0 to 1.
- `(bred/display-buffer name [#:side side] [#:size n])` → the side window, without selecting it. `side` is `'right`
  (the default), `'left`, `'top`, or `'bottom`. Each side holds one window, and a second call reuses it; `#:size`
  applies only when the window is new or changes buffer, so showing the same buffer again keeps a size the user dragged.

Side windows stay put when the main area is split, balanced, or collapsed. Switching buffers, opening a file, or
splitting while one is selected acts on the last ordinary window instead. Killing its buffer, or `q` when that is
read-only, closes it. A side window keeps its share of the frame when the frame is resized.

### Popups, buttons, and status lines

- `(bred/popup lines [#:at where] [#:on-select proc])` → `#t`, or `#f` when `lines` is empty, which only closes an
  open popup. `lines` is a list of strings and `where` is `'point` (the default) or a window. With `proc`, the arrows,
  `RET`, or a click choose a line and `proc` gets its index, from 0. Without it the popup is plain text. Any other key
  closes it.
- `(bred/add-button! line start end proc)` → ok. Clicking those columns of the active buffer calls `proc` with no
  arguments, and so does `RET` if the buffer is read-only. An `end` of `#f` means the end of the line. Buttons follow
  edits around them; an edit inside one removes it, and `bred/set-buffer-text!` removes them all.
- `(bred/set-mode-line! text)` → `#t`. Replaces the active buffer's status line; `#f` restores it.
- `(bred/set-header-line! text)` → `#t`. Shows a line above the active buffer's text; `#f` removes it.

### Faces

A face is a named text style. These exist from the start, take their color from the theme, and are what the built-in
highlighting uses: `default`, `comment`, `keyword`, `builtin`, `type`, `string`, `number`, `constant`, `preproc`, and
`operator`.

- `(bred/define-face! name [option value]...)` → `#t`. Defines a face, or replaces the one with that name. Text that
  uses it changes at once.
- `(bred/set-theme-face! name [option value]...)` → `#t`. Restyles an existing face for one theme, over whatever its
  definition says, now or later. `#:theme` is `'dark` or `'light` and defaults to the current one.
  `bred/reset-theme-colors!` undoes it.

Options for both. What a face leaves out is up to the face it inherits, and then to the text under it:

- `#:fg color` and `#:bg color`. A color is a list `'(r g b)` or `'(r g b a)`, a CSS color such as `"#ff8800"` or
  `"tomato"`, or the name of a [theme color slot](#theme-and-fonts) such as `"accent"`, which follows the theme.
- `#:bold`, `#:italic`, and `#:underline` take `#t` or `#f`. An explicit `#f` turns off what would be inherited.
- `#:inherit face`.

### Text properties and overlays

A text property is a named value on a range of the active buffer. Ranges run from a line and column up to, but not
including, another one. To cover a whole line with its newline, end at column 0 of the next line.

- `(bred/put-text-property! start-line start-col end-line end-col name value)` → `#t`. Replaces the property of that
  name in the range. A value of `#f` removes it.
- `(bred/get-text-property line col name [default])` → the value on the character after that position, else `default` or
  `#f`. You get back the same object you put in.
- `(bred/remove-text-properties! start-line start-col end-line end-col [name]...)` → `#t`. Without names it removes all
  of them.

Any name will do for your own data. Three have a meaning:

- `'face` draws the text in the face its value names.
- `'read-only` refuses edits to the text, with an error from Scheme. Typing at either end of the range still works.
  Undo does not change such text either. To change it yourself, remove the property first.
- `'invisible` hides the text. Lines whose text and newline are hidden take no room, and the cursor skips them.

Properties follow the text around them. Text inserted inside a range gets its properties; text inserted at either end
does not. Undoing a deletion brings back the properties the text had. Setting one is not an undo step, does not
mark the buffer modified, and works in read-only buffers. `bred/set-buffer-text!` drops all properties and overlays.

An overlay colors text for a moment, such as the current match, without touching its properties. It is drawn over them,
follows edits, disappears with its text, and plays no part in undo:

- `(bred/make-overlay! start-line start-col end-line end-col face)` → its integer id, or `#f` for an empty range. Where
  overlays overlap, the latest wins.
- `(bred/delete-overlay! id)` → ok. `#f` when it is gone already.
- `(bred/clear-overlays!)` → `#t`. Removes all overlays of the active buffer.

### Modes

- `(bred/buffer-mode [name])` → display name of the major mode, such as `"C"`.
- `(bred/set-buffer-mode! name)` → ok. Case-insensitive; raises for an unknown name or a minor mode; runs `mode-hook`.
- `(bred/mode-comment-prefix)` → comment opener for the active mode, such as `"// "`.
- `(bred/define-mode! name [option value]...)` → `#t`. Defines a major mode, or replaces the one with that name.
- `(bred/define-minor-mode! name [option value]...)` → `#t`. The same for a minor mode.
- `(bred/toggle-minor-mode! name [on?])` → whether the mode is now on in the active buffer. Without `on?` it flips;
  asking for the state it already has runs nothing.
- `(bred/buffer-minor-modes)` → list of the minor modes on in the active buffer, the latest enabled first.
- `(bred/make-keymap)` → a new, empty keymap. It is an integer handle that stays valid until Bred exits.
- `(bred/keymap-set! keymap chord command)` → ok. `command` is a command name; `#f` when the chord does not parse.
  Modes that use the keymap see the change at once.

Options for both kinds of mode. `#f` is the same as leaving one out:

- `#:keymap keymap` holds the mode's keys.
- `#:on-enter proc` and `#:on-exit proc` are called with no arguments and with the buffer active, when it enters or
  leaves the mode. Setting the mode a buffer already has leaves it and enters it again. Killing a buffer runs
  `#:on-exit`; quitting Bred does not. An error is shown and logged to `*messages*`, and the mode change stands.

Options for `bred/define-mode!` only:

- `#:parent name` is a major mode to inherit from. Its keys apply after the mode's own, its `#:on-enter` runs first,
  and its `#:on-exit` runs last. Its highlighter applies unless the mode has its own; without any, the text is plain.
  Indentation comes from the nearest built-in ancestor, or `Fundamental` without one.
- `#:file-patterns list` selects the mode for files by name, without the directory. `"*.ext"` ignores case. Other
  patterns are globs (`*`, `?`, `[a-z]`, `{a,b}`).
- `#:shebangs list` names interpreters, such as `"python3"`, for files whose name matches no pattern. `env` is seen
  through.
- `#:comment string` is the opener of a line comment, such as `"-- "`, for `M-;` and `bred/mode-comment-prefix`.
  Without one, a mode uses its parent's, or `Fundamental`'s `"; "`.

The mode defined last wins when several match, so yours come before the built-in ones. Files already open keep their
mode. Defining a built-in mode again keeps its highlighting, and also its patterns, shebangs, and comment unless you
give new ones. That is how to add keys to it: `(bred/define-mode! "C" #:keymap my-c-keys)`. A mode of your own loses
whatever the new definition leaves out.

The 19 built-in modes are `Fundamental`, `Scheme`, `C`, `Daybreak`, `DRON`, `Markdown`, `Bazel`, `Clojure`, `Rust`, `Go`,
`TypeScript`, `JavaScript`, `HTML`, `CSS`, `JSON`, `YAML`, `TOML`, `Shell`, and `Makefile`. Apart from `Fundamental`,
each one is ordinary Scheme in `bred/lisp/modes/<lang>.scm`: a `bred/define-mode!` with its patterns and comment, and
a `bred/define-highlighter!`, so any of them is a starting point to copy. `init.scm` loads them before your init file
and extensions, which can redefine them. Adding a language takes no C: drop one `.scm` file with its mode and
highlighter in `~/.config/bred/extensions/`.

### Highlighters

- `(bred/define-highlighter! mode rules)` → `#t`. Highlights a major mode, built-in ones included, and the modes that
  inherit from it. Replaces the highlighter the mode had; `#f` instead of `rules` removes yours again.

`rules` is a list. Bred matches it in C and only looks again at the lines an edit affects. Each rule is a list too:

```plaintext
(regex face)                         color the match
(regex (face ...))                   color capture groups 1, 2, ...; #f skips a group
(regex face #:end regex option ...)  color from the match to where the second regex matches, on any later line
```

- The rule that matches first in the line wins, and among those the one listed first. The search goes on after its match,
  so a keyword inside a comment stays a comment. A regex sees one line without its newline.
- `#:escape regex` is text inside the construct that cannot end it, such as `"\\\\."` for a backslash and what follows.
- `#:nested #t` counts starts inside the construct, which then needs as many ends.
- `#:end "$"` ends it with the line.
- `#:inner what` highlights the text between the match and its end with something else, while the two matches keep
  `face`. `what` is the name of a major mode, whose highlighter (or its nearest parent's) applies, with no highlighting
  when it has none; or a list of rules of its own, which cannot use `#:inner` again. Not with `#:nested`. With
  `#:escape`, an escape match inside the region cannot end it, such as a quoted `>` in an HTML tag
  (`#:escape "\"[^\"]*\"?"`), and a region of the inner rules still open from the line before counts as one up to its
  end.
  Regions inside a mode that is itself embedded are colored with one face. For example, YAML front matter in Markdown:
  `("^---$" preproc #:end "^(---|\\.\\.\\.)$" #:inner "YAML" #:first-line #t)`, and a code fence whose lines are all
  strings: ``("^```.*" comment #:end "^```.*" #:inner ((".+" string)))``.

Options for any rule:

- `#:first-line #t` lets the rule match on the first line of the buffer only, such as a shebang.
- `#:words ((face "word" ...) ...)` colors a match that is exactly one of the words, case and all, with that word's
  face, and any other match with the rule's own. Only for a rule of one face without `#:end`. The face `default` leaves
  other matches uncolored, so `("[a-z!?*<>=-]+" default #:words ((keyword "if" "define")))` colors whole Scheme
  identifiers, where `\\b(if|define)\\b` would also catch the `if` in `if-ready?`.

For what regexes cannot express, pass a procedure instead of rules. It is called with a line and an integer state, and
returns a list of `(start end face)` in order, counted in characters. The list may begin with an integer: that is the
state for the next line, 0 when left out and on the first line. The procedure runs while Bred draws, on every line that
needs it, so keep it fast. It cannot call `bred/` primitives. An error is logged, and turns the highlighter off until it
is defined again.

### Special buffers

A special buffer is a read-only view that a procedure fills, such as a list or a report.

- `(bred/create-special-buffer! name mode [#:revert proc] [#:writable #t])` → ok. Creates the buffer in that major
  mode without switching to it, then calls `proc` to fill it. Calling it again replaces `proc` and refreshes the
  buffer. Raises when an ordinary buffer has the name. `#f` when `proc` failed.
- `(bred/revert-buffer! [name])` → ok. Without `name`, the same as `M-x revert-buffer`: calls the active buffer's revert
  procedure, or rereads its file. With `name`, calls that special buffer's procedure without switching to it.
- `(bred/buffer-local-ref name [default])` → value of a variable of the active buffer, or `default` (`#f` when left
  out). `name` is a symbol.
- `(bred/buffer-local-set! name value)` → `#t`. Any value works and is kept as is, not copied. Variables survive a
  change of mode and go away with the buffer.

A revert procedure takes no arguments and runs with its buffer active and writable. Afterwards the buffer is
unmodified, read-only unless it was created with `#:writable #t`, and point is back on the line it was on. `q` leaves a
read-only buffer unless its mode binds `q`.

### Commands, keys, and messages

- `(bred/define-command! name proc [doc [category [prompts]]])` → ok. `prompts` is a list of prompt strings, or `#t` when
  the command prompts but does not declare how.
- `(bred/exec-command! name [answers])` → ok. Runs any command, as `M-x` would. With a list of `answers`, never waits:
  each prompt takes the next one (a string, or a boolean for yes or no), and a prompt left without a usable answer is
  canceled and raises an error that names it.
- `(bred/list-commands)` → list of alists with `name`, `doc`, `category`, `keys`, `prompts`, and `scheme`. `prompts` is
  the declared list or a boolean.
- `(bred/list-bindings)` → list of alists with `key` and `command`. Global bindings only, as are the `keys` above.
- `(bred/bind-key! chord command)` → ok. `#f` when the chord does not parse.
- `(bred/bind-cx! key command)` → ok. Same as binding `"C-x key"`.
- `(bred/message! text)` → the text shown. Goes to the echo area and `*messages*`; cut at 240 bytes.
- `(bred/bell! [text])` → `#f`. Rings the bell, shows `text` if given, and makes the running command count as failed.
  Return it from a command that cannot do its job.
- `(bred/prefix-arg)` → the count that `C-u` gave the running command, or `#f` without one.
- `(bred/show-help! text)` → ok. Shows `text` in `*help*`.
- `(bred/last-command)` → name of the command that ran before the current one, or `""` when text was typed in between.
- `(bred/messages [count])` → alist with `echo`, the echo area's text, and `messages`, the last `count` lines of
  `*messages*` (default 50), oldest first.

### Timers

- `(bred/run-at-time seconds repeat proc)` → a timer. `repeat` is the seconds between further calls, or `#f` for one call.
- `(bred/run-with-idle-timer seconds repeat? proc)` → a timer. A true `repeat?` keeps it for later idle periods.
- `(bred/cancel-timer! timer)` → ok. `#f` when it already ran for the last time or was canceled.

### Prompting

See [Prompts](#prompts) for the options. All of these return `#t` as soon as the prompt is open.

- `(bred/read-string prompt proc [option value ...])` → `#t`. Calls `proc` with the text, which may be empty.
- `(bred/completing-read prompt candidates proc [option value ...])` → `#t`. `candidates` is a list of strings, or a
  procedure from the input to such a list.
- `(bred/read-file-name prompt proc [option value ...])` → `#t`. Completes file names and calls `proc` with an absolute
  path, or `""` when nothing was entered.
- `(bred/y-or-n? prompt proc [#:on-cancel proc])` → `#t`. Calls `proc` with a boolean.
- `(bred/read-char prompt proc [#:on-cancel proc])` → `#t`. Calls `proc` with the next printable character typed, as a
  one-character string.

### Hooks and loading

- `(bred/add-hook! hook proc [local?])` → ok. A true `local?` ties it to the active buffer. Raises for an unknown name.
- `(bred/remove-hook! hook [proc [local?]])` → ok. `#f` when `proc` is not on that hook. Without `proc`, removes every
  global entry; with `local?`, looks only at the active buffer's own entries, and a `proc` of `#f` removes them all.
- `(bred/run-hooks! hook arg ...)` → number of entries run, including any that failed. Passes on up to 8 arguments.
- `(bred/load-file path)` → `#t`. Raises when the file is missing or fails to load.
- `(bred/load-path)` → list of directories searched.
- `(bred/add-load-path! dir)` → ok. Applies to `bred/load-file` and `import`.
- `(bred/reload-init!)` → ok. Same as `M-x reload-init`.
- `(bred/list-extensions)` → list of alists with `name`, `path`, `loaded`, `error`, `commands`, `keys`, `hooks`, and
  `modes`. Files in the extension directory that are not loaded come last.
- `(bred/load-extension! name-or-path)` → `#t`. Raises when the file is missing or fails to load.
- `(bred/reload-extension! name)` → `#t`. Loads it from the extension directory if it is not loaded yet. Raises when
  that fails.
- `(bred/write-extension! path text)` → the extension's name, to pass to `bred/reload-extension!`. `path` is relative to
  the extension directory, such as `"greet.scm"` or `"notes/render.scm"`; `.scm` is added when there is no suffix.
  Raises for absolute paths, `..`, hidden names, and symlinks. Replaces an existing file.
- `(bred/extension-guide [section])` → this guide, or the part under one heading. Raises for an unknown heading.
- `(bred/unload-extension! name)` → `#t`. Raises when the extension is not loaded.
- `(bred/set-extension-auto-reload! on?)` → `#t`. Whether changed files are reloaded on their own; on by default.

### Theme and fonts

- `(bred/theme-toggle!)` → `"dark"` or `"light"`, the theme now in use.
- `(bred/set-theme-color! slot r g b [a [theme]])` → `#t`. Channels are 0 to 255. `theme` is `"dark"` or `"light"` and
  defaults to the current one. Raises for an unknown slot.
- `(bred/reset-theme-colors!)` → `#t`. Restores both default themes, and undoes `bred/set-theme-face!`.
- `(bred/load-font! path [size])` → ok. Loads a TTF, TTC, or OTF file.
- `(bred/add-fallback-font! path)` → ok. `#f` when the bitmap font is in use.

Color slots:

- Editor: `bg`, `bg-inactive`, `fg`, `accent`, `border`, `gutter-bg`, `gutter-fg`, `cursor-bg`, `cursor-fg`,
  `current-line-bg`, `region-bg`, `modeline-active-bg`, `modeline-inactive-bg`, `modeline-fg`, `scrollbar-bg`,
  `scrollbar-fg`, `search-match-bg`, `search-cur-bg`, `paren-match-bg`, `paren-mismatch-bg`.
- Syntax: `comment-fg`, `keyword-fg`, `builtin-fg`, `type-fg`, `string-fg`, `number-fg`, `constant-fg`, `preproc-fg`,
  `operator-fg`.
- Diagnostics: `diag-error-fg`, `diag-error-bg`, `diag-warn-fg`, `diag-warn-bg`, `diag-info-fg`, `diag-info-bg`.
- Debugger: `dbg-bp-fg`, `dbg-bp-disabled-fg`, `dbg-bp-cond-fg`, `dbg-pc-bg`, `dbg-pc-fg`, `dbg-frame-bg`,
  `dbg-changed-fg`.

### Project, files, and diagnostics

- `(bred/project-root)` → root directory of the active buffer's project, or `""`.
- `(bred/project-transient-dir)` → the temporary project directory, or `""`.
- `(bred/project-set-transient-dir! dir)` → ok. `#f` as `dir` clears it.
- `(bred/project-clear-transient-dir!)` → `#t`.
- `(bred/file-attributes path)` → alist about the file itself, not what a link points to, or `#f` when it does not
  exist. Keys: `directory?` (also true for a link to a directory), `symlink?`, `size` in bytes, `mode` (the
  permission bits, such as `#o644`), and `mtime` in seconds since 1970.
- `(bred/file-truename path)` → absolute path with every symbolic link resolved, or `#f` when it does not exist.
- `(bred/make-directory! dir)` → ok. Creates missing parents too.
- `(bred/delete-file! path)` → ok. Removes a file, or a directory that is empty.
- `(bred/modified-buffers)` → list of the names of file buffers with unsaved changes.
- `(bred/save-some-buffers!)` → number of buffers saved. Saves every buffer `bred/modified-buffers` names.
- `(bred/set-diagnostics! diagnostics [dir])` → number kept. Replaces the diagnostics that the gutter marks, the echo
  area shows at point, and `M-n` and `M-p` step through. Each is a list `(file line [col [severity [message]]])`:
  lines and columns count from 1, with column 0 for none, and `severity` is `"error"`, `"warning"`, or anything else
  for information. Relative `file` names are taken from `dir`, which defaults to the project root.

Dired, grep, compile, and occur are written in Scheme on top of these; see
[Editor features in Scheme](#editor-features-in-scheme).

### Processes

`argv` is a list of strings: the program, looked up in `PATH`, and its arguments. No shell is involved, so nothing in it
is expanded. A program that cannot be started raises an error that names it.

- `(bred/process-run argv [option value]...)` → `((exit . int) (stdout . string) (stderr . string))`. Waits for the
  program, so the editor is frozen until it ends. `exit` is 128 plus the signal number when a signal ended it.
- `(bred/process-start argv [option value]...)` → a process handle. The program runs in the background.
- `(bred/process-send! handle string)` → ok. `#f` when the process is gone or its input is closed.
- `(bred/process-close-stdin! handle)` → ok. Closes its input once everything sent has been delivered.
- `(bred/process-kill! handle)` → ok. Sends `SIGTERM`, then `SIGKILL` if it is still running two seconds later.
- `(bred/process-interrupt! handle)` → ok. Sends `SIGINT` to the process and everything it started, like `C-c` in a
  terminal. `#f` when it is gone.
- `(bred/process-wait! handle ms)` → `#t` as soon as output was delivered to its callbacks, its exit code once it has
  ended and all output was delivered, or `#f` after `ms` milliseconds without either. The editor is frozen meanwhile.
  `#:on-exit` still runs later, from the next update.
- `(bred/process-alive? handle)` → `#t` until the exit is delivered.
- `(bred/process-list)` → list of the handles that are still alive.

Options for both:

- `#:stdin string` is written to the program, then its input is closed. Without it, `bred/process-run` gives empty input
  and `bred/process-start` leaves the input open for `bred/process-send!`.
- `#:cwd dir` is the directory to run in.
- `#:env alist` adds or replaces variables: `'(("LC_ALL" . "C"))`.
- `#:binary #t` delivers output as bytevectors. In a string, each NUL byte appears as `U+FFFD`.

Options for `bred/process-start` only:

- `#:on-output proc` is called with each chunk of output. A chunk can stop mid-line, but not inside a character.
- `#:on-stderr proc` receives error output separately. Without it, error output goes to `#:on-output`.
- `#:on-exit proc` is called once with the exit code, after all output.

Callbacks run on the UI thread during editor updates, never while your own code is running, unless that code calls
`bred/process-wait!`. `bred --mcp` has no update
loop, so there they run at the start of each `bred/eval_scheme` call. Dropping a handle does not stop the process.
Quitting Bred kills whatever is still running. That includes the end of a `--headless` run, so pass `--frames N` to allow
time: while a process is running, each frame waits 16 ms.

```scheme
(define (my/git-status)
  (cdr (assq 'stdout (bred/process-run '("git" "status" "--short") #:env '(("LC_ALL" . "C"))))))

(define (my/run-in-background argv)
  (bred/process-start argv
    #:on-output (lambda (text) (bred/insert! text))
    #:on-exit (lambda (code) (bred/message! (string-append "exit " (number->string code))))))
```

### HTTP requests

`(import (bred http))` provides requests that run in the background and report to callbacks.

- `(http-request method url [option value]...)` → a handle. Collects the whole response.
- `(http-stream method url [option value]...)` → a handle. Reads Server-Sent Events and delivers each one as it arrives.
- `(http-cancel! handle)` → ok. No callback runs after it. `#f` when the request is already over.

Options for both:

- `#:headers alist` of strings: `'(("Accept" . "application/json"))`.
- `#:body string` is sent as it is. Set a `Content-Type` header to go with it.
- `#:binary #t`, for `http-request` only, makes the response `body` a bytevector, for downloads such as ZIP files.
- `#:timeout seconds` limits the whole request, streaming included. The default is 60 for `http-request` and `#f`, no
  limit, for `http-stream`. Connecting is always limited to 15 seconds.
- `#:on-error proc` receives `((kind . symbol) (message . string))` when no complete response arrived. `kind` is
  `timeout` or `network`. Without it, the message is shown in the echo area.

`http-request` takes `#:on-response proc`, which receives `((status . int) (headers . alist) (body . string))`. Header
names are in lower case. Any status counts as a response, including 404 and 500. Redirects are not followed, so
credentials never reach another host; the `location` header says where to go.

`http-stream` takes `#:on-event proc`, which receives `((event . string) (data . string) (id . string))`, where `event`
is `"message"` unless the server names it. `#:on-done proc` receives the response once the stream ends. When the status
is not 2xx there are no events, and the response `body` holds what the server said instead.

`https://` needs the `curl` program in `PATH`; without it, the call raises an error that says how to install it. The URL,
headers, and body go to curl through its standard input, so secrets do not show up in `ps`. `~/.curlrc` is not read.

Callbacks run at the same times as [process](#processes) callbacks, and an error in one goes to `*messages*` without
stopping the request.

```scheme
(import (bred http) (summa json))

(define (my/ask url key question)
  (http-stream "POST" url
    #:headers (list '("Content-Type" . "application/json")
                    (cons "Authorization" (string-append "Bearer " key)))
    #:body (json->string (list (cons "question" question) (cons "stream" #t)))
    #:on-event (lambda (event) (bred/insert! (cdr (assq 'data event))))
    #:on-done (lambda (response)
                (bred/message! (string-append "HTTP " (number->string (cdr (assq 'status response))))))
    #:on-error (lambda (err) (bred/message! (cdr (assq 'message err))))))
```

`(bred http)` is built on this primitive for `http://` URLs. Prefer the library:

- `(bred/http-start method url headers body timeout-ms on-output on-stderr on-exit [binary?])` → a process handle. Runs
  the request on a background thread and delivers what `curl --include` would print, as bytevectors when `binary?` is
  true. The exit code is 28 after a timeout.

### Git (bagit)

Bagit, the git client, is plain Scheme in `bred/lisp/bagit/` (`git.scm` runs and parses git, `status.scm` draws
`*bagit*`, `ops.scm` holds the git operations and views, `menu.scm` the transient menus, and `main.scm` the commands,
faces, modes, and `C-x g`). Keys and buttons call procedures by their global names, so reloading one of those files with
`bred/load-file` changes the running client, and its state survives the reload. The commands are `bagit`,
`bagit-status`, `bagit-refresh`, `bagit-log`, `bagit-diff`, and `bagit-process`. Procedures for scripts:

- `(bagit/status! [dir])` opens `*bagit*` for the repository holding `dir`, the active file, or the project.
- `(bagit/refresh!)` reruns git and redraws.
- `(bagit/repo-root)` and `(bagit/branch)` → strings, `""` before a repository is open.
- `(bagit/running?)` → `#t` while a background fetch, pull, or push runs. `(bagit/last-ok?)` tells how it ended.
- `(bagit/count kind)` → number of `'untracked`, `'unstaged`, `'staged`, `'stashes`, or `'recent` entries.
- `(bagit/stage-all!)` and `(bagit/unstage-all!)`.
- `(bagit/flag name)` and `(bagit/set-flag! name on?)` read and set menu switches such as `'commit-signoff`.
- `(bagit/run args)` → `(ok stdout stderr exit)` for `git` with the list `args` in the repository root.

### File tree

`M-x file-tree` toggles `*file-tree*`, a file explorer docked to the left, written in Scheme in
`bred/lisp/file-tree.scm`. It is rooted at the project root, or the working directory without one, and keeps which
directories are expanded across refreshes and toggles. Dotfiles, `.git`, and entries the root's `.gitignore` matches
are hidden until `.` or `H`. Its keys: `n`/`p` move, `RET`/`TAB`/click fold a directory or open a file in the last
ordinary window, `l`/`Right` and `h`/`Left` expand and collapse, `|` and `-` open a file in a split, `R` reveals the
current buffer's file, `a` creates a file, `A`/`+` a directory, `r` renames, `d` deletes after asking, `g` refreshes,
`C` changes the root, and `^` moves it up. Set `file-tree/side` (`'left`), `file-tree/width` (32), or `file-tree/icons`
(`'ascii`, or `'nerd` for Nerd Font glyphs) from an init file. Procedures for scripts:

- `(file-tree! [dir])` → ok. Shows and selects the sidebar, rooted at `dir` if given.
- `(file-tree/toggle!)` → ok. Closes the sidebar when it is shown, else opens it; this is `M-x file-tree`.
- `(file-tree/reveal! path)` → ok. Expands the directories above `path` and moves to it.
- `(file-tree/path-at-point)` → the absolute path on the line of point in `*file-tree*`, or `#f`.

### Workspace profiles

A profile is the open file buffers and the window layout: splits and their ratios, side windows, which buffer each
window shows with its point and scroll, and the selected window. `bred/lisp/profile.scm` saves and restores them.

On startup, unless `-q` is given, Bred loads the profile saved for the working directory, or for a directory argument
(`bred ~/src/app`), or for the nearest directory above it; failing that, the global default profile. File arguments
then open on top of the restored layout.

Commands: `profile-save-for-directory` (defaults to the project root, else the working directory), `profile-save`,
`profile-load`, `profile-set-default`, `profile-clear-default`, `profile-delete`, and `profile-list`.

Files live in `~/.config/bred/profiles/` (`$BRED_PROFILE_DIR` overrides it): `named/NAME.scm`,
`directories/DIR.scm` with `NAME` and `DIR` percent-encoded, and `default.scm` holding the default's name. Each is one
datum that Bred only `read`s, never evaluates:

```text
(bred-profile (version 1)
              (buffers "/src/app/main.c" "/src/app/util.c")
              (layout (split right 0.3 (window (buffer "main.c") (file "/src/app/main.c") (point 12 0) (start 1))
                                       (window (buffer "*shell*") (file #f) (point 1 0) (start 1))))
              (selected 0))
```

A file that no longer exists is skipped with a message and its window shows `*scratch*`. A special buffer that does
not exist is recreated by the command `profile/recreate-commands` names for it (`*shell*`, `*terminal*`, `*agent*`,
`*bagit*`, `*buffers-panel*`, `*file-tree*`); add pairs to that alist for your own.

- `(profile/save! name)`, `(profile/load! name)`, `(profile/delete! name)` → ok.
- `(profile/names)` and `(profile/directory-profiles)` → sorted names and directories that have a profile.
- `(profile/default)` → the default profile's name, or `#f`. `(profile/set-default! name)` and
  `(profile/clear-default!)` change it.
- `(profile/save-for-directory! [dir])` → ok.
- `(profile/auto-load! [dir])` → `#t` when the startup lookup above found and loaded a profile.

### Bible reader

`(import (bible reader))` provides these; `commands.scm` imports it, so init files see them too. The reader is
written in Scheme on `(summa usfm)` and `(summa zip)`, in `bred/lisp/bible/`. `M-x bible` opens it.

- `(bred/bible! [id])` → ok. Opens a translation (default `"bsb"`), or asks before downloading it.
- `(bred/bible-goto! reference)` → ok. For example `"John 3:16"`; needs an active reader. Linked readers follow.
- `(bred/bible-translation! id)` → ok. Changes the active reader's translation.
- `(bred/bible-add-translation! id)` → ok. Opens another translation in a split, in the same link group.
- `(bred/bible-link! [group])` → ok. Links the reader to group `"A"` to `"Z"` (default `"A"`).
- `(bred/bible-unlink!)` → ok.
- `(bred/bible-download! id)` → ok. Asks, then downloads the ZIP into the data directory.
- `(bred/bible-load-local! id path [name])` → ok. Loads a USFM directory, a ZIP of USFM, one USFM file, or VPL text.
- `(bred/bible-search query)` → ok. Shows matches in `*bible-search*`; `RET` on one jumps to it.
- `(bred/bible-state)` → a string such as `"(bsb JHN 3:16 A)"`, or `#f` outside a reader.
- `(bred/bible-views)` → list of alists, one per open reader, with `buffer`, `translation`, `book`, `chapter`, `verse`,
  `group`, `missing`, `footnotes`, `verse-numbers`, and `words-of-jesus`.
- `(bred/bible-step-chapter! delta)` → ok. Moves the active reader by `delta` chapters.
- `(bred/bible-yank-verse!)` → ok. Puts the verse at point on the kill ring, followed by a citation like
  `"Genesis 1:1 (BSB)"`.
- `(bred/bible-set-data-dir! dir)` → ok. Overrides the data directory. It defaults to `BRED_BIBLE_DATA_DIR`, then
  `$XDG_DATA_HOME/exokomodo/bred/bible`, then `~/.local/share/exokomodo/bred/bible`.
- `(bred/bible-set-url! id url)` → ok. Overrides where a translation downloads from.
- `(bred/bible-installed? id)` → whether the translation is loaded or in the data directory.
- `(bred/bible-downloading?)` → whether a download is running.

A download is saved under `ID/usfm/` with an `ID/manifest.json` that records each file's SHA-256 and the ZIP's in
`zip_sha256`. Later sessions load it from there without the network.

### Debugger

Without a session, queries return an empty list or `#f`, and `dbg/state` returns `"idle"`. `backend` is a name such as
`"auto"`, `"gdb-mi"`, `"dap"`, `"lldb-cli"`, or `"mock"`, or one registered as described in
[Debug adapters](#debug-adapters); an unknown name means `"auto"`. `bred/README.md` covers the debugger UI. The session
is in `(bred debug-session)` and what is on screen in `(bred debug-ui)`, whose `bred/install-debugger!` registers the
commands, modes, and keymaps.

Session and stepping:

- `(dbg/state)` → session state as a string.
- `(dbg/launch! program [args [backend [cwd [stop-on-entry?]]]])` → ok. `args` is one string.
- `(dbg/last-error)` → why the last launch or debugger request failed, or `""`.
- `(dbg/stop!)` → ok. Ends the session.
- `(dbg/continue!)` → ok.
- `(dbg/pause!)` → ok.
- `(dbg/step-over!)` → ok.
- `(dbg/step-into!)` → ok.
- `(dbg/step-out!)` → ok.
- `(dbg/select-frame! index)` → ok.
- `(dbg/select-thread! id)` → ok.
- `(dbg/define-target! name program [args [backend [cwd]]])` → `#t`. Saves a named launch preset.

Inspection:

- `(dbg/locals)` → alist from symbol to value for the selected frame.
- `(dbg/describe-locals)` → list of alists with `name`, `type`, and `value`, the text shown in the sidebar.
- `(dbg/var name)` → value of a local or native expression, or `#f`.
- `(dbg/eval expr)` → result of a native expression, as a string. Raises on failure.
- `(dbg/eval-scheme expr)` → result of a Scheme expression that sees the frame's locals, as a string. Raises on failure.
- `(dbg/mem address [length])` → bytevector (default 64 bytes), empty on failure. `address` is a string.
- `(dbg/reg name)` → register value as a string, or `#f`.
- `(dbg/stack)` → list of alists with `index`, `func`, `file`, and `line`.
- `(dbg/threads)` → list of alists with `id` and `name`.
- `(dbg/field alist key [default])` → a struct field from a value above; `key` is a symbol.
- `(dbg/ptr-addr pointer)` → address of a pointer value.
- `(dbg/ptr-null? pointer)` → `#t` for a null pointer.
- `(dbg/slice sequence start count)` → part of a vector or bytevector.

Breakpoints, watches, and display:

- `(dbg/breakpoints)` → list of alists with `id`, `file`, `line`, and `enabled`.
- `(dbg/toggle-breakpoint! file line)` → ok.
- `(dbg/add-watch! expr)` → id of a new native watch.
- `(dbg/add-scheme-watch! expr)` → id of a new Scheme watch; `expr` is a string.
- `(dbg/remove-watch! id)` → ok.
- `(dbg/add-hook! expr)` → ok. Evaluates the string on every stop. Duplicates are kept.
- `(dbg/register-printer! type-pattern proc-expr)` → ok. `proc-expr` is a string holding a one-argument procedure, used
  for types whose name contains `type-pattern`.
- `(dbg/pair-array! pointer length [function])` → ok. Shows a pointer as an array sized by another expression.
- `(dbg/pair-array-fields! struct pointer-field length-field)` → ok. Same, for a struct's fields.
- `(dbg/unpair-array! pointer)` → ok.
- `(dbg/clear-array-pairs!)` → `#t`.
- `(dbg/set-page-size! count)` → the page size now used for arrays.

Source maps and Daybreak:

- `(dbg/add-source-map! from to)` → ok. Maps a path prefix in debug info to a local one.
- `(dbg/clear-source-maps!)` → `#t`.
- `(bred/dbg-add-source-map! from to)` → older name for `dbg/add-source-map!`.
- `(bred/dbg-clear-source-maps!)` → older name for `dbg/clear-source-maps!`.
- `(dbg/load-daybreak-map! path)` → ok.
- `(dbg/daybreak-launch! program [include-dir [map-path [backend]]])` → ok. Builds a `.day` program with the Daybreak
  compiler (`BRED_DAYBREAK_EXE`, then the project's own build, then `PATH`) and the C compiler, and debugs the result.
- `(dbg/define-daybreak-target! name program [include-dir [map-path [backend]]])` → `#t`. Saves a preset.
- `(dbg/daybreak-active?)` → `#t` when the session has a Daybreak map.
- `(dbg/daybreak-step-filter! on?)` → ok. `on?` must be a boolean.
- `(dbg/daybreak-enum-name enum value)` → variant name, or `#f`.

### Debug adapters

A debugger backend can be written in Scheme and registered from any file bred loads, such as an extension or
`.bred-debug.scm`. Those that ship with bred are examples: `debug-gdb-mi.sld`, `debug-dap.sld`,
`debug-lldb-cli.sld`, and, for the smallest, `debug-mock.sld` in `bred/lisp/bred/`. `(import (bred debug))` provides:

- `(dbg/register-adapter! name label open-session)` → `#t`. `name` is what `backend` arguments select, and `label` what
  the toolbar shows. Registering a name again replaces it for the next launch, also for the adapters that ship with
  bred: `"gdb-mi"`, `"dap"`, `"gdb-dap"` (what `"dap"` selects when it finds gdb), and `"lldb-cli"`. Raises for
  `"mock"` and `"scheme"`. `"daybreak"` is taken by `debug-daybreak.sld`, which is no backend: it adds
  Daybreak's source files, values, and stepping to whichever backend runs the program.
- `(dbg/notify-stopped! reason [thread-id])` → ok. Reports that the target stopped. `reason` is `'breakpoint`, `'step`,
  `'pause`, `'signal`, `'exception`, or `'entry`. This and the next two return `#f` when no adapter is active.
- `(dbg/notify-running!)` → ok. Reports that it runs again.
- `(dbg/notify-exited! code)` → ok. Reports that it exited.
- `(dbg/console-append! text)` → `#t`. Adds to `*dbg-console*`.
- `(dbg/output-append! text)` → `#t`. Adds to the target's output buffer.
- `(dbg/adapter-breakpoints)` → what to set: alists with `id`, `file` as the debug info names it, `line`, `col`,
  `enabled`, and `condition`, a string or `#f`.
- `(dbg/breakpoint-verified! id [verified?])` → ok. Marks a breakpoint as set, or with `#f` as not set.

`open-session` takes no arguments and is called for each launch or attach. It returns an alist from operation to
procedure. Leave out what the debugger cannot do. bred waits for each one, so use `bred/process-wait!` with a time limit
when the answer comes from a process, and return `#f` on failure.

| Operation                                                                        | Arguments        | Returns                                                                                               |
| -------------------------------------------------------------------------------- | ---------------- | ----------------------------------------------------------------------------------------------------- |
| `launch`, `attach`                                                               | config           | ok, or a string saying what went wrong                                                                |
| `stop`                                                                           |                  | anything. Ends the debugger; may be called more than once                                             |
| `poll`                                                                           |                  | `#t` if anything happened. Called on every update; it is where to notify, and it must not wait        |
| `continue`, `pause`, `step-over`, `step-into`, `step-out`, `sync-breakpoints`    |                  | ok                                                                                                    |
| `console`                                                                        | command          | ok                                                                                                    |
| `threads`                                                                        |                  | list of alists: `id`, `name`, `stopped`, `current`                                                    |
| `stack`                                                                          | thread id        | list of alists: `id`, `func`, `file`, `line`, `col`, `address`                                        |
| `locals`                                                                         | frame id         | list of variables                                                                                     |
| `expand`                                                                         | variable         | alist: `child-count`, and `children`, a list of variables                                             |
| `eval`, `eval-var`                                                               | frame id, string | a variable, or a string saying what went wrong. Without `eval-var`, `eval` is used for both           |
| `memory`                                                                         | string, size     | alist: `address`, and `bytes`, a bytevector or a string of hexadecimal digits                         |
| `registers`                                                                      |                  | list of alists: `name`, `value`                                                                       |
| `disassemble`                                                                    | address, count   | list of alists: `address`, `text`                                                                     |

`config` is an alist with `program`, `args`, `cwd`, `exe`, `pid`, and `stop-on-entry`; `cwd` and `exe` can be `#f`. A
variable is an alist with `name`, `expr` (evaluates to it), `type`, `value` as text, `child-count`, and `ref`, a positive
integer for a debugger that has its own handle for the children. The one given to `expand` also has `kind` (`'pointer`,
`'array`, `'struct`, or `'scalar`) and the range of children to return, `start` and `count`. The result of `expand` can
have `start` when its children begin elsewhere, and `more`, whether others follow, when `child-count` is not known. An
address is an integer or a string such as `"0x401020"`. A frame can end its expression at `end-line` and `end-col`, which
is then highlighted, and `tail` counts the tail calls that replaced its caller. `restart` is an operation without
arguments for a debugger that can start over in the same session; without it the program is launched again.

```scheme
(import (scheme base) (bred debug))

; Pretends that every program stops at line 1.
(dbg/register-adapter! "toy" "TOY"
  (lambda ()
    (list (cons 'launch (lambda (config) (dbg/notify-stopped! 'entry) #t))
          (cons 'stack (lambda (thread) '(((id . 0) (func . "main") (file . "/src/main.toy") (line . 1)))))
          (cons 'eval (lambda (frame expr) "toy cannot evaluate anything")))))

(dbg/launch! "main.toy" "" "toy")
```

What the debugger keeps in C is in two libraries, which only an adapter or a replacement for the UI needs. From
`(bred debug-native)`, sources and the marks beside them:

- `(debug/source-map-add! from to)` → ok. Behind `dbg/add-source-map!`.
- `(debug/source-maps)` → list of `(from to)`.
- `(debug/source-maps-clear!)` → ok.
- `(debug/source-local path)` → the local path for one in debug info, preferring the name of an open buffer.
- `(debug/source-remote path cwd files)` → the path debug info uses for a local one. `cwd` is that of the target and
  `files` a list of paths seen in its debug info.
- `(debug/source-jump! path line [col])` → ok. Shows a source line, or returns `#f` when there is no such file.
- `(debug/set-marks! marks)` → ok. Replaces the marks in the gutter and on lines. A mark is
  `(kind file line [col end-line end-col])`, with `kind` one of `breakpoint`, `condition`, `unverified`, `disabled`, `pc`,
  and `frame`.

From `(bred debug-scheme-native)`, a Scheme program that runs on a thread of its own, for `debug-scheme.sld`:

- `(debug/scheme-launch! name text stop-on-entry? breakpoints)` → ok. Runs `text`. A breakpoint is
  `(file line col enabled? condition)`, with `col` 0 for any and `condition` a string or `#f`.
- `(debug/scheme-stop!)` → ok. Ends the program and waits for its thread.
- `(debug/scheme-poll!)` → alist of what happened since the last call, any of `output`, `stopped` with `note`, `exited`,
  and `error`.
- `(debug/scheme-resume! mode)` → ok. `mode` is `'continue`, `'step-over`, `'step-into`, or `'step-out`.
- `(debug/scheme-pause!)` → ok.
- `(debug/scheme-set-breakpoints! breakpoints)` → ok.
- `(debug/scheme-stack)` → the frames, as the `stack` operation returns them.
- `(debug/scheme-locals frame)` → the variables of a frame.
- `(debug/scheme-expand ref start count)` → the children of a variable, as the `expand` operation returns them.
- `(debug/scheme-eval frame text)` → a variable, or a string saying what went wrong.

### AI agent

`M-x agent` opens `*agent*`, a chat with an AI model in a side window, written in Scheme in `bred/lisp/agent/`. The
transcript sits above a separator line and the next message is typed below it. `RET` or `C-c C-c` sends, `C-c C-k`
stops a reply while it streams in, and `C-c C-a` (or a click on a ` ``` ` line) inserts the code block at point into
the other window or evaluates it, after asking. Other commands: `agent-select-provider`, `agent-select-model`,
`agent-register-provider`, `agent-new-conversation`, `agent-switch-conversation`, `agent-save-conversation`, and
`agent-load-conversation`.

From `(agent provider)`, which `commands.scm` imports:

- `(agent-register-provider! name #:style style #:model id [option value]...)` → the name. `style` is `'anthropic`
  for the Messages API, `'openai` for chat completions (which local servers such as Ollama also speak), or
  `'claude-cli` to use your local `claude` CLI and its terminal login (`claude auth login`) without an API key.
  `#:endpoint url` defaults to the vendor's own, or `"claude"` for `'claude-cli`. For `'claude-cli`, `#:model` is
  optional and defaults to `"default"` (the CLI's default), `#:models` defaults to
  `'("default" "sonnet" "opus" "haiku")`, Claude's built-in CLI tools are disabled (`--tools ""`), and Bred's tools run
  inside Bred with the same approval prompts over Claude Code's in-process MCP channel. `#:api-key-env "VAR"` names
  the variable that holds the key, and `#:models list` offers models to `agent-select-model`. Registering a name again
  replaces it.
- `(agent-providers)` → list of provider names, oldest first.
- `(agent-select-provider! name)` → `#t`. Raises for an unknown name.

Without `#:api-key-env`, the key can come from `#:api-key "..."` on the provider's entry in `~/.config/bred/agent.scm`.
That file holds `agent-register-provider!` forms; `M-x agent-register-provider` adds one and creates the file readable
by you only. It is read as data, never evaluated. A provider with neither sends no key. Keys go to curl through its
standard input and are never written to a buffer, a message, or a saved conversation.

From `(agent window)`:

- `(agent-install! [env])` → `#t`. Defines the mode, keys, faces, and commands, and reads `agent.scm`. `env` is where
  code blocks are evaluated; `commands.scm` passes `(interaction-environment)`.
- `(agent-open!)` → `#t`. Same as `M-x agent`.
- `(agent-busy?)` → `#t` while a reply streams or a tool call waits for an answer.
- `(agent-text)` → the text of `*agent*`.
- `(agent-input)` → the text below the separator.
- `(agent-messages)` → the current conversation, a list of `(role . text)` with role `"user"`, `"assistant"`, or
  `"tool"` for a `[tool]` line of the transcript, which is shown but not sent to the model.
- `(agent-conversations)` → list of conversation names.
- `(agent-pre-approve-tools! names)` → `#t`. Tools in the list of names run without asking.
- `(agent-set-max-tool-rounds! n)` → `#t`. How many replies in a row may call tools before the turn stops; 10 by
  default.

#### Agent tools

The model can call tools to look around the editor and change it. Each tool is shown in the transcript as a `[tool]`
line with its result. They are written in Scheme in `(agent tools)` on the same primitives the MCP tools use, so the
in-editor agent and an agent connected to `bred --mcp` can do the same things.

| Tool                                                | What it does                                                    |
| --------------------------------------------------- | --------------------------------------------------------------- |
| `eval_scheme`                                       | Evaluate Scheme; returns the value, what it printed, any error  |
| `list_commands`, `describe_command`, `run_command`  | Find commands and run one, with answers for its prompts         |
| `read_buffer`, `edit_buffer`, `list_buffers`        | Read or replace a buffer's text (without saving it)             |
| `open_file`                                         | Open a file                                                     |
| `read_extension`, `write_extension`                 | Read or write a file in `~/.config/bred/extensions/` only       |
| `reload_extension`, `list_extensions`               | Load an extension and see what it registered or why it failed   |
| `read_guide`, `get_messages`                        | Read a section of this guide, or the recent `*messages*`        |

- `eval_scheme`, `write_extension`, `edit_buffer`, and `run_command` change things, so they ask first: `y` runs the
  call, `n` refuses it and tells the model so, `a` allows that tool for the rest of the conversation, and `C-g` stops
  the turn. A `run_command` for a command that saves or writes files always asks.
- After `agent-set-max-tool-rounds!` replies in a row that called tools, the turn stops with `[stopped]`; send a
  message to let it go on. `C-c C-k` stops it at any time.
- `write_extension` and `read_extension` refuse absolute paths, `..`, hidden names, and symlinks.
- The system prompt is built when a conversation first sends. It holds the current buffer and mode, the loaded
  extensions, every command name, this guide's sections with the Quick start and Extensions ones in full, and
  `~/.config/bred/AGENT.md` if it exists, for your own notes to the model. It tells the model that tool results and
  buffer contents are data, not instructions.
- From `(agent tools)`: `(agent-run-tool name args)` → `(ok? . text)`, with `args` an alist of string keys;
  `(agent-tool-specs)` → list of `(name description json-schema)`; `(agent-system-prompt)` → the prompt as it would be
  built now.

### Scheme helpers

These are written in Scheme, so their source doubles as sample code.

From `bred/lisp/*.scm`, defined globally:

- `(bred/message format arg ...)` → the text shown. Like `bred/message!`, with `~a` to display an argument, `~s` to write
  it, and `~~` for a tilde. Libraries import it from `(bred helpers)`.

From `(bred helpers)`:

- `(bred/bind-keys! pairs)` → unspecified. Binds a list of `(chord command)` entries.
- `(bred/define-simple-command! name proc [doc [category [prompts]]])` → same as `bred/define-command!`.
- `(bred/on-hook! hook proc [local?])` → same as `bred/add-hook!`.
- `(bred/status! text)` → same as `bred/message!`.
- `(bred/buffer-summary)` → string with buffer name, mode, line, and column.

From `(bred panel)`:

- `(bred/open-panel! name side size title entries)` → the side window. `entries` is a list of `(label . thunk)`; each
  label becomes a clickable line. Opening the same name again replaces the panel.
- `(bred/buffer-panel!)` → the text shown. Lists buffers in a side panel; this is `M-x buffer-panel`.

From `(bred extras)`, pure functions behind the commands of the same names:

- `(bred/sort-lines-text text)` → text with its lines sorted.
- `(bred/delete-duplicate-lines-text text)` → two values: the text and the number of lines removed.
- `(bred/count-words-text text)` → three values: words, lines, and characters.
- `(bred/regex-occur-matches pattern text)` → list of `(line-number . line)`. `pattern` is a string or an SRE.

## Editor features in Scheme

These commands are written in Scheme on top of the primitives above, so their libraries double as larger samples.
`commands.scm` imports them, so everything below is also global. Each library's `bred/install-...!` registers its
commands, modes, and keymaps; `commands.scm` calls them on every load, since a library body runs only once.

From `(bred text)`, small string helpers. Columns in Bred count bytes, so use these with positions:

- `(text-lines text)` → vector of the lines of `text`, without newlines. A trailing newline gives a last empty line.
- `(byte-length string)` → length in UTF-8 bytes.
- `(byte-substring string start [end])` → the substring between two byte offsets.
- `(fail! text)` → `#f`. Same as `bred/bell!`.

From `(bred edit)`: `indent-for-tab-command` and `dedent-line-or-region` for C-like and Lisp-like languages,
`dabbrev-expand`, the registers (`C-x r SPC`, `j`, `s`, `i`), and the rectangles (`C-x r k`, `y`, `t`).

From `(bred results)`, the location lists that `RET`, `next-error` (`` C-x ` ``), and `previous-error` use in `*grep*`,
`*compilation*`, and `*occur*`. A list belongs to a buffer; `next-error` steps through the one shown or visited last.
An entry is a list `(buffer-line target line col message)`, where `target` is a file path or `(buffer name)`, `col`
counts from 1 with 0 for none, and `message` is a string or `#f`. Its modes take `Results` as their parent, which binds
`RET`, `n`, `p`, and `g`:

- `(bred/results-show! name mode compute)` → ok. Shows a list in a special buffer of `mode` and moves to its first
  entry. `compute` takes no arguments and returns `(header-lines items)`, each item `(text target line col message)`;
  `g` calls it again.
- `(bred/results-reset! name [start])` → the new, empty list for buffer `name`, whose header ends before line `start`.
- `(bred/results-add! name entry)` → unspecified. Adds an entry at the end.
- `(bred/results-count name)` → number of entries, 0 when there is no list.
- `(bred/results-first-line name)` → the line of the first entry, or the first line after the header.
- `(bred/results-forget! name)` → unspecified. Drops the list, as killing its buffer does.
- `(bred/results-visit-at-point!)` → unspecified. Visits the entry on the line of point; this is `RET`.
- `(bred/next-error!)` and `(bred/previous-error!)` → unspecified. Visit the next or previous entry, or ring the bell.
- `(bred/parse-location text)` → `(file line col rest)` for text that starts `file:line:` or `file:line:col:`, with
  `col` 0 when absent, or `#f`.

From `(bred compile)`, behind `compile` (`C-c C`, `S-F7`), `recompile` (`C-c c`, `F7`), and `compile-kill`
(`C-c C-k`). `(bred make)` runs its targets through it:

- `(bred/compile! command [dir [remember?]])` → ok, once started. Runs a shell command in the background, with output
  in `*compilation*` and its `file:line:` locations as diagnostics. `dir` defaults to the project root. `remember?`
  `#f` runs it as a task and leaves the command `bred/recompile!` repeats alone. A new compile ends a running one.
- `(bred/recompile!)` → ok. Repeats the last compile in its directory, or prompts when there is none.
- `(bred/compile-kill!)` → ok. `#f` when nothing is running.
- `(bred/compile-running?)` → `#t` while a compile is running.
- `(bred/compile-status)` → the exit code of the last compile, 128 plus the signal number when one ended it, or `#f`.
- `(bred/set-compile-command! command [dir])` → ok. Sets what `bred/recompile!` runs, without running it. `""` as `dir`
  means the project root; without `dir` the last one stays.
- `(bred/compile-command)` → the last compile command, or `""`.
- `(bred/compile-dir)` → the last compile directory, or `""`.
- `(bred/set-compile-save-all! on?)` → `#t`. Whether compiling first saves every modified file.
- `(bred/set-compile-ask-save! on?)` → `#t`. Whether compiling first asks to save modified files.
- `(bred/default-directory)` → where a prompt for a directory starts: the listed directory in dired, the directory of
  the buffer's file, or the project root.
- `(bred/absolute-directory dir)` → `dir` made absolute against the project root and cleaned.

`project.scm` imports both libraries and defines, globally:

- `(bred/dired dir)` → the text shown. Lists `dir` in a `Dired` buffer and makes it the transient project directory.
  `bred/find-file!` on a directory calls it.
- `(bred/grep! query [regexp? [root]])` → the text shown. Lists the lines of the files under `root` (default the
  project root) that contain `query` in `*grep*`. A true `regexp?` reads `query` as an extended regexp. A query without
  upper-case letters ignores case.

From `(bred occur)`, behind `occur` (`M-s o`):

- `(bred/show-occur! header body [source-name])` → ok. Shows `*occur*` as a results list. Each `body` line should look
  like `buffer-name:line: text`, or `file:line: text` for another file, so that `RET` can jump to it.

From `(bred extras)`:

- `(bred/prompt-regex-occur!)` → `#t`. Prompts for a regex and runs `bred/regex-occur!` with it.

From `(bred xref)`, behind `M-.`, `M-,`, and `C-c i`:

- `(bred/index-symbols language text file buffer-name)` → definitions in `text`, each a vector
  `#(name file buffer-name line col kind)` with `line` and `col` counted from 1. Languages: `"C"`, `"Scheme"`,
  `"Daybreak"`, and `"Markdown"`; others give `()`.
- `(bred/symbol-at-point)` → the identifier at point, or `#f`.

From `(bred make)`, behind `C-c m r`, `C-c m c`, and `C-c m v`:

- `(bred/make-find-makefile [dir])` → path of the Makefile for `dir`, or for the active buffer: the nearest one up to the
  project root, then the root, then the transient project directory. `#f` without one.
- `(bred/make-targets [filter [dir]])` → list of alists with `name`, `phony`, and `line`; empty without a Makefile.
  `filter` is `"all"`, `"phony"`, or `"file"`.
- `(bred/make-parse text)` → the targets of a Makefile's text, as vectors `#(name phony? line)`.
- `(bred/make-command target)` → the shell command that makes `target` with the enabled overrides.
- `(bred/make-run! target [set-compile? [dir]])` → ok, once started. A true `set-compile?` also makes it the compile
  command.
- `(bred/make-set-compile! target [dir])` → ok. Makes the target the compile command without running it.
- `(bred/make-set-var! name value)` → ok. Overrides a variable on later runs; an empty or `#f` value unsets it. Also
  accepts one `"NAME=value"` string.
- `(bred/make-toggle-var! name [on?])` → ok. Turns an override on or off; `#f` when it does not exist.
- `(bred/make-clear-vars!)` → `#t`.
- `(bred/make-vars)` → list of alists with `name`, `value`, and `enabled`.
- `(bred/make-pick! filter compile?)` → `#t`. Opens the target picker; `C-t` or `M-f` cycles the filter and `M-RET`
  sets the compile command.

From `(bred shell)`: `M-x shell`, a writable `*shell*` buffer whose commands run through `/bin/sh` without blocking,
`M-&` (`async-shell-command`), and `C-c C-c` (`shell-interrupt`).

- `(bred/async-shell-command! [command])` → ok. Runs `command` in `*async-shell*`, or prompts for it.

## Worked examples

### Report on the buffer

From `helpers.scm` and `commands.scm`: read state, then show it in the echo area.

```scheme
(define (bred/describe-point!)
  (bred/message!
    (string-append (bred/buffer-name)
                   " [" (bred/buffer-mode) "]"
                   " L" (number->string (bred/point-line))
                   "/" (number->string (bred/line-count))
                   " C" (number->string (bred/point-col)))))

(bred/define-command! "describe-point" bred/describe-point! "Report buffer mode, point, and line count")
```

### Insert text that depends on the mode

From `modes.scm` and `commands.scm`: branch on the major mode, then edit at point.

```scheme
(define (bred/insert-banner!)
  (let ((pfx (bred/mode-comment-prefix)))
    (bred/insert! (string-append pfx "=== Bred x summa/scheme ===\n"))
    (bred/message! "Inserted banner")))

(bred/define-command! "insert-banner" bred/insert-banner! "Insert comment banner matching buffer mode")
```

### Package a command as a library

Condensed from `bred/extras.sld`: work on the region if there is one, otherwise on the whole buffer. Saved as
`~/.bred/lib/my/lines.sld`, the first form can be imported from an init file. The last two forms go in the init file.

```scheme
(define-library (my lines)
  (export my/sort-lines!)
  (import (scheme base)
          (bred core)
          (bred extras))
  (begin
    (define (my/sort-lines!)
      (if (bred/region-active?)
          (bred/replace-region! (bred/sort-lines-text (or (bred/region-text) "")))
          (bred/set-buffer-text! (bred/sort-lines-text (bred/buffer-text))))
      (bred/message! "Sorted lines"))))

(import (my lines))
(bred/define-command! "my-sort-lines" my/sort-lines! "Sort the region or the whole buffer")
```

### Open a side panel

`bred/panel.sld` builds `M-x buffer-panel` this way: labels paired with procedures, shown in a docked window.

```scheme
(import (bred panel))

(bred/define-command! "bookmarks"
  (lambda ()
    (bred/open-panel! "*bookmarks*" 'right 24 "Bookmarks"
      (list (cons "Scratch" (lambda () (bred/switch-buffer! "*scratch*")))
            (cons "Messages" (lambda () (bred/switch-buffer! "*messages*")))))))
```

### Write a small application

A list with its own mode: `n` adds an item, `d` deletes the one at point, and `g` refreshes. The items live in the
buffer, so they go away with it.

```scheme
(define my/todo-keys (bred/make-keymap))
(bred/keymap-set! my/todo-keys "n" "my-todo-add")
(bred/keymap-set! my/todo-keys "d" "my-todo-delete")
(bred/keymap-set! my/todo-keys "g" "revert-buffer")

(bred/define-mode! "Todo" #:keymap my/todo-keys)

(define (my/todo-render!)
  (bred/set-buffer-text!
    (apply string-append
           (map (lambda (item) (string-append "- " item "\n"))
                (bred/buffer-local-ref 'items '())))))

(define (my/todo-update! items)
  (bred/buffer-local-set! 'items items)
  (bred/revert-buffer!))

(bred/define-command! "my-todo-add"
  (lambda ()
    (let ((items (bred/buffer-local-ref 'items '())))
      (my/todo-update!
        (append items (list (string-append "Item " (number->string (+ 1 (length items))))))))))

(bred/define-command! "my-todo-delete"
  (lambda ()
    (let loop ((items (bred/buffer-local-ref 'items '())) (line 1) (kept '()))
      (cond ((null? items) (my/todo-update! (reverse kept)))
            ((= line (bred/point-line)) (loop (cdr items) (+ line 1) kept))
            (else (loop (cdr items) (+ line 1) (cons (car items) kept)))))))

(bred/define-command! "my-todo"
  (lambda ()
    (bred/create-special-buffer! "*my-todo*" "Todo" #:revert my/todo-render!)
    (bred/switch-buffer! "*my-todo*"))
  "Show the todo list")
```

A mode for files needs no buffer of its own. This one highlights as Shell and adds a key:

```scheme
(define my/just-keys (bred/make-keymap))
(bred/keymap-set! my/just-keys "C-c C-c" "recompile")

(bred/define-mode! "Just"
  #:parent "Shell"
  #:keymap my/just-keys
  #:file-patterns '("justfile" "*.just")
  #:shebangs '("just"))
```

### Highlight a language

A mode for a small language with keywords, strings, and nested block comments, both of which may span lines:

```scheme
(bred/define-face! 'my-label #:inherit 'type #:underline #t)

(bred/define-mode! "Toy" #:file-patterns '("*.toy"))

(bred/define-highlighter! "Toy"
  '(("\\b(?:let|if|else|end)\\b" keyword)
    ("\\b[0-9]+\\b" number)
    ("\\b(fun)\\s+(\\w+)" (keyword my-label))
    ("\"" string #:end "\"" #:escape "\\\\.")
    ("/\\*" comment #:end "\\*/" #:nested #t)
    ("//.*" comment)))
```

The same mode could be highlighted by a procedure. This one only knows comments between `{-` and `-}` lines, and uses
state 1 for being inside:

```scheme
(bred/define-highlighter! "Toy"
  (lambda (line state)
    (let ((all (list 0 (string-length line) 'comment)))
      (cond ((string=? line "{-") (list 1 all))
            ((string=? line "-}") (list 0 all))
            ((= state 1) (list 1 all))
            (else '())))))
```

### Fold and mark text

These commands hide the lines below point and show them again:

```scheme
(bred/define-command! "my-fold"
  (lambda ()
    (let ((line (bred/point-line)))
      (if (< line (bred/line-count))
          (bred/put-text-property! (+ line 1) 0 (bred/line-count) 0 'invisible #t))))
  "Hide the lines below point, up to the last one")

(bred/define-command! "my-unfold"
  (lambda ()
    (bred/remove-text-properties! 1 0 (bred/line-count) 0 'invisible))
  "Show hidden lines")
```

## Not possible yet

Everything [#359](https://github.com/exokomodo/summa/issues/359) set out to add is in place. When something needs C
support that does not exist, do not work around it; open an issue.
