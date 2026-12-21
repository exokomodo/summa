(define-library (bred occur)
  (export bred/install-occur!
          bred/occur!
          bred/show-occur!
          bred/occur-goto-occurrence!)
  (import (scheme base)
          (scheme cxr)
          (summa regex)
          (bred core)
          (bred text))
  (begin
    ; Called by commands.scm on every init load, since a library body runs only once.
    (define (bred/install-occur!)
      (let ((keys (bred/make-keymap)))
        (bred/keymap-set! keys "RET" "occur-mode-goto-occurrence")
        (bred/keymap-set! keys "n" "next-line")
        (bred/keymap-set! keys "p" "previous-line")
        (bred/keymap-set! keys "q" "quit-window")
        (bred/define-mode! "Occur" #:keymap keys))
      (bred/define-command! "occur" bred/occur! "List matching lines from buffer into *occur*" "Search"
                            '("Search text"))
      (bred/define-command! "occur-mode-goto-occurrence" bred/occur-goto-occurrence!
                            "Visit the occurrence on the current line of *occur*" "Search"))

    ; Shows header and body in *occur*. Body lines read "source-name:line: text", which RET follows.
    (define (bred/show-occur! header body . source)
      (let ((name (if (and (pair? source) (string? (car source))) (car source) (bred/buffer-name)))
            (path (bred/buffer-path))
            (text (string-append
                    (if (string=? header "") "" (if (string-suffix? "\n" header) header (string-append header "\n")))
                    (if (string=? body "") "(No matches found)\n" body))))
        (bred/create-special-buffer! "*occur*" "Occur" #:revert (lambda () (bred/set-buffer-text! text #t)))
        (bred/switch-buffer! "*occur*")
        (bred/buffer-local-set! 'occur-source (cons name path))
        (bred/set-point! (if (string=? header "") 1 2) 0)
        #t))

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
        #:initial last-query))

    (define (buffer-with-path path)
      (let loop ((names (bred/buffer-list)))
        (cond ((or (null? names) (string=? path "")) #f)
              ((string=? (bred/buffer-path (car names)) path) (car names))
              (else (loop (cdr names))))))

    (define (bred/occur-goto-occurrence!)
      (let* ((source (bred/buffer-local-ref 'occur-source '("" . "")))
             (text (bred/current-line))
             (own (regex-find (string-append "^" (quote-regex (car source)) ":(\\d+):") text))
             (other (regex-find "^\\s*([^:\\s]*[^:\\s\\d][^:\\s]*):(\\d+):" text))
             (target (cond (own (car source)) (other (cadr other)) (else #f)))
             (line (cond (own (string->number (cadr own))) (other (string->number (caddr other))) (else 0))))
        (if (or (not target) (= line 0))
            (fail! "No occurrence on current line")
            (let ((name (or (buffer-with-path (cdr source))
                            (and (member target (bred/buffer-list)) target)
                            (and (member (car source) (bred/buffer-list)) (car source)))))
              (cond (name (bred/switch-buffer! name))
                    ((not (string=? (cdr source) "")) (bred/find-file! (cdr source))))
              (if (and (not name) (string=? (cdr source) ""))
                  (fail! (string-append "Source buffer '" target "' not found"))
                  (begin
                    (bred/goto-line! line)
                    (bred/message! (string-append "Jumped to " (bred/buffer-name) ":" (number->string line)))))))))))
