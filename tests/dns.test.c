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
#include <summa/dns/dns.h>
#include <summa/dns/dns.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static void destroy_dns_msg(SummaDnsMessage m) {
    summa_dns_message_free(&m);
}
#define SCOPED_MSG(var) SUMMA_TEST_SCOPED_VALUE(SummaDnsMessage, var, (SummaDnsMessage){0}, destroy_dns_msg)

typedef uint8_t* ScopedBytes;
static void      destroy_bytes(ScopedBytes p) {
    free(p);
}
#define SCOPED_BYTES(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedBytes, var, init, destroy_bytes)

void test_dns_name_codec_and_compression_guards(void) {
    uint8_t wire[300];
    size_t  wlen = 0u;
    char    decoded[256];
    size_t  next = 0u;

    /* Root "." */
    SUMMA_TEST_ASSERT_EQ(SUMMA_DNS_OK, summa_dns_name_encode(".", wire, sizeof(wire), &wlen));
    SUMMA_TEST_ASSERT_EQ(1u, wlen);
    SUMMA_TEST_ASSERT_EQ(0u, wire[0]);
    SUMMA_TEST_ASSERT_EQ(SUMMA_DNS_OK, summa_dns_name_decode(wire, wlen, 0u, decoded, &next));
    SUMMA_TEST_ASSERT_EQ_STR(".", decoded);
    SUMMA_TEST_ASSERT_EQ(1u, next);

    /* Multi-label with trailing dot */
    SUMMA_TEST_ASSERT_EQ(SUMMA_DNS_OK, summa_dns_name_encode("api.summa.local.", wire, sizeof(wire), &wlen));
    SUMMA_TEST_ASSERT_EQ(SUMMA_DNS_OK, summa_dns_name_decode(wire, wlen, 0u, decoded, &next));
    SUMMA_TEST_ASSERT_EQ_STR("api.summa.local", decoded);
    SUMMA_TEST_ASSERT_EQ(wlen, next);

    /* Max 63-byte label accepted; 64-byte rejected */
    char ok_label[80];
    memset(ok_label, 'a', 63u);
    memcpy(ok_label + 63u, ".test", 6u);
    SUMMA_TEST_ASSERT_EQ(SUMMA_DNS_OK, summa_dns_name_encode(ok_label, wire, sizeof(wire), &wlen));

    char bad_label[80];
    memset(bad_label, 'b', 64u);
    memcpy(bad_label + 64u, ".test", 6u);
    SUMMA_TEST_ASSERT_EQ(SUMMA_DNS_ERR_LABEL_TOO_LONG, summa_dns_name_encode(bad_label, wire, sizeof(wire), &wlen));

    /* >255 wire length rejected */
    char   too_long[300];
    size_t pos = 0u;
    for (int i = 0; i < 6; ++i) {
        if (i > 0)
            too_long[pos++] = '.';
        memset(too_long + pos, 'x', 45u);
        pos += 45u;
    }
    too_long[pos] = '\0';
    SUMMA_TEST_ASSERT_EQ(SUMMA_DNS_ERR_NAME_TOO_LONG, summa_dns_name_encode(too_long, wire, sizeof(wire), &wlen));

    /* Multi-hop pointer decompression */
    const uint8_t multihop[] = {
        3, 'c', 'o', 'm', 0,                            /* offset 0: com */
        7, 'e', 'x', 'a', 'm',  'p', 'l', 'e', 0xC0, 0, /* offset 5: example -> 0 */
        3, 'w', 'w', 'w', 0xC0, 5,                      /* offset 15: www -> 5 */
    };
    SUMMA_TEST_ASSERT_EQ(SUMMA_DNS_OK, summa_dns_name_decode(multihop, sizeof(multihop), 15u, decoded, &next));
    SUMMA_TEST_ASSERT_EQ_STR("www.example.com", decoded);
    SUMMA_TEST_ASSERT_EQ(21u, next);

    /* Self-loop pointer rejected */
    const uint8_t self_loop[] = {0xC0, 0x00};
    SUMMA_TEST_ASSERT_EQ(SUMMA_DNS_ERR_COMPRESSION_LOOP,
                         summa_dns_name_decode(self_loop, sizeof(self_loop), 0u, decoded, &next));

    /* 2-node cycle pointer rejected */
    const uint8_t two_cycle[] = {0xC0, 0x02, 0xC0, 0x00};
    SUMMA_TEST_ASSERT_EQ(SUMMA_DNS_ERR_COMPRESSION_LOOP,
                         summa_dns_name_decode(two_cycle, sizeof(two_cycle), 0u, decoded, &next));

    /* Out-of-bounds pointer and reserved label bits rejected */
    const uint8_t oob_ptr[] = {0xC0, 0x10};
    SUMMA_TEST_ASSERT_EQ(SUMMA_DNS_ERR_FORMAT, summa_dns_name_decode(oob_ptr, sizeof(oob_ptr), 0u, decoded, &next));
    const uint8_t reserved[] = {0x40, 'a', 0};
    SUMMA_TEST_ASSERT_EQ(SUMMA_DNS_ERR_FORMAT, summa_dns_name_decode(reserved, sizeof(reserved), 0u, decoded, &next));
}

