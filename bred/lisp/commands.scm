; Bred Scheme M-x command definitions

(bred/define-command! "word-count" "(bred/word-count!)" "Count words, lines, and characters in buffer")
(bred/define-command! "duplicate-line" "(bred/duplicate-line!)" "Duplicate current line below point")
(bred/define-command! "insert-banner" "(bred/insert-banner!)" "Insert comment banner matching buffer mode")
(bred/define-command! "describe-point" "(bred/describe-point!)" "Report buffer mode, point, and line count")
(bred/define-command! "theme-preset-amber" "(bred/theme-preset-amber!)" "Apply amber accent and cursor theme preset")
(bred/define-command! "theme-preset-default" "(bred/theme-preset-default!)" "Restore default theme colors")
