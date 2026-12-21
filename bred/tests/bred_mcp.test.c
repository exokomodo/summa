#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _POSIX_C_SOURCE 200809L
#define SUMMA_TEST_IMPLEMENTATION
#include <bred/bred_dbg.h>
#include <bred/bred_editor.h>
#include <bred/bred_kernel.h>
#include <komodo/km_mcp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/json/json.h>
#include <summa/test/test.h>
#include <time.h>
#include <unistd.h>

enum {
    RESPONSE_CAP = 262144
};

/* ── Harness: a Bred kernel behind an MCP server, driven through JSON-RPC ── */

typedef struct {
    void*       kernel;
    BredEditor* ed;
    KmMcpServer srv;
    char        response[RESPONSE_CAP];
} McpEnv;

typedef McpEnv* McpEnvPtr;

static McpEnvPtr mcp_env_make(void) {
    McpEnvPtr env = calloc(1u, sizeof(*env));
    SUMMA_TEST_ASSERT(env != nullptr);
    if (!env)
        return nullptr;
    env->kernel = bred_kernel_vtable()->create(nullptr, nullptr);
    env->ed     = bred_kernel_editor(env->kernel);
    km_mcp_init(&env->srv, nullptr, nullptr);
    bred_kernel_register_mcp(&env->srv, env->kernel, "bred");
    return env;
}

static void mcp_env_free(McpEnvPtr env) {
    if (!env)
        return;
    bred_kernel_vtable()->destroy(env->kernel);
    free(env);
}

#define SCOPED_MCP(var) SUMMA_TEST_SCOPED_VALUE(McpEnvPtr, var, mcp_env_make(), mcp_env_free)

typedef struct {
    bool           rpc_ok; /* a tool answered, as opposed to a JSON-RPC error */
    bool           is_error;
    char*          text;
    SummaJsonValue json; /* `text` parsed, or null when it is not JSON */
} McpReply;

static McpReply mcp_call(McpEnvPtr env, const char* tool, const char* args_json) {
    McpReply reply = {.json = summa_json_null()};
    char     line[4096];
    snprintf(line,
             sizeof(line),
             "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{\"name\":\"%s\",\"arguments\":%s}}",
             tool,
             args_json);
    SUMMA_TEST_ASSERT(km_mcp_handle_line(&env->srv, line, env->response, sizeof(env->response)));
    SummaJsonResult       parsed  = summa_json_parse_cstr(env->response);
    const SummaJsonValue* result  = summa_json_object_get(&parsed.value, "result");
    const SummaJsonValue* content = result ? summa_json_object_get(result, "content") : nullptr;
    const SummaJsonValue* item    = content ? summa_json_array_get(content, 0u) : nullptr;
    if (item) {
        reply.rpc_ok            = true;
        reply.is_error          = summa_json_object_get(result, "isError")->as.boolean;
        const char*  text       = summa_json_object_get(item, "text")->as.string.data;
        const size_t len        = strlen(text);
        reply.text              = malloc(len + 1u);
        SummaJsonResult payload = summa_json_parse_cstr(text);
        reply.json              = payload.value;
        if (reply.text)
            memcpy(reply.text, text, len + 1u);
    }
    summa_json_free(&parsed.value);
    return reply;
}

static void mcp_reply_free(McpReply reply) {
    free(reply.text);
    summa_json_free(&reply.json);
}

#define SCOPED_CALL(var, env, tool, args) \
    SUMMA_TEST_SCOPED_VALUE(McpReply, var, mcp_call(env, tool, args), mcp_reply_free)

static const char* reply_str(const McpReply* reply, const char* key) {
    const SummaJsonValue* v = summa_json_object_get(&reply->json, key);
    return v && v->type == SUMMA_JSON_STRING ? v->as.string.data : "(missing)";
}

static int reply_int(const McpReply* reply, const char* key) {
    const SummaJsonValue* v = summa_json_object_get(&reply->json, key);
    return v && v->type == SUMMA_JSON_NUMBER ? (int)v->as.number : -1;
}

/* Runs a Scheme expression through bred/eval_scheme and compares or searches its printed result. */
static bool eval_has(McpEnvPtr env, const char* expr, const char* expected) {
    char args[1024];
    snprintf(args, sizeof(args), "{\"expr\":\"%s\"}", expr);
    bool ok = false;
    SCOPED_CALL(r, env, "bred/eval_scheme", args) {
        ok = !r.is_error && r.text && strstr(r.text, expected) != nullptr;
        if (!ok)
            fprintf(stderr, "eval %s => %s (wanted %s)\n", expr, r.text ? r.text : "(null)", expected);
    }
    return ok;
}

static void set_text(McpEnvPtr env, const char* escaped_text) {
    char args[1024];
    snprintf(args, sizeof(args), "{\"buffer\":\"work\",\"text\":\"%s\"}", escaped_text);
    SCOPED_CALL(r, env, "bred/set_text", args)
    SUMMA_TEST_ASSERT(!r.is_error);
}

static const SummaJsonValue* find_command(const McpReply* reply, const char* name) {
    const SummaJsonValue* cmds = summa_json_object_get(&reply->json, "commands");
    for (size_t i = 0; cmds && i < summa_json_array_len(cmds); ++i) {
        const SummaJsonValue* cmd = summa_json_array_get(cmds, i);
        if (strcmp(summa_json_object_get(cmd, "name")->as.string.data, name) == 0)
            return cmd;
    }
    return nullptr;
}

static size_t command_count(const McpReply* reply) {
    const SummaJsonValue* cmds = summa_json_object_get(&reply->json, "commands");
    return cmds ? summa_json_array_len(cmds) : 0u;
}

/* ── tools/list ─────────────────────────────────────────────────────────── */

/* Runs the shipped binary, so tools added by main.c count too. */
static void test_mcp_binary_lists_at_most_fifteen_tools(void) {
    static char out[RESPONSE_CAP];
    FILE*       pipe = popen("echo '{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/list\"}' | bred/bred --mcp", "r");
    SUMMA_TEST_ASSERT(pipe != nullptr);
    if (!pipe)
        return;
    out[fread(out, 1u, sizeof(out) - 1u, pipe)] = '\0';
    SUMMA_TEST_ASSERT_EQ(0, pclose(pipe));

    static const char* const EXPECTED[] = {
        "bred/list_commands",
        "bred/run_command",
        "bred/describe_command",
        "bred/list_buffers",
        "bred/open_file",
        "bred/get_text",
        "bred/set_text",
        "bred/save",
        "bred/eval_scheme",
        "bred/diagnostics",
        "bred/extension_guide",
        "bred/write_extension",
        "bred/reload_extension",
        "bred/list_extensions",
        "bred/get_messages",
    };
    const size_t          expected = sizeof(EXPECTED) / sizeof(EXPECTED[0]);
    SummaJsonResult       parsed   = summa_json_parse_cstr(out);
    const SummaJsonValue* result   = summa_json_object_get(&parsed.value, "result");
    const SummaJsonValue* tools    = result ? summa_json_object_get(result, "tools") : nullptr;
    SUMMA_TEST_ASSERT(tools != nullptr);
    if (tools) {
        SUMMA_TEST_ASSERT(summa_json_array_len(tools) <= 15u);
        SUMMA_TEST_ASSERT_EQ(expected, summa_json_array_len(tools));
        for (size_t i = 0; i < summa_json_array_len(tools) && i < expected; ++i) {
            const SummaJsonValue* tool = summa_json_array_get(tools, i);
            SUMMA_TEST_ASSERT_EQ_STR(EXPECTED[i], summa_json_object_get(tool, "name")->as.string.data);
            /* A schema or description cut by the fixed-size tool table would be lost silently. */
            SUMMA_TEST_ASSERT(summa_json_object_has(summa_json_object_get(tool, "inputSchema"), "type"));
            SUMMA_TEST_ASSERT(summa_json_object_get(tool, "description")->as.string.len < 127u);
        }
    }
    summa_json_free(&parsed.value);
}

