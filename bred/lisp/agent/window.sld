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
          agent-goto-code-block!
          agent-pre-approve-tools!
          agent-set-max-tool-rounds!)
  (import (scheme base)
          (scheme char)
          (scheme cxr)
          (scheme eval)
          (scheme file)
          (scheme read)
          (scheme repl)
          (scheme write)
          (bred core)
          (summa json)
          (bred http)
          (agent provider)
          (agent tools))
  (begin
    (define buffer "*agent*")
    (define separator "──── RET or C-c C-c send · C-c C-k cancel · C-c C-a apply code ────")

    ; messages is a list of (role . text), oldest first. Role "tool" is a [tool] line from the transcript, which is
    ; shown but not sent. system is the system prompt, built when the conversation first sends, and allowed the tools
    ; the user said to always allow in it.
    (define-record-type <conversation>
      (new-conversation name messages system allowed)
      conversation?
      (name conversation-name)
      (messages conversation-messages set-conversation-messages!)
      (system conversation-system set-conversation-system!)
      (allowed conversation-allowed set-conversation-allowed!))

    (define (make-conversation name messages) (new-conversation name messages #f '()))

    (define conversations (list (make-conversation "chat 1" '())))
    (define conversation (car conversations))

    ; The request in flight, and what it has produced so far.
    (define handle #f)
    (define cancel-fn #f)
    (define reply '())    ; chunks, newest first
    (define pending "")   ; the message being answered
    (define reply-line 1) ; where the reply starts

    ; Where the transcript ends: the separator line comes right after it, then the input.
    (define tail-line 1)
    (define tail-col 0)

    ; Tool use within one turn: the user's message, then rounds of model replies and the tool calls they make.
    (define max-rounds 10)  ; consecutive rounds with tool calls before the turn is stopped
    (define pre-approved '()) ; tools that never ask
    (define waiting #f)     ; asking the user about a tool call
    (define turn 0)         ; bumped by each send and cancel, so answers to an old prompt do nothing
    (define rounds 0)
    (define calls '())      ; calls streaming in, newest first, each #(index id name argument-chunks)
    (define exchange '())   ; this turn's calls and results, sent with the next round
    (define texts '())      ; this turn's reply texts, newest first
    (define tool-log '())   ; this turn's [tool] lines, newest first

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
            "  (agent-register-provider! \"claude\" #:style 'claude-cli)\n"
            "  (agent-register-provider! \"claude-api\" #:style 'anthropic #:model \"claude-sonnet-5-5\"\n"
            "                            #:api-key-env \"ANTHROPIC_API_KEY\")\n"
            "  (agent-register-provider! \"ollama\" #:style 'openai #:model \"llama3.2\"\n"
            "                            #:endpoint \"http://localhost:11434/v1/chat/completions\")\n\n"
            "'claude-cli uses your terminal login (`claude auth login`) without an API key.\n"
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
      (if (string=? role "tool")
          (bred/insert! (string-append "\n" text))
          (begin
            (bred/insert! (if (string=? role "user") "\n\nYou:\n" "\n\nAssistant:\n"))
            (let ((line (bred/point-line)))
              (bred/insert! text)
              (if (string=? role "assistant") (add-code-buttons! text line))))))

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
      (in-agent (lambda () (if (not (agent-busy?)) (render!))))
      (bred/select-window! (agent-window))
      (bred/set-point! (bred/line-count) 1000000)
      #t)

    ; ── Talking ──

    (define (agent-busy?) (or (and handle #t) waiting))

    (define (fail! message)
      (set! handle #f)
      (set! cancel-fn #f)
      (set! waiting #f)
      (append! (string-append "\n[error] " message "\n"))
      (in-agent (lambda () (input-start!) (bred/insert! pending)))
      (bred/message! (string-append "agent: " message)))

    ; The turn's reply texts, oldest first, with a blank line between them.
    (define (turn-text)
      (let loop ((ts (reverse texts)) (out ""))
        (cond ((null? ts) out)
              ((string=? (car ts) "") (loop (cdr ts) out))
              ((string=? out "") (loop (cdr ts) (car ts)))
              (else (loop (cdr ts) (string-append out "\n\n" (car ts)))))))

    ; Keeps the turn in the conversation. When the model only called tools, the [tool] lines stand in for its reply.
    (define (record-turn!)
      (let ((text (turn-text))
            (log (reverse tool-log)))
        (set-conversation-messages! conversation
          (append (conversation-messages conversation)
                  (list (cons "user" pending))
                  (map (lambda (line) (cons "tool" line)) log)
                  (list (cons "assistant"
                              (if (and (string=? text "") (pair? log))
                                  (apply string-append (map (lambda (line) (string-append line "\n")) log))
                                  text)))))))

    (define (finish!)
      (let ((text (join reply)))
        (set! handle #f)
        (set! cancel-fn #f)
        (set! texts (cons text texts))
        (record-turn!)
        (in-agent (lambda () (add-code-buttons! text reply-line)))))

    (define (status-hint status name)
      (cond ((memv status '(401 403))
             (string-append "Check the API key for " name ", then press RET to send again."))
            ((= status 404) "Check the endpoint URL and the model (M-x agent-select-model), then press RET.")
            ((= status 429) "The provider is rate limiting you; wait a moment, then press RET.")
            (else "Press RET to send again.")))

    (define (request-messages)
      (append (let loop ((ms (conversation-messages conversation)))
                (cond ((null? ms) '())
                      ((string=? "tool" (caar ms)) (loop (cdr ms)))
                      (else (cons (car ms) (loop (cdr ms))))))
              (list (cons "user" pending))
              exchange))

    (define (conversation-system!)
      (or (conversation-system conversation)
          (let ((text (in-other-window agent-system-prompt)))
            (set-conversation-system! conversation text)
            text)))

    (define (agent-send!)
      (let ((text (trim (in-agent current-input)))
            (p (agent-provider)))
        (cond
          ((agent-busy?) (bred/message! "A reply is still streaming; C-c C-k cancels it"))
          ((string=? text "") (bred/message! "Type a message below the line first"))
          ((not p)
           (append! "\n\n[error] No provider is registered. Run M-x agent-register-provider, or see the top of this buffer.\n"))
          (else
           (in-agent clear-input!)
           (append! (string-append "\n\nYou:\n" text "\n\nAssistant:\n"))
           (set! pending text)
           (set! turn (+ turn 1))
           (set! rounds 0)
           (set! exchange '())
           (set! texts '())
           (set! tool-log '())
           (guard (e (#t (fail! (error-text e))))
             (send-round! p))))))

    (define (send-round! p)
      (if (agent-provider-cli? p)
          (send-cli-turn! p)
          (send-http-round! p)))

    (define (send-cli-turn! p)
      (let ((my turn)
            (round-had-tool? #f))
        (set! reply-line tail-line)
        (set! reply '())
        (set! calls '())
        (guard (e (#t (fail! (error-text e))))
          (let ((h (agent-start-cli-request
                     p (conversation-system!) (agent-tool-specs) (request-messages)
                     #:on-round (lambda () (when (= my turn) (set! round-had-tool? #f)))
                     #:on-text (lambda (chunk)
                                 (when (= my turn)
                                   (set! reply (cons chunk reply))
                                   (append! chunk)))
                     #:on-tool-call
                     (lambda (name args reply!)
                       (when (= my turn)
                         (when (pair? reply)
                           (let ((t (join reply)))
                             (set! texts (cons t texts))
                             (in-agent (lambda () (add-code-buttons! t reply-line)))
                             (set! reply '())))
                         (cond
                           ((and (not round-had-tool?) (>= rounds max-rounds))
                            (let ((cancel cancel-fn))
                              (set! handle #f)
                              (set! cancel-fn #f)
                              (set! waiting #f)
                              (when cancel (cancel)))
                            (record-turn!)
                            (append! (string-append "\n[stopped] after " (number->string rounds)
                                                    " tool rounds in a row, the most allowed "
                                                    "(agent-set-max-tool-rounds!). "
                                                    "Send a message to let it go on.\n")))
                           (else
                            (when (not round-had-tool?)
                              (set! round-had-tool? #t)
                              (set! rounds (+ rounds 1)))
                            (let ((args-json (if (and (list? args) (pair? args)) (json->string args) "{}")))
                              (log! (string-append "[tool] " name " " (short args-json 100))))
                            (set! waiting #t)
                            (approve name args
                              (lambda (ok)
                                (when (= my turn)
                                  (set! waiting #f)
                                  (let ((r (if (not ok)
                                               (cons #f refusal)
                                               (in-other-window (lambda () (agent-run-tool name args))))))
                                    (log! (cond ((not ok) "[denied]")
                                                ((car r) (string-append "[tool] ok: " (short (cdr r) 160)))
                                                (else (string-append "[tool] error: " (short (cdr r) 160)))))
                                    (set! reply-line tail-line)
                                    (reply! (car r) (cdr r))))))))))
                     #:on-done (lambda () (when (= my turn) (finish!)))
                     #:on-error (lambda (msg) (when (= my turn) (fail! msg))))))
            (set! handle h)
            (set! cancel-fn (lambda () (agent-cancel-cli! h)))))))

    (define (send-http-round! p)
      (let ((name (agent-provider-name p))
            (done? #f)
            (problem #f))
        (set! reply-line tail-line)
        (set! reply '())
        (set! calls '())
        (guard (e (#t (fail! (error-text e))))
          (let ((h (agent-start-request
                     http-stream p (conversation-system!) (agent-tool-specs) (request-messages)
                     #:on-event
                     (lambda (event)
                       (let ((ev (agent-parse-event (agent-provider-style p) event)))
                         (cond ((not ev) #f)
                               ((eq? (car ev) 'text) (set! reply (cons (cdr ev) reply)) (append! (cdr ev)))
                               ((eq? (car ev) 'tool) (apply note-call! (cdr ev)))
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
                           ((pair? calls) (run-calls! p))
                           (else (finish!)))))
                     #:on-error
                     (lambda (err)
                       (fail! (string-append "Could not reach " (agent-provider-endpoint p) ": "
                                             (cdr (assq 'message err))
                                             ". Check the URL and that the server is running, then press RET."))))))
            (set! handle h)
            (set! cancel-fn (lambda () (http-cancel! h)))))))

    ; ── Tool calls ──

    (define (agent-set-max-tool-rounds! n) (set! max-rounds n) #t)
    (define (agent-pre-approve-tools! names) (set! pre-approved names) #t)

    (define refusal
      "The user denied this tool call, so nothing was changed. Do not repeat it; ask the user what they want instead.")

    (define (note-call! index id name args)
      (let ((c (let loop ((cs calls))
                 (cond ((null? cs) #f)
                       ((eqv? index (vector-ref (car cs) 0)) (car cs))
                       (else (loop (cdr cs)))))))
        (if c
            (begin
              (if (string? id) (vector-set! c 1 id))
              (if (string? name) (vector-set! c 2 name))
              (vector-set! c 3 (cons args (vector-ref c 3))))
            (set! calls (cons (vector index
                                      (if (string? id) id (string-append "call_" (number->string (length calls))))
                                      (if (string? name) name "")
                                      (list args))
                              calls)))))

    ; Runs thunk with a window other than *agent* selected, so a tool that opens or switches buffers leaves the
    ; transcript where it is.
    (define (in-other-window thunk)
      (let ((from (bred/selected-window)))
        (let loop ((ws (bred/window-list)))
          (cond ((null? ws) (thunk))
                ((equal? buffer (bred/window-buffer (car ws))) (loop (cdr ws)))
                (else (dynamic-wind
                        (lambda () (bred/select-window! (car ws)))
                        thunk
                        (lambda () (if (memv from (bred/window-list)) (bred/select-window! from)))))))))

    (define (short text n)
      (let* ((at (string-find text "\n"))
             (line (if at (substring text 0 at) text)))
        (if (> (string-length line) n) (string-append (substring line 0 n) "...") line)))

    (define (log! line)
      (set! tool-log (cons line tool-log))
      (append! (string-append "\n" line "\n")))

    (define (parse-arguments text)
      (if (string=? (trim text) "")
          '()
          (let ((v (guard (e (#t 'invalid)) (string->json text))))
            (if (list? v) v 'invalid))))

    ; A command that saves or writes files outside the extension directory: always asked about.
    ; ponytail: matched by name; a command that writes files under another name is only as safe as run_command's
    ; approval.
    (define (writes-files? name args)
      (let ((cmd (and (string=? name "run_command") (list? args) (assoc "name" args))))
        (and cmd (string? (cdr cmd)) (or (string-find (cdr cmd) "save") (string-find (cdr cmd) "write")) #t)))

    ; Calls k with #t when the call may run. C-g at the prompt cancels the whole turn.
    (define (approve name args k)
      (let ((can-always? (not (writes-files? name args)))
            (my turn))
        (if (or (not (agent-tool-changes-state? name))
                (and can-always? (or (member name pre-approved) (member name (conversation-allowed conversation)))))
            (k #t)
            (bred/read-char
              (string-append "Allow " name "? y yes, n no" (if can-always? ", a always in this conversation" "")
                             " (C-g stops): ")
              (lambda (c)
                (when (= my turn)
                  (let ((c (string-downcase c)))
                    (cond ((string=? c "y") (k #t))
                          ((and can-always? (string=? c "a"))
                           (set-conversation-allowed! conversation (cons name (conversation-allowed conversation)))
                           (k #t))
                          (else (k #f))))))
              #:on-cancel (lambda () (if (= my turn) (agent-cancel!)))))))

    (define (run-calls! p)
      (let ((cs (map (lambda (c) (list (vector-ref c 1) (vector-ref c 2) (join (vector-ref c 3)))) (reverse calls)))
            (text (join reply))
            (my turn))
        (set! handle #f)
        (set! cancel-fn #f)
        (set! waiting #t)
        (set! texts (cons text texts))
        (let loop ((rest cs) (results '()))
          (cond
            ((not (= my turn)) #f)
            ((null? rest)
             (set! waiting #f)
             (set! exchange (append exchange (list (list 'tool-calls text cs) (list 'tool-results (reverse results)))))
             (set! rounds (+ rounds 1))
             (if (< rounds max-rounds)
                 (send-round! p)
                 (begin
                   (record-turn!)
                   (append! (string-append "\n[stopped] after " (number->string rounds)
                                           " tool rounds in a row, the most allowed (agent-set-max-tool-rounds!). "
                                           "Send a message to let it go on.\n")))))
            (else
             (let* ((c (car rest))
                    (name (cadr c))
                    (args (parse-arguments (caddr c))))
               (log! (string-append "[tool] " name " " (short (caddr c) 100)))
               (approve name args
                 (lambda (ok)
                   (let ((r (cond ((not ok) (cons #f refusal))
                                  ((eq? args 'invalid) (cons #f "the arguments are not valid JSON"))
                                  (else (in-other-window (lambda () (agent-run-tool name args)))))))
                     (log! (cond ((not ok) "[denied]")
                                 ((car r) (string-append "[tool] ok: " (short (cdr r) 160)))
                                 (else (string-append "[tool] error: " (short (cdr r) 160)))))
                     (loop (cdr rest) (cons (list (car c) (car r) (cdr r)) results)))))))))))

    (define (agent-cancel!)
      (if (not (agent-busy?))
          (bred/message! "No reply is streaming")
          (begin
            (when handle
              (when cancel-fn (cancel-fn))
              (set! texts (cons (join reply) texts)))
            (set! handle #f)
            (set! cancel-fn #f)
            (set! waiting #f)
            (set! turn (+ turn 1))
            (if (and (string=? (turn-text) "") (null? tool-log))
                (in-agent (lambda () (input-start!) (bred/insert! pending)))
                (record-turn!))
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
      (or (not (agent-busy?)) (begin (bred/message! "Wait for the reply, or cancel it with C-c C-k") #f)))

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
                 (and (pair? (car ms)) (member (caar ms) '("user" "assistant" "tool")) (string? (cdar ms))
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
      (if (and (not (agent-busy?)) (member buffer (bred/buffer-list))) (in-agent render!)))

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
          (bred/completing-read "Style (anthropic, openai, or claude-cli): " '("anthropic" "openai" "claude-cli")
            (lambda (style)
              (let ((style (string->symbol (trim style))))
                (if (eq? style 'claude-cli)
                    (bred/read-string "Command: "
                      (lambda (cmd)
                        (bred/read-string "Model (default = CLI default): "
                          (lambda (model)
                            (guard (e (#t (bred/message! (error-text e))))
                              (let ((name (agent-register-provider! (trim name) #:style style
                                                                    #:endpoint (if (string=? (trim cmd) "")
                                                                                   "claude"
                                                                                   (trim cmd))
                                                                    #:model (trim model))))
                                (agent-select-provider! name)
                                (agent-save-provider! (agent-provider name))
                                (refresh!)
                                (bred/message! (string-append "Registered " name " and saved it to "
                                                              (agent-config-file))))))
                          #:initial "default"))
                      #:initial "claude")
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
                                                                  (agent-config-file))))))))
                          #:initial ""))
                      #:initial (if (memq style '(anthropic openai)) (agent-default-endpoint style) "")))))))))

    ; ── Setup ──

    ; env is where "evaluate" runs code blocks. Pass (interaction-environment) from top-level code: called from
    ; inside this library it would name the library's own environment.
    (define eval-env #f)

    (define (agent-install! . env)
      (set! eval-env (if (pair? env) (car env) (interaction-environment)))
      (agent-tools-set-env! eval-env)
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
              '("^\\[(?:error|canceled|stopped|denied)\\].*" agent-error)
              '("^\\[tool\\].*" comment)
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
                    '("Provider name: " "Style (anthropic, openai, or claude-cli): " "Endpoint or command: " "Model: "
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
