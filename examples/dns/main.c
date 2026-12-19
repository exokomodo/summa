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
#include <stdio.h>
#include <stdlib.h>
#include <summa/dns/dns.h>

int main(void) {
    SummaDnsMessage msg;
    summa_dns_message_init(&msg);
    msg.header.id = 0xBEEFu;
    msg.header.qr = true;
    msg.header.aa = true;

    const uint8_t ip4[4] = {93, 184, 216, 34};
    (void)summa_dns_message_add_question(&msg, "example.com", SUMMA_DNS_TYPE_A, SUMMA_DNS_CLASS_IN);
    (void)summa_dns_message_add_a(&msg, SUMMA_DNS_SECTION_ANSWER, "example.com", 300u, ip4);
    (void)summa_dns_message_add_srv(
        &msg, SUMMA_DNS_SECTION_ANSWER, "_https._tcp.example.com", 120u, 1u, 10u, 443u, "edge.example.com");
    (void)summa_dns_message_add_txt(&msg, SUMMA_DNS_SECTION_ANSWER, "example.com", 60u, "summa-dns", 9u);

    uint8_t* wire = nullptr;
    size_t   wlen = 0u;
    if (summa_dns_encode_message(&msg, true, &wire, &wlen) != SUMMA_DNS_OK) {
        summa_dns_message_free(&msg);
        return 1;
    }
    summa_dns_message_free(&msg);

    SummaDnsMessage dec;
    if (summa_dns_decode_message(wire, wlen, &dec) != SUMMA_DNS_OK) {
        free(wire);
        return 1;
    }
    free(wire);

    printf("DNS id=0x%04x wire=%zu bytes answers=%zu\n", (unsigned)dec.header.id, wlen, dec.answer_count);
    for (size_t i = 0u; i < dec.answer_count; ++i) {
        char fmt[256];
        (void)summa_dns_record_format_rdata(&dec.answers[i], fmt, sizeof(fmt));
        printf("  %s %u %s %s\n",
               dec.answers[i].name,
               (unsigned)dec.answers[i].ttl,
               summa_dns_type_name(dec.answers[i].rtype),
               fmt);
    }
    summa_dns_message_free(&dec);
    return 0;
}
