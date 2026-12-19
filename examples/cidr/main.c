#define SUMMA_CIDR_IMPLEMENTATION
#include <summa/cidr/cidr.h>

#include <stdio.h>

int main(void) {
    SummaIpAddr v6;
    char        buf[80];
    if (summa_ip_parse_cstr("2001:0DB8:0000:0000:0001:0000:0000:0001", &v6) == SUMMA_CIDR_OK &&
        summa_ip_format(&v6, buf, sizeof(buf), nullptr) == SUMMA_CIDR_OK) {
        printf("rfc5952: %s (doc=%s)\n", buf, summa_ip_is_documentation(&v6) ? "true" : "false");
    }

    SummaCidr parts[3];
    summa_cidr_parse_cstr("10.0.0.0/25", true, &parts[0]);
    summa_cidr_parse_cstr("10.0.0.128/25", true, &parts[1]);
    summa_cidr_parse_cstr("10.0.1.0/24", true, &parts[2]);

    SummaCidrList merged;
    if (summa_cidr_coalesce(parts, 3u, &merged) == SUMMA_CIDR_OK) {
        printf("coalesced (%zu):", merged.count);
        for (size_t i = 0u; i < merged.count; ++i) {
            summa_cidr_format(&merged.items[i], buf, sizeof(buf), nullptr);
            printf(" %s", buf);
        }
        printf("\n");
        summa_cidr_list_free(&merged);
    }

    SummaCidr base, cut;
    summa_cidr_parse_cstr("10.0.0.0/24", true, &base);
    summa_cidr_parse_cstr("10.0.0.128/26", true, &cut);
    SummaCidrList rem;
    if (summa_cidr_exclude(&base, &cut, &rem) == SUMMA_CIDR_OK) {
        printf("exclude (%zu):", rem.count);
        for (size_t i = 0u; i < rem.count; ++i) {
            summa_cidr_format(&rem.items[i], buf, sizeof(buf), nullptr);
            printf(" %s", buf);
        }
        printf("\n");
        summa_cidr_list_free(&rem);
    }

    SummaIpAddr ip;
    size_t      idx = 0u;
    summa_ip_parse_cstr("10.0.1.42", &ip);
    if (summa_cidr_longest_match(parts, 3u, &ip, &idx)) {
        summa_cidr_format(&parts[idx], buf, sizeof(buf), nullptr);
        printf("longest match for 10.0.1.42 -> %s\n", buf);
    }
    return 0;
}
