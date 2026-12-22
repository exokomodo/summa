; Scheme mode: file patterns and highlighting.
;
; A word is a run of anything but whitespace and ( ) [ ] " ; ' ` , — so `#` and `|` inside a word stay part of it.
; Each word is matched whole from its start: rules that start earlier win, so a later rule never fires inside a word.

(bred/define-mode! "Scheme"
  #:file-patterns '("*.scm" "*.ss" "*.sld")
  #:shebangs '("scheme" "guile" "gosh" "chibi-scheme")
  #:comment "; ")

(bred/define-highlighter! "Scheme"
  '((";.*" comment)
    ("#\\|" comment #:end "\\|#" #:nested #t)
    ("\"" string #:end "\"" #:escape "\\\\.")
    ; #\ then one character, then any letters: #\a, #\space, #\(
    ("#\\\\(?:.[A-Za-z]*)?" string)
    ("#\\(|,@|[][()'`,]" operator)
    ("(?:km/|bred/)[^\\x00-\\x20()[\\]\";'`,]*" builtin)
    (":[^\\x00-\\x20()[\\]\";'`,]*" constant)
    ; Bytes 0x80-0xff cannot start a word, as in the former C tokenizer (signed char), but can continue one.
    ; A word that is not a number: digits and dots then something else, or no digit after an optional sign. A sign on
    ; its own is left to the rule after next.
    ("[-+]?[0-9][0-9.]*[^\\x00-\\x20()[\\]\";'`,0-9.][^\\x00-\\x20()[\\]\";'`,]*|[^\\x00-\\x20\\x80-\\xff()[\\]\";'`,+0-9-][^\\x00-\\x20()[\\]\";'`,]*|[-+][^\\x00-\\x20()[\\]\";'`,0-9][^\\x00-\\x20()[\\]\";'`,]*"
     default
     #:words ((keyword "define" "lambda" "if" "cond" "else" "let" "let*" "letrec" "begin" "set!" "quote" "quasiquote"
                       "unquote" "unquote-splicing" "and" "or" "when" "unless" "define-syntax" "syntax-rules")
              (builtin "+" "-" "*" "/" "=" "<" ">" "<=" ">=" "not" "zero?" "null?" "pair?" "procedure?" "equal?" "eq?"
                       "eqv?" "cons" "car" "cdr" "list" "length" "list-ref" "quotient" "remainder" "modulo" "sin" "cos"
                       "sqrt" "abs" "floor" "min" "max" "number->string" "string-length" "string-ref" "string-append"
                       "char->integer")
              (constant "#t" "#f")))
    ("[-+]?[0-9][0-9.]*" number)
    ("[-+]" builtin)))
