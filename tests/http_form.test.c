#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#define SUMMA_SCHEME_THREADSAFE
#define SUMMA_WORKER_POOL_IMPLEMENTATION
#define SUMMA_HTTP_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_HTTP_SCHEME_IMPLEMENTATION
#define SUMMA_HTTP_FORM_IMPLEMENTATION
#define SUMMA_HTTP_FORM_SCHEME_IMPLEMENTATION

#include <summa/http/http_scheme.h>
#include <summa/http/http_form.h>
#include <summa/http/http_form.h> /* verify include guard */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <arpa/inet.h>
#include <netdb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

/* ── Scoped Resource Helpers ──────────────────────────────────────────────── */

typedef char* ScopedStr;
static void   free_scoped_str(ScopedStr s) {
    free(s);
}
#define SCOPED_STR(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedStr, var, (init), free_scoped_str)

typedef SummaHttpFormParams* ScopedFormParams;
static SummaHttpFormParams*  alloc_form_params(void) {
    SummaHttpFormParams* p = calloc(1u, sizeof(*p));
    if (p)
        summa_http_form_params_init(p);
    return p;
}
static void destroy_form_params(ScopedFormParams p) {
    summa_http_form_params_free(p);
    free(p);
}
#define SCOPED_FORM_PARAMS(var) \
    SUMMA_TEST_SCOPED_VALUE(ScopedFormParams, var, alloc_form_params(), destroy_form_params)

typedef SummaHttpMultipartForm* ScopedMpForm;
static SummaHttpMultipartForm*  alloc_mp_form(void) {
    SummaHttpMultipartForm* f = calloc(1u, sizeof(*f));
    if (f)
        summa_http_multipart_form_init(f);
    return f;
}
static void destroy_mp_form(ScopedMpForm f) {
    summa_http_multipart_form_free(f);
    free(f);
}
#define SCOPED_MP_FORM(var) SUMMA_TEST_SCOPED_VALUE(ScopedMpForm, var, alloc_mp_form(), destroy_mp_form)

typedef SummaHttpMultipartStream* ScopedMpStream;
static SummaHttpMultipartStream*  alloc_mp_stream(void) {
    return calloc(1u, sizeof(SummaHttpMultipartStream));
}
static void destroy_mp_stream(ScopedMpStream s) {
    summa_http_multipart_stream_free(s);
    free(s);
}
#define SCOPED_MP_STREAM(var) SUMMA_TEST_SCOPED_VALUE(ScopedMpStream, var, alloc_mp_stream(), destroy_mp_stream)

typedef SummaHttpRequest* ScopedHttpReq;
static SummaHttpRequest*  alloc_http_req(void) {
    SummaHttpRequest* r = calloc(1u, sizeof(*r));
    if (r)
        summa_http_request_init(r);
    return r;
}
static void destroy_http_req(ScopedHttpReq r) {
    summa_http_request_free(r);
    free(r);
}
#define SCOPED_HTTP_REQ(var) SUMMA_TEST_SCOPED_VALUE(ScopedHttpReq, var, alloc_http_req(), destroy_http_req)

typedef SummaHttpServer* ScopedHttpSrv;
static void              destroy_http_srv(ScopedHttpSrv s) {
    summa_http_server_destroy(s);
}
#define SCOPED_HTTP_SRV(var, cfg) \
    SUMMA_TEST_SCOPED_VALUE(ScopedHttpSrv, var, summa_http_server_create(cfg), destroy_http_srv)

typedef SummaSchemeEnvironment ScopedScmEnv;
static void                    destroy_scm_env(ScopedScmEnv e) {
    if (e) {
        summa_scheme_environment_release(e);
        summa_scheme_collect_cycles();
    }
    summa_http_scheme_shutdown_all();
}
#define SCOPED_SCM_ENV(var) \
    SUMMA_TEST_SCOPED_VALUE(ScopedScmEnv, var, summa_scheme_environment_make_global(), destroy_scm_env)

typedef SummaSchemeValue* ScopedScmVal;
static SummaSchemeValue*  alloc_scm_val(void) {
    SummaSchemeValue* v = calloc(1u, sizeof(*v));
    if (v)
        *v = summa_make_scheme_unspecified();
    return v;
}
static void destroy_scm_val(ScopedScmVal v) {
    if (v) {
        summa_scheme_value_free(v);
        free(v);
    }
}
#define SCOPED_SCM_VAL(var) SUMMA_TEST_SCOPED_VALUE(ScopedScmVal, var, alloc_scm_val(), destroy_scm_val)

/* ── TCP Loopback Helper ──────────────────────────────────────────────────── */

static bool
tcp_roundtrip(uint16_t port, const char* req_bytes, size_t req_len, char* out, size_t out_cap, size_t* out_len) {
    char pstr[16];
    snprintf(pstr, sizeof(pstr), "%u", (unsigned)port);
    struct addrinfo  hints = {.ai_family = AF_UNSPEC, .ai_socktype = SOCK_STREAM};
    struct addrinfo* res   = nullptr;
    if (getaddrinfo("127.0.0.1", pstr, &hints, &res) != 0 || !res)
        return false;

    int fd = -1;
    for (struct addrinfo* it = res; it; it = it->ai_next) {
        fd = socket(it->ai_family, it->ai_socktype, it->ai_protocol);
        if (fd < 0)
            continue;
        if (connect(fd, it->ai_addr, it->ai_addrlen) == 0)
            break;
        close(fd);
        fd = -1;
    }
    freeaddrinfo(res);
    if (fd < 0)
        return false;

    size_t sent = 0u;
    while (sent < req_len) {
        ssize_t n = send(fd, req_bytes + sent, req_len - sent, 0);
        if (n <= 0) {
            close(fd);
            return false;
        }
        sent += (size_t)n;
    }

    size_t used = 0u;
    while (used + 1u < out_cap) {
        ssize_t n = recv(fd, out + used, out_cap - 1u - used, 0);
        if (n <= 0)
            break;
        used += (size_t)n;
    }
    out[used] = '\0';
    if (out_len)
        *out_len = used;
    close(fd);
    return used > 0u;
}

/* ── 1. Percent-Encoding & Decoding Tests ─────────────────────────────────── */

