(define-library (bred shell)
  (export bred/install-shell!
          bred/shell!
          bred/async-shell-command!
          bred/shell-interrupt!)
  (import (scheme base)
          (scheme char)
          (scheme process-context)
          (bred core)
          (bred text))
  (begin
    (define (bred/install-shell!)
      (let ((keys (bred/make-keymap)))
        (bred/keymap-set! keys "RET" "shell-send-input")
        (bred/keymap-set! keys "M-p" "shell-previous-input")
        (bred/keymap-set! keys "M-n" "shell-next-input")
        (bred/keymap-set! keys "C-a" "shell-beginning-of-line")
        (bred/keymap-set! keys "Backspace" "shell-delete-backward")
        (bred/keymap-set! keys "Delete" "shell-delete-forward")
        (bred/keymap-set! keys "C-d" "shell-delete-forward")
        (bred/keymap-set! keys "C-c C-c" "shell-interrupt")
        (bred/define-mode! "Interactive Shell" #:keymap keys))
      (let ((keys (bred/make-keymap)))
        (bred/keymap-set! keys "RET" "shell-visit-location")
        (bred/keymap-set! keys "C-c C-c" "shell-interrupt")
        (bred/define-mode! "Async Shell" #:keymap keys))
      (bred/define-command! "shell" bred/shell! "Open interactive non-blocking *shell* buffer" "Project & Build")
      (bred/define-command! "async-shell-command" bred/async-shell-command!
                            "Run async command streaming into *async-shell*" "Project & Build" '("Shell command"))
      (bred/define-command! "shell-interrupt" bred/shell-interrupt!
                            "Send SIGINT to running *shell* process group" "Project & Build")
      (bred/define-command! "shell-send-input" send-input! "Run the command after the *shell* prompt" "Project & Build")
      (bred/define-command! "shell-previous-input" (lambda () (history! -1)) "Recall the previous *shell* command"
                            "Project & Build")
      (bred/define-command! "shell-next-input" (lambda () (history! 1)) "Recall the next *shell* command"
                            "Project & Build")
      (bred/define-command! "shell-beginning-of-line" beginning-of-line!
                            "Move to the start of the line, or of the input on the prompt line" "Project & Build")
      (bred/define-command! "shell-delete-backward" (lambda () (unless (before-prompt? #t) (bred/exec-command! "backward-delete-char")))
                            "Delete the character before point, but not the prompt" "Project & Build")
      (bred/define-command! "shell-delete-forward" (lambda () (unless (before-prompt? #f) (bred/exec-command! "delete-char")))
                            "Delete the character after point, but not the prompt" "Project & Build")
      (bred/define-command! "shell-visit-location" visit-location!
                            "Visit the file:line location on the current line" "Project & Build"))

    ;; Per buffer name: (process . directory). The *shell* prompt is (line . col), col in bytes.
    (define processes '())
    (define prompt (cons 1 0))
    (define cwd #f)
    (define history '())
    (define history-pos #f)
    (define draft "")

    (define (process-of name) (let ((p (assoc name processes))) (and p (bred/process-alive? (cadr p)) (cadr p))))
    (define (dir-of name) (let ((p (assoc name processes))) (if p (cddr p) (shell-cwd))))

    (define (forget! name)
      (let ((handle (process-of name)))
        (when handle (bred/process-kill! handle)))
      (set! processes (let drop ((ps processes)) (cond ((null? ps) '())
                                                       ((string=? (caar ps) name) (cdr ps))
                                                       (else (cons (car ps) (drop (cdr ps))))))))

    (define (shell-cwd)
      (unless cwd (set! cwd (bred/expand-file-name ".")))
      cwd)

    (define (end-of name)
      (let ((line (bred/line-count name)))
        (cons line (byte-length (bred/range-text line 0 line 1000000000 name)))))

    (define (append! name text)
      (bred/append-to-buffer! name text)
      (when (string=? name "*shell*") (set! prompt (end-of name))))

    (define (input-text)
      (let ((end (end-of "*shell*")))
        (bred/range-text (car prompt) (cdr prompt) (car end) (cdr end) "*shell*")))

    (define (replace-input! text)
      (let ((end (end-of "*shell*")))
        (bred/replace-range! (car prompt) (cdr prompt) (car end) (cdr end) text)
        (let ((end (end-of "*shell*"))) (bred/set-point! (car end) (cdr end)))))

    (define (before-prompt? inclusive?)
      (and (string=? (bred/buffer-name) "*shell*")
           (let ((line (bred/point-line)) (col (bred/point-col)))
             (or (< line (car prompt))
                 (and (= line (car prompt)) (if inclusive? (<= col (cdr prompt)) (< col (cdr prompt))))))))

    (define (bred/shell!)
      (unless (member "*shell*" (bred/buffer-list))
        (bred/create-special-buffer! "*shell*" "Interactive Shell" #:writable #t
          #:revert (lambda ()
                     (bred/set-buffer-text! (string-append "# *shell* (" (shell-cwd)
                                                           ") - RET run, C-c C-c interrupt, M-p/M-n history\n$ ")
                                            #t)))
        (set! prompt (cons 2 2)))
      (bred/switch-buffer! "*shell*")
      (bred/add-hook! "kill-buffer-hook" forget! #t)
      (let ((end (end-of "*shell*"))) (bred/set-point! (car end) (cdr end)))
      (set! history-pos #f)
      (bred/message! "Shell ready (*shell*)"))

    (define (beginning-of-line!)
      (if (and (string=? (bred/buffer-name) "*shell*") (= (bred/point-line) (car prompt)))
          (bred/set-point! (car prompt) (cdr prompt))
          (bred/exec-command! "move-beginning-of-line")))

    (define (history! step)
      (unless (null? history)
        (cond ((and (< step 0) (not history-pos))
               (set! draft (input-text))
               (set! history-pos (- (length history) 1))
               (replace-input! (list-ref history history-pos)))
              ((< step 0)
               (set! history-pos (max 0 (- history-pos 1)))
               (replace-input! (list-ref history history-pos)))
              ((not history-pos) #f)
              ((< (+ history-pos 1) (length history))
               (set! history-pos (+ history-pos 1))
               (replace-input! (list-ref history history-pos)))
              (else
               (set! history-pos #f)
               (replace-input! draft)))))

    (define (prompt-tail!)
      (let ((end (end-of "*shell*")))
        (append! "*shell*" (if (= (cdr end) 0) "$ " "\n$ "))))

    (define (cd! arg)
      (let* ((home (or (get-environment-variable "HOME") "."))
             (target (bred/expand-file-name (if (string=? arg "") home arg) (shell-cwd))))
        (if (bred/directory-files target)
            (begin (set! cwd target) (append! "*shell*" "\n$ "))
            (append! "*shell*" (string-append "\ncd: " arg ": No such directory\n$ ")))))

    (define (send-input!)
      (let ((handle (process-of "*shell*"))
            (line (bred/point-line)))
        (cond
          ((and (< line (car prompt)) (bred/jump-to-location! (bred/range-text line 0 line 1000000000) (shell-cwd))) #t)
          (handle
           (bred/process-send! handle (string-append (input-text) "\n"))
           (append! "*shell*" "\n"))
          (else
           (let ((command (string-trim (input-text))))
             (let ((end (end-of "*shell*"))) (bred/set-point! (car end) (cdr end)))
             (cond
               ((string=? command "") (append! "*shell*" "\n$ "))
               (else
                (set! history (append history (list command)))
                (set! history-pos #f)
                (let ((cd (regex-cd command)))
                  (if cd
                      (cd! cd)
                      (begin
                        (append! "*shell*" "\n")
                        (unless (start! "*shell*" command (shell-cwd) #t
                                        (lambda (code)
                                          (prompt-tail!)
                                          (unless (= code 0)
                                            (bred/message! (string-append "Process exited (" (number->string code) ")")))))
                          (append! "*shell*" "[Failed to spawn command]\n$ ")))))))))))
      (when (string=? (bred/buffer-name) "*shell*") (bred/mark-clean!)))

    ; The argument of a cd command, "" for a bare cd, or #f for any other command.
    (define (regex-cd command)
      (cond ((string=? command "cd") "")
            ((string-prefix? "cd " command) (string-trim (substring command 3 (string-length command))))
            (else #f)))

    ; Runs command with /bin/sh in dir, streaming its output into the buffer: the handle, or #f.
    (define (start! name command dir interactive? on-exit)
      (forget! name)
      (let ((handle (guard (e (#t #f))
                      (bred/process-start (list "/bin/sh" "-c" command)
                        #:cwd dir
                        #:on-output (lambda (text) (when (member name (bred/buffer-list)) (append! name text)))
                        #:on-exit (lambda (code) (when (member name (bred/buffer-list)) (on-exit code)))))))
        (when handle
          (unless interactive? (bred/process-close-stdin! handle))
          (set! processes (cons (cons name (cons handle dir)) processes)))
        handle))

    (define (bred/async-shell-command! . command)
      (if (null? command)
          (bred/read-string "Async shell command: " bred/async-shell-command! #:history 'shell-command)
          (let* ((command (car command))
                 (root (bred/project-root))
                 (dir (if (string=? root "") (shell-cwd) root)))
            (if (string=? (string-trim command) "")
                (fail! "Shell command is empty")
                (begin
                  (forget! "*async-shell*")
                  (bred/create-special-buffer! "*async-shell*" "Async Shell"
                    #:revert (lambda () (bred/set-buffer-text! (string-append "# *async-shell* (" dir "): " command "\n") #t)))
                  (bred/switch-buffer! "*async-shell*")
                  (bred/add-hook! "kill-buffer-hook" forget! #t)
                  (if (start! "*async-shell*" command dir #f
                              (lambda (code)
                                (append! "*async-shell*"
                                         (string-append "\n[Async shell finished (exit " (number->string code) ")]\n"))))
                      (bred/message! (string-append "Async: " command))
                      (begin (append! "*async-shell*" "[Failed to start command]\n") (fail! "Failed to start command"))))))))

    (define (visit-location!)
      (let ((line (bred/point-line)))
        (unless (bred/jump-to-location! (bred/range-text line 0 line 1000000000) (dir-of (bred/buffer-name)))
          (fail! "No location on this line"))))

    (define (bred/shell-interrupt!)
      (let* ((name (bred/buffer-name))
             (handle (process-of name)))
        (if (not handle)
            (fail! "No active shell process in buffer")
            (begin
              (bred/process-interrupt! handle)
              (append! name "\n^C\n")
              (bred/message! "Sent SIGINT to process group")))))))
