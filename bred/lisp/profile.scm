; Workspace profiles: the open file buffers and the window layout, saved as data and restored later. A profile is saved
; under a name or for a directory; Bred loads the directory's profile on startup, else the global default.
;
; Files under (profile/directory), each a single datum that is only ever `read`, never evaluated:
;   named/<name>.scm        a named profile
;   directories/<dir>.scm   the profile of a directory
;   default.scm             the name of the default profile, as a string
; <name> and <dir> are percent-encoded. A profile looks like
;   (bred-profile (version 1) (buffers "/abs/file" ...) (layout TREE) (selected N))
; TREE is a window, (split right|below RATIO TREE TREE), or (dock left|right|top|bottom RATIO WINDOW TREE); a window is
; (window (buffer NAME) (file PATH-OR-#f) (point LINE COL) (start LINE)). N indexes the windows in TREE order.

(import (scheme file) (scheme read) (scheme write) (scheme process-context) (only (scheme list) every filter))
(import (only (summa path) path-dirname))
(import (only (summa url) url-percent-encode url-percent-decode))

; Special buffers that a command recreates when a profile shows one that does not exist. Add your own with set!.
(define profile/recreate-commands
  '(("*shell*" . "shell") ("*terminal*" . "term") ("*agent*" . "agent") ("*bagit*" . "bagit")
    ("*buffers-panel*" . "buffer-panel") ("*file-tree*" . "file-tree")))

(define (profile/directory)
  (let ((env (get-environment-variable "BRED_PROFILE_DIR")))
    (if (and env (not (string=? env "")))
        env
        (string-append (or (get-environment-variable "HOME") ".") "/.config/bred/profiles"))))

(define (profile/file kind key)
  (string-append (profile/directory) "/" kind "/" (url-percent-encode key 'component) ".scm"))

(define (profile/default-file) (string-append (profile/directory) "/default.scm"))

(define (profile/exists? path) (and (bred/file-attributes path) #t))

(define (profile/read path)
  (and (profile/exists? path) (guard (e (#t #f)) (call-with-input-file path read))))

(define (profile/write! path datum)
  (bred/make-directory! (path-dirname path))
  (call-with-output-file path (lambda (port) (write datum port) (newline port)))
  #t)

(define (profile/field data key)
  (let ((cell (assq key (cdr data))))
    (and cell (pair? (cdr cell)) (cadr cell))))

; Names of the profiles of one kind, decoded and sorted.
(define (profile/keys kind)
  (let loop ((files (or (bred/directory-files (string-append (profile/directory) "/" kind)) '())) (acc '()))
    (cond ((null? files) (reverse acc))
          ((string-suffix? ".scm" (car files))
           (let ((f (car files)))
             (loop (cdr files) (cons (url-percent-decode (substring f 0 (- (string-length f) 4))) acc))))
          (else (loop (cdr files) acc)))))

(define (profile/names) (profile/keys "named"))
(define (profile/directory-profiles) (profile/keys "directories"))

; ── Capture ─────────────────────────────────────────────────────────────────

(define (profile/window-spec w)
  (bred/select-window! w)
  (let* ((name (bred/window-buffer w))
         (path (bred/buffer-path name)))
    (list 'window
          (list 'buffer name)
          (list 'file (if (string=? path "") #f path))
          (list 'point (bred/point-line) (bred/point-col))
          (list 'start (bred/window-start w)))))

(define (profile/leaves tree)
  (if (integer? tree) (list tree) (append (profile/leaves (list-ref tree 3)) (profile/leaves (list-ref tree 4)))))

(define (profile/capture)
  (let* ((selected (bred/selected-window))
         (tree (bred/window-tree))
         (layout (let walk ((t tree))
                   (if (integer? t)
                       (profile/window-spec t)
                       (list (car t) (cadr t) (caddr t) (walk (list-ref t 3)) (walk (list-ref t 4))))))
         (index (let loop ((ws (profile/leaves tree)) (i 0))
                  (cond ((null? ws) 0) ((= (car ws) selected) i) (else (loop (cdr ws) (+ i 1)))))))
    (bred/select-window! selected)
    (list 'bred-profile
          '(version 1)
          (cons 'buffers
                (let loop ((names (bred/buffer-list)) (acc '()))
                  (cond ((null? names) (reverse acc))
                        ((string=? (bred/buffer-path (car names)) "") (loop (cdr names) acc))
                        (else (loop (cdr names) (cons (bred/buffer-path (car names)) acc))))))
          (list 'layout layout)
          (list 'selected index))))

; ── Restore ─────────────────────────────────────────────────────────────────

(define (profile/valid-tree? t)
  (cond ((and (pair? t) (eq? (car t) 'window)) (string? (profile/field t 'buffer)))
        ((and (list? t) (= (length t) 5) (real? (caddr t)))
         (case (car t)
           ((split) (and (memq (cadr t) '(right below)) (profile/valid-tree? (list-ref t 3))
                         (profile/valid-tree? (list-ref t 4))))
           ((dock) (and (memq (cadr t) '(left right top bottom)) (pair? (list-ref t 3))
                        (eq? (car (list-ref t 3)) 'window) (profile/valid-tree? (list-ref t 3))
                        (profile/valid-tree? (list-ref t 4))))
           (else #f)))
        (else #f)))

(define (profile/valid? data)
  (and (list? data) (pair? data) (eq? (car data) 'bred-profile) (every pair? (cdr data))
       (profile/valid-tree? (profile/field data 'layout))))

; Opens a file the profile lists, or reports it gone. Returns its buffer name, or #f.
(define (profile/open-file path)
  (cond ((not (string? path)) #f)
        ((profile/exists? path) (and (bred/find-file! path) (bred/buffer-name)))
        (else (bred/message "Profile: skipped missing ~a" path) #f)))

; The buffer a saved window should show now.
(define (profile/window-buffer spec)
  (let ((name (profile/field spec 'buffer))
        (file (profile/field spec 'file)))
    (cond (file (or (profile/open-file file) "*scratch*"))
          ((member name (bred/buffer-list)) name)
          ((assoc name profile/recreate-commands)
           => (lambda (cell)
                (guard (e (#t #f)) (bred/exec-command! (cdr cell)))
                (if (member name (bred/buffer-list)) name "*scratch*")))
          (else (bred/message "Profile: cannot recreate ~a" name) "*scratch*"))))

; TREE with each window spec replaced by (spec . buffer), the buffer it will show. Opening files and recreating buffers
; may change windows, so this runs before the layout is built.
(define (profile/resolve tree)
  (if (eq? (car tree) 'window)
      (cons tree (profile/window-buffer tree))
      (list (car tree) (cadr tree) (caddr tree) (profile/resolve (list-ref tree 3)) (profile/resolve (list-ref tree 4)))))

; Leaves one ordinary window and no side windows; returns it.
(define (profile/reset-layout!)
  (let loop ((tree (bred/window-tree)))
    (cond ((and (pair? tree) (eq? (car tree) 'dock))
           (bred/delete-window! (list-ref tree 3))
           (loop (bred/window-tree)))
          (else (let ((w (car (profile/leaves tree))))
                  (bred/delete-other-windows! w)
                  w)))))

(define (profile/show! w spec buffer)
  (bred/set-window-buffer! w buffer)
  (bred/select-window! w)
  (let ((point (assq 'point (cdr spec)))
        (start (profile/field spec 'start)))
    (when (and point (= (length point) 3) (integer? (cadr point)) (integer? (caddr point)))
      (bred/set-point! (cadr point) (caddr point)))
    (when (integer? start) (bred/set-window-start! w start))))

; Builds a resolved TREE in window W. Returns the windows made, in TREE order.
(define (profile/build! t w)
  (case (car t)
    ((dock)
     ; Each dock wraps the whole frame, so the inner ones are made first.
     (let* ((leaf (list-ref t 3))
            (inner (profile/build! (list-ref t 4) w))
            (side (bred/display-buffer (cdr leaf) #:side (cadr t))))
       (bred/set-window-ratio! side (caddr t))
       (profile/show! side (car leaf) (cdr leaf))
       (cons side inner)))
    ((split)
     (let ((before (bred/window-list)))
       (bred/select-window! w)
       (bred/split! (symbol->string (cadr t)))
       (let ((new (car (filter (lambda (x) (not (memv x before))) (bred/window-list)))))
         (bred/set-window-ratio! new (caddr t))
         (let ((first (profile/build! (list-ref t 3) w)))
           (append first (profile/build! (list-ref t 4) new))))))
    (else (profile/show! w (car t) (cdr t)) (list w))))

(define (profile/apply! data)
  (for-each profile/open-file (cdr (or (assq 'buffers (cdr data)) '(buffers))))
  (let* ((layout (profile/field data 'layout))
         (resolved (profile/resolve layout))
         (windows (profile/build! resolved (profile/reset-layout!)))
         (selected (profile/field data 'selected)))
    (bred/select-window!
      (if (and (exact-integer? selected) (< -1 selected (length windows))) (list-ref windows selected) (car windows)))
    #t))

; Loads the profile file at PATH. #f, with a message, when it is missing or not a profile.
(define (profile/load-file! path label)
  (let ((data (profile/read path)))
    (cond ((not data) (bred/message "No profile ~a" label) #f)
          ((not (profile/valid? data)) (bred/message "Profile ~a is not a valid profile: ~a" label path) #f)
          (else (profile/apply! data) (bred/message "Loaded profile ~a" label) #t))))

; ── Procedures ──────────────────────────────────────────────────────────────

(define (profile/save! name)
  (profile/write! (profile/file "named" name) (profile/capture))
  (bred/message "Saved profile ~a" name)
  #t)

(define (profile/load! name) (profile/load-file! (profile/file "named" name) name))

(define (profile/delete! name)
  (let ((ok (bred/delete-file! (profile/file "named" name))))
    (when (and ok (equal? (profile/default) name)) (profile/clear-default!))
    (bred/message (if ok "Deleted profile ~a" "No profile ~a") name)
    ok))

(define (profile/default)
  (let ((name (profile/read (profile/default-file))))
    (and (string? name) name)))

(define (profile/set-default! name)
  (profile/write! (profile/default-file) name)
  (bred/message "Default profile is now ~a" name)
  #t)

(define (profile/clear-default!)
  (when (profile/exists? (profile/default-file)) (bred/delete-file! (profile/default-file)))
  #t)

(define (profile/default-directory)
  (let ((root (bred/project-root)))
    (bred/expand-file-name (if (string=? root "") "." root))))

(define (profile/save-for-directory! . dir)
  (let ((d (bred/expand-file-name (if (and (pair? dir) (car dir)) (car dir) (profile/default-directory)))))
    (profile/write! (profile/file "directories" d) (profile/capture))
    (bred/message "Saved profile for ~a" d)
    #t))

; The nearest directory at or above DIR that has a profile, or #f.
(define (profile/directory-match dir)
  (let loop ((d (bred/expand-file-name dir)))
    (cond ((profile/exists? (profile/file "directories" d)) d)
          ((string=? (path-dirname d) d) #f)
          (else (loop (path-dirname d))))))

; On startup: the profile of DIR (the working directory when #f) or a directory above it, else the default profile.
(define (profile/auto-load! . dir)
  (let* ((start (if (and (pair? dir) (car dir)) (car dir) "."))
         (match (profile/directory-match start))
         (default (profile/default)))
    (cond (match (profile/load-file! (profile/file "directories" match) match))
          (default (profile/load! default))
          (else #f))))

; ── Commands ────────────────────────────────────────────────────────────────

(define (profile/pick prompt then)
  (lambda ()
    (bred/completing-read prompt (profile/names)
      (lambda (name) (if (string=? name "") (bred/bell! "No profile name") (then name))))))

(bred/define-command! "profile-save-for-directory"
  (lambda ()
    (bred/read-string "Save profile for directory: "
      (lambda (dir) (profile/save-for-directory! (if (string=? dir "") #f dir)))
      #:initial (profile/default-directory)))
  "Save the open buffers and window layout for a directory; Bred restores them when started there"
  "Profiles" '("Directory"))
(bred/define-command! "profile-save" (profile/pick "Save profile: " profile/save!)
  "Save the open buffers and window layout as a named profile" "Profiles" '("Profile name"))
(bred/define-command! "profile-load" (profile/pick "Load profile: " profile/load!)
  "Restore a named profile's buffers and window layout" "Profiles" '("Profile name"))
(bred/define-command! "profile-set-default" (profile/pick "Default profile: " profile/set-default!)
  "Load this profile on startup when the directory has none" "Profiles" '("Profile name"))
(bred/define-command! "profile-clear-default"
  (lambda () (profile/clear-default!) (bred/message! "No default profile"))
  "Stop loading a default profile on startup" "Profiles")
(bred/define-command! "profile-delete" (profile/pick "Delete profile: " profile/delete!)
  "Delete a named profile" "Profiles" '("Profile name"))
(bred/define-command! "profile-list"
  (lambda ()
    (let ((default (profile/default))
          (lines (lambda (xs mark) (apply string-append (map (lambda (x) (string-append "  " (mark x) "\n")) xs)))))
      (bred/show-help!
        (string-append "Profiles in " (profile/directory) "\n\nNamed:\n"
                       (lines (profile/names) (lambda (n) (if (equal? n default) (string-append n " (default)") n)))
                       "\nDirectories:\n" (lines (profile/directory-profiles) (lambda (d) d))))))
  "List named and directory profiles" "Profiles")
