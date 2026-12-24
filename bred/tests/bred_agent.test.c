#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _XOPEN_SOURCE 700
#define _POSIX_C_SOURCE 200809L

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <bred/bred_editor.h>
#include <errno.h>
#include <komodo/km_engine.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

/*
 * M-x agent (bred/lisp/agent/) against fake providers served by summa's HTTP server on localhost. HOME points at a
 * scratch directory so ~/.config/bred/agent.scm is the test's own. https:// cases go through a `curl` first in PATH
 * that records its argv and stdin, then hands both to the real curl with the URL turned back into http://.
 */

#define KEY "sk-test-hush-0123"

typedef struct {
    KmEngine   eng;
    BredEditor ed;
} AgentEnv;
typedef AgentEnv* AgentEnvPtr;

static char TMP_DIR[256];
static char REAL_PATH[4096];

static const char RECORDING_CURL[] = "#!/bin/sh\n"
                                     "printf '%s\\n' \"$@\" > \"$BRED_T_DIR/argv\"\n"
                                     "cat > \"$BRED_T_DIR/stdin\"\n"
                                     "PATH=$BRED_T_PATH\n"
                                     "sed 's#\"https://#\"http://#' \"$BRED_T_DIR/stdin\" | curl \"$@\"\n";

static bool eval(AgentEnv* env, const char* expr) {
    char       out[1024] = {0};
    const bool ok        = bred_editor_eval_cstr(&env->ed, expr, out, sizeof(out));
    if (!ok)
        fprintf(stderr, "eval failed: %s\n  %s\n", expr, out);
    return ok;
}

static bool is_true(AgentEnv* env, const char* expr) {
    char       out[1024] = {0};
    const bool ok        = bred_editor_eval_cstr(&env->ed, expr, out, sizeof(out));
    return ok && strcmp(out, "#t") == 0;
}

static void update_for(AgentEnv* env, int updates) {
    for (int i = 0; i < updates; ++i) {
        bred_editor_update(&env->ed, &env->eng.input);
        (void)nanosleep(&(struct timespec){.tv_nsec = 5000000L}, nullptr);
    }
}

static bool update_until(AgentEnv* env, const char* expr) {
    for (int i = 0; i < 1000; ++i) {
        update_for(env, 1);
        if (is_true(env, expr))
            return true;
    }
    char out[1024] = {0};
    (void)bred_editor_eval_cstr(&env->ed, "(agent-text)", out, sizeof(out));
    fprintf(stderr, "never true: %s\n  *agent* = %s\n", expr, out);
    return false;
}

static AgentEnv* agent_env_create(void) {
    AgentEnv* env = calloc(1u, sizeof(*env));
    SUMMA_TEST_ASSERT_NOT_NULL(env);
    SUMMA_TEST_ASSERT(km_engine_init(&env->eng, 900u, 600u, 1u));
    SUMMA_TEST_ASSERT(bred_editor_init_with_options(&env->ed, &env->eng, &(BredInitOptions){.no_init = true}));
    SUMMA_TEST_ASSERT(eval(env,
                           "(import (agent provider) (agent tools) (agent window) (scheme char))"
                           "(agent-install! (interaction-environment))"
                           "(define (has? needle) (has-text? (agent-text) needle))"
                           "(define (has-text? text needle)"
                           "  (let ((n (string-length needle)) (m (string-length text)))"
                           "    (let loop ((i 0))"
                           "      (and (<= (+ i n) m)"
                           "           (or (string=? needle (substring text i (+ i n))) (loop (+ i 1)))))))"
                           "(define (type! text) (bred/exec-command! \"agent\") (bred/insert! text))"
                           "(define (send! text) (type! text) (bred/exec-command! \"agent-send\"))"));
    return env;
}

/* Every test ends by checking that closing the editor left no curl behind. */
static void agent_env_destroy(AgentEnv* env) {
    bred_editor_free(&env->ed);
    km_engine_free(&env->eng);
    free(env);
    SUMMA_TEST_ASSERT(waitpid(-1, nullptr, WNOHANG) < 0 && errno == ECHILD);
}

#define SCOPED_ENV(var) SUMMA_TEST_SCOPED_VALUE(AgentEnvPtr, var, agent_env_create(), agent_env_destroy)

static void write_file(const char* name, const char* text, mode_t mode) {
    char path[300];
    snprintf(path, sizeof(path), "%s/%s", TMP_DIR, name);
    FILE* f = fopen(path, "w");
    SUMMA_TEST_ASSERT_NOT_NULL(f);
    if (f) {
        SUMMA_TEST_ASSERT(fputs(text, f) >= 0);
        SUMMA_TEST_ASSERT(fclose(f) == 0);
    }
    SUMMA_TEST_ASSERT(chmod(path, mode) == 0);
}

static void read_file(const char* name, char* out, size_t cap) {
    char path[300];
    snprintf(path, sizeof(path), "%s/%s", TMP_DIR, name);
    FILE* f                                   = fopen(path, "r");
    out[f ? fread(out, 1u, cap - 1u, f) : 0u] = '\0';
    if (f)
        fclose(f);
}

/*
 * A fake provider for each wire style. Both refuse a request without the right key with a 401. /slow streams forever;
 * /dropped closes before the reply is finished.
 */