void test_dns_wire_roundtrip_all_rr_types(void) {
    char long_txt[321];
    memset(long_txt, 'A', 200u);
    memset(long_txt + 200u, 'B', 120u);
    long_txt[320] = '\0';

    const uint8_t ip4[4]  = {93, 184, 216, 34};
    const uint8_t ip6[16] = {0x26, 0x06, 0x28, 0x00, 0x02, 0x20, 0x00, 0x01, 0, 0, 0, 0, 0, 0, 0x01, 0x02};
    const uint8_t caa_v[] = "letsencrypt.org";

    uint8_t* raw_comp   = nullptr;
    size_t   len_comp   = 0u;
    uint8_t* raw_uncomp = nullptr;
    size_t   len_uncomp = 0u;

    SCOPED_MSG(msg) {
        summa_dns_message_init(&msg);
        msg.header.id = 0x1234u;
        msg.header.qr = true;
        msg.header.aa = true;
        msg.header.rd = true;
        msg.header.ra = true;

        SUMMA_TEST_ASSERT_EQ(
            SUMMA_DNS_OK,
            summa_dns_message_add_question(&msg, "www.example.com", SUMMA_DNS_TYPE_A, SUMMA_DNS_CLASS_IN));
        SUMMA_TEST_ASSERT_EQ(SUMMA_DNS_OK,
                             summa_dns_message_add_a(&msg, SUMMA_DNS_SECTION_ANSWER, "www.example.com", 300u, ip4));
        SUMMA_TEST_ASSERT_EQ(SUMMA_DNS_OK,
                             summa_dns_message_add_aaaa(&msg, SUMMA_DNS_SECTION_ANSWER, "www.example.com", 300u, ip6));
        SUMMA_TEST_ASSERT_EQ(
            SUMMA_DNS_OK,
            summa_dns_message_add_name_rr(
                &msg, SUMMA_DNS_SECTION_ANSWER, "alias.example.com", SUMMA_DNS_TYPE_CNAME, 60u, "www.example.com"));
        SUMMA_TEST_ASSERT_EQ(
            SUMMA_DNS_OK,
            summa_dns_message_add_name_rr(
                &msg, SUMMA_DNS_SECTION_AUTHORITY, "example.com", SUMMA_DNS_TYPE_NS, 3600u, "ns1.example.com"));
        SUMMA_TEST_ASSERT_EQ(SUMMA_DNS_OK,
                             summa_dns_message_add_name_rr(&msg,
                                                           SUMMA_DNS_SECTION_ANSWER,
                                                           "34.216.184.93.in-addr.arpa",
                                                           SUMMA_DNS_TYPE_PTR,
                                                           120u,
                                                           "www.example.com"));
        SUMMA_TEST_ASSERT_EQ(
            SUMMA_DNS_OK,
            summa_dns_message_add_mx(&msg, SUMMA_DNS_SECTION_ANSWER, "example.com", 600u, 10u, "mail.example.com"));
        SUMMA_TEST_ASSERT_EQ(
            SUMMA_DNS_OK,
            summa_dns_message_add_txt(&msg, SUMMA_DNS_SECTION_ANSWER, "example.com", 120u, long_txt, 320u));
        SUMMA_TEST_ASSERT_EQ(
            SUMMA_DNS_OK,
            summa_dns_message_add_srv(
                &msg, SUMMA_DNS_SECTION_ANSWER, "_http._tcp.example.com", 90u, 1u, 5u, 8080u, "svc.example.com"));
        SUMMA_TEST_ASSERT_EQ(SUMMA_DNS_OK,
                             summa_dns_message_add_soa(&msg,
                                                       SUMMA_DNS_SECTION_AUTHORITY,
                                                       "example.com",
                                                       3600u,
                                                       "ns1.example.com",
                                                       "hostmaster.example.com",
                                                       2026121801u,
                                                       7200u,
                                                       900u,
                                                       1209600u,
                                                       300u));
        SUMMA_TEST_ASSERT_EQ(
            SUMMA_DNS_OK,
            summa_dns_message_add_caa(&msg, SUMMA_DNS_SECTION_ANSWER, "example.com", 300u, 0u, "issue", caa_v, 15u));
        SUMMA_TEST_ASSERT_EQ(SUMMA_DNS_OK, summa_dns_message_add_opt(&msg, 1232u, 0u, 0x8000u));

        SUMMA_TEST_ASSERT_EQ(SUMMA_DNS_OK, summa_dns_encode_message(&msg, true, &raw_comp, &len_comp));
        SUMMA_TEST_ASSERT_EQ(SUMMA_DNS_OK, summa_dns_encode_message(&msg, false, &raw_uncomp, &len_uncomp));
    }

    SCOPED_BYTES(c_buf, raw_comp)
    SCOPED_BYTES(u_buf, raw_uncomp) {
        SUMMA_TEST_ASSERT(len_comp < len_uncomp);

        SCOPED_MSG(dec) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_DNS_OK, summa_dns_decode_message(c_buf, len_comp, &dec));
            SUMMA_TEST_ASSERT_EQ(0x1234u, dec.header.id);
            SUMMA_TEST_ASSERT(dec.header.qr && dec.header.aa && dec.header.rd && dec.header.ra);
            SUMMA_TEST_ASSERT_EQ(1u, dec.question_count);
            SUMMA_TEST_ASSERT_EQ(8u, dec.answer_count);
            SUMMA_TEST_ASSERT_EQ(2u, dec.authority_count);
            SUMMA_TEST_ASSERT_EQ(1u, dec.additional_count);

            char fmt[512];
            SUMMA_TEST_ASSERT(summa_dns_record_format_rdata(&dec.answers[0], fmt, sizeof(fmt)));
            SUMMA_TEST_ASSERT_EQ_STR("93.184.216.34", fmt);

            SUMMA_TEST_ASSERT_EQ(SUMMA_DNS_TYPE_TXT, dec.answers[5].rtype);
            SUMMA_TEST_ASSERT_EQ(320u, dec.answers[5].as.txt.text_len);
            SUMMA_TEST_ASSERT_EQ(2u, dec.answers[5].as.txt.chunk_count);
            SUMMA_TEST_ASSERT_EQ_STR(long_txt, dec.answers[5].as.txt.text);

            SUMMA_TEST_ASSERT_EQ(SUMMA_DNS_TYPE_SRV, dec.answers[6].rtype);
            SUMMA_TEST_ASSERT_EQ(8080u, dec.answers[6].as.srv.port);
            SUMMA_TEST_ASSERT_EQ_STR("svc.example.com", dec.answers[6].as.srv.target);

            SUMMA_TEST_ASSERT_EQ(SUMMA_DNS_TYPE_CAA, dec.answers[7].rtype);
            SUMMA_TEST_ASSERT_EQ_STR("issue", dec.answers[7].as.caa.tag);
            SUMMA_TEST_ASSERT(summa_dns_record_format_rdata(&dec.answers[7], fmt, sizeof(fmt)));
            SUMMA_TEST_ASSERT_EQ_STR("0 issue \"letsencrypt.org\"", fmt);

            SUMMA_TEST_ASSERT_EQ(SUMMA_DNS_TYPE_OPT, dec.additionals[0].rtype);
            SUMMA_TEST_ASSERT_EQ(1232u, dec.additionals[0].as.opt.udp_payload_size);
            SUMMA_TEST_ASSERT_EQ(0x8000u, dec.additionals[0].as.opt.flags);
        }

        /* Truncated packets rejected cleanly without leaks */
        SCOPED_MSG(trunc_msg) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_DNS_ERR_TRUNCATED, summa_dns_decode_message(c_buf, 11u, &trunc_msg));
            SUMMA_TEST_ASSERT_EQ(SUMMA_DNS_ERR_TRUNCATED, summa_dns_decode_message(c_buf, len_comp / 2u, &trunc_msg));
        }
    }
}

