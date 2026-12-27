; Source-level debugging of Daybreak programs, on top of whichever backend runs them: builds .day files for a launch,
; reads the .daymap.json the compiler writes, shows values the way Daybreak does, hides the compiler's temporaries, and
; steps over code that is not Daybreak.
;
; Importing this library registers it as "daybreak". It is not a backend: its session has the operations at the end of
; this file, which bred_dbg_adapter.c calls, and stays open until the editor closes. bred imports it the first time a
; launch or a dbg/ procedure needs it, so it is not part of init.scm.
(define-library (bred debug-daybreak)
  (export open-daybreak-session)
  (import (scheme base)
          (scheme process-context)
          (scheme file)
          (bred core)
          (bred debug-adapter)
          (bred debug-native)
          (bred text)
          (summa json)
          (only (summa path) path-basename path-dirname)
          (summa regex))
  (begin
    (define (find-first ok? xs)
      (and (pair? xs) (if (ok? (car xs)) (car xs) (find-first ok? (cdr xs)))))

    (define (filter keep? xs)
      (let loop ((xs xs) (acc '()))
        (cond ((null? xs) (reverse acc))
              ((keep? (car xs)) (loop (cdr xs) (cons (car xs) acc)))
              (else (loop (cdr xs) acc)))))

    (define (day-file? path) (string-suffix? ".day" path))

    ; ── Map ──

    (define (strings object key) (filter string? (items object key)))

    (define (read-file path)
      (call-with-input-file path
        (lambda (port)
          (let loop ((parts '()))
            (let ((part (read-string 65536 port)))
              (if (eof-object? part)
                  (apply string-append (reverse parts))
                  (loop (cons part parts))))))))

    ; Each variant as (c-name value . shown), under the name of its enum.
    (define (enum-entry enum)
      (let ((name (or (text enum "name") "")))
        (cons name
              (let loop ((variants (items enum "variants")) (i 0))
                (if (null? variants)
                    '()
                    (cons (cons (text (car variants) "c_name")
                                (cons (int (car variants) "value" i)
                                      (string-append name "." (or (text (car variants) "name") ""))))
                          (loop (cdr variants) (+ i 1))))))))

    ; ── Values ──

    ; "0x10" or "16", or #f.
    (define (parse-integer s)
      (let* ((s (string-trim s))
             (n (if (string-prefix? "0x" s) (string->number (substring s 2 (string-length s)) 16) (string->number s))))
        (and n (exact-integer? n) n)))

    (define (clean-type type)
      (string-trim (cadr (regex-find "^\\s*(?:const )?(?:enum )?(.*)$" type 'dotall))))

    ; The first string in what a debugger printed, with its quotes, or #f.
    (define (quoted-part value)
      (let ((m (regex-find "\"(?:[^\"\\\\]|\\\\.)*\"" value 'dotall))) (and m (car m))))

    (define (string-value value)
      (let ((m (regex-find "value\\s*=\\s*[^\",}]*(\"(?:[^\"\\\\]|\\\\.)*\")" value 'dotall))) (and m (cadr m))))

    (define (length-value value)
      (let ((m (regex-find "length\\s*=\\s*([^,}\\s]+)" value))) (and m (cadr m))))

    ; What the format operation returns. kind is #f, or what bred should take the value for.
    (define (shown display kind)
      (list (cons 'display display) (cons 'kind kind)))

    ; What the target answers for an expression, or #f.
    (define (evaluate . parts)
      (and (string=? (dbg/state) "stopped")
           (guard (e (#t #f)) (dbg/eval (apply string-append parts)))))

    (define (format-string value expr)
      (define (with-length s n)
        (and s n (shown (string-append (if (> (string-length s) 200) (substring s 0 200) s) " (len=" n ")") 'string)))
      (or (and (string-prefix? "{" value) (with-length (string-value value) (length-value value)))
          (and (member value '("0x0" "NULL" "nullptr")) (shown "<null>" #f))
          (and (not (string=? expr ""))
               (let ((s (evaluate "((SummaString)(" expr "))->value")))
                 (with-length (and s (quoted-part s)) (evaluate "((SummaString)(" expr "))->length"))))))

    ; The first eight elements of a DbIntList, or #f.
    (define (int-list-elements expr n)
      (let loop ((i 0) (parts '()))
        (if (= i (min n 8))
            (string-append "[" (string-join (reverse (if (> n 8) (cons "..." parts) parts)) ", ") "]")
            (let ((element (evaluate "((const int64_t*)(((SummaArray)(" expr "))->elements))[" (number->string i) "]")))
              (and element (loop (+ i 1) (cons element parts)))))))

    (define (format-array name value expr)
      (define (sized n) (shown (string-append name "[len=" n "]") 'array))
      (let ((inline (and (string-prefix? "{" value) (length-value value))))
        (if inline
            (sized inline)
            (let* ((answer (and (not (string=? expr "")) (evaluate "((SummaArray)(" expr "))->length")))
                   (n (and answer (parse-integer answer)))
                   (elements (and n (> n 0) (string=? name "DbIntList") (int-list-elements expr n))))
              (cond (elements (shown elements 'array))
                    ((and n (>= n 0)) (sized (number->string n)))
                    (else #f))))))

    (define c-string-types '("ccstring" "cstring" "const char *" "char *" "const char*" "char*"))

    (define (format-by-type type value expr)
      (define (type-has? pattern) (regex-find pattern type))
      (cond ((and (member type c-string-types) (quoted-part value)) => (lambda (s) (shown s 'string)))
            ((type-has? "SummaString") (format-string value expr))
            ((type-has? "DbIntList") (format-array "DbIntList" value expr))
            ((type-has? "SummaArray") (format-array "SummaArray" value expr))
            ((and (type-has? "\\[") (string-prefix? "{" value))
             (shown (if (string-suffix? "}" value)
                        (string-append "[" (substring value 1 (- (string-length value) 1)) "]")
                        value)
                    'array))
            (else #f)))

    ; ── Building ──

    (define (file? path)
      (let* ((real (bred/file-truename path))
             (attributes (and real (bred/file-attributes real))))
        (and attributes (not (field attributes 'directory?)) attributes)))

    ; Whether anybody may run it, which is all the mode bits tell.
    (define (program? path)
      (let ((attributes (file? path)))
        (and attributes
             (let ((mode (field attributes 'mode)))
               (or (odd? mode) (odd? (quotient mode 8)) (odd? (quotient mode 64)))))))

    (define (env name)
      (let ((value (get-environment-variable name))) (and value (not (string=? value "")) value)))

    (define (in-path name)
      (find-first program?
                  (map (lambda (m) (string-append (car m) "/" name))
                       (regex-find-all "[^:]+" (or (env "PATH") "")))))

    (define (under root path) (string-append root "/" path))

    (define (project-roots)
      (let ((root (bred/project-root))) (if (string=? root "") '() (list root))))

    (define (find-daybreak)
      (define built '("daybreak/daybreak" "bazel-bin/daybreak/daybreak"))
      (or (find-first program?
                      (append (let ((exe (env "BRED_DAYBREAK_EXE"))) (if exe (list exe) '()))
                              built
                              (apply append
                                     (map (lambda (root) (map (lambda (path) (under root path)) built))
                                          (project-roots)))))
          (in-path "daybreak")))

    ; Up to `depth` directories that contain the path, innermost first.
    (define (ancestors path depth)
      (let ((parent (path-dirname path)))
        (if (or (= depth 0) (string=? parent path)) '() (cons parent (ancestors parent (- depth 1))))))

    ; The checkout or installation with the headers that generated code includes.
    (define (find-include-root program)
      (find-first (lambda (root)
                    (and (file? (under root "daybreak/include/daybreak/db_runtime.h"))
                         (file? (under root "include/summa/array/array.h"))))
                  (append '(".")
                          (project-roots)
                          (ancestors (or (bred/file-truename program) program) 8))))

    ; #f, or what the program said on its error output if it failed. Gives up on one that is silent for 15 seconds.
    (define (run argv)
      (define errors (open-output-string))
      (guard (e (#t (string-append "failed to spawn " (car argv))))
        (let ((process (bred/process-start argv #:on-stderr (lambda (text) (write-string text errors)))))
          (let loop ()
            (let ((result (bred/process-wait! process 15000)))
              (cond ((eq? result #t) (loop))
                    ((eqv? result 0) #f)
                    (else
                     (unless result (bred/process-kill! process))
                     (let ((said (get-output-string errors)))
                       (cond ((not (string=? said "")) said)
                             (result "unknown error")
                             (else "timed out"))))))))))

    ; A new directory that only this user can read, or #f.
    (define (make-build-directory)
      (let ((made (bred/process-run
                    (list "mktemp" "-d" (under (or (env "TEST_TMPDIR") (env "TMPDIR") "/tmp") "bred_db_XXXXXX")))))
        (and (eqv? 0 (field made 'exit)) (string-trim (field made 'stdout)))))

    ; ── Stepping ──

    (define max-hops 32)

    (define (day-frame? frame) (day-file? (field frame 'file)))

    ; Frames from before main and after it.
    (define (startup-frame? frame)
      (let ((func (field frame 'func)))
        (or (string=? (field frame 'file) "")
            (string=? func "start")
            (regex-find "_start|exit|libc|dyld" func))))

    ; How to get back to Daybreak code from where a step ended, or #f if it is there.
    (define (way-back frames)
      (cond ((null? frames) 'step-over)
            ((day-frame? (car frames)) #f)
            ((find-first day-frame? (cdr frames)) 'step-out)
            ((startup-frame? (car frames)) 'continue)
            (else 'step-over)))

    ; ── Session ──

    (define (open-daybreak-session)
      (define active? #f)
      (define modules '())           ; paths of the source files, as the debug info has them
      (define enums '())             ; see enum-entry
      (define temporaries '())       ; prefixes of the names the compiler makes up
      (define filter-steps? #t)
      (define stepping? #f)
      (define hops 0)                ; steps added to the one the user asked for
      (define build-directory #f)

      ; ok. The map stays as it was when the file is not one.
      (define (load-map! path)
        (guard (e (#t #f))
          (let* ((json (string->json (read-file path)))
                 (object? (or (null? json) (and (pair? json) (pair? (car json)) (string? (caar json)))))
                 (prefixes (filter (lambda (p) (not (string=? p ""))) (strings json "synthetic_prefixes")))
                 (new-enums (map enum-entry (items json "enums"))))
            (and object?
                 (begin
                   (set! modules (strings json "modules"))
                   (set! enums new-enums)
                   (set! temporaries (if (null? prefixes) '("db_match_" "_db_" "__db_") prefixes))
                   (set! active? #t)
                   (set! filter-steps? #t)
                   (dbg/register-printer! "SummaString"
                     "(lambda (s) (if (string? s) s (string-append \"SummaString\" \"\")))")
                   (dbg/register-printer! "DbIntList" "(lambda (xs) (if (string? xs) xs \"DbIntList\"))")
                   #t)))))

      ; ── Launching ──

      (define (stop)
        (set! stepping? #f)
        (when build-directory
          (bred/process-run (list "rm" "-rf" build-directory)) ; from mktemp
          (set! build-directory #f))
        #t)

      ; What launch returns, for a .day file.
      (define (build program include-dir)
        (stop)
        (let ((daybreak (find-daybreak))
              (cc (or (in-path "cc") (in-path "clang") (in-path "gcc")))
              (root (find-include-root program)))
          (cond ((not daybreak) "daybreak compiler executable not found")
                ((not cc) "C compiler (cc/clang/gcc) not found")
                ((not root) "unable to locate daybreak/include and summa include headers")
                (else
                 (set! build-directory (make-build-directory))
                 (if build-directory
                     (let ((result (compile daybreak cc root program include-dir)))
                       (when (string? result) (stop))
                       result)
                     "cannot create a temporary directory")))))

      (define (compile daybreak cc root program include-dir)
        (define c-file (under build-directory "program.c"))
        (define binary (under build-directory "program"))
        (define map-file (under build-directory "program.daymap.json"))
        (define directory (path-dirname program))
        (define parent (path-dirname directory))
        (define (include dir) (list "-I" dir))
        (cond ((run (append (list daybreak "emit" "-g" "--debug-map" map-file)
                            (include directory)
                            (if (string=? parent directory) '() (include parent))
                            (if include-dir (include include-dir) '())
                            (list program "-o" c-file)))
               => (lambda (why) (string-append "daybreak emit failed: " why)))
              ((run (list cc "-std=c2x" "-g" "-O0"
                          (string-append "-I" root "/daybreak/include")
                          (string-append "-I" root "/include")
                          "-o" binary c-file "-lm"))
               => (lambda (why) (string-append "daybreak C compile failed: " why)))
              ((load-map! map-file) (list (cons 'program binary)))
              (else "failed to load generated daymap")))

      ; config has program, map and include-dir, which can be #f, and build?, which is #f when nothing will run the
      ; program. Returns ok, an alist with the program to run instead, or a string saying what went wrong.
      (define (launch config)
        (let ((program (field config 'program))
              (map-file (field config 'map)))
          (set! stepping? #f)
          (cond ((and (day-file? program) (field config 'build?)) (build program (field config 'include-dir)))
                ((day-file? program) (if map-file (load-map! map-file) (set! active? #t)) #t)
                ((not map-file) (load-map! (string-append program ".daymap.json")) #t)
                ((load-map! map-file) #t)
                (else (string-append "failed to load daymap: " map-file)))))

      ; The path that debug info has for a source file, or #f. The program may have been built somewhere else, so the
      ; name alone decides if only one module has it.
      (define (source-path file)
        (and active?
             (let ((real (bred/file-truename file))
                   (namesakes (filter (lambda (m) (string=? (path-basename m) (path-basename file))) modules)))
               (cond ((member file modules) file)
                     ((and real (member real modules)) real)
                     ((and (pair? namesakes) (null? (cdr namesakes))) (car namesakes))
                     (else real)))))

      ; ── Showing values ──

      (define (hidden names)
        (if active?
            (filter (lambda (name) (find-first (lambda (prefix) (string-prefix? prefix name)) temporaries)) names)
            '()))

      ; "Enum.Variant" for the variant of the named enum with this value, or #f.
      (define (variant-by-value name value)
        (let* ((enum (assoc (clean-type name) enums))
               (variant (and enum (find-first (lambda (v) (eqv? (cadr v) value)) (cdr enum)))))
          (and variant (cddr variant))))

      ; Same, for an enumerator of the C code. Debuggers print one without its type.
      (define (variant-by-name c-name)
        (let loop ((enums enums))
          (and (pair? enums)
               (let ((variant (assoc c-name (cdar enums))))
                 (if variant (cddr variant) (loop (cdr enums)))))))

      (define (enum-name type value)
        (if (string? value)
            (or (variant-by-name value)
                (and (assoc (clean-type type) enums) (variant-by-value type (parse-integer value))))
            (variant-by-value (if (symbol? type) (symbol->string type) type) value)))

      ; var has name, type, value and expr. #f leaves it as the debugger shows it.
      (define (format var)
        (and active?
             (let* ((type (field var 'type))
                    (value (field var 'value))
                    (variant (enum-name type value)))
               (if variant (shown variant #f) (format-by-type type value (field var 'expr))))))

      ; ── Stepping ──

      ; Called with #t when the user steps, and with #f when that is over for another reason than a stop.
      (define (step! on?)
        (set! stepping? (and on? active? filter-steps?))
        (set! hops 0)
        #t)

      ; Called at every stop, with whether it is the end of a step. Returns what to do instead of showing it, or #f.
      (define (next-step step?)
        (let ((action (and stepping? step? (< hops max-hops) (way-back (dbg/stack)))))
          (if action (set! hops (+ hops 1)) (set! stepping? #f))
          action))

      (list (cons 'launch launch)
            (cons 'stop stop)
            (cons 'source-path source-path)
            (cons 'hidden hidden)
            (cons 'format format)
            (cons 'step step!)
            (cons 'next-step next-step)
            (cons 'load-map load-map!)
            (cons 'active? (lambda () active?))
            (cons 'step-filter (lambda (on?) (set! filter-steps? on?) (unless on? (set! stepping? #f)) #t))
            (cons 'enum-name enum-name)))

    (dbg/register-adapter! "daybreak" "DAYBREAK" open-daybreak-session)))
