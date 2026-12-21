(define-library (bred extras)
  (export bred/sort-lines!
          bred/delete-duplicate-lines!
          bred/count-words!
          bred/regex-occur!
          bred/prompt-regex-occur!
          bred/sort-lines-text
          bred/delete-duplicate-lines-text
          bred/count-words-text
          bred/regex-occur-matches)
  (import (scheme base)
          (scheme case-lambda)
          (scheme char)
          (scheme read)
          (scheme sort)
          (scheme comparator)
          (scheme set)
          (scheme regex)
          (bred core)
          (bred occur))
  (begin
    (define (ends-with-newline? txt)
      (let ((n (string-length txt)))
        (and (> n 0) (char=? (string-ref txt (- n 1)) #\newline))))

    (define (split-lines txt)
      (let ((n (string-length txt)))
        (if (= n 0)
            '()
            (let loop ((i 0) (start 0) (acc '()))
              (cond
                ((>= i n)
                 (if (= start n)
                     (reverse acc)
                     (reverse (cons (substring txt start n) acc))))
                ((char=? (string-ref txt i) #\newline)
                 (loop (+ i 1) (+ i 1) (cons (substring txt start i) acc)))
                (else
                 (loop (+ i 1) start acc)))))))

    (define (join-lines lines trailing-nl?)
      (if (null? lines)
          ""
          (let loop ((xs lines) (acc '()))
            (cond
              ((null? xs)
               (apply string-append (reverse acc)))
              ((null? (cdr xs))
               (let ((tail (if trailing-nl? (list "\n" (car xs)) (list (car xs)))))
                 (apply string-append (reverse (append tail acc)))))
              (else
               (loop (cdr xs) (cons "\n" (cons (car xs) acc))))))))

    (define (bred/sort-lines-text txt)
      (let* ((trailing? (ends-with-newline? txt))
             (lines (split-lines txt))
             (sorted (list-sort string<? lines)))
        (join-lines sorted trailing?)))

    (define (bred/sort-lines!)
      (if (bred/region-active?)
          (let* ((txt (or (bred/region-text) ""))
                 (lines (split-lines txt))
                 (out (bred/sort-lines-text txt)))
            (bred/replace-region! out)
            (bred/message! (string-append "Sorted " (number->string (length lines)) " line(s)")))
          (let* ((txt (bred/buffer-text))
                 (lines (split-lines txt))
                 (out (bred/sort-lines-text txt)))
            (bred/set-buffer-text! out)
            (bred/message! (string-append "Sorted " (number->string (length lines)) " line(s)")))))

    (define string-line-comparator
      (make-comparator string? string=? string<? string-hash))

    (define (bred/delete-duplicate-lines-text txt)
      (let* ((trailing? (ends-with-newline? txt))
             (lines (split-lines txt)))
        (let loop ((xs lines) (seen (set string-line-comparator)) (acc '()) (dups 0))
          (if (null? xs)
              (values (join-lines (reverse acc) trailing?) dups)
              (let ((line (car xs)))
                (if (set-contains? seen line)
                    (loop (cdr xs) seen acc (+ dups 1))
                    (loop (cdr xs) (set-adjoin! seen line) (cons line acc) dups)))))))

    (define (bred/delete-duplicate-lines!)
      (if (bred/region-active?)
          (let ((txt (or (bred/region-text) "")))
            (let-values (((out dups) (bred/delete-duplicate-lines-text txt)))
              (bred/replace-region! out)
              (bred/message! (string-append "Deleted " (number->string dups) " duplicate line(s)"))))
          (let ((txt (bred/buffer-text)))
            (let-values (((out dups) (bred/delete-duplicate-lines-text txt)))
              (bred/set-buffer-text! out)
              (bred/message! (string-append "Deleted " (number->string dups) " duplicate line(s)"))))))

    (define word-rx (rx (+ (~ whitespace))))

    (define (bred/count-words-text txt)
      (let* ((words (length (regexp-extract word-rx txt)))
             (chars (string-length txt))
             (lines (if (= chars 0)
                        0
                        (let ((ls (split-lines txt)))
                          (if (ends-with-newline? txt)
                              (+ (length ls) 1)
                              (length ls))))))
        (values words lines chars)))

    (define (bred/count-words!)
      (let* ((reg? (bred/region-active?))
             (txt (if reg? (or (bred/region-text) "") (bred/buffer-text))))
        (let-values (((words lines chars) (bred/count-words-text txt)))
          (bred/message!
            (string-append (if reg? "Region - " "")
                           "Words: " (number->string words)
                           " Lines: " (number->string lines)
                           " Chars: " (number->string chars))))))

    ;; Minimal regex string -> SRFI-115 SRE compiler for interactive regex-occur.
    (define (parse-char-class s i n)
      (let* ((neg? (and (< i n) (char=? (string-ref s i) #\^)))
             (start (if neg? (+ i 1) i)))
        (let loop ((j start) (parts '()))
          (cond
            ((>= j n) (values (list 'char-set (substring s start n)) n))
            ((and (> j start) (char=? (string-ref s j) #\]))
             (let* ((elems (reverse parts))
                    (base (cond
                            ((null? elems) '(~ any))
                            ((null? (cdr elems)) (car elems))
                            (else (cons 'or elems)))))
               (values (if neg? (list '~ base) base) (+ j 1))))
            ((and (< (+ j 2) n)
                  (char=? (string-ref s (+ j 1)) #\-)
                  (not (char=? (string-ref s (+ j 2)) #\])))
             (let ((a (string-ref s j))
                   (b (string-ref s (+ j 2))))
               (loop (+ j 3) (cons (list '/ a b) parts))))
            (else
             (loop (+ j 1) (cons (string-ref s j) parts)))))))

    (define (parse-atom s i n)
      (if (>= i n)
          (values #f i)
          (let ((ch (string-ref s i)))
            (cond
              ((char=? ch #\^) (values 'bol (+ i 1)))
              ((char=? ch #\$) (values 'eol (+ i 1)))
              ((char=? ch #\.) (values 'nonl (+ i 1)))
              ((char=? ch #\\)
               (if (< (+ i 1) n)
                   (let ((nx (string-ref s (+ i 1))))
                     (case nx
                       ((#\d) (values 'numeric (+ i 2)))
                       ((#\w) (values '(or alphanumeric "_") (+ i 2)))
                       ((#\s) (values 'whitespace (+ i 2)))
                       (else (values (string nx) (+ i 2)))))
                   (values "\\" (+ i 1))))
              ((char=? ch #\[)
               (parse-char-class s (+ i 1) n))
              ((char=? ch #\()
               (let-values (((inner next-i) (parse-alt s (+ i 1) n #t)))
                 (values inner next-i)))
              (else
               (values (string ch) (+ i 1)))))))

    (define (parse-piece s i n)
      (let-values (((atom j) (parse-atom s i n)))
        (if (not atom)
            (values #f i)
            (if (< j n)
                (let ((q (string-ref s j)))
                  (cond
                    ((char=? q #\*) (values (list '* atom) (+ j 1)))
                    ((char=? q #\+) (values (list '+ atom) (+ j 1)))
                    ((char=? q #\?) (values (list '? atom) (+ j 1)))
                    (else (values atom j))))
                (values atom j)))))

    (define (seq-sre items)
      (cond
        ((null? items) '(seq))
        ((null? (cdr items)) (car items))
        (else (cons 'seq items))))

    (define (parse-seq s i n in-paren?)
      (let loop ((k i) (acc '()))
        (if (>= k n)
            (values (seq-sre (reverse acc)) k)
            (let ((ch (string-ref s k)))
              (cond
                ((char=? ch #\|)
                 (values (seq-sre (reverse acc)) k))
                ((and in-paren? (char=? ch #\)))
                 (values (seq-sre (reverse acc)) k))
                (else
                 (let-values (((piece next-k) (parse-piece s k n)))
                   (loop next-k (cons piece acc)))))))))

    (define (parse-alt s i n in-paren?)
      (let loop ((k i) (alts '()))
        (let-values (((branch next-k) (parse-seq s k n in-paren?)))
          (let ((alts1 (cons branch alts)))
            (cond
              ((and (< next-k n) (char=? (string-ref s next-k) #\|))
               (loop (+ next-k 1) alts1))
              ((and in-paren? (< next-k n) (char=? (string-ref s next-k) #\)))
               (values (if (null? (cdr alts1)) (car alts1) (cons 'or (reverse alts1))) (+ next-k 1)))
              (else
               (values (if (null? (cdr alts1)) (car alts1) (cons 'or (reverse alts1))) next-k)))))))

    (define (pattern->sre pat)
      (cond
        ((not (string? pat)) pat)
        ((and (> (string-length pat) 0) (char=? (string-ref pat 0) #\())
         (guard (exn (#t (let-values (((sre _) (parse-alt pat 0 (string-length pat) #f))) sre)))
           (let ((datum (read (open-input-string pat))))
             (if (pair? datum)
                 datum
                 (let-values (((sre _) (parse-alt pat 0 (string-length pat) #f))) sre)))))
        (else
         (let-values (((sre _) (parse-alt pat 0 (string-length pat) #f)))
           sre))))

    (define (bred/regex-occur-matches pat txt)
      (let* ((sre (pattern->sre pat))
             (rx (regexp sre))
             (lines (split-lines txt)))
        (let loop ((xs lines) (ln 1) (acc '()))
          (if (null? xs)
              (reverse acc)
              (let ((line (car xs)))
                (if (regexp-search rx line)
                    (loop (cdr xs) (+ ln 1) (cons (cons ln line) acc))
                    (loop (cdr xs) (+ ln 1) acc)))))))

    (define (format-occur-body buf-name matches)
      (if (null? matches)
          ""
          (let loop ((xs matches) (acc '()))
            (if (null? xs)
                (apply string-append (reverse acc))
                (let* ((entry (car xs))
                       (ln (number->string (car entry)))
                       (txt (cdr entry)))
                  (loop (cdr xs)
                        (cons "\n" (cons txt (cons ": " (cons ln (cons ":" (cons buf-name acc))))))))))))

    (define last-pattern "")

    (define (bred/prompt-regex-occur!)
      (bred/read-string "Regex occur: "
        (lambda (pat)
          (if (string=? pat "")
              (bred/bell! "Regex occur pattern is empty")
              (bred/regex-occur! pat)))
        #:initial last-pattern))

    (define bred/regex-occur!
      (case-lambda
        (() (bred/prompt-regex-occur!))
        ((pat)
         (when (string? pat) (set! last-pattern pat))
         (let* ((buf-name (bred/buffer-name))
                (txt (bred/buffer-text))
                (matches (bred/regex-occur-matches pat txt))
                (n (length matches))
                (pat-str (if (string? pat) pat "(sre)"))
                (header (string-append "; *occur* - regex /" pat-str "/ in " buf-name
                                       " (" (number->string n) " match(es))  (RET jump, n/p step, q quit)"))
                (body (format-occur-body buf-name matches)))
           (bred/show-occur! header body buf-name)
           (bred/message! (string-append "Regex occur: " (number->string n) " match(es)"))))))))
