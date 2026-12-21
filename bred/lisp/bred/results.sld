(define-library (bred results)
  (export bred/parse-location
          bred/results-show!
          bred/results-reset!
          bred/results-add!
          bred/results-count
          bred/results-first-line
          bred/results-forget!
          bred/results-visit-at-point!
          bred/next-error!
          bred/previous-error!
          bred/install-results!)
  (import (scheme base)
          (scheme char)
          (bred core))
  (begin
    ; A results buffer lists locations, one per line, that RET, next-error, and previous-error visit.
    ; Grep, compile, and occur all keep their lists here. An entry is a list
    ; (buffer-line target line col message): target is an absolute file path or (buffer name),
    ; col counts from 1 with 0 for none, and message is a string or #f.

    (define-record-type <results>
      (make-results rev count index start)
      results?
      (rev results-rev set-results-rev!)       ; entries, newest first
      (count results-count* set-results-count!)
      (index results-index set-results-index!) ; entry last visited, or -1
      (start results-start)) ; first line after the header

    (define table '())     ; alist of buffer name -> <results>
    (define last-name #f) ; the list next-error steps through

    (define (results-for name)
      (let ((entry (assoc name table)))
        (and entry (cdr entry))))

    ; Starts an empty list for buffer `name`, whose header ends before line `start` (default 1).
    (define (bred/results-reset! name . start)
      (let ((r (make-results '() 0 -1 (if (pair? start) (car start) 1))))
        (bred/results-forget! name)
        (set! table (cons (cons name r) table))
        (set! last-name name)
        r))

    (define (bred/results-forget! name)
      (let loop ((xs table) (acc '()))
        (cond
          ((null? xs) (set! table (reverse acc)))
          ((equal? (caar xs) name) (loop (cdr xs) acc))
          (else (loop (cdr xs) (cons (car xs) acc)))))
      (if (equal? last-name name)
          (set! last-name #f)))

    (define (bred/results-add! name entry)
      (let ((r (results-for name)))
        (when r
          (set-results-rev! r (cons entry (results-rev r)))
          (set-results-count! r (+ 1 (results-count* r))))))

    (define (bred/results-count name)
      (let ((r (results-for name)))
        (if r (results-count* r) 0)))

    ; The line of the first entry, or the first line after the header when there are none.
    (define (bred/results-first-line name)
      (let ((r (results-for name)))
        (cond
          ((not r) 1)
          ((null? (results-rev r)) (results-start r))
          (else (car (list-ref (results-rev r) (- (results-count* r) 1)))))))

    (define (any-char? pred s start end)
      (let loop ((i start))
        (and (< i end)
             (or (pred (string-ref s i)) (loop (+ i 1))))))

    (define (digits-end s i n)
      (if (and (< i n) (char-numeric? (string-ref s i)))
          (digits-end s (+ i 1) n)
          i))

    (define (find-char s ch i n)
      (cond
        ((>= i n) #f)
        ((char=? (string-ref s i) ch) i)
        (else (find-char s ch (+ i 1) n))))

    ; "file:line:" or "file:line:col:" at the start of text, as compilers and grep print it.
    ; Returns (file line col rest), col 0 when absent, or #f. A file name is at least one
    ; character that is not a digit, with no whitespace; "scheme://" is not a location.
    (define (bred/parse-location text)
      (let* ((n (string-length text))
             (p (let skip ((i 0))
                  (if (and (< i n) (memv (string-ref text i) '(#\space #\tab))) (skip (+ i 1)) i)))
             (c1 (and (< p n) (not (char=? (string-ref text p) #\;)) (find-char text #\: p n))))
        (and c1
             (> c1 p)
             (not (and (< (+ c1 2) n)
                       (char=? (string-ref text (+ c1 1)) #\/)
                       (char=? (string-ref text (+ c1 2)) #\/)))
             (not (any-char? char-whitespace? text p c1))
             (any-char? (lambda (c) (not (char-numeric? c))) text p c1)
             (let ((le (digits-end text (+ c1 1) n)))
               (and (> le (+ c1 1))
                    (< le n)
                    (char=? (string-ref text le) #\:)
                    (let ((line (string->number (substring text (+ c1 1) le))))
                      (and (> line 0)
                           (let* ((ce (digits-end text (+ le 1) n))
                                  (col (and (> ce (+ le 1))
                                            (< ce n)
                                            (char=? (string-ref text ce) #\:)
                                            (string->number (substring text (+ le 1) ce)))))
                             (if col
                                 (list (substring text p c1) line col (substring text (+ ce 1) n))
                                 (list (substring text p c1) line 0 (substring text (+ le 1) n)))))))))))

    (define (lines->string lines)
      (apply string-append (map (lambda (l) (string-append l "\n")) lines)))

    ; Fills the active buffer from (header-lines items), each item (text target line col message).
    (define (fill! name data)
      (let* ((header (car data))
             (items (cadr data))
             (r (bred/results-reset! name (+ 1 (length header)))))
        (bred/set-buffer-text!
          (string-append (lines->string header)
                         (if (null? items) "(No matches found)\n" (lines->string (map car items)))))
        (let loop ((xs items) (line (+ 1 (length header))))
          (when (pair? xs)
            (bred/results-add! name (cons line (cdar xs)))
            (loop (cdr xs) (+ line 1))))))

    ; Shows the results that `compute` returns in a special buffer of `mode`, with point on the first.
    ; `compute` is a procedure of no arguments that returns (header-lines items); revert-buffer (g)
    ; calls it again.
    (define (bred/results-show! name mode compute)
      (bred/create-special-buffer! name mode #:revert (lambda () (fill! name (compute))))
      (set! last-name name)
      (bred/switch-buffer! name)
      (bred/goto-line! (bred/results-first-line name))
      #t)

    (define (visit! e)
      (let ((target (list-ref e 1))
            (line (list-ref e 2))
            (col (list-ref e 3))
            (message (list-ref e 4)))
        (if (string? target)
            (bred/find-file! target)
            (bred/switch-buffer! (cadr target)))
        (bred/set-point! line (if (> col 0) (- col 1) 0))
        (bred/message! (or message
                           (string-append "Jumped to " (bred/buffer-name) ":" (number->string line))))))

    ; RET in a results buffer: visit the entry on the line of point.
    (define (bred/results-visit-at-point!)
      (let* ((name (bred/buffer-name))
             (r (results-for name))
             (line (bred/point-line)))
        (let loop ((es (if r (results-rev r) '())) (i (if r (- (results-count* r) 1) 0)))
          (cond
            ((null? es) (bred/bell! "No location on this line"))
            ((= (caar es) line)
             (set-results-index! r i)
             (set! last-name name)
             (visit! (car es)))
            (else (loop (cdr es) (- i 1)))))))

    (define (step! delta)
      (let ((r (and last-name (results-for last-name))))
        (if (not r)
            (bred/bell! "No grep, compile, or occur results to step through")
            (let ((i (+ (results-index r) delta)))
              (if (or (< i 0) (>= i (results-count* r)))
                  (bred/bell! (if (> delta 0) "No more errors" "No previous error"))
                  (begin
                    (set-results-index! r i)
                    (visit! (list-ref (results-rev r) (- (results-count* r) 1 i)))))))))

    (define (bred/next-error!) (step! 1))
    (define (bred/previous-error!) (step! -1))

    ; Called by project.scm on every init load, since a library body runs only once. Modes that list
    ; locations, such as Grep, Occur, and Compilation, take Results as their parent.
    (define (bred/install-results!)
      (let ((keys (bred/make-keymap)))
        (bred/keymap-set! keys "RET" "results-visit")
        (bred/keymap-set! keys "n" "next-line")
        (bred/keymap-set! keys "p" "previous-line")
        (bred/keymap-set! keys "g" "revert-buffer")
        ; Leaving the mode, as killing the buffer does, drops the buffer's locations.
        (bred/define-mode! "Results" #:keymap keys
                           #:on-exit (lambda () (bred/results-forget! (bred/buffer-name)))))
      (bred/define-highlighter! "Results"
        '(("^;.*" comment)
          ("^\\(No matches found\\)" comment)
          ("^([^: \t]+):([0-9]+):(?:([0-9]+):)?" (string number number))
          ("\\b(?:fatal )?error\\b" keyword)
          ("\\bwarning\\b" constant)))
      (bred/define-command! "results-visit" bred/results-visit-at-point! "Visit the location on the current line"
                            "Search")
      (bred/define-command! "next-error" bred/next-error! "Visit the next grep, compile, or occur location" "Search")
      (bred/define-command! "previous-error" bred/previous-error!
                            "Visit the previous grep, compile, or occur location" "Search")
      (bred/bind-key! "C-x `" "next-error"))))