void test_percent_encode_decode(void) {
    /* Space encoding: + vs %20 */
    char*  enc     = nullptr;
    size_t enc_len = 0u;
    SUMMA_TEST_ASSERT(summa_http_percent_encode("hello world+more", 16u, true, &enc, &enc_len));
    SCOPED_STR(s_plus, enc) {
        SUMMA_TEST_ASSERT_EQ(18u, enc_len);
        SUMMA_TEST_ASSERT_EQ_STR("hello+world%2Bmore", s_plus);
    }

    SUMMA_TEST_ASSERT(summa_http_percent_encode("hello world+more", 16u, false, &enc, &enc_len));
    SCOPED_STR(s_pct, enc) {
        SUMMA_TEST_ASSERT_EQ(20u, enc_len);
        SUMMA_TEST_ASSERT_EQ_STR("hello%20world%2Bmore", s_pct);
    }

    /* Unreserved characters left untouched; binary NUL & UTF-8 bytes encoded uppercase */
    static const char BIN_IN[] = {'A', 'z', '0', '9', '-', '_', '.', '~', '\0', (char)0xC3, (char)0xA9};
    SUMMA_TEST_ASSERT(summa_http_percent_encode(BIN_IN, sizeof(BIN_IN), false, &enc, &enc_len));
    SCOPED_STR(s_bin_enc, enc) {
        SUMMA_TEST_ASSERT_EQ_STR("Az09-_.~%00%C3%A9", s_bin_enc);
        char*  dec     = nullptr;
        size_t dec_len = 0u;
        SUMMA_TEST_ASSERT(summa_http_percent_decode(s_bin_enc, enc_len, false, &dec, &dec_len));
        SCOPED_STR(s_bin_dec, dec) {
            SUMMA_TEST_ASSERT_EQ(sizeof(BIN_IN), dec_len);
            SUMMA_TEST_ASSERT_EQ(0, memcmp(BIN_IN, s_bin_dec, sizeof(BIN_IN)));
        }
    }

    /* Decoding: plus_as_space true vs false, mixed case hex */
    char*  dec     = nullptr;
    size_t dec_len = 0u;
    SUMMA_TEST_ASSERT(summa_http_percent_decode("a+b%20c%2f%2F", 13u, true, &dec, &dec_len));
    SCOPED_STR(d1, dec) {
        SUMMA_TEST_ASSERT_EQ(7u, dec_len);
        SUMMA_TEST_ASSERT_EQ_STR("a b c//", d1);
    }
    SUMMA_TEST_ASSERT(summa_http_percent_decode("a+b%20c", 7u, false, &dec, &dec_len));
    SCOPED_STR(d2, dec) {
        SUMMA_TEST_ASSERT_EQ(5u, dec_len);
        SUMMA_TEST_ASSERT_EQ_STR("a+b c", d2);
    }

    /* Empty inputs */
    SUMMA_TEST_ASSERT(summa_http_percent_decode("", 0u, true, &dec, &dec_len));
    SCOPED_STR(d_empty, dec) {
        SUMMA_TEST_ASSERT_EQ(0u, dec_len);
        SUMMA_TEST_ASSERT_EQ_STR("", d_empty);
    }

    /* Malformed % sequences strictly rejected */
    static const char* const BAD_PCT[] = {
        "%",
        "%2",
        "abc%",
        "abc%2",
        "%ZZ",
        "%2G",
        "%G2",
        "%-1",
        "% 0",
        "ok%20bad%1",
    };
    for (size_t i = 0u; i < sizeof(BAD_PCT) / sizeof(BAD_PCT[0]); ++i) {
        char*  out     = (char*)0x1;
        size_t out_len = 99u;
        SUMMA_TEST_ASSERT(!summa_http_percent_decode(BAD_PCT[i], strlen(BAD_PCT[i]), true, &out, &out_len));
        SUMMA_TEST_ASSERT_NULL(out);
        SUMMA_TEST_ASSERT_EQ(0u, out_len);
    }
    SUMMA_TEST_ASSERT(!summa_http_percent_decode(nullptr, 3u, true, &dec, &dec_len));
    SUMMA_TEST_ASSERT(!summa_http_percent_encode(nullptr, 3u, true, &enc, &enc_len));
}

/* ── 2. URL-Encoded Form & Query Params Tests ─────────────────────────────── */

