#ifndef BRED_BRED_HTTP_H
#define BRED_BRED_HTTP_H

/*
 * bred/bred_http.h — one http:// request on a background thread that behaves like `curl --include`: the response head
 * and body are written to a pipe and an error message to a second one. bred_process.c treats it as a process.
 */

#include <komodo/km_cartridge.h>
#include <stdint.h>

typedef struct BredHttpTask BredHttpTask;

enum {
    BRED_HTTP_EXIT_FAILED  = 1,
    BRED_HTTP_EXIT_TIMEOUT = 28, /* same as curl */
};

/* `headers` is a list of (name . value) string pairs, `body` may be null, and `timeout_ms` <= 0 means no limit.
 * The caller owns the non-blocking read ends. Null when out of resources. */
BredHttpTask* bred_http_start(const char*        method,
                              const char*        url,
                              const KmHostValue* headers,
                              const char*        body,
                              int64_t            timeout_ms,
                              int*               out_fd,
                              int*               err_fd);
/* Does not wait. The task ends shortly after. */
void bred_http_cancel(BredHttpTask* task);
/* Non-blocking. True once the request is over (or *task is null); frees it and sets *task to null. */
bool bred_http_reap(BredHttpTask** task, int* out_exit_code);
/* Cancels, waits, and frees. */
void bred_http_stop(BredHttpTask** task);

#endif /* BRED_BRED_HTTP_H */