/* ── list_commands / describe_command ───────────────────────────────────── */

static void test_list_commands(void) {
    SCOPED_MCP(env) {
        SUMMA_TEST_ASSERT(eval_has(env,
                                   "(bred/define-command! \\\"my-greet\\\" (lambda () (bred/message! \\\"hi\\\"))"
                                   " \\\"Say hi\\\" \\\"My Tools\\\")",
                                   "#t"));
        SCOPED_CALL(r, env, "bred/list_commands", "{}") {
            SUMMA_TEST_ASSERT(!r.is_error);
            SUMMA_TEST_ASSERT_EQ(env->ed->cmd_count, command_count(&r));
            SUMMA_TEST_ASSERT_EQ((int)env->ed->cmd_count, reply_int(&r, "matched"));
            const SummaJsonValue* greet = find_command(&r, "my-greet");
            const SummaJsonValue* find  = find_command(&r, "find-file");
            SUMMA_TEST_ASSERT(greet != nullptr && find != nullptr);
            if (greet && find) {
                SUMMA_TEST_ASSERT_EQ_STR("Say hi", summa_json_object_get(greet, "doc")->as.string.data);
                SUMMA_TEST_ASSERT_EQ_STR("My Tools", summa_json_object_get(greet, "category")->as.string.data);
                SUMMA_TEST_ASSERT_EQ(0u, summa_json_array_len(summa_json_object_get(greet, "prompts")));
                const SummaJsonValue* keys    = summa_json_object_get(find, "keys");
                const SummaJsonValue* prompts = summa_json_object_get(find, "prompts");
                SUMMA_TEST_ASSERT_EQ_STR("C-x C-f", summa_json_array_get(keys, 0u)->as.string.data);
                SUMMA_TEST_ASSERT_EQ(1u, summa_json_array_len(prompts));
                SUMMA_TEST_ASSERT_EQ_STR("Find file", summa_json_array_get(prompts, 0u)->as.string.data);
            }
            /* Every prompting built-in names its prompts. */
            for (size_t i = 0; i < env->ed->cmd_count; ++i) {
                const BredCommand*    cmd = &env->ed->cmds[i];
                const SummaJsonValue* rec = find_command(&r, cmd->name);
                SUMMA_TEST_ASSERT(rec != nullptr);
                if (rec)
                    SUMMA_TEST_ASSERT_EQ(cmd->prompts,
                                         summa_json_array_len(summa_json_object_get(rec, "prompts")) > 0u);
            }
        }
        SCOPED_CALL(r, env, "bred/list_commands", "{\"filter\":\"my tools\"}") {
            SUMMA_TEST_ASSERT_EQ(1u, command_count(&r));
            SUMMA_TEST_ASSERT(find_command(&r, "my-greet") != nullptr);
        }
        SCOPED_CALL(r, env, "bred/list_commands", "{\"filter\":\"REPLACE\"}") {
            SUMMA_TEST_ASSERT(find_command(&r, "query-replace") != nullptr);
            SUMMA_TEST_ASSERT(find_command(&r, "find-file") == nullptr);
            const SummaJsonValue* cmd = find_command(&r, "query-replace");
            if (cmd)
                SUMMA_TEST_ASSERT_EQ(3u, summa_json_array_len(summa_json_object_get(cmd, "prompts")));
        }
        SCOPED_CALL(r, env, "bred/list_commands", "{\"filter\":\"no-such-thing\"}") {
            SUMMA_TEST_ASSERT(!r.is_error);
            SUMMA_TEST_ASSERT_EQ(0u, command_count(&r));
        }
    }
}

/* A registry too large for one response stays valid JSON and says what was left out. */
static void test_list_commands_overflow(void) {
    SCOPED_MCP(env) {
        SUMMA_TEST_ASSERT(eval_has(env,
                                   "(do ((i 0 (+ i 1))) ((= i 1200) 'done)"
                                   " (bred/define-command! (string-append \\\"bulk-\\\" (number->string i))"
                                   " (lambda () #t) (make-string 200 #\\\\x)))",
                                   "done"));
        SCOPED_CALL(r, env, "bred/list_commands", "{\"filter\":\"bulk-\"}") {
            SUMMA_TEST_ASSERT(!r.is_error);
            SUMMA_TEST_ASSERT(command_count(&r) > 0u && command_count(&r) < 1200u);
            SUMMA_TEST_ASSERT_EQ(1200, reply_int(&r, "matched"));
            SUMMA_TEST_ASSERT_EQ(1200 - (int)command_count(&r), reply_int(&r, "omitted"));
        }
    }
}

static void test_describe_command(void) {
    SCOPED_MCP(env) {
        SCOPED_CALL(r, env, "bred/describe_command", "{\"name\":\"find-file\"}") {
            SUMMA_TEST_ASSERT(!r.is_error);
            SUMMA_TEST_ASSERT(strstr(r.text, "find-file") != nullptr);
            SUMMA_TEST_ASSERT(strstr(r.text, "C-x C-f") != nullptr);
            SUMMA_TEST_ASSERT(strstr(r.text, "Find file") != nullptr);
            SUMMA_TEST_ASSERT(strstr(r.text, bred_cmd_find(env->ed->cmds, env->ed->cmd_count, "find-file")->doc));
        }
        SCOPED_CALL(r, env, "bred/describe_command", "{\"name\":\"find-fil\"}") {
            SUMMA_TEST_ASSERT(r.is_error);
            SUMMA_TEST_ASSERT(strstr(r.text, "find-file") != nullptr);
        }
        SCOPED_CALL(r, env, "bred/describe_command", "{}")
        SUMMA_TEST_ASSERT(r.is_error);
    }
}

/* ── run_command ────────────────────────────────────────────────────────── */

