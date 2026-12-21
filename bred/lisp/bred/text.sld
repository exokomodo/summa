(define-library (bred text)
  (export text-lines
          byte-length
          byte-substring
          string-join
          string-prefix?
          string-suffix?
          string-trim
          leading-blanks
          spaces
          fail!)
  (import (scheme base)
          (summa regex)
          (bred core))
  (begin
    ; Lines as the buffer holds them: "a\nb\n" gives #("a" "b" "").
    (define (text-lines text)
      (let ((port (open-input-string text)))
        (let loop ((acc '()))
          (let ((line (read-line port)))
            (if (eof-object? line)
                (list->vector
                  (reverse (if (or (null? acc)
                                   (let ((n (string-length text)))
                                     (char=? (string-ref text (- n 1)) #\newline)))
                               (cons "" acc)
                               acc)))
                (loop (cons line acc)))))))

    ; Buffer columns count bytes.
    (define (byte-length s)
      (bytevector-length (string->utf8 s)))

    ; Part of a string by byte offsets, which is how buffer columns count.
    (define (byte-substring s start . end)
      (let ((bytes (string->utf8 s)))
        (utf8->string bytes
                      (min start (bytevector-length bytes))
                      (min (if (pair? end) (car end) (bytevector-length bytes)) (bytevector-length bytes)))))

    (define (string-join strings sep)
      (if (null? strings)
          ""
          (apply string-append
                 (car strings)
                 (let loop ((xs (cdr strings)))
                   (if (null? xs) '() (cons sep (cons (car xs) (loop (cdr xs)))))))))

    (define (string-prefix? prefix s)
      (let ((n (string-length prefix)))
        (and (<= n (string-length s)) (string=? prefix (substring s 0 n)))))

    (define (string-suffix? suffix s)
      (let ((n (string-length suffix))
            (m (string-length s)))
        (and (<= n m) (string=? suffix (substring s (- m n) m)))))

    (define (string-trim s)
      (cadr (regex-find "^[ \t\r\n]*(.*?)[ \t\r\n]*$" s 'dotall)))

    ; The spaces and tabs a line starts with.
    (define (leading-blanks line)
      (car (regex-find "^[ \t]*" line)))

    (define (spaces n)
      (make-string (max n 0) #\space))

    ; How a command reports failure without an error: the message, the bell, and #f.
    (define (fail! message)
      (bred/bell! message))))
