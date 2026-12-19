#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if defined(__linux__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#define SUMMA_TIME_IMPLEMENTATION
#define SUMMA_DNS_IMPLEMENTATION
#include <summa/time/time.h>

#include <summa/dns/dns.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(const char* prog) {
    printf("Usage: %s [--iterations N] [--help]\n", prog);
}

int main(int argc, char** argv) {
    int iterations = 5000;
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_usage(argv[0]);
            return 0;
        }
        if (strcmp(argv[i], "--iterations") == 0 && i + 1 < argc) {
            iterations = atoi(argv[++i]);
            if (iterations <= 0) {
                fprintf(stderr, "error: --iterations must be positive\n");
                return 2;
            }
            continue;
        }
        fprintf(stderr, "unknown option: %s\n", argv[i]);
        print_usage(argv[0]);
        return 2;
    }

    volatile size_t sink = 0u;
    SummaStopwatch  sw   = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        uint8_t* q    = nullptr;
        size_t   qlen = 0u;
        if (summa_dns_build_query("api.example.com", SUMMA_DNS_TYPE_AAAA, (uint16_t)i, true, 1232u, &q, &qlen) ==
            SUMMA_DNS_OK) {
            sink += qlen;
            free(q);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "dns-build-query", iterations, summa_stopwatch_elapsed_ms(&sw));

    SummaDnsMessage msg;
    summa_dns_message_init(&msg);
    msg.header.id        = 0x1234u;
    msg.header.qr        = true;
    const uint8_t ip4[4] = {93, 184, 216, 34};
    (void)summa_dns_message_add_question(&msg, "api.example.com", SUMMA_DNS_TYPE_A, SUMMA_DNS_CLASS_IN);
    (void)summa_dns_message_add_a(&msg, SUMMA_DNS_SECTION_ANSWER, "api.example.com", 300u, ip4);
    (void)summa_dns_message_add_mx(&msg, SUMMA_DNS_SECTION_ANSWER, "example.com", 600u, 10u, "mail.example.com");
    (void)summa_dns_message_add_srv(
        &msg, SUMMA_DNS_SECTION_ANSWER, "_https._tcp.example.com", 60u, 1u, 10u, 443u, "api.example.com");

    uint8_t* base_wire = nullptr;
    size_t   base_len  = 0u;
    sw                 = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        uint8_t* w    = nullptr;
        size_t   wlen = 0u;
        if (summa_dns_encode_message(&msg, true, &w, &wlen) == SUMMA_DNS_OK) {
            sink += wlen;
            if (i == 0) {
                base_wire = w;
                base_len  = wlen;
            } else {
                free(w);
            }
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "dns-encode-comp", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaDnsMessage dec;
        if (summa_dns_decode_message(base_wire, base_len, &dec) == SUMMA_DNS_OK) {
            sink += dec.answer_count;
            summa_dns_message_free(&dec);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "dns-decode-msg", iterations, summa_stopwatch_elapsed_ms(&sw));

    free(base_wire);
    summa_dns_message_free(&msg);
    (void)sink;
    return 0;
}
