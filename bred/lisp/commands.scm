; Bred Scheme M-x command definitions

(define-syntax defcmd
  (syntax-rules ()
    ((defcmd name body ...)
     (bred/define-command! name (lambda () body ...)))))

(import (bred extras))
(import (bred panel))

(bred/define-command! "word-count" bred/word-count! "Count words, lines, and characters in buffer")
(bred/define-command! "sort-lines" bred/sort-lines! "Sort lines lexicographically using (scheme sort)")
(bred/define-command! "delete-duplicate-lines"
                      bred/delete-duplicate-lines!
                      "Remove duplicate lines using (scheme set)")
(bred/define-command! "count-words" bred/count-words! "Count words, lines, and chars using (scheme regex)")
(bred/define-command! "regex-occur" bred/regex-occur! "List lines matching regex using (scheme regex)" "Scheme" #t)
(bred/define-command! "duplicate-line" bred/duplicate-line! "Duplicate current line below point")
(bred/define-command! "insert-banner" bred/insert-banner! "Insert comment banner matching buffer mode")
(bred/define-command! "describe-point" bred/describe-point! "Report buffer mode, point, and line count")
(bred/define-command! "theme-preset-amber" bred/theme-preset-amber! "Apply amber accent and cursor theme preset")
(bred/define-command! "theme-preset-default" bred/theme-preset-default! "Restore default theme colors")
(bred/define-command! "buffer-panel" bred/buffer-panel! "Open a side panel listing buffers; click or RET to visit one")
