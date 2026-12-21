(define-library (bred compile)
  (export bred/install-compile!
          bred/compile!
          bred/recompile!
          bred/compile-kill!
          bred/compile-running?
          bred/compile-status
          bred/compile-command
          bred/compile-dir
          bred/set-compile-command!
          bred/set-compile-save-all!
          bred/set-compile-ask-save!
          bred/default-directory
          bred/absolute-directory)
  (import (scheme base)
          (scheme char)
          (scheme cxr)
          (only (summa path) path-join path-clean path-dirname path-abs?)
          (bred core)
          (bred results))
  (begin
    ; Compile runs a shell command in the background with its output in *compilation*, whose
    ; file:line: locations become both a (bred results) list and the editor's diagnostics.

    (define (nonempty s) (and (string? s) (not (string=? s "")) s))

    (define (string-contains-ci? hay needle)
      (let* ((h (string-downcase hay)) (n (string-downcase needle)) (hl (string-length h)) (nl (string-length n)))
        (let loop ((i 0))
          (and (<= (+ i nl) hl)
               (or (string=? (substring h i (+ i nl)) n) (loop (+ i 1)))))))

    ; The directory a prompt starts in: the dired directory, the buffer's file's directory, or the project root.
    (define (bred/default-directory)
      (or (bred/buffer-local-ref 'dired-dir)
          (let ((path (nonempty (bred/buffer-path))))
            (and path (path-abs? path) (path-dirname path)))
          (nonempty (bred/project-root))
          "/"))

    ; An absolute, clean directory path without a trailing slash; relative paths are taken from the project root.
    (define (bred/absolute-directory dir)
      (path-clean (if (path-abs? dir) dir (path-join (or (nonempty (bred/project-root)) "/") dir))))

    (define compile/command "")
    (define compile/dir "")
    (define compile/status #f)  ; exit code of the last compile, or #f while one runs
    (define compile/proc #f)
    (define compile/generation 0)
    (define compile/pending "") ; output after the last newline
    (define compile/line 3)     ; buffer line the next output line lands on
    (define compile/diagnostics '())
    (define compile/save-all? #f)
    (define compile/ask-save? #f)

    (define (bred/compile-command) compile/command)
    (define (bred/compile-dir) compile/dir)
    (define (bred/compile-status) compile/status)
    (define (bred/compile-running?) (and compile/proc #t))
    (define (bred/set-compile-save-all! on?) (set! compile/save-all? (and on? #t)) #t)
    (define (bred/set-compile-ask-save! on?) (set! compile/ask-save? (and on? #t)) #t)

    ; Sets what recompile runs. An empty `dir` clears the directory; without one the last stays.
    (define (bred/set-compile-command! cmd . dir)
      (set! compile/command cmd)
      (when (pair? dir)
        (set! compile/dir (if (nonempty (car dir)) (bred/absolute-directory (car dir)) "")))
      (bred/message! (string-append "Compile command set: " cmd))
      #t)

    (define (compile/severity message)
      (cond
        ((or (string-contains-ci? message "error:") (string-contains-ci? message "error ")) "error")
        ((or (string-contains-ci? message "warning:") (string-contains-ci? message "warning ")) "warning")
        (else "info")))

    (define (compile/trim-left s)
      (let loop ((i 0))
        (if (and (< i (string-length s)) (memv (string-ref s i) '(#\space #\tab))) (loop (+ i 1)) (substring s i (string-length s)))))

    (define (compile/ingest-line! line dir)
      (let ((loc (bred/parse-location line)))
        (when loc
          (let* ((file (car loc))
                 (message (let ((m (compile/trim-left (list-ref loc 3)))) (if (string=? m "") line m)))
                 (target (if (path-abs? file) (path-clean file) (path-join dir file))))
            (bred/results-add! "*compilation*" (list compile/line target (cadr loc) (caddr loc) message))
            (set! compile/diagnostics
                  (cons (list target (cadr loc) (caddr loc) (compile/severity message) message) compile/diagnostics))))
        (set! compile/line (+ compile/line 1))))

    (define (compile/output! text dir)
      (let ((before (length compile/diagnostics)))
        (bred/append-to-buffer! "*compilation*" text)
        (let loop ((s (string-append compile/pending text)) (start 0) (i 0))
          (cond
            ((= i (string-length s)) (set! compile/pending (substring s start i)))
            ((char=? (string-ref s i) #\newline)
             (compile/ingest-line! (substring s start i) dir)
             (loop s (+ i 1) (+ i 1)))
            (else (loop s start (+ i 1)))))
        (unless (= before (length compile/diagnostics))
          (bred/set-diagnostics! (reverse compile/diagnostics) dir))))

    (define (compile/finish! code how dir)
      (unless (string=? compile/pending "")
        (compile/ingest-line! compile/pending dir)
        (set! compile/pending "")
        (bred/set-diagnostics! (reverse compile/diagnostics) dir))
      (set! compile/proc #f)
      (set! compile/status code)
      (bred/append-to-buffer! "*compilation*"
                              (string-append "\nCompilation " how " (exit code " (number->string code) ")\n"))
      (when (and (string=? (bred/buffer-name) "*compilation*")
                 ; Point still where the compile left it, or following the output at the end.
             (or (= (bred/point-line) 3) (>= (bred/point-line) (- (bred/line-count) 1)))
                 (> (bred/results-count "*compilation*") 0))
        (bred/goto-line! (bred/results-first-line "*compilation*")))
      (bred/message! (if (string=? how "killed")
                         (string-append "Compilation killed (exit code " (number->string code) ")")
                         (string-append "Compile exited " (number->string code) " ("
                                        (number->string (length compile/diagnostics)) " diagnostic(s))"))))

    ; Ends a running compile at once; its exit, when it comes, is ignored. #f when none runs.
    (define (compile/stop!)
      (and compile/proc
           (let ((proc compile/proc))
             (set! compile/generation (+ compile/generation 1))
             (set! compile/proc #f)
             (bred/process-kill! proc)
             #t)))

    (define (compile/start! cmd dir record?)
      (compile/stop!)
      (when record?
        (set! compile/command cmd)
        (set! compile/dir dir))
      (when compile/save-all? (bred/save-some-buffers!))
      (set! compile/generation (+ compile/generation 1))
      (set! compile/status #f)
      (set! compile/pending "")
      (set! compile/line 3)
      (set! compile/diagnostics '())
      (bred/set-diagnostics! '() dir)
      (bred/create-special-buffer! "*compilation*" "Compilation"
        #:revert (lambda ()
                   (bred/results-reset! "*compilation*" 3)
                   (bred/set-buffer-text!
                     (string-append "; *compilation* - " cmd
                                    "  (RET/C-x ` jump, n/p step, g recompile, C-c C-k kill, q quit)\n"
                                    "; Directory: " dir "\n"))))
      (bred/switch-buffer! "*compilation*")
      (bred/goto-line! 3)
      (let ((gen compile/generation))
        (set! compile/proc
              (bred/process-start (list "sh" "-c" (string-append "exec 2>&1\n" cmd))
                                  #:cwd dir
                                  #:on-output (lambda (text) (when (= gen compile/generation) (compile/output! text dir)))
                                  #:on-exit (lambda (code)
                                              (when (= gen compile/generation)
                                                (compile/finish! code (if (= code 0) "finished" "exited") dir))))))
      (bred/message! (string-append (if record? "Compiling: " "Running task: ") cmd))
      #t)

    ; Asks to save modified buffers first when bred/set-compile-ask-save! is on, then calls `k`.
    (define (compile/maybe-save k)
      (if (and compile/ask-save? (not compile/save-all?) (pair? (bred/modified-buffers)))
          (bred/y-or-n? "Save modified buffers? "
            (lambda (yes)
              (when yes (bred/save-some-buffers!))
              (k)))
          (k)))

    ; Runs `cmd` in the background with output in *compilation*. `dir` defaults to the project root. A false
    ; `record?` runs it as a task, without making it what recompile runs.
    (define (bred/compile! cmd . opts)
      (let ((dir (and (pair? opts) (nonempty (car opts))))
            (record? (or (< (length opts) 2) (cadr opts))))
        (cond
          ((not (nonempty cmd)) (bred/bell! "Compile command is empty") #f)
          (else
           (let ((dir (bred/absolute-directory (or dir (bred/project-root)))))
             (compile/maybe-save (lambda () (compile/start! cmd dir record?))))))))

    (define (compile/ask-command dir)
      (bred/read-string "Compile command: "
        (lambda (cmd) (bred/compile! cmd (or dir "")))
        #:initial compile/command
        #:history 'compile))

    ; Repeats the last compile in its directory, or asks for a command when there is none.
    (define (bred/recompile!)
      (if (string=? compile/command "")
          (compile/ask-command #f)
          (bred/compile! compile/command compile/dir)))

    (define (bred/compile-kill!)
      (if (compile/stop!)
          (begin (compile/finish! (+ 128 15) "killed" compile/dir) #t)
          (begin (bred/bell! "No compilation process running") #f)))

    ; Called by project.scm on every init load, since a library body runs only once.
    (define (bred/install-compile!)
      (let ((keys (bred/make-keymap)))
        (bred/keymap-set! keys "g" "recompile")
        (bred/keymap-set! keys "C-c C-k" "compile-kill")
        ; Killing *compilation* stops its process.
        (bred/define-mode! "Compilation" #:parent "Results" #:keymap keys #:on-exit (lambda () (compile/stop!))))
      (bred/define-command! "compile"
                            (lambda ()
                              (if (bred/prefix-arg)
                                  (bred/read-file-name "Compile in directory: "
                                    (lambda (dir) (compile/ask-command (nonempty dir)))
                                    #:initial (or (nonempty compile/dir) (bred/default-directory))
                                    #:history 'dired)
                                  (compile/ask-command #f)))
                            "Run a compile command in the background into *compilation* (C-u asks for the directory)"
                            "Project & Build"
                            '("Directory (only with a prefix argument)"
                              "Shell command"
                              "Save modified buffers? (y/n, only if any)"))
      (bred/define-command! "recompile"
                            bred/recompile!
                            "Run the last compile command again in its directory"
                            "Project & Build"
                            '("Shell command (only without a previous one)" "Save modified buffers? (y/n, only if any)"))
      (bred/define-command! "compile-kill" bred/compile-kill! "Kill the running compile" "Project & Build")
      (for-each (lambda (b) (bred/bind-key! (car b) (cdr b)))
                '(("C-c c" . "recompile") ("F7" . "recompile") ("C-c C" . "compile") ("S-F7" . "compile")
                  ("C-c C-k" . "compile-kill"))))))
