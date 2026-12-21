;;; markdown.scm — the Markdown mode and its highlighter.
;;;
;;; Front matter on the first line is YAML (---) or TOML (+++), highlighted by those modes.

(bred/define-mode! "Markdown"
  #:file-patterns '("*.md" "*.markdown")
  #:comment "<!-- ")

(bred/define-highlighter! "Markdown"
  '(("^---[ \t\\r]*$" preproc #:end "^(?:---|\\.\\.\\.)[ \t\\r]*$" #:inner "YAML" #:first-line #t)
    ("^\\+\\+\\+[ \t\\r]*$" preproc #:end "^\\+\\+\\+[ \t\\r]*$" #:inner "TOML" #:first-line #t)
    ;; A code fence; every line inside it is a string.
    ("^```.*" comment #:end "^```.*" #:inner ((".+" string)))
    ("^#.*" keyword)
    ("^>.*" comment)
    ("^[-*+] " operator)
    ("`[^`]*`?" string)
    ("\\*\\*(?:[^*]|\\*[^*])*\\*\\*" builtin)
    ;; Bold left open stops one character short of the end of the line, which can still open inline code.
    ("(\\*\\*.*)(?:(`)|.)" (builtin string))
    ("\\*\\*" builtin)))