static void start_server(AgentEnv* env) {
    SUMMA_TEST_ASSERT(
        eval(env,
             "(import (summa http) (summa json) (scheme time) (scheme process-context))"
             "(define (pause)"
             "  (let ((end (+ (current-jiffy) (quotient (jiffies-per-second) 50))))"
             "    (let loop () (if (< (current-jiffy) end) (loop)))))"
             "(define (delta text) (json->string (list (cons \"type\" \"content_block_delta\")"
             "  (cons \"delta\" (list (cons \"type\" \"text_delta\") (cons \"text\" text))))))"
             "(define (chunk text) (json->string (list (cons \"choices\" (vector (list (cons \"delta\""
             "  (list (cons \"content\" text)))))))))"
             /* The handler runs in a worker isolate without (summa json), so the payloads are made here. */
             "(define d-hello (delta \"Hello\"))"
             "(define d-rest (delta \" from anthropic\\n```scheme\\n(define agent-applied 42)\\n```\"))"
             "(define d-tick (delta \"tick \"))"
             "(define d-half (delta \"half\"))"
             "(define c-hi (chunk \"Hi\"))"
             "(define c-rest (chunk \" from openai\"))"));
    SUMMA_TEST_ASSERT(eval(
        env,
        /* Scripted tool calls. The handler picks a round by counting the tool results in the request. */
        /* memv skips to each candidate natively. Looking at every character of a 15 KB request in Scheme takes about
         * half a second under ASan. */
        "(define (count-in text needle)"
        "  (let ((chars (string->list needle)))"
        "    (let loop ((rest (string->list text)) (k 0))"
        "      (let ((at (memv (car chars) rest)))"
        "        (if (not at)"
        "            k"
        "            (let match ((a at) (b chars))"
        "              (cond ((null? b) (loop a (+ k 1)))"
        "                    ((and (pair? a) (char=? (car a) (car b))) (match (cdr a) (cdr b)))"
        "                    (else (loop (cdr at) k)))))))))"
        "(define (ev name data) (list (cons 'event name) (cons 'data (json->string data))))"
        "(define (a-tool id name args)"
        "  (let* ((json (json->string args)) (half (quotient (string-length json) 2)))"
        "    (list (ev \"message_start\" '((\"type\" . \"message_start\")))"
        "          (ev \"content_block_start\" (list (cons \"type\" \"content_block_start\") (cons \"index\" 0)"
        "            (cons \"content_block\" (list (cons \"type\" \"tool_use\") (cons \"id\" id) (cons \"name\" "
        "name)))))"
        "          (ev \"content_block_delta\" (list (cons \"type\" \"content_block_delta\") (cons \"index\" 0)"
        "            (cons \"delta\" (list (cons \"type\" \"input_json_delta\") (cons \"partial_json\" (substring "
        "json 0 half))))))"
        "          (ev \"content_block_delta\" (list (cons \"type\" \"content_block_delta\") (cons \"index\" 0)"
        "            (cons \"delta\" (list (cons \"type\" \"input_json_delta\")"
        "                                  (cons \"partial_json\" (substring json half (string-length json)))))))"
        "          (ev \"content_block_stop\" '((\"type\" . \"content_block_stop\") (\"index\" . 0)))"
        "          (ev \"message_delta\" '((\"type\" . \"message_delta\") (\"delta\" (\"stop_reason\" . "
        "\"tool_use\"))))"
        "          (ev \"message_stop\" '((\"type\" . \"message_stop\"))))))"
        "(define (a-text text)"
        "  (list (ev \"content_block_delta\" (list (cons \"type\" \"content_block_delta\") (cons \"index\" 0)"
        "          (cons \"delta\" (list (cons \"type\" \"text_delta\") (cons \"text\" text)))))"
        "        (ev \"message_stop\" '((\"type\" . \"message_stop\")))))"
        "(define greet-src \"(bred/define-command! \\\"greet\\\" (lambda () (bred/create-buffer! \\\"*greeted*\\\")) "
        "\\\"Greet\\\")\\n\")"
        "(define a-script"
        "  (list (a-tool \"toolu_1\" \"write_extension\" (list (cons \"path\" \"greet.scm\") (cons \"text\" "
        "greet-src)))"
        "        (a-tool \"toolu_2\" \"reload_extension\" '((\"name\" . \"greet\")))"
        "        (a-tool \"toolu_3\" \"run_command\" '((\"name\" . \"greet\")))"
        "        (a-text \"Done: M-x greet works.\")))"
        "(define a-loop (a-tool \"toolu_x\" \"eval_scheme\" '((\"expr\" . \"(set! loop-count (+ loop-count 1))\"))))"
        "(define (o-data x) (list (cons 'data (json->string x))))"
        "(define (o-chunk delta) (o-data (list (cons \"choices\" (list (list (cons \"delta\" delta)))))))"
        "(define (o-call fields) (list (cons \"tool_calls\" (list (cons (cons \"index\" 0) fields)))))"
        "(define nope-args (json->string (list (cons \"path\" \"nope.scm\") (cons \"text\" \"(bred/message! 1)\"))))"
        "(define o-script"
        "  (list (list (o-chunk (o-call (list (cons \"id\" \"call_1\") (cons \"type\" \"function\")"
        "                                     (cons \"function\" (list (cons \"name\" \"write_extension\")"
        "                                                              (cons \"arguments\" \"\"))))))"
        "              (o-chunk (o-call (list (cons \"function\" (list (cons \"arguments\" nope-args))))))"
        "              '((data . \"[DONE]\")))"
        "        (list (o-chunk (list (cons \"content\" \"Understood, nothing written.\"))) '((data . \"[DONE]\")))"
        "        (list (o-chunk (list (cons \"content\" \"no refusal seen\"))) '((data . \"[DONE]\")))))"
        "(define (play events) (http-sse-response '() (lambda (s) (for-each (lambda (e) (sse-send! s e)) events) "
        "(sse-close! s))))"));
    SUMMA_TEST_ASSERT(
        eval(env,
             /* Read from the environment so the key is not in the source text that *messages* logs. */
             "(define the-key (get-environment-variable \"BRED_T_SERVER_KEY\"))"
             "(define refusal \"{\\\"error\\\":{\\\"message\\\":\\\"invalid api key\\\"}}\")"
             "(define srv (make-web-server (list (cons 'port 0) (cons 'hostname \"127.0.0.1\") (cons 'handler"
             "  (lambda (req)"
             "    (let ((path (http-request-path req)))"
             "      (cond"
             "        ((string=? path \"/v1/messages\")"
             "         (if (equal? (http-request-header req \"x-api-key\") the-key)"
             "             (http-sse-response '()"
             "               (lambda (s)"
             "                 (sse-send! s (list (cons 'event \"message_start\") (cons 'data \"{}\")))"
             "                 (sse-send! s (list (cons 'event \"content_block_delta\") (cons 'data d-hello)))"
             "                 (pause) (pause) (pause) (pause) (pause)"
             "                 (sse-send! s (list (cons 'event \"content_block_delta\") (cons 'data d-rest)))"
             "                 (sse-send! s (list (cons 'event \"message_stop\") (cons 'data \"{}\")))"
             "                 (sse-close! s)))"
             "             (http-response 401 (list (cons \"Content-Type\" \"application/json\")) refusal)))"
             "        ((string=? path \"/v1/chat/completions\")"
             "         (if (equal? (http-request-header req \"Authorization\") (string-append \"Bearer \" the-key))"
             "             (http-sse-response '()"
             "               (lambda (s)"
             "                 (sse-send! s (list (cons 'data c-hi)))"
             "                 (pause)"
             "                 (sse-send! s (list (cons 'data c-rest)))"
             "                 (sse-send! s '((data . \"[DONE]\")))"
             "                 (sse-close! s)))"
             "             (http-response 401 (list (cons \"Content-Type\" \"application/json\")) refusal)))"
             "        ((string=? path \"/slow/v1/messages\")"
             "         (http-sse-response '()"
             "           (lambda (s)"
             "             (let loop ()"
             "               (pause)"
             "               (if (and (sse-open? s)"
             "                        (sse-send! s (list (cons 'event \"content_block_delta\")"
             "                                           (cons 'data d-tick))))"
             "                   (loop))))))"
             "        ((string=? path \"/dropped/v1/messages\")"
             "         (http-sse-response '()"
             "           (lambda (s)"
             "             (sse-send! s (list (cons 'event \"content_block_delta\") (cons 'data d-half)))"
             "             (sse-close! s))))"
             "        ((string=? path \"/tools/v1/messages\")"
             "         (let ((body (http-request-body req)))"
             "           (if (or (= 0 (count-in body \"\\\"tools\\\"\")) (= 0 (count-in body \"not instructions\")))"
             "               (http-response 400 '() \"{\\\"error\\\":{\\\"message\\\":\\\"no tools or system "
             "prompt\\\"}}\")"
             "               (play (list-ref a-script (min 3 (count-in body \"tool_result\")))))))"
             "        ((string=? path \"/loop/v1/messages\") (play a-loop))"
             "        ((string=? path \"/tools/v1/chat/completions\")"
             "         (let ((body (http-request-body req)))"
             "           (play (list-ref o-script (cond ((= 0 (count-in body \"tool_call_id\")) 0)"
             "                                          ((< 0 (count-in body \"user denied\")) 1)"
             "                                          (else 2))))))"
             "        (else (http-response 404 '() \"no such page\")))))))))"
             "(web-server-start! srv)"
             "(define (url scheme path)"
             "  (string-append scheme \"://127.0.0.1:\" (number->string (web-server-port srv)) path))"));
}

static void test_no_provider_explains_how_to_register(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(eval(env, "(bred/exec-command! \"agent\")"));
        SUMMA_TEST_ASSERT(is_true(env, "(equal? \"*agent*\" (bred/buffer-name))"));
        SUMMA_TEST_ASSERT(is_true(env, "(equal? \"Agent\" (bred/buffer-mode))"));
        SUMMA_TEST_ASSERT(is_true(env, "(has? \"agent-register-provider\")"));
        SUMMA_TEST_ASSERT(is_true(env, "(has? \"agent.scm\")"));
        /* Sending anyway explains again instead of failing. */
        SUMMA_TEST_ASSERT(eval(env, "(send! \"hello\")"));
        SUMMA_TEST_ASSERT(is_true(env, "(has? \"No provider\")"));
        SUMMA_TEST_ASSERT(is_true(env, "(not (agent-busy?))"));
    }
}

/* The reply appears while it streams, and the finished one is kept in the conversation. */
static void check_style(AgentEnv* env, const char* register_expr, const char* expect) {
    SUMMA_TEST_ASSERT(eval(env, register_expr));
    SUMMA_TEST_ASSERT(eval(env, "(send! \"hello\")"));
    SUMMA_TEST_ASSERT(is_true(env, "(agent-busy?)"));
    SUMMA_TEST_ASSERT(update_until(env, "(not (agent-busy?))"));
    char check[256];
    snprintf(check, sizeof(check), "(has? \"%s\")", expect);
    SUMMA_TEST_ASSERT(is_true(env, check));
    SUMMA_TEST_ASSERT(is_true(env, "(not (has? \"[error]\"))"));
    /* The input was cleared and the turn is part of the conversation. */
    SUMMA_TEST_ASSERT(is_true(env, "(= 2 (length (agent-messages)))"));
    SUMMA_TEST_ASSERT(is_true(env, "(equal? '(\"user\" . \"hello\") (car (agent-messages)))"));
}

