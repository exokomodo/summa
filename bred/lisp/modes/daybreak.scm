; Daybreak mode: file patterns and highlighting.

(bred/define-mode! "Daybreak"
  #:file-patterns '("*.day")
  #:comment "? ")

(bred/define-highlighter! "Daybreak"
  '(("\"" string #:end "\"" #:escape "\\\\.")
    ; a #! line is a comment wherever it is, not only on the first line
    ("\\?.*|^#!.*" comment)
    ("0[xX][0-9a-fA-F]*[uUlLfF]*|0[bB][01]*[uUlLfF]*|[0-9][0-9.]*(?:[eE][-+]?[0-9]*)?[uUlLfF]*" number)
    ("[A-Za-z_][A-Za-z0-9_]*"
     default
     #:words ((keyword "fun" "do" "end" "let" "mut" "set" "type" "struct" "union" "enum" "is" "match" "new" "import"
                       "importc" "return")
              (type "int" "i8" "i16" "i32" "i64" "u8" "u16" "u32" "u64" "f32" "f64" "bool" "str" "void")
              (constant "true" "false")
              (builtin "print" "println" "len" "push")))
    ; Bytes 0x80-0xff are left uncolored, as in the former C tokenizer (signed char).
    ; every other character that is not whitespace, a byte at a time
    ("[^\\x00-\\x20\\x80-\\xff]" operator)))
