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
          (scheme cxr)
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

    ; Starts a streaming request with `start`, which is (bred http)'s http-stream. `system` is the system prompt and
    ; `tools` a list of (name description json-schema), either of which may be #f. `messages`, oldest first, holds
    ; (role . text), (tool-calls text ((id name arguments-json) ...)) for a reply that called tools, and
    ; (tool-results ((id ok? text) ...)) for what they returned. Raises for a missing key before anything is sent.
    (define (agent-start-request start p system tools messages . callbacks)
      (let* ((key (provider-key p))
             (anthropic? (eq? (agent-provider-style p) 'anthropic))
             (headers (append
                        '(("Content-Type" . "application/json") ("Accept" . "text/event-stream"))
                        (cond ((not key) '())
                              (anthropic? (list (cons "x-api-key" key) '("anthropic-version" . "2023-06-01")))
                              (else (list (cons "Authorization" (string-append "Bearer " key)))))))
             (wire (apply append (map (lambda (m) (if anthropic? (anthropic-message m) (openai-messages m))) messages)))
             (body (json->string
                     (append (list (cons "model" (agent-provider-model p)))
                             (if anthropic? '(("max_tokens" . 8192)) '())
                             (if (and system anthropic?) (list (cons "system" system)) '())
                             (if (and tools (pair? tools))
                                 (list (cons "tools" (map (lambda (t) (if anthropic? (anthropic-tool t) (openai-tool t)))
                                                          tools)))
                                 '())
                             (list (cons "stream" #t)
                                   (cons "messages"
                                         (list->vector
                                           (if (and system (not anthropic?))
                                               (cons (list (cons "role" "system") (cons "content" system)) wire)
                                               wire))))))))
        (apply start "POST" (agent-provider-endpoint p) #:headers headers
               #:body (string-replace body (json->string empty-object) "{}") callbacks)))

    ; json->string writes '() as [], and an Anthropic tool_use needs an object, so this string stands in for {}.
    ; ponytail: a marker swapped after encoding; give (summa json) an empty-object value if more places need one.
    (define empty-object "@@bred-empty-object@@")

    (define (string-replace text from to)
      (let ((n (string-length from)))
        (let loop ((i 0) (start 0) (acc '()))
          (cond ((> (+ i n) (string-length text))
                 (apply string-append (reverse (cons (substring text start (string-length text)) acc))))
                ((string=? from (substring text i (+ i n))) (loop (+ i n) (+ i n) (cons to (cons (substring text start i) acc))))
                (else (loop (+ i 1) start acc))))))

    (define (parse-arguments json)
      (let ((v (parse-json json)))
        (if (and (pair? v) (list? v)) v empty-object)))

    (define (anthropic-tool t)
      (list (cons "name" (car t)) (cons "description" (cadr t)) (cons "input_schema" (caddr t))))

    (define (openai-tool t)
      (list (cons "type" "function")
            (cons "function" (list (cons "name" (car t)) (cons "description" (cadr t)) (cons "parameters" (caddr t))))))

    (define (anthropic-message m)
      (cond
        ((eq? (car m) 'tool-calls)
         (list (list (cons "role" "assistant")
                     (cons "content"
                           (append (if (string=? (cadr m) "") '() (list (list (cons "type" "text") (cons "text" (cadr m)))))
                                   (map (lambda (c) (list (cons "type" "tool_use") (cons "id" (car c)) (cons "name" (cadr c))
                                                          (cons "input" (parse-arguments (caddr c)))))
                                        (caddr m)))))))
        ((eq? (car m) 'tool-results)
         (list (list (cons "role" "user")
                     (cons "content"
                           (map (lambda (r) (list (cons "type" "tool_result") (cons "tool_use_id" (car r))
                                                  (cons "content" (caddr r)) (cons "is_error" (not (cadr r)))))
                                (cadr m))))))
        (else (list (list (cons "role" (car m)) (cons "content" (cdr m)))))))

    (define (openai-messages m)
      (cond
        ((eq? (car m) 'tool-calls)
         (list (list (cons "role" "assistant")
                     (cons "content" (if (string=? (cadr m) "") 'null (cadr m)))
                     (cons "tool_calls"
                           (map (lambda (c) (list (cons "id" (car c)) (cons "type" "function")
                                                  (cons "function" (list (cons "name" (cadr c)) (cons "arguments" (caddr c))))))
                                (caddr m))))))
        ((eq? (car m) 'tool-results)
         (map (lambda (r) (list (cons "role" "tool") (cons "tool_call_id" (car r)) (cons "content" (caddr r))))
              (cadr m)))
        (else (list (list (cons "role" (car m)) (cons "content" (cdr m)))))))

    (define (field json . path)
      (let loop ((v json) (path path))
        (cond ((null? path) v)
              ((and (integer? (car path)) (list? v) (< (car path) (length v))) (loop (list-ref v (car path)) (cdr path)))
              ((and (string? (car path)) (list? v) (assoc (car path) v))
               => (lambda (cell) (loop (cdr cell) (cdr path))))
              (else #f))))

    (define (parse-json text)
      (guard (e (#t #f)) (string->json text)))

    ; An SSE event from (bred http) becomes (text . string), (tool index id name arguments), (done), (error . message),
    ; or #f to ignore. A tool call streams in pieces: the first names it, and later ones with the same index carry
    ; more of its JSON arguments, with id and name #f.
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
                       ((equal? "tool_use" (field json "content_block" "type"))
                        (list 'tool (field json "index") (field json "content_block" "id")
                              (field json "content_block" "name") ""))
                       ((string? (field json "delta" "partial_json"))
                        (list 'tool (field json "index") #f #f (field json "delta" "partial_json")))
                       (else #f)))
                ((field json "choices" 0 "delta" "tool_calls" 0)
                 => (lambda (call)
                      (let ((args (field call "function" "arguments")))
                        (list 'tool (or (field call "index") 0) (field call "id") (field call "function" "name")
                              (if (string? args) args "")))))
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
