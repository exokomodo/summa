; DRON mode: file patterns and highlighting.
;
; A word is a run of anything but whitespace and ( ) { } ; ". Each word is matched whole from its start: rules that
; start earlier win, so a later rule never fires inside a word. Bytes 0x80-0xff end a word or a :keyword, as in the
; former C tokenizer (signed char).

(bred/define-mode! "DRON"
  #:file-patterns '("*.dron")
  #:comment "; ")

(bred/define-highlighter! "DRON"
  '((";.*" comment)
    ("(?:#x)?\"" string #:end "\"" #:escape "\\\\.")
    ; :keyword, @builtin and ^Type run to whitespace or a bracket, past ; and " too
    (":[^\\x00-\\x20\\x80-\\xff(){}]*" keyword)
    ("@[^\\x00-\\x20\\x80-\\xff(){}]*" builtin)
    ("\\^[^\\x00-\\x20\\x80-\\xff(){}]*" type)
    ("[(){}]" operator)
    ("[-+]?[0-9][^\\x00-\\x20\\x80-\\xff(){};\"]*" number)
    ("[^\\x00-\\x20\\x80-\\xff(){};\"]+" default #:words ((constant "nil" "#t" "#f")))))
