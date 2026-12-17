(define-library (simplogic routing)
  (export
    wire-snap-grid
    wire-strictly-orthogonal?
    wire-normalize
    wire-auto-route
    wire-update-endpoints
    wire-segment-handles
    wire-drag-handle
    wire-hit-test
    wire-hit-handle
    wire-point-at-fraction
    ic-node-width
    ic-node-height
    ic-node-dims
    ic-in-pin-local
    ic-out-pin-local)

  (import (scheme base))

  (begin
    (define *ortho-eps* 1e-4)

    (define (approx=? a b)
      (<= (abs (- a b)) *ortho-eps*))

    (define (pt=? a b)
      (and (approx=? (car a) (car b))
           (approx=? (cdr a) (cdr b))))

    (define (to-pt p)
      (cons (inexact (car p)) (inexact (cdr p))))

    (define (take-n xs n)
      (let loop ((cur xs) (k n) (acc '()))
        (if (or (<= k 0) (null? cur))
            (reverse acc)
            (loop (cdr cur) (- k 1) (cons (car cur) acc)))))

    (define (last-elem xs)
      (if (null? (cdr xs))
          (car xs)
          (last-elem (cdr xs))))

    (define (wire-snap-grid val step)
      (let ((v (inexact val))
            (s (inexact step)))
        (if (<= s 0.0)
            v
            (inexact (* (round (/ v s)) s)))))

    (define (valid-pt? p)
      (and (pair? p)
           (number? (car p))
           (number? (cdr p))))

    (define (wire-strictly-orthogonal? pts)
      (and (list? pts)
           (>= (length pts) 2)
           (let loop ((cur pts))
             (cond ((null? cur) #t)
                   ((null? (cdr cur)) (valid-pt? (car cur)))
                   (else
                    (let ((a (car cur))
                          (b (cadr cur)))
                      (and (valid-pt? a)
                           (valid-pt? b)
                           (or (approx=? (car a) (car b))
                               (approx=? (cdr a) (cdr b)))
                           (loop (cdr cur)))))))))

    (define (strip-consecutive-dups pts)
      (if (< (length pts) 2)
          pts
          (let ((first (car pts))
                (last (last-elem pts)))
            (let loop ((rest (cdr pts)) (acc (list first)))
              (cond ((null? rest)
                     (let ((rev (reverse acc)))
                       (if (< (length rev) 2)
                           (list first last)
                           rev)))
                    ((null? (cdr rest))
                     ;; Preserve exact final anchor
                     (let ((prev (car acc)))
                       (if (and (pt=? prev (car rest))
                                (> (length acc) 1))
                           ;; Replace prev with exact last anchor so endpoint coordinates stay exact
                           (reverse (cons (car rest) (cdr acc)))
                           (reverse (cons (car rest) acc)))))
                    ((pt=? (car acc) (car rest))
                     (loop (cdr rest) acc))
                    (else
                     (loop (cdr rest) (cons (car rest) acc))))))))

    (define (strip-collinear-pass pts)
      (if (< (length pts) 3)
          pts
          (let loop ((a (car pts))
                     (b (cadr pts))
                     (rest (cddr pts))
                     (acc '()))
            (let ((collinear?
                    (or (and (approx=? (car a) (car b))
                             (approx=? (car b) (caar rest)))
                        (and (approx=? (cdr a) (cdr b))
                             (approx=? (cdr b) (cdar rest))))))
              (if (null? (cdr rest))
                  (if collinear?
                      (reverse (cons (car rest) (cons a acc)))
                      (reverse (cons (car rest) (cons b (cons a acc)))))
                  (if collinear?
                      (loop a (car rest) (cdr rest) acc)
                      (loop b (car rest) (cdr rest) (cons a acc))))))))

    (define (wire-normalize pts)
      (if (or (not (list? pts)) (< (length pts) 2))
          pts
          (let ((clean (map to-pt pts)))
            (let loop ((cur clean) (passes 0))
              (let* ((d (strip-consecutive-dups cur))
                     (c (strip-collinear-pass d)))
                (if (or (equal? c cur) (>= passes 16))
                    c
                    (loop c (+ passes 1))))))))

    (define (wire-auto-route x0 y0 x1 y1 . rest)
      (let* ((step (inexact (if (pair? rest) (car rest) 20.0)))
             (stub (max 20.0 step))
             (ax (inexact x0))
             (ay (inexact y0))
             (bx (inexact x1))
             (by (inexact y1)))
        (cond
          ((and (approx=? ay by) (>= bx ax))
           (list (cons ax ay) (cons bx by)))
          ((> bx (+ ax *ortho-eps*))
           (let* ((raw-mid (* 0.5 (+ ax bx)))
                  (snapped (wire-snap-grid raw-mid step))
                  (mid-x (if (and (>= snapped ax) (<= snapped bx))
                             snapped
                             raw-mid)))
             (wire-normalize
               (list (cons ax ay)
                     (cons mid-x ay)
                     (cons mid-x by)
                     (cons bx by)))))
          (else
           (let* ((rx (+ ax stub))
                  (lx (- bx stub))
                  (mid-y (if (> (abs (- ay by)) (* 2.0 stub))
                             (wire-snap-grid (* 0.5 (+ ay by)) step)
                             (wire-snap-grid (- (min ay by) (* 2.5 stub)) step))))
             (wire-normalize
               (list (cons ax ay)
                     (cons rx ay)
                     (cons rx mid-y)
                     (cons lx mid-y)
                     (cons lx by)
                     (cons bx by))))))))

    (define (wire-update-endpoints pts x0 y0 x1 y1)
      (let* ((ax (inexact x0))
             (ay (inexact y0))
             (bx (inexact x1))
             (by (inexact y1))
             (norm (if (wire-strictly-orthogonal? pts)
                       (wire-normalize pts)
                       '())))
        (cond
          ((< (length norm) 3)
           (wire-auto-route ax ay bx by))
          ((= (length norm) 3)
           (let* ((p0 (car norm))
                  (p1 (cadr norm))
                  (first-horiz (approx=? (cdr p0) (cdr p1)))
                  (elbow (if first-horiz
                             (cons bx ay)
                             (cons ax by))))
             (wire-normalize (list (cons ax ay) elbow (cons bx by)))))
          (else
           (let* ((v (list->vector norm))
                  (n (vector-length v))
                  (p0 (vector-ref v 0))
                  (p1 (vector-ref v 1))
                  (pn2 (vector-ref v (- n 2)))
                  (pn1 (vector-ref v (- n 1)))
                  (start-horiz (approx=? (cdr p0) (cdr p1)))
                  (end-horiz (approx=? (cdr pn2) (cdr pn1))))
             (vector-set! v 0 (cons ax ay))
             (if start-horiz
                 (vector-set! v 1 (cons (car p1) ay))
                 (vector-set! v 1 (cons ax (cdr p1))))
             (vector-set! v (- n 1) (cons bx by))
             (if end-horiz
                 (vector-set! v (- n 2) (cons (car pn2) by))
                 (vector-set! v (- n 2) (cons bx (cdr pn2))))
             (let ((res (wire-normalize (vector->list v))))
               (if (wire-strictly-orthogonal? res)
                   res
                   (wire-auto-route ax ay bx by))))))))

    (define (segment-orient a b)
      (let ((dx (abs (- (car b) (car a))))
            (dy (abs (- (cdr b) (cdr a)))))
        (if (>= dx dy) 'horizontal 'vertical)))

    (define (wire-segment-handles pts)
      (if (or (not (list? pts)) (< (length pts) 2))
          '()
          (let loop ((cur pts) (idx 0) (acc '()))
            (if (null? (cdr cur))
                (reverse acc)
                (let* ((a (car cur))
                       (b (cadr cur))
                       (dx (abs (- (car b) (car a))))
                       (dy (abs (- (cdr b) (cdr a)))))
                  (if (or (> dx *ortho-eps*) (> dy *ortho-eps*))
                      (loop (cdr cur)
                            (+ idx 1)
                            (cons (list idx
                                        (segment-orient a b)
                                        (* 0.5 (+ (car a) (car b)))
                                        (* 0.5 (+ (cdr a) (cdr b))))
                                  acc))
                      (loop (cdr cur) (+ idx 1) acc)))))))

    (define (wire-drag-handle pts seg-index new-pos grid-step)
      (if (or (not (list? pts)) (< (length pts) 2))
          pts
          (let ((n (length pts)))
            (if (or (< seg-index 0) (>= seg-index (- n 1)))
                pts
                (let* ((target (wire-snap-grid new-pos grid-step))
                       (before (take-n pts seg-index))
                       (a (to-pt (list-ref pts seg-index)))
                       (b (to-pt (list-ref pts (+ seg-index 1))))
                       (after (map to-pt (list-tail pts (+ seg-index 2))))
                       (ax (car a))
                       (ay (cdr a))
                       (bx (car b))
                       (by (cdr b))
                       (horiz? (eq? (segment-orient a b) 'horizontal)))
                  (if horiz?
                      ;; Moving horizontal segment strictly vertically -> Y := target
                      (let* ((left-pts
                               (if (= seg-index 0)
                                   (list a (cons ax target))
                                   (let ((prev (to-pt (last-elem before))))
                                     (if (approx=? (car prev) ax)
                                         (append before (list (cons ax target)))
                                         (append before (list a (cons ax target)))))))
                             (right-pts
                               (if (null? after)
                                   (list (cons bx target) b)
                                   (let ((nxt (car after)))
                                     (if (approx=? (car nxt) bx)
                                         (cons (cons bx target) after)
                                         (cons (cons bx target) (cons b after))))))
                             (raw (append left-pts right-pts))
                             (norm (wire-normalize raw)))
                        (if (wire-strictly-orthogonal? norm) norm raw))
                      ;; Moving vertical segment strictly horizontally -> X := target
                      (let* ((left-pts
                               (if (= seg-index 0)
                                   (list a (cons target ay))
                                   (let ((prev (to-pt (last-elem before))))
                                     (if (approx=? (cdr prev) ay)
                                         (append before (list (cons target ay)))
                                         (append before (list a (cons target ay)))))))
                             (right-pts
                               (if (null? after)
                                   (list (cons target by) b)
                                   (let ((nxt (car after)))
                                     (if (approx=? (cdr nxt) by)
                                         (cons (cons target by) after)
                                         (cons (cons target by) (cons b after))))))
                             (raw (append left-pts right-pts))
                             (norm (wire-normalize raw)))
                        (if (wire-strictly-orthogonal? norm) norm raw))))))))

    (define (point-seg-dist-sq px py x0 y0 x1 y1)
      (let* ((vx (- x1 x0))
             (vy (- y1 y0))
             (len2 (+ (* vx vx) (* vy vy))))
        (if (<= len2 1e-8)
            (let ((dx (- px x0))
                  (dy (- py y0)))
              (+ (* dx dx) (* dy dy)))
            (let* ((t-raw (/ (+ (* (- px x0) vx) (* (- py y0) vy)) len2))
                   (t (max 0.0 (min 1.0 t-raw)))
                   (cx (+ x0 (* t vx)))
                   (cy (+ y0 (* t vy)))
                   (dx (- px cx))
                   (dy (- py cy)))
              (+ (* dx dx) (* dy dy))))))

    (define (wire-hit-test pts px py tol)
      (and (list? pts)
           (>= (length pts) 2)
           (let ((tol2 (* tol tol)))
             (let loop ((cur pts))
               (if (null? (cdr cur))
                   #f
                   (let ((a (car cur))
                         (b (cadr cur)))
                     (if (<= (point-seg-dist-sq px py (car a) (cdr a) (car b) (cdr b)) tol2)
                         #t
                         (loop (cdr cur)))))))))

    (define (wire-hit-handle pts px py tol)
      (let ((tol2 (* tol tol)))
        (let loop ((hs (wire-segment-handles pts))
                   (best #f)
                   (best-d2 tol2))
          (if (null? hs)
              best
              (let* ((h (car hs))
                     (dx (- px (list-ref h 2)))
                     (dy (- py (list-ref h 3)))
                     (d2 (+ (* dx dx) (* dy dy))))
                (if (<= d2 best-d2)
                    (loop (cdr hs) h d2)
                    (loop (cdr hs) best best-d2)))))))

    (define (seg-len a b)
      (let ((dx (- (car b) (car a)))
            (dy (- (cdr b) (cdr a))))
        (sqrt (+ (* dx dx) (* dy dy)))))

    (define (wire-point-at-fraction pts t)
      (if (or (not (list? pts)) (null? pts))
          (cons 0.0 0.0)
          (if (null? (cdr pts))
              (to-pt (car pts))
              (let* ((clamped (max 0.0 (min 1.0 (inexact t))))
                     (total (let loop ((cur pts) (acc 0.0))
                              (if (null? (cdr cur))
                                  acc
                                  (loop (cdr cur) (+ acc (seg-len (car cur) (cadr cur))))))))
                (if (<= total 1e-6)
                    (to-pt (car pts))
                    (let ((target (* clamped total)))
                      (let loop ((cur pts) (walked 0.0))
                        (if (null? (cdr cur))
                            (to-pt (car cur))
                            (let* ((a (car cur))
                                   (b (cadr cur))
                                   (l (seg-len a b)))
                              (if (or (<= target (+ walked l)) (null? (cddr cur)))
                                  (let ((u (if (<= l 1e-6) 0.0 (max 0.0 (min 1.0 (/ (- target walked) l))))))
                                    (cons (+ (car a) (* u (- (car b) (car a))))
                                          (+ (cdr a) (* u (- (cdr b) (cdr a))))))
                                  (loop (cdr cur) (+ walked l))))))))))))

    (define (ic-node-width) 160.0)

    (define (ic-node-height in-count out-count)
      (let ((rows (max 1 (max in-count out-count))))
        (inexact (+ 40.0 (* rows 20.0)))))

    (define (ic-node-dims in-count out-count)
      (cons (ic-node-width) (ic-node-height in-count out-count)))

    (define (ic-in-pin-local idx)
      (cons 0.0 (inexact (+ 40.0 (* idx 20.0)))))

    (define (ic-out-pin-local idx)
      (cons (ic-node-width) (inexact (+ 40.0 (* idx 20.0)))))))