static void test_run_command_find_file(void) {
    char path[128];
    snprintf(path, sizeof(path), "/tmp/bred_mcp_h\xc3\xa9_%ld.txt", (long)getpid());
    FILE* f = fopen(path, "w");
    SUMMA_TEST_ASSERT(f != nullptr);
    if (f) {
        fputs("one\ntwo\n", f);
        fclose(f);
    }
    char args[512];
    snprintf(args, sizeof(args), "{\"name\":\"find-file\",\"inputs\":[\"%s\"]}", path);
    SCOPED_MCP(env) {
        SCOPED_CALL(r, env, "bred/run_command", args) {
            SUMMA_TEST_ASSERT(!r.is_error);
            SUMMA_TEST_ASSERT_EQ_STR(strrchr(path, '/') + 1, reply_str(&r, "buffer"));
            SUMMA_TEST_ASSERT_EQ(1, reply_int(&r, "line"));
            SUMMA_TEST_ASSERT_EQ(0, reply_int(&r, "column"));
            SUMMA_TEST_ASSERT(!summa_json_object_has(&r.json, "error"));
        }
        SCOPED_CALL(r, env, "bred/get_text", "{}")
        SUMMA_TEST_ASSERT(strncmp(r.text, "one\ntwo", 7u) == 0);
    }
    remove(path);
}

static void test_run_command_missing_input_cancels(void) {
    SCOPED_MCP(env) {
        SCOPED_CALL(r, env, "bred/run_command", "{\"name\":\"find-file\"}") {
            SUMMA_TEST_ASSERT(r.is_error);
            SUMMA_TEST_ASSERT_EQ_STR("Find file:", reply_str(&r, "unanswered_prompt"));
            SUMMA_TEST_ASSERT(strstr(reply_str(&r, "error"), "Find file:") != nullptr);
        }
        SUMMA_TEST_ASSERT_EQ(BRED_MINI_NONE, env->ed->mini_mode);

        /* The second prompt is the one reported, and nothing was replaced. */
        set_text(env, "foo foo");
        SCOPED_CALL(r, env, "bred/run_command", "{\"name\":\"query-replace\",\"inputs\":[\"foo\"]}")
        SUMMA_TEST_ASSERT_EQ_STR("Query replace foo with:", reply_str(&r, "unanswered_prompt"));
        SUMMA_TEST_ASSERT_EQ_STR("foo foo", bred_editor_active_buffer(env->ed)->lines[0].text);

        SCOPED_CALL(r, env, "bred/run_command", "{\"name\":\"describe-key\"}")
        SUMMA_TEST_ASSERT_EQ_STR("Describe key:", reply_str(&r, "unanswered_prompt"));
        SUMMA_TEST_ASSERT(!env->ed->describe_key_mode);
    }
}

static void test_run_command_answers_scheme_prompts(void) {
    SCOPED_MCP(env) {
        SCOPED_CALL(r,
                    env,
                    "bred/eval_scheme",
                    "{\"expr\":\"(bred/define-command! \\\"pour\\\" (lambda () (bred/read-string \\\"Drink: \\\""
                    " (lambda (d) (bred/y-or-n? \\\"Milk?\\\" (lambda (m) (bred/message \\\"~a ~a\\\" d m))))))"
                    " \\\"Pour\\\" \\\"Cafe\\\" '(\\\"Drink\\\" \\\"Milk? (y/n)\\\"))\"}")
        SUMMA_TEST_ASSERT(!r.is_error);
        SCOPED_CALL(r, env, "bred/list_commands", "{\"filter\":\"cafe\"}")
        SUMMA_TEST_ASSERT(strstr(r.text, "[\"Drink\",\"Milk? (y/n)\"]") != nullptr);
        SCOPED_CALL(r, env, "bred/run_command", "{\"name\":\"pour\",\"inputs\":[\"tea\",\"y\"]}") {
            SUMMA_TEST_ASSERT(!r.is_error);
            SUMMA_TEST_ASSERT_EQ_STR("tea #t", reply_str(&r, "message"));
        }
        SCOPED_CALL(r, env, "bred/run_command", "{\"name\":\"pour\",\"inputs\":[\"tea\"]}")
        SUMMA_TEST_ASSERT_EQ_STR("Milk? (y or n)", reply_str(&r, "unanswered_prompt"));
        SUMMA_TEST_ASSERT_EQ(BRED_MINI_NONE, env->ed->mini_mode);
    }
}

static void test_run_command_drives_every_prompt_kind(void) {
    SCOPED_MCP(env) {
        set_text(env, "foo foo\\nbar foo\\nbaz");
        SCOPED_CALL(r, env, "bred/run_command", "{\"name\":\"query-replace\",\"inputs\":[\"foo\",\"qux\",\"!\"]}") {
            SUMMA_TEST_ASSERT(!r.is_error);
            SUMMA_TEST_ASSERT_EQ_STR("Replaced 3 occurrences", reply_str(&r, "message"));
        }
        SCOPED_CALL(r, env, "bred/get_text", "{}")
        SUMMA_TEST_ASSERT_EQ_STR("qux qux\nbar qux\nbaz", r.text);

        SCOPED_CALL(r, env, "bred/run_command", "{\"name\":\"goto-line\",\"inputs\":[\"2\",\"spare\"]}") {
            SUMMA_TEST_ASSERT(!r.is_error);
            SUMMA_TEST_ASSERT_EQ(2, reply_int(&r, "line"));
            SUMMA_TEST_ASSERT_EQ(1, reply_int(&r, "unused_inputs"));
        }
        SCOPED_CALL(r, env, "bred/run_command", "{\"name\":\"point-to-register\",\"inputs\":[\"a\"]}")
        SUMMA_TEST_ASSERT(!r.is_error);

        SCOPED_CALL(r, env, "bred/run_command", "{\"name\":\"isearch-forward\",\"inputs\":[\"baz\"]}") {
            SUMMA_TEST_ASSERT(!r.is_error);
            SUMMA_TEST_ASSERT_EQ(3, reply_int(&r, "line"));
            SUMMA_TEST_ASSERT_EQ(3, reply_int(&r, "column"));
        }
        SCOPED_CALL(r, env, "bred/run_command", "{\"name\":\"isearch-forward\",\"inputs\":[\"nowhere\"]}")
        SUMMA_TEST_ASSERT(r.is_error);

        SCOPED_CALL(r, env, "bred/run_command", "{\"name\":\"jump-to-register\",\"inputs\":[\"a\"]}")
        SUMMA_TEST_ASSERT_EQ(2, reply_int(&r, "line"));

        SCOPED_CALL(r, env, "bred/run_command", "{\"name\":\"describe-key\",\"inputs\":[\"C-x C-f\"]}")
        SUMMA_TEST_ASSERT(strstr(reply_str(&r, "message"), "find-file") != nullptr);

        /* M-x nests: the first input names the command, the rest feed it. */
        SCOPED_CALL(r,
                    env,
                    "bred/run_command",
                    "{\"name\":\"execute-extended-command\",\"inputs\":[\"switch-to-buffer\",\"work\"]}")
        SUMMA_TEST_ASSERT_EQ_STR("work", reply_str(&r, "buffer"));

        SCOPED_CALL(r, env, "bred/run_command", "{\"name\":\"imenu\",\"inputs\":[\"zzz\"]}")
        SUMMA_TEST_ASSERT(r.is_error);
    }
}

