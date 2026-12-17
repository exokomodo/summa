(define-library (summa spitball)
  (export
    ;; World lifecycle & config
    spitball-world-create
    spitball-world-destroy
    spitball-world-step
    spitball-world-set-gravity!
    spitball-world-gravity
    spitball-world-body-count
    spitball-world-joint-count
    spitball-world-bodies
    spitball-world-joints

    ;; Shapes & bodies
    spitball-create-sphere
    spitball-create-box
    spitball-create-capsule
    spitball-create-plane
    spitball-create-convex-hull
    spitball-destroy-body
    spitball-body-valid?
    spitball-body-type
    spitball-body-shape-info
    spitball-body-position
    spitball-body-set-position!
    spitball-body-orientation
    spitball-body-set-orientation!
    spitball-body-transform
    spitball-body-render-matrix
    spitball-body-aabb
    spitball-body-velocity
    spitball-body-set-velocity!
    spitball-body-angular-velocity
    spitball-body-set-angular-velocity!
    spitball-body-mass
    spitball-body-set-material!
    spitball-body-set-damping!
    spitball-body-set-axis-locks!
    spitball-body-set-filter!
    spitball-body-set-sensor!
    spitball-body-bullet?
    spitball-body-set-bullet!
    spitball-body-sleeping?
    spitball-body-wake!
    spitball-apply-force!
    spitball-apply-force-at-point!
    spitball-apply-torque!
    spitball-apply-impulse!
    spitball-apply-impulse-at-point!

    ;; Joints
    spitball-create-point-joint
    spitball-create-distance-joint
    spitball-create-spring-joint
    spitball-create-hinge-joint
    spitball-create-slider-joint
    spitball-destroy-joint
    spitball-joint-valid?
    spitball-joint-set-limits!
    spitball-joint-set-motor!
    spitball-joint-set-motor-damping!
    spitball-joint-set-break-impulse!
    spitball-joint-reaction-impulse
    spitball-joint-hinge-angle
    spitball-joint-slider-position
    spitball-joint-anchors

    ;; Spatial queries & events
    spitball-raycast-closest
    spitball-raycast-all
    spitball-sphere-cast
    spitball-query-aabb
    spitball-overlap-point
    spitball-contact-events)

  (import (scheme base)
          (summa spitball raw))

  (begin
    (define (parse-vec3-call args rest-fn)
      (if (and (pair? args) (pair? (car args)))
          (rest-fn (car args) (cdr args))
          (if (and (pair? args) (pair? (cdr args)) (pair? (cddr args)))
              (rest-fn (list (car args) (cadr args) (list-ref args 2))
                       (cdr (cddr args)))
              (error "expected 3D vector (x y z) or x y z"))))

    (define (parse-quat-arg args)
      (if (and (pair? args) (pair? (car args)))
          (car args)
          (if (= (length args) 4)
              args
              (error "expected quaternion (x y z w) or x y z w"))))

    ;; ── World lifecycle & config ──────────────────────────────────────────────

    (define (spitball-world-create . opts)
      (if (null? opts)
          (raw-world-create)
          (parse-vec3-call opts (lambda (g more) (apply raw-world-create (cons g more))))))

    (define (spitball-world-destroy world)
      (raw-world-destroy world))

    (define (spitball-world-step world dt)
      (raw-world-step world dt))

    (define (spitball-world-set-gravity! world . args)
      (parse-vec3-call args (lambda (g _rest) (raw-world-set-gravity! world g))))

    (define (spitball-world-gravity world)
      (raw-world-gravity world))

    (define (spitball-world-body-count world)
      (raw-world-body-count world))

    (define (spitball-world-joint-count world)
      (raw-world-joint-count world))

    (define (spitball-world-bodies world)
      (raw-world-bodies world))

    (define (spitball-world-joints world)
      (raw-world-joints world))

    ;; ── Shapes & bodies ───────────────────────────────────────────────────────

    (define (spitball-create-sphere world pos radius . opts)
      (apply raw-create-sphere world pos radius opts))

    (define (spitball-create-box world pos half-extents . opts)
      (apply raw-create-box world pos half-extents opts))

    (define (spitball-create-capsule world pos radius half-height . opts)
      (apply raw-create-capsule world pos radius half-height opts))

    (define (spitball-create-plane world normal distance . opts)
      (apply raw-create-plane world normal distance opts))

    (define (spitball-create-convex-hull world pos vertices . opts)
      (apply raw-create-convex-hull world pos vertices opts))

    (define (spitball-destroy-body world body)
      (raw-destroy-body world body))

    (define (spitball-body-valid? world body)
      (raw-body-valid? world body))

    (define (spitball-body-type world body)
      (let ((t (raw-body-type world body)))
        (if (string? t) (string->symbol t) t)))

    (define (spitball-body-shape-info world body)
      (let ((info (raw-body-shape-info world body)))
        (if (pair? info)
            (cons (string->symbol (car info)) (cdr info))
            info)))

    (define (spitball-body-position world body)
      (raw-body-position world body))

    (define (spitball-body-set-position! world body . args)
      (parse-vec3-call args (lambda (v _rest) (raw-body-set-position! world body v))))

    (define (spitball-body-orientation world body)
      (raw-body-orientation world body))

    (define (spitball-body-set-orientation! world body . args)
      (raw-body-set-orientation! world body (parse-quat-arg args)))

    (define (spitball-body-transform world body)
      (raw-body-transform world body))

    (define (spitball-body-render-matrix world body)
      (raw-body-render-matrix world body))

    (define (spitball-body-aabb world body)
      (raw-body-aabb world body))

    (define (spitball-body-velocity world body)
      (raw-body-velocity world body))

    (define (spitball-body-set-velocity! world body . args)
      (parse-vec3-call args (lambda (v _rest) (raw-body-set-velocity! world body v))))

    (define (spitball-body-angular-velocity world body)
      (raw-body-angular-velocity world body))

    (define (spitball-body-set-angular-velocity! world body . args)
      (parse-vec3-call args (lambda (v _rest) (raw-body-set-angular-velocity! world body v))))

    (define (spitball-body-mass world body)
      (raw-body-mass world body))

    (define (spitball-body-set-material! world body friction restitution . opts)
      (apply raw-body-set-material! world body friction restitution opts))

    (define (spitball-body-set-damping! world body linear-damping angular-damping)
      (raw-body-set-damping! world body linear-damping angular-damping))

    (define (spitball-body-set-axis-locks! world body linear-mask angular-mask)
      (raw-body-set-axis-locks! world body linear-mask angular-mask))

    (define (spitball-body-set-filter! world body category mask)
      (raw-body-set-filter! world body category mask))

    (define (spitball-body-set-sensor! world body sensor?)
      (raw-body-set-sensor! world body sensor?))

    (define (spitball-body-bullet? world body)
      (raw-body-bullet? world body))

    (define (spitball-body-set-bullet! world body bullet?)
      (raw-body-set-bullet! world body bullet?))

    (define (spitball-body-sleeping? world body)
      (raw-body-sleeping? world body))

    (define (spitball-body-wake! world body)
      (raw-body-wake! world body))

    (define (spitball-apply-force! world body . args)
      (parse-vec3-call args (lambda (v _rest) (raw-apply-force! world body v))))

    (define (spitball-apply-force-at-point! world body force point)
      (raw-apply-force-at-point! world body force point))

    (define (spitball-apply-torque! world body . args)
      (parse-vec3-call args (lambda (v _rest) (raw-apply-torque! world body v))))

    (define (spitball-apply-impulse! world body . args)
      (parse-vec3-call args (lambda (v _rest) (raw-apply-impulse! world body v))))

    (define (spitball-apply-impulse-at-point! world body impulse point)
      (raw-apply-impulse-at-point! world body impulse point))

    ;; ── Joints ────────────────────────────────────────────────────────────────

    (define (spitball-create-point-joint world body-a body-b anchor-a anchor-b . opts)
      (apply raw-create-point-joint world body-a body-b anchor-a anchor-b opts))

    (define (spitball-create-distance-joint world body-a body-b anchor-a anchor-b . opts)
      (apply raw-create-distance-joint world body-a body-b anchor-a anchor-b opts))

    (define (spitball-create-spring-joint world body-a body-b anchor-a anchor-b . opts)
      (apply raw-create-spring-joint world body-a body-b anchor-a anchor-b opts))

    (define (spitball-create-hinge-joint world body-a body-b anchor-a anchor-b . opts)
      (apply raw-create-hinge-joint world body-a body-b anchor-a anchor-b opts))

    (define (spitball-create-slider-joint world body-a body-b anchor-a anchor-b . opts)
      (apply raw-create-slider-joint world body-a body-b anchor-a anchor-b opts))

    (define (spitball-destroy-joint world joint)
      (raw-destroy-joint world joint))

    (define (spitball-joint-valid? world joint)
      (raw-joint-valid? world joint))

    (define (spitball-joint-set-limits! world joint enable? lower upper)
      (raw-joint-set-limits! world joint enable? lower upper))

    (define (spitball-joint-set-motor! world joint enable? speed max-force)
      (raw-joint-set-motor! world joint enable? speed max-force))

    (define (spitball-joint-set-motor-damping! world joint damping)
      (raw-joint-set-motor-damping! world joint damping))

    (define (spitball-joint-set-break-impulse! world joint break-impulse)
      (raw-joint-set-break-impulse! world joint break-impulse))

    (define (spitball-joint-reaction-impulse world joint)
      (raw-joint-reaction-impulse world joint))

    (define (spitball-joint-hinge-angle world joint)
      (raw-joint-hinge-angle world joint))

    (define (spitball-joint-slider-position world joint)
      (raw-joint-slider-position world joint))

    (define (spitball-joint-anchors world joint)
      (let ((ja (raw-joint-anchors world joint)))
        (if (pair? ja)
            (cons (string->symbol (car ja)) (cdr ja))
            ja)))

    ;; ── Spatial queries & events ──────────────────────────────────────────────

    (define (spitball-raycast-closest world origin dir max-dist . opts)
      (apply raw-raycast-closest world origin dir max-dist opts))

    (define (spitball-raycast-all world origin dir max-dist . opts)
      (apply raw-raycast-all world origin dir max-dist opts))

    (define (spitball-sphere-cast world origin radius dir max-dist . opts)
      (apply raw-sphere-cast world origin radius dir max-dist opts))

    (define (spitball-query-aabb world min-or-aabb . opts)
      (if (and (pair? min-or-aabb) (pair? (car min-or-aabb)))
          (apply raw-query-aabb world (car min-or-aabb) (cadr min-or-aabb) opts)
          (if (pair? opts)
              (apply raw-query-aabb world min-or-aabb (car opts) (cdr opts))
              (error "spitball-query-aabb expects (world aabb) or (world min max)"))))

    (define (spitball-overlap-point world point . opts)
      (apply raw-overlap-point world point opts))

    (define (spitball-contact-events world)
      (map (lambda (ev) (cons (string->symbol (car ev)) (cdr ev)))
           (raw-contact-events world)))))