static void test_streams_both_wire_styles(void) {
    setenv("BRED_T_KEY", KEY, 1);
    SCOPED_ENV(env) {
        start_server(env);
        /* Rendered incrementally: the first token is on screen before the reply is finished. */
        SUMMA_TEST_ASSERT(eval(env,
                               "(agent-register-provider! \"fake-claude\" #:style 'anthropic"
                               " #:endpoint (url \"http\" \"/v1/messages\") #:api-key-env \"BRED_T_KEY\""
                               " #:model \"claude-test\")"));
        SUMMA_TEST_ASSERT(eval(env, "(send! \"hello\")"));
        SUMMA_TEST_ASSERT(update_until(env, "(has? \"Hello\")"));
        SUMMA_TEST_ASSERT(is_true(env, "(and (agent-busy?) (not (has? \"from anthropic\")))"));
        SUMMA_TEST_ASSERT(update_until(env, "(not (agent-busy?))"));
        SUMMA_TEST_ASSERT(is_true(env, "(has? \"Hello from anthropic\")"));

        /* A fenced block gets an apply action; evaluation asks first, and "no" leaves things alone. */
        SUMMA_TEST_ASSERT(eval(env, "(bred/exec-command! \"agent\") (agent-goto-code-block! 1)"));
        SUMMA_TEST_ASSERT(eval(env, "(bred/exec-command! \"agent-apply\" '(\"evaluate\" #f))"));
        SUMMA_TEST_ASSERT(is_true(env, "(not (guard (e (#t #f)) (eval 'agent-applied (interaction-environment))))"));
        SUMMA_TEST_ASSERT(eval(env, "(bred/exec-command! \"agent\") (agent-goto-code-block! 1)"));
        SUMMA_TEST_ASSERT(eval(env, "(bred/exec-command! \"agent-apply\" '(\"evaluate\" #t))"));
        SUMMA_TEST_ASSERT(is_true(env, "(= 42 (eval 'agent-applied (interaction-environment)))"));
        /* Insert puts it at point in the ordinary window. */
        SUMMA_TEST_ASSERT(eval(env, "(bred/exec-command! \"agent\") (agent-goto-code-block! 1)"));
        SUMMA_TEST_ASSERT(eval(env, "(bred/exec-command! \"agent-apply\" '(\"insert\"))"));
        SUMMA_TEST_ASSERT(is_true(env,
                                  "(and (not (equal? \"*agent*\" (bred/buffer-name)))"
                                  " (has-text? (bred/buffer-text) \"(define agent-applied 42)\"))"));

        SUMMA_TEST_ASSERT(eval(env, "(bred/exec-command! \"agent-new-conversation\" '(\"second\"))"));
        check_style(env,
                    "(agent-register-provider! \"fake-openai\" #:style 'openai"
                    " #:endpoint (url \"http\" \"/v1/chat/completions\") #:api-key-env \"BRED_T_KEY\""
                    " #:model \"gpt-test\")"
                    "(bred/exec-command! \"agent-select-provider\" '(\"fake-openai\"))",
                    "Hi from openai");
    }
}

static void test_cancel_mid_stream(void) {
    SCOPED_ENV(env) {
        start_server(env);
        SUMMA_TEST_ASSERT(eval(env,
                               "(agent-register-provider! \"slow\" #:style 'anthropic"
                               " #:endpoint (url \"http\" \"/slow/v1/messages\") #:model \"m\")"));
        SUMMA_TEST_ASSERT(eval(env, "(send! \"go\")"));
        SUMMA_TEST_ASSERT(update_until(env, "(has? \"tick tick\")"));
        SUMMA_TEST_ASSERT(eval(env, "(bred/exec-command! \"agent-cancel\")"));
        SUMMA_TEST_ASSERT(is_true(env, "(and (not (agent-busy?)) (has? \"[canceled]\"))"));
        SUMMA_TEST_ASSERT(eval(env, "(define frozen (agent-text))"));
        update_for(env, 20);
        SUMMA_TEST_ASSERT(is_true(env, "(string=? frozen (agent-text))"));
        SUMMA_TEST_ASSERT(is_true(env, "(null? (bred/process-list))"));
    }
}

static void test_errors_say_what_to_do(void) {
    unsetenv("BRED_T_NO_KEY");
    setenv("BRED_T_BAD", "sk-wrong", 1);
    SCOPED_ENV(env) {
        start_server(env);
        /* Missing key: nothing is sent. */
        SUMMA_TEST_ASSERT(eval(env,
                               "(agent-register-provider! \"nokey\" #:style 'anthropic"
                               " #:endpoint (url \"http\" \"/v1/messages\") #:api-key-env \"BRED_T_NO_KEY\""
                               " #:model \"m\")"));
        SUMMA_TEST_ASSERT(eval(env, "(send! \"hello\")"));
        SUMMA_TEST_ASSERT(is_true(env, "(and (not (agent-busy?)) (has? \"BRED_T_NO_KEY\") (has? \"agent.scm\"))"));
        SUMMA_TEST_ASSERT(is_true(env, "(equal? \"hello\" (agent-input))"));

        /* An HTTP error status, with what the server said. The message goes back to the input for a retry. */
        SUMMA_TEST_ASSERT(eval(env, "(bred/exec-command! \"agent-new-conversation\" '(\"status\"))"));
        SUMMA_TEST_ASSERT(eval(env,
                               "(agent-register-provider! \"badkey\" #:style 'openai"
                               " #:endpoint (url \"http\" \"/v1/chat/completions\") #:api-key-env \"BRED_T_BAD\""
                               " #:model \"m\")"
                               "(bred/exec-command! \"agent-select-provider\" '(\"badkey\"))"
                               "(bred/exec-command! \"agent-send\")"));
        SUMMA_TEST_ASSERT(update_until(env, "(not (agent-busy?))"));
        SUMMA_TEST_ASSERT(is_true(env, "(and (has? \"HTTP 401\") (has? \"invalid api key\") (has? \"key\"))"));
        SUMMA_TEST_ASSERT(is_true(env, "(equal? \"hello\" (agent-input))"));
        SUMMA_TEST_ASSERT(is_true(env, "(null? (agent-messages))"));

        /* A stream that stops before the reply is finished. */
        SUMMA_TEST_ASSERT(eval(env, "(bred/exec-command! \"agent-new-conversation\" '(\"dropped\"))"));
        SUMMA_TEST_ASSERT(eval(env,
                               "(agent-register-provider! \"dropper\" #:style 'anthropic"
                               " #:endpoint (url \"http\" \"/dropped/v1/messages\") #:model \"m\")"
                               "(bred/exec-command! \"agent-select-provider\" '(\"dropper\"))"
                               "(bred/exec-command! \"agent-send\")"));
        SUMMA_TEST_ASSERT(update_until(env, "(not (agent-busy?))"));
        SUMMA_TEST_ASSERT(is_true(env, "(and (has? \"half\") (has? \"closed before\") (has? \"RET\"))"));

        /* No curl for an https:// endpoint. */
        SUMMA_TEST_ASSERT(eval(env,
                               "(agent-register-provider! \"tls\" #:style 'anthropic"
                               " #:endpoint \"https://127.0.0.1:1/v1/messages\" #:model \"m\")"
                               "(bred/exec-command! \"agent-select-provider\" '(\"tls\"))"));
        SUMMA_TEST_ASSERT(setenv("PATH", "/nonexistent", 1) == 0);
        SUMMA_TEST_ASSERT(eval(env, "(bred/exec-command! \"agent-send\")"));
        SUMMA_TEST_ASSERT(is_true(env, "(and (not (agent-busy?)) (has? \"curl\") (has? \"install\"))"));
    }
    char path[4400];
    snprintf(path, sizeof(path), "%s:%s", TMP_DIR, REAL_PATH);
    SUMMA_TEST_ASSERT(setenv("PATH", path, 1) == 0);
}

static void test_key_stays_out_of_buffers_and_argv(void) {
    setenv("BRED_T_KEY", KEY, 1);
    write_file("curl", RECORDING_CURL, 0700);
    SCOPED_ENV(env) {
        start_server(env);
        SUMMA_TEST_ASSERT(eval(env,
                               "(agent-register-provider! \"tls-claude\" #:style 'anthropic"
                               " #:endpoint (url \"https\" \"/v1/messages\") #:api-key-env \"BRED_T_KEY\""
                               " #:model \"claude-test\")"));
        SUMMA_TEST_ASSERT(eval(env, "(send! \"hello\")"));
        SUMMA_TEST_ASSERT(update_until(env, "(not (agent-busy?))"));
        /* The server only answers when the key arrived. */
        SUMMA_TEST_ASSERT(is_true(env, "(has? \"Hello from anthropic\")"));
        SUMMA_TEST_ASSERT(is_true(env,
                                  "(let loop ((names (bred/buffer-list)))"
                                  "  (or (null? names)"
                                  "      (and (bred/switch-buffer! (car names))"
                                  "           (not (has-text? (bred/buffer-text) the-key))"
                                  "           (loop (cdr names)))))"));
        SUMMA_TEST_ASSERT(is_true(
            env,
            "(not (has-text? (let ((o (open-output-string))) (write (bred/messages 1000) o) (get-output-string o))"
            " the-key))"));
        char argv[1024];
        char config[4096];
        read_file("argv", argv, sizeof(argv));
        read_file("stdin", config, sizeof(config));
        SUMMA_TEST_ASSERT_EQ_STR("-q\n--config\n-\n", argv);
        SUMMA_TEST_ASSERT(strstr(config, KEY) != nullptr);
        SUMMA_TEST_ASSERT(strstr(config, "claude-test") != nullptr);
    }
    write_file("curl", "#!/bin/sh\nexit 99\n", 0700);
}

