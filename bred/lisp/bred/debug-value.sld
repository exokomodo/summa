; The variables a debugger shows: how the text a debugger prints is classified and formatted, and how it becomes a
; Scheme value.
(define-library (bred debug-value)
  (export make-var
          named-var
          scheme->var
          var?
          var-name set-var-name!
          var-expr set-var-expr!
          var-type
          var-raw
          var-kind set-var-kind!
          var-scalar
          var-ref
          var-expandable? set-var-expandable!
          var-children set-var-children!
          var-expanded? set-var-expanded!
          var-changed? set-var-changed!
          var-format set-var-format!
          var-display set-var-display!
          var-path set-var-path!
          var-total set-var-total!
          var-offset set-var-offset!
          var-page-size set-var-page-size!
          var-more? set-var-more!
          var-pair set-var-pair!
          var-scheme? var-datum
          var-integer?
          format-var!
          next-format
          scheme-var-children
          var->value
          normalize-type
          void-pointer?
          ->address
          text->integer
          datum->text
          contains?)
  (import (scheme base)
          (scheme char)
          (scheme write)
          (bred text))
  (begin
    ; kind is int, uint, float, bool, string, pointer, struct, or array, or #f when the text says nothing. scalar is
    ; the number, boolean or address. children is #f until they are loaded, and then the page that starts at offset;
    ; total is 0 when unknown. pair is the id of the array pairing in effect. datum is the value of a Scheme watch.
    (define-record-type <var>
      (new-var name expr type raw kind scalar ref expandable children expanded changed format display path total offset
               page-size more pair scheme datum)
      var?
      (name var-name set-var-name!)
      (expr var-expr set-var-expr!)
      (type var-type)
      (raw var-raw)
      (kind var-kind set-var-kind!)
      (scalar var-scalar set-var-scalar!)
      (ref var-ref)
      (expandable var-expandable? set-var-expandable!)
      (children var-children set-var-children!)
      (expanded var-expanded? set-var-expanded!)
      (changed var-changed? set-var-changed!)
      (format var-format set-var-format!)
      (display var-display set-var-display!)
      (path var-path set-var-path!)
      (total var-total set-var-total!)
      (offset var-offset set-var-offset!)
      (page-size var-page-size set-var-page-size!)
      (more var-more? set-var-more!)
      (pair var-pair set-var-pair!)
      (scheme var-scheme?)
      (datum var-datum))

    (define int64-max #x7fffffffffffffff)
    (define two^64 #x10000000000000000)

    ; ref is 0 and child-count 0 for a debugger that says nothing about children. kind is #f, or known to the adapter.
    (define (make-var name expr type raw ref child-count kind)
      (let ((v (new-var name expr type raw #f #f ref (or (> ref 0) (> child-count 0)) #f #f #f 'auto "" "" child-count
                        0 #f #f #f #f #f)))
        (classify! v kind)
        (format-var! v)
        v))

    (define (named-var name text) (make-var name name "" text 0 0 'none))

    ; ── Reading what the debugger printed ──

    (define (contains? text part) (and (string-search part text) #t))

    (define (string-search part text)
      (let ((n (string-length part)) (end (string-length text)))
        (let loop ((i 0))
          (cond ((> (+ i n) end) #f)
                ((string=? part (substring text i (+ i n))) i)
                (else (loop (+ i 1)))))))

    ; Up to the first blank, since gdb prints a char as 97 'a'.
    (define (first-word text)
      (let* ((s (string-trim text)) (n (string-length s)))
        (let loop ((i 0))
          (if (and (< i n) (not (char-whitespace? (string-ref s i)))) (loop (+ i 1)) (substring s 0 i)))))

    (define (all-digits? text start radix)
      (and (< start (string-length text))
           (let loop ((i start))
             (or (= i (string-length text))
                 (and (string->number (string (string-ref text i)) radix) (loop (+ i 1)))))))

    ; Decimal or 0x hexadecimal, or #f.
    (define (text->integer text)
      (let* ((word (first-word text))
             (negative? (string-prefix? "-" word))
             (s (if negative? (substring word 1 (string-length word)) word))
             (hex? (or (string-prefix? "0x" s) (string-prefix? "0X" s)))
             (n (cond ((and hex? (all-digits? s 2 16)) (string->number (substring s 2 (string-length s)) 16))
                      ((all-digits? s 0 10) (string->number s 10))
                      (else #f))))
        (and n (if negative? (- n) n))))

    ; An address as an adapter gives it: an integer or a string. 0 for anything else.
    (define (->address x)
      (cond ((string? x) (max 0 (or (text->integer x) 0)))
            ((exact-integer? x) (if (< x 0) (+ x two^64) x))
            (else 0)))

    (define (text->float text)
      (let* ((word (first-word text)) (n (string->number word)))
        (cond ((and n (real? n)) (inexact n))
              ((member word '("inf" "+inf")) +inf.0)
              ((string=? word "-inf") -inf.0)
              ((string-prefix? "nan" word) +nan.0)
              (else #f))))

    (define (hex-char? c) (and (char<? c #\x80) (string->number (string c) 16) #t))

    (define (pointer-address raw)
      (let ((at (or (string-search "0x" raw) (string-search "0X" raw))))
        (if at
            (let loop ((end (+ at 2)))
              (if (and (< end (string-length raw)) (hex-char? (string-ref raw end)))
                  (loop (+ end 1))
                  (or (string->number (substring raw (+ at 2) end) 16) 0)))
            0)))

    ; The 8 in "int [8]", or 0.
    (define (array-length type)
      (let ((open (string-search "[" type)) (close (string-search "]" type)))
        (or (and open close (< open close)
                 (let ((inside (string-trim (substring type (+ open 1) close))))
                   (and (all-digits? inside 0 10) (string->number inside))))
            0)))

    (define (classify! v known)
      (let ((raw (var-raw v)) (type (var-type v)))
        (define (is! kind scalar)
          (set-var-kind! v kind)
          (set-var-scalar! v scalar))
        (cond
          ((eq? known 'none) #f)
          ((or (eq? known 'pointer) (and (not known) (contains? type "*")))
           (is! 'pointer (pointer-address raw))
           (set-var-expandable! v #t))
          ((memq known '(string struct array procedure)) (is! known #f))
          ((and (not known) (string-prefix? "\"" raw)) (is! 'string #f))
          ((member raw '("true" "false" "#t" "#f")) (is! 'bool (and (member raw '("true" "#t")) #t)))
          ((and (not known)
                (or (string-prefix? "{" raw) (string-prefix? "struct " type) (string-prefix? "union " type)))
           (is! 'struct #f)
           (set-var-expandable! v #t))
          ((and (not known) (contains? type "["))
           (is! 'array #f)
           (set-var-expandable! v #t)
           (when (= (var-total v) 0) (set-var-total! v (array-length type))))
          ((text->integer raw)
           => (lambda (n)
                (if (or (> n int64-max) (contains? type "unsigned") (string-prefix? "uint" type) (eq? known 'uint))
                    (is! 'uint (if (< n 0) (+ n two^64) n))
                    (is! 'int n))))
          ((text->float raw) => (lambda (x) (is! 'float x))))))

    ; ── Showing ──

    (define (next-format format)
      (case format
        ((auto) 'hex)
        ((hex) 'dec)
        ((dec) 'bin)
        ((bin) 'str)
        (else 'auto)))

    (define (var-integer? v) (memq (var-kind v) '(int uint)))

    (define (format-var! v)
      (let* ((scalar (var-scalar v))
             (bits (case (var-kind v)
                     ((int uint pointer) (if (< scalar 0) (+ scalar two^64) scalar))
                     ((bool) (if scalar 1 0))
                     (else #f))))
        (set-var-display! v
          (cond ((not bits) (var-raw v))
                ((eq? (var-format v) 'hex) (string-append "0x" (number->string bits 16)))
                ((eq? (var-format v) 'bin) (string-append "0b" (number->string bits 2)))
                ((eq? (var-format v) 'dec) (number->string (if (eq? (var-kind v) 'int) scalar bits)))
                (else (var-raw v))))))

    ; ── Types ──

    (define (normalize-type type)
      (let strip ((s (string-trim type)))
        (let ((word (let find ((words '("const " "volatile " "struct " "union " "class ")))
                      (cond ((null? words) #f)
                            ((string-prefix? (car words) s) (car words))
                            (else (find (cdr words)))))))
          (if word
              (strip (string-trim (substring s (string-length word) (string-length s))))
              (let loop ((end (string-length s)))
                (if (and (> end 0)
                         (let ((c (string-ref s (- end 1)))) (or (char-whitespace? c) (memv c '(#\* #\&)))))
                    (loop (- end 1))
                    (substring s 0 end)))))))

    (define (void-pointer? type) (and (contains? type "*") (string=? (normalize-type type) "void")))

    ; ── As Scheme values ──

    (define (unquoted raw)
      (let ((open (string-search "\"" raw)))
        (if (not open)
            raw
            (let ((in (open-input-string (substring raw (+ open 1) (string-length raw))))
                  (out (open-output-string)))
              (let loop ((c (read-char in)))
                (cond ((or (eof-object? c) (char=? c #\")) (get-output-string out))
                      ((and (char=? c #\\) (not (eof-object? (peek-char in))))
                       (let ((e (read-char in)))
                         (write-char (case e ((#\n) #\newline) ((#\r) #\return) ((#\t) #\tab) (else e)) out)
                         (loop (read-char in))))
                      (else (write-char c out) (loop (read-char in)))))))))

    ; The fields of "{x = 1, pos = {y = 2}}", as (name . text) pairs.
    (define (inline-fields raw)
      (define end (string-length raw))
      (define (skip i chars) (if (and (< i end) (memv (string-ref raw i) chars)) (skip (+ i 1) chars) i))
      (define (name-end i)
        (if (and (< i end) (let ((c (string-ref raw i))) (or (char-alphabetic? c) (char-numeric? c) (char=? c #\_))))
            (name-end (+ i 1))
            i))
      (define (value-end i depth)
        (if (= i end)
            i
            (case (string-ref raw i)
              ((#\{) (value-end (+ i 1) (+ depth 1)))
              ((#\}) (if (= depth 0) i (value-end (+ i 1) (- depth 1))))
              ((#\,) (if (= depth 0) i (value-end (+ i 1) depth)))
              (else (value-end (+ i 1) depth)))))
      (if (not (string-prefix? "{" raw))
          '()
          (let loop ((i 1) (acc '()))
            (let* ((start (skip i '(#\space #\tab #\,)))
                   (stop (name-end start))
                   (eq (skip stop '(#\space #\tab))))
              (if (or (= start stop) (= eq end) (not (char=? (string-ref raw eq) #\=)))
                  (reverse acc)
                  (let* ((from (skip (+ eq 1) '(#\space #\tab))) (to (value-end from 0)))
                    (loop to (cons (cons (substring raw start stop) (string-trim (substring raw from to))) acc))))))))

    (define (take xs n) (if (or (= n 0) (null? xs)) '() (cons (car xs) (take (cdr xs) (- n 1)))))

    ; depth bounds how far structs are followed.
    (define (var->value v depth)
      (let ((children (or (var-children v) '())))
        (case (var-kind v)
          ((bool int uint float) (var-scalar v))
          ((string) (unquoted (var-display v)))
          ((pointer)
           (list (cons 'kind 'pointer)
                 (cons 'addr (var-scalar v))
                 (cons 'type (var-type v))
                 (cons 'null? (= (var-scalar v) 0))))
          ((struct)
           (cond ((<= depth 0) (var-raw v))
                 ((pair? children)
                  (map (lambda (c) (cons (string->symbol (var-name c)) (var->value c (- depth 1)))) children))
                 (else
                  (map (lambda (field)
                         (cons (string->symbol (car field))
                               (var->value (make-var (car field) "" "" (cdr field) 0 0 #f) (- depth 1))))
                       (inline-fields (var-raw v))))))
          ((array)
           (if (pair? children)
               (list->vector (map (lambda (c) (var->value c (- depth 1))) (take children 64)))
               (var-raw v)))
          (else (if (string=? (var-display v) "") (var-raw v) (var-display v))))))

    ; ── Scheme values as variables ──

    (define (datum->text x)
      (let ((out (open-output-string)))
        (write x out)
        (get-output-string out)))

    (define (alist? x)
      (and (pair? x) (list? x)
           (let every ((x x))
             (or (null? x)
                 (and (pair? (car x)) (or (symbol? (caar x)) (string? (caar x))) (every (cdr x)))))))

    (define (scheme->var name x)
      (define (sized label n) (string-append label "[" (number->string n) "]"))
      (define (make type kind scalar count)
        (new-var name name type (datum->text x) kind scalar 0 (> count 0) #f #f #f 'auto "" "" count 0 #f #f #f #t x))
      (let ((v (cond ((boolean? x) (make "boolean" 'bool x 0))
                     ((and (exact-integer? x) (<= (- -1 int64-max) x int64-max)) (make "integer" 'int x 0))
                     ((and (exact-integer? x) (< 0 x two^64)) (make "uint64" 'uint x 0))
                     ((and (number? x) (real? x)) (make "flonum" 'float (inexact x) 0))
                     ((or (string? x) (char? x)) (make "string" 'string #f 0))
                     ((symbol? x) (make "symbol" #f #f 0))
                     ((alist? x) (make (sized "alist" (length x)) 'struct #f (length x)))
                     ((list? x) (make (sized "list" (length x)) 'array #f (length x)))
                     ((pair? x) (make "pair" 'struct #f 2))
                     ((vector? x) (make (sized "vector" (vector-length x)) 'array #f (vector-length x)))
                     ((bytevector? x) (make (sized "bytevector" (bytevector-length x)) 'array #f (bytevector-length x)))
                     (else (make "scheme" #f #f 0)))))
        (format-var! v)
        v))

    ; Up to count children of a Scheme value from start on.
    (define (scheme-var-children v start count)
      (let ((x (var-datum v)) (end (min (var-total v) (+ start count))))
        (define (element i item) (scheme->var (string-append "[" (number->string i) "]") item))
        (define (collect ref)
          (let loop ((i (- end 1)) (acc '()))
            (if (< i start) acc (loop (- i 1) (cons (ref i) acc)))))
        (cond ((and (pair? x) (not (list? x))) (list (scheme->var "car" (car x)) (scheme->var "cdr" (cdr x))))
              ((alist? x)
               (map (lambda (entry)
                      (scheme->var (if (symbol? (car entry)) (symbol->string (car entry)) (car entry)) (cdr entry)))
                    (take (list-tail x start) (- end start))))
              ((pair? x)
               (let loop ((i start) (items (take (list-tail x start) (- end start))))
                 (if (null? items) '() (cons (element i (car items)) (loop (+ i 1) (cdr items))))))
              ((vector? x) (collect (lambda (i) (element i (vector-ref x i)))))
              ((bytevector? x)
               (collect (lambda (i)
                          (make-var (string-append "[" (number->string i) "]") "" "uint8"
                                    (number->string (bytevector-u8-ref x i)) 0 0 'uint))))
              (else '()))))))
