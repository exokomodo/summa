; bagit: the *bagit* status buffer, folding, staging and discarding.

; ── Repository state, filled by bagit/refresh! ───────────────────────────────

(bagit/defvar bagit/status '())         ; alist from bagit/parse-status plus head and upstream summaries
(bagit/defvar bagit/stashes '())        ; list of (ref . message)
(bagit/defvar bagit/recent '())         ; list of #(short full refs subject)
(bagit/defvar bagit/folds '())          ; alist from fold key to #t or #f
(bagit/defvar bagit/level 2)            ; visibility level 1 to 4
(bagit/defvar bagit/rows (vector))      ; row of each status line, from line 1
(bagit/defvar bagit/prev-buffer #f)     ; where q goes back to

(define (bagit/st key default) (bagit/ref bagit/status key default))
(define (bagit/files sec) (bagit/st sec '()))
(define (bagit/branch) (let ((h (bagit/st 'head ""))) (if (string=? h "(detached)") "" h)))
(define (bagit/repo-root) bagit/root)
(define (bagit/running?) bagit/running)
(define (bagit/last-ok?) bagit/last-ok)
(define (bagit/unborn?) (string=? (bagit/st 'oid "") "(initial)"))
(define (bagit/upstream) (bagit/st 'upstream ""))
(define (bagit/visibility) bagit/level)
(define (bagit/count what)
  (length (case what ((stashes) bagit/stashes) ((recent) bagit/recent) (else (bagit/files what)))))

(define (bagit/summary ref)
  (let ((r (bagit/run (list "log" "-1" (string-append "--format=%h" (string #\x1f) "%s") ref))))
    (if (car r) (let ((p (bagit/split (bagit/trim (cadr r)) #\x1f))) (if (= (length p) 2) p (list "" ""))) (list "" ""))))

(define (bagit/op-state)
  (let* ((gd (bagit/trim (bagit/out '("rev-parse" "--git-dir"))))
         (dir (if (bagit/prefix? "/" gd) gd (string-append bagit/root "/" gd)))
         (has (lambda (f) (and (not (string=? gd "")) (file-exists? (string-append dir "/" f))))))
    (cond ((or (has "rebase-merge") (has "rebase-apply")) "Rebasing (r c continue / r a abort / r s skip)")
          ((has "MERGE_HEAD") "Merging (m c continue / m a abort)")
          ((has "CHERRY_PICK_HEAD") "Cherry-picking (A c continue / A a abort)")
          (else ""))))

; Reads the repository again and redraws *bagit*.
(define (bagit/refresh!)
  (if (string=? bagit/root "")
      #f
      (let* ((st (bagit/parse-status (bagit/out '("-c" "core.quotepath=false" "status" "--porcelain=v2" "--branch" "-uall"))))
             (unborn (string=? (bagit/ref st 'oid "") "(initial)"))
             (us (bagit/ref st 'unstaged '())) (ss (bagit/ref st 'staged '())))
        (if (not unborn)
            (let ((head (bagit/summary "HEAD"))
                  (push (bagit/trim (bagit/out '("rev-parse" "--abbrev-ref" "@{push}")))))
              (set! st (append (list (cons 'head-oid (car head)) (cons 'head-subject (cadr head))
                                     (cons 'upstream-subject (if (string=? (bagit/ref st 'upstream "") "") "" (cadr (bagit/summary "@{upstream}"))))
                                     (cons 'push push)
                                     (cons 'push-subject (if (string=? push "") "" (cadr (bagit/summary "@{push}")))))
                               st))))
        (set! st (cons (cons 'state (bagit/op-state)) st))
        (if (pair? us) (bagit/attach-diffs! us (bagit/out '("-c" "core.quotepath=false" "diff" "--no-color" "--no-ext-diff"))))
        (if (pair? ss) (bagit/attach-diffs! ss (bagit/out '("-c" "core.quotepath=false" "diff" "--cached" "--no-color" "--no-ext-diff"))))
        (set! bagit/status st)
        (set! bagit/stashes
              (map (lambda (l) (let ((p (bagit/split l #\x1f))) (cons (car p) (if (pair? (cdr p)) (cadr p) ""))))
                   (bagit/lines (bagit/out (list "stash" "list" (string-append "--format=%gd" (string #\x1f) "%gs"))))))
        (set! bagit/recent
              (if unborn
                  '()
                  (map (lambda (l) (list->vector (append (bagit/split l #\x1f) '("" "" "" ""))))
                       (bagit/lines (bagit/out (list "log" "-n" "15" (string-append "--format=%h" (string #\x1f) "%H" (string #\x1f) "%D" (string #\x1f) "%s")))))))
        (bagit/prune-folds!)
        (bagit/redraw!)
        #t)))

(define (bagit/redraw!)
  (if (member "*bagit*" (bred/buffer-list)) (bred/revert-buffer! "*bagit*") #t))

; Opens *bagit* for the repository holding dir, or the active buffer's file, or the project.
(define (bagit/status! . dir)
  (let* ((path (bred/buffer-path))
         (start (cond ((and (pair? dir) (car dir) (not (string=? (car dir) ""))) (car dir))
                      ((not (string=? path "")) (bagit/dirname path))
                      ((not (string=? (bred/project-root) "")) (bred/project-root))
                      (else ".")))
         (r (bagit/run-in start '("rev-parse" "--show-toplevel") #f #f))
         (top (bagit/trim (cadr r))))
    (cond
     ((or (not (car r)) (string=? top ""))
      (bred/message! (string-append "Not inside a Git repository: " start))
      #f)
     (else
      (if (not (string=? top bagit/root))
          (begin (set! bagit/folds '()) (set! bagit/level 2)))
      (set! bagit/root top)
      (bagit/menu-close!)
      (if (not (bagit/buffer? (bred/buffer-name))) (set! bagit/prev-buffer (bred/buffer-name)))
      (bagit/refresh!)
      (bred/create-special-buffer! "*bagit*" "Bagit" #:revert (lambda () (bagit/render-status!)))
      (bred/switch-buffer! "*bagit*")
      (bred/message! (string-append "Bagit: " bagit/root " (" (if (string=? (bagit/branch) "") "HEAD" (bagit/branch)) ")"))
      #t))))

(define (bagit/buffer? name) (bagit/prefix? "*bagit" name))

(define (bagit/quit!)
  (if (and bagit/prev-buffer (member bagit/prev-buffer (bred/buffer-list)))
      (bred/switch-buffer! bagit/prev-buffer)
      (bred/exec-command! "quit-window")))

; ── Folding ──────────────────────────────────────────────────────────────────

; Keys: a section symbol, (section path) for a file, (section path index) for a hunk.
(define (bagit/fold-default key)
  (cond ((symbol? key) (= bagit/level 1)) ((= (length key) 2) (<= bagit/level 2)) (else (<= bagit/level 3))))

(define (bagit/folded? key)
  (let ((p (assoc key bagit/folds))) (if p (cdr p) (bagit/fold-default key))))

(define (bagit/set-fold! key on)
  (set! bagit/folds (cons (cons key on) (bagit/remove-key key bagit/folds))))

(define (bagit/remove-key key alist)
  (cond ((null? alist) '()) ((equal? (caar alist) key) (cdr alist)) (else (cons (car alist) (bagit/remove-key key (cdr alist))))))

(define (bagit/prune-folds!)
  (set! bagit/folds
        (let keep ((l bagit/folds))
          (cond ((null? l) '())
                ((or (symbol? (caar l))
                     (bagit/find (lambda (f) (string=? (bagit/f-path f) (cadr (caar l)))) (bagit/files (car (caar l)))))
                 (cons (car l) (keep (cdr l))))
                (else (keep (cdr l)))))))

(define (bagit/file-folded? sec path) (bagit/folded? (list sec path)))
(define (bagit/section-folded? sec) (bagit/folded? sec))

(define (bagit/set-visibility! level)
  (set! bagit/level (bagit/max 1 (bagit/min 4 level)))
  (set! bagit/folds '())
  (bagit/redraw!)
  (bred/message! (string-append "Bagit visibility level " (number->string bagit/level))))

(define (bagit/cycle-visibility!) (bagit/set-visibility! (if (>= bagit/level 4) 1 (+ bagit/level 1))))

; ── Rows ─────────────────────────────────────────────────────────────────────

; A row: #(kind section file-index hunk-index line-index target-line), kind being toolbar, header, blank,
; section, file, hunk, diff, stash, or commit.
(define (bagit/row kind sec fi hi di target) (vector kind sec fi hi di target))
(define (bagit/r-kind r) (vector-ref r 0))
(define (bagit/r-sec r) (vector-ref r 1))
(define (bagit/r-file r) (vector-ref r 2))
(define (bagit/r-hunk r) (vector-ref r 3))
(define (bagit/r-line r) (vector-ref r 4))
(define (bagit/r-target r) (vector-ref r 5))

(define (bagit/row-at line)
  (if (and (>= line 1) (<= line (vector-length bagit/rows))) (vector-ref bagit/rows (- line 1)) (bagit/row 'blank #f 0 0 0 1)))
(define (bagit/row-here) (bagit/row-at (bred/point-line)))
(define (bagit/row-kind line) (bagit/r-kind (bagit/row-at line)))
(define (bagit/row-section line) (bagit/r-sec (bagit/row-at line)))

(define (bagit/row-file r) (list-ref (bagit/files (bagit/r-sec r)) (bagit/r-file r)))
(define (bagit/row-hunk r) (list-ref (bagit/f-hunks (bagit/row-file r)) (bagit/r-hunk r)))

; Line of the first row of that kind and section whose text contains needle, or #f.
(define (bagit/find-row kind sec needle)
  (let ((lines (bagit/lines bagit/status-text)))
    (let loop ((i 1) (ls lines))
      (cond ((or (null? ls) (> i (vector-length bagit/rows))) #f)
            ((and (eq? (bagit/row-kind i) kind) (or (not sec) (eq? (bagit/row-section i) sec))
                  (or (not needle) (bagit/index (car ls) needle)))
             i)
            (else (loop (+ i 1) (cdr ls)))))))

(bagit/defvar bagit/status-text "")

; ── Drawing ──────────────────────────────────────────────────────────────────

(define bagit/toolbar
  '(("Refresh" . refresh) ("Stage all" . stage-all) ("Commit" . commit) ("Pull" . pull)
    ("Push" . push) ("Branch" . branch) ("Log" . log) ("Stash" . stash)))

(define (bagit/pill-labels r)
  (case (bagit/r-kind r)
    ((file hunk) (case (bagit/r-sec r)
                   ((untracked unstaged) '("Stage" "Discard" "Open"))
                   ((staged) '("Unstage" "Open"))
                   (else '())))
    ((stash) '("Pop" "Apply" "Drop"))
    ((commit) '("Show"))
    (else '())))

(define (bagit/pills r) (apply string-append (map (lambda (l) (string-append "  [" l "]")) (bagit/pill-labels r))))

(define (bagit/chev key) (if (bagit/folded? key) ">" "v"))

(define (bagit/header-lines)
  (let* ((branch (bagit/st 'head "")) (oid (bagit/st 'head-oid "")) (subj (bagit/st 'head-subject ""))
         (up (bagit/upstream)) (push (bagit/st 'push "")) (state (bagit/st 'state "")))
    (append
     (list (cond ((bagit/unborn?) (string-append "Head:     (unborn) " (if (string=? branch "") "HEAD" branch)))
                 ((string=? branch "(detached)") (string-append "Head:     (detached) " oid " " subj))
                 (else (string-append "Head:     " branch " " oid " " subj))))
     (if (string=? up "") '()
         (list (string-append "Merge:    " up " (+" (bagit/st 'ahead "0") "/-" (bagit/st 'behind "0") ") " (bagit/st 'upstream-subject ""))))
     (if (string=? push "") '() (list (string-append "Push:     " push " " (bagit/st 'push-subject ""))))
     (if (string=? state "") '() (list (string-append "State:    " state)))
     (if (and (null? (bagit/files 'untracked)) (null? (bagit/files 'unstaged)) (null? (bagit/files 'staged)) (string=? state ""))
         (list "Status:   Working tree clean")
         '()))))

; Each builder below returns a list of (text . row).

(define (bagit/blank-line) (cons "" (bagit/row 'blank #f 0 0 0 1)))

(define (bagit/section-line sec title count)
  (cons (string-append (bagit/chev sec) " " title " (" (number->string count) ")") (bagit/row 'section sec 0 0 0 1)))

; Each element with its index, as (element . index).
(define (bagit/indexed l) (let loop ((l l) (i 0)) (if (null? l) '() (cons (cons (car l) i) (loop (cdr l) (+ i 1))))))

(define (bagit/append-map f l) (apply append (map f l)))

(define (bagit/diff-lines sec fi hi h target)
  (map (lambda (p)
         (let ((t (bagit/l-target (car p))))
           (cons (string-append "      " (bagit/l-raw (car p))) (bagit/row 'diff sec fi hi (cdr p) (if (> t 0) t target)))))
       (bagit/indexed (bagit/h-lines h))))

(define (bagit/hunk-lines sec fi path p)
  (let* ((h (car p)) (hi (cdr p)) (key (list sec path hi))
         (target (bagit/max 1 (if (> (bagit/h-new h) 0) (bagit/h-new h) (bagit/h-old h))))
         (row (bagit/row 'hunk sec fi hi 0 target)))
    (cons (cons (string-append "    " (bagit/chev key) " " (bagit/h-header h) (bagit/pills row)) row)
          (if (bagit/folded? key) '() (bagit/diff-lines sec fi hi h target)))))

(define (bagit/file-lines sec p)
  (let* ((f (car p)) (fi (cdr p)) (path (bagit/f-path f)) (key (list sec path)) (hunks (bagit/f-hunks f))
         (row (bagit/row 'file sec fi 0 0 1))
         (text (cond ((not (string=? (bagit/f-orig f) ""))
                      (string-append (bagit/pad (bagit/f-status f) 10) " " (bagit/f-orig f) " -> " path))
                     ((eq? sec 'untracked) path)
                     (else (string-append (bagit/pad (bagit/f-status f) 10) " " path)))))
    (cons (cons (string-append "  " (if (pair? hunks) (bagit/chev key) " ") " " text (bagit/pills row)) row)
          (if (or (null? hunks) (bagit/folded? key))
              '()
              (bagit/append-map (lambda (hp) (bagit/hunk-lines sec fi path hp)) (bagit/indexed hunks))))))

(define (bagit/file-section sec title)
  (let ((files (bagit/files sec)))
    (if (null? files)
        '()
        (append (list (bagit/section-line sec title (length files)))
                (if (bagit/folded? sec) '() (bagit/append-map (lambda (p) (bagit/file-lines sec p)) (bagit/indexed files)))
                (list (bagit/blank-line))))))

(define (bagit/list-section sec title items kind fmt)
  (if (null? items)
      '()
      (append (list (bagit/section-line sec title (length items)))
              (if (bagit/folded? sec)
                  '()
                  (map (lambda (p)
                         (let ((r (bagit/row kind sec (cdr p) 0 0 1)))
                           (cons (string-append "  " (fmt (car p)) (bagit/pills r)) r)))
                       (bagit/indexed items)))
              (list (bagit/blank-line)))))

(define (bagit/commit-text c)
  (string-append (vector-ref c 0) (if (string=? (vector-ref c 2) "") "" (string-append " (" (vector-ref c 2) ")")) " " (vector-ref c 3)))

; All status lines.
(define (bagit/status-lines)
  (append
   (list (cons (bagit/join (map (lambda (b) (string-append "[" (car b) "]")) bagit/toolbar) " ") (bagit/row 'toolbar #f 0 0 0 1))
         (bagit/blank-line))
   (map (lambda (l) (cons l (bagit/row 'header #f 0 0 0 1))) (bagit/header-lines))
   (list (bagit/blank-line))
   (bagit/file-section 'untracked "Untracked files")
   (bagit/file-section 'unstaged "Unstaged changes")
   (bagit/file-section 'staged "Staged changes")
   (bagit/list-section 'stashes "Stashes" bagit/stashes 'stash (lambda (s) (string-append (car s) " " (cdr s))))
   (bagit/list-section 'recent "Recent commits" bagit/recent 'commit bagit/commit-text)))

; Revert procedure of *bagit*: draws the lines, then adds the mouse buttons.
(define (bagit/render-status!)
  (let* ((lines (bagit/status-lines))
         (text (bagit/join (map car lines) "\n")))
    (set! bagit/rows (list->vector (map cdr lines)))
    (set! bagit/status-text text)
    (bred/set-buffer-text! text)
    (let loop ((ls lines) (n 1))
      (if (pair? ls)
          (begin (bagit/add-row-buttons! n (car (car ls)) (cdr (car ls))) (loop (cdr ls) (+ n 1)))))))

(define (bagit/add-row-buttons! n text r)
  (case (bagit/r-kind r)
    ((toolbar)
     (let loop ((bs bagit/toolbar) (col 0))
       (if (pair? bs)
           (let* ((label (string-append "[" (car (car bs)) "]")) (end (+ col (bagit/bytes label))) (action (cdr (car bs))))
             (bred/add-button! n col end (lambda () (bagit/toolbar-action action)))
             (loop (cdr bs) (+ end 1))))))
    ((section) (bred/add-button! n 0 #f (lambda () (bagit/toggle-fold!))))
    (else
     ; The chevron and label toggle the fold; the pills on the right act.
     (let ((label-end (- (bagit/bytes text) (bagit/bytes (bagit/pills r)))))
       (case (bagit/r-kind r)
         ((file) (if (pair? (bagit/f-hunks (bagit/row-file r))) (bred/add-button! n 2 label-end (lambda () (bagit/toggle-fold!)))))
         ((hunk) (bred/add-button! n 4 label-end (lambda () (bagit/toggle-fold!))))))
     (let loop ((labels (reverse (bagit/pill-labels r))) (end (bagit/bytes text)))
       (if (pair? labels)
           (let* ((label (car labels)) (start (- end (bagit/bytes label) 2)))
             (bred/add-button! n start end (lambda () (bagit/pill-action label)))
             (loop (cdr labels) (- start 2))))))))

(define (bagit/toolbar-action action)
  (case action
    ((refresh) (bagit/refresh!))
    ((stage-all) (bagit/stage-all!))
    (else (bagit/menu-open! action))))

(define (bagit/pill-action label)
  (cond ((string=? label "Stage") (bagit/stage!))
        ((string=? label "Unstage") (bagit/unstage!))
        ((string=? label "Discard") (bagit/discard!))
        ((string=? label "Open") (bagit/visit!))
        ((string=? label "Show") (bagit/visit!))
        ((string=? label "Pop") (bagit/stash-apply (bagit/stash-here) #t))
        ((string=? label "Apply") (bagit/stash-apply (bagit/stash-here) #f))
        ((string=? label "Drop") (bagit/stash-drop-request (bagit/stash-here)))))

(define (bagit/stash-here)
  (let ((r (bagit/row-here)))
    (if (eq? (bagit/r-kind r) 'stash) (car (list-ref bagit/stashes (bagit/r-file r))) "stash@{0}")))

(define (bagit/commit-here default)
  (let ((r (bagit/row-here)))
    (if (eq? (bagit/r-kind r) 'commit) (vector-ref (list-ref bagit/recent (bagit/r-file r)) 0) default)))

; ── Navigation and folding at point ──────────────────────────────────────────

(define (bagit/move! dir pred)
  (let loop ((l (+ (bred/point-line) dir)))
    (cond ((or (< l 1) (> l (vector-length bagit/rows))) #f)
          ((pred (bagit/row-at l)) (bred/goto-line! l))
          (else (loop (+ l dir))))))

(define (bagit/next-item!) (bagit/move! 1 (lambda (r) (not (eq? (bagit/r-kind r) 'blank)))))
(define (bagit/prev-item!) (bagit/move! -1 (lambda (r) (not (eq? (bagit/r-kind r) 'blank)))))
(define (bagit/next-section!) (bagit/move! 1 (lambda (r) (eq? (bagit/r-kind r) 'section))))
(define (bagit/prev-section!) (bagit/move! -1 (lambda (r) (eq? (bagit/r-kind r) 'section))))

(define (bagit/goto-row! pred)
  (let loop ((l 1))
    (cond ((> l (vector-length bagit/rows)) #f)
          ((pred (bagit/row-at l)) (bred/goto-line! l))
          (else (loop (+ l 1))))))

(define (bagit/toggle-fold!)
  (let* ((r (bagit/row-here)) (kind (bagit/r-kind r)) (sec (bagit/r-sec r)))
    (case kind
      ((section) (bagit/set-fold! sec (not (bagit/folded? sec))) (bagit/redraw!))
      ((file)
       (let ((f (bagit/row-file r)))
         (if (pair? (bagit/f-hunks f))
             (let ((key (list sec (bagit/f-path f)))) (bagit/set-fold! key (not (bagit/folded? key))) (bagit/redraw!)))))
      ((hunk diff)
       (let ((key (list sec (bagit/f-path (bagit/row-file r)) (bagit/r-hunk r))))
         (bagit/set-fold! key (not (bagit/folded? key)))
         (bagit/redraw!)
         (if (eq? kind 'diff)
             (bagit/goto-row! (lambda (x) (and (eq? (bagit/r-kind x) 'hunk) (eq? (bagit/r-sec x) sec)
                                               (= (bagit/r-file x) (bagit/r-file r)) (= (bagit/r-hunk x) (bagit/r-hunk r))))))))
      (else #f))))

; ── Staging ──────────────────────────────────────────────────────────────────

(define (bagit/done! r ok-msg fail-msg)
  (if (car r) (begin (bagit/refresh!) (bred/message! ok-msg) #t) (begin (bred/message! fail-msg) #f)))

; The selected changes of the hunk at row r as (first . last) line indexes, from the region, or #f.
(define (bagit/region-selection r)
  (let ((b (bred/region-bounds)))
    (and b
         (let loop ((l (car b)) (sel #f))
           (if (> l (list-ref b 2))
               sel
               (let ((x (bagit/row-at l)))
                 (loop (+ l 1)
                       (if (and (eq? (bagit/r-kind x) 'diff) (eq? (bagit/r-sec x) (bagit/r-sec r))
                                (= (bagit/r-file x) (bagit/r-file r)) (= (bagit/r-hunk x) (bagit/r-hunk r))
                                (memq (bagit/l-kind (list-ref (bagit/h-lines (bagit/row-hunk r)) (bagit/r-line x))) '(add del)))
                           (if sel (cons (bagit/min (car sel) (bagit/r-line x)) (bagit/max (cdr sel) (bagit/r-line x))) (cons (bagit/r-line x) (bagit/r-line x)))
                           sel))))))))

(define (bagit/apply-hunk! r reverse? cached?)
  (let* ((f (bagit/row-file r)) (sel (bagit/region-selection r))
         (patch (bagit/build-patch f (bagit/row-hunk r) reverse? sel)))
    (and patch
         (let ((res (bagit/run-stdin (append '("apply") (if cached? '("--cached") '()) (if reverse? '("--reverse") '())
                                             (if sel '("--unidiff-zero") '()) '("-"))
                                     patch)))
           (if (car res) (bred/set-mark! #f))
           (bagit/done! res (string-append (if sel "Region in " "Hunk in ") (bagit/f-path f) " done")
                        (string-append "git apply failed (exit " (number->string (list-ref res 3)) "); press $ for log"))))))

(define (bagit/stage-file! path)
  (bagit/done! (bagit/run (list "add" "--" path) #t) (string-append "Staged " path) (string-append "Failed to stage " path " ($ log)")))

(define (bagit/unstage-file! path)
  (bagit/done! (bagit/run (if (bagit/unborn?) (list "rm" "--cached" "--" path) (list "reset" "-q" "HEAD" "--" path)) #t)
               (string-append "Unstaged " path) (string-append "Failed to unstage " path " ($ log)")))

(define (bagit/stage!)
  (let* ((r (bagit/row-here)) (kind (bagit/r-kind r)) (sec (bagit/r-sec r)))
    (cond ((and (eq? kind 'section) (eq? sec 'untracked))
           (bagit/done! (bagit/run (cons "add" (cons "--" (map bagit/f-path (bagit/files 'untracked)))) #t) "Staged untracked files" "Stage failed ($ log)"))
          ((and (eq? kind 'section) (eq? sec 'unstaged))
           (bagit/done! (bagit/run '("add" "-u") #t) "Staged unstaged changes" "Stage failed ($ log)"))
          ((and (eq? kind 'file) (memq sec '(untracked unstaged))) (bagit/stage-file! (bagit/f-path (bagit/row-file r))))
          ((and (memq kind '(hunk diff)) (eq? sec 'unstaged)) (bagit/apply-hunk! r #f #t))
          (else #f))))

(define (bagit/unstage!)
  (let* ((r (bagit/row-here)) (kind (bagit/r-kind r)) (sec (bagit/r-sec r)))
    (cond ((not (eq? sec 'staged)) #f)
          ((eq? kind 'section) (bagit/unstage-all!))
          ((eq? kind 'file) (bagit/unstage-file! (bagit/f-path (bagit/row-file r))))
          ((memq kind '(hunk diff)) (bagit/apply-hunk! r #t #t))
          (else #f))))

(define (bagit/stage-all!)
  (and (not (string=? bagit/root ""))
       (bagit/done! (bagit/run '("add" "-A") #t) "Staged all changes" "Stage all failed ($ log)")))

(define (bagit/unstage-all!)
  (and (not (string=? bagit/root ""))
       (bagit/done! (bagit/run (if (bagit/unborn?) '("rm" "-r" "--cached" "--" ".") '("reset" "-q" "HEAD")) #t)
                    "Unstaged all changes" "Unstage all failed ($ log)")))

; ── Discarding ───────────────────────────────────────────────────────────────

(define (bagit/confirm prompt thunk)
  (bred/y-or-n? (string-append prompt "? ") (lambda (yes) (if yes (thunk))))
  #t)

(define (bagit/discard!)
  (let* ((r (bagit/row-here)) (kind (bagit/r-kind r)) (sec (bagit/r-sec r)))
    (cond
     ((eq? kind 'stash) (bagit/stash-drop-request (bagit/stash-here)))
     ((and (eq? kind 'file) (eq? sec 'untracked))
      (let ((path (bagit/f-path (bagit/row-file r))))
        (bagit/confirm (string-append "Delete untracked " path)
                       (lambda () (bagit/done! (bagit/run (list "clean" "-fd" "--" path) #t) (string-append "Deleted " path) "Delete failed ($ log)")))))
     ((and (eq? kind 'file) (eq? sec 'unstaged))
      (let ((path (bagit/f-path (bagit/row-file r))))
        (bagit/confirm (string-append "Discard unstaged changes in " path)
                       (lambda () (bagit/done! (bagit/run (list "checkout" "--" path) #t) (string-append "Discarded " path) "Discard failed ($ log)")))))
     ((and (memq kind '(hunk diff)) (eq? sec 'unstaged))
      (let* ((f (bagit/row-file r)) (h (bagit/row-hunk r)) (sel (bagit/region-selection r)))
        (bagit/confirm (string-append (if sel "Discard region in " "Discard hunk in ") (bagit/f-path f))
                       (lambda ()
                         (let ((patch (bagit/build-patch f h #t sel)))
                           (and patch
                                (let ((res (bagit/run-stdin (append '("apply" "--reverse") (if sel '("--unidiff-zero") '()) '("-")) patch)))
                                  (if (car res) (bred/set-mark! #f))
                                  (bagit/done! res (string-append "Discarded changes in " (bagit/f-path f)) "Discard failed ($ log)"))))))))
     ((and (eq? kind 'file) (eq? sec 'staged))
      (let* ((f (bagit/row-file r)) (path (bagit/f-path f)))
        (bagit/confirm (string-append "Discard staged file " path)
                       (lambda ()
                         (bagit/done! (if (string=? (bagit/f-status f) "new file")
                                          (bagit/run (list "rm" "-f" "--" path) #t)
                                          (begin (bagit/run (list "reset" "-q" "HEAD" "--" path) #t)
                                                 (bagit/run (list "checkout" "--" path) #t)))
                                      (string-append "Discarded staged " path) "Discard failed ($ log)")))))
     (else #f))))

; ── Visiting ─────────────────────────────────────────────────────────────────

(define (bagit/visit-file! rel line)
  (and (bred/find-file! (string-append bagit/root "/" rel))
       (begin (bred/goto-line! (bagit/max 1 line)) #t)))

(define (bagit/visit!)
  (let* ((r (bagit/row-here)) (kind (bagit/r-kind r)))
    (case kind
      ((commit) (bagit/show-commit (vector-ref (list-ref bagit/recent (bagit/r-file r)) 0)))
      ((stash) (let ((ref (car (list-ref bagit/stashes (bagit/r-file r)))))
                 (bagit/view! "*bagit-diff*" (string-append "Bagit Stash " ref " - q close") (list "stash" "show" "-p" "--no-color" ref))))
      ((file hunk diff) (bagit/visit-file! (bagit/f-path (bagit/row-file r)) (bagit/r-target r)))
      (else #f))))
