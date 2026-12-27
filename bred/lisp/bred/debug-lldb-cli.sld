; The lldb-cli debug adapter: drives lldb's command line over the subprocess API and reads the text it prints.
;
; Importing this library registers the adapter. bred imports it the first time it is needed, so it is not part of
; init.scm. EXTENDING.md, "Debug adapters", describes the operations a session provides.
(define-library (bred debug-lldb-cli)
  (export lldb-answer
          lldb-parse-stop
          lldb-parse-threads
          lldb-parse-frames
          lldb-parse-variables
          lldb-parse-value
          lldb-parse-registers
          lldb-parse-memory
          lldb-parse-instructions
          open-lldb-cli-session)
  (import (scheme base)
          (bred debug-adapter)
          (bred debug-session)
          (summa regex))
  (begin
    ; ── Parsers ──

    ; lldb shows its next prompt only once it has something else to print, so each command is followed by a numbered
    ; comment. lldb repeats what it reads, prompt first, when it does not read from a terminal.
    (define (marker n) (string-append "# " (number->string n) "\n"))

    ; The text on one side of marker n, or #f if lldb has not come to it. A marker without a prompt went to the target.
    (define (split-at-marker n text part)
      (let ((m (regex-find (string-append "^(.*?)\\(bred-lldb\\) ?# " (number->string n) "\\r?\\n(.*)$") text 'dotall)))
        (and m (list-ref m part))))

    ; The answer to `command`, which was sent before marker n; #f if it is not complete.
    (define (lldb-answer command n text)
      (let ((text (split-at-marker n text 1)))
        (and text (without-echo command n text))))

    ; Without late answers to earlier commands, prompts and the command itself.
    (define (without-echo command n text)
      (let ((text (regex-replace-all "^(?:\\(bred-lldb\\) ?)+"
                                     (or (split-at-marker (- n 1) text 2) text) "" 'multiline)))
        (if (prefix? (string-append command "\n") text)
            (substring text (+ 1 (string-length command)) (string-length text))
            text)))

    ; What a command that lets the target run ended with: (exited . code), or (reason . thread-id) with a reason for
    ; dbg/notify-stopped! or #f for one bred has no name for. #f when the text reports neither.
    (define (lldb-parse-stop text)
      (let ((exit (regex-find "exited with status = (-?[0-9]+)" text))
            (stop (regex-find "stop reason = ([A-Za-z]+)" text))
            (thread (regex-find "\\* thread #([0-9]+)" text)))
        (cond (stop
               (cons (cond ((assoc (cadr stop) '(("breakpoint" . breakpoint) ("step" . step) ("signal" . signal)
                                                 ("EXC" . exception)))
                            => cdr)
                           (else #f))
                     (if thread (string->number (cadr thread)) 1)))
              (exit (cons 'exited (string->number (cadr exit))))
              (else #f))))

    (define (lldb-parse-threads text)
      (map (lambda (m)
             (let ((name (regex-find "name = '([^']*)'" (list-ref m 2))))
               (list (cons 'id (string->number (cadr m)))
                     (cons 'name (if name (cadr name) (string-append "thread-" (cadr m))))
                     (cons 'stopped #t))))
           (regex-find-all "thread #([0-9]+)(.*)$" text 'multiline)))

    (define (lldb-parse-frames text)
      (map (lambda (m)
             (let* ((rest (list-ref m 3))
                    (func (regex-find "`([^( +]*)" rest))
                    (place (regex-find " at ([^:]+):([0-9]+)(?::([0-9]+))?\\s*$" rest)))
               (list (cons 'id (string->number (cadr m)))
                     (cons 'address (or (list-ref m 2) 0))
                     (cons 'func (if func (cadr func) "??"))
                     (cons 'file (if place (cadr place) ""))
                     (cons 'line (if place (string->number (list-ref place 2)) 0))
                     (cons 'col (if (and place (list-ref place 3)) (string->number (list-ref place 3)) 0)))))
           (regex-find-all "frame #([0-9]+):\\s*(0x[0-9a-fA-F]+)?(.*)$" text 'multiline)))

    ; Each "(type) name = value" line. The members of a structure have no type unless lldb was asked for it, so they are
    ; left out. lldb marks what it did not print with {...}, which after a value says nothing.
    (define (lldb-parse-variables text)
      (map (lambda (m)
             (let ((name (list-ref m 2)))
               (list (cons 'name name) (cons 'expr name) (cons 'type (cadr m)) (cons 'value (list-ref m 3)))))
           (regex-find-all "^[ \\t]*\\((.+?)\\)[ \\t]+([^=\\n]+?)[ \\t]+=[ \\t]*(.*?)(?: \\{(?:\\.\\.\\.\\})?)?\\r?$"
                           text
                           'multiline)))

    ; The result of an expression as a variable without a name, with a structure on one line; #f if there is none.
    (define (lldb-parse-value text)
      (let ((m (regex-find "^\\s*\\((.+?)\\)[ \\t]+[^=\\n]+?[ \\t]+=[ \\t]*(.*?)\\s*$" text 'dotall)))
        (and m
             (list (cons 'type (cadr m))
                   (cons 'value (regex-replace-all "\\r?\\n\\s*" (list-ref m 2) " "))))))

    (define (lldb-parse-registers text)
      (map (lambda (m) (list (cons 'name (cadr m)) (cons 'value (list-ref m 2))))
           (regex-find-all "^[ \\t]*([^=\\n]*?[^=\\s])[ \\t]*=[ \\t]*(.*?)\\r?$" text 'multiline)))

    ; address and bytes, the latter in hexadecimal; #f if there are none.
    (define (lldb-parse-memory text)
      (let ((lines (regex-find-all "^\\s*(0x[0-9a-fA-F]+):((?: +(?:0x)?[0-9a-fA-F]{2}\\b)+)" text 'multiline)))
        (and (pair? lines)
             (list (cons 'address (cadr (car lines)))
                   (cons 'bytes
                         (apply string-append
                                (map (lambda (m) (regex-replace-all " +(?:0x)?" (list-ref m 2) "")) lines)))))))

    (define (lldb-parse-instructions text)
      (map (lambda (m) (list (cons 'address (cadr m)) (cons 'text (list-ref m 2))))
           (regex-find-all "^(?:->)?[ \\t]*(0x[0-9a-fA-F]+)[^:\\n]*:[ \\t]*(.*?)\\r?$" text 'multiline)))

    ; ── Session ──

    ; Like lldb's own format, but with the whole path of the source file.
    (define frame-format
      (string-append "frame #${frame.index}: ${frame.pc}{ ${module.file.basename}{`${function.name-with-args}"
                     "{${frame.no-debug}${function.pc-offset}}}}"
                     "{ at ${line.file.fullpath}:${line.number}{:${line.column}}}\\n"))

    ; Returns the operations of a new session, which owns at most one lldb process.
    (define (open-lldb-cli-session)
      (define lldb (make-debugger "lldb" dbg/notify-exited!))
      (define output "")             ; not yet read
      (define asked "")              ; the last command
      (define serial 0)              ; of the last marker
      (define ready? #t)             ; lldb reads commands
      (define running? #f)           ; the last command let the target run, and it has not stopped yet
      (define stale? #f)             ; breakpoints changed meanwhile
      (define target? #f)
      (define thread 0)              ; selected in lldb

      (define (receive! text) (set! output (string-append output text)))

      (define (send-marker!)
        (set! serial (+ serial 1))
        (debugger-send! lldb (marker serial)))

      ; For a moment after lldb reports a stop, it still hands the target everything that is sent. Waiting first makes
      ; it unlikely that the target sees a marker.
      (define (get-ready! tries)
        (or ready?
            (begin
              (debugger-await! lldb 5 (lambda () #f))
              (let loop ((tries tries))
                (and (> tries 0)
                     (send-marker!)
                     (if (debugger-await! lldb 250 (lambda () (split-at-marker serial output 1)))
                         (begin (set! ready? #t) #t)
                         (loop (- tries 1))))))))

      (define (send! command)
        (set! asked (regex-replace-all "[\\r\\n]+" command " "))
        (debugger-send! lldb (string-append asked "\n")))

      ; Sends a command and returns its answer. #f if that did not come in time or lldb is gone.
      (define (request command ms)
        (and (not running?)
             (get-ready! 12)
             (send! command)
             (send-marker!)
             (let ((answer (debugger-await! lldb ms (lambda () (lldb-answer asked serial output)))))
               (when answer (set! output ""))
               answer)))

      ; What came of a command that lets the target run, once it has stopped again or the command was refused.
      (define (next-stop!)
        (let ((text (without-echo asked (+ serial 1) output)))
          (and (or (prefix? "error:" text)
                   (and (regex-match? "Process [0-9]+ exited with.*\\n|^Target [0-9]+: .* stopped\\..*\\n" text
                                      'multiline)
                        ; At the entry point, the stop is reported before the launch is.
                        (or (not (prefix? "process launch" asked))
                            (regex-match? "^Process [0-9]+ launched.*\\n" text 'multiline))))
               (begin
                 (set! running? #f)
                 (set! ready? #f)
                 (set! output "")
                 text))))

      ; Like request, without a marker: while the target runs, lldb hands it everything that is sent.
      (define (run-target command ms)
        (and (not running?)
             (get-ready! 12)
             (send! command)
             (begin
               (set! running? #t)
               (debugger-await! lldb ms next-stop!))))

      (define (failed? answer) (or (not answer) (regex-match? "\\berror:" answer)))

      ; Reports how the target stopped. #f when the text does not say.
      (define (report-stop! text default)
        (let ((stop (lldb-parse-stop text)))
          (cond ((not stop) #f)
                ((eq? (car stop) 'exited) (dbg/notify-exited! (cdr stop)) #t)
                (else
                 (set! thread (cdr stop))
                 (dbg/notify-stopped! (or (car stop) default) thread)
                 #t))))

      ; What a command that lets the target run did. lldb is busy until the target stops: when that takes longer than a
      ; moment, poll waits for it instead.
      (define (after-run answer default)
        (cond ((not answer)
               (and (debugger-running? lldb) (begin (dbg/notify-running!) #t)))
              (else
               (dbg/console-append! answer)
               (report-stop! answer default))))

      (define (poll)
        (debugger-poll! lldb
          (lambda ()
            (let ((answer (and running? (next-stop!))))
              (and answer
                   (begin
                     (after-run answer 'pause)
                     (when stale? (sync-breakpoints))
                     #t))))))

      ; #f, or a string saying what went wrong.
      (define (start! config)
        (or (debugger-start! lldb
                             (list (or (field config 'exe) "lldb") "--no-use-colors" "--no-lldbinit"
                                   "-o" "settings set prompt (bred-lldb) ")
                             (field config 'cwd)
                             receive!)
            (if (request (string-append "settings set frame-format \"" frame-format "\"") 5000)
                #f
                (fail "lldb did not start"))))

      (define (fail message) (debugger-kill! lldb) message)

      (define (sync-breakpoints)
        (cond ((not target?) #f)
              (running? (set! stale? #t) #t)
              (else
               (set! stale? #f)
               (request "breakpoint delete -f" 2000)
               (for-each set-breakpoint! (dbg/adapter-breakpoints))
               #t)))

      (define (set-breakpoint! bp)
        (let* ((answer (or (request (string-append "breakpoint set --file " (quoted (field bp 'file))
                                                   " --line " (number->string (field bp 'line)))
                                    3000)
                           ""))
               (found (regex-find "Breakpoint ([0-9]+)" answer)))
          (when found
            (dbg/breakpoint-verified! (field bp 'id) (not (regex-match? "no locations" answer)))
            (unless (field bp 'enabled)
              (request (string-append "breakpoint disable " (cadr found)) 2000))
            (when (field bp 'condition)
              (request (string-append "breakpoint modify -c " (quoted (field bp 'condition)) " " (cadr found))
                       2000)))))

      (define (launch config)
        (or (start! config)
            (let ((answer (request (string-append "target create " (quoted (field config 'program))) 20000)))
              (and (failed? answer) (fail (or answer "lldb target create failed"))))
            (let ((args (field config 'args)))
              (set! target? #t)
              (sync-breakpoints)
              (let ((answer (run-target (string-append "process launch"
                                                       (if (field config 'stop-on-entry) " --stop-at-entry" "")
                                                       (if (string=? args "") "" (string-append " -- " args)))
                                        8000)))
                (or (after-run answer 'pause)
                    (fail (or answer "lldb ended during the launch")))))))

      (define (attach config)
        (or (start! (append '((cwd . #f)) config))
            (let ((answer (request (string-append "process attach --pid " (number->string (field config 'pid))) 5000)))
              (and (failed? answer) (fail (or answer "lldb failed to attach"))))
            (begin
              (set! target? #t)
              (dbg/notify-stopped! 'pause)
              #t)))

      (define (stop)
        (when running? (debugger-interrupt! lldb))
        (when (debugger-send! lldb "process kill\nquit\n")
          (debugger-await! lldb 500 (lambda () #f)))
        (debugger-kill! lldb)
        (set! target? #f)
        #t)

      (define (resume command)
        (lambda () (and (not running?) (after-run (run-target command 6000) 'step))))

      (define (pause) (debugger-interrupt! lldb))

      ; ── Inspection ── #f leaves what bred shows as it is.

      ; What `parse` finds in the answer to a command, or #f if that is nothing.
      (define (ask command parse)
        (let* ((answer (request command 3000))
               (found (if answer (parse answer) '())))
          (and (pair? found) found)))

      (define (threads) (ask "thread list" lldb-parse-threads))

      (define (stack id)
        (unless (or (= id 0) (= id thread))
          (request (string-append "thread select " (number->string id)) 2000)
          (set! thread id))
        (ask "bt" lldb-parse-frames))

      (define (locals frame)
        (request (string-append "frame select " (number->string frame)) 2000)
        (let ((answer (request "frame variable --depth 0" 3000)))
          (and answer (lldb-parse-variables answer))))

      ; The first line is the variable itself. `frame variable` understands fewer expressions but has no side effects.
      (define (expand var)
        (define options "--depth 1 --ptr-depth 1 --show-types --show-all-children ")
        (define (members command)
          (let ((found (ask (string-append command (field var 'expr)) lldb-parse-variables)))
            (and found (pair? (cdr found)) (cdr found))))
        (let ((found (or (members (string-append "frame variable " options))
                         (members (string-append "expression " options "-- ")))))
          (and found
               (let* ((total (length found))
                      (count (field var 'count))
                      (start (if (< (field var 'start) total)
                                 (field var 'start)
                                 (* count (quotient (- total 1) count))))
                      (end (min total (+ start count))))
                 (list (cons 'child-count total)
                       (cons 'start start)
                       (cons 'children
                             (map (lambda (child)
                                    (cons (cons 'expr (child-expr (field var 'expr) (field var 'kind)
                                                                  (field child 'name)))
                                          child))
                                  (vector->list (list->vector found) start end))))))))

      (define (evaluate frame expr)
        (let ((answer (request (string-append "expression -- " expr) 3000)))
          (cond ((not answer) "lldb evaluate timeout")
                ((lldb-parse-value answer))
                ((failed? answer) answer)
                (else (list (cons 'value answer))))))

      (define (memory address size)
        (ask (string-append "memory read --format hex --size 1 --count " (number->string size) " " (quoted address))
             (lambda (answer) (or (lldb-parse-memory answer) '()))))

      (define (registers) (ask "register read" lldb-parse-registers))

      (define (disassemble address count)
        (ask (string-append "disassemble --start-address 0x" (number->string address 16)
                            " --count " (number->string count))
             lldb-parse-instructions))

      (define (console command)
        (if (regex-match? (string-append "^\\s*(?:c|continue|n|next|ni|nexti|s|step|si|stepi|finish|"
                                         "process\\s+continue|thread\\s+(?:continue|until|step-\\S+))(?:\\s|$)")
                          command)
            ((resume command))
            (let ((answer (request command 3000)))
              (and answer (begin (dbg/console-append! answer) #t)))))

      (list (cons 'launch launch)
            (cons 'attach attach)
            (cons 'stop stop)
            (cons 'poll poll)
            (cons 'continue (resume "process continue"))
            (cons 'pause pause)
            (cons 'step-over (resume "thread step-over"))
            (cons 'step-into (resume "thread step-in"))
            (cons 'step-out (resume "thread step-out"))
            (cons 'sync-breakpoints sync-breakpoints)
            (cons 'threads threads)
            (cons 'stack stack)
            (cons 'locals locals)
            (cons 'expand expand)
            (cons 'eval evaluate)
            (cons 'memory memory)
            (cons 'registers registers)
            (cons 'disassemble disassemble)
            (cons 'console console)))

    (dbg/register-adapter! "lldb-cli" "LLDB" open-lldb-cli-session)))
