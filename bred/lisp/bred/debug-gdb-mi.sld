; The gdb-mi debug adapter: drives gdb through its machine interface (GDB/MI) over the subprocess API.
;
; Importing this library registers the adapter. bred imports it the first time gdb is needed, so it is not part of
; init.scm. EXTENDING.md, "Debug adapters", describes the operations a session provides.
(define-library (bred debug-gdb-mi)
  (export mi-parse-line
          mi-type
          mi-token
          mi-class
          mi-results
          mi-ref
          open-gdb-mi-session)
  (import (scheme base)
          (scheme time)
          (bred core)
          (bred debug-native))
  (begin
    ; ── Parser ──

    ; One line of output. type is its first character after the token: #\^ for the reply to a command, #\* #\+ #\= for
    ; events, #\~ #\@ #\& for text. results is an alist, or the text itself.
    (define-record-type <mi-record>
      (make-mi-record type token class results)
      mi-record?
      (type mi-type)
      (token mi-token)
      (class mi-class)
      (results mi-results))

    ; The value under a string key in a tuple, or #f.
    (define (mi-ref tuple key)
      (let ((cell (and (pair? tuple) (assoc key tuple))))
        (and cell (cdr cell))))

    (define (digit? b) (<= 48 b 57))

    (define (name-byte? b)
      (or (<= 97 b 122) (<= 65 b 90) (digit? b) (= b 45) (= b 95)))

    ; gdb prints what a program left in memory, which need not be UTF-8.
    (define (bytes->text bv start end)
      (guard (e (#t (let ((copy (bytevector-copy bv start end)))
                      (do ((i 0 (+ i 1)))
                          ((= i (bytevector-length copy)) (utf8->string copy))
                        (when (> (bytevector-u8-ref copy i) 127) (bytevector-u8-set! copy i 63))))))
        (utf8->string bv start end)))

    (define (unescape b)
      (case b
        ((110) "\n")
        ((114) "\r")
        ((116) "\t")
        (else (string (integer->char (if (< b 128) b 63))))))

    ; A record, or #f for a line that is not one: the "(gdb)" prompt, or output of the program being debugged.
    ; Strings stay strings; a tuple is an alist; a list is a list, of (name . value) pairs when its items are named.
    ; Works on bytes, because indexing a string counts its characters from the start.
    (define (mi-parse-line line)
      (define bv (string->utf8 line))
      (define end (bytevector-length bv))
      (define pos 0)
      (define (peek) (if (< pos end) (bytevector-u8-ref bv pos) 0))
      (define (next!) (set! pos (+ pos 1)))

      (define (skip-while! pred)
        (let loop () (when (and (< pos end) (pred (peek))) (next!) (loop))))

      (define (parse-name)
        (let ((start pos))
          (skip-while! name-byte?)
          (bytes->text bv start pos)))

      ; At the opening quote. Ends at the closing one, or at the end of a line that was cut short.
      (define (parse-string)
        (next!)
        (let loop ((start pos) (i pos) (parts '()))
          (let ((b (if (< i end) (bytevector-u8-ref bv i) 34)))
            (cond ((= b 34)
                   (set! pos (+ i 1))
                   (let ((text (bytes->text bv start i)))
                     (if (null? parts) text (apply string-append (reverse (cons text parts))))))
                  ((and (= b 92) (< (+ i 1) end))
                   (loop (+ i 2)
                         (+ i 2)
                         (cons (unescape (bytevector-u8-ref bv (+ i 1))) (cons (bytes->text bv start i) parts))))
                  (else (loop start (+ i 1) parts))))))

      ; Items up to the byte `close`. Stops early, keeping what it has, at anything it does not understand.
      (define (parse-items close)
        (next!)
        (let loop ((acc '()))
          (cond ((>= pos end) (reverse acc))
                ((= (peek) close) (next!) (reverse acc))
                ((= (peek) 44) (next!) (loop acc))
                (else
                 (let ((item (parse-item)))
                   (if item (loop (cons item acc)) (reverse acc)))))))

      (define (parse-value)
        (case (peek)
          ((34) (parse-string))
          ((123) (parse-items 125))
          ((91) (parse-items 93))
          (else #f)))

      ; name=value as a pair, or a bare value. #f when it is neither.
      (define (parse-item)
        (if (name-byte? (peek))
            (let ((name (parse-name)))
              (and (= (peek) 61)
                   (begin (next!)
                          (let ((value (parse-value))) (and value (cons name value))))))
            (parse-value)))

      (skip-while! (lambda (b) (or (= b 32) (= b 9) (= b 13))))
      (let* ((token-start pos)
             (token (begin (skip-while! digit?)
                           (and (> pos token-start) (string->number (bytes->text bv token-start pos)))))
             (type (integer->char (let ((b (peek))) (if (< b 128) b 0)))))
        (next!)
        (case type
          ((#\~ #\@ #\&)
           (and (= (peek) 34) (make-mi-record type token "" (parse-string))))
          ((#\^ #\* #\+ #\=)
           (let ((class (parse-name)))
             (set! pos (- pos 1))     ; parse-items skips the opening byte; here there is none
             (make-mi-record type token class (parse-items 0))))
          (else #f))))

    ; ── Values ──

    (define (prefix? p s)
      (and (<= (string-length p) (string-length s)) (string=? p (substring s 0 (string-length p)))))

    (define (field alist key)
      (let ((cell (assq key alist))) (and cell (cdr cell))))

    (define (->int s default)
      (let ((n (and (string? s) (string->number s))))
        (if (exact-integer? n) n default)))

    ; An MI string argument.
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

    ; Lists of a reply's tuples, whether or not gdb named them.
    (define (tuples items)
      (map (lambda (item) (if (and (pair? item) (string? (car item))) (cdr item) item)) (or items '())))

    ; The expression for a child gdb calls `name`, inside a parent of the given kind.
    (define (child-expr parent kind name)
      (let ((inside (string-append "(" parent ")")))
        (cond ((or (string=? parent "") (string=? name "")) "")
              ((char=? (string-ref name 0) #\[) (string-append inside name))
              ((and (eq? kind 'array) (char<=? #\0 (string-ref name 0) #\9)) (string-append inside "[" name "]"))
              ((not (eq? kind 'pointer)) (string-append inside "." name))
              ((char=? (string-ref name 0) #\*) (string-append "*" inside))
              (else (string-append inside "->" name)))))

    ; ── Session ──

    ; Returns the operations of a new session, which owns at most one gdb process.
    (define (open-gdb-mi-session)
      (define handle #f)
      (define exit-code #f)          ; set once gdb itself is gone
      (define token 0)
      (define partial "")            ; output after the last newline
      (define ready '())             ; complete lines, oldest first
      (define incoming '())          ; complete lines that came after those, newest first

      ; Read-line does the splitting; the last line is only complete if the text ends in a newline.
      (define (receive! text)
        (let* ((text (string-append partial text))
               (whole? (char=? #\newline (string-ref text (- (string-length text) 1))))
               (in (open-input-string text)))
          (set! partial "")
          (let loop ((line (read-line in)))
            (unless (eof-object? line)
              (let ((next (read-line in)))
                (if (and (eof-object? next) (not whole?))
                    (set! partial line)
                    (set! incoming (cons line incoming)))
                (loop next))))))

      (define (next-line!)
        (when (null? ready)
          (set! ready (reverse incoming))
          (set! incoming '()))
        (and (pair? ready)
             (let ((line (car ready)))
               (set! ready (cdr ready))
               line)))

      ; Waits for output. Leaves it in the queue, or sets exit-code.
      (define (wait! ms)
        (let ((result (bred/process-wait! handle ms)))
          (when (integer? result) (set! exit-code result))))

      (define (report-exit!)
        (when handle
          (set! handle #f)
          (dbg/notify-exited! exit-code)))

      ; Returns an error message, or #f.
      (define (start! config cwd)
        (let ((exe (or (field config 'exe) "gdb")))
          (set! exit-code #f)
          (set! partial "")
          (set! ready '())
          (set! incoming '())
          (guard (e (#t (string-append "failed to spawn gdb: " exe)))
            (set! handle
              (bred/process-start (list exe "--nx" "--quiet" "--interpreter=mi3")
                #:cwd (or cwd "")
                #:on-output receive!
                #:on-stderr dbg/console-append!
                #:on-exit (lambda (code) (set! exit-code code))))
            #f)))

      (define (stop)
        (when handle
          (bred/process-send! handle "-gdb-exit\n")
          (bred/process-kill! handle)
          (set! handle #f))
        #t)

      ; Sends a command and handles events until its reply. #f if none came in time or gdb is gone.
      (define (request command ms)
        (set! token (+ token 1))
        (let ((mine token)
              (deadline (+ (current-jiffy) (quotient (* ms (jiffies-per-second)) 1000))))
          (and handle
               (bred/process-send! handle (string-append (number->string mine) command "\n"))
               (let loop ()
                 (let ((line (next-line!)))
                   (cond (line
                          (let ((rec (mi-parse-line line)))
                            (cond ((not rec) (loop))
                                  ((and (char=? (mi-type rec) #\^) (eqv? (mi-token rec) mine)) rec)
                                  (else (handle-event rec) (loop)))))
                         (exit-code (report-exit!) #f)
                         (else
                          (let ((left (quotient (* 1000 (- deadline (current-jiffy))) (jiffies-per-second))))
                            (and (> left 0)
                                 (begin (wait! left) (loop)))))))))))

      ; The results when the reply is ^done, else #f.
      (define (query command ms)
        (let ((rec (request command ms)))
          (and rec (string=? (mi-class rec) "done") (mi-results rec))))

      (define (accepted? rec)
        (and rec (not (string=? (mi-class rec) "error"))))

      (define (error-text rec default)
        (or (and rec (mi-ref (mi-results rec) "msg")) default))

      (define (handle-event rec)
        (case (mi-type rec)
          ((#\~) (dbg/console-append! (mi-results rec)))
          ((#\@) (dbg/output-append! (mi-results rec)))
          ((#\*)
           (cond ((string=? (mi-class rec) "stopped") (handle-stop (mi-results rec)))
                 ((string=? (mi-class rec) "running") (dbg/notify-running!))))))

      (define (handle-stop results)
        (let ((reason (or (mi-ref results "reason") ""))
              (thread (->int (mi-ref results "thread-id") #f)))
          (if (prefix? "exited" reason)
              (dbg/notify-exited! (->int (mi-ref results "exit-code") 0))
              (let ((why (cond ((string=? reason "breakpoint-hit") 'breakpoint)
                               ((string=? reason "end-stepping-range") 'step)
                               ((string=? reason "function-finished") 'step)
                               ((string=? reason "signal-received") 'signal)
                               (else 'pause))))
                (if thread (dbg/notify-stopped! why thread) (dbg/notify-stopped! why))))))

      (define (poll)
        (and handle
             (begin
               (unless exit-code (wait! 0))
               (let loop ((changed #f))
                 (let ((line (next-line!)))
                   (cond (line
                          (let ((rec (mi-parse-line line)))
                            (when rec (handle-event rec))
                            (loop (or changed (and rec #t)))))
                         (exit-code (report-exit!) #t)
                         (else changed)))))))

      (define (sync-breakpoints)
        (request "-break-delete" 2000)
        (for-each
          (lambda (bp)
            (let* ((results (query (string-append "-break-insert " (if (field bp 'enabled) "" "-d ")
                                                  (field bp 'file) ":" (number->string (field bp 'line)))
                                   3000))
                   (number (mi-ref (mi-ref results "bkpt") "number")))
              (when results
                (dbg/breakpoint-verified! (field bp 'id))
                (when (and number (field bp 'condition))
                  (request (string-append "-break-condition " number " " (field bp 'condition)) 2000)))))
          (dbg/adapter-breakpoints))
        #t)

      (define (launch config)
        (define (fail message) (stop) message)
        (or (start! config (field config 'cwd))
            (let ((rec (request (string-append "-file-exec-and-symbols " (quoted (field config 'program))) 5000)))
              (if (not (accepted? rec))
                  (fail (error-text rec "gdb failed to load binary"))
                  (begin
                    (unless (string=? (field config 'args) "")
                      (request (string-append "-exec-arguments " (field config 'args)) 2000))
                    (sync-breakpoints)
                    (let ((run (request (if (field config 'stop-on-entry) "-exec-run --start" "-exec-run") 5000)))
                      (if (accepted? run) #t (fail (error-text run "launch failed")))))))))

      (define (attach config)
        (or (start! config #f)
            (let ((rec (request (string-append "-target-attach " (number->string (field config 'pid))) 5000)))
              (if (accepted? rec)
                  #t
                  (begin (stop) (error-text rec "gdb failed to attach"))))))

      (define (resume command)
        (lambda () (accepted? (request command 4000))))

      (define (pause) (and handle (bred/process-interrupt! handle)))

      ; Below, #f leaves what bred shows as it is.

      (define (threads)
        (let* ((results (query "-thread-info" 3000))
               (current (mi-ref results "current-thread-id")))
          (let loop ((ts (tuples (mi-ref results "threads"))) (i 1) (acc '()))
            (if (null? ts)
                (and (pair? acc) (reverse acc))
                (let ((id (mi-ref (car ts) "id")))
                  (loop (cdr ts)
                        (+ i 1)
                        (cons (list (cons 'id (->int id i))
                                    (cons 'name (or (mi-ref (car ts) "name") "thread"))
                                    (cons 'stopped (equal? (mi-ref (car ts) "state") "stopped"))
                                    (cons 'current (and id (equal? id current))))
                              acc)))))))

      (define (stack thread)
        (let* ((results (or (query (string-append "-stack-list-frames --thread "
                                                  (number->string (if (> thread 0) thread 1)))
                                   3000)
                            (query "-stack-list-frames" 3000))))
          (and results
               (map (lambda (f)
                      (list (cons 'id (->int (mi-ref f "level") 0))
                            (cons 'func (or (mi-ref f "func") "??"))
                            (cons 'file (or (mi-ref f "fullname") (mi-ref f "file") ""))
                            (cons 'line (->int (mi-ref f "line") 0))
                            (cons 'address (or (mi-ref f "addr") 0))))
                    (tuples (mi-ref results "stack"))))))

      (define (locals frame)
        (request (string-append "-stack-select-frame " (number->string frame)) 2000)
        (let ((results (query "-stack-list-variables --all-values" 3000)))
          (and results
               (map (lambda (v)
                      (let ((name (or (mi-ref v "name") "")))
                        (list (cons 'name name)
                              (cons 'expr name)
                              (cons 'type (or (mi-ref v "type") ""))
                              (cons 'value (or (mi-ref v "value") "")))))
                    (tuples (mi-ref results "variables"))))))

      (define (expand var)
        (let* ((object (query (string-append "-var-create - * " (field var 'expr)) 3000))
               (name (mi-ref object "name"))
               (kind (field var 'kind))
               (known (field var 'child-count))
               (found (->int (mi-ref object "numchild") 0))
               (total (if (and (> found 0) (or (eq? kind 'array) (> found known))) found known))
               (start (field var 'start))
               (count (field var 'count))
               (range (if (or (eq? kind 'array) (> total count) (> start 0))
                          (string-append " " (number->string start) " " (number->string (+ start count)))
                          ""))
               (results (and name (query (string-append "-var-list-children --all-values " name range) 3000))))
          (and results
               (list (cons 'child-count total)
                     (cons 'children
                           (map (lambda (c)
                                  (let ((exp (or (mi-ref c "exp") "")))
                                    (list (cons 'name exp)
                                          (cons 'expr (child-expr (field var 'expr) kind exp))
                                          (cons 'type (or (mi-ref c "type") ""))
                                          (cons 'value (or (mi-ref c "value") ""))
                                          (cons 'child-count (->int (mi-ref c "numchild") 0)))))
                                (tuples (mi-ref results "children"))))))))

      (define (evaluate frame expr)
        (let ((rec (request (string-append "-data-evaluate-expression " (quoted expr)) 3000)))
          (cond ((not rec) "timeout evaluating expression")
                ((string=? (mi-class rec) "done")
                 (list (cons 'value (or (mi-ref (mi-results rec) "value") ""))))
                (else (error-text rec "gdb evaluation failed")))))

      ; A variable object also has a type and children, but not every expression makes one.
      (define (evaluate-var frame expr)
        (let ((object (query (string-append "-var-create - * " expr) 3000)))
          (if object
              (list (cons 'value (or (mi-ref object "value") ""))
                    (cons 'type (or (mi-ref object "type") ""))
                    (cons 'child-count (->int (mi-ref object "numchild") 0)))
              (evaluate frame expr))))

      (define (memory address size)
        (let* ((results (query (string-append "-data-read-memory-bytes " address " " (number->string size)) 3000))
               (blocks (tuples (mi-ref results "memory"))))
          (and (pair? blocks)
               (list (cons 'address (or (mi-ref (car blocks) "begin") 0))
                     (cons 'bytes (or (mi-ref (car blocks) "contents") ""))))))

      (define (registers)
        (let* ((names (list->vector (or (mi-ref (query "-data-list-register-names" 3000) "register-names") '())))
               (values (query "-data-list-register-values x" 3000)))
          (let loop ((vs (tuples (mi-ref values "register-values"))) (acc '()))
            (if (null? vs)
                (and (pair? acc) (reverse acc))
                (let* ((i (->int (mi-ref (car vs) "number") 0))
                       (name (if (< i (vector-length names)) (vector-ref names i) "")))
                  (loop (cdr vs)
                        (if (string=? name "")
                            acc
                            (cons (list (cons 'name name) (cons 'value (or (mi-ref (car vs) "value") "")))
                                  acc))))))))

      ; The range is an estimate at four bytes an instruction.
      (define (disassemble address count)
        (define (hex n) (string-append "0x" (number->string n 16)))
        (let ((results (query (string-append "-data-disassemble -s " (hex address)
                                             " -e " (hex (+ address (* 4 count))) " -- 0")
                              3000)))
          (and results
               (map (lambda (line)
                      (list (cons 'address (or (mi-ref line "address") 0))
                            (cons 'text (or (mi-ref line "inst") ""))))
                    (tuples (mi-ref results "asm_insns"))))))

      (define (console command)
        (and (request (string-append "-interpreter-exec console " (quoted command)) 3000) #t))

      (list (cons 'launch launch)
            (cons 'attach attach)
            (cons 'stop stop)
            (cons 'poll poll)
            (cons 'continue (resume "-exec-continue"))
            (cons 'pause pause)
            (cons 'step-over (resume "-exec-next"))
            (cons 'step-into (resume "-exec-step"))
            (cons 'step-out (resume "-exec-finish"))
            (cons 'sync-breakpoints sync-breakpoints)
            (cons 'threads threads)
            (cons 'stack stack)
            (cons 'locals locals)
            (cons 'expand expand)
            (cons 'eval evaluate)
            (cons 'eval-var evaluate-var)
            (cons 'memory memory)
            (cons 'registers registers)
            (cons 'disassemble disassemble)
            (cons 'console console)))

    (dbg/register-adapter! "gdb-mi" "GDB" open-gdb-mi-session)))
