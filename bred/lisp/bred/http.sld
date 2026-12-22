; HTTP requests that do not block the editor. http:// runs on a background thread (bred/http-start) and https:// in a
; curl child process, because (summa http client) cannot verify the certificates of most public hosts. Both deliver what
; `curl --include` prints: the response head, a blank line, then the body.
(define-library (bred http)
  (export http-request
          http-stream
          http-cancel!)
  (import (scheme base)
          (scheme char)
          (scheme write)
          (summa regex)
          (bred core))
  (begin
    (define-record-type <http-handle>
      (make-handle process cancelled?)
      http-handle?
      (process handle-process set-handle-process!)
      (cancelled? handle-cancelled? set-handle-cancelled!))

    ; ── Arguments ──

    (define token "^[A-Za-z0-9!#$%&'*+.^_`|~-]+$")

    (define (matches? pattern x)
      (and (string? x) (regex-match? pattern x)))

    (define (check who ok? expected)
      (if (not ok?)
          (error (string-append who " expects " expected))))

    ; A line break in a value would add headers of its own.
    (define (header? h)
      (and (pair? h)
           (matches? token (car h))
           (string? (cdr h))
           (not (regex-match? "[\\x00-\\x08\\x0a-\\x1f\\x7f]" (cdr h)))))

    (define (option-ok? key value)
      (cond
        ((eq? key #:headers) (and (list? value)
                                  (let loop ((hs value))
                                    (or (null? hs) (and (header? (car hs)) (loop (cdr hs)))))))
        ((eq? key #:body) (or (not value) (string? value)))
        ((eq? key #:timeout) (or (not value) (and (real? value) (> value 0))))
        ((eq? key #:binary) (boolean? value))
        (else (procedure? value))))

    ; Only the message of an error is shown to the user, so the details belong in it.
    (define (option-name x)
      (if (symbol? x) (symbol->string x) "(not an #:option)"))

    ; Returns a procedure from option name to value.
    (define (parse-options who allowed defaults opts)
      (let loop ((rest opts) (found defaults))
        (cond
          ((null? rest)
           (lambda (key) (let ((cell (assq key found))) (and cell (cdr cell)))))
          ((not (memq (car rest) allowed))
           (error (string-append who " does not know the option " (option-name (car rest)))))
          ((or (null? (cdr rest)) (not (option-ok? (car rest) (cadr rest))))
           (error (string-append who " got a missing or bad value for " (option-name (car rest)))))
          (else
           (loop (cddr rest) (cons (cons (car rest) (cadr rest)) found))))))

    ; ── Transports ──

    ; Values are quoted for curl's config syntax. Regex replacement keeps this linear for large bodies.
    (define (quoted text)
      (let loop ((text text)
                 (rules '(("([\\\\\"])" . "\\$1") ("\n" . "\\n") ("\r" . "\\r"))))
        (if (null? rules)
            (string-append "\"" text "\"")
            (loop (regex-replace-all (caar rules) text (cdar rules)) (cdr rules)))))

    (define (curl-config method url headers body timeout)
      (define (line name value) (string-append name " = " (quoted value) "\n"))
      (define (has-header? name)
        (let loop ((hs headers))
          (and (pair? hs) (or (string-ci=? name (caar hs)) (loop (cdr hs))))))
      (string-append
        "silent\nshow-error\ninclude\nno-buffer\nsuppress-connect-headers\ngloboff\nconnect-timeout = 15\n"
        (line "url" url)
        (if (string=? method "HEAD") "head\n" (line "request" method))
        (if timeout (line "max-time" (number->string (inexact timeout))) "")
        (apply string-append
               (map (lambda (h)
                      ; "Name:" would remove the header; "Name;" sends it empty.
                      (line "header" (if (string=? (cdr h) "")
                                         (string-append (car h) ";")
                                         (string-append (car h) ": " (cdr h)))))
                    headers))
        (if body (line "data-raw" body) "")
        ; curl would claim that the body is a form.
        (if (and body (not (has-header? "content-type"))) (line "header" "Content-Type:") "")))

    ; The command line is visible to every user of the machine, so everything goes through stdin.
    (define (start-curl method url headers body timeout binary? on-output on-stderr on-exit)
      (guard (e (#t (error
                      (string-append
                        "https:// requests need the curl program, which could not be started. Install it with "
                        "`brew install curl`, `sudo apt install curl`, or your system's package manager, and check "
                        "that it is in PATH")
                      (if (error-object? e) (error-object-message e) e))))
        (bred/process-start '("curl" "-q" "--config" "-")
          #:stdin (curl-config method url headers body timeout)
          #:binary binary?
          #:on-output on-output
          #:on-stderr on-stderr
          #:on-exit on-exit)))

    (define (start-native method url headers body timeout binary? on-output on-stderr on-exit)
      (bred/http-start method url headers body
                       (if timeout (max 1 (exact (round (* 1000 timeout)))) 0)
                       on-output on-stderr on-exit binary?))

    ; ── Response parsing ──

    (define (join-reversed chunks)
      (let ((out (open-output-string)))
        (for-each (lambda (s) (write-string s out)) (reverse chunks))
        (get-output-string out)))

    (define (last-char text)
      (let ((n (string-length text)))
        (if (= n 0) #f (string-ref text (- n 1)))))

    (define (parse-header line)
      (let ((m (regex-find "^([^:]*):[ \\t]*(.*)$" line)))
        (and m (cons (string-downcase (cadr m)) (list-ref m 2)))))

    ; Returns (status headers . rest-of-text), or #f until the whole head has arrived.
    (define (parse-head text)
      (let* ((in (open-input-string text))
             (first (read-line in))
             (m (and (string? first) (regex-find "^HTTP/[0-9.]+ ([0-9]+)" first))))
        (and m
             (not (eqv? (last-char text) #\return)) ; half of a line break
             (let loop ((line (read-line in)) (headers '()))
               (cond
                 ((eof-object? line) #f)
                 ((string=? line "")
                  (let ((status (string->number (cadr m)))
                        (rest (read-string (+ 1 (string-length text)) in)))
                    (let ((rest (if (eof-object? rest) "" rest)))
                      (if (< status 200)
                          (parse-head rest) ; "100 Continue" comes before the real response
                          (cons status (cons (reverse headers) rest))))))
                 (else
                  (let ((h (parse-header line)))
                    (loop (read-line in) (if h (cons h headers) headers)))))))))

    ; Index just past the blank line that ends a response head, or #f.
    (define (head-end bv start)
      (let ((n (bytevector-length bv)))
        (let loop ((i start))
          (cond
            ((> (+ i 4) n) #f)
            ((and (= (bytevector-u8-ref bv i) 13) (= (bytevector-u8-ref bv (+ i 1)) 10)
                  (= (bytevector-u8-ref bv (+ i 2)) 13) (= (bytevector-u8-ref bv (+ i 3)) 10))
             (+ i 4))
            (else (loop (+ i 1)))))))

    ; The whole output of a binary request as (status headers . body-bytevector), or #f.
    (define (parse-binary bv start)
      (let ((end (head-end bv start)))
        (and end
             (let* ((text (utf8->string bv start end))
                    (parsed (parse-head text)))
               (cond
                 (parsed (cons (car parsed) (cons (cadr parsed) (bytevector-copy bv end))))
                 ((regex-find "^HTTP/[0-9.]+ 1[0-9][0-9]" text) (parse-binary bv end))
                 (else #f))))))

    ; Returns a procedure that takes text in any chunks and calls `emit` with each event.
    ; ponytail: a stream that ends its lines with a lone CR gets each event one chunk late; nobody sends those.
    (define (make-sse-parser emit)
      (define pending "")
      (define first? #t)
      (define data '())
      (define event "")
      (define id "")

      (define (dispatch)
        (let ((lines data) (name event))
          (set! data '())
          (set! event "")
          (if (pair? lines)
              (emit (list (cons 'event (if (string=? name "") "message" name))
                          (cons 'data (join-reversed (cdr lines)))
                          (cons 'id id))))))

      (define (take-line line)
        (if (string=? line "")
            (dispatch)
            (let* ((m (regex-find "^([^:]*):? ?(.*)$" line))
                   (name (cadr m))
                   (value (list-ref m 2)))
              (cond
                ((string=? name "data") (set! data (cons "\n" (cons value data))))
                ((string=? name "event") (set! event value))
                ((string=? name "id") (set! id value))))))

      (lambda (chunk)
        (let* ((text (string-append pending chunk))
               (last (last-char text)))
          (if last
              (let ((in (open-input-string text)))
                (if first?
                    (begin
                      (set! first? #f)
                      (if (char=? (peek-char in) #\xFEFF) (read-char in))))
                (set! pending "")
                (let loop ((line (read-line in)))
                  (if (string? line)
                      (let ((next (read-line in)))
                        (if (or (string? next) (char=? last #\newline))
                            (take-line line)
                            (set! pending
                              (if (char=? last #\return) (string-append line "\r") line)))
                        (loop next)))))))))

    ; ── Requests ──

    (define (start who method url option on-body on-end)
      (check who (matches? token method) "a method such as \"GET\"")
      (check who (matches? "^[Hh][Tt][Tt][Pp][Ss]?://[^\\x00-\\x20\\x7f]+$" url) "an http:// or https:// URL")
      (let* ((handle (make-handle #f #f))
             (head-text "")
             (head #f)
             (problem '())
             (binary? (option #:binary))
             (raw '())
             (body (or (option #:body) (and (member method '("POST" "PUT" "PATCH")) "")))
             (run (if (char=? (string-ref url 4) #\:) start-native start-curl)))

        ; An error in one callback must not lose the events after it.
        (define (call proc . args)
          (if (and proc (not (handle-cancelled? handle)))
              (guard (e (#t (bred/message!
                              (string-append who " callback error: "
                                             (if (error-object? e)
                                                 (error-object-message e)
                                                 (let ((out (open-output-string)))
                                                   (write e out)
                                                   (get-output-string out)))))))
                (apply proc args))))

        (define (fail kind message)
          (call (or (option #:on-error)
                    (lambda (e) (bred/message! (string-append who ": " message))))
                (list (cons 'kind kind) (cons 'message message))))

        (define (on-output text)
          (cond
            ((handle-cancelled? handle) #f)
            (binary? (set! raw (cons text raw)))
            (head (on-body call (car head) text))
            (else
             (set! head-text (string-append head-text text))
             (let ((parsed (parse-head head-text)))
               (if parsed
                   (begin
                     (set! head parsed)
                     (set! head-text "")
                     (on-body call (car head) (cddr head))))))))

        (define (on-exit code)
          (if (and binary? (= code 0) (not (handle-cancelled? handle)))
              (let ((parsed (parse-binary (apply bytevector-append (reverse raw)) 0)))
                (set! raw '())
                (if parsed
                    (begin
                      (set! head parsed)
                      (on-body call (car head) (cddr head))))))
          (cond
            ((= code 28)
             (fail 'timeout "the request timed out"))
            ((not (= code 0))
             (let ((text (join-reversed problem)))
               (fail 'network
                     (if (string=? text "")
                         (string-append "the request failed with code " (number->string code))
                         (read-line (open-input-string text))))))
            ((not head)
             (fail 'network "the server did not send an HTTP response"))
            (else
             (on-end call (lambda (body)
                            (list (cons 'status (car head))
                                  (cons 'headers (cadr head))
                                  (cons 'body body)))))))

        (set-handle-process! handle
          (run method url
               (or (option #:headers) '())
               body
               (option #:timeout)
               binary?
               on-output
               (lambda (text) (set! problem (cons (if (bytevector? text) (utf8->string text) text) problem)))
               on-exit))
        handle))

    (define (http-request method url . opts)
      (let ((option (parse-options "http-request"
                                   (list #:headers #:body #:timeout #:binary #:on-response #:on-error)
                                   (list (cons #:timeout 60))
                                   opts))
            (chunks '()))
        (start "http-request" method url option
               (lambda (call status text) (set! chunks (cons text chunks)))
               (lambda (call response)
                 (call (option #:on-response)
                       (response (if (option #:binary)
                                     (apply bytevector-append (reverse chunks))
                                     (join-reversed chunks))))))))

    (define (http-stream method url . opts)
      (let* ((option (parse-options "http-stream"
                                    (list #:headers #:body #:timeout #:on-event #:on-done #:on-error)
                                    '()
                                    opts))
             (refusal '())
             (call-user #f)
             (feed (make-sse-parser (lambda (event) (call-user (option #:on-event) event)))))
        (start "http-stream" method url option
               (lambda (call status text)
                 (set! call-user call)
                 (if (<= 200 status 299)
                     (feed text)
                     (set! refusal (cons text refusal))))
               (lambda (call response) (call (option #:on-done) (response (join-reversed refusal)))))))

    (define (http-cancel! handle)
      (check "http-cancel!" (http-handle? handle) "a handle from http-request or http-stream")
      (set-handle-cancelled! handle #t)
      (bred/process-kill! (handle-process handle)))))
