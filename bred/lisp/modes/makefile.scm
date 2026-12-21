;;; makefile.scm — the Makefile mode: GNU make files.
;;; Regexes see bytes: [\x00- \x80-\xff] is the former C tokenizer's "<= ' '" on a signed char, so UTF-8 counts as
;;; space.

(bred/define-mode! "Makefile"
  #:file-patterns '("Makefile" "makefile" "GNUmakefile" "*.mk" "*.mak")
  #:shebangs '("make" "gmake")
  #:comment "# ")

;; A variable reference that starts with open, where any ( or { opens a level and only close ends one. Regexes cannot
;; count, so this spells out depth more levels; a line nested deeper loses the rest of the reference.
(define (makefile-nested open plain close depth)
  (string-append open "(?:" plain
                 (if (= depth 0) "" (string-append "|" (makefile-nested "[({]" plain close (- depth 1))))
                 ")*" close "?"))

;; $(...), ${...}, else $ and the byte after it, if any.
(define makefile-variable
  (string-append "\\$(?:" (makefile-nested "\\(" "[^(){]" "\\)" 4)
                 "|" (makefile-nested "\\{" "[^({}]" "\\}" 4) "|[^({])?"))

;; A variable inside a recipe string: $(...) or ${...} up to the first closer, or $@ $< $^ $? $*.
(define makefile-string-variable "\\$\\([^)]*\\)?|\\$\\{[^}]*\\}?|\\$[@<^?*]")

;; A recipe string quoted by q, whose characters match text, colored piece by piece: the opening quote and the text up
;; to the first variable, then n times a variable and the text after it, then the closing quote or the end of the line.
;; Each text is lazy, so it stops at the next variable. The regex engine has 31 groups, so n is 9 at most, and later
;; variables stay string.
(define (makefile-recipe-string q text n)
  (define (tail k)
    (if (= k 0)
        (string-append "(" q "|$)")
        (string-append "(?:(" makefile-string-variable ")((?:" text ")*?)" (tail (- k 1)) "|(" q "|$))")))
  (define (faces k tail-faces)
    (if (= k 0) tail-faces (cons 'builtin (cons 'string (faces (- k 1) (cons 'string tail-faces))))))
  (list (string-append "(" q "(?:" text ")*?)" (tail n))
        (cons 'string (faces n '(string)))))

;; A recipe line, after its tab: nothing but strings and variables is special. Only double quotes have escapes.
(define makefile-recipe
  (list '("^[@+-]" operator)
        (makefile-recipe-string "\"" "[^\"\\\\]|\\\\.?" 9)
        (makefile-recipe-string "'" "[^']" 9)
        (list makefile-variable 'builtin)))

(bred/define-highlighter! "Makefile"
  `(("^\t" default #:end "$" #:inner ,makefile-recipe)
    ;; The first word of a line, after spaces: a directive, a variable being assigned, or a target. A word is any
    ;; printable bytes but : = ? + and cannot start with #.
    ("^ *(\\.PHONY|\\.DEFAULT_GOAL|\\.ONESHELL|\\.SILENT|\\.SUFFIXES|\\.EXPORT_ALL_VARIABLES|ifeq|ifneq|ifdef|ifndef|else|endif|include|-include|sinclude|define|endef|export|unexport|override|private|vpath)(?:([:=?+])|[\\x00- \\x80-\\xff]|$)"
     (preproc operator))
    ("^ *([!-\"$-*,-9;<>@-\\x7f][!-*,-9;<>@-\\x7f]*) *([:?+]?=)" (type operator))
    ("^ *([!-\"$-*,-9;<>@-\\x7f][!-*,-9;<>@-\\x7f]*) *(:)" (keyword operator))
    ("#.*" comment)
    (,makefile-variable builtin)
    ;; Strings outside recipes have no escapes and no variables.
    ("\"[^\"]*\"?" string)
    ("'[^']*'?" string)
    ("[:=?+]" operator)))
