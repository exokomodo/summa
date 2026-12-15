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
    preset-repeater-oscillator)

  (import (scheme base)
          (scheme write)
          (scheme read))

  (begin
    ;; ── Constants & Metadata ──────────────────────────────────────────────────

    (define *max-undo-depth* 64)
    (define *zero-delay-iter-cap* 64)

    (define (all-node-kinds)
      '(INPUT CLOCK OUTPUT DELAY NOT BUFFER AND OR NAND NOR XOR XNOR MUX2 MUX4 DEC2 DEC3))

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
        (else '())))

    (define (node-kind-input-count kind)
      (length (node-kind-input-names kind)))

    (define (node-kind-output-count kind)
      (length (node-kind-output-names kind)))

    (define (node-kind-default-delay kind)
      (case kind
        ((INPUT CLOCK OUTPUT) 0)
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
        (else (vector))))

    (define (reset-all-node-inputs! c)
      (for-each
        (lambda (n)
          (let* ((ins (node-inputs n))
                 (len (vector-length ins)))
            (let loop ((i 0))
              (when (< i len)
                (vector-set! ins i #f)
                (loop (+ i 1))))))
        (c-nodes c)))

    (define (apply-wires-to-inputs! c)
      (for-each
        (lambda (w)
          (let ((src (circuit-find-node c (wire-from-node w)))
                (dst (circuit-find-node c (wire-to-node w))))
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

    (define (propagate-zero-delay! c)
      (let ((tick (c-tick c)))
        (let loop ((pass 0))
          (reset-all-node-inputs! c)
          (apply-wires-to-inputs! c)
          (let ((changed #f))
            (for-each
              (lambda (n)
                (let ((kind (node-kind n))
                      (d (node-delay n)))
                  (when (and (= d 0) (not (eq? kind 'OUTPUT)))
                    (let ((next-out
                            (cond ((eq? kind 'INPUT)
                                   (vector (if (node-state n) #t #f)))
                                  ((eq? kind 'CLOCK)
                                   (vector (clock-level tick (node-clock-period n))))
                                  (else
                                   (eval-node-comb kind (node-inputs n) (node-state n)
                                                   tick (node-clock-period n))))))
                      (unless (bool-vector=? next-out (node-outputs n))
                        (node-set-outputs! n next-out)
                        (set! changed #t))))))
              (c-nodes c))
            (cond ((not changed)
                   ;; Refresh inputs one final time after all zero-delay outputs settled
                   (reset-all-node-inputs! c)
                   (apply-wires-to-inputs! c)
                   (c-set-osc! c #f))
                  ((>= pass *zero-delay-iter-cap*)
                   (c-set-osc! c #t))
                  (else
                   (loop (+ pass 1))))))))

    ;; ── Circuit Editing ───────────────────────────────────────────────────────

    (define (circuit-clear! c)
      (c-set-nodes! c '())
      (c-set-wires! c '())
      (c-set-next-id! c 1)
      (c-set-tick! c 0)
      (c-set-osc! c #f))

    (define (circuit-add-node! c kind x y . rest)
      (unless (node-kind-valid? kind)
        (error "simplogic: unknown node kind" kind))
      (let* ((id (alloc-id! c))
             (label (if (and (pair? rest) (string? (car rest)))
                        (car rest)
                        (node-kind-default-label kind)))
             (delay (node-kind-default-delay kind))
             (period 4)
             (in-cnt (node-kind-input-count kind))
             (out-cnt (node-kind-output-count kind))
             (inputs (make-vector in-cnt #f))
             (outputs (make-vector out-cnt #f))
             (pipe-len (if (> delay 1) (- delay 1) 0))
             (pipeline (make-vec-copies pipe-len outputs))
             (n (vector 'simplogic-node
                        id kind (inexact x) (inexact y)
                        label delay period #f inputs outputs pipeline)))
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
             ;; Phase 1: Sample all delayed nodes (non-CLOCK, non-OUTPUT) and delayed wires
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
                           (let* ((src (circuit-find-node c (wire-from-node w)))
                                  (fp (wire-from-pin w))
                                  (sig (and src
                                            (>= fp 0)
                                            (< fp (vector-length (node-outputs src)))
                                            (vector-ref (node-outputs src) fp))))
                             (loop (cdr ws) (cons (cons w (if sig #t #f)) acc)))
                           (loop (cdr ws) acc)))))))
        ;; Phase 2: Advance tick count and commit sampled values through pipelines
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
        ;; Phase 3: Zero-delay combinational settling
        (propagate-zero-delay! c)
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
                               (list 'state (node-state n))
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
                                      (kind (sexp-field nf 'kind 'INPUT)))
                                 (if (not (node-kind-valid? kind))
                                     (loop (cdr xs) acc)
                                     (let* ((x (exact->inexact-or-num (sexp-field nf 'x 0.0)))
                                            (y (exact->inexact-or-num (sexp-field nf 'y 0.0)))
                                            (lbl (let ((l (sexp-field nf 'label #f)))
                                                   (if (string? l) l (node-kind-default-label kind))))
                                            (d (clamp-nonneg-int (sexp-field nf 'delay (node-kind-default-delay kind))))
                                            (cp (clamp-pos-int (sexp-field nf 'clock-period 4)))
                                            (st (if (sexp-field nf 'state #f) #t #f))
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

    (define (string->circuit str)
      (if (not (string? str))
          #f
          (guard (err (#t #f))
            (let* ((p (open-input-string str))
                   (datum (read p)))
              (if (eof-object? datum)
                  #f
                  (sexp->circuit datum))))))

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
        c))))
