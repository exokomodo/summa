#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if defined(__linux__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#define SUMMA_DNS_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_DNS_SCHEME_IMPLEMENTATION

#include <summa/dns/dns_scheme.h>
#include <summa/dns/dns_scheme.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static void destroy_env(SummaSchemeEnvironment env) {
    if (env)
        summa_scheme_environment_release(env);
    summa_scheme_collect_cycles();
}
static SummaSchemeEnvironment make_dns_env(void) {
    SummaSchemeEnvironment env = summa_scheme_environment_make_global();
    if (!env || !summa_dns_scheme_register(env)) {
        destroy_env(env);
        return nullptr;
    }
    return env;
}
#define SCOPED_ENV(var) SUMMA_TEST_SCOPED_VALUE(SummaSchemeEnvironment, var, make_dns_env(), destroy_env)

static void destroy_val(SummaSchemeValue v) {
    summa_scheme_value_free(&v);
}
#define SCOPED_VAL(var) SUMMA_TEST_SCOPED_VALUE(SummaSchemeValue, var, summa_make_scheme_unspecified(), destroy_val)

typedef struct MockUdpDns {
    int         fd;
    uint16_t    port;
    atomic_bool stop;
    pthread_t   thread;
} MockUdpDns;

static void* mock_udp_loop(void* arg) {
    MockUdpDns* s = (MockUdpDns*)arg;
    while (!atomic_load(&s->stop)) {
        struct pollfd pfd = {.fd = s->fd, .events = POLLIN};
        if (poll(&pfd, 1u, 30) <= 0 || !(pfd.revents & POLLIN))
            continue;
        uint8_t                 rx[2048];
        struct sockaddr_storage ss;
        socklen_t               slen = sizeof(ss);
        ssize_t                 got  = recvfrom(s->fd, rx, sizeof(rx), 0, (struct sockaddr*)&ss, &slen);
        if (got <= 0)
            continue;
        SummaDnsMessage req;
        if (summa_dns_decode_message(rx, (size_t)got, &req) != SUMMA_DNS_OK || req.question_count == 0u) {
            summa_dns_message_free(&req);
            continue;
        }
        SummaDnsMessage resp;
        summa_dns_message_init(&resp);
        resp.header.id = req.header.id;
        resp.header.qr = true;
        resp.header.ra = true;
        (void)summa_dns_message_add_question(&resp, req.questions[0].name, req.questions[0].qtype, SUMMA_DNS_CLASS_IN);
        const uint8_t ip4[4] = {127, 0, 0, 77};
        (void)summa_dns_message_add_a(&resp, SUMMA_DNS_SECTION_ANSWER, req.questions[0].name, 60u, ip4);
        (void)summa_dns_message_add_mx(&resp, SUMMA_DNS_SECTION_ANSWER, req.questions[0].name, 60u, 10u, "mx.local");
        (void)summa_dns_message_add_txt(&resp, SUMMA_DNS_SECTION_ANSWER, req.questions[0].name, 60u, "v=spf1", 6u);
        uint8_t* wire = nullptr;
        size_t   wlen = 0u;
        if (summa_dns_encode_message(&resp, true, &wire, &wlen) == SUMMA_DNS_OK) {
            (void)sendto(s->fd, wire, wlen, 0, (const struct sockaddr*)&ss, slen);
            free(wire);
        }
        summa_dns_message_free(&resp);
        summa_dns_message_free(&req);
    }
    return nullptr;
}

void test_dns_scheme_bindings(void) {
    MockUdpDns srv = {.fd = socket(AF_INET, SOCK_DGRAM, 0)};
    SUMMA_TEST_ASSERT(srv.fd >= 0);
    struct sockaddr_in sin = {.sin_family = AF_INET, .sin_port = 0};
    sin.sin_addr.s_addr    = htonl(INADDR_LOOPBACK);
    SUMMA_TEST_ASSERT(bind(srv.fd, (const struct sockaddr*)&sin, sizeof(sin)) == 0);
    socklen_t slen = sizeof(sin);
    SUMMA_TEST_ASSERT(getsockname(srv.fd, (struct sockaddr*)&sin, &slen) == 0);
    srv.port = ntohs(sin.sin_port);
    atomic_store(&srv.stop, false);
    SUMMA_TEST_ASSERT(pthread_create(&srv.thread, nullptr, mock_udp_loop, &srv) == 0);

    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        char code[1600];
        snprintf(code,
                 sizeof(code),
                 "(let* ((bv (dns-encode-query \"example.com\" 'AAAA '((id . 42) (edns-size . 1400))))\n"
                 "       (dec (dns-decode-message bv))\n"
                 "       (ns (dns-parse-resolv-conf \"# c\\nnameserver 9.9.9.9\\nnameserver ::1\\n\"))\n"
                 "       (res (dns-resolve \"test.local\" 'A\n"
                 "              '((server . \"127.0.0.1\") (port . %u) (timeout-ms . 500))))\n"
                 "       (ans (cdr (assq 'answers res))))\n"
                 "  (and (= (dns-type->number 'AAAA) 28)\n"
                 "       (equal? (dns-number->type 33) \"SRV\")\n"
                 "       (equal? (dns-type->number 'BOGUS) #f)\n"
                 "       (equal? ns '(\"9.9.9.9\" \"::1\"))\n"
                 "       (= (cdr (assq 'id dec)) 42)\n"
                 "       (= (length (cdr (assq 'questions dec))) 1)\n"
                 "       (eq? (cdr (assq 'rcode res)) 'NOERROR)\n"
                 "       (= (length ans) 3)\n"
                 "       (equal? (cdr (assq 'data (car ans))) \"127.0.0.77\")\n"
                 "       (= (cdr (assq 'preference (cadr ans))) 10)\n"
                 "       (equal? (cdr (assq 'exchange (cadr ans))) \"mx.local\")\n"
                 "       (equal? (cdr (assq 'text (caddr ans))) \"v=spf1\")))",
                 (unsigned)srv.port);
        SCOPED_VAL(res) {
            SummaSchemeError err = summa_scheme_eval_cstr(env, code, &res);
            if (err.had)
                fprintf(stderr, "Scheme err: %s\n", err.message ? err.message : "");
            SUMMA_TEST_ASSERT(!err.had);
            SUMMA_TEST_ASSERT(res.type == SummaSchemeBooleanType && res.value.boolean.value);
        }
    }

    atomic_store(&srv.stop, true);
    pthread_join(srv.thread, nullptr);
    close(srv.fd);
}

int main(int argc, char** argv) {
    summa_test_begin("dns_scheme", argc, argv);
    SUMMA_TEST_RUN(test_dns_scheme_bindings);
    return summa_test_end();
}
