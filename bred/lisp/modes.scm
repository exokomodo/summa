; Bred major-mode Scheme utilities

(define (bred/mode-comment-prefix)
  (let ((m (bred/buffer-mode)))
    (cond
      ((or (equal? m "C") (equal? m "C/C23") (equal? m "Rust") (equal? m "Go")
           (equal? m "TypeScript") (equal? m "JavaScript")
           (equal? m "JSON") (equal? m "CSS")) "// ")
      ((equal? m "Daybreak") "? ")
      ((or (equal? m "Bazel") (equal? m "YAML") (equal? m "TOML")
           (equal? m "Shell") (equal? m "Makefile")) "# ")
      ((or (equal? m "Markdown") (equal? m "HTML")) "<!-- ")
      (else "; "))))

(define (bred/insert-banner!)
  (let ((pfx (bred/mode-comment-prefix)))
    (bred/insert! (string-append pfx "=== Bred x summa/scheme ===\n"))
    (bred/message! "Inserted banner")))
