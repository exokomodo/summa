; Bred Scheme helper routines

(import (only (bred helpers) bred/message))

(define (bred/word-count!)
  (let* ((txt (bred/buffer-text))
         (len (string-length txt)))
    (define (loop i words lines in-word)
      (if (>= i len)
          (bred/message!
            (string-append "Words: " (number->string words)
                           " Lines: " (number->string lines)
                           " Chars: " (number->string len)))
          (let* ((c (char->integer (string-ref txt i)))
                 (ws (or (= c 32) (= c 9) (= c 10) (= c 13)))
                 (nl (= c 10)))
            (loop (+ i 1)
                  (if (and (not ws) (not in-word)) (+ words 1) words)
                  (if nl (+ lines 1) lines)
                  (not ws)))))
    (loop 0 0 1 #f)))

(define (bred/duplicate-line!)
  (let ((line (bred/current-line)))
    (bred/insert! (string-append "\n" line))
    (bred/message! "Duplicated line")))

(define (bred/describe-point!)
  (bred/message!
    (string-append (bred/buffer-name)
                   " [" (bred/buffer-mode) "]"
                   " L" (number->string (bred/point-line))
                   "/" (number->string (bred/line-count))
                   " C" (number->string (bred/point-col)))))
