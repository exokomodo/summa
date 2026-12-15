; Bred Scheme M-x command definitions and hygienic defcmd macro

(define *bred-commands* '())

(define (bred/assoc-get key alist)
  (cond ((null? alist) #f)
        ((string=? (car (car alist)) key) (car (cdr (car alist))))
        (else (bred/assoc-get key (cdr alist)))))

(define (bred/assoc-put key val alist)
  (cond ((null? alist) (list (list key val)))
        ((string=? (car (car alist)) key) (cons (list key val) (cdr alist)))
        (else (cons (car alist) (bred/assoc-put key val (cdr alist))))))

(define (bred/run-command name)
  (let ((proc (bred/assoc-get name *bred-commands*)))
    (if proc (begin (proc) #t) #f)))

(define (bred/register-command-proc! name proc)
  (set! *bred-commands* (bred/assoc-put name proc *bred-commands*))
  (bred/define-command! name (string-append "(bred/run-command \"" name "\")"))
  name)

(define-syntax defcmd
  (syntax-rules ()
    ((defcmd name body ...)
     (bred/register-command-proc! name (lambda () body ...)))))

(import (bred extras))

(bred/define-command! "word-count" "(bred/word-count!)" "Count words, lines, and characters in buffer")
(bred/define-command! "sort-lines" "(bred/sort-lines!)" "Sort lines lexicographically using (scheme sort)")
(bred/define-command! "delete-duplicate-lines"
                      "(bred/delete-duplicate-lines!)"
                      "Remove duplicate lines using (scheme set)")
(bred/define-command! "count-words" "(bred/count-words!)" "Count words, lines, and chars using (scheme regex)")
(bred/define-command! "regex-occur" "(bred/regex-occur!)" "List lines matching regex using (scheme regex)")
(bred/define-command! "duplicate-line" "(bred/duplicate-line!)" "Duplicate current line below point")
(bred/define-command! "insert-banner" "(bred/insert-banner!)" "Insert comment banner matching buffer mode")
(bred/define-command! "describe-point" "(bred/describe-point!)" "Report buffer mode, point, and line count")
(bred/define-command! "theme-preset-amber" "(bred/theme-preset-amber!)" "Apply amber accent and cursor theme preset")
(bred/define-command! "theme-preset-default" "(bred/theme-preset-default!)" "Restore default theme colors")
