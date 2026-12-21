;;; javascript.scm — the JavaScript mode and its highlighter.
;;; Keep in step with typescript.scm: the two differ only in TypeScript's extra keywords and its types.

(bred/define-mode! "JavaScript"
  #:file-patterns '("*.js" "*.jsx" "*.mjs" "*.cjs")
  #:shebangs '("node" "deno" "bun")
  #:comment "// ")

(bred/define-highlighter! "JavaScript"
  '(("^#!.*" preproc)
    ("//.*" comment)
    ("/\\*" comment #:end "\\*/")
    ("@[\\w$]*" preproc)
    ;; Template literals and strings may run onto the next line; ${...} is not looked into.
    ("`" string #:end "`" #:escape "\\\\.")
    ("\"" string #:end "\"" #:escape "\\\\.")
    ("'" string #:end "'" #:escape "\\\\.")
    ;; Hex, octal, binary or decimal, then an optional BigInt n (or i).
    ("(?:0[xX][0-9a-fA-F_]*|0[oO][0-7_]*|0[bB][01_]*|[0-9][0-9_]*(?:\\.[0-9][0-9_]*)?(?:[eE][+-]?[0-9_]*)?)[in]?"
     number)
    ("[A-Za-z_$][\\w$]*" default
     #:words ((keyword "async" "await" "break" "case" "catch" "class" "const" "continue" "debugger"
                       "default" "delete" "do" "else" "export" "extends" "finally" "for" "from"
                       "function" "get" "if" "import" "in" "instanceof" "let" "new" "of"
                       "return" "set" "static" "super" "switch" "this" "throw" "try" "typeof"
                       "var" "void" "while" "with" "yield" "as")
              (builtin "console" "Math" "JSON" "Object" "Number" "String" "Boolean" "Symbol" "parseInt"
                       "parseFloat" "setTimeout" "setInterval" "fetch" "document" "window" "process"
                       "globalThis")
              (constant "true" "false" "null" "undefined" "NaN" "Infinity")))
    ;; Every other printable ASCII character is an operator.
    ("[-!#%&()*+,./:;<=>?\\[\\]\\\\^{|}~\\x7f]" operator)))
