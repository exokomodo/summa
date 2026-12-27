; Debugs Scheme programs, which run on a thread of bred itself. The part that needs the interpreter is
; bred_dbg_scheme_backend.c; this makes a debug adapter of it.
(define-library (bred debug-scheme)
  (export open-scheme-session)
  (import (scheme base)
          (scheme file)
          (bred core)
          (bred debug-adapter)
          (bred debug-scheme-native)
          (bred debug-session))
  (begin
    (define (read-file path)
      (call-with-input-file path
        (lambda (port)
          (let loop ((parts '()))
            (let ((part (read-string 65536 port)))
              (if (eof-object? part)
                  (apply string-append (reverse parts))
                  (loop (cons part parts))))))))

    ; Unsaved text and buffers without a file come before what is on disk. #f when there is no such program.
    (define (source-of program)
      (let ((buffer (find-first (lambda (name) (or (string=? name program) (equal? (bred/buffer-path name) program)))
                                (bred/buffer-list))))
        (if (and buffer (or (member buffer (bred/modified-buffers)) (not (file? program))))
            (bred/buffer-text buffer)
            (guard (e (#t #f)) (read-file program)))))

    (define (breakpoints)
      (map (lambda (b) (list (field b 'file) (field b 'line) (field b 'col) (field b 'enabled) (field b 'condition)))
           (dbg/adapter-breakpoints)))

    (define (open-scheme-session)
      (define program #f)
      (define source #f)
      (define stop-on-entry? #f)

      (define (verify!)
        (for-each (lambda (b) (dbg/breakpoint-verified! (field b 'id))) (dbg/adapter-breakpoints))
        #t)

      (define (start!)
        (debug/scheme-launch! program source stop-on-entry? (breakpoints))
        (verify!)
        (dbg/notify-running!))

      (define (launch config)
        (set! program (field config 'program))
        (set! source (or (field config 'source) (source-of program)))
        (set! stop-on-entry? (field config 'stop-on-entry))
        (if source (start!) (string-append "Unable to read Scheme source: " program)))

      (define (resume mode)
        (and (debug/scheme-resume! mode) (dbg/notify-running!)))

      (define (poll)
        (let* ((events (debug/scheme-poll!)) (output (field events 'output)) (why (field events 'stopped)))
          (when output (dbg/output-append! output))
          (cond (why (dbg/notify-stopped! why) (set-stop-note! (field events 'note)))
                ((field events 'error) => notify-error!)
                ((assq 'exited events) => (lambda (exited) (dbg/notify-exited! (cdr exited)))))
          (pair? events)))

      (define (expand var)
        (debug/scheme-expand (field var 'ref) (field var 'start) (field var 'count)))

      (define (say . parts) (dbg/console-append! (string-append (apply string-append parts) "\n")))

      ; Commands of a debugger, and any other text as an expression.
      (define (console command)
        (cond ((member command '("s" "step")) (resume 'step-into))
              ((member command '("n" "next")) (resume 'step-over))
              ((member command '("f" "out" "finish")) (resume 'step-out))
              ((member command '("c" "cont" "continue")) (resume 'continue))
              ((string=? command "bt")
               (for-each (lambda (f)
                           (say "#" (number->string (frame-index f)) " " (frame-func f) " " (frame-raw-file f) ":"
                                (number->string (frame-line f)) ":" (number->string (frame-col f))
                                (if (> (frame-tail f) 0) " [tail]" "")))
                         (frame-list))
               #t)
              ((string=? command "locals")
               (for-each (lambda (v) (say (field v 'name) " = " (field v 'value))) (dbg/describe-locals))
               #t)
              (else
               (let ((answer (debug/scheme-eval (stop-frame-id) command)))
                 (cond ((pair? answer) (say "=> " (field answer 'value)) #t)
                       (else (say "error: " answer) #f))))))

      (list
        (cons 'launch launch)
        (cons 'stop debug/scheme-stop!)
        (cons 'restart start!)
        (cons 'poll poll)
        (cons 'continue (lambda () (resume 'continue)))
        (cons 'step-over (lambda () (resume 'step-over)))
        (cons 'step-into (lambda () (resume 'step-into)))
        (cons 'step-out (lambda () (resume 'step-out)))
        (cons 'pause debug/scheme-pause!)
        (cons 'sync-breakpoints (lambda () (debug/scheme-set-breakpoints! (breakpoints)) (verify!)))
        (cons 'threads (lambda () '(((id . 1) (name . "scheme-main") (current . #t)))))
        (cons 'stack (lambda (thread) (debug/scheme-stack)))
        (cons 'locals debug/scheme-locals)
        (cons 'expand expand)
        (cons 'eval debug/scheme-eval)
        (cons 'eval-var debug/scheme-eval)
        (cons 'console console)))

    (register-built-in! "scheme" "SCHEME" open-scheme-session)))
