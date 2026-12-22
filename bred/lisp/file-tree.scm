; file-tree: a docked, NeoTree-style file explorer in *file-tree*, written against the public Scheme API.
; M-x file-tree toggles it. Keys and buttons call procedures by name, so reloading this file changes the running tree,
; and its state survives the reload.

(import (only (summa path) path-join path-clean path-dirname path-basename path-abs?))
(import (only (summa glob) gitignore-ignored?))
(import (scheme sort) (scheme file) (only (scheme list) remove))

(define-syntax file-tree/defvar
  (syntax-rules ()
    ((_ name init) (define name (guard (e (#t init)) name)))))

; ── Settings, for init files ─────────────────────────────────────────────────

(file-tree/defvar file-tree/side 'left)   ; edge it docks to: 'left, 'right, 'top, or 'bottom
(file-tree/defvar file-tree/width 32)     ; columns (lines when docked to the top or bottom)
(file-tree/defvar file-tree/icons 'ascii) ; 'nerd draws Nerd Font icons and guides

; ── State ────────────────────────────────────────────────────────────────────

(define file-tree/buffer "*file-tree*")
(file-tree/defvar file-tree/root "")             ; absolute, clean, no trailing slash
(file-tree/defvar file-tree/expanded '())        ; absolute paths of the expanded directories
(file-tree/defvar file-tree/show-hidden? #f)     ; dotfiles and .gitignore'd entries
(file-tree/defvar file-tree/rows (vector))       ; the entry on each line, from line 1

; An entry is #(path name depth dir? symlink? hidden?). Line 1 is the root, at depth 0.
(define (file-tree/path e) (vector-ref e 0))
(define (file-tree/depth e) (vector-ref e 2))
(define (file-tree/dir? e) (vector-ref e 3))
(define (file-tree/expanded? path) (and (member path file-tree/expanded) #t))

(define (file-tree/nonempty s) (and (string? s) (not (string=? s "")) s))
(define (file-tree/bytes s) (bytevector-length (string->utf8 s)))
(define (file-tree/under? path dir)
  (let ((prefix (if (string=? dir "/") "/" (string-append dir "/"))))
    (and (> (string-length path) (string-length prefix))
         (string=? (substring path 0 (string-length prefix)) prefix))))

; ── Listing ──────────────────────────────────────────────────────────────────

(define (file-tree/read-file path)
  (guard (e (#t #f))
    (call-with-input-file path (lambda (port) (let ((s (read-string 1048576 port))) (if (eof-object? s) "" s))))))

; ponytail: only the root's .gitignore, matched by (summa glob); nested .gitignore files and global excludes are not read.
(define (file-tree/ignored? rules path dir?)
  (and rules
       (file-tree/under? path file-tree/root)
       (gitignore-ignored? rules (substring path (+ (string-length file-tree/root) (if (string=? file-tree/root "/") 0 1))
                                            (string-length path))
                           dir?)))

; The entries of `dir` to show, directories first, each a vector as above.
(define (file-tree/entries dir depth rules)
  (let loop ((names (or (bred/directory-files dir) '())) (acc '()))
    (if (null? names)
        (list-sort (lambda (a b)
                     (if (eq? (file-tree/dir? a) (file-tree/dir? b))
                         (string<? (vector-ref a 1) (vector-ref b 1))
                         (file-tree/dir? a)))
                   acc)
        (let* ((name (car names))
               (path (path-join dir name))
               (attrs (bred/file-attributes path)) ; #f once it is gone
               (dir? (and attrs (cdr (assq 'directory? attrs))))
               (hidden? (or (char=? (string-ref name 0) #\.) (file-tree/ignored? rules path dir?))))
          (loop (cdr names)
                (if (and attrs (or file-tree/show-hidden? (not hidden?)))
                    (cons (vector path name depth dir? (cdr (assq 'symlink? attrs)) hidden?) acc)
                    acc))))))

; ── Drawing ──────────────────────────────────────────────────────────────────

(define (file-tree/glyph code ascii) (if (eq? file-tree/icons 'nerd) (string (integer->char code) #\space) ascii))

(define (file-tree/prefix e)
  (let ((guide (file-tree/glyph #x2502 "| ")))
    (apply string-append
           (append (vector->list (make-vector (if (> (file-tree/depth e) 1) (- (file-tree/depth e) 1) 0) guide))
                   (list (cond ((= (file-tree/depth e) 0) "")
                               ((not (file-tree/dir? e)) (file-tree/glyph #xf15b "  "))
                               ((file-tree/expanded? (file-tree/path e)) (file-tree/glyph #xf07c "v "))
                               (else (file-tree/glyph #xf07b "> "))))))))

(define (file-tree/face e)
  (cond ((vector-ref e 5) 'file-tree-hidden)
        ((vector-ref e 4) 'file-tree-symlink)
        ((file-tree/dir? e) 'file-tree-directory)
        (else 'file-tree-file)))

(define (file-tree/fill!)
  (let* ((rules (file-tree/read-file (path-join file-tree/root ".gitignore")))
         (root (vector file-tree/root (if (string=? file-tree/root "/") "" (path-basename file-tree/root)) 0 #t #f #f))
         (rows (let walk ((dir file-tree/root) (depth 1))
                 (apply append
                        (map (lambda (e)
                               (cons e (if (and (file-tree/dir? e) (file-tree/expanded? (file-tree/path e)))
                                           (walk (file-tree/path e) (+ depth 1))
                                           '())))
                             (file-tree/entries dir depth rules))))))
    (set! file-tree/rows (list->vector (cons root rows)))
    (bred/set-buffer-text!
      (apply string-append
             (map (lambda (e)
                    (string-append (file-tree/prefix e) (vector-ref e 1) (if (file-tree/dir? e) "/" "") "\n"))
                  (vector->list file-tree/rows))))
    (let loop ((line 1))
      (when (<= line (vector-length file-tree/rows))
        (let* ((e (vector-ref file-tree/rows (- line 1)))
               (col (file-tree/bytes (file-tree/prefix e))))
          (when (> col 0) (bred/put-text-property! line 0 line col 'face 'file-tree-guide))
          (bred/put-text-property! line col (+ line 1) 0 'face (file-tree/face e))
          (bred/add-button! line 0 #f (lambda () (file-tree/activate!)))
          (loop (+ line 1)))))
    (bred/set-header-line! file-tree/root)))

; ── Opening and moving ───────────────────────────────────────────────────────

(define (file-tree/window)
  (let loop ((ws (bred/window-list)))
    (cond ((null? ws) #f)
          ((equal? (bred/window-buffer (car ws)) file-tree/buffer) (car ws))
          (else (loop (cdr ws))))))

; Opens the sidebar rooted at `dir`, else at the root it had, the project root, or the working directory.
(define (file-tree! . dir)
  (cond ((pair? dir) (set! file-tree/root (bred/absolute-directory (car dir))))
        ((string=? file-tree/root "")
         (set! file-tree/root (path-clean (or (file-tree/nonempty (bred/project-root)) (bred/expand-file-name "."))))))
  (bred/create-special-buffer! file-tree/buffer "File-Tree" #:revert (lambda () (file-tree/fill!)))
  (bred/select-window! (bred/display-buffer file-tree/buffer #:side file-tree/side #:size file-tree/width)))

; Selects the sidebar, opening it when it is not shown.
(define (file-tree/select!)
  (let ((w (file-tree/window)))
    (if w (bred/select-window! w) (file-tree!))))

(define (file-tree/toggle!)
  (let ((w (file-tree/window)))
    (if w (bred/delete-window! w) (file-tree!))))

(define (file-tree/refresh!) (bred/revert-buffer! file-tree/buffer))

(define (file-tree/row-at-point)
  (and (equal? (bred/buffer-name) file-tree/buffer)
       (let ((i (- (bred/point-line) 1)))
         (and (>= i 0) (< i (vector-length file-tree/rows)) (vector-ref file-tree/rows i)))))

(define (file-tree/path-at-point)
  (let ((e (file-tree/row-at-point))) (and e (file-tree/path e))))

(define (file-tree/line-of path)
  (let loop ((i 0))
    (cond ((= i (vector-length file-tree/rows)) #f)
          ((equal? (file-tree/path (vector-ref file-tree/rows i)) path) (+ i 1))
          (else (loop (+ i 1))))))

; Redraws, selects the sidebar, and moves to `path` when it is shown.
(define (file-tree/show! path)
  (file-tree/refresh!)
  (file-tree/select!)
  (let ((line (file-tree/line-of path)))
    (if line (bred/goto-line! line) (bred/bell! (string-append "Not shown in the tree: " path)))))

(define (file-tree/set-expanded! path on?)
  (set! file-tree/expanded (if on?
                               (if (file-tree/expanded? path) file-tree/expanded (cons path file-tree/expanded))
                               (remove (lambda (p) (equal? p path)) file-tree/expanded))))

(define (file-tree/with-row proc)
  (let ((e (file-tree/row-at-point)))
    (if e (proc e) (bred/bell! "No entry at point"))))

; RET, TAB, and click: a directory folds or unfolds, a file opens in the last ordinary window.
(define (file-tree/activate!)
  (file-tree/with-row
    (lambda (e)
      (cond ((= (file-tree/depth e) 0) (file-tree/refresh!))
            ((file-tree/dir? e)
             (file-tree/set-expanded! (file-tree/path e) (not (file-tree/expanded? (file-tree/path e))))
             (file-tree/refresh!))
            (else (bred/find-file! (file-tree/path e)))))))

(define (file-tree/expand!)
  (file-tree/with-row
    (lambda (e)
      (when (and (file-tree/dir? e) (> (file-tree/depth e) 0))
        (file-tree/set-expanded! (file-tree/path e) #t)
        (file-tree/refresh!)))))

; An expanded directory folds; anything else moves to its parent.
(define (file-tree/collapse!)
  (file-tree/with-row
    (lambda (e)
      (cond ((and (file-tree/dir? e) (file-tree/expanded? (file-tree/path e)))
             (file-tree/set-expanded! (file-tree/path e) #f)
             (file-tree/refresh!))
            ((> (file-tree/depth e) 1) (bred/goto-line! (file-tree/line-of (path-dirname (file-tree/path e)))))))))

(define (file-tree/open-split! direction)
  (file-tree/with-row
    (lambda (e)
      (if (file-tree/dir? e)
          (bred/bell! "Not a file")
          (begin (bred/split! direction) (bred/find-file! (file-tree/path e)))))))

; The file of the active buffer, else of the first window showing a file.
(define (file-tree/current-file)
  (let loop ((names (cons (bred/buffer-name) (map bred/window-buffer (bred/window-list)))))
    (cond ((null? names) #f)
          ((file-tree/nonempty (bred/buffer-path (car names))))
          (else (loop (cdr names))))))

; Expands the directories above `path` and moves to it.
(define (file-tree/reveal! path)
  (let ((path (path-clean path)))
    (if (not (file-tree/under? path file-tree/root))
        (bred/bell! (string-append "Not under " file-tree/root ": " path))
        (begin
          (let loop ((dir (path-dirname path)))
            (when (file-tree/under? dir file-tree/root)
              (file-tree/set-expanded! dir #t)
              (loop (path-dirname dir))))
          (file-tree/show! path)))))

; ── Changing files ───────────────────────────────────────────────────────────

; The directory new entries go in: the one at point, or the one holding the file at point.
(define (file-tree/target-dir)
  (let ((e (file-tree/row-at-point)))
    (cond ((not e) file-tree/root)
          ((file-tree/dir? e) (file-tree/path e))
          (else (path-dirname (file-tree/path e))))))

(define (file-tree/read-target prompt dir proc . options)
  (apply bred/read-string prompt
    (lambda (input)
      (cond ((string=? input "") (bred/bell! "Name is empty"))
            (else
             (let ((target (if (path-abs? input) (path-clean input) (path-join dir input))))
               (if (bred/file-attributes target)
                   (bred/bell! (string-append "Already exists: " target))
                   (proc target))))))
    options))

(define (file-tree/created! dir target)
  (file-tree/set-expanded! dir #t)
  (file-tree/show! target)
  (bred/message! (string-append "Created " target)))

(define (file-tree/create-file!)
  (let ((dir (file-tree/target-dir)))
    (file-tree/read-target "Create file: " dir
      (lambda (target)
        (bred/make-directory! (path-dirname target))
        (if (guard (e (#t #f)) (call-with-output-file target (lambda (port) #t)))
            (file-tree/created! dir target)
            (bred/bell! (string-append "Cannot create " target)))))))

(define (file-tree/create-directory!)
  (let ((dir (file-tree/target-dir)))
    (file-tree/read-target "Create directory: " dir
      (lambda (target)
        (if (bred/make-directory! target)
            (file-tree/created! dir target)
            (bred/bell! (string-append "mkdir failed: " target)))))))

; ponytail: renames with mv(1), since there is no rename primitive; open buffers keep the old path.
(define (file-tree/rename!)
  (file-tree/with-row
    (lambda (e)
      (if (= (file-tree/depth e) 0)
          (bred/bell! "Use C to change the root")
          (file-tree/read-target "Rename to: " (path-dirname (file-tree/path e))
            (lambda (target)
              (let ((r (bred/process-run (list "mv" "--" (file-tree/path e) target))))
                (if (= 0 (cdr (assq 'exit r)))
                    (begin (when (file-tree/expanded? (file-tree/path e))
                             (file-tree/set-expanded! (file-tree/path e) #f)
                             (file-tree/set-expanded! target #t))
                           (file-tree/set-expanded! (path-dirname target) #t)
                           (file-tree/show! target)
                           (bred/message! (string-append "Renamed to " target)))
                    (bred/bell! (string-append "Rename failed: " (cdr (assq 'stderr r)))))))
            #:initial (vector-ref e 1))))))

; ponytail: a directory must be empty, as bred/delete-file! leaves non-empty ones alone.
(define (file-tree/delete!)
  (file-tree/with-row
    (lambda (e)
      (if (= (file-tree/depth e) 0)
          (bred/bell! "Will not delete the root")
          (let ((path (file-tree/path e)))
            (bred/y-or-n? (string-append "Delete " (vector-ref e 1) "? ")
              (lambda (yes)
                (cond ((not yes) (bred/message! "Delete canceled"))
                      ((bred/delete-file! path)
                       (file-tree/refresh!)
                       (bred/message! (string-append "Deleted " path)))
                      (else (bred/bell! (string-append "Delete failed (is the directory empty?): " path)))))))))))

(define (file-tree/set-root! dir)
  (let ((dir (bred/absolute-directory dir)))
    (if (bred/directory-files dir)
        (begin (set! file-tree/root dir) (file-tree/refresh!) (bred/message! (string-append "File tree: " dir)))
        (bred/bell! (string-append "Not a readable directory: " dir)))))

(define (file-tree/up!)
  (file-tree/set-expanded! file-tree/root #t)
  (file-tree/set-root! (path-dirname file-tree/root)))

(define (file-tree/toggle-hidden!)
  (set! file-tree/show-hidden? (not file-tree/show-hidden?))
  (file-tree/refresh!)
  (bred/message! (if file-tree/show-hidden? "Showing hidden and ignored files" "Hiding hidden and ignored files")))

; ── Faces, commands, and keys ────────────────────────────────────────────────

(bred/define-face! 'file-tree-directory #:inherit 'keyword #:bold #t)
(bred/define-face! 'file-tree-file #:inherit 'default)
(bred/define-face! 'file-tree-symlink #:inherit 'constant #:italic #t)
(bred/define-face! 'file-tree-hidden #:inherit 'comment)
(bred/define-face! 'file-tree-guide #:inherit 'comment)

(define-syntax file-tree/defcmd
  (syntax-rules ()
    ((_ name doc body ...) (bred/define-command! name (lambda () body ...) doc "Buffers & Files"))))

(file-tree/defcmd "file-tree" "Toggle the *file-tree* sidebar" (file-tree/toggle!))
(file-tree/defcmd "file-tree-activate" "Fold the directory or open the file at point" (file-tree/activate!))
(file-tree/defcmd "file-tree-expand" "Unfold the directory at point" (file-tree/expand!))
(file-tree/defcmd "file-tree-collapse" "Fold the directory at point, or move to its parent" (file-tree/collapse!))
(file-tree/defcmd "file-tree-open-right" "Open the file at point in a window to the right" (file-tree/open-split! "right"))
(file-tree/defcmd "file-tree-open-below" "Open the file at point in a window below" (file-tree/open-split! "below"))
(file-tree/defcmd "file-tree-reveal" "Show the current buffer's file in the tree"
  (let ((path (file-tree/current-file)))
    (if path (file-tree/reveal! path) (bred/bell! "No file to reveal"))))
(bred/define-command! "file-tree-create-file" file-tree/create-file! "Create a file in the directory at point"
                      "Buffers & Files" '("Create file"))
(bred/define-command! "file-tree-create-directory" file-tree/create-directory!
                      "Create a directory in the directory at point" "Buffers & Files" '("Create directory"))
(bred/define-command! "file-tree-rename" file-tree/rename! "Rename or move the entry at point" "Buffers & Files"
                      '("Rename to"))
(bred/define-command! "file-tree-delete" file-tree/delete! "Delete the entry at point, after asking" "Buffers & Files"
                      '("Delete? (y/n)"))
(file-tree/defcmd "file-tree-toggle-hidden" "Show or hide dotfiles and .gitignore'd entries" (file-tree/toggle-hidden!))
(file-tree/defcmd "file-tree-up" "Move the tree root up a directory" (file-tree/up!))
(bred/define-command! "file-tree-change-root"
                      (lambda () (bred/read-file-name "Tree root: " file-tree/set-root! #:initial file-tree/root
                                                      #:history 'dired))
                      "Root the tree at another directory" "Buffers & Files" '("Tree root"))

(define file-tree/keys (bred/make-keymap))
(for-each (lambda (b) (bred/keymap-set! file-tree/keys (car b) (cadr b)))
          '(("n" "next-line") ("p" "previous-line")
            ("RET" "file-tree-activate") ("TAB" "file-tree-activate")
            ("l" "file-tree-expand") ("RIGHT" "file-tree-expand")
            ("h" "file-tree-collapse") ("LEFT" "file-tree-collapse")
            ("|" "file-tree-open-right") ("-" "file-tree-open-below")
            ("R" "file-tree-reveal") ("g" "revert-buffer")
            ("a" "file-tree-create-file") ("A" "file-tree-create-directory") ("+" "file-tree-create-directory")
            ("r" "file-tree-rename") ("d" "file-tree-delete")
            ("." "file-tree-toggle-hidden") ("H" "file-tree-toggle-hidden")
            ("C" "file-tree-change-root") ("^" "file-tree-up")))
(bred/define-mode! "File-Tree" #:keymap file-tree/keys)