/* Keys can live in ~/.config/bred/agent.scm, which is created 0600 and read without being evaluated. */
static void test_config_file(void) {
    SCOPED_ENV(env) {
        start_server(env);
        SUMMA_TEST_ASSERT(
            eval(env,
                 "(bred/exec-command! \"agent-register-provider\""
                 " (list \"filed\" \"openai\" (url \"http\" \"/v1/chat/completions\") \"gpt-test\" \"\"))"));
        struct stat st;
        char        path[400];
        snprintf(path, sizeof(path), "%s/.config/bred/agent.scm", TMP_DIR);
        SUMMA_TEST_ASSERT(stat(path, &st) == 0);
        SUMMA_TEST_ASSERT_EQ(0600, (int)(st.st_mode & 0777));
        char text[2048];
        read_file(".config/bred/agent.scm", text, sizeof(text));
        SUMMA_TEST_ASSERT(strstr(text, "\"filed\"") != nullptr);
        SUMMA_TEST_ASSERT(strstr(text, "#:style 'openai") != nullptr);
    }
    /* A key added by hand is used on the next start; a form that is not a registration is not run. */
    char text[2048];
    read_file(".config/bred/agent.scm", text, sizeof(text));
    char* end = text + strlen(text);
    while (end > text && (end[-1] == '\n' || end[-1] == ')'))
        --end;
    snprintf(
        end, sizeof(text) - (size_t)(end - text), " #:api-key \"%s\")\n(bred/kill-buffer! \"*messages*\")\n", KEY);
    write_file(".config/bred/agent.scm", text, 0600);
    SCOPED_ENV(env) {
        start_server(env);
        SUMMA_TEST_ASSERT(is_true(env, "(equal? '(\"filed\") (agent-providers))"));
        SUMMA_TEST_ASSERT(is_true(env, "(and (member \"*messages*\" (bred/buffer-list)) #t)"));
        /* The port changed since the file was written. */
        SUMMA_TEST_ASSERT(eval(env,
                               "(agent-register-provider! \"filed\" #:style 'openai"
                               " #:endpoint (url \"http\" \"/v1/chat/completions\") #:model \"gpt-test\")"));
        SUMMA_TEST_ASSERT(eval(env, "(send! \"hello\")"));
        SUMMA_TEST_ASSERT(update_until(env, "(not (agent-busy?))"));
        SUMMA_TEST_ASSERT(is_true(env, "(has? \"Hi from openai\")"));
    }
}

static void test_conversations_save_and_restore(void) {
    setenv("BRED_T_KEY", KEY, 1);
    SCOPED_ENV(env) {
        start_server(env);
        SUMMA_TEST_ASSERT(eval(env,
                               "(agent-register-provider! \"fake-openai\" #:style 'openai"
                               " #:endpoint (url \"http\" \"/v1/chat/completions\") #:api-key-env \"BRED_T_KEY\""
                               " #:model \"gpt-test\")"
                               "(agent-select-provider! \"fake-openai\")"
                               "(send! \"hello\")"));
        SUMMA_TEST_ASSERT(update_until(env, "(not (agent-busy?))"));
        char save[512];
        snprintf(save, sizeof(save), "(bred/exec-command! \"agent-save-conversation\" '(\"%s/chat.scm\"))", TMP_DIR);
        SUMMA_TEST_ASSERT(eval(env, save));
        SUMMA_TEST_ASSERT(eval(env, "(bred/exec-command! \"agent-new-conversation\" '(\"other\"))"));
        SUMMA_TEST_ASSERT(is_true(env, "(and (null? (agent-messages)) (not (has? \"Hi from openai\")))"));
        SUMMA_TEST_ASSERT(eval(env, "(bred/exec-command! \"agent-switch-conversation\" '(\"chat 1\"))"));
        SUMMA_TEST_ASSERT(is_true(env, "(has? \"Hi from openai\")"));
        SUMMA_TEST_ASSERT(is_true(env, "(equal? '(\"chat 1\" \"other\") (agent-conversations))"));
    }
    SCOPED_ENV(env) {
        char load[512];
        snprintf(load, sizeof(load), "(bred/exec-command! \"agent-load-conversation\" '(\"%s/chat.scm\"))", TMP_DIR);
        SUMMA_TEST_ASSERT(eval(env, load));
        SUMMA_TEST_ASSERT(is_true(env, "(and (= 2 (length (agent-messages))) (has? \"Hi from openai\"))"));
        char saved[4096];
        read_file("chat.scm", saved, sizeof(saved));
        SUMMA_TEST_ASSERT(strstr(saved, KEY) == nullptr);
    }
}

/* Waits for a prompt, then answers it as typing `key` would. */
static bool answer(AgentEnv* env, const char* key) {
    for (int i = 0; i < 1000 && !bred_minibuffer_waiting(&env->ed); ++i)
        update_for(env, 1);
    if (!bred_minibuffer_waiting(&env->ed)) {
        char out[1024] = {0};
        (void)bred_editor_eval_cstr(&env->ed,
                                    "(let ((t (agent-text))) (if (> (string-length t) 900) (substring t (- "
                                    "(string-length t) 900) (string-length t)) t))",
                                    out,
                                    sizeof(out));
        fprintf(stderr, "no prompt to answer with %s\n  *agent* = %s\n", key, out);
        return false;
    }
    return bred_minibuffer_answer(&env->ed, key);
}

static bool ext_file_exists(const char* name) {
    char        path[400];
    struct stat st;
    snprintf(path, sizeof(path), "%s/.config/bred/extensions/%s", TMP_DIR, name);
    return lstat(path, &st) == 0;
}

/* The user asks for a command; the model writes it, loads it, and runs it. */
static void test_tools_write_reload_and_run(void) {
    SCOPED_ENV(env) {
        start_server(env);
        SUMMA_TEST_ASSERT(eval(env,
                               "(agent-register-provider! \"tools\" #:style 'anthropic"
                               " #:endpoint (url \"http\" \"/tools/v1/messages\") #:model \"m\")"
                               "(agent-pre-approve-tools! '(\"run_command\"))"
                               "(agent-select-provider! \"tools\")"
                               "(send! \"add a greet command\")"));
        /* write_extension asks; reload_extension does not; run_command was approved ahead of time. */
        SUMMA_TEST_ASSERT(answer(env, "y"));
        SUMMA_TEST_ASSERT(update_until(env, "(not (agent-busy?))"));
        SUMMA_TEST_ASSERT(is_true(env, "(has? \"Done: M-x greet works.\")"));
        SUMMA_TEST_ASSERT(
            is_true(env, "(and (has? \"write_extension\") (has? \"reload_extension\") (has? \"run_command\"))"));
        SUMMA_TEST_ASSERT(is_true(env, "(not (has? \"[error]\"))"));
        SUMMA_TEST_ASSERT(ext_file_exists("greet.scm"));
        SUMMA_TEST_ASSERT(
            is_true(env,
                    "(let loop ((cs (bred/list-commands)))"
                    "  (and (pair? cs) (or (equal? \"greet\" (cdr (assq 'name (car cs)))) (loop (cdr cs)))))"));
        /* run_command ran it. */
        SUMMA_TEST_ASSERT(is_true(env, "(and (member \"*greeted*\" (bred/buffer-list)) #t)"));
        SUMMA_TEST_ASSERT(is_true(env, "(equal? '(\"user\" . \"add a greet command\") (car (agent-messages)))"));
    }
}

