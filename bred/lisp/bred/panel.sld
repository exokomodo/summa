(define-library (bred panel)
  (export bred/open-panel!
          bred/buffer-panel!)
  (import (scheme base)
          (bred core))
  (begin
    ; Show clickable entries, a list of (label . thunk), in a side window. Reopening a panel replaces it.
    ; Returns the window; the selected ordinary window keeps the focus.
    (define (bred/open-panel! name side size title entries)
      (if (member name (bred/buffer-list))
          (bred/kill-buffer! name)) ; closes its side window too
      (bred/create-buffer! name)
      (let ((from (bred/selected-window))
            (panel (bred/display-buffer name #:side side #:size size)))
        (bred/select-window! panel)
        (bred/set-buffer-text!
          (apply string-append
                 (map (lambda (entry) (string-append (car entry) "\n")) entries))
          #t)
        (bred/set-header-line! title)
        (bred/set-mode-line! "click/RET open, q close")
        (let loop ((line 1) (rest entries))
          (when (pair? rest)
            (bred/add-button! line 0 #f (cdr (car rest)))
            (loop (+ line 1) (cdr rest))))
        (bred/exec-command! "read-only-mode")
        (bred/select-window! from)
        panel))

    (define (bred/buffer-panel!)
      (let loop ((names (bred/buffer-list)) (entries '()))
        (cond
          ((null? names)
           (bred/open-panel! "*buffers-panel*" 'left 24 "Buffers" (reverse entries))
           (bred/message! "Buffer panel"))
          ((equal? (car names) "*buffers-panel*")
           (loop (cdr names) entries))
          (else
           (let ((name (car names)))
             (loop (cdr names)
                   (cons (cons name (lambda () (bred/switch-buffer! name))) entries)))))))))
