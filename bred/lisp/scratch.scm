; Bred *scratch* buffer bootstrap and starter definitions

(define (fact n)
  (if (<= n 1) 1 (* n (fact (- n 1)))))

(if (and (equal? (bred/buffer-name) "*scratch*")
         (= (string-length (bred/buffer-text)) 0))
    (begin
      (bred/set-buffer-text!
        (string-append
          "; *scratch* - Bred graphical Emacs x summa/scheme\n"
          "; Press C-x C-e after an expression to evaluate live!\n\n"
          "(define (fact n)\n"
          "  (if (<= n 1) 1 (* n (fact (- n 1)))))\n\n"
          "(fact 6)\n"
          "(+ 20 22)")
        #t)
      (bred/set-point! 7 8)))