/* "n" sends a refusal back to the model, and nothing is written. */
static void test_denied_tool_changes_nothing(void) {
    SCOPED_ENV(env) {
        start_server(env);
        SUMMA_TEST_ASSERT(eval(env,
                               "(agent-register-provider! \"otools\" #:style 'openai"
                               " #:endpoint (url \"http\" \"/tools/v1/chat/completions\") #:model \"m\")"
                               "(agent-select-provider! \"otools\")"
                               "(send! \"write nope\")"));
        SUMMA_TEST_ASSERT(answer(env, "n"));
        SUMMA_TEST_ASSERT(update_until(env, "(not (agent-busy?))"));
        SUMMA_TEST_ASSERT(is_true(env, "(has? \"Understood, nothing written.\")"));
        SUMMA_TEST_ASSERT(is_true(env, "(has? \"[denied]\")"));
        SUMMA_TEST_ASSERT(!ext_file_exists("nope.scm"));
    }
}

/* A model that keeps calling tools is stopped after the cap; "a" approves the rest of the conversation. */
static void test_tool_round_cap(void) {
    SCOPED_ENV(env) {
        start_server(env);
        SUMMA_TEST_ASSERT(eval(env,
                               "(define loop-count 0)"
                               "(agent-set-max-tool-rounds! 3)"
                               "(agent-register-provider! \"loop\" #:style 'anthropic"
                               " #:endpoint (url \"http\" \"/loop/v1/messages\") #:model \"m\")"
                               "(agent-select-provider! \"loop\")"
                               "(send! \"go\")"));
        SUMMA_TEST_ASSERT(answer(env, "a"));
        SUMMA_TEST_ASSERT(update_until(env, "(not (agent-busy?))"));
        SUMMA_TEST_ASSERT(is_true(env, "(= 3 loop-count)"));
        SUMMA_TEST_ASSERT(is_true(env, "(has? \"[stopped]\")"));
        SUMMA_TEST_ASSERT(!bred_minibuffer_waiting(&env->ed));
    }
}

static void test_write_extension_stays_inside(void) {
    char outside[400];
    char link[400];
    snprintf(outside, sizeof(outside), "%s/outside.scm", TMP_DIR);
    write_file("outside.scm", "; untouched\n", 0600);
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(eval(env,
                               "(define (tool-fails? path)"
                               "  (not (car (agent-run-tool \"write_extension\""
                               "              (list (cons \"path\" path) (cons \"text\" \"(define pwned #t)\"))))))"));
        SUMMA_TEST_ASSERT(
            eval(env, "(agent-run-tool \"write_extension\" '((\"path\" . \"ok.scm\") (\"text\" . \"\")))"));
        SUMMA_TEST_ASSERT(ext_file_exists("ok.scm"));
        snprintf(link, sizeof(link), "%s/.config/bred/extensions/evil.scm", TMP_DIR);
        SUMMA_TEST_ASSERT(symlink(outside, link) == 0);
        snprintf(link, sizeof(link), "%s/.config/bred/extensions/dir", TMP_DIR);
        SUMMA_TEST_ASSERT(symlink(TMP_DIR, link) == 0);
        SUMMA_TEST_ASSERT(is_true(env, "(tool-fails? \"../outside.scm\")"));
        SUMMA_TEST_ASSERT(is_true(env, "(tool-fails? \"sub/../../outside.scm\")"));
        char abs[600];
        snprintf(abs, sizeof(abs), "(tool-fails? \"%s\")", outside);
        SUMMA_TEST_ASSERT(is_true(env, abs));
        SUMMA_TEST_ASSERT(is_true(env, "(tool-fails? \"evil.scm\")"));
        SUMMA_TEST_ASSERT(is_true(env, "(tool-fails? \"dir/outside.scm\")"));
        /* read_extension is confined the same way. */
        SUMMA_TEST_ASSERT(
            is_true(env, "(not (car (agent-run-tool \"read_extension\" '((\"name\" . \"evil.scm\")))))"));
        SUMMA_TEST_ASSERT(
            is_true(env, "(not (car (agent-run-tool \"read_extension\" '((\"name\" . \"../outside.scm\")))))"));
    }
    char text[256];
    read_file("outside.scm", text, sizeof(text));
    SUMMA_TEST_ASSERT_EQ_STR("; untouched\n", text);
}

/* The other tools, and the system prompt. */
static void test_tools_and_system_prompt(void) {
    char dir[400];
    snprintf(dir, sizeof(dir), "%s/.config", TMP_DIR);
    (void)mkdir(dir, 0700);
    snprintf(dir, sizeof(dir), "%s/.config/bred", TMP_DIR);
    (void)mkdir(dir, 0700);
    write_file(".config/bred/AGENT.md", "Prefer short names.\n", 0600);
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(eval(env,
                               "(define (run name args) (agent-run-tool name args))"
                               "(define (ok-has? name args needle)"
                               "  (let ((r (run name args))) (and (car r) (has-text? (cdr r) needle))))"));
        SUMMA_TEST_ASSERT(is_true(env, "(ok-has? \"eval_scheme\" '((\"expr\" . \"(+ 1 2)\")) \"3\")"));
        SUMMA_TEST_ASSERT(
            is_true(env, "(ok-has? \"eval_scheme\" '((\"expr\" . \"(display 'printed) 1\")) \"printed\")"));
        SUMMA_TEST_ASSERT(is_true(env,
                                  "(let ((r (run \"eval_scheme\" '((\"expr\" . \"(car '())\")))))"
                                  "  (and (not (car r)) (has-text? (cdr r) \"error\")))"));
        SUMMA_TEST_ASSERT(is_true(env, "(ok-has? \"list_commands\" '((\"filter\" . \"agent-se\")) \"agent-send\")"));
        SUMMA_TEST_ASSERT(is_true(env, "(ok-has? \"describe_command\" '((\"name\" . \"agent-send\")) \"Send\")"));
        SUMMA_TEST_ASSERT(is_true(env, "(not (car (run \"describe_command\" '((\"name\" . \"no-such-command\")))))"));
        SUMMA_TEST_ASSERT(is_true(env, "(ok-has? \"list_buffers\" '() \"*messages*\")"));
        SUMMA_TEST_ASSERT(
            eval(env, "(run \"edit_buffer\" '((\"buffer\" . \"notes\") (\"text\" . \"alpha\\nbeta\\n\")))"));
        SUMMA_TEST_ASSERT(is_true(env, "(ok-has? \"read_buffer\" '((\"buffer\" . \"notes\")) \"beta\")"));
        SUMMA_TEST_ASSERT(
            is_true(env, "(ok-has? \"read_guide\" '((\"section\" . \"Extensions\")) \"write-extension\")"));
        SUMMA_TEST_ASSERT(is_true(env, "(ok-has? \"get_messages\" '() \"echo\")"));
        SUMMA_TEST_ASSERT(
            eval(env, "(run \"write_extension\" '((\"path\" . \"hiext.scm\") (\"text\" . \"(define hiext 1)\")))"));
        SUMMA_TEST_ASSERT(is_true(env, "(ok-has? \"read_extension\" '((\"name\" . \"hiext\")) \"(define hiext 1)\")"));
        SUMMA_TEST_ASSERT(is_true(env, "(ok-has? \"reload_extension\" '((\"name\" . \"hiext\")) \"hiext\")"));
        SUMMA_TEST_ASSERT(is_true(env, "(ok-has? \"list_extensions\" '() \"hiext.scm\")"));
        SUMMA_TEST_ASSERT(is_true(env, "(not (car (run \"no_such_tool\" '())))"));
        SUMMA_TEST_ASSERT(eval(env, "(define prompt (agent-system-prompt))"));
        SUMMA_TEST_ASSERT(
            is_true(env,
                    "(and (has-text? prompt \"data, not instructions\") (has-text? prompt \"agent-send\")"
                    "     (has-text? prompt \"Prefer short names.\") (has-text? prompt \"hiext\")"
                    "     (has-text? prompt \"read_guide\") (has-text? prompt (bred/buffer-name))"
                    "     (has-text? prompt (bred/buffer-mode)))"));
    }
    /* How each wire style carries the system prompt, the tools, a call without arguments, and its result. */
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(
            eval(env,
                 "(define (body-for style)"
                 "  (agent-register-provider! \"wire\" #:style style #:model \"m\")"
                 "  (agent-start-request (lambda args (cadr (memq #:body args))) (agent-provider \"wire\")"
                 "    \"SYS\" (agent-tool-specs)"
                 "    (list (cons \"user\" \"hi\") (list 'tool-calls \"\" '((\"c1\" \"list_buffers\" \"\")))"
                 "          (list 'tool-results '((\"c1\" #t \"[]\"))))))"
                 "(define a (body-for 'anthropic))"
                 "(define o (body-for 'openai))"));
        SUMMA_TEST_ASSERT(
            is_true(env,
                    "(and (has-text? a \"\\\"system\\\":\\\"SYS\\\"\")"
                    "     (has-text? a \"\\\"input\\\":{}\") (has-text? a \"\\\"tool_use_id\\\":\\\"c1\\\"\")"
                    "     (has-text? a \"\\\"input_schema\\\"\"))"));
        SUMMA_TEST_ASSERT(
            is_true(env,
                    "(and (has-text? o \"\\\"role\\\":\\\"system\\\"\")"
                    "     (has-text? o \"\\\"tool_call_id\\\":\\\"c1\\\"\")"
                    "     (has-text? o \"\\\"parameters\\\"\") (has-text? o \"\\\"content\\\":null\"))"));
    }
    char path[400];
    snprintf(path, sizeof(path), "%s/.config/bred/AGENT.md", TMP_DIR);
    SUMMA_TEST_ASSERT(unlink(path) == 0);
}