static void test_run_command_keeps_point_between_calls(void) {
    SCOPED_MCP(env) {
        set_text(env, "abc");
        SCOPED_CALL(r, env, "bred/run_command", "{\"name\":\"end-of-buffer\"}")
        SUMMA_TEST_ASSERT_EQ(3, reply_int(&r, "column"));
        SCOPED_CALL(r, env, "bred/run_command", "{\"name\":\"newline\"}")
        SUMMA_TEST_ASSERT_EQ(2, reply_int(&r, "line"));
        SCOPED_CALL(r, env, "bred/run_command", "{\"name\":\"newline\"}")
        SUMMA_TEST_ASSERT_EQ(3, reply_int(&r, "line"));
    }
}

static void test_run_command_errors(void) {
    SCOPED_MCP(env) {
        SCOPED_CALL(r, env, "bred/run_command", "{\"name\":\"fnd-file\"}") {
            SUMMA_TEST_ASSERT(r.is_error);
            SUMMA_TEST_ASSERT(strstr(r.text, "fnd-file") != nullptr);
            SUMMA_TEST_ASSERT(strstr(r.text, " find-file") != nullptr);
        }
        /* A fragment suggests the commands containing it. */
        SCOPED_CALL(r, env, "bred/run_command", "{\"name\":\"breakpoint\"}")
        SUMMA_TEST_ASSERT(strstr(r.text, "dbg-toggle-breakpoint") != nullptr);
        /* Nothing is close, so the reply points at list_commands instead. */
        SCOPED_CALL(r, env, "bred/run_command", "{\"name\":\"qqqqqqqqqqqq\"}")
        SUMMA_TEST_ASSERT(r.is_error && strstr(r.text, "list_commands") != nullptr);

        SCOPED_CALL(r, env, "bred/run_command", "{}")
        SUMMA_TEST_ASSERT(r.is_error);
        SCOPED_CALL(r, env, "bred/run_command", "{\"name\":\"goto-line\",\"inputs\":\"2\"}")
        SUMMA_TEST_ASSERT(r.is_error);
        SCOPED_CALL(r, env, "bred/run_command", "{\"name\":\"goto-line\",\"inputs\":[2]}")
        SUMMA_TEST_ASSERT(r.is_error);
        SUMMA_TEST_ASSERT_EQ(BRED_MINI_NONE, env->ed->mini_mode);

        SUMMA_TEST_ASSERT(
            eval_has(env, "(bred/define-command! \\\"boom\\\" (lambda () (error \\\"kapow\\\")))", "#t"));
        SCOPED_CALL(r, env, "bred/run_command", "{\"name\":\"boom\"}") {
            SUMMA_TEST_ASSERT(r.is_error);
            SUMMA_TEST_ASSERT(strstr(reply_str(&r, "error"), "kapow") != nullptr);
        }
        /* A failure after the prompt is an error too. */
        SCOPED_CALL(r, env, "bred/run_command", "{\"name\":\"kill-buffer\",\"inputs\":[\"no such buffer\"]}")
        SUMMA_TEST_ASSERT(r.is_error);
        SCOPED_CALL(r, env, "bred/run_command", "{\"name\":\"write-file\",\"inputs\":[\"/no/such/dir/f\"]}")
        SUMMA_TEST_ASSERT(r.is_error);

        /* Input the minibuffer would cut short is refused, not truncated. */
        char args[1024];
        snprintf(args, sizeof(args), "{\"name\":\"find-file\",\"inputs\":[\"/tmp/%0600d\"]}", 0);
        SCOPED_CALL(r, env, "bred/run_command", args)
        SUMMA_TEST_ASSERT(r.is_error && strstr(r.text, "too long") != nullptr);
        SUMMA_TEST_ASSERT_EQ(BRED_MINI_NONE, env->ed->mini_mode);
    }
}

/* A prompt somebody else opened is left alone until keyboard-quit. */
static void test_run_command_respects_open_prompt(void) {
    SCOPED_MCP(env) {
        SUMMA_TEST_ASSERT(bred_editor_exec_command(env->ed, "find-file"));
        SCOPED_CALL(r, env, "bred/run_command", "{\"name\":\"goto-line\",\"inputs\":[\"1\"]}") {
            SUMMA_TEST_ASSERT(r.is_error);
            SUMMA_TEST_ASSERT(strstr(r.text, "keyboard-quit") != nullptr);
        }
        SUMMA_TEST_ASSERT_EQ(BRED_MINI_FIND_FILE, env->ed->mini_mode);
        SCOPED_CALL(r, env, "bred/run_command", "{\"name\":\"keyboard-quit\"}")
        SUMMA_TEST_ASSERT(!r.is_error);
        SUMMA_TEST_ASSERT_EQ(BRED_MINI_NONE, env->ed->mini_mode);
    }
}

/* No frame loop runs under `bred --mcp`, so the tools themselves advance background work. */
static void test_background_work_advances(void) {
    SCOPED_MCP(env) {
        SCOPED_CALL(r, env, "bred/run_command", "{\"name\":\"compile\",\"inputs\":[\"echo built-$((40+2))\"]}")
        SUMMA_TEST_ASSERT(!r.is_error);
        bool done = false;
        for (int i = 0; i < 100 && !done; ++i) {
            SCOPED_CALL(r, env, "bred/get_text", "{\"buffer\":\"*compilation*\"}")
            done = r.text && strstr(r.text, "built-42") != nullptr;
            if (!done)
                nanosleep(&(struct timespec){.tv_nsec = 50000000}, nullptr);
        }
        SUMMA_TEST_ASSERT(done);
    }
}

/* ── get_text ranges ────────────────────────────────────────────────────── */

static void test_get_text_range(void) {
    static const struct {
        const char* args;
        const char* expected; /* null: an error */
    } CASES[] = {
        {"{}", "a\nb\nc\nd"},
        {"{\"start_line\":2,\"line_count\":2}", "b\nc"},
        {"{\"start_line\":3}", "c\nd"},
        {"{\"line_count\":1}", "a"},
        {"{\"start_line\":4,\"line_count\":99}", "d"},
        {"{\"start_line\":2,\"line_count\":0}", ""},
        {"{\"start_line\":0}", nullptr},
        {"{\"start_line\":5}", nullptr},
        {"{\"line_count\":-1}", nullptr},
        {"{\"start_line\":\"2\"}", nullptr},
        {"{\"buffer\":\"nope\"}", nullptr},
    };
    SCOPED_MCP(env) {
        set_text(env, "a\\nb\\nc\\nd");
        for (size_t i = 0; i < sizeof(CASES) / sizeof(CASES[0]); ++i) {
            SCOPED_CALL(r, env, "bred/get_text", CASES[i].args) {
                SUMMA_TEST_ASSERT_MSG(r.is_error == (CASES[i].expected == nullptr), CASES[i].args);
                if (CASES[i].expected)
                    SUMMA_TEST_ASSERT_EQ_STR(CASES[i].expected, r.text);
            }
        }
    }
}

