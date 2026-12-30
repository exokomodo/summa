;; Worlds: named grids with one character per cell, plus entities, kept in DRON files.
;;
;;   ^World {:version 1 :name "Cinderfell" :w 24 :h 18
;;           :layers {:tiles ("####" "#..#" ...)}
;;           :next-id 7
;;           :entities ({:id 1 :kind person :x 2.5 :y 1.5 :z 0.0 :angle 90 :props {:name "Ilsa"}} ...)}
;;
;; x grows east and y grows south, in cells. z is height. angle is in degrees, clockwise from east.
;; Layer and property names are DRON keywords: ':tiles, ':name.
(define-library (komodo world)
  (export make-world world? world-name world-w world-h world-next-id world-next-id-set!
          world-layers world-layer world-ensure-layer! world-ref world-set!
          entity? entity-id entity-kind entity-x entity-y entity-z entity-angle entity-props entity-prop
          entity-with
          world-entity world-entities world-entity-count world-add! world-put! world-remove!
          world-in world-near world-for-each-area world-area-size
          world->dron dron->world world-load world-save world-replace!)
  (import (scheme base) (summa dron))
  (begin
    ;; layers: ((:tiles . bytevector) ...). areas: a vector of entity lists, one per 64x64 cells.
    ;; by-id: a vector from id to entity or #f. extra: unknown file keys, kept for saving.
    (define-record-type <world>
      (%make-world name w h layers areas by-id next-id count extra)
      world?
      (name world-name %name-set!)
      (w world-w %w-set!)
      (h world-h %h-set!)
      (layers world-layers %layers-set!)
      (areas %areas %areas-set!)
      (by-id %by-id %by-id-set!)
      (next-id world-next-id world-next-id-set!)
      (count world-entity-count %count-set!)
      (extra %extra %extra-set!))

    (define-record-type <entity>
      (make-entity id kind x y z angle props)
      entity?
      (id entity-id)
      (kind entity-kind)
      (x entity-x)
      (y entity-y)
      (z entity-z)
      (angle entity-angle)
      (props entity-props))

    (define world-area-size 64)
    (define max-side 32768)
    (define max-ids 1000000)

    (define (cell v) (exact (floor v)))
    (define (show v)
      (cond ((number? v) (number->string v)) ((symbol? v) (symbol->string v)) ((string? v) v) (else "?")))
    (define (fail . parts) (error (apply string-append "world: " (map show parts))))

    (define (areas-for w h)
      (make-vector (* (areas-across w) (areas-across h)) '()))
    (define (areas-across side) (quotient (+ side (- world-area-size 1)) world-area-size))

    ;; layers is ((name . default-char) ...).
    (define (make-world name w h layers)
      (for-each (lambda (side key)
                  (unless (and (exact-integer? side) (<= 1 side max-side))
                    (fail key " must be a whole number from 1 to " max-side)))
                (list w h) '(:w :h))
      (let ((world (%make-world name w h '() (areas-for w h) (make-vector 16 #f) 1 0 '())))
        (for-each (lambda (l) (world-ensure-layer! world (car l) (cdr l))) layers)
        world))

    ;; Grids

    (define (world-layer world name)
      (let ((l (assq name (world-layers world))))
        (if l (cdr l) (fail "there is no layer called " name))))

    (define (char-code c)
      (let ((code (char->integer c)))
        (if (<= 32 code 126) code (fail "cells must be printable ASCII characters"))))

    (define (world-ensure-layer! world name default)
      (unless (assq name (world-layers world))
        (%layers-set! world (append (world-layers world)
                                    (list (cons name (make-bytevector (* (world-w world) (world-h world))
                                                                      (char-code default))))))))

    (define (in-map? world x y)
      (and (<= 0 x) (<= 0 y) (< x (world-w world)) (< y (world-h world))))

    ;; The character at a cell, or #f outside the map.
    (define (world-ref world name x y)
      (let ((grid (world-layer world name)))
        (and (in-map? world x y)
             (integer->char (bytevector-u8-ref grid (+ (cell x) (* (cell y) (world-w world))))))))

    (define (world-set! world name x y c)
      (unless (in-map? world x y) (fail "cell " x ", " y " is outside the map"))
      (bytevector-u8-set! (world-layer world name) (+ (cell x) (* (cell y) (world-w world))) (char-code c)))

    ;; Entities. They are never changed in place; put a new one with the same id instead.

    (define (entity-prop e name . default)
      (let ((p (assq name (entity-props e))))
        (cond (p (cdr p)) ((pair? default) (car default)) (else #f))))

    ;; A copy with one thing changed: x, y, z, angle, or a property such as :name.
    (define (entity-with e key value)
      (let ((pick (lambda (k old) (if (eq? k key) value old))))
        (make-entity (entity-id e) (entity-kind e)
                     (pick 'x (entity-x e)) (pick 'y (entity-y e)) (pick 'z (entity-z e)) (pick 'angle (entity-angle e))
                     (if (memq key '(x y z angle)) (entity-props e) (props-with (entity-props e) key value)))))

    (define (props-with props key value)
      (cond ((null? props) (list (cons key value)))
            ((eq? (caar props) key) (cons (cons key value) (cdr props)))
            (else (cons (car props) (props-with (cdr props) key value)))))

    (define (world-entity world id)
      (let ((v (%by-id world)))
        (and (< 0 id (vector-length v)) (vector-ref v id))))

    ;; Every entity, by id.
    (define (world-entities world)
      (let ((v (%by-id world)))
        (let loop ((i (- (vector-length v) 1)) (acc '()))
          (if (= i 0) acc (loop (- i 1) (let ((e (vector-ref v i))) (if e (cons e acc) acc)))))))

    (define (area-index world e)
      (+ (quotient (cell (entity-x e)) world-area-size)
         (* (quotient (cell (entity-y e)) world-area-size) (areas-across (world-w world)))))

    (define (without e es)
      (cond ((null? es) '())
            ((eq? (car es) e) (cdr es))
            (else (cons (car es) (without e (cdr es))))))

    ;; Takes the next id. Ids are never reused, so saved games can refer to them.
    (define (world-add! world kind x y z angle props)
      (let ((e (make-entity (world-next-id world) kind x y z angle props)))
        (world-put! world e)
        e))

    ;; Adds an entity, or replaces the one with its id.
    (define (world-put! world e)
      (let ((id (entity-id e)))
        (unless (in-map? world (entity-x e) (entity-y e))
          (fail "entity " id " at " (entity-x e) ", " (entity-y e) " is outside the map"))
        (unless (<= 1 id max-ids) (fail "entity ids must be from 1 to " max-ids))
        (world-remove! world id)
        (when (>= id (vector-length (%by-id world)))
          (let ((v (make-vector (* 2 (+ id 1)) #f)))
            (vector-copy! v 0 (%by-id world))
            (%by-id-set! world v)))
        (vector-set! (%by-id world) id e)
        (let ((i (area-index world e)))
          (vector-set! (%areas world) i (cons e (vector-ref (%areas world) i))))
        (%count-set! world (+ (world-entity-count world) 1))
        (when (>= id (world-next-id world)) (world-next-id-set! world (+ id 1)))))

    (define (world-remove! world id)
      (let ((e (world-entity world id)))
        (when e
          (vector-set! (%by-id world) id #f)
          (let ((i (area-index world e)))
            (vector-set! (%areas world) i (without e (vector-ref (%areas world) i))))
          (%count-set! world (- (world-entity-count world) 1)))))

    ;; Calls (proc column row entities) for each 64x64 area with entities that touches the rectangle.
    (define (world-for-each-area world x0 y0 x1 y1 proc)
      (let* ((across (areas-across (world-w world)))
             (down (areas-across (world-h world)))
             (area (lambda (v) (quotient (max 0 (cell v)) world-area-size)))
             (c0 (area x0)) (c1 (min (area x1) (- across 1))) (r1 (min (area y1) (- down 1)))
             (areas (%areas world)))
        (when (and (>= x1 0) (>= y1 0))
          (do ((r (area y0) (+ r 1))) ((> r r1))
            (do ((c c0 (+ c 1))) ((> c c1))
              (let ((es (vector-ref areas (+ c (* r across)))))
                (when (pair? es) (proc c r es))))))))

    ;; Entities in a rectangle, in no particular order.
    (define (world-in world x0 y0 x1 y1)
      (let ((found '()))
        (world-for-each-area world x0 y0 x1 y1
          (lambda (c r es)
            (for-each (lambda (e) (when (and (<= x0 (entity-x e) x1) (<= y0 (entity-y e) y1))
                                    (set! found (cons e found))))
                      es)))
        found))

    ;; Entities within radius cells of a point, in no particular order.
    (define (world-near world x y radius)
      (let ((r2 (* radius radius)))
        (let loop ((es (world-in world (- x radius) (- y radius) (+ x radius) (+ y radius))) (acc '()))
          (if (null? es)
              acc
              (let ((dx (- (entity-x (car es)) x)) (dy (- (entity-y (car es)) y)))
                (loop (cdr es) (if (<= (+ (* dx dx) (* dy dy)) r2) (cons (car es) acc) acc)))))))

    ;; Files

    (define (grid->rows world grid)
      (let ((w (world-w world)))
        (let loop ((y (- (world-h world) 1)) (acc '()))
          (if (< y 0) acc (loop (- y 1) (cons (utf8->string grid (* y w) (* (+ y 1) w)) acc))))))

    (define (world->dron world)
      (vector '^World
        (list->vector
          (append
            (list (cons ':version 1) (cons ':name (world-name world)) (cons ':w (world-w world)) (cons ':h (world-h world))
                  (cons ':layers (list->vector (map (lambda (l) (cons (car l) (grid->rows world (cdr l)))) (world-layers world))))
                  (cons ':next-id (world-next-id world))
                  (cons ':entities (map entity->dron (world-entities world))))
            (%extra world)))))

    (define (entity->dron e)
      (vector (cons ':id (entity-id e)) (cons ':kind (entity-kind e))
              (cons ':x (entity-x e)) (cons ':y (entity-y e)) (cons ':z (entity-z e)) (cons ':angle (entity-angle e))
              (cons ':props (list->vector (entity-props e)))))

    (define world-keys '(:version :name :w :h :layers :next-id :entities))
    (define entity-keys '(:id :kind :x :y :z :angle :props))
    (define missing (list 'missing))

    ;; Reads a key and checks it, or says where and why it is wrong.
    (define (need where m key ok? what)
      (let ((v (dron-ref m key missing)))
        (cond ((eq? v missing) (fail where "is missing " key))
              ((ok? v) v)
              (else (fail where key " must be " what)))))

    (define (entries where m)
      (unless (dron-map? m) (fail where "must be a map"))
      (vector->list m))

    (define (whole? v) (and (exact-integer? v) (> v 0)))

    (define (dron->world v)
      (unless (and (dron-tag? v) (eq? (dron-tag-name v) 'World) (dron-map? (dron-tag-value v)))
        (fail "this is not a world file; it should start with ^World"))
      (let* ((m (dron-tag-value v))
             (version (need "the file " m ':version whole? "a whole number")))
        (unless (= version 1) (fail "this file is version " version ", and this program reads version 1"))
        (let ((world (make-world (need "the file " m ':name string? "text")
                                 (need "the file " m ':w exact-integer? "a whole number")
                                 (need "the file " m ':h exact-integer? "a whole number") '()))
              (next-id (need "the file " m ':next-id whole? "a whole number above 0")))
          (%layers-set! world
            (map (lambda (l) (cons (car l) (rows->grid world (car l) (cdr l))))
                 (entries ":layers " (need "the file " m ':layers dron-map? "a map"))))
          (for-each (lambda (d) (let ((e (dron->entity d)))
                                  (unless (< (entity-id e) next-id) (fail "entity " (entity-id e) " is not below :next-id " next-id))
                                  (when (world-entity world (entity-id e)) (fail "entity " (entity-id e) " is in the file twice"))
                                  (world-put! world e)))
                    (need "the file " m ':entities list? "a list"))
          (world-next-id-set! world next-id)
          (%extra-set! world (let loop ((es (entries "the file " m)))
                               (cond ((null? es) '())
                                     ((memq (caar es) world-keys) (loop (cdr es)))
                                     (else (cons (car es) (loop (cdr es)))))))
          world)))

    (define (rows->grid world name rows)
      (unless (and (list? rows) (= (length rows) (world-h world))) (fail "layer " name " must have " (world-h world) " rows"))
      (let* ((w (world-w world)) (grid (make-bytevector (* w (world-h world)))))
        (let loop ((y 0) (rows rows))
          (when (pair? rows)
            (let ((bytes (if (string? (car rows)) (string->utf8 (car rows)) (bytevector))))
              ;; As many bytes as characters means all of it is ASCII.
              (unless (and (= (bytevector-length bytes) w) (= (string-length (car rows)) w))
                (fail "layer " name " row " (+ y 1) " must be " w " ASCII characters"))
              (bytevector-copy! grid (* y w) bytes))
            (loop (+ y 1) (cdr rows))))
        grid))

    (define (dron->entity d)
      (unless (dron-map? d) (fail "each entity must be a map"))
      (let* ((id (need "an entity " d ':id whole? "a whole number above 0"))
             (where (string-append "entity " (number->string id) " "))
             (number (lambda (key) (need where d key real? "a number"))))
        (for-each (lambda (p) (unless (memq (car p) entity-keys)
                                (fail where "has an unknown key " (car p) "; its own data goes in :props")))
                  (vector->list d))
        (make-entity id (need where d ':kind symbol? "a name")
                     (number ':x) (number ':y) (number ':z) (number ':angle)
                     (let ((props (entries (string-append where ":props ") (need where d ':props dron-map? "a map"))))
                       (for-each (lambda (p) (unless (symbol? (car p)) (fail where ":props keys must be keywords"))) props)
                       props))))

    ;; Reads a text or binary file.
    (define (world-load path) (dron->world (dron-read-file path)))
    ;; format is binary, text, or pretty.
    (define (world-save world path format) (dron-write-file path (world->dron world) format))

    ;; Makes world the same as other, for anyone holding on to it.
    (define (world-replace! world other)
      (%name-set! world (world-name other))
      (%w-set! world (world-w other))
      (%h-set! world (world-h other))
      (%layers-set! world (world-layers other))
      (%areas-set! world (%areas other))
      (%by-id-set! world (%by-id other))
      (world-next-id-set! world (world-next-id other))
      (%count-set! world (world-entity-count other))
      (%extra-set! world (%extra other)))))
