; Bred project commands: dired, grep, project-find-file, and the transient project directory. Compile lives in
; (bred compile) and occur in (bred occur). Locations that grep, compile, and occur list share (bred results):
; RET visits one, and next-error and previous-error step through the latest list.

(import (only (summa path) path-join path-clean path-dirname path-abs?))
(import (scheme sort))
(import (scheme bitwise))
(import (bred results) (bred compile))

(bred/install-results!)
(bred/install-compile!)
(bred/define-mode! "Grep" #:parent "Results")

; ── Shared helpers ──────────────────────────────────────────────────────────

(define (project/nonempty s) (and (string? s) (not (string=? s "")) s))

(define (project/split-lines text)
  (let loop ((i 0) (start 0) (acc '()))
    (cond
      ((= i (string-length text)) (reverse (if (< start i) (cons (substring text start i) acc) acc)))
      ((char=? (string-ref text i) #\newline) (loop (+ i 1) (+ i 1) (cons (substring text start i) acc)))
      (else (loop (+ i 1) start acc)))))

(define (project/take xs n)
  (if (or (null? xs) (= n 0)) '() (cons (car xs) (project/take (cdr xs) (- n 1)))))

; ── Dired ───────────────────────────────────────────────────────────────────

(define (dired/buffer-name dir)
  (let ((n (string-length dir)))
    (string-append "*dired: " (if (> n 52) (string-append "..." (substring dir (- n 49) n)) dir) "*")))

(define (dired/field e key) (cdr (assq key e)))

(define (dired/mode-string e)
  (let ((mode (dired/field e 'mode)))
    (list->string
      (cons (cond ((dired/field e 'symlink?) #\l) ((dired/field e 'directory?) #\d) (else #\-))
            (let loop ((bit 8) (acc '()))
              (if (< bit 0)
                  (reverse acc)
                  (loop (- bit 1)
                        (cons (if (= 0 (bitwise-and mode (arithmetic-shift 1 bit)))
                                  #\-
                                  (string-ref "xwr" (modulo bit 3)))
                              acc))))))))

(define (dired/pad-left s width)
  (if (>= (string-length s) width) s (string-append (make-string (- width (string-length s)) #\space) s)))

(define (dired/line e)
  (let ((dir? (dired/field e 'directory?)))
    (string-append "  " (dired/mode-string e)
                   (if dir? "  [dir]   " "  [file]  ")
                   (dired/pad-left (if dir? "-" (number->string (dired/field e 'size))) 10)
                   "  " (dired/field e 'name) (if dir? "/" ""))))

(define (dired/sorted-entries dir)
  (list-sort (lambda (a b)
               (let ((da (dired/field a 'directory?)) (db (dired/field b 'directory?)))
                 (if (eq? da db)
                     (string<? (dired/field a 'name) (dired/field b 'name))
                     da)))
             (let loop ((names (dired/names dir)) (acc '()))
               (if (null? names)
                   acc
                   (let ((attrs (bred/file-attributes (path-join dir (car names))))) ; #f once it is gone
                     (loop (cdr names) (if attrs (cons (cons (cons 'name (car names)) attrs) acc) acc)))))))

; The names in `dir`, or an error when it cannot be listed.
(define (dired/names dir)
  (or (bred/directory-files dir) (error (string-append "Not a readable directory: " dir))))

(define (dired/fill! dir)
  (let* ((entries (dired/sorted-entries dir))
         (n (length entries)))
    (bred/buffer-local-set! 'dired-dir dir)
    (bred/buffer-local-set! 'dired-entries (list->vector entries))
    (bred/set-buffer-text!
      (apply string-append
             "; " (dired/buffer-name dir) "  (n/p move, RET open, ^ up, g refresh, + mkdir, D delete, q quit)\n"
             "; Directory: " dir "  (" (number->string n) (if (= n 1) " entry" " entries") ")\n"
             (map (lambda (e) (string-append (dired/line e) "\n")) entries)))))

; Lists `dir` in a Dired buffer and makes it the transient project directory.
(define (bred/dired dir)
  (let* ((dir (bred/absolute-directory dir))
         (name (dired/buffer-name dir)))
    (dired/names dir) ; raises before a buffer exists
    (bred/create-special-buffer! name "Dired" #:revert (lambda () (dired/fill! dir)))
    (bred/switch-buffer! name)
    (if (< (bred/point-line) 3) (bred/goto-line! 3))
    (bred/project-set-transient-dir! dir)
    (bred/message! (string-append "Dired: " dir))))

(define (dired/entry-at-point)
  (let ((entries (bred/buffer-local-ref 'dired-entries))
        (i (- (bred/point-line) 3)))
    (and entries (>= i 0) (< i (vector-length entries)) (vector-ref entries i))))

(define (dired/path e) (path-join (bred/buffer-local-ref 'dired-dir) (dired/field e 'name)))

(define (dired/with-entry proc)
  (let ((e (dired/entry-at-point)))
    (if e (proc e) (bred/bell! "No entry at point"))))

(define (dired/move! delta)
  (let ((entries (bred/buffer-local-ref 'dired-entries #())))
    (bred/goto-line! (max 3 (min (+ 2 (vector-length entries)) (+ (bred/point-line) delta))))))

(define (dired/find-file!)
  (dired/with-entry
    (lambda (e)
      (if (dired/field e 'directory?) (bred/dired (dired/path e)) (bred/find-file! (dired/path e))))))

(define (dired/up-directory!)
  (let ((dir (bred/buffer-local-ref 'dired-dir)))
    (when dir (bred/dired (path-dirname dir)))))

(define (dired/create-directory!)
  (let ((dir (bred/buffer-local-ref 'dired-dir))
        (name (bred/buffer-name)))
    (bred/read-string "Create directory: "
      (lambda (input)
        (if (string=? input "")
            (bred/bell! "Directory name is empty")
            (let ((target (if (path-abs? input) (path-clean input) (path-join dir input))))
              (if (bred/make-directory! target)
                  (begin (bred/revert-buffer! name)
                         (bred/message! (string-append "Created directory " target)))
                  (bred/bell! (string-append "mkdir failed: " target)))))))))

(define (dired/delete!)
  (dired/with-entry
    (lambda (e)
      (let ((target (dired/path e))
            (name (bred/buffer-name)))
        (bred/y-or-n? (string-append "Delete " (dired/field e 'name) "? ")
          (lambda (yes)
            (cond
              ((not yes) (bred/message! "Delete canceled"))
              ((bred/delete-file! target)
               (bred/revert-buffer! name)
               (bred/message! (string-append "Deleted " target)))
              (else (bred/bell! (string-append "Delete failed: " target))))))))))

(bred/define-command! "dired-next-line" (lambda () (dired/move! 1)) "Move to the next Dired entry" "Buffers & Files")
(bred/define-command! "dired-previous-line" (lambda () (dired/move! -1)) "Move to the previous Dired entry" "Buffers & Files")
(bred/define-command! "dired-find-file" dired/find-file! "Open the Dired entry at point" "Buffers & Files")
(bred/define-command! "dired-up-directory" dired/up-directory! "List the parent directory" "Buffers & Files")
(bred/define-command! "dired-create-directory"
                      dired/create-directory!
                      "Create a directory under the listed one"
                      "Buffers & Files"
                      '("Create directory"))
(bred/define-command! "dired-delete"
                      dired/delete!
                      "Delete the Dired entry at point, after asking"
                      "Buffers & Files"
                      '("Delete? (y/n)"))

(define dired-keys (bred/make-keymap))
(for-each (lambda (kv) (bred/keymap-set! dired-keys (car kv) (cdr kv)))
          '(("n" . "dired-next-line") ("DOWN" . "dired-next-line")
            ("p" . "dired-previous-line") ("UP" . "dired-previous-line")
            ("RET" . "dired-find-file")
            ("^" . "dired-up-directory") ("S-6" . "dired-up-directory")
            ("g" . "revert-buffer")
            ("+" . "dired-create-directory") ("S-=" . "dired-create-directory")
            ("D" . "dired-delete")))
(bred/define-mode! "Dired" #:keymap dired-keys)
(bred/define-highlighter! "Dired"
  '(("^;.*" comment)
    ("\\S+/$" type)
    ("\\[dir\\]" keyword)))

(bred/define-command! "dired"
                      (lambda ()
                        (bred/read-file-name "Dired (directory): "
                          (lambda (dir) (bred/dired (if (string=? dir "") (bred/default-directory) dir)))
                          #:initial (bred/default-directory)
                          #:history 'dired))
                      "Browse a directory in a Dired buffer"
                      "Buffers & Files"
                      '("Directory"))

; ── Project files and the transient directory ───────────────────────────────

(define (project/find-file)
  (let* ((root (bred/project-root))
         (files (bred/project-files root)))
    (bred/completing-read "Find file in project: " files
      (lambda (choice)
        (if (member choice files)
            (bred/find-file! (path-join root choice))
            (bred/bell! (string-append "No matching project file: " choice))))
      #:fuzzy #t
      #:history 'project-file)))

(bred/define-command! "project-find-file"
                      project/find-file
                      "Fuzzy find a file in the project root"
                      "Project & Build"
                      '("Project file (fuzzy)"))

(bred/define-command! "project-set-transient-dir"
                      (lambda ()
                        (bred/read-file-name "Transient project dir: "
                          (lambda (dir)
                            (if (string=? dir "")
                                (bred/bell! "Invalid directory path")
                                (bred/project-set-transient-dir! dir)))
                          #:initial (bred/default-directory)
                          #:history 'dired))
                      "Set a soft transient project directory for buffers"
                      "Project & Build"
                      '("Directory"))
(bred/define-command! "project-clear-transient-dir"
                      bred/project-clear-transient-dir!
                      "Clear the soft transient project directory"
                      "Project & Build")

; ── Grep ────────────────────────────────────────────────────────────────────

(define grep/max-matches 2000)
(define grep/batch 256) ; files per grep run, to stay under the argument limit

(define (grep/has-upper? s)
  (let loop ((cs (string->list s)))
    (and (pair? cs) (or (char-upper-case? (car cs)) (loop (cdr cs))))))

; "file:line:text" from grep -nH, or #f.
(define (grep/parse line)
  (let ((n (string-length line)))
    (let find ((i 0))
      (cond
        ((>= i n) #f)
        ((char=? (string-ref line i) #\:)
         (let digits ((j (+ i 1)))
           (cond
             ((and (< j n) (char-numeric? (string-ref line j))) (digits (+ j 1)))
             ((and (< j n) (> j (+ i 1)) (char=? (string-ref line j) #\:))
              (list (substring line 0 i) (string->number (substring line (+ i 1) j)) (substring line (+ j 1) n)))
             (else (find (+ i 1))))))
        (else (find (+ i 1)))))))

(define (grep/run root query regexp?)
  (let ((flags (append (list "grep" "-nIH" (if regexp? "-E" "-F"))
                       (if (grep/has-upper? query) '() '("-i"))
                       (list "-e" query "--"))))
    (let loop ((files (bred/project-files root)) (acc '()) (count 0))
      (if (or (null? files) (>= count grep/max-matches))
          (reverse acc)
          (let* ((batch (project/take files grep/batch))
                 (r (bred/process-run (append flags batch) #:cwd root))
                 (code (cdr (assq 'exit r))))
            (when (> code 1)
              (error (let ((msg (cdr (assq 'stderr r))))
                       (if (string=? msg "") "grep failed" (car (project/split-lines msg))))))
            (let add ((lines (project/split-lines (cdr (assq 'stdout r)))) (acc acc) (count count))
              (let ((hit (and (pair? lines) (< count grep/max-matches) (grep/parse (car lines)))))
                (cond
                  ((or (null? lines) (>= count grep/max-matches))
                   (loop (list-tail files (length batch)) acc count))
                  ((not hit) (add (cdr lines) acc count))
                  (else
                   (let* ((text (caddr hit))
                          (shown (if (> (string-length text) 512) (substring text 0 512) text)))
                     (add (cdr lines)
                          (cons (list (string-append (car hit) ":" (number->string (cadr hit)) ":" shown)
                                      (path-join root (car hit)) (cadr hit) 0 #f)
                                acc)
                          (+ count 1))))))))))))

; Searches the files under `root` (default the project root) for `query`, a literal string or, with
; `regexp?`, an extended regexp. Lower-case queries ignore case.
(define (bred/grep! query . opts)
  (let ((regexp? (and (pair? opts) (car opts)))
        (root (if (and (> (length opts) 1) (project/nonempty (cadr opts)))
                  (bred/absolute-directory (cadr opts))
                  (bred/project-root))))
    (if (string=? query "")
        (bred/bell! "Grep query is empty")
        (begin
          (bred/results-show! "*grep*" "Grep"
            (lambda ()
              (list (list (string-append "; *grep* (" (if regexp? "regexp" "literal") ") - \"" query
                                         "\"  (RET/C-x ` jump, n/p step, g rerun, q quit)")
                          (string-append "; Root: " root))
                    (grep/run root query regexp?))))
          (bred/message! (string-append "Grep: " (number->string (bred/results-count "*grep*"))
                                        " match(es) for \"" query "\""))))))

(bred/define-command! "grep"
                      (lambda () (bred/read-string "Grep: " bred/grep! #:history 'grep))
                      "Search project files into the *grep* buffer"
                      "Project & Build"
                      '("Search text"))
(bred/define-command! "project-grep-regexp"
                      (lambda () (bred/read-string "Grep regexp: " (lambda (q) (bred/grep! q #t)) #:history 'grep))
                      "Search project files for a regexp into the *grep* buffer"
                      "Project & Build"
                      '("Search regexp"))

(bred/bind-key! "C-x d" "dired")
(bred/bind-key! "C-x p f" "project-find-file")
(bred/bind-key! "Cmd-p" "project-find-file")