void test_form_urlencoded_parse_encode(void) {
    /* Repeated keys, empty values, '=' inside value, empty segments */
    static const char RAW[] = "&tag=alpha&tag=beta+two&tag=gamma%21&empty=&bare&=onlyval&expr=a=b=c&&";
    SCOPED_FORM_PARAMS(p) {
        SUMMA_TEST_ASSERT(summa_http_form_parse(RAW, strlen(RAW), 16u, p));
        SUMMA_TEST_ASSERT_EQ(7u, p->count);
        SUMMA_TEST_ASSERT_EQ_STR("alpha", summa_http_form_get(p, "tag"));
        SUMMA_TEST_ASSERT_EQ_STR("", summa_http_form_get(p, "empty"));
        SUMMA_TEST_ASSERT_EQ_STR("", summa_http_form_get(p, "bare"));
        SUMMA_TEST_ASSERT_EQ_STR("onlyval", summa_http_form_get(p, ""));
        SUMMA_TEST_ASSERT_EQ_STR("a=b=c", summa_http_form_get(p, "expr"));
        SUMMA_TEST_ASSERT_NULL(summa_http_form_get(p, "missing"));

        const char* tags[2] = {nullptr, nullptr};
        SUMMA_TEST_ASSERT_EQ(3u, summa_http_form_get_all(p, "tag", tags, 2u));
        SUMMA_TEST_ASSERT_EQ_STR("alpha", tags[0]);
        SUMMA_TEST_ASSERT_EQ_STR("beta two", tags[1]);

        const char* all_tags[4] = {};
        SUMMA_TEST_ASSERT_EQ(3u, summa_http_form_get_all(p, "tag", all_tags, 4u));
        SUMMA_TEST_ASSERT_EQ_STR("gamma!", all_tags[2]);
    }

    /* max_fields bound & malformed rejection */
    SCOPED_FORM_PARAMS(p) {
        SUMMA_TEST_ASSERT(!summa_http_form_parse("a=1&b=2&c=3", 11u, 2u, p));
        SUMMA_TEST_ASSERT_EQ(0u, p->count);
        SUMMA_TEST_ASSERT(!summa_http_form_parse("a=%ZZ", 5u, 10u, p));
        SUMMA_TEST_ASSERT(!summa_http_form_parse("%2=1", 4u, 10u, p));
    }
    SCOPED_FORM_PARAMS(p) {
        SUMMA_TEST_ASSERT(summa_http_form_parse("a=1&b=2&c=3", 11u, 3u, p));
        SUMMA_TEST_ASSERT_EQ(3u, p->count);
    }

    /* Request query & form helpers + Content-Type validation */
    static const char FORM_REQ[] = "POST /submit?page=2&tag=c23&tag=web HTTP/1.1\r\n"
                                   "Host: localhost\r\n"
                                   "Content-Type: APPLICATION/X-WWW-FORM-URLENCODED; charset=utf-8\r\n"
                                   "Content-Length: 29\r\n\r\n"
                                   "user=ada+lovelace&role=author";
    SCOPED_HTTP_REQ(req)
    SCOPED_FORM_PARAMS(qp)
    SCOPED_FORM_PARAMS(fp) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_PARSE_OK,
                             summa_http_parse_request(FORM_REQ, strlen(FORM_REQ), 65536u, 65536u, req, nullptr));
        SUMMA_TEST_ASSERT(summa_http_request_query_params(req, 16u, qp));
        SUMMA_TEST_ASSERT_EQ_STR("2", summa_http_form_get(qp, "page"));
        SUMMA_TEST_ASSERT_EQ(2u, summa_http_form_get_all(qp, "tag", nullptr, 0u));

        SUMMA_TEST_ASSERT(summa_http_request_form_params(req, 16u, fp));
        SUMMA_TEST_ASSERT_EQ_STR("ada lovelace", summa_http_form_get(fp, "user"));
        SUMMA_TEST_ASSERT_EQ_STR("author", summa_http_form_get(fp, "role"));
    }

    /* Non-form Content-Type rejected */
    static const char JSON_REQ[] = "POST /submit HTTP/1.1\r\n"
                                   "Content-Type: application/json\r\n"
                                   "Content-Length: 7\r\n\r\n"
                                   "{\"a\":1}";
    SCOPED_HTTP_REQ(req)
    SCOPED_FORM_PARAMS(fp) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_PARSE_OK,
                             summa_http_parse_request(JSON_REQ, strlen(JSON_REQ), 65536u, 65536u, req, nullptr));
        SUMMA_TEST_ASSERT(!summa_http_request_form_params(req, 16u, fp));
    }

    static const char EXTRA_CT_REQ[] = "POST /submit HTTP/1.1\r\n"
                                       "Content-Type: application/x-www-form-urlencoded-extra\r\n"
                                       "Content-Length: 3\r\n\r\n"
                                       "a=1";
    SCOPED_HTTP_REQ(req)
    SCOPED_FORM_PARAMS(fp) {
        SUMMA_TEST_ASSERT_EQ(
            SUMMA_HTTP_PARSE_OK,
            summa_http_parse_request(EXTRA_CT_REQ, strlen(EXTRA_CT_REQ), 65536u, 65536u, req, nullptr));
        SUMMA_TEST_ASSERT(!summa_http_request_form_params(req, 16u, fp));
    }

    /* Form encode roundtrip with binary NUL */
    char               bin_val[] = {'v', '\0', '1'};
    SummaHttpFormField fields[]  = {
        {.name = "q", .name_len = 1u, .value = "hello world&more", .value_len = 16u},
        {.name = "tag", .name_len = 3u, .value = "a", .value_len = 1u},
        {.name = "tag", .name_len = 3u, .value = bin_val, .value_len = sizeof(bin_val)},
    };
    char*  encoded = nullptr;
    size_t enc_len = 0u;
    SUMMA_TEST_ASSERT(summa_http_form_encode(fields, 3u, &encoded, &enc_len));
    SCOPED_STR(owned_enc, encoded) {
        SUMMA_TEST_ASSERT_EQ_STR("q=hello+world%26more&tag=a&tag=v%001", owned_enc);
        SCOPED_FORM_PARAMS(rt) {
            SUMMA_TEST_ASSERT(summa_http_form_parse(owned_enc, enc_len, 16u, rt));
            SUMMA_TEST_ASSERT_EQ(3u, rt->count);
            SUMMA_TEST_ASSERT_EQ_STR("hello world&more", rt->fields[0].value);
            SUMMA_TEST_ASSERT_EQ(3u, rt->fields[2].value_len);
            SUMMA_TEST_ASSERT_EQ(0, memcmp(bin_val, rt->fields[2].value, 3u));
        }
    }
}

/* ── 3. Multipart Boundary Extraction Tests ───────────────────────────────── */

void test_multipart_boundary_extraction(void) {
    char   b[128];
    size_t blen = 0u;

    SUMMA_TEST_ASSERT(
        summa_http_multipart_extract_boundary("multipart/form-data; boundary=abc123", b, sizeof(b), &blen));
    SUMMA_TEST_ASSERT_EQ(6u, blen);
    SUMMA_TEST_ASSERT_EQ_STR("abc123", b);

    SUMMA_TEST_ASSERT(summa_http_multipart_extract_boundary(
        "  MULTIPART/FORM-DATA ; charset=utf-8 ; BOUNDARY=\"quoted boundary\" ; x=1 ", b, sizeof(b), &blen));
    SUMMA_TEST_ASSERT_EQ_STR("quoted boundary", b);

    /* Quoted parameter with decoy boundary inside quotes */
    SUMMA_TEST_ASSERT(summa_http_multipart_extract_boundary(
        "multipart/form-data; note=\"foo; boundary=fake\"; boundary=\"real\\\"b\"", b, sizeof(b), &blen));
    SUMMA_TEST_ASSERT_EQ_STR("real\"b", b);

    /* Invalid cases */
    SUMMA_TEST_ASSERT(!summa_http_multipart_extract_boundary("text/plain; boundary=abc", b, sizeof(b), &blen));
    SUMMA_TEST_ASSERT(!summa_http_multipart_extract_boundary("multipart/form-data", b, sizeof(b), &blen));
    SUMMA_TEST_ASSERT(!summa_http_multipart_extract_boundary("multipart/form-data; boundary=", b, sizeof(b), &blen));
    SUMMA_TEST_ASSERT(
        !summa_http_multipart_extract_boundary("multipart/form-data; boundary=\"\"", b, sizeof(b), &blen));
    SUMMA_TEST_ASSERT(
        !summa_http_multipart_extract_boundary("multipart/form-data; boundary=\"unterminated", b, sizeof(b), &blen));
    SUMMA_TEST_ASSERT(
        !summa_http_multipart_extract_boundary("multipart/form-data; boundary=\"trailing \"", b, sizeof(b), &blen));

    /* Boundary > 70 bytes rejected */
    static const char LONG_CT[] =
        "multipart/form-data; boundary=01234567890123456789012345678901234567890123456789012345678901234567890";
    SUMMA_TEST_ASSERT(!summa_http_multipart_extract_boundary(LONG_CT, b, sizeof(b), &blen));

    /* Buffer too small */
    char tiny[4];
    SUMMA_TEST_ASSERT(
        !summa_http_multipart_extract_boundary("multipart/form-data; boundary=abcdef", tiny, sizeof(tiny), &blen));
}

/* ── 4. Multipart Buffered Parse & Encode Tests ───────────────────────────── */

