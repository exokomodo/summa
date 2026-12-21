(define-library (bred helpers)
  (export bred/status!
          bred/message
          bred/bind-keys!
          bred/on-hook!
          bred/define-simple-command!
          bred/buffer-summary)
  (import (scheme base)
          (scheme write)
          (bred core))
  (begin
    (define (bred/status! msg)
      (bred/message! msg))

    ; Directives: ~a displays, ~s writes, ~~ is a tilde.
    (define (bred/message fmt . args)
      (let ((out (open-output-string))
            (n (string-length fmt)))
        (let loop ((i 0) (args args))
          (if (>= i n)
              (bred/message! (get-output-string out))
              (let ((c (string-ref fmt i))
                    (d (if (< (+ i 1) n) (string-ref fmt (+ i 1)) #\null)))
                (cond
                  ((not (char=? c #\~))
                   (write-char c out)
                   (loop (+ i 1) args))
                  ((char=? d #\~)
                   (write-char d out)
                   (loop (+ i 2) args))
                  ((not (memv d '(#\a #\s)))
                   (error "bred/message: unknown directive in" fmt))
                  ((null? args)
                   (error "bred/message: not enough arguments for" fmt))
                  (else
                   ((if (char=? d #\a) display write) (car args) out)
                   (loop (+ i 2) (cdr args)))))))))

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

    ; opts: [doc [category [prompts]]]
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
