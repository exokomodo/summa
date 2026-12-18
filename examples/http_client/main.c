#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#define SUMMA_CLI_IMPLEMENTATION
#define SUMMA_DEFLATE_IMPLEMENTATION
#define SUMMA_WORKER_POOL_IMPLEMENTATION
#define SUMMA_JSON_IMPLEMENTATION
#define SUMMA_UTF8_IMPLEMENTATION
#define SUMMA_HTTP_IMPLEMENTATION
#define SUMMA_HTTP_HEADERS_IMPLEMENTATION
#define SUMMA_HTTP_JSON_IMPLEMENTATION
#define SUMMA_HTTP_FORM_IMPLEMENTATION
#define SUMMA_HTTP_SSE_IMPLEMENTATION
#define SUMMA_HTTP_WS_IMPLEMENTATION
#define SUMMA_HTTP_CLIENT_IMPLEMENTATION

#include <ctype.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/cli/cli.h>
#include <summa/http/http_client.h>

static atomic_bool FETCH_CANCEL = false;

static void handle_sig(int sig) {
    (void)sig;
    atomic_store_explicit(&FETCH_CANCEL, true, memory_order_relaxed);
}

static bool eq_ci(const char* a, const char* b) {
    if (!a || !b)
        return false;
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return false;
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

static char* dup_slice(const char* s, size_t n) {
    char* out = malloc(n + 1u);
    if (!out)
        return nullptr;
    if (n > 0u)
        memcpy(out, s, n);
    out[n] = '\0';
    return out;
}

static void free_headers(SummaHttpHeader* headers, size_t count) {
    if (!headers)
        return;
    for (size_t i = 0u; i < count; ++i) {
        free(headers[i].name);
        free(headers[i].value);
    }
    free(headers);
}

static bool parse_header_list(const SummaCliStringList* raw_headers,
                              const char*               content_type,
                              SummaHttpHeader**         out_headers,
                              size_t*                   out_count,
                              char*                     err_buf,
                              size_t                    err_cap) {
    *out_headers = nullptr;
    *out_count   = 0u;

    size_t max_count = raw_headers->count + ((content_type != nullptr && *content_type != '\0') ? 1u : 0u);
    if (max_count == 0u)
        return true;

    SummaHttpHeader* hdrs = calloc(max_count, sizeof(*hdrs));
    if (!hdrs) {
        snprintf(err_buf, err_cap, "out of memory allocating headers");
        return false;
    }

    size_t count  = 0u;
    bool   has_ct = false;

    for (size_t i = 0u; i < raw_headers->count; ++i) {
        const char* raw   = raw_headers->items[i];
        const char* colon = strchr(raw, ':');
        if (!colon) {
            snprintf(err_buf, err_cap, "invalid header '%s' (expected 'Name: Value')", raw);
            free_headers(hdrs, count);
            return false;
        }

        const char* name_start = raw;
        const char* name_end   = colon;
        while (name_start < name_end && (*name_start == ' ' || *name_start == '\t'))
            ++name_start;
        while (name_end > name_start && (name_end[-1] == ' ' || name_end[-1] == '\t'))
            --name_end;

        if (name_end == name_start) {
            snprintf(err_buf, err_cap, "empty header name in '%s'", raw);
            free_headers(hdrs, count);
            return false;
        }

        const char* val_start = colon + 1;
        while (*val_start == ' ' || *val_start == '\t')
            ++val_start;
        const char* val_end = val_start + strlen(val_start);
        while (val_end > val_start && (val_end[-1] == ' ' || val_end[-1] == '\t'))
            --val_end;

        char* name  = dup_slice(name_start, (size_t)(name_end - name_start));
        char* value = dup_slice(val_start, (size_t)(val_end - val_start));
        if (!name || !value) {
            free(name);
            free(value);
            free_headers(hdrs, count);
            snprintf(err_buf, err_cap, "out of memory parsing header");
            return false;
        }

        if (eq_ci(name, "content-type"))
            has_ct = true;

        hdrs[count].name  = name;
        hdrs[count].value = value;
        count++;
    }

    if (content_type != nullptr && *content_type != '\0' && !has_ct) {
        char* name  = dup_slice("Content-Type", 12u);
        char* value = dup_slice(content_type, strlen(content_type));
        if (!name || !value) {
            free(name);
            free(value);
            free_headers(hdrs, count);
            snprintf(err_buf, err_cap, "out of memory setting Content-Type");
            return false;
        }
        hdrs[count].name  = name;
        hdrs[count].value = value;
        count++;
    }

    *out_headers = hdrs;
    *out_count   = count;
    return true;
}

typedef struct FetchStreamCtx {
    FILE* out_fp;
    bool  include_headers;
    bool  status_printed;
    bool  header_sep_printed;
    bool  write_failed;
} FetchStreamCtx;

static void fetch_on_status(int status, const char* reason, const char* version, void* raw) {
    FetchStreamCtx* ctx = raw;
    if (!ctx->include_headers)
        return;
    fprintf(stdout, "%s %d %s\n", version ? version : "HTTP/1.1", status, reason ? reason : "");
    ctx->status_printed = true;
}

static void fetch_on_header(const char* name, const char* value, void* raw) {
    FetchStreamCtx* ctx = raw;
    if (!ctx->include_headers)
        return;
    fprintf(stdout, "%s: %s\n", name ? name : "", value ? value : "");
}

static bool fetch_on_body_chunk(const char* data, size_t len, void* raw) {
    FetchStreamCtx* ctx = raw;
    if (ctx->include_headers && !ctx->header_sep_printed) {
        fputc('\n', stdout);
        fflush(stdout);
        ctx->header_sep_printed = true;
    }
    if (len == 0u)
        return true;
    if (fwrite(data, 1u, len, ctx->out_fp) != len) {
        ctx->write_failed = true;
        return false;
    }
    return true;
}

typedef struct SsePrintCtx {
    bool include_headers;
} SsePrintCtx;

static void sse_on_open(int status, const SummaHttpHeader* headers, size_t header_count, void* raw) {
    SsePrintCtx* ctx = raw;
    if (!ctx->include_headers)
        return;
    fprintf(stdout, "HTTP/1.1 %d %s\n", status, summa_http_status_reason(status));
    for (size_t i = 0u; i < header_count; ++i)
        fprintf(stdout, "%s: %s\n", headers[i].name ? headers[i].name : "", headers[i].value ? headers[i].value : "");
    fputc('\n', stdout);
    fflush(stdout);
}

static bool sse_on_event(const SummaHttpSseEvent* ev, void* raw) {
    (void)raw;
    if (!ev)
        return true;
    if (ev->last_event_id_len > 0u)
        fprintf(stdout, "id: %.*s\n", (int)ev->last_event_id_len, ev->last_event_id);
    if (ev->event_len > 0u)
        fprintf(stdout, "event: %.*s\n", (int)ev->event_len, ev->event);

    const char* p   = ev->data;
    const char* end = ev->data + ev->data_len;
    if (ev->data_len == 0u) {
        fprintf(stdout, "data:\n");
    } else {
        while (p < end) {
            const char* nl = memchr(p, '\n', (size_t)(end - p));
            if (nl) {
                fprintf(stdout, "data: %.*s\n", (int)(nl - p), p);
                p = nl + 1;
                if (p == end)
                    fprintf(stdout, "data:\n");
            } else {
                fprintf(stdout, "data: %.*s\n", (int)(end - p), p);
                break;
            }
        }
    }
    fputc('\n', stdout);
    fflush(stdout);
    return true;
}

static void sse_on_comment(const char* comment, size_t len, void* raw) {
    SsePrintCtx* ctx = raw;
    if (!ctx->include_headers)
        return;
    fprintf(stdout, ": %.*s\n", (int)len, comment ? comment : "");
    fflush(stdout);
}

int main(int argc, char** argv) {
    const char*        method          = "GET";
    bool               method_set      = false;
    SummaCliStringList raw_headers     = {0};
    const char*        data            = nullptr;
    const char*        content_type    = nullptr;
    const char*        output_path     = nullptr;
    bool               no_redirects    = false;
    bool               sse_mode        = false;
    bool               include_headers = false;

    const SummaCliOptDef opts[] = {
        {
            .short_name    = 'X',
            .long_name     = "method",
            .value_name    = "METHOD",
            .help          = "HTTP request method (e.g. GET, POST, PUT, DELETE, QUERY)",
            .kind          = SUMMA_CLI_STRING,
            .default_value = {.str = "GET"},
            .out_set       = &method_set,
            .out_str       = &method,
        },
        {
            .short_name = 'H',
            .long_name  = "header",
            .value_name = "HEADER",
            .help       = "Add request header ('Name: Value')",
            .kind       = SUMMA_CLI_STRING_LIST,
            .out_list   = &raw_headers,
        },
        {
            .short_name = 'd',
            .long_name  = "data",
            .value_name = "DATA",
            .help       = "Request body data (defaults method to POST if -X is omitted)",
            .kind       = SUMMA_CLI_STRING,
            .out_str    = &data,
        },
        {
            .short_name = 'T',
            .long_name  = "content-type",
            .value_name = "TYPE",
            .help       = "Set Content-Type request header",
            .kind       = SUMMA_CLI_STRING,
            .out_str    = &content_type,
        },
        {
            .short_name = 'o',
            .long_name  = "output",
            .value_name = "FILE",
            .help       = "Stream response body directly to FILE",
            .kind       = SUMMA_CLI_STRING,
            .out_str    = &output_path,
        },
        {
            .long_name = "no-redirects",
            .help      = "Do not follow HTTP 3xx redirects",
            .kind      = SUMMA_CLI_BOOL,
            .out_bool  = &no_redirects,
        },
        {
            .long_name = "sse",
            .help      = "Subscribe to a Server-Sent Events (text/event-stream) endpoint",
            .kind      = SUMMA_CLI_BOOL,
            .out_bool  = &sse_mode,
        },
        {
            .short_name = 'i',
            .long_name  = "include",
            .help       = "Print HTTP response status line and headers",
            .kind       = SUMMA_CLI_BOOL,
            .out_bool   = &include_headers,
        },
    };

    const SummaCliApp app = {
        .name             = "summa-http-fetch",
        .version          = "1.0.0",
        .summary          = "Zero-dependency HTTP/1.1 & SSE fetch CLI built on summa/http/http_client.h",
        .options          = opts,
        .option_count     = sizeof(opts) / sizeof(opts[0]),
        .min_positionals  = 1u,
        .max_positionals  = 1u,
        .positional_usage = "<url>",
    };

    SummaCliResult parsed = summa_cli_parse(&app, argc, argv);
    if (parsed.status == SUMMA_CLI_HELP) {
        printf("%s", parsed.help_text);
        summa_cli_result_free(&parsed);
        return 0;
    }
    if (parsed.status == SUMMA_CLI_VERSION) {
        printf("%s %s\n", app.name, app.version);
        summa_cli_result_free(&parsed);
        return 0;
    }
    if (parsed.status != SUMMA_CLI_OK) {
        fprintf(stderr, "error: %s\n", parsed.error_message);
        summa_cli_print_help(&app, nullptr, stderr);
        summa_cli_result_free(&parsed);
        return 2;
    }

    const char* url = parsed.positionals[0];

    struct sigaction sa = {0};
    sa.sa_handler       = handle_sig;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, nullptr);
    sigaction(SIGTERM, &sa, nullptr);

    SummaHttpHeader* headers      = nullptr;
    size_t           header_count = 0u;
    char             hdr_err[256] = {0};
    if (!parse_header_list(&raw_headers, content_type, &headers, &header_count, hdr_err, sizeof(hdr_err))) {
        fprintf(stderr, "error: %s\n", hdr_err);
        summa_cli_result_free(&parsed);
        return 2;
    }

    int exit_code = 0;

    if (sse_mode) {
        SsePrintCtx              sse_ctx = {.include_headers = include_headers};
        SummaHttpClientSseConfig sse_cfg = {
            .url          = url,
            .headers      = headers,
            .header_count = header_count,
            .cancel       = &FETCH_CANCEL,
            .on_event     = sse_on_event,
            .on_comment   = sse_on_comment,
            .on_open      = sse_on_open,
            .userdata     = &sse_ctx,
        };
        SummaHttpClientError err = summa_http_client_sse_connect(&sse_cfg);
        if (err != SUMMA_HTTP_CLIENT_OK &&
            !(err == SUMMA_HTTP_CLIENT_ERR_CANCELLED && atomic_load_explicit(&FETCH_CANCEL, memory_order_relaxed))) {
            fprintf(stderr, "error: SSE connection failed: %s\n", summa_http_client_error_name(err));
            exit_code = 1;
        }
    } else {
        if (!method_set && data != nullptr)
            method = "POST";

        FILE* out_fp     = stdout;
        bool  close_file = false;
        if (output_path != nullptr) {
            out_fp = fopen(output_path, "wb");
            if (!out_fp) {
                fprintf(stderr, "error: failed to open output file '%s'\n", output_path);
                free_headers(headers, header_count);
                summa_cli_result_free(&parsed);
                return 1;
            }
            close_file = true;
        }

        SummaHttpClientResponse resp;
        summa_http_client_response_init(&resp);
        SummaHttpClientError err = SUMMA_HTTP_CLIENT_OK;

        bool simple_download =
            close_file && !no_redirects && !include_headers && data == nullptr && eq_ci(method, "GET");

        if (simple_download) {
            err = summa_http_client_download_file(url, out_fp, headers, header_count, &resp);
        } else {
            SummaHttpClientRequest req = summa_http_client_request_default();
            req.method                 = method;
            req.url                    = url;
            req.headers                = headers;
            req.header_count           = header_count;
            req.body                   = data;
            req.body_len               = data ? strlen(data) : 0u;
            req.disable_redirects      = no_redirects;
            req.cancel                 = &FETCH_CANCEL;

            FetchStreamCtx stream_ctx = {
                .out_fp             = out_fp,
                .include_headers    = include_headers,
                .status_printed     = false,
                .header_sep_printed = false,
                .write_failed       = false,
            };

            SummaHttpClientCallbacks cbs = {
                .on_status     = fetch_on_status,
                .on_header     = fetch_on_header,
                .on_body_chunk = fetch_on_body_chunk,
            };

            err = summa_http_client_perform(&req, &cbs, &stream_ctx, &resp);
            if (err == SUMMA_HTTP_CLIENT_OK) {
                if (include_headers && stream_ctx.status_printed && !stream_ctx.header_sep_printed)
                    fputc('\n', stdout);
                if (fflush(out_fp) != 0)
                    stream_ctx.write_failed = true;
            }
            if (stream_ctx.write_failed && err == SUMMA_HTTP_CLIENT_OK)
                err = SUMMA_HTTP_CLIENT_ERR_IO;
        }

        if (close_file && fclose(out_fp) != 0 && err == SUMMA_HTTP_CLIENT_OK)
            err = SUMMA_HTTP_CLIENT_ERR_IO;

        if (err != SUMMA_HTTP_CLIENT_OK) {
            const char* detail = resp.error_message[0] ? resp.error_message : summa_http_client_error_name(err);
            fprintf(stderr, "error: request failed (%s): %s\n", summa_http_client_error_name(err), detail);
            exit_code = 1;
        }

        summa_http_client_response_free(&resp);
    }

    free_headers(headers, header_count);
    summa_cli_result_free(&parsed);
    return exit_code;
}