/* ── Every removed tool is still reachable ──────────────────────────────── */

static void launch_mock(McpEnvPtr env) {
    SUMMA_TEST_ASSERT(eval_has(env, "(dbg/launch! \\\"demo.c\\\" \\\"\\\" \\\"mock\\\")", "#t"));
}

static void test_removed_open_term(void) {
    SCOPED_MCP(env)
    SCOPED_CALL(r, env, "bred/run_command", "{\"name\":\"term\"}") {
        SUMMA_TEST_ASSERT(!r.is_error);
        SUMMA_TEST_ASSERT_EQ_STR("*terminal*", reply_str(&r, "buffer"));
    }
}

static void test_removed_dbg_launch(void) {
    SCOPED_MCP(env) {
        SUMMA_TEST_ASSERT(
            eval_has(env, "(dbg/launch! \\\"demo.c\\\" \\\"--flag\\\" \\\"mock\\\" \\\"/tmp\\\" #t)", "#t"));
        SUMMA_TEST_ASSERT(eval_has(env, "(dbg/state)", "stopped"));
        SUMMA_TEST_ASSERT_EQ_STR("demo.c", env->ed->dbg->launch_cfg.program);
        SUMMA_TEST_ASSERT_EQ_STR("--flag", env->ed->dbg->launch_cfg.args);
        SUMMA_TEST_ASSERT_EQ_STR("/tmp", env->ed->dbg->launch_cfg.cwd);
        SUMMA_TEST_ASSERT(env->ed->dbg->launch_cfg.stop_on_entry);
        SUMMA_TEST_ASSERT(eval_has(env, "(dbg/last-error)", "\"\""));
        snprintf(env->ed->dbg->last_error, sizeof(env->ed->dbg->last_error), "no such program");
        SUMMA_TEST_ASSERT(eval_has(env, "(dbg/last-error)", "no such program"));
    }
}

static void test_removed_dbg_stop(void) {
    SCOPED_MCP(env) {
        launch_mock(env);
        SCOPED_CALL(r, env, "bred/run_command", "{\"name\":\"dbg-stop\"}")
        SUMMA_TEST_ASSERT(!r.is_error);
        SUMMA_TEST_ASSERT(!bred_dbg_is_active(env->ed));
        launch_mock(env);
        SUMMA_TEST_ASSERT(eval_has(env, "(dbg/stop!)", "#t"));
        SUMMA_TEST_ASSERT(!bred_dbg_is_active(env->ed));
    }
}

static void test_removed_dbg_step(void) {
    SCOPED_MCP(env) {
        launch_mock(env);
        const size_t before = env->ed->dbg->frames[0].line;
        SCOPED_CALL(r, env, "bred/run_command", "{\"name\":\"dbg-step-over\"}")
        SUMMA_TEST_ASSERT(!r.is_error);
        SUMMA_TEST_ASSERT(env->ed->dbg->frames[0].line != before);
        SCOPED_CALL(r, env, "bred/run_command", "{\"name\":\"dbg-step-into\"}")
        SUMMA_TEST_ASSERT(!r.is_error);
        SCOPED_CALL(r, env, "bred/run_command", "{\"name\":\"dbg-step-out\"}")
        SUMMA_TEST_ASSERT(!r.is_error);
    }
}

static void test_removed_dbg_continue(void) {
    SCOPED_MCP(env) {
        launch_mock(env);
        SCOPED_CALL(r, env, "bred/run_command", "{\"name\":\"dbg-continue\"}")
        SUMMA_TEST_ASSERT(!r.is_error);
        SUMMA_TEST_ASSERT(eval_has(env, "(dbg/state)", bred_dbg_state_name(env->ed->dbg->state)));
    }
}

static void test_removed_dbg_toggle_breakpoint(void) {
    SCOPED_MCP(env) {
        SUMMA_TEST_ASSERT(eval_has(env, "(dbg/toggle-breakpoint! \\\"demo.c\\\" 12)", "#t"));
        SUMMA_TEST_ASSERT_EQ(1u, env->ed->dbg->bp_count);
        SUMMA_TEST_ASSERT_EQ(12u, env->ed->dbg->bps[0].line);
        SUMMA_TEST_ASSERT(eval_has(env, "(dbg/toggle-breakpoint! \\\"demo.c\\\" 12)", "#t"));
        SUMMA_TEST_ASSERT_EQ(0u, env->ed->dbg->bp_count);
        SCOPED_CALL(r, env, "bred/eval_scheme", "{\"expr\":\"(dbg/toggle-breakpoint! \\\"demo.c\\\" -3)\"}")
        SUMMA_TEST_ASSERT(r.is_error);
    }
}

static void test_removed_dbg_locals(void) {
    SCOPED_MCP(env) {
        SUMMA_TEST_ASSERT(eval_has(env, "(dbg/describe-locals)", "()"));
        launch_mock(env);
        const BredDbgState* dbg = env->ed->dbg;
        SUMMA_TEST_ASSERT(dbg->local_count > 0u);
        /* Name, displayed value and type of every local, as the tool returned them. */
        for (size_t i = 0; i < dbg->local_count; ++i) {
            SUMMA_TEST_ASSERT(eval_has(env, "(dbg/describe-locals)", dbg->locals[i].name));
            SUMMA_TEST_ASSERT(eval_has(env, "(dbg/describe-locals)", dbg->locals[i].display_val));
            SUMMA_TEST_ASSERT(eval_has(env, "(dbg/describe-locals)", dbg->locals[i].type_name));
        }
    }
}

static void test_removed_dbg_stack(void) {
    SCOPED_MCP(env) {
        SUMMA_TEST_ASSERT(eval_has(env, "(dbg/stack)", "()"));
        launch_mock(env);
        const BredDbgState* dbg = env->ed->dbg;
        SUMMA_TEST_ASSERT(dbg->frame_count > 0u);
        for (size_t i = 0; i < dbg->frame_count; ++i) {
            const BredDbgFrame* f = &dbg->frames[i];
            char                entry[BRED_PATH_CAP * 2u];
            snprintf(entry,
                     sizeof(entry),
                     "((index . %zu) (func . \"%.120s\") (file . \"%.500s\") (line . %zu))",
                     f->index,
                     f->func,
                     f->mapped_file[0] ? f->mapped_file : f->raw_file,
                     f->line);
            SUMMA_TEST_ASSERT(eval_has(env, "(dbg/stack)", entry));
        }
    }
}

