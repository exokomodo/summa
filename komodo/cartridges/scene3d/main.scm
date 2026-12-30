; 3D scene showcase: a hazy city block, a tower that turns, a glass dome, and a HUD.
; bazel run //komodo:komodo -- run komodo/cartridges/scene3d/main.scm

(define pi 3.14159265)

; A box from (-1 0 -1) to (1 1 1): each face has its own corners so that its normal is flat.
(define (make-box)
  (define positions '()) (define normals '()) (define colors '()) (define indices '())
  (define corners 0)
  ; The face through `o` spanned by `u` and `v`.
  (define (face! o u v n)
    (for-each
      (lambda (a b)
        (set! positions (append positions (map (lambda (p q r) (+ p (* a q) (* b r))) o u v)))
        (set! normals (append normals n))
        (set! colors (append colors '(255 255 255))))
      '(0 1 1 0) '(0 0 1 1))
    (set! indices (append indices (map (lambda (i) (+ i corners)) '(0 1 2 0 2 3))))
    (set! corners (+ corners 4)))
  (face! '(-1 0 1) '(2 0 0) '(0 1 0) '(0 0 1))
  (face! '(1 0 -1) '(-2 0 0) '(0 1 0) '(0 0 -1))
  (face! '(1 0 1) '(0 0 -2) '(0 1 0) '(1 0 0))
  (face! '(-1 0 -1) '(0 0 2) '(0 1 0) '(-1 0 0))
  (face! '(-1 1 1) '(2 0 0) '(0 0 -2) '(0 1 0))
  (km/create-mesh positions normals colors indices))

; A unit ball with smooth normals.
(define (make-ball rings sectors)
  (define positions '()) (define indices '())
  (do ((r 0 (+ r 1))) ((> r rings))
    (do ((s 0 (+ s 1))) ((> s sectors))
      (let ((lat (* pi (/ r rings))) (lon (* 2 pi (/ s sectors))))
        (set! positions
          (append (list (* (sin lat) (cos lon)) (cos lat) (* (sin lat) (sin lon))) positions)))
      (when (and (< r rings) (< s sectors))
        (let* ((a (+ s (* r (+ sectors 1)))) (b (+ a sectors 1)))
          (set! indices (append (list a b (+ b 1) a (+ b 1) (+ a 1)) indices))))))
  ; Vertices were added at the front, so number them from the end.
  (let ((last (- (quotient (length positions) 3) 1)))
    (km/create-mesh positions positions (map (lambda (p) 255) positions)
                    (map (lambda (i) (- last i)) indices))))

(define box (make-box))
(define ball (make-ball 10 16))

; The city never moves, so its copies are built once: x y z, yaw pitch roll, scale, and tint.
(define (make-city)
  (define copies '())
  (do ((i -9 (+ i 1))) ((> i 9))
    (do ((j -9 (+ j 1))) ((> j 9))
      (unless (and (< (abs i) 2) (< (abs j) 2))
        (let ((shade (km/rand-range 120 220)))
          (set! copies
            (cons (list (* i 24) 0 (* j 24) 0 0 0
                        (km/rand-range 6 9) (km/rand-range 8 40) (km/rand-range 6 9)
                        shade (* shade 0.94) (* shade 0.85) 255)
                  copies))))))
  copies)

(define city '())
(define angle 0.0)

(define (km-init) (set! city (make-city)))
(define (km-update dt) (set! angle (+ angle (* dt 0.25))))

(define (km-draw)
  (let ((cx (* 130 (sin angle))) (cz (* 130 (cos angle))))
    (km/clear 176 196 214)
    (km/camera! cx 90 cz (- cx) -75 (- cz) 1.0)
    (km/sun! 0.5 0.8 0.3 190 180 160)
    (km/ambient! 80 90 110)
    (km/haze! 120 600 176 196 214)
    (km/draw-mesh box '(0 -1 0 0 0 0 4000 1 4000) 96 104 92)
    (km/draw-meshes box city)
    (km/draw-mesh box (list 0 0 0 (* angle 4) 0 0 5 26 5) 210 90 60)
    (km/draw-mesh ball '(0 0 0 0 0 0 20 20 20) 130 210 255 96)
    ; 2D calls draw on top, wherever they come in the frame.
    (km/rect 10 10 176 44 16 20 28 190)
    (km/text "SCENE 3D" 18 18 2.0 255 255 255)
    (km/text (string-append (number->string (+ 3 (length city))) " COPIES") 18 40 1.0 170 210 240)
    (km/circle-lines (* 0.5 (km/width)) (* 0.5 (km/height)) 8 1.5 255 255 255 200)))
