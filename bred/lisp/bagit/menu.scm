; bagit: transient menus. A menu shows in a window at the bottom: `-` then a letter flips a switch, a letter
; runs an action, q, ESC or C-g closes it, and every line can be clicked.

(bagit/defvar bagit/menu #f)          ; the open menu, or #f
(bagit/defvar bagit/menu-waiting #f)  ; #t after `-`

(define (bagit/sw key label flag) (list 'switch key label flag))
(define (bagit/act key label thunk) (list 'action key label thunk))

(define (bagit/menus)
  (list
   (list 'commit "Commit"
         (bagit/sw #\a "all (--all)" 'commit-all) (bagit/sw #\s "signoff (DCO)" 'commit-signoff) (bagit/sw #\n "--no-verify" 'commit-no-verify)
         (bagit/act #\c "Commit" (lambda () (bagit/commit-open 'normal)))
         (bagit/act #\a "Amend" (lambda () (bagit/commit-open 'amend)))
         (bagit/act #\e "Extend (no-edit)" (lambda () (bagit/commit-open 'extend)))
         (bagit/act #\w "Reword" (lambda () (bagit/commit-open 'reword))))
   (list 'branch "Branch"
         (bagit/sw #\f "force delete (-D)" 'branch-force)
         (bagit/act #\b "Checkout" (lambda () (bagit/ref-prompt "Checkout branch/ref: " (lambda (r) (bagit/checkout r)))))
         (bagit/act #\c "Create & checkout" (lambda () (bred/read-string "Create & checkout branch: " (lambda (n) (bagit/branch-create n #t)))))
         (bagit/act #\n "New branch" (lambda () (bred/read-string "New branch name: " (lambda (n) (bagit/branch-create n #f)))))
         (bagit/act #\k "Delete" (lambda () (bred/completing-read "Delete branch: " (lambda (i) (bagit/branches #f)) (lambda (n) (bagit/branch-delete n)))))
         (bagit/act #\r "Rename" (lambda ()
                                   (let ((old (if (string=? (bagit/branch) "") "HEAD" (bagit/branch))))
                                     (bred/read-string (string-append "Rename " old " to: ") (lambda (n) (bagit/branch-rename old n)) #:initial old)))))
   (list 'pull "Pull"
         (bagit/sw #\r "--rebase" 'pull-rebase) (bagit/sw #\f "--ff-only" 'pull-ff-only)
         (bagit/act #\u "Pull default" (lambda () (bagit/pull #f #f)))
         (bagit/act #\p "Pull branch..." (lambda () (bagit/remote-prompt 'pull)))
         (bagit/act #\e "Pull elsewhere..." (lambda () (bagit/remote-prompt 'pull))))
   (list 'push "Push"
         (bagit/sw #\f "--force-with-lease" 'push-force-lease) (bagit/sw #\u "--set-upstream" 'push-set-upstream) (bagit/sw #\t "--tags" 'push-tags)
         (bagit/act #\p "Push default" (lambda () (bagit/push #f #f)))
         (bagit/act #\u "Push upstream..." (lambda () (bagit/remote-prompt 'push)))
         (bagit/act #\e "Push elsewhere..." (lambda () (bagit/remote-prompt 'push))))
   (list 'fetch "Fetch"
         (bagit/sw #\p "--prune" 'fetch-prune) (bagit/sw #\t "--tags" 'fetch-tags)
         (bagit/act #\a "Fetch all" (lambda () (bagit/fetch #t)))
         (bagit/act #\p "Fetch default" (lambda () (bagit/fetch #f))))
   (list 'log "Log"
         (bagit/sw #\g "--graph" 'log-graph) (bagit/sw #\d "--decorate" 'log-decorate) (bagit/sw #\s "--stat" 'log-stat)
         (bagit/act #\l "Log current" (lambda () (bagit/show-log #f #f)))
         (bagit/act #\a "Log all" (lambda () (bagit/show-log #t #f)))
         (bagit/act #\o "Log oneline" (lambda () (bagit/show-log #f #t))))
   (list 'diff "Diff"
         (bagit/sw #\w "ignore whitespace" 'diff-ignore-ws) (bagit/sw #\s "--stat" 'diff-stat)
         (bagit/act #\u "Unstaged diff" (lambda () (bagit/show-diff "unstaged")))
         (bagit/act #\s "Staged diff" (lambda () (bagit/show-diff "staged")))
         (bagit/act #\w "Worktree vs HEAD" (lambda () (bagit/show-diff "head")))
         (bagit/act #\r "Diff range..." (lambda () (bred/read-string "Diff range (e.g. HEAD~1..HEAD): "
                                                                     (lambda (r) (bagit/show-diff (if (string=? r "") "unstaged" r)))
                                                                     #:initial "HEAD~1..HEAD"))))
   (list 'stash "Stash"
         (bagit/sw #\u "--include-untracked" 'stash-untracked) (bagit/sw #\k "--keep-index" 'stash-keep-index)
         (bagit/act #\z "Push stash..." (lambda () (bred/read-string "Stash message (optional): " (lambda (m) (bagit/stash-push m #f)))))
         (bagit/act #\i "Stash staged" (lambda () (bagit/stash-push "" #t)))
         (bagit/act #\w "Stash worktree" (lambda ()
                                           (let ((u (bagit/flag 'stash-untracked)))
                                             (bagit/set-flag! 'stash-untracked #f)
                                             (bagit/stash-push "" #f)
                                             (bagit/set-flag! 'stash-untracked u))))
         (bagit/act #\p "Pop" (lambda () (bagit/stash-apply (bagit/stash-here) #t)))
         (bagit/act #\a "Apply" (lambda () (bagit/stash-apply (bagit/stash-here) #f)))
         (bagit/act #\k "Drop" (lambda () (bagit/stash-drop-request (bagit/stash-here)))))
   (list 'rebase "Rebase"
         (bagit/act #\r "Rebase onto..." (lambda () (bagit/ref-prompt "Rebase onto branch/ref: " (lambda (r) (bagit/rebase r)))))
         (bagit/act #\c "Continue" (lambda () (bagit/rebase-op "--continue")))
         (bagit/act #\a "Abort" (lambda () (bagit/rebase-op "--abort")))
         (bagit/act #\s "Skip" (lambda () (bagit/rebase-op "--skip"))))
   (list 'merge "Merge"
         (bagit/sw #\n "--no-ff" 'merge-no-ff) (bagit/sw #\s "--squash" 'merge-squash)
         (bagit/act #\m "Merge branch..." (lambda () (bagit/ref-prompt "Merge branch/ref: " (lambda (r) (bagit/merge r)))))
         (bagit/act #\c "Continue" (lambda () (bagit/merge-op "--continue")))
         (bagit/act #\a "Abort" (lambda () (bagit/merge-op "--abort"))))
   (list 'reset "Reset"
         (bagit/act #\s "Soft reset..." (lambda () (bagit/reset-prompt "--soft")))
         (bagit/act #\m "Mixed reset..." (lambda () (bagit/reset-prompt "--mixed")))
         (bagit/act #\h "Hard reset..." (lambda () (bagit/reset-prompt "--hard"))))
   (list 'cherry-pick "Cherry-pick"
         (bagit/sw #\x "add cherry-pick ref" 'cherry-origin) (bagit/sw #\n "--no-commit" 'cherry-no-commit)
         (bagit/act #\A "Cherry-pick..." (lambda () (bagit/ref-prompt "Cherry-pick commit/ref: " (lambda (r) (bagit/cherry-pick r)) (bagit/commit-here ""))))
         (bagit/act #\c "Continue" (lambda () (bagit/cherry-pick-op "--continue")))
         (bagit/act #\a "Abort" (lambda () (bagit/cherry-pick-op "--abort"))))
   (list 'help "Bagit: s/u/S/U/k stage, n/p/TAB/1-4 move and fold, g refresh, $ git log"
         (bagit/act #\c "Commit menu" (lambda () (bagit/menu-open! 'commit)))
         (bagit/act #\b "Branch menu" (lambda () (bagit/menu-open! 'branch)))
         (bagit/act #\F "Pull menu" (lambda () (bagit/menu-open! 'pull)))
         (bagit/act #\P "Push menu" (lambda () (bagit/menu-open! 'push)))
         (bagit/act #\f "Fetch menu" (lambda () (bagit/menu-open! 'fetch)))
         (bagit/act #\l "Log menu" (lambda () (bagit/menu-open! 'log)))
         (bagit/act #\d "Diff menu" (lambda () (bagit/menu-open! 'diff)))
         (bagit/act #\z "Stash menu" (lambda () (bagit/menu-open! 'stash)))
         (bagit/act #\r "Rebase menu" (lambda () (bagit/menu-open! 'rebase)))
         (bagit/act #\m "Merge menu" (lambda () (bagit/menu-open! 'merge)))
         (bagit/act #\x "Reset menu" (lambda () (bagit/menu-open! 'reset)))
         (bagit/act #\A "Cherry-pick menu" (lambda () (bagit/menu-open! 'cherry-pick))))))

(define bagit/exclusive '((pull-rebase . pull-ff-only) (pull-ff-only . pull-rebase) (merge-no-ff . merge-squash) (merge-squash . merge-no-ff)))

(define (bagit/menu-items) (cddr (assq bagit/menu (bagit/menus))))

(define (bagit/menu-line item)
  (if (eq? (car item) 'switch)
      (string-append "  -" (string (cadr item)) "  " (bagit/pad (caddr item) 22) (if (bagit/flag (list-ref item 3)) "[on]" "[off]"))
      (string-append "  " (string (cadr item)) "   " (caddr item))))

(define (bagit/render-menu!)
  (let ((items (if bagit/menu (bagit/menu-items) '())))
    (bred/set-buffer-text!
     (bagit/join (append (list (if bagit/menu (cadr (assq bagit/menu (bagit/menus))) "") "")
                         (map bagit/menu-line items) (list "  q   Close"))
                 "\n"))
    (let loop ((is items) (n 3))
      (if (pair? is)
          (let ((item (car is)))
            (bred/add-button! n 0 #f (lambda () (bagit/menu-choose item)))
            (loop (cdr is) (+ n 1)))
          (bred/add-button! n 0 #f (lambda () (bagit/menu-close!)))))
    (bred/add-hook! "pre-command-hook" bagit/menu-pre-command #t)))

(define (bagit/menu-pre-command command)
  (if (string=? command "keyboard-quit") (bagit/menu-close!)))

(define (bagit/window-of name)
  (bagit/find (lambda (w) (string=? (bred/window-buffer w) name)) (bred/window-list)))

; Opens menu kind (commit, branch, pull, push, fetch, log, diff, stash, rebase, merge, reset, cherry-pick, help).
(define (bagit/menu-open! kind)
  (set! bagit/menu kind)
  (set! bagit/menu-waiting #f)
  (bred/create-special-buffer! "*bagit-menu*" "Bagit-Menu" #:revert (lambda () (bagit/render-menu!)))
  (let ((w (or (bagit/window-of "*bagit-menu*")
               (bred/display-buffer "*bagit-menu*" #:side 'bottom #:size (+ 4 (length (bagit/menu-items)))))))
    (bred/select-window! w)
    (bred/goto-line! 3)
    #t))

(define (bagit/menu-close!)
  (if bagit/menu
      (begin
        (set! bagit/menu #f)
        (set! bagit/menu-waiting #f)
        (let ((w (bagit/window-of "*bagit-menu*"))) (if w (bred/delete-window! w)))
        (let ((w (bagit/window-of "*bagit*"))) (if w (bred/select-window! w)))))
  #t)

(define (bagit/toggle-switch! flag)
  (let ((on (not (bagit/flag flag))) (other (assq flag bagit/exclusive)))
    (bagit/set-flag! flag on)
    (if (and on other) (bagit/set-flag! (cdr other) #f))
    (bred/revert-buffer! "*bagit-menu*")
    (bred/message! (string-append "Bagit: " (symbol->string flag) (if on " ON" " OFF")))))

(define (bagit/menu-choose item)
  (if (eq? (car item) 'switch)
      (bagit/toggle-switch! (list-ref item 3))
      (begin (bagit/menu-close!) ((list-ref item 3)))))

(define (bagit/menu-key c)
  (cond
   ((not bagit/menu) #f)
   (bagit/menu-waiting
    (set! bagit/menu-waiting #f)
    (let ((item (bagit/find (lambda (i) (and (eq? (car i) 'switch) (char=? (cadr i) c))) (bagit/menu-items))))
      (if item (bagit/toggle-switch! (list-ref item 3)))))
   ((char=? c #\-) (set! bagit/menu-waiting #t) (bred/message! "Bagit switch: -..."))
   ((char=? c #\q) (bagit/menu-close!))
   (else
    (let ((item (bagit/find (lambda (i) (and (eq? (car i) 'action) (char=? (cadr i) c))) (bagit/menu-items))))
      (if item (bagit/menu-choose item))))))
