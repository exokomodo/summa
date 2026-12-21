;;; html.scm — the HTML mode (XML and SVG too) and its highlighter.

(bred/define-mode! "HTML"
  #:file-patterns '("*.html" "*.htm" "*.xml" "*.svg")
  #:comment "<!-- ")

(bred/define-highlighter! "HTML"
  '(("<!--" comment #:end "-->")
    ;; <!DOCTYPE ...> and <?xml ...?>, on one line.
    ("<[!?][^>]*>?" preproc)
    ;; A tag, which may span lines: < or </ right before its name (\b stands in for a lookahead), to > or />. A name
    ;; that starts with : or - gives that character to the <. A > inside a quoted attribute value does not end it.
    ("</?(?:\\b|[:-])" operator #:end "/?>" #:escape "\"[^\"]*\"?|'[^']*'?"
     #:inner (;; The name, right after the <; ^ is where the tag's text starts on each of its lines.
              ("^[A-Za-z0-9_:-]+" keyword)
              ("\"" string #:end "\"")
              ("'" string #:end "'")
              ("=" operator)
              ("[A-Za-z0-9_:.-]+" builtin)
              ;; Every other printable ASCII character is an operator.
              ("[\\x21-\\x7f]" operator)))
    ;; < with no name after it.
    ("</?" operator)
    ("&[A-Za-z0-9#]*;" constant)))
