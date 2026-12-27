; The dap debug adapters: drive lldb-dap, or gdb -i dap, through the Debug Adapter Protocol over the subprocess API.
;
; Importing this library registers both, as "dap" and "gdb-dap". bred imports it the first time one is needed, so it is
; not part of init.scm. EXTENDING.md, "Debug adapters", describes the operations a session provides.
(define-library (bred debug-dap)
  (export dap-frame
          open-dap-session)
  (import (scheme base)
          (scheme char)
          (bred core)
          (bred debug-adapter)
          (bred debug-native)
          (only (summa base) base64-decode)
          (summa json)
          (summa regex))
  (begin
    ; ── Framing ──

    ; Finds the message at `start`: (body-start . end), where end can lie past what has arrived. body-start is #f when
    ; the header has no length and is to be skipped. #f when the header itself is incomplete.
    (define (dap-frame bv start)
      (define len (bytevector-length bv))
      (let loop ((line start) (i start) (size #f))
        (cond ((= i len) #f)
              ((not (= 10 (bytevector-u8-ref bv i))) (loop line (+ i 1) size))
              (else
               (let ((end (if (and (> i line) (= 13 (bytevector-u8-ref bv (- i 1)))) (- i 1) i)))
                 (if (= end line)
                     (cons (and size (+ i 1)) (+ i 1 (or size 0)))
                     (loop (+ i 1) (+ i 1) (or (content-length (bytes->text bv line end)) size))))))))

    (define (content-length line)
      (let ((m (regex-find "^content-length:[ \t]*([0-9]+)" (string-downcase line))))
        (and m (string->number (cadr m)))))

    ; ── Values ──

    ; The text under a key, or #f.
    (define (text object key)
      (let ((v (ref object key))) (and (string? v) v)))

    (define (int object key default) (->int (ref object key) default))

    ; The objects in the array under a key.
    (define (items object key)
      (let ((v (ref object key))) (if (list? v) v '())))

    (define (success? reply) (and reply (eq? #t (ref reply "success"))))

    (define (starts-with-any? s prefixes)
      (and (pair? prefixes) (or (prefix? (car prefixes) s) (starts-with-any? s (cdr prefixes)))))

    (define (filter keep? xs)
      (let loop ((xs xs) (acc '()))
        (cond ((null? xs) (reverse acc))
              ((keep? (car xs)) (loop (cdr xs) (cons (car xs) acc)))
              (else (loop (cdr xs) acc)))))

    ; At most `count` items from `start` on.
    (define (page xs start count)
      (cond ((or (null? xs) (= count 0)) '())
            ((> start 0) (page (cdr xs) (- start 1) count))
            (else (cons (car xs) (page (cdr xs) 0 (- count 1))))))

    ; Another spelling of a path to the same file, or #f. On macOS /tmp and /var are links into /private, and debug info
    ; can name either.
    (define (other-spelling path)
      (let* ((real (bred/file-truename path))
             (short (and (starts-with-any? path '("/private/tmp/" "/private/var/")) (substring path 8))))
        (cond ((not real) #f)
              ((not (string=? real path)) real)
              ((and short (equal? real (bred/file-truename short))) short)
              (else #f))))

    ; ── Session ──

    ; Returns the operations of a new session, which owns at most one adapter process.
    (define (open-dap-session gdb?)
      (define state 'launching)      ; then running, stopped, or exited
      (define adapter
        (make-debugger "dap adapter"
          (lambda (code) (unless (eq? state 'exited) (exited! code)))))
      (define buffer (bytevector))   ; what is being read, from `pos` on
      (define pos 0)
      (define arrived '())           ; what came after it, newest first
      (define arrived-size 0)
      (define needed 0)              ; bytes from `pos` on without which the next message is incomplete
      (define seq 0)
      (define launch-seq #f)
      (define launch-reply #f)       ; can come before or after the breakpoints are set
      (define initialized? #f)
      (define thread 0)              ; what bred shows
      (define frame 0)
      (define spellings '())         ; from a breakpoint's file to the path the adapter knows it by
      (define synced '())            ; paths with breakpoints set

      (define (receive! bytes)
        (set! arrived (cons bytes arrived))
        (set! arrived-size (+ arrived-size (bytevector-length bytes))))

      ; The next message, or #f if none is complete. Skips what cannot be parsed.
      (define (next-message!)
        (let* ((found (dap-frame buffer pos))
               (left (- (bytevector-length buffer) pos)))
          (cond ((and found (<= (cdr found) (bytevector-length buffer)))
                 (set! pos (cdr found))
                 (or (and (car found)
                          (guard (e (#t #f)) (string->json (bytes->text buffer (car found) (cdr found)))))
                     (next-message!)))
                (else
                 (set! needed (if found (- (cdr found) pos) 0))
                 (and (> arrived-size 0)
                      (>= (+ left arrived-size) needed)
                      (begin
                        (set! buffer (apply bytevector-append (bytevector-copy buffer pos) (reverse arrived)))
                        (set! pos 0)
                        (set! arrived '())
                        (set! arrived-size 0)
                        (next-message!)))))))

      ; Its sequence number, or #f if the adapter is gone.
      (define (send! command arguments)
        (set! seq (+ seq 1))
        (let ((body (json->string (append (list (cons "seq" seq) (cons "type" "request") (cons "command" command))
                                          (if (null? arguments) '() (list (cons "arguments" arguments)))))))
          (and (debugger-send! adapter
                 (string-append "Content-Length: " (number->string (bytevector-length (string->utf8 body)))
                                "\r\n\r\n" body))
               seq)))

      ; Handles messages up to the reply to the request `mine`, or all of them for #f. Returns the reply, or #f.
      (define (next-reply! mine)
        (let loop ()
          (let ((msg (next-message!)))
            (cond ((not msg) #f)
                  ((equal? (ref msg "type") "event") (handle-event (ref msg "event") (ref msg "body")) (loop))
                  (else
                   (let ((to (ref msg "request_seq")))
                     (when (and launch-seq (eqv? to launch-seq)) (set! launch-reply msg))
                     (if (and mine (eqv? to mine)) msg (loop))))))))

      ; The reply, successful or not. #f if none came in time or the adapter is gone.
      (define (request command arguments ms)
        (let ((mine (send! command arguments)))
          (and mine (debugger-await! adapter ms (lambda () (next-reply! mine))))))

      ; The body of a successful reply, else #f.
      (define (query command arguments ms)
        (let ((reply (request command arguments ms)))
          (and (success? reply) (or (ref reply "body") '()))))

      (define (exited! code)
        (set! state 'exited)
        (set! frame 0)
        (dbg/notify-exited! code))

      (define (running!)
        (set! state 'running)
        (dbg/notify-running!))

      (define (handle-event name body)
        (cond ((equal? name "initialized") (set! initialized? #t))
              ((equal? name "stopped")
               (let* ((reason (text body "reason"))
                      (why (if (member reason '("breakpoint" "step" "pause" "exception" "entry" "signal"))
                               (string->symbol reason)
                               'pause)))
                 (set! state 'stopped)
                 (set! thread (int body "threadId" thread))
                 (if (> thread 0) (dbg/notify-stopped! why thread) (dbg/notify-stopped! why))))
              ((equal? name "continued") (running!))
              ((equal? name "output")
               (let ((output (or (text body "output") "")))
                 (if (member (ref body "category") '("stdout" "stderr"))
                     (dbg/output-append! output)
                     (dbg/console-append! output))))
              ((equal? name "exited") (exited! (int body "exitCode" 0)))
              ((equal? name "terminated") (unless (eq? state 'exited) (exited! 0)))))

      (define (poll)
        (debugger-poll! adapter
          (lambda ()
            (let ((waiting? (> arrived-size 0)))
              (next-reply! #f)
              waiting?))))

      ; ── Breakpoints ──

      (define (path-of bp)
        (let ((known (assoc (field bp 'file) spellings)))
          (if known (cdr known) (field bp 'file))))

      ; Replaces the breakpoints in a file. #t if the adapter could place any of them.
      (define (set-breakpoints! path bps)
        (let* ((reply (request "setBreakpoints"
                               (list (cons "source" (list (cons "path" path)))
                                     (cons "breakpoints"
                                           (map (lambda (bp)
                                                  (cons (cons "line" (field bp 'line))
                                                        (if (field bp 'condition)
                                                            (list (cons "condition" (field bp 'condition)))
                                                            '())))
                                                bps)))
                               4000)))
          (let loop ((bps bps) (answers (items (ref reply "body") "breakpoints")) (any? #f))
            (if (or (null? bps) (null? answers))
                any?
                (let ((verified? (eq? #t (ref (car answers) "verified"))))
                  (dbg/breakpoint-verified! (field (car bps) 'id) verified?)
                  (loop (cdr bps) (cdr answers) (or any? verified?)))))))

      ; The adapter replaces the breakpoints of one file at a time, so a file that lost its last one is sent too.
      (define (sync-breakpoints)
        (define bps (filter (lambda (bp) (field bp 'enabled)) (dbg/adapter-breakpoints)))
        (define (at . paths) (filter (lambda (bp) (member (path-of bp) paths)) bps))
        ; Debuggers compare paths by their spelling: when none fits, try the file's other one.
        (define (sync! path)
          (let ((here (at path)))
            (unless (or (set-breakpoints! path here) (null? here))
              (let ((other (other-spelling path)))
                (cond ((not other) #f)
                      ((set-breakpoints! other (at path other))
                       (set-breakpoints! path '())
                       (set! spellings
                         (append (map (lambda (bp) (cons (field bp 'file) other)) here) spellings)))
                      (else (set-breakpoints! other (at other))))))))
        (define (unique paths)
          (let loop ((paths paths) (acc '()))
            (cond ((null? paths) (reverse acc))
                  ((member (car paths) acc) (loop (cdr paths) acc))
                  (else (loop (cdr paths) (cons (car paths) acc))))))
        (for-each sync! (unique (append synced (map path-of bps))))
        (set! synced (unique (map path-of bps)))
        #t)

      ; ── Launching ──

      (define (refused?) (and launch-reply (not (success? launch-reply))))

      (define (begin-session config command arguments)
        (define (fail reply default)
          (debugger-kill! adapter)
          (or (text reply "message") default))
        (define (await-launch! ms done?)
          (debugger-await! adapter ms (lambda () (next-reply! #f) (or (refused?) (done?)))))
        (define (initialize)
          (request "initialize"
                   (list (cons "clientID" "bred")
                         (cons "adapterID" (if gdb? "gdb" "lldb"))
                         (cons "linesStartAt1" #t)
                         (cons "columnsStartAt1" #t)
                         (cons "pathFormat" "path"))
                   5000))
        (or (debugger-start! adapter
                             (cons (or (field config 'exe) (if gdb? "gdb" "lldb-dap")) (if gdb? '("-i" "dap") '()))
                             (field config 'cwd)
                             receive!
                             #:binary #t
                             #:on-stderr (lambda (bv) (dbg/console-append! (bytes->text bv 0 (bytevector-length bv)))))
            (let ((reply (initialize)))
              (and (not (success? reply)) (fail reply "DAP initialize failed")))
            (begin
              (set! launch-seq (send! command arguments))
              ; lldb-dap announces it before it replies to the launch, after loading symbols.
              (await-launch! 5000 (lambda () initialized?))
              (cond ((refused?) (fail launch-reply "DAP launch failed"))
                    ((not initialized?) (fail #f "DAP adapter timed out waiting for initialized"))
                    (else (sync-breakpoints) #f)))
            (let ((reply (request "configurationDone" '() 4000)))
              (and reply (not (success? reply)) (fail reply "configurationDone failed")))
            (begin
              (await-launch! 2000 (lambda () (not (eq? state 'launching))))
              (and (refused?) (fail launch-reply "DAP launch failed")))
            (begin
              (when (eq? state 'launching) (running!))
              #t)))

      (define (launch config)
        (begin-session config "launch"
          (append (list (cons "program" (field config 'program))
                        (cons "stopOnEntry" (field config 'stop-on-entry)))
                  (if (field config 'cwd) (list (cons "cwd" (field config 'cwd))) '())
                  (let ((args (map car (regex-find-all "\\S+" (field config 'args)))))
                    (if (null? args) '() (list (cons "args" args)))))))

      (define (attach config)
        (begin-session config "attach" (list (cons "pid" (field config 'pid)))))

      (define (stop)
        (request "disconnect" '(("terminateDebuggee" . #t)) 500)
        (debugger-kill! adapter)
        #t)

      ; ── Running ──

      (define (thread-argument id) (list (cons "threadId" (if (> id 0) id 1))))

      (define (resume command)
        (lambda ()
          (set! state 'running)
          (let ((ok (success? (request command (thread-argument thread) 4000))))
            (when (and (not ok) (eq? state 'running)) (set! state 'stopped))
            ok)))

      (define (pause) (success? (request "pause" (thread-argument thread) 4000)))

      ; ── Inspection ── #f leaves what bred shows as it is.

      (define (threads)
        (let* ((found (items (ref (request "threads" '() 3000) "body") "threads"))
               (ids (map (lambda (t) (int t "id" 0)) found))
               ; The one bred shows is gone.
               (current (and (pair? ids) (not (memv thread ids)) (car ids))))
          (and (pair? found)
               (map (lambda (t id)
                      (list (cons 'id id)
                            (cons 'name (or (text t "name") "thread"))
                            (cons 'stopped (eq? state 'stopped))
                            (cons 'current (eqv? id current))))
                    found
                    ids))))

      (define (stack id)
        (set! thread id)
        (let ((reply (request "stackTrace"
                              (append (thread-argument id) (list (cons "startFrame" 0) (cons "levels" 64)))
                              3000)))
          (and reply
               (map (lambda (f)
                      (let* ((source (ref f "source"))
                             ; Generated by the adapter, such as disassembly, rather than a file.
                             (file? (= 0 (int source "sourceReference" 0))))
                        (list (cons 'id (int f "id" 0))
                              (cons 'func (or (text f "name") "??"))
                              (cons 'file (or (and file? (text source "path")) ""))
                              (cons 'line (if file? (int f "line" 0) 0))
                              (cons 'col (if file? (int f "column" 0) 0))
                              (cons 'address (or (text f "instructionPointerReference") 0)))))
                    (items (ref reply "body") "stackFrames")))))

      ; What describes a value: a variable without its name.
      (define (value-of object key)
        (list (cons 'value (or (text object key) ""))
              (cons 'type (or (text object "type") ""))
              (cons 'ref (int object "variablesReference" 0))
              (cons 'child-count (int object "indexedVariables" 0))))

      (define (named-variables reply)
        (filter (lambda (v) (text v "name")) (items (ref reply "body") "variables")))

      ; `expr-of` makes an expression from the name of a variable that comes without one.
      (define (variable v expr-of)
        (let ((name (text v "name")) (expr (or (text v "evaluateName") "")))
          (append (list (cons 'name name)
                        (cons 'expr (if (string=? expr "") (expr-of name) expr)))
                  (value-of v "value"))))

      (define (locals id)
        (set! frame id)
        (let ((reply (request "scopes" (list (cons "frameId" id)) 3000)))
          (and reply
               (let* ((scopes (items (ref reply "body") "scopes"))
                      (local (filter (lambda (s) (regex-match? "local|argument" (or (text s "name") "") 'icase)) scopes))
                      (scope (cond ((pair? local) (car local)) ((pair? scopes) (car scopes)) (else '())))
                      (from (int scope "variablesReference" 0))
                      (reply (and (> from 0) (request "variables" (list (cons "variablesReference" from)) 3000))))
                 (cond ((= from 0) '())
                       (reply (map (lambda (v) (variable v (lambda (name) name))) (named-variables reply)))
                       (else #f))))))

      (define (expand var)
        (let* ((from (field var 'ref))
               (known (field var 'child-count))
               (start (field var 'start))
               (count (field var 'count))
               (paged? (or (eq? (field var 'kind) 'array) (> known count) (> start 0)))
               (reply (and (> from 0)
                           (request "variables"
                                    (append (list (cons "variablesReference" from))
                                            (if paged? (list (cons "start" start) (cons "count" count)) '()))
                                    3000)))
               (found (named-variables reply))
               (n (length found))
               ; Some adapters ignore the range and send everything.
               (all? (and paged?
                          (or (> n count)
                              (and (> n start 0) (equal? (text (car found) "name") "[0]")))))
               (shown (if all? (page found (if (< start n) start 0) count) found)))
          (and reply
               (list (cons 'child-count (if all? (max n known) known))
                     (cons 'more (and paged? (>= (length shown) count)))
                     (cons 'children
                           (map (lambda (v)
                                  (variable v (lambda (name)
                                                (child-expr (field var 'expr) (field var 'kind) name))))
                                shown))))))

      (define (evaluate id expr)
        (let ((reply (request "evaluate"
                              (list (cons "expression" expr) (cons "frameId" id) (cons "context" "watch"))
                              3000)))
          (cond ((not reply) "DAP evaluate timeout")
                ((success? reply) (value-of (ref reply "body") "result"))
                (else (or (text reply "message") "evaluate failed")))))

      (define (console command)
        (let* ((result (evaluate frame command))
               (ok (pair? result))
               (line (if ok (field result 'value) result)))
          (unless (string=? line "") (dbg/console-append! (string-append line "\n")))
          ok))

      (define (memory address size)
        (let* ((body (query "readMemory" (list (cons "memoryReference" address) (cons "count" size)) 3000))
               (data (text body "data")))
          (and data
               (list (cons 'address (or (text body "address") 0))
                     (cons 'bytes (base64-decode data))))))

      (define (disassemble address count)
        (let ((body (query "disassemble"
                           (list (cons "memoryReference" (string-append "0x" (number->string address 16)))
                                 (cons "instructionCount" count))
                           3000)))
          (and body
               (map (lambda (line)
                      (list (cons 'address (or (text line "address") 0))
                            (cons 'text (or (text line "instruction") ""))))
                    (items body "instructions")))))

      ; No registers: the protocol has them only as a scope.
      (list (cons 'launch launch)
            (cons 'attach attach)
            (cons 'stop stop)
            (cons 'poll poll)
            (cons 'continue (resume "continue"))
            (cons 'pause pause)
            (cons 'step-over (resume "next"))
            (cons 'step-into (resume "stepIn"))
            (cons 'step-out (resume "stepOut"))
            (cons 'sync-breakpoints sync-breakpoints)
            (cons 'threads threads)
            (cons 'stack stack)
            (cons 'locals locals)
            (cons 'expand expand)
            (cons 'eval evaluate)
            (cons 'memory memory)
            (cons 'disassemble disassemble)
            (cons 'console console)))

    (dbg/register-adapter! "dap" "LLDB" (lambda () (open-dap-session #f)))
    (dbg/register-adapter! "gdb-dap" "GDB-DAP" (lambda () (open-dap-session #t)))))
