;;; go.scm — the Go mode and its highlighter.

(bred/define-mode! "Go"
  #:file-patterns '("*.go")
  #:comment "// ")

(bred/define-highlighter! "Go"
  '(("//.*" comment)
    ("/\\*" comment #:end "\\*/")
    ;; Raw strings, strings and runes may run onto the next line.
    ("`" string #:end "`")
    ("\"" string #:end "\"" #:escape "\\\\.")
    ("'" string #:end "'" #:escape "\\\\.")
    ;; Hex, octal, binary or decimal, then an optional imaginary i (or n).
    ("(?:0[xX][0-9a-fA-F_]*|0[oO][0-7_]*|0[bB][01_]*|[0-9][0-9_]*(?:\\.[0-9][0-9_]*)?(?:[eE][+-]?[0-9_]*)?)[in]?"
     number)
    ("[A-Za-z_][A-Za-z0-9_]*" default
     #:words ((keyword "break" "case" "chan" "const" "continue" "default" "defer" "else" "fallthrough"
                       "for" "func" "go" "goto" "if" "import" "interface" "map" "package"
                       "range" "return" "select" "struct" "switch" "type" "var")
              (type "any" "bool" "byte" "comparable" "complex64" "complex128" "error" "float32"
                    "float64" "int" "int8" "int16" "int32" "int64" "rune" "string"
                    "uint" "uint8" "uint16" "uint32" "uint64" "uintptr")
              (builtin "append" "cap" "clear" "close" "complex" "copy" "delete" "imag" "len"
                       "make" "max" "min" "new" "panic" "print" "println" "real" "recover")
              (constant "true" "false" "nil" "iota")))
    ;; Every other printable ASCII character is an operator.
    ("[!-/:-@[-^`{-~\\x7f]" operator)))