void test_multipart_buffered_parse_and_encode(void) {
    /* 4a. Preamble (with false boundary prefix), quoted boundary, RFC 5987 filename*,
     *     binary NUL bytes, false boundary strings inside part data, empty part, epilogue. */
    static const char CT[]          = "multipart/form-data; boundary=\"BOUND42\"";
    static const char BODY_PREFIX[] = "This preamble is ignored.\r\n"
                                      "--BOUND42fake\r\n"
                                      "--BOUND42\r\n"
                                      "Content-Disposition: form-data; name=\"title\"\r\n"
                                      "X-Custom:   value-one \r\n"
                                      "\r\n"
                                      "hello\r\n--BOUND42notyet\r\n--BOUND42-x\r\n--BOUND42--x\r\n"
                                      "--BOUND42\r\n"
                                      "Content-Disposition: form-data; name=\"empty\"\r\n"
                                      "\r\n"
                                      "\r\n"
                                      "--BOUND42\r\n"
                                      "Content-Disposition: form-data; name=\"file\"; filename=\"fallback.bin\"; "
                                      "filename*=UTF-8''%E2%82%AC%20data.bin\r\n"
                                      "Content-Type: application/octet-stream\r\n"
                                      "\r\n";
    static const char BIN_DATA[]    = {'A', '\0', 'B', '\r', '\n', '\0', (char)0xFF, '\r', 'Z'};
    static const char BODY_TAIL[]   = "\r\n--BOUND42--\r\nIgnored epilogue text here";

    size_t total_len = (sizeof(BODY_PREFIX) - 1u) + sizeof(BIN_DATA) + (sizeof(BODY_TAIL) - 1u);
    SCOPED_STR(raw_body, malloc(total_len)) {
        SUMMA_TEST_ASSERT_NOT_NULL(raw_body);
        size_t off = 0u;
        memcpy(raw_body + off, BODY_PREFIX, sizeof(BODY_PREFIX) - 1u);
        off += sizeof(BODY_PREFIX) - 1u;
        memcpy(raw_body + off, BIN_DATA, sizeof(BIN_DATA));
        off += sizeof(BIN_DATA);
        memcpy(raw_body + off, BODY_TAIL, sizeof(BODY_TAIL) - 1u);

        SCOPED_MP_FORM(form) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_MULTIPART_OK,
                                 summa_http_multipart_parse(CT, raw_body, total_len, nullptr, form));
            SUMMA_TEST_ASSERT_EQ(3u, form->part_count);

            const SummaHttpMultipartPart* p0 = &form->parts[0];
            SUMMA_TEST_ASSERT_EQ_STR("title", p0->name);
            SUMMA_TEST_ASSERT_NULL(p0->filename);
            SUMMA_TEST_ASSERT_NULL(p0->content_type);
            SUMMA_TEST_ASSERT_EQ_STR("value-one", summa_http_multipart_part_header(p0, "X-Custom"));
            SUMMA_TEST_ASSERT_EQ_STR("hello\r\n--BOUND42notyet\r\n--BOUND42-x\r\n--BOUND42--x", p0->data);

            const SummaHttpMultipartPart* p1 = &form->parts[1];
            SUMMA_TEST_ASSERT_EQ_STR("empty", p1->name);
            SUMMA_TEST_ASSERT_EQ(0u, p1->data_len);
            SUMMA_TEST_ASSERT_EQ_STR("", p1->data);

            const SummaHttpMultipartPart* p2 = summa_http_multipart_find(form, "file");
            SUMMA_TEST_ASSERT_NOT_NULL(p2);
            SUMMA_TEST_ASSERT_EQ_STR("fallback.bin", p2->filename);
            SUMMA_TEST_ASSERT_EQ_STR("\xE2\x82\xAC data.bin", p2->filename_star);
            SUMMA_TEST_ASSERT_EQ_STR("application/octet-stream", p2->content_type);
            SUMMA_TEST_ASSERT_EQ(sizeof(BIN_DATA), p2->data_len);
            SUMMA_TEST_ASSERT_EQ(0, memcmp(BIN_DATA, p2->data, sizeof(BIN_DATA)));
        }
    }

    /* 4b. LF-only line endings & no trailing newline after closing boundary */
    static const char LF_BODY[] = "--lfB\n"
                                  "Content-Disposition: form-data; name=\"k1\"\n"
                                  "\n"
                                  "line1\nline2\n"
                                  "--lfB\n"
                                  "Content-Disposition: form-data; name=\"k2\"\n"
                                  "\n"
                                  "v2\n"
                                  "--lfB--";
    SCOPED_MP_FORM(form) {
        SUMMA_TEST_ASSERT_EQ(
            SUMMA_HTTP_MULTIPART_OK,
            summa_http_multipart_parse("multipart/form-data; boundary=lfB", LF_BODY, strlen(LF_BODY), nullptr, form));
        SUMMA_TEST_ASSERT_EQ(2u, form->part_count);
        SUMMA_TEST_ASSERT_EQ_STR("line1\nline2", form->parts[0].data);
        SUMMA_TEST_ASSERT_EQ_STR("v2", form->parts[1].data);
    }

    /* 4c. Empty 0-part multipart body */
    SCOPED_MP_FORM(form) {
        SUMMA_TEST_ASSERT_EQ(
            SUMMA_HTTP_MULTIPART_OK,
            summa_http_multipart_parse("multipart/form-data; boundary=emptyB", "--emptyB--", 10u, nullptr, form));
        SUMMA_TEST_ASSERT_EQ(0u, form->part_count);
    }

    /* 4d. Serializer roundtrip with binary data & extra headers */
    SummaHttpHeader        extra_hdr   = {.name = "X-Trace", .value = "t-99"};
    SummaHttpMultipartPart in_parts[2] = {
        {
            .name     = "note",
            .data     = "hello \"quoted\" world",
            .data_len = 20u,
        },
        {
            .name          = "upload",
            .filename      = "my\"file.bin",
            .filename_star = "caf\xC3\xA9.bin",
            .content_type  = "application/octet-stream",
            .headers       = &extra_hdr,
            .header_count  = 1u,
            .data          = (char*)(uintptr_t)BIN_DATA,
            .data_len      = sizeof(BIN_DATA),
        },
    };
    char*  gen_b    = nullptr;
    char*  gen_body = nullptr;
    size_t gen_len  = 0u;
    SUMMA_TEST_ASSERT(summa_http_multipart_encode(in_parts, 2u, nullptr, &gen_b, &gen_body, &gen_len));
    SCOPED_STR(owned_b, gen_b)
    SCOPED_STR(owned_body, gen_body)
    SCOPED_MP_FORM(rt) {
        char ct_hdr[160];
        snprintf(ct_hdr, sizeof(ct_hdr), "multipart/form-data; boundary=%s", owned_b);
        SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_MULTIPART_OK,
                             summa_http_multipart_parse(ct_hdr, owned_body, gen_len, nullptr, rt));
        SUMMA_TEST_ASSERT_EQ(2u, rt->part_count);
        SUMMA_TEST_ASSERT_EQ_STR("note", rt->parts[0].name);
        SUMMA_TEST_ASSERT_EQ_STR("hello \"quoted\" world", rt->parts[0].data);
        SUMMA_TEST_ASSERT_EQ_STR("upload", rt->parts[1].name);
        SUMMA_TEST_ASSERT_EQ_STR("my\"file.bin", rt->parts[1].filename);
        SUMMA_TEST_ASSERT_EQ_STR("caf\xC3\xA9.bin", rt->parts[1].filename_star);
        SUMMA_TEST_ASSERT_EQ_STR("application/octet-stream", rt->parts[1].content_type);
        SUMMA_TEST_ASSERT_EQ_STR("t-99", summa_http_multipart_part_header(&rt->parts[1], "x-trace"));
        SUMMA_TEST_ASSERT_EQ(sizeof(BIN_DATA), rt->parts[1].data_len);
        SUMMA_TEST_ASSERT_EQ(0, memcmp(BIN_DATA, rt->parts[1].data, sizeof(BIN_DATA)));
    }
}

