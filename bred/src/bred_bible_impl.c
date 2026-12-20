#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if defined(__linux__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

/*
 * Single-TU implementation host for Summa headers used by bred/bible that are
 * not already instantiated inside komodo/src/km_summa_impl.c.
 *
 * WORKER_POOL, ARENA, JSON, REGEX, DEFLATE, PNG, ZIP, TTF, and IMAGE live in
 * komodo/src/km_summa_impl.c and must not be defined here.
 */

#define SUMMA_USFM_IMPLEMENTATION
#include <summa/usfm/usfm.h>

#define SUMMA_CRYPTO_IMPLEMENTATION
#include <summa/crypto/crypto.h>

#define SUMMA_UTF8_IMPLEMENTATION
#include <summa/utf8/utf8.h>

#define SUMMA_HTTP_IMPLEMENTATION
#define SUMMA_HTTP_HEADERS_IMPLEMENTATION
#define SUMMA_HTTP_JSON_IMPLEMENTATION
#define SUMMA_HTTP_FORM_IMPLEMENTATION
#define SUMMA_HTTP_STREAM_IMPLEMENTATION
#define SUMMA_HTTP_SSE_IMPLEMENTATION
#define SUMMA_HTTP_WS_IMPLEMENTATION
#define SUMMA_HTTP_CLIENT_IMPLEMENTATION
#include <summa/http/http_client.h>

#define SUMMA_X509_IMPLEMENTATION
#define SUMMA_TLS13_IMPLEMENTATION
#define SUMMA_HTTP_TLS_IMPLEMENTATION
#include <summa/http/http_tls.h>
