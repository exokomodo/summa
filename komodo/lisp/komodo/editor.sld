;; (komodo editor) - an in-game editor for a (komodo world).
;;
;; A cartridge calls make-editor once, then editor-draw! at the end of km-draw. While the editor is open the
;; cartridge should not update its game. See "World Editor" in komodo/DOCS.md for the description it takes.
(define-library (komodo editor)
  (export make-editor
          editor-open! editor-close! editor-open? editor-draw!
          editor-world editor-view editor-camera editor-tool editor-selected editor-message editor-path
          editor-dirty? editor-can-undo? editor-can-redo?
          editor-undo! editor-redo! editor-save! editor-load! editor-export!)
  (import (scheme base) (scheme inexact) (scheme cxr) (summa dron) (komodo) (komodo world) (komodo internal))
  (begin
    (define LEFT 220)      ; width of the tool panel
    (define RIGHT 220)     ; width of the inspector
    (define STATUS 24)     ; height of the status bar
    (define MAX-BRUSH 64)
    (define DRAG-START 3)  ; pixels the pointer must move before a press becomes a drag
    (define THEME '((preset . "midnight") (padding . 8) (spacing . 4) (widget-padding-x . 4)))
    (define UNKNOWN '(255 0 255))

    (define (exact-floor n) (exact (floor n)))
    (define (clamp n lo hi) (cond ((< n lo) lo) ((> n hi) hi) (else n)))
    (define (hundredths n) (/ (round (* n 100.0)) 100.0))
    (define (radians d) (/ (* d 3.141592653589793) 180.0))
    (define (degrees r) (/ (* r 180.0) 3.141592653589793))
    (define (assq-ref alist key default) (let ((p (assq key alist))) (if p (cdr p) default)))
    (define (key k) (if (char? k) (char->integer k) k))
    (define (pressed? k) (km/key-pressed? (key k)))
    (define (down? . ks) (and (pair? ks) (or (km/key-down? (key (car ks))) (apply down? (cdr ks)))))
    (define (command?) (>= (modulo (km/mods) 16) 8))           ; Command
    (define (control?) (>= (modulo (km/mods) 4) 2))
    (define (shift?) (odd? (km/mods)))

    (define (position-of x xs)
      (let loop ((xs xs) (i 0))
        (cond ((null? xs) -1) ((equal? x (car xs)) i) (else (loop (cdr xs) (+ i 1))))))

    ;; ── The cartridge's description ──

    (define (bad text . irritants) (apply error (string-append "make-editor - " text) irritants))

    ;; A layer is #(name kind palette lo hi first tiles). `first` is the byte that erasing writes. A height layer has
    ;; bytes from lo to hi and no tiles.
    (define (layer-name l) (vector-ref l 0))
    (define (heights? l) (eq? (vector-ref l 1) 'heights))
    (define (layer-palette l) (vector-ref l 2))
    (define (layer-lo l) (vector-ref l 3))
    (define (layer-hi l) (vector-ref l 4))
    (define (layer-first l) (vector-ref l 5))
    (define (layer-tiles l) (vector-ref l 6))

    (define (cell-byte c)
      (let ((n (if (char? c) (char->integer c) c)))
        (unless (and (exact-integer? n) (<= 0 n 255)) (bad "a cell must be a character up to U+00FF" c))
        n))

    (define (palette-set! pal byte color)
      (let loop ((i 0) (c color))
        (when (and (pair? c) (< i 4))
          (bytevector-u8-set! pal (+ (* byte 4) i) (car c))
          (loop (+ i 1) (cdr c)))))

    (define (read-layer d)
      (unless (and (list? d) (>= (length d) 3) (symbol? (car d)))
        (bad "a layer must be (name tiles tile ...) or (name heights low high)" d))
      (let ((pal (make-bytevector 1024 255)))
        (do ((i 0 (+ i 1))) ((= i 256)) (palette-set! pal i UNKNOWN))
        (case (cadr d)
          ((tiles)
           (let ((tiles (map (lambda (t)
                               (unless (and (list? t) (>= (length t) 5) (string? (cadr t)))
                                 (bad "a tile must be (character label red green blue [alpha])" t))
                               (palette-set! pal (cell-byte (car t)) (cddr t))
                               (cons (cell-byte (car t)) (cdr t)))
                             (cddr d))))
             (vector (car d) 'tiles pal 0 255 (caar tiles) tiles)))
          ((heights)
           (let ((lo (cell-byte (caddr d))) (hi (cell-byte (cadddr d))))
             (unless (< lo hi) (bad "a height layer's low must be below its high" d))
             (do ((i lo (+ i 1))) ((> i hi))
               (let ((v (+ 16 (quotient (* 232 (- i lo)) (- hi lo)))))
                 (palette-set! pal i (list v v (min 255 (exact (+ v 12))) 190))))
             (vector (car d) 'heights pal lo hi lo '())))
          (else (bad "a layer's kind must be tiles or heights" d)))))

    ;; A kind is (name label (red green blue) property ...), and a property is one of
    ;; (name number default [low high]), (name text default), (name choice first other ...), (name switch default).
    (define (check-kind k)
      (unless (and (list? k) (>= (length k) 3) (symbol? (car k)) (string? (cadr k))
                   (list? (caddr k)) (= (length (caddr k)) 3))
        (bad "an entity kind must be (name label (red green blue) property ...)" k))
      (for-each (lambda (p)
                  (unless (and (list? p) (>= (length p) 3) (symbol? (car p))
                               (memq (cadr p) '(number text choice switch)))
                    (bad "a property must be (name number|text|choice|switch default ...)" p)))
                (cdddr k)))

    (define (default-props k) (map (lambda (p) (cons (car p) (caddr p))) (cdddr k)))

    ;; How to edit a property the kind does not describe.
    (define (guess-property name value)
      (cond ((number? value) (list name 'number value))
            ((string? value) (list name 'text value))
            ((boolean? value) (list name 'switch value))
            (else (list name 'unknown value))))

    ;; ── The editor ──

    (define (editor-open! ed) (ed 'open!))
    (define (editor-close! ed) (ed 'close!))
    (define (editor-open? ed) (ed 'open?))
    (define (editor-draw! ed) (ed 'draw!))
    (define (editor-world ed) (ed 'world))
    (define (editor-view ed) (ed 'view))
    (define (editor-camera ed) (ed 'camera))
    (define (editor-tool ed) (ed 'tool))
    (define (editor-selected ed) (ed 'selected))
    (define (editor-message ed) (ed 'message))
    (define (editor-path ed) (ed 'path))
    (define (editor-dirty? ed) (ed 'dirty?))
    (define (editor-can-undo? ed) (ed 'can-undo?))
    (define (editor-can-redo? ed) (ed 'can-redo?))
    (define (editor-undo! ed) (ed 'undo!))
    (define (editor-redo! ed) (ed 'redo!))
    ;; These three return #t, or #f after setting the message to what went wrong.
    (define (editor-save! ed . path) (apply ed 'save! path))
    (define (editor-load! ed . path) (apply ed 'load! path))
    (define (editor-export! ed . path) (apply ed 'export! path))

    (define (make-editor world options)
      (define layers (list->vector (map read-layer (assq-ref options 'layers '()))))
      (define kinds (assq-ref options 'kinds '()))
      (define path (assq-ref options 'path "world.dron"))
      (define draw-world (assq-ref options 'draw #f))
      (define fly-to-world (assq-ref options 'screen->world #f))
      (define fly-to-screen (assq-ref options 'world->screen #f))
      (define kind-colors (map (lambda (k) (cons (car k) (caddr k))) kinds))

      (define open #f)
      (define captured #f)      ; whether the game held the mouse when the editor opened
      (define view 'map)
      (define tool 'paint)
      (define at-layer 0)
      (define paints #f)        ; per layer, the byte that painting writes
      (define kind (and (pair? kinds) (car kinds)))
      (define brush 0)
      (define snap #t)
      (define selected #f)      ; an entity ID
      (define message "")
      (define panel-scroll 0.0)
      (define inspector-scroll 0.0)

      ;; Each undo step is (undo . redo), two procedures. `undos` and the lists in `redos` keep their pairs, so the
      ;; world matches the file exactly when `undos` is the pair it was at the last save.
      (define undos '())
      (define redos '())
      (define saved '())
      (define merge #f)         ; (key . entity before) of a step that more typing in the same field extends
      (define edit #f)          ; #(key text value) of the field being typed in, whose text may not be a number yet
      (define action #f)        ; #(update end cancel) while the mouse is held on the world
      (define preview #f)       ; corner cells of the rectangle being dragged
      (define panning #f)

      (define last-x #f)
      (define last-y 0)
      (define vx LEFT) (define vy 0) (define vw 1) (define vh 1)
      (define map-x 0) (define map-y 0) (define map-scale #f)   ; cell at the middle of the view, pixels per cell
      (define map-texture 0)
      (define map-drawn #f)     ; what the texture shows
      (define fly-x 0) (define fly-y 0) (define fly-z 12.0) (define fly-yaw 0.0) (define fly-pitch -35.0)
      (define fly-speed 12.0)

      (define (layer) (vector-ref layers at-layer))
      (define (camera) (list fly-x fly-y fly-z fly-yaw fly-pitch))

      (define (check-layers w)
        (vector-for-each
         (lambda (l)
           (unless (memq (layer-name l) (world-layer-names w)) (error "the world has no layer" (layer-name l))))
         layers))

      ;; ── Undo ──

      (define (push-step! undo redo)
        (set! undos (cons (cons undo redo) undos))
        (set! redos '())
        (set! merge #f))

      (define (set-entity! id e index)
        (if e
            (begin (world-put-entity! world e index) (set! selected id))
            (world-remove-entity! world id)))

      ;; Changes one entity from `before` to `after`, where #f means there is none. A step with the same `key` as the
      ;; last one is joined to it.
      (define (change-entity! id before after index key)
        (set-entity! id after index)
        (let* ((joined (and key merge (equal? key (car merge))))
               (before (if joined (cdr merge) before)))
          (when joined (set! undos (cdr undos)))
          (if (equal? before after)
              (begin (set! merge #f) (set! redos '()))
              (begin
                (push-step! (lambda () (set-entity! id before index)) (lambda () (set-entity! id after index)))
                (when key (set! merge (cons key before)))))))

      (define (commit-cells! name before)
        (let ((patch (%layer-diff before (world-layer world name))))
          (when patch
            (let ((toggle (lambda () (%layer-patch! (world-layer world name) patch) (world-touch! world))))
              (push-step! toggle toggle)))))

      (define (undo!)
        (finish!)
        (when (pair? undos)
          (let ((step undos))
            ((caar step))
            (set! undos (cdr step))
            (set! redos (cons step redos))
            (settle!))))

      (define (redo!)
        (finish!)
        (when (pair? redos)
          (let ((step (car redos)))
            ((cdar step))
            (set! undos step)
            (set! redos (cdr redos))
            (settle!))))

      (define (settle!) (set! merge #f) (set! edit #f))

      ;; ── Files ──

      (define (attempt done thunk)
        (guard (e (#t (set! message (if (error-object? e)
                                        (apply string-append (error-object-message e)
                                               (map (lambda (i) (string-append " " (show i))) (error-object-irritants e)))
                                        "failed"))
                      #f))
          (thunk)
          (set! message done)
          #t))

      (define (show v)
        (cond ((string? v) v) ((symbol? v) (symbol->string v)) ((number? v) (dron-format v)) (else "")))

      (define (save! . to)
        (finish!)
        (when (pair? to) (set! path (car to)))
        (attempt (string-append "Saved " path)
                 (lambda () (world-save world path) (set! saved undos) (settle!))))

      ;; Loading is a step like any other, so undo brings back what was there.
      (define (load! . from)
        (finish!)
        (when (pair? from) (set! path (car from)))
        (attempt (string-append "Loaded " path)
                 (lambda ()
                   (let ((new (world-load path)) (old (make-world 1 1 '())))
                     (check-layers new)
                     (world-assign! old world)
                     (let ((put! (lambda (w)
                                   (lambda () (world-assign! world w) (set! map-scale #f) (set! selected #f)))))
                       ((put! new))
                       (push-step! (put! old) (put! new))
                       (set! saved undos)
                       (settle!))))))

      (define (export-path)
        (let ((n (string-length path)))
          (cond ((and (> n 6) (string=? (substring path (- n 6) n) ".dronb")) (substring path 0 (- n 1)))
                ((and (> n 5) (string=? (substring path (- n 5) n) ".dron"))
                 (string-append (substring path 0 (- n 5)) "-export.dron"))
                (else (string-append path ".dron")))))

      (define (export! . to)
        (finish!)
        (let ((to (if (pair? to) (car to) (export-path))))
          (attempt (string-append "Exported " to) (lambda () (world-save world to)))))

      ;; ── Views ──

      (define (in-view? x y) (and (<= vx x) (< x (+ vx vw)) (<= vy y) (< y (+ vy vh))))

      (define (fit-scale) (* 0.96 (min (/ vw (world-width world)) (/ vh (world-height world)))))

      (define (place-view!)
        (set! vw (max 16 (- (km/width) LEFT RIGHT)))
        (set! vh (max 16 (- (km/height) STATUS)))
        (unless map-scale (frame-world!))
        ;; One cell fills the view at most, and the whole world fits at least.
        (set! map-scale (clamp map-scale (min 1.0 (fit-scale)) (inexact (min vw vh))))
        (set! map-x (clamp map-x 0 (world-width world)))
        (set! map-y (clamp map-y 0 (world-height world))))

      (define (frame-world!)
        (set! map-scale (fit-scale))
        (set! map-x (/ (world-width world) 2.0))
        (set! map-y (/ (world-height world) 2.0))
        (set! fly-x map-x)
        (set! fly-y map-y))

      (define (map-left) (- map-x (/ vw 2.0 map-scale)))
      (define (map-top) (- map-y (/ vh 2.0 map-scale)))

      ;; The world point (x y z) under the pointer, or #f.
      (define (to-world sx sy)
        (if (eq? view 'map)
            (list (+ (map-left) (/ (- sx vx) map-scale)) (+ (map-top) (/ (- sy vy) map-scale)) 0.0)
            (let ((p (fly-to-world (camera) sx sy)))
              (and p
                   (list (clamp (car p) -1e6 1e6) (clamp (cadr p) -1e6 1e6) (if (pair? (cddr p)) (caddr p) 0.0))))))

      ;; The pixel (x y) of a world point, or #f.
      (define (to-screen x y z)
        (if (eq? view 'map)
            (list (+ vx (* (- x (map-left)) map-scale)) (+ vy (* (- y (map-top)) map-scale)))
            (fly-to-screen (camera) x y z)))

      (define (set-view! v)
        (cond ((eq? v view) #f)
              ((and (eq? v 'fly) (not (and draw-world fly-to-world fly-to-screen)))
               (set! message "This cartridge has no fly view"))
              ((eq? v 'fly) (set! fly-x map-x) (set! fly-y map-y) (set! view v))
              (else (set! map-x fly-x) (set! map-y fly-y) (set! view v))))

      (define (zoom! factor sx sy)
        (let ((p (to-world sx sy)))
          (set! map-scale (* map-scale factor))
          (place-view!)
          (let ((q (to-world sx sy)))
            (set! map-x (+ map-x (- (car p) (car q))))
            (set! map-y (+ map-y (- (cadr p) (cadr q)))))))

      (define (fly! forward side up)
        (let* ((yaw (radians fly-yaw)) (pitch (radians fly-pitch)))
          (set! fly-x (+ fly-x (- (* forward (cos yaw) (cos pitch)) (* side (sin yaw)))))
          (set! fly-y (+ fly-y (* forward (sin yaw) (cos pitch)) (* side (cos yaw))))
          (set! fly-z (+ fly-z (* forward (sin pitch)) up))))

      (define (axis neg pos) (- (if pos 1 0) (if neg 1 0)))

      (define (move-camera! mx my dx dy over keys?)
        (let ((side (if keys? (axis (down? #\a 128) (down? #\d 129)) 0))
              (ahead (if keys? (axis (down? #\s 131) (down? #\w 130)) 0))
              (up (if keys? (axis (down? #\q) (down? #\e)) 0))
              (wheel (if over (km/scroll-y) 0))
              (step (* (km/dt) (if (shift?) 4 1))))
          (if (eq? view 'map)
              (let ((pan (/ (* 600 step) map-scale)))
                (when panning
                  (set! map-x (- map-x (/ dx map-scale)))
                  (set! map-y (- map-y (/ dy map-scale))))
                (set! map-x (+ map-x (* side pan)))
                (set! map-y (- map-y (* ahead pan)))
                (unless (zero? wheel) (zoom! (expt 1.25 wheel) mx my))
                (unless (zero? up) (zoom! (expt 4.0 (* up step)) (+ vx (/ vw 2)) (+ vy (/ vh 2)))))
              (let ((far (* fly-speed step)))
                (when panning
                  (set! fly-yaw (+ fly-yaw (* 0.25 dx)))
                  (set! fly-yaw (- fly-yaw (* 360 (floor (/ fly-yaw 360)))))
                  (set! fly-pitch (clamp (- fly-pitch (* 0.25 dy)) -89.0 89.0)))
                (fly! (+ (* ahead far) (* wheel 0.1 fly-speed)) (* side far) (* up far)))))
        ;; Last, so that the way the pointer came before the press does not count.
        (when (and over (or (km/mouse-pressed? 1) (km/mouse-pressed? 2))) (set! panning #t))
        (unless (or (km/mouse-down? 1) (km/mouse-down? 2)) (set! panning #f)))

      ;; ── Tools ──

      (define (terrain-tool? t) (memq t '(paint erase rect raise lower)))

      (define (first-heights)
        (let loop ((i 0))
          (cond ((= i (vector-length layers)) #f) ((heights? (vector-ref layers i)) i) (else (loop (+ i 1))))))

      (define (set-tool! t)
        (cond ((and (terrain-tool? t) (zero? (vector-length layers))) (set! message "This cartridge has no layers"))
              ((and (memq t '(raise lower)) (not (heights? (layer))))
               (if (first-heights)
                   (begin (set! at-layer (first-heights)) (set! tool t))
                   (set! message "This cartridge has no height layer")))
              ((and (eq? t 'place) (not kind)) (set! message "This cartridge has no entity kinds"))
              (else (set! tool t))))

      (define (set-layer! i)
        (set! at-layer i)
        (when (and (memq tool '(raise lower)) (not (heights? (layer)))) (set! tool 'paint)))

      (define (cell-of p) (cons (exact-floor (car p)) (exact-floor (cadr p))))
      (define (paint-byte) (if (eq? tool 'erase) (layer-first (layer)) (vector-ref paints at-layer)))

      (define (finish!) (when action (let ((a action)) (set! action #f) ((vector-ref a 1)))))
      (define (cancel!) (let ((a action)) (set! action #f) ((vector-ref a 2))))

      (define (begin-cells! update-with)
        (let* ((name (layer-name (layer))) (cells (world-layer world name)) (before (bytevector-copy cells)))
          (update-with cells before
                       (lambda () (commit-cells! name before))
                       (lambda () (bytevector-copy! cells 0 before) (world-touch! world)))))

      (define (begin-stroke! p)
        (begin-cells!
         (lambda (cells before commit! revert!)
           (let ((l (layer)) (at (cell-of p)) (byte (paint-byte))
                 (step (case tool ((raise) 1) ((lower) -1) (else 0))))
             (define (stamp! from to)
               (%layer-brush! cells before (world-width world) (world-height world)
                              (car from) (cdr from) (car to) (cdr to) brush step byte (layer-lo l) (layer-hi l))
               (world-touch! world))
             (stamp! at at)
             (set! action (vector (lambda (p mx my)
                                    (when p
                                      (let ((to (cell-of p)))
                                        (unless (equal? to at) (stamp! at to) (set! at to)))))
                                  commit! revert!))))))

      (define (begin-rect! p)
        (let ((from (cell-of p)))
          (set! preview (cons from from))
          (set! action
                (vector (lambda (p mx my) (when p (set! preview (cons from (cell-of p)))))
                        (lambda ()
                          (let ((to (cdr preview)))
                            (set! preview #f)
                            (begin-cells!
                             (lambda (cells before commit! revert!)
                               (%layer-rect! cells (world-width world) (world-height world)
                                             (car from) (cdr from) (car to) (cdr to) (paint-byte))
                               (world-touch! world)
                               (commit!)))))
                        (lambda () (set! preview #f))))))

      (define (select! id)
        (unless (equal? id selected) (%ui-blur!) (settle!))
        (set! selected id))

      (define (snapped n limit)
        (if snap
            (+ 0.5 (clamp (exact-floor n) 0 (- limit 1)))
            (hundredths (clamp n 0 limit))))
      (define (moved-to e x y)
        (entity-with e 'x (snapped x (world-width world)) 'y (snapped y (world-height world))))

      (define (aimed-at e p)
        (let ((dx (- (car p) (entity-x e))) (dy (- (cadr p) (entity-y e))))
          (if (and (zero? dx) (zero? dy))
              e
              (let* ((step (if snap 15.0 1.0)) (a (* step (round (/ (degrees (atan dy dx)) step)))))
                (entity-with e 'angle (if (< a 0) (+ a 360.0) (+ a 0.0)))))))

      ;; The entity under the pointer. In the fly view that is the one whose position is drawn nearest to it.
      ;; ponytail: calls the cartridge once per entity on each click; give it only those near the camera if that drags.
      (define (pick p mx my)
        (if (eq? view 'map)
            (%entity-pick (world-entities world) (car p) (cadr p) (max 0.5 (/ 8 map-scale)))
            (let ((best #f) (near (* 28 28)))
              (vector-for-each
               (lambda (e)
                 (let ((s (to-screen (entity-x e) (entity-y e) (entity-z e))))
                   (when s
                     (let ((d (+ (square (- (car s) mx)) (square (- (cadr s) my)))))
                       (when (< d near) (set! near d) (set! best (entity-id e)))))))
               (world-entities world))
              best)))

      (define (begin-drag! p mx my)
        (let ((hit (pick p mx my)))
          (when (or hit (eq? tool 'select)) (select! hit))
          (let ((before (and selected (world-entity world selected))))
            (when before
              (let ((id selected) (index (world-entity-index world selected)) (moved #f)
                    (gx (if (eq? view 'map) (- (entity-x before) (car p)) 0))
                    (gy (if (eq? view 'map) (- (entity-y before) (cadr p)) 0)))
                (set! action
                      (vector (lambda (p x y)
                                (when (> (+ (abs (- x mx)) (abs (- y my))) DRAG-START) (set! moved #t))
                                (when (and moved p)
                                  (world-put-entity! world (if (eq? tool 'rotate)
                                                               (aimed-at before p)
                                                               (moved-to before (+ gx (car p)) (+ gy (cadr p)))))))
                              (lambda () (change-entity! id before (world-entity world id) index #f))
                              (lambda () (world-put-entity! world before)))))))))

      (define (add-entity! e) (change-entity! (entity-id e) #f e (world-entity-count world) #f))

      (define (place! p)
        (when (and (<= 0 (car p)) (< (car p) (world-width world)) (<= 0 (cadr p)) (< (cadr p) (world-height world)))
          (select! #f)
          (add-entity! (moved-to (make-entity (world-next-id world) (car kind) 0 0 (hundredths (caddr p)) 0.0
                                              (default-props kind))
                                 (car p) (cadr p)))))

      (define (duplicate!)
        (let ((e (and selected (world-entity world selected))))
          (when e
            (select! #f)
            (add-entity! (entity-with e 'id (world-next-id world)
                                      'x (min (+ (entity-x e) 1) (world-width world)))))))

      (define (delete!)
        (let ((e (and selected (world-entity world selected))))
          (when e
            (let ((index (world-entity-index world selected)))
              (select! #f)
              (change-entity! (entity-id e) e #f index #f)))))

      (define (press! p mx my)
        (case tool
          ((paint erase raise lower) (when p (begin-stroke! p)))
          ((rect) (when p (begin-rect! p)))
          ((place) (when p (place! p)))
          (else (begin-drag! p mx my))))

      (define TOOL-KEYS
        '((#\1 . paint) (#\2 . erase) (#\3 . rect) (#\4 . raise) (#\5 . lower) (#\6 . select) (#\7 . place)
          (#\8 . rotate)))

      (define (shortcuts! typing)
        (cond ((or (control?) (command?))
               (cond ((pressed? #\z) (if (shift?) (redo!) (undo!)))
                     ((pressed? #\y) (redo!))
                     ((pressed? #\s) (save!))
                     ((pressed? #\d) (duplicate!))))
              ((not typing)
               (for-each (lambda (k) (when (pressed? (car k)) (set-tool! (cdr k)))) TOOL-KEYS)
               (when (pressed? 9) (set-view! (if (eq? view 'map) 'fly 'map)))
               (when (pressed? #\[) (set! brush (max 0 (- brush 1))))
               (when (pressed? #\]) (set! brush (min MAX-BRUSH (+ brush 1))))
               (when (pressed? #\g) (set! snap (not snap)))
               (when (pressed? #\f) (frame-world!))
               (when (or (pressed? 8) (pressed? 127)) (delete!))
               (when (pressed? 27) (select! #f)))))

      (define (input!)
        (let* ((mx (km/mouse-x)) (my (km/mouse-y)) (over (in-view? mx my)) (typing (%ui-typing?))
               (dx (if last-x (- mx last-x) 0)) (dy (if last-x (- my last-y) 0)))
          (set! last-x mx)
          (set! last-y my)
          (when (or (km/mouse-pressed? 0) (pressed? 13)) (settle!))
          (move-camera! mx my dx dy over (not (or typing (control?) (command?))))
          (cond ((not action) (shortcuts! typing))
                ((pressed? 27) (cancel!)))
          (when (and over (km/mouse-pressed? 0) (not action)) (press! (to-world mx my) mx my))
          (when action
            ((vector-ref action 0) (to-world mx my) mx my)
            (unless (km/mouse-down? 0) (finish!)))))

      ;; ── Drawing ──

      (define (shown-layers)
        (let loop ((i (- (vector-length layers) 1)) (out '()))
          (if (< i 0)
              out
              (let ((l (vector-ref layers i)))
                (loop (- i 1)
                      (if (and (heights? l) (not (= i at-layer)))
                          out
                          (cons (cons (world-layer world (layer-name l)) (layer-palette l)) out)))))))

      (define (draw-map)
        (let* ((w (world-width world)) (h (world-height world)) (x (map-left)) (y (map-top)) (s map-scale)
               (near (>= s 1))
               (cols (if near (+ 2 (exact-floor (/ vw s))) (exact-floor vw)))
               (rows (if near (+ 2 (exact-floor (/ vh s))) (exact-floor vh)))
               (now (list (world-revision world) x y s cols rows at-layer))
               (size (if near s 1)))
          (unless (equal? now map-drawn)
            (set! map-texture (%map-render! map-texture (shown-layers) w h x y s cols rows))
            (set! map-drawn now))
          (km/clear 14 15 19)
          (km/push-clip vx vy vw vh)
          (km/sprite map-texture 0 0 cols rows
                     (if near (- vx (* s (- x (floor x)))) vx) (if near (- vy (* s (- y (floor y)))) vy)
                     (* cols size) (* rows size))
          (when (>= s 12) (draw-grid x y s w h))
          (km/rect-lines (- vx (* x s)) (- vy (* y s)) (* w s) (* h s) 1 120 130 150)
          (%map-entities (world-entities world) kind-colors x y s vx vy vw vh)
          (km/pop-clip)))

      (define (draw-grid x y s w h)
        (let ((left (max vx (- vx (* x s)))) (right (min (+ vx vw) (+ vx (* (- w x) s))))
              (top (max vy (- vy (* y s)))) (bottom (min (+ vy vh) (+ vy (* (- h y) s)))))
          (do ((c (max 0 (exact-floor x)) (+ c 1))) ((or (> c w) (> (* (- c x) s) vw)))
            (km/rect (+ vx (* (- c x) s)) top 1 (- bottom top) 0 0 0 60))
          (do ((r (max 0 (exact-floor y)) (+ r 1))) ((or (> r h) (> (* (- r y) s) vh)))
            (km/rect left (+ vy (* (- r y) s)) (- right left) 1 0 0 0 60))))

      ;; Joins world points (x y) at height z with lines, skipping what cannot be projected.
      (define (draw-path points z color)
        (let loop ((from #f) (ps points))
          (when (pair? ps)
            (let ((to (to-screen (caar ps) (cdar ps) z)))
              (when (and from to)
                (apply km/line (car from) (cadr from) (car to) (cadr to) 2 color))
              (loop to (cdr ps))))))

      (define (ring x y r)
        (let loop ((i 0) (out '()))
          (if (> i 24)
              out
              (let ((a (/ (* i 6.283185307179586) 24)))
                (loop (+ i 1) (cons (cons (+ x (* r (cos a))) (+ y (* r (sin a)))) out))))))

      (define (draw-overlay)
        (km/push-clip vx vy vw vh)
        (let* ((mx (km/mouse-x)) (my (km/mouse-y)) (p (and (in-view? mx my) (to-world mx my)))
               (z (if p (caddr p) 0.0)))
          (when (and p (memq tool '(paint erase raise lower)))
            (let ((c (cell-of p)))
              (draw-path (ring (+ 0.5 (car c)) (+ 0.5 (cdr c)) (+ brush 0.5)) z '(255 255 255 220))))
          (when preview
            (let* ((a (car preview)) (b (cdr preview))
                   (x0 (min (car a) (car b))) (x1 (+ 1 (max (car a) (car b))))
                   (y0 (min (cdr a) (cdr b))) (y1 (+ 1 (max (cdr a) (cdr b)))))
              (draw-path (list (cons x0 y0) (cons x1 y0) (cons x1 y1) (cons x0 y1) (cons x0 y0)) z
                         '(255 255 255 220))))
          (let ((e (and selected (world-entity world selected))))
            (when e
              (let ((x (entity-x e)) (y (entity-y e)) (a (radians (entity-angle e)))
                    (r (if (eq? view 'map) (max 0.6 (/ 8 map-scale)) 0.6)))
                (draw-path (ring x y r) (entity-z e) '(92 184 255 255))
                (draw-path (list (cons x y) (cons (+ x (* 2 r (cos a))) (+ y (* 2 r (sin a))))) (entity-z e)
                           '(92 184 255 255)))))
          (km/pop-clip)
          (draw-status p)))

      (define (draw-status p)
        (let ((y (- (km/height) STATUS)))
          (km/rect LEFT y (- (km/width) LEFT RIGHT) STATUS 24 27 34)
          (km/text (km/ui-fit-text
                    (string-append (if p
                                       (let ((c (cell-of p)))
                                         (string-append (number->string (car c)) ", " (number->string (cdr c)) "  "))
                                       "")
                                   message)
                    (max 1 (- (km/width) LEFT RIGHT 16)))
                   (+ LEFT 8) (+ y 7) 1.5 200 208 220)))

      ;; ── Panels ──

      (define (tool-tabs id . tools)
        (let* ((names (map cdr tools)) (at (position-of tool names))
               (now (km/ui-tabs id (map car tools) at)))
          (unless (= now at) (set-tool! (list-ref names now)))))

      (define (swatch id label color on)
        (km/ui-swatch id label (car color) (cadr color) (caddr color) on))

      (define (draw-tools)
        (let ((dirty (not (eq? undos saved))) (h (km/height)))
          (km/ui-begin-panel (if dirty "WORLD EDITOR *" "WORLD EDITOR") 0 0 LEFT h)
          (set! panel-scroll (km/ui-begin-scroll "km-ed-tools" (- h 26 16) panel-scroll))
          (km/ui-row 22 1)
          (set-view! (if (= 0 (km/ui-tabs "km-ed-view" '("Map" "Fly") (if (eq? view 'map) 0 1))) 'map 'fly))
          (km/ui-row 22 2)
          (when (km/ui-button "km-ed-undo" "Undo") (undo!))
          (when (km/ui-button "km-ed-redo" "Redo") (redo!))
          (when (> (vector-length layers) 0) (draw-terrain-tools))
          (km/ui-row 18 1)
          (km/ui-label "Entities")
          (km/ui-row 22 1)
          (tool-tabs "km-ed-entity" '("Select" . select) '("Place" . place) '("Rotate" . rotate))
          (set! snap (km/ui-checkbox "km-ed-snap" "Snap to grid" snap))
          (for-each (lambda (k)
                      (when (swatch (string-append "km-ed-kind-" (symbol->string (car k))) (cadr k) (caddr k)
                                    (eq? k kind))
                        (set! kind k)
                        (set-tool! 'place)))
                    kinds)
          (km/ui-row 18 1)
          (km/ui-label (if dirty "File: unsaved changes" "File"))
          (km/ui-row 22 1)
          (set! path (km/ui-text-input "km-ed-path" path))
          (km/ui-row 22 2)
          (when (km/ui-button "km-ed-save" "Save") (save!))
          (when (km/ui-button "km-ed-load" "Load") (load!))
          (when (km/ui-button "km-ed-export" "Export") (export!))
          (when (km/ui-button "km-ed-close" "Close") (close!))
          (set! panel-scroll (km/ui-end-scroll))
          (km/ui-end-panel)))

      (define (draw-terrain-tools)
        (km/ui-row 18 1)
        (km/ui-label "Terrain")
        (km/ui-row 22 1)
        (for-each
         (lambda (i)
           (let ((l (vector-ref layers i)))
             (when (swatch (string-append "km-ed-layer-" (symbol->string (layer-name l)))
                           (symbol->string (layer-name l)) '(44 50 64) (= i at-layer))
               (set-layer! i))))
         (indices (vector-length layers)))
        (tool-tabs "km-ed-cells" '("Paint" . paint) '("Erase" . erase) '("Rect" . rect))
        (when (first-heights) (tool-tabs "km-ed-heights" '("Raise" . raise) '("Lower" . lower)))
        (set! brush (exact (round (km/ui-slider "km-ed-brush" "Brush" brush 0 MAX-BRUSH))))
        (let ((l (layer)) (now (vector-ref paints at-layer)))
          (if (heights? l)
              (vector-set! paints at-layer
                           (+ (layer-lo l)
                              (exact (round (km/ui-slider "km-ed-level" "Level" (- now (layer-lo l)) 0
                                                          (- (layer-hi l) (layer-lo l)))))))
              (begin
                (km/ui-row 22 2)
                (for-each (lambda (t)
                            (when (swatch (string-append "km-ed-tile-" (number->string (car t))) (cadr t) (cddr t)
                                          (= (car t) now))
                              (vector-set! paints at-layer (car t))
                              (unless (memq tool '(paint rect)) (set-tool! 'paint))))
                          (layer-tiles l))))))

      (define (indices n)
        (let loop ((i (- n 1)) (out '())) (if (< i 0) out (loop (- i 1) (cons i out)))))

      ;; A text field that keeps what is typed while it does not parse. `parse` returns #f for such text.
      (define (field name label value unparse parse commit!)
        (km/ui-label label)
        (let* ((k (list selected name))
               (shown (if (and edit (equal? k (vector-ref edit 0)) (equal? value (vector-ref edit 2)))
                          (vector-ref edit 1)
                          (unparse value)))
               (typed (km/ui-text-input (string-append "km-ed-field-" name) shown)))
          (unless (string=? typed shown)
            (let ((v (parse typed)))
              (set! edit (vector k typed (or v value)))
              (when v (commit! v))))))

      (define (parse-number lo hi)
        (lambda (text)
          (let ((n (string->number text)))
            (and n (real? n) (< -1e15 n 1e15)
                 (clamp (if (or (exact-integer? n) (inexact? n)) n (inexact n)) lo hi)))))

      ;; dron-format, because number->string writes 90.0 as 9e+01.
      (define (number-field name label value lo hi commit!)
        (field name label value dron-format (parse-number lo hi) commit!))

      (define (next-choice value choices)
        (let ((rest (memv value choices)))
          (if (and rest (pair? (cdr rest))) (cadr rest) (car choices))))

      (define (draw-property e index p)
        (let* ((name (car p)) (label (symbol->string name)) (value (entity-prop e name (caddr p)))
               (id (string-append "." label))
               (set-prop! (lambda (k) (lambda (v)
                                        (change-entity! (entity-id e) e (entity-with-prop e name v) index k))))
               (typed! (set-prop! (list (entity-id e) id))))
          (km/ui-row 22 (if (memq (cadr p) '(number text)) 2 1))
          (case (cadr p)
            ((number)
             (let ((range (cdddr p)))
               (number-field id label (if (real? value) value (caddr p))
                             (if (pair? range) (car range) -1e15)
                             (if (and (pair? range) (pair? (cdr range))) (cadr range) 1e15)
                             typed!)))
            ((text)
             (let ((text (show value)))
               ;; The text widget holds 1,023 bytes and would cut a longer value.
               (if (< (bytevector-length (string->utf8 text)) 1000)
                   (field id label text (lambda (t) t) (lambda (t) t) typed!)
                   (begin (km/ui-label label) (km/ui-label "(too long to edit)")))))
            ((choice)
             (when (km/ui-button (string-append "km-ed-choice-" label) (string-append label ": " (show value)))
               ((set-prop! #f) (next-choice value (cddr p)))))
            ((switch)
             (let ((on (km/ui-checkbox (string-append "km-ed-switch-" label) label value)))
               (unless (eq? on (and value #t)) ((set-prop! #f) on))))
            (else (km/ui-label (string-append label ": " (show value)))))))

      (define (draw-inspector)
        (let ((e (and selected (world-entity world selected))) (h (km/height)))
          (km/ui-begin-panel "INSPECTOR" (- (km/width) RIGHT) 0 RIGHT h)
          (if e
              (let* ((id (entity-id e)) (index (world-entity-index world id)) (k (assq (entity-kind e) kinds))
                     (properties (if k (cdddr k) '())))
                (define (part name label value lo hi)
                  (km/ui-row 22 2)
                  (number-field (symbol->string name) label value lo hi
                                (lambda (v) (change-entity! id e (entity-with e name v) index (list id name)))))
                (km/ui-row 18 1)
                (km/ui-label (string-append (if k (cadr k) (symbol->string (entity-kind e))) " #"
                                            (number->string id)))
                (km/ui-row 22 2)
                (when (km/ui-button "km-ed-duplicate" "Duplicate") (duplicate!))
                (when (km/ui-button "km-ed-delete" "Delete") (delete!))
                (when (equal? id selected)
                  (set! inspector-scroll (km/ui-begin-scroll "km-ed-inspector" (- h 26 22 18 32) inspector-scroll))
                  (part 'x "x" (entity-x e) 0 (world-width world))
                  (part 'y "y" (entity-y e) 0 (world-height world))
                  (part 'z "height" (entity-z e) -1e15 1e15)
                  (part 'angle "angle" (entity-angle e) -1e15 1e15)
                  (for-each (lambda (p) (draw-property e index p)) properties)
                  (for-each (lambda (p)
                              (unless (assq (car p) properties)
                                (draw-property e index (guess-property (car p) (cdr p)))))
                            (entity-props e))
                  (set! inspector-scroll (km/ui-end-scroll))))
              (begin
                (km/ui-row 18 1)
                (km/ui-label "Nothing selected")
                (km/ui-label (string-append (number->string (world-entity-count world)) " entities"))
                (km/ui-label (string-append (number->string (world-width world)) " x "
                                            (number->string (world-height world)) " cells"))
                (when (eq? view 'fly)
                  (km/ui-row 22 1)
                  (set! fly-speed (km/ui-slider "km-ed-speed" "Speed" fly-speed 1 200)))))
          (km/ui-end-panel)))

      ;; The game's drawing runs before the theme is pushed, so it can neither see the editor's theme nor, by failing,
      ;; leave it in place.
      (define (draw!)
        (when open
          (place-view!)
          (input!)
          (place-view!)
          (if (eq? view 'map) (draw-map) (draw-world (camera)))
          (let ((themed (km/ui-push-theme! THEME)))
            (draw-overlay)
            (draw-tools)
            (draw-inspector)
            (when themed (km/ui-pop-theme!)))))

      (define (open!)
        (unless open
          (set! open #t)
          (set! last-x #f)
          (set! map-drawn #f)
          (set! captured (km/mouse-captured?))
          (km/mouse-capture! #f)))

      (define (close!)
        (when open
          (finish!)
          (set! open #f)
          (%ui-blur!)
          (km/mouse-capture! captured)))

      (for-each check-kind kinds)
      (check-layers world)
      ;; Painting starts with the second tile, because the first is what erasing writes.
      (set! paints (vector-map (lambda (l)
                                 (let ((tiles (layer-tiles l)))
                                   (cond ((null? tiles) (layer-lo l)) ((pair? (cdr tiles)) (caadr tiles)) (else (caar tiles)))))
                               layers))
      (when (zero? (vector-length layers)) (set! tool 'select))

      (lambda (op . args)
        (case op
          ((draw!) (draw!))
          ((open?) open)
          ((open!) (open!))
          ((close!) (close!))
          ((world) world)
          ((view) view)
          ((camera) (camera))
          ((tool) tool)
          ((selected) selected)
          ((message) message)
          ((path) path)
          ((dirty?) (not (eq? undos saved)))
          ((can-undo?) (pair? undos))
          ((can-redo?) (pair? redos))
          ((undo!) (undo!))
          ((redo!) (redo!))
          ((save!) (apply save! args))
          ((load!) (apply load! args))
          ((export!) (apply export! args)))))))
