#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#if defined(__linux__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#define _XOPEN_SOURCE 700
#define _POSIX_C_SOURCE 200809L

#include <bred/bred_http.h>
#include <bred/bred_subprocess.h>
#include <errno.h>
#include <limits.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/http/http_client.h>
#include <unistd.h>

enum {
    BRED_HTTP_CONNECT_MS     = 15000,
    BRED_HTTP_CANCEL_POLL_MS = 50,
};

struct BredHttpTask {
    pthread_t   thread;
    atomic_bool cancel;
    atomic_bool done; /* set last, after everything was written */
    /* Private copies. The thread must not touch interpreter values. */
    char*            method;
    char*            url;
    char*            body;
    SummaHttpHeader* headers;
    size_t           header_count;
    int              timeout_ms;
    int              out_fd;
    int              err_fd;
    bool             head_open; /* the blank line after the headers is still owed */
    int              exit_code;
};

static bool bred_http_write(BredHttpTask* t, int fd, const char* data, size_t len) {
    while (len > 0u) {
        if (atomic_load(&t->cancel))
            return false;
        const ssize_t n = write(fd, data, len);
        if (n > 0) {
            data += n;
            len -= (size_t)n;
        } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            struct pollfd pfd = {.fd = fd, .events = POLLOUT};
            (void)poll(&pfd, 1u, BRED_HTTP_CANCEL_POLL_MS);
        } else if (n == 0 || errno != EINTR) {
            return false;
        }
    }
    return true;
}

static void bred_http_puts(BredHttpTask* t, const char* text) {
    (void)bred_http_write(t, t->out_fd, text, strlen(text));
}

static void bred_http_on_status(int status, const char* reason, const char* version, void* ctx) {
    BredHttpTask* t = ctx;
    char          code[16];
    snprintf(code, sizeof(code), " %d ", status);
    bred_http_puts(t, version ? version : "HTTP/1.1");
    bred_http_puts(t, code);
    bred_http_puts(t, reason ? reason : "");
    bred_http_puts(t, "\r\n");
    t->head_open = true;
}

static void bred_http_on_header(const char* name, const char* value, void* ctx) {
    BredHttpTask* t = ctx;
    bred_http_puts(t, name);
    bred_http_puts(t, ": ");
    bred_http_puts(t, value ? value : "");
    bred_http_puts(t, "\r\n");
}

static void bred_http_close_head(BredHttpTask* t) {
    if (t->head_open)
        bred_http_puts(t, "\r\n");
    t->head_open = false;
}

static bool bred_http_on_chunk(const char* data, size_t len, void* ctx) {
    BredHttpTask* t = ctx;
    bred_http_close_head(t);
    return bred_http_write(t, t->out_fd, data, len);
}

static void* bred_http_thread(void* arg) {
    BredHttpTask* t = arg;
    /* A reader that went away has to fail the write, not kill the editor. */
    sigset_t block;
    sigemptyset(&block);
    sigaddset(&block, SIGPIPE);
    (void)pthread_sigmask(SIG_BLOCK, &block, nullptr);

    /* Redirects are the caller's business: following one could hand its credentials to another host. */
    const SummaHttpClientRequest req = {
        .method                  = t->method,
        .url                     = t->url,
        .headers                 = t->headers,
        .header_count            = t->header_count,
        .body                    = t->body,
        .body_len                = t->body ? strlen(t->body) : 0u,
        .connect_timeout_ms      = BRED_HTTP_CONNECT_MS,
        .read_timeout_ms         = INT_MAX, /* 0 means a 10 second default, and a stream may be quiet for longer */
        .total_timeout_ms        = t->timeout_ms,
        .disable_redirects       = true,
        .disable_auto_decompress = true,
        .cancel                  = &t->cancel,
    };
    const SummaHttpClientCallbacks cbs = {
        .on_status     = bred_http_on_status,
        .on_header     = bred_http_on_header,
        .on_body_chunk = bred_http_on_chunk,
    };
    SummaHttpClientResponse    resp   = {0};
    const SummaHttpClientError result = summa_http_client_perform(&req, &cbs, t, &resp);
    bred_http_close_head(t);
    if (result != SUMMA_HTTP_CLIENT_OK) {
        const char* why = resp.error_message[0] ? resp.error_message : summa_http_client_error_name(result);
        (void)bred_http_write(t, t->err_fd, why, strlen(why));
        t->exit_code = result == SUMMA_HTTP_CLIENT_ERR_TIMEOUT ? BRED_HTTP_EXIT_TIMEOUT : BRED_HTTP_EXIT_FAILED;
    }
    summa_http_client_response_free(&resp);
    atomic_store(&t->done, true);
    return nullptr;
}

