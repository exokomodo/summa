(define-library (simplogic kernel)
  (export
    ;; Circuit lifecycle
    make-circuit
    circuit?
    circuit-clear!
    circuit-tick-count
    circuit-oscillating?
    circuit-nodes
    circuit-wires

    ;; Node metadata
    all-node-kinds
    node-kind-valid?
    node-kind-input-count
    node-kind-output-count
    node-kind-input-names
    node-kind-output-names
    node-kind-default-delay

    ;; Node inspection & mutation
    node?
    node-id
    node-kind
    node-x
    node-y
    node-label
    node-delay
    node-clock-period
    node-state
    node-inputs
    node-outputs
    node-pipeline

    circuit-add-node!
    circuit-remove-node!
    circuit-find-node
    circuit-move-node!
    circuit-set-node-label!
    circuit-set-node-delay!
    circuit-node-delay
    circuit-set-clock-period!
    circuit-clock-period
    circuit-set-input!
    circuit-toggle-input!
    circuit-node-kind
    circuit-node-x
    circuit-node-y
    circuit-node-label
    circuit-node-state
    circuit-node-inputs
    circuit-node-outputs
    circuit-node-output
    circuit-node-pipeline

    ;; Wire inspection & mutation
    wire?
    wire-id
    wire-from-node
    wire-from-pin
    wire-to-node
    wire-to-pin
    wire-delay
    wire-signal
    wire-pipeline
    wire-points

    circuit-add-wire!
    circuit-remove-wire!
    circuit-find-wire
    circuit-set-wire-delay!
    circuit-wire-delay
    circuit-set-wire-points!
    circuit-wire-points
    circuit-wire-signal
    circuit-wire-pipeline
    circuit-wire-from-node
    circuit-wire-from-pin
    circuit-wire-to-node
    circuit-wire-to-pin

    ;; Simulation
    circuit-tick!
    circuit-tick-n!
    circuit-settle!

    ;; Undo / Redo
    circuit-push-undo!
    circuit-undo!
    circuit-redo!
    circuit-can-undo?
    circuit-can-redo?

    ;; Serialization
    circuit->sexp
    sexp->circuit
    circuit->string
    string->circuit

    ;; Presets
    preset-half-adder
    preset-mux4
    preset-decoder24
    preset-sr-latch
    preset-repeater-oscillator
    preset-16bit-computer

    ;; RAM / Unified Memory API
    circuit-mem-size
    circuit-mem-words
    circuit-mem-read-word
    circuit-mem-write-word!
    circuit-mem-load-words!
    circuit-mem-load-bytes!
    circuit-mem-dump-bytes
    circuit-mem-load-binary-string!
    circuit-mem-set-read-only!
    circuit-mem-read-only?
    circuit-mem-set-radix!
    circuit-mem-radix
    circuit-mem-format-word

    ;; ROM compatibility aliases
    circuit-rom-load-words!
    circuit-rom-load-bytes!
    circuit-rom-load-binary-string!
    circuit-rom-read-word
    circuit-rom-words
    circuit-rom-size

    ;; DRON Sheets & Reusable Parts
    circuit->dron-string
    dron-string->circuit
    circuit-extract-subset
    circuit-merge-into!)

  (import (scheme base)
          (scheme write)
          (scheme read))

  (begin
    ;; ── Constants & Metadata ──────────────────────────────────────────────────

    (define *max-undo-depth* 64)
    (define *zero-delay-iter-cap* 128)
    (define *mem-size* 256)

    (define (all-node-kinds)
      '(INPUT CLOCK OUTPUT DELAY NOT BUFFER AND OR NAND NOR XOR XNOR MUX2 MUX4 DEC2 DEC3 RAM))

    (define (node-kind-valid? kind)
      (and (memq kind (all-node-kinds)) #t))

    (define (node-kind-input-names kind)
      (case kind
        ((INPUT CLOCK) '())
        ((OUTPUT) '("D"))
        ((DELAY) '("D"))
        ((NOT BUFFER) '("A"))
        ((AND OR NAND NOR XOR XNOR) '("A" "B"))
        ((MUX2) '("D0" "D1" "S"))
        ((MUX4) '("D0" "D1" "D2" "D3" "S0" "S1"))
        ((DEC2) '("A0" "A1" "EN"))
        ((DEC3) '("A0" "A1" "A2" "EN"))
        ((RAM) '("A0" "A1" "A2" "A3" "A4" "A5" "A6" "A7"
                 "DI0" "DI1" "DI2" "DI3" "DI4" "DI5" "DI6" "DI7"
                 "DI8" "DI9" "DI10" "DI11" "DI12" "DI13" "DI14" "DI15"
                 "WE"))
        (else '())))

    (define (node-kind-output-names kind)
      (case kind
        ((INPUT) '("Q"))
        ((CLOCK) '("CLK"))
        ((OUTPUT) '())
        ((DELAY) '("Q"))
        ((NOT BUFFER AND OR NAND NOR XOR XNOR MUX2 MUX4) '("Y"))
        ((DEC2) '("Y0" "Y1" "Y2" "Y3"))
        ((DEC3) '("Y0" "Y1" "Y2" "Y3" "Y4" "Y5" "Y6" "Y7"))
        ((RAM) '("DO0" "DO1" "DO2" "DO3" "DO4" "DO5" "DO6" "DO7"
                 "DO8" "DO9" "DO10" "DO11" "DO12" "DO13" "DO14" "DO15"))
        (else '())))

    (define (node-kind-input-count kind)
      (length (node-kind-input-names kind)))

    (define (node-kind-output-count kind)
      (length (node-kind-output-names kind)))

    (define (node-kind-default-delay kind)
      (case kind
        ((INPUT CLOCK OUTPUT RAM) 0)
        ((DELAY) 2)
        (else 1)))

    (define (node-kind-default-label kind)
      (case kind
        ((INPUT) "IN")
        ((CLOCK) "CLK")
        ((OUTPUT) "OUT")
        ((DELAY) "DLY")
        ((BUFFER) "BUF")
        (else (symbol->string kind))))

    ;; ── Record-like Tagged Vectors ────────────────────────────────────────────
    ;; Circuit: #(simplogic-circuit next-id nodes wires tick-count oscillating? undo-stack redo-stack)
    ;; Node:    #(simplogic-node id kind x y label delay clock-period state inputs outputs pipeline)
    ;; Wire:    #(simplogic-wire id from-node from-pin to-node to-pin delay signal pipeline points)

    (define (make-circuit)
      (vector 'simplogic-circuit 1 '() '() 0 #f '() '()))

    (define (circuit? x)
      (and (vector? x)
           (= (vector-length x) 8)
           (eq? (vector-ref x 0) 'simplogic-circuit)))

    (define (c-next-id c) (vector-ref c 1))
    (define (c-set-next-id! c v) (vector-set! c 1 v))
    (define (c-nodes c) (vector-ref c 2))
    (define (c-set-nodes! c v) (vector-set! c 2 v))
    (define (c-wires c) (vector-ref c 3))
    (define (c-set-wires! c v) (vector-set! c 3 v))
    (define (c-tick c) (vector-ref c 4))
    (define (c-set-tick! c v) (vector-set! c 4 v))
    (define (c-osc c) (vector-ref c 5))
    (define (c-set-osc! c v) (vector-set! c 5 v))
    (define (c-undo c) (vector-ref c 6))
    (define (c-set-undo! c v) (vector-set! c 6 v))
    (define (c-redo c) (vector-ref c 7))
    (define (c-set-redo! c v) (vector-set! c 7 v))

    (define (circuit-tick-count c) (c-tick c))
    (define (circuit-oscillating? c) (c-osc c))
    (define (circuit-nodes c) (c-nodes c))
    (define (circuit-wires c) (c-wires c))

    (define (node? x)
      (and (vector? x)
           (= (vector-length x) 12)
           (eq? (vector-ref x 0) 'simplogic-node)))

    (define (node-id n) (vector-ref n 1))
    (define (node-kind n) (vector-ref n 2))
    (define (node-x n) (vector-ref n 3))
    (define (node-set-x! n v) (vector-set! n 3 v))
    (define (node-y n) (vector-ref n 4))
    (define (node-set-y! n v) (vector-set! n 4 v))
    (define (node-label n) (vector-ref n 5))
    (define (node-set-label! n v) (vector-set! n 5 v))
    (define (node-delay n) (vector-ref n 6))
    (define (node-set-delay! n v) (vector-set! n 6 v))
    (define (node-clock-period n) (vector-ref n 7))
    (define (node-set-clock-period! n v) (vector-set! n 7 v))
    (define (node-state n) (vector-ref n 8))
    (define (node-set-state! n v) (vector-set! n 8 v))
    (define (node-inputs n) (vector-ref n 9))
    (define (node-set-inputs! n v) (vector-set! n 9 v))
    (define (node-outputs n) (vector-ref n 10))
    (define (node-set-outputs! n v) (vector-set! n 10 v))
    (define (node-pipeline n) (vector-ref n 11))
    (define (node-set-pipeline! n v) (vector-set! n 11 v))

    (define (wire? x)
      (and (vector? x)
           (= (vector-length x) 10)
           (eq? (vector-ref x 0) 'simplogic-wire)))

    (define (wire-id w) (vector-ref w 1))
    (define (wire-from-node w) (vector-ref w 2))
    (define (wire-from-pin w) (vector-ref w 3))
    (define (wire-to-node w) (vector-ref w 4))
    (define (wire-to-pin w) (vector-ref w 5))
    (define (wire-delay w) (vector-ref w 6))
    (define (wire-set-delay! w v) (vector-set! w 6 v))
    (define (wire-signal w) (vector-ref w 7))
    (define (wire-set-signal! w v) (vector-set! w 7 v))
    (define (wire-pipeline w) (vector-ref w 8))
    (define (wire-set-pipeline! w v) (vector-set! w 8 v))
    (define (wire-points w) (vector-ref w 9))
    (define (wire-set-points! w v) (vector-set! w 9 v))

    ;; ── Utilities ─────────────────────────────────────────────────────────────

    (define (clamp-nonneg-int n)
      (let ((e (inexact (floor n))))
        (let ((iv (exact e)))
          (if (< iv 0) 0 iv))))

    (define (clamp-pos-int n)
      (let ((iv (clamp-nonneg-int n)))
        (if (< iv 1) 1 iv)))

    (define (make-bool-list len val)
      (let loop ((i 0) (acc '()))
        (if (= i len)
            acc
            (loop (+ i 1) (cons val acc)))))

    (define (make-vec-copies len vec)
      (let loop ((i 0) (acc '()))
        (if (= i len)
            acc
            (loop (+ i 1) (cons (vector-copy vec) acc)))))

    (define (bool-vector=? a b)
      (let ((la (vector-length a))
            (lb (vector-length b)))
        (and (= la lb)
             (let loop ((i 0))
               (or (= i la)
                   (and (boolean=? (vector-ref a i) (vector-ref b i))
                        (loop (+ i 1))))))))

    (define (list-tail-n xs n)
      (let loop ((cur xs) (k n))
        (if (or (<= k 0) (null? cur))
            cur
            (loop (cdr cur) (- k 1)))))

    (define (take-first-n xs n)
      (let loop ((cur xs) (k n) (acc '()))
        (if (or (<= k 0) (null? cur))
            (reverse acc)
            (loop (cdr cur) (- k 1) (cons (car cur) acc)))))

    (define (copy-points pts)
      (map (lambda (p) (cons (exact->inexact-or-num (car p))
                             (exact->inexact-or-num (cdr p))))
           pts))

    (define (exact->inexact-or-num v)
      (if (number? v) (inexact v) 0.0))

    (define (to-exact-int n)
      (cond ((exact-integer? n) n)
            ((number? n) (exact (floor (inexact n))))
            (else 0)))

    (define (mask-u16 n)
      (modulo (to-exact-int n) 65536))

    (define (mask-u8 n)
      (modulo (to-exact-int n) 256))

    (define (make-mem-words)
      (make-vector *mem-size* 0))

    (define (valid-radix? r)
      (or (memq r '(bin oct hex))
          (and (string? r)
               (or (string=? r "bin") (string=? r "oct") (string=? r "hex")
                   (string=? r "BIN") (string=? r "OCT") (string=? r "HEX")))))

    (define (normalize-radix r)
      (cond ((eq? r 'oct) 'oct)
            ((eq? r 'hex) 'hex)
            ((eq? r 'bin) 'bin)
            ((string? r)
             (cond ((or (string=? r "oct") (string=? r "OCT")) 'oct)
                   ((or (string=? r "hex") (string=? r "HEX")) 'hex)
                   (else 'bin)))
            (else 'bin)))

    (define (coerce-mem-words raw)
      (let ((mem (make-mem-words)))
        (cond
          ((vector? raw)
           (let ((lim (min *mem-size* (vector-length raw))))
             (let loop ((i 0))
               (when (< i lim)
                 (vector-set! mem i (mask-u16 (vector-ref raw i)))
                 (loop (+ i 1))))))
          ((list? raw)
           (let loop ((cur raw) (i 0))
             (when (and (pair? cur) (< i *mem-size*))
               (vector-set! mem i (mask-u16 (car cur)))
               (loop (cdr cur) (+ i 1))))))
        mem))

    ;; Tagged RAM state: #(simplogic-mem words read-only? radix)
    (define (make-mem-state . rest)
      (let ((words (if (and (pair? rest) (or (vector? (car rest)) (list? (car rest))))
                       (coerce-mem-words (car rest))
                       (make-mem-words)))
            (ro? (if (and (pair? rest) (pair? (cdr rest)) (cadr rest)) #t #f))
            (radix (if (and (pair? rest) (pair? (cdr rest)) (pair? (cddr rest)))
                       (normalize-radix (car (cddr rest)))
                       'bin)))
        (vector 'simplogic-mem words ro? radix)))

    (define (mem-state? s)
      (and (vector? s)
           (= (vector-length s) 4)
           (eq? (vector-ref s 0) 'simplogic-mem)
           (vector? (vector-ref s 1))
           (= (vector-length (vector-ref s 1)) *mem-size*)))

    (define (mem-state-words s) (vector-ref s 1))
    (define (mem-state-set-words! s v) (vector-set! s 1 v))
    (define (mem-state-read-only? s) (vector-ref s 2))
    (define (mem-state-set-read-only! s v) (vector-set! s 2 (if v #t #f)))
    (define (mem-state-radix s) (vector-ref s 3))
    (define (mem-state-set-radix! s v) (vector-set! s 3 (normalize-radix v)))

    (define (ensure-mem-state! n)
      (let ((st (node-state n)))
        (if (mem-state? st)
            st
            (let ((mst (cond
                         ((or (vector? st) (list? st)) (make-mem-state st #f 'bin))
                         (else (make-mem-state)))))
              (node-set-state! n mst)
              mst))))

    (define (clone-mem-state st)
      (if (mem-state? st)
          (vector 'simplogic-mem
                  (vector-copy (mem-state-words st))
                  (if (mem-state-read-only? st) #t #f)
                  (normalize-radix (mem-state-radix st)))
          (make-mem-state)))

    (define (ram-inputs-addr ins)
      (let ((len (vector-length ins)))
        (let loop ((i 0) (acc 0) (bit 1))
          (if (or (>= i 8) (>= i len))
              acc
              (loop (+ i 1)
                    (if (vector-ref ins i) (+ acc bit) acc)
                    (* bit 2))))))

    (define (ram-inputs-data-in ins)
      (let ((len (vector-length ins)))
        (let loop ((i 0) (acc 0) (bit 1))
          (if (or (>= i 16) (>= (+ i 8) len))
              acc
              (loop (+ i 1)
                    (if (vector-ref ins (+ i 8)) (+ acc bit) acc)
                    (* bit 2))))))

    (define (ram-inputs-we? ins)
      (and (> (vector-length ins) 24)
           (if (vector-ref ins 24) #t #f)))

    (define (alloc-id! c)
      (let ((id (c-next-id c)))
        (c-set-next-id! c (+ id 1))
        id))

    (define (circuit-find-node c id)
      (let loop ((xs (c-nodes c)))
        (cond ((null? xs) #f)
              ((= (node-id (car xs)) id) (car xs))
              (else (loop (cdr xs))))))

    (define (circuit-find-wire c id)
      (let loop ((xs (c-wires c)))
        (cond ((null? xs) #f)
              ((= (wire-id (car xs)) id) (car xs))
              (else (loop (cdr xs))))))

    (define (build-node-table c)
      (let* ((sz (+ (c-next-id c) 1))
             (tbl (make-vector sz #f)))
        (for-each
          (lambda (n)
            (let ((id (node-id n)))
              (when (and (>= id 0) (< id sz))
                (vector-set! tbl id n))))
          (c-nodes c))
        tbl))

    (define (table-ref-node tbl id)
      (if (and (>= id 0) (< id (vector-length tbl)))
          (vector-ref tbl id)
          #f))

    ;; ── Combinational Evaluation ──────────────────────────────────────────────

    (define (clock-level tick period)
      (let ((p (if (< period 1) 1 period)))
        (if (= p 1)
            (odd? tick)
            (>= (modulo tick p) (quotient p 2)))))

    (define (eval-node-comb kind inputs state tick period)
      (case kind
        ((INPUT) (vector (if state #t #f)))
        ((CLOCK) (vector (clock-level tick period)))
        ((OUTPUT) (vector))
        ((NOT) (vector (not (vector-ref inputs 0))))
        ((BUFFER DELAY) (vector (vector-ref inputs 0)))
        ((AND) (vector (and (vector-ref inputs 0) (vector-ref inputs 1))))
        ((OR) (vector (or (vector-ref inputs 0) (vector-ref inputs 1))))
        ((NAND) (vector (not (and (vector-ref inputs 0) (vector-ref inputs 1)))))
        ((NOR) (vector (not (or (vector-ref inputs 0) (vector-ref inputs 1)))))
        ((XOR) (vector (not (boolean=? (vector-ref inputs 0) (vector-ref inputs 1)))))
        ((XNOR) (vector (boolean=? (vector-ref inputs 0) (vector-ref inputs 1))))
        ((MUX2)
         (let ((d0 (vector-ref inputs 0))
               (d1 (vector-ref inputs 1))
               (sel (vector-ref inputs 2)))
           (vector (if sel d1 d0))))
        ((MUX4)
         (let ((idx (+ (if (vector-ref inputs 4) 1 0)
                       (if (vector-ref inputs 5) 2 0))))
           (vector (vector-ref inputs idx))))
        ((DEC2)
         (let* ((a0 (vector-ref inputs 0))
                (a1 (vector-ref inputs 1))
                (en (vector-ref inputs 2))
                (idx (+ (if a0 1 0) (if a1 2 0)))
                (v (make-vector 4 #f)))
           (when en
             (vector-set! v idx #t))
           v))
        ((DEC3)
         (let* ((a0 (vector-ref inputs 0))
                (a1 (vector-ref inputs 1))
                (a2 (vector-ref inputs 2))
                (en (vector-ref inputs 3))
                (idx (+ (if a0 1 0) (if a1 2 0) (if a2 4 0)))
                (v (make-vector 8 #f)))
           (when en
             (vector-set! v idx #t))
           v))
        ((RAM)
         (let* ((words (if (mem-state? state) (mem-state-words state) (make-mem-words)))
                (addr (ram-inputs-addr inputs))
                (word (mask-u16 (vector-ref words addr)))
                (v (make-vector 16 #f)))
           (let loop ((i 0) (w word))
             (when (< i 16)
               (vector-set! v i (= (modulo w 2) 1))
               (loop (+ i 1) (quotient w 2))))
           v))
        (else (vector))))

    (define (apply-wires-to-inputs-with-table! c tbl)
      (for-each
        (lambda (w)
          (let ((src (table-ref-node tbl (wire-from-node w)))
                (dst (table-ref-node tbl (wire-to-node w))))
            (when (and src dst)
              (let ((src-outs (node-outputs src))
                    (dst-ins (node-inputs dst))
                    (fp (wire-from-pin w))
                    (tp (wire-to-pin w)))
                (when (and (>= fp 0) (< fp (vector-length src-outs))
                           (>= tp 0) (< tp (vector-length dst-ins)))
                  (when (= (wire-delay w) 0)
                    (wire-set-signal! w (vector-ref src-outs fp)))
                  (vector-set! dst-ins tp (if (wire-signal w) #t #f)))))))
        (c-wires c)))

    (define (apply-wires-to-inputs! c)
      (apply-wires-to-inputs-with-table! c (build-node-table c)))

    (define (eval-zero-node-in-place! n tick)
      (let* ((kind (node-kind n))
             (ins (node-inputs n))
             (outs (node-outputs n)))
        (case kind
          ((INPUT CLOCK NOT BUFFER DELAY AND OR NAND NOR XOR XNOR MUX2 MUX4)
           (let ((val
                   (case kind
                     ((INPUT) (if (node-state n) #t #f))
                     ((CLOCK) (clock-level tick (node-clock-period n)))
                     ((NOT) (not (vector-ref ins 0)))
                     ((BUFFER DELAY) (vector-ref ins 0))
                     ((AND) (and (vector-ref ins 0) (vector-ref ins 1)))
                     ((OR) (or (vector-ref ins 0) (vector-ref ins 1)))
                     ((NAND) (not (and (vector-ref ins 0) (vector-ref ins 1))))
                     ((NOR) (not (or (vector-ref ins 0) (vector-ref ins 1))))
                     ((XOR) (not (boolean=? (vector-ref ins 0) (vector-ref ins 1))))
                     ((XNOR) (boolean=? (vector-ref ins 0) (vector-ref ins 1)))
                     ((MUX2) (if (vector-ref ins 2) (vector-ref ins 1) (vector-ref ins 0)))
                     ((MUX4) (vector-ref ins (+ (if (vector-ref ins 4) 1 0)
                                                (if (vector-ref ins 5) 2 0)))))))
             (if (boolean=? val (vector-ref outs 0))
                 #f
                 (begin
                   (vector-set! outs 0 val)
                   #t))))
          (else
           (let ((next-out (eval-node-comb kind ins (node-state n) tick (node-clock-period n))))
             (if (bool-vector=? next-out outs)
                 #f
                 (begin
                   (node-set-outputs! n next-out)
                   #t)))))))

    (define (propagate-zero-delay-with-table! c tbl)
      (let* ((tick (c-tick c))
             (nodes (c-nodes c))
             (cap (vector-length tbl))
             (out-adj (make-vector cap '()))
             ;; Step A: Reset all node inputs to #f and collect zero-delay nodes
             (zero-nodes
               (let loop ((ns nodes) (acc '()))
                 (if (null? ns)
                     (reverse acc)
                     (let* ((n (car ns))
                            (ins (node-inputs n))
                            (len (vector-length ins)))
                       (let rloop ((i 0))
                         (when (< i len)
                           (vector-set! ins i #f)
                           (rloop (+ i 1))))
                       (if (and (= (node-delay n) 0) (not (eq? (node-kind n) 'OUTPUT)))
                           (loop (cdr ns) (cons n acc))
                           (loop (cdr ns) acc)))))))
        ;; Step B: Seed inputs from current wire/output states & build outgoing zero-delay adjacency
        (let loop-w ((ws (c-wires c)))
          (when (pair? ws)
            (let* ((w (car ws))
                   (sid (wire-from-node w))
                   (src (table-ref-node tbl sid))
                   (dst (table-ref-node tbl (wire-to-node w))))
              (when (and src dst)
                (let ((src-outs (node-outputs src))
                      (dst-ins (node-inputs dst))
                      (fp (wire-from-pin w))
                      (tp (wire-to-pin w)))
                  (when (and (>= fp 0) (< fp (vector-length src-outs))
                             (>= tp 0) (< tp (vector-length dst-ins)))
                    (if (= (wire-delay w) 0)
                        (let ((sig (vector-ref src-outs fp)))
                          (wire-set-signal! w sig)
                          (vector-set! dst-ins tp sig)
                          (when (and (>= sid 0) (< sid cap))
                            (vector-set! out-adj sid
                                         (cons (vector w fp dst dst-ins tp)
                                               (vector-ref out-adj sid)))))
                        (vector-set! dst-ins tp (if (wire-signal w) #t #f)))))))
            (loop-w (cdr ws))))

        ;; Step C: Immediate-push dirty-worklist propagation
        (let loop ((pass 0) (work zero-nodes))
          (let ((seen (make-vector cap #f))
                (next-dirty '()))
            (let wloop ((cur work))
              (when (pair? cur)
                (let ((n (car cur)))
                  (when (eval-zero-node-in-place! n tick)
                    (let ((outs (node-outputs n))
                          (nid (node-id n)))
                      (when (and (>= nid 0) (< nid cap))
                        (let aloop ((adj (vector-ref out-adj nid)))
                          (when (pair? adj)
                            (let* ((e (car adj))
                                   (w (vector-ref e 0))
                                   (fp (vector-ref e 1))
                                   (dst (vector-ref e 2))
                                   (dst-ins (vector-ref e 3))
                                   (tp (vector-ref e 4))
                                   (sig (vector-ref outs fp)))
                              (wire-set-signal! w sig)
                              (vector-set! dst-ins tp sig)
                              (when (and (= (node-delay dst) 0)
                                         (not (eq? (node-kind dst) 'OUTPUT)))
                                (let ((did (node-id dst)))
                                  (when (and (>= did 0) (< did cap) (not (vector-ref seen did)))
                                    (vector-set! seen did #t)
                                    (set! next-dirty (cons dst next-dirty))))))
                            (aloop (cdr adj))))))))
                (wloop (cdr cur))))
            (cond ((null? next-dirty)
                   (c-set-osc! c #f))
                  ((>= pass *zero-delay-iter-cap*)
                   (c-set-osc! c #t))
                  (else
                   (loop (+ pass 1) (reverse next-dirty))))))))

    (define (propagate-zero-delay! c)
      (propagate-zero-delay-with-table! c (build-node-table c)))

    ;; ── Circuit Editing ───────────────────────────────────────────────────────

    (define (circuit-clear! c)
      (c-set-nodes! c '())
      (c-set-wires! c '())
      (c-set-next-id! c 1)
      (c-set-tick! c 0)
      (c-set-osc! c #f))

    (define (make-node-obj id kind x y label delay period init-state)
      (let* ((in-cnt (node-kind-input-count kind))
             (out-cnt (node-kind-output-count kind))
             (inputs (make-vector in-cnt #f))
             (outputs (make-vector out-cnt #f))
             (pipe-len (if (> delay 1) (- delay 1) 0))
             (pipeline (make-vec-copies pipe-len outputs)))
        (vector 'simplogic-node
                id kind (inexact x) (inexact y)
                label delay period init-state inputs outputs pipeline)))

    (define (add-node-raw! c kind x y label delay period init-state)
      (let* ((id (alloc-id! c))
             (st (if (eq? kind 'RAM)
                     (cond ((mem-state? init-state) (clone-mem-state init-state))
                           ((or (vector? init-state) (list? init-state))
                            (make-mem-state init-state #f 'bin))
                           (else (make-mem-state)))
                     init-state))
             (n (make-node-obj id kind x y label delay period st)))
        (c-set-nodes! c (cons n (c-nodes c)))
        n))

    (define (add-wire-raw! c src-node from-pin dst-node to-pin pts)
      (let* ((id (alloc-id! c))
             (sig (vector-ref (node-outputs src-node) from-pin))
             (w (vector 'simplogic-wire
                        id (node-id src-node) from-pin (node-id dst-node) to-pin
                        0 sig '() pts)))
        (c-set-wires! c (cons w (c-wires c)))
        id))

    (define (circuit-add-node! c kind x y . rest)
      (unless (node-kind-valid? kind)
        (error "simplogic: unknown node kind" kind))
      (let* ((id (alloc-id! c))
             (label (if (and (pair? rest) (string? (car rest)))
                        (car rest)
                        (node-kind-default-label kind)))
             (delay (node-kind-default-delay kind))
             (init-state (if (eq? kind 'RAM) (make-mem-state) #f))
             (n (make-node-obj id kind x y label delay 4 init-state)))
        (c-set-nodes! c (append (c-nodes c) (list n)))
        (propagate-zero-delay! c)
        id))

    (define (filter-list pred xs)
      (let loop ((cur xs) (acc '()))
        (cond ((null? cur) (reverse acc))
              ((pred (car cur)) (loop (cdr cur) (cons (car cur) acc)))
              (else (loop (cdr cur) acc)))))

    (define (circuit-remove-node! c id)
      (when (circuit-find-node c id)
        (c-set-wires! c (filter-list (lambda (w)
                                       (and (not (= (wire-from-node w) id))
                                            (not (= (wire-to-node w) id))))
                                     (c-wires c)))
        (c-set-nodes! c (filter-list (lambda (n) (not (= (node-id n) id)))
                                     (c-nodes c)))
        (propagate-zero-delay! c)
        #t))

    (define (circuit-move-node! c id x y)
      (let ((n (circuit-find-node c id)))
        (when n
          (node-set-x! n (inexact x))
          (node-set-y! n (inexact y))
          #t)))

    (define (circuit-set-node-label! c id label)
      (let ((n (circuit-find-node c id)))
        (when (and n (string? label))
          (node-set-label! n label)
          #t)))

    (define (circuit-set-node-delay! c id delay)
      (let ((n (circuit-find-node c id)))
        (when n
          (let* ((d (clamp-nonneg-int delay))
                 (want (if (> d 1) (- d 1) 0))
                 (cur (node-pipeline n))
                 (cur-len (length cur))
                 (new-pipe
                   (cond ((= want 0) '())
                         ((>= cur-len want) (list-tail-n cur (- cur-len want)))
                         (else (append (make-vec-copies (- want cur-len) (node-outputs n))
                                       cur)))))
            (node-set-delay! n d)
            (node-set-pipeline! n (map vector-copy new-pipe))
            (propagate-zero-delay! c)
            d))))

    (define (circuit-node-delay c id)
      (let ((n (circuit-find-node c id)))
        (if n (node-delay n) 0)))

    (define (circuit-set-clock-period! c id period)
      (let ((n (circuit-find-node c id)))
        (when n
          (let ((p (clamp-pos-int period)))
            (node-set-clock-period! n p)
            (propagate-zero-delay! c)
            p))))

    (define (circuit-clock-period c id)
      (let ((n (circuit-find-node c id)))
        (if n (node-clock-period n) 4)))

    (define (circuit-set-input! c id val)
      (let ((n (circuit-find-node c id)))
        (when (and n (eq? (node-kind n) 'INPUT))
          (let ((b (if val #t #f)))
            (node-set-state! n b)
            (when (= (node-delay n) 0)
              (vector-set! (node-outputs n) 0 b))
            (propagate-zero-delay! c)
            b))))

    (define (circuit-toggle-input! c id)
      (let ((n (circuit-find-node c id)))
        (if (and n (eq? (node-kind n) 'INPUT))
            (circuit-set-input! c id (not (node-state n)))
            #f)))

    (define (circuit-node-kind c id)
      (let ((n (circuit-find-node c id)))
        (and n (node-kind n))))

    (define (circuit-node-x c id)
      (let ((n (circuit-find-node c id)))
        (if n (node-x n) 0.0)))

    (define (circuit-node-y c id)
      (let ((n (circuit-find-node c id)))
        (if n (node-y n) 0.0)))

    (define (circuit-node-label c id)
      (let ((n (circuit-find-node c id)))
        (if n (node-label n) "")))

    (define (circuit-node-state c id)
      (let ((n (circuit-find-node c id)))
        (and n (node-state n))))

    (define (circuit-node-inputs c id)
      (let ((n (circuit-find-node c id)))
        (if n (vector-copy (node-inputs n)) (vector))))

    (define (circuit-node-outputs c id)
      (let ((n (circuit-find-node c id)))
        (if n (vector-copy (node-outputs n)) (vector))))

    (define (circuit-node-output c id . rest)
      (let ((n (circuit-find-node c id))
            (pin (if (pair? rest) (car rest) 0)))
        (if (not n)
            #f
            (if (eq? (node-kind n) 'OUTPUT)
                (and (> (vector-length (node-inputs n)) 0)
                     (vector-ref (node-inputs n) 0))
                (let ((outs (node-outputs n)))
                  (and (>= pin 0)
                       (< pin (vector-length outs))
                       (vector-ref outs pin)))))))

    (define (circuit-node-pipeline c id)
      (let ((n (circuit-find-node c id)))
        (if n (map vector-copy (node-pipeline n)) '())))

    (define (circuit-add-wire! c from-node from-pin to-node to-pin . rest)
      (let ((src (circuit-find-node c from-node))
            (dst (circuit-find-node c to-node)))
        (when (or (not src) (not dst))
          (error "simplogic: wire references missing node" from-node to-node))
        (when (or (< from-pin 0) (>= from-pin (vector-length (node-outputs src))))
          (error "simplogic: invalid source pin" from-node from-pin))
        (when (or (< to-pin 0) (>= to-pin (vector-length (node-inputs dst))))
          (error "simplogic: invalid destination pin" to-node to-pin))
        ;; Single driver per destination pin
        (c-set-wires! c (filter-list (lambda (w)
                                       (not (and (= (wire-to-node w) to-node)
                                                 (= (wire-to-pin w) to-pin))))
                                     (c-wires c)))
        (let* ((id (alloc-id! c))
               (pts (if (and (pair? rest) (list? (car rest)))
                        (copy-points (car rest))
                        '()))
               (sig (vector-ref (node-outputs src) from-pin))
               (w (vector 'simplogic-wire
                          id from-node from-pin to-node to-pin
                          0 sig '() pts)))
          (c-set-wires! c (append (c-wires c) (list w)))
          (propagate-zero-delay! c)
          id)))

    (define (circuit-remove-wire! c id)
      (when (circuit-find-wire c id)
        (c-set-wires! c (filter-list (lambda (w) (not (= (wire-id w) id)))
                                     (c-wires c)))
        (propagate-zero-delay! c)
        #t))

    (define (circuit-set-wire-delay! c id delay)
      (let ((w (circuit-find-wire c id)))
        (when w
          (let* ((d (clamp-nonneg-int delay))
                 (cur (wire-pipeline w))
                 (cur-len (length cur))
                 (new-pipe
                   (cond ((= d 0) '())
                         ((>= cur-len d) (list-tail-n cur (- cur-len d)))
                         (else (append (make-bool-list (- d cur-len) (wire-signal w))
                                       cur)))))
            (wire-set-delay! w d)
            (wire-set-pipeline! w new-pipe)
            (propagate-zero-delay! c)
            d))))

    (define (circuit-wire-delay c id)
      (let ((w (circuit-find-wire c id)))
        (if w (wire-delay w) 0)))

    (define (circuit-set-wire-points! c id pts)
      (let ((w (circuit-find-wire c id)))
        (when w
          (wire-set-points! w (copy-points pts))
          #t)))

    (define (circuit-wire-points c id)
      (let ((w (circuit-find-wire c id)))
        (if w (copy-points (wire-points w)) '())))

    (define (circuit-wire-signal c id)
      (let ((w (circuit-find-wire c id)))
        (and w (wire-signal w))))

    (define (circuit-wire-pipeline c id)
      (let ((w (circuit-find-wire c id)))
        (if w (list-copy (wire-pipeline w)) '())))

    (define (circuit-wire-from-node c id)
      (let ((w (circuit-find-wire c id))) (if w (wire-from-node w) 0)))
    (define (circuit-wire-from-pin c id)
      (let ((w (circuit-find-wire c id))) (if w (wire-from-pin w) 0)))
    (define (circuit-wire-to-node c id)
      (let ((w (circuit-find-wire c id))) (if w (wire-to-node w) 0)))
    (define (circuit-wire-to-pin c id)
      (let ((w (circuit-find-wire c id))) (if w (wire-to-pin w) 0)))

    ;; ── Unified RAM / ROM Memory API ──────────────────────────────────────────

    (define (circuit-mem-size c id)
      (let ((n (circuit-find-node c id)))
        (if (and n (eq? (node-kind n) 'RAM)) *mem-size* 0)))

    (define (circuit-mem-words c id)
      (let ((n (circuit-find-node c id)))
        (if (and n (eq? (node-kind n) 'RAM))
            (vector-copy (mem-state-words (ensure-mem-state! n)))
            (make-mem-words))))

    (define (circuit-mem-read-word c id addr)
      (let ((n (circuit-find-node c id)))
        (if (and n (eq? (node-kind n) 'RAM))
            (let ((words (mem-state-words (ensure-mem-state! n)))
                  (idx (modulo (to-exact-int addr) *mem-size*)))
              (mask-u16 (vector-ref words idx)))
            0)))

    (define (circuit-mem-write-word! c id addr word)
      (let ((n (circuit-find-node c id)))
        (if (not (and n (eq? (node-kind n) 'RAM)))
            #f
            (let ((st (ensure-mem-state! n)))
              (if (mem-state-read-only? st)
                  #f
                  (let ((idx (modulo (to-exact-int addr) *mem-size*)))
                    (vector-set! (mem-state-words st) idx (mask-u16 word))
                    (propagate-zero-delay! c)
                    #t))))))

    (define (mem-load-words-into-node! n words)
      (let* ((st (ensure-mem-state! n))
             (mem (make-mem-words))
             (cnt
               (cond
                 ((vector? words)
                  (let ((lim (min *mem-size* (vector-length words))))
                    (let loop ((i 0))
                      (when (< i lim)
                        (vector-set! mem i (mask-u16 (vector-ref words i)))
                        (loop (+ i 1))))
                    lim))
                 ((list? words)
                  (let loop ((cur words) (i 0))
                    (if (or (null? cur) (>= i *mem-size*))
                        i
                        (begin
                          (vector-set! mem i (mask-u16 (car cur)))
                          (loop (cdr cur) (+ i 1))))))
                 (else 0))))
        (mem-state-set-words! st mem)
        cnt))

    (define (circuit-mem-load-words! c id words)
      (let ((n (circuit-find-node c id)))
        (if (and n (eq? (node-kind n) 'RAM) (or (list? words) (vector? words)))
            (let ((cnt (mem-load-words-into-node! n words)))
              (propagate-zero-delay! c)
              cnt)
            #f)))

    (define (mem-endian-big? rest)
      (and (pair? rest)
           (let ((e (car rest)))
             (or (eq? e 'big)
                 (and (string? e) (string=? e "big"))))))

    (define (bytes->u16-words bytes big? max-words)
      (let ((max-bytes (* max-words 2)))
        (cond
          ((bytevector? bytes)
           (let ((lim (min max-bytes (bytevector-length bytes))))
             (let loop ((i 0) (acc '()))
               (if (>= i lim)
                   (reverse acc)
                   (let* ((b0 (bytevector-u8-ref bytes i))
                          (b1 (if (< (+ i 1) lim) (bytevector-u8-ref bytes (+ i 1)) 0))
                          (w (if big? (+ (* b0 256) b1) (+ b0 (* b1 256)))))
                     (loop (+ i 2) (cons w acc)))))))
          ((vector? bytes)
           (let ((lim (min max-bytes (vector-length bytes))))
             (let loop ((i 0) (acc '()))
               (if (>= i lim)
                   (reverse acc)
                   (let* ((b0 (mask-u8 (vector-ref bytes i)))
                          (b1 (if (< (+ i 1) lim) (mask-u8 (vector-ref bytes (+ i 1))) 0))
                          (w (if big? (+ (* b0 256) b1) (+ b0 (* b1 256)))))
                     (loop (+ i 2) (cons w acc)))))))
          ((list? bytes)
           (let loop ((cur bytes) (cnt 0) (acc '()))
             (if (or (null? cur) (>= cnt max-bytes))
                 (reverse acc)
                 (let* ((b0 (mask-u8 (car cur)))
                        (has1 (and (pair? (cdr cur)) (< (+ cnt 1) max-bytes)))
                        (b1 (if has1 (mask-u8 (cadr cur)) 0))
                        (w (if big? (+ (* b0 256) b1) (+ b0 (* b1 256))))
                        (nxt (if has1 (cddr cur) '())))
                   (loop nxt (+ cnt 2) (cons w acc))))))
          (else #f))))

    (define (circuit-mem-load-bytes! c id bytes . rest)
      (let ((n (circuit-find-node c id))
            (big? (mem-endian-big? rest)))
        (if (not (and n (eq? (node-kind n) 'RAM)))
            #f
            (let ((words (bytes->u16-words bytes big? *mem-size*)))
              (if words
                  (circuit-mem-load-words! c id words)
                  #f)))))

    (define (circuit-mem-dump-bytes c id . rest)
      (let ((n (circuit-find-node c id))
            (big? (mem-endian-big? rest)))
        (if (not (and n (eq? (node-kind n) 'RAM)))
            #f
            (let* ((words (mem-state-words (ensure-mem-state! n)))
                   (bv (make-bytevector (* *mem-size* 2) 0)))
              (let loop ((i 0))
                (when (< i *mem-size*)
                  (let* ((w (mask-u16 (vector-ref words i)))
                         (lo (modulo w 256))
                         (hi (quotient w 256))
                         (off (* i 2)))
                    (if big?
                        (begin
                          (bytevector-u8-set! bv off hi)
                          (bytevector-u8-set! bv (+ off 1) lo))
                        (begin
                          (bytevector-u8-set! bv off lo)
                          (bytevector-u8-set! bv (+ off 1) hi))))
                  (loop (+ i 1))))
              bv))))

    (define (hex-digit-val ch)
      (let ((c (char->integer ch)))
        (cond ((and (>= c 48) (<= c 57)) (- c 48))
              ((and (>= c 65) (<= c 70)) (+ 10 (- c 65)))
              ((and (>= c 97) (<= c 102)) (+ 10 (- c 97)))
              (else #f))))

    (define (parse-digits-radix str start radix)
      (let ((len (string-length str)))
        (let loop ((i start) (acc 0) (seen? #f))
          (if (>= i len)
              (if seen? (mask-u16 acc) #f)
              (let ((ch (string-ref str i)))
                (if (char=? ch #\_)
                    (loop (+ i 1) acc seen?)
                    (let ((d (hex-digit-val ch)))
                      (if (and d (< d radix))
                          (loop (+ i 1) (+ (* acc radix) d) #t)
                          #f))))))))

    (define (only-bin-chars? str start)
      (let ((len (string-length str)))
        (let loop ((i start) (cnt 0))
          (if (>= i len)
              (cons #t cnt)
              (let ((ch (string-ref str i)))
                (cond ((char=? ch #\_) (loop (+ i 1) cnt))
                      ((or (char=? ch #\0) (char=? ch #\1)) (loop (+ i 1) (+ cnt 1)))
                      (else (cons #f cnt))))))))

    (define (parse-mem-word-token tok)
      (let ((len (string-length tok)))
        (if (= len 0)
            #f
            (cond
              ((and (>= len 2)
                    (char=? (string-ref tok 0) #\0)
                    (or (char=? (string-ref tok 1) #\x)
                        (char=? (string-ref tok 1) #\X)))
               (parse-digits-radix tok 2 16))
              ((and (>= len 2)
                    (char=? (string-ref tok 0) #\0)
                    (or (char=? (string-ref tok 1) #\b)
                        (char=? (string-ref tok 1) #\B)))
               (parse-digits-radix tok 2 2))
              (else
               (let ((bin-info (only-bin-chars? tok 0)))
                 (if (and (car bin-info) (> (cdr bin-info) 4))
                     (parse-digits-radix tok 0 2)
                     (parse-digits-radix tok 0 16))))))))

    (define (tokenize-mem-string str)
      (let ((len (string-length str)))
        (let loop ((i 0) (cur '()) (acc '()) (in-comment? #f))
          (if (>= i len)
              (reverse (if (pair? cur)
                           (cons (list->string (reverse cur)) acc)
                           acc))
              (let* ((ch (string-ref str i))
                     (code (char->integer ch)))
                (cond
                  (in-comment?
                   (if (or (= code 10) (= code 13))
                       (loop (+ i 1) '() acc #f)
                       (loop (+ i 1) '() acc #t)))
                  ((or (char=? ch #\#) (char=? ch #\;))
                   (let ((next-acc (if (pair? cur)
                                       (cons (list->string (reverse cur)) acc)
                                       acc)))
                     (loop (+ i 1) '() next-acc #t)))
                  ((or (<= code 32) (char=? ch #\,))
                   (let ((next-acc (if (pair? cur)
                                       (cons (list->string (reverse cur)) acc)
                                       acc)))
                     (loop (+ i 1) '() next-acc #f)))
                  (else
                   (loop (+ i 1) (cons ch cur) acc #f))))))))

    (define (circuit-mem-load-binary-string! c id str)
      (let ((n (circuit-find-node c id)))
        (if (not (and n (eq? (node-kind n) 'RAM) (string? str)))
            #f
            (let ((tokens (tokenize-mem-string str)))
              (let loop ((ts tokens) (words '()))
                (if (null? ts)
                    (circuit-mem-load-words! c id (reverse words))
                    (let ((w (parse-mem-word-token (car ts))))
                      (if w
                          (loop (cdr ts) (cons w words))
                          #f))))))))

    (define (circuit-mem-set-read-only! c id ro?)
      (let ((n (circuit-find-node c id)))
        (if (and n (eq? (node-kind n) 'RAM))
            (begin
              (mem-state-set-read-only! (ensure-mem-state! n) (if ro? #t #f))
              #t)
            #f)))

    (define (circuit-mem-read-only? c id)
      (let ((n (circuit-find-node c id)))
        (if (and n (eq? (node-kind n) 'RAM))
            (if (mem-state-read-only? (ensure-mem-state! n)) #t #f)
            #f)))

    (define (circuit-mem-set-radix! c id radix)
      (let ((n (circuit-find-node c id)))
        (if (and n (eq? (node-kind n) 'RAM) (valid-radix? radix))
            (let ((nr (normalize-radix radix)))
              (mem-state-set-radix! (ensure-mem-state! n) nr)
              nr)
            #f)))

    (define (circuit-mem-radix c id)
      (let ((n (circuit-find-node c id)))
        (if (and n (eq? (node-kind n) 'RAM))
            (mem-state-radix (ensure-mem-state! n))
            'bin)))

    (define (pad-left-zero-string s width)
      (let ((len (string-length s)))
        (if (>= len width)
            (substring s (- len width) len)
            (string-append (make-string (- width len) #\0) s))))

    (define (upcase-ascii-string s)
      (let* ((len (string-length s))
             (out (make-string len)))
        (let loop ((i 0))
          (when (< i len)
            (let* ((ch (string-ref s i))
                   (code (char->integer ch)))
              (string-set! out i
                           (if (and (>= code 97) (<= code 122))
                               (integer->char (- code 32))
                               ch)))
            (loop (+ i 1))))
        out))

    (define (circuit-mem-format-word word radix)
      (let ((w (mask-u16 word))
            (r (normalize-radix radix)))
        (case r
          ((bin) (pad-left-zero-string (number->string w 2) 16))
          ((oct) (pad-left-zero-string (number->string w 8) 6))
          (else  (pad-left-zero-string (upcase-ascii-string (number->string w 16)) 4)))))

    ;; Compatibility aliases for ROM callers
    (define circuit-rom-size circuit-mem-size)
    (define circuit-rom-words circuit-mem-words)
    (define circuit-rom-read-word circuit-mem-read-word)
    (define circuit-rom-load-words! circuit-mem-load-words!)
    (define circuit-rom-load-bytes! circuit-mem-load-bytes!)
    (define circuit-rom-load-binary-string! circuit-mem-load-binary-string!)

    ;; ── Discrete Synchronous Tick Engine ──────────────────────────────────────

    (define (push-node-pipeline! n sampled)
      (let ((d (node-delay n)))
        (if (<= d 1)
            (begin
              (node-set-outputs! n sampled)
              (node-set-pipeline! n '()))
            (let* ((pipe (node-pipeline n))
                   (want (- d 1)))
              (if (= (length pipe) want)
                  (begin
                    (node-set-outputs! n (car pipe))
                    (node-set-pipeline! n (append (cdr pipe) (list sampled))))
                  (let ((padded (make-vec-copies want (node-outputs n))))
                    (node-set-outputs! n (car padded))
                    (node-set-pipeline! n (append (cdr padded) (list sampled)))))))))

    (define (push-wire-pipeline! w sampled-sig)
      (let ((d (wire-delay w)))
        (when (>= d 1)
          (let ((pipe (wire-pipeline w)))
            (if (= (length pipe) d)
                (let ((next-pipe (append (cdr pipe) (list sampled-sig))))
                  (wire-set-pipeline! w next-pipe)
                  (wire-set-signal! w (car next-pipe)))
                (let* ((padded (make-bool-list d (wire-signal w)))
                       (next-pipe (append (cdr padded) (list sampled-sig))))
                  (wire-set-pipeline! w next-pipe)
                  (wire-set-signal! w (car next-pipe))))))))

    (define (circuit-tick! c)
      (let* ((next-tick (+ (c-tick c) 1))
             (tbl (build-node-table c))
             ;; Phase 1: Sample RAM writes, delayed nodes, and delayed wires BEFORE outputs change
             (ram-writes
               (let loop ((ns (c-nodes c)) (acc '()))
                 (if (null? ns)
                     (reverse acc)
                     (let ((n (car ns)))
                       (if (eq? (node-kind n) 'RAM)
                           (let ((st (ensure-mem-state! n))
                                 (ins (node-inputs n)))
                             (if (and (not (mem-state-read-only? st))
                                      (ram-inputs-we? ins))
                                 (loop (cdr ns)
                                       (cons (list n
                                                   (ram-inputs-addr ins)
                                                   (ram-inputs-data-in ins))
                                             acc))
                                 (loop (cdr ns) acc)))
                           (loop (cdr ns) acc))))))
             (node-samples
               (let loop ((ns (c-nodes c)) (acc '()))
                 (if (null? ns)
                     (reverse acc)
                     (let* ((n (car ns))
                            (k (node-kind n))
                            (d (node-delay n)))
                       (if (and (>= d 1) (not (eq? k 'OUTPUT)) (not (eq? k 'CLOCK)))
                           (loop (cdr ns)
                                 (cons (cons n (eval-node-comb k (node-inputs n) (node-state n)
                                                               next-tick (node-clock-period n)))
                                       acc))
                           (loop (cdr ns) acc))))))
             (wire-samples
               (let loop ((ws (c-wires c)) (acc '()))
                 (if (null? ws)
                     (reverse acc)
                     (let ((w (car ws)))
                       (if (>= (wire-delay w) 1)
                           (let* ((src (table-ref-node tbl (wire-from-node w)))
                                  (fp (wire-from-pin w))
                                  (sig (and src
                                            (>= fp 0)
                                            (< fp (vector-length (node-outputs src)))
                                            (vector-ref (node-outputs src) fp))))
                             (loop (cdr ws) (cons (cons w (if sig #t #f)) acc)))
                           (loop (cdr ws) acc)))))))
        ;; Phase 2: Advance tick count and commit sampled writes & pipelines
        (c-set-tick! c next-tick)
        (for-each
          (lambda (n)
            (when (eq? (node-kind n) 'CLOCK)
              (let ((lvl (vector (clock-level next-tick (node-clock-period n)))))
                (if (= (node-delay n) 0)
                    (node-set-outputs! n lvl)
                    (push-node-pipeline! n lvl)))))
          (c-nodes c))
        (for-each (lambda (entry) (push-node-pipeline! (car entry) (cdr entry))) node-samples)
        (for-each (lambda (entry) (push-wire-pipeline! (car entry) (cdr entry))) wire-samples)
        (for-each
          (lambda (wr)
            (let* ((n (list-ref wr 0))
                   (addr (list-ref wr 1))
                   (word (list-ref wr 2))
                   (st (ensure-mem-state! n)))
              (vector-set! (mem-state-words st) addr (mask-u16 word))))
          ram-writes)
        ;; Phase 3: Zero-delay combinational settling
        (propagate-zero-delay-with-table! c tbl)
        next-tick))

    (define (circuit-tick-n! c n)
      (let loop ((i 0))
        (if (< i n)
            (begin
              (circuit-tick! c)
              (loop (+ i 1)))
            (c-tick c))))

    (define (circuit-has-clock? c)
      (let loop ((ns (c-nodes c)))
        (cond ((null? ns) #f)
              ((eq? (node-kind (car ns)) 'CLOCK) #t)
              (else (loop (cdr ns))))))

    (define (dynamic-state-snapshot c)
      (cons
        (map (lambda (n)
               (list (node-id n)
                     (if (eq? (node-kind n) 'RAM)
                         (vector-copy (mem-state-words (ensure-mem-state! n)))
                         (node-state n))
                     (vector-copy (node-inputs n))
                     (vector-copy (node-outputs n))
                     (map vector-copy (node-pipeline n))))
             (c-nodes c))
        (map (lambda (w)
               (list (wire-id w)
                     (wire-signal w)
                     (list-copy (wire-pipeline w))))
             (c-wires c))))

    (define (circuit-settle! c . rest)
      (let ((max-ticks (if (pair? rest) (car rest) 128))
            (has-clock (circuit-has-clock? c)))
        (let loop ((steps 0))
          (if (>= steps max-ticks)
              #f
              (let ((before (dynamic-state-snapshot c)))
                (circuit-tick! c)
                (let ((after (dynamic-state-snapshot c)))
                  (if (and (equal? before after)
                           (not has-clock)
                           (not (c-osc c)))
                      #t
                      (loop (+ steps 1)))))))))

    ;; ── Serialization ─────────────────────────────────────────────────────────

    (define (bool-vec->list v)
      (vector->list v))

    (define (list->bool-vec xs expected-len)
      (let ((v (make-vector expected-len #f)))
        (let loop ((cur xs) (i 0))
          (when (and (pair? cur) (< i expected-len))
            (vector-set! v i (if (car cur) #t #f))
            (loop (cdr cur) (+ i 1))))
        v))

    (define (mem-vec->trimmed-list v)
      (if (not (vector? v))
          '()
          (let* ((len (min *mem-size* (vector-length v)))
                 (last-nz
                   (let loop ((i (- len 1)))
                     (cond ((< i 0) -1)
                           ((not (= (mask-u16 (vector-ref v i)) 0)) i)
                           (else (loop (- i 1)))))))
            (let loop ((i 0) (acc '()))
              (if (> i last-nz)
                  (reverse acc)
                  (loop (+ i 1) (cons (mask-u16 (vector-ref v i)) acc)))))))

    (define (circuit->sexp c)
      (list 'simplogic-circuit
            (list 'version 1)
            (list 'tick (c-tick c))
            (list 'next-id (c-next-id c))
            (cons 'nodes
                  (map (lambda (n)
                         (list 'node
                               (list 'id (node-id n))
                               (list 'kind (node-kind n))
                               (list 'x (node-x n))
                               (list 'y (node-y n))
                               (list 'label (node-label n))
                               (list 'delay (node-delay n))
                               (list 'clock-period (node-clock-period n))
                               (list 'state (if (eq? (node-kind n) 'RAM)
                                                (let ((st (ensure-mem-state! n)))
                                                  (list 'mem
                                                        (mem-vec->trimmed-list (mem-state-words st))
                                                        (mem-state-read-only? st)
                                                        (mem-state-radix st)))
                                                (node-state n)))
                               (list 'inputs (bool-vec->list (node-inputs n)))
                               (list 'outputs (bool-vec->list (node-outputs n)))
                               (list 'pipeline (map bool-vec->list (node-pipeline n)))))
                       (c-nodes c)))
            (cons 'wires
                  (map (lambda (w)
                         (list 'wire
                               (list 'id (wire-id w))
                               (list 'from-node (wire-from-node w))
                               (list 'from-pin (wire-from-pin w))
                               (list 'to-node (wire-to-node w))
                               (list 'to-pin (wire-to-pin w))
                               (list 'delay (wire-delay w))
                               (list 'signal (wire-signal w))
                               (list 'pipeline (list-copy (wire-pipeline w)))
                               (list 'points (copy-points (wire-points w)))))
                       (c-wires c)))))

    (define (sexp-field alist key default)
      (let ((p (assq key alist)))
        (if (and p (pair? (cdr p))) (cadr p) default)))

    (define (sexp-tail alist key default)
      (let ((p (assq key alist)))
        (if p (cdr p) default)))

    (define (restore-circuit-from-sexp! c sexp)
      (if (not (and (pair? sexp) (eq? (car sexp) 'simplogic-circuit)))
          #f
          (let* ((fields (cdr sexp))
                 (tick (clamp-nonneg-int (sexp-field fields 'tick 0)))
                 (next-id (clamp-pos-int (sexp-field fields 'next-id 1)))
                 (raw-nodes (sexp-tail fields 'nodes '()))
                 (raw-wires (sexp-tail fields 'wires '()))
                 (max-id 0)
                 (nodes
                   (let loop ((xs raw-nodes) (acc '()))
                     (if (null? xs)
                         (reverse acc)
                         (let ((entry (car xs)))
                           (if (and (pair? entry) (eq? (car entry) 'node))
                               (let* ((nf (cdr entry))
                                      (id (sexp-field nf 'id 0))
                                      (raw-kind (sexp-field nf 'kind 'INPUT))
                                      (kind (if (eq? raw-kind 'ROM) 'RAM raw-kind)))
                                 (if (not (node-kind-valid? kind))
                                     (loop (cdr xs) acc)
                                     (let* ((x (exact->inexact-or-num (sexp-field nf 'x 0.0)))
                                            (y (exact->inexact-or-num (sexp-field nf 'y 0.0)))
                                            (lbl (let ((l (sexp-field nf 'label #f)))
                                                   (if (string? l) l (node-kind-default-label kind))))
                                            (d (clamp-nonneg-int (sexp-field nf 'delay (node-kind-default-delay kind))))
                                            (cp (clamp-pos-int (sexp-field nf 'clock-period 4)))
                                            (raw-st (sexp-field nf 'state #f))
                                            (st (if (eq? kind 'RAM)
                                                    (cond
                                                      ((and (pair? raw-st)
                                                            (eq? (car raw-st) 'mem)
                                                            (>= (length raw-st) 4))
                                                       (make-mem-state (list-ref raw-st 1)
                                                                       (list-ref raw-st 2)
                                                                       (list-ref raw-st 3)))
                                                      ((or (list? raw-st) (vector? raw-st))
                                                       (make-mem-state raw-st (eq? raw-kind 'ROM) 'bin))
                                                      (else
                                                       (make-mem-state (make-mem-words) (eq? raw-kind 'ROM) 'bin)))
                                                    (if raw-st #t #f)))
                                            (in-cnt (node-kind-input-count kind))
                                            (out-cnt (node-kind-output-count kind))
                                            (ins (list->bool-vec (sexp-field nf 'inputs '()) in-cnt))
                                            (outs (list->bool-vec (sexp-field nf 'outputs '()) out-cnt))
                                            (want-pipe (if (> d 1) (- d 1) 0))
                                            (raw-pipe (map (lambda (pl) (list->bool-vec pl out-cnt))
                                                           (sexp-field nf 'pipeline '())))
                                            (pipe (cond ((= want-pipe 0) '())
                                                        ((>= (length raw-pipe) want-pipe)
                                                         (list-tail-n raw-pipe (- (length raw-pipe) want-pipe)))
                                                        (else (append (make-vec-copies (- want-pipe (length raw-pipe)) outs)
                                                                      raw-pipe)))))
                                       (when (> id max-id) (set! max-id id))
                                       (loop (cdr xs)
                                             (cons (vector 'simplogic-node
                                                           id kind x y lbl d cp st ins outs pipe)
                                                   acc)))))
                               (loop (cdr xs) acc))))))
                 (wires
                   (let loop ((xs raw-wires) (acc '()))
                     (if (null? xs)
                         (reverse acc)
                         (let ((entry (car xs)))
                           (if (and (pair? entry) (eq? (car entry) 'wire))
                               (let* ((wf (cdr entry))
                                      (id (sexp-field wf 'id 0))
                                      (fn (sexp-field wf 'from-node 0))
                                      (fp (sexp-field wf 'from-pin 0))
                                      (tn (sexp-field wf 'to-node 0))
                                      (tp (sexp-field wf 'to-pin 0))
                                      (d (clamp-nonneg-int (sexp-field wf 'delay 0)))
                                      (sig (if (sexp-field wf 'signal #f) #t #f))
                                      (raw-pipe (map (lambda (b) (if b #t #f))
                                                     (sexp-field wf 'pipeline '())))
                                      (pipe (cond ((= d 0) '())
                                                  ((>= (length raw-pipe) d)
                                                   (list-tail-n raw-pipe (- (length raw-pipe) d)))
                                                  (else (append (make-bool-list (- d (length raw-pipe)) sig)
                                                                raw-pipe))))
                                      (pts (let ((rp (sexp-field wf 'points '())))
                                             (if (list? rp) (copy-points rp) '()))))
                                 (when (> id max-id) (set! max-id id))
                                 (loop (cdr xs)
                                       (cons (vector 'simplogic-wire id fn fp tn tp d sig pipe pts)
                                             acc)))
                               (loop (cdr xs) acc)))))))
            (c-set-nodes! c nodes)
            (c-set-wires! c wires)
            (c-set-tick! c tick)
            (c-set-next-id! c (max next-id (+ max-id 1)))
            (propagate-zero-delay! c)
            #t)))

    (define (sexp->circuit sexp)
      (let ((c (make-circuit)))
        (if (restore-circuit-from-sexp! c sexp)
            c
            #f)))

    (define (circuit->string c)
      (let ((p (open-output-string)))
        (write (circuit->sexp c) p)
        (get-output-string p)))

    ;; ── DRON Serialization & Pure R7RS Parser ────────────────────────────────

    (define *hex-lower* "0123456789abcdef")

    (define (dron-write-escaped-string p str)
      (write-char #\" p)
      (let ((len (string-length str)))
        (let loop ((i 0))
          (when (< i len)
            (let* ((ch (string-ref str i))
                   (code (char->integer ch)))
              (cond
                ((char=? ch #\") (write-string "\\\"" p))
                ((char=? ch #\\) (write-string "\\\\" p))
                ((= code 10) (write-string "\\n" p))
                ((= code 13) (write-string "\\r" p))
                ((= code 9)  (write-string "\\t" p))
                ((= code 0)  (write-string "\\0" p))
                ((or (< code 32) (= code 127))
                 (write-string "\\x" p)
                 (write-char (string-ref *hex-lower* (quotient code 16)) p)
                 (write-char (string-ref *hex-lower* (modulo code 16)) p))
                (else (write-char ch p))))
            (loop (+ i 1)))))
      (write-char #\" p))

    (define (dron-format-float val)
      (let* ((num (if (number? val) (inexact val) 0.0))
             (raw (number->string num))
             (len (string-length raw))
             (finite?
               (and (> len 0)
                    (let loop ((i 0))
                      (if (>= i len)
                          #t
                          (let ((ch (string-ref raw i)))
                            (if (or (char=? ch #\n) (char=? ch #\N)
                                    (char=? ch #\i) (char=? ch #\I))
                                #f
                                (loop (+ i 1)))))))))
        (if (not finite?)
            "0.0"
            (cond
              ((char=? (string-ref raw (- len 1)) #\.)
               (string-append raw "0"))
              ((let has-dot-or-e ((i 0))
                 (if (>= i len)
                     #f
                     (let ((ch (string-ref raw i)))
                       (or (char=? ch #\.) (char=? ch #\e) (char=? ch #\E)
                           (has-dot-or-e (+ i 1))))))
               raw)
              (else (string-append raw ".0"))))))

    (define (dron-write-byte-hex p b)
      (let ((v (modulo b 256)))
        (write-char (string-ref *hex-lower* (quotient v 16)) p)
        (write-char (string-ref *hex-lower* (modulo v 16)) p)))

    (define (dron-write-mem-bytes-literal p st)
      (let ((words (mem-vec->trimmed-list (mem-state-words st))))
        (write-string "#x\"" p)
        (for-each
          (lambda (w)
            (dron-write-byte-hex p (modulo w 256))
            (dron-write-byte-hex p (quotient w 256)))
          words)
        (write-char #\" p)))

    (define (dron-write-bool-list p xs)
      (write-char #\( p)
      (let loop ((cur xs) (first? #t))
        (when (pair? cur)
          (unless first? (write-char #\space p))
          (write-string (if (car cur) "#t" "#f") p)
          (loop (cdr cur) #f)))
      (write-char #\) p))

    (define (dron-write-points p pts)
      (write-char #\( p)
      (let loop ((cur pts) (first? #t))
        (when (pair? cur)
          (unless first? (write-char #\space p))
          (let ((pt (car cur)))
            (write-char #\( p)
            (write-string (dron-format-float (car pt)) p)
            (write-char #\space p)
            (write-string (dron-format-float (cdr pt)) p)
            (write-char #\) p))
          (loop (cdr cur) #f)))
      (write-char #\) p))

    (define (circuit->dron-string c . rest)
      (let ((name (if (and (pair? rest) (string? (car rest))) (car rest) "sheet"))
            (p (open-output-string)))
        (write-string "^simplogic/sheet {\n" p)
        (write-string "  :version 1\n" p)
        (write-string "  :name " p)
        (dron-write-escaped-string p name)
        (write-string "\n" p)
        (write-string "  :tick " p)
        (write-string (number->string (to-exact-int (c-tick c))) p)
        (write-string "\n" p)
        (write-string "  :next-id " p)
        (write-string (number->string (to-exact-int (c-next-id c))) p)
        (write-string "\n" p)
        (write-string "  :nodes (\n" p)
        (for-each
          (lambda (n)
            (let ((k (node-kind n)))
              (write-string "    { :id " p)
              (write-string (number->string (to-exact-int (node-id n))) p)
              (write-string " :kind :" p)
              (write-string (symbol->string k) p)
              (write-string " :x " p)
              (write-string (dron-format-float (node-x n)) p)
              (write-string " :y " p)
              (write-string (dron-format-float (node-y n)) p)
              (write-string " :label " p)
              (dron-write-escaped-string p (node-label n))
              (write-string " :delay " p)
              (write-string (number->string (to-exact-int (node-delay n))) p)
              (write-string " :clock-period " p)
              (write-string (number->string (to-exact-int (node-clock-period n))) p)
              (if (eq? k 'RAM)
                  (let ((st (ensure-mem-state! n)))
                    (write-string " :state #f :read-only " p)
                    (write-string (if (mem-state-read-only? st) "#t" "#f") p)
                    (write-string " :radix :" p)
                    (write-string (symbol->string (mem-state-radix st)) p)
                    (write-string " :mem " p)
                    (dron-write-mem-bytes-literal p st))
                  (begin
                    (write-string " :state " p)
                    (write-string (if (node-state n) "#t" "#f") p)))
              (write-string " :inputs " p)
              (dron-write-bool-list p (bool-vec->list (node-inputs n)))
              (write-string " :outputs " p)
              (dron-write-bool-list p (bool-vec->list (node-outputs n)))
              (write-string " :pipeline (" p)
              (let loop-pipe ((ps (node-pipeline n)) (first? #t))
                (when (pair? ps)
                  (unless first? (write-char #\space p))
                  (dron-write-bool-list p (bool-vec->list (car ps)))
                  (loop-pipe (cdr ps) #f)))
              (write-string ") }\n" p)))
          (c-nodes c))
        (write-string "  )\n" p)
        (write-string "  :wires (\n" p)
        (for-each
          (lambda (w)
            (write-string "    { :id " p)
            (write-string (number->string (to-exact-int (wire-id w))) p)
            (write-string " :from-node " p)
            (write-string (number->string (to-exact-int (wire-from-node w))) p)
            (write-string " :from-pin " p)
            (write-string (number->string (to-exact-int (wire-from-pin w))) p)
            (write-string " :to-node " p)
            (write-string (number->string (to-exact-int (wire-to-node w))) p)
            (write-string " :to-pin " p)
            (write-string (number->string (to-exact-int (wire-to-pin w))) p)
            (write-string " :delay " p)
            (write-string (number->string (to-exact-int (wire-delay w))) p)
            (write-string " :signal " p)
            (write-string (if (wire-signal w) "#t" "#f") p)
            (write-string " :pipeline " p)
            (dron-write-bool-list p (wire-pipeline w))
            (write-string " :points " p)
            (dron-write-points p (wire-points w))
            (write-string " }\n" p))
          (c-wires c))
        (write-string "  )\n" p)
        (write-string "}\n" p)
        (get-output-string p)))

    ;; Pure R7RS DRON parser
    (define (dron-delim-char? ch)
      (let ((c (char->integer ch)))
        (or (<= c 32)
            (char=? ch #\() (char=? ch #\))
            (char=? ch #\[) (char=? ch #\])
            (char=? ch #\{) (char=? ch #\})
            (char=? ch #\") (char=? ch #\;))))

    (define (dron-ident-start-char? ch)
      (let ((c (char->integer ch)))
        (and (not (dron-delim-char? ch))
             (not (= c 127))
             (not (char=? ch #\:))
             (not (char=? ch #\@))
             (not (char=? ch #\^))
             (not (char=? ch #\#)))))

    (define (dron-ident-cont-char? ch)
      (let ((c (char->integer ch)))
        (and (not (dron-delim-char? ch))
             (not (= c 127)))))

    (define (dron-digit-char? ch)
      (let ((c (char->integer ch)))
        (and (>= c 48) (<= c 57))))

    (define (dron-p-pos p) (vector-ref p 2))
    (define (dron-p-len p) (vector-ref p 1))
    (define (dron-p-str p) (vector-ref p 0))
    (define (dron-p-set-pos! p v) (vector-set! p 2 v))

    (define (dron-p-peek p)
      (if (< (dron-p-pos p) (dron-p-len p))
          (string-ref (dron-p-str p) (dron-p-pos p))
          #f))

    (define (dron-p-peek-at p off)
      (let ((idx (+ (dron-p-pos p) off)))
        (if (< idx (dron-p-len p))
            (string-ref (dron-p-str p) idx)
            #f)))

    (define (dron-p-advance! p)
      (dron-p-set-pos! p (+ (dron-p-pos p) 1)))

    (define (dron-p-skip-ws! p)
      (let loop ()
        (let ((ch (dron-p-peek p)))
          (when ch
            (let ((c (char->integer ch)))
              (cond
                ((or (= c 32) (= c 9) (= c 13) (= c 10))
                 (dron-p-advance! p)
                 (loop))
                ((char=? ch #\;)
                 (let skip-line ()
                   (let ((c2 (dron-p-peek p)))
                     (when c2
                       (dron-p-advance! p)
                       (unless (= (char->integer c2) 10)
                         (skip-line)))))
                 (loop))))))))

    (define (dron-p-read-ident! p)
      (let ((first (dron-p-peek p)))
        (unless (and first (dron-ident-start-char? first))
          (error "dron: expected identifier"))
        (let ((start (dron-p-pos p)))
          (let loop ()
            (let ((ch (dron-p-peek p)))
              (when (and ch (dron-ident-cont-char? ch))
                (dron-p-advance! p)
                (loop))))
          (substring (dron-p-str p) start (dron-p-pos p)))))

    (define (dron-p-read-string! p)
      (dron-p-advance! p) ;; consume '"'
      (let ((out (open-output-string)))
        (let loop ()
          (let ((ch (dron-p-peek p)))
            (unless ch (error "dron: unterminated string"))
            (let ((c (char->integer ch)))
              (cond
                ((char=? ch #\")
                 (dron-p-advance! p)
                 (get-output-string out))
                ((< c 32)
                 (error "dron: control char in string"))
                ((char=? ch #\\)
                 (dron-p-advance! p)
                 (let ((esc (dron-p-peek p)))
                   (unless esc (error "dron: unterminated escape"))
                   (dron-p-advance! p)
                   (case esc
                     ((#\") (write-char #\" out))
                     ((#\\) (write-char #\\ out))
                     ((#\n) (write-char #\newline out))
                     ((#\r) (write-char #\return out))
                     ((#\t) (write-char #\tab out))
                     ((#\0) (write-char (integer->char 0) out))
                     ((#\x)
                      (let ((h1 (dron-p-peek p))
                            (h2 (dron-p-peek-at p 1)))
                        (unless (and h1 h2) (error "dron: incomplete \\x escape"))
                        (let ((hi (hex-digit-val h1))
                              (lo (hex-digit-val h2)))
                          (unless (and hi lo) (error "dron: invalid \\x escape"))
                          (dron-p-advance! p)
                          (dron-p-advance! p)
                          (write-char (integer->char (+ (* hi 16) lo)) out))))
                     (else (error "dron: unknown escape" esc))))
                 (loop))
                (else
                 (dron-p-advance! p)
                 (write-char ch out)
                 (loop))))))))

    (define (dron-p-read-bytes! p)
      (dron-p-advance! p) ;; '#'
      (dron-p-advance! p) ;; 'x'
      (dron-p-advance! p) ;; '"'
      (let loop ((acc '()))
        (let ((ch (dron-p-peek p)))
          (unless ch (error "dron: unterminated #x literal"))
          (if (char=? ch #\")
              (begin
                (dron-p-advance! p)
                (let* ((bytes (reverse acc))
                       (len (length bytes))
                       (bv (make-bytevector len 0)))
                  (let fill ((xs bytes) (i 0))
                    (when (pair? xs)
                      (bytevector-u8-set! bv i (car xs))
                      (fill (cdr xs) (+ i 1))))
                  bv))
              (let ((hi (hex-digit-val ch)))
                (unless hi (error "dron: invalid hex in #x"))
                (dron-p-advance! p)
                (let ((ch2 (dron-p-peek p)))
                  (when (or (not ch2) (char=? ch2 #\"))
                    (error "dron: odd hex digits in #x"))
                  (let ((lo (hex-digit-val ch2)))
                    (unless lo (error "dron: invalid hex in #x"))
                    (dron-p-advance! p)
                    (loop (cons (+ (* hi 16) lo) acc)))))))))

    (define (dron-parse-number-token tok)
      (let* ((len (string-length tok))
             (neg? (and (> len 0) (char=? (string-ref tok 0) #\-)))
             (start (if (and (> len 0)
                             (or (char=? (string-ref tok 0) #\-)
                                 (char=? (string-ref tok 0) #\+)))
                        1
                        0)))
        (if (and (< (+ start 1) len)
                 (char=? (string-ref tok start) #\0)
                 (or (char=? (string-ref tok (+ start 1)) #\x)
                     (char=? (string-ref tok (+ start 1)) #\X)))
            (let ((hstart (+ start 2)))
              (when (>= hstart len) (error "dron: empty hex int"))
              (let loop ((i hstart) (acc 0))
                (if (>= i len)
                    (if neg? (- acc) acc)
                    (let ((d (hex-digit-val (string-ref tok i))))
                      (unless d (error "dron: bad hex digit"))
                      (loop (+ i 1) (+ (* acc 16) d))))))
            (let ((i start) (has-dot #f) (has-exp #f))
              (let loop ((idx i))
                (if (and (< idx len) (dron-digit-char? (string-ref tok idx)))
                    (loop (+ idx 1))
                    (set! i idx)))
              (when (= i start) (error "dron: bad number"))
              (when (and (< i len) (char=? (string-ref tok i) #\.))
                (set! has-dot #t)
                (set! i (+ i 1))
                (let ((fstart i))
                  (let loop ()
                    (when (and (< i len) (dron-digit-char? (string-ref tok i)))
                      (set! i (+ i 1))
                      (loop)))
                  (when (= i fstart) (error "dron: bad float fraction"))))
              (when (and (< i len) (or (char=? (string-ref tok i) #\e)
                                       (char=? (string-ref tok i) #\E)))
                (set! has-exp #t)
                (set! i (+ i 1))
                (when (and (< i len) (or (char=? (string-ref tok i) #\+)
                                         (char=? (string-ref tok i) #\-)))
                  (set! i (+ i 1)))
                (let ((estart i))
                  (let loop ()
                    (when (and (< i len) (dron-digit-char? (string-ref tok i)))
                      (set! i (+ i 1))
                      (loop)))
                  (when (= i estart) (error "dron: bad float exponent"))))
              (unless (= i len) (error "dron: trailing chars in number"))
              (let ((num (string->number tok)))
                (unless (and num (real? num)) (error "dron: number parse failed"))
                (if (or has-dot has-exp) (inexact num) num))))))

    (define (dron-p-read-value! p depth)
      (when (> depth 128) (error "dron: depth exceeded"))
      (dron-p-skip-ws! p)
      (let ((ch (dron-p-peek p)))
        (unless ch (error "dron: unexpected eof"))
        (cond
          ((char=? ch #\")
           (dron-p-read-string! p))
          ((char=? ch #\#)
           (let ((c1 (dron-p-peek-at p 1))
                 (c2 (dron-p-peek-at p 2)))
             (cond
               ((and c1 c2 (char=? c1 #\x) (char=? c2 #\"))
                (dron-p-read-bytes! p))
               ((and c1 (or (char=? c1 #\t) (char=? c1 #\f))
                     (or (not c2) (dron-delim-char? c2)))
                (dron-p-advance! p)
                (dron-p-advance! p)
                (char=? c1 #\t))
               ((and c1 (dron-ident-start-char? c1))
                (dron-p-advance! p)
                (let* ((tag (dron-p-read-ident! p))
                       (inner (dron-p-read-value! p (+ depth 1))))
                  (vector 'dron-tag tag inner)))
               (else (error "dron: invalid # token")))))
          ((or (char=? ch #\() (char=? ch #\[))
           (let ((close (if (char=? ch #\() #\) #\])))
             (dron-p-advance! p)
             (let loop ((acc '()))
               (dron-p-skip-ws! p)
               (let ((c (dron-p-peek p)))
                 (unless c (error "dron: unterminated list"))
                 (if (char=? c close)
                     (begin
                       (dron-p-advance! p)
                       (reverse acc))
                     (loop (cons (dron-p-read-value! p (+ depth 1)) acc)))))))
          ((char=? ch #\{)
           (dron-p-advance! p)
           (let loop ((acc '()))
             (dron-p-skip-ws! p)
             (let ((c (dron-p-peek p)))
               (unless c (error "dron: unterminated map"))
               (if (char=? c #\})
                   (begin
                     (dron-p-advance! p)
                     (vector 'dron-map (reverse acc)))
                   (let ((k (dron-p-read-value! p (+ depth 1))))
                     (dron-p-skip-ws! p)
                     (let ((c2 (dron-p-peek p)))
                       (unless c2 (error "dron: unterminated map"))
                       (when (char=? c2 #\}) (error "dron: odd number of forms in map"))
                       (let ((v (dron-p-read-value! p (+ depth 1))))
                         (loop (cons (cons k v) acc)))))))))
          ((or (char=? ch #\)) (char=? ch #\]) (char=? ch #\}))
           (error "dron: unexpected closing delimiter" ch))
          ((or (char=? ch #\:) (char=? ch #\@) (char=? ch #\^))
           (dron-p-advance! p)
           (let ((name (dron-p-read-ident! p)))
             (cond
               ((char=? ch #\:) (vector 'dron-kw name))
               ((char=? ch #\@) (vector 'dron-ref name))
               (else
                (let ((inner (dron-p-read-value! p (+ depth 1))))
                  (vector 'dron-tag name inner))))))
          ((or (dron-digit-char? ch)
               (and (or (char=? ch #\-) (char=? ch #\+))
                    (let ((c1 (dron-p-peek-at p 1)))
                      (and c1 (dron-digit-char? c1)))))
           (let ((start (dron-p-pos p)))
             (let loop ()
               (let ((c (dron-p-peek p)))
                 (when (and c (not (dron-delim-char? c)))
                   (dron-p-advance! p)
                   (loop))))
             (dron-parse-number-token (substring (dron-p-str p) start (dron-p-pos p)))))
          ((dron-ident-start-char? ch)
           (let ((tok (dron-p-read-ident! p)))
             (if (string=? tok "nil")
                 'dron-nil
                 (vector 'dron-sym tok))))
          (else (error "dron: unexpected char" ch)))))

    (define (dron-parse-string str)
      (let* ((p (vector str (string-length str) 0))
             (val (dron-p-read-value! p 0)))
        (dron-p-skip-ws! p)
        (when (< (dron-p-pos p) (dron-p-len p))
          (error "dron: trailing input"))
        val))

    (define (dron-map? x)
      (and (vector? x) (= (vector-length x) 2) (eq? (vector-ref x 0) 'dron-map)))

    (define (dron-tag? x)
      (and (vector? x) (= (vector-length x) 3) (eq? (vector-ref x 0) 'dron-tag)))

    (define (dron-map-ref m kw-name default)
      (if (not (dron-map? m))
          default
          (let loop ((xs (vector-ref m 1)))
            (if (null? xs)
                default
                (let ((k (caar xs)))
                  (if (or (and (vector? k)
                               (eq? (vector-ref k 0) 'dron-kw)
                               (string=? (vector-ref k 1) kw-name))
                          (and (string? k) (string=? k kw-name))
                          (and (vector? k)
                               (eq? (vector-ref k 0) 'dron-sym)
                               (string=? (vector-ref k 1) kw-name)))
                      (cdar xs)
                      (loop (cdr xs))))))))

    (define (dron-as-bool v)
      (cond ((eq? v 'dron-nil) #f)
            (v #t)
            (else #f)))

    (define (dron-as-int v default)
      (if (number? v) (to-exact-int v) default))

    (define (dron-as-inexact v default)
      (if (number? v) (inexact v) default))

    (define (dron-as-symbol v default)
      (cond ((and (vector? v)
                  (or (eq? (vector-ref v 0) 'dron-kw)
                      (eq? (vector-ref v 0) 'dron-sym)))
             (string->symbol (vector-ref v 1)))
            ((string? v) (string->symbol v))
            ((symbol? v) v)
            (else default)))

    (define (dron-as-points raw)
      (if (not (list? raw))
          '()
          (let loop ((xs raw) (acc '()))
            (if (null? xs)
                (reverse acc)
                (let ((pt (car xs)))
                  (cond
                    ((and (list? pt) (>= (length pt) 2) (number? (car pt)) (number? (cadr pt)))
                     (loop (cdr xs) (cons (cons (inexact (car pt)) (inexact (cadr pt))) acc)))
                    ((and (pair? pt) (number? (car pt)) (number? (cdr pt)))
                     (loop (cdr xs) (cons (cons (inexact (car pt)) (inexact (cdr pt))) acc)))
                    (else (loop (cdr xs) acc))))))))

    (define (dron-decode-mem raw-mem)
      (cond
        ((bytevector? raw-mem)
         (coerce-mem-words (bytes->u16-words raw-mem #f *mem-size*)))
        ((or (list? raw-mem) (vector? raw-mem))
         (coerce-mem-words raw-mem))
        (else (make-mem-words))))

    (define (dron-string->circuit str)
      (if (not (string? str))
          #f
          (guard (err (#t #f))
            (let ((root (dron-parse-string str)))
              (if (not (and (dron-tag? root)
                            (string=? (vector-ref root 1) "simplogic/sheet")
                            (dron-map? (vector-ref root 2))))
                  #f
                  (let* ((m (vector-ref root 2))
                         (c (make-circuit))
                         (tick (clamp-nonneg-int (dron-as-int (dron-map-ref m "tick" 0) 0)))
                         (next-id (clamp-pos-int (dron-as-int (dron-map-ref m "next-id" 1) 1)))
                         (raw-nodes (let ((rn (dron-map-ref m "nodes" '())))
                                      (if (list? rn) rn '())))
                         (raw-wires (let ((rw (dron-map-ref m "wires" '())))
                                      (if (list? rw) rw '())))
                         (max-id 0)
                         (nodes
                           (let loop ((xs raw-nodes) (acc '()))
                             (if (null? xs)
                                 (reverse acc)
                                 (let ((nm (car xs)))
                                   (if (not (dron-map? nm))
                                       (loop (cdr xs) acc)
                                       (let* ((id (dron-as-int (dron-map-ref nm "id" 0) 0))
                                              (raw-kind (dron-as-symbol (dron-map-ref nm "kind" 'INPUT) 'INPUT))
                                              (kind (if (eq? raw-kind 'ROM) 'RAM raw-kind)))
                                         (if (not (node-kind-valid? kind))
                                             (loop (cdr xs) acc)
                                             (let* ((x (dron-as-inexact (dron-map-ref nm "x" 0.0) 0.0))
                                                    (y (dron-as-inexact (dron-map-ref nm "y" 0.0) 0.0))
                                                    (lbl (let ((l (dron-map-ref nm "label" #f)))
                                                           (if (string? l) l (node-kind-default-label kind))))
                                                    (d (clamp-nonneg-int
                                                         (dron-as-int (dron-map-ref nm "delay" (node-kind-default-delay kind))
                                                                      (node-kind-default-delay kind))))
                                                    (cp (clamp-pos-int
                                                          (dron-as-int (dron-map-ref nm "clock-period" 4) 4)))
                                                    (st (if (eq? kind 'RAM)
                                                            (let* ((ro? (dron-as-bool
                                                                          (dron-map-ref nm "read-only"
                                                                                        (if (eq? raw-kind 'ROM) #t #f))))
                                                                   (rad (normalize-radix
                                                                          (dron-as-symbol
                                                                            (dron-map-ref nm "radix" 'bin) 'bin)))
                                                                   (raw-mem (dron-map-ref nm "mem"
                                                                                          (dron-map-ref nm "state" #f)))
                                                                   (words (dron-decode-mem raw-mem)))
                                                              (make-mem-state words ro? rad))
                                                            (dron-as-bool (dron-map-ref nm "state" #f))))
                                                    (in-cnt (node-kind-input-count kind))
                                                    (out-cnt (node-kind-output-count kind))
                                                    (raw-ins (let ((ri (dron-map-ref nm "inputs" '())))
                                                               (if (list? ri) ri '())))
                                                    (raw-outs (let ((ro (dron-map-ref nm "outputs" '())))
                                                                (if (list? ro) ro '())))
                                                    (ins (list->bool-vec (map dron-as-bool raw-ins) in-cnt))
                                                    (outs (list->bool-vec (map dron-as-bool raw-outs) out-cnt))
                                                    (want-pipe (if (> d 1) (- d 1) 0))
                                                    (raw-pipe-list (let ((rp (dron-map-ref nm "pipeline" '())))
                                                                     (if (list? rp) rp '())))
                                                    (raw-pipe (map (lambda (pl)
                                                                     (list->bool-vec
                                                                       (map dron-as-bool (if (list? pl) pl '()))
                                                                       out-cnt))
                                                                   raw-pipe-list))
                                                    (pipe (cond ((= want-pipe 0) '())
                                                                ((>= (length raw-pipe) want-pipe)
                                                                 (list-tail-n raw-pipe (- (length raw-pipe) want-pipe)))
                                                                (else (append (make-vec-copies (- want-pipe (length raw-pipe)) outs)
                                                                              raw-pipe)))))
                                               (when (> id max-id) (set! max-id id))
                                               (loop (cdr xs)
                                                     (cons (vector 'simplogic-node
                                                                   id kind x y lbl d cp st ins outs pipe)
                                                           acc))))))))))
                         (wires
                           (let loop ((xs raw-wires) (acc '()))
                             (if (null? xs)
                                 (reverse acc)
                                 (let ((wm (car xs)))
                                   (if (not (dron-map? wm))
                                       (loop (cdr xs) acc)
                                       (let* ((id (dron-as-int (dron-map-ref wm "id" 0) 0))
                                              (fn (dron-as-int (dron-map-ref wm "from-node" 0) 0))
                                              (fp (dron-as-int (dron-map-ref wm "from-pin" 0) 0))
                                              (tn (dron-as-int (dron-map-ref wm "to-node" 0) 0))
                                              (tp (dron-as-int (dron-map-ref wm "to-pin" 0) 0))
                                              (d (clamp-nonneg-int (dron-as-int (dron-map-ref wm "delay" 0) 0)))
                                              (sig (dron-as-bool (dron-map-ref wm "signal" #f)))
                                              (raw-pipe (let ((rp (dron-map-ref wm "pipeline" '())))
                                                          (if (list? rp) (map dron-as-bool rp) '())))
                                              (pipe (cond ((= d 0) '())
                                                          ((>= (length raw-pipe) d)
                                                           (list-tail-n raw-pipe (- (length raw-pipe) d)))
                                                          (else (append (make-bool-list (- d (length raw-pipe)) sig)
                                                                        raw-pipe))))
                                              (pts (dron-as-points (dron-map-ref wm "points" '()))))
                                         (when (> id max-id) (set! max-id id))
                                         (loop (cdr xs)
                                               (cons (vector 'simplogic-wire id fn fp tn tp d sig pipe pts)
                                                     acc)))))))))
                    (c-set-nodes! c nodes)
                    (c-set-wires! c wires)
                    (c-set-tick! c tick)
                    (c-set-next-id! c (max next-id (+ max-id 1)))
                    (propagate-zero-delay! c)
                    c))))))

    (define (first-non-ws-char str)
      (let ((p (vector str (string-length str) 0)))
        (dron-p-skip-ws! p)
        (dron-p-peek p)))

    (define (string->circuit str)
      (if (not (string? str))
          #f
          (let ((ch (first-non-ws-char str)))
            (cond
              ((not ch) #f)
              ((or (char=? ch #\^) (char=? ch #\#) (char=? ch #\{))
               (dron-string->circuit str))
              ((char=? ch #\()
               (guard (err (#t #f))
                 (let* ((p (open-input-string str))
                        (datum (read p)))
                   (if (eof-object? datum)
                       #f
                       (sexp->circuit datum)))))
              (else #f)))))

    ;; ── Subset Extraction & Additive Part Merge ──────────────────────────────

    (define (clone-node-for-circuit n new-id nx ny)
      (let ((st (if (eq? (node-kind n) 'RAM)
                    (clone-mem-state (ensure-mem-state! n))
                    (if (node-state n) #t #f))))
        (vector 'simplogic-node
                new-id
                (node-kind n)
                (inexact nx)
                (inexact ny)
                (string-copy (node-label n))
                (node-delay n)
                (node-clock-period n)
                st
                (vector-copy (node-inputs n))
                (vector-copy (node-outputs n))
                (map vector-copy (node-pipeline n)))))

    (define (shift-points pts dx dy)
      (map (lambda (p) (cons (+ (inexact (car p)) dx)
                             (+ (inexact (cdr p)) dy)))
           pts))

    (define (circuit-extract-subset c node-ids . rest)
      (if (or (not (circuit? c)) (not (list? node-ids)) (null? node-ids))
          #f
          (let ((kept-nodes (filter-list (lambda (n) (and (memv (node-id n) node-ids) #t))
                                         (c-nodes c))))
            (if (null? kept-nodes)
                #f
                (let* ((_name (if (and (pair? rest) (string? (car rest))) (car rest) "part"))
                       (min-x (let loop ((ns (cdr kept-nodes)) (m (node-x (car kept-nodes))))
                                (if (null? ns) m (loop (cdr ns) (min m (node-x (car ns)))))))
                       (min-y (let loop ((ns (cdr kept-nodes)) (m (node-y (car kept-nodes))))
                                (if (null? ns) m (loop (cdr ns) (min m (node-y (car ns)))))))
                       (ox (preset-snap-20 (- min-x 40.0)))
                       (oy (preset-snap-20 (- min-y 40.0)))
                       (kept-ids (map node-id kept-nodes))
                       (sub (make-circuit))
                       (max-id 0)
                       (new-nodes
                         (map (lambda (n)
                                (let ((nid (node-id n)))
                                  (when (> nid max-id) (set! max-id nid))
                                  (clone-node-for-circuit n nid (- (node-x n) ox) (- (node-y n) oy))))
                              kept-nodes))
                       (find-new-node
                         (lambda (id)
                           (let loop ((xs new-nodes))
                             (cond ((null? xs) #f)
                                   ((= (node-id (car xs)) id) (car xs))
                                   (else (loop (cdr xs)))))))
                       (kept-wires
                         (filter-list (lambda (w)
                                        (and (memv (wire-from-node w) kept-ids)
                                             (memv (wire-to-node w) kept-ids)))
                                      (c-wires c)))
                       (new-wires
                         (map (lambda (w)
                                (let* ((wid (wire-id w))
                                       (fn (wire-from-node w))
                                       (fp (wire-from-pin w))
                                       (tn (wire-to-node w))
                                       (tp (wire-to-pin w))
                                       (pts (if (pair? (wire-points w))
                                                (shift-points (wire-points w) (- ox) (- oy))
                                                (let* ((sn (find-new-node fn))
                                                       (dn (find-new-node tn))
                                                       (p0 (preset-out-pin-world sn fp))
                                                       (p1 (preset-in-pin-world dn tp)))
                                                  (preset-route-ortho (car p0) (cdr p0) (car p1) (cdr p1))))))
                                  (when (> wid max-id) (set! max-id wid))
                                  (vector 'simplogic-wire
                                          wid fn fp tn tp
                                          (wire-delay w)
                                          (if (wire-signal w) #t #f)
                                          (list-copy (wire-pipeline w))
                                          pts)))
                              kept-wires)))
                  (c-set-nodes! sub new-nodes)
                  (c-set-wires! sub new-wires)
                  (c-set-tick! sub 0)
                  (c-set-next-id! sub (+ max-id 1))
                  (propagate-zero-delay! sub)
                  sub)))))

    (define (circuit-merge-into! target source offset-x offset-y)
      (if (or (not (circuit? target)) (not (circuit? source)))
          #f
          (let ((src-nodes (c-nodes source))
                (src-wires (c-wires source)))
            (if (null? src-nodes)
                '()
                (begin
                  (circuit-push-undo! target)
                  (let* ((dx (preset-snap-20 offset-x))
                         (dy (preset-snap-20 offset-y))
                         (id-map '())
                         (new-nodes
                           (map (lambda (n)
                                  (let* ((old-id (node-id n))
                                         (new-id (alloc-id! target))
                                         (nn (clone-node-for-circuit
                                               n new-id
                                               (+ (node-x n) dx)
                                               (+ (node-y n) dy))))
                                    (set! id-map (cons (cons old-id nn) id-map))
                                    nn))
                                src-nodes))
                         (new-wires
                           (let loop ((ws src-wires) (acc '()))
                             (if (null? ws)
                                 (reverse acc)
                                 (let* ((w (car ws))
                                        (src-entry (assv (wire-from-node w) id-map))
                                        (dst-entry (assv (wire-to-node w) id-map)))
                                   (if (and src-entry dst-entry)
                                       (let* ((sn (cdr src-entry))
                                              (dn (cdr dst-entry))
                                              (fp (wire-from-pin w))
                                              (tp (wire-to-pin w))
                                              (wid (alloc-id! target))
                                              (pts (if (pair? (wire-points w))
                                                       (shift-points (wire-points w) dx dy)
                                                       (let ((p0 (preset-out-pin-world sn fp))
                                                             (p1 (preset-in-pin-world dn tp)))
                                                         (preset-route-ortho (car p0) (cdr p0) (car p1) (cdr p1))))))
                                         (loop (cdr ws)
                                               (cons (vector 'simplogic-wire
                                                             wid
                                                             (node-id sn) fp
                                                             (node-id dn) tp
                                                             (wire-delay w)
                                                             (if (wire-signal w) #t #f)
                                                             (list-copy (wire-pipeline w))
                                                             pts)
                                                     acc)))
                                       (loop (cdr ws) acc)))))))
                    (c-set-nodes! target (append (c-nodes target) new-nodes))
                    (c-set-wires! target (append (c-wires target) new-wires))
                    (propagate-zero-delay! target)
                    (map node-id new-nodes)))))))

    ;; ── Undo / Redo ───────────────────────────────────────────────────────────

    (define (circuit-can-undo? c)
      (pair? (c-undo c)))

    (define (circuit-can-redo? c)
      (pair? (c-redo c)))

    (define (circuit-push-undo! c)
      (let* ((snap (circuit->sexp c))
             (next (cons snap (c-undo c)))
             (trimmed (if (> (length next) *max-undo-depth*)
                          (take-first-n next *max-undo-depth*)
                          next)))
        (c-set-undo! c trimmed)
        (c-set-redo! c '())
        #t))

    (define (circuit-undo! c)
      (if (null? (c-undo c))
          #f
          (let ((snap (car (c-undo c)))
                (rest (cdr (c-undo c))))
            (c-set-redo! c (cons (circuit->sexp c) (c-redo c)))
            (c-set-undo! c rest)
            (restore-circuit-from-sexp! c snap))))

    (define (circuit-redo! c)
      (if (null? (c-redo c))
          #f
          (let ((snap (car (c-redo c)))
                (rest (cdr (c-redo c))))
            (c-set-undo! c (cons (circuit->sexp c) (c-undo c)))
            (c-set-redo! c rest)
            (restore-circuit-from-sexp! c snap))))

    ;; ── Presets ───────────────────────────────────────────────────────────────

    (define (preset-half-adder)
      (let* ((c (make-circuit))
             (a (circuit-add-node! c 'INPUT 60.0 80.0 "A"))
             (b (circuit-add-node! c 'INPUT 60.0 200.0 "B"))
             (xg (circuit-add-node! c 'XOR 240.0 60.0 "SUM-XOR"))
             (ag (circuit-add-node! c 'AND 240.0 180.0 "CARRY-AND"))
             (sum (circuit-add-node! c 'OUTPUT 440.0 80.0 "SUM"))
             (cry (circuit-add-node! c 'OUTPUT 440.0 200.0 "CARRY")))
        (circuit-add-wire! c a 0 xg 0)
        (circuit-add-wire! c b 0 xg 1)
        (circuit-add-wire! c a 0 ag 0)
        (circuit-add-wire! c b 0 ag 1)
        (circuit-add-wire! c xg 0 sum 0)
        (circuit-add-wire! c ag 0 cry 0)
        (circuit-set-input! c a #t)
        (circuit-settle! c 16)
        (c-set-tick! c 0)
        c))

    (define (preset-mux4)
      (let* ((c (make-circuit))
             (d0 (circuit-add-node! c 'INPUT 40.0 40.0 "D0"))
             (d1 (circuit-add-node! c 'INPUT 40.0 100.0 "D1"))
             (d2 (circuit-add-node! c 'INPUT 40.0 160.0 "D2"))
             (d3 (circuit-add-node! c 'INPUT 40.0 220.0 "D3"))
             (s0 (circuit-add-node! c 'INPUT 40.0 280.0 "S0"))
             (s1 (circuit-add-node! c 'INPUT 40.0 340.0 "S1"))
             (mux (circuit-add-node! c 'MUX4 260.0 120.0 "MUX4"))
             (out (circuit-add-node! c 'OUTPUT 460.0 180.0 "Y")))
        (circuit-add-wire! c d0 0 mux 0)
        (circuit-add-wire! c d1 0 mux 1)
        (circuit-add-wire! c d2 0 mux 2)
        (circuit-add-wire! c d3 0 mux 3)
        (circuit-add-wire! c s0 0 mux 4)
        (circuit-add-wire! c s1 0 mux 5)
        (circuit-add-wire! c mux 0 out 0)
        (circuit-set-input! c d2 #t)
        (circuit-set-input! c s1 #t)
        (circuit-settle! c 16)
        (c-set-tick! c 0)
        c))

    (define (preset-decoder24)
      (let* ((c (make-circuit))
             (a0 (circuit-add-node! c 'INPUT 40.0 80.0 "A0"))
             (a1 (circuit-add-node! c 'INPUT 40.0 160.0 "A1"))
             (en (circuit-add-node! c 'INPUT 40.0 240.0 "EN"))
             (dec (circuit-add-node! c 'DEC2 240.0 120.0 "DEC2"))
             (y0 (circuit-add-node! c 'OUTPUT 440.0 40.0 "Y0"))
             (y1 (circuit-add-node! c 'OUTPUT 440.0 120.0 "Y1"))
             (y2 (circuit-add-node! c 'OUTPUT 440.0 200.0 "Y2"))
             (y3 (circuit-add-node! c 'OUTPUT 440.0 280.0 "Y3")))
        (circuit-add-wire! c a0 0 dec 0)
        (circuit-add-wire! c a1 0 dec 1)
        (circuit-add-wire! c en 0 dec 2)
        (circuit-add-wire! c dec 0 y0 0)
        (circuit-add-wire! c dec 1 y1 0)
        (circuit-add-wire! c dec 2 y2 0)
        (circuit-add-wire! c dec 3 y3 0)
        (circuit-set-input! c en #t)
        (circuit-set-input! c a0 #t)
        (circuit-settle! c 16)
        (c-set-tick! c 0)
        c))

    (define (preset-sr-latch)
      (let* ((c (make-circuit))
             (r (circuit-add-node! c 'INPUT 40.0 80.0 "R"))
             (s (circuit-add-node! c 'INPUT 40.0 220.0 "S"))
             (nq (circuit-add-node! c 'NOR 240.0 60.0 "NOR-Q"))
             (nqb (circuit-add-node! c 'NOR 240.0 200.0 "NOR-Q~"))
             (oq (circuit-add-node! c 'OUTPUT 440.0 80.0 "Q"))
             (oqb (circuit-add-node! c 'OUTPUT 440.0 220.0 "Q~")))
        (circuit-add-wire! c r 0 nq 0)
        (circuit-add-wire! c nqb 0 nq 1)
        (circuit-add-wire! c nq 0 nqb 0)
        (circuit-add-wire! c s 0 nqb 1)
        (circuit-add-wire! c nq 0 oq 0)
        (circuit-add-wire! c nqb 0 oqb 0)
        ;; Initialize to known latched state Q=#f, Q~=#t
        (circuit-set-input! c r #t)
        (circuit-settle! c 16)
        (circuit-set-input! c r #f)
        (circuit-settle! c 16)
        (c-set-tick! c 0)
        c))

    (define (preset-repeater-oscillator)
      (let* ((c (make-circuit))
             (inv (circuit-add-node! c 'NOT 60.0 160.0 "INV"))
             (d1 (circuit-add-node! c 'DELAY 200.0 160.0 "RPT1"))
             (d2 (circuit-add-node! c 'DELAY 340.0 160.0 "RPT2"))
             (d3 (circuit-add-node! c 'DELAY 480.0 160.0 "RPT3"))
             (tap1 (circuit-add-node! c 'OUTPUT 200.0 60.0 "TAP1"))
             (tap2 (circuit-add-node! c 'OUTPUT 340.0 60.0 "TAP2"))
             (out (circuit-add-node! c 'OUTPUT 620.0 160.0 "OUT")))
        (circuit-add-wire! c inv 0 d1 0)
        (circuit-add-wire! c d1 0 d2 0)
        (circuit-add-wire! c d2 0 d3 0)
        (circuit-add-wire! c d3 0 inv 0)
        (circuit-add-wire! c inv 0 tap1 0)
        (circuit-add-wire! c d1 0 tap2 0)
        (circuit-add-wire! c d3 0 out 0)
        c))

    (define (preset-node-dims kind)
      (case kind
        ((INPUT CLOCK OUTPUT DELAY NOT BUFFER) (cons 80.0 40.0))
        ((AND OR NAND NOR XOR XNOR)            (cons 80.0 80.0))
        ((MUX2)                                (cons 100.0 80.0))
        ((MUX4)                                (cons 100.0 140.0))
        ((DEC2)                                (cons 100.0 100.0))
        ((DEC3)                                (cons 120.0 180.0))
        ((RAM)                                 (cons 180.0 560.0))
        (else                                  (cons 80.0 60.0))))

    (define (preset-in-pin-world n idx)
      (let ((k (node-kind n))
            (x (node-x n))
            (y (node-y n)))
        (cons x
              (+ y
                 (case k
                   ((OUTPUT DELAY NOT BUFFER) 20.0)
                   ((AND OR NAND NOR XOR XNOR) (if (= idx 0) 20.0 60.0))
                   ((MUX2 MUX4) (* (+ idx 1) 20.0))
                   ((DEC2) (cond ((= idx 0) 20.0) ((= idx 1) 40.0) (else 80.0)))
                   ((DEC3) (if (< idx 3) (* (+ idx 1) 20.0) 140.0))
                   ((RAM) (+ 40.0 (* idx 20.0)))
                   (else 20.0))))))

    (define (preset-out-pin-world n idx)
      (let* ((k (node-kind n))
             (w (car (preset-node-dims k)))
             (x (+ (node-x n) w))
             (y (node-y n)))
        (cons x
              (+ y
                 (case k
                   ((INPUT CLOCK DELAY NOT BUFFER) 20.0)
                   ((AND OR NAND NOR XOR XNOR MUX2) 40.0)
                   ((MUX4) 80.0)
                   ((DEC2 DEC3) (* (+ idx 1) 20.0))
                   ((RAM) (+ 40.0 (* idx 20.0)))
                   (else 20.0))))))

    (define (preset-snap-20 v)
      (inexact (* (round (/ (inexact v) 20.0)) 20.0)))

    (define (preset-route-ortho x0 y0 x1 y1)
      (let ((ax (inexact x0))
            (ay (inexact y0))
            (bx (inexact x1))
            (by (inexact y1)))
        (cond
          ((and (<= (abs (- ay by)) 1e-4) (>= bx ax))
           (list (cons ax ay) (cons bx by)))
          ((> bx (+ ax 1e-4))
           (let* ((raw-mid (* 0.5 (+ ax bx)))
                  (snapped (preset-snap-20 raw-mid))
                  (mid-x (if (and (>= snapped ax) (<= snapped bx)) snapped raw-mid)))
             (cond ((<= (abs (- mid-x ax)) 1e-4)
                    (list (cons ax ay) (cons ax by) (cons bx by)))
                   ((<= (abs (- mid-x bx)) 1e-4)
                    (list (cons ax ay) (cons bx ay) (cons bx by)))
                   (else
                    (list (cons ax ay)
                          (cons mid-x ay)
                          (cons mid-x by)
                          (cons bx by))))))
          (else
           (let* ((stub 20.0)
                  (rx (+ ax stub))
                  (lx (- bx stub))
                  (mid-y (if (> (abs (- ay by)) (* 2.0 stub))
                             (preset-snap-20 (* 0.5 (+ ay by)))
                             (preset-snap-20 (- (min ay by) (* 2.5 stub))))))
             (list (cons ax ay)
                   (cons rx ay)
                   (cons rx mid-y)
                   (cons lx mid-y)
                   (cons lx by)
                   (cons bx by)))))))

    (define (preset-16bit-computer)
      (let* ((c (make-circuit))
             (wire! (lambda (src fp dst tp)
                      (let ((p0 (preset-out-pin-world src fp))
                            (p1 (preset-in-pin-world dst tp)))
                        (add-wire-raw! c src fp dst tp
                                       (preset-route-ortho (car p0) (cdr p0) (car p1) (cdr p1))))))

             ;; ── Control Unit & Program ROM ──
             (clk       (add-node-raw! c 'CLOCK 40.0 40.0 "CLK" 0 2 #f))
             (run-in    (add-node-raw! c 'INPUT 40.0 100.0 "RUN" 0 4 #t))
             (rst-in    (add-node-raw! c 'INPUT 40.0 160.0 "RESET" 0 4 #f))
             (vcc       (add-node-raw! c 'NOT 40.0 220.0 "HIGH" 0 4 #f))
             (not-rst   (add-node-raw! c 'NOT 180.0 160.0 "~RST" 0 4 #f))
             (rom       (add-node-raw! c 'RAM 760.0 40.0 "PROG-ROM" 0 4 (make-mem-state)))
             (not-halt  (add-node-raw! c 'NOT 180.0 280.0 "~HALT" 0 4 #f))
             (run-ok    (add-node-raw! c 'AND 320.0 100.0 "RUN&~H" 0 4 #f))
             (step-gate (add-node-raw! c 'AND 460.0 40.0 "STEP" 0 4 #f))
             (not-use-a (add-node-raw! c 'NOT 460.0 220.0 "~USE_A" 0 4 #f))
             (halt-led  (add-node-raw! c 'OUTPUT 320.0 280.0 "HALT" 0 4 #f))

             ;; ── Op Decoder ──
             (op-dec    (add-node-raw! c 'DEC2 980.0 40.0 "OP-DEC" 0 4 #f))
             (op-add    (add-node-raw! c 'OUTPUT 1140.0 20.0 "OP:ADD" 0 4 #f))
             (op-and    (add-node-raw! c 'OUTPUT 1140.0 80.0 "OP:AND" 0 4 #f))
             (op-or     (add-node-raw! c 'OUTPUT 1140.0 140.0 "OP:OR" 0 4 #f))
             (op-xor    (add-node-raw! c 'OUTPUT 1140.0 200.0 "OP:XOR" 0 4 #f))

             ;; ── 4-Bit Program Counter ──
             (pc-regs   (make-vector 4 #f))
             (acc-regs  (make-vector 16 #f))
             (cout-vec  (make-vector 16 #f)))

        ;; Pre-load demo program into PROG-ROM and lock read-only
        (mem-load-words-into-node! rom '(#x2005 #x000A #x80F0 #x0001 #xC155 #x400F #x0FFF #x1000))
        (mem-state-set-read-only! (node-state rom) #t)
        (mem-state-set-radix! (node-state rom) 'hex)

        ;; Control wiring
        (wire! rst-in 0 not-rst 0)
        (wire! rom 12 not-halt 0)
        (wire! rom 12 halt-led 0)
        (wire! run-in 0 run-ok 0)
        (wire! not-halt 0 run-ok 1)
        (wire! clk 0 step-gate 0)
        (wire! run-ok 0 step-gate 1)
        (wire! rom 13 not-use-a 0)

        ;; Op decoder wiring
        (wire! rom 14 op-dec 0)
        (wire! rom 15 op-dec 1)
        (wire! vcc 0 op-dec 2)
        (wire! op-dec 0 op-add 0)
        (wire! op-dec 1 op-and 0)
        (wire! op-dec 2 op-or 0)
        (wire! op-dec 3 op-xor 0)

        ;; PC bit slices k = 0..3
        (let loop-pc ((k 0) (prev-c #f))
          (when (< k 4)
            (let* ((ry (+ 400.0 (* k 200.0)))
                   (pc-r (add-node-raw! c 'DELAY 40.0 ry
                                        (string-append "PC" (number->string k) "-R") 1 4 #f))
                   (pc-mux (add-node-raw! c 'MUX2 320.0 ry
                                          (string-append "PC-M" (number->string k)) 0 4 #f))
                   (pc-nxt (add-node-raw! c 'AND 460.0 ry
                                          (string-append "PC-N" (number->string k)) 0 4 #f))
                   (pc-led (add-node-raw! c 'OUTPUT 600.0 ry
                                          (string-append "PC" (number->string k)) 0 4 #f)))
              (vector-set! pc-regs k pc-r)
              (wire! pc-r 0 pc-mux 0)
              (wire! step-gate 0 pc-mux 2)
              (wire! pc-mux 0 pc-nxt 0)
              (wire! not-rst 0 pc-nxt 1)
              (wire! pc-nxt 0 pc-r 0)
              (wire! pc-r 0 pc-led 0)
              (wire! pc-r 0 rom k)
              (cond
                ((= k 0)
                 (let ((inc0 (add-node-raw! c 'NOT 180.0 ry "PC0-INC" 0 4 #f)))
                   (wire! pc-r 0 inc0 0)
                   (wire! inc0 0 pc-mux 1)
                   (loop-pc 1 pc-r)))
                ((< k 3)
                 (let ((inck (add-node-raw! c 'XOR 180.0 ry
                                            (string-append "PC" (number->string k) "-INC") 0 4 #f))
                       (ck   (add-node-raw! c 'AND 180.0 (+ ry 100.0)
                                            (string-append "PC" (number->string k) "-C") 0 4 #f)))
                   (wire! pc-r 0 inck 0)
                   (wire! prev-c 0 inck 1)
                   (wire! inck 0 pc-mux 1)
                   (wire! pc-r 0 ck 0)
                   (wire! prev-c 0 ck 1)
                   (loop-pc (+ k 1) ck)))
                (else
                 (let ((inc3 (add-node-raw! c 'XOR 180.0 ry "PC3-INC" 0 4 #f)))
                   (wire! pc-r 0 inc3 0)
                   (wire! prev-c 0 inc3 1)
                   (wire! inc3 0 pc-mux 1)))))))

        ;; 16-bit ALU + Accumulator bit slices i = 0..15
        (let loop-alu ((i 0))
          (when (< i 16)
            (let* ((sy (+ 40.0 (* i 200.0)))
                   (istr (number->string i))
                   (a-in     (add-node-raw! c 'AND 1320.0 (+ sy 40.0) (string-append "AIN" istr) 0 4 #f))
                   (p-g      (add-node-raw! c 'XOR 1460.0 sy          (string-append "P" istr) 0 4 #f))
                   (g-g      (add-node-raw! c 'AND 1460.0 (+ sy 100.0)(string-append "G" istr) 0 4 #f))
                   (o-g      (add-node-raw! c 'OR  1600.0 (+ sy 100.0)(string-append "O" istr) 0 4 #f))
                   (s-g      (add-node-raw! c 'XOR 1600.0 sy          (string-append "S" istr) 0 4 #f))
                   (pc-g     (add-node-raw! c 'AND 1740.0 sy          (string-append "PC" istr) 0 4 #f))
                   (cout-g   (add-node-raw! c 'OR  1740.0 (+ sy 100.0)(string-append "COUT" istr) 0 4 #f))
                   (alu-g    (add-node-raw! c 'MUX4 1900.0 (+ sy 20.0)(string-append "ALU" istr) 0 4 #f))
                   (mux-acc  (add-node-raw! c 'MUX2 2060.0 (+ sy 40.0)(string-append "MACC" istr) 0 4 #f))
                   (next-acc (add-node-raw! c 'AND 2200.0 (+ sy 40.0) (string-append "NACC" istr) 0 4 #f))
                   (acc-r    (add-node-raw! c 'DELAY 2340.0 (+ sy 60.0)(string-append "ACC" istr) 1 4 #f))
                   (out-led  (add-node-raw! c 'OUTPUT 2480.0 (+ sy 60.0)(string-append "OUT" istr) 0 4 #f)))
              (vector-set! acc-regs i acc-r)
              (vector-set! cout-vec i cout-g)

              (wire! acc-r 0 a-in 0)
              (wire! not-use-a 0 a-in 1)

              (wire! a-in 0 p-g 0)
              (wire! a-in 0 g-g 0)
              (wire! a-in 0 o-g 0)
              (when (< i 12)
                (wire! rom i p-g 1)
                (wire! rom i g-g 1)
                (wire! rom i o-g 1))

              (wire! p-g 0 s-g 0)
              (wire! p-g 0 pc-g 0)
              (when (> i 0)
                (let ((prev-cout (vector-ref cout-vec (- i 1))))
                  (wire! prev-cout 0 s-g 1)
                  (wire! prev-cout 0 pc-g 1)))

              (wire! g-g 0 cout-g 0)
              (wire! pc-g 0 cout-g 1)

              (wire! s-g 0 alu-g 0)
              (wire! g-g 0 alu-g 1)
              (wire! o-g 0 alu-g 2)
              (wire! p-g 0 alu-g 3)
              (wire! rom 14 alu-g 4)
              (wire! rom 15 alu-g 5)

              (wire! acc-r 0 mux-acc 0)
              (wire! alu-g 0 mux-acc 1)
              (wire! step-gate 0 mux-acc 2)

              (wire! mux-acc 0 next-acc 0)
              (wire! not-rst 0 next-acc 1)

              (wire! next-acc 0 acc-r 0)
              (wire! acc-r 0 out-led 0)
              (loop-alu (+ i 1)))))

        ;; ── Flags Unit (ZERO tree, SIGN, COUT) ──
        (let ((z1 (make-vector 8 #f))
              (z2 (make-vector 4 #f))
              (z3 (make-vector 2 #f)))
          (let loop1 ((j 0))
            (when (< j 8)
              (let ((g (add-node-raw! c 'OR 2660.0 (+ 100.0 (* j 400.0))
                                      (string-append "Z1-" (number->string j)) 0 4 #f)))
                (vector-set! z1 j g)
                (wire! (vector-ref acc-regs (* j 2)) 0 g 0)
                (wire! (vector-ref acc-regs (+ (* j 2) 1)) 0 g 1))
              (loop1 (+ j 1))))
          (let loop2 ((j 0))
            (when (< j 4)
              (let ((g (add-node-raw! c 'OR 2800.0 (+ 300.0 (* j 800.0))
                                      (string-append "Z2-" (number->string j)) 0 4 #f)))
                (vector-set! z2 j g)
                (wire! (vector-ref z1 (* j 2)) 0 g 0)
                (wire! (vector-ref z1 (+ (* j 2) 1)) 0 g 1))
              (loop2 (+ j 1))))
          (let loop3 ((j 0))
            (when (< j 2)
              (let ((g (add-node-raw! c 'OR 2940.0 (+ 700.0 (* j 1600.0))
                                      (string-append "Z3-" (number->string j)) 0 4 #f)))
                (vector-set! z3 j g)
                (wire! (vector-ref z2 (* j 2)) 0 g 0)
                (wire! (vector-ref z2 (+ (* j 2) 1)) 0 g 1))
              (loop3 (+ j 1))))
          (let ((z-nor (add-node-raw! c 'NOR 3080.0 1540.0 "Z-NOR" 0 4 #f))
                (z-led (add-node-raw! c 'OUTPUT 3220.0 1560.0 "ZERO" 0 4 #f))
                (sign-led (add-node-raw! c 'OUTPUT 2660.0 3100.0 "SIGN" 0 4 #f))
                (cout-led (add-node-raw! c 'OUTPUT 2660.0 3180.0 "COUT" 0 4 #f)))
            (wire! (vector-ref z3 0) 0 z-nor 0)
            (wire! (vector-ref z3 1) 0 z-nor 1)
            (wire! z-nor 0 z-led 0)
            (wire! (vector-ref acc-regs 15) 0 sign-led 0)
            (wire! (vector-ref cout-vec 15) 0 cout-led 0)))

        (c-set-nodes! c (reverse (c-nodes c)))
        (c-set-wires! c (reverse (c-wires c)))
        (propagate-zero-delay! c)
        c))))