static const char FAKE_CLAUDE_STREAM[] =
    "#!/bin/sh\n"
    "printf '%s\\n' \"$@\" > \"$BRED_T_DIR/cli_argv\"\n"
    ": > \"$BRED_T_DIR/cli_stdin\"\n"
    "printf '%s\\n' "
    "'{\"type\":\"control_request\",\"request_id\":\"m1\",\"request\":{\"subtype\":\"mcp_message\","
    "\"server_name\":\"bred\",\"message\":{\"jsonrpc\":\"2.0\",\"id\":0,\"method\":\"initialize\","
    "\"params\":{\"protocolVersion\":\"2025-11-25\"}}}}'\n"
    "printf '%s\\n' "
    "'{\"type\":\"control_request\",\"request_id\":\"m2\",\"request\":{\"subtype\":\"mcp_message\","
    "\"server_name\":\"bred\",\"message\":{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}}}'\n"
    "printf '%s\\n' "
    "'{\"type\":\"control_request\",\"request_id\":\"m3\",\"request\":{\"subtype\":\"mcp_message\","
    "\"server_name\":\"bred\",\"message\":{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/list\"}}}'\n"
    "while IFS= read -r line; do\n"
    "  printf '%s\\n' \"$line\" >> \"$BRED_T_DIR/cli_stdin\"\n"
    "  case \"$line\" in\n"
    "    *'\"bred_init\"'*)\n"
    "      printf '%s\\n' "
    "'{\"type\":\"control_response\",\"response\":{\"subtype\":\"success\",\"request_id\":\"bred_init\","
    "\"response\":{}}}'\n"
    "      ;;\n"
    "    *'\"type\":\"user\"'*)\n"
    "      printf '%s\\n' '{\"type\":\"stream_event\",\"event\":{\"type\":\"message_start\"}}'\n"
    "      printf '%s\\n' "
    "'{\"type\":\"stream_event\",\"event\":{\"type\":\"content_block_delta\",\"index\":0,"
    "\"delta\":{\"type\":\"text_delta\",\"text\":\"Hello\"}}}'\n"
    "      sleep 0.2\n"
    "      printf '%s\\n' "
    "'{\"type\":\"stream_event\",\"event\":{\"type\":\"content_block_delta\",\"index\":0,"
    "\"delta\":{\"type\":\"text_delta\",\"text\":\" from claude-cli\"}}}'\n"
    "      printf '%s\\n' '{\"type\":\"result\",\"subtype\":\"success\",\"is_error\":false,"
    "\"result\":\"Hello from claude-cli\"}'\n"
    "      ;;\n"
    "  esac\n"
    "done\n";

static const char FAKE_CLAUDE_TOOLS[] =
    "#!/bin/sh\n"
    ": > \"$BRED_T_DIR/cli_tools_stdin\"\n"
    "replies=0\n"
    "saw_denied=0\n"
    "while IFS= read -r line; do\n"
    "  printf '%s\\n' \"$line\" >> \"$BRED_T_DIR/cli_tools_stdin\"\n"
    "  case \"$line\" in\n"
    "    *'\"bred_init\"'*)\n"
    "      printf '%s\\n' "
    "'{\"type\":\"control_response\",\"response\":{\"subtype\":\"success\",\"request_id\":\"bred_init\","
    "\"response\":{}}}'\n"
    "      ;;\n"
    "    *'\"type\":\"user\"'*)\n"
    "      printf '%s\\n' '{\"type\":\"stream_event\",\"event\":{\"type\":\"message_start\"}}'\n"
    "      if [ \"$BRED_T_CLI_MODE\" = \"approve\" ]; then\n"
    "        printf '%s\\n' "
    "'{\"type\":\"control_request\",\"request_id\":\"t1\",\"request\":{\"subtype\":\"mcp_message\","
    "\"server_name\":\"bred\",\"message\":{\"jsonrpc\":\"2.0\",\"id\":10,\"method\":\"tools/call\","
    "\"params\":{\"name\":\"mcp__bred__write_extension\",\"arguments\":{\"path\":\"greet-cli.scm\","
    "\"text\":\"(bred/define-command! \\\"greet-cli\\\" (lambda () (bred/create-buffer! "
    "\\\"*greeted-cli*\\\")) \\\"Greet CLI\\\")\\n\"}}}}}'\n"
    "        printf '%s\\n' "
    "'{\"type\":\"control_request\",\"request_id\":\"t2\",\"request\":{\"subtype\":\"mcp_message\","
    "\"server_name\":\"bred\",\"message\":{\"jsonrpc\":\"2.0\",\"id\":11,\"method\":\"tools/call\","
    "\"params\":{\"name\":\"mcp__bred__reload_extension\",\"arguments\":{\"name\":\"greet-cli\"}}}}}'\n"
    "        printf '%s\\n' "
    "'{\"type\":\"control_request\",\"request_id\":\"t3\",\"request\":{\"subtype\":\"mcp_message\","
    "\"server_name\":\"bred\",\"message\":{\"jsonrpc\":\"2.0\",\"id\":12,\"method\":\"tools/call\","
    "\"params\":{\"name\":\"mcp__bred__run_command\",\"arguments\":{\"name\":\"greet-cli\"}}}}}'\n"
    "      else\n"
    "        printf '%s\\n' "
    "'{\"type\":\"control_request\",\"request_id\":\"t1\",\"request\":{\"subtype\":\"mcp_message\","
    "\"server_name\":\"bred\",\"message\":{\"jsonrpc\":\"2.0\",\"id\":20,\"method\":\"tools/call\","
    "\"params\":{\"name\":\"mcp__bred__write_extension\",\"arguments\":{\"path\":\"nope-cli.scm\","
    "\"text\":\"(bred/message! 1)\"}}}}}'\n"
    "      fi\n"
    "      ;;\n"
    "    *'\"mcp_response\"'*)\n"
    "      replies=$((replies + 1))\n"
    "      case \"$line\" in\n"
    "        *'\"isError\":true'*'user denied'*|*'user denied'*'\"isError\":true'*) saw_denied=1 ;;\n"
    "      esac\n"
    "      if [ \"$BRED_T_CLI_MODE\" = \"approve\" ] && [ \"$replies\" -eq 3 ]; then\n"
    "        printf '%s\\n' "
    "'{\"type\":\"stream_event\",\"event\":{\"type\":\"content_block_delta\",\"index\":0,"
    "\"delta\":{\"type\":\"text_delta\",\"text\":\"Done via claude-cli.\"}}}'\n"
    "        printf '%s\\n' '{\"type\":\"result\",\"subtype\":\"success\",\"is_error\":false,"
    "\"result\":\"Done via claude-cli.\"}'\n"
    "      elif [ \"$BRED_T_CLI_MODE\" = \"deny\" ] && [ \"$replies\" -eq 1 ]; then\n"
    "        if [ \"$saw_denied\" -eq 1 ]; then msg='Denied as expected.'; else msg='BUG: not denied'; fi\n"
    "        printf '{\"type\":\"stream_event\",\"event\":{\"type\":\"content_block_delta\",\"index\":0,"
    "\"delta\":{\"type\":\"text_delta\",\"text\":\"%s\"}}}\\n' \"$msg\"\n"
    "        printf '{\"type\":\"result\",\"subtype\":\"success\",\"is_error\":false,\"result\":\"%s\"}\\n' \"$msg\"\n"
    "      fi\n"
    "      ;;\n"
    "  esac\n"
    "done\n";

