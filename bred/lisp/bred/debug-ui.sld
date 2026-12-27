; What the debugger shows: the sidebar, the toolbar, the console, the marks in the gutter, and the dbg-* commands and
; keys. The session itself is in debug-session.sld.
(define-library (bred debug-ui)
  (export bred/install-debugger! debugger-settings restore-debugger-settings! load-debug-config!
          show-sidebar! hide-sidebar! sidebar-rows)
  (import (scheme base)
          (bred core)
          (bred debug-adapter)
          (bred debug-native)
          (bred debug-session)
          (bred debug-value)
          (bred text)
          (only (summa path) path-basename)
          (summa regex))
  (begin
    (define sidebar "*debugger*")
    (define toolbar "*debugger-toolbar*")
    (define console "*dbg-console*")
    (define output "*dbg-output*")

    ; The name a buffer's breakpoints go by.
    (define (source-name . buffer)
      (let ((path (apply bred/buffer-path buffer)))
        (if (string=? path "") (if (pair? buffer) (car buffer) (bred/buffer-name)) path)))

    (define (toggle-enabled! b) (enable-breakpoint! (breakpoint-id b) (not (breakpoint-enabled? b))))

    ; ── Windows ──

    (define (window-of buffer)
      (find-first (lambda (w) (string=? (bred/window-buffer w) buffer)) (bred/window-list)))

    (define (sidebar-shown?) (and (window-of sidebar) #t))
    (define (toolbar-shown?) (and (window-of toolbar) #t))

    ; Closes its window too.
    (define (hide! buffer) (when (member buffer (bred/buffer-list)) (bred/kill-buffer! buffer)))

    ; For as long as the sidebar is open its window knows the share, which the user can drag.
    (define sidebar-share 0.3)
    (define dock-left? #f)

    (define (remember-share!)
      (let ((window (window-of sidebar)))
        (let find ((tree (bred/window-tree)))
          (when (and window (pair? tree))
            (if (and (eq? (car tree) 'dock) (equal? (list-ref tree 3) window))
                (set! sidebar-share (share-of tree))
                (find (list-ref tree 4)))))))

    ; A dock gives the share of what comes first, which for a window on the right is the rest of the frame.
    (define (share-of tree)
      (let ((ratio (list-ref tree 2))) (if (memq (cadr tree) '(left top)) ratio (- 1 ratio))))

    (define (show-sidebar!)
      (unless (sidebar-shown?)
        (bred/create-special-buffer! sidebar "Debugger Sidebar")
        (let ((window (bred/display-buffer sidebar #:side (if dock-left? 'left 'right))))
          (bred/set-window-ratio! window (if dock-left? sidebar-share (- 1 sidebar-share))))
        (bred/create-special-buffer! sidebar "Debugger Sidebar" #:revert draw-sidebar!)
        ; The window opened last is the outermost, and the toolbar needs the whole width.
        (when (toolbar-shown?)
          (hide-toolbar!)
          (show-toolbar!))))

    (define (hide-sidebar!)
      (remember-share!)
      (hide! sidebar))

    (define (show-toolbar!)
      (unless (toolbar-shown?)
        (bred/create-special-buffer! toolbar "Debugger Toolbar" #:revert draw-toolbar!)
        (bred/display-buffer toolbar #:side 'top #:size 1)))

    (define (hide-toolbar!) (hide! toolbar))

    (define editor-window #f) ; the last one selected that shows neither the sidebar nor the toolbar

    (define (panel-window? window) (and (member (bred/window-buffer window) (list sidebar toolbar)) #t))

    (define (remember-editor-window!)
      (let ((window (bred/selected-window)))
        (unless (panel-window? window) (set! editor-window window))))

    (define (select-editor!)
      (let ((windows (filter (lambda (w) (not (panel-window? w))) (bred/window-list))))
        (when (pair? windows)
          (bred/select-window! (if (memv editor-window windows) editor-window (car windows))))))

    ; Runs proc without losing the focus on the sidebar to the source it shows.
    (define (keep-sidebar-focus proc)
      (let* ((window (window-of sidebar)) (focused? (and window (= (bred/selected-window) window))) (result (proc)))
        (when (and focused? (eqv? (window-of sidebar) window)) (bred/select-window! window))
        result))

    (define (show-source! file line col) (keep-sidebar-focus (lambda () (debug/source-jump! file line col))))

    ; ── Drawing ──

    ; A row is a line of text in a face, with buttons, each (label face proc), at its right end. RET and a click on the
    ; text call activate. var, parent, and watch say what the row is about.
    (define-record-type <row>
      (make-row text face activate buttons var parent watch breakpoint)
      row?
      (text row-text)
      (face row-face)
      (activate row-activate)
      (buttons row-buttons)
      (var row-var)
      (parent row-parent)
      (watch row-watch)
      (breakpoint row-breakpoint))

    (define (plain-row text face activate . buttons) (make-row text face activate buttons #f #f #f #f))

    (define rows '()) ; one for each line of the sidebar after the tabs
    (define (sidebar-rows) (map row-text rows))

    (define (column line col) (if (= col 0) 0 (byte-length (substring line 0 col))))

    ; Puts (start-char end-char face proc) spans on a line of the active buffer.
    (define (decorate! line text spans)
      (for-each (lambda (span)
                  (let ((start (column text (car span))) (end (column text (cadr span))))
                    (when (< start end)
                      (when (list-ref span 2) (bred/put-text-property! line start line end 'face (list-ref span 2)))
                      (when (list-ref span 3) (bred/add-button! line start end (list-ref span 3))))))
                spans))

    ; Labels side by side, each (label face proc), as (text . spans).
    (define (label-line labels gap)
      (let loop ((labels labels) (col 0) (text "") (spans '()))
        (if (null? labels)
            (cons text (reverse spans))
            (let* ((label (caar labels)) (end (+ col (string-length label))))
              (loop (cdr labels) (+ end gap) (string-append text label (if (null? (cdr labels)) "" (spaces gap)))
                    (cons (list col end (cadr (car labels)) (list-ref (car labels) 2)) spans))))))

    ; The buttons stay on screen when the text is too long.
    (define (layout row width)
      (let* ((buttons (row-buttons row))
             (tail (label-line buttons 1))
             (room (max 0 (- width (if (null? buttons) 0 (+ 1 (string-length (car tail)))))))
             (text (one-line (row-text row)))
             (shown (if (and (pair? buttons) (> (string-length text) room)) (substring text 0 room) text))
             (padding (if (null? buttons) 0 (+ 1 (- room (string-length shown)))))
             (start (+ (string-length shown) padding))
             (box (if (row-breakpoint row) 3 0))) ; the checkbox is a button of its own
        (cons (string-append shown (spaces padding) (car tail))
              (cons (list 0 box (row-face row) (lambda () (toggle-enabled! (row-breakpoint row))))
                    (cons (list box (string-length shown) (row-face row) (activation row))
                    (map (lambda (span) (cons (+ start (car span)) (cons (+ start (cadr span)) (cddr span))))
                         (cdr tail)))))))

    (define (one-line text) (string-map (lambda (c) (if (memv c '(#\newline #\return #\tab)) #\space c)) text))

    (define (draw! lines)
      (bred/set-buffer-text! (string-join (map car lines) "\n") #t)
      (let loop ((line 1) (lines lines))
        (when (pair? lines)
          (decorate! line (caar lines) (cdar lines))
          (loop (+ line 1) (cdr lines)))))

    ; ── Sidebar ──

    (define tab 'variables)
    (define closed '()) ; the sections that are folded

    (define (draw-sidebar!)
      (let* ((window (window-of sidebar)) (width (max 24 (- (if window (car (bred/window-size window)) 48) 1))))
        (set! drawn-width (and window (bred/window-size window)))
        (set! rows (tab-rows))
        (draw! (cons (label-line
                       (append (map (lambda (t) (list (car t) (if (eq? tab (cdr t)) 'dbg-tab 'dbg-dim)
                                                      (lambda () (select-tab! (cdr t)))))
                                    '(("Inspect" . variables) ("Regs" . registers) ("Mem" . memory)
                                      ("Disasm" . disassembly)))
                               (list (list "Con" 'dbg-dim open-console!)))
                       2)
                     (map (lambda (row) (layout row width)) rows)))
        (bred/set-mode-line! "Debugger: RET open  + watch  / format  a pair  d delete  ESC back")))

    (define (select-tab! name)
      (set! tab name)
      (show-tab! name))

    (define (tab-rows)
      (case tab
        ((registers) (or-empty (map register-row (register-list)) "(no registers)"))
        ((memory) (cons (memory-header) (or-empty (memory-rows) "(click header to inspect addr)")))
        ((disassembly) (or-empty (disassembly-rows) "(no disassembly)"))
        (else
         (append (if (pairing) (list (pair-banner)) '())
                 (section "LOCALS" (lambda () (or-empty (variables->rows (local-list) #f 0) "(no locals)")))
                 (section "WATCH" (lambda () (or-empty (apply append (map watch-rows (watch-list))) "(no watches)"))
                          (list "+Expr" 'default prompt-watch!)
                          (list "+Scm" 'dbg-pc prompt-scheme-watch!))
                 (section "CALL STACK"
                          (lambda ()
                            (append (thread-rows) (or-empty (map frame-row (frame-list)) "(no stack frames)"))))
                 (section "BREAKPOINTS"
                          (lambda () (or-empty (map breakpoint-row (breakpoint-list)) "(no breakpoints)"))
                          (list "+" 'default toggle-breakpoint!))))))

    (define (or-empty rows label)
      (if (null? rows) (list (plain-row (string-append "  " label) 'dbg-dim #f)) rows))

    (define (section name contents . buttons)
      (let ((open? (not (member name closed))))
        (cons (apply plain-row (string-append (if open? "v " "> ") name) 'dbg-section
                     (lambda ()
                       (set! closed (if open? (cons name closed) (filter (lambda (c) (not (string=? c name))) closed)))
                       (changed!))
                     buttons)
              (if open? (contents) '()))))

    (define (pair-banner)
      (let ((pointer (car (pairing))) (count (cdr (pairing))))
        (plain-row (if pointer
                       (string-append "Pair: ptr=" (var-name (car pointer)) " -> pick int")
                       (string-append "Pair: len=" (var-name (car count)) " -> pick ptr"))
                   'dbg-section cancel-pairing! (list "Esc" 'default cancel-pairing!))))

    (define (format-label v)
      (case (var-format v) ((hex) "x") ((dec) "d") ((bin) "b") ((str) "s") (else "a")))

    (define (marker v) (cond ((not (var-expandable? v)) "  ") ((var-expanded? v) "v ") (else "> ")))

    ; While pairing, the buttons of a variable that fits are only the one that picks it.
    (define (variable-buttons v parent last)
      (let ((pointer? (eq? (var-kind v) 'pointer)) (pick (lambda () (pair-var! v parent))) (picked (pairing)))
        (cond ((and picked (not (car picked)) pointer?) (list (list "ptr" 'dbg-accent pick)))
              ((and picked (not (cdr picked)) (var-integer? v)) (list (list "len" 'dbg-accent pick)))
              (else
               (append (if pointer? (list (list "[]" (if (var-pair v) 'dbg-accent 'dbg-dim) pick)) '())
                       (list (list (format-label v) 'dbg-dim (lambda () (cycle-var-format! v))) last))))))

    (define (describe-var name v text type)
      (string-append (marker v) name ": " text (if (string=? type "") "" (string-append " (" type ")"))))

    (define max-depth 6)

    (define (variables->rows vars parent depth)
      (apply append
             (map (lambda (v)
                    (cons (make-row (string-append (spaces (* 2 depth))
                                                   (describe-var (var-name v) v (var-text v) (var-type v)))
                                    (if (var-changed? v) 'dbg-changed 'default)
                                    (lambda () (toggle-var! v))
                                    (variable-buttons v parent (list "+W" 'default (lambda () (watch-variable! v))))
                                    v parent #f #f)
                          (child-rows v (+ depth 1))))
                  vars)))

    (define (watch-variable! v) (add-watch! (if (string=? (var-expr v) "") (var-name v) (var-expr v)) #f))

    (define (child-rows v depth)
      (if (or (not (var-expanded? v)) (> depth max-depth))
          '()
          (append (if (or (> (var-offset v) 0) (var-more? v) (> (var-total v) (page-size)))
                      (list (pager-row v depth))
                      '())
                  (variables->rows (or (var-children v) '()) v depth))))

    (define (pager-row v depth)
      (let* ((start (var-offset v)) (count (length (or (var-children v) '()))) (end (+ start (max 0 (- count 1)))))
        (make-row (string-append
                    (spaces (* 2 depth))
                    (if (= count 0)
                        "[empty]"
                        (string-append "[" (number->string start) ".." (number->string end)
                                       (cond ((> (var-total v) 0) (string-append " / " (number->string (var-total v))))
                                             ((var-more? v) "+")
                                             (else ""))
                                       "]")))
                  'dbg-accent
                  (lambda () (prompt-index! v))
                  (list (list "<" (if (> start 0) 'dbg-accent 'dbg-dim) (lambda () (turn-page! v -1)))
                        (list ">" (if (var-more? v) 'dbg-accent 'dbg-dim) (lambda () (turn-page! v 1))))
                  v #f #f #f)))

    (define (watch-rows w)
      (let ((v (watch-var w))
            (name (string-append (if (watch-scheme? w) "[SCM] " "") (watch-expr w)))
            (remove (list "x" 'dbg-error (lambda () (dbg/remove-watch! (watch-id w))))))
        (cons (if (watch-error w)
                  (make-row (string-append "  " name ": " (watch-error w)) 'dbg-error #f (list remove) #f #f w #f)
                  (make-row (describe-var name v (watch-value w) (watch-type w))
                            (if (watch-changed? w) 'dbg-changed 'default)
                            (lambda () (toggle-var! v))
                            (variable-buttons v #f remove)
                            v #f w #f))
              (if (watch-error w) '() (child-rows v 1)))))

    ; One row for all threads, which shows the current one and moves on to the next.
    (define (thread-rows)
      (let* ((threads (dbg/threads))
             (current (or (find-first (lambda (t) (= (field t 'id) (active-thread))) threads)
                          (and (pair? threads) (car threads)))))
        (if (not current)
            '()
            (list (plain-row (string-append "Thread " (number->string (field current 'id)) ": " (field current 'name)
                                            " (" (number->string (length threads)) ")")
                             'dbg-dim
                             (lambda ()
                               (let ((after (cdr (memq current threads))))
                                 (when (pair? (cdr threads))
                                   (dbg/select-thread! (field (car (if (null? after) threads after)) 'id))))))))))

    (define (frame-row f)
      (define (number n) (number->string n))
      (plain-row (string-append
                   "#" (number (frame-index f)) " " (frame-func f) "() "
                   (if (string=? (frame-file f) "") "?" (path-basename (frame-file f))) ":" (number (frame-line f))
                   (if (> (frame-col f) 0) (string-append ":" (number (frame-col f))) "")
                   (cond ((= (frame-tail f) 0) "")
                         ((= (frame-tail f) 1) " [tail]")
                         (else (string-append " [tail x" (number (frame-tail f)) "]"))))
                 (if (= (frame-index f) (active-frame)) 'dbg-frame 'default)
                 (lambda () (dbg/select-frame! (frame-index f)))))

    (define (breakpoint-row b)
      (let ((condition (breakpoint-condition b)) (enabled? (breakpoint-enabled? b)))
        (make-row (string-append
                    (if enabled? "[x] " "[ ] ") (path-basename (breakpoint-file b)) ":"
                    (number->string (breakpoint-line b))
                    (if (string=? condition "")
                        ""
                        (string-append " [" (if (breakpoint-scheme? b) "scm" "cond") ":" condition "]")))
                  (cond ((not enabled?) 'dbg-breakpoint-disabled)
                        ((string=? condition "") 'dbg-breakpoint)
                        (else 'dbg-breakpoint-condition))
                  (lambda () (show-source! (breakpoint-file b) (breakpoint-line b) 0))
                  (list (list "x" 'dbg-error (lambda () (remove-breakpoint! (breakpoint-id b)))))
                  #f #f #f b)))

    (define (register-row r)
      (let ((name (register-name r)))
        (plain-row (string-append name (spaces (- 8 (string-length name))) " " (register-value r))
                   (if (register-changed? r) 'dbg-changed 'default) #f)))

    (define (hex n width)
      (let ((digits (number->string n 16)))
        (string-append (make-string (max 0 (- width (string-length digits))) #\0) digits)))

    (define (memory-header)
      (plain-row (string-append "Addr: " (if (string=? (memory-expr) "") "<unset>" (memory-expr))
                                " (0x" (number->string (memory-address) 16) ") [click]")
                 'dbg-section prompt-memory!))

    (define (memory-rows)
      (let* ((bytes (or (memory-bytes) (bytevector))) (size (bytevector-length bytes)))
        (let loop ((at 0))
          (if (>= at size)
              '()
              (let ((line (bytevector-copy bytes at (min size (+ at 8)))))
                (define (each show) (let ((n (bytevector-length line)))
                                      (let next ((i 0))
                                        (if (= i n) "" (string-append (show (bytevector-u8-ref line i)) (next (+ i 1)))))))
                (cons (plain-row
                        (string-append (hex (+ (memory-address) at) 8) ": "
                                       (each (lambda (b) (string-append (hex b 2) " ")))
                                       (spaces (* 3 (- 8 (bytevector-length line))))
                                       (each (lambda (b) (if (< 31 b 127) (string (integer->char b)) "."))))
                        'default #f)
                      (loop (+ at 8))))))))

    (define (disassembly-rows)
      (let ((pc (let ((f (stop-frame))) (and f (frame-address f)))))
        (map (lambda (line)
               (let ((here? (eqv? (car line) pc)))
                 (plain-row (string-append (if here? "> " "  ") (hex (car line) 8) " " (cdr line))
                            (if here? 'dbg-pc-line 'default) #f)))
             (disassembly))))

    ; ── Sidebar keys ──

    (define (row-at-point)
      (let ((line (- (bred/point-line) 2)))
        (and (string=? (bred/buffer-name) sidebar) (<= 0 line) (< line (length rows)) (list-ref rows line))))

    ; What a click on a row does.
    (define (activation row) (and (row-activate row) (lambda () (activate-row! row))))

    (define (activate-row! row)
      (if (and (pairing) (row-var row))
          (pair-var! (row-var row) (row-parent row))
          (keep-sidebar-focus (row-activate row))))

    ; A command for the row at point that does nothing on rows where (what row) is #f.
    (define (on-row what proc)
      (lambda ()
        (let* ((row (row-at-point)) (thing (and row (what row))))
          (when thing (proc thing)))))

    (define activate! (on-row (lambda (row) (and (row-activate row) row)) activate-row!))
    (define pair! (on-row (lambda (row) (and (row-var row) row)) (lambda (row) (pair-var! (row-var row) (row-parent row)))))
    (define unpair-row! (on-row (lambda (row) (and (row-var row) (var-pair (row-var row)))) unpair!))
    (define previous-page! (on-row row-var (lambda (v) (turn-page! v -1))))
    (define next-page! (on-row row-var (lambda (v) (turn-page! v 1))))
    (define format! (on-row row-var cycle-var-format!))
    (define remove!
      (on-row (lambda (row) (or (row-watch row) (row-breakpoint row)))
              (lambda (thing)
                (if (watch? thing) (dbg/remove-watch! (watch-id thing)) (remove-breakpoint! (breakpoint-id thing))))))
    (define toggle-breakpoint-at-point! (on-row row-breakpoint toggle-enabled!))

    (define (focus-sidebar!)
      (remember-editor-window!)
      (show-sidebar!)
      (bred/select-window! (window-of sidebar))
      (bred/message! "Debugger sidebar focused (ESC to return)"))

    (define (leave!)
      (cond ((pairing) (cancel-pairing!))
            (else (select-editor!) (bred/message! "Editor focused"))))

    ; ── Toolbar ──

    (define (draw-toolbar!)
      (let* ((state (string->symbol (dbg/state))) (program (path-basename (or (field (launch-config) 'program) ""))))
        ; The click that presses a button selects the toolbar.
        (define (press proc)
          (lambda ()
            (proc)
            (when (panel-window? (bred/selected-window)) (select-editor!))))
        (define (button label enabled? face proc)
          (list label (if enabled? face 'dbg-dim) (and enabled? (press proc))))
        (draw!
          (list
            (label-line
              (list (if (eq? state 'running)
                        (button "Pause F6" #t 'dbg-changed dbg/pause!)
                        (button "Continue F5" (not (eq? state 'launching)) 'dbg-pc continue!))
                    (button "Over F10" (stopped?) 'dbg-accent dbg/step-over!)
                    (button "Into F11" (stopped?) 'dbg-accent dbg/step-into!)
                    (button "Out S-F11" (stopped?) 'dbg-accent dbg/step-out!)
                    (button "Restart" (or (active?) (not (string=? program ""))) 'dbg-pc restart!)
                    (button "Stop S-F5" (active?) 'dbg-error dbg/stop!)
                    (button "Sidebar" #t (if (sidebar-shown?) 'dbg-accent 'default) toggle-sidebar!))
              2)))
        (bred/set-mode-line!
          (string-append (backend-label)
                         (if (string=? program "") "" (string-append " | " program))
                         " | " (dbg/state)
                         (if (and (stopped?) (stop-reason)) (string-append " (" (symbol->string (stop-reason)) ")") "")
                         (if (string=? (stop-note) "") "" (string-append " " (stop-note)))))))

    ; ── Gutter marks ──

    (define marks '())

    (define (current-marks)
      (append
        (map (lambda (b)
               (list (cond ((not (breakpoint-enabled? b)) 'disabled)
                           ((not (string=? (breakpoint-condition b) "")) 'condition)
                           ((breakpoint-verified? b) 'breakpoint)
                           (else 'unverified))
                     (breakpoint-file b) (breakpoint-line b)))
             (breakpoint-list))
        (if (and (stopped?) (pair? (frame-list)))
            (let ((top (car (frame-list))) (selected (stop-frame)))
              (if (eq? top selected)
                  (list (frame-mark 'pc top #t))
                  (list (frame-mark 'pc top #f) (frame-mark 'frame selected #t))))
            '())))

    ; With the extent of the expression when the backend knows it.
    (define (frame-mark kind f span?)
      (list kind (frame-file f) (frame-line f) (if span? (frame-col f) 0) (if span? (frame-end-line f) 0) (frame-end-col f)))

    (define (update-marks!)
      (let ((now (current-marks)))
        (unless (equal? now marks)
          (set! marks now)
          (debug/set-marks! now))))

    ; ── Keeping up ──

    (define drawn-width #f)

    (define (refresh!)
      (update-marks!)
      (when (sidebar-shown?) (bred/revert-buffer! sidebar))
      (when (toolbar-shown?) (bred/revert-buffer! toolbar)))

    (define (open!)
      (show-sidebar!)
      (show-toolbar!))

    ; The buttons are at the right edge.
    (define (follow-windows!)
      (remember-editor-window!)
      (let ((window (window-of sidebar)))
        (when (and window (not (equal? (bred/window-size window) drawn-width)))
          (bred/revert-buffer! sidebar))))

    (define (follow-edit! name start end old-end)
      (shift-breakpoints! (source-name name) end old-end))

    (define (follow-click! name line col button)
      (let ((source (source-name name)))
        (cond (col (when (eq? button 'left) (preview! name line col)))
              ((eq? button 'left)
               (dbg/toggle-breakpoint! source line)
               (bred/message! (string-append "Breakpoint toggled at " name ":" (number->string line))))
              (else
               (let ((b (breakpoint-at source line)))
                 (if (eq? button 'right)
                     (prompt-condition! source line)
                     (when b (toggle-enabled! b))))))))

    ; Echoes the local whose name was clicked.
    (define (preview! name line col)
      (when (stopped?)
        (let* ((text (bred/range-text line 0 line 1000000000 name))
               (before (cadr (regex-find "([A-Za-z0-9_]*)$" (byte-substring text 0 col))))
               (after (cadr (regex-find "^([A-Za-z0-9_]*)" (byte-substring text col))))
               (word (string-append before after))
               (v (find-first (lambda (v) (string=? (var-name v) word)) (local-list))))
          (when v (bred/message! (string-append word " = " (var-display v)))))))

    ; ── Console ──

    ; Where the input starts: (line . col).
    (define prompt (cons 1 0))
    (define history '())  ; latest first
    (define recalled #f)  ; how far back, or #f
    (define draft "")

    (define (end-of buffer)
      (let ((line (bred/line-count buffer))) (cons line (byte-length (bred/range-text line 0 line 1000000000 buffer)))))

    (define (ensure-console!)
      (unless (member console (bred/buffer-list))
        (bred/create-buffer! console)
        (add-to-console! "; *dbg-console* - debugger CLI (RET send, M-p/M-n history)\n(dbg) ")))

    (define (add-to-console! text)
      (bred/append-to-buffer! console text)
      (set! prompt (end-of console)))

    (define (append-console! text)
      (unless (string=? text "")
        (ensure-console!)
        (add-to-console! (if (string-suffix? "\n" text) text (string-append text "\n")))))

    (define (append-output! text)
      (unless (member output (bred/buffer-list)) (bred/create-special-buffer! output "Fundamental"))
      (bred/append-to-buffer! output text))

    (define (open-console!)
      (ensure-console!)
      (bred/switch-buffer! console)
      (unless (string=? (bred/buffer-mode) "Debugger Console") (bred/set-buffer-mode! "Debugger Console"))
      (goto-end!)
      (bred/message! "Debugger console (*dbg-console*)"))

    (define (open-output!)
      (append-output! "")
      (bred/switch-buffer! output)
      (bred/message! "Debugger output (*dbg-output*)"))

    (define (goto-end!) (let ((end (end-of console))) (bred/set-point! (car end) (cdr end))))

    (define (console-input)
      (let ((end (end-of console))) (bred/range-text (car prompt) (cdr prompt) (car end) (cdr end) console)))

    (define (send-input!)
      (let ((command (console-input)))
        (add-to-console! "\n")
        (unless (string=? command "")
          (set! history (cons command history))
          (set! recalled #f)
          (send-console! command))
        (add-to-console! "(dbg) ")
        (when (string=? (bred/buffer-name) console) (goto-end!))))

    (define (recall! step)
      (let ((to (+ (or recalled -1) step)))
        (when (< -2 to (length history))
          (unless recalled (set! draft (console-input)))
          (set! recalled (and (>= to 0) to))
          (let ((end (end-of console)))
            (bred/replace-range! (car prompt) (cdr prompt) (car end) (cdr end)
                                 (if recalled (list-ref history recalled) draft)))
          (goto-end!))))

    (define (delete-backward!)
      (when (or (> (bred/point-line) (car prompt))
                (and (= (bred/point-line) (car prompt)) (> (bred/point-col) (cdr prompt))))
        (bred/exec-command! "backward-delete-char")))

    ; ── Prompts ──

    ; Calls proc with what was entered, unless that is nothing.
    (define (ask label initial proc)
      (bred/read-string label (lambda (text) (unless (string=? text "") (proc text))) #:initial initial))

    ; Targets, and files completed as far as they are typed.
    (define (complete-program input)
      (let ((dir (cadr (regex-find "^(.*/|)[^/]*$" input))))
        (filter (lambda (candidate) (string-prefix? input candidate))
                (append (target-names)
                        (map (lambda (name) (string-append dir name))
                             (or (bred/directory-files (if (string=? dir "") "." (bred/expand-file-name dir))) '()))))))

    (define (prompt-launch! initial)
      (bred/completing-read "Debug launch (program [args] or target): " complete-program
                            (lambda (text) (unless (string=? text "") (or (launch-line! text) (bred/bell!))))
                            #:initial initial))

    (define (start!) (prompt-launch! (or (field (launch-config) 'program) "")))

    (define (prompt-attach!)
      (ask "Debug attach PID: " ""
           (lambda (text)
             (let ((pid (text->integer text)))
               (if (and pid (> pid 0))
                   (or (attach! pid "auto") (bred/bell!))
                   (bred/bell! (string-append "Invalid PID: " text)))))))

    ; What is after "scm:", or #f.
    (define (scheme-text text)
      (let ((m (regex-find "^(?:scm|scheme): *(.*)$" text))) (and m (cadr m))))

    (define (prompt-condition! file line)
      (let* ((id (cond ((breakpoint-at file line) => breakpoint-id) (else (add-breakpoint! file line))))
             (b (breakpoint-at file line)))
        (bred/read-string "BP condition (prefix scm: for Scheme): "
          (lambda (text)
            (let* ((scheme (scheme-text text)) (condition (or scheme (string-trim text))))
              (when (set-breakpoint-condition! id condition (and scheme #t))
                (bred/message!
                  (string-append "BP #" (number->string id) (if scheme " Scheme" "")
                                 (if (string=? condition "") " condition cleared" " condition set"))))))
          #:initial (string-append (if (and (breakpoint-scheme? b) (not (string=? (breakpoint-condition b) ""))) "scm:" "")
                                   (breakpoint-condition b)))))

    (define (prompt-watch!)
      (ask "Watch expr: " "" (lambda (text) (say-watch! "" (add-watch! text #f) text))))
    (define (prompt-scheme-watch!)
      (ask "Scheme watch expr: " "" (lambda (text) (say-watch! "Scheme " (add-watch! text #t) text))))
    (define (say-watch! kind id text)
      (bred/message! (string-append "Added " kind "watch #" (number->string id) ": " text)))

    (define (prompt-eval!)
      (ask "Debug eval (scm: or C expr): " ""
        (lambda (text)
          (let* ((scheme (or (scheme-text text) (and (string-prefix? "(" text) text))))
            (bred/message!
              (guard (e (#t (string-append (if scheme "[SCM] error: " "Eval error: ") (error-text e))))
                (if scheme
                    (string-append "[SCM] => " (eval-scheme-text scheme))
                    (string-append "=> " (var-raw (eval-native text))))))))))

    (define (prompt-memory!)
      (ask "Memory address expr: " (memory-expr)
        (lambda (text)
          (cond ((read-memory! text 128)
                 (show-sidebar!)
                 (select-tab! 'memory)
                 (bred/message! (string-append "Memory @ " text)))
                (else (bred/message! (string-append "Memory read failed for " text)))))))

    (define (prompt-pair!)
      (ask "Pair dynamic array (ptr len): " ""
        (lambda (text)
          (let ((typed (regex-find "^\\s*([^\\s:]+):(\\S+)\\s+(\\S.*)$" text)) (plain (regex-find "^\\s*(\\S+)\\s+(\\S.*)$" text)))
            (define (say pointer count id)
              (bred/message! (string-append "Paired " pointer " with " count " (rule #" (number->string id) ")")))
            (cond (typed
                   (let ((type (list-ref typed 1)) (pointer (list-ref typed 2)) (count (list-ref typed 3)))
                     (say (string-append type "." pointer) count (pair-fields! type pointer count))))
                  (plain
                   (say (list-ref plain 1) (list-ref plain 2) (pair-expr! (list-ref plain 1) (list-ref plain 2) "")))
                  (else (bred/bell! "Expected: <ptr_expr> <len_expr> (or <Type:ptr_field> <len_field>)")))))))

    (define (prompt-index! v)
      (let ((path (var-path v)))
        (ask "Jump to array index: " ""
          (lambda (text)
            (let ((index (text->integer text)) (v (find-var path)))
              (cond ((or (not index) (< index 0)) (bred/bell! (string-append "Invalid array index: " text)))
                    ((and v (page-var! v index))
                     (bred/message! (string-append "Showing " (var-name v) " from [" (number->string (var-offset v)) "]")))
                    (else (bred/message! (string-append "Could not jump to index " text)))))))))

    (define (prompt-page-size!)
      (ask "Array page size (4-256): " (number->string (page-size))
        (lambda (text)
          (let ((n (text->integer text)))
            (if (and n (> n 0)) (dbg/set-page-size! n) (bred/bell! (string-append "Invalid page size: " text)))))))

    (define (error-text e)
      (if (error-object? e) (error-object-message e) "failed"))

    ; ── Commands ──

    ; Continues, pauses, or starts, whatever comes next.
    (define (continue!)
      (cond ((stopped?) (dbg/continue!))
            ((string=? (dbg/state) "running") (dbg/pause!))
            ((string=? (or (field (launch-config) 'program) "") "") (prompt-launch! ""))
            (else (restart!))))

    (define (toggle-breakpoint!)
      (dbg/toggle-breakpoint! (source-name (editor-buffer)) (editor-line))
      (bred/message! (string-append "Toggled breakpoint at " (editor-buffer) ":" (number->string (editor-line)))))

    ; The sidebar's + is about the source next to it.
    (define (editor-buffer)
      (if (string=? (bred/buffer-name) sidebar) (with-editor bred/buffer-name) (bred/buffer-name)))
    (define (editor-line)
      (if (string=? (bred/buffer-name) sidebar) (with-editor bred/point-line) (bred/point-line)))

    (define (with-editor proc)
      (let ((from (bred/selected-window)))
        (select-editor!)
        (let ((result (proc)))
          (bred/select-window! from)
          result)))

    (define (toggle-sidebar!)
      (if (sidebar-shown?) (hide-sidebar!) (show-sidebar!))
      (when (toolbar-shown?) (bred/revert-buffer! toolbar))
      (bred/message! (if (sidebar-shown?) "Debugger sidebar shown" "Debugger sidebar hidden")))

    (define (toggle-side!)
      (hide-sidebar!)
      (set! dock-left? (not dock-left?))
      (show-sidebar!)
      (bred/message! (if dock-left? "Debugger sidebar docked left" "Debugger sidebar docked right")))

    (define (toggle-toolbar!)
      (if (toolbar-shown?) (hide-toolbar!) (show-toolbar!))
      (bred/message! (if (toolbar-shown?) "Debugger toolbar shown" "Debugger toolbar hidden")))

    ; Project settings come first, then those of the directory bred was started in, then the user's. #t if any loaded.
    (define (load-debug-config!)
      (let loop ((paths (append (let ((root (bred/project-root))) (if (string=? root "") '() (list (string-append root "/.bred-debug.scm"))))
                                '(".bred-debug.scm")
                                (let ((home (env "HOME"))) (if home (list (string-append home "/.config/bred/debug.scm")) '()))))
                 (loaded '()))
        (if (null? paths)
            (pair? loaded)
            (let ((path (and (file? (car paths)) (bred/file-truename (car paths)))))
              (loop (cdr paths)
                    (if (or (not path) (member path loaded))
                        loaded
                        (guard (e (#t (bred/message! (string-append "Debug config: " (error-text e))) loaded))
                          (bred/load-file path)
                          (bred/message! (string-append "Loaded debug config: " (car paths)))
                          (cons path loaded))))))))

    ; Each name, documentation, procedure, and, if it asks, what for.
    (define commands
      (list
        (list "dbg-start" "Launch debugger target via minibuffer" start! "Program with arguments, or a saved target")
        (list "dbg-attach" "Attach debugger to running PID" prompt-attach! "Process id")
        (list "dbg-continue" "Continue, pause, or launch debug session" continue!
              "Program with arguments, or a saved target (only without a session)")
        (list "dbg-pause" "Interrupt running debug target" dbg/pause!)
        (list "dbg-step-over" "Step over current source line" dbg/step-over!)
        (list "dbg-step-into" "Step into function call" dbg/step-into!)
        (list "dbg-step-out" "Step out of current function" dbg/step-out!)
        (list "dbg-restart" "Restart current debug session" restart!)
        (list "dbg-stop" "Stop and disconnect debug session" dbg/stop!)
        (list "dbg-toggle-breakpoint" "Toggle breakpoint at current line" toggle-breakpoint!)
        (list "dbg-bp-condition" "Edit condition (prefix scm:) on breakpoint"
              (lambda () (prompt-condition! (source-name) (bred/point-line))) "Condition (prefix scm: for Scheme)")
        (list "dbg-add-watch" "Add native debugger watch expression" prompt-watch! "Native expression")
        (list "dbg-add-scheme-watch" "Add live Scheme watch expression" prompt-scheme-watch! "Scheme expression")
        (list "dbg-eval" "Evaluate native or Scheme expression" prompt-eval! "Expression (prefix scm: for Scheme)")
        (list "dbg-toggle-sidebar" "Show or hide debugger inspector sidebar" toggle-sidebar!)
        (list "dbg-toggle-sidebar-side" "Toggle sidebar dock left or right" toggle-side!)
        (list "dbg-toggle-toolbar" "Show or hide debug control toolbar" toggle-toolbar!)
        (list "dbg-console" "Open interactive *dbg-console* buffer" open-console!)
        (list "dbg-output" "Open target *dbg-output* buffer" open-output!)
        (list "dbg-mem-view" "Inspect target memory at address" prompt-memory! "Address expression")
        (list "dbg-focus-sidebar" "Show and focus debugger sidebar" focus-sidebar!)
        (list "dbg-load-config" "Load .bred-debug.scm launch config"
              (lambda ()
                (if (load-debug-config!)
                    (bred/message! "Loaded debug config (.bred-debug.scm)")
                    (bred/bell! "No .bred-debug.scm or ~/.config/bred/debug.scm found"))))
        (list "dbg-pair-array" "Pair pointer and length expressions as a dynamic array" prompt-pair!
              "Pointer and length expressions")
        (list "dbg-unpair-array" "Remove last dynamic array association"
              (lambda () (or (unpair-last!) (bred/bell! "No dynamic array associations"))))
        (list "dbg-clear-array-pairs" "Clear all dynamic array associations" dbg/clear-array-pairs!)
        (list "dbg-set-page-size" "Set array pagination page size (4-256)" prompt-page-size! "Array page size (4-256)")
        (list "dbg-show-variables" "Show variables in the debugger sidebar" (lambda () (select-tab! 'variables)))
        (list "dbg-show-registers" "Show registers in the debugger sidebar" (lambda () (select-tab! 'registers)))
        (list "dbg-show-memory" "Show memory in the debugger sidebar" (lambda () (select-tab! 'memory)))
        (list "dbg-show-disassembly" "Show disassembly in the debugger sidebar" (lambda () (select-tab! 'disassembly)))
        (list "dbg-sidebar-activate" "Expand, visit, or pick the sidebar row at point" activate!)
        (list "dbg-sidebar-pair" "Pick the variable at point as half of a dynamic array" pair!)
        (list "dbg-sidebar-unpair" "Remove the array association of the variable at point" unpair-row!)
        (list "dbg-sidebar-previous-page" "Show earlier elements of the variable at point" previous-page!)
        (list "dbg-sidebar-next-page" "Show later elements of the variable at point" next-page!)
        (list "dbg-sidebar-format" "Change the number format of the variable at point" format!)
        (list "dbg-sidebar-remove" "Remove the watch or breakpoint at point" remove!)
        (list "dbg-sidebar-toggle" "Enable or disable the breakpoint at point" toggle-breakpoint-at-point!)
        (list "dbg-sidebar-leave" "Cancel array pairing, or go back to the editor" leave!)
        (list "dbg-console-send" "Send the command after the *dbg-console* prompt" send-input!)
        (list "dbg-console-previous" "Recall the previous *dbg-console* command" (lambda () (recall! 1)))
        (list "dbg-console-next" "Recall the next *dbg-console* command" (lambda () (recall! -1)))
        (list "dbg-console-delete-backward" "Delete the character before point, but not the prompt" delete-backward!)))

    (define bindings
      '(("F5" . "dbg-continue") ("S-F5" . "dbg-stop") ("C-S-F5" . "dbg-restart") ("F6" . "dbg-pause")
        ("F9" . "dbg-toggle-breakpoint") ("F10" . "dbg-step-over") ("F11" . "dbg-step-into") ("S-F11" . "dbg-step-out")
        ("C-c d s" . "dbg-start") ("C-c d a" . "dbg-attach") ("C-c d c" . "dbg-continue") ("C-c d p" . "dbg-pause")
        ("C-c d n" . "dbg-step-over") ("C-c d i" . "dbg-step-into") ("C-c d o" . "dbg-step-out")
        ("C-c d r" . "dbg-restart") ("C-c d k" . "dbg-stop") ("C-c d b" . "dbg-toggle-breakpoint")
        ("C-c d B" . "dbg-bp-condition") ("C-c d w" . "dbg-add-watch") ("C-c d W" . "dbg-add-scheme-watch")
        ("C-c d e" . "dbg-eval") ("C-c d v" . "dbg-toggle-sidebar") ("C-c d t" . "dbg-toggle-toolbar")
        ("C-c d g" . "dbg-console")))

    (define (keymap . bindings)
      (let ((keys (bred/make-keymap)))
        (for-each (lambda (b) (bred/keymap-set! keys (car b) (cdr b))) bindings)
        keys))

    (define (install-modes!)
      (bred/define-mode! "Debugger Sidebar"
        #:keymap
        (keymap '("1" . "dbg-show-variables") '("2" . "dbg-show-registers") '("3" . "dbg-show-memory")
                '("4" . "dbg-show-disassembly") '("+" . "dbg-add-watch") '("S" . "dbg-add-scheme-watch")
                '("n" . "next-line") '("p" . "previous-line")
                '("RET" . "dbg-sidebar-activate") '("TAB" . "dbg-sidebar-activate") '("SPC" . "dbg-sidebar-activate")
                '("a" . "dbg-sidebar-pair") '("u" . "dbg-sidebar-unpair") '("A" . "dbg-sidebar-unpair")
                '("[" . "dbg-sidebar-previous-page") '("Left" . "dbg-sidebar-previous-page")
                '("]" . "dbg-sidebar-next-page") '("Right" . "dbg-sidebar-next-page")
                '("/" . "dbg-sidebar-format") '("t" . "dbg-sidebar-toggle")
                '("d" . "dbg-sidebar-remove") '("Delete" . "dbg-sidebar-remove") '("Backspace" . "dbg-sidebar-remove")
                '("ESC" . "dbg-sidebar-leave") '("C-g" . "dbg-sidebar-leave")))
      (bred/define-mode! "Debugger Toolbar")
      (bred/define-mode! "Debugger Console"
        #:keymap (keymap '("RET" . "dbg-console-send") '("M-p" . "dbg-console-previous")
                         '("M-n" . "dbg-console-next") '("Backspace" . "dbg-console-delete-backward"))))

    (define (install-faces!)
      (bred/define-face! 'dbg-section #:fg "accent" #:bg "modeline-inactive-bg")
      (bred/define-face! 'dbg-accent #:fg "accent")
      (bred/define-face! 'dbg-tab #:fg "accent" #:underline #t)
      (bred/define-face! 'dbg-dim #:fg "gutter-fg")
      (bred/define-face! 'dbg-changed #:fg "dbg-changed-fg")
      (bred/define-face! 'dbg-error #:fg "diag-error-fg")
      (bred/define-face! 'dbg-pc #:fg "dbg-pc-fg")
      (bred/define-face! 'dbg-pc-line #:fg "dbg-pc-fg" #:bg "dbg-pc-bg")
      (bred/define-face! 'dbg-frame #:fg "dbg-pc-fg" #:bg "dbg-frame-bg")
      (bred/define-face! 'dbg-breakpoint #:fg "dbg-bp-fg")
      (bred/define-face! 'dbg-breakpoint-disabled #:fg "dbg-bp-disabled-fg")
      (bred/define-face! 'dbg-breakpoint-condition #:fg "dbg-bp-cond-fg"))

    ; env is where Scheme expressions, printers, and hooks are evaluated.
    (define (bred/install-debugger! env)
      (set-globals! env)
      (connect-ui! refresh! open! show-source! append-console! append-output!)
      (install-faces!)
      (for-each (lambda (c)
                  (apply bred/define-command! (car c) (list-ref c 2) (cadr c) "Debugger"
                         (if (pair? (cdr (cddr c))) (list (cdr (cddr c))) '())))
                commands)
      (install-modes!)
      (for-each (lambda (b) (bred/bind-key! (car b) (cdr b))) bindings)
      (bred/add-hook! "click-hook" follow-click!)
      (bred/add-hook! "after-change-hook" follow-edit!)
      (bred/add-hook! "window-change-hook" follow-windows!)
      (bred/add-hook! "after-init-hook" load-debug-config!))

    ; ── What outlives the editor ──

    (define (debugger-settings)
      (when (sidebar-shown?) (remember-share!))
      (append (list (cons 'sidebar_visible (sidebar-shown?)) (cons 'sidebar_ratio (inexact sidebar-share))
                    (cons 'sidebar_dock_left dock-left?))
              (session-settings)))

    (define (restore-debugger-settings! settings)
      (let ((share (field settings 'sidebar_ratio)))
        (hide-sidebar!)
        (set! dock-left? (eq? (field settings 'sidebar_dock_left) #t))
        (when (and (number? share) (<= 0.15 share 0.6)) (set! sidebar-share share))
        (restore-settings! settings)
        (when (eq? (field settings 'sidebar_visible) #t) (show-sidebar!))))))
