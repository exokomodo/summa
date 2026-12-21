; Word-wraps a chapter from (summa usfm) into display lines. Pure: no editor state.
(define-library (bible layout)
  (export bible-layout-chapter
          bible-notice-lines
          bible-line?
          bible-line-text
          bible-line-first
          bible-line-last
          bible-line-note?
          bible-line-faces)
  (import (scheme base)
          (scheme char))
  (begin
    ; first and last are the verses the line shows (0 for none). faces is a list of (start end face), columns in bytes.
    (define-record-type <bible-line>
      (make-bible-line text first last note? faces)
      bible-line?
      (text bible-line-text)
      (first bible-line-first)
      (last bible-line-last)
      (note? bible-line-note?)
      (faces bible-line-faces))

    (define (byte-length s)
      (bytevector-length (string->utf8 s)))

    (define (whole-line text face)
      (make-bible-line text 0 0 #f (if (string=? text "") '() (list (list 0 (byte-length text) face)))))

    (define (blank note?)
      (make-bible-line "" 0 0 note? '()))

    (define (bible-notice-lines text)
      (list (whole-line text 'bible-notice)))

    ; ── Atoms: words and single spaces, the units that wrapping moves ──

    (define (atom text face first last keep?) (vector text face first last keep?))
    (define (atom-text a) (vector-ref a 0))
    (define (atom-face a) (vector-ref a 1))
    (define (atom-first a) (vector-ref a 2))
    (define (atom-last a) (vector-ref a 3))
    (define (atom-keep? a) (vector-ref a 4)) ; stays on the line of the atom before it
    (define (space? a) (string=? (atom-text a) " "))

    ; Runs of spaces become one space atom.
    (define (words text face first last keep?)
      (let ((n (string-length text)))
        (let loop ((i 0) (keep? keep?) (out '()))
          (cond
            ((>= i n) (reverse out))
            ((char=? (string-ref text i) #\space)
             (let skip ((j i))
               (if (and (< j n) (char=? (string-ref text j) #\space))
                   (skip (+ j 1))
                   (loop j #f (cons (atom " " face first last #f) out)))))
            (else
             (let word ((j i))
               (if (and (< j n) (not (char=? (string-ref text j) #\space)))
                   (word (+ j 1))
                   (loop j #f (cons (atom (substring text i j) face first last keep?) out)))))))))

    ; pieces is a list of (text . face) in order.
    (define (pieces->line pieces first last note? indent)
      (let loop ((ps pieces) (col (string-length indent)) (texts (list indent)) (faces '()))
        (if (null? ps)
            (make-bible-line (apply string-append (reverse texts)) first last note? (reverse faces))
            (let* ((text (caar ps))
                   (face (cdar ps))
                   (end (+ col (byte-length text))))
              (loop (cdr ps)
                    end
                    (cons text texts)
                    (cond
                      ((not face) faces)
                      ((and (pair? faces) (eq? face (list-ref (car faces) 2)) (= col (cadr (car faces))))
                       (cons (list (car (car faces)) end face) (cdr faces)))
                      (else (cons (list col end face) faces))))))))

    (define (wrap atoms width note? indent)
      (let ((width (max 20 (- width (string-length indent))))
            (out '())
            (pieces '())
            (len 0)
            (first 0)
            (last 0)
            (open? #f))
        (define (flush!)
          (when open?
            (let trim ()
              (when (and (pair? pieces) (string=? (car (car pieces)) " "))
                (set! pieces (cdr pieces))
                (trim)))
            (set! out (cons (pieces->line (reverse pieces) first last note? indent) out))
            (set! pieces '())
            (set! len 0)
            (set! open? #f)))
        (for-each
          (lambda (a)
            (when (and open? (> len 0) (not (space? a)) (not (atom-keep? a))
                       (> (+ len (string-length (atom-text a))) width))
              (flush!))
            (unless open?
              (set! open? #t)
              (set! first (atom-first a))
              (set! last (atom-last a)))
            (unless (and (= len 0) (space? a))
              (set! pieces (cons (cons (atom-text a) (atom-face a)) pieces))
              (set! len (+ len (string-length (atom-text a))))
              (cond
                ((and (= first 0) (> (atom-first a) 0))
                 (set! first (atom-first a))
                 (set! last (atom-last a)))
                ((> (atom-last a) last) (set! last (atom-last a))))))
          atoms)
        (flush!)
        (reverse out)))

    ; ── Chapters ──

    (define (style-face styles words-of-jesus?)
      (cond
        ((and words-of-jesus? (memq 'wj styles)) 'bible-wj)
        ((memq 'nd styles) 'bible-nd)
        ((memq 'add styles) 'bible-add)
        ((memq 'qt styles) 'bible-qt)
        ((memq 'sc styles) 'bible-sc)
        ((memq 'bold styles) 'bible-bold)
        ((memq 'italic styles) 'bible-italic)
        (else #f)))

    (define (heading-face kind)
      (case kind
        ((section) 'bible-heading)
        ((ref) 'bible-reference)
        (else 'bible-description)))

    (define (span-text s) (list-ref s 0))
    (define (span-first s) (list-ref s 1))
    (define (span-last s) (list-ref s 2))
    (define (span-label s) (list-ref s 3))
    (define (span-styles s) (list-ref s 4))
    (define (span-note s) (list-ref s 5))

    ; The atoms of one block. Returns (atoms . last-verse-numbered).
    (define (block-atoms kind spans footnotes? numbers? words-of-jesus? numbered)
      (let ((heading? (memq kind '(section ref desc))))
        (let loop ((spans spans) (prev #f) (numbered numbered) (out '()))
          (if (null? spans)
              (cons (reverse out) numbered)
              (let* ((s (car spans))
                     (first (span-first s))
                     (last (span-last s)))
                (cond
                  ((> (span-note s) 0)
                   (loop (cdr spans) s numbered
                         (if footnotes?
                             (cons (atom (string-append "[" (number->string (span-note s)) "]")
                                         'bible-footnote-ref first last #t)
                                   out)
                             out)))
                  ((string=? (span-text s) "")
                   (loop (cdr spans) s numbered out))
                  (else
                   (let* ((number? (and (not heading?) numbers? (> first 0) (not (= first numbered))))
                          (label (if (string=? (span-label s) "") (number->string first) (span-label s)))
                          (out (if number?
                                   (append (list (atom label 'bible-verse first last #f))
                                           (if (or (null? out) (space? (car out)))
                                               out
                                               (cons (atom " " #f first last #f) out)))
                                   out))
                          (out (if number? (cons (atom " " #f first last #t) out) out))
                          (glued? (or number?
                                      (and prev (> (span-note prev) 0)
                                           (not (char=? (string-ref (span-text s) 0) #\space)))))
                          (face (if heading? (heading-face kind) (style-face (span-styles s) words-of-jesus?))))
                     (loop (cdr spans) s (if number? first numbered)
                           (append (reverse (words (span-text s) face first last glued?)) out))))))))))

    (define (indent-for kind level)
      (case kind
        ((poetry) (make-string (* 2 (max 1 level)) #\space))
        ((list) (make-string (+ 2 level) #\space))
        (else "")))

    (define (note-lines notes width)
      (let loop ((notes notes) (i 1) (out '()))
        (if (null? notes)
            (reverse out)
            (let* ((n (car notes))
                   (crossref? (list-ref n 0))
                   (verse (list-ref n 1))
                   (ref (list-ref n 2))
                   (text (list-ref n 3))
                   (prefix (string-append "[" (number->string i) "]"
                                          (if crossref? " (x)" "")
                                          (if (string=? ref "") "" (string-append " " ref))))
                   (atoms (cons (atom prefix 'bible-footnote-ref verse verse #f)
                                (if (string=? text "")
                                    '()
                                    (cons (atom " " 'bible-footnote verse verse #f)
                                          (words text 'bible-footnote verse verse #f))))))
              (loop (cdr notes) (+ i 1) (append (reverse (wrap atoms width #t "")) out))))))

    ; chapter is what usfm-chapter returns. Returns the display lines, title first.
    (define (bible-layout-chapter chapter title width footnotes? numbers? words-of-jesus?)
      (let ((out (list (blank #f) (whole-line title 'bible-heading)))
            (numbered 0))
        (define (emit! lines) (set! out (append (reverse lines) out)))
        (for-each
          (lambda (block)
            (let ((kind (list-ref block 0))
                  (level (list-ref block 1))
                  (spans (list-ref block 2)))
              (cond
                ((eq? kind 'blank) (emit! (list (blank #f))))
                (else
                 (if (and (eq? kind 'section) (> (length out) 2))
                     (emit! (list (blank #f))))
                 (let ((built (block-atoms kind spans footnotes? numbers? words-of-jesus? numbered)))
                   (set! numbered (cdr built))
                   (if (pair? (car built))
                       (emit! (wrap (car built) width #f (indent-for kind level)))))
                 (if (eq? kind 'para)
                     (emit! (list (blank #f))))))))
          (car chapter))
        (when (and footnotes? (pair? (cadr chapter)))
          (emit! (list (blank #t) (make-bible-line "Notes" 0 0 #t (list (list 0 5 'bible-heading)))))
          (emit! (note-lines (cadr chapter) width)))
        (reverse out)))))