void test_dns_resolv_conf_parser(void) {
    const char* sample = "# Sample resolv.conf\n"
                         "; Semicolon comment\n"
                         "search example.local\n"
                         "nameserver 1.1.1.1 # cloudflare\n"
                         "nameserver   not-an-ip\n"
                         "nameserver 2001:4860:4860::8888\n"
                         "\n"
                         "nameserver 127.0.0.1\n";
    char        servers[4][64];
    size_t      n = summa_dns_parse_resolv_conf(sample, servers, 4u);
    SUMMA_TEST_ASSERT_EQ(3u, n);
    SUMMA_TEST_ASSERT_EQ_STR("1.1.1.1", servers[0]);
    SUMMA_TEST_ASSERT_EQ_STR("2001:4860:4860::8888", servers[1]);
    SUMMA_TEST_ASSERT_EQ_STR("127.0.0.1", servers[2]);
}

typedef struct MockDnsServer {
    int         udp_fd;
    int         tcp_fd;
    uint16_t    port;
    atomic_bool stop;
    pthread_t   thread;
} MockDnsServer;

static bool mock_build_reply(const uint8_t* qbuf, size_t qlen, bool over_tcp, uint8_t** out_buf, size_t* out_len) {
    SummaDnsMessage req;
    if (summa_dns_decode_message(qbuf, qlen, &req) != SUMMA_DNS_OK || req.question_count == 0u) {
        summa_dns_message_free(&req);
        return false;
    }

    SummaDnsMessage resp;
    summa_dns_message_init(&resp);
    resp.header.id = req.header.id;
    resp.header.qr = true;
    resp.header.aa = true;
    resp.header.rd = req.header.rd;
    resp.header.ra = true;

    const char* qname = req.questions[0].name;
    uint16_t    qtype = req.questions[0].qtype;
    (void)summa_dns_message_add_question(&resp, qname, qtype, req.questions[0].qclass);

    if (strcmp(qname, "missing.local") == 0) {
        resp.header.rcode = SUMMA_DNS_RCODE_NXDOMAIN;
    } else if (strcmp(qname, "big.local") == 0 && !over_tcp) {
        resp.header.tc = true;
    } else if (strcmp(qname, "big.local") == 0 && over_tcp) {
        const uint8_t ip4[4] = {10, 0, 0, 9};
        (void)summa_dns_message_add_a(&resp, SUMMA_DNS_SECTION_ANSWER, qname, 60u, ip4);
        (void)summa_dns_message_add_txt(&resp, SUMMA_DNS_SECTION_ANSWER, qname, 60u, "tcp-fallback-ok", 15u);
    } else if (qtype == SUMMA_DNS_TYPE_AAAA) {
        const uint8_t ip6[16] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
        (void)summa_dns_message_add_aaaa(&resp, SUMMA_DNS_SECTION_ANSWER, qname, 120u, ip6);
    } else if (qtype == SUMMA_DNS_TYPE_SRV) {
        (void)summa_dns_message_add_srv(&resp, SUMMA_DNS_SECTION_ANSWER, qname, 90u, 10u, 20u, 8443u, "node1.local");
    } else {
        const uint8_t ip4[4] = {127, 0, 0, 42};
        (void)summa_dns_message_add_a(&resp, SUMMA_DNS_SECTION_ANSWER, qname, 45u, ip4);
    }

    summa_dns_message_free(&req);
    bool ok = (summa_dns_encode_message(&resp, true, out_buf, out_len) == SUMMA_DNS_OK);
    summa_dns_message_free(&resp);
    return ok;
}