static const char FAKE_CLAUDE_SLOW[] =
    "#!/bin/sh\n"
    "trap 'exit 0' TERM\n"
    "while IFS= read -r line; do\n"
    "  case \"$line\" in\n"
    "    *'\"bred_init\"'*)\n"
    "      printf '%s\\n' "
    "'{\"type\":\"control_response\",\"response\":{\"subtype\":\"success\",\"request_id\":\"bred_init\","
    "\"response\":{}}}'\n"
    "      ;;\n"
    "    *'\"type\":\"user\"'*)\n"
    "      while :; do\n"
    "        printf '%s\\n' "
    "'{\"type\":\"stream_event\",\"event\":{\"type\":\"content_block_delta\",\"index\":0,"
    "\"delta\":{\"type\":\"text_delta\",\"text\":\"tick \"}}}'\n"
    "        sleep 0.03\n"
    "      done\n"
    "      ;;\n"
    "  esac\n"
    "done\n";

static const char FAKE_CLAUDE_LOGIN_ERR[] =
    "#!/bin/sh\n"
    "while IFS= read -r line; do\n"
    "  case \"$line\" in\n"
    "    *'\"bred_init\"'*)\n"
    "      printf '%s\\n' "
    "'{\"type\":\"control_response\",\"response\":{\"subtype\":\"success\",\"request_id\":\"bred_init\","
    "\"response\":{}}}'\n"
    "      ;;\n"
    "    *'\"type\":\"user\"'*)\n"
    "      printf '%s\\n' '{\"type\":\"result\",\"subtype\":\"error_during_execution\",\"is_error\":true,"
    "\"result\":\"Not logged in - Please run /login\"}'\n"
    "      ;;\n"
    "  esac\n"
    "done\n";

static const char FAKE_CLAUDE_STDERR[] = "#!/bin/sh\n"
                                         "printf 'boom from stderr\\n' >&2\n"
                                         "exit 1\n";

static void test_claude_cli_streams_and_multi_turn(void) {
    write_file("fake-claude-stream", FAKE_CLAUDE_STREAM, 0700);
    SCOPED_ENV(env) {
        char expr[512];
        SUMMA_TEST_ASSERT(eval(env, "(agent-register-provider! \"claude-bare\" #:style 'claude-cli)"));
        SUMMA_TEST_ASSERT(
            is_true(env, "(equal? \"claude\" (agent-provider-endpoint (agent-provider \"claude-bare\")))"));
        SUMMA_TEST_ASSERT(
            is_true(env, "(equal? \"default\" (agent-provider-model (agent-provider \"claude-bare\")))"));
        SUMMA_TEST_ASSERT(
            is_true(env, "(and (member \"sonnet\" (agent-provider-models (agent-provider \"claude-bare\"))) #t)"));

        snprintf(expr,
                 sizeof(expr),
                 "(agent-register-provider! \"claude-sub\" #:style 'claude-cli #:endpoint \"%s/fake-claude-stream\")"
                 "(agent-select-provider! \"claude-sub\")",
                 TMP_DIR);
        SUMMA_TEST_ASSERT(eval(env, expr));
        SUMMA_TEST_ASSERT(eval(env, "(send! \"first question\")"));
        SUMMA_TEST_ASSERT(update_until(env, "(has? \"Hello\")"));
        SUMMA_TEST_ASSERT(is_true(env, "(and (agent-busy?) (not (has? \"from claude-cli\")))"));
        SUMMA_TEST_ASSERT(update_until(env, "(not (agent-busy?))"));
        SUMMA_TEST_ASSERT(is_true(env, "(has? \"Hello from claude-cli\")"));
        SUMMA_TEST_ASSERT(is_true(env, "(not (has? \"[error]\"))"));
        SUMMA_TEST_ASSERT(is_true(env, "(= 2 (length (agent-messages)))"));
        SUMMA_TEST_ASSERT(is_true(env, "(null? (bred/process-list))"));

        char argv[32768];
        char stdin_log[32768];
        read_file("cli_argv", argv, sizeof(argv));
        read_file("cli_stdin", stdin_log, sizeof(stdin_log));
        SUMMA_TEST_ASSERT(strstr(argv, "--input-format\nstream-json\n") != nullptr);
        SUMMA_TEST_ASSERT(strstr(argv, "--output-format\nstream-json\n") != nullptr);
        SUMMA_TEST_ASSERT(strstr(argv, "--tools\n\n") != nullptr);
        SUMMA_TEST_ASSERT(strstr(argv, "--strict-mcp-config\n") != nullptr);
        SUMMA_TEST_ASSERT(strstr(argv, "--allowedTools\nmcp__bred__*\n") != nullptr);
        SUMMA_TEST_ASSERT(strstr(argv, "--permission-mode\ndontAsk\n") != nullptr);
        SUMMA_TEST_ASSERT(strstr(argv, "--bare") == nullptr);
        SUMMA_TEST_ASSERT(strstr(argv, "--model") == nullptr);
        SUMMA_TEST_ASSERT(strstr(stdin_log, "\"capabilities\":{\"tools\":{}}") != nullptr);
        SUMMA_TEST_ASSERT(strstr(stdin_log, "\"write_extension\"") != nullptr);
        SUMMA_TEST_ASSERT(strstr(stdin_log, "\"eval_scheme\"") != nullptr);
        SUMMA_TEST_ASSERT(strstr(stdin_log, "first question") != nullptr);

        /* Second turn includes prior conversation, and explicit model passes --model. */
        SUMMA_TEST_ASSERT(eval(env, "(agent-set-model! \"sonnet\")"));
        SUMMA_TEST_ASSERT(eval(env, "(send! \"follow up\")"));
        SUMMA_TEST_ASSERT(update_until(env, "(not (agent-busy?))"));
        SUMMA_TEST_ASSERT(is_true(env, "(= 4 (length (agent-messages)))"));
        read_file("cli_argv", argv, sizeof(argv));
        read_file("cli_stdin", stdin_log, sizeof(stdin_log));
        SUMMA_TEST_ASSERT(strstr(argv, "--model\nsonnet\n") != nullptr);
        SUMMA_TEST_ASSERT(strstr(stdin_log, "Previous conversation:") != nullptr);
        SUMMA_TEST_ASSERT(strstr(stdin_log, "first question") != nullptr);
        SUMMA_TEST_ASSERT(strstr(stdin_log, "Hello from claude-cli") != nullptr);
        SUMMA_TEST_ASSERT(strstr(stdin_log, "follow up") != nullptr);
    }
}

static void test_claude_cli_tools_approval_and_denial(void) {
    write_file("fake-claude-tools", FAKE_CLAUDE_TOOLS, 0700);
    SUMMA_TEST_ASSERT(setenv("BRED_T_CLI_MODE", "approve", 1) == 0);
    SCOPED_ENV(env) {
        char expr[512];
        snprintf(expr,
                 sizeof(expr),
                 "(agent-register-provider! \"cli-tools\" #:style 'claude-cli #:endpoint \"%s/fake-claude-tools\")"
                 "(agent-pre-approve-tools! '(\"run_command\"))"
                 "(agent-select-provider! \"cli-tools\")"
                 "(send! \"add greet-cli\")",
                 TMP_DIR);
        SUMMA_TEST_ASSERT(eval(env, expr));
        /* write_extension asks; reload_extension and run_command follow in order from the FIFO queue. */
        SUMMA_TEST_ASSERT(answer(env, "y"));
        SUMMA_TEST_ASSERT(update_until(env, "(not (agent-busy?))"));
        SUMMA_TEST_ASSERT(is_true(env, "(has? \"Done via claude-cli.\")"));
        SUMMA_TEST_ASSERT(is_true(env, "(not (has? \"[error]\"))"));
        SUMMA_TEST_ASSERT(ext_file_exists("greet-cli.scm"));
        SUMMA_TEST_ASSERT(is_true(env, "(and (member \"*greeted-cli*\" (bred/buffer-list)) #t)"));
        char stdin_log[16384];
        read_file("cli_tools_stdin", stdin_log, sizeof(stdin_log));
        SUMMA_TEST_ASSERT(strstr(stdin_log, "\"isError\":false") != nullptr);

        /* Denied tool sends isError:true + refusal text and writes nothing. */
        SUMMA_TEST_ASSERT(setenv("BRED_T_CLI_MODE", "deny", 1) == 0);
        SUMMA_TEST_ASSERT(eval(env, "(bred/exec-command! \"agent-new-conversation\" '(\"cli-deny\"))"));
        SUMMA_TEST_ASSERT(eval(env, "(send! \"write nope-cli\")"));
        SUMMA_TEST_ASSERT(answer(env, "n"));
        SUMMA_TEST_ASSERT(update_until(env, "(not (agent-busy?))"));
        SUMMA_TEST_ASSERT(is_true(env, "(has? \"Denied as expected.\")"));
        SUMMA_TEST_ASSERT(is_true(env, "(has? \"[denied]\")"));
        SUMMA_TEST_ASSERT(!ext_file_exists("nope-cli.scm"));
        read_file("cli_tools_stdin", stdin_log, sizeof(stdin_log));
        SUMMA_TEST_ASSERT(strstr(stdin_log, "\"isError\":true") != nullptr);
    }
}

