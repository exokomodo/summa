;;; css.scm — the CSS mode (SCSS too) and its highlighter.

(bred/define-mode! "CSS"
  #:file-patterns '("*.css" "*.scss")
  #:comment "// ")

(bred/define-highlighter! "CSS"
  '(("/\\*" comment #:end "\\*/")
    ("//.*" comment)
    ("\"" string #:end "\"" #:escape "\\\\.")
    ("'" string #:end "'" #:escape "\\\\.")
    ("@[\\w-]*" preproc)
    ;; !important when no name character follows; the character after it is matched too, as regexes cannot look
    ;; ahead, so these list what it may be: a space or non-ASCII byte, or an operator. Before a quote, "/", "#",
    ;; ".", ":", "@", "_" or "!" it is left an operator and a name.
    ("(!important)(?:$|[\\x01-\\x20\\x80-\\xff])" (keyword))
    ("(!important)([$%&()*+,;<=>?\\[\\]\\\\^`{|}~\\x7f])" (keyword operator))
    ;; #name is a color when it is 3, 4, 6 or 8 hex digits, else a type such as an id selector.
    ("#[\\w-]*[g-zG-Z_-][\\w-]*" type)
    ("#(?:[0-9a-fA-F]{8}|[0-9a-fA-F]{6}|[0-9a-fA-F]{3,4})\\b" constant)
    ("#[\\w-]*" type)
    ("--[\\w-]*" builtin)
    ("\\.[A-Za-z_-][\\w-]*" type)
    ;; A name is a builtin before "(", a type (a property) before a ":" that is not "::", and plain otherwise. The
    ;; colon is matched with it, so these also color what the colon starts: a pseudo-class, "::" or an operator.
    ("([A-Za-z_-][\\w-]*)(\\()" (builtin operator))
    ("[A-Za-z_-][\\w-]*[ \t]*(::[\\w-]*)" (keyword))
    ("([A-Za-z_-][\\w-]*)[ \t]*(:[A-Za-z-][\\w-]*)" (type keyword))
    ("([A-Za-z_-][\\w-]*)[ \t]*(:)" (type operator))
    (":(?::|[A-Za-z-])[\\w-]*" keyword)
    ("\\.?[0-9][0-9.]*[A-Za-z%]*" number)
    ("[A-Za-z_-][\\w-]*" default)
    ;; Every other printable ASCII character is an operator.
    ("[!#$%&()*+,./:;<=>?@\\[\\]\\\\^`{|}~\\x7f]" operator)))
