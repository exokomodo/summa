(define-library (bred make)
  (export bred/install-make!
          bred/make-parse
          bred/make-find-makefile
          bred/make-targets
          bred/make-command
          bred/make-run!
          bred/make-set-compile!
          bred/make-set-var!
          bred/make-toggle-var!
          bred/make-clear-vars!
          bred/make-vars
          bred/make-pick!)
  (import (scheme base)
          (scheme char)
          (scheme cxr)
          (scheme file)
          (summa regex)
          (bred core)
          (bred text)
          (bred compile))
  (begin
    (define (bred/install-make!)
      (bred/define-command! "make-run" (lambda () (bred/make-pick! "all" #f))
                            "Pick and run a Makefile target as a task" "Project & Build")
      (bred/define-command! "make-run-phony" (lambda () (bred/make-pick! "phony" #f))
                            "Pick and run a .PHONY Makefile target" "Project & Build")
      (bred/define-command! "make-run-non-phony" (lambda () (bred/make-pick! "file" #f))
                            "Pick and run a non-phony (file) Makefile target" "Project & Build")
      (bred/define-command! "make-set-compile" (lambda () (bred/make-pick! "all" #t))
                            "Pick a Makefile target as the active compile command" "Project & Build"
                            '("Make target (fuzzy)"))
      (bred/define-command! "make-set-var"
                            (lambda () (bred/read-string "Make var (VAR=value, or VAR= to unset): " bred/make-set-var!))
                            "Set or unset a Make variable override (VAR=value or VAR=)" "Project & Build"
                            '("VAR=value"))
      (bred/define-command! "make-clear-vars" bred/make-clear-vars! "Clear all Make variable overrides"
                            "Project & Build")
      (bred/define-command! "make-list-vars" list-vars! "List configured Make variable overrides"
                            "Project & Build"))

    ;; ── Parser ───────────────────────────────────────────────────────────────

    (define directives
      "^(?:ifeq|ifneq|ifdef|ifndef|else|endif|include|-include|sinclude|export|unexport|vpath|override|private|undefine)(?:[ \t(]|$)")

    (define (odd-backslashes? s) (odd? (byte-length (car (regex-find "\\\\*$" s)))))

    (define (drop-last s) (substring s 0 (- (string-length s) 1)))

    ; s with every $(...) and ${...} turned into @ of the same length, so operators inside are not seen.
    ; Per-character, which is fine for one logical line.
    (define (mask s)
      (let loop ((cs (string->list s)) (depth 0) (acc '()))
        (cond ((null? cs) (list->string (reverse acc)))
              ((and (char=? (car cs) #\$) (pair? (cdr cs)) (memv (cadr cs) '(#\( #\{)))
               (loop (cddr cs) (+ depth 1) (cons #\@ (cons #\@ acc))))
              ((and (> depth 0) (memv (car cs) '(#\) #\})))
               (loop (cdr cs) (- depth 1) (cons #\@ acc)))
              (else (loop (cdr cs) depth (cons (if (> depth 0) #\@ (car cs)) acc))))))

    (define (valid-target? name)
      (and (< (byte-length name) 128)
           (not (regex-match? "^\\.(?:[^/]|$)|[\\x00-\\x20\\x7f%$()=;,'\"`*?]" name))))

    ; The targets of a Makefile's text, in order: vectors #(name phony? line).
    (define (bred/make-parse text)
      (let ((lines (text-lines (regex-replace-all "\r\n" text "\n")))
            (targets '()))
        (define (record! names line phony? rule?)
          (for-each
            (lambda (name)
              (when (valid-target? name)
                (let ((t (let find ((ts targets)) (cond ((null? ts) #f)
                                                        ((string=? (vector-ref (car ts) 0) name) (car ts))
                                                        (else (find (cdr ts)))))))
                  (cond ((not t) (set! targets (cons (vector name phony? line rule?) targets)))
                        (else (when phony? (vector-set! t 1 #t))
                              (when (and rule? (not (vector-ref t 3)))
                                (vector-set! t 2 line)
                                (vector-set! t 3 #t)))))))
            (map car (regex-find-all "[^ \t;]+" (car (regex-find "^[^;]*" names))))))
        (let loop ((i 0) (defines 0))
          (when (< i (vector-length lines))
            (let ((line (vector-ref lines i)))
              (cond
                ((string-prefix? "\t" line)
                 (let skip ((j i)) ; a recipe, with its continuations
                   (if (and (odd-backslashes? (vector-ref lines j)) (< (+ j 1) (vector-length lines)))
                       (skip (+ j 1))
                       (loop (+ j 1) defines))))
                ((regex-match? "^[ \t]*#" line) (loop (+ i 1) defines))
                (else
                 (let join ((j i) (logical line))
                   (if (and (odd-backslashes? logical) (< (+ j 1) (vector-length lines)))
                       (join (+ j 1) (string-append (drop-last logical) " "
                                                    (string-trim (vector-ref lines (+ j 1)))))
                       (let ((s (string-trim logical))
                             (next (+ j 1))
                             (define? (lambda (s) (regex-match? "^(?:(?:override|export|private)[ \t]+)?define[ \t]" s))))
                         (cond
                           ((string=? s "") (loop next defines))
                           ((regex-match? "^endef(?:[ \t#]|$)" s) (loop next (max 0 (- defines 1))))
                           ((> defines 0) (loop next (if (define? s) (+ defines 1) defines)))
                           ((define? s) (loop next 1))
                           (else
                            (let* ((masked (mask s))
                                   (cut (car (regex-find "^(?:[^#\\\\]|\\\\.)*" masked)))
                                   (s (string-trim (substring s 0 (string-length cut))))
                                   (masked (string-trim (substring masked 0 (string-length cut))))
                                   (op (regex-find "^([^=:!?+]*?)([!?+]?=|:{1,3}=|::?)" masked)))
                              (when (and (not (string=? s "")) (not (regex-match? directives s)) op
                                         (string-prefix? ":" (caddr op)) (not (string-suffix? "=" (caddr op))))
                                (let* ((lhs (string-trim (substring s 0 (string-length (cadr op)))))
                                       (rest (substring s (string-length (car op)) (string-length s)))
                                       (masked-rest (substring masked (string-length (car op)) (string-length masked))))
                                  (cond ((string=? lhs ".PHONY") (record! rest (+ i 1) #t #f))
                                        ((regex-match? "^[^;]*=" masked-rest) #f) ; target: VAR = value
                                        (else (record! lhs (+ i 1) #f #t)))))
                              (loop next defines))))))))))))
        (reverse (map (lambda (t) (vector (vector-ref t 0) (vector-ref t 1) (vector-ref t 2))) targets))))

    ;; ── Discovery ────────────────────────────────────────────────────────────

    (define (parent dir)
      (let ((m (regex-find "^(.*)/[^/]*$" dir)))
        (if (or (not m) (string=? (cadr m) "")) "/" (cadr m))))

    (define (directory? path) (and (not (string=? path "")) (bred/directory-files path) #t))

    ; The Makefile in dir, preferring GNUmakefile, then makefile, then Makefile.
    (define (makefile-in dir)
      (let ((names (or (bred/directory-files dir) '())))
        (let loop ((cands '("GNUmakefile" "makefile" "Makefile")))
          (cond ((null? cands) #f)
                ((member (car cands) names)
                 (let ((path (string-append (if (string=? dir "/") "" dir) "/" (car cands))))
                   (if (directory? path) (loop (cdr cands)) path)))
                (else (loop (cdr cands)))))))

    (define (marker? dir)
      (let ((names (or (bred/directory-files dir) '())))
        (let loop ((ms '(".git" "MODULE.bazel" "WORKSPACE.bazel" "WORKSPACE" "Cargo.toml" "package.json" ".bred-project")))
          (and (pair? ms) (or (member (car ms) names) (loop (cdr ms)))))))

    (define (within? dir root)
      (or (string=? dir root) (string=? root "/") (string-prefix? (string-append root "/") dir)))

    (define (buffer-dir)
      (let ((path (bred/buffer-path)))
        (and (not (string=? path ""))
             (let ((path (bred/expand-file-name path)))
               (if (directory? path) path (parent path))))))

    ; The Makefile for dir, or for the active buffer: a file path, or #f. Walks up from the buffer's directory
    ; to the project root, or without one to a directory that marks some other kind of project.
    (define (bred/make-find-makefile . dir)
      (if (and (pair? dir) (string? (car dir)) (not (string=? (car dir) "")))
          (let ((d (bred/expand-file-name (car dir))))
            (makefile-in (if (or (directory? d) (not (file-exists? d))) d (parent d))))
          (let* ((root (bred/project-root))
                 (start (buffer-dir))
                 (inside? (and start (not (string=? root "")) (within? start root))))
            (or (and start
                     (let walk ((d start))
                       (or (makefile-in d)
                           (and (not (string=? d "/"))
                                (if inside? (not (string=? d root)) (not (marker? d)))
                                (walk (parent d))))))
                (and (not (string=? root "")) (makefile-in root))
                (let ((transient (bred/project-transient-dir)))
                  (and (not (string=? transient "")) (makefile-in transient)))))))

    ;; ── Variables and commands ───────────────────────────────────────────────

    ; Each entry: #(name value enabled?), in the order they were first set.
    (define vars '())

    (define (find-var name)
      (let loop ((vs vars)) (cond ((null? vs) #f) ((string=? (vector-ref (car vs) 0) name) (car vs)) (else (loop (cdr vs))))))

    (define (shell-quote s)
      (if (regex-match? "^[A-Za-z0-9_./:=+\\-@,%]+$" s) s (string-append "'" (regex-replace-all "'" s "'\\\\''") "'")))

    ; The shell command that runs target with the enabled overrides.
    (define (bred/make-command target)
      (string-join (append '("make")
                           (map (lambda (v) (shell-quote (string-append (vector-ref v 0) "=" (vector-ref v 1))))
                                (filter-enabled vars))
                           (if (string=? target "") '() (list (shell-quote target))))
                   " "))

    (define (filter-enabled vs) (cond ((null? vs) '()) ((vector-ref (car vs) 2) (cons (car vs) (filter-enabled (cdr vs)))) (else (filter-enabled (cdr vs)))))

    ; (name value) or one "NAME=value"; an empty or #f value unsets.
    (define (bred/make-set-var! name . value)
      (if (null? value)
          (let ((m (regex-find "^([^=]*)=(.*)$" (string-trim name))))
            (cond ((string=? (string-trim name) "") (fail! "Expected VAR=value"))
                  ((or (not m) (string=? (string-trim (cadr m)) "")) (fail! "Expected VAR=value (or VAR= to unset)"))
                  (else (bred/make-set-var! (string-trim (cadr m)) (caddr m)))))
          (let ((value (car value)))
            (cond ((not (regex-match? "^[A-Za-z0-9_.\\-]{1,63}$" name)) (fail! "Invalid Make variable name"))
                  ((or (not value) (string=? value ""))
                   (set! vars (let drop ((vs vars)) (cond ((null? vs) '())
                                                          ((string=? (vector-ref (car vs) 0) name) (cdr vs))
                                                          (else (cons (car vs) (drop (cdr vs)))))))
                   (bred/message! (string-append "Unset Make var: " name))
                   #t)
                  (else
                   (let ((v (find-var name)))
                     (if v
                         (begin (vector-set! v 1 value) (vector-set! v 2 #t))
                         (set! vars (append vars (list (vector name value #t))))))
                   (bred/message! (string-append "Make var set: " name "=" value))
                   #t)))))

    (define (bred/make-toggle-var! name . on)
      (let ((v (find-var name)))
        (and v
             (begin
               (vector-set! v 2 (if (pair? on) (and (car on) #t) (not (vector-ref v 2))))
               (bred/message! (string-append "Make var " name (if (vector-ref v 2) " enabled" " disabled")))
               #t))))

    (define (bred/make-clear-vars!)
      (set! vars '())
      (bred/message! "Cleared all Make variable overrides")
      #t)

    (define (bred/make-vars)
      (map (lambda (v) (list (cons 'name (vector-ref v 0)) (cons 'value (vector-ref v 1)) (cons 'enabled (vector-ref v 2))))
           vars))

    (define (list-vars!)
      (if (null? vars)
          (bred/message! "No Make variable overrides configured")
          (begin
            (bred/show-help!
              (string-append "Make Variable Overrides\n=======================\n\n"
                             (apply string-append
                                    (map (lambda (v) (string-append "  [" (if (vector-ref v 2) "on " "off") "] "
                                                                    (vector-ref v 0) "=" (vector-ref v 1) "\n"))
                                         vars))
                             "\nCommand preview:\n  " (bred/make-command "<target>") "\n"))
            (bred/message! (string-append (number->string (length vars)) " Make variable override(s)")))))

    (define (read-text path)
      (guard (e (#t #f)) (call-with-input-file path (lambda (port) (let ((s (read-string 4194305 port))) (if (eof-object? s) "" s))))))

    ; The targets of the Makefile for dir or the active buffer: alists of name, phony and line.
    ; filter is "all", "phony" or "file".
    (define (bred/make-targets . args)
      (let* ((filter (if (and (pair? args) (string? (car args))) (car args) "all"))
             (makefile (apply bred/make-find-makefile (if (pair? args) (cdr args) '())))
             (text (and makefile (read-text makefile))))
        (map (lambda (t) (list (cons 'name (vector-ref t 0)) (cons 'phony (vector-ref t 1)) (cons 'line (vector-ref t 2))))
             (keep filter (if text (bred/make-parse text) '())))))

    (define (keep filter targets)
      (cond ((null? targets) '())
            ((or (string=? filter "all") (eq? (vector-ref (car targets) 1) (string=? filter "phony")))
             (cons (car targets) (keep filter (cdr targets))))
            (else (keep filter (cdr targets)))))

    (define (make-dir dir)
      (let ((makefile (bred/make-find-makefile dir)))
        (or (and makefile (parent makefile))
            (and (string? dir) (directory? dir) (bred/expand-file-name dir))
            (begin (fail! "No Makefile found") #f))))

    (define (bred/make-run! target . args)
      (let ((dir (make-dir (and (pair? args) (pair? (cdr args)) (cadr args)))))
        (and dir (bred/compile! (bred/make-command target) dir (and (pair? args) (car args) #t)))))

    (define (bred/make-set-compile! target . dir)
      (let ((dir (make-dir (and (pair? dir) (car dir)))))
        (and dir (bred/set-compile-command! (bred/make-command target) dir))))

    ;; ── Picker ───────────────────────────────────────────────────────────────

    (define filters '("all" "phony" "file"))
    (define filter-labels '(("all" . "All") ("phony" . "Phony") ("file" . "Non-Phony")))

    ; Prompts for a target of the active buffer's Makefile and runs it, or with compile? makes it the compile
    ; command. C-t or M-f cycles the filter and M-RET sets the compile command from a run picker.
    (define (bred/make-pick! filter compile? . input)
      (let* ((makefile (bred/make-find-makefile))
             (text (and makefile (read-text makefile)))
             (all (if text (bred/make-parse text) '())))
        (cond
          ((not makefile) (fail! "No Makefile found"))
          ((null? all) (fail! "No targets found in Makefile"))
          (else
           (let* ((dir (parent makefile))
                  (entries (map (lambda (t)
                                  (cons (string-append (vector-ref t 0) (if (vector-ref t 1) " [phony] L" " [file] L")
                                                       (number->string (vector-ref t 2)))
                                        (vector-ref t 0)))
                                (keep filter all)))
                  (target (lambda (label) (let ((e (and label (assoc label entries)))) (and e (cdr e)))))
                  (finish (lambda (label set?)
                            (let ((name (target label)))
                              (cond ((not name) (fail! "No matching Make target"))
                                    (set? (bred/make-set-compile! name dir))
                                    (else (bred/make-run! name #f dir))))))
                  (cycle (lambda (label typed)
                           (bred/make-pick! (cadr (append (member filter filters) filters)) compile? typed))))
             (bred/completing-read
               (string-append (if compile? "Make set-compile [" "Make target [") (cdr (assoc filter filter-labels))
                              (if compile? "] (C-t filter): " "] (C-t filter, M-RET compile): "))
               entries
               (lambda (label) (finish label compile?))
               #:fuzzy #t
               #:initial (if (pair? input) (car input) "")
               #:keys (if compile?
                          (list (cons "C-t" cycle) (cons "M-f" cycle))
                          (list (cons "C-t" cycle) (cons "M-f" cycle)
                                (cons "M-RET" (lambda (label typed) (finish label #t)))))))))))))