static void* mock_dns_loop(void* arg) {
    MockDnsServer* srv = (MockDnsServer*)arg;
    while (!atomic_load(&srv->stop)) {
        struct pollfd pfds[2] = {
            {.fd = srv->udp_fd, .events = POLLIN},
            {.fd = srv->tcp_fd, .events = POLLIN},
        };
        int pr = poll(pfds, 2u, 30);
        if (pr <= 0)
            continue;
        if (pfds[0].revents & POLLIN) {
            uint8_t                 rx[4096];
            struct sockaddr_storage ss;
            socklen_t               slen = sizeof(ss);
            ssize_t                 got  = recvfrom(srv->udp_fd, rx, sizeof(rx), 0, (struct sockaddr*)&ss, &slen);
            if (got > 0) {
                uint8_t* reply = nullptr;
                size_t   rlen  = 0u;
                if (mock_build_reply(rx, (size_t)got, false, &reply, &rlen)) {
                    (void)sendto(srv->udp_fd, reply, rlen, 0, (const struct sockaddr*)&ss, slen);
                    free(reply);
                }
            }
        }
        if (pfds[1].revents & POLLIN) {
            int cfd = accept(srv->tcp_fd, nullptr, nullptr);
            if (cfd >= 0) {
                uint8_t pfx[2];
                if (recv(cfd, pfx, 2u, MSG_WAITALL) == 2) {
                    size_t   qlen = (size_t)(((uint16_t)pfx[0] << 8u) | pfx[1]);
                    uint8_t* qbuf = (uint8_t*)malloc(qlen > 0u ? qlen : 1u);
                    if (qbuf && recv(cfd, qbuf, qlen, MSG_WAITALL) == (ssize_t)qlen) {
                        uint8_t* reply = nullptr;
                        size_t   rlen  = 0u;
                        if (mock_build_reply(qbuf, qlen, true, &reply, &rlen)) {
                            uint8_t rpfx[2] = {(uint8_t)(rlen >> 8u), (uint8_t)(rlen & 0xFFu)};
                            (void)send(cfd, rpfx, 2u, 0);
                            (void)send(cfd, reply, rlen, 0);
                            free(reply);
                        }
                    }
                    free(qbuf);
                }
                close(cfd);
            }
        }
    }
    return nullptr;
}

