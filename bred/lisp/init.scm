; Bred Scheme init library loaded from disk on startup.
; Edit files in bred/lisp/ or ~/.config/bred/init.scm and run M-x reload-init.

(bred/load-file "helpers.scm")
(bred/load-file "theme.scm")
(bred/load-file "modes.scm")
(bred/load-file "project.scm")

; The built-in language modes: file patterns, comments and highlighters. The user init file and extensions load after
; these, so they can redefine any of them. YAML and TOML come before Markdown, whose frontmatter they highlight.
(for-each (lambda (lang) (bred/load-file (string-append "modes/" lang ".scm")))
          '("scheme" "c" "daybreak" "dron" "yaml" "toml" "markdown" "bazel" "clojure" "rust" "go" "typescript"
            "javascript" "html" "css" "json" "shell" "makefile"))

(bred/load-file "commands.scm")
(bred/load-file "keybindings.scm")
(bred/load-file "scratch.scm")
(bred/load-file "bagit/main.scm")
(bred/load-file "file-tree.scm")
(bred/load-file "profile.scm")
