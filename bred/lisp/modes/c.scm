;;; c.scm — the C mode and its highlighter (C, C++ and their headers).

(bred/define-mode! "C"
  #:file-patterns '("*.c" "*.h" "*.cc" "*.cpp" "*.cxx" "*.hh" "*.hpp" "*.hxx")
  #:comment "// ")

;; Leading "blanks" are control characters, spaces, and the bytes of UTF-8 sequences.
(bred/define-highlighter! "C"
  '(;; A preprocessor line after leading blanks; a trailing backslash continues it on the next line.
    ("^([\\x00-\\x20\\x80-\\xff]*)(#(?:.*[^\\\\\\r])?\\r*)$" (#f preproc))
    ("#.*\\\\\\r*$" preproc #:end "[^\\\\\\r]\\r*$|^\\r+$")
    ("//.*" comment)
    ("/\\*" comment #:end "\\*/" #:nested #t)
    ;; Strings and character constants may run onto the next line.
    ("\"" string #:end "\"" #:escape "\\\\.")
    ("'" string #:end "'" #:escape "\\\\.")
    ;; Hex, binary or decimal (digits and dots, then an exponent), then u, l and f suffixes.
    ("(?:0[xX][0-9a-fA-F]*|0[bB][01]*|[0-9][0-9.]*(?:[eE][+-]?[0-9]*)?)[uUlLfF]*" number)
    ("[A-Za-z_][A-Za-z0-9_]*" default
     #:words ((keyword "auto" "break" "case" "const" "continue" "default" "do" "else"
                       "enum" "extern" "for" "goto" "if" "inline" "register" "restrict"
                       "return" "sizeof" "static" "struct" "switch" "typedef" "typeof" "union"
                       "volatile" "while" "constexpr" "alignas" "alignof" "static_assert")
              (type "void" "char" "short" "int" "long" "float" "double" "signed"
                    "unsigned" "bool" "size_t" "ssize_t" "ptrdiff_t" "int8_t" "int16_t" "int32_t"
                    "int64_t" "uint8_t" "uint16_t" "uint32_t" "uint64_t" "FILE" "BredBuffer" "BredEditor"
                    "BredPane" "KmEngine" "KmDrawList" "KmRect" "KmColor")
              (constant "true" "false" "nullptr" "NULL" "EOF")))
    ;; Every other printable ASCII character is an operator.
    ("[!-/:-@[-^`{-~\\x7f]" operator)))
