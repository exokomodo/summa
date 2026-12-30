;; An in-game editor for any (komodo world). See the World editor section of komodo/DOCS.md.
;;
;; Everything the mouse and keys do goes through the commands exported here, so a game, a test, or
;; the ~ console can do the same.
(define-library (komodo editor)
  (export make-editor editor-open? editor-open! editor-close! editor-update! editor-draw
          editor-world editor-camera editor-camera-set! editor-view editor-view! editor-zoom editor-zoom-set!
          editor-tool editor-tool! editor-layer editor-layer! editor-char editor-char! editor-kind editor-kind!
          editor-brush editor-brush! editor-snap? editor-snap! editor-selected editor-select!
          editor-begin! editor-end! editor-undo! editor-redo! editor-dirty?
          editor-paint! editor-erase! editor-raise! editor-fill! editor-pick!
          editor-place! editor-move! editor-rotate! editor-set! editor-duplicate! editor-delete!
          editor-save! editor-export! editor-load! editor-message
          editor-ground-at editor-screen-at editor-entity-at camera-project camera-unproject)
  (import (scheme base) (scheme char) (scheme file) (scheme inexact) (komodo) (komodo world))
  (begin
    (define-record-type <editor>
      (%make-editor world path layers kinds draw-view project unproject on-change on-close)
      editor?
      (world editor-world)
      (path %path)
      (layers %layers)   ; ((name tiles (char label r g b) ...) (name height lo hi) ...)
      (kinds %kinds)     ; ((kind label r g b (prop type default option ...) ...) ...)
      (draw-view %draw-view)
      (project %project)
      (unproject %unproject)
      (on-change %on-change)
      (on-close %on-close)
      (open? editor-open? %open-set!)
      ;; The camera. Map view uses x, y, and zoom (pixels per cell); fly view uses the rest.
      (view editor-view %view-set!)
      (x %x %x-set!) (y %y %y-set!) (z %z %z-set!)
      (yaw %yaw %yaw-set!) (pitch %pitch %pitch-set!)
      (zoom %zoom %zoom-set!)
      (speed %speed %speed-set!)
      (looking? %looking? %looking-set!)
      ;; What the next click does.
      (tool editor-tool %tool-set!)
      (layer editor-layer %layer-set!)
      (chars %chars %chars-set!) ; layer name -> character to paint
      (kind editor-kind %kind-set!)
      (brush editor-brush %brush-set!)
      (snap? editor-snap? editor-snap!)
      (selected editor-selected %selected-set!) ; an entity id or #f
      (drag %drag %drag-set!)
      ;; History. An edit is a list of changes, newest first; see add-change.
      (undo %undo %undo-set!)
      (redo %redo %redo-set!) ; tails of undo, so that going back to the saved one is noticed
      (saved %saved %saved-set!) ; undo as it was when last saved
      (saved-next-id %saved-next-id %saved-next-id-set!)
      (stroke %stroke %stroke-set!)
      (raised %raised %raised-set!) ; cells this stroke has already raised
      (tag %tag %tag-set!) ; typing in one field joins one edit
      (confirm? %confirm? %confirm-set!)
      ;; Cells changed but not yet reported: #(x0 y0 x1 y1).
      (dirty-cells %dirty-cells %dirty-cells-set!)
      (version %version %version-set!)
      (textures %textures %textures-set!)
      (fields %fields %fields-set!) ; (key text . value) for number fields being typed in
      (scrolls %scrolls %scrolls-set!)
      (message editor-message %message-set!)
      (message-time %message-time %message-time-set!))

    (define missing (list 'missing))
    (define (option config key default)
      (let ((p (assq key config))) (if p (cdr p) default)))

    ;; config is an alist: world and layers are required. See DOCS.md.
    (define (make-editor config)
      (let* ((need (lambda (key) (let ((v (option config key missing)))
                                   (if (eq? v missing) (error "make-editor: the config needs" key) v))))
             (layers (need 'layers))
             (kinds (option config 'kinds '()))
             (ed (%make-editor (need 'world) (option config 'path #f) layers kinds (option config 'draw-view #f)
                               (option config 'project camera-project) (option config 'unproject camera-unproject)
                               (option config 'on-change (lambda args #f)) (option config 'on-close (lambda args #f)))))
        (when (null? layers) (error "make-editor: the config needs at least one layer"))
        (%open-set! ed #f)
        (%view-set! ed 'map)
        (%x-set! ed (/ (world-w (editor-world ed)) 2.0))
        (%y-set! ed (/ (world-h (editor-world ed)) 2.0))
        (%z-set! ed 2.0)
        (%yaw-set! ed 0.0)
        (%pitch-set! ed -0.35)
        (%zoom-set! ed 24.0)
        (%speed-set! ed 8.0)
        (%looking-set! ed #f)
        (%tool-set! ed 'select)
        (%layer-set! ed (caar layers))
        (%chars-set! ed (map (lambda (l) (cons (car l) (default-char l))) layers))
        (%kind-set! ed (and (pair? kinds) (caar kinds)))
        (%brush-set! ed 1)
        (editor-snap! ed #t)
        (%drag-set! ed #f)
        (%stroke-set! ed #f)
        (%raised-set! ed #f)
        (%dirty-cells-set! ed #f)
        (%version-set! ed 0)
        (%textures-set! ed '())
        (%scrolls-set! ed '())
        (%message-set! ed "")
        (%message-time-set! ed 0.0)
        (reset-history! ed)
        ed))

    (define (reset-history! ed)
      (for-each (lambda (l) (world-ensure-layer! (editor-world ed) (car l) (default-char l))) (%layers ed))
      (%undo-set! ed '())
      (%redo-set! ed '())
      (%tag-set! ed #f)
      (%confirm-set! ed #f)
      (%selected-set! ed #f)
      (%fields-set! ed '())
      (mark-saved! ed))

    (define (mark-saved! ed)
      (%saved-set! ed (%undo ed))
      (%tag-set! ed #f)
      (%saved-next-id-set! ed (world-next-id (editor-world ed))))

    (define (layer-spec ed name) (or (assq name (%layers ed)) (error "editor: there is no layer called" name)))
    (define (height? spec) (eq? (cadr spec) 'height))
    (define (default-char spec) (if (height? spec) (list-ref spec 2) (car (list-ref spec 2))))
    (define (height-layer ed)
      (let loop ((ls (%layers ed))) (cond ((null? ls) #f) ((height? (car ls)) (caar ls)) (else (loop (cdr ls))))))
    (define (kind-spec ed kind) (assq kind (%kinds ed)))
    (define (kind-label ed e) (let ((k (kind-spec ed (entity-kind e)))) (if k (cadr k) (symbol->string (entity-kind e)))))
    (define (kind-color ed e) (let ((k (kind-spec ed (entity-kind e)))) (if k (list (list-ref k 2) (list-ref k 3) (list-ref k 4)) '(255 0 255))))

    (define (say! ed . parts)
      (%message-set! ed (apply string-append parts))
      (%message-time-set! ed 5.0))

    (define (clamp v lo hi) (max lo (min hi v)))
    (define (cell v) (exact (floor v)))
    (define (rounded v) (/ (round (* 1000.0 v)) 1000.0))

    ;; History

    ;; A change is #(cells layer offset before after), a run of cells in reading order, or
    ;; #(entity id before after next-id), where before or after is #f when there was none.
    (define (add-change c changes)
      (let ((top (and (pair? changes) (car changes))))
        ;; Moving something many times in one edit is one change.
        (if (and top (eq? (vector-ref c 0) 'entity) (eq? (vector-ref top 0) 'entity)
                 (= (vector-ref c 1) (vector-ref top 1)))
            (cons (vector 'entity (vector-ref c 1) (vector-ref top 2) (vector-ref c 3) (vector-ref top 4)) (cdr changes))
            (cons c changes))))

    (define (change! ed c)
      (apply-change! ed c #t)
      (%stroke-set! ed (add-change c (%stroke ed))))

    (define (apply-change! ed c forward?)
      (let ((world (editor-world ed)) (now (vector-ref c (if (eq? (vector-ref c 0) 'cells) (if forward? 4 3) (if forward? 3 2)))))
        (if (eq? (vector-ref c 0) 'cells)
            (begin
              (bytevector-copy! (world-layer world (vector-ref c 1)) (vector-ref c 2) now)
              (touch-cells! ed (vector-ref c 2) (bytevector-length now)))
            (let ((id (vector-ref c 1)))
              (if now (world-put! world now) (world-remove! world id))
              ;; Taking back a new entity gives its id back too, unless a saved file has it.
              (unless (or forward? (vector-ref c 2))
                (world-next-id-set! world (max (vector-ref c 4) (%saved-next-id ed))))
              (unless (or now (not (eqv? id (editor-selected ed)))) (editor-select! ed #f))
              ((%on-change ed) 'entity id)))))

    (define (touch-cells! ed offset n)
      (let* ((w (world-w (editor-world ed))) (x (modulo offset w)) (y (quotient offset w)) (d (%dirty-cells ed)))
        (%version-set! ed (+ (%version ed) 1))
        (%dirty-cells-set! ed
          (if d
              (vector (min x (vector-ref d 0)) (min y (vector-ref d 1))
                      (max (+ x n -1) (vector-ref d 2)) (max y (vector-ref d 3)))
              (vector x y (+ x n -1) y)))))

    (define (report! ed)
      (let ((d (%dirty-cells ed)))
        (when d
          (%dirty-cells-set! ed #f)
          ((%on-change ed) 'cells (vector-ref d 0) (vector-ref d 1) (vector-ref d 2) (vector-ref d 3)))))

    ;; Commands between begin and end undo as one step.
    (define (editor-begin! ed)
      (editor-end! ed)
      (%stroke-set! ed '()))

    (define (editor-end! ed)
      (when (%stroke ed) (commit! ed #f))
      (report! ed))

    ;; ponytail: history is never trimmed; cap it if long sessions run out of memory.
    (define (commit! ed tag)
      (let ((changes (%stroke ed)) (undo (%undo ed)))
        (%stroke-set! ed #f)
        (%raised-set! ed #f)
        (when (pair? changes)
          (%undo-set! ed (if (and tag (equal? tag (%tag ed)) (pair? undo))
                             (cons (add-change (car changes) (car undo)) (cdr undo))
                             (cons changes undo)))
          (%tag-set! ed tag)
          (%redo-set! ed '())
          (%confirm-set! ed #f))))

    ;; Runs one command as its own step, or as part of the open one.
    (define (edit! ed tag thunk)
      (if (%stroke ed)
          (thunk)
          (begin
            (%stroke-set! ed '())
            (thunk)
            (commit! ed tag)
            (report! ed))))

    (define (editor-undo! ed)
      (finish-drag! ed)
      (let ((undo (%undo ed)))
        (if (null? undo)
            (say! ed "Nothing to undo")
            (begin
              (for-each (lambda (c) (apply-change! ed c #f)) (car undo))
              (%undo-set! ed (cdr undo))
              (%redo-set! ed (cons undo (%redo ed)))
              (after-history! ed)))))

    (define (editor-redo! ed)
      (finish-drag! ed)
      (let ((redo (%redo ed)))
        (if (null? redo)
            (say! ed "Nothing to redo")
            (begin
              (for-each (lambda (c) (apply-change! ed c #t)) (reverse (caar redo)))
              (%undo-set! ed (car redo))
              (%redo-set! ed (cdr redo))
              (after-history! ed)))))

    (define (after-history! ed)
      (%tag-set! ed #f)
      (%confirm-set! ed #f)
      (%fields-set! ed '())
      (report! ed))

    (define (editor-dirty? ed)
      (not (and (eq? (%undo ed) (%saved ed)) (not (pair? (%stroke ed))))))

    ;; Terrain. Cells outside the map are left out, so a stroke may run off the edge.

    ;; Calls (proc y x0 x1) for each row covered by a square brush swept from one cell to another.
    (define (sweep ed x0 y0 x1 y1 proc)
      (let* ((world (editor-world ed)) (w (world-w world)) (h (world-h world)) (n (editor-brush ed))
             (before (quotient (- n 1) 2)) (after (quotient n 2))
             (dx (inexact (- x1 x0))) (dy (inexact (- y1 y0)))
             (at (lambda (t) (+ x0 (* dx (clamp t 0.0 1.0)))))
             (last (min (- h 1) (+ (max y0 y1) after))))
        (do ((y (max 0 (- (min y0 y1) before)) (+ y 1))) ((> y last))
          (let* ((a (if (= dy 0.0) x0 (at (/ (- y after 0.5 y0) dy))))
                 (b (if (= dy 0.0) x1 (at (/ (- (+ y before 0.5) y0) dy))))
                 (left (max 0 (- (exact (round (min a b))) before)))
                 (right (min (- w 1) (+ (exact (round (max a b))) after))))
            (when (<= left right) (proc y left right))))))

    (define (set-run! ed name y x0 x1 after)
      (let* ((world (editor-world ed)) (at (+ x0 (* y (world-w world))))
             (before (bytevector-copy (world-layer world name) at (+ at (- x1 x0) 1))))
        (unless (equal? before after) (change! ed (vector 'cells name at before after)))))

    (define (char-run x0 x1 c) (make-bytevector (+ 1 (- x1 x0)) (char->integer c)))

    ;; Paints with the brush from one cell to another.
    (define (editor-paint! ed x0 y0 x1 y1)
      (paint-with! ed x0 y0 x1 y1 (editor-char ed)))
    (define (editor-erase! ed x0 y0 x1 y1)
      (paint-with! ed x0 y0 x1 y1 (default-char (layer-spec ed (editor-layer ed)))))
    (define (paint-with! ed x0 y0 x1 y1 c)
      (edit! ed #f (lambda () (sweep ed x0 y0 x1 y1 (lambda (y a b) (set-run! ed (editor-layer ed) y a b (char-run a b c)))))))

    ;; Raises the height layer under the brush by delta, once per cell in each stroke.
    (define (editor-raise! ed x0 y0 x1 y1 delta)
      (let ((name (height-layer ed)) (w (world-w (editor-world ed))))
        (unless name (error "editor: this world has no height layer"))
        (let* ((spec (layer-spec ed name)) (lo (char->integer (list-ref spec 2))) (hi (char->integer (list-ref spec 3)))
               (grid (world-layer (editor-world ed) name)))
          (edit! ed #f
            (lambda ()
              (unless (%raised ed) (%raised-set! ed (make-bytevector (bytevector-length grid) 0)))
              (let ((raised (%raised ed)))
                (sweep ed x0 y0 x1 y1
                  (lambda (y a b)
                    (let* ((at (+ a (* y w))) (after (bytevector-copy grid at (+ at (- b a) 1))))
                      (do ((i 0 (+ i 1))) ((> i (- b a)))
                        (when (= 0 (bytevector-u8-ref raised (+ at i)))
                          (bytevector-u8-set! raised (+ at i) 1)
                          (bytevector-u8-set! after i (clamp (+ delta (bytevector-u8-ref after i)) lo hi))))
                      (set-run! ed name y a b after))))))))))

    ;; Fills the rectangle between two cells, both included.
    (define (editor-fill! ed x0 y0 x1 y1)
      (let* ((world (editor-world ed)) (left (max 0 (min x0 x1))) (right (min (- (world-w world) 1) (max x0 x1)))
             (last (min (- (world-h world) 1) (max y0 y1))))
        (when (<= left right)
          (let ((run (char-run left right (editor-char ed))))
            (edit! ed #f
              (lambda ()
                (do ((y (max 0 (min y0 y1)) (+ y 1))) ((> y last))
                  (set-run! ed (editor-layer ed) y left right run))))))))

    ;; Takes the character to paint from a cell, and gets ready to paint with it.
    (define (editor-pick! ed x y)
      (let ((c (world-ref (editor-world ed) (editor-layer ed) x y)))
        (when c
          (editor-char! ed c)
          (unless (eq? (editor-tool ed) 'fill) (editor-tool! ed 'paint))
          (say! ed "Picked " (char-label ed (editor-layer ed) c)))))

    (define (char-label ed name c)
      (let* ((spec (layer-spec ed name)) (tile (and (not (height? spec)) (assv c (cddr spec)))))
        (cond (tile (cadr tile))
              ((height? spec) (string-append "level " (number->string (- (char->integer c) (char->integer (list-ref spec 2))))))
              (else (string-append "unknown '" (string c) "'")))))

    ;; Entities

    (define (snap ed v side)
      (clamp (if (editor-snap? ed) (+ (floor v) 0.5) (rounded v)) 0.0 (- side 0.001)))
    (define (snap-x ed v) (snap ed (inexact v) (world-w (editor-world ed))))
    (define (snap-y ed v) (snap ed (inexact v) (world-h (editor-world ed))))

    (define (put-entity! ed tag id before after)
      (unless (equal? before after)
        (edit! ed tag (lambda () (change! ed (vector 'entity id before after (world-next-id (editor-world ed))))))))

    (define (add-entity! ed kind x y z angle props)
      (let* ((world (editor-world ed)) (id (world-next-id world)))
        ;; Made here and taken straight back out, because change! is what adds it.
        (let ((e (world-add! world kind x y z angle props)))
          (world-remove! world id)
          (world-next-id-set! world id)
          (put-entity! ed #f id #f e)
          (editor-select! ed id)
          id)))

    ;; Adds an entity of the current kind, selects it, and returns its id.
    (define (editor-place! ed x y)
      (let ((kind (editor-kind ed)))
        (unless kind (error "editor: the config lists no entity kinds"))
        (add-entity! ed kind (snap-x ed x) (snap-y ed y) 0.0 0
                     (map (lambda (p) (cons (car p) (list-ref p 2))) (list-tail (kind-spec ed kind) 5)))))

    (define (selected-entity ed)
      (let ((id (editor-selected ed))) (and id (world-entity (editor-world ed) id))))

    (define (editor-select! ed id)
      (%fields-set! ed '())
      (%tag-set! ed #f)
      (%selected-set! ed (and id (world-entity (editor-world ed) id) id)))

    (define (editor-move! ed x y)
      (let ((e (selected-entity ed)))
        (when e (put-entity! ed #f (entity-id e) e (entity-with (entity-with e 'x (snap-x ed x)) 'y (snap-y ed y))))))

    (define (editor-rotate! ed degrees)
      (let ((e (selected-entity ed))) (when e (editor-set! ed 'angle (+ (entity-angle e) degrees)))))

    ;; Changes x, y, z, angle, or a property of the selected entity. Returns the value it now has.
    ;; Changing the same thing several times in a row is one step.
    (define (editor-set! ed key value)
      (let ((e (selected-entity ed)))
        (when e
          (let ((v (case key
                     ((x) (clamp (inexact value) 0.0 (- (world-w (editor-world ed)) 0.001)))
                     ((y) (clamp (inexact value) 0.0 (- (world-h (editor-world ed)) 0.001)))
                     ((z) (inexact value))
                     ((angle) (- value (* 360 (floor (/ value 360)))))
                     (else value))))
            (put-entity! ed (cons (entity-id e) key) (entity-id e) e (entity-with e key v))
            v))))

    (define (editor-duplicate! ed)
      (let ((e (selected-entity ed)) (world (editor-world ed)))
        (when e
          (add-entity! ed (entity-kind e)
                       (min (+ (entity-x e) 1.0) (- (world-w world) 0.001)) (min (+ (entity-y e) 1.0) (- (world-h world) 0.001))
                       (entity-z e) (entity-angle e) (entity-props e)))))

    (define (editor-delete! ed)
      (let ((e (selected-entity ed))) (when e (put-entity! ed #f (entity-id e) e #f))))

    ;; Files

    (define (text-path ed)
      (let* ((p (%path ed)) (n (string-length p)))
        (if (and (> n 6) (string=? (substring p (- n 6) n) ".dronb"))
            (substring p 0 (- n 1))
            (string-append p ".dron"))))

    ;; Runs thunk and says what happened. A failure changes nothing and is only reported.
    (define (attempt ed done thunk)
      (finish-drag! ed)
      (if (%path ed)
          (guard (e (#t (say! ed (if (error-object? e) (error-object-message e) "That failed")) #f))
            (thunk)
            (say! ed done)
            #t)
          (begin (say! ed "This editor has no file; give its config a path") #f)))

    ;; Writes the binary file at path.
    (define (editor-save! ed)
      (attempt ed (string-append "Saved " (or (%path ed) ""))
        (lambda () (world-save (editor-world ed) (%path ed) 'binary) (mark-saved! ed))))

    ;; Writes a readable text copy beside it, such as moor.dron for moor.dronb.
    (define (editor-export! ed)
      (attempt ed (string-append "Exported " (if (%path ed) (text-path ed) ""))
        (lambda () (world-save (editor-world ed) (text-path ed) 'pretty))))

    ;; Reads the binary file, or the text copy if there is only that. With unsaved changes, the first
    ;; call only warns.
    (define (editor-load! ed)
      (finish-drag! ed)
      (if (and (editor-dirty? ed) (not (%confirm? ed)))
          (begin
            (%confirm-set! ed #t)
            (say! ed "Unsaved changes. Load again to throw them away")
            #f)
          (attempt ed (string-append "Loaded " (or (%path ed) ""))
            (lambda ()
              (world-replace! (editor-world ed)
                              (world-load (if (or (file-exists? (%path ed)) (not (file-exists? (text-path ed)))) (%path ed) (text-path ed))))
              (reset-history! ed)
              (%version-set! ed (+ (%version ed) 1))
              ((%on-change ed) 'world)))))

    ;; Choices

    (define (editor-tool! ed tool)
      (finish-drag! ed)
      (if (and (memq tool '(raise lower)) (not (height-layer ed)))
          (say! ed "This world has no height layer")
          (begin
            (unless (assq tool tools) (error "editor: no such tool" tool))
            (when (memq tool '(raise lower)) (%layer-set! ed (height-layer ed)))
            (%tool-set! ed tool))))
    (define (editor-layer! ed name) (layer-spec ed name) (finish-drag! ed) (%layer-set! ed name))
    (define (editor-char ed) (cdr (assq (editor-layer ed) (%chars ed))))
    (define (editor-char! ed c)
      (%chars-set! ed (map (lambda (p) (if (eq? (car p) (editor-layer ed)) (cons (car p) c) p)) (%chars ed))))
    (define (editor-kind! ed kind)
      (unless (kind-spec ed kind) (error "editor: no such entity kind" kind))
      (%kind-set! ed kind))
    (define max-brush 32)
    (define (editor-brush! ed n) (%brush-set! ed (clamp (exact (round n)) 1 max-brush)))

    ;; Cameras

    (define half-pi 1.5707963267948966)

    ;; #(x y z yaw pitch). z is up, and yaw turns clockwise from east as entity angles do, in radians.
    (define (editor-camera ed) (vector (%x ed) (%y ed) (%z ed) (%yaw ed) (%pitch ed)))
    (define (editor-camera-set! ed x y z yaw pitch)
      (%x-set! ed (clamp (inexact x) 0.0 (inexact (world-w (editor-world ed)))))
      (%y-set! ed (clamp (inexact y) 0.0 (inexact (world-h (editor-world ed)))))
      (%z-set! ed (max 0.1 (inexact z)))
      (%yaw-set! ed (inexact yaw))
      (%pitch-set! ed (clamp (inexact pitch) -1.55 1.55)))

    (define (focal) (* 0.866 (km/height))) ; a 60 degree view from top to bottom

    ;; Where a point lands on the screen: (sx sy depth), or #f behind the camera.
    (define (camera-project cam x y z)
      (let* ((dx (- x (vector-ref cam 0))) (dy (- y (vector-ref cam 1))) (dz (- z (vector-ref cam 2)))
             (cy (cos (vector-ref cam 3))) (sy (sin (vector-ref cam 3)))
             (cp (cos (vector-ref cam 4))) (sp (sin (vector-ref cam 4)))
             (ahead (+ (* cy dx) (* sy dy)))
             (depth (+ (* cp ahead) (* sp dz))))
        (and (> depth 0.05)
             (let ((k (/ (focal) depth)))
               (list (+ (/ (km/width) 2.0) (* k (- (* cy dy) (* sy dx))))
                     (- (/ (km/height) 2.0) (* k (- (* cp dz) (* sp ahead))))
                     depth)))))

    ;; The ground under a point on the screen: (x . y), or #f for the sky or the far distance.
    (define (camera-unproject cam sx sy)
      (let* ((r (/ (- sx (/ (km/width) 2.0)) (focal))) (u (/ (- (/ (km/height) 2.0) sy) (focal)))
             (cy (cos (vector-ref cam 3))) (sy (sin (vector-ref cam 3)))
             (cp (cos (vector-ref cam 4))) (sp (sin (vector-ref cam 4)))
             (ahead (- cp (* u sp))) (dz (+ sp (* u cp)))
             (t (if (< dz -0.0001) (/ (- (vector-ref cam 2)) dz) 1e9)))
        (and (< t 2000.0)
             (cons (+ (vector-ref cam 0) (* t (- (* ahead cy) (* r sy))))
                   (+ (vector-ref cam 1) (* t (+ (* ahead sy) (* r cy))))))))

    ;; Panels cover the left, right, and bottom edges. Map view shows between them.
    (define left-w 176)
    (define right-w 204)
    (define status-h 24)
    (define (view-w) (max 64 (- (km/width) left-w right-w)))
    (define (view-h) (max 64 (- (km/height) status-h)))
    (define (middle-x) (+ left-w (/ (view-w) 2.0)))
    (define (middle-y) (/ (view-h) 2.0))
    (define (over-panel? sx sy)
      (or (< sx left-w) (>= sx (- (km/width) right-w)) (>= sy (- (km/height) status-h))))

    (define (map? ed) (eq? (editor-view ed) 'map))

    ;; The spot on the ground under a point on the screen, in cells: (x . y) or #f.
    (define (editor-ground-at ed sx sy)
      (if (map? ed)
          (cons (+ (%x ed) (/ (- sx (middle-x)) (%zoom ed))) (+ (%y ed) (/ (- sy (middle-y)) (%zoom ed))))
          ((%unproject ed) (editor-camera ed) sx sy)))

    ;; The reverse: (sx sy depth) or #f.
    (define (editor-screen-at ed x y z)
      (if (map? ed)
          (list (+ (middle-x) (* (%zoom ed) (- x (%x ed)))) (+ (middle-y) (* (%zoom ed) (- y (%y ed)))) 1.0)
          ((%project ed) (editor-camera ed) x y z)))

    (define (min-zoom ed)
      (* 0.95 (min (/ (view-w) (world-w (editor-world ed))) (/ (view-h) (world-h (editor-world ed))))))
    (define (max-zoom ed) (max (min-zoom ed) (* 0.9 (min (view-w) (view-h)))))
    (define (editor-zoom ed) (%zoom ed))
    (define (editor-zoom-set! ed z) (%zoom-set! ed (inexact (clamp z (min-zoom ed) (max-zoom ed)))))

    (define (editor-view! ed view)
      (cond ((eq? view 'map) (finish-drag! ed) (stop-looking! ed) (%view-set! ed 'map))
            ((not (%draw-view ed)) (say! ed "This game has no fly view; give the config a draw-view"))
            (else (finish-drag! ed) (%view-set! ed 'fly))))

    (define (stop-looking! ed)
      (when (%looking? ed) (%looking-set! ed #f) (km/mouse-capture! #f)))

    ;; Opens where the camera was left, or at a place, facing yaw.
    (define (editor-open! ed . place)
      (when (pair? place)
        (let ((yaw (if (= (length place) 3) (list-ref place 2) (%yaw ed))))
          (editor-camera-set! ed (car place) (cadr place) (%z ed) yaw (%pitch ed))))
      (editor-zoom-set! ed (%zoom ed))
      (km/mouse-capture! #f)
      (%open-set! ed #t))

    ;; Unsaved changes stay in the world.
    (define (editor-close! ed)
      (when (editor-open? ed)
        (finish-drag! ed)
        (stop-looking! ed)
        (%open-set! ed #f)
        ((%on-close ed) (editor-camera ed))))

    ;; Input

    (define pick-pixels 14)

    ;; The id of the entity at a point on the screen, or #f.
    (define (editor-entity-at ed sx sy)
      (let* ((world (editor-world ed))
             (near (if (map? ed)
                       (let ((p (editor-ground-at ed sx sy))) (world-near world (car p) (cdr p) (max 0.5 (/ pick-pixels (%zoom ed)))))
                       (world-near world (%x ed) (%y ed) fly-range))))
        (let loop ((es near) (best #f) (best-d (* 1.0 (square (max pick-pixels (if (map? ed) (* 0.5 (%zoom ed)) 0))))))
          (if (null? es)
              best
              (let* ((e (car es)) (s (editor-screen-at ed (entity-x e) (entity-y e) (entity-z e)))
                     (d (if s (+ (square (- (car s) sx)) (square (- (cadr s) sy))) 1e9)))
                (if (or (< d best-d) (and best (= d best-d) (< (entity-id e) best)))
                    (loop (cdr es) (entity-id e) d)
                    (loop (cdr es) best best-d)))))))

    (define tools
      '((select "Select" "Click an entity to select it. Drag to move it")
        (place "Place" "Click to add an entity")
        (paint "Paint" "Drag to paint")
        (fill "Fill" "Drag out a rectangle")
        (erase "Erase" "Drag to erase")
        (raise "Raise" "Drag to raise the ground")
        (lower "Lower" "Drag to lower the ground")
        (pick "Pick" "Click a cell to paint with what is there")))

    ;; Mouse work in progress is (stroke cx cy), (rect cx cy), (pan), or (move dx dy sx sy moved?).
    (define (finish-drag! ed)
      (%drag-set! ed #f)
      (editor-end! ed))

    (define (editor-update! ed dt)
      (when (editor-open? ed)
        (%message-time-set! ed (max 0.0 (- (%message-time ed) dt)))
        (let ((typing? (km/ui-text-focused?)))
          (when (or (km/mouse-pressed? 0) (km/mouse-pressed? 2)) (%tag-set! ed #f))
          (unless typing? (update-keys! ed))
          (when (editor-open? ed)
            (move-camera! ed dt typing?)
            (update-mouse! ed)
            (report! ed)))))

    (define (shift?) (odd? (km/mods)))
    (define (command?) (or (odd? (quotient (km/mods) 2)) (odd? (quotient (km/mods) 8)))) ; Ctrl or Cmd
    (define (pressed? c) (km/key-pressed? (if (char? c) (char->integer c) c)))
    (define (down? c) (km/key-down? (if (char? c) (char->integer c) c)))

    (define (update-keys! ed)
      (cond
        ((command?)
         (cond ((pressed? #\z) (if (shift?) (editor-redo! ed) (editor-undo! ed)))
               ((pressed? #\s) (editor-save! ed))
               ((pressed? #\d) (editor-duplicate! ed))))
        ((pressed? 27) (editor-close! ed))
        ((pressed? 9) (editor-view! ed (if (map? ed) 'fly 'map)))
        ((pressed? #\r) (editor-rotate! ed (if (shift?) 1 15)))
        ((or (pressed? 8) (pressed? 127)) (editor-delete! ed))
        ((pressed? #\g) (editor-snap! ed (not (editor-snap? ed))))
        ((pressed? #\[) (editor-brush! ed (- (editor-brush ed) 1)))
        ((pressed? #\]) (editor-brush! ed (+ (editor-brush ed) 1)))
        ((pressed? #\f)
         (let ((e (selected-entity ed)))
           (when e (editor-camera-set! ed (entity-x e) (entity-y e) (%z ed) (%yaw ed) (%pitch ed)))))
        ((pressed? #\i)
         (let ((p (editor-ground-at ed (km/mouse-x) (km/mouse-y)))) (when p (editor-pick! ed (car p) (cdr p)))))
        (else
         (do ((i 0 (+ i 1)) (ts tools (cdr ts))) ((null? ts))
           (when (pressed? (+ 49 i)) (editor-tool! ed (caar ts)))))))

    (define (move-camera! ed dt typing?)
      (let* ((axis (lambda (less more) (if (or typing? (command?)) 0 (- (if (any-down? more) 1 0) (if (any-down? less) 1 0)))))
             (right (axis '(#\a 128) '(#\d 129)))
             (ahead (axis '(#\s 131) '(#\w 130)))
             (fast (if (shift?) 4.0 1.0))
             (over? (over-panel? (km/mouse-x) (km/mouse-y)))
             (wheel (if over? 0.0 (km/scroll-y))))
        (if (map? ed)
            (let ((step (/ (* 500.0 fast dt) (%zoom ed))))
              (unless (= wheel 0.0) (zoom-about! ed (expt 1.2 wheel) (km/mouse-x) (km/mouse-y)))
              (unless (= right ahead 0) (slide! ed (* right step) (* ahead -1 step))))
            (let* ((up (axis '(#\q) '(#\e))) (step (* (%speed ed) fast dt))
                   (yaw (%yaw ed)) (pitch (%pitch ed)))
              (unless (= wheel 0.0)
                (%speed-set! ed (clamp (* (%speed ed) (expt 1.2 wheel)) 0.5 400.0))
                (say! ed "Speed: " (number->text (round (%speed ed))) " cells a second"))
              (when (and (km/mouse-pressed? 2) (not over?)) (%looking-set! ed #t) (km/mouse-capture! #t))
              (unless (km/mouse-down? 2) (stop-looking! ed))
              (let ((yaw (if (%looking? ed) (+ yaw (* 0.004 (km/mouse-dx))) yaw))
                    (pitch (if (%looking? ed) (- pitch (* 0.004 (km/mouse-dy))) pitch)))
                (editor-camera-set! ed
                  (+ (%x ed) (* step (- (* ahead (cos yaw) (cos pitch)) (* right (sin yaw)))))
                  (+ (%y ed) (* step (+ (* ahead (sin yaw) (cos pitch)) (* right (cos yaw)))))
                  (+ (%z ed) (* step (+ up (* ahead (sin pitch)))))
                  yaw pitch))))))

    (define (any-down? keys) (and (pair? keys) (or (down? (car keys)) (any-down? (cdr keys)))))
    (define (slide! ed dx dy)
      (editor-camera-set! ed (+ (%x ed) dx) (+ (%y ed) dy) (%z ed) (%yaw ed) (%pitch ed)))

    ;; Zooms while keeping the spot under the cursor where it is.
    (define (zoom-about! ed factor sx sy)
      (let ((p (editor-ground-at ed sx sy)))
        (editor-zoom-set! ed (* factor (%zoom ed)))
        (let ((q (editor-ground-at ed sx sy)))
          (slide! ed (- (car p) (car q)) (- (cdr p) (cdr q))))))

    (define (update-mouse! ed)
      (let* ((sx (km/mouse-x)) (sy (km/mouse-y)) (over? (over-panel? sx sy)))
        (when (and (map? ed) (not over?) (or (km/mouse-pressed? 1) (km/mouse-pressed? 2)))
          (finish-drag! ed)
          (%drag-set! ed '(pan)))
        (when (and (km/mouse-pressed? 0) (not over?) (not (%looking? ed)))
          (let ((p (editor-ground-at ed sx sy))) (when p (begin-drag! ed sx sy p))))
        (let ((drag (%drag ed)))
          (when drag
            (if (eq? (car drag) 'pan)
                (if (or (km/mouse-down? 1) (km/mouse-down? 2))
                    (slide! ed (/ (- (km/mouse-dx)) (%zoom ed)) (/ (- (km/mouse-dy)) (%zoom ed)))
                    (finish-drag! ed))
                (let ((p (editor-ground-at ed sx sy)))
                  (when p (continue-drag! ed drag sx sy p))
                  ;; Not km/mouse-released?, which is missed while the console is open.
                  (unless (km/mouse-down? 0)
                    (when (and p (eq? (car drag) 'rect))
                      (editor-fill! ed (cadr drag) (list-ref drag 2) (cell (car p)) (cell (cdr p))))
                    (finish-drag! ed))))))))

    (define (begin-drag! ed sx sy p)
      (let* ((x (cell (car p))) (y (cell (cdr p))) (world (editor-world ed))
             (inside? (and (<= 0 x (- (world-w world) 1)) (<= 0 y (- (world-h world) 1)))))
        (case (editor-tool ed)
          ((select)
           (let ((id (editor-entity-at ed sx sy)))
             (editor-select! ed id)
             (when id
               (let ((e (world-entity world id)))
                 (editor-begin! ed)
                 (%drag-set! ed (list 'move (- (entity-x e) (car p)) (- (entity-y e) (cdr p)) sx sy #f))))))
          ((place) (when (and inside? (editor-kind ed)) (editor-place! ed (car p) (cdr p))))
          ((pick) (when inside? (editor-pick! ed x y)))
          ((fill) (%drag-set! ed (list 'rect x y)))
          (else (editor-begin! ed) (%drag-set! ed (list 'stroke x y))))))

    (define (continue-drag! ed drag sx sy p)
      (case (car drag)
        ((stroke)
         (let ((x0 (cadr drag)) (y0 (list-ref drag 2)) (x (cell (car p))) (y (cell (cdr p))))
           (case (editor-tool ed)
             ((paint) (editor-paint! ed x0 y0 x y))
             ((erase) (editor-erase! ed x0 y0 x y))
             ((raise) (editor-raise! ed x0 y0 x y 1))
             ((lower) (editor-raise! ed x0 y0 x y -1)))
           (%drag-set! ed (list 'stroke x y))))
        ((move)
         ;; A click that wobbles a little is still a click.
         (when (or (list-ref drag 5) (> (+ (abs (- sx (list-ref drag 3))) (abs (- sy (list-ref drag 4)))) 3))
           (%drag-set! ed (append (list-head drag 5) '(#t)))
           (editor-move! ed (+ (car p) (cadr drag)) (+ (cdr p) (list-ref drag 2)))))))

    (define (list-head xs n) (if (= n 0) '() (cons (car xs) (list-head (cdr xs) (- n 1)))))

    ;; Drawing

    (define fly-range 48)

    (define (editor-draw ed)
      (when (editor-open? ed)
        (if (map? ed)
            (draw-map ed)
            ((%draw-view ed) (editor-camera ed)))
        (km/push-clip left-w 0 (view-w) (view-h))
        (if (map? ed) (draw-map-entities ed) (draw-fly-entities ed))
        (draw-cursor ed)
        (km/pop-clip)
        (draw-tools ed)
        (draw-context ed)
        (draw-status ed)))

    (define (draw-map ed)
      (km/clear 16 17 22 255)
      (km/push-clip left-w 0 (view-w) (view-h))
      (let ((base (car (%layers ed))) (active (layer-spec ed (editor-layer ed))))
        (draw-grid ed base 255)
        (unless (eq? base active) (draw-grid ed active 200)))
      (when (>= (%zoom ed) 14) (draw-lines ed))
      (let ((a (editor-screen-at ed 0 0 0)) (w (world-w (editor-world ed))) (h (world-h (editor-world ed))))
        (km/rect-lines (- (car a) 1) (- (cadr a) 1) (+ 2 (* w (%zoom ed))) (+ 2 (* h (%zoom ed))) 1 150 150 165 255))
      (km/pop-clip))

    ;; Copies what can be seen of a layer into its texture, one texel for each cell or, zoomed out, for
    ;; every few cells. Only a change of view or terrain copies again.
    (define (draw-grid ed spec alpha)
      (let* ((world (editor-world ed)) (zoom (%zoom ed))
             (step (max 1 (exact (ceiling (/ 1.0 zoom))))) (texel (* step zoom))
             (corner (editor-ground-at ed left-w 0))
             (gx (* step (cell (/ (car corner) step)))) (gy (* step (cell (/ (cdr corner) step))))
             (w (+ 2 (cell (/ (view-w) texel)))) (h (+ 2 (cell (/ (view-h) texel))))
             (texture (layer-texture! ed spec w h))
             (key (list gx gy step w h (%version ed)))
             (at (editor-screen-at ed gx gy 0)))
        (unless (equal? key (vector-ref texture 4))
          (km/texture-blit-grid! (vector-ref texture 0) w h (world-layer world (car spec)) (world-w world) gx gy step (vector-ref texture 3))
          (vector-set! texture 4 key))
        (km/sprite (vector-ref texture 0) 0 0 w h (car at) (cadr at) (* w texel) (* h texel) 0 #f #f 255 255 255 alpha)))

    ;; #(texture w h palette key) for a layer. There is no way to free a texture, so sizes are rounded up
    ;; and a resized window only rarely needs another.
    (define (layer-texture! ed spec w h)
      (let ((t (assq (car spec) (%textures ed))) (up (lambda (n) (* 512 (+ 1 (quotient n 512))))))
        (if (and t (<= w (vector-ref (cdr t) 1)) (<= h (vector-ref (cdr t) 2)))
            (cdr t)
            (let ((new (vector (km/create-texture (up w) (up h)) (up w) (up h) (layer-palette spec) #f)))
              (%textures-set! ed (cons (cons (car spec) new) (%textures ed)))
              new))))

    ;; 256 colors: tiles have their own, heights go from clear to orange, and anything unknown is magenta.
    (define (layer-palette spec)
      (let* ((palette (make-bytevector 1024 255))
             (put! (lambda (code r g b a)
                     (do ((i 0 (+ i 1)) (vs (list r g b a) (cdr vs))) ((= i 4))
                       (bytevector-u8-set! palette (+ i (* 4 code)) (car vs))))))
        (do ((i 0 (+ i 1))) ((= i 256)) (put! i 255 0 255 255))
        (if (height? spec)
            (let* ((lo (char->integer (list-ref spec 2))) (hi (char->integer (list-ref spec 3))))
              (do ((i lo (+ i 1))) ((> i hi))
                (put! i 255 (- 210 (quotient (* 150 (- i lo)) (max 1 (- hi lo)))) 60
                      (if (= i lo) 0 (+ 70 (quotient (* 185 (- i lo)) (max 1 (- hi lo))))))))
            (for-each (lambda (tile) (put! (char->integer (car tile)) (list-ref tile 2) (list-ref tile 3) (list-ref tile 4) 255))
                      (cddr spec)))
        palette))

    (define (draw-lines ed)
      (let* ((world (editor-world ed)) (zoom (%zoom ed))
             (a (editor-ground-at ed left-w 0)) (b (editor-ground-at ed (+ left-w (view-w)) (view-h)))
             (x0 (max 0 (cell (car a)))) (y0 (max 0 (cell (cdr a))))
             (x1 (min (world-w world) (+ 1 (cell (car b))))) (y1 (min (world-h world) (+ 1 (cell (cdr b)))))
             (s (editor-screen-at ed x0 y0 0)) (sx (car s)) (sy (cadr s)))
        (km/draw-rects-instanced
          (let loop ((x x0) (acc (let loop ((y y0) (acc '()))
                                   (if (> y y1) acc (loop (+ y 1) (cons (list sx (+ sy (* zoom (- y y0))) (* zoom (- x1 x0)) 1 0 0 0 60) acc))))))
            (if (> x x1) acc (loop (+ x 1) (cons (list (+ sx (* zoom (- x x0))) sy 1 (* zoom (- y1 y0)) 0 0 0 60) acc)))))))

    (define (entity-label ed e)
      (let ((name (entity-prop e ':name))) (if (and (string? name) (not (string=? name ""))) name (kind-label ed e))))

    (define (draw-label text x y)
      (km/rect (- x 3) (- y 3) (+ 5 (* 7.2 (string-length text))) 14 10 11 16 190)
      (km/text text x y 1.2 235 235 240 255))

    (define crowd 400) ; more entities than this in view are drawn as one mark for each area

    (define (draw-map-entities ed)
      (let* ((world (editor-world ed)) (zoom (%zoom ed))
             (a (editor-ground-at ed left-w 0)) (b (editor-ground-at ed (+ left-w (view-w)) (view-h)))
             (ox (- (middle-x) (* zoom (%x ed)))) (oy (- (middle-y) (* zoom (%y ed))))
             (count 0) (areas '()))
        (world-for-each-area world (car a) (cdr a) (car b) (cdr b)
          (lambda (c r es)
            (let ((n (length es)))
              (set! count (+ count n))
              (set! areas (cons (vector c r n es) areas)))))
        (if (> count crowd)
            (let ((side (* zoom world-area-size)))
              (km/draw-rects-instanced
                (map (lambda (area)
                       (let ((s (clamp (* side 0.12 (sqrt (vector-ref area 2))) 3.0 (* 0.8 (max 4.0 side)))))
                         (list (- (+ ox (* side (+ 0.5 (vector-ref area 0)))) (/ s 2)) (- (+ oy (* side (+ 0.5 (vector-ref area 1)))) (/ s 2))
                               s s 255 215 110 210)))
                     areas))
              (when (and (>= side 40) (< (length areas) 200))
                (for-each (lambda (area)
                            (km/text (number->string (vector-ref area 2)) (+ ox 3 (* side (vector-ref area 0))) (+ oy 3 (* side (vector-ref area 1)))
                                     1 255 255 255 200))
                          areas)))
            (let* ((size (clamp (* zoom 0.7) 5.0 26.0)) (half (/ size 2)) (labels? (and (>= zoom 20) (< count 80))))
              (for-each
                (lambda (area)
                  (for-each
                    (lambda (e)
                      (let ((x (+ ox (* zoom (entity-x e)))) (y (+ oy (* zoom (entity-y e)))) (color (kind-color ed e)))
                        (km/rect (- x half 1) (- y half 1) (+ size 2) (+ size 2) 10 11 16 255)
                        (km/rect (- x half) (- y half) size size (car color) (cadr color) (list-ref color 2) 255)
                        (when (>= zoom 10)
                          (let ((turn (* (/ half-pi 90) (entity-angle e))))
                            (km/line x y (+ x (* size 0.85 (cos turn))) (+ y (* size 0.85 (sin turn))) 2 255 255 255 255)))
                        (when labels? (draw-label (entity-label ed e) (+ x half 6) (- y 4)))))
                    (vector-ref area 3)))
                areas)))
        (let ((e (selected-entity ed)))
          (when e
            (let ((s (+ 8 (clamp (* zoom 0.7) 5.0 26.0))) (at (editor-screen-at ed (entity-x e) (entity-y e) 0)))
              (km/rect-lines (- (car at) (/ s 2)) (- (cadr at) (/ s 2)) s s 2 255 255 255 255)
              (unless (>= zoom 20) (draw-label (entity-label ed e) (+ (car at) (/ s 2) 4) (- (cadr at) 4))))))))

    (define (draw-fly-entities ed)
      (for-each
        (lambda (e)
          (let ((s (editor-screen-at ed (entity-x e) (entity-y e) (entity-z e))))
            (when s
              (let* ((selected? (eqv? (entity-id e) (editor-selected ed))) (color (kind-color ed e))
                     (size (clamp (/ (* 0.25 (focal)) (list-ref s 2)) 5.0 22.0)) (x (- (car s) (/ size 2))) (y (- (cadr s) (/ size 2))))
                (km/rect-lines (- x 1) (- y 1) (+ size 2) (+ size 2) (if selected? 3 1) 255 255 255 (if selected? 255 150))
                (km/rect x y size size (car color) (cadr color) (list-ref color 2) 200)
                (when (or selected? (< (list-ref s 2) 10)) (draw-label (entity-label ed e) (+ x size 6) (+ y 2)))))))
        (world-near (editor-world ed) (%x ed) (%y ed) fly-range)))

    ;; Outlines the cells the next click would change.
    (define (draw-cursor ed)
      (let ((p (and (not (over-panel? (km/mouse-x) (km/mouse-y))) (editor-ground-at ed (km/mouse-x) (km/mouse-y)))) (drag (%drag ed)))
        (when p
          (let ((x (cell (car p))) (y (cell (cdr p))) (n (editor-brush ed)))
            (case (editor-tool ed)
              ((select) #f)
              ((fill) (if (and drag (eq? (car drag) 'rect))
                          (outline ed (min x (cadr drag)) (min y (list-ref drag 2)) (+ 1 (max x (cadr drag))) (+ 1 (max y (list-ref drag 2))))
                          (outline ed x y (+ x 1) (+ y 1))))
              ((place pick) (outline ed x y (+ x 1) (+ y 1)))
              (else (let ((x (- x (quotient (- n 1) 2))) (y (- y (quotient (- n 1) 2)))) (outline ed x y (+ x n) (+ y n)))))))))

    (define (outline ed x0 y0 x1 y1)
      (let* ((in 0.02) ; so that a project that follows the ground looks up the right cells
             (corners (map (lambda (x y) (editor-screen-at ed x y 0))
                           (list (+ x0 in) (- x1 in) (- x1 in) (+ x0 in)) (list (+ y0 in) (+ y0 in) (- y1 in) (- y1 in)))))
        (for-each (lambda (a b)
                    (when (and a b)
                      (km/line (car a) (cadr a) (car b) (cadr b) 3 0 0 0 160)
                      (km/line (car a) (cadr a) (car b) (cadr b) 1.5 255 255 255 255)))
                  corners (append (cdr corners) (list (car corners))))))

    ;; Panels

    (define (position x xs)
      (let loop ((i 0) (xs xs)) (cond ((null? xs) -1) ((eqv? x (car xs)) i) (else (loop (+ i 1) (cdr xs))))))

    ;; A row of tabs over (value . label) pairs. Calls choose! when another is picked.
    (define (tabs id pairs value choose!)
      (km/ui-row 24 1)
      (let* ((values (map car pairs)) (now (position value values)) (next (km/ui-tabs id (map cdr pairs) now)))
        (unless (= next now) (choose! (list-ref values next)))))

    (define (scrolling ed id height thunk)
      (let ((p (assoc id (%scrolls ed))))
        (km/ui-begin-scroll id height (if p (cdr p) 0.0))
        (thunk)
        (let ((y (km/ui-end-scroll)))
          (if p (set-cdr! p y) (%scrolls-set! ed (cons (cons id y) (%scrolls ed)))))))

    (define (draw-tools ed)
      (let ((button (lambda (id label action) (when (km/ui-button id label) (action ed)))))
        (when (km/ui-begin-panel (string-append (world-name (editor-world ed)) (if (editor-dirty? ed) " *" "")) 0 0 left-w (- (km/height) status-h))
          (tabs "ed-view" '((map . "Map") (fly . "Fly")) (editor-view ed) (lambda (v) (editor-view! ed v)))
          (let loop ((i 0) (ts tools))
            (when (pair? ts)
              (tabs (string-append "ed-tools-" (number->string i))
                    (map (lambda (t) (cons (car t) (cadr t))) (list (car ts) (cadr ts)))
                    (editor-tool ed) (lambda (t) (editor-tool! ed t)))
              (loop (+ i 1) (cddr ts))))
          (km/ui-row 24 1)
          (editor-brush! ed (km/ui-slider "ed-brush" "Brush" (editor-brush ed) 1 max-brush))
          (editor-snap! ed (km/ui-checkbox "ed-snap" "Snap to grid" (editor-snap? ed)))
          (km/ui-row 24 2)
          (button "ed-undo" "Undo" editor-undo!)
          (button "ed-redo" "Redo" editor-redo!)
          (button "ed-save" "Save" editor-save!)
          (button "ed-load" (if (%confirm? ed) "Load?" "Load") editor-load!)
          (km/ui-row 24 1)
          (button "ed-export" "Export as text" editor-export!)
          (button "ed-close" "Close editor" editor-close!)
          (km/ui-end-panel)
          (do ((y 376 (+ y 15)) (keys (if (map? ed) map-keys fly-keys) (cdr keys))) ((or (null? keys) (> y (- (km/height) status-h 12))))
            (km/text (caar keys) 10 y 1.2 220 225 235 255)
            (km/text (cdar keys) 76 y 1.2 160 166 180 255)))))

    (define shared-keys
      '(("1 to 8" . "tools") ("[ ]" . "brush size") ("I" . "pick tile") ("G" . "snap") ("R" . "turn") ("F" . "go to it")
        ("Del" . "delete") ("Ctrl D" . "duplicate") ("Ctrl Z" . "undo") ("Ctrl S" . "save")))
    (define map-keys (append '(("Tab" . "fly view") ("WASD" . "move") ("Wheel" . "zoom")) shared-keys))
    (define fly-keys (append '(("Tab" . "map view") ("WASD QE" . "move") ("R drag" . "look")) shared-keys))

    (define (draw-context ed)
      (let* ((tool (editor-tool ed)) (height (- (km/height) status-h)) (e (selected-entity ed))
             (title (case tool ((select) "Selected") ((place) "Place") (else "Terrain"))))
        (when (km/ui-begin-panel title (- (km/width) right-w) 0 right-w height)
          (case tool
            ((select) (if e (draw-inspector ed e (- height 70)) (km/ui-label "Nothing is selected")))
            ((place)
             (scrolling ed "ed-kinds" (if e (* 0.3 height) (- height 60))
               (lambda ()
                 (for-each (lambda (k)
                             (when (km/ui-swatch (string-append "ed-kind-" (symbol->string (car k))) (cadr k)
                                                 (list-ref k 2) (list-ref k 3) (list-ref k 4) (eq? (car k) (editor-kind ed)))
                               (editor-kind! ed (car k))))
                           (%kinds ed))))
             (when e (draw-inspector ed e (- (* 0.7 height) 100))))
            (else (draw-palette ed tool height)))
          (km/ui-end-panel))))

    (define (draw-palette ed tool height)
      (when (and (pair? (cdr (%layers ed))) (not (memq tool '(raise lower))))
        (tabs "ed-layers" (map (lambda (l) (cons (car l) (plain (car l)))) (%layers ed)) (editor-layer ed) (lambda (l) (editor-layer! ed l))))
      (let ((spec (layer-spec ed (editor-layer ed))))
        (cond ((memq tool '(raise lower)) (km/ui-label "Orange is higher"))
              ((eq? tool 'erase) #f)
              ((height? spec)
               (let* ((lo (char->integer (list-ref spec 2))) (hi (char->integer (list-ref spec 3))))
                 (km/ui-row 24 1)
                 (editor-char! ed (integer->char (+ lo (exact (round (km/ui-slider "ed-level" "Level" (- (char->integer (editor-char ed)) lo) 0 (- hi lo)))))))))
              (else
               (scrolling ed "ed-tiles" (- height 90)
                 (lambda ()
                   (for-each (lambda (t)
                               (when (km/ui-swatch (string-append "ed-tile-" (string (car t))) (string-append (string (car t)) "  " (cadr t))
                                                   (list-ref t 2) (list-ref t 3) (list-ref t 4) (eqv? (car t) (editor-char ed)))
                                 (editor-char! ed (car t))))
                             (cddr spec))))))))

    ;; :tiles -> "Tiles"
    (define (plain key)
      (let* ((s (symbol->string key)) (s (if (and (> (string-length s) 1) (char=? (string-ref s 0) #\:)) (substring s 1 (string-length s)) s)))
        (string-append (string (char-upcase (string-ref s 0))) (substring s 1 (string-length s)))))

    (define (draw-inspector ed e height)
      (km/ui-row 20 1)
      (km/ui-label (string-append (kind-label ed e) "  #" (number->string (entity-id e))))
      (scrolling ed "ed-inspector" height
        (lambda ()
          (number-field ed 'x "X" (entity-x e) #f)
          (number-field ed 'y "Y" (entity-y e) #f)
          (number-field ed 'z "Height" (entity-z e) #f)
          (number-field ed 'angle "Angle" (entity-angle e) #f)
          (km/ui-row 24 2)
          (when (km/ui-button "ed-left" "-15") (editor-rotate! ed -15))
          (when (km/ui-button "ed-right" "+15") (editor-rotate! ed 15))
          (let ((specs (let ((k (kind-spec ed (entity-kind e)))) (if k (list-tail k 5) '()))))
            (for-each (lambda (p) (prop-field ed e p)) specs)
            ;; Data the config does not describe is shown, so that it is not a surprise in the file.
            (km/ui-row 18 1)
            (for-each (lambda (p) (unless (assq (car p) specs) (km/ui-label (string-append (plain (car p)) ": " (describe (cdr p))))))
                      (entity-props e)))
          (km/ui-row 24 2)
          (when (km/ui-button "ed-copy" "Copy") (editor-duplicate! ed))
          (when (km/ui-button "ed-delete" "Delete") (editor-delete! ed)))))

    (define (describe v)
      (cond ((string? v) v) ((number? v) (number->text v)) ((symbol? v) (symbol->string v)) ((boolean? v) (if v "yes" "no")) (else "...")))

    ;; Whether a value can be shown in a field for this type and come back unchanged.
    (define (fits? type value)
      (case type
        ((int number) (and (real? value) (< -1e9 value 1e9) (or (eq? type 'number) (exact-integer? value))))
        ((bool) (boolean? value))
        ((string) (and (string? value) (< (bytevector-length (string->utf8 value)) 1024))) ; all km/ui-text-input can hold
        (else #t)))

    (define (prop-field ed e spec)
      (let* ((key (car spec)) (value (entity-prop e key (list-ref spec 2))) (label (plain key)) (id (string-append "ed-prop" (symbol->string key))))
        (case (if (fits? (cadr spec) value) (cadr spec) 'other)
          ((int) (number-field ed key label value #t))
          ((number) (number-field ed key label value #f))
          ((bool)
           (km/ui-row 24 1)
           (let ((next (km/ui-checkbox id label value))) (unless (eq? next value) (editor-set! ed key next))))
          ((choice)
           ;; ponytail: a button that steps through the options; add a list when one has more than a handful.
           (km/ui-row 24 2)
           (km/ui-label label)
           (when (km/ui-button id (describe value))
             (let* ((options (list-tail spec 3)) (tail (member value options)))
               (editor-set! ed key (if (and tail (pair? (cdr tail))) (cadr tail) (car options))))))
          ((string)
           (km/ui-row 14 1)
           (km/ui-label label)
           (km/ui-row 22 1)
           (let ((next (km/ui-text-input id value)))
             (unless (string=? next value) (editor-set! ed key next))))
          (else
           (km/ui-row 18 1)
           (km/ui-label (string-append label ": " (describe value)))))))

    ;; Half-typed text such as "-" or "2." stays as typed until the field loses the keyboard.
    (define (number-field ed key label value whole?)
      (km/ui-row 22 2)
      (km/ui-label label)
      (let* ((typed (assq key (%fields ed)))
             (shown (if (and typed (km/ui-text-focused?) (eqv? (cddr typed) value)) (cadr typed) (number->text value)))
             (next (km/ui-text-input (string-append "ed-field-" (symbol->string key)) shown)))
        (unless (string=? next shown)
          (let* ((v (string->number next))
                 (ok? (and v (real? v) (< -1e9 v 1e9) (or (not whole?) (integer? v))))
                 (now (if ok? (editor-set! ed key (cond (whole? (exact v)) ((exact-integer? v) v) (else (inexact v)))) value)))
            (%fields-set! ed (cons (cons key (cons next now)) (%fields ed)))))))

    ;; Up to three decimals, and never an exponent.
    (define (number->text v)
      (if (exact-integer? v)
          (number->string v)
          (let* ((n (exact (round (* 1000 (abs v))))) (part (number->string (+ 1000 (remainder n 1000)))))
            (let trim ((end 4))
              (if (and (> end 1) (char=? (string-ref part (- end 1)) #\0))
                  (trim (- end 1))
                  (string-append (if (and (< v 0) (> n 0)) "-" "") (number->string (quotient n 1000)) (if (> end 1) "." "") (substring part 1 end)))))))

    (define (draw-status ed)
      (let* ((world (editor-world ed)) (y (- (km/height) status-h)) (p (editor-ground-at ed (km/mouse-x) (km/mouse-y)))
             (c (and p (world-ref world (editor-layer ed) (car p) (cdr p))))
             (where (if (and c (not (over-panel? (km/mouse-x) (km/mouse-y))))
                        (string-append (number->string (cell (car p))) ", " (number->string (cell (cdr p))) "  " (char-label ed (editor-layer ed) c))
                        ""))
             (text (if (> (%message-time ed) 0.0) (editor-message ed) (list-ref (assq (editor-tool ed) tools) 2)))
             (count (string-append (number->string (world-entity-count world)) " entities")))
        (km/rect 0 y (km/width) status-h 22 24 32 255)
        (km/rect 0 y (km/width) 1 70 74 90 255)
        (km/text (km/ui-fit-text where 220) 8 (+ y 8) 1.2 200 210 230 255)
        (km/text (km/ui-fit-text text (- (km/width) 250 130)) 240 (+ y 8) 1.2 240 225 170 255)
        (km/text count (- (km/width) 120) (+ y 8) 1.2 170 175 190 255)))))