static void test_removed_dbg_watch_eval(void) {
    SCOPED_MCP(env) {
        launch_mock(env);
        char val[BRED_DBG_VALUE_CAP] = {0}, type[BRED_DBG_SHORT_CAP] = {0}, err[BRED_DBG_MSG_CAP] = {0};
        SUMMA_TEST_ASSERT(
            bred_dbg_eval_native(env->ed, "counter * 2", val, sizeof(val), type, sizeof(type), err, sizeof(err)));
        SUMMA_TEST_ASSERT(eval_has(env, "(dbg/eval \\\"counter * 2\\\")", val));
        SUMMA_TEST_ASSERT(eval_has(env, "(dbg/eval-scheme \\\"(* vx vy)\\\")", "12"));
        SCOPED_CALL(r, env, "bred/eval_scheme", "{\"expr\":\"(dbg/eval-scheme \\\"(no-such-proc)\\\")\"}")
        SUMMA_TEST_ASSERT(r.is_error);
    }
}

/* Stacks and locals outgrow the echo area; eval_scheme must return them whole. */
static void test_eval_scheme_returns_long_results(void) {
    SCOPED_MCP(env)
    SCOPED_CALL(r, env, "bred/eval_scheme", "{\"expr\":\"(string-append (make-string 5000 #\\\\x) \\\"end\\\")\"}") {
        SUMMA_TEST_ASSERT(!r.is_error);
        SUMMA_TEST_ASSERT_EQ(5005u, strlen(r.text));
        SUMMA_TEST_ASSERT(strstr(r.text, "end\"") != nullptr);
    }
}

/* ── Extensions ─────────────────────────────────────────────────────────── */

typedef struct {
    char dir[64];
    char old[512];
} TempHome;

/* A private $HOME, so nothing here touches the real ~/.config/bred. */
static TempHome temp_home_make(void) {
    TempHome    home = {.dir = "/tmp/bred_mcp_home_XXXXXX"};
    const char* old  = getenv("HOME");
    snprintf(home.old, sizeof(home.old), "%s", old ? old : "");
    SUMMA_TEST_ASSERT(mkdtemp(home.dir) != nullptr);
    setenv("HOME", home.dir, 1);
    return home;
}

static void temp_home_free(TempHome home) {
    if (home.old[0])
        setenv("HOME", home.old, 1);
    else
        unsetenv("HOME");
    char cmd[128];
    snprintf(cmd, sizeof(cmd), "rm -rf '%s'", home.dir);
    SUMMA_TEST_ASSERT_EQ(0, system(cmd));
}

#define SCOPED_HOME(var) SUMMA_TEST_SCOPED_VALUE(TempHome, var, temp_home_make(), temp_home_free)

static void home_sh(const TempHome* home, const char* script) {
    char cmd[512];
    snprintf(cmd, sizeof(cmd), "cd '%s' && %s", home->dir, script);
    SUMMA_TEST_ASSERT_MSG(system(cmd) == 0, script);
}

/* The whole loop an external agent goes through, against the shipped binary. */
static void test_extension_workflow_over_stdio(void) {
    static const char* const REQUESTS[] = {
        "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{}}",
        "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/call\",\"params\":{\"name\":\"bred/write_extension\","
        "\"arguments\":{\"path\":\"greet\",\"text\":\"(bred/define-command! \\\"agent-greet\\\""
        " (lambda () (bred/message! \\\"hello from an agent\\\")) \\\"Say hello\\\")\\n\"}}}",
        "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"tools/call\",\"params\":{\"name\":\"bred/reload_extension\","
        "\"arguments\":{\"name\":\"greet\"}}}",
        "{\"jsonrpc\":\"2.0\",\"id\":4,\"method\":\"tools/call\",\"params\":{\"name\":\"bred/list_commands\","
        "\"arguments\":{\"filter\":\"agent-greet\"}}}",
        "{\"jsonrpc\":\"2.0\",\"id\":5,\"method\":\"tools/call\",\"params\":{\"name\":\"bred/run_command\","
        "\"arguments\":{\"name\":\"agent-greet\"}}}",
        "{\"jsonrpc\":\"2.0\",\"id\":6,\"method\":\"tools/call\",\"params\":{\"name\":\"bred/get_messages\"}}",
    };
    static const char* const EXPECTED[] = {
        "bred/extension_guide",
        "reload_extension",
        "agent-greet",
        "Say hello",
        "hello from an agent",
        "hello from an agent",
    };
    const size_t count = sizeof(REQUESTS) / sizeof(REQUESTS[0]);
    SCOPED_HOME(home) {
        char path[128];
        snprintf(path, sizeof(path), "%s/requests", home.dir);
        FILE* in = fopen(path, "w");
        SUMMA_TEST_ASSERT(in != nullptr);
        for (size_t i = 0; in && i < count; ++i)
            fprintf(in, "%s\n", REQUESTS[i]);
        if (in)
            fclose(in);
        char cmd[256];
        snprintf(cmd, sizeof(cmd), "bred/bred --mcp < '%s'", path);
        FILE* pipe = popen(cmd, "r");
        SUMMA_TEST_ASSERT(pipe != nullptr);
        static char line[RESPONSE_CAP];
        size_t      seen = 0u;
        while (pipe && seen < count && fgets(line, sizeof(line), pipe)) {
            SummaJsonResult       parsed = summa_json_parse_cstr(line);
            const SummaJsonValue* result = summa_json_object_get(&parsed.value, "result");
            SUMMA_TEST_ASSERT_MSG(result != nullptr, line);
            SUMMA_TEST_ASSERT_MSG(strstr(line, "\"isError\":true") == nullptr, line);
            SUMMA_TEST_ASSERT_MSG(strstr(line, EXPECTED[seen]) != nullptr, line);
            if (seen == 0u && result) {
                const SummaJsonValue* text = summa_json_object_get(result, "instructions");
                SUMMA_TEST_ASSERT(text != nullptr);
                size_t breaks = 0u;
                for (const char* p = text ? text->as.string.data : ""; *p; ++p)
                    breaks += *p == '\n';
                SUMMA_TEST_ASSERT_EQ(2u, breaks);
            }
            summa_json_free(&parsed.value);
            seen++;
        }
        SUMMA_TEST_ASSERT_EQ(count, seen);
        if (pipe)
            SUMMA_TEST_ASSERT_EQ(0, pclose(pipe));
    }
}

