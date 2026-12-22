; bagit: commits, branches, stashes, remotes, history rewriting, and the log, diff and process views.

; ── Switches ─────────────────────────────────────────────────────────────────

(bagit/defvar bagit/flags '((log-graph . #t) (log-decorate . #t)))

(define (bagit/flag name) (bagit/ref bagit/flags name #f))
(define (bagit/set-flag! name on) (set! bagit/flags (cons (cons name on) (bagit/remove-key name bagit/flags))))
(define (bagit/opt name arg) (if (bagit/flag name) (list arg) '()))

; ── Commit ───────────────────────────────────────────────────────────────────

(bagit/defvar bagit/commit-mode 'normal)

(define (bagit/commit-flags) (append (bagit/opt 'commit-signoff "--signoff") (bagit/opt 'commit-no-verify "--no-verify")))

; mode is normal, amend, extend, or reword. extend amends HEAD with the index at once.
(define (bagit/commit-open mode)
  (cond
   ((string=? bagit/root "") #f)
   ((eq? mode 'extend)
    (bagit/done! (bagit/run (append '("commit" "--amend" "--no-edit") (bagit/opt 'commit-all "--all") (bagit/commit-flags)) #t)
                 "Extended HEAD commit" "Extend failed; press $ for log"))
   (else
    (let* ((msg (if (and (memq mode '(amend reword)) (not (bagit/unborn?)))
                    (string-append (bagit/trim (bagit/out '("log" "-1" "--format=%B" "HEAD"))) "\n")
                    "\n"))
           (stat (if (null? (bagit/files 'staged)) '() (bagit/lines (bagit/out '("diff" "--cached" "--stat"))))))
      (set! bagit/commit-mode mode)
      (bred/switch-buffer! "*bagit-commit*")
      (bred/set-buffer-mode! "Bagit-Commit")
      (bred/set-buffer-text!
       (string-append msg "\n# Commit message for " (if (string=? (bagit/branch) "") "HEAD" (bagit/branch))
                      "\n# C-c C-c to commit, C-c C-k to abort. Lines starting with '#' are ignored.\n"
                      bagit/commit-bar "\n"
                      (if (null? stat) "" (apply string-append "#\n" (map (lambda (l) (string-append "# " l "\n")) stat))))
       #t)
      (bagit/add-commit-buttons!)
      (bred/message! "Bagit commit: C-c C-c finish, C-c C-k abort")
      #t))))

(define bagit/commit-bar "# [Commit] [Abort] [-a] [-s] [--no-verify]")

(define (bagit/add-commit-buttons!)
  (let ((line (let loop ((ls (bagit/lines (bred/buffer-text))) (n 1))
                (cond ((null? ls) #f) ((string=? (car ls) bagit/commit-bar) n) (else (loop (cdr ls) (+ n 1)))))))
    (if line
        (for-each (lambda (b)
                    (let ((col (bagit/index bagit/commit-bar (car b))))
                      (bred/add-button! line col (+ col (string-length (car b))) (lambda () (bagit/commit-button (cdr b))))))
                  '(("[Commit]" . commit) ("[Abort]" . abort) ("[-a]" . commit-all) ("[-s]" . commit-signoff)
                    ("[--no-verify]" . commit-no-verify))))))

(define (bagit/commit-button what)
  (case what
    ((commit) (bagit/commit-finish!))
    ((abort) (bagit/commit-abort!))
    (else (bagit/set-flag! what (not (bagit/flag what)))
          (bred/message! (string-append (symbol->string what) (if (bagit/flag what) " on" " off"))))))

(define (bagit/leave-commit!)
  (if (member "*bagit-commit*" (bred/buffer-list)) (bred/kill-buffer! "*bagit-commit*"))
  (if (member "*bagit*" (bred/buffer-list)) (bred/switch-buffer! "*bagit*")))

(define (bagit/commit-finish!)
  (if (not (string=? (bred/buffer-name) "*bagit-commit*")) (bred/switch-buffer! "*bagit-commit*"))
  (let ((msg (apply string-append
                    (map (lambda (l) (string-append l "\n"))
                         (let keep ((ls (bagit/lines (bred/buffer-text))))
                           (cond ((null? ls) '())
                                 ((bagit/prefix? "#" (car ls)) (keep (cdr ls)))
                                 (else (cons (car ls) (keep (cdr ls))))))))))
    (if (bagit/blank? msg)
        (begin (bred/message! "Commit aborted: empty message") #f)
        (let ((r (bagit/run-stdin (append '("commit" "-F" "-")
                                          (case bagit/commit-mode ((amend) '("--amend")) ((reword) '("--amend" "--only")) (else '()))
                                          (if (eq? bagit/commit-mode 'reword) '() (bagit/opt 'commit-all "--all"))
                                          (bagit/commit-flags))
                                  msg)))
          (if (car r)
              (begin (bagit/leave-commit!) (bagit/refresh!)
                     (bred/message! (string-append "Committed " (bagit/st 'head-oid "") " " (bagit/st 'head-subject ""))) #t)
              (begin (bred/message! "Commit failed; press $ for log") #f))))))

(define (bagit/commit-abort!)
  (bagit/leave-commit!)
  (bred/message! "Commit aborted")
  #t)

; ── Branches ─────────────────────────────────────────────────────────────────

(define (bagit/git! args ok fail) (bagit/done! (bagit/run args #t) ok fail))

(define (bagit/checkout name)
  (bagit/git! (list "checkout" name) (string-append "Switched to " name) (string-append "Checkout " name " failed ($ log)")))

(define (bagit/branch-create name checkout?)
  (bagit/git! (if checkout? (list "checkout" "-b" name) (list "branch" name))
              (string-append (if checkout? "Created & switched to " "Created branch ") name)
              (string-append "Branch create " name " failed ($ log)")))

(define (bagit/branch-delete name)
  (bagit/git! (list "branch" (if (bagit/flag 'branch-force) "-D" "-d") name)
              (string-append "Deleted branch " name) (string-append "Delete branch " name " failed ($ log)")))

(define (bagit/branch-rename old new)
  (bagit/git! (if (string=? old "") (list "branch" "-m" new) (list "branch" "-m" old new))
              (string-append "Renamed branch to " new) "Rename branch failed ($ log)"))

(define (bagit/branches all?)
  (bagit/lines (bagit/out (append '("branch") (if all? '("-a") '()) '("--format=%(refname:short)")))))

; ── Stashes ──────────────────────────────────────────────────────────────────

(define (bagit/stash-push message staged-only?)
  (and (not (string=? bagit/root ""))
       (bagit/git! (append '("stash" "push")
                           (if staged-only? '("--staged")
                               (append (bagit/opt 'stash-untracked "--include-untracked") (bagit/opt 'stash-keep-index "--keep-index")))
                           (if (string=? message "") '() (list "-m" message)))
                   "Stashed changes" "Stash push failed ($ log)")))

(define (bagit/stash-apply ref pop?)
  (bagit/git! (list "stash" (if pop? "pop" "apply") ref)
              (string-append (if pop? "Popped " "Applied ") ref) "Stash failed ($ log)"))

(define (bagit/stash-drop-request ref)
  (bagit/confirm (string-append "Drop " ref)
                 (lambda () (bagit/git! (list "stash" "drop" ref) (string-append "Dropped " ref) "Stash drop failed ($ log)"))))

; ── Remotes (in the background) ──────────────────────────────────────────────

(define (bagit/fetch all?)
  (and (not (string=? bagit/root ""))
       (bagit/run-async (append '("fetch") (if all? '("--all") '()) (bagit/opt 'fetch-prune "--prune") (bagit/opt 'fetch-tags "--tags")))))

(define (bagit/remote-args remote branch)
  (append (if (and remote (not (string=? remote ""))) (list remote) '()) (if (and branch (not (string=? branch ""))) (list branch) '())))

(define (bagit/pull remote branch)
  (and (not (string=? bagit/root ""))
       (bagit/run-async (append '("pull") (cond ((bagit/flag 'pull-rebase) '("--rebase")) ((bagit/flag 'pull-ff-only) '("--ff-only")) (else '()))
                                (bagit/remote-args remote branch)))))

(define (bagit/push remote branch)
  (and (not (string=? bagit/root ""))
       (bagit/run-async (append '("push") (bagit/opt 'push-force-lease "--force-with-lease") (bagit/opt 'push-set-upstream "--set-upstream")
                                (bagit/opt 'push-tags "--tags") (bagit/remote-args remote branch)))))

; "remote branch", or just "branch" for origin.
(define (bagit/remote-prompt op)
  (bred/read-string "Remote branch (empty = default): "
                    (lambda (answer)
                      (let* ((sp (bagit/index answer " "))
                             (remote (cond (sp (substring answer 0 sp)) ((string=? answer "") #f) (else "origin")))
                             (branch (cond (sp (bagit/trim (substring answer (+ sp 1) (string-length answer)))) ((string=? answer "") #f) (else answer))))
                        (if (eq? op 'push) (bagit/push remote branch) (bagit/pull remote branch))))))

; ── Merge, rebase, cherry-pick, reset ────────────────────────────────────────

(define (bagit/always! args ok fail)
  (let ((r (bagit/run args #t)))
    (bagit/refresh!)
    (bred/message! (if (car r) ok fail))
    (car r)))

(define (bagit/merge ref)
  (bagit/always! (append '("merge") (bagit/opt 'merge-no-ff "--no-ff") (bagit/opt 'merge-squash "--squash") (list ref))
                 (string-append "Merged " ref) (string-append "Merge " ref " stopped ($ log)")))

(define (bagit/merge-op op) (bagit/always! (list "merge" op) (string-append "Merge " op " done") (string-append "Merge " op " failed ($ log)")))

(define (bagit/rebase ref)
  (bagit/always! (list "rebase" ref) (string-append "Rebased onto " ref) (string-append "Rebase onto " ref " stopped ($ log)")))

(define (bagit/rebase-op op) (bagit/always! (list "rebase" op) (string-append "Rebase " op " done") (string-append "Rebase " op " failed ($ log)")))

(define (bagit/cherry-pick ref)
  (bagit/always! (append '("cherry-pick") (bagit/opt 'cherry-origin "-x") (bagit/opt 'cherry-no-commit "-n") (list ref))
                 (string-append "Cherry-picked " ref) (string-append "Cherry-pick " ref " failed ($ log)")))

(define (bagit/cherry-pick-op op)
  (bagit/always! (list "cherry-pick" op) (string-append "Cherry-pick " op " done") (string-append "Cherry-pick " op " failed ($ log)")))

(define (bagit/reset mode ref)
  (bagit/git! (list "reset" mode ref) (string-append "Reset " mode " " ref) "Reset failed ($ log)"))

(define (bagit/reset-prompt mode)
  (bred/completing-read (string-append "Reset " mode " to: ") (lambda (input) (append (bagit/branches #t) '("HEAD" "HEAD~1")))
                        (lambda (ref)
                          (if (string=? mode "--hard")
                              (bagit/confirm (string-append "Hard reset --hard to " ref) (lambda () (bagit/reset "--hard" ref)))
                              (bagit/reset mode ref)))
                        #:initial (bagit/commit-here (if (string=? mode "--soft") "HEAD~1" "HEAD"))))

(define (bagit/ref-prompt prompt proc . initial)
  (bred/completing-read prompt (lambda (input) (bagit/branches #t)) proc #:initial (if (pair? initial) (car initial) "")))

; ── Views ────────────────────────────────────────────────────────────────────

(bagit/defvar bagit/views '())   ; alist from buffer name to (title . git-args)

; Shows the output of git in a read-only view; g runs it again.
(define (bagit/view! name title args)
  (set! bagit/views (cons (cons name (cons title args)) (bagit/remove-key name bagit/views)))
  (let ((ok (bred/create-special-buffer! name "Bagit-View" #:revert (lambda () (bagit/render-view! name)))))
    (bred/switch-buffer! name)
    (bred/goto-line! 1)
    ok))

(define (bagit/render-view! name)
  (let* ((v (cdr (assoc name bagit/views))) (r (bagit/run (cdr v))))
    (bred/set-buffer-text!
     (string-append (car v) "\n\n"
                    (cond ((not (string=? (list-ref r 1) "")) (list-ref r 1))
                          ((not (car r)) (list-ref r 2))
                          (else "(no output)\n"))))))

(define (bagit/show-log all? oneline?)
  (and (not (string=? bagit/root ""))
       (bagit/view! "*bagit-log*" (string-append "Bagit Log (" (if all? "--all" "HEAD") ") - RET show commit, q close")
                    (append '("log" "-n" "100") (if all? '("--all") '()) (bagit/opt 'log-graph "--graph") (bagit/opt 'log-decorate "--decorate")
                            (if oneline? '("--oneline") '("--format=%h %ad %an %d %s")) '("--date=short")
                            (if (and (bagit/flag 'log-stat) (not oneline?)) '("--stat") '())))))

(define (bagit/show-diff what)
  (and (not (string=? bagit/root ""))
       (bagit/view! "*bagit-diff*"
                    (string-append "Bagit Diff ("
                                   (cond ((string=? what "head") "working tree vs HEAD") (else what))
                                   ") - RET visit, q close")
                    (append '("-c" "core.quotepath=false" "diff" "--no-color" "--no-ext-diff")
                            (bagit/opt 'diff-ignore-ws "-w") (bagit/opt 'diff-stat "--stat")
                            (cond ((string=? what "unstaged") '()) ((string=? what "staged") '("--cached"))
                                  ((string=? what "head") '("HEAD")) (else (list what)))))))

(define (bagit/show-commit ref)
  (bagit/view! "*bagit-diff*" (string-append "Bagit Commit " ref " - RET visit, q close")
               (list "-c" "core.quotepath=false" "show" "--no-color" "--stat" "--patch" ref)))

(define (bagit/process!)
  (bred/create-special-buffer! "*bagit-process*" "Bagit-View"
                               #:revert (lambda ()
                                          (bred/set-buffer-text! (apply string-append "; *bagit-process* - git command log\n" (reverse bagit/process-log)))
                                          (bred/goto-line! (bred/line-count))))
  (bred/switch-buffer! "*bagit-process*")
  (bred/goto-line! (bred/line-count))
  #t)

; RET in a view: show the commit of a log line, or visit the line of a diff.
(define (bagit/view-visit!)
  (let* ((lines (list->vector (bagit/lines (bred/buffer-text)))) (n (bred/point-line))
         (line (if (<= n (vector-length lines)) (vector-ref lines (- n 1)) "")))
    (cond
     ((string=? (bred/buffer-name) "*bagit-log*")
      (let* ((start (let skip ((i 0)) (if (and (< i (string-length line)) (memv (string-ref line i) '(#\* #\| #\/ #\\ #\space #\_ #\.))) (skip (+ i 1)) i)))
             (end (let hex ((i start)) (if (and (< i (string-length line)) (memv (char-downcase (string-ref line i)) (string->list "0123456789abcdef"))) (hex (+ i 1)) i))))
        (and (>= (- end start) 7) (bagit/show-commit (substring line start end)))))
     ((string=? (bred/buffer-name) "*bagit-diff*")
      (let loop ((i (- n 1)) (after 0) (hunk #f))
        (if (< i 0)
            #f
            (let ((l (vector-ref lines i)))
              (cond ((bagit/prefix? "+++ b/" l)
                     (and hunk (bagit/visit-file! (bagit/after "+++ b/" l) (+ hunk after))))
                    ((and (not hunk) (bagit/prefix? "@@ " l))
                     (loop (- i 1) after (cdr (or (bagit/parse-hunk-header l) (cons 1 1)))))
                    ((and (not hunk) (< i (- n 1)) (> (string-length l) 0) (memv (string-ref l 0) '(#\space #\+)))
                     (loop (- i 1) (+ after 1) hunk))
                    (else (loop (- i 1) after hunk)))))))
     (else #f))))
