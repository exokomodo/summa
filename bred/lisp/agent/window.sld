; M-x agent: a chat with an AI model in the *agent* side window. The transcript is read-only text above a separator
; line, and what is typed below it is the next message. Replies stream in as they arrive.
(define-library (agent window)
  (export agent-install!
          agent-open!
          agent-send!
          agent-cancel!
          agent-busy?
          agent-text
          agent-input
          agent-messages
          agent-conversations
          agent-goto-code-block!)
  (import (scheme base)
          (scheme char)
          (scheme cxr)
          (scheme eval)
          (scheme file)
          (scheme read)
          (scheme repl)
          (scheme write)
          (bred core)
          (bred http)
          (agent provider))
  (begin
    (define buffer "*agent*")
    (define separator "──── RET or C-c C-c send · C-c C-k cancel · C-c C-a apply code ────")

    (define-record-type <conversation>
      (make-conversation name messages)
      conversation?
      (name conversation-name)
      (messages conversation-messages set-conversation-messages!)) ; list of (role . text), oldest first

    (define conversations (list (make-conversation "chat 1" '())))
    (define conversation (car conversations))

    ; The request in flight, and what it has produced so far.
    (define handle #f)
    (define reply '())    ; chunks, newest first
    (define pending "")   ; the message being answered
    (define reply-line 1) ; where the reply starts

    ; Where the transcript ends: the separator line comes right after it, then the input.
    (define tail-line 1)
    (define tail-col 0)

    ; ── Strings ──

    (define (string-find text needle)
      (let ((n (string-length needle)) (m (string-length text)))
        (let loop ((i 0))
          (cond ((> (+ i n) m) #f)
                ((string=? needle (substring text i (+ i n))) i)
                (else (loop (+ i 1)))))))

    (define (trim text)
      (let loop ((start 0) (end (string-length text)))
        (cond ((and (< start end) (char-whitespace? (string-ref text start))) (loop (+ start 1) end))
              ((and (< start end) (char-whitespace? (string-ref text (- end 1)))) (loop start (- end 1)))
              (else (substring text start end)))))

    (define (join chunks)
      (apply string-append (reverse chunks)))

    (define (lines text)
      (let ((in (open-input-string text)))
        (let loop ((acc '()))
          (let ((line (read-line in)))
            (if (eof-object? line) (reverse acc) (loop (cons line acc)))))))

    (define (fence? line)
      (and (>= (string-length line) 3) (string=? "```" (substring line 0 3))))

    (define (error-text e)
      (if (error-object? e)
          (let ((out (open-output-string)))
            (write-string (error-object-message e) out)
            (for-each (lambda (x) (write-string " " out) (display x out)) (error-object-irritants e))
            (get-output-string out))
          (let ((out (open-output-string))) (write e out) (get-output-string out))))

    ; ── The window ──

    (define (agent-window)
      (let loop ((ws (bred/window-list)))
        (cond ((null? ws)
               (if (not (member buffer (bred/buffer-list))) (bred/create-buffer! buffer))
               (bred/display-buffer buffer #:side 'right #:size 72))
              ((equal? buffer (bred/window-buffer (car ws))) (car ws))
              (else (loop (cdr ws))))))

    ; Runs thunk with *agent* as the active buffer, showing it first if needed, then gives the focus back.
    (define (in-agent thunk)
      (let* ((fresh? (not (member buffer (bred/buffer-list))))
             (from (bred/selected-window))
             (win (agent-window)))
        (dynamic-wind
          (lambda () (bred/select-window! win))
          (lambda ()
            (when fresh?
              (bred/set-buffer-mode! "Agent")
              (render!))
            (thunk))
          (lambda () (if (memv from (bred/window-list)) (bred/select-window! from))))))

    (define (intro)
      (if (null? (agent-providers))
          (string-append
            "No provider is registered, so there is nobody to talk to yet.\n\n"
            "Run M-x agent-register-provider, or put lines like these in ~/.config/bred/init.scm:\n\n"
            "  (agent-register-provider! \"claude\" #:style 'anthropic #:model \"claude-sonnet-5-5\"\n"
            "                            #:api-key-env \"ANTHROPIC_API_KEY\")\n"
            "  (agent-register-provider! \"ollama\" #:style 'openai #:model \"llama3.2\"\n"
            "                            #:endpoint \"http://localhost:11434/v1/chat/completions\")\n\n"
            "A key comes from the environment variable named by #:api-key-env, or from #:api-key in\n"
            (agent-config-file) ", which only you can read.")
          "Type below the line. Click a ``` line, or put point in a code block and press C-c C-a, to apply it."))

    (define (header!)
      (let ((p (agent-provider)))
        (bred/set-header-line!
          (string-append "Agent · " (conversation-name conversation) " · "
                         (if p
                             (string-append (agent-provider-name p) " / " (agent-provider-model p))
                             "no provider")))))

    (define (set-tail!)
      (set! tail-line (bred/point-line))
      (set! tail-col (bred/point-col)))

    (define (protect!)
      (bred/put-text-property! 1 0 (+ tail-line 2) 0 'read-only #t))

    (define (unprotect!)
      (bred/remove-text-properties! 1 0 (+ tail-line 2) 0 'read-only))

    ; The text below the separator.
    (define (current-input)
      (let* ((text (bred/buffer-text))
             (mark (string-append "\n" separator "\n"))
             (at (string-find text mark)))
        (if at (substring text (+ at (string-length mark)) (string-length text)) "")))

    (define (input-start!)
      (bred/set-point! (+ tail-line 2) 0))

    (define (clear-input!)
      (when (> (string-length (current-input)) 0)
        (input-start!)
        (bred/set-mark!)
        (bred/set-point! (bred/line-count) 1000000)
        (bred/delete-region!)))

    (define (insert-message! role text)
      (bred/insert! (if (string=? role "user") "\n\nYou:\n" "\n\nAssistant:\n"))
      (let ((line (bred/point-line)))
        (bred/insert! text)
        (if (string=? role "assistant") (add-code-buttons! text line))))

    ; Rebuilds the buffer from the conversation, keeping what was typed.
    (define (render!)
      (let ((input (current-input)))
        (bred/set-buffer-text! "")
        (bred/insert! (intro))
        (for-each (lambda (m) (insert-message! (car m) (cdr m))) (conversation-messages conversation))
        (set-tail!)
        (bred/insert! (string-append "\n" separator "\n" input))
        (protect!)
        (header!)))

    ; Adds text to the end of the transcript without moving point relative to the input.
    (define (append! text)
      (in-agent
        (lambda ()
          (let ((line (bred/point-line))
                (col (bred/point-col))
                (old tail-line))
            (unprotect!)
            (bred/set-point! tail-line tail-col)
            (bred/insert! text)
            (set-tail!)
            (protect!)
            (bred/set-point! (if (> line old) (+ line (- tail-line old)) line) col)))))

    (define (agent-open!)
      (in-agent (lambda () (if (not handle) (render!))))
      (bred/select-window! (agent-window))
      (bred/set-point! (bred/line-count) 1000000)
      #t)

    ; ── Talking ──

    (define (agent-busy?) (and handle #t))

    (define (fail! message)
      (set! handle #f)
      (append! (string-append "\n[error] " message "\n"))
      (in-agent (lambda () (input-start!) (bred/insert! pending)))
      (bred/message! (string-append "agent: " message)))

    (define (finish!)
      (let ((text (join reply)))
        (set! handle #f)
        (set-conversation-messages! conversation
          (append (conversation-messages conversation) (list (cons "user" pending) (cons "assistant" text))))
        (in-agent (lambda () (add-code-buttons! text reply-line)))))

    (define (status-hint status name)
      (cond ((memv status '(401 403))
             (string-append "Check the API key for " name ", then press RET to send again."))
            ((= status 404) "Check the endpoint URL and the model (M-x agent-select-model), then press RET.")
            ((= status 429) "The provider is rate limiting you; wait a moment, then press RET.")
            (else "Press RET to send again.")))

    (define (agent-send!)
      (let ((text (trim (in-agent current-input)))
            (p (agent-provider)))
        (cond
          (handle (bred/message! "A reply is still streaming; C-c C-k cancels it"))
          ((string=? text "") (bred/message! "Type a message below the line first"))
          ((not p)
           (append! "\n\n[error] No provider is registered. Run M-x agent-register-provider, or see the top of this buffer.\n"))
          (else
           (let ((name (agent-provider-name p))
                 (done? #f)
                 (problem #f))
             (in-agent clear-input!)
             (append! (string-append "\n\nYou:\n" text "\n\nAssistant:\n"))
             (set! reply-line tail-line)
             (set! reply '())
             (set! pending text)
             (guard (e (#t (fail! (error-text e))))
               (set! handle
                 (agent-start-request
                   http-stream p (append (conversation-messages conversation) (list (cons "user" text)))
                   #:on-event
                   (lambda (event)
                     (let ((ev (agent-parse-event (agent-provider-style p) event)))
                       (cond ((not ev) #f)
                             ((eq? (car ev) 'text) (set! reply (cons (cdr ev) reply)) (append! (cdr ev)))
                             ((eq? (car ev) 'done) (set! done? #t))
                             (else (set! problem (cdr ev))))))
                   #:on-done
                   (lambda (response)
                     (let ((status (cdr (assq 'status response))))
                       (cond
                         ((not (<= 200 status 299))
                          (fail! (string-append "HTTP " (number->string status) " from " name ": "
                                                (agent-error-message (cdr (assq 'body response))) ". "
                                                (status-hint status name))))
                         (problem (fail! (string-append name " reported an error: " problem
                                                        ". Press RET to send again.")))
                         ((not done?)
                          (fail! (string-append "The connection to " name " closed before the reply finished. "
                                                "Your message is back in the input; press RET to send it again.")))
                         (else (finish!)))))
                   #:on-error
                   (lambda (err)
                     (fail! (string-append "Could not reach " (agent-provider-endpoint p) ": "
                                           (cdr (assq 'message err))
                                           ". Check the URL and that the server is running, then press RET.")))))))))))

    (define (agent-cancel!)
      (if (not handle)
          (bred/message! "No reply is streaming")
          (let ((text (join reply)))
            (http-cancel! handle)
            (set! handle #f)
            (if (string=? text "")
                (in-agent (lambda () (input-start!) (bred/insert! pending)))
                (set-conversation-messages! conversation
                  (append (conversation-messages conversation)
                          (list (cons "user" pending) (cons "assistant" text)))))
            (append! "\n[canceled]\n")
            (bred/message! "Canceled the reply"))))

    (define (agent-text) (in-agent bred/buffer-text))
    (define (agent-input) (in-agent current-input))
    (define (agent-messages) (conversation-messages conversation))
    (define (agent-conversations) (map conversation-name conversations))

    ; ── Code blocks ──

    ; Each fenced block in text, whose first line is line `first`, as (fence-line . code).
    (define (code-blocks text first)
      (let loop ((ls (lines text)) (n first) (open #f) (acc '()) (blocks '()))
        (cond ((null? ls) (reverse blocks))
              ((and (fence? (car ls)) open)
               (loop (cdr ls) (+ n 1) #f '() (cons (cons open (join (map (lambda (l) (string-append l "\n")) acc))) blocks)))
              ((fence? (car ls)) (loop (cdr ls) (+ n 1) n '() blocks))
              (open (loop (cdr ls) (+ n 1) open (cons (car ls) acc) blocks))
              (else (loop (cdr ls) (+ n 1) #f acc blocks)))))

    (define (add-code-buttons! text first)
      (for-each (lambda (block)
                  (let ((line (car block)))
                    (bred/add-button! line 0 #f
                      (lambda ()
                        (in-agent (lambda () (bred/set-point! line 0)))
                        (bred/exec-command! "agent-apply")))))
                (code-blocks text first)))

    (define (transcript-blocks)
      (let ((text (bred/buffer-text)))
        (code-blocks (substring text 0 (or (string-find text (string-append "\n" separator "\n")) (string-length text)))
                     1)))

    ; The code of the block around line, which may be its opening or closing fence.
    (define (block-at line)
      (let loop ((blocks (transcript-blocks)))
        (cond ((null? blocks) #f)
              ((<= (caar blocks) line (+ (caar blocks) (length (lines (cdar blocks))) 1)) (cdar blocks))
              (else (loop (cdr blocks))))))

    (define (agent-goto-code-block! n)
      (in-agent (lambda ()
                  (let ((blocks (transcript-blocks)))
                    (and (<= 1 n (length blocks))
                         (bred/set-point! (car (list-ref blocks (- n 1))) 0))))))

    (define (evaluate code)
      (guard (e (#t (bred/message! (string-append "Evaluation failed: " (error-text e)))))
        (let ((in (open-input-string code)))
          (let loop ((form (read in)) (result (if #f #f)))
            (if (eof-object? form)
                (let ((out (open-output-string)))
                  (write result out)
                  (bred/message! (string-append "Evaluated: " (get-output-string out))))
                (loop (read in) (eval form eval-env)))))))

    (define (insert-at-point code)
      (let loop ((ws (bred/window-list)))
        (cond ((null? ws) (bred/message! "No other window to insert into"))
              ((equal? buffer (bred/window-buffer (car ws))) (loop (cdr ws)))
              (else (bred/select-window! (car ws))
                    (bred/insert! code)
                    (bred/message! "Inserted the code block")))))

    (define (agent-apply!)
      (let ((code (in-agent (lambda () (block-at (bred/point-line))))))
        (if (not code)
            (bred/message! "Put point on a code block in *agent* first")
            (bred/completing-read "Apply code block (insert/evaluate): " '("insert" "evaluate")
              (lambda (how)
                (cond ((string=? how "insert") (insert-at-point code))
                      ((string=? how "evaluate")
                       (bred/y-or-n? "Evaluate this code block in bred? "
                         (lambda (yes) (if yes (evaluate code) (bred/message! "Not evaluated")))))
                      (else (bred/message! "Answer insert or evaluate"))))))))

    ; ── Conversations ──

    (define (idle?)
      (or (not handle) (begin (bred/message! "Wait for the reply, or cancel it with C-c C-k") #f)))

    (define (switch-to! c)
      (set! conversation c)
      (in-agent render!))

    (define (find-conversation name)
      (let loop ((cs conversations))
        (cond ((null? cs) #f)
              ((string=? name (conversation-name (car cs))) (car cs))
              (else (loop (cdr cs))))))

    (define (add-conversation! c)
      (set! conversations
        (append (let loop ((cs conversations))
                  (cond ((null? cs) '())
                        ((string=? (conversation-name c) (conversation-name (car cs))) (loop (cdr cs)))
                        (else (cons (car cs) (loop (cdr cs))))))
                (list c)))
      (switch-to! c))

    (define (new-conversation!)
      (when (idle?)
        (bred/read-string "Conversation name: "
          (lambda (name)
            (add-conversation!
              (make-conversation (if (string=? (trim name) "")
                                     (string-append "chat " (number->string (+ 1 (length conversations))))
                                     (trim name))
                                 '())))
          #:initial (string-append "chat " (number->string (+ 1 (length conversations)))))))

    (define (switch-conversation!)
      (when (idle?)
        (bred/completing-read "Conversation: " (agent-conversations)
          (lambda (name)
            (let ((c (find-conversation name)))
              (if c (switch-to! c) (bred/message! (string-append "No conversation is named " name))))))))

    (define (save-conversation!)
      (bred/read-file-name "Save conversation to: "
        (lambda (path)
          (unless (string=? path "")
            (call-with-output-file path
              (lambda (out)
                (write (list 'agent-conversation (conversation-name conversation) (conversation-messages conversation))
                       out)
                (newline out)))
            (bred/message! (string-append "Saved the conversation to " path))))))

    (define (valid-messages? ms)
      (and (list? ms)
           (let loop ((ms ms))
             (or (null? ms)
                 (and (pair? (car ms)) (member (caar ms) '("user" "assistant")) (string? (cdar ms))
                      (loop (cdr ms)))))))

    (define (load-conversation!)
      (when (idle?)
        (bred/read-file-name "Load conversation: "
          (lambda (path)
            (let ((form (guard (e (#t #f)) (call-with-input-file path read))))
              (if (and (list? form) (= 3 (length form)) (eq? 'agent-conversation (car form))
                       (string? (cadr form)) (valid-messages? (caddr form)))
                  (add-conversation! (make-conversation (cadr form) (caddr form)))
                  (bred/message! (string-append path " is not a conversation saved by M-x agent-save-conversation"))))))))

    ; ── Providers ──

    (define (refresh!)
      (if (and (not handle) (member buffer (bred/buffer-list))) (in-agent render!)))

    (define (select-provider!)
      (if (null? (agent-providers))
          (bred/message! "No provider is registered; M-x agent-register-provider adds one")
          (bred/completing-read "Provider: " (agent-providers)
            (lambda (name)
              (guard (e (#t (bred/message! (error-text e))))
                (agent-select-provider! name)
                (refresh!)
                (bred/message! (string-append "Agent provider: " name)))))))

    (define (select-model!)
      (let ((p (agent-provider)))
        (if (not p)
            (bred/message! "No provider is registered; M-x agent-register-provider adds one")
            (bred/completing-read "Model: " (agent-provider-models p)
              (lambda (model)
                (unless (string=? (trim model) "")
                  (agent-set-model! (trim model))
                  (refresh!)
                  (bred/message! (string-append "Agent model: " (trim model)))))
              #:initial (agent-provider-model p)))))

    (define (register-provider!)
      (bred/read-string "Provider name: "
        (lambda (name)
          (bred/completing-read "Style (anthropic or openai): " '("anthropic" "openai")
            (lambda (style)
              (let ((style (string->symbol (trim style))))
                (bred/read-string "Endpoint: "
                  (lambda (endpoint)
                    (bred/read-string "Model: "
                      (lambda (model)
                        (bred/read-string "API key environment variable (empty: none, or #:api-key in agent.scm): "
                          (lambda (var)
                            (guard (e (#t (bred/message! (error-text e))))
                              (let ((name (agent-register-provider! (trim name) #:style style
                                                                    #:endpoint (trim endpoint) #:model (trim model)
                                                                    #:api-key-env (trim var))))
                                (agent-select-provider! name)
                                (agent-save-provider! (agent-provider name))
                                (refresh!)
                                (bred/message! (string-append "Registered " name " and saved it to "
                                                              (agent-config-file))))))))))
                  #:initial (if (memq style '(anthropic openai)) (agent-default-endpoint style) ""))))))))

    ; ── Setup ──

    ; env is where "evaluate" runs code blocks. Pass (interaction-environment) from top-level code: called from
    ; inside this library it would name the library's own environment.
    (define eval-env #f)

    (define (agent-install! . env)
      (set! eval-env (if (pair? env) (car env) (interaction-environment)))
      (bred/define-face! 'agent-role #:inherit 'keyword #:bold #t)
      (bred/define-face! 'agent-code #:inherit 'string)
      (bred/define-face! 'agent-heading #:inherit 'type #:bold #t)
      (bred/define-face! 'agent-bold #:bold #t)
      (bred/define-face! 'agent-error #:fg "diag-error-fg" #:bold #t)
      (let ((keys (bred/make-keymap)))
        (for-each (lambda (binding) (bred/keymap-set! keys (car binding) (cdr binding)))
                  '(("RET" . "agent-send") ("C-c C-c" . "agent-send") ("C-c C-k" . "agent-cancel")
                    ("C-c C-a" . "agent-apply")))
        (bred/define-mode! "Agent" #:keymap keys))
      (bred/define-highlighter! "Agent"
        (list (list "^```" 'agent-code #:end "```")
              '("^(?:You|Assistant):$" agent-role)
              '("^\\[(?:error|canceled)\\].*" agent-error)
              (list (string-append "^" (substring separator 0 4) ".*") 'comment)
              '("^#{1,6} .*" agent-heading)
              '("`[^`]+`" agent-code)
              '("\\*\\*[^*]+\\*\\*" agent-bold)))
      (for-each
        (lambda (c) (apply bred/define-command! (car c) (cadr c) (caddr c) "Agent" (cdddr c)))
        (list (list "agent" agent-open! "Open the *agent* chat window")
              (list "agent-send" agent-send! "Send the text below the line in *agent*")
              (list "agent-cancel" agent-cancel! "Stop the reply that is streaming in *agent*")
              (list "agent-apply" agent-apply! "Insert or evaluate the code block at point in *agent*"
                    '("Apply code block (insert/evaluate): " "Evaluate this code block in bred? "))
              (list "agent-select-provider" select-provider! "Choose the AI provider for *agent*" '("Provider: "))
              (list "agent-select-model" select-model! "Choose the model of the current agent provider" '("Model: "))
              (list "agent-register-provider" register-provider! "Add an AI provider for *agent*"
                    '("Provider name: " "Style (anthropic or openai): " "Endpoint: " "Model: "
                      "API key environment variable (empty: none, or #:api-key in agent.scm): "))
              (list "agent-new-conversation" new-conversation! "Start another conversation in *agent*"
                    '("Conversation name: "))
              (list "agent-switch-conversation" switch-conversation! "Show another *agent* conversation"
                    '("Conversation: "))
              (list "agent-save-conversation" save-conversation! "Save the *agent* conversation to a file"
                    '("Save conversation to: "))
              (list "agent-load-conversation" load-conversation! "Load a saved conversation into *agent*"
                    '("Load conversation: "))))
      (agent-load-config!)
      #t)))
