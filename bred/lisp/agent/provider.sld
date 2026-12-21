; AI providers for M-x agent: a registry, where keys come from, and the two wire styles (the Anthropic Messages API and
; OpenAI-compatible chat completions, which local servers such as Ollama also speak).
;
; A key lives only in this library. It goes to curl through stdin (see (bred http)), and nothing here writes it to a
; buffer, a message, or a file.
(define-library (agent provider)
  (export agent-register-provider!
          agent-providers
          agent-provider
          agent-select-provider!
          agent-set-model!
          agent-provider-name
          agent-provider-style
          agent-provider-endpoint
          agent-provider-model
          agent-provider-models
          agent-config-file
          agent-load-config!
          agent-save-provider!
          agent-default-endpoint
          agent-start-request
          agent-parse-event
          agent-error-message)
  (import (scheme base)
          (scheme char)
          (scheme file)
          (scheme read)
          (scheme write)
          (scheme process-context)
          (summa json)
          (bred core))
  (begin
    (define-record-type <provider>
      (make-provider name style endpoint model models key-env)
      provider?
      (name agent-provider-name)
      (style agent-provider-style)
      (endpoint agent-provider-endpoint)
      (model agent-provider-model set-provider-model!)
      (models agent-provider-models)
      (key-env provider-key-env))

    (define providers '())       ; newest first
    (define current #f)          ; a provider name
    (define file-keys '())       ; (name . key) from agent.scm

    (define (->name x) (if (symbol? x) (symbol->string x) x))

    (define (agent-default-endpoint style)
      (if (eq? style 'anthropic)
          "https://api.anthropic.com/v1/messages"
          "https://api.openai.com/v1/chat/completions"))

    ; (agent-register-provider! name #:style 'anthropic|'openai #:endpoint url #:model id
    ;                           [#:api-key-env "VAR"] [#:models (id ...)])
    ; Registering a name again replaces it. The first provider registered is the selected one.
    (define (agent-register-provider! name . opts)
      (define (opt key default)
        (let loop ((rest opts))
          (cond ((null? rest) default)
                ((null? (cdr rest)) (error "agent-register-provider!: no value after" (car rest)))
                ((eq? (car rest) key) (cadr rest))
                (else (loop (cddr rest))))))
      (let loop ((rest opts))
        (when (pair? rest)
          (if (not (memq (car rest) (list #:style #:endpoint #:model #:models #:api-key-env #:api-key)))
              (error "agent-register-provider!: unknown option" (car rest)))
          (loop (if (pair? (cdr rest)) (cddr rest) '()))))
      (let* ((name (->name name))
             (style (opt #:style 'openai))
             (model (opt #:model #f))
             (key-env (opt #:api-key-env #f)))
        (unless (and (string? name) (> (string-length name) 0))
          (error "agent-register-provider!: the name must be a non-empty string"))
        (unless (memq style '(anthropic openai))
          (error "agent-register-provider!: #:style must be 'anthropic or 'openai"))
        (unless (and (string? model) (> (string-length model) 0))
          (error "agent-register-provider!: #:model needs a model id such as \"claude-sonnet-5-5\""))
        (let ((key (opt #:api-key #f)))
          (when (string? key)
            (set! file-keys (cons (cons name key) file-keys))))
        (set! providers
          (cons (make-provider name style
                               (opt #:endpoint (agent-default-endpoint style))
                               model
                               (opt #:models (list model))
                               (and (string? key-env) (> (string-length key-env) 0) key-env))
                (remove-named name)))
        (if (not (agent-provider current)) (set! current name))
        name))

    (define (remove-named name)
      (let loop ((ps providers) (kept '()))
        (cond ((null? ps) (reverse kept))
              ((string=? name (agent-provider-name (car ps))) (loop (cdr ps) kept))
              (else (loop (cdr ps) (cons (car ps) kept))))))

    (define (agent-providers)
      (reverse (map agent-provider-name providers)))

    ; The named provider, or the selected one without a name. #f when there is none.
    (define (agent-provider . name)
      (let ((name (if (pair? name) (->name (car name)) current)))
        (let loop ((ps providers))
          (cond ((or (not name) (null? ps)) #f)
                ((string=? name (agent-provider-name (car ps))) (car ps))
                (else (loop (cdr ps)))))))

    (define (agent-select-provider! name)
      (if (agent-provider name)
          (begin (set! current (->name name)) #t)
          (error (string-append "No provider is named " (->name name) "; M-x agent-register-provider adds one"))))

    (define (agent-set-model! model)
      (let ((p (agent-provider)))
        (if p (set-provider-model! p model))
        (and p #t)))

    ; ── Keys ──

    (define (agent-config-file)
      (string-append (or (get-environment-variable "HOME") ".") "/.config/bred/agent.scm"))

    ; Returns the key, #f for a provider that needs none, or raises an error that says how to set it.
    (define (provider-key p)
      (let* ((name (agent-provider-name p))
             (var (provider-key-env p))
             (env (and var (get-environment-variable var)))
             (filed (assoc name file-keys)))
        (cond ((and env (> (string-length env) 0)) env)
              (filed (cdr filed))
              (var (error (string-append
                            "No API key for " name ": the environment variable " var " is not set. Export it "
                            "before starting bred, or add #:api-key \"...\" to the " name " entry in "
                            (agent-config-file))))
              (else #f))))

    ; agent.scm holds forms like (agent-register-provider! "name" #:style 'openai ... #:api-key "...").
    ; They are read as data, not evaluated, so the file can hold nothing but registrations.
    (define (unquote-arg x)
      (if (and (pair? x) (eq? (car x) 'quote) (pair? (cdr x))) (cadr x) x))

    (define (agent-load-config!)
      (let ((path (agent-config-file)))
        (when (file-exists? path)
          (guard (e (#t (bred/message! (string-append path ": "
                                                      (if (error-object? e) (error-object-message e) "unreadable")))))
            (call-with-input-file path
              (lambda (in)
                (let loop ((form (read in)))
                  (unless (eof-object? form)
                    (if (and (pair? form) (eq? (car form) 'agent-register-provider!) (list? form))
                        (apply agent-register-provider! (map unquote-arg (cdr form)))
                        (bred/message! (string-append path ": skipped a form that is not agent-register-provider!")))
                    (loop (read in))))))))))

    (define (written x)
      (let ((out (open-output-string))) (write x out) (get-output-string out)))

    ; Adds a provider, without a key, to agent.scm. The file is created readable by its owner only.
    (define (agent-save-provider! p)
      (let* ((path (agent-config-file))
             (old (if (file-exists? path)
                      (call-with-input-file path (lambda (in) (let ((s (read-string 1000000 in)))
                                                                 (if (eof-object? s) "" s))))
                      ";; M-x agent providers. Read as data, never evaluated. Add #:api-key \"...\" to an entry to\n;; keep its key here instead of in an environment variable.\n"))
             (result (bred/process-run
                       (list "sh" "-c" "mkdir -p \"$(dirname \"$1\")\" && umask 077 && touch \"$1\" && chmod 600 \"$1\""
                             "sh" path))))
        (unless (= 0 (cdr (assq 'exit result)))
          (error (string-append "Could not create " path ": " (cdr (assq 'stderr result)))))
        (call-with-output-file path
          (lambda (out)
            (write-string old out)
            (write-string
              (string-append "(agent-register-provider! " (written (agent-provider-name p))
                             " #:style '" (symbol->string (agent-provider-style p))
                             " #:endpoint " (written (agent-provider-endpoint p))
                             " #:model " (written (agent-provider-model p))
                             (if (provider-key-env p) (string-append " #:api-key-env " (written (provider-key-env p))) "")
                             ")\n")
              out)))))

    ; ── Wire styles ──

    ; Starts a streaming request with `start`, which is (bred http)'s http-stream, for messages, a list of
    ; (role . text). Raises for a missing key before anything is sent.
    (define (agent-start-request start p messages . callbacks)
      (let* ((key (provider-key p))
             (anthropic? (eq? (agent-provider-style p) 'anthropic))
             (headers (append
                        '(("Content-Type" . "application/json") ("Accept" . "text/event-stream"))
                        (cond ((not key) '())
                              (anthropic? (list (cons "x-api-key" key) '("anthropic-version" . "2023-06-01")))
                              (else (list (cons "Authorization" (string-append "Bearer " key)))))))
             (body (json->string
                     (append (list (cons "model" (agent-provider-model p)))
                             (if anthropic? '(("max_tokens" . 8192)) '())
                             (list (cons "stream" #t)
                                   (cons "messages"
                                         (list->vector
                                           (map (lambda (m) (list (cons "role" (car m)) (cons "content" (cdr m))))
                                                messages))))))))
        (apply start "POST" (agent-provider-endpoint p) #:headers headers #:body body callbacks)))

    (define (field json . path)
      (let loop ((v json) (path path))
        (cond ((null? path) v)
              ((and (integer? (car path)) (list? v) (< (car path) (length v))) (loop (list-ref v (car path)) (cdr path)))
              ((and (string? (car path)) (list? v) (assoc (car path) v))
               => (lambda (cell) (loop (cdr cell) (cdr path))))
              (else #f))))

    (define (parse-json text)
      (guard (e (#t #f)) (string->json text)))

    ; An SSE event from (bred http) becomes (text . string), (done), (error . message), or #f to ignore.
    (define (agent-parse-event style event)
      (let* ((data (cdr (assq 'data event)))
             (name (cdr (assq 'event event))))
        (if (and (eq? style 'openai) (string=? data "[DONE]"))
            '(done)
            (let* ((json (parse-json data))
                   (problem (or (field json "error" "message") (and (string=? name "error") "the provider sent an error"))))
              (cond
                ((string? problem) (cons 'error problem))
                ((eq? style 'anthropic)
                 (cond ((string=? name "message_stop") '(done))
                       ((string? (field json "delta" "text")) (cons 'text (field json "delta" "text")))
                       (else #f)))
                ((string? (field json "choices" 0 "delta" "content"))
                 (cons 'text (field json "choices" 0 "delta" "content")))
                (else #f))))))

    ; What the server said in an error response body, when it said anything readable.
    (define (agent-error-message body)
      (let ((json (parse-json body)))
        (cond ((string? (field json "error" "message")) (field json "error" "message"))
              ((string? (field json "error")) (field json "error"))
              ((string? (field json "message")) (field json "message"))
              ((> (string-length body) 200) (substring body 0 200))
              (else body))))))
