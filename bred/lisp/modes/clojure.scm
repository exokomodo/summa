; Clojure mode: file patterns and highlighting.
;
; A word is a run of anything but whitespace and ( ) [ ] { } " ; , ' ` ~ ^ @. Each word is matched whole from its
; start: rules that start earlier win, so a later rule never fires inside a word.

(bred/define-mode! "Clojure"
  #:file-patterns '("*.clj" "*.cljs" "*.cljc" "*.edn" "*.bb")
  #:shebangs '("bb" "clojure")
  #:comment "; ")

(bred/define-highlighter! "Clojure"
  '((";.*" comment)
    ("#_" comment)
    ; "string" and #"regex" alike
    ("#?\"" string #:end "\"" #:escape "\\\\.")
    ; \ then one character, then the rest of the word: \a, \newline, \(
    ("\\\\(?:.[^\\x00-\\x20()[\\]{}\";,'`~^@]*)?" string)
    ("\\^[^\\x00-\\x20()[\\]{}\";,'`~^@]*" preproc)
    (":[^\\x00-\\x20()[\\]{}\";,'`~^@]*" constant)
    ("[][(){}'`~@,]" operator)
    ; Bytes 0x80-0xff cannot start a word, as in the former C tokenizer (signed char), but can continue one.
    ; A word that is not a number: one that starts with a digit (after an optional sign) and then has a character no
    ; number has, or one with no digit there.
    ("[-+]?[0-9][-+0-9a-fA-F./_xXrNM]*[^\\x00-\\x20()[\\]{}\";,'`~^@0-9a-fA-F./_xXrNM+-][^\\x00-\\x20()[\\]{}\";,'`~^@]*|[^\\x00-\\x20\\x80-\\xff()[\\]{}\";,'`~^@+0-9-][^\\x00-\\x20()[\\]{}\";,'`~^@]*|[-+][^\\x00-\\x20()[\\]{}\";,'`~^@0-9][^\\x00-\\x20()[\\]{}\";,'`~^@]*"
     default
     #:words ((keyword "ns" "require" "import" "def" "defn" "defn-" "defmacro" "defmulti" "defmethod" "defonce"
                       "defvar" "defprot" "defrec" "deftype" "defrecord" "defprotocol" "fn" "let" "letfn" "loop"
                       "recur" "do" "if" "if-let" "if-not" "when" "when-let" "when-not" "cond" "cond->" "cond->>"
                       "case" "for" "doseq" "dotimes" "while" "try" "catch" "finally" "throw" "quote" "var" "in-ns"
                       "and" "or" "not" "->" "->>" "some->" "some->>" "as->" "doto" "with-open" "binding" "locking"
                       "lazy-seq" "comment" "declare" "extend-protocol" "extend-type" "reify" "proxy" "set!")
              ; "require" is also a builtin in the C table, where the keyword wins; it is left out here.
              (builtin "map" "mapv" "filter" "filterv" "reduce" "apply" "comp" "partial" "juxt" "constantly"
                       "identity" "inc" "dec" "str" "pr" "prn" "print" "println" "format" "slurp" "spit" "assoc"
                       "assoc-in" "dissoc" "update" "update-in" "get" "get-in" "keys" "vals" "conj" "into" "merge"
                       "select-keys" "first" "rest" "next" "second" "last" "cons" "vec" "list" "set" "hash-map"
                       "hash-set" "count" "empty?" "nil?" "some?" "seq" "seq?" "vector?" "map?" "set?" "string?"
                       "number?" "keyword?" "symbol?" "fn?" "true?" "false?" "zero?" "pos?" "neg?" "even?" "odd?"
                       "atom" "swap!" "reset!" "deref" "range" "repeat" "take" "drop" "concat" "sort" "sort-by"
                       "group-by" "some" "every?" "ex-info" "ex-data" "assert" "meta" "with-meta" "use" "refer"
                       "name" "namespace" "symbol" "keyword" "subs" "re-find" "re-matches" "re-seq" "read-string"
                       "pr-str")
              (constant "true" "false" "nil")))
    ("[-+]?[0-9][-+0-9a-fA-F./_xXrNM]*" number)))
