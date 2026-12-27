; The debugger as programs see it: the dbg/ procedures, which are also defined at the top level.
(define-library (bred debug)
  (export dbg/state
          dbg/launch!
          dbg/last-error
          dbg/stop!
          dbg/continue!
          dbg/pause!
          dbg/step-over!
          dbg/step-into!
          dbg/step-out!
          dbg/select-frame!
          dbg/select-thread!
          dbg/locals
          dbg/describe-locals
          dbg/var
          dbg/eval
          dbg/eval-scheme
          dbg/mem
          dbg/reg
          dbg/stack
          dbg/threads
          dbg/breakpoints
          dbg/toggle-breakpoint!
          dbg/add-watch!
          dbg/add-scheme-watch!
          dbg/remove-watch!
          dbg/register-printer!
          dbg/add-hook!
          dbg/add-source-map!
          dbg/clear-source-maps!
          dbg/define-target!
          dbg/load-daybreak-map!
          dbg/define-daybreak-target!
          dbg/daybreak-active?
          dbg/daybreak-step-filter!
          dbg/daybreak-enum-name
          dbg/daybreak-launch!
          dbg/pair-array!
          dbg/pair-array-fields!
          dbg/unpair-array!
          dbg/clear-array-pairs!
          dbg/set-page-size!
          dbg/register-adapter!
          dbg/notify-stopped!
          dbg/notify-running!
          dbg/notify-exited!
          dbg/console-append!
          dbg/output-append!
          dbg/adapter-breakpoints
          dbg/breakpoint-verified!
          dbg/field
          dbg/ptr-addr
          dbg/ptr-null?
          dbg/slice)
  (import (scheme base)
          (bred debug-session))
  (begin
    (define (dbg/field alist key . default-opt)
      (if (list? alist)
          (let ((cell (assq key alist)))
            (if cell
                (cdr cell)
                (if (null? default-opt) #f (car default-opt))))
          (if (null? default-opt) #f (car default-opt))))

    (define (dbg/ptr-addr ptr)
      (dbg/field ptr 'addr 0))

    (define (dbg/ptr-null? ptr)
      (dbg/field ptr 'null? #t))

    (define (dbg/slice seq start count)
      (cond
        ((vector? seq)
         (let* ((n (vector-length seq))
                (s (max 0 start))
                (e (min n (+ s count))))
           (vector-copy seq s e)))
        ((bytevector? seq)
         (let* ((n (bytevector-length seq))
                (s (max 0 start))
                (e (min n (+ s count))))
           (bytevector-copy seq s e)))
        (else seq)))))
