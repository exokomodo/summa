(define-library (bred xref)
  (export bred/install-xref!
          bred/xref-find-definitions!
          bred/xref-pop-marker!
          bred/imenu!
          bred/index-symbols
          bred/symbol-at-point)
  (import (scheme base)
          (scheme char)
          (scheme cxr)
          (scheme file)
          (scheme sort)
          (summa regex)
          (bred core)
          (bred text))
  (begin
    (define (bred/install-xref!)
      (bred/define-command! "xref-find-definitions" bred/xref-find-definitions!
                            "Find symbol definitions across workspace" "Navigation"
                            '("Definition (fuzzy, only if several match)"))
      (bred/define-command! "xref-pop-marker-stack" bred/xref-pop-marker!
                            "Return to prior xref marker location" "Navigation")
      (bred/define-command! "imenu" bred/imenu! "Jump to symbol definition in current buffer" "Navigation"
                            '("Symbol (fuzzy)")))

    ;; A definition is #(name file buffer-name line col kind), line and col counted from 1, col in bytes.
    (define (def-name d) (vector-ref d 0))
    (define (def-file d) (vector-ref d 1))
    (define (def-buffer d) (vector-ref d 2))
    (define (def-line d) (vector-ref d 3))
    (define (def-col d) (vector-ref d 4))
    (define (def-kind d) (vector-ref d 5))

    ;; ── Tokens ───────────────────────────────────────────────────────────────

    ; Splits text into tokens and the line and column where each starts: a vector of #(text line col).
    (define (tokenize pattern text)
      (let loop ((toks (regex-find-all pattern text)) (line 1) (col 1) (acc '()))
        (if (null? toks)
            (list->vector (reverse acc))
            (let* ((tok (caar toks))
                   (breaks (if (string=? tok "\n")
                               1
                               (if (memv (string-ref tok 0) '(#\/ #\" #\' #\#))
                                   (length (regex-find-all "\n" tok))
                                   0))))
              (loop (cdr toks)
                    (+ line breaks)
                    (if (> breaks 0)
                        (+ 1 (byte-length (car (regex-find "[^\n]*$" tok))))
                        (+ col (byte-length tok)))
                    (cons (vector tok line col) acc))))))

    (define (tok-text toks i) (if (< i (vector-length toks)) (vector-ref (vector-ref toks i) 0) ""))

    (define (c-blank? tok)
      (or (string=? tok "") (char-whitespace? (string-ref tok 0)) (string-prefix? "//" tok) (string-prefix? "/*" tok)))

    (define (scheme-blank? tok)
      (or (string=? tok "") (char-whitespace? (string-ref tok 0)) (string-prefix? ";" tok) (string-prefix? "#|" tok)))

    ; The index of the first token at or after i that is not blank.
    (define (skip toks i blank?)
      (if (and (< i (vector-length toks)) (blank? (tok-text toks i))) (skip toks (+ i 1) blank?) i))

    (define (ident? tok) (regex-match? "^[A-Za-z_]" tok))

    ;; ── C ────────────────────────────────────────────────────────────────────

    (define c-token
      (string-append "\n|[ \t\r]+|//[^\n]*|/\\*(?:[^*]|\\*+[^*/])*\\*+/|\"(?:\\\\.|[^\"\\\\])*\"|"
                     "'(?:\\\\.|[^'\\\\])*'|[A-Za-z_][A-Za-z0-9_]*|."))

    (define c-not-functions
      '("if" "else" "for" "while" "switch" "return" "sizeof" "typeof" "alignas" "alignof" "static_assert" "do"
        "case" "goto" "struct" "enum" "union" "typedef"))

    ; The index just past the ")" that closes the "(" at i.
    (define (after-parens toks i)
      (let loop ((j (+ i 1)) (depth 1))
        (cond ((= depth 0) j)
              ((>= j (vector-length toks)) #f)
              ((string=? (tok-text toks j) "(") (loop (+ j 1) (+ depth 1)))
              ((string=? (tok-text toks j) ")") (loop (+ j 1) (- depth 1)))
              (else (loop (+ j 1) depth)))))

    ; The token naming a typedef that spans tokens from..to: (*Name) for a function pointer, else the last
    ; identifier, skipping array sizes.
    (define (typedef-name toks from to)
      (let pointer ((j from))
        (cond
          ((>= (+ j 1) to)
           (let back ((j (- to 1)))
             (cond ((< j from) #f)
                   ((c-blank? (tok-text toks j)) (back (- j 1)))
                   ((string=? (tok-text toks j) "]")
                    (let open ((k (- j 1)) (depth 1))
                      (cond ((< k from) #f)
                            ((string=? (tok-text toks k) "]") (open (- k 1) (+ depth 1)))
                            ((string=? (tok-text toks k) "[")
                             (if (= depth 1) (back (- k 1)) (open (- k 1) (- depth 1))))
                            (else (open (- k 1) depth)))))
                   ((ident? (tok-text toks j)) j)
                   (else #f))))
          ((and (string=? (tok-text toks j) "(") (string=? (tok-text toks (+ j 1)) "*"))
           (let name ((k (+ j 2)))
             (cond ((>= k to) (pointer (+ j 1)))
                   ((or (c-blank? (tok-text toks k)) (string=? (tok-text toks k) "*")) (name (+ k 1)))
                   ((ident? (tok-text toks k)) k)
                   (else (pointer (+ j 1))))))
          (else (pointer (+ j 1))))))

    (define (index-c text file buffer)
      (let ((toks (tokenize c-token text))
            (defs '()))
        (define (push! i kind)
          (let ((t (vector-ref toks i)))
            (set! defs (cons (vector (vector-ref t 0) file buffer (vector-ref t 1) (vector-ref t 2) kind) defs))))
        (define n (vector-length toks))
        ; After a directive, the index of its last newline, following backslash continuations.
        (define (directive-end j)
          (cond ((>= j n) j)
                ((and (string=? (tok-text toks j) "\n") (not (string=? (tok-text toks (- j 1)) "\\"))) j)
                (else (directive-end (+ j 1)))))
        (let loop ((i 0) (brace 0) (paren 0) (line-start #t)
                   ; typedef: #f, or #(start-index brace-open? brace-depth close-start)
                   (td #f))
          (if (>= i n)
              (reverse defs)
              (let ((tok (tok-text toks i)))
                (cond
                  ((string=? tok "\n") (loop (+ i 1) brace paren #t td))
                  ((c-blank? tok) (loop (+ i 1) brace paren line-start td))
                  ((memv (string-ref tok 0) '(#\" #\')) (loop (+ i 1) brace paren #f td))
                  ((and line-start (string=? tok "#"))
                   (let* ((kw (skip toks (+ i 1) c-blank?)))
                     (when (string=? (tok-text toks kw) "define")
                       (let ((name (skip toks (+ kw 1) c-blank?)))
                         (when (and (< name n) (ident? (tok-text toks name))
                                    (not (string=? (tok-text toks (+ kw 1)) "\n")))
                           (push! name "macro"))))
                     (loop (directive-end (+ i 1)) brace paren #f td)))
                  ((string=? tok "{")
                   (loop (+ i 1) (+ brace 1) paren #f
                         (if (and td (not (vector-ref td 1)) (= brace 0)) (vector (vector-ref td 0) #t brace #f) td)))
                  ((string=? tok "}")
                   (let ((depth (max 0 (- brace 1))))
                     (loop (+ i 1) depth paren #f
                           (if (and td (vector-ref td 1) (= depth (vector-ref td 2)))
                               (vector (vector-ref td 0) #f depth (+ i 1))
                               td))))
                  ((string=? tok "(") (loop (+ i 1) brace (+ paren 1) #f td))
                  ((string=? tok ")") (loop (+ i 1) brace (max 0 (- paren 1)) #f td))
                  ((string=? tok ";")
                   (if (and td (= brace 0))
                       (let ((name (typedef-name toks (or (vector-ref td 3) (vector-ref td 0)) i)))
                         (when name (push! name "typedef"))
                         (loop (+ i 1) brace paren #f #f))
                       (loop (+ i 1) brace paren #f td)))
                  ((and (ident? tok) (= brace 0) (= paren 0))
                   (cond
                     ((and (string=? tok "typedef") (not td)) (loop (+ i 1) brace paren #f (vector (+ i 1) #f 0 #f)))
                     ((member tok '("struct" "enum" "union"))
                      (let ((tag (skip toks (+ i 1) c-blank?)))
                        (when (and (< tag n) (ident? (tok-text toks tag))
                                   (string=? (tok-text toks (skip toks (+ tag 1) c-blank?)) "{"))
                          (push! tag (if (string=? tok "enum") "enum" "struct"))))
                      (loop (+ i 1) brace paren #f td))
                     (else
                      (unless (or td (member tok c-not-functions))
                        (let ((open (skip toks (+ i 1) c-blank?)))
                          (when (string=? (tok-text toks open) "(")
                            (let ((close (after-parens toks open)))
                              (when (and close (string=? (tok-text toks (skip toks close c-blank?)) "{"))
                                (push! i "fn"))))))
                      (loop (+ i 1) brace paren #f td))))
                  (else (loop (+ i 1) brace paren #f td))))))))

    ;; ── Scheme ───────────────────────────────────────────────────────────────

    (define scheme-token
      (string-append "\n|[ \t\r]+|;[^\n]*|#\\|(?:[^|]|\\|+[^|#])*\\|+#|\"(?:\\\\.|[^\"\\\\])*\"|"
                     "#\\\\.[A-Za-z]*|,@|['`,]|[()\\[\\]]|[^\\s()\\[\\]{}\";'`,]+|."))

    (define (atom-text tok)
      (if (string-prefix? "\"" tok)
          (regex-replace-all "\\\\(.)" (substring tok 1 (max 1 (- (string-length tok) 1))) "$1" 'dotall)
          tok))

    (define (atom? tok)
      (not (or (scheme-blank? tok) (member tok '("(" ")" "[" "]" "{" "}" "'" "`" "," ",@")) (string-prefix? "#\\" tok))))

    (define (index-scheme text file buffer)
      (let ((toks (tokenize scheme-token text))
            (defs '()))
        (define n (vector-length toks))
        (define (push! name i kind)
          (let ((t (vector-ref toks i)))
            (set! defs (cons (vector name file buffer (vector-ref t 1) (vector-ref t 2) kind) defs))))
        ; stack: list of (head . container?), innermost first
        (let loop ((i 0) (stack '()))
          (if (>= i n)
              (reverse defs)
              (let ((tok (tok-text toks i)))
                (cond
                  ((member tok '("(" "["))
                   (let* ((container? (or (null? stack)
                                          (and (cdar stack)
                                               (member (caar stack) '("define-library" "begin" "cond-expand")))))
                          (h (skip toks (+ i 1) scheme-blank?))
                          (head (and container? (< h n) (atom? (tok-text toks h)) (atom-text (tok-text toks h)))))
                     (cond
                       ((not head) (loop (+ i 1) (cons (cons "" container?) stack)))
                       ((member head '("define" "define-syntax" "defcmd" "bred/define-command!"))
                        (let nested ((j (skip toks (+ h 1) scheme-blank?)) (stack (cons (cons head #t) stack)))
                          (if (member (tok-text toks j) '("(" "["))
                              (nested (skip toks (+ j 1) scheme-blank?) (cons (cons "" #f) stack))
                              (begin
                                (when (and (< j n) (atom? (tok-text toks j)))
                                  (push! (atom-text (tok-text toks j)) j
                                         (cond ((string=? head "define-syntax") "syntax")
                                               ((string=? head "define") "define")
                                               (else "defcmd"))))
                                (loop (if (and (< j n) (atom? (tok-text toks j))) (+ j 1) j) stack)))))
                       ((string=? head "define-library")
                        (let ((open (skip toks (+ h 1) scheme-blank?)))
                          (if (string=? (tok-text toks open) "(")
                              (let parts ((j (skip toks (+ open 1) scheme-blank?)) (acc '()))
                                (if (and (< j n) (atom? (tok-text toks j)))
                                    (parts (skip toks (+ j 1) scheme-blank?) (cons (atom-text (tok-text toks j)) acc))
                                    (begin
                                      (push! (string-append "(" (string-join (reverse acc) " ") ")") open "library")
                                      (loop (if (string=? (tok-text toks j) ")") (+ j 1) j)
                                            (cons (cons head #t) stack)))))
                              (loop (+ h 1) (cons (cons head #t) stack)))))
                       (else (loop (+ h 1) (cons (cons head container?) stack))))))
                  ((member tok '(")" "]")) (loop (+ i 1) (if (pair? stack) (cdr stack) stack)))
                  (else (loop (+ i 1) stack))))))))

    ;; ── Daybreak and Markdown ────────────────────────────────────────────────

    (define (index-lines text file buffer match)
      (let ((lines (text-lines text)))
        (let loop ((i 0) (defs '()) (state #f))
          (if (= i (vector-length lines))
              (reverse defs)
              (let-values (((found state) (match (vector-ref lines i) (+ i 1) state)))
                (loop (+ i 1)
                      (if found
                          (cons (vector (car found) file buffer (+ i 1) (cadr found) (caddr found)) defs)
                          defs)
                      state))))))

    (define (daybreak-line line number state)
      (let ((m (regex-find "^([ \t]*(fun|type)[ \t]+)([A-Za-z_][A-Za-z0-9_]*)" line)))
        (values (and m (list (cadddr m) (+ 1 (byte-length (cadr m))) (caddr m))) state)))

    ; state: #f, 'fence, or the front matter's opening character
    (define (markdown-line line number state)
      (let ((trimmed (string-trim line)))
        (cond
          ((and (= number 1) (member trimmed '("---" "+++"))) (values #f (string-ref trimmed 0)))
          ((char? state)
           (values #f (if (if (char=? state #\-) (member trimmed '("---" "...")) (string=? trimmed "+++")) #f state)))
          ((string-prefix? "```" (substring line (string-length (leading-blanks line)) (string-length line)))
           (values #f (if (eq? state 'fence) #f 'fence)))
          ((eq? state 'fence) (values #f state))
          (else
           (let ((m (regex-find "^([ \t]*#{1,6}[ \t]+)(.*?)[ \t#]*$" (regex-replace-all "\r$" line ""))))
             (values (and m (not (string=? (caddr m) "")) (list (caddr m) (+ 1 (byte-length (cadr m))) "heading"))
                     state))))))

    (define indexable '("C" "Scheme" "Daybreak" "Markdown"))

    ; Definitions in text of the given language, as vectors #(name file buffer line col kind).
    (define (bred/index-symbols language text file buffer)
      (cond ((string=? language "C") (index-c text file buffer))
            ((string=? language "Scheme") (index-scheme text file buffer))
            ((string=? language "Daybreak") (index-lines text file buffer daybreak-line))
            ((string=? language "Markdown") (index-lines text file buffer markdown-line))
            (else '())))

    ;; ── Navigation ───────────────────────────────────────────────────────────

    (define (bred/symbol-at-point)
      (let* ((line (bred/point-line))
             (col (bred/point-col))
             (word (if (string=? (bred/buffer-language) "Scheme") "[^\\s()\\[\\]{}\";'`,]" "[A-Za-z0-9_]"))
             (left (car (regex-find (string-append word "*$") (bred/range-text line 0 line col))))
             (right (car (regex-find (string-append "^" word "*") (bred/range-text line col line 1000000000))))
             (sym (string-append left right)))
        (and (not (string=? sym "")) (< (byte-length sym) 128) sym)))

    (define (normalize path) (if (string=? path "") "" (bred/expand-file-name path)))

    (define (buffer-for file name)
      (let ((names (bred/buffer-list)))
        (or (and (not (string=? file ""))
                 (let loop ((ns names))
                   (cond ((null? ns) #f)
                         ((string=? (normalize (bred/buffer-path (car ns))) file) (car ns))
                         (else (loop (cdr ns))))))
            (and (member name names) name))))

    ; Each entry: (path buffer-name line col), col in bytes.
    (define markers '())

    ; Visits the file, or the buffer when there is no file: #t, or #f after reporting why not.
    (define (go! file name on-missing on-fail)
      (let ((buffer (buffer-for file name)))
        (cond (buffer (bred/switch-buffer! buffer) #t)
              ((string=? file "") (fail! on-missing) #f)
              ((and (bred/find-file! file) (string=? (normalize (bred/buffer-path)) file)) #t)
              (else (fail! (string-append on-fail file)) #f))))

    (define (jump! def)
      (set! markers (cons (list (normalize (bred/buffer-path)) (bred/buffer-name) (bred/point-line) (bred/point-col))
                          markers))
      (when (go! (def-file def) (def-buffer def) "Target buffer not found" "Failed to open ")
        (bred/set-point! (def-line def) (- (def-col def) 1))
        (bred/message! (string-append (def-name def) " -> " (bred/buffer-name) ":" (number->string (def-line def))))))

    (define (bred/xref-pop-marker!)
      (if (null? markers)
          (fail! "Marker stack is empty")
          (let ((m (car markers)))
            (set! markers (cdr markers))
            (when (go! (car m) (cadr m) "Previous buffer no longer exists" "Cannot reopen ")
              (bred/set-point! (caddr m) (cadddr m))
              (bred/message! (string-append "Returned to " (bred/buffer-name) ":" (number->string (caddr m))))))))

    (define (read-file path)
      (guard (e (#t #f))
        (let ((text (call-with-input-file path (lambda (port) (read-string 2097153 port)))))
          (and (string? text) (<= (string-length text) 2097152) text))))

    ; Every definition of sym in open buffers and project files, the current file's first.
    ; ponytail: rereads every project file per lookup (prefiltered by a regex search for sym); cache an index keyed
    ; by file mtime if large projects make M-. slow.
    (define (definitions sym)
      (let* ((pattern (regex-replace-all "[\\\\.^$|?*+()\\[\\]{}]" sym "\\\\$0"))
             (seen '())
             (defs '()))
        (define (add! language text file buffer)
          (when (regex-match? pattern text)
            (set! defs (append defs (bred/index-symbols language text file buffer)))))
        (for-each (lambda (name)
                    (let ((language (bred/buffer-language name))
                          (file (normalize (bred/buffer-path name))))
                      (unless (or (bred/buffer-special? name) (not (member language indexable)))
                        (unless (string=? file "") (set! seen (cons file seen)))
                        (add! language (bred/buffer-text name) file name))))
                  (bred/buffer-list))
        (let ((root (bred/project-root)))
          (unless (string=? root "")
            (for-each (lambda (rel)
                        (let ((language (bred/file-language rel))
                              (file (bred/expand-file-name rel root)))
                          (when (and (member language indexable) (not (member file seen)))
                            (let ((text (read-file file)))
                              (when text
                                (add! language text file (car (regex-find "[^/]*$" file))))))))
                      (bred/project-files root))))
        (let loop ((ds defs) (acc '()))
          (if (null? ds)
              (sort-definitions (reverse acc))
              (let ((d (car ds)))
                (loop (cdr ds)
                      (if (and (or (string=? (def-name d) sym) (string=? (def-name d) (string-append "(" sym ")")))
                               (not (find-same d acc)))
                          (cons d acc)
                          acc)))))))

    (define (find-same d ds)
      (and (pair? ds)
           (or (and (= (def-line d) (def-line (car ds)))
                    (string=? (def-file d) (def-file (car ds)))
                    (string=? (def-buffer d) (def-buffer (car ds)))
                    (string=? (def-name d) (def-name (car ds))))
               (find-same d (cdr ds)))))

    (define (sort-definitions defs)
      (let* ((file (normalize (bred/buffer-path)))
             (buffer (bred/buffer-name))
             (here? (lambda (d) (or (and (not (string=? file "")) (string=? (def-file d) file))
                                    (and (string=? (def-file d) "") (string=? (def-buffer d) buffer))))))
        (list-sort (lambda (a b)
                     (cond ((not (eq? (here? a) (here? b))) (here? a))
                           ((not (string=? (def-file a) (def-file b))) (string<? (def-file a) (def-file b)))
                           ((not (string=? (def-buffer a) (def-buffer b))) (string<? (def-buffer a) (def-buffer b)))
                           ((not (= (def-line a) (def-line b))) (< (def-line a) (def-line b)))
                           (else (< (def-col a) (def-col b)))))
                   defs)))

    (define (xref-label d root)
      (let ((file (def-file d)))
        (string-append (cond ((string=? file "") (def-buffer d))
                             ((and (not (string=? root "")) (string-prefix? (string-append root "/") file))
                              (substring file (+ (string-length root) 1) (string-length file)))
                             (else file))
                       ":" (number->string (def-line d)) " [" (def-kind d) "] " (def-name d))))

    ; Lets the user pick one of (label . value), fuzzy, and calls proc with the value.
    (define (pick prompt entries proc)
      (bred/completing-read prompt (map car entries)
        (lambda (label)
          (let ((entry (assoc label entries)))
            (if entry
                (proc (cdr entry))
                (fail! (string-append "No match for " label)))))
        #:fuzzy #t))

    (define (bred/xref-find-definitions!)
      (let ((sym (bred/symbol-at-point)))
        (if (not sym)
            (fail! "No symbol at point")
            (let ((defs (definitions sym)))
              (cond ((null? defs) (fail! (string-append "No definition found for '" sym "'")))
                    ((null? (cdr defs)) (jump! (car defs)))
                    (else
                     (let ((root (bred/project-root)))
                       (pick "Select definition: " (map (lambda (d) (cons (xref-label d root) d)) defs) jump!))))))))

    (define (bred/imenu!)
      (let ((defs (bred/index-symbols (bred/buffer-language) (bred/buffer-text) (bred/buffer-path) (bred/buffer-name))))
        (if (null? defs)
            (fail! (string-append "No symbols found in " (bred/buffer-name)))
            (pick "Imenu: "
                  (map (lambda (d)
                         (cons (string-append (def-name d) " [" (def-kind d) "] L" (number->string (def-line d))) d))
                       defs)
                  (lambda (d)
                    (bred/set-point! (def-line d) (- (def-col d) 1))
                    (bred/message! (string-append "Imenu: " (def-name d) " (L" (number->string (def-line d)) ")")))))))))