static bool mock_dns_start(MockDnsServer* srv) {
    memset(srv, 0, sizeof(*srv));
    srv->udp_fd = socket(AF_INET, SOCK_DGRAM, 0);
    srv->tcp_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (srv->udp_fd < 0 || srv->tcp_fd < 0)
        return false;
    struct sockaddr_in sin = {.sin_family = AF_INET, .sin_port = 0};
    sin.sin_addr.s_addr    = htonl(INADDR_LOOPBACK);
    if (bind(srv->udp_fd, (const struct sockaddr*)&sin, sizeof(sin)) != 0)
        return false;
    socklen_t slen = sizeof(sin);
    if (getsockname(srv->udp_fd, (struct sockaddr*)&sin, &slen) != 0)
        return false;
    int one = 1;
    (void)setsockopt(srv->tcp_fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    if (bind(srv->tcp_fd, (const struct sockaddr*)&sin, sizeof(sin)) != 0 || listen(srv->tcp_fd, 8) != 0)
        return false;
    srv->port = ntohs(sin.sin_port);
    atomic_store(&srv->stop, false);
    return pthread_create(&srv->thread, nullptr, mock_dns_loop, srv) == 0;
}

static void mock_dns_stop(MockDnsServer* srv) {
    atomic_store(&srv->stop, true);
    pthread_join(srv->thread, nullptr);
    if (srv->udp_fd >= 0)
        close(srv->udp_fd);
    if (srv->tcp_fd >= 0)
        close(srv->tcp_fd);
}

void test_dns_live_udp_tcp_fallback_and_nxdomain(void) {
    MockDnsServer srv;
    SUMMA_TEST_ASSERT(mock_dns_start(&srv));

    SummaDnsResolverConfig cfg = summa_dns_resolver_config_default();
    cfg.server_host            = "127.0.0.1";
    cfg.server_port            = srv.port;
    cfg.timeout_ms             = 500;
    cfg.retries                = 1;

    SCOPED_MSG(r_a) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_DNS_OK, summa_dns_resolve(&cfg, "hello.local", SUMMA_DNS_TYPE_A, &r_a));
        SUMMA_TEST_ASSERT_EQ(SUMMA_DNS_RCODE_NOERROR, r_a.header.rcode);
        SUMMA_TEST_ASSERT_EQ(1u, r_a.answer_count);
        SUMMA_TEST_ASSERT_EQ(42u, r_a.answers[0].as.a.addr[3]);
    }
    SCOPED_MSG(r_aaaa) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_DNS_OK, summa_dns_resolve(&cfg, "hello.local", SUMMA_DNS_TYPE_AAAA, &r_aaaa));
        SUMMA_TEST_ASSERT_EQ(1u, r_aaaa.answer_count);
        SUMMA_TEST_ASSERT_EQ(1u, r_aaaa.answers[0].as.aaaa.addr[15]);
    }
    SCOPED_MSG(r_srv) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_DNS_OK, summa_dns_resolve(&cfg, "_app._tcp.local", SUMMA_DNS_TYPE_SRV, &r_srv));
        SUMMA_TEST_ASSERT_EQ(8443u, r_srv.answers[0].as.srv.port);
        SUMMA_TEST_ASSERT_EQ_STR("node1.local", r_srv.answers[0].as.srv.target);
    }
    SCOPED_MSG(r_tc) {
        /* Server returns TC=1 on UDP; resolver retries over TCP automatically. */
        SUMMA_TEST_ASSERT_EQ(SUMMA_DNS_OK, summa_dns_resolve(&cfg, "big.local", SUMMA_DNS_TYPE_A, &r_tc));
        SUMMA_TEST_ASSERT(!r_tc.header.tc);
        SUMMA_TEST_ASSERT_EQ(2u, r_tc.answer_count);
        SUMMA_TEST_ASSERT_EQ_STR("tcp-fallback-ok", r_tc.answers[1].as.txt.text);
    }
    SCOPED_MSG(r_tcp) {
        cfg.use_tcp = true;
        SUMMA_TEST_ASSERT_EQ(SUMMA_DNS_OK, summa_dns_resolve(&cfg, "hello.local", SUMMA_DNS_TYPE_A, &r_tcp));
        SUMMA_TEST_ASSERT_EQ(42u, r_tcp.answers[0].as.a.addr[3]);
        cfg.use_tcp = false;
    }
    SCOPED_MSG(r_nx) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_DNS_OK, summa_dns_resolve(&cfg, "missing.local", SUMMA_DNS_TYPE_A, &r_nx));
        SUMMA_TEST_ASSERT_EQ(SUMMA_DNS_RCODE_NXDOMAIN, r_nx.header.rcode);
        SUMMA_TEST_ASSERT_EQ(0u, r_nx.answer_count);
    }

    mock_dns_stop(&srv);

    /* Timeout against closed UDP port */
    int dead_fd = socket(AF_INET, SOCK_DGRAM, 0);
    SUMMA_TEST_ASSERT(dead_fd >= 0);
    struct sockaddr_in dsin = {.sin_family = AF_INET, .sin_port = 0};
    dsin.sin_addr.s_addr    = htonl(INADDR_LOOPBACK);
    SUMMA_TEST_ASSERT(bind(dead_fd, (const struct sockaddr*)&dsin, sizeof(dsin)) == 0);
    socklen_t dlen = sizeof(dsin);
    SUMMA_TEST_ASSERT(getsockname(dead_fd, (struct sockaddr*)&dsin, &dlen) == 0);
    cfg.server_port = ntohs(dsin.sin_port);
    cfg.timeout_ms  = 80;
    cfg.retries     = 0;
    SCOPED_MSG(r_to) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_DNS_ERR_TIMEOUT, summa_dns_resolve(&cfg, "timeout.local", SUMMA_DNS_TYPE_A, &r_to));
    }
    close(dead_fd);
}

int main(int argc, char** argv) {
    summa_test_begin("dns", argc, argv);
    SUMMA_TEST_RUN(test_dns_name_codec_and_compression_guards);
    SUMMA_TEST_RUN(test_dns_wire_roundtrip_all_rr_types);
    SUMMA_TEST_RUN(test_dns_resolv_conf_parser);
    SUMMA_TEST_RUN(test_dns_live_udp_tcp_fallback_and_nxdomain);
    return summa_test_end();
}
