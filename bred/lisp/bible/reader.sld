; The Bible reader: *bible:ID* buffers in the Bible mode, side-by-side translations in linked groups, search, and
; the bred/bible-* procedures and bible-* commands. Parsing is (summa usfm); storage is (bible store).
(define-library (bible reader)
  (export bred/bible!
          bred/bible-goto!
          bred/bible-translation!
          bred/bible-add-translation!
          bred/bible-link!
          bred/bible-unlink!
          bred/bible-download!
          bred/bible-load-local!
          bred/bible-search
          bred/bible-state
          bred/bible-views
          bred/bible-step-chapter!
          bred/bible-yank-verse!
          bred/bible-set-data-dir!
          bred/bible-set-url!
          bred/bible-installed?
          bred/bible-downloading?)
  (import (scheme base)
          (scheme char)
          (scheme list)
          (summa usfm)
          (bred core)
          (bible layout)
          (bible store))
  (begin
    ; ── Faces ──

    (bred/define-face! 'bible-verse #:inherit 'number)
    (bred/define-face! 'bible-wj #:fg "#d75f5f")
    (bred/define-face! 'bible-nd #:bold #t)
    (bred/define-face! 'bible-add #:italic #t)
    (bred/define-face! 'bible-qt #:inherit 'string)
    (bred/define-face! 'bible-sc #:bold #t)
    (bred/define-face! 'bible-italic #:italic #t)
    (bred/define-face! 'bible-bold #:bold #t)
    (bred/define-face! 'bible-heading #:inherit 'keyword #:bold #t)
    (bred/define-face! 'bible-reference #:inherit 'comment #:italic #t)
    (bred/define-face! 'bible-description #:inherit 'comment #:italic #t)
    (bred/define-face! 'bible-footnote-ref #:inherit 'constant)
    (bred/define-face! 'bible-footnote #:inherit 'comment)
    (bred/define-face! 'bible-notice #:inherit 'comment #:italic #t)
    (bred/define-face! 'bible-pill #:inherit 'builtin)
    (bred/define-face! 'bible-pill-on #:inherit 'keyword #:bold #t)

    ; ── Views: one per reader buffer ──

    ; group is 0 when unlinked, else 1 to 26 for A to Z. lines holds the display lines below the header.
    (define-record-type <view>
      (make-view buffer translation book chapter verse missing group footnotes? numbers? words-of-jesus?
                 lines width start)
      view?
      (buffer view-buffer)
      (translation view-translation set-view-translation!)
      (book view-book set-view-book!)
      (chapter view-chapter set-view-chapter!)
      (verse view-verse set-view-verse!)
      (missing view-missing set-view-missing!) ; #f, or the notice shown instead of text
      (group view-group set-view-group!)
      (footnotes? view-footnotes? set-view-footnotes!)
      (numbers? view-numbers? set-view-numbers!)
      (words-of-jesus? view-words-of-jesus? set-view-words-of-jesus!)
      (lines view-lines set-view-lines!)
      (width view-width set-view-width!)
      (start view-start set-view-start!)) ; first window line last seen, to notice scrolling

    (define views '())     ; in the order they were opened
    (define syncing? #f)   ; moving a group, so its own moves do not echo
    (define header-lines 2) ; the pill line and a blank line come before the text

    (define (view-for-buffer name)
      (find (lambda (v) (string=? name (view-buffer v))) views))

    (define (active-view)
      (view-for-buffer (bred/buffer-name)))

    (define (view-tr view)
      (bible-loaded (view-translation view)))

    (define (window-of view)
      (find (lambda (w) (string=? (bred/window-buffer w) (view-buffer view))) (bred/window-list)))

    (define (layout-width window)
      (max 20 (- (car (bred/window-size window)) 1)))

    (define (book-name code)
      (or (usfm-book-name code) code))

    (define (group-name group)
      (if (= group 0) "unlinked" (string (integer->char (+ 64 group)))))

    (define (say . parts)
      (bred/message! (apply string-append parts)))

    (define (n->s n) (number->string n))

    (define (missing-notice book chapter verse tr)
      (string-append (book-name book) " " (n->s chapter) ":" (n->s verse) " is not present in "
                     (translation-name tr)))

    ; ── Drawing ──

    (define (display-lines view)
      (let ((tr (view-tr view)))
        (cond
          ((not tr) (bible-notice-lines "Translation not loaded."))
          ((view-missing view) (bible-notice-lines (view-missing view)))
          ((usfm-chapter (translation-bible tr) (view-book view) (view-chapter view))
           => (lambda (chapter)
                (bible-layout-chapter chapter
                                      (string-append (book-name (view-book view)) " " (n->s (view-chapter view)))
                                      (view-width view)
                                      (view-footnotes? view)
                                      (view-numbers? view)
                                      (view-words-of-jesus? view))))
          (else (bible-notice-lines
                  (string-append "Chapter " (n->s (view-chapter view)) " not found in " (translation-name tr) "."))))))

    ; (label on? action) for each button on the first line.
    (define (pills view)
      (let ((tr (view-tr view)))
        (list (list (if tr (translation-label tr) (view-translation view)) #t
                    (lambda () (bred/exec-command! "bible-translation")))
              (list (book-name (view-book view)) #f (lambda () (bred/exec-command! "bible-goto")))
              (list "<" #f (lambda () (step-chapter! view -1)))
              (list (string-append "Ch " (n->s (view-chapter view))) #f
                    (lambda () (bred/exec-command! "bible-goto")))
              (list ">" #f (lambda () (step-chapter! view 1)))
              (list (if (= 0 (view-group view)) "Unlinked" (string-append "Link: " (group-name (view-group view))))
                    (> (view-group view) 0)
                    (lambda () (set-group! view (modulo (+ 1 (view-group view)) 5))))
              (list "+Split" #f (lambda () (bred/exec-command! "bible-add-translation")))
              (list "fn" (view-footnotes? view) (lambda () (toggle! view 'footnotes)))
              (list "#" (view-numbers? view) (lambda () (toggle! view 'numbers)))
              (list "WJ" (view-words-of-jesus? view) (lambda () (toggle! view 'words-of-jesus))))))

    ; The revert procedure of a reader buffer: runs with it active.
    (define (draw! view)
      (let* ((lines (display-lines view))
             (buttons (pills view))
             (labels (map (lambda (p) (string-append "[" (car p) "]")) buttons)))
        (set-view-lines! view (list->vector lines))
        (bred/set-buffer-text!
          (string-append (apply string-append
                                (cdr (append-map (lambda (l) (list " " l)) labels)))
                         "\n\n"
                         (apply string-append
                                (cdr (append-map (lambda (l) (list "\n" (bible-line-text l))) lines)))))
        (let loop ((buttons buttons) (labels labels) (col 0))
          (when (pair? buttons)
            (let ((end (+ col (bytevector-length (string->utf8 (car labels))))))
              (bred/add-button! 1 col end (list-ref (car buttons) 2))
              (bred/put-text-property! 1 col 1 end 'face (if (cadr (car buttons)) 'bible-pill-on 'bible-pill))
              (loop (cdr buttons) (cdr labels) (+ end 1)))))
        (let loop ((lines lines) (line (+ header-lines 1)))
          (when (pair? lines)
            (for-each (lambda (f) (bred/put-text-property! line (car f) line (cadr f) 'face (list-ref f 2)))
                      (bible-line-faces (car lines)))
            (loop (cdr lines) (+ line 1))))
        (bred/set-mode-line! (string-append "*bible* " (view-translation view) "  "
                                            (book-name (view-book view)) " " (n->s (view-chapter view))
                                            ":" (n->s (view-verse view)) "  [" (group-name (view-group view))
                                            "]  n/p chapter  g goto  / search  y yank  q quit"))))

    (define (render! view)
      (let ((w (window-of view)))
        (if w (set-view-width! view (layout-width w)))
        (bred/revert-buffer! (view-buffer view))))

    ; ── Point and scrolling ──

    ; The buffer line that shows `verse`, else the first one after it, else the title.
    (define (verse-line view verse)
      (let ((lines (view-lines view)))
        (let loop ((i 0) (after #f))
          (if (= i (vector-length lines))
              (+ header-lines 1 (or after 0))
              (let* ((l (vector-ref lines i))
                     (first (bible-line-first l)))
                (cond
                  ((or (bible-line-note? l) (= first 0)) (loop (+ i 1) after))
                  ((<= first verse (bible-line-last l)) (+ header-lines 1 i))
                  ((and (not after) (> first verse)) (loop (+ i 1) i))
                  (else (loop (+ i 1) after))))))))

    (define (first-verse-line? view line)
      (= line (verse-line view 0)))

    ; The first verse in sight in its window.
    (define (top-verse view)
      (let* ((w (window-of view))
             (lines (view-lines view))
             (from (if w (max 0 (- (bred/window-start w) header-lines 1)) 0)))
        (let loop ((i from))
          (cond
            ((>= i (vector-length lines)) (max 1 (view-verse view)))
            ((and (not (bible-line-note? (vector-ref lines i))) (> (bible-line-first (vector-ref lines i)) 0))
             (bible-line-first (vector-ref lines i)))
            (else (loop (+ i 1)))))))

    ; Puts point on `line` in every window of the view and scrolls it to the top. A chapter's first verse keeps
    ; the buttons in sight unless `exact?`.
    (define (show-line! view line exact?)
      (let ((top (if (and (not exact?) (first-verse-line? view line)) 1 line))
            (home (bred/selected-window)))
        (for-each (lambda (w)
                    (when (string=? (bred/window-buffer w) (view-buffer view))
                      (bred/select-window! w)
                      (bred/set-point! line 0)
                      (bred/set-window-start! w top)))
                  (bred/window-list))
        (bred/select-window! home)
        (set-view-start! view top)))

    (define (show-verse! view verse exact?)
      (show-line! view (verse-line view verse) exact?))

    ; ── Moving ──

    (define (move! view book chapter verse exact?)
      (let ((redraw? (or (view-missing view)
                         (not (string=? book (view-book view)))
                         (not (= chapter (view-chapter view))))))
        (set-view-missing! view #f)
        (set-view-book! view book)
        (set-view-chapter! view chapter)
        (set-view-verse! view verse)
        (if redraw? (render! view))
        (show-verse! view verse exact?)))

    (define (mark-missing! view notice)
      (set-view-missing! view notice)
      (render! view))

    (define (call-syncing thunk)
      (dynamic-wind (lambda () (set! syncing? #t)) thunk (lambda () (set! syncing? #f))))

    (define (peers view)
      (filter (lambda (p) (and (not (eq? p view)) (= (view-group p) (view-group view)) (view-tr p))) views))

    ; Moves the rest of the group to where `src` is: its verse, or with scroll-only? the verse at its top.
    (define (sync-group! src scroll-only?)
      (let ((tr (view-tr src)))
        (when (and (> (view-group src) 0) (not syncing?) tr (not (view-missing src)))
          (let ((anchor (if scroll-only? (top-verse src) (max 1 (view-verse src))))
                (lxx? (usfm-bible-lxx? (translation-bible tr))))
            (call-syncing
              (lambda ()
                (for-each
                  (lambda (peer)
                    (let* ((ptr (view-tr peer))
                           (m (usfm-map-anchor (translation-bible ptr) (view-book src) (view-chapter src) anchor lxx?)))
                      (if m
                          (move! peer (car m) (cadr m) (caddr m) scroll-only?)
                          (mark-missing! peer (missing-notice (view-book src) (view-chapter src) anchor ptr)))))
                  (peers src))))))))

    (define (goto! view text)
      (let ((tr (view-tr view))
            (ref (usfm-parse-ref text)))
        (cond
          ((not tr) #f)
          ((not ref) (say "Unrecognized Bible reference: " text) #f)
          (else
           (let* ((book (car ref)) (chapter (cadr ref)) (verse (caddr ref))
                  (m (usfm-map-anchor (translation-bible tr) book chapter verse #f)))
             (cond
               (m
                (move! view (car m) (cadr m) (caddr m) #f)
                (sync-group! view #f)
                (say (book-name (car m)) " " (n->s (cadr m)) ":" (n->s (caddr m)) " (" (translation-label tr) ")"))
               (else
                ; Not in this translation, but the rest of the group may have it.
                (mark-missing! view (missing-notice book chapter verse tr))
                (when (> (view-group view) 0)
                  (call-syncing
                    (lambda ()
                      (for-each (lambda (peer)
                                  (let ((pm (usfm-map-anchor (translation-bible (view-tr peer)) book chapter verse #f)))
                                    (if pm (move! peer (car pm) (cadr pm) (caddr pm) #f))))
                                (peers view)))))))
             #t)))))

    (define (step-chapter! view delta)
      (let* ((tr (view-tr view))
             (books (if tr (usfm-bible-books (translation-bible tr)) '()))
             (tail (find-tail (lambda (b) (string=? (car b) (view-book view))) books))
             (chapters (if tail (cdar tail) '()))
             (i (list-index (lambda (c) (= c (view-chapter view))) chapters))
             (before (let loop ((bs books) (prev #f))
                       (cond ((or (null? bs) (eq? bs tail)) prev) (else (loop (cdr bs) (car bs)))))))
        (define (go book chapter)
          (move! view book chapter 1 #f)
          (sync-group! view #f)
          (say (book-name book) " " (n->s chapter))
          #t)
        (cond
          ((not i) #f)
          ((> delta 0)
           (cond
             ((< (+ i 1) (length chapters)) (go (view-book view) (list-ref chapters (+ i 1))))
             ((pair? (cdr tail)) (go (car (cadr tail)) (cadr (cadr tail))))
             (else (say "End of translation") #f)))
          ((> i 0) (go (view-book view) (list-ref chapters (- i 1))))
          (before (go (car before) (last before)))
          (else (say "Beginning of translation") #f))))

    (define (set-group! view group)
      (set-view-group! view group)
      (if (= group 0)
          (say "Bible pane unlinked")
          (begin
            ; Joining a group moves this pane to where the group is.
            (let ((leader (find (lambda (p) (and (not (eq? p view)) (= (view-group p) group) (not (view-missing p))))
                                views)))
              (if leader (sync-group! leader #f)))
            (say "Bible pane linked to Group " (group-name group))))
      (render! view)
      #t)

    (define (toggle! view what)
      (case what
        ((footnotes) (set-view-footnotes! view (not (view-footnotes? view))))
        ((numbers) (set-view-numbers! view (not (view-numbers? view))))
        (else (set-view-words-of-jesus! view (not (view-words-of-jesus? view)))))
      (render! view)
      (say (case what ((footnotes) "Footnotes: ") ((numbers) "Verse numbers: ") (else "Words of Jesus highlight: "))
           (if (case what
                 ((footnotes) (view-footnotes? view))
                 ((numbers) (view-numbers? view))
                 (else (view-words-of-jesus? view)))
               "ON" "OFF"))
      #t)

    ; ── Opening ──

    (define (unique-buffer-name id)
      (let ((base (string-append "*bible:" id "*")))
        (let loop ((n 2) (name base))
          (if (member name (bred/buffer-list))
              (loop (+ n 1) (string-append base "<" (n->s n) ">"))
              name))))

    ; Splits the selected window and selects the new one.
    (define (split-right!)
      (let ((before (bred/window-list)))
        (bred/split! "right")
        (let ((new (find (lambda (w) (not (memv w before))) (bred/window-list))))
          (if new (bred/select-window! new)))))

    ; Opens a reader on `tr` in the selected window, or in a new split. A pane opened from another one takes
    ; its link group and place.
    (define (open-view! tr split? from)
      (let* ((books (usfm-bible-books (translation-bible tr)))
             (group (if (and from (> (view-group from) 0)) (view-group from) 1))
             (view (make-view (unique-buffer-name (translation-id tr)) (translation-id tr)
                              (if (pair? books) (caar books) "GEN")
                              (if (and (pair? books) (pair? (cdar books))) (cadr (car books)) 1)
                              1 #f group #t #t #t (vector) 78 1)))
        (when from
          (if (= 0 (view-group from)) (set-view-group! from group))
          (let ((m (and (view-tr from)
                        (usfm-map-anchor (translation-bible tr) (view-book from) (view-chapter from)
                                         (max 1 (view-verse from)) (usfm-bible-lxx? (translation-bible (view-tr from)))))))
            (if m
                (begin (set-view-book! view (car m)) (set-view-chapter! view (cadr m)) (set-view-verse! view (caddr m)))
                (set-view-missing! view (missing-notice (view-book from) (view-chapter from)
                                                        (max 1 (view-verse from)) tr)))))
        (set! views (append views (list view)))
        (if split? (split-right!))
        (set-view-width! view (layout-width (bred/selected-window)))
        (bred/create-special-buffer! (view-buffer view) "Bible" #:revert (lambda () (draw! view)))
        (bred/switch-buffer! (view-buffer view))
        (install-hooks!)
        (bred/add-hook! "kill-buffer-hook"
          (lambda (name) (set! views (remove (lambda (v) (eq? v view)) views)))
          #t)
        (show-verse! view (view-verse view) #f)
        (say "Bible: " (translation-name tr) " (" (translation-label tr) ")")
        #t))

    ; Asks before downloading; `then` gets the installed translation.
    (define (offer-download! id then)
      (let ((entry (bible-catalog-entry id)))
        (cond
          ((not entry) (say "Unknown Bible translation: " id) #f)
          (else
           (bred/y-or-n?
             (string-append "Download " (catalog-name entry) " (~" (number->string (catalog-megabytes entry))
                            " MB) to " (bible-data-dir) "? ")
             (lambda (yes?)
               (if yes?
                   (begin
                     (say "Downloading " (catalog-id entry) "...")
                     (bible-download! entry
                       (lambda (why)
                         (let ((tr (and (not why) (bible-load-installed (catalog-id entry)))))
                           (cond
                             (tr (say "Installed " (catalog-id entry)) (then tr))
                             (else (say "Bible download failed (" (catalog-id entry) "): " (or why "unreadable"))))))))
                   (say "Bible download canceled"))))
           #t))))

    ; ── Search ──

    (define search-hits '())
    (define search-source #f) ; (buffer . translation-id)
    (define search-title "")

    (define (draw-search!)
      (bred/set-buffer-text!
        (apply string-append
               search-title "\n"
               (if (null? search-hits)
                   (list "(No matches found)\n")
                   (map (lambda (h)
                          (string-append (book-name (car h)) " " (n->s (cadr h)) ":" (n->s (caddr h)) "  "
                                         (list-ref h 3) "\n"))
                        search-hits))))
      (let loop ((hits search-hits) (line 2))
        (when (pair? hits)
          (let ((h (car hits)))
            (bred/add-button! line 0 #f (lambda () (jump-to-hit! h)))
            (loop (cdr hits) (+ line 1))))))

    (define (jump-to-hit! hit)
      (let ((ref (string-append (car hit) " " (n->s (cadr hit)) ":" (n->s (caddr hit))))
            (src (and search-source (view-for-buffer (car search-source)))))
        (cond
          (src (bred/switch-buffer! (view-buffer src)))
          (search-source (bred/bible! (cdr search-source))))
        (bred/bible-goto! ref)))

    ; ── Public procedures ──

    (define (bred/bible! . args)
      (let* ((id (if (and (pair? args) (string? (car args)) (not (string=? (car args) ""))) (car args) "bsb"))
             (open (find (lambda (v) (string-ci=? id (view-translation v))) views)))
        (cond
          (open (bred/switch-buffer! (view-buffer open)))
          ((bible-load-installed id) => (lambda (tr) (open-view! tr #f #f)))
          (else (offer-download! id (lambda (tr) (open-view! tr #f #f)))))))

    (define (bred/bible-goto! reference)
      (let ((view (active-view)))
        (if view
            (goto! view reference)
            (begin (say "No active Bible buffer (run M-x bible first)") #f))))

    (define (bred/bible-translation! id)
      (let ((view (active-view)))
        (cond
          ((not view) (bred/bible! id))
          ((bible-load-installed id)
           => (lambda (tr)
                (let* ((old (view-tr view))
                       (m (usfm-map-anchor (translation-bible tr) (view-book view) (view-chapter view)
                                           (max 1 (view-verse view))
                                           (and old (usfm-bible-lxx? (translation-bible old))))))
                  (set-view-translation! view (translation-id tr))
                  (if m
                      (begin
                        (set-view-missing! view #f)
                        (set-view-book! view (car m))
                        (set-view-chapter! view (cadr m))
                        (set-view-verse! view (caddr m)))
                      (set-view-missing! view (missing-notice (view-book view) (view-chapter view)
                                                              (max 1 (view-verse view)) tr)))
                  (render! view)
                  (show-verse! view (view-verse view) #f)
                  (say "Switched to " (translation-name tr) " (" (translation-label tr) ")")
                  #t)))
          (else (offer-download! id (lambda (tr) (bred/bible-translation! (translation-id tr))))))))

    (define (bred/bible-add-translation! id)
      (let ((tr (bible-load-installed id)))
        (if tr
            (open-view! tr #t (active-view))
            (offer-download! id (lambda (tr) (open-view! tr #t (active-view)))))))

    (define (bred/bible-link! . args)
      (let ((view (active-view))
            (name (if (pair? args) (car args) "A")))
        (cond
          ((not view) #f)
          ((or (string=? name "") (member (string-downcase name) '("unlinked" "none" "0"))) (set-group! view 0))
          ((char<=? #\A (char-upcase (string-ref name 0)) #\Z)
           (set-group! view (- (char->integer (char-upcase (string-ref name 0))) 64)))
          (else #f))))

    (define (bred/bible-unlink!)
      (let ((view (active-view)))
        (and view (set-group! view 0))))

    (define (bred/bible-download! id)
      (offer-download! id (lambda (tr) (if (active-view) (bred/bible-translation! (translation-id tr)) (open-view! tr #f #f)))))

    (define (bred/bible-load-local! id path . name)
      (let ((tr (bible-load-local! id path (and (pair? name) (car name)))))
        (if tr
            (let ((from (active-view)))
              (open-view! tr (and from #t) from))
            (begin (say "Failed to load local Bible: " path) #f))))

    (define (bred/bible-search query)
      (let* ((view (active-view))
             (tr (and view (view-tr view))))
        (cond
          ((not tr) (say "No active Bible buffer") #f)
          ((string=? query "") #f)
          (else
           (set! search-hits (usfm-search (translation-bible tr) query 500))
           (set! search-source (cons (view-buffer view) (translation-id tr)))
           (set! search-title (string-append "Bible Search (" (translation-label tr) ") for \"" query "\" — "
                                             (n->s (length search-hits)) " match(es)"))
           (bred/create-special-buffer! "*bible-search*" "Bible-Search" #:revert draw-search!)
           (bred/switch-buffer! "*bible-search*")
           (bred/set-point! (if (null? search-hits) 1 2) 0)
           (say "Bible search: " (n->s (length search-hits)) " match(es)")
           #t))))

    (define (bred/bible-state)
      (let ((view (active-view)))
        (and view
             (string-append "(" (view-translation view) " " (view-book view) " " (n->s (view-chapter view)) ":"
                            (n->s (view-verse view)) " " (group-name (view-group view)) ")"))))

    (define (bred/bible-views)
      (map (lambda (v)
             (list (cons 'buffer (view-buffer v))
                   (cons 'translation (view-translation v))
                   (cons 'book (view-book v))
                   (cons 'chapter (view-chapter v))
                   (cons 'verse (view-verse v))
                   (cons 'group (and (> (view-group v) 0) (group-name (view-group v))))
                   (cons 'missing (view-missing v))
                   (cons 'footnotes (view-footnotes? v))
                   (cons 'verse-numbers (view-numbers? v))
                   (cons 'words-of-jesus (view-words-of-jesus? v))))
           views))

    (define (bred/bible-step-chapter! delta)
      (let ((view (active-view)))
        (and view (step-chapter! view delta))))

    (define (bred/bible-yank-verse!)
      (let* ((view (active-view))
             (tr (and view (not (view-missing view)) (view-tr view)))
             (verse (and tr (max 1 (view-verse view))))
             (text (and tr (usfm-verse-text (translation-bible tr) (view-book view) (view-chapter view) verse))))
        (and text
             (let ((cite (string-append (book-name (view-book view)) " " (n->s (view-chapter view)) ":" (n->s verse)
                                        " (" (translation-label tr) ")")))
               (bred/kill-new! (string-append text " — " cite))
               (say "Yanked " cite)
               #t))))

    (define (bred/bible-set-data-dir! dir) (bible-set-data-dir! dir))
    (define (bred/bible-set-url! id url) (bible-set-url! id url))
    (define (bred/bible-installed? id) (and (or (bible-loaded id) (bible-installed? id)) #t))
    (define (bred/bible-downloading?) (and (bible-downloading) #t))

    ; ── Hooks ──

    ; Added when a reader opens, so Bred without one runs none of them. Adding one again is a no-op.
    (define (install-hooks!)
      (bred/add-hook! "window-scroll-hook" sync-scrolled!)
      (bred/add-hook! "window-change-hook" relayout-resized!))

    ; Scrolling a linked pane scrolls the rest of its group.
    (define (sync-scrolled!)
      (unless syncing?
        (for-each (lambda (v)
                    (let ((w (window-of v)))
                      (when w
                        (let ((start (bred/window-start w)))
                          (unless (= start (view-start v))
                            (set-view-start! v start)
                            (sync-group! v #t))))))
                  views)))

    ; A window that changed width lays its text out again.
    (define (relayout-resized!)
      (for-each (lambda (v)
                  (let ((w (window-of v)))
                    (when (and w (not (= (layout-width w) (view-width v))))
                      (render! v)
                      (show-verse! v (max 1 (view-verse v)) #f))))
                views))

    ; ── Commands and keys ──

    (define (with-view proc)
      (lambda ()
        (let ((view (active-view)))
          (if view (proc view) (begin (say "Not in a Bible buffer") #f)))))

    (define (translation-choices)
      (append (map (lambda (e)
                     (string-append (catalog-id e)
                                    (if (bible-installed? (catalog-id e))
                                        " [installed]"
                                        (string-append " [download ~" (number->string (catalog-megabytes e)) " MB]"))))
                   bible-catalog)
              (map translation-id (filter translation-local? (bible-translations)))))

    (define (first-word text)
      (let loop ((i 0))
        (if (or (= i (string-length text)) (char=? (string-ref text i) #\space))
            (substring text 0 i)
            (loop (+ i 1)))))

    (define (book-choices)
      (let* ((view (active-view)) (tr (and view (view-tr view))))
        (if tr
            (map (lambda (b) (book-name (car b))) (usfm-bible-books (translation-bible tr)))
            '())))

    ; Moves point a line and makes the verse there the pane's verse.
    (define (move-line! view delta)
      (let* ((n (bred/line-count))
             (line (max 1 (min n (+ (bred/point-line) delta))))
             (i (- line header-lines 1)))
        (bred/set-point! line 0)
        (when (and (>= i 0) (< i (vector-length (view-lines view))))
          (let ((l (vector-ref (view-lines view) i)))
            (when (and (not (bible-line-note? l)) (> (bible-line-first l) 0)
                       (not (= (bible-line-first l) (view-verse view))))
              (set-view-verse! view (bible-line-first l))
              (sync-group! view #f))))
        #t))

    (define (command name proc doc . prompts)
      (bred/define-command! name proc doc "Bible" (if (pair? prompts) (car prompts) '())))

    (command "bible" (lambda () (bred/bible! "bsb")) "Open the Bible reader (*bible:bsb*)"
             '("Download the translation? (y/n, only if missing)"))
    (command "bible-goto"
             (lambda ()
               (bred/completing-read "Bible goto (e.g. Gen 1, Psalm 23:1-6): " (lambda (input) (book-choices))
                                     (lambda (ref) (unless (string=? ref "") (bred/bible-goto! ref)))))
             "Jump to a Bible reference (e.g. Gen 1, Psalm 23:1-6)" '("Reference"))
    (command "bible-translation"
             (lambda ()
               (bred/completing-read "Switch Bible translation: " (translation-choices)
                                     (lambda (id) (unless (string=? id "") (bred/bible-translation! (first-word id))))))
             "Switch the translation of the Bible pane" '("Translation"))
    (command "bible-add-translation"
             (lambda ()
               (bred/completing-read "Open side-by-side Bible translation: " (translation-choices)
                                     (lambda (id) (unless (string=? id "") (bred/bible-add-translation! (first-word id))))))
             "Open another translation side by side" '("Translation"))
    (command "bible-link"
             (lambda ()
               (bred/completing-read "Bible link group (Unlinked or A-Z): " '("Unlinked" "A" "B" "C" "D" "E" "F")
                                     bred/bible-link!))
             "Put the Bible pane in a link group (A-Z)" '("Pane link"))
    (command "bible-unlink" bred/bible-unlink! "Unlink the Bible pane to browse on its own")
    (command "bible-download"
             (lambda ()
               (bred/completing-read "Download Bible translation: " (map catalog-id bible-catalog)
                                     (lambda (id) (unless (string=? id "") (bred/bible-download! (first-word id))))))
             "Download a catalog translation (asks first)" '("Translation" "Download it? (y/n)"))
    (command "bible-search"
             (lambda ()
               (bred/read-string "Bible search: " (lambda (q) (unless (string=? q "") (bred/bible-search q)))))
             "Search the text of the Bible pane's translation" '("Search text"))
    (command "bible-load-local"
             (lambda ()
               (bred/read-file-name "Load local USFM/zip/VPL path: "
                 (lambda (path)
                   (unless (string=? path "")
                     (let* ((base (let loop ((i (- (string-length path) 1)))
                                    (cond ((< i 0) path)
                                          ((char=? (string-ref path i) #\/) (substring path (+ i 1) (string-length path)))
                                          (else (loop (- i 1))))))
                            (id (string-downcase (let loop ((i 0))
                                                   (if (or (= i (string-length base)) (char=? (string-ref base i) #\.))
                                                       (substring base 0 i)
                                                       (loop (+ i 1)))))))
                       (bred/bible-load-local! (if (string=? id "") "local" id) path base))))))
             "Load a local USFM directory, .zip archive, or VPL file" '("File or directory path"))
    (command "bible-next-chapter" (with-view (lambda (v) (step-chapter! v 1))) "Show the next chapter")
    (command "bible-previous-chapter" (with-view (lambda (v) (step-chapter! v -1))) "Show the previous chapter")
    (command "bible-next-line" (with-view (lambda (v) (move-line! v 1))) "Move down a line, following the verse")
    (command "bible-previous-line" (with-view (lambda (v) (move-line! v -1))) "Move up a line, following the verse")
    (command "bible-yank-verse" bred/bible-yank-verse! "Copy the verse with its citation to the kill ring")
    (command "bible-toggle-footnotes" (with-view (lambda (v) (toggle! v 'footnotes))) "Show or hide footnotes")
    (command "bible-toggle-verse-numbers" (with-view (lambda (v) (toggle! v 'numbers))) "Show or hide verse numbers")
    (command "bible-toggle-words-of-jesus" (with-view (lambda (v) (toggle! v 'words-of-jesus)))
             "Highlight the words of Jesus, or stop")

    (define bible-keys (bred/make-keymap))
    (for-each (lambda (binding) (bred/keymap-set! bible-keys (car binding) (cadr binding)))
              '(("n" "bible-next-chapter") ("]" "bible-next-chapter")
                ("p" "bible-previous-chapter") ("[" "bible-previous-chapter")
                ("j" "bible-next-line") ("k" "bible-previous-line")
                ("g" "bible-goto") ("t" "bible-translation") ("v" "bible-add-translation")
                ("L" "bible-link") ("U" "bible-unlink") ("/" "bible-search") ("d" "bible-download")
                ("y" "bible-yank-verse") ("f" "bible-toggle-footnotes") ("#" "bible-toggle-verse-numbers")
                ("w" "bible-toggle-words-of-jesus")))
    (bred/define-mode! "Bible" #:keymap bible-keys)
    (bred/define-mode! "Bible-Search")))