/* ── 5. Streaming Push Parser Tests ───────────────────────────────────────── */

typedef struct StreamRecord {
    char   names[8][64];
    char   filenames[8][64];
    char*  data[8];
    size_t data_len[8];
    size_t begin_count;
    size_t end_count;
    bool   abort_on_data;
} StreamRecord;

static StreamRecord* alloc_stream_record(void) {
    return calloc(1u, sizeof(StreamRecord));
}

static void destroy_stream_record(StreamRecord* r) {
    if (!r)
        return;
    for (size_t i = 0u; i < 8u; ++i)
        free(r->data[i]);
    free(r);
}

typedef StreamRecord* ScopedStreamRecord;
#define SCOPED_STREAM_REC(var) \
    SUMMA_TEST_SCOPED_VALUE(ScopedStreamRecord, var, alloc_stream_record(), destroy_stream_record)

static bool stream_rec_begin(const SummaHttpMultipartPartMeta* meta, void* raw_ctx) {
    StreamRecord* r = raw_ctx;
    if (r->begin_count >= 8u)
        return false;
    size_t idx = r->begin_count++;
    snprintf(r->names[idx], sizeof(r->names[idx]), "%s", meta->name ? meta->name : "");
    snprintf(r->filenames[idx], sizeof(r->filenames[idx]), "%s", meta->filename ? meta->filename : "");
    return true;
}

static bool stream_rec_data(const char* bytes, size_t len, void* raw_ctx) {
    StreamRecord* r = raw_ctx;
    if (r->abort_on_data)
        return false;
    size_t idx = r->begin_count - 1u;
    char*  nb  = realloc(r->data[idx], r->data_len[idx] + len + 1u);
    if (!nb)
        return false;
    memcpy(nb + r->data_len[idx], bytes, len);
    r->data_len[idx] += len;
    nb[r->data_len[idx]] = '\0';
    r->data[idx]         = nb;
    return true;
}

static bool stream_rec_end(void* raw_ctx) {
    StreamRecord* r = raw_ctx;
    r->end_count++;
    return true;
}

void test_multipart_streaming_chunks(void) {
    static const char      BIN_PAYLOAD[] = {0x00,
                                            0x01,
                                            '\r',
                                            '\n',
                                            '-',
                                            '-',
                                            'S',
                                            'T',
                                            'R',
                                            'M',
                                            'x',
                                            '\r',
                                            '\n',
                                            '\r',
                                            '\r',
                                            '\n',
                                            0x7F,
                                            (char)0xFE,
                                            0x00};
    SummaHttpMultipartPart parts[3]      = {
        {.name = "first", .data = "alpha\r\nbeta", .data_len = 11u},
        {
            .name         = "blob",
            .filename     = "chunk.bin",
            .content_type = "application/octet-stream",
            .data         = (char*)(uintptr_t)BIN_PAYLOAD,
            .data_len     = sizeof(BIN_PAYLOAD),
        },
        {.name = "empty", .data = "", .data_len = 0u},
    };
    char*  body     = nullptr;
    size_t body_len = 0u;
    SUMMA_TEST_ASSERT(summa_http_multipart_encode(parts, 3u, "STRM", nullptr, &body, &body_len));

    SCOPED_STR(owned_body, body) {
        static const size_t CHUNK_SIZES[] = {1u, 2u, 3u, 7u, 13u, 64u, 4096u};
        for (size_t c = 0u; c < sizeof(CHUNK_SIZES) / sizeof(CHUNK_SIZES[0]); ++c) {
            size_t step = CHUNK_SIZES[c];
            SCOPED_STREAM_REC(rec)
            SCOPED_MP_STREAM(stream) {
                SummaHttpMultipartCallbacks cbs = {
                    .on_part_begin = stream_rec_begin,
                    .on_part_data  = stream_rec_data,
                    .on_part_end   = stream_rec_end,
                    .ctx           = rec,
                };
                SUMMA_TEST_ASSERT_EQ(
                    SUMMA_HTTP_MULTIPART_OK,
                    summa_http_multipart_stream_init(stream, "multipart/form-data; boundary=STRM", nullptr, &cbs));
                for (size_t off = 0u; off < body_len; off += step) {
                    size_t n = (body_len - off < step) ? (body_len - off) : step;
                    SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_MULTIPART_OK,
                                         summa_http_multipart_stream_feed(stream, owned_body + off, n));
                }
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_MULTIPART_OK, summa_http_multipart_stream_finish(stream));

                SUMMA_TEST_ASSERT_EQ(3u, rec->begin_count);
                SUMMA_TEST_ASSERT_EQ(3u, rec->end_count);
                SUMMA_TEST_ASSERT_EQ_STR("first", rec->names[0]);
                SUMMA_TEST_ASSERT_EQ_STR("alpha\r\nbeta", rec->data[0]);
                SUMMA_TEST_ASSERT_EQ_STR("blob", rec->names[1]);
                SUMMA_TEST_ASSERT_EQ_STR("chunk.bin", rec->filenames[1]);
                SUMMA_TEST_ASSERT_EQ(sizeof(BIN_PAYLOAD), rec->data_len[1]);
                SUMMA_TEST_ASSERT_EQ(0, memcmp(BIN_PAYLOAD, rec->data[1], sizeof(BIN_PAYLOAD)));
                SUMMA_TEST_ASSERT_EQ_STR("empty", rec->names[2]);
                SUMMA_TEST_ASSERT_EQ(0u, rec->data_len[2]);
            }
        }

        /* Callback abort test */
        SCOPED_STREAM_REC(rec)
        SCOPED_MP_STREAM(stream) {
            rec->abort_on_data              = true;
            SummaHttpMultipartCallbacks cbs = {
                .on_part_begin = stream_rec_begin,
                .on_part_data  = stream_rec_data,
                .on_part_end   = stream_rec_end,
                .ctx           = rec,
            };
            SUMMA_TEST_ASSERT_EQ(
                SUMMA_HTTP_MULTIPART_OK,
                summa_http_multipart_stream_init(stream, "multipart/form-data; boundary=STRM", nullptr, &cbs));
            SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_MULTIPART_ERR_ABORTED,
                                 summa_http_multipart_stream_feed(stream, owned_body, body_len));
            SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_MULTIPART_ERR_ABORTED, summa_http_multipart_stream_finish(stream));
        }
    }
}

