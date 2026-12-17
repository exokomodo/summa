(define-library (summa spitflat)
  (export
    ;; World lifecycle & config
    spitflat-world-create
    spitflat-world-destroy
    spitflat-world-step
    spitflat-world-set-gravity!
    spitflat-world-gravity
    spitflat-world-body-count
    spitflat-world-joint-count
    spitflat-world-bodies
    spitflat-world-joints

    ;; Shapes & bodies
    spitflat-create-circle
    spitflat-create-box
    spitflat-create-capsule
    spitflat-create-segment
    spitflat-create-polygon
    spitflat-destroy-body
    spitflat-body-valid?
    spitflat-body-type
    spitflat-body-shape-info
    spitflat-body-position
    spitflat-body-set-position!
    spitflat-body-angle
    spitflat-body-set-angle!
    spitflat-body-velocity
    spitflat-body-set-velocity!
    spitflat-body-angular-velocity
    spitflat-body-set-angular-velocity!
    spitflat-body-world-vertices
    spitflat-body-aabb
    spitflat-body-set-material!
    spitflat-body-set-damping!
    spitflat-body-set-fixed-rotation!
    spitflat-body-set-filter!
    spitflat-body-set-sensor!
    spitflat-body-bullet?
    spitflat-body-set-bullet!
    spitflat-body-sleeping?
    spitflat-body-wake!
    spitflat-apply-force!
    spitflat-apply-force-at-point!
    spitflat-apply-torque!
    spitflat-apply-impulse!
    spitflat-apply-impulse-at-point!

    ;; Joints
    spitflat-create-revolute-joint
    spitflat-create-distance-joint
    spitflat-create-spring-joint
    spitflat-create-weld-joint
    spitflat-create-mouse-joint
    spitflat-create-prismatic-joint
    spitflat-joint-set-target!
    spitflat-destroy-joint
    spitflat-joint-valid?
    spitflat-joint-set-limits!
    spitflat-joint-set-motor!
    spitflat-joint-set-motor-damping!
    spitflat-joint-set-break-impulse!
    spitflat-joint-reaction-impulse
    spitflat-joint-revolute-angle
    spitflat-joint-prismatic-translation
    spitflat-joint-anchors

    ;; Spatial queries & events
    spitflat-raycast-closest
    spitflat-raycast-all
    spitflat-query-aabb
    spitflat-query-point
    spitflat-contact-events)

  (import (scheme base)
          (summa spitflat raw))

  (begin
    (define (parse-vec2-call args rest-fn)
      (if (and (pair? args) (pair? (car args)))
          (rest-fn (car args) (cdr args))
          (if (and (pair? args) (pair? (cdr args)))
              (rest-fn (list (car args) (cadr args)) (cddr args))
              (error "expected 2D vector (x y) or x y"))))

    ;; ── World lifecycle & config ──────────────────────────────────────────────

    (define (spitflat-world-create . opts)
      (if (null? opts)
          (raw-world-create)
          (parse-vec2-call opts (lambda (g more) (apply raw-world-create (cons g more))))))

    (define (spitflat-world-destroy world)
      (raw-world-destroy world))

    (define (spitflat-world-step world dt)
      (raw-world-step world dt))

    (define (spitflat-world-set-gravity! world . args)
      (parse-vec2-call args (lambda (g _rest) (raw-world-set-gravity! world g))))

    (define (spitflat-world-gravity world)
      (raw-world-gravity world))

    (define (spitflat-world-body-count world)
      (raw-world-body-count world))

    (define (spitflat-world-joint-count world)
      (raw-world-joint-count world))

    (define (spitflat-world-bodies world)
      (raw-world-bodies world))

    (define (spitflat-world-joints world)
      (raw-world-joints world))

    ;; ── Shapes & bodies ───────────────────────────────────────────────────────

    (define (spitflat-create-circle world pos radius . opts)
      (apply raw-create-circle world pos radius opts))

    (define (spitflat-create-box world pos hx hy . opts)
      (apply raw-create-box world pos hx hy opts))

    (define (spitflat-create-capsule world pos p1 p2 radius . opts)
      (apply raw-create-capsule world pos p1 p2 radius opts))

    (define (spitflat-create-segment world p1 p2 . opts)
      (apply raw-create-segment world p1 p2 opts))

    (define (spitflat-create-polygon world pos vertices . opts)
      (apply raw-create-polygon world pos vertices opts))

    (define (spitflat-destroy-body world body)
      (raw-destroy-body world body))

    (define (spitflat-body-valid? world body)
      (raw-body-valid? world body))

    (define (spitflat-body-type world body)
      (let ((t (raw-body-type world body)))
        (if (string? t) (string->symbol t) t)))

    (define (spitflat-body-shape-info world body)
      (let ((info (raw-body-shape-info world body)))
        (if (pair? info)
            (cons (string->symbol (car info)) (cdr info))
            info)))

    (define (spitflat-body-position world body)
      (raw-body-position world body))

    (define (spitflat-body-set-position! world body . args)
      (parse-vec2-call args (lambda (v _rest) (raw-body-set-position! world body v))))

    (define (spitflat-body-angle world body)
      (raw-body-angle world body))

    (define (spitflat-body-set-angle! world body angle)
      (raw-body-set-angle! world body angle))

    (define (spitflat-body-velocity world body)
      (raw-body-velocity world body))

    (define (spitflat-body-set-velocity! world body . args)
      (parse-vec2-call args (lambda (v _rest) (raw-body-set-velocity! world body v))))

    (define (spitflat-body-angular-velocity world body)
      (raw-body-angular-velocity world body))

    (define (spitflat-body-set-angular-velocity! world body omega)
      (raw-body-set-angular-velocity! world body omega))

    (define (spitflat-body-world-vertices world body)
      (raw-body-world-vertices world body))

    (define (spitflat-body-aabb world body)
      (raw-body-aabb world body))

    (define (spitflat-body-set-material! world body friction restitution . opts)
      (apply raw-body-set-material! world body friction restitution opts))

    (define (spitflat-body-set-damping! world body linear-damping angular-damping)
      (raw-body-set-damping! world body linear-damping angular-damping))

    (define (spitflat-body-set-fixed-rotation! world body fixed?)
      (raw-body-set-fixed-rotation! world body fixed?))

    (define (spitflat-body-set-filter! world body category mask)
      (raw-body-set-filter! world body category mask))

    (define (spitflat-body-set-sensor! world body sensor?)
      (raw-body-set-sensor! world body sensor?))

    (define (spitflat-body-bullet? world body)
      (raw-body-bullet? world body))

    (define (spitflat-body-set-bullet! world body bullet?)
      (raw-body-set-bullet! world body bullet?))

    (define (spitflat-body-sleeping? world body)
      (raw-body-sleeping? world body))

    (define (spitflat-body-wake! world body)
      (raw-body-wake! world body))

    (define (spitflat-apply-force! world body . args)
      (parse-vec2-call args (lambda (v _rest) (raw-apply-force! world body v))))

    (define (spitflat-apply-force-at-point! world body force point)
      (raw-apply-force-at-point! world body force point))

    (define (spitflat-apply-torque! world body torque)
      (raw-apply-torque! world body torque))

    (define (spitflat-apply-impulse! world body . args)
      (parse-vec2-call args (lambda (v _rest) (raw-apply-impulse! world body v))))

    (define (spitflat-apply-impulse-at-point! world body impulse point)
      (raw-apply-impulse-at-point! world body impulse point))

    ;; ── Joints ────────────────────────────────────────────────────────────────

    (define (spitflat-create-revolute-joint world body-a body-b world-anchor . opts)
      (apply raw-create-revolute-joint world body-a body-b world-anchor opts))

    (define (spitflat-create-distance-joint world body-a body-b anchor-a anchor-b . opts)
      (apply raw-create-distance-joint world body-a body-b anchor-a anchor-b opts))

    (define (spitflat-create-spring-joint world body-a body-b anchor-a anchor-b . opts)
      (apply raw-create-spring-joint world body-a body-b anchor-a anchor-b opts))

    (define (spitflat-create-weld-joint world body-a body-b world-anchor . opts)
      (apply raw-create-weld-joint world body-a body-b world-anchor opts))

    (define (spitflat-create-mouse-joint world body world-target . opts)
      (apply raw-create-mouse-joint world body world-target opts))

    (define (spitflat-create-prismatic-joint world body-a body-b world-anchor world-axis . opts)
      (apply raw-create-prismatic-joint world body-a body-b world-anchor world-axis opts))

    (define (spitflat-joint-set-target! world joint . args)
      (parse-vec2-call args (lambda (t _rest) (raw-joint-set-target! world joint t))))

    (define (spitflat-destroy-joint world joint)
      (raw-destroy-joint world joint))

    (define (spitflat-joint-valid? world joint)
      (raw-joint-valid? world joint))

    (define (spitflat-joint-set-limits! world joint enable? lower upper)
      (raw-joint-set-limits! world joint enable? lower upper))

    (define (spitflat-joint-set-motor! world joint enable? speed max-force)
      (raw-joint-set-motor! world joint enable? speed max-force))

    (define (spitflat-joint-set-motor-damping! world joint damping)
      (raw-joint-set-motor-damping! world joint damping))

    (define (spitflat-joint-set-break-impulse! world joint break-impulse)
      (raw-joint-set-break-impulse! world joint break-impulse))

    (define (spitflat-joint-reaction-impulse world joint)
      (raw-joint-reaction-impulse world joint))

    (define (spitflat-joint-revolute-angle world joint)
      (raw-joint-revolute-angle world joint))

    (define (spitflat-joint-prismatic-translation world joint)
      (raw-joint-prismatic-translation world joint))

    (define (spitflat-joint-anchors world joint)
      (let ((ja (raw-joint-anchors world joint)))
        (if (pair? ja)
            (cons (string->symbol (car ja)) (cdr ja))
            ja)))

    ;; ── Spatial queries & events ──────────────────────────────────────────────

    (define (spitflat-raycast-closest world origin dir max-dist . opts)
      (apply raw-raycast-closest world origin dir max-dist opts))

    (define (spitflat-raycast-all world origin dir max-dist . opts)
      (apply raw-raycast-all world origin dir max-dist opts))

    (define (spitflat-query-aabb world min-or-aabb . opts)
      (if (and (pair? min-or-aabb) (pair? (car min-or-aabb)))
          (apply raw-query-aabb world (car min-or-aabb) (cadr min-or-aabb) opts)
          (if (pair? opts)
              (apply raw-query-aabb world min-or-aabb (car opts) (cdr opts))
              (error "spitflat-query-aabb expects (world aabb) or (world min max)"))))

    (define (spitflat-query-point world point . opts)
      (apply raw-query-point world point opts))

    (define (spitflat-contact-events world)
      (map (lambda (ev) (cons (string->symbol (car ev)) (cdr ev)))
           (raw-contact-events world)))))
