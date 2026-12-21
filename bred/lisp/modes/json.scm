;;; json.scm — the JSON mode (JSONC and JSON Lines too) and its highlighter.

(bred/define-mode! "JSON"
  #:file-patterns '("*.json" "*.jsonl" "*.jsonc")
  #:comment "// ")

(bred/define-highlighter! "JSON"
  '(("//.*" comment)
    ("/\\*" comment #:end "\\*/")
    ;; A string followed by a colon is an object key. Strings end with their line, closed or not.
    ("(\"(?:[^\"\\\\]|\\\\.)*\")[ \t]*(:)" (type operator))
    ("\"(?:[^\"\\\\]|\\\\.)*(?:\"|\\\\)?" string)
    ("-?(?:0[xX][0-9a-fA-F_]*|0[oO][0-7_]*|0[bB][01_]*|[0-9][0-9_]*(?:\\.[0-9][0-9_]*)?(?:[eE][+-]?[0-9_]*)?)"
     number)
    ("[A-Za-z][A-Za-z0-9]*" default #:words ((constant "true" "false" "null")))
    ;; Every other printable ASCII character is an operator.
    ("[-!#$%&'()*+,./:;<=>?@\\[\\]\\\\^_`{|}~\\x7f]" operator)))
