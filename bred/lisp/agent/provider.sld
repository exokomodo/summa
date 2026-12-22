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
          agent-error-message
          agent-provider-cli?
          agent-claude-cli-argv
          agent-claude-cli-prompt
          agent-start-cli-request
          agent-cancel-cli!)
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
      (cond ((eq? style 'anthropic) "https://api.anthropic.com/v1/messages")
            ((eq? style 'claude-cli) "claude")
            (else "https://api.openai.com/v1/chat/completions")))

    (define (agent-provider-cli? p)
      (eq? (agent-provider-style p) 'claude-cli))

    (define default-claude-cli-models '("default" "sonnet" "opus" "haiku"))

    ; (agent-register-provider! name #:style 'anthropic|'openai|'claude-cli #:endpoint url #:model id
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
             (cli? (eq? style 'claude-cli))
             (raw-model (opt #:model #f))
             (model (if (and cli? (or (not raw-model) (equal? raw-model "")))
                        "default"
                        raw-model))
             (models (opt #:models
                          (if cli?
                              (if (member model default-claude-cli-models)
                                  default-claude-cli-models
                                  (cons model default-claude-cli-models))
                              (list model))))
             (key-env (opt #:api-key-env #f)))
        (unless (and (string? name) (> (string-length name) 0))
          (error "agent-register-provider!: the name must be a non-empty string"))
        (unless (memq style '(anthropic openai claude-cli))
          (error "agent-register-provider!: #:style must be 'anthropic, 'openai, or 'claude-cli"))
        (unless (and (string? model) (> (string-length model) 0))
          (error "agent-register-provider!: #:model needs a model id such as \"claude-sonnet-5-5\""))
        (let ((key (opt #:api-key #f)))
          (when (string? key)
            (set! file-keys (cons (cons name key) file-keys))))
        (set! providers
          (cons (make-provider name style
                               (opt #:endpoint (agent-default-endpoint style))
                               model
                               models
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
             (body (encode-json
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
        (apply start "POST" (agent-provider-endpoint p) #:headers headers #:body body callbacks)))

    ; json->string writes '() as [], and an Anthropic tool_use or MCP object needs {}, so this string stands in for {}.
    ; ponytail: a marker swapped after encoding; give (summa json) an empty-object value if more places need one.
    (define empty-object "@@bred-empty-object@@")

    (define (encode-json v)
      (string-replace (json->string v) (json->string empty-object) "{}"))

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
              (else body))))

    ; ── Claude CLI (non-API-key terminal login) ──

    (define-record-type <cli-handle>
      (make-cli-handle process cancelled? queue in-flight?)
      cli-handle?
      (process cli-handle-process)
      (cancelled? cli-handle-cancelled? set-cli-handle-cancelled!)
      (queue cli-handle-queue set-cli-handle-queue!)
      (in-flight? cli-handle-in-flight? set-cli-handle-in-flight!))

    (define (starts-with? text prefix)
      (let ((n (string-length prefix)))
        (and (<= n (string-length text))
             (string=? prefix (substring text 0 n)))))

    (define (contains-ci? text needle)
      (let* ((hay (string-downcase text))
             (sub (string-downcase needle))
             (n (string-length sub))
             (m (string-length hay)))
        (let loop ((i 0))
          (cond ((> (+ i n) m) #f)
                ((string=? sub (substring hay i (+ i n))) #t)
                (else (loop (+ i 1)))))))

    (define (trim-text text)
      (let loop ((start 0) (end (string-length text)))
        (cond ((and (< start end) (char-whitespace? (string-ref text start))) (loop (+ start 1) end))
              ((and (< start end) (char-whitespace? (string-ref text (- end 1)))) (loop start (- end 1)))
              (else (substring text start end)))))

    (define (strip-cr line)
      (let ((n (string-length line)))
        (if (and (> n 0) (char=? #\return (string-ref line (- n 1))))
            (substring line 0 (- n 1))
            line)))

    (define (join-chunks chunks)
      (apply string-append (reverse chunks)))

    (define (error-text e)
      (if (error-object? e)
          (error-object-message e)
          (written e)))

    (define (login-hint msg)
      (if (or (contains-ci? msg "login")
              (contains-ci? msg "logged in")
              (contains-ci? msg "auth")
              (contains-ci? msg "api key"))
          " Run `claude auth login` in your terminal, then press RET."
          " Press RET to send again."))

    (define mcp-tool-prefix "mcp__bred__")

    (define (agent-claude-cli-argv p system)
      (let ((model (agent-provider-model p)))
        (append
          (list (agent-provider-endpoint p)
                "-p"
                "--input-format" "stream-json"
                "--output-format" "stream-json"
                "--verbose"
                "--include-partial-messages"
                "--no-session-persistence"
                "--tools" ""
                "--strict-mcp-config"
                "--mcp-config" "{\"mcpServers\":{\"bred\":{\"type\":\"sdk\",\"name\":\"bred\"}}}"
                "--allowedTools" "mcp__bred__*"
                "--permission-mode" "dontAsk")
          (if (and (string? model) (> (string-length model) 0) (not (string=? model "default")))
              (list "--model" model)
              '())
          (if (and (string? system) (> (string-length system) 0))
              (list "--system-prompt" system)
              '()))))

    (define (agent-claude-cli-prompt messages)
      (let ((chat (let loop ((ms messages) (acc '()))
                    (if (null? ms)
                        (reverse acc)
                        (let ((m (car ms)))
                          (if (and (pair? m) (string? (car m)) (string? (cdr m)))
                              (loop (cdr ms) (cons m acc))
                              (loop (cdr ms) acc)))))))
        (cond ((null? chat) "")
              ((null? (cdr chat)) (cdar chat))
              (else
               (let* ((rev (reverse chat))
                      (latest (cdar rev))
                      (history (reverse (cdr rev)))
                      (formatted (map (lambda (m)
                                        (string-append (if (string=? (car m) "user") "User:\n" "Assistant:\n")
                                                       (cdr m)))
                                      history)))
                 (apply string-append
                        "Previous conversation:\n\n"
                        (append (let sep ((fs formatted) (acc '()))
                                  (cond ((null? fs) (reverse acc))
                                        ((null? (cdr fs)) (reverse (cons (car fs) acc)))
                                        (else (sep (cdr fs) (cons "\n\n" (cons (car fs) acc))))))
                                (list "\n\nCurrent user message:\n" latest))))))))

    ; Runs Claude Code CLI in bidirectional stream-json mode using the user's normal terminal login (no --bare,
    ; no API key required) and serves Bred's editor tools over the in-process SDK MCP control channel.
    (define (agent-start-cli-request p system tools messages . opts)
      (define (opt key)
        (let loop ((rest opts))
          (cond ((null? rest) #f)
                ((null? (cdr rest)) (error "agent-start-cli-request: no value after" (car rest)))
                ((eq? (car rest) key) (cadr rest))
                (else (loop (cddr rest))))))
      (let* ((on-text (opt #:on-text))
             (on-tool-call (opt #:on-tool-call))
             (on-round (opt #:on-round))
             (on-done (opt #:on-done))
             (on-error (opt #:on-error))
             (prompt (agent-claude-cli-prompt messages))
             (argv (agent-claude-cli-argv p system))
             (handle #f)
             (pending-chunks '())
             (stderr-chunks '())
             (sent-user? #f)
             (saw-delta? #f)
             (got-result? #f)
             (cli-error #f)
             (assistant-error #f))

        (define (send-json! obj)
          (when (and handle (not (cli-handle-cancelled? handle)))
            (bred/process-send! (cli-handle-process handle)
                                (string-append (encode-json obj) "\n"))))

        (define (send-control-success! req-id payload)
          (send-json!
            (list (cons "type" "control_response")
                  (cons "response"
                        (list (cons "subtype" "success")
                              (cons "request_id" req-id)
                              (cons "response" payload))))))

        (define (send-control-error! req-id msg)
          (send-json!
            (list (cons "type" "control_response")
                  (cons "response"
                        (list (cons "subtype" "error")
                              (cons "request_id" req-id)
                              (cons "error" msg))))))

        (define (send-mcp-response! req-id mcp-payload)
          (send-control-success! req-id (list (cons "mcp_response" mcp-payload))))

        (define (mcp-rpc-payload rpc-id result)
          (append '(("jsonrpc" . "2.0"))
                  (if (eq? rpc-id #f) '() (list (cons "id" rpc-id)))
                  (list (cons "result" result))))

        (define (pump-tools!)
          (when (and handle
                     (not (cli-handle-cancelled? handle))
                     (not (cli-handle-in-flight? handle))
                     (pair? (cli-handle-queue handle)))
            (let* ((q (cli-handle-queue handle))
                   (item (car q))
                   (req-id (list-ref item 0))
                   (rpc-id (list-ref item 1))
                   (tool-name (list-ref item 2))
                   (args (list-ref item 3)))
              (set-cli-handle-queue! handle (cdr q))
              (set-cli-handle-in-flight! handle #t)
              (let ((reply! (lambda (ok? text)
                              (when (and handle (not (cli-handle-cancelled? handle)))
                                (send-mcp-response!
                                  req-id
                                  (mcp-rpc-payload
                                    rpc-id
                                    (list (cons "content"
                                                (vector (list (cons "type" "text") (cons "text" text))))
                                          (cons "isError" (not ok?)))))
                                (set-cli-handle-in-flight! handle #f)
                                (pump-tools!)))))
                (if on-tool-call
                    (on-tool-call tool-name args reply!)
                    (reply! #f "Tool calls are not enabled"))))))

        (define (handle-mcp-message req-id msg)
          (let* ((method (field msg "method"))
                 (rpc-id (field msg "id")))
            (cond
              ((equal? method "initialize")
               (let ((ver (or (field msg "params" "protocolVersion") "2025-03-26")))
                 (send-mcp-response!
                   req-id
                   (mcp-rpc-payload
                     rpc-id
                     (list (cons "protocolVersion" ver)
                           (cons "capabilities" (list (cons "tools" empty-object)))
                           (cons "serverInfo" '(("name" . "bred") ("version" . "1.0"))))))))
              ((equal? method "notifications/initialized")
               (send-mcp-response! req-id (mcp-rpc-payload rpc-id empty-object)))
              ((equal? method "tools/list")
               (let ((specs (list->vector
                              (map (lambda (t)
                                     (list (cons "name" (car t))
                                           (cons "description" (cadr t))
                                           (cons "inputSchema" (caddr t))))
                                   (or tools '())))))
                 (send-mcp-response! req-id (mcp-rpc-payload rpc-id (list (cons "tools" specs))))))
              ((equal? method "tools/call")
               (let* ((raw-name (field msg "params" "name"))
                      (tool-name (if (and (string? raw-name) (starts-with? raw-name mcp-tool-prefix))
                                     (substring raw-name (string-length mcp-tool-prefix) (string-length raw-name))
                                     (if (string? raw-name) raw-name "")))
                      (raw-args (field msg "params" "arguments"))
                      (args (if (list? raw-args) raw-args '())))
                 (set-cli-handle-queue!
                   handle
                   (append (cli-handle-queue handle) (list (list req-id rpc-id tool-name args))))
                 (pump-tools!)))
              (else
               (send-mcp-response! req-id (mcp-rpc-payload rpc-id empty-object))))))

        (define (handle-control-request json)
          (let ((req-id (field json "request_id"))
                (sub (field json "request" "subtype")))
            (cond
              ((equal? sub "mcp_message")
               (handle-mcp-message req-id (field json "request" "message")))
              ((equal? sub "can_use_tool")
               (let ((tool-name (field json "request" "tool_name"))
                     (input (field json "request" "input")))
                 (if (and (string? tool-name) (starts-with? tool-name mcp-tool-prefix))
                     (send-control-success!
                       req-id
                       (list (cons "behavior" "allow")
                             (cons "updatedInput" (if (and (list? input) (pair? input)) input empty-object))))
                     (send-control-success!
                       req-id
                       '(("behavior" . "deny")
                         ("message" . "Only Bred editor tools are enabled in M-x agent."))))))
              (else
               (send-control-error! req-id "unsupported control request")))))

        (define (handle-line raw-line)
          (let ((line (strip-cr raw-line)))
            (when (and handle (not (cli-handle-cancelled? handle)) (> (string-length (trim-text line)) 0))
              (let ((json (parse-json line)))
                (when (list? json)
                  (let ((type (field json "type")))
                    (cond
                      ((equal? type "control_request")
                       (handle-control-request json))
                      ((equal? type "control_response")
                       (when (and (equal? (field json "response" "request_id") "bred_init")
                                  (not sent-user?))
                         (set! sent-user? #t)
                         (if (equal? (field json "response" "subtype") "error")
                             (let ((err (field json "response" "error")))
                               (set! cli-error (if (string? err) err "claude failed to initialize"))
                               (bred/process-close-stdin! (cli-handle-process handle)))
                             (send-json!
                               (list (cons "type" "user")
                                     (cons "message" (list (cons "role" "user") (cons "content" prompt))))))))
                      ((equal? type "stream_event")
                       (let ((ev (field json "event")))
                         (cond
                           ((and (equal? (field ev "type") "message_start") on-round)
                            (on-round))
                           ((and (equal? (field ev "type") "content_block_delta")
                                 (equal? (field ev "delta" "type") "text_delta")
                                 (string? (field ev "delta" "text")))
                            (set! saw-delta? #t)
                            (when on-text (on-text (field ev "delta" "text")))))))
                      ((equal? type "assistant")
                       (let ((err (field json "error")))
                         (when (string? err) (set! assistant-error err))))
                      ((equal? type "result")
                       (set! got-result? #t)
                       (if (eq? #t (field json "is_error"))
                           (let ((r (field json "result"))
                                 (e0 (field json "errors" 0)))
                             (set! cli-error (cond ((and (string? r) (> (string-length r) 0)) r)
                                                   ((and (string? e0) (> (string-length e0) 0)) e0)
                                                   (assistant-error assistant-error)
                                                   (else "claude reported an error"))))
                           (let ((r (field json "result")))
                             (when (and (not saw-delta?)
                                        (string? r)
                                        (> (string-length r) 0)
                                        on-text)
                               (on-text r))))
                       (bred/process-close-stdin! (cli-handle-process handle))))))))))

        (define (on-output chunk)
          (when (and handle (not (cli-handle-cancelled? handle)))
            (let ((n (string-length chunk)))
              (let loop ((start 0) (i 0))
                (cond
                  ((>= i n)
                   (when (< start n)
                     (set! pending-chunks (cons (substring chunk start n) pending-chunks))))
                  ((char=? #\newline (string-ref chunk i))
                   (let ((line (join-chunks (cons (substring chunk start i) pending-chunks))))
                     (set! pending-chunks '())
                     (handle-line line)
                     (loop (+ i 1) (+ i 1))))
                  (else (loop start (+ i 1))))))))

        (define (on-stderr chunk)
          (set! stderr-chunks (cons chunk stderr-chunks)))

        (define (on-exit code)
          (when (and handle (not (cli-handle-cancelled? handle)))
            (when (pair? pending-chunks)
              (let ((line (join-chunks pending-chunks)))
                (set! pending-chunks '())
                (handle-line line)))
            (cond
              (cli-error
               (when on-error (on-error (string-append cli-error "." (login-hint cli-error)))))
              ((and got-result? (= code 0))
               (when on-done (on-done)))
              (else
               (let* ((err-raw (trim-text (join-chunks stderr-chunks)))
                      (err-short (if (> (string-length err-raw) 200) (substring err-raw 0 200) err-raw))
                      (msg (cond ((> (string-length err-short) 0) err-short)
                                 (assistant-error assistant-error)
                                 (else (string-append (agent-provider-endpoint p)
                                                      " exited with code "
                                                      (number->string code))))))
                 (when on-error (on-error (string-append msg "." (login-hint msg)))))))))

        (let ((proc (guard (e (#t (error
                                   (string-append
                                     "Could not start \"" (agent-provider-endpoint p) "\": "
                                     (error-text e)
                                     ". Install Claude Code CLI and sign in with `claude auth login`, "
                                     "or check the command in " (agent-config-file)))))
                      (bred/process-start argv
                        #:on-output on-output
                        #:on-stderr on-stderr
                        #:on-exit on-exit))))
          (set! handle (make-cli-handle proc #f '() #f))
          (send-json! '(("type" . "control_request")
                        ("request_id" . "bred_init")
                        ("request" ("subtype" . "initialize"))))
          handle)))

    (define (agent-cancel-cli! handle)
      (when (cli-handle? handle)
        (set-cli-handle-cancelled! handle #t)
        (set-cli-handle-queue! handle '())
        (set-cli-handle-in-flight! handle #f)
        (bred/process-kill! (cli-handle-process handle))))))
