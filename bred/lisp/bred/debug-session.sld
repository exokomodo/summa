; The debugger session: what is being debugged, by which backend, and what it is stopped at. Everything on screen is
; in debug-ui.sld, and every backend is an adapter as EXTENDING.md, "Debug adapters", describes, also the mock one and
; the one for Scheme programs.
(define-library (bred debug-session)
  (export dbg/state dbg/launch! dbg/last-error dbg/stop! dbg/continue! dbg/pause! dbg/step-over! dbg/step-into!
          dbg/step-out! dbg/select-frame! dbg/select-thread! dbg/locals dbg/describe-locals dbg/var dbg/eval
          dbg/eval-scheme dbg/mem dbg/reg dbg/stack dbg/threads dbg/breakpoints dbg/toggle-breakpoint! dbg/add-watch!
          dbg/add-scheme-watch! dbg/remove-watch! dbg/register-printer! dbg/add-hook! dbg/add-source-map!
          dbg/clear-source-maps! dbg/define-target! dbg/load-daybreak-map! dbg/define-daybreak-target!
          dbg/daybreak-active? dbg/daybreak-step-filter! dbg/daybreak-enum-name dbg/daybreak-launch! dbg/pair-array!
          dbg/pair-array-fields! dbg/unpair-array! dbg/clear-array-pairs! dbg/set-page-size! dbg/register-adapter!
          dbg/notify-stopped! dbg/notify-running! dbg/notify-exited! dbg/console-append! dbg/output-append!
          dbg/adapter-breakpoints dbg/breakpoint-verified!
          ; The rest is for debug-ui.sld and the two backends that ship with a session of their own.
          register-built-in! connect-ui! changed!
          canonical-backend find-backend active? stopped? stop-reason launch-config launch-config! attach! launch-line! restart! poll!
          target-names set-stop-note! notify-error! set-globals!
          frame-index frame-func frame-raw-file frame-file frame-line frame-col frame-end-line frame-end-col frame-tail
          frame-address
          stop-frame stop-frame-id
          breakpoint-at breakpoint-id breakpoint-file breakpoint-line breakpoint-condition breakpoint-scheme?
          breakpoint-enabled? breakpoint-verified? add-breakpoint! remove-breakpoint! enable-breakpoint!
          set-breakpoint-condition! shift-breakpoints!
          watch? watch-id watch-scheme? watch-error watch-expr watch-var watch-value watch-type watch-changed? add-watch!
          find-var toggle-var! page-var! turn-page! cycle-var-format! var-text
          pair-var! cancel-pairing! pair-expr! pair-fields! unpair! unpair-last!
          eval-native eval-scheme-text
          register-name register-value register-changed?
          read-memory! show-tab! send-console!
          session-settings restore-settings!
          ; An importer would not see these change, so what is exported are procedures that return them.
          (rename get-stop-note stop-note) (rename get-backend-label backend-label)
          (rename get-threads thread-list) (rename get-active-thread active-thread)
          (rename get-frames frame-list) (rename get-active-frame active-frame)
          (rename get-breakpoints breakpoint-list) (rename get-locals local-list) (rename get-watches watch-list)
          (rename get-page-size page-size) (rename get-pairing pairing) (rename get-registers register-list)
          (rename get-memory-expr memory-expr) (rename get-memory-address memory-address)
          (rename get-memory-bytes memory-bytes) (rename get-disassembly disassembly))
  (import (scheme base)
          (scheme char)
          (scheme read)
          (scheme eval)
          (scheme hash-table)
          (only (summa path) path-basename)
          (summa regex)
          (bred core)
          (bred text)
          (bred debug-adapter)
          (bred debug-native)
          (bred debug-value))
  (begin
    (define (empty? text) (string=? text ""))
    (define (count-text n thing) (string-append thing (number->string n)))

    (define (condition->text e)
      (if (error-object? e)
          (let ((message (error-object-message e)) (irritants (error-object-irritants e)))
            (string-join (cons (if (string? message) message (datum->text message)) (map datum->text irritants)) " "))
          (datum->text e)))

    (define (text-argument who what x)
      (let ((text (if (symbol? x) (symbol->string x) x)))
        (if (and (string? text) (not (empty? text))) text (error (string-append who " expects " what)))))

    ; Leaves out the optional arguments that are not text.
    (define (optional args i)
      (cond ((null? args) "")
            ((> i 0) (optional (cdr args) (- i 1)))
            ((symbol? (car args)) (symbol->string (car args)))
            ((string? (car args)) (car args))
            (else "")))

    ; ── State ──

    (define state 'idle)       ; idle, launching, running, stopped, exited, or error
    (define reason #f)         ; of the last stop: breakpoint, step, pause, signal, exception, or entry
    (define last-error "")
    (define stop-note "")      ; what a backend adds about the last stop
    (define stop-count 0)      ; tells one stop from the next
    (define refreshed 0)       ; the stop whose threads, frames and variables were read
    (define pending? #f)       ; a stop that poll! has yet to handle
    (define jump? #f)          ; and to show in the source

    (define session #f)        ; what open-session returned
    (define backend "auto")
    (define backend-label "AUTO")
    (define session-exe #f)
    (define config '())        ; of the last launch

    (define thread-list '())   ; alists, as the adapter gave them
    (define active-thread 0)
    (define frame-list '())
    (define active-frame 0)
    (define local-list '())
    (define register-list '())
    (define disassembly '())   ; (address . text)
    (define memory-expr "")
    (define memory-address 0)
    (define memory-bytes #f)

    (define (dbg/state) (symbol->string state))
    (define (dbg/last-error) last-error)
    (define (stop-reason) reason)
    (define (stopped?) (eq? state 'stopped))
    (define (active?) (and (memq state '(launching running stopped)) #t))
    (define (launch-config) config)

    ; ── The UI ──

    ; Nothing happens on screen until the UI connects these.
    (define refresh-ui (lambda () #f))        ; after anything it shows may have changed
    (define open-ui (lambda () #f))           ; before a launch
    (define show-location! debug/source-jump!) ; with file, line, and column
    (define append-console! (lambda (text) #f))
    (define append-output! (lambda (text) #f))

    (define (connect-ui! refresh open show console output)
      (set! refresh-ui refresh)
      (set! open-ui open)
      (set! show-location! show)
      (set! append-console! console)
      (set! append-output! output))

    (define (changed!) (refresh-ui) #t)

    (define (set-state! new why)
      (set! state new)
      (set! reason why)
      (set! stop-note "")
      (when (active?) (start-polling!)))

    (define (clear-stop!)
      (set! thread-list '())
      (set! frame-list '())
      (set! local-list '())
      (set! disassembly '())
      (set! active-thread 0)
      (set! active-frame 0))

    (define (reset-session!)
      (clear-stop!)
      (set! last-error "")
      (set! pending? #f)
      (set! jump? #f)
      (for-each (lambda (b)
                  (set-breakpoint-verified! b #f)
                  (set-breakpoint-remote! b (remote-path (breakpoint-file b))))
                breakpoint-list))

    ; ── Adapters ──

    (define adapters '()) ; (name label . open-session)

    (define shipped
      '(("gdb-mi" bred debug-gdb-mi) ("dap" bred debug-dap) ("gdb-dap" bred debug-dap) ("lldb-cli" bred debug-lldb-cli)
        ("daybreak" bred debug-daybreak) ("mock" bred debug-mock) ("scheme" bred debug-scheme)))

    ; The name of a backend whatever it was called, or the name itself.
    (define (canonical-backend name)
      (let ((known (assoc (string-downcase name)
                          '(("" . "auto") ("auto" . "auto") ("daybreak" . "auto") ("gdb-mi" . "gdb-mi") ("gdb" . "gdb-mi")
                            ("dap" . "dap") ("lldb-dap" . "dap") ("gdb-dap" . "dap") ("lldb-cli" . "lldb-cli")
                            ("lldb" . "lldb-cli") ("scheme" . "scheme") ("scm" . "scheme") ("mock" . "mock")))))
        (if known (cdr known) name)))

    (define (register-built-in! name label open)
      (set! adapters (cons (cons name (cons label open)) (filter (lambda (a) (not (string=? (car a) name))) adapters)))
      #t)

    (define (dbg/register-adapter! . args)
      (unless (and (= (length args) 3) (string? (car args)) (not (empty? (car args))) (string? (cadr args))
                   (procedure? (cadr (cdr args))))
        (error "dbg/register-adapter! expects (name label open-session), the last a procedure"))
      (let ((name (car args)))
        (when (if (assoc name shipped)
                  (member name '("mock" "scheme"))
                  (or (string=? (canonical-backend name) "auto") (not (string=? (canonical-backend name) name))
                      (member (canonical-backend name) '("mock" "scheme"))))
          (error (string-append "dbg/register-adapter!: \"" name "\" already names a backend built into bred")))
        (register-built-in! name (cadr args) (cadr (cdr args)))))

    ; Loads the library of an adapter that ships with bred the first time it is needed.
    (define (available? name)
      (or (assoc name adapters)
          (let ((library (assoc name shipped)))
            (and library
                 (begin
                   (guard (e (#t (set! last-error (string-append "cannot load the " name " debugger: "
                                                                 (condition->text e)))))
                     (environment (cdr library)))
                   (assoc name adapters))))))

    ; A new session, or #f with last-error set.
    (define (open-adapter name)
      (let ((adapter (available? name)))
        (cond (adapter
               (guard (e (#t (set! last-error (condition->text e)) #f))
                 ((cddr adapter))))
              (else
               (when (empty? last-error) (set! last-error (string-append "no debug adapter named " name)))
               #f))))

    ; What an operation returns when it is missing, raised, or closed the session it was called on.
    (define-record-type <failure> (failure text) failure? (text failure-text))

    (define (call s name . args)
      (let ((proc (field s name)))
        (if (not proc)
            (failure "")
            (guard (e (#t (let ((why (condition->text e)))
                            (bred/message! (string-append "Debug adapter " (symbol->string name) ": " why))
                            (failure why))))
              (let ((result (apply proc args)))
                (if (or (eq? s session) (eq? s daybreak)) result (failure "")))))))

    ; Whether it did what it was told.
    (define (tell name . args)
      (let ((result (if session (apply call session name args) (failure ""))))
        (cond ((not (failure? result)) (and result #t))
              (else (unless (empty? (failure-text result)) (set! last-error (failure-text result)))
                    #f))))

    ; For inspection: also fails when the target resumed, exited, or stopped again meanwhile.
    (define (ask-session s name . args)
      (let* ((stop stop-count) (before state) (result (if s (apply call s name args) (failure ""))))
        (if (and (= stop stop-count) (eq? before state)) result (failure ""))))

    (define (ask name . args) (apply ask-session session name args))

    (define (dbg/notify-stopped! . args)
      (let* ((why (and (pair? args) (car args))) (why (if (string? why) (string->symbol why) why)))
        (unless (memq why '(breakpoint step pause signal exception entry))
          (error (string-append "dbg/notify-stopped! expects 'breakpoint, 'step, 'pause, 'signal, 'exception, or 'entry, "
                                "then an optional thread id")))
        (and session
             (begin
               (when (and (pair? (cdr args)) (exact-integer? (cadr args))) (set! active-thread (cadr args)))
               (set! stop-count (+ stop-count 1))
               (set! pending? #t)
               (set! jump? #t)
               (set-state! 'stopped why)
               #t))))

    (define (dbg/notify-running! . args)
      (and session (begin (set-state! 'running #f) #t)))

    (define (dbg/notify-exited! . args)
      (unless (and (pair? args) (exact-integer? (car args))) (error "dbg/notify-exited! expects an exit code"))
      (and session
           (begin
             (clear-stop!)
             (set-state! 'exited (count-text (car args) ""))
             #t)))

    (define (set-stop-note! text) (set! stop-note text))

    (define (notify-error! why)
      (set! last-error why)
      (set-state! 'error #f)
      #t)

    ; ── Choosing a backend ──

    (define (macos?) (bred/file-attributes "/usr/bin/xcrun"))

    ; What a program prints when it succeeds, or #f.
    (define (output-of . argv)
      (guard (e (#t #f))
        (let* ((result (bred/process-run argv)) (text (string-trim (field result 'stdout))))
          (and (= (field result 'exit) 0) (not (empty? text)) text))))

    (define (find-lldb-dap)
      (or (in-path "lldb-dap") (in-path "lldb-vscode")
          (and (macos?) (let ((path (output-of "xcrun" "-f" "lldb-dap"))) (and path (program? path) path)))))

    (define (find-lldb) (or (in-path "lldb") (and (program? "/usr/bin/lldb") "/usr/bin/lldb")))
    (define (find-gdb) (in-path "gdb"))

    ; gdb speaks the debug adapter protocol from version 14 on.
    (define (find-gdb-dap)
      (let* ((gdb (find-gdb))
             (version (and gdb (output-of gdb "--version")))
             (major (and version (regex-find "[0-9]+" version))))
        (and major (>= (string->number (car major)) 14) gdb)))

    ; (backend . executable) of what is installed, or #f. name is auto or one of those that ship with bred.
    (define (find-backend name)
      (define (found name find) (let ((exe (find))) (and exe (cons name exe))))
      (define (first . searches) (let loop ((s searches)) (and (pair? s) (or (found (caar s) (cdar s)) (loop (cdr s))))))
      (let ((dap (cons "dap" find-lldb-dap)) (cli (cons "lldb-cli" find-lldb)) (mi (cons "gdb-mi" find-gdb)))
        (cond ((string=? name "dap") (first dap (cons "dap" find-gdb-dap)))
              ((string=? name "gdb-mi") (first mi))
              ((string=? name "lldb-cli") (first cli))
              ((macos?) (first dap cli mi))
              (else (first mi dap cli)))))

    (define (backend-for-exe exe)
      (cond ((or (contains? exe "dap") (contains? exe "vscode")) "dap")
            ((contains? exe "lldb") "lldb-cli")
            (else "gdb-mi")))

    ; (backend . executable or #f) for a launch, or #f.
    (define (choose-backend config)
      (let* ((wanted (field config 'backend))
             (exe (field config 'exe))
             (program (field config 'program))
             (own? (member wanted '("mock" "scheme")))
             (name (cond ((or own? (member wanted '("auto" "gdb-mi" "dap" "lldb-cli")) (available? wanted)) wanted)
                         (else
                          (bred/message! (string-append "No debug adapter named " wanted " is registered; using auto"))
                          "auto"))))
        (cond ((and (string=? name "auto") (string? program)
                    (or (string-suffix? ".scm" (string-downcase program)) (string-suffix? ".sld" (string-downcase program))))
               '("scheme" . #f))
              ((and exe (string=? name "auto")) (cons (backend-for-exe exe) exe))
              ((or exe own? (not (assoc name shipped))) (if (string=? name "auto") (find-backend name) (cons name exe)))
              (else (find-backend name)))))

    (define (close-session!)
      (when session
        (tell 'stop)
        (set! session #f)))

    ; Opens a session of the backend for the launch, or returns #f with last-error set.
    (define (open-session! config)
      (close-session!)
      (let ((choice (choose-backend config)))
        (cond (choice
               (let* ((exe (cdr choice))
                      (name (if (and exe (string=? (car choice) "dap") (contains? exe "gdb") (not (contains? exe "lldb")))
                                "gdb-dap"
                                (car choice)))
                      (opened (open-adapter name)))
                 (when opened
                   (set! last-error "")
                   (set! session opened)
                   (set! session-exe exe)
                   (set! backend (car choice))
                   (set! backend-label (cadr (assoc name adapters))))
                 (and opened #t)))
              (else (set! last-error "No compatible debugger backend available") #f))))

    ; ── Launching ──

    ; Keys: program, args, backend, cwd, exe, pid, stop-on-entry, map, include-dir, and source, the text of a Scheme
    ; program that is in no file.
    (define (make-config program args backend cwd)
      (list (cons 'program program) (cons 'args args) (cons 'backend (canonical-backend backend)) (cons 'cwd cwd)))

    (define (with key value config) (cons (cons key value) config))

    ; Reads what launch or attach returned.
    (define (started? result)
      (let ((why (cond ((failure? result) (failure-text result)) ((string? result) result) (else #f))))
        (when (and why (not (empty? why))) (set! last-error why))
        (and (not why) result #t)))

    (define (start-target! op config)
      (let ((cwd (field config 'cwd)))
        (started?
          (call session op
                (append
                  (list (cons 'program (or (field config 'program) ""))
                        (cons 'args (or (field config 'args) ""))
                        ; A directory that cannot be entered means the inherited one.
                        (cons 'cwd (and cwd (not (empty? cwd)) (bred/directory-files cwd) cwd))
                        (cons 'exe session-exe)
                        (cons 'pid (or (field config 'pid) 0))
                        (cons 'stop-on-entry (field config 'stop-on-entry)))
                  (if (field config 'source) (list (cons 'source (field config 'source))) '()))))))

    (define (fail-launch! what)
      (when (empty? last-error) (set! last-error "launch failed"))
      (daybreak-tell 'stop)
      (set-state! 'error #f)
      (changed!)
      (bred/message! (string-append what last-error))
      #f)

    ; Shows a stop that came with the answer to a request, instead of waiting for poll!.
    (define (show-stop!)
      (when (stopped?)
        (refresh-stop!)
        (jump-to-stop!)))

    (define (jump-to-stop!)
      (when (and jump? (stopped?))
        (set! jump? #f)
        (jump-to-frame! (stop-frame))))

    (define (launch-config! new)
      (open-ui)
      (set! config new)
      (reset-session!)
      (let ((run (prepare-daybreak new)))
        (cond ((not run) (fail-launch! "Debugger launch failed: "))
              ((not (open-session! run)) (fail-launch! "Debugger error: "))
              (else
               (set-state! 'launching #f)
               (cond ((start-target! 'launch run)
                      (when (eq? state 'launching) (set-state! 'running #f))
                      (show-stop!)
                      (changed!))
                     (else (fail-launch! "Debugger launch failed: ")))))))

    (define (attach! pid backend)
      (open-ui)
      (set! config (with 'pid pid (make-config "" "" backend "")))
      (reset-session!)
      (cond ((not (open-session! config)) (fail-launch! "Debugger error: "))
            (else
             (set-state! 'launching #f)
             (cond ((start-target! 'attach config) (show-stop!) (changed!))
                   (else (fail-launch! "Debugger attach failed: "))))))

    (define (dbg/launch! . args)
      (let ((program (text-argument "dbg/launch!" "program path" (and (pair? args) (car args)))))
        (launch-config!
          (with 'stop-on-entry (and (> (length args) 4) (eq? (list-ref args 4) #t))
                (make-config program (optional args 1) (optional args 2) (optional args 3))))))

    ; A saved target by name, else a program with its arguments.
    (define (launch-line! line)
      (let ((target (assoc line targets)) (words (regex-find "^([^ ]+) *(.*)$" line)))
        (cond (target (launch-config! (cdr target)))
              (words (dbg/launch! (cadr words) (cadr (cdr words))))
              (else #f))))

    (define targets '()) ; (name . config)
    (define (target-names) (map car targets))

    (define (save-target! name config)
      (set! targets (cons (cons name config) (filter (lambda (t) (not (string=? (car t) name))) targets)))
      #t)

    (define (dbg/define-target! . args)
      (unless (> (length args) 1)
        (error "dbg/define-target! expects (name program [args [backend [cwd]]])"))
      (let ((what "(name program [args [backend [cwd]]])"))
        (save-target! (text-argument "dbg/define-target!" what (car args))
                      (make-config (text-argument "dbg/define-target!" what (cadr args))
                                   (optional args 2) (optional args 3) (optional args 4)))))

    (define (dbg/stop!)
      (when session (tell 'stop))
      (daybreak-tell 'stop)
      (reset-session!)
      (set-state! 'idle #f)
      (stop-polling!)
      (changed!)
      (bred/message! "Debugger stopped")
      #t)

    (define (restart!)
      (cond ((and session (field session 'restart))
             (and (tell 'restart)
                  (begin
                    (show-stop!)
                    (start-polling!)
                    (changed!))))
            ((empty? (or (field config 'program) "")) #f)
            (else
             (let ((again config))
               (dbg/stop!)
               (launch-config! again)))))

    ; ── Running and stepping ──

    ; The adapter may already have reported the next stop, which must not be overwritten.
    (define (resume! op)
      (let ((stop stop-count))
        (and (tell op)
             (begin
               (when (and (stopped?) (= stop stop-count)) (set-state! 'running #f))
               #t))))

    (define (move! op step?)
      (and session (stopped?)
           (begin
             (daybreak-tell 'step step?)
             (let ((ok (resume! op)))
               (when (stopped?)
                 (refresh-stop!)
                 (when step? (step-on!)))
               (changed!)
               ok))))

    (define (dbg/continue!) (move! 'continue #f))
    (define (dbg/step-over!) (move! 'step-over #t))
    (define (dbg/step-into!) (move! 'step-into #t))
    (define (dbg/step-out!) (move! 'step-out #t))

    (define (dbg/pause!)
      (and session (eq? state 'running)
           (let ((ok (tell 'pause)))
             (when (stopped?) (refresh-stop!))
             (changed!)
             ok)))

    ; ── Polling ──

    (define timer #f)
    (define poll-seconds 0.01)

    (define (start-polling!)
      (unless timer
        (set! timer (bred/run-at-time 0 poll-seconds poll!))
        (bred/add-hook! "exit-hook" close-debugger!)))

    (define (stop-polling!)
      (when timer
        (bred/cancel-timer! timer)
        (set! timer #f)))

    ; Leaves neither a debugger nor a build directory behind.
    (define (close-debugger!)
      (close-session!)
      (when daybreak (daybreak-tell 'stop) (set! daybreak #f)))

    ; Lets the adapter handle what arrived. One that raises is not asked again.
    (define (poll-session!)
      (and session (field session 'poll)
           (let ((result (call session 'poll)))
             (cond ((not (failure? result)) result)
                   ((empty? (failure-text result)) #f)
                   (else
                    (set! last-error (failure-text result))
                    (when session
                      (set! session (map (lambda (op) (if (eq? (car op) 'poll) (cons 'poll (lambda () #f)) op)) session)))
                    (set-state! 'error #f)
                    #t)))))

    ; Whether anything happened.
    (define (poll!)
      (let ((happened? (poll-session!)))
        (cond ((and pending? (stopped?))
               (set! pending? #f)
               (refresh-stop!)
               (cond ((step-on!) #f)
                     ((condition-fails?) (dbg/continue!))
                     (else
                      (run-stop-hooks!)
                      (jump-to-stop!)))
               (changed!))
              (happened? (changed!))
              (else #f))))

    ; Scheme conditions are ours to check, except when the backend itself runs Scheme.
    (define (condition-fails?)
      (and (eq? reason 'breakpoint) (pair? frame-list) (not (string=? backend "scheme"))
           (let* ((top (car frame-list)) (b (breakpoint-at (frame-file top) (frame-line top))))
             (and b (breakpoint-scheme? b) (not (empty? (breakpoint-condition b)))
                  (guard (e (#t #f)) (not (eval-scheme (breakpoint-condition b))))))))

    ; ── Daybreak ──

    ; Source-level debugging of Daybreak programs on top of whichever backend runs them, by (bred debug-daybreak). It
    ; is registered like an adapter, but has operations of its own, and stays open from the first launch or procedure
    ; that needs it.
    (define daybreak #f)

    (define (open-daybreak!)
      (unless daybreak (set! daybreak (open-adapter "daybreak")))
      (and daybreak #t))

    ; What it answers, or #f.
    (define (ask-daybreak name . args)
      (let ((result (if daybreak (apply ask-session daybreak name args) #f)))
        (if (failure? result) #f result)))

    (define (daybreak-tell name . args) (when daybreak (apply call daybreak name args)))

    (define (day-file? path) (string-suffix? ".day" path))

    ; Before a launch: builds a .day file, or loads the map of a program that has one. The configuration to run, or #f
    ; with last-error set.
    (define (prepare-daybreak config)
      (let ((program (or (field config 'program) "")) (map-file (field config 'map)))
        (if (not (or daybreak map-file (day-file? program)
                     (bred/file-attributes (string-append program ".daymap.json"))))
            config
            (and (open-daybreak!)
                 (let ((result (call daybreak 'launch
                                     (list (cons 'program program)
                                           (cons 'map map-file)
                                           (cons 'include-dir (field config 'include-dir))
                                           (cons 'build? (not (string=? (field config 'backend) "mock")))))))
                   (and (started? result)
                        (begin
                          (for-each update-remote-path! breakpoint-list)
                          (let ((built (and (pair? result) (field result 'program))))
                            (if built (with 'program built config) config)))))))))

    (define (update-remote-path! b)
      (when (day-file? (breakpoint-file b))
        (let ((path (ask-daybreak 'source-path (breakpoint-file b))))
          (when (string? path) (set-breakpoint-remote! b path)))))

    ; Shows a value as Daybreak would write it, unless the user chose a format.
    (define (format-daybreak! v)
      (when (and daybreak (eq? (var-format v) 'auto))
        (let ((shown (ask-daybreak 'format (list (cons 'type (var-type v)) (cons 'value (var-raw v))
                                                 (cons 'expr (var-expr v))))))
          (when (pair? shown)
            (set-var-display! v (field shown 'display))
            (when (field shown 'kind) (set-var-kind! v (field shown 'kind)))))))

    (define (show-var! v)
      (format-var! v)
      (format-daybreak! v))

    ; Drops the compiler's temporaries and formats the rest.
    (define (adjust-locals!)
      (when (and daybreak (pair? local-list))
        (let ((hidden (or (ask-daybreak 'hidden (map var-name local-list)) '())))
          (set! local-list (filter (lambda (v) (not (member (var-name v) hidden))) local-list))
          (for-each format-daybreak! local-list))))

    ; After a stop: steps on while a step has left Daybreak code. #t when the target runs again.
    (define (step-on!)
      (and daybreak (stopped?)
           (let ((next (ask-daybreak 'next-step (eq? reason 'step))))
             (cond ((not (memq next '(step-out step-over continue))) #f)
                   ((not (resume! next)) (daybreak-tell 'step #f) #f)
                   ((stopped?) (refresh-stop!) (step-on!))
                   (else (set! jump? #f) (set! pending? #f) #t)))))

    (define (dbg/load-daybreak-map! path)
      (let ((path (text-argument "dbg/load-daybreak-map!" "path string" path)))
        (and (open-daybreak!) (ask-daybreak 'load-map path)
             (begin (for-each update-remote-path! breakpoint-list) (changed!)))))

    (define (dbg/daybreak-active?) (and (ask-daybreak 'active?) #t))

    (define (dbg/daybreak-step-filter! on?)
      (unless (boolean? on?) (error "dbg/daybreak-step-filter! expects boolean"))
      (and (open-daybreak!) (begin (daybreak-tell 'step-filter on?) #t)))

    (define (dbg/daybreak-enum-name . args)
      (unless (= (length args) 2) (error "dbg/daybreak-enum-name expects (enum-name value)"))
      (ask-daybreak 'enum-name (car args) (cadr args)))

    ; args are [include-dir [map-path [backend]]].
    (define (daybreak-config program args)
      (define (given i) (let ((text (optional args i))) (and (not (empty? text)) text)))
      (with 'include-dir (given 0) (with 'map (given 1) (make-config program "" (optional args 2) ""))))

    (define (dbg/daybreak-launch! . args)
      (let ((program (text-argument "dbg/daybreak-launch!" "program path" (and (pair? args) (car args)))))
        (launch-config! (daybreak-config program (cdr args)))))

    (define (dbg/define-daybreak-target! . args)
      (let ((what "(name program [include-dir [map-path [backend]]])"))
        (unless (> (length args) 1) (error (string-append "dbg/define-daybreak-target! expects " what)))
        (save-target! (text-argument "dbg/define-daybreak-target!" what (car args))
                      (daybreak-config (text-argument "dbg/define-daybreak-target!" what (cadr args)) (cddr args)))))

    ; ── Threads and frames ──

    (define-record-type <frame>
      (make-frame index id func raw-file file line col end-line end-col address tail)
      frame?
      (index frame-index)
      (id frame-id)
      (func frame-func)
      (raw-file frame-raw-file) ; as the debug info names it
      (file frame-file)         ; here, if it is
      (line frame-line)
      (col frame-col)           ; 0 when unknown, as are the end and the address
      (end-line frame-end-line)
      (end-col frame-end-col)
      (address frame-address)
      (tail frame-tail))        ; how many tail calls it stands for, in Scheme programs

    (define (number-in alist key) (->address (field alist key)))
    (define (text-in alist key default) (let ((v (field alist key))) (if (string? v) v default)))

    (define (stop-frame) (and (< active-frame (length frame-list)) (list-ref frame-list active-frame)))
    (define (stop-frame-id) (let ((f (stop-frame))) (if f (frame-id f) 0)))
    (define (function-name) (let ((f (stop-frame))) (if (and f (not (empty? (frame-func f)))) (frame-func f) "<top>")))

    (define (read-frames alists)
      (define mapped '()) ; most frames share a file, and finding it looks at the disk
      (define (local-file raw)
        (cond ((assoc raw mapped) => cdr)
              (else (let ((file (if (empty? raw) "" (debug/source-local raw))))
                      (set! mapped (cons (cons raw file) mapped))
                      file))))
      (let loop ((i 0) (alists alists) (acc '()))
        (if (null? alists)
            (reverse acc)
            (let* ((f (car alists)) (raw (text-in f 'file "")))
              (loop (+ i 1) (cdr alists)
                    (cons (make-frame i (number-in f 'id) (text-in f 'func "??") raw (local-file raw)
                                      (number-in f 'line) (number-in f 'col) (number-in f 'end-line)
                                      (number-in f 'end-col) (number-in f 'address) (number-in f 'tail))
                          acc))))))

    (define (refresh-threads!)
      (let ((threads (ask 'threads)))
        (when (list? threads)
          (set! thread-list threads)
          (for-each (lambda (t) (when (eq? (field t 'current) #t) (set! active-thread (number-in t 'id)))) threads))
        (when (and (= active-thread 0) (pair? thread-list)) (set! active-thread (number-in (car thread-list) 'id)))))

    (define (refresh-frames!)
      (let ((frames (ask 'stack active-thread)))
        (when (list? frames) (set! frame-list (read-frames frames)))
        (when (>= active-frame (length frame-list)) (set! active-frame 0))))

    (define (refresh-locals!)
      (let ((vars (ask 'locals (stop-frame-id))))
        (when (list? vars)
          (let ((old local-list))
            (set! local-list (map read-var vars))
            (for-each (lambda (v)
                        (let ((before (find-first (lambda (o) (string=? (var-name o) (var-name v))) old)))
                          (when before
                            (set-var-changed! v (not (string=? (var-raw v) (var-raw before))))
                            (set-var-format! v (var-format before))
                            (format-var! v))))
                      local-list))))
      (adjust-locals!)
      (restore-locals!))

    ; Reads everything shown about a stop, once.
    (define (refresh-stop!)
      (when (and session (stopped?) (not (= refreshed stop-count)))
        (set! refreshed stop-count)
        (refresh-all!)))

    (define (refresh-all!)
      (refresh-threads!)
      (refresh-frames!)
      (refresh-locals!)
      (cond ((eq? shown-tab 'registers) (refresh-registers!))
            ((eq? shown-tab 'disassembly) (when (stop-frame) (refresh-disassembly! 24))))
      (refresh-watches!))

    (define (dbg/select-thread! id)
      (unless (exact-integer? id) (error "dbg/select-thread! expects integer"))
      (and session
           (begin
             (set! active-thread id)
             (set! active-frame 0)
             (refresh-all!)
             (changed!))))

    (define (dbg/select-frame! index)
      (unless (exact-integer? index) (error "dbg/select-frame! expects integer"))
      (and (< -1 index (length frame-list))
           (begin
             (set! active-frame index)
             (refresh-locals!)
             (refresh-watches!)
             (changed!)
             (jump-to-frame! (stop-frame))
             #t)))

    (define (jump-to-frame! f)
      (when f
        (if (empty? (frame-raw-file f))
            (bred/message! (string-append "Stopped in " (frame-func f) " (no local source)"))
            (show-location! (frame-raw-file f) (frame-line f) (frame-col f)))))

    (define (dbg/stack)
      (map (lambda (f) (list (cons 'index (frame-index f)) (cons 'func (frame-func f)) (cons 'file (frame-file f))
                             (cons 'line (frame-line f))))
           frame-list))

    (define (dbg/threads)
      (map (lambda (t) (list (cons 'id (number-in t 'id)) (cons 'name (text-in t 'name "thread")))) thread-list))

    ; ── Source maps ──

    (define (remote-path file)
      (debug/source-remote file (or (field config 'cwd) "") (map frame-raw-file frame-list)))

    (define (dbg/add-source-map! . args)
      (unless (and (= (length args) 2) (string? (car args)) (string? (cadr args)))
        (error "dbg/add-source-map! expects (from to)"))
      (debug/source-map-add! (car args) (cadr args)))

    (define (dbg/clear-source-maps!) (debug/source-maps-clear!) #t)

    ; ── Breakpoints ──

    (define-record-type <breakpoint>
      (make-breakpoint id file remote line col condition scheme enabled verified)
      breakpoint?
      (id breakpoint-id)
      (file breakpoint-file)
      (remote breakpoint-remote set-breakpoint-remote!)
      (line breakpoint-line set-breakpoint-line!)
      (col breakpoint-col)
      (condition breakpoint-condition set-breakpoint-text!)
      (scheme breakpoint-scheme? set-breakpoint-scheme!)
      (enabled breakpoint-enabled? set-breakpoint-enabled!)
      (verified breakpoint-verified? set-breakpoint-verified!))

    (define breakpoint-list '())
    (define next-breakpoint 1)

    (define (breakpoints-changed!)
      (when (active?) (tell 'sync-breakpoints))
      (changed!))

    (define (same-file? a b)
      (or (string=? a b)
          (let ((a (bred/file-truename a))) (and a (equal? a (bred/file-truename b))))))

    (define (on-line line) (filter (lambda (b) (= (breakpoint-line b) line)) breakpoint-list))
    (define (breakpoint-by-id id) (find-first (lambda (b) (= (breakpoint-id b) id)) breakpoint-list))

    ; Debug info can name a file differently, so the name alone is enough when no path matches.
    (define (breakpoint-at file line)
      (let ((candidates (on-line line)))
        (or (find-first (lambda (b) (same-file? (breakpoint-file b) file)) candidates)
            (find-first (lambda (b) (string=? (path-basename (breakpoint-file b)) (path-basename file))) candidates))))

    ; The id. One that is there already is enabled again.
    (define (add-breakpoint! file line)
      (let ((there (find-first (lambda (b) (same-file? (breakpoint-file b) file)) (on-line line))))
        (if there
            (set-breakpoint-enabled! there #t)
            (let ((b (make-breakpoint next-breakpoint file (remote-path file) line 0 "" #f #t #f)))
              (set! next-breakpoint (+ next-breakpoint 1))
              (set! breakpoint-list (append breakpoint-list (list b)))
              (update-remote-path! b)))
        (breakpoints-changed!)
        (breakpoint-id (or there (list-ref breakpoint-list (- (length breakpoint-list) 1))))))

    (define (remove-breakpoint! id)
      (and (breakpoint-by-id id)
           (begin
             (set! breakpoint-list (filter (lambda (b) (not (= (breakpoint-id b) id))) breakpoint-list))
             (breakpoints-changed!))))

    (define (dbg/toggle-breakpoint! file . rest)
      (let ((line (and (pair? rest) (car rest))))
        (unless (and (string? file) (not (empty? file)) (exact-integer? line) (> line 0))
          (error "dbg/toggle-breakpoint! expects (file positive-line)"))
        (let ((there (find-first (lambda (b) (same-file? (breakpoint-file b) file)) (on-line line))))
          (if there (remove-breakpoint! (breakpoint-id there)) (and (add-breakpoint! file line) #t)))))

    (define (enable-breakpoint! id on?)
      (let ((b (breakpoint-by-id id)))
        (and b (begin (set-breakpoint-enabled! b on?) (breakpoints-changed!)))))

    (define (set-breakpoint-condition! id text scheme?)
      (let ((b (breakpoint-by-id id)))
        (and b
             (begin
               (set-breakpoint-text! b text)
               (set-breakpoint-scheme! b scheme?)
               (breakpoints-changed!)))))

    ; After an edit that replaced lines up to old-end with lines up to end.
    (define (shift-breakpoints! file end old-end)
      (let ((below (filter (lambda (b) (and (> (breakpoint-line b) old-end)
                                            (string=? (path-basename (breakpoint-file b)) (path-basename file))))
                           breakpoint-list)))
        (unless (or (= end old-end) (null? below))
          (for-each (lambda (b) (set-breakpoint-line! b (max 1 (+ (breakpoint-line b) (- end old-end))))) below)
          (breakpoints-changed!))))

    (define (dbg/breakpoints)
      (map (lambda (b) (list (cons 'id (breakpoint-id b)) (cons 'file (breakpoint-file b))
                             (cons 'line (breakpoint-line b)) (cons 'enabled (breakpoint-enabled? b))))
           breakpoint-list))

    ; For an adapter: file is the path the debug info uses, and condition leaves out Scheme ones, which are checked
    ; here, unless the target is Scheme.
    (define (dbg/adapter-breakpoints)
      (map (lambda (b)
             (let ((condition (breakpoint-condition b)))
               (list (cons 'id (breakpoint-id b))
                     (cons 'file (breakpoint-remote b))
                     (cons 'line (breakpoint-line b))
                     (cons 'col (breakpoint-col b))
                     (cons 'enabled (breakpoint-enabled? b))
                     (cons 'condition (and (not (empty? condition))
                                           (or (not (breakpoint-scheme? b)) (string=? backend "scheme"))
                                           condition)))))
           breakpoint-list))

    (define (dbg/breakpoint-verified! . args)
      (unless (and (pair? args) (exact-integer? (car args)))
        (error "dbg/breakpoint-verified! expects a breakpoint id, then an optional boolean"))
      (let ((b (breakpoint-by-id (car args))))
        (and b (begin (set-breakpoint-verified! b (or (null? (cdr args)) (and (cadr args) #t))) #t))))

    ; ── Variables ──

    ; From what an adapter returns.
    (define (read-var alist)
      (make-var (text-in alist 'name "") (text-in alist 'expr "") (text-in alist 'type "") (text-in alist 'value "")
                (number-in alist 'ref) (number-in alist 'child-count) (field alist 'kind)))

    (define page-size 32)
    (define max-depth 6)
    (define max-expansions 64) ; that one stop restores by itself

    ; What the user did to a variable, by its path, so that it lasts from one stop to the next:
    ; (expanded? format offset last-text).
    (define remembered (make-hash-table equal?))
    (define max-remembered 512)

    (define (remember! path expanded? format offset text)
      (unless (empty? path)
        (when (and (>= (hash-table-size remembered) max-remembered) (not (hash-table-contains? remembered path)))
          (for-each (lambda (p) (unless (car (hash-table-ref/default remembered p '(#f)))
                                  (hash-table-delete! remembered p)))
                    (hash-table-keys remembered)))
        (hash-table-set! remembered path (list expanded? format offset text))))

    (define (remember-var! v)
      (remember! (var-path v) (var-expanded? v) (var-format v) (var-offset v) (var-raw v)))

    (define (forget-under! path)
      (for-each (lambda (p) (when (or (string=? p path) (string-prefix? (string-append path "/") p))
                              (hash-table-delete! remembered p)))
                (hash-table-keys remembered)))

    (define (locals-path) (string-append "local:" (function-name) ":"))

    (define (restore-locals!)
      (restore-vars! local-list #f (locals-path) 0 (list max-expansions)))

    ; Gives new variables the paths, formats, pages and expansions the user chose for them earlier. budget is a
    ; one-element list with the number of expansions left.
    (define (restore-vars! vars parent prefix depth budget)
      (when (<= depth max-depth)
        (for-each
          (lambda (v)
            (unless (empty? prefix)
              (set-var-path! v (string-append prefix (if parent "/" "") (var-name v))))
            (let ((before (hash-table-ref/default remembered (var-path v) #f)))
              (when before
                (unless (eq? (var-format v) (cadr before))
                  (set-var-format! v (cadr before))
                  (show-var! v))
                (unless (string=? (var-raw v) (list-ref before 3)) (set-var-changed! v #t))
                (set-var-offset! v (list-ref before 2)))
              (when (or before parent)
                (remember! (var-path v) (and before (car before)) (var-format v) (var-offset v) (var-raw v)))
              (apply-pair! v parent vars)
              (clamp-offset! v)
              (when (and before (car before) (var-expandable? v) (> (car budget) 0)
                         (not (and (eq? (var-kind v) 'pointer) (not (var-pair v)) (= (var-scalar v) 0))))
                (set-car! budget (- (car budget) 1))
                (when (load-children! v)
                  (restore-vars! (var-children v) v (var-path v) (+ depth 1) budget)))))
          vars)))

    (define (page-of v) (or (var-page-size v) page-size))

    (define (clamp-offset! v)
      (let ((total (var-total v)) (page (page-of v)))
        (when (and (> total 0) (>= (var-offset v) total))
          (set-var-offset! v (* page (quotient (- total 1) page))))))

    ; Fills in the children on the page at offset and marks the variable expanded.
    (define (load-children! v)
      (set-var-page-size! v (page-of v))
      (clamp-offset! v)
      (let ((children (cond ((var-pair v) (paired-children v))
                            ((var-scheme? v) (scheme-var-children v (var-offset v) (var-page-size v)))
                            (else (adapter-children v)))))
        (and (pair? children)
             (begin
               (set-var-children! v children)
               (set-var-expanded! v #t)
               (when (or (var-pair v) (var-scheme? v))
                 (set-var-more! v (< (+ (var-offset v) (length children)) (var-total v))))
               #t))))

    (define (adapter-children v)
      (let ((answer
              (if (and (empty? (var-expr v)) (= (var-ref v) 0))
                  #f
                  (ask 'expand
                       (list (cons 'name (var-name v))
                             (cons 'expr (var-expr v))
                             (cons 'type (var-type v))
                             (cons 'kind (if (memq (var-kind v) '(pointer array struct)) (var-kind v) 'scalar))
                             (cons 'ref (var-ref v))
                             (cons 'child-count (var-total v))
                             (cons 'start (var-offset v))
                             (cons 'count (var-page-size v)))))))
        (if (not (pair? answer))
            '()
            (let ((children (map read-var (or (field answer 'children) '())))
                  (total (number-in answer 'child-count))
                  (start (field answer 'start)))
              (when (> total 0) (set-var-total! v total))
              (when (and (exact-integer? start) (>= start 0)) (set-var-offset! v start))
              (set-var-more! v
                (cond ((> (var-total v) 0) (< (+ (var-offset v) (length children)) (var-total v)))
                      ((assq 'more answer) (field answer 'more))
                      (else (>= (length children) (var-page-size v)))))
              children))))

    (define (load-and-restore! v)
      (and (load-children! v)
           (begin
             (restore-vars! (var-children v) v (var-path v) 1 (list max-expansions))
             #t)))

    ; The variable at a path among those shown, or #f.
    (define (find-var path)
      (let search ((vars (append local-list (map watch-var watch-list))))
        (and (pair? vars)
             (or (and (string=? (var-path (car vars)) path) (car vars))
                 (search (or (var-children (car vars)) '()))
                 (search (cdr vars))))))

    (define (toggle-var! v)
      (and (var-expandable? v)
           (cond ((var-expanded? v) (set-var-expanded! v #f) #t)
                 ((var-children v) (set-var-expanded! v #t) #t)
                 (else (load-and-restore! v)))
           (begin (remember-var! v) (changed!))))

    ; Shows the elements from offset on.
    (define (page-var! v offset)
      (set-var-offset! v offset)
      (clamp-offset! v)
      (set-var-expanded! v #t)
      (remember-var! v)
      (and (load-and-restore! v) (changed!)))

    ; By a page forward or back, when there is one.
    (define (turn-page! v direction)
      (and (if (> direction 0) (var-more? v) (> (var-offset v) 0))
           (page-var! v (max 0 (+ (var-offset v) (* direction (page-of v)))))))

    (define (cycle-var-format! v)
      (set-var-format! v (next-format (var-format v)))
      (show-var! v)
      (add-length! v)
      (remember-var! v)
      (changed!))

    (define (dbg/set-page-size! n)
      (unless (and (exact-integer? n) (> n 0)) (error "dbg/set-page-size! expects positive integer"))
      (set! page-size (max 4 (min 256 n)))
      (for-each (lambda (v) (set-var-page-size! v #f) (set-var-children! v #f)) local-list)
      (refresh-variables!)
      (bred/message! (string-append "Array page size set to " (number->string page-size)))
      page-size)

    ; After a change to how variables are shown.
    (define (refresh-variables!)
      (when (stopped?)
        (restore-locals!)
        (refresh-watches!))
      (changed!))

    ; ── Pointers shown as arrays ──

    ; Type rules pair two fields of a struct, and expr rules two expressions, in one function if scope is not "".
    (define-record-type <pair>
      (make-pair id type pointer count scope)
      pair-rule?
      (id pair-id)
      (type pair-type) ; #f for an expr rule
      (pointer pair-pointer)
      (count pair-count set-pair-count!)
      (scope pair-scope))

    (define pair-rules '()) ; latest first, which wins
    (define next-pair 1)
    (define (pair-list) (reverse pair-rules))

    (define (named? v text) (or (string=? (var-name v) text) (string=? (var-expr v) text)))

    (define (rule-for v parent)
      (let ((type (if parent (normalize-type (var-type parent)) "")) (function (function-name)))
        (find-first (lambda (r)
                      (if (pair-type r)
                          (and (string=? (pair-type r) type) (string=? (pair-pointer r) (var-name v)))
                          (and (named? v (pair-pointer r)) (member (pair-scope r) (list "" function)))))
                    pair-rules)))

    ; The value of the length, or #f. Looks at the variables already here before it asks the debugger.
    (define (pair-length rule parent siblings)
      (define (among vars match?)
        (let ((v (find-first (lambda (v) (and (var-integer? v) (match? v (pair-count rule)))) vars)))
          (and v (var-scalar v))))
      (define (by-name v text) (string=? (var-name v) text))
      (or (among siblings (if (pair-type rule) by-name named?))
          (and (not (pair-type rule)) (among local-list named?))
          (let ((expr (if (and (pair-type rule) parent (not (empty? (var-expr parent))))
                          (string-append "(" (var-expr parent) ")" (if (eq? (var-kind parent) 'pointer) "->" ".")
                                         (pair-count rule))
                          (pair-count rule))))
            (guard (e (#t #f)) (text->integer (var-raw (eval-native expr)))))))

    (define (apply-pair! v parent siblings)
      (when (eq? (var-kind v) 'pointer)
        (let ((rule (rule-for v parent)) (before (var-pair v)))
          (cond (rule
                 (let* ((n (pair-length rule parent siblings)) (total (if (and n (>= n 0)) n 0)))
                   (unless (and before (= before (pair-id rule)) (= total (var-total v))) (set-var-children! v #f))
                   (set-var-pair! v (pair-id rule))
                   (set-var-total! v total)
                   (set-var-expandable! v (and (> total 0) (> (var-scalar v) 0)))
                   (show-var! v)
                   (when n (add-length! v))))
                (before
                 (set-var-pair! v #f)
                 (set-var-total! v 0)
                 (set-var-offset! v 0)
                 (set-var-children! v #f)
                 (set-var-expanded! v #f)
                 (set-var-expandable! v #t)
                 (show-var! v))))))

    (define (add-length! v)
      (when (and (var-pair v) (eq? (var-format v) 'auto))
        (set-var-display! v (string-append (if (= (var-scalar v) 0) "NULL" (var-display v))
                                           " [len=" (number->string (var-total v)) "]"))))

    ; Each element is evaluated by itself. If the first fails, its place says why.
    (define (paired-children v)
      (define pointer (if (empty? (var-expr v)) (var-name v) (var-expr v)))
      (define base (string-append "(" (if (void-pointer? (var-type v))
                                          (string-append "(const unsigned char *)(" pointer ")")
                                          pointer)
                                  ")"))
      (define end (min (var-total v) (+ (var-offset v) (var-page-size v))))
      (let loop ((i (var-offset v)) (acc '()))
        (if (>= i end)
            (reverse acc)
            (let* ((index (string-append "[" (number->string i) "]"))
                   (expr (string-append base index))
                   (element (guard (e (#t (if (null? acc) (named-var "[error]" (condition->text e)) #f)))
                              (eval-native expr))))
              (cond ((not element) (reverse acc))
                    ((string=? (var-name element) "[error]") (list element))
                    (else
                     (set-var-name! element index)
                     (set-var-expr! element expr)
                     (format-daybreak! element)
                     (loop (+ i 1) (cons element acc))))))))

    (define (add-pair! type pointer count scope)
      (let ((there (find-first (lambda (r) (and (equal? (pair-type r) type) (string=? (pair-pointer r) pointer)
                                                (string=? (pair-scope r) scope)))
                               pair-rules)))
        (cond (there (set-pair-count! there count))
              (else (set! pair-rules (cons (make-pair next-pair type pointer count scope) pair-rules))
                    (set! next-pair (+ next-pair 1))))
        (refresh-variables!)
        (pair-id (or there (car pair-rules)))))

    ; These return the id of the rule.
    (define (pair-expr! pointer count scope) (add-pair! #f pointer count scope))
    (define (pair-fields! type pointer count) (add-pair! (normalize-type type) pointer count ""))

    (define (dbg/pair-array! . args)
      (unless (> (length args) 1) (error "dbg/pair-array! expects (ptr-expr len-expr [scope-func])"))
      (let ((what "(ptr-expr len-expr [scope-func])"))
        (and (pair-expr! (text-argument "dbg/pair-array!" what (car args)) (text-argument "dbg/pair-array!" what (cadr args))
                         (optional args 2))
             #t)))

    (define (dbg/pair-array-fields! . args)
      (let ((what "(struct-type ptr-field len-field)"))
        (unless (= (length args) 3) (error (string-append "dbg/pair-array-fields! expects " what)))
        (and (apply pair-fields! (map (lambda (x) (text-argument "dbg/pair-array-fields!" what x)) args)) #t)))

    (define (drop-pairs! drop? message)
      (let ((kept (filter (lambda (r) (not (drop? r))) pair-rules)))
        (and (< (length kept) (length pair-rules))
             (begin
               (set! pair-rules kept)
               (refresh-variables!)
               (bred/message! message)
               #t))))

    (define (unpair! id)
      (drop-pairs! (lambda (r) (= (pair-id r) id)) (count-text id "Removed dynamic array association #")))

    (define (unpair-last!) (and (pair? pair-rules) (unpair! (pair-id (car pair-rules)))))

    (define (dbg/unpair-array! pointer)
      (let ((pointer (text-argument "dbg/unpair-array!" "ptr-name string" pointer)))
        (drop-pairs! (lambda (r) (string=? (pair-pointer r) pointer))
                     (string-append "Removed dynamic array association for " pointer))))

    (define (dbg/clear-array-pairs!)
      (set! pair-rules '())
      (refresh-variables!)
      (bred/message! "Cleared all dynamic array associations")
      #t)

    ; Pairing by picking two variables: (pointer . length), each a (var . parent) or #f. #f when nothing is picked.
    (define pairing #f)

    (define (cancel-pairing!)
      (set! pairing #f)
      (bred/message! "Array pairing canceled")
      (changed!))

    (define (pair-var! v parent)
      (let ((picked (or pairing (cons #f #f))))
        (cond ((eq? (var-kind v) 'pointer) (set! pairing (cons (cons v parent) (cdr picked))))
              ((var-integer? v) (set! pairing (cons (car picked) (cons v parent)))))
        (cond ((not (or (eq? (var-kind v) 'pointer) (var-integer? v)))
               (bred/message! "Select a pointer and an integer variable/field to pair as an array")
               #f)
              ((and (car pairing) (cdr pairing)) (finish-pairing! (car pairing) (cdr pairing)))
              (else
               (changed!)
               (bred/message!
                 (if (car pairing)
                     (string-append "Pick integer length for " (var-name (caar pairing)) " (ESC to cancel)")
                     (string-append "Pick pointer for length " (var-name (cadr pairing)) " (ESC to cancel)")))
               #t))))

    (define (finish-pairing! pointer count)
      (define (path-of parent) (if parent (var-path parent) ""))
      (define (text-of v) (if (empty? (var-expr v)) (var-name v) (var-expr v)))
      (let* ((p (car pointer)) (n (car count)) (parent (cdr pointer))
             (fields? (and parent (string=? (path-of parent) (path-of (cdr count)))
                           (not (empty? (normalize-type (var-type parent)))))))
        (set! pairing #f)
        (remember! (var-path p) #t (var-format p) 0 (var-raw p)) ; expands it
        (let ((id (if fields?
                      (pair-fields! (var-type parent) (var-name p) (var-name n))
                      (pair-expr! (text-of p) (text-of n) (if (or parent (cdr count)) "" (function-name))))))
          (say-paired! (if fields? (string-append (normalize-type (var-type parent)) "." (var-name p)) (text-of p))
                       (if fields? (var-name n) (text-of n))
                       id)
          #t)))

    (define (say-paired! pointer count id)
      (bred/message! (string-append "Paired " pointer " with " count " (rule #" (number->string id) ")")))

    ; ── Evaluating ──

    ; A variable, or raises.
    (define (evaluate op expr)
      (let ((answer (if (and session (field session op)) (ask op (stop-frame-id) expr) "no active debugger backend")))
        (cond ((pair? answer)
               (let ((v (read-var answer)))
                 (when (empty? (var-name v)) (set-var-name! v expr))
                 (when (empty? (var-expr v)) (set-var-expr! v expr))
                 v))
              ((and (string? answer) (not (empty? answer))) (error answer))
              ((and (failure? answer) (not (empty? (failure-text answer)))) (error (failure-text answer)))
              (else (error "evaluation failed")))))

    ; Adapters without eval-var get what eval says, without children.
    (define (eval-native expr) (evaluate (if (and session (field session 'eval-var)) 'eval-var 'eval) expr))

    (define (dbg/eval expr) (var-raw (evaluate 'eval (text-argument "dbg/eval" "expression string" expr))))

    (define (dbg/var name)
      (let* ((name (text-argument "dbg/var" "name string" name))
             (v (or (find-first (lambda (v) (string=? (var-name v) name)) local-list)
                    (guard (e (#t #f)) (evaluate 'eval name)))))
        (and v (var->value v 2))))

    (define (dbg/locals) (map (lambda (v) (cons (string->symbol (var-name v)) (var->value v 2))) local-list))

    (define (dbg/describe-locals)
      (map (lambda (v) (list (cons 'name (var-name v)) (cons 'type (var-type v)) (cons 'value (var-text v)))) local-list))

    ; ── Scheme expressions ──

    ; Where expressions are evaluated besides the locals: the top level, once debug-ui.sld is installed there.
    (define globals (environment '(scheme base) '(scheme inexact) '(bred core)))
    (define (set-globals! env) (set! globals env))

    ; Locals never shadow syntax; those with such a name are only there with a $ before it.
    (define keywords
      '(if let let* letrec letrec* let-values lambda define define-syntax syntax-rules cond case begin do quote quasiquote
        unquote unquote-splicing set! and or when unless import export else => delay force parameterize guard case-lambda))

    ; Each local as $name, and as name when that is an identifier. The innermost of several with one name counts.
    (define (local-bindings)
      (let loop ((vars local-list) (acc '()))
        (if (null? vars)
            acc
            (let* ((name (var-name (car vars)))
                   (plain (string->symbol name))
                   (alias (string->symbol (string-append "$" name))))
              (if (or (empty? name) (assq alias acc))
                  (loop (cdr vars) acc)
                  (let* ((value (var->value (car vars) 2)) (acc (cons (cons alias value) acc)))
                    (loop (cdr vars)
                          (if (and (regex-find "^[A-Za-z_$?-][A-Za-z0-9_$?-]*$" name) (not (memq plain keywords))
                                   (not (assq plain acc)))
                              (cons (cons plain value) acc)
                              acc))))))))

    (define (read-all text)
      (let ((in (open-input-string text)))
        (let loop ((acc '()))
          (let ((form (read in))) (if (eof-object? form) (reverse acc) (loop (cons form acc)))))))

    ; The value of an expression that sees the locals, or raises. A Scheme target evaluates it itself.
    (define (eval-scheme text)
      (if (and (string=? backend "scheme") (stopped?))
          (let ((v (eval-native text))) (not (string=? (var-raw v) "#f")))
          (let ((forms (read-all text)) (bindings (local-bindings)))
            (when (null? forms) (error "empty expression"))
            (apply (eval (cons 'lambda (cons (map car bindings) forms)) globals) (map cdr bindings)))))

    (define (eval-scheme-text text)
      (if (and (string=? backend "scheme") (stopped?)) (var-raw (eval-native text)) (datum->text (eval-scheme text))))

    (define (dbg/eval-scheme expr) (eval-scheme-text (text-argument "dbg/eval-scheme" "expression string" expr)))

    (define printers '()) ; (type-pattern . procedure expression)

    (define (dbg/register-printer! . args)
      (let ((what "(type-pattern proc-expr)"))
        (unless (= (length args) 2) (error (string-append "dbg/register-printer! expects " what)))
        (let ((pattern (text-argument "dbg/register-printer!" what (car args)))
              (proc (text-argument "dbg/register-printer!" what (cadr args))))
          (set! printers (append (filter (lambda (p) (not (string=? (car p) pattern))) printers)
                                 (list (cons pattern proc))))
          (changed!))))

    ; What is shown for a variable: from its printer, if it has one and no format was chosen.
    (define (var-text v)
      (let ((printer (and (eq? (var-format v) 'auto)
                          (find-first (lambda (p) (contains? (var-type v) (car p))) printers))))
        (or (and printer
                 (guard (e (#t #f))
                   (let ((shown ((eval (car (read-all (cdr printer))) globals) (var->value v 2))))
                     (if (string? shown) (string-append "\"" shown "\"") (datum->text shown)))))
            (if (empty? (var-display v)) (var-raw v) (var-display v)))))

    (define stop-hooks '())
    (define hook-depth 0)

    (define (dbg/add-hook! expr)
      (set! stop-hooks (append stop-hooks (list (text-argument "dbg/add-hook!" "expr string" expr))))
      #t)

    ; A hook can itself move the target, which ends in another stop.
    (define (run-stop-hooks!)
      (when (< hook-depth 4)
        (set! hook-depth (+ hook-depth 1))
        (for-each (lambda (expr) (guard (e (#t #f)) (eval-scheme-text expr))) stop-hooks)
        (set! hook-depth (- hook-depth 1))))

    ; ── Watches ──

    (define-record-type <watch>
      (make-watch id scheme expr var error changed)
      watch?
      (id watch-id)
      (scheme watch-scheme?)
      (expr watch-expr set-watch-text!)
      (var watch-var set-watch-var!)
      (error watch-error set-watch-error!) ; why it has no value, or #f
      (changed watch-changed? set-watch-changed!))

    (define watch-list '())
    (define next-watch 1)

    (define (watch-path w) (count-text (watch-id w) "watch:"))
    (define (watch-value w) (if (watch-error w) (string-append "<error: " (watch-error w) ">") (var-text (watch-var w))))
    (define (watch-type w) (var-type (watch-var w)))
    (define (watch-by-id id) (find-first (lambda (w) (= (watch-id w) id)) watch-list))

    (define (refresh-watch! w)
      (define before (var-display (watch-var w)))
      (define (show! v error)
        (set-var-name! v (watch-expr w))
        (set-var-expr! v (watch-expr w))
        (set-var-path! v (watch-path w))
        (set-watch-error! w error)
        (set-watch-var! w v))
      (set-watch-changed! w #f)
      (if (not (stopped?))
          (show! (named-var "" "<unavailable>") #f)
          (guard (e (#t (let ((why (condition->text e)))
                          (show! (named-var "" (string-append "<error: " why ">")) why))))
            (let ((v (if (and (watch-scheme? w) (not (string=? backend "scheme")))
                         (scheme->var (watch-expr w) (eval-scheme (watch-expr w)))
                         (eval-native (watch-expr w)))))
              (show! v #f)
              (show-var! v)
              (restore-vars! (list v) #f "" 0 (list max-expansions))
              (when (not (member before (list "" (var-display v))))
                (set-watch-changed! w #t))
              (set-var-changed! v (watch-changed? w))))))

    (define (refresh-watches!) (for-each refresh-watch! watch-list))

    ; The id.
    (define (add-watch! expr scheme?)
      (let ((w (make-watch next-watch scheme? expr (named-var expr "") #f #f)))
        (set! next-watch (+ next-watch 1))
        (set! watch-list (append watch-list (list w)))
        (refresh-watch! w)
        (changed!)
        (watch-id w)))

    (define (dbg/add-watch! expr) (add-watch! (text-argument "dbg/add-watch!" "expr string" expr) #f))
    (define (dbg/add-scheme-watch! expr) (add-watch! (text-argument "dbg/add-scheme-watch!" "expr string" expr) #t))

    (define (dbg/remove-watch! id)
      (unless (exact-integer? id) (error "dbg/remove-watch! expects integer id"))
      (let ((w (watch-by-id id)))
        (and w
             (begin
               (forget-under! (watch-path w))
               (set! watch-list (filter (lambda (o) (not (eq? o w))) watch-list))
               (changed!)))))

    ; ── Memory, registers, and disassembly ──

    ; Which of these the UI shows, so that a stop reads only what is on screen: variables, registers, memory, or
    ; disassembly.
    (define shown-tab 'variables)

    (define (show-tab! tab)
      (set! shown-tab tab)
      (when (stopped?)
        (cond ((and (eq? tab 'registers) (null? register-list)) (refresh-registers!))
              ((and (eq? tab 'disassembly) (null? disassembly)) (refresh-disassembly! 16))))
      (changed!))

    (define (hex->bytes text)
      (let* ((n (quotient (string-length text) 2)) (bytes (make-bytevector n 0)))
        (do ((i 0 (+ i 1))) ((= i n) bytes)
          (bytevector-u8-set! bytes i (or (string->number (substring text (* 2 i) (+ 2 (* 2 i))) 16) 0)))))

    (define (read-memory! expr size)
      (let* ((answer (ask 'memory expr (max 1 (min size 4096))))
             (data (and (pair? answer) (field answer 'bytes))))
        (and (or (string? data) (bytevector? data))
             (begin
               (set! memory-expr expr)
               (set! memory-address (number-in answer 'address))
               (set! memory-bytes (if (string? data) (hex->bytes data) data))
               (changed!)))))

    (define (dbg/mem . args)
      (let ((expr (text-argument "dbg/mem" "address string" (and (pair? args) (car args))))
            (size (if (and (pair? args) (pair? (cdr args)) (exact-integer? (cadr args)) (> (cadr args) 0)) (cadr args) 64)))
        (if (read-memory! expr size) memory-bytes (bytevector))))

    (define-record-type <register>
      (make-register name value changed)
      register?
      (name register-name)
      (value register-value)
      (changed register-changed?))

    (define (refresh-registers!)
      (let ((answer (ask 'registers)))
        (and (pair? answer)
             (let ((before register-list))
               (set! register-list
                 (map (lambda (r)
                        (let* ((name (text-in r 'name "")) (value (text-in r 'value ""))
                               (old (find-first (lambda (o) (string=? (register-name o) name)) before)))
                          (make-register name value (and old (not (string=? (register-value old) value))))))
                      answer))
               #t))))

    (define (dbg/reg name)
      (let ((name (text-argument "dbg/reg" "register name" name)))
        (refresh-registers!)
        (let ((r (find-first (lambda (r) (string=? (register-name r) name)) register-list)))
          (and r (register-value r)))))

    (define (refresh-disassembly! count)
      (let* ((f (stop-frame)) (answer (ask 'disassemble (if f (frame-address f) 0) count)))
        (when (pair? answer)
          (set! disassembly (map (lambda (l) (cons (number-in l 'address) (text-in l 'text ""))) answer)))))

    ; ── Console ──

    (define (dbg/console-append! text)
      (unless (string? text) (error "dbg/console-append! expects a string"))
      (append-console! text)
      #t)

    (define (dbg/output-append! text)
      (unless (string? text) (error "dbg/output-append! expects a string"))
      (append-output! text)
      #t)

    (define (send-console! command)
      (cond ((and session (field session 'console)) (tell 'console command))
            (else (append-console! "[no active debugger backend]\n") #f)))

    ; ── For importers ──

    (define (get-stop-note) stop-note)
    (define (get-backend-label) backend-label)
    (define (get-threads) thread-list)
    (define (get-active-thread) active-thread)
    (define (get-frames) frame-list)
    (define (get-active-frame) active-frame)
    (define (get-breakpoints) breakpoint-list)
    (define (get-locals) local-list)
    (define (get-watches) watch-list)
    (define (get-page-size) page-size)
    (define (get-pairing) pairing)
    (define (get-registers) register-list)
    (define (get-memory-expr) memory-expr)
    (define (get-memory-address) memory-address)
    (define (get-memory-bytes) memory-bytes)
    (define (get-disassembly) disassembly)

    ; ── What outlives the editor ──

    ; An alist of strings, numbers, booleans, and lists of such alists.
    (define (session-settings)
      (list
        (cons 'breakpoints
              (map (lambda (b) (list (cons 'file (breakpoint-file b)) (cons 'line (breakpoint-line b))
                                     (cons 'condition (breakpoint-condition b)) (cons 'scheme (breakpoint-scheme? b))
                                     (cons 'enabled (breakpoint-enabled? b))))
                   breakpoint-list))
        (cons 'watches
              (map (lambda (w) (list (cons 'kind (if (watch-scheme? w) "scheme" "native")) (cons 'expr (watch-expr w))))
                   watch-list))
        (cons 'source_maps
              (map (lambda (m) (list (cons 'target (car m)) (cons 'local (cadr m)))) (debug/source-maps)))
        (cons 'array_page_size page-size)
        (cons 'array_pairs
              (map (lambda (r) (list (cons 'kind (if (pair-type r) "type" "expr")) (cons 'parent_type (or (pair-type r) ""))
                                     (cons 'ptr (pair-pointer r)) (cons 'len (pair-count r))
                                     (cons 'scope_func (pair-scope r))))
                   (pair-list)))))

    ; Skips what is not as session-settings writes it.
    (define (restore-settings! settings)
      (define (each key proc) (for-each proc (filter pair? (or (field settings key) '()))))
      (each 'breakpoints
        (lambda (b)
          (when (and (string? (field b 'file)) (exact-integer? (field b 'line)) (> (field b 'line) 0))
            (let ((id (add-breakpoint! (field b 'file) (field b 'line))))
              (set-breakpoint-condition! id (text-in b 'condition "") (eq? (field b 'scheme) #t))
              (enable-breakpoint! id (not (and (assq 'enabled b) (not (field b 'enabled)))))))))
      (each 'watches
        (lambda (w)
          (when (string? (field w 'expr)) (add-watch! (field w 'expr) (equal? (field w 'kind) "scheme")))))
      (each 'source_maps
        (lambda (m)
          (when (and (string? (field m 'target)) (string? (field m 'local)))
            (dbg/add-source-map! (field m 'target) (field m 'local)))))
      (when (exact-integer? (field settings 'array_page_size)) (set! page-size (max 4 (min 256 (field settings 'array_page_size)))))
      (each 'array_pairs
        (lambda (r)
          (when (and (string? (field r 'ptr)) (string? (field r 'len)))
            (if (equal? (field r 'kind) "type")
                (pair-fields! (text-in r 'parent_type "") (field r 'ptr) (field r 'len))
                (pair-expr! (field r 'ptr) (field r 'len) (text-in r 'scope_func ""))))))
      #t)))
