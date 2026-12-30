;; (komodo world) - a grid world and the entities in it.
;;
;; A world is `width` by `height` cells. It has named layers, each a bytevector with one byte per cell, row by row, so
;; cell (x y) is byte y * width + x. Entities have continuous positions in cells: (2.5 3.5) is the middle of cell (2 3).
;; x grows to the right of the map, y down it, and z up from it. An angle is in degrees: 0 faces +x and 90 faces +y.
;;
;; An entity is never changed in place. Make a changed copy with entity-with and store it with world-put-entity!.
(define-library (komodo world)
  (export make-world world? world-width world-height
          world-layer-names world-layer world-cell world-cell-set! world-touch! world-revision
          make-entity entity? entity-id entity-kind entity-x entity-y entity-z entity-angle entity-props
          entity-prop entity-with entity-with-prop
          world-entities world-entity-count world-entity world-entity-index world-next-id
          world-add-entity! world-put-entity! world-remove-entity!
          world->dron dron->world world->string string->world world-load world-save
          world-assign!)
  (import (scheme base) (summa dron) (komodo internal))
  (begin
    (define-record-type world
      (%make-world width height layers entities revision)
      world?
      (width world-width %set-width!)
      (height world-height %set-height!)
      (layers %layers %set-layers!)          ; alist of name to bytevector
      (entities world-entities %set-entities!) ; vector, in file order
      (revision world-revision %set-revision!))

    (define (fail who text . irritants)
      (apply error (string-append who " - " text) irritants))

    (define (side? n) (and (exact-integer? n) (<= 1 n 32768)))

    ;; `layers` is a list of (name . fill), where fill is a character or a byte.
    (define (make-world width height layers)
      (unless (and (side? width) (side? height))
        (fail "make-world" "the width and height must be integers from 1 to 32768" width height))
      (%make-world width height
                   (map (lambda (l)
                          (let ((fill (if (char? (cdr l)) (char->integer (cdr l)) (cdr l))))
                            (cons (car l) (make-bytevector (* width height) fill))))
                        layers)
                   (vector) 0))

    ;; ── Cells ──

    (define (world-layer-names w) (map car (%layers w)))

    ;; The layer's own bytes, not a copy. Call world-touch! after writing to them directly. Loading a world replaces
    ;; them, so do not keep them from one frame to the next.
    (define (world-layer w name)
      (let ((l (assq name (%layers w))))
        (if l (cdr l) (fail "world-layer" "no such layer" name))))

    (define (inside? w x y) (and (<= 0 x) (< x (world-width w)) (<= 0 y) (< y (world-height w))))

    ;; The byte at a cell, or #f outside the world.
    (define (world-cell w name x y)
      (and (inside? w x y)
           (bytevector-u8-ref (world-layer w name) (+ x (* y (world-width w))))))

    (define (world-cell-set! w name x y byte)
      (unless (inside? w x y) (fail "world-cell-set!" "outside the world" x y))
      (bytevector-u8-set! (world-layer w name) (+ x (* y (world-width w))) byte)
      (world-touch! w))

    ;; The revision is a number that grows with every change, so a game can tell when to rebuild what it draws.
    (define (world-touch! w) (%set-revision! w (+ 1 (world-revision w))))

    ;; ── Entities: #(id kind x y z angle props) ──

    (define (coordinate v)
      (unless (and (real? v) (< -1e15 v 1e15)) (fail "entity" "a position or angle must be a finite number" v))
      (if (or (exact-integer? v) (inexact? v)) v (inexact v)))

    ;; `props` is an alist of symbol to value: a number, string, symbol, boolean, or anything else DRON can hold.
    (define (make-entity id kind x y z angle props)
      (unless (and (exact-integer? id) (> id 0)) (fail "entity" "an ID must be a positive integer" id))
      (unless (symbol? kind) (fail "entity" "a kind must be a symbol" kind))
      (unless (and (list? props) (every-key? props)) (fail "entity" "properties must be an alist with symbol keys" props))
      (vector id kind (coordinate x) (coordinate y) (coordinate z) (coordinate angle) props))

    (define (every-key? props)
      (or (null? props)
          (and (pair? (car props)) (symbol? (caar props)) (every-key? (cdr props)))))

    (define (entity? v) (and (vector? v) (= (vector-length v) 7) (exact-integer? (vector-ref v 0))))
    (define (entity-id e) (vector-ref e 0))
    (define (entity-kind e) (vector-ref e 1))
    (define (entity-x e) (vector-ref e 2))
    (define (entity-y e) (vector-ref e 3))
    (define (entity-z e) (vector-ref e 4))
    (define (entity-angle e) (vector-ref e 5))
    (define (entity-props e) (vector-ref e 6))

    (define (entity-prop e key . default)
      (let ((p (assq key (entity-props e))))
        (cond (p (cdr p)) ((pair? default) (car default)) (else #f))))

    ;; (entity-with e 'x 1.5 'angle 90) returns a copy with those fields changed.
    (define (entity-with e . changes)
      (let loop ((c changes)
                 (id (entity-id e)) (kind (entity-kind e)) (x (entity-x e)) (y (entity-y e))
                 (z (entity-z e)) (angle (entity-angle e)) (props (entity-props e)))
        (if (null? c)
            (make-entity id kind x y z angle props)
            (let ((v (cadr c)) (rest (cddr c)))
              (case (car c)
                ((id) (loop rest v kind x y z angle props))
                ((kind) (loop rest id v x y z angle props))
                ((x) (loop rest id kind v y z angle props))
                ((y) (loop rest id kind x v z angle props))
                ((z) (loop rest id kind x y v angle props))
                ((angle) (loop rest id kind x y z v props))
                ((props) (loop rest id kind x y z angle v))
                (else (fail "entity-with" "no such field" (car c))))))))

    (define (entity-with-prop e key value)
      (entity-with e 'props
                   (let loop ((ps (entity-props e)))
                     (cond ((null? ps) (list (cons key value)))
                           ((eq? (caar ps) key) (cons (cons key value) (cdr ps)))
                           (else (cons (car ps) (loop (cdr ps))))))))

    (define (world-entity-count w) (vector-length (world-entities w)))
    (define (world-entity-index w id) (%entity-index (world-entities w) id))
    (define (world-next-id w) (%entity-next-id (world-entities w)))

    (define (world-entity w id)
      (let ((i (world-entity-index w id)))
        (and i (vector-ref (world-entities w) i))))

    ;; Adds an entity with the next free ID and returns it.
    (define (world-add-entity! w kind x y z angle props)
      (let ((e (make-entity (world-next-id w) kind x y z angle props)))
        (world-put-entity! w e)
        e))

    ;; Replaces the entity that has e's ID. With none, inserts `e` at `index`, or at the end.
    (define (world-put-entity! w e . index)
      (let* ((all (world-entities w)) (n (vector-length all)) (at (world-entity-index w (entity-id e))))
        (if at
            (vector-set! all at e)
            (let ((i (if (pair? index) (min (car index) n) n)))
              (%set-entities! w (if (= i n)
                                    (vector-append all (vector e))
                                    (vector-append (vector-copy all 0 i) (vector e) (vector-copy all i n))))))
        (world-touch! w)))

    ;; Returns #f if there was no such entity.
    (define (world-remove-entity! w id)
      (let* ((all (world-entities w)) (i (world-entity-index w id)))
        (and i
             (begin
               (%set-entities! w (vector-append (vector-copy all 0 i) (vector-copy all (+ i 1))))
               (world-touch! w)
               #t))))

    ;; ── DRON ──

    (define key dron-keyword)

    (define (world->dron w)
      (dron-tagged
       'World
       (dron-map
        (cons (key 'width) (world-width w))
        (cons (key 'height) (world-height w))
        (cons (key 'layers)
              (apply dron-map
                     (map (lambda (l)
                            (cons (key (car l)) (%layer->rows (cdr l) (world-width w) (world-height w))))
                          (%layers w))))
        (cons (key 'entities) (map entity->dron (vector->list (world-entities w)))))))

    (define (entity->dron e)
      (let ((fields (list (cons (key 'id) (entity-id e))
                          (cons (key 'kind) (entity-kind e))
                          (cons (key 'x) (entity-x e))
                          (cons (key 'y) (entity-y e))
                          (cons (key 'z) (entity-z e))
                          (cons (key 'angle) (entity-angle e))))
            (props (map (lambda (p) (cons (key (car p)) (cdr p))) (entity-props e))))
        (apply dron-map
               (if (null? props)
                   fields
                   (append fields (list (cons (key 'props) (apply dron-map props))))))))

    ;; The entries of a map as an alist with symbol keys. A key outside `known` is an error, because the world would
    ;; lose it on the next save. #f allows any key.
    (define (fields what m known)
      (unless (dron-map? m) (fail "world" (string-append what " must be a map") m))
      (map (lambda (entry)
             (unless (and (dron-keyword? (car entry))
                          (or (not known) (memq (dron-keyword-name (car entry)) known)))
               (fail "world" (string-append what " has an unknown key") (car entry)))
             (cons (dron-keyword-name (car entry)) (cdr entry)))
           (dron-map-entries m)))

    (define (field what fs name)
      (let ((f (assq name fs)))
        (if f (cdr f) (fail "world" (string-append what " is missing a key") name))))

    (define (field-or fs name default)
      (let ((f (assq name fs))) (if f (cdr f) default)))

    (define (dron->entity d)
      (let ((fs (fields "an entity" d '(id kind x y z angle props))))
        (make-entity (field "an entity" fs 'id) (field "an entity" fs 'kind)
                     (field "an entity" fs 'x) (field "an entity" fs 'y)
                     (field-or fs 'z 0.0) (field-or fs 'angle 0.0)
                     (let ((p (assq 'props fs))) (if p (fields "an entity's properties" (cdr p) #f) '())))))

    (define (dron->world d)
      (unless (and (dron-tagged? d) (eq? (dron-tagged-tag d) 'World)) (fail "world" "this is not a ^World"))
      (let* ((fs (fields "the world" (dron-tagged-value d) '(width height layers entities)))
             (width (field "the world" fs 'width))
             (height (field "the world" fs 'height))
             (listed (field-or fs 'entities '()))
             (layers (map (lambda (l)
                            (cons (car l)
                                  (guard (e ((error-object? e)
                                             (fail "world" (string-append "layer " (symbol->string (car l)) ": "
                                                                          (error-object-message e)))))
                                    (%rows->layer (cdr l) width height))))
                          (fields "the layers" (field "the world" fs 'layers) #f))))
        (unless (and (side? width) (side? height))
          (fail "world" "the width and height must be integers from 1 to 32768" width height))
        (unless (list? listed) (fail "world" "the entities must be a list"))
        (let* ((entities (list->vector (map dron->entity listed)))
               (repeated (%entity-repeated-id entities)))
          (when repeated (fail "world" "two entities have the same ID" repeated))
          (%make-world width height layers entities 0))))

    (define (world->string w) (string-append (dron-format (world->dron w) #t) "\n"))
    (define (string->world text) (dron->world (dron-parse text)))

    ;; Text and binary files both load. Saving writes binary to a .dronb path and text to a .dron path.
    (define (world-load path) (dron->world (dron-read-file path)))
    (define (world-save w path) (dron-write-file path (world->dron w)))

    ;; Gives `to` everything in `from`. The two then share layers, so a cell set in one is set in both.
    (define (world-assign! to from)
      (%set-width! to (world-width from))
      (%set-height! to (world-height from))
      (%set-layers! to (%layers from))
      (%set-entities! to (vector-copy (world-entities from)))
      (world-touch! to))))