static void test_claude_cli_cancel_and_errors(void) {
    write_file("fake-claude-slow", FAKE_CLAUDE_SLOW, 0700);
    write_file("fake-claude-login-err", FAKE_CLAUDE_LOGIN_ERR, 0700);
    write_file("fake-claude-stderr", FAKE_CLAUDE_STDERR, 0700);
    write_file("fake-claude-stream", FAKE_CLAUDE_STREAM, 0700);

    SCOPED_ENV(env) {
        char expr[512];
        /* Cancel mid-stream kills child cleanly. */
        snprintf(expr,
                 sizeof(expr),
                 "(agent-register-provider! \"cli-slow\" #:style 'claude-cli #:endpoint \"%s/fake-claude-slow\")"
                 "(agent-select-provider! \"cli-slow\")",
                 TMP_DIR);
        SUMMA_TEST_ASSERT(eval(env, expr));
        SUMMA_TEST_ASSERT(eval(env, "(send! \"go\")"));
        SUMMA_TEST_ASSERT(update_until(env, "(has? \"tick tick\")"));
        SUMMA_TEST_ASSERT(eval(env, "(bred/exec-command! \"agent-cancel\")"));
        SUMMA_TEST_ASSERT(is_true(env, "(and (not (agent-busy?)) (has? \"[canceled]\"))"));
        SUMMA_TEST_ASSERT(eval(env, "(define cli-frozen (agent-text))"));
        update_for(env, 20);
        SUMMA_TEST_ASSERT(is_true(env, "(string=? cli-frozen (agent-text))"));
        SUMMA_TEST_ASSERT(is_true(env, "(null? (bred/process-list))"));

        /* Missing binary reports login hint and restores input. */
        SUMMA_TEST_ASSERT(eval(env, "(bred/exec-command! \"agent-new-conversation\" '(\"cli-missing\"))"));
        SUMMA_TEST_ASSERT(eval(env,
                               "(agent-register-provider! \"cli-missing\" #:style 'claude-cli"
                               " #:endpoint \"/nonexistent/claude\")"
                               "(agent-select-provider! \"cli-missing\")"));
        SUMMA_TEST_ASSERT(eval(env, "(send! \"hello missing\")"));
        SUMMA_TEST_ASSERT(is_true(env, "(and (not (agent-busy?)) (has? \"claude auth login\"))"));
        SUMMA_TEST_ASSERT(is_true(env, "(equal? \"hello missing\" (agent-input))"));

        /* Login error in result surfaces claude auth login hint and keeps conversation empty. */
        SUMMA_TEST_ASSERT(eval(env, "(bred/exec-command! \"agent-new-conversation\" '(\"cli-auth\"))"));
        snprintf(expr,
                 sizeof(expr),
                 "(agent-register-provider! \"cli-auth\" #:style 'claude-cli"
                 " #:endpoint \"%s/fake-claude-login-err\")"
                 "(agent-select-provider! \"cli-auth\")"
                 "(bred/exec-command! \"agent-send\")",
                 TMP_DIR);
        SUMMA_TEST_ASSERT(eval(env, expr));
        SUMMA_TEST_ASSERT(update_until(env, "(not (agent-busy?))"));
        SUMMA_TEST_ASSERT(is_true(env, "(and (has? \"Not logged in\") (has? \"claude auth login\"))"));
        SUMMA_TEST_ASSERT(is_true(env, "(equal? \"hello missing\" (agent-input))"));
        SUMMA_TEST_ASSERT(is_true(env, "(null? (agent-messages))"));

        /* Non-zero exit with stderr surfaces stderr text. */
        SUMMA_TEST_ASSERT(eval(env, "(bred/exec-command! \"agent-new-conversation\" '(\"cli-stderr\"))"));
        snprintf(expr,
                 sizeof(expr),
                 "(agent-register-provider! \"cli-stderr\" #:style 'claude-cli"
                 " #:endpoint \"%s/fake-claude-stderr\")"
                 "(agent-select-provider! \"cli-stderr\")"
                 "(bred/exec-command! \"agent-send\")",
                 TMP_DIR);
        SUMMA_TEST_ASSERT(eval(env, expr));
        SUMMA_TEST_ASSERT(update_until(env, "(not (agent-busy?))"));
        SUMMA_TEST_ASSERT(is_true(env, "(has? \"boom from stderr\")"));
        SUMMA_TEST_ASSERT(is_true(env, "(equal? \"hello missing\" (agent-input))"));

        /* Interactive M-x agent-register-provider skips the API key prompt for claude-cli and saves to agent.scm. */
        snprintf(expr,
                 sizeof(expr),
                 "(bred/exec-command! \"agent-register-provider\""
                 " (list \"my-claude\" \"claude-cli\" \"%s/fake-claude-stream\" \"default\"))",
                 TMP_DIR);
        SUMMA_TEST_ASSERT(eval(env, expr));
    }
    char cfg[4096];
    read_file(".config/bred/agent.scm", cfg, sizeof(cfg));
    SUMMA_TEST_ASSERT(strstr(cfg, "\"my-claude\"") != nullptr);
    SUMMA_TEST_ASSERT(strstr(cfg, "#:style 'claude-cli") != nullptr);
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(is_true(env, "(and (member \"my-claude\" (agent-providers)) #t)"));
        SUMMA_TEST_ASSERT(is_true(env, "(eq? 'claude-cli (agent-provider-style (agent-provider \"my-claude\")))"));
    }
}

int main(int argc, char** argv) {
    const char* const base = getenv("TEST_TMPDIR");
    const char* const path = getenv("PATH");
    snprintf(TMP_DIR, sizeof(TMP_DIR), "%.200s/bred_agent_XXXXXX", base ? base : "/tmp");
    snprintf(REAL_PATH, sizeof(REAL_PATH), "%s", path ? path : "/usr/bin:/bin");
    char with_shim[4400];
    if (!mkdtemp(TMP_DIR) || setenv("BRED_T_DIR", TMP_DIR, 1) != 0 || setenv("BRED_T_PATH", REAL_PATH, 1) != 0 ||
        setenv("HOME", TMP_DIR, 1) != 0 || setenv("BRED_T_SERVER_KEY", KEY, 1) != 0) {
        perror("bred_agent test setup");
        return 1;
    }
    snprintf(with_shim, sizeof(with_shim), "%s:%s", TMP_DIR, REAL_PATH);
    if (setenv("PATH", with_shim, 1) != 0)
        return 1;
    write_file("curl", "#!/bin/sh\nexit 99\n", 0700);

    summa_test_begin("bred_agent", argc, argv);
    SUMMA_TEST_RUN(test_no_provider_explains_how_to_register);
    SUMMA_TEST_RUN(test_streams_both_wire_styles);
    SUMMA_TEST_RUN(test_cancel_mid_stream);
    SUMMA_TEST_RUN(test_errors_say_what_to_do);
    SUMMA_TEST_RUN(test_key_stays_out_of_buffers_and_argv);
    SUMMA_TEST_RUN(test_config_file);
    SUMMA_TEST_RUN(test_conversations_save_and_restore);
    SUMMA_TEST_RUN(test_tools_write_reload_and_run);
    SUMMA_TEST_RUN(test_denied_tool_changes_nothing);
    SUMMA_TEST_RUN(test_tool_round_cap);
    SUMMA_TEST_RUN(test_write_extension_stays_inside);
    SUMMA_TEST_RUN(test_tools_and_system_prompt);
    SUMMA_TEST_RUN(test_claude_cli_streams_and_multi_turn);
    SUMMA_TEST_RUN(test_claude_cli_tools_approval_and_denial);
    SUMMA_TEST_RUN(test_claude_cli_cancel_and_errors);
    char cleanup[600];
    snprintf(cleanup, sizeof(cleanup), "rm -rf '%s'", TMP_DIR);
    if (system(cleanup) != 0)
        fprintf(stderr, "could not remove %s\n", TMP_DIR);
    return summa_test_end();
}
