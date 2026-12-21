; Bred major-mode Scheme utilities

(define (bred/insert-banner!)
  (let ((pfx (bred/mode-comment-prefix)))
    (bred/insert! (string-append pfx "=== Bred x summa/scheme ===\n"))
    (bred/message! "Inserted banner")))