/* ── 6. Security Bounds & Malformed Multipart Tests ───────────────────────── */

void test_multipart_security_bounds_and_malformed(void) {
    /* 6a. max_parts */
    static const char         THREE_PARTS[] = "--B\r\nContent-Disposition: form-data; name=\"a\"\r\n\r\n1\r\n"
                                              "--B\r\nContent-Disposition: form-data; name=\"b\"\r\n\r\n2\r\n"
                                              "--B\r\nContent-Disposition: form-data; name=\"c\"\r\n\r\n3\r\n"
                                              "--B--\r\n";
    SummaHttpMultipartOptions opts          = summa_http_multipart_options_default();
    opts.max_parts                          = 2u;
    SCOPED_MP_FORM(form) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_MULTIPART_ERR_TOO_MANY_PARTS,
                             summa_http_multipart_parse(
                                 "multipart/form-data; boundary=B", THREE_PARTS, strlen(THREE_PARTS), &opts, form));
        opts.max_parts = 3u;
        SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_MULTIPART_OK,
                             summa_http_multipart_parse(
                                 "multipart/form-data; boundary=B", THREE_PARTS, strlen(THREE_PARTS), &opts, form));
        SUMMA_TEST_ASSERT_EQ(3u, form->part_count);
    }

    /* 6b. max_field_bytes & max_file_bytes */
    static const char FIELD_BODY[] =
        "--B\r\nContent-Disposition: form-data; name=\"f\"\r\n\r\n0123456789\r\n--B--\r\n";
    opts                 = summa_http_multipart_options_default();
    opts.max_field_bytes = 9u;
    SCOPED_MP_FORM(form) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_MULTIPART_ERR_FIELD_TOO_LARGE,
                             summa_http_multipart_parse(
                                 "multipart/form-data; boundary=B", FIELD_BODY, strlen(FIELD_BODY), &opts, form));
        opts.max_field_bytes = 10u;
        SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_MULTIPART_OK,
                             summa_http_multipart_parse(
                                 "multipart/form-data; boundary=B", FIELD_BODY, strlen(FIELD_BODY), &opts, form));
    }

    static const char FILE_BODY[] =
        "--B\r\nContent-Disposition: form-data; name=\"up\"; filename=\"a.bin\"\r\n\r\n0123456789\r\n--B--\r\n";
    opts                = summa_http_multipart_options_default();
    opts.max_file_bytes = 9u;
    SCOPED_MP_FORM(form) {
        SUMMA_TEST_ASSERT_EQ(
            SUMMA_HTTP_MULTIPART_ERR_FILE_TOO_LARGE,
            summa_http_multipart_parse("multipart/form-data; boundary=B", FILE_BODY, strlen(FILE_BODY), &opts, form));
        opts.max_file_bytes = 10u;
        SUMMA_TEST_ASSERT_EQ(
            SUMMA_HTTP_MULTIPART_OK,
            summa_http_multipart_parse("multipart/form-data; boundary=B", FILE_BODY, strlen(FILE_BODY), &opts, form));
    }

    /* 6c. max_headers_per_part & max_header_bytes */
    static const char MANY_HDRS[] = "--B\r\n"
                                    "Content-Disposition: form-data; name=\"x\"\r\n"
                                    "X-1: a\r\n"
                                    "X-2: b\r\n"
                                    "\r\nval\r\n--B--\r\n";
    opts                          = summa_http_multipart_options_default();
    opts.max_headers_per_part     = 2u;
    SCOPED_MP_FORM(form) {
        SUMMA_TEST_ASSERT_EQ(
            SUMMA_HTTP_MULTIPART_ERR_TOO_MANY_HEADERS,
            summa_http_multipart_parse("multipart/form-data; boundary=B", MANY_HDRS, strlen(MANY_HDRS), &opts, form));
    }
    opts                  = summa_http_multipart_options_default();
    opts.max_header_bytes = 20u;
    SCOPED_MP_FORM(form) {
        SUMMA_TEST_ASSERT_EQ(
            SUMMA_HTTP_MULTIPART_ERR_HEADER_TOO_LARGE,
            summa_http_multipart_parse("multipart/form-data; boundary=B", MANY_HDRS, strlen(MANY_HDRS), &opts, form));
    }

    /* 6d. Missing closing --boundary--, malformed disposition, invalid Content-Type */
    static const char NO_CLOSE[] = "--B\r\nContent-Disposition: form-data; name=\"a\"\r\n\r\nhello\r\n--B\r\n";
    static const char NO_CD[]    = "--B\r\nContent-Type: text/plain\r\n\r\nhello\r\n--B--\r\n";
    static const char NO_NAME[] =
        "--B\r\nContent-Disposition: form-data; filename=\"x.txt\"\r\n\r\nhello\r\n--B--\r\n";
    SCOPED_MP_FORM(form) {
        SUMMA_TEST_ASSERT_EQ(
            SUMMA_HTTP_MULTIPART_ERR_INCOMPLETE,
            summa_http_multipart_parse("multipart/form-data; boundary=B", NO_CLOSE, strlen(NO_CLOSE), nullptr, form));
        SUMMA_TEST_ASSERT_EQ(
            SUMMA_HTTP_MULTIPART_ERR_MALFORMED,
            summa_http_multipart_parse("multipart/form-data; boundary=B", NO_CD, strlen(NO_CD), nullptr, form));
        SUMMA_TEST_ASSERT_EQ(
            SUMMA_HTTP_MULTIPART_ERR_MALFORMED,
            summa_http_multipart_parse("multipart/form-data; boundary=B", NO_NAME, strlen(NO_NAME), nullptr, form));
        SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_MULTIPART_ERR_INVALID_CONTENT_TYPE,
                             summa_http_multipart_parse("application/json", NO_CD, strlen(NO_CD), nullptr, form));
    }
}