static void test_extension_guide_sections(void) {
    SCOPED_MCP(env) {
        SCOPED_CALL(r, env, "bred/extension_guide", "{}") {
            SUMMA_TEST_ASSERT(!r.is_error);
            SUMMA_TEST_ASSERT(strncmp(r.text, "# Extending Bred", 16u) == 0);
            SUMMA_TEST_ASSERT(strstr(r.text, "## Not possible yet") != nullptr);
        }
        /* A section runs to the next heading of its own level, so it keeps its subsections. */
        SCOPED_CALL(r, env, "bred/extension_guide", "{\"section\":\"worked EXAMPLES\"}") {
            SUMMA_TEST_ASSERT(!r.is_error);
            SUMMA_TEST_ASSERT(strncmp(r.text, "## Worked examples\n", 19u) == 0);
            SUMMA_TEST_ASSERT(strstr(r.text, "### Open a side panel") != nullptr);
            SUMMA_TEST_ASSERT(strstr(r.text, "## Not possible yet") == nullptr);
        }
        SCOPED_CALL(r, env, "bred/extension_guide", "{\"section\":\"Region\"}") {
            SUMMA_TEST_ASSERT(strncmp(r.text, "### Region\n", 11u) == 0);
            SUMMA_TEST_ASSERT(strstr(r.text, "### Buffers") == nullptr);
        }
        SCOPED_CALL(r, env, "bred/extension_guide", "{\"section\":\"Not possible yet\"}")
        SUMMA_TEST_ASSERT(!r.is_error);
        /* An unknown section answers with the ones that exist. */
        SCOPED_CALL(r, env, "bred/extension_guide", "{\"section\":\"nope\"}") {
            SUMMA_TEST_ASSERT(r.is_error);
            SUMMA_TEST_ASSERT(strstr(r.text, "Quick start") != nullptr);
            SUMMA_TEST_ASSERT(strstr(r.text, "Not possible yet") != nullptr);
        }
    }
}

static void test_write_extension_stays_in_directory(void) {
    static const char* const BAD[] = {
        "",
        ".",
        "..",
        "../out.scm",
        "../../out",
        "sub/../../out.scm",
        "sub/..",
        "/tmp/bred_mcp_out.scm",
        "sub//x.scm",
        "sub/",
        ".hidden.scm",
        "dirlink/out.scm",
        "dirlink/new/out.scm",
        "filelink.scm",
        "dangling.scm",
        "sub/uplink/out.scm",
        "a-directory.scm",
    };
    SCOPED_HOME(home)
    SCOPED_MCP(env) {
        home_sh(&home,
                "mkdir -p .config/bred/extensions/sub .config/bred/extensions/a-directory.scm outside"
                " && echo keep > outside/target.scm && cd .config/bred/extensions"
                " && ln -s ../../../outside dirlink && ln -s ../../../outside/target.scm filelink.scm"
                " && ln -s ../../../outside/created.scm dangling.scm && ln -s .. sub/uplink");
        for (size_t i = 0; i < sizeof(BAD) / sizeof(BAD[0]); ++i) {
            char args[256];
            snprintf(args, sizeof(args), "{\"path\":\"%s\",\"text\":\"evil\"}", BAD[i]);
            SCOPED_CALL(r, env, "bred/write_extension", args)
            SUMMA_TEST_ASSERT_MSG(r.is_error, BAD[i]);
        }
        /* A NUL would hide the rest of the path from C. */
        SCOPED_CALL(r, env, "bred/write_extension", "{\"path\":\"x\\u0000/../../out\",\"text\":\"evil\"}")
        SUMMA_TEST_ASSERT(r.is_error);
        home_sh(&home, "! grep -rq evil . && test \"$(ls outside)\" = target.scm && test ! -e /tmp/bred_mcp_out.scm");
        home_sh(&home, "test -L .config/bred/extensions/filelink.scm && grep -q keep outside/target.scm");

        SCOPED_CALL(r, env, "bred/write_extension", "{\"path\":\"greet\"}")
        SUMMA_TEST_ASSERT(r.is_error);
        SCOPED_CALL(r, env, "bred/write_extension", "{\"text\":\"\"}")
        SUMMA_TEST_ASSERT(r.is_error);
    }
}

/* The record of extension `name` in a list_extensions reply. */
static const SummaJsonValue* find_extension(const McpReply* reply, const char* name) {
    for (size_t i = 0; i < summa_json_array_len(&reply->json); ++i) {
        const SummaJsonValue* rec = summa_json_array_get(&reply->json, i);
        if (strcmp(summa_json_object_get(rec, "name")->as.string.data, name) == 0)
            return rec;
    }
    return nullptr;
}

static void test_write_list_and_reload_extension(void) {
    SCOPED_HOME(home)
    SCOPED_MCP(env) {
        SCOPED_CALL(r, env, "bred/list_extensions", "{}")
        SUMMA_TEST_ASSERT_EQ_STR("[]", r.text);

        /* The directory is created on demand, and so are directories inside it. */
        SCOPED_CALL(r,
                    env,
                    "bred/write_extension",
                    "{\"path\":\"notes/part.scm\",\"text\":\"(define notes-text \\\"caf\xc3\xa9\\\")\\n\"}")
        SUMMA_TEST_ASSERT_MSG(!r.is_error && strstr(r.text, "\"notes\"") != nullptr, r.text);
        SCOPED_CALL(r,
                    env,
                    "bred/write_extension",
                    "{\"path\":\"notes/main.scm\",\"text\":\"(bred/load-file \\\"part.scm\\\")\\n"
                    "(bred/define-command! \\\"notes\\\" (lambda () (bred/message! notes-text)))\\n"
                    "(bred/bind-key! \\\"C-c n\\\" \\\"notes\\\")\\n\"}")
        SUMMA_TEST_ASSERT_MSG(!r.is_error, r.text);

        /* A file that is not loaded is listed, so an agent does not overwrite it unawares. */
        SCOPED_CALL(r, env, "bred/list_extensions", "{}") {
            const SummaJsonValue* rec = find_extension(&r, "notes");
            SUMMA_TEST_ASSERT(rec != nullptr && summa_json_array_len(&r.json) == 1u);
            if (rec) {
                SUMMA_TEST_ASSERT(!summa_json_object_get(rec, "loaded")->as.boolean);
                SUMMA_TEST_ASSERT_EQ(SUMMA_JSON_ARRAY, summa_json_object_get(rec, "commands")->type);
            }
        }
        SCOPED_CALL(r, env, "bred/reload_extension", "{\"name\":\"notes\"}") {
            SUMMA_TEST_ASSERT_MSG(!r.is_error, r.text);
            const SummaJsonValue* commands = summa_json_object_get(&r.json, "commands");
            SUMMA_TEST_ASSERT(commands && summa_json_array_len(commands) == 1u);
            SUMMA_TEST_ASSERT(strstr(r.text, "C-c n") != nullptr);
        }
        SCOPED_CALL(r, env, "bred/run_command", "{\"name\":\"notes\"}")
        SUMMA_TEST_ASSERT_EQ_STR("caf\xc3\xa9", reply_str(&r, "message"));

        /* A broken version reports where, stays out, and shows up in the list and the messages. */
        SCOPED_CALL(r, env, "bred/write_extension", "{\"path\":\"notes/main.scm\",\"text\":\"\\n(car 5)\\n\"}")
        SUMMA_TEST_ASSERT(!r.is_error);
        SCOPED_CALL(r, env, "bred/reload_extension", "{\"name\":\"notes\"}")
        SUMMA_TEST_ASSERT_MSG(r.is_error && strstr(r.text, "notes:2: ") != nullptr, r.text);
        SCOPED_CALL(r, env, "bred/list_extensions", "{}") {
            const SummaJsonValue* rec = find_extension(&r, "notes");
            SUMMA_TEST_ASSERT(rec && summa_json_object_get(rec, "loaded")->as.boolean);
            SUMMA_TEST_ASSERT(rec &&
                              strncmp(summa_json_object_get(rec, "error")->as.string.data, "line 2: ", 8u) == 0);
        }
        SCOPED_CALL(r, env, "bred/get_messages", "{}")
        SUMMA_TEST_ASSERT(strstr(r.text, "notes/main.scm:2: ") != nullptr);
        SCOPED_CALL(r, env, "bred/run_command", "{\"name\":\"notes\"}")
        SUMMA_TEST_ASSERT_EQ_STR("caf\xc3\xa9", reply_str(&r, "message"));

        SCOPED_CALL(r, env, "bred/reload_extension", "{\"name\":\"nope\"}")
        SUMMA_TEST_ASSERT(r.is_error && strstr(r.text, "nope") != nullptr);
        SCOPED_CALL(r, env, "bred/reload_extension", "{}")
        SUMMA_TEST_ASSERT(r.is_error);

        /* The same operations from Scheme, which the in-editor agent uses. */
        SUMMA_TEST_ASSERT(eval_has(env,
                                   "(let ((name (bred/write-extension! \\\"own\\\""
                                   " \\\"(bred/define-command! \\\\\\\"own\\\\\\\" (lambda () #t))\\\")))"
                                   " (list name (bred/reload-extension! name)))",
                                   "(\"own\" #t)"));
        SUMMA_TEST_ASSERT(
            eval_has(env, "(guard (e (#t 'refused)) (bred/write-extension! \\\"../own\\\" \\\"\\\"))", "refused"));
        SUMMA_TEST_ASSERT(eval_has(env, "(bred/extension-guide \\\"Region\\\")", "### Region"));
        SUMMA_TEST_ASSERT(bred_cmd_find(env->ed->cmds, env->ed->cmd_count, "own") != nullptr);
        home_sh(&home, "test -z \"$(find . -name '*.tmp')\"");
    }
}

