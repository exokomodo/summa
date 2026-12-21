;;; yaml.scm — the YAML mode and its highlighter.
;;;
;;; Every line is read on its own. In the regexes below, "white space" is what the former C tokenizer took for it:
;;; control characters, the space, and bytes of 0x80 and above.

(bred/define-mode! "YAML"
  #:file-patterns '("*.yml" "*.yaml")
  #:comment "# ")

(bred/define-highlighter! "YAML"
  '(;; A document marker colors its whole line.
    ("^(?:---|\\.\\.\\.)(?:[ \t].*)?$" preproc)
    ("^[ \t]*(#.*)" (comment))
    ;; The key of a mapping, after the indent and a list dash: everything up to the first colon that a blank or the
    ;; end of the line follows. A key cannot start with a dash that a blank follows, since that is the list dash.
    ("^[ \t]*(?:(-)[ \t]+([A-Za-z0-9_.-](?:[^:#]*[^:# \t])?)[ \t]*|([A-Za-z0-9_.](?:[^:#]*[^:# \t])?|-[^:# \t](?:[^:#]*[^:# \t])?)[ \t]*|(-))(:)(?:$|[ \t]+(#.*)|[ \t])"
     (operator keyword keyword keyword operator comment))
    ("^[ \t]*(-)[ \t]+(#.*)?" (operator comment))
    ;; A comment starts after white space only; elsewhere # is an operator.
    ("[\\x01-\\x20\\x80-\\xff]*[ \t](#.*)" (comment))
    ("\"(?:[^\"\\\\]|\\\\.?)*\"?" string)
    ("'[^']*'?" string)
    ;; Anchors, aliases and tags.
    ("[&*!][^\\x01-\\x20\\x80-\\xff,\\]}]*" type)
    ;; ~ and numbers count only when white space, the end of the line or a separator follows them. The rules take
    ;; that character along, and so color a comment that starts right after it.
    ("(~)(?:$|(,)|[ \t](#.*)|[\\x01-\\x20\\x80-\\xff])" (constant operator comment))
    ("([-+]?(?:0[xX][0-9a-fA-F_]*|0[oO][0-7_]*|0[bB][01_]*|[0-9][0-9_]*(?:\\.[0-9][0-9_]*)?(?:[eE][+-]?[0-9_]*)?))(?:$|([,\\]}])|[ \t](#.*)|[\\x01-\\x20\\x80-\\xff])"
     (number operator comment))
    ("[A-Za-z_][A-Za-z0-9_-]*" default
     #:words ((constant "true" "false" "null" "True" "False" "Null" "TRUE" "FALSE" "NULL"
                        "yes" "no" "on" "off" "Yes" "No" "On" "Off")))
    ;; Every other printable ASCII character is an operator.
    ("[\\x21-\\x7f]" operator)))