/* ── 7. Live C SummaHttpServer Loopback Upload Test ───────────────────────── */

static void form_upload_handler(
    const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t worker_id, void* worker_tls, void* userdata) {
    (void)worker_id;
    (void)worker_tls;
    (void)userdata;

    if (strcmp(req->path, "/query") == 0) {
        SummaHttpFormParams qp;
        if (!summa_http_request_query_params(req, 32u, &qp)) {
            resp->status = 400;
            summa_http_response_set_body_cstr(resp, "bad query");
            return;
        }
        const char* tags[4] = {};
        size_t      ntags   = summa_http_form_get_all(&qp, "tag", tags, 4u);
        const char* q       = summa_http_form_get(&qp, "q");
        char        out[256];
        int         n = snprintf(out,
                                 sizeof(out),
                                 "q=%s;tags=%zu:%s,%s",
                                 q ? q : "",
                                 ntags,
                                 ntags > 0 ? tags[0] : "",
                                 ntags > 1 ? tags[1] : "");
        summa_http_form_params_free(&qp);
        resp->status = 200;
        summa_http_response_set_body(resp, out, n > 0 ? (size_t)n : 0u);
        return;
    }

    if (strcmp(req->path, "/form") == 0) {
        SummaHttpFormParams fp;
        if (!summa_http_request_form_params(req, 32u, &fp)) {
            resp->status = 415;
            summa_http_response_set_body_cstr(resp, "bad form");
            return;
        }
        const char* user = summa_http_form_get(&fp, "user");
        char        out[256];
        int         n = snprintf(out, sizeof(out), "user=%s", user ? user : "");
        summa_http_form_params_free(&fp);
        resp->status = 200;
        summa_http_response_set_body(resp, out, n > 0 ? (size_t)n : 0u);
        return;
    }

    if (strcmp(req->path, "/upload") == 0) {
        SummaHttpMultipartForm   mp;
        SummaHttpMultipartStatus st = summa_http_request_multipart(req, nullptr, &mp);
        if (st != SUMMA_HTTP_MULTIPART_OK) {
            resp->status = 400;
            summa_http_response_set_body_cstr(resp, summa_http_multipart_status_name(st));
            return;
        }
        const SummaHttpMultipartPart* desc = summa_http_multipart_find(&mp, "desc");
        const SummaHttpMultipartPart* bin  = summa_http_multipart_find(&mp, "bin");
        unsigned                      sum  = 0u;
        if (bin) {
            for (size_t i = 0u; i < bin->data_len; ++i)
                sum += (unsigned char)bin->data[i];
        }
        char out[256];
        int  n = snprintf(out,
                          sizeof(out),
                          "desc=%s;file=%s;len=%zu;sum=%u",
                          (desc && desc->data) ? desc->data : "",
                          (bin && bin->filename) ? bin->filename : "",
                          bin ? bin->data_len : 0u,
                          sum);
        summa_http_multipart_form_free(&mp);
        resp->status = 200;
        summa_http_response_set_body(resp, out, n > 0 ? (size_t)n : 0u);
        return;
    }

    resp->status = 404;
    summa_http_response_set_body_cstr(resp, "not found");
}

void test_http_server_live_form_and_multipart_upload(void) {
    SummaHttpServerConfig cfg = summa_http_server_config_default();
    cfg.port                  = 0u;
    cfg.thread_count          = 2u;
    cfg.handler               = form_upload_handler;

    SCOPED_HTTP_SRV(srv, &cfg) {
        SUMMA_TEST_ASSERT_NOT_NULL(srv);
        SUMMA_TEST_ASSERT(summa_http_server_start(srv));
        uint16_t port = summa_http_server_port(srv);
        SUMMA_TEST_ASSERT(port > 0u);

        char   resp[2048];
        size_t got = 0u;

        /* 1. Query params over TCP */
        static const char Q_REQ[] = "GET /query?q=hello+world&tag=c23&tag=http HTTP/1.1\r\nHost: localhost\r\n\r\n";
        SUMMA_TEST_ASSERT(tcp_roundtrip(port, Q_REQ, strlen(Q_REQ), resp, sizeof(resp), &got));
        SUMMA_TEST_ASSERT(strstr(resp, "HTTP/1.1 200 OK") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp, "q=hello world;tags=2:c23,http") != nullptr);

        /* 2. URL-encoded form POST over TCP */
        static const char F_REQ[] = "POST /form HTTP/1.1\r\n"
                                    "Host: localhost\r\n"
                                    "Content-Type: application/x-www-form-urlencoded\r\n"
                                    "Content-Length: 17\r\n\r\n"
                                    "user=grace+hopper";
        SUMMA_TEST_ASSERT(tcp_roundtrip(port, F_REQ, strlen(F_REQ), resp, sizeof(resp), &got));
        SUMMA_TEST_ASSERT(strstr(resp, "HTTP/1.1 200 OK") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp, "user=grace hopper") != nullptr);

        /* 3. Binary multipart upload over TCP */
        static const char      BIN[]    = {0x00, 0x05, 0x10, 0x00, 0x20, 0x01};
        SummaHttpMultipartPart parts[2] = {
            {.name = "desc", .data = "binary upload", .data_len = 13u},
            {
                .name         = "bin",
                .filename     = "sample.dat",
                .content_type = "application/octet-stream",
                .data         = (char*)(uintptr_t)BIN,
                .data_len     = sizeof(BIN),
            },
        };
        char*  boundary = nullptr;
        char*  mp_body  = nullptr;
        size_t mp_len   = 0u;
        SUMMA_TEST_ASSERT(summa_http_multipart_encode(parts, 2u, nullptr, &boundary, &mp_body, &mp_len));
        SCOPED_STR(owned_b, boundary)
        SCOPED_STR(owned_body, mp_body) {
            char hdr[512];
            int  hlen = snprintf(hdr,
                                 sizeof(hdr),
                                 "POST /upload HTTP/1.1\r\n"
                                 "Host: localhost\r\n"
                                 "Content-Type: multipart/form-data; boundary=%s\r\n"
                                 "Content-Length: %zu\r\n\r\n",
                                 owned_b,
                                 mp_len);
            SUMMA_TEST_ASSERT(hlen > 0);
            size_t full_len = (size_t)hlen + mp_len;
            SCOPED_STR(wire, malloc(full_len)) {
                SUMMA_TEST_ASSERT_NOT_NULL(wire);
                memcpy(wire, hdr, (size_t)hlen);
                memcpy(wire + hlen, owned_body, mp_len);
                SUMMA_TEST_ASSERT(tcp_roundtrip(port, wire, full_len, resp, sizeof(resp), &got));
                SUMMA_TEST_ASSERT(strstr(resp, "HTTP/1.1 200 OK") != nullptr);
                SUMMA_TEST_ASSERT(strstr(resp, "desc=binary upload;file=sample.dat;len=6;sum=54") != nullptr);
            }
        }

        summa_http_server_stop(srv);
    }
}

