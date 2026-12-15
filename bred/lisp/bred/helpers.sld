(define-library (bred helpers)
  (export bred/status!
          bred/bind-keys!
          bred/on-hook!
          bred/define-simple-command!
          bred/buffer-summary)
  (import (scheme base)
          (bred core))
  (begin
    (define (bred/status! msg)
      (bred/message! msg))

    (define (bred/bind-keys! pairs)
      (for-each
        (lambda (entry)
          (bred/bind-key! (car entry)
                          (if (pair? (cdr entry))
                              (car (cdr entry))
                              (cdr entry))))
        pairs))

    (define (bred/on-hook! hook-name expr)
      (bred/add-hook! hook-name expr))

    (define (bred/define-simple-command! name expr . doc-opt)
      (if (null? doc-opt)
          (bred/define-command! name expr)
          (bred/define-command! name expr (car doc-opt))))

    (define (bred/buffer-summary)
      (string-append
        (bred/buffer-name)
        " ["
        (bred/buffer-mode)
        "] L"
        (number->string (bred/point-line))
        "/"
        (number->string (bred/line-count))
        " C"
        (number->string (bred/point-col))))))
