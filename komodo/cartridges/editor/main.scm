;; World editor example: a small island, a camera that circles it, and the editor on the E key.
;;
;;   bazel build //komodo:komodo
;;   bazel-bin/komodo/komodo run komodo/cartridges/editor/main.scm
;;
;; It loads and saves world.dron in the current directory.
(import (scheme base) (scheme file) (scheme inexact) (komodo world) (komodo editor))

(define PATH "world.dron")
(define SIZE 48)
(define REACH 16)  ; cells drawn on each side of the point the camera looks at
(define STEP 0.35) ; how much taller each height level is

(define TILES
  '((#\~ "Water" 52 104 168) (#\. "Grass" 104 158 84) (#\: "Sand" 214 190 128) (#\# "Rock" 132 128 124)))

(define KINDS
  '((tree "Tree" (46 110 62) (size number 1.6 0.5 4))
    (camp "Camp" (224 150 62) (name text "Camp") (lit switch #t))
    (wolf "Wolf" (170 176 190) (health number 10 1 99) (mood choice calm wary angry))))

;; ── The world ──

(define (starting-world)
  (let ((w (make-world SIZE SIZE '((ground . #\~) (height . #\0)))) (mid (/ SIZE 2)))
    (do ((y 0 (+ y 1))) ((= y SIZE))
      (do ((x 0 (+ x 1))) ((= x SIZE))
        (let* ((dx (- x mid)) (dy (- y mid))
               (d (+ (sqrt (+ (* dx dx) (* dy dy))) (* 2.5 (sin (* 0.5 x))) (* 2 (cos (* 0.4 y))))))
          (when (< d 19)
            (world-cell-set! w 'ground x y (char->integer (cond ((> d 16.5) #\:) ((< d 6) #\#) (else #\.))))
            (world-cell-set! w 'height x y (+ 48 (exact (max 1 (min 9 (floor (/ (- 21 d) 2.2)))))))))))
    (for-each (lambda (e) (apply (lambda (kind x y . props) (world-add-entity! w kind x y 0.0 90.0 props)) e))
              '((tree 15.5 20.5 (size . 1.6)) (tree 17.5 32.5 (size . 2.2)) (tree 33.5 18.5 (size . 1.9))
                (camp 30.5 32.5 (name . "South camp") (lit . #t)) (wolf 34.5 27.5 (health . 10) (mood . calm))))
    w))

(define world (if (file-exists? PATH) (world-load PATH) (starting-world)))

(define (ground-height x y)
  (let ((c (world-cell world 'height (exact (floor x)) (exact (floor y)))))
    (if c (* STEP (- c 48)) 0.0)))

;; ── Projection. A camera is (x y z yaw pitch), in cells and degrees. ──

(define (rad d) (/ (* d 3.141592653589793) 180.0))

;; Everything about a camera that does not depend on the point: #(x y z cos-yaw sin-yaw cos-pitch sin-pitch focal).
(define (lens camera)
  (let ((yaw (rad (list-ref camera 3))) (pitch (rad (list-ref camera 4))))
    (vector (car camera) (cadr camera) (caddr camera) (cos yaw) (sin yaw) (cos pitch) (sin pitch)
            (* 0.9 (km/height)))))

(define (project l x y z)
  (let* ((dx (- x (vector-ref l 0))) (dy (- y (vector-ref l 1))) (dz (- z (vector-ref l 2)))
         (cy (vector-ref l 3)) (sy (vector-ref l 4)) (cp (vector-ref l 5)) (sp (vector-ref l 6))
         (flat (+ (* dx cy) (* dy sy)))
         (depth (+ (* flat cp) (* dz sp))))
    (and (> depth 0.2)
         (let ((k (/ (vector-ref l 7) depth)))
           (list (+ (* 0.5 (km/width)) (* k (- (* dy cy) (* dx sy))))
                 (- (* 0.5 (km/height)) (* k (- (* dz cp) (* flat sp))))
                 k)))))

;; Heights the editor sees are above the ground, so an entity at height 0 stands on whatever is under it.
(define (world->screen camera x y z) (project (lens camera) x y (+ z (ground-height x y))))

;; Walks along the pointer's ray until it is under the ground.
(define (screen->world camera sx sy)
  (let* ((l (lens camera)) (f (vector-ref l 7))
         (a (/ (- sx (* 0.5 (km/width))) f)) (b (/ (- (* 0.5 (km/height)) sy) f))
         (cy (vector-ref l 3)) (sn (vector-ref l 4)) (cp (vector-ref l 5)) (sp (vector-ref l 6))
         (ahead (- cp (* b sp)))
         (dx (- (* cy ahead) (* sn a))) (dy (+ (* sn ahead) (* cy a))) (dz (+ sp (* b cp))))
    (let march ((t 0.2))
      (let ((x (+ (vector-ref l 0) (* t dx))) (y (+ (vector-ref l 1) (* t dy))) (z (+ (vector-ref l 2) (* t dz))))
        (cond ((<= z (ground-height x y)) (list x y 0.0))
              ((> t 120) #f)
              (else (march (+ t (max 0.05 (* t 0.01))))))))))

;; ── Drawing ──

(define (quad a b c d shade color)
  (when (and a b c d)
    (let ((r (* shade (car color))) (g (* shade (cadr color))) (bl (* shade (caddr color))))
      (km/triangle (car a) (cadr a) (car b) (cadr b) (car c) (cadr c) r g bl)
      (km/triangle (car a) (cadr a) (car c) (cadr c) (car d) (cadr d) r g bl))))

(define (tile-color byte)
  (let ((t (assv (integer->char byte) TILES))) (if t (cddr t) '(255 0 255))))

(define (draw-cell l x y)
  (let ((byte (world-cell world 'ground x y)))
    (when byte
      (let* ((z (ground-height x y)) (x1 (+ x 1)) (y1 (+ y 1)) (color (tile-color byte))
             (wall-x (if (< (vector-ref l 0) x) x x1)) (wall-y (if (< (vector-ref l 1) y) y y1))
             (low-x (ground-height (if (= wall-x x) (- x 1) x1) y))
             (low-y (ground-height x (if (= wall-y y) (- y 1) y1))))
        (when (< low-x z)
          (quad (project l wall-x y z) (project l wall-x y1 z) (project l wall-x y1 low-x) (project l wall-x y low-x)
                0.6 color))
        (when (< low-y z)
          (quad (project l x wall-y z) (project l x1 wall-y z) (project l x1 wall-y low-y) (project l x wall-y low-y)
                0.75 color))
        (quad (project l x y z) (project l x1 y z) (project l x1 y1 z) (project l x y1 z) 1.0 color)))))

;; Calls (f i) for whole numbers from lo to hi, the farthest from `from` first, so near cells cover far ones.
(define (far-to-near lo hi from f)
  (when (<= lo hi)
    (if (> (abs (- lo from)) (abs (- hi from)))
        (begin (f lo) (far-to-near (+ lo 1) hi from f))
        (begin (f hi) (far-to-near lo (- hi 1) from f)))))

(define (draw-entity l e)
  (let* ((x (entity-x e)) (y (entity-y e)) (z (+ (entity-z e) (ground-height x y)))
         (kind (assq (entity-kind e) KINDS)) (color (if kind (caddr kind) '(200 200 200)))
         (tall (entity-prop e 'size 1.0)) (foot (project l x y z)) (top (project l x y (+ z tall))))
    (when (and foot top)
      (let ((w (* 0.3 tall (caddr foot))))
        (apply km/triangle (- (car foot) w) (cadr foot) (+ (car foot) w) (cadr foot) (car top) (cadr top) color)
        (when (entity-prop e 'lit) (km/circle (car foot) (cadr foot) (* 0.3 w) 255 226 140))))))

(define (draw-world camera)
  (let* ((l (lens camera)) (mid (or (screen->world camera (* 0.5 (km/width)) (* 0.5 (km/height))) camera))
         (cx (exact (round (car mid)))) (cy (exact (round (cadr mid)))))
    (km/clear 150 186 214)
    (far-to-near (- cx REACH) (+ cx REACH) (car camera)
                 (lambda (x) (far-to-near (- cy REACH) (+ cy REACH) (cadr camera) (lambda (y) (draw-cell l x y)))))
    (vector-for-each (lambda (e) (draw-entity l e)) (world-entities world))))

;; ── The game ──

(define ed
  (make-editor world
               `((path . ,PATH)
                 (layers (ground tiles ,@TILES) (height heights #\0 #\9))
                 (kinds ,@KINDS)
                 (draw . ,draw-world)
                 (screen->world . ,screen->world)
                 (world->screen . ,world->screen))))

;; The console's (editor) command.
(define (editor) (km/console-close!) (editor-open! ed))

(define turn 0.0)
(define (km-update dt)
  (unless (editor-open? ed)
    (set! turn (+ turn (* 10 dt)))
    (when (km/key-pressed? (char->integer #\e)) (editor-open! ed))))

(define (km-draw)
  (if (editor-open? ed)
      (editor-draw! ed)
      (let ((mid (/ SIZE 2)))
        (draw-world (list (- mid (* 20 (cos (rad turn)))) (- mid (* 20 (sin (rad turn)))) 14.0 turn -32.0))
        (km/text "Press E to edit the world" 16 16 2 255 255 255))))