/* ── 8. Scheme Bindings Tests ─────────────────────────────────────────────── */

void test_http_form_scheme_bindings(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT_NOT_NULL(env);
        SUMMA_TEST_ASSERT(summa_http_scheme_register(env));
        SUMMA_TEST_ASSERT(summa_http_form_scheme_register(env));

        /* 8a. Query params & param lookup with default */
        SCOPED_SCM_VAL(res) {
            static const char PROG_QUERY[] =
                "(let* ((req '((method . \"GET\")\n"
                "              (path . \"/items\")\n"
                "              (query . \"tag=a&tag=b+c&q=hello%20world&empty=\")\n"
                "              (headers . ())\n"
                "              (body . \"\")))\n"
                "       (params (http-request-query-params req)))\n"
                "  (and (= (length params) 4)\n"
                "       (equal? params '((\"tag\" . \"a\") (\"tag\" . \"b c\") (\"q\" . \"hello world\") (\"empty\" . "
                "\"\")))\n"
                "       (string=? (http-request-query-param req \"tag\") \"a\")\n"
                "       (string=? (http-request-query-param req \"q\") \"hello world\")\n"
                "       (eq? (http-request-query-param req \"missing\") #f)\n"
                "       (string=? (http-request-query-param req \"missing\" \"fallback\") \"fallback\")))\n";
            SummaSchemeError err = summa_scheme_eval_cstr(env, PROG_QUERY, res);
            if (err.had)
                printf("scheme query err: %s\n", err.message);
            SUMMA_TEST_ASSERT(!err.had);
            SUMMA_TEST_ASSERT(res->type == SummaSchemeBooleanType && res->value.boolean.value);
        }

        /* 8b. Form encode + http-request-form + wrong Content-Type error */
        SCOPED_SCM_VAL(res) {
            static const char PROG_FORM[] =
                "(let* ((enc (http-form-encode '((\"user\" . \"ada lovelace\") (\"tag\" . \"c23\") (\"tag\" . "
                "\"scheme\"))))\n"
                "       (req (list (cons 'method \"POST\")\n"
                "                  (cons 'headers '((\"content-type\" . \"application/x-www-form-urlencoded; "
                "charset=utf-8\")))\n"
                "                  (cons 'body enc)))\n"
                "       (parsed (http-request-form req))\n"
                "       (bad-req '((method . \"POST\")\n"
                "                  (headers . ((\"content-type\" . \"application/json\")))\n"
                "                  (body . \"{}\")))\n"
                "       (rejected (guard (ex (else #t)) (http-request-form bad-req) #f)))\n"
                "  (and (string=? enc \"user=ada+lovelace&tag=c23&tag=scheme\")\n"
                "       (equal? parsed '((\"user\" . \"ada lovelace\") (\"tag\" . \"c23\") (\"tag\" . \"scheme\")))\n"
                "       rejected))\n";
            SummaSchemeError err = summa_scheme_eval_cstr(env, PROG_FORM, res);
            if (err.had)
                printf("scheme form err: %s\n", err.message);
            SUMMA_TEST_ASSERT(!err.had);
            SUMMA_TEST_ASSERT(res->type == SummaSchemeBooleanType && res->value.boolean.value);
        }

        /* 8c. http-multipart-encode -> http-request-multipart roundtrip including binary bytes */
        SCOPED_SCM_VAL(res) {
            static const char PROG_MP[] =
                "(let* ((parts (list\n"
                "                '((name . \"title\") (data . \"hello world\"))\n"
                "                (list (cons 'name \"file\")\n"
                "                      (cons 'filename \"bin.dat\")\n"
                "                      (cons 'content-type \"application/octet-stream\")\n"
                "                      (cons 'headers '((\"X-Custom\" . \"ok\")))\n"
                "                      (cons 'data #u8(65 0 66 13 10 67)))))\n"
                "       (encoded (http-multipart-encode parts))\n"
                "       (boundary (car encoded))\n"
                "       (body (cdr encoded))\n"
                "       (req (list (cons 'method \"POST\")\n"
                "                  (cons 'headers (list (cons \"Content-Type\"\n"
                "                                             (string-append \"multipart/form-data; boundary=\" "
                "boundary))))\n"
                "                  (cons 'body body)))\n"
                "       (out (http-request-multipart req))\n"
                "       (p0 (car out))\n"
                "       (p1 (cadr out)))\n"
                "  (and (= (length out) 2)\n"
                "       (string=? (cdr (assq 'name p0)) \"title\")\n"
                "       (eq? (cdr (assq 'filename p0)) #f)\n"
                "       (eq? (cdr (assq 'content-type p0)) #f)\n"
                "       (string=? (cdr (assq 'data p0)) \"hello world\")\n"
                "       (string=? (cdr (assq 'name p1)) \"file\")\n"
                "       (string=? (cdr (assq 'filename p1)) \"bin.dat\")\n"
                "       (string=? (cdr (assq 'content-type p1)) \"application/octet-stream\")\n"
                "       (equal? (assoc \"x-custom\" (cdr (assq 'headers p1))) '(\"x-custom\" . \"ok\"))\n"
                "       (string=? (cdr (assq 'data p1)) \"A\\x0;B\\r\\nC\")))\n";
            SummaSchemeError err = summa_scheme_eval_cstr(env, PROG_MP, res);
            if (err.had)
                printf("scheme multipart err: %s\n", err.message);
            SUMMA_TEST_ASSERT(!err.had);
            SUMMA_TEST_ASSERT(res->type == SummaSchemeBooleanType && res->value.boolean.value);
        }
    }
}

int main(int argc, char** argv) {
    summa_test_begin("http_form", argc, argv);
    SUMMA_TEST_RUN(test_percent_encode_decode);
    SUMMA_TEST_RUN(test_form_urlencoded_parse_encode);
    SUMMA_TEST_RUN(test_multipart_boundary_extraction);
    SUMMA_TEST_RUN(test_multipart_buffered_parse_and_encode);
    SUMMA_TEST_RUN(test_multipart_streaming_chunks);
    SUMMA_TEST_RUN(test_multipart_security_bounds_and_malformed);
    SUMMA_TEST_RUN(test_http_server_live_form_and_multipart_upload);
    SUMMA_TEST_RUN(test_http_form_scheme_bindings);
    return summa_test_end();
}
