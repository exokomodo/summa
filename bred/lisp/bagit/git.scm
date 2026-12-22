; bagit: strings, running git, and parsing its output.
; Loaded by bagit/main.scm. Reloading this file keeps the state below.

; A variable that keeps its value when the file is loaded again.
(define-syntax bagit/defvar
  (syntax-rules ()
    ((_ name init) (define name (guard (e (#t init)) name)))))

; ── Strings ──────────────────────────────────────────────────────────────────

(define (bagit/prefix? p s)
  (and (<= (string-length p) (string-length s)) (string=? p (substring s 0 (string-length p)))))

(define (bagit/after p s) (substring s (string-length p) (string-length s)))

(define (bagit/split s ch)
  (let loop ((i 0) (start 0) (acc '()))
    (cond ((= i (string-length s)) (reverse (cons (substring s start i) acc)))
          ((char=? (string-ref s i) ch) (loop (+ i 1) (+ i 1) (cons (substring s start i) acc)))
          (else (loop (+ i 1) start acc)))))

; Lines without their newline; a final newline does not add an empty line.
(define (bagit/lines text)
  (let ((ls (map (lambda (l)
                   (let ((n (string-length l)))
                     (if (and (> n 0) (char=? (string-ref l (- n 1)) #\return)) (substring l 0 (- n 1)) l)))
                 (bagit/split text #\newline))))
    (if (and (pair? ls) (string=? (car (reverse ls)) "")) (reverse (cdr (reverse ls))) ls)))

(define (bagit/join strs sep)
  (if (null? strs)
      ""
      (apply string-append (car strs) (map (lambda (s) (string-append sep s)) (cdr strs)))))

(define (bagit/trim s)
  (let loop ((e (string-length s)))
    (if (and (> e 0) (char-whitespace? (string-ref s (- e 1)))) (loop (- e 1)) (substring s 0 e))))

(define (bagit/blank? s)
  (let loop ((i 0))
    (or (= i (string-length s)) (and (char-whitespace? (string-ref s i)) (loop (+ i 1))))))

(define (bagit/index s needle)
  (let ((n (string-length needle)) (m (string-length s)))
    (let loop ((i 0))
      (cond ((> (+ i n) m) #f) ((string=? needle (substring s i (+ i n))) i) (else (loop (+ i 1)))))))

; The rest of s after n space-separated fields.
(define (bagit/skip-fields s n)
  (let loop ((i 0) (n n))
    (cond ((= n 0) (substring s i (string-length s)))
          ((= i (string-length s)) "")
          ((char=? (string-ref s i) #\space) (loop (+ i 1) (- n 1)))
          (else (loop (+ i 1) n)))))

(define (bagit/pad s w)
  (if (>= (string-length s) w) s (string-append s (make-string (- w (string-length s)) #\space))))

; The built-in max and min return inexact numbers.
(define (bagit/max a b) (if (> a b) a b))
(define (bagit/min a b) (if (< a b) a b))

; Columns are byte offsets.
(define (bagit/bytes s) (bytevector-length (string->utf8 s)))

(define (bagit/dirname path)
  (let loop ((i (- (string-length path) 1)))
    (cond ((< i 0) "") ((char=? (string-ref path i) #\/) (substring path 0 (bagit/max i 1))) (else (loop (- i 1))))))

(define (bagit/ref alist key default)
  (let ((p (assq key alist))) (if p (cdr p) default)))

; ── Running git ──────────────────────────────────────────────────────────────

(bagit/defvar bagit/root "")
(bagit/defvar bagit/process-log '())
(bagit/defvar bagit/running #f)
(bagit/defvar bagit/last-ok #t)

(define bagit/env '(("GIT_TERMINAL_PROMPT" . "0") ("LC_ALL" . "C")))

(define (bagit/cmd-string argv)
  (bagit/join (map (lambda (a) (if (or (string=? a "") (bagit/index a " ")) (string-append "\"" a "\"") a)) argv) " "))

(define (bagit/log! text)
  (set! bagit/process-log (cons text bagit/process-log))
  (if (> (length bagit/process-log) 400) (set! bagit/process-log (bagit/take bagit/process-log 300)))
  (if (member "*bagit-process*" (bred/buffer-list)) (bred/revert-buffer! "*bagit-process*")))

(define (bagit/take l n) (if (or (= n 0) (null? l)) '() (cons (car l) (bagit/take (cdr l) (- n 1)))))

(define (bagit/with-nl s) (if (or (string=? s "") (char=? (string-ref s (- (string-length s) 1)) #\newline)) s (string-append s "\n")))

; Runs git synchronously in dir. Returns (ok stdout stderr exit).
(define (bagit/run-in dir args stdin log?)
  (let* ((argv (cons "git" args))
         (res (guard (e (#t (list (cons 'exit 127) (cons 'stdout "")
                                  (cons 'stderr (if (error-object? e) (error-object-message e) "cannot run git")))))
                (if stdin
                    (bred/process-run argv #:cwd dir #:env bagit/env #:stdin stdin)
                    (bred/process-run argv #:cwd dir #:env bagit/env))))
         (code (bagit/ref res 'exit 1))
         (out (bagit/ref res 'stdout ""))
         (err (bagit/ref res 'stderr "")))
    (if (or log? (not (= code 0)))
        (bagit/log! (string-append "$ " (bagit/cmd-string argv) " (exit " (number->string code) ")\n"
                                   (bagit/with-nl out) (bagit/with-nl err) "\n")))
    (list (= code 0) out err code)))

(define (bagit/run args . opt)
  (bagit/run-in (if (string=? bagit/root "") "." bagit/root) args #f (and (pair? opt) (car opt))))

(define (bagit/run-stdin args stdin) (bagit/run-in bagit/root args stdin #t))

(define (bagit/out args) (let ((r (bagit/run args))) (if (car r) (cadr r) "")))

; Runs git in the background; the status refreshes when it ends.
(define (bagit/run-async args)
  (cond (bagit/running (bred/message! "Bagit: a git command is already running") #f)
        (else
         (let ((argv (cons "git" args)))
           (set! bagit/running #t)
           (bagit/log! (string-append "$ " (bagit/cmd-string argv) "\n"))
           (guard (e (#t (set! bagit/running #f)
                         (bred/message! (string-append "Bagit: " (if (error-object? e) (error-object-message e) "cannot run git")))
                         #f))
             (bred/process-start argv #:cwd bagit/root #:env bagit/env
                                 #:on-output (lambda (text) (bagit/async-output text))
                                 #:on-exit (lambda (code) (bagit/async-done argv code)))
             (bred/message! (string-append "Running: " (bagit/cmd-string argv)))
             #t)))))

(bagit/defvar bagit/async-text "")

(define (bagit/async-output text) (set! bagit/async-text (string-append bagit/async-text text)))

(define (bagit/async-done argv code)
  (let ((text bagit/async-text))
    (set! bagit/async-text "")
    (set! bagit/running #f)
    (set! bagit/last-ok (= code 0))
    (bagit/log! (string-append (bagit/with-nl text) "(exit " (number->string code) ")\n\n"))
    (bagit/refresh!)
    (bred/message! (string-append (bagit/cmd-string argv) (if (= code 0) " finished" " failed ($ for log)")))))

; ── Parsing ──────────────────────────────────────────────────────────────────

; A file: #(path orig-path status diff); a diff: #(header hunks);
; a hunk: #(header old-start new-start lines); a line: #(kind old new raw), kind is ctx, add, del, or nonl.
(define (bagit/file path orig status) (vector path orig status #f))
(define (bagit/f-path f) (vector-ref f 0))
(define (bagit/f-orig f) (vector-ref f 1))
(define (bagit/f-status f) (vector-ref f 2))
(define (bagit/f-diff f) (vector-ref f 3))
(define (bagit/f-hunks f) (if (bagit/f-diff f) (vector-ref (bagit/f-diff f) 1) '()))
(define (bagit/h-header h) (vector-ref h 0))
(define (bagit/h-old h) (vector-ref h 1))
(define (bagit/h-new h) (vector-ref h 2))
(define (bagit/h-lines h) (vector-ref h 3))
(define (bagit/l-kind l) (vector-ref l 0))
(define (bagit/l-target l) (if (> (vector-ref l 2) 0) (vector-ref l 2) (vector-ref l 1)))
(define (bagit/l-raw l) (vector-ref l 3))

(define (bagit/xy-label c)
  (case c
    ((#\M) "modified") ((#\T) "typechange") ((#\A) "new file") ((#\D) "deleted")
    ((#\R) "renamed") ((#\C) "copied") ((#\U) "unmerged") (else "changed")))

; Returns (old-start . new-start) of "@@ -a,b +c,d @@", or #f.
(define (bagit/parse-hunk-header line)
  (and (bagit/prefix? "@@ -" line)
       (let* ((parts (bagit/split line #\space))
              (num (lambda (s) (string->number (car (bagit/split (substring s 1 (string-length s)) #\,))))))
         (and (>= (length parts) 3)
              (let ((o (num (list-ref parts 1))) (n (num (list-ref parts 2))))
                (and o n (cons o n)))))))

; Parses `git diff` output into a list of (paths . diff), paths being (new old).
(define (bagit/parse-diff text)
  (let loop ((ls (bagit/lines text)) (blocks '()) (hdr '()) (new "") (old "") (in-hdr #f) (hunks '()) (cur #f) (o 0) (n 0))
    (define (close-hunk)
      (if cur (cons (vector (vector-ref cur 0) (vector-ref cur 1) (vector-ref cur 2) (reverse (vector-ref cur 3))) hunks) hunks))
    (define (close-block)
      (if (or (pair? hdr) (pair? hunks) cur)
          (cons (cons (list new old) (vector (apply string-append (map (lambda (l) (string-append l "\n")) (reverse hdr)))
                                             (reverse (close-hunk))))
                blocks)
          blocks))
    (if (null? ls)
        (reverse (close-block))
        (let ((l (car ls)) (rest (cdr ls)))
          (cond
           ((bagit/prefix? "diff --git " l)
            (let* ((body (bagit/after "diff --git " l)) (sep (bagit/index body " b/"))
                   (o-p (if (and sep (bagit/prefix? "a/" body)) (substring body 2 sep) ""))
                   (n-p (if sep (substring body (+ sep 3) (string-length body)) "")))
              (loop rest (close-block) (list l) n-p o-p #t '() #f 0 0)))
           ((bagit/prefix? "@@ " l)
            (let ((hh (or (bagit/parse-hunk-header l) (cons 0 0))))
              (loop rest blocks hdr new old #f (close-hunk) (vector l (car hh) (cdr hh) '()) (car hh) (cdr hh))))
           (in-hdr
            (loop rest blocks (cons l hdr)
                  (if (bagit/prefix? "+++ b/" l) (bagit/after "+++ b/" l) new)
                  (if (bagit/prefix? "--- a/" l) (bagit/after "--- a/" l) old)
                  #t hunks cur o n))
           ((and cur (> (string-length l) 0))
            (let* ((c (string-ref l 0))
                   (kind (case c ((#\+) 'add) ((#\-) 'del) ((#\\) 'nonl) (else 'ctx)))
                   (line (vector kind (if (memq kind '(del ctx)) o 0) (if (memq kind '(add ctx)) n 0) l)))
              (vector-set! cur 3 (cons line (vector-ref cur 3)))
              (loop rest blocks hdr new old #f hunks cur (if (memq kind '(del ctx)) (+ o 1) o)
                    (if (memq kind '(add ctx)) (+ n 1) n))))
           (else (loop rest blocks hdr new old in-hdr hunks cur o n)))))))

(define (bagit/attach-diffs! files text)
  (let ((blocks (bagit/parse-diff text)))
    (for-each (lambda (f)
                (let ((b (or (bagit/find (lambda (b) (string=? (car (car b)) (bagit/f-path f))) blocks)
                             (bagit/find (lambda (b) (string=? (cadr (car b)) (bagit/f-path f))) blocks))))
                  (if b (vector-set! f 3 (cdr b)))))
              files)))

(define (bagit/find pred l) (cond ((null? l) #f) ((pred (car l)) (car l)) (else (bagit/find pred (cdr l)))))

; Parses `git status --porcelain=v2 --branch` into an alist.
(define (bagit/parse-status text)
  (let loop ((ls (bagit/lines text)) (st '()) (untracked '()) (unstaged '()) (staged '()))
    (if (null? ls)
        (append (list (cons 'untracked (reverse untracked)) (cons 'unstaged (reverse unstaged)) (cons 'staged (reverse staged))) st)
        (let ((l (car ls)) (rest (cdr ls)))
          (define (kv k v) (loop rest (cons (cons k v) st) untracked unstaged staged))
          (cond
           ((bagit/prefix? "# branch.oid " l) (kv 'oid (bagit/after "# branch.oid " l)))
           ((bagit/prefix? "# branch.head " l) (kv 'head (bagit/after "# branch.head " l)))
           ((bagit/prefix? "# branch.upstream " l) (kv 'upstream (bagit/after "# branch.upstream " l)))
           ((bagit/prefix? "# branch.ab " l)
            (let ((ab (bagit/split (bagit/after "# branch.ab " l) #\space)))
              (loop rest (append (list (cons 'ahead (substring (car ab) 1 (string-length (car ab))))
                                       (cons 'behind (substring (cadr ab) 1 (string-length (cadr ab)))))
                                 st)
                    untracked unstaged staged)))
           ((bagit/prefix? "? " l) (loop rest st (cons (bagit/file (bagit/after "? " l) "" "untracked") untracked) unstaged staged))
           ((and (>= (string-length l) 5) (memv (string-ref l 0) '(#\1 #\2 #\u)))
            (let* ((x (string-ref l 2)) (y (string-ref l 3))
                   (rest-path (bagit/skip-fields l (case (string-ref l 0) ((#\1) 8) ((#\2) 9) (else 10))))
                   (tab (bagit/index rest-path "\t"))
                   (path (if tab (substring rest-path 0 tab) rest-path))
                   (orig (if tab (substring rest-path (+ tab 1) (string-length rest-path)) "")))
              (if (char=? (string-ref l 0) #\u)
                  (loop rest st untracked (cons (bagit/file path "" "unmerged") unstaged) staged)
                  (loop rest st untracked
                        (if (char=? y #\.) unstaged (cons (bagit/file path "" (bagit/xy-label y)) unstaged))
                        (if (char=? x #\.) staged (cons (bagit/file path orig (bagit/xy-label x)) staged))))))
           (else (loop rest st untracked unstaged staged)))))))

; ── Patches for hunk and region staging ──────────────────────────────────────

; Builds a patch for one hunk of file f. With a selection (d0 . d1) of line indexes, only those changes go in:
; going forward an unselected + is dropped and an unselected - becomes context; in reverse the other way around.
(define (bagit/build-patch f h reverse? sel)
  (let ((header (vector-ref (bagit/f-diff f) 0)))
    (if (not sel)
        (string-append header (bagit/h-header h) "\n"
                       (apply string-append (map (lambda (l) (string-append (bagit/l-raw l) "\n")) (bagit/h-lines h))))
        (let loop ((ls (bagit/h-lines h)) (i 0) (body '()) (oc 0) (nc 0) (any #f) (prev #f))
          (if (null? ls)
              (and any
                   (let ((os (if (= oc 0) (bagit/max 0 (- (bagit/h-old h) 1)) (bagit/h-old h)))
                         (ns (if (= nc 0) (bagit/max 0 (- (bagit/h-new h) 1)) (bagit/h-new h))))
                     (string-append header "@@ -" (number->string os) "," (number->string oc)
                                    " +" (number->string ns) "," (number->string nc) " @@\n"
                                    (apply string-append (reverse body)))))
              (let* ((l (car ls)) (raw (bagit/l-raw l)) (kind (bagit/l-kind l))
                     (in (and (>= i (car sel)) (<= i (cdr sel))))
                     (drop (if reverse? 'del 'add))
                     (line (string-append raw "\n"))
                     (as-ctx (string-append " " (substring raw 1 (string-length raw)) "\n")))
                (cond
                 ((eq? kind 'ctx) (loop (cdr ls) (+ i 1) (cons line body) (+ oc 1) (+ nc 1) any #t))
                 ((eq? kind 'nonl) (loop (cdr ls) (+ i 1) (if prev (cons line body) body) oc nc any prev))
                 (in (loop (cdr ls) (+ i 1) (cons line body) (if (eq? kind 'del) (+ oc 1) oc)
                           (if (eq? kind 'add) (+ nc 1) nc) #t #t))
                 ((eq? kind drop) (loop (cdr ls) (+ i 1) body oc nc any #f))
                 (else (loop (cdr ls) (+ i 1) (cons as-ctx body) (+ oc 1) (+ nc 1) any #t)))))))))
