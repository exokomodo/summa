; bagit: a Magit-style Git interface, written against the public Scheme API.
; C-x g opens *bagit*; ? there lists the menus. Edit any file here and run M-x reload-init to apply it.
;
; Keys and buttons call procedures by name, so a procedure redefined later takes effect at once.

(bred/load-file "bagit/git.scm")
(bred/load-file "bagit/status.scm")
(bred/load-file "bagit/ops.scm")
(bred/load-file "bagit/menu.scm")

; ── Faces ────────────────────────────────────────────────────────────────────

(bred/define-face! 'bagit-added #:fg '(122 224 152) #:bg '(40 120 65 56))
(bred/define-face! 'bagit-removed #:fg '(245 122 126) #:bg '(150 45 50 56))
(bred/define-face! 'bagit-hunk #:fg '(112 196 255) #:bg '(46 98 148 64))
(bred/define-face! 'bagit-section #:inherit 'keyword #:bold #t)
(bred/define-face! 'bagit-label #:inherit 'type)
(bred/define-face! 'bagit-button #:fg "accent" #:bold #t)
(bred/define-face! 'bagit-diff-header #:fg "accent")

; ── Commands ─────────────────────────────────────────────────────────────────

(define-syntax bagit/defcmd
  (syntax-rules ()
    ((_ name doc body ...) (bred/define-command! name (lambda () body ...) doc "Git"))))

(bagit/defcmd "bagit" "Open the *bagit* Git status buffer" (bagit/status!))
(bagit/defcmd "bagit-status" "Open the *bagit* Git status buffer" (bagit/status!))
(bagit/defcmd "bagit-refresh" "Refresh *bagit*" (bagit/refresh!))
(bagit/defcmd "bagit-log" "Show the Git log in *bagit-log*" (bagit/show-log #f #f))
(bagit/defcmd "bagit-diff" "Show the unstaged Git diff in *bagit-diff*" (bagit/show-diff "unstaged"))
(bagit/defcmd "bagit-process" "Show the *bagit-process* git command log" (bagit/process!))
(bagit/defcmd "bagit-quit" "Leave *bagit*" (bagit/quit!))
(bagit/defcmd "bagit-next-item" "Move to the next bagit item" (bagit/next-item!))
(bagit/defcmd "bagit-prev-item" "Move to the previous bagit item" (bagit/prev-item!))
(bagit/defcmd "bagit-next-section" "Move to the next bagit section" (bagit/next-section!))
(bagit/defcmd "bagit-prev-section" "Move to the previous bagit section" (bagit/prev-section!))
(bagit/defcmd "bagit-toggle-fold" "Fold or unfold the bagit item at point" (bagit/toggle-fold!))
(bagit/defcmd "bagit-cycle-visibility" "Cycle bagit visibility levels 1 to 4" (bagit/cycle-visibility!))
(bagit/defcmd "bagit-level-1" "Show bagit sections only" (bagit/set-visibility! 1))
(bagit/defcmd "bagit-level-2" "Show bagit files" (bagit/set-visibility! 2))
(bagit/defcmd "bagit-level-3" "Show bagit hunk headers" (bagit/set-visibility! 3))
(bagit/defcmd "bagit-level-4" "Show bagit diffs" (bagit/set-visibility! 4))
(bagit/defcmd "bagit-visit" "Visit the file, commit, or stash at point" (bagit/visit!))
(bagit/defcmd "bagit-stage" "Stage the file, hunk, or region at point" (bagit/stage!))
(bagit/defcmd "bagit-unstage" "Unstage the file, hunk, or region at point" (bagit/unstage!))
(bagit/defcmd "bagit-stage-all" "Stage all changes" (bagit/stage-all!))
(bagit/defcmd "bagit-unstage-all" "Unstage all changes" (bagit/unstage-all!))
(bagit/defcmd "bagit-discard" "Discard the change at point, after asking" (bagit/discard!))
(bagit/defcmd "bagit-commit-finish" "Commit with the message in *bagit-commit*" (bagit/commit-finish!))
(bagit/defcmd "bagit-commit-abort" "Abandon *bagit-commit*" (bagit/commit-abort!))
(bagit/defcmd "bagit-view-visit" "Show the commit or visit the line at point" (bagit/view-visit!))
(bagit/defcmd "bagit-menu-quit" "Close the bagit menu" (bagit/menu-close!))

(define bagit/menu-keys
  '((#\? . help) (#\c . commit) (#\b . branch) (#\F . pull) (#\P . push) (#\f . fetch) (#\l . log)
    (#\d . diff) (#\z . stash) (#\r . rebase) (#\m . merge) (#\x . reset) (#\A . cherry-pick)))

(for-each (lambda (k)
            (bred/define-command! (string-append "bagit-" (symbol->string (cdr k)) "-menu")
                                  (let ((kind (cdr k))) (lambda () (bagit/menu-open! kind)))
                                  (string-append "Open the bagit " (symbol->string (cdr k)) " menu") "Git"))
          bagit/menu-keys)

(define bagit/menu-chars (string->list "abcdefghijklmnopqrstuvwxyzAFP-"))

(for-each (lambda (c)
            (bred/define-command! (string-append "bagit-menu-key-" (string c)) (lambda () (bagit/menu-key c))
                                  "A key in the bagit menu" "Git"))
          bagit/menu-chars)

; ── Modes ────────────────────────────────────────────────────────────────────

(define bagit/keys (bred/make-keymap))
(for-each (lambda (b) (bred/keymap-set! bagit/keys (car b) (cadr b)))
          '(("n" "bagit-next-item") ("p" "bagit-prev-item") ("DOWN" "bagit-next-item") ("UP" "bagit-prev-item")
            ("M-n" "bagit-next-section") ("M-p" "bagit-prev-section")
            ("TAB" "bagit-toggle-fold") ("S-TAB" "bagit-cycle-visibility") ("RET" "bagit-visit")
            ("1" "bagit-level-1") ("2" "bagit-level-2") ("3" "bagit-level-3") ("4" "bagit-level-4")
            ("g" "bagit-refresh") ("q" "bagit-quit") ("$" "bagit-process")
            ("s" "bagit-stage") ("u" "bagit-unstage") ("S" "bagit-stage-all") ("U" "bagit-unstage-all") ("k" "bagit-discard")))
(for-each (lambda (k) (bred/keymap-set! bagit/keys (string (car k)) (string-append "bagit-" (symbol->string (cdr k)) "-menu")))
          bagit/menu-keys)

(bred/define-mode! "Bagit" #:keymap bagit/keys)
(bred/define-highlighter! "Bagit"
  '(("^      \\+.*" bagit-added)
    ("^      -.*" bagit-removed)
    ("^    [v>] @@.*" bagit-hunk)
    ("^[v>] .*" bagit-section)
    ("^(?:Head|Merge|Push|State|Status):" bagit-label)
    ("\\[[A-Za-z -]+\\]" bagit-button)))

(define bagit/view-keys (bred/make-keymap))
(bred/keymap-set! bagit/view-keys "RET" "bagit-view-visit")
(bred/keymap-set! bagit/view-keys "g" "revert-buffer")
(bred/keymap-set! bagit/view-keys "$" "bagit-process")
(bred/define-mode! "Bagit-View" #:keymap bagit/view-keys)
(bred/define-highlighter! "Bagit-View"
  '(("^(?:diff --git|index |\\+\\+\\+ |--- ).*" bagit-diff-header)
    ("^\\+.*" bagit-added)
    ("^-.*" bagit-removed)
    ("^@@.*" bagit-hunk)
    ("^(?:commit |Bagit |\\$ ).*" bagit-diff-header)))

(define bagit/commit-keys (bred/make-keymap))
(bred/keymap-set! bagit/commit-keys "C-c C-c" "bagit-commit-finish")
(bred/keymap-set! bagit/commit-keys "C-c C-k" "bagit-commit-abort")
(bred/define-mode! "Bagit-Commit" #:keymap bagit/commit-keys)
(bred/define-highlighter! "Bagit-Commit" '(("^#.*" comment)))

(define bagit/menu-keymap (bred/make-keymap))
(for-each (lambda (c) (bred/keymap-set! bagit/menu-keymap (string c) (string-append "bagit-menu-key-" (string c)))) bagit/menu-chars)
(bred/keymap-set! bagit/menu-keymap "ESC" "bagit-menu-quit")
(bred/define-mode! "Bagit-Menu" #:keymap bagit/menu-keymap)
(bred/define-highlighter! "Bagit-Menu" '(("\\[on\\]" bagit-added) ("^  -?[A-Za-z?] " bagit-button)))

(bred/bind-key! "C-x g" "bagit-status")
