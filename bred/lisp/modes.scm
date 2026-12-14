; Bred major-mode Scheme utilities

(define (bred/mode-comment-prefix)
  (let ((m (bred/buffer-mode)))
    (cond
      ((equal? m "C/C23") "// ")
      ((equal? m "Daybreak") "? ")
      ((equal? m "Bazel") "# ")
      ((equal? m "DRON") "# ")
      ((equal? m "Markdown") "<!-- ")
      (else "; "))))

(define (bred/insert-banner!)
  (let ((pfx (bred/mode-comment-prefix)))
    (bred/insert! (string-append pfx "=== Bred x summa/scheme ===\n"))
    (bred/message! "Inserted banner")))