static void test_get_messages(void) {
    SCOPED_MCP(env) {
        SUMMA_TEST_ASSERT(
            eval_has(env, "(begin (bred/message! \\\"first\\\") (bred/message! \\\"second\\\") 'done)", "done"));
        SCOPED_CALL(r, env, "bred/get_messages", "{\"count\":2}") {
            SUMMA_TEST_ASSERT(!r.is_error);
            const SummaJsonValue* lines = summa_json_object_get(&r.json, "messages");
            SUMMA_TEST_ASSERT(lines && summa_json_array_len(lines) == 2u);
            if (lines && summa_json_array_len(lines) == 2u)
                SUMMA_TEST_ASSERT_EQ_STR("second", summa_json_array_get(lines, 0u)->as.string.data);
        }
        /* The echo area holds things that never reach the log. */
        snprintf(env->ed->echo, sizeof(env->ed->echo), "only echoed");
        SCOPED_CALL(r, env, "bred/get_messages", "{}")
        SUMMA_TEST_ASSERT_EQ_STR("only echoed", reply_str(&r, "echo"));
        SCOPED_CALL(r, env, "bred/get_messages", "{\"count\":0}")
        SUMMA_TEST_ASSERT(r.is_error);
        SCOPED_CALL(r, env, "bred/get_messages", "{\"count\":\"2\"}")
        SUMMA_TEST_ASSERT(r.is_error);

        /* A log too large for one response keeps the newest lines and stays valid JSON. */
        SUMMA_TEST_ASSERT(eval_has(env,
                                   "(do ((i 0 (+ i 1))) ((= i 2000) 'done)"
                                   " (bred/message! (string-append (number->string i) (make-string 200 #\\\\\\\\))))",
                                   "done"));
        SCOPED_CALL(r, env, "bred/get_messages", "{\"count\":5000}") {
            SUMMA_TEST_ASSERT(!r.is_error);
            const SummaJsonValue* lines = summa_json_object_get(&r.json, "messages");
            const size_t          n     = lines ? summa_json_array_len(lines) : 0u;
            SUMMA_TEST_ASSERT(n > 50u && n < 2000u);
            if (n > 1u)
                SUMMA_TEST_ASSERT(strncmp(summa_json_array_get(lines, n - 2u)->as.string.data, "1999", 4u) == 0);
        }
    }
}

int main(int argc, char** argv) {
    summa_test_begin("bred_mcp", argc, argv);
    SUMMA_TEST_RUN(test_mcp_binary_lists_at_most_fifteen_tools);
    SUMMA_TEST_RUN(test_list_commands);
    SUMMA_TEST_RUN(test_list_commands_overflow);
    SUMMA_TEST_RUN(test_describe_command);
    SUMMA_TEST_RUN(test_run_command_find_file);
    SUMMA_TEST_RUN(test_run_command_missing_input_cancels);
    SUMMA_TEST_RUN(test_run_command_answers_scheme_prompts);
    SUMMA_TEST_RUN(test_run_command_drives_every_prompt_kind);
    SUMMA_TEST_RUN(test_run_command_keeps_point_between_calls);
    SUMMA_TEST_RUN(test_run_command_errors);
    SUMMA_TEST_RUN(test_run_command_respects_open_prompt);
    SUMMA_TEST_RUN(test_background_work_advances);
    SUMMA_TEST_RUN(test_get_text_range);
    SUMMA_TEST_RUN(test_removed_open_term);
    SUMMA_TEST_RUN(test_removed_dbg_launch);
    SUMMA_TEST_RUN(test_removed_dbg_stop);
    SUMMA_TEST_RUN(test_removed_dbg_step);
    SUMMA_TEST_RUN(test_removed_dbg_continue);
    SUMMA_TEST_RUN(test_removed_dbg_toggle_breakpoint);
    SUMMA_TEST_RUN(test_removed_dbg_locals);
    SUMMA_TEST_RUN(test_removed_dbg_stack);
    SUMMA_TEST_RUN(test_removed_dbg_watch_eval);
    SUMMA_TEST_RUN(test_eval_scheme_returns_long_results);
    SUMMA_TEST_RUN(test_extension_workflow_over_stdio);
    SUMMA_TEST_RUN(test_extension_guide_sections);
    SUMMA_TEST_RUN(test_write_extension_stays_in_directory);
    SUMMA_TEST_RUN(test_write_list_and_reload_extension);
    SUMMA_TEST_RUN(test_get_messages);
    return summa_test_end();
}
