(define-library (bred occur)
  (export bred/install-occur!
          bred/occur!
          bred/show-occur!
          bred/occur-goto-occurrence!)
  (import (scheme base)
          (scheme cxr)
          (summa regex)
          (bred core)
          (bred text)
          (bred results))
  (begin
    ; Called by commands.scm on every init load, since a library body runs only once. Occur lists locations
    ; through (bred results), so RET, next-error, and previous-error work in *occur*.
    (define (bred/install-occur!)
      (bred/define-mode! "Occur" #:parent "Results")
      (bred/define-command! "occur" bred/occur! "List matching lines from buffer into *occur*" "Search"
                            '("Search text"))
      (bred/define-command! "occur-mode-goto-occurrence" bred/occur-goto-occurrence!
                            "Visit the occurrence on the current line of *occur*" "Search"))

    (define (non-empty-lines text)
      (let loop ((xs (vector->list (text-lines text))) (acc '()))
        (cond ((null? xs) (reverse acc))
              ((string=? (car xs) "") (loop (cdr xs) acc))
              (else (loop (cdr xs) (cons (car xs) acc))))))

    ; Shows header and body in *occur*. Body lines read "source-name:line: text", which RET follows into the
    ; active buffer; other "file:line:" lines open that file.
    (define (bred/show-occur! header body . source)
      (let* ((name (if (and (pair? source) (string? (car source))) (car source) (bred/buffer-name)))
             (path (bred/buffer-path))
             (own (if (string=? path "") (list 'buffer name) path))
             (prefix (string-append name ":"))
             (item (lambda (line)
                     (let ((m (and (string-prefix? prefix line)
                                   (regex-find "^(\\d+):" (substring line (string-length prefix) (string-length line)))))
                           (other (bred/parse-location line)))
                       (cond (m (list line own (string->number (cadr m)) 0 #f))
                             (other (list line (car other) (cadr other) (caddr other) #f))
                             (else #f)))))
             (items (let loop ((xs (non-empty-lines body)) (acc '()))
                      (cond ((null? xs) (reverse acc))
                            ((item (car xs)) => (lambda (it) (loop (cdr xs) (cons it acc))))
                            (else (loop (cdr xs) acc))))))
        (bred/results-show! "*occur*" "Occur" (lambda () (list (non-empty-lines header) items)))))

    (define (bred/occur-goto-occurrence!) (bred/results-visit-at-point!))

    (define (quote-regex text)
      (regex-replace-all "[\\\\.^$|?*+()\\[\\]{}]" text "\\\\$0"))

    (define last-query "")

    (define (bred/occur!)
      (bred/read-string "Occur: "
        (lambda (query)
          (if (string=? query "")
              (fail! "Occur query is empty")
              (let* ((name (bred/buffer-name))
                     (lines (text-lines (bred/buffer-text)))
                     (pattern (quote-regex query)))
                (set! last-query query)
                (let loop ((i (vector-length lines)) (body '()) (count 0))
                  (if (> i 0)
                      (let ((line (vector-ref lines (- i 1))))
                        (if (regex-match? pattern line)
                            (loop (- i 1) (cons (string-append name ":" (number->string i) ": " line "\n") body)
                                  (+ count 1))
                            (loop (- i 1) body count)))
                      (begin
                        (bred/show-occur!
                          (string-append "; *occur* - \"" query "\" in " name " (" (number->string count)
                                         " match(es))  (RET jump, n/p step, q quit)")
                          (apply string-append body)
                          name)
                        (bred/message! (string-append "Occur: " (number->string count) " match(es) for \""
                                                      query "\""))))))))
        #:initial last-query))))
