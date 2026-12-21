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
                           "(import (agent provider) (agent window) (scheme char))"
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
             "(define c-rest (chunk \" from openai\"))"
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
    char cleanup[600];
    snprintf(cleanup, sizeof(cleanup), "rm -rf '%s'", TMP_DIR);
    if (system(cleanup) != 0)
        fprintf(stderr, "could not remove %s\n", TMP_DIR);
    return summa_test_end();
}
