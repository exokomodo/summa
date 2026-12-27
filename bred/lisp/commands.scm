; Bred Scheme M-x command definitions

(define-syntax defcmd
  (syntax-rules ()
    ((defcmd name body ...)
     (bred/define-command! name (lambda () body ...)))))

(import (bred extras))
(import (bred panel))
(import (bred edit) (bred occur) (bred xref) (bred make) (bred shell) (bred text))

; Library bodies run once, so each library registers its commands, modes, and keymaps here on every load.
(bred/install-edit!)
(bred/install-occur!)
(bred/install-xref!)
(bred/install-make!)
(bred/install-shell!)

(bred/define-command! "word-count" bred/word-count! "Count words, lines, and characters in buffer")
(bred/define-command! "sort-lines" bred/sort-lines! "Sort lines lexicographically using (scheme sort)")
(bred/define-command! "delete-duplicate-lines"
                      bred/delete-duplicate-lines!
                      "Remove duplicate lines using (scheme set)")
(bred/define-command! "count-words" bred/count-words! "Count words, lines, and chars using (scheme regex)")
(bred/define-command! "regex-occur" bred/regex-occur! "List lines matching regex using (scheme regex)" "Scheme" #t)
(bred/define-command! "duplicate-line" bred/duplicate-line! "Duplicate current line below point")
(bred/define-command! "insert-banner" bred/insert-banner! "Insert comment banner matching buffer mode")
(bred/define-command! "describe-point" bred/describe-point! "Report buffer mode, point, and line count")
(bred/define-command! "theme-preset-amber" bred/theme-preset-amber! "Apply amber accent and cursor theme preset")
(bred/define-command! "theme-preset-default" bred/theme-preset-default! "Restore default theme colors")
(bred/define-command! "buffer-panel" bred/buffer-panel! "Open a side panel listing buffers; click or RET to visit one")

(bred/define-command! "goto-line"
  (lambda ()
    (bred/read-string "Goto line: "
      (lambda (text)
        (let ((n (string->number (string-trim text))))
          (if (and n (exact-integer? n))
              ; ponytail: no longer echoes a diagnostic on the target line; add a primitive for it if missed.
              (bred/message! (string-append "Line " (number->string (bred/goto-line! n))))
              (bred/bell! "Not a line number"))))))
  "Jump cursor to 1-based line number" "Search" '("Line number"))

(bred/define-command! "load-file"
  (lambda ()
    (bred/read-file-name "Load Scheme file: "
      (lambda (path)
        (guard (e (#t (bred/bell! (if (error-object? e) (error-object-message e) "Load failed"))))
          (bred/load-file path)
          (bred/message! (string-append "Loaded " path))))))
  "Load and evaluate a Scheme file from disk" "Scheme" '("Scheme file path"))

; Prompts with the known extension names and runs action on the chosen one, reporting with verb.
(define (bred/extension-command prompt action verb)
  (lambda ()
    (bred/completing-read prompt
      (lambda (input)
        (let loop ((es (bred/list-extensions)) (acc '()))
          (cond ((null? es) (reverse acc))
                ((string-prefix? input (cdr (assq 'name (car es)))) (loop (cdr es) (cons (cdr (assq 'name (car es))) acc)))
                (else (loop (cdr es) acc)))))
      (lambda (name)
        (guard (e (#t (bred/bell! (string-append "Extension error: "
                                                 (if (error-object? e) (error-object-message e) "failed")))))
          (action name)
          (bred/message! (string-append verb " extension " name)))))))

(bred/define-command! "load-extension" (bred/extension-command "Load extension: " bred/load-extension! "Loaded")
                      "Load an extension by name or path" "Scheme" '("Extension name, .scm file, or directory"))
(bred/define-command! "reload-extension" (bred/extension-command "Reload extension: " bred/reload-extension! "Reloaded")
                      "Reload an extension from disk" "Scheme" '("Extension name"))
(bred/define-command! "unload-extension" (bred/extension-command "Unload extension: " bred/unload-extension! "Unloaded")
                      "Remove everything an extension registered" "Scheme" '("Extension name"))

(bred/define-command! "project-set-transient-dir"
  (lambda ()
    (bred/read-file-name "Transient project dir: " bred/project-set-transient-dir!
      #:initial (let ((dir (bred/project-transient-dir)) (root (bred/project-root)))
                  (cond ((not (string=? dir "")) dir)
                        ((not (string=? root "")) root)
                        (else (bred/expand-file-name "."))))))
  "Set soft transient project directory for buffers" "Project & Build" '("Directory"))
(bred/define-command! "project-clear-transient-dir" bred/project-clear-transient-dir!
                      "Clear soft transient project directory" "Project & Build")

(for-each
  (lambda (m)
    (bred/define-command! (car m)
      (lambda ()
        (bred/message! (string-append "Major mode: " (cadr m))) ; first, so a mode-hook message wins
        (bred/set-buffer-mode! (cadr m)))
      (car (cddr m)) "Modes"))
  '(("scheme-mode" "Scheme" "Enable Scheme major mode")
    ("c-mode" "C" "Enable C/C23 major mode")
    ("daybreak-mode" "Daybreak" "Enable Daybreak major mode")
    ("dron-mode" "DRON" "Enable Dron major mode")
    ("markdown-mode" "Markdown" "Enable Markdown major mode")
    ("bazel-mode" "Bazel" "Enable Bazel/Starlark major mode")
    ("clojure-mode" "Clojure" "Enable Clojure/EDN major mode")
    ("rust-mode" "Rust" "Enable Rust major mode")
    ("go-mode" "Go" "Enable Go major mode")
    ("typescript-mode" "TypeScript" "Enable TypeScript major mode")
    ("javascript-mode" "JavaScript" "Enable JavaScript major mode")
    ("html-mode" "HTML" "Enable HTML/XML/SVG major mode")
    ("css-mode" "CSS" "Enable CSS/SCSS major mode")
    ("json-mode" "JSON" "Enable JSON/JSONL/JSONC major mode")
    ("yaml-mode" "YAML" "Enable YAML major mode")
    ("toml-mode" "TOML" "Enable TOML major mode")
    ("sh-mode" "Shell" "Enable Shell major mode")
    ("makefile-mode" "Makefile" "Enable Makefile major mode")
    ("fundamental-mode" "Fundamental" "Enable plain Fundamental mode")))

; The debugger, from bred/lisp/bred/debug-*.sld.
(import (bred debug) (bred debug-ui))
(bred/install-debugger! (interaction-environment))
; Older names.
(define bred/dbg-add-source-map! dbg/add-source-map!)
(define bred/dbg-clear-source-maps! dbg/clear-source-maps!)

; The Bible reader: M-x bible and the other bible-* commands.
(import (bible reader))

; M-x agent and friends, from bred/lisp/agent/.
(import (agent provider) (agent window))
(agent-install! (interaction-environment))
