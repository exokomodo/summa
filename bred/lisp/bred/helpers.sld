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

    ; opts: [local?]
    (define (bred/on-hook! hook-name proc . opts)
      (apply bred/add-hook! hook-name proc opts))

    ; opts: [doc [category [prompts?]]]
    (define (bred/define-simple-command! name proc . opts)
      (apply bred/define-command! name proc opts))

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
