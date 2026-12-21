;;; rust.scm — the Rust mode and its highlighter.

(bred/define-mode! "Rust"
  #:file-patterns '("*.rs")
  #:comment "// ")

(define rust-keywords
  '("as" "async" "await" "break" "const" "continue" "crate" "dyn" "else"
    "enum" "extern" "fn" "for" "if" "impl" "in" "let" "loop"
    "match" "mod" "move" "mut" "pub" "ref" "return" "self" "Self"
    "static" "struct" "super" "trait" "type" "unsafe" "use" "where" "while"))
(define rust-types
  '("bool" "char" "str" "i8" "i16" "i32" "i64" "i128" "isize"
    "u8" "u16" "u32" "u64" "u128" "usize" "f32" "f64" "String"
    "Vec" "Option" "Result" "Box" "Rc" "Arc" "HashMap" "HashSet" "BTreeMap"
    "BTreeSet" "Cow" "Pin" "Future" "Slice" "Path" "PathBuf"))
(define rust-constants '("true" "false" "Some" "None" "Ok" "Err"))

;; [...] with brackets nested up to `depth` deep.
(define (rust-brackets depth)
  (string-append "\\[(?:[^\\[\\]]"
                 (if (> depth 1) (string-append "|" (rust-brackets (- depth 1))) "")
                 ")*\\]"))

;; r"...", r#"..."#, ... and the same after b: the end needs as many # as the start.
(define (rust-raw-string hashes)
  (let ((h (make-string hashes #\#)))
    (list (string-append "b?r" h "\"") 'string #:end (string-append "\"" h))))

(bred/define-highlighter! "Rust"
  `(;; An attribute after leading blanks (spaces, control characters, UTF-8 bytes), to its closing bracket or the
    ;; end of the line.
    (,(string-append "^([\\x00-\\x20\\x80-\\xff]*)(#!?(?:" (rust-brackets 4) "|\\[.*))") (#f preproc))
    ("//.*" comment)
    ("/\\*" comment #:end "\\*/" #:nested #t)
    ,@(map rust-raw-string '(0 1 2 3 4 5 6 7 8))
    ;; Byte strings and strings may run onto the next line.
    ("b?\"" string #:end "\"" #:escape "\\\\.")
    ;; A character: an escape such as '\n', '\x41' or '\u{1F600}', or one byte; else a lifetime, or an operator.
    ("'\\\\(?:u\\{[0-9a-fA-F]*\\}?|.[0-9a-fA-F]{0,2})'" string)
    ("'[^'\\\\]'" string)
    ("'[A-Za-z_][A-Za-z0-9_]*" type)
    ;; Hex, octal, binary or decimal, then a type suffix such as u8 or isize. A suffix counts only when all the
    ;; digits after i, u or f make one of 8, 16, 32, 64 or 128, so longer runs come first and stay uncolored.
    ("((?:0[xX][0-9a-fA-F_]*|0[oO][0-7_]*|0[bB][01_]*|[0-9][0-9_]*(?:\\.[0-9][0-9_]*)?(?:[eE][+-]?[0-9_]*)?))(?:[iuf][0-9]{4,}\\w*|([iuf]128)|[iuf][0-9]{3}\\w*|([iuf](?:16|32|64))|[iuf][0-9]{2}\\w*|([iuf]8)|[iuf][0-9]\\w*|([iu]size))?"
     (number number number number number))
    ;; A name before != is no macro. ponytail: the name stays uncolored even when it is a keyword, type or constant;
    ;; matching the word lists here as well made the highlighter about four times slower.
    ("([A-Za-z_][A-Za-z0-9_]*)(!=)" (#f operator))
    ("[A-Za-z_][A-Za-z0-9_]*!" builtin)
    ("[A-Za-z_][A-Za-z0-9_]*" default
     #:words ((keyword ,@rust-keywords) (type ,@rust-types) (constant ,@rust-constants)))
    ;; Every other printable ASCII character is an operator.
    ("[!-/:-@[-^`{-~\\x7f]" operator)))