static void bred_http_free(BredHttpTask* t) {
    bred_subprocess_close(&t->out_fd);
    bred_subprocess_close(&t->err_fd);
    for (size_t i = 0u; i < t->header_count; ++i) {
        free(t->headers[i].name);
        free(t->headers[i].value);
    }
    free(t->headers);
    free(t->method);
    free(t->url);
    free(t->body);
    free(t);
}

static bool bred_http_copy_headers(BredHttpTask* t, const KmHostValue* headers) {
    const size_t n = headers->kind == KM_HOST_LIST ? headers->as.list.count : 0u;
    t->headers     = calloc(n + 1u, sizeof(*t->headers));
    for (size_t i = 0u; t->headers && i < n; ++i) {
        const KmHostValue* h = &headers->as.list.items[i];
        if (h->kind != KM_HOST_PAIR || h->as.pair.car->kind != KM_HOST_STRING ||
            h->as.pair.cdr->kind != KM_HOST_STRING)
            return false;
        t->headers[i] =
            (SummaHttpHeader){.name = strdup(h->as.pair.car->as.string), .value = strdup(h->as.pair.cdr->as.string)};
        t->header_count++;
        if (!t->headers[i].name || !t->headers[i].value)
            return false;
    }
    return t->headers != nullptr;
}

BredHttpTask* bred_http_start(const char*        method,
                              const char*        url,
                              const KmHostValue* headers,
                              const char*        body,
                              int64_t            timeout_ms,
                              int*               out_fd,
                              int*               err_fd) {
    BredHttpTask* t = calloc(1u, sizeof(*t));
    if (!t)
        return nullptr;
    int out_pipe[2] = {-1, -1};
    int err_pipe[2] = {-1, -1};
    t->method       = strdup(method);
    t->url          = strdup(url);
    t->body         = body ? strdup(body) : nullptr;
    t->timeout_ms   = timeout_ms <= 0 ? 0 : timeout_ms > INT_MAX ? INT_MAX : (int)timeout_ms;
    bool ok         = t->method && t->url && (!body || t->body) && bred_http_copy_headers(t, headers);
    ok              = ok && bred_subprocess_open_pipe(out_pipe) && bred_subprocess_open_pipe(err_pipe);
    t->out_fd       = out_pipe[1];
    t->err_fd       = err_pipe[1];
    if (!ok || pthread_create(&t->thread, nullptr, bred_http_thread, t) != 0) {
        bred_subprocess_close(&out_pipe[0]);
        bred_subprocess_close(&err_pipe[0]);
        bred_http_free(t);
        return nullptr;
    }
    *out_fd = out_pipe[0];
    *err_fd = err_pipe[0];
    return t;
}

void bred_http_cancel(BredHttpTask* task) {
    if (task)
        atomic_store(&task->cancel, true);
}

bool bred_http_reap(BredHttpTask** task, int* out_exit_code) {
    BredHttpTask* t = *task;
    if (!t)
        return true;
    if (!atomic_load(&t->done))
        return false;
    (void)pthread_join(t->thread, nullptr);
    *out_exit_code = t->exit_code;
    bred_http_free(t);
    *task = nullptr;
    return true;
}

/* ponytail: a name lookup cannot be interrupted, so quitting during one waits for the resolver. Detach the thread if
 * that ever matters. */
void bred_http_stop(BredHttpTask** task) {
    if (!*task)
        return;
    bred_http_cancel(*task);
    (void)pthread_join((*task)->thread, nullptr);
    bred_http_free(*task);
    *task = nullptr;
}
