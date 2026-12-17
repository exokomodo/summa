(define-library (simplogic mano)
  (export
    ;; Two-pass Mano Assembler
    mano-assemble
    mano-asm-result?
    mano-asm-ok?
    mano-asm-words
    mano-asm-memory-vector
    mano-asm-start-addr
    mano-asm-symtab
    mano-asm-listing
    mano-asm-error
    mano-asm-error-line
    mano-asm-format-symtab
    mano-asm-format-listing

    ;; Live Disassembler
    mano-disassemble-word
    mano-disassemble-line
    mano-disassemble-range

    ;; Mano Machine Runtime / Front-Panel Helpers
    mano-find-ram
    mano-read-reg
    mano-read-flag
    mano-set-inpr!
    mano-set-pc!
    mano-reset!
    mano-load-program!
    mano-run-until-halt!
    mano-default-probe-specs
    mano-register-default-probes!
    mano-demo-program-source)

  (import (scheme base)
          (scheme write)
          (simplogic kernel))

  (begin
    ;; ── String & Parsing Utilities ────────────────────────────────────────────

    (define (char-ascii-upper ch)
      (let ((c (char->integer ch)))
        (if (and (>= c 97) (<= c 122))
            (integer->char (- c 32))
            ch)))

    (define (string-upcase-ascii s)
      (let* ((len (string-length s))
             (out (make-string len)))
        (let loop ((i 0))
          (when (< i len)
            (string-set! out i (char-ascii-upper (string-ref s i)))
            (loop (+ i 1))))
        out))

    (define (char-ws? ch)
      (<= (char->integer ch) 32))

    (define (char-alpha? ch)
      (let ((c (char->integer ch)))
        (or (and (>= c 65) (<= c 90))
            (and (>= c 97) (<= c 122)))))

    (define (char-digit? ch)
      (let ((c (char->integer ch)))
        (and (>= c 48) (<= c 57))))

    (define (hex-val ch)
      (let ((c (char->integer ch)))
        (cond ((and (>= c 48) (<= c 57)) (- c 48))
              ((and (>= c 65) (<= c 70)) (+ 10 (- c 65)))
              ((and (>= c 97) (<= c 102)) (+ 10 (- c 97)))
              (else #f))))

    (define (string-trim s)
      (let ((len (string-length s)))
        (let loop-l ((i 0))
          (if (and (< i len) (char-ws? (string-ref s i)))
              (loop-l (+ i 1))
              (let loop-r ((j len))
                (if (and (> j i) (char-ws? (string-ref s (- j 1))))
                    (loop-r (- j 1))
                    (substring s i j)))))))

    (define (split-lines src)
      (let ((len (string-length src)))
        (let loop ((i 0) (start 0) (acc '()))
          (cond
            ((>= i len)
             (reverse (cons (substring src start len) acc)))
            ((char=? (string-ref src i) #\newline)
             (let ((end (if (and (> i start)
                                 (char=? (string-ref src (- i 1)) #\return))
                            (- i 1)
                            i)))
               (loop (+ i 1) (+ i 1) (cons (substring src start end) acc))))
            (else
             (loop (+ i 1) start acc))))))

    (define (strip-mano-comment line)
      (let ((len (string-length line)))
        (let loop ((i 0))
          (cond ((>= i len) line)
                ((char=? (string-ref line i) #\/) (substring line 0 i))
                (else (loop (+ i 1)))))))

    (define (find-char-index s ch)
      (let ((len (string-length s)))
        (let loop ((i 0))
          (cond ((>= i len) #f)
                ((char=? (string-ref s i) ch) i)
                (else (loop (+ i 1)))))))

    (define (split-ws-tokens s)
      (let ((len (string-length s)))
        (let loop ((i 0) (acc '()))
          (let skip ((k i))
            (cond
              ((>= k len) (reverse acc))
              ((char-ws? (string-ref s k)) (skip (+ k 1)))
              (else
               (let scan ((j k))
                 (if (and (< j len) (not (char-ws? (string-ref s j))))
                     (scan (+ j 1))
                     (loop j (cons (substring s k j) acc))))))))))

    (define (valid-label-name? s)
      (let ((len (string-length s)))
        (and (> len 0)
             (char-alpha? (string-ref s 0))
             (let loop ((i 1))
               (if (>= i len)
                   #t
                   (let ((ch (string-ref s i)))
                     (if (or (char-alpha? ch) (char-digit? ch) (char=? ch #\_))
                         (loop (+ i 1))
                         #f)))))))

    (define (parse-hex-int tok)
      (let ((len (string-length tok)))
        (if (= len 0)
            #f
            (let* ((first (string-ref tok 0))
                   (neg? (char=? first #\-))
                   (start (if (or (char=? first #\-) (char=? first #\+)) 1 0))
                   (hstart (if (and (< (+ start 1) len)
                                    (char=? (string-ref tok start) #\0)
                                    (or (char=? (string-ref tok (+ start 1)) #\x)
                                        (char=? (string-ref tok (+ start 1)) #\X)))
                               (+ start 2)
                               start)))
              (if (>= hstart len)
                  #f
                  (let loop ((i hstart) (acc 0))
                    (if (>= i len)
                        (if neg? (- acc) acc)
                        (let ((d (hex-val (string-ref tok i))))
                          (if d
                              (loop (+ i 1) (+ (* acc 16) d))
                              #f)))))))))

    (define (parse-dec-int tok)
      (let ((len (string-length tok)))
        (if (= len 0)
            #f
            (let* ((first (string-ref tok 0))
                   (neg? (char=? first #\-))
                   (start (if (or (char=? first #\-) (char=? first #\+)) 1 0)))
              (if (>= start len)
                  #f
                  (let loop ((i start) (acc 0))
                    (if (>= i len)
                        (if neg? (- acc) acc)
                        (let ((ch (string-ref tok i)))
                          (if (char-digit? ch)
                              (loop (+ i 1) (+ (* acc 10) (- (char->integer ch) 48)))
                              #f)))))))))

    (define (pad-hex val width)
      (let* ((hex "0123456789ABCDEF")
             (v (modulo val 65536)))
        (let loop ((i 0) (cur v) (acc '()))
          (if (>= i width)
              (list->string acc)
              (loop (+ i 1)
                    (quotient cur 16)
                    (cons (string-ref hex (modulo cur 16)) acc))))))

    (define (pad-right-space s width)
      (let ((len (string-length s)))
        (if (>= len width)
            s
            (string-append s (make-string (- width len) #\space)))))

    ;; ── Mano ISA Opcode Tables ────────────────────────────────────────────────

    (define *mri-table*
      '(("AND" . #x0000)
        ("ADD" . #x1000)
        ("LDA" . #x2000)
        ("STA" . #x3000)
        ("BUN" . #x4000)
        ("BSA" . #x5000)
        ("ISZ" . #x6000)))

    (define *mri-names*
      #("AND" "ADD" "LDA" "STA" "BUN" "BSA" "ISZ"))

    (define *rri-table*
      '(("CLA" . #x7800)
        ("CLE" . #x7400)
        ("CMA" . #x7200)
        ("CME" . #x7100)
        ("CIR" . #x7080)
        ("CIL" . #x7040)
        ("INC" . #x7020)
        ("SPA" . #x7010)
        ("SNA" . #x7008)
        ("SZA" . #x7004)
        ("SZE" . #x7002)
        ("HLT" . #x7001)))

    (define *ioi-table*
      '(("INP" . #xF800)
        ("OUT" . #xF400)
        ("SKI" . #xF200)
        ("SKO" . #xF100)
        ("ION" . #xF080)
        ("IOF" . #xF040)))

    (define (assoc-str key alist)
      (let loop ((xs alist))
        (cond ((null? xs) #f)
              ((string=? (caar xs) key) (car xs))
              (else (loop (cdr xs))))))

    (define (assoc-val-str val alist)
      (let loop ((xs alist))
        (cond ((null? xs) #f)
              ((= (cdar xs) val) (caar xs))
              (else (loop (cdr xs))))))

    ;; ── Assembler Result Record ───────────────────────────────────────────────
    ;; #(mano-asm-result ok? words-alist mem-vec start-addr symtab listing err-msg err-line)

    (define (make-asm-ok words mem-vec start-addr symtab listing)
      (vector 'mano-asm-result #t words mem-vec start-addr symtab listing #f #f))

    (define (make-asm-err msg line-no)
      (vector 'mano-asm-result #f '() (make-vector 4096 0) 0 '() '() msg line-no))

    (define (mano-asm-result? x)
      (and (vector? x) (= (vector-length x) 9) (eq? (vector-ref x 0) 'mano-asm-result)))

    (define (mano-asm-ok? r)            (and (mano-asm-result? r) (vector-ref r 1)))
    (define (mano-asm-words r)          (if (mano-asm-result? r) (vector-ref r 2) '()))
    (define (mano-asm-memory-vector r)  (if (mano-asm-result? r) (vector-copy (vector-ref r 3)) (make-vector 4096 0)))
    (define (mano-asm-start-addr r)     (if (mano-asm-result? r) (vector-ref r 4) 0))
    (define (mano-asm-symtab r)         (if (mano-asm-result? r) (vector-ref r 5) '()))
    (define (mano-asm-listing r)        (if (mano-asm-result? r) (vector-ref r 6) '()))
    (define (mano-asm-error r)          (if (mano-asm-result? r) (vector-ref r 7) "not an asm result"))
    (define (mano-asm-error-line r)     (if (mano-asm-result? r) (vector-ref r 8) #f))

    ;; Parse a single source line into (label-or-#f . tokens-list) or (error . msg)
    (define (parse-source-line raw)
      (let* ((code (string-trim (strip-mano-comment raw)))
             (comma-pos (find-char-index code #\,)))
        (if (= (string-length code) 0)
            (cons #f '())
            (if comma-pos
                (let* ((lbl-raw (string-trim (substring code 0 comma-pos)))
                       (rest-str (string-trim (substring code (+ comma-pos 1) (string-length code))))
                       (lbl (string-upcase-ascii lbl-raw)))
                  (if (not (valid-label-name? lbl))
                      (cons 'error (string-append "Invalid label: " lbl-raw))
                      (cons lbl (split-ws-tokens rest-str))))
                (cons #f (split-ws-tokens code))))))

    ;; ── Two-Pass Mano Assembler ───────────────────────────────────────────────

    (define (mano-assemble src)
      (if (not (string? src))
          (make-asm-err "Source must be a string" 1)
          (let* ((lines (split-lines src))
                 ;; Pre-parse lines into (line-no orig-line label tokens)
                 (parsed-or-err
                   (let loop ((ls lines) (ln 1) (acc '()))
                     (if (null? ls)
                         (cons 'ok (reverse acc))
                         (let* ((orig (car ls))
                                (p (parse-source-line orig)))
                           (if (eq? (car p) 'error)
                               (cons 'err (cons (cdr p) ln))
                               (loop (cdr ls) (+ ln 1)
                                     (cons (vector ln orig (car p) (cdr p)) acc))))))))
            (if (eq? (car parsed-or-err) 'err)
                (make-asm-err (cadr parsed-or-err) (cddr parsed-or-err))
                (let ((entries (cdr parsed-or-err)))
                  ;; Pass 1: Build Symbol Table
                  (let pass1 ((es entries) (lc 0) (symtab '()))
                    (if (null? es)
                        (pass2-run entries (reverse symtab))
                        (let* ((e (car es))
                               (ln (vector-ref e 0))
                               (lbl (vector-ref e 2))
                               (toks (vector-ref e 3)))
                          (if (and lbl (assoc-str lbl symtab))
                              (make-asm-err (string-append "Duplicate label: " lbl) ln)
                              (let ((symtab2 (if lbl (cons (cons lbl lc) symtab) symtab)))
                                (if (null? toks)
                                    (pass1 (cdr es) lc symtab2)
                                    (let ((op (string-upcase-ascii (car toks))))
                                      (cond
                                        ((string=? op "ORG")
                                         (if (not (= (length toks) 2))
                                             (make-asm-err "ORG expects a single hex address" ln)
                                             (let ((addr (parse-hex-int (cadr toks))))
                                               (if (and addr (>= addr 0) (< addr 4096))
                                                   (pass1 (cdr es) addr symtab2)
                                                   (make-asm-err (string-append "Invalid ORG address: " (cadr toks)) ln)))))
                                        ((string=? op "END")
                                         (if (> (length toks) 1)
                                             (make-asm-err "END takes no operands" ln)
                                             (pass2-run entries (reverse symtab2))))
                                        (else
                                         (if (>= lc 4096)
                                             (make-asm-err "Location counter exceeded 4096 words (0xFFF)" ln)
                                             (pass1 (cdr es) (+ lc 1) symtab2))))))))))))))))

    (define (resolve-mri-addr tok symtab)
      (let* ((up (string-upcase-ascii tok))
             (hit (assoc-str up symtab)))
        (cond
          (hit (cdr hit))
          ((and (> (string-length tok) 0) (char-digit? (string-ref tok 0)))
           (let ((v (parse-hex-int tok)))
             (if (and v (>= v 0) (< v 4096)) v 'bad-addr)))
          (else 'undef))))

    (define (pass2-run entries symtab)
      (let ((mem-vec (make-vector 4096 0)))
        (let loop ((es entries) (lc 0) (words '()) (listing '())
                   (first-code #f) (first-word #f))
          (if (null? es)
              (make-asm-ok (reverse words)
                           mem-vec
                           (or first-code first-word 0)
                           symtab
                           (reverse listing))
              (let* ((e (car es))
                     (ln (vector-ref e 0))
                     (orig (vector-ref e 1))
                     (toks (vector-ref e 3)))
                (if (null? toks)
                    (loop (cdr es) lc words
                          (cons (list ln #f #f orig) listing)
                          first-code first-word)
                    (let* ((op (string-upcase-ascii (car toks)))
                           (args (cdr toks))
                           (mri (assoc-str op *mri-table*))
                           (rri (assoc-str op *rri-table*))
                           (ioi (assoc-str op *ioi-table*)))
                      (cond
                        ((string=? op "ORG")
                         (let ((addr (parse-hex-int (car args))))
                           (loop (cdr es) addr words
                                 (cons (list ln #f #f orig) listing)
                                 first-code first-word)))
                        ((string=? op "END")
                         (make-asm-ok (reverse words)
                                      mem-vec
                                      (or first-code first-word 0)
                                      symtab
                                      (reverse (cons (list ln #f #f orig) listing))))
                        ((string=? op "DEC")
                         (if (not (= (length args) 1))
                             (make-asm-err "DEC expects a single decimal value" ln)
                             (let ((v (parse-dec-int (car args))))
                               (if (not v)
                                   (make-asm-err (string-append "Invalid DEC value: " (car args)) ln)
                                   (let ((w (modulo v 65536)))
                                     (vector-set! mem-vec lc w)
                                     (loop (cdr es) (+ lc 1)
                                           (cons (cons lc w) words)
                                           (cons (list ln lc w orig) listing)
                                           first-code
                                           (or first-word lc)))))))
                        ((string=? op "HEX")
                         (if (not (= (length args) 1))
                             (make-asm-err "HEX expects a single hexadecimal value" ln)
                             (let ((v (parse-hex-int (car args))))
                               (if (not v)
                                   (make-asm-err (string-append "Invalid HEX value: " (car args)) ln)
                                   (let ((w (modulo v 65536)))
                                     (vector-set! mem-vec lc w)
                                     (loop (cdr es) (+ lc 1)
                                           (cons (cons lc w) words)
                                           (cons (list ln lc w orig) listing)
                                           first-code
                                           (or first-word lc)))))))
                        (mri
                         (let ((argc (length args)))
                           (cond
                             ((or (= argc 0) (> argc 2))
                              (make-asm-err (string-append op " expects OPERAND [I]") ln))
                             ((and (= argc 2)
                                   (not (string=? (string-upcase-ascii (cadr args)) "I")))
                              (make-asm-err (string-append "Expected indirect modifier 'I', got: " (cadr args)) ln))
                             (else
                              (let ((addr (resolve-mri-addr (car args) symtab)))
                                (cond
                                  ((eq? addr 'undef)
                                   (make-asm-err (string-append "Undefined symbol: " (car args)) ln))
                                  ((eq? addr 'bad-addr)
                                   (make-asm-err (string-append "Address out of range (000..FFF): " (car args)) ln))
                                  (else
                                   (let* ((ind? (= argc 2))
                                          (w (+ (cdr mri) (if ind? #x8000 0) addr)))
                                     (vector-set! mem-vec lc w)
                                     (loop (cdr es) (+ lc 1)
                                           (cons (cons lc w) words)
                                           (cons (list ln lc w orig) listing)
                                           (or first-code lc)
                                           (or first-word lc))))))))))
                        (rri
                         (if (not (null? args))
                             (make-asm-err (string-append op " takes no operands") ln)
                             (let ((w (cdr rri)))
                               (vector-set! mem-vec lc w)
                               (loop (cdr es) (+ lc 1)
                                     (cons (cons lc w) words)
                                     (cons (list ln lc w orig) listing)
                                     (or first-code lc)
                                     (or first-word lc)))))
                        (ioi
                         (if (not (null? args))
                             (make-asm-err (string-append op " takes no operands") ln)
                             (let ((w (cdr ioi)))
                               (vector-set! mem-vec lc w)
                               (loop (cdr es) (+ lc 1)
                                     (cons (cons lc w) words)
                                     (cons (list ln lc w orig) listing)
                                     (or first-code lc)
                                     (or first-word lc)))))
                        (else
                         (make-asm-err (string-append "Unknown instruction: " (car toks)) ln))))))))))

    ;; ── Disassembler & Formatting ─────────────────────────────────────────────

    (define (symtab-find-label symtab addr)
      (if (not (list? symtab))
          #f
          (let loop ((xs symtab))
            (cond ((null? xs) #f)
                  ((and (pair? (car xs)) (= (cdar xs) addr)) (caar xs))
                  (else (loop (cdr xs)))))))

    (define (mano-disassemble-word word . rest)
      (let* ((w (modulo word 65536))
             (symtab (if (pair? rest) (car rest) #f))
             (hi4 (quotient w 4096)))
        (cond
          ((= hi4 7)
           (let ((name (assoc-val-str w *rri-table*)))
             (if name name (string-append "HEX " (pad-hex w 4)))))
          ((= hi4 15)
           (let ((name (assoc-val-str w *ioi-table*)))
             (if name name (string-append "HEX " (pad-hex w 4)))))
          (else
           (let* ((ind? (>= w 32768))
                  (op-idx (modulo hi4 8))
                  (addr (modulo w 4096))
                  (op-name (vector-ref *mri-names* op-idx))
                  (sym (symtab-find-label symtab addr))
                  (target (if sym sym (pad-hex addr 3))))
             (string-append op-name " " target (if ind? " I" "")))))))

    (define (mano-disassemble-line addr word radix . rest)
      (let* ((symtab (if (pair? rest) (car rest) #f))
             (addr-s (pad-hex (modulo addr 4096) 3))
             (word-s (circuit-mem-format-word word radix))
             (mnem (mano-disassemble-word word symtab)))
        (string-append addr-s ": " word-s "  " mnem)))

    (define (mano-disassemble-range c ram-id start-addr count radix . rest)
      (let ((symtab (if (pair? rest) (car rest) #f))
            (sz (max 1 (circuit-mem-size c ram-id))))
        (let loop ((i 0) (acc '()))
          (if (>= i count)
              (reverse acc)
              (let* ((a (modulo (+ start-addr i) sz))
                     (w (circuit-mem-read-word c ram-id a)))
                (loop (+ i 1)
                      (cons (mano-disassemble-line a w radix symtab) acc)))))))

    (define (mano-asm-format-symtab res)
      (let ((p (open-output-string)))
        (for-each
          (lambda (entry)
            (write-string (pad-right-space (car entry) 12) p)
            (write-string (pad-hex (cdr entry) 3) p)
            (write-char #\newline p))
          (mano-asm-symtab res))
        (get-output-string p)))

    (define (mano-asm-format-listing res . rest)
      (let ((radix (if (pair? rest) (car rest) 'hex))
            (symtab (mano-asm-symtab res))
            (p (open-output-string)))
        (for-each
          (lambda (entry)
            (let ((addr (list-ref entry 1))
                  (word (list-ref entry 2))
                  (src  (list-ref entry 3)))
              (if (and addr word)
                  (begin
                    (write-string (pad-hex addr 3) p)
                    (write-string "  " p)
                    (write-string (circuit-mem-format-word word radix) p)
                    (write-string "  " p)
                    (write-string (pad-right-space (mano-disassemble-word word symtab) 14) p)
                    (write-string "  " p)
                    (write-string src p)
                    (write-char #\newline p))
                  (begin
                    (write-string "                         " p)
                    (write-string src p)
                    (write-char #\newline p)))))
          (mano-asm-listing res))
        (get-output-string p)))

    ;; ── Mano Machine Runtime / Front-Panel Helpers ────────────────────────────

    (define (find-node-by-label c lbl)
      (let loop ((ns (circuit-nodes c)))
        (cond ((null? ns) #f)
              ((string=? (node-label (car ns)) lbl) (car ns))
              (else (loop (cdr ns))))))

    (define (find-node-by-label-and-kind c lbl kind)
      (let loop ((ns (circuit-nodes c)))
        (cond ((null? ns) (find-node-by-label c lbl))
              ((and (eq? (node-kind (car ns)) kind)
                    (string=? (node-label (car ns)) lbl))
               (car ns))
              (else (loop (cdr ns))))))

    (define (mano-collect-bus-ids c prefix width)
      (let loop ((i 0) (acc '()))
        (if (>= i width)
            (reverse acc)
            (let* ((lbl (string-append prefix (number->string i)))
                   (n (find-node-by-label-and-kind c lbl 'OUTPUT)))
              (if n
                  (loop (+ i 1) (cons (node-id n) acc))
                  #f)))))

    (define (mano-default-probe-specs c)
      (let ((specs '()))
        (let ((clk (find-node-by-label-and-kind c "CLK" 'CLOCK)))
          (when clk
            (set! specs (cons (list 'signal "CLK" (node-id clk) 0) specs))))
        (for-each
          (lambda (reg)
            (let ((ids (mano-collect-bus-ids c (car reg) (cdr reg))))
              (when ids
                (set! specs (cons (list 'bus (car reg) ids) specs)))))
          '(("PC" . 12) ("AR" . 12) ("AC" . 16) ("IR" . 16) ("DR" . 16) ("BUS" . 16)))
        (let ((hlt (find-node-by-label-and-kind c "HALT" 'OUTPUT)))
          (when hlt
            (set! specs (cons (list 'signal "HALT" (node-id hlt) 0) specs))))
        (reverse specs)))

    (define (mano-register-default-probes! wf c)
      (let ((specs (mano-default-probe-specs c))
            (added 0))
        (for-each
          (lambda (sp)
            (let ((pid (if (eq? (car sp) 'signal)
                           (waveform-add-signal! wf (list-ref sp 1) (list-ref sp 2) (list-ref sp 3))
                           (waveform-add-bus! wf (list-ref sp 1) (list-ref sp 2)))))
              (when pid
                (set! added (+ added 1)))))
          specs)
        added))

    (define (mano-find-ram c)
      (let ((n (find-node-by-label c "MANO-RAM")))
        (if n
            (node-id n)
            (let loop ((ns (circuit-nodes c)))
              (cond ((null? ns) #f)
                    ((eq? (node-kind (car ns)) 'RAM) (node-id (car ns)))
                    (else (loop (cdr ns))))))))

    (define (mano-read-reg c prefix width)
      (let loop ((i 0) (acc 0) (bit 1))
        (if (>= i width)
            acc
            (let* ((lbl (string-append prefix (number->string i)))
                   (n (find-node-by-label c lbl))
                   (on? (and n (circuit-node-output c (node-id n)))))
              (loop (+ i 1) (if on? (+ acc bit) acc) (* bit 2))))))

    (define (mano-read-flag c label)
      (let ((n (find-node-by-label c label)))
        (and n (circuit-node-output c (node-id n)) #t)))

    (define (mano-set-inpr! c byte-val)
      (let ((v (modulo byte-val 256)))
        (let loop ((i 0) (cur v))
          (when (< i 8)
            (let ((n (find-node-by-label c (string-append "INPR" (number->string i)))))
              (when n
                (circuit-set-input! c (node-id n) (= (modulo cur 2) 1))))
            (loop (+ i 1) (quotient cur 2))))
        v))

    (define (mano-set-pc! c addr)
      (let ((v (modulo addr 4096)))
        (let loop ((i 0) (cur v))
          (when (< i 12)
            (let ((n (find-node-by-label c (string-append "PC" (number->string i) "-R"))))
              (when n
                (circuit-force-delay-state! c (node-id n) (= (modulo cur 2) 1))))
            (loop (+ i 1) (quotient cur 2))))
        v))

    (define (mano-reset! c . rest)
      (let ((start-addr (if (pair? rest) (modulo (car rest) 4096) 0)))
        ;; Clear every DELAY register/flip-flop to #f
        (for-each
          (lambda (n)
            (when (eq? (node-kind n) 'DELAY)
              (vector-set! (node-outputs n) 0 #f)))
          (circuit-nodes c))
        ;; Set PC0-R..PC11-R to start-addr
        (let loop ((i 0) (cur start-addr))
          (when (< i 12)
            (let ((n (find-node-by-label c (string-append "PC" (number->string i) "-R"))))
              (when n
                (vector-set! (node-outputs n) 0 (= (modulo cur 2) 1))))
            (loop (+ i 1) (quotient cur 2))))
        (circuit-reset-tick! c)
        start-addr))

    (define (mano-load-program! c source-or-res)
      (let ((res (if (mano-asm-result? source-or-res)
                     source-or-res
                     (mano-assemble source-or-res)))
            (ram-id (mano-find-ram c)))
        (when (and (mano-asm-ok? res) ram-id)
          (circuit-mem-load-words! c ram-id (mano-asm-memory-vector res))
          (mano-reset! c (mano-asm-start-addr res)))
        res))

    (define (mano-run-until-halt! c max-ticks . rest)
      (let ((halt-node (find-node-by-label-and-kind c "HALT" 'OUTPUT))
            (wf (and (pair? rest) (waveform? (car rest)) (car rest))))
        (if (not halt-node)
            #f
            (let ((hid (node-id halt-node)))
              (when wf
                (waveform-record-tick! wf c))
              (let loop ((i 0))
                (cond
                  ((circuit-node-output c hid) #t)
                  ((>= i max-ticks) #f)
                  (else
                   (circuit-tick! c)
                   (when wf
                     (waveform-record-tick! wf c))
                   (loop (+ i 1)))))))))

    (define (mano-demo-program-source)
      (string-append
        "        ORG 0\n"
        "        CLA             / Clear AC\n"
        "        STA SUM         / SUM <- 0\n"
        "LOOP,   LDA SUM         / Load running sum\n"
        "        ADD VAL         / Add current term\n"
        "        STA SUM         / Store sum\n"
        "        ISZ VAL         / Increment term\n"
        "        ISZ CNT         / Count iterations\n"
        "        BUN LOOP        / Repeat until CNT = 0\n"
        "        HLT             / Halt with AC = SUM = 15\n"
        "CNT,    DEC -5          / Loop 5 times\n"
        "VAL,    DEC 1           / Start at 1\n"
        "SUM,    DEC 0           / Result = 15 (0x000F)\n"
        "        END\n"))))
