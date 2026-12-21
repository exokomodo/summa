(define-library (bred edit)
  (export bred/install-edit!
          bred/indent-for-tab!
          bred/dedent!
          bred/dabbrev-expand!
          bred/point-to-register!
          bred/jump-to-register!
          bred/copy-to-register!
          bred/insert-register!
          bred/kill-rectangle!
          bred/yank-rectangle!
          bred/string-rectangle!)
  (import (scheme base)
          (scheme char)
          (scheme cxr)
          (scheme hash-table)
          (scheme comparator)
          (summa regex)
          (bred core)
          (bred text))
  (begin
    (define (bred/install-edit!)
      (for-each (lambda (c) (apply bred/define-command! c))
                (list (list "indent-tab" bred/indent-for-tab! "Indent current line or region" "Editing")
                      (list "indent-for-tab-command" bred/indent-for-tab! "Indent current line or region for mode" "Editing")
                      (list "dedent-line-or-region" bred/dedent! "Dedent current line or active region by one indent stop"
                            "Editing")
                      (list "dabbrev-expand" bred/dabbrev-expand! "Expand dynamic abbreviation before point" "Editing")
                      (list "point-to-register" bred/point-to-register! "Save current buffer position into a register"
                            "Editing" '("Register (one character)"))
                      (list "jump-to-register" bred/jump-to-register! "Jump to buffer position saved in a register"
                            "Editing" '("Register (one character)"))
                      (list "copy-to-register" bred/copy-to-register! "Copy active region into a text register" "Editing"
                            '("Register (one character)"))
                      (list "insert-register" bred/insert-register! "Insert text saved in a register at point" "Editing"
                            '("Register (one character)"))
                      (list "kill-rectangle" bred/kill-rectangle! "Kill column rectangle between point and mark" "Editing")
                      (list "yank-rectangle" bred/yank-rectangle! "Insert most recently killed rectangle at point"
                            "Editing")
                      (list "string-rectangle" bred/string-rectangle! "Replace column rectangle with prompted string"
                            "Editing" '("Text")))))

    (define (writable?)
      (or (not (bred/buffer-read-only?))
          (fail! "Buffer is read-only")))

    (define (current-lines) (text-lines (bred/buffer-text)))

    ; Replaces lines first..last (counted from 1) with `new`, a list of strings, as one undoable edit.
    (define (replace-lines! lines first last new)
      (bred/replace-range! first 0 last (byte-length (vector-ref lines (- last 1))) (string-join new "\n")))

    ; The region's lines, leaving out a last line that the region only touches at its start.
    (define (region-lines)
      (let ((r (bred/region-bounds)))
        (and r
             (let ((l0 (car r)) (l1 (caddr r)) (c1 (cadddr r)))
               (list l0 (if (and (> l1 l0) (= c1 0)) (- l1 1) l1))))))

    ;; ── Indentation ──────────────────────────────────────────────────────────

    (define brace-languages '("C" "Rust" "Go" "TypeScript" "JavaScript" "CSS" "JSON"))
    (define lisp-languages '("Scheme" "Clojure"))

    ; C: brace depth, paren depth, in a block comment, in a string, and its delimiter.
    (define (c-state) (vector 0 0 #f #f "\""))

    (define c-token "//|/\\*|\\*/|\\\\.|[\"'{}()]")

    (define (c-feed! st line)
      (unless (and (not (vector-ref st 2)) (not (vector-ref st 3)) (regex-match? "^[ \t]*#" line))
        (let loop ((toks (regex-find-all c-token line)))
          (when (pair? toks)
            (let ((tok (caar toks)))
              (cond
                ((vector-ref st 2)
                 (when (string=? tok "*/") (vector-set! st 2 #f))
                 (loop (cdr toks)))
                ((vector-ref st 3)
                 (when (string=? tok (vector-ref st 4)) (vector-set! st 3 #f))
                 (loop (cdr toks)))
                ((string=? tok "//") #t)
                ((string=? tok "/*") (vector-set! st 2 #t) (loop (cdr toks)))
                ((member tok '("\"" "'")) (vector-set! st 3 #t) (vector-set! st 4 tok) (loop (cdr toks)))
                (else
                 (let ((depth (lambda (i d) (vector-set! st i (max 0 (+ (vector-ref st i) d))))))
                   (cond ((string=? tok "{") (depth 0 1))
                         ((string=? tok "}") (depth 0 -1))
                         ((string=? tok "(") (depth 1 1))
                         ((string=? tok ")") (depth 1 -1))))
                 (loop (cdr toks)))))))))

    (define (c-indent st line step)
      (let* ((rest (substring line (string-length (leading-blanks line)) (string-length line)))
             (closing? (string-prefix? "}" rest))
             (brace (vector-ref st 0)))
        (cond
          ((vector-ref st 2) (+ (* brace step) (if (string-prefix? "*" rest) 1 0)))
          ((string-prefix? "#" rest) 0)
          (else
           (let ((depth (if (or closing? (regex-match? "^case[ \t]" rest) (string-prefix? "default:" rest))
                            (max 0 (- brace 1))
                            brace)))
             (+ (* depth step) (if (and (> (vector-ref st 1) 0) (not closing?)) step 0)))))))

    ; 2 or 4, from the first indented line at brace depth 1.
    (define (c-step lines)
      (let loop ((i 0) (depth 0))
        (if (= i (vector-length lines))
            4
            (let* ((line (vector-ref lines i))
                   (sp (string-length (car (regex-find "^ *" line))))
                   (counted? (and (= depth 1) (> sp 0) (< sp (string-length line))
                                  (not (memv (string-ref line sp) '(#\* #\}))))))
              (cond
                ((and counted? (= sp 2)) 2)
                ((and counted? (>= sp 4)) 4)
                (else
                 (let scan ((toks (regex-find-all "\\\\.|//|[\"'{}]" line)) (d depth) (in #f))
                   (cond
                     ((null? toks) (loop (+ i 1) d))
                     (in (scan (cdr toks) d (if (string=? (caar toks) in) #f in)))
                     ((string=? (caar toks) "//") (loop (+ i 1) d))
                     ((member (caar toks) '("\"" "'")) (scan (cdr toks) d (caar toks)))
                     ((string=? (caar toks) "{") (scan (cdr toks) (+ d 1) #f))
                     ((string=? (caar toks) "}") (scan (cdr toks) (max 0 (- d 1)) #f))
                     (else (scan (cdr toks) d #f))))))))))

    (define body-forms
      '("define" "define-syntax" "define-library" "define-record-type" "lambda" "case-lambda" "let" "let*"
        "letrec" "letrec*" "let-values" "let*-values" "when" "unless" "begin" "cond" "case" "do" "parameterize"
        "guard" "syntax-rules" "defcmd" "export" "import"))

    ; Scheme: open forms innermost first, block comment depth, and whether in a string. A form is
    ; #(open-col has-head? body? first-arg-col reading-head? head).
    (define (scheme-state) (vector '() 0 #f))

    (define scheme-token "\\s+|;|#\\||\\|#|#\\\\.?|\\\\.?|\"|[()\\[\\]]|[^\\s()\\[\\]\";|\\\\]+|.")

    (define (end-head! form)
      (when (vector-ref form 4)
        (vector-set! form 4 #f)
        (vector-set! form 2 (and (member (vector-ref form 5) body-forms) #t))))

    (define (scheme-feed! st line)
      (define (top) (let ((s (vector-ref st 0))) (and (pair? s) (car s))))
      (define (first-arg! form col)
        (when (and form (not (vector-ref form 3)) (vector-ref form 1))
          (vector-set! form 3 col)))
      (let loop ((toks (regex-find-all scheme-token line)) (col 0))
        (if (null? toks)
            (when (top) (end-head! (top)))
            (let* ((tok (caar toks))
                   (next (+ col (byte-length tok)))
                   (form (top)))
              (cond
                ((> (vector-ref st 1) 0)
                 (cond ((string=? tok "#|") (vector-set! st 1 (+ (vector-ref st 1) 1)))
                       ((string=? tok "|#") (vector-set! st 1 (- (vector-ref st 1) 1))))
                 (loop (cdr toks) next))
                ((vector-ref st 2)
                 (when (string=? tok "\"") (vector-set! st 2 #f))
                 (loop (cdr toks) next))
                ((string=? tok ";") (loop '() next))
                ((string=? tok "#|") (vector-set! st 1 1) (loop (cdr toks) next))
                ((string-prefix? "#\\" tok) (loop (cdr toks) next))
                ((string=? tok "\"")
                 (first-arg! form col)
                 (vector-set! st 2 #t)
                 (loop (cdr toks) next))
                ((member tok '("(" "["))
                 (when form
                   (if (vector-ref form 1)
                       (first-arg! form col)
                       (vector-set! form 1 #t)))
                 (vector-set! st 0 (cons (vector col #f #f #f #f "") (vector-ref st 0)))
                 (loop (cdr toks) next))
                ((member tok '(")" "]"))
                 (when form (vector-set! st 0 (cdr (vector-ref st 0))))
                 (loop (cdr toks) next))
                ((char-whitespace? (string-ref tok 0))
                 (when form (end-head! form))
                 (loop (cdr toks) next))
                (else
                 (when form
                   (cond ((not (vector-ref form 1))
                          (vector-set! form 1 #t)
                          (vector-set! form 4 #t)
                          (vector-set! form 5 tok))
                         ((vector-ref form 4) (vector-set! form 5 (string-append (vector-ref form 5) tok)))
                         (else (first-arg! form col))))
                 (loop (cdr toks) next)))))))

    (define (scheme-indent st)
      (let ((stack (vector-ref st 0)))
        (if (null? stack)
            0
            (let ((form (car stack)))
              (cond ((vector-ref form 2) (+ (vector-ref form 0) 2))
                    ((string=? (vector-ref form 5) "") (+ (vector-ref form 0) 1))
                    ((vector-ref form 3) (vector-ref form 3))
                    (else (+ (vector-ref form 0) 2)))))))

    (define (bred/indent-for-tab!)
      (when (writable?)
        (let ((lang (bred/buffer-language)))
          (cond
            ((member lang brace-languages) (indent-lines! (current-lines) c-state c-feed!
                                                          (let ((step #f))
                                                            (lambda (st line lines)
                                                              (unless step (set! step (c-step lines)))
                                                              (c-indent st line step)))))
            ((member lang lisp-languages) (indent-lines! (current-lines) scheme-state scheme-feed!
                                                         (lambda (st line lines) (scheme-indent st))))
            (else (bred/insert! "  "))))))

    (define (indent-lines! lines make-state feed! indent-of)
      (let* ((region (region-lines))
             (point-line (bred/point-line))
             (first (if region (car region) point-line))
             (last (if region (cadr region) point-line))
             (st (make-state)))
        (let prime ((i 1)) (when (< i first) (feed! st (vector-ref lines (- i 1))) (prime (+ i 1))))
        (let loop ((i first) (new '()))
          (if (<= i last)
              (let* ((line (vector-ref lines (- i 1)))
                     (blanks (leading-blanks line))
                     (indented (string-append (spaces (indent-of st line lines))
                                              (substring line (string-length blanks) (string-length line)))))
                (feed! st indented)
                (loop (+ i 1) (cons indented new)))
              (let* ((new (reverse new))
                     (changed? (not (equal? new (vector->list lines (- first 1) last))))
                     (col (bred/point-col)))
                (when changed? (replace-lines! lines first last new))
                (if region
                    (begin (bred/set-point! last (byte-length (list-ref new (- last first))))
                           (bred/set-mark! #f))
                    (let* ((ws (byte-length (leading-blanks (vector-ref lines (- first 1)))))
                           (indent (byte-length (leading-blanks (car new)))))
                      (cond (changed? (bred/set-point! first (if (<= col ws) indent (+ indent (- col ws)))))
                            ((< col ws) (bred/set-point! first ws))))))))))

    (define (bred/dedent!)
      (when (writable?)
        (let* ((lines (current-lines))
               (region (region-lines))
               (bounds (bred/region-bounds))
               (point (list (bred/point-line) (bred/point-col)))
               (first (if region (car region) (car point)))
               (last (if region (cadr region) (car point)))
               (old (vector->list lines (- first 1) last)))
          (when (any-blank-start? old)
            (let* ((step (if (equal? (bred/buffer-language) "C") (c-step lines) 2))
                   (cuts (map (lambda (line)
                                (let ((sp (string-length (car (regex-find "^ *" line)))))
                                  (cond ((string-prefix? "\t" line) 1)
                                        ((= sp 0) 0)
                                        (else (min sp (let ((rem (modulo sp step))) (if (= rem 0) step rem)))))))
                              old))
                   (cut-at (lambda (line) (if (<= first line last) (list-ref cuts (- line first)) 0)))
                   (mark (and bounds
                              (if (equal? point (list (car bounds) (cadr bounds)))
                                  (list (caddr bounds) (cadddr bounds))
                                  (list (car bounds) (cadr bounds))))))
              (replace-lines! lines first last
                              (map (lambda (line cut) (substring line cut (string-length line))) old cuts))
              (bred/set-point! (car point) (max 0 (- (cadr point) (cut-at (car point)))))
              (when mark
                (bred/set-mark! #t (car mark) (max 0 (- (cadr mark) (cut-at (car mark)))))))))))

    (define (any-blank-start? lines)
      (and (pair? lines)
           (or (string-prefix? " " (car lines)) (string-prefix? "\t" (car lines)) (any-blank-start? (cdr lines)))))

    ;; ── Dynamic abbreviation ─────────────────────────────────────────────────

    (define (word-pattern lang)
      (if (member lang lisp-languages) "[^\\s()\\[\\]{}\";'`,]+" "[A-Za-z0-9_]+"))

    (define (words lang text) (map car (regex-find-all (word-pattern lang) text)))

    ; The expansion being cycled: buffer, line, start and end column, candidates, index.
    (define dabbrev #f)

    (define (bred/dabbrev-expand!)
      (when (writable?)
        (if (and dabbrev
                 (equal? (bred/last-command) "dabbrev-expand")
                 (equal? (vector-ref dabbrev 0) (bred/buffer-name))
                 (= (vector-ref dabbrev 1) (bred/point-line)))
            (dabbrev-next!)
            (dabbrev-start!))))

    (define (dabbrev-show! word)
      (let ((line (vector-ref dabbrev 1))
            (start (vector-ref dabbrev 2)))
        (bred/replace-range! line start line (vector-ref dabbrev 3) word)
        (vector-set! dabbrev 3 (+ start (byte-length word)))
        (bred/message! (string-append "Dabbrev [" (number->string (+ (vector-ref dabbrev 5) 1)) "/"
                                      (number->string (vector-length (vector-ref dabbrev 4))) "]: " word))))

    (define (dabbrev-next!)
      (vector-set! dabbrev 5 (modulo (+ (vector-ref dabbrev 5) 1) (vector-length (vector-ref dabbrev 4))))
      (dabbrev-show! (vector-ref (vector-ref dabbrev 4) (vector-ref dabbrev 5))))

    (define (dabbrev-start!)
      (set! dabbrev #f)
      (let* ((lang (bred/buffer-language))
             (line (bred/point-line))
             (col (bred/point-col))
             (before (bred/range-text line 0 line col))
             (prefix (car (regex-find (string-append "(?:" (word-pattern lang) ")?$") before)))
             (start (- col (byte-length prefix))))
        (if (string=? prefix "")
            (fail! "No prefix before point for dabbrev-expand")
            (let ((seen (make-hash-table (make-equal-comparator)))
                  (found '()))
              (define (consider! word)
                (when (and (> (string-length word) (string-length prefix))
                           (string-prefix? prefix word)
                           (not (hash-table-contains? seen word)))
                  (hash-table-set! seen word #t)
                  (set! found (cons word found))))
              (for-each consider! (reverse (words lang (bred/range-text 1 0 line start))))
              (for-each consider! (words lang (bred/range-text line col (bred/line-count) 1000000000)))
              (for-each (lambda (name)
                          (unless (or (equal? name (bred/buffer-name))
                                      (bred/buffer-special? name)
                                      (member name '("*messages*" "*help*" "*buffers*")))
                            (for-each consider! (words (bred/buffer-language name) (bred/buffer-text name)))))
                        (bred/buffer-list))
              (if (null? found)
                  (fail! (string-append "No dynamic expansion for '" prefix "'"))
                  (begin
                    (set! dabbrev (vector (bred/buffer-name) line start col (list->vector (reverse found)) 0))
                    (dabbrev-show! (car (reverse found)))))))))

    ;; ── Registers ────────────────────────────────────────────────────────────

    ; Register character to (point path name line col) or (text string).
    (define registers '())

    (define (register-set! key value)
      (set! registers (cons (cons key value) registers)))

    (define (register key) (let ((entry (assoc key registers))) (and entry (cdr entry))))

    (define (quoted key) (string-append "'" key "'"))

    (define (bred/point-to-register!)
      (bred/read-char "Point to register: "
        (lambda (key)
          (register-set! key (list 'point (bred/buffer-path) (bred/buffer-name) (bred/point-line) (bred/point-col)))
          (bred/message! (string-append "Saved point to register " (quoted key))))))

    (define (buffer-with-path path)
      (let loop ((names (bred/buffer-list)))
        (cond ((or (null? names) (string=? path "")) #f)
              ((string=? (bred/buffer-path (car names)) path) (car names))
              (else (loop (cdr names))))))

    (define (bred/jump-to-register!)
      (bred/read-char "Jump to register: "
        (lambda (key)
          (let ((reg (register key)))
            (if (not (and reg (eq? (car reg) 'point)))
                (fail! (string-append "Register " (quoted key) " does not contain a position"))
                (let* ((path (list-ref reg 1))
                       (name (or (buffer-with-path path)
                                 (and (member (list-ref reg 2) (bred/buffer-list)) (list-ref reg 2)))))
                  (cond
                    (name (bred/switch-buffer! name))
                    ((not (string=? path "")) (bred/find-file! path)))
                  (if (or name (and (not (string=? path "")) (string=? (bred/buffer-path) path)))
                      (begin
                        (bred/set-point! (list-ref reg 3) (list-ref reg 4))
                        (bred/message! (string-append "Jumped to register " (quoted key))))
                      (fail! (string-append "Buffer for register " (quoted key) " no longer exists")))))))))

    (define (region-set?)
      (let ((r (bred/region-bounds)))
        (and r (not (and (= (car r) (caddr r)) (= (cadr r) (cadddr r)))))))

    (define (bred/copy-to-register!)
      (if (not (region-set?))
          (fail! "The mark is not set now")
          (bred/read-char "Copy to register: "
            (lambda (key)
              (if (not (region-set?))
                  (fail! "The mark is not set now")
                  (begin
                    (register-set! key (list 'text (bred/region-text)))
                    (bred/set-mark! #f)
                    (bred/message! (string-append "Copied region to register " (quoted key)))))))))

    (define (bred/insert-register!)
      (when (writable?)
        (bred/read-char "Insert register: "
          (lambda (key)
            (let ((reg (register key)))
              (cond ((not (writable?)) #f)
                    ((not (and reg (eq? (car reg) 'text)))
                     (fail! (string-append "Register " (quoted key) " does not contain text")))
                    (else
                     (bred/insert! (cadr reg))
                     (bred/message! (string-append "Inserted register " (quoted key))))))))))

    ;; ── Rectangles ───────────────────────────────────────────────────────────

    (define killed-rectangle '())

    ; (first-line last-line left-col right-col), or #f after saying why not.
    (define (rectangle)
      (let ((r (bred/region-bounds)))
        (cond ((not (writable?)) #f)
              ((not r) (fail! "The mark is not set now"))
              (else (list (car r) (caddr r) (min (cadr r) (cadddr r)) (max (cadr r) (cadddr r)))))))

    (define (lines-of what) (string-append (number->string what) " line(s)"))

    (define (bred/kill-rectangle!)
      (let ((rect (rectangle)))
        (when rect
          (let* ((lines (current-lines))
                 (first (car rect)) (last (cadr rect)) (left (caddr rect)) (right (cadddr rect))
                 (old (vector->list lines (- first 1) last)))
            (set! killed-rectangle (map (lambda (line) (byte-substring line left right)) old))
            (replace-lines! lines first last
                            (map (lambda (line) (string-append (byte-substring line 0 left) (byte-substring line right)))
                                 old))
            (bred/set-mark! #f)
            (bred/set-point! first left)
            (bred/message! (string-append "Killed rectangle (" (lines-of (length old)) ")"))))))

    (define (pad line col) (string-append line (spaces (- col (byte-length line)))))

    (define (bred/yank-rectangle!)
      (cond
        ((not (writable?)) #f)
        ((null? killed-rectangle) (fail! "Rectangle kill buffer is empty"))
        (else
         (let* ((lines (current-lines))
                (first (bred/point-line))
                (col (bred/point-col))
                (count (length killed-rectangle))
                (have (min count (- (vector-length lines) first -1)))
                (new (let loop ((i 0) (acc '()))
                       (if (= i count)
                           (reverse acc)
                           (let* ((line (if (< i have) (vector-ref lines (+ first i -1)) ""))
                                  (padded (pad line col)))
                             (loop (+ i 1)
                                   (cons (string-append (byte-substring padded 0 col) (list-ref killed-rectangle i)
                                                        (byte-substring padded col))
                                         acc)))))))
           (replace-lines! lines first (+ first have -1) new)
           (bred/set-mark! #f)
           (bred/set-point! (+ first count -1) (+ col (byte-length (list-ref killed-rectangle (- count 1)))))
           (bred/message! (string-append "Yanked rectangle (" (lines-of count) ")"))))))

    (define (bred/string-rectangle!)
      (let ((rect (rectangle)))
        (when rect
          (bred/read-string "String rectangle: "
            (lambda (text)
              (let* ((lines (current-lines))
                     (first (car rect)) (last (min (cadr rect) (vector-length lines)))
                     (left (caddr rect)) (right (cadddr rect)))
                (when (writable?)
                  (replace-lines! lines first last
                                  (map (lambda (line)
                                         (cond ((>= (byte-length line) left)
                                                (string-append (byte-substring line 0 left) text
                                                               (byte-substring line right)))
                                               ((string=? text "") line)
                                               (else (string-append (pad line left) text))))
                                       (vector->list lines (- first 1) last)))
                  (bred/set-mark! #f)
                  (bred/set-point! last (+ left (byte-length text)))
                  (bred/message! (string-append "Replaced rectangle on " (lines-of (+ (- last first) 1)))))))))))))
