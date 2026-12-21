;;; toml.scm — the TOML mode and its highlighter.

(bred/define-mode! "TOML"
  #:file-patterns '("*.toml")
  #:comment "# ")

(bred/define-highlighter! "TOML"
  '(;; A table header runs to a comment. It starts a line, or follows nothing but blanks and plain words: names that
    ;; are not true or false. The long alternation spells "a word that is neither true nor false", since a regex has no
    ;; lookahead; \b keeps it from splitting one of those two.
    ("^(?:[\\x01-\\x20\\x80-\\xff]+|\\b(?:[A-Za-eg-su-z_][A-Za-z0-9_.-]*|t(?:[A-Za-qs-z0-9_.-][A-Za-z0-9_.-]*|r(?:[A-Za-tv-z0-9_.-][A-Za-z0-9_.-]*|u(?:[A-Za-df-z0-9_.-][A-Za-z0-9_.-]*|e[A-Za-z0-9_.-]+)?)?)?|f(?:[A-Zb-z0-9_.-][A-Za-z0-9_.-]*|a(?:[A-Za-km-z0-9_.-][A-Za-z0-9_.-]*|l(?:[A-Za-rt-z0-9_.-][A-Za-z0-9_.-]*|s(?:[A-Za-df-z0-9_.-][A-Za-z0-9_.-]*|e[A-Za-z0-9_.-]+)?)?)?)?))*(\\[[^#]*)"
     (preproc))
    ("#.*" comment)
    ("\"\"\"" string #:end "\"\"\"")
    ("'''" string #:end "'''")
    ("\"(?:[^\"\\\\]|\\\\.?)*\"?" string)
    ("'[^']*'?" string)
    ("[-+]?[0-9][0-9A-Fa-f_.:TZxob+-]*" number)
    ;; A bare key is a word that = follows.
    ("([A-Za-z_][A-Za-z0-9_.-]*)[ \t]*(=)" (keyword operator))
    ("[A-Za-z_][A-Za-z0-9_.-]*" default #:words ((constant "true" "false")))
    ;; Every other printable ASCII character is an operator.
    ("[\\x21-\\x7f]" operator)))
