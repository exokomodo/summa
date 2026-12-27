; What debug adapters share: reading what bred and a debugger tell them, finding programs, and driving a debugger
; process.
(define-library (bred debug-adapter)
  (export field
          ref
          ->int
          text
          int
          items
          prefix?
          quoted
          bytes->text
          child-expr
          find-first
          filter
          env
          file?
          program?
          in-path
          make-debugger
          debugger-running?
          debugger-start!
          debugger-send!
          debugger-interrupt!
          debugger-await!
          debugger-poll!
          debugger-kill!)
  (import (scheme base)
          (scheme process-context)
          (scheme time)
          (bred core)
          (summa regex))
  (begin
    ; ── Values ──

    ; The value under a symbol in what bred passes to an adapter, or #f.
    (define (field alist key)
      (let ((cell (assq key alist))) (and cell (cdr cell))))

    ; The value under a string key in what the debugger answered, or #f.
    (define (ref object key)
      (let ((cell (and (pair? object) (assoc key object))))
        (and cell (cdr cell))))

    (define (->int x default)
      (let ((n (if (string? x) (string->number x) x)))
        (if (exact-integer? n) n default)))

    ; The text under a string key, or #f.
    (define (text object key)
      (let ((v (ref object key))) (and (string? v) v)))

    (define (int object key default) (->int (ref object key) default))

    ; The objects in the array under a string key.
    (define (items object key)
      (let ((v (ref object key))) (if (list? v) v '())))

    (define (prefix? p s)
      (and (<= (string-length p) (string-length s)) (string=? p (substring s 0 (string-length p)))))

    ; A string argument, as gdb and lldb read them.
    (define (quoted text)
      (let ((out (open-output-string)))
        (write-char #\" out)
        (string-for-each
          (lambda (c)
            (when (or (char=? c #\") (char=? c #\\)) (write-char #\\ out))
            (write-char c out))
          text)
        (write-char #\" out)
        (get-output-string out)))

    ; Debuggers print what a program left in memory, which need not be UTF-8.
    (define (bytes->text bv start end)
      (guard (e (#t (let ((copy (bytevector-copy bv start end)))
                      (do ((i 0 (+ i 1)))
                          ((= i (bytevector-length copy)) (utf8->string copy))
                        (when (> (bytevector-u8-ref copy i) 127) (bytevector-u8-set! copy i 63))))))
        (utf8->string bv start end)))

    ; The expression for the child a debugger calls `name`, inside a parent of the given kind.
    (define (child-expr parent kind name)
      (let ((inside (string-append "(" parent ")")))
        (cond ((or (string=? parent "") (string=? name "")) "")
              ((char=? (string-ref name 0) #\[) (string-append inside name))
              ((and (eq? kind 'array) (char<=? #\0 (string-ref name 0) #\9)) (string-append inside "[" name "]"))
              ((not (eq? kind 'pointer)) (string-append inside "." name))
              ((char=? (string-ref name 0) #\*) (string-append "*" inside))
              (else (string-append inside "->" name)))))

    (define (find-first ok? xs)
      (and (pair? xs) (if (ok? (car xs)) (car xs) (find-first ok? (cdr xs)))))

    (define (filter keep? xs)
      (let loop ((xs xs) (acc '()))
        (cond ((null? xs) (reverse acc))
              ((keep? (car xs)) (loop (cdr xs) (cons (car xs) acc)))
              (else (loop (cdr xs) acc)))))

    ; ── Files ──

    ; The value of an environment variable that is not empty, or #f.
    (define (env name)
      (let ((value (get-environment-variable name))) (and value (not (string=? value "")) value)))

    (define (file? path)
      (let* ((real (bred/file-truename path))
             (attributes (and real (bred/file-attributes real))))
        (and attributes (not (field attributes 'directory?)) attributes)))

    ; Whether anybody may run it, which is all the mode bits tell.
    (define (program? path)
      (let ((attributes (file? path)))
        (and attributes
             (let ((mode (field attributes 'mode)))
               (or (odd? mode) (odd? (quotient mode 8)) (odd? (quotient mode 64)))))))

    ; The path of a program in $PATH, or #f.
    (define (in-path name)
      (find-first program?
                  (map (lambda (m) (string-append (car m) "/" name))
                       (regex-find-all "[^:]+" (or (env "PATH") "")))))

    ; ── Process ──

    ; At most one debugger process at a time. on-exit gets the exit code when it ends by itself.
    (define-record-type <debugger>
      (new-debugger name handle exit-code on-exit)
      debugger?
      (name name)
      (handle handle set-handle!)
      (exit-code exit-code set-exit-code!)     ; set once the process is gone
      (on-exit on-exit))

    (define (make-debugger name on-exit) (new-debugger name #f #f on-exit))

    (define (debugger-running? d) (and (handle d) #t))

    ; #f, or a string saying what went wrong. options are more options for bred/process-start.
    (define (debugger-start! d argv cwd on-output . options)
      (set-exit-code! d #f)
      (guard (e (#t (string-append "failed to spawn " (name d) ": " (car argv))))
        (set-handle! d
          (apply bred/process-start argv
                 #:cwd (or cwd "")
                 #:on-output on-output
                 #:on-exit (lambda (code) (set-exit-code! d code))
                 options))
        #f))

    (define (debugger-send! d text)
      (and (handle d) (bred/process-send! (handle d) text)))

    (define (debugger-interrupt! d)
      (and (handle d) (bred/process-interrupt! (handle d))))

    ; Lets output arrive through on-output for up to ms.
    (define (wait! d ms)
      (let ((result (bred/process-wait! (handle d) ms)))
        (when (integer? result) (set-exit-code! d result))))

    (define (report-exit! d)
      (when (handle d)
        (set-handle! d #f)
        ((on-exit d) (exit-code d))))

    ; Calls (next) after each arrival of output until it returns a value other than #f, and returns that. #f when the
    ; time is up or the debugger is gone.
    (define (debugger-await! d ms next)
      (let ((deadline (+ (current-jiffy) (quotient (* ms (jiffies-per-second)) 1000))))
        (let loop ()
          (or (next)
              (and (handle d)
                   (if (exit-code d)
                       (begin (report-exit! d) #f)
                       (let ((left (quotient (* 1000 (- deadline (current-jiffy))) (jiffies-per-second))))
                         (and (> left 0)
                              (begin (wait! d left) (loop))))))))))

    ; For an adapter's poll operation: (handle-output) returns #t if it did anything.
    (define (debugger-poll! d handle-output)
      (and (handle d)
           (begin
             (unless (exit-code d) (wait! d 0))
             (let ((changed (handle-output)))
               (if (and (handle d) (exit-code d))
                   (begin (report-exit! d) #t)
                   changed)))))

    (define (debugger-kill! d)
      (when (handle d)
        (bred/process-kill! (handle d))
        (set-handle! d #f)))))
