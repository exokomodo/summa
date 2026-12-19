#define SUMMA_CIDR_IMPLEMENTATION
#include <summa/cidr/cidr.h>
#include <summa/cidr/cidr.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <string.h>

typedef SummaCidrList ScopedCidrList;
static void           destroy_cidr_list(ScopedCidrList l) {
    summa_cidr_list_free(&l);
}
#define SCOPED_CIDR_LIST(var) SUMMA_TEST_SCOPED_VALUE(ScopedCidrList, var, (ScopedCidrList){0}, destroy_cidr_list)

static void assert_ip_canon(const char* input, const char* expected) {
    SummaIpAddr a;
    char        buf[64];
    size_t      len = 0u;
    SUMMA_TEST_ASSERT(summa_ip_parse_cstr(input, &a) == SUMMA_CIDR_OK);
    SUMMA_TEST_ASSERT(summa_ip_format(&a, buf, sizeof(buf), &len) == SUMMA_CIDR_OK);
    SUMMA_TEST_ASSERT_EQ_STR(expected, buf);
    SUMMA_TEST_ASSERT(len == strlen(expected));
}

static void assert_cidr_str(const SummaCidr* c, const char* expected) {
    char   buf[80];
    size_t len = 0u;
    SUMMA_TEST_ASSERT(summa_cidr_format(c, buf, sizeof(buf), &len) == SUMMA_CIDR_OK);
    SUMMA_TEST_ASSERT_EQ_STR(expected, buf);
}

void test_ip_parse_format_rfc5952(void) {
    assert_ip_canon("192.0.2.1", "192.0.2.1");
    assert_ip_canon("0.0.0.0", "0.0.0.0");
    assert_ip_canon("255.255.255.255", "255.255.255.255");

    /* RFC 5952 canonical IPv6 rules */
    assert_ip_canon("0000:0000:0000:0000:0000:0000:0000:0000", "::");
    assert_ip_canon("0:0:0:0:0:0:0:1", "::1");
    assert_ip_canon("FE80:0000:0000:0000:0000:0000:0000:0000", "fe80::");
    assert_ip_canon("2001:0DB8:0000:0000:0000:0000:0002:0001", "2001:db8::2:1");
    assert_ip_canon("2001:db8:0:1:1:1:1:1", "2001:db8:0:1:1:1:1:1"); /* §4.2.2 */
    assert_ip_canon("2001:0:0:1:0:0:0:1", "2001:0:0:1::1");          /* §4.2.3 longest */
    assert_ip_canon("2001:db8:0:0:1:0:0:1", "2001:db8::1:0:0:1");    /* §4.2.3 leftmost tie */
    assert_ip_canon("0:0:0:0:0:ffff:c000:0280", "::ffff:192.0.2.128");
    assert_ip_canon("::FFFF:192.0.2.128", "::ffff:192.0.2.128");

    /* Invalid addresses */
    SummaIpAddr bad;
    SUMMA_TEST_ASSERT(summa_ip_parse_cstr("01.2.3.4", &bad) == SUMMA_CIDR_ERR_INVALID_ADDR);
    SUMMA_TEST_ASSERT(summa_ip_parse_cstr("256.0.0.1", &bad) == SUMMA_CIDR_ERR_INVALID_ADDR);
    SUMMA_TEST_ASSERT(summa_ip_parse_cstr("1.2.3.", &bad) == SUMMA_CIDR_ERR_INVALID_ADDR);
    SUMMA_TEST_ASSERT(summa_ip_parse_cstr("2001::db8::1", &bad) == SUMMA_CIDR_ERR_INVALID_ADDR);
    SUMMA_TEST_ASSERT(summa_ip_parse_cstr("2001:::1", &bad) == SUMMA_CIDR_ERR_INVALID_ADDR);
    SUMMA_TEST_ASSERT(summa_ip_parse_cstr("2001:db8::1:", &bad) == SUMMA_CIDR_ERR_INVALID_ADDR);
    SUMMA_TEST_ASSERT(summa_ip_parse_cstr("", &bad) == SUMMA_CIDR_ERR_INVALID_ADDR);

    /* Arithmetic & v4-mapped conversion */
    SummaIpAddr a, b, v4back;
    bool        ovf = false, udf = false;
    SUMMA_TEST_ASSERT(summa_ip_parse_cstr("255.255.255.254", &a) == SUMMA_CIDR_OK);
    SUMMA_TEST_ASSERT(summa_ip_add(&a, 2u, &b, &ovf) == SUMMA_CIDR_OK && ovf);
    SUMMA_TEST_ASSERT(summa_ip_parse_cstr("0.0.0.1", &a) == SUMMA_CIDR_OK);
    SUMMA_TEST_ASSERT(summa_ip_sub(&a, 2u, &b, &udf) == SUMMA_CIDR_OK && udf);

    SUMMA_TEST_ASSERT(summa_ip_parse_cstr("192.0.2.5", &a) == SUMMA_CIDR_OK);
    SummaIpAddr mapped = summa_ip_to_v6_mapped(&a);
    SUMMA_TEST_ASSERT(summa_ip_is_v4_mapped(&mapped, &v4back));
    SUMMA_TEST_ASSERT(summa_ip_equal(&a, &v4back));
}

void test_ip_classification(void) {
    SummaIpAddr a;
    SUMMA_TEST_ASSERT(summa_ip_parse_cstr("0.0.0.0", &a) == SUMMA_CIDR_OK && summa_ip_is_unspecified(&a));
    SUMMA_TEST_ASSERT(summa_ip_parse_cstr("::", &a) == SUMMA_CIDR_OK && summa_ip_is_unspecified(&a));
    SUMMA_TEST_ASSERT(summa_ip_parse_cstr("127.0.0.1", &a) == SUMMA_CIDR_OK && summa_ip_is_loopback(&a));
    SUMMA_TEST_ASSERT(summa_ip_parse_cstr("::1", &a) == SUMMA_CIDR_OK && summa_ip_is_loopback(&a));
    SUMMA_TEST_ASSERT(summa_ip_parse_cstr("10.1.2.3", &a) == SUMMA_CIDR_OK && summa_ip_is_private(&a));
    SUMMA_TEST_ASSERT(summa_ip_parse_cstr("172.16.5.1", &a) == SUMMA_CIDR_OK && summa_ip_is_private(&a));
    SUMMA_TEST_ASSERT(summa_ip_parse_cstr("192.168.0.1", &a) == SUMMA_CIDR_OK && summa_ip_is_private(&a));
    SUMMA_TEST_ASSERT(summa_ip_parse_cstr("fd12:3456::1", &a) == SUMMA_CIDR_OK && summa_ip_is_private(&a));
    SUMMA_TEST_ASSERT(summa_ip_parse_cstr("169.254.1.2", &a) == SUMMA_CIDR_OK && summa_ip_is_link_local(&a));
    SUMMA_TEST_ASSERT(summa_ip_parse_cstr("fe80::1", &a) == SUMMA_CIDR_OK && summa_ip_is_link_local(&a));
    SUMMA_TEST_ASSERT(summa_ip_parse_cstr("224.0.0.1", &a) == SUMMA_CIDR_OK && summa_ip_is_multicast(&a));
    SUMMA_TEST_ASSERT(summa_ip_parse_cstr("ff02::1", &a) == SUMMA_CIDR_OK && summa_ip_is_multicast(&a));
    SUMMA_TEST_ASSERT(summa_ip_parse_cstr("100.64.0.1", &a) == SUMMA_CIDR_OK && summa_ip_is_cgnat(&a));
    SUMMA_TEST_ASSERT(summa_ip_parse_cstr("192.0.2.1", &a) == SUMMA_CIDR_OK && summa_ip_is_documentation(&a));
    SUMMA_TEST_ASSERT(summa_ip_parse_cstr("2001:db8::1", &a) == SUMMA_CIDR_OK && summa_ip_is_documentation(&a));
    SUMMA_TEST_ASSERT(summa_ip_parse_cstr("8.8.8.8", &a) == SUMMA_CIDR_OK && summa_ip_is_global_unicast(&a));
    SUMMA_TEST_ASSERT(summa_ip_parse_cstr("2606:4700:4700::1111", &a) == SUMMA_CIDR_OK &&
                      summa_ip_is_global_unicast(&a));
    SUMMA_TEST_ASSERT(summa_ip_parse_cstr("10.0.0.1", &a) == SUMMA_CIDR_OK && !summa_ip_is_global_unicast(&a));
}

void test_cidr_parse_contain_overlap_and_lpm(void) {
    SummaCidr c, c2, sup;
    SUMMA_TEST_ASSERT(summa_cidr_parse_cstr("192.168.1.5/24", true, &c) == SUMMA_CIDR_ERR_INVALID_PREFIX);
    SUMMA_TEST_ASSERT(summa_cidr_parse_cstr("192.168.1.5/24", false, &c) == SUMMA_CIDR_OK);
    assert_cidr_str(&c, "192.168.1.0/24");

    SummaIpAddr first = summa_cidr_first_addr(&c);
    SummaIpAddr last  = summa_cidr_last_addr(&c);
    SummaIpAddr mask  = summa_cidr_netmask(SUMMA_IP_V4, 24u);
    char        buf[64];
    SUMMA_TEST_ASSERT(summa_ip_format(&first, buf, sizeof(buf), nullptr) == SUMMA_CIDR_OK);
    SUMMA_TEST_ASSERT_EQ_STR("192.168.1.0", buf);
    SUMMA_TEST_ASSERT(summa_ip_format(&last, buf, sizeof(buf), nullptr) == SUMMA_CIDR_OK);
    SUMMA_TEST_ASSERT_EQ_STR("192.168.1.255", buf);
    SUMMA_TEST_ASSERT(summa_ip_format(&mask, buf, sizeof(buf), nullptr) == SUMMA_CIDR_OK);
    SUMMA_TEST_ASSERT_EQ_STR("255.255.255.0", buf);

    SUMMA_TEST_ASSERT(summa_cidr_parse_cstr("192.168.1.128/25", true, &c2) == SUMMA_CIDR_OK);
    SUMMA_TEST_ASSERT(summa_cidr_contains_cidr(&c, &c2));
    SUMMA_TEST_ASSERT(summa_cidr_overlaps(&c, &c2));
    SUMMA_TEST_ASSERT(!summa_cidr_contains_cidr(&c2, &c));
    SUMMA_TEST_ASSERT(summa_cidr_supernet(&c2, 16u, &sup) == SUMMA_CIDR_OK);
    assert_cidr_str(&sup, "192.168.0.0/16");

    /* Longest-prefix match routing table */
    SummaCidr table[4];
    SUMMA_TEST_ASSERT(summa_cidr_parse_cstr("0.0.0.0/0", true, &table[0]) == SUMMA_CIDR_OK);
    SUMMA_TEST_ASSERT(summa_cidr_parse_cstr("10.0.0.0/8", true, &table[1]) == SUMMA_CIDR_OK);
    SUMMA_TEST_ASSERT(summa_cidr_parse_cstr("10.20.0.0/16", true, &table[2]) == SUMMA_CIDR_OK);
    SUMMA_TEST_ASSERT(summa_cidr_parse_cstr("10.20.30.4/32", true, &table[3]) == SUMMA_CIDR_OK);

    SummaIpAddr ip;
    size_t      idx = 99u;
    SUMMA_TEST_ASSERT(summa_ip_parse_cstr("10.20.30.4", &ip) == SUMMA_CIDR_OK);
    SUMMA_TEST_ASSERT(summa_cidr_longest_match(table, 4u, &ip, &idx) && idx == 3u);
    SUMMA_TEST_ASSERT(summa_ip_parse_cstr("10.20.99.1", &ip) == SUMMA_CIDR_OK);
    SUMMA_TEST_ASSERT(summa_cidr_longest_match(table, 4u, &ip, &idx) && idx == 2u);
    SUMMA_TEST_ASSERT(summa_ip_parse_cstr("10.99.0.1", &ip) == SUMMA_CIDR_OK);
    SUMMA_TEST_ASSERT(summa_cidr_longest_match(table, 4u, &ip, &idx) && idx == 1u);
    SUMMA_TEST_ASSERT(summa_ip_parse_cstr("8.8.8.8", &ip) == SUMMA_CIDR_OK);
    SUMMA_TEST_ASSERT(summa_cidr_longest_match(table, 4u, &ip, &idx) && idx == 0u);
}

void test_cidr_split_range_coalesce_exclude(void) {
    SummaCidr base, rem;
    SUMMA_TEST_ASSERT(summa_cidr_parse_cstr("10.0.0.0/24", true, &base) == SUMMA_CIDR_OK);
    SCOPED_CIDR_LIST(sp) {
        SUMMA_TEST_ASSERT(summa_cidr_split(&base, 26u, &sp) == SUMMA_CIDR_OK);
        SUMMA_TEST_ASSERT(sp.count == 4u);
        assert_cidr_str(&sp.items[0], "10.0.0.0/26");
        assert_cidr_str(&sp.items[1], "10.0.0.64/26");
        assert_cidr_str(&sp.items[2], "10.0.0.128/26");
        assert_cidr_str(&sp.items[3], "10.0.0.192/26");
    }

    SUMMA_TEST_ASSERT(summa_cidr_parse_cstr("2001:db8::/32", true, &base) == SUMMA_CIDR_OK);
    SCOPED_CIDR_LIST(sp6) {
        SUMMA_TEST_ASSERT(summa_cidr_split(&base, 34u, &sp6) == SUMMA_CIDR_OK);
        SUMMA_TEST_ASSERT(sp6.count == 4u);
        assert_cidr_str(&sp6.items[0], "2001:db8::/34");
        assert_cidr_str(&sp6.items[3], "2001:db8:c000::/34");
    }

    /* Range to CIDR */
    SummaIpAddr s, e;
    SUMMA_TEST_ASSERT(summa_ip_parse_cstr("192.168.1.1", &s) == SUMMA_CIDR_OK);
    SUMMA_TEST_ASSERT(summa_ip_parse_cstr("192.168.1.6", &e) == SUMMA_CIDR_OK);
    SCOPED_CIDR_LIST(rg) {
        SUMMA_TEST_ASSERT(summa_cidr_range_to_cidrs(&s, &e, &rg) == SUMMA_CIDR_OK);
        SUMMA_TEST_ASSERT(rg.count == 4u);
        assert_cidr_str(&rg.items[0], "192.168.1.1/32");
        assert_cidr_str(&rg.items[1], "192.168.1.2/31");
        assert_cidr_str(&rg.items[2], "192.168.1.4/31");
        assert_cidr_str(&rg.items[3], "192.168.1.6/32");
    }

    SUMMA_TEST_ASSERT(summa_ip_parse_cstr("0.0.0.0", &s) == SUMMA_CIDR_OK);
    SUMMA_TEST_ASSERT(summa_ip_parse_cstr("255.255.255.255", &e) == SUMMA_CIDR_OK);
    SCOPED_CIDR_LIST(full4) {
        SUMMA_TEST_ASSERT(summa_cidr_range_to_cidrs(&s, &e, &full4) == SUMMA_CIDR_OK);
        SUMMA_TEST_ASSERT(full4.count == 1u);
        assert_cidr_str(&full4.items[0], "0.0.0.0/0");
    }

    SUMMA_TEST_ASSERT(summa_ip_parse_cstr("::", &s) == SUMMA_CIDR_OK);
    SUMMA_TEST_ASSERT(summa_ip_parse_cstr("ffff:ffff:ffff:ffff:ffff:ffff:ffff:ffff", &e) == SUMMA_CIDR_OK);
    SCOPED_CIDR_LIST(full6) {
        SUMMA_TEST_ASSERT(summa_cidr_range_to_cidrs(&s, &e, &full6) == SUMMA_CIDR_OK);
        SUMMA_TEST_ASSERT(full6.count == 1u);
        assert_cidr_str(&full6.items[0], "::/0");
    }

    /* Coalesce (mixed v4 + v6, subsumed + adjacent siblings) */
    SummaCidr inputs[5];
    SUMMA_TEST_ASSERT(summa_cidr_parse_cstr("10.0.0.0/25", true, &inputs[0]) == SUMMA_CIDR_OK);
    SUMMA_TEST_ASSERT(summa_cidr_parse_cstr("10.0.0.128/25", true, &inputs[1]) == SUMMA_CIDR_OK);
    SUMMA_TEST_ASSERT(summa_cidr_parse_cstr("10.0.1.0/24", true, &inputs[2]) == SUMMA_CIDR_OK);
    SUMMA_TEST_ASSERT(summa_cidr_parse_cstr("10.0.0.64/26", true, &inputs[3]) == SUMMA_CIDR_OK);
    SUMMA_TEST_ASSERT(summa_cidr_parse_cstr("2001:db8::/32", true, &inputs[4]) == SUMMA_CIDR_OK);
    SCOPED_CIDR_LIST(co) {
        SUMMA_TEST_ASSERT(summa_cidr_coalesce(inputs, 5u, &co) == SUMMA_CIDR_OK);
        SUMMA_TEST_ASSERT(co.count == 2u);
        assert_cidr_str(&co.items[0], "10.0.0.0/23");
        assert_cidr_str(&co.items[1], "2001:db8::/32");
    }

    /* Exclude */
    SUMMA_TEST_ASSERT(summa_cidr_parse_cstr("10.0.0.0/24", true, &base) == SUMMA_CIDR_OK);
    SUMMA_TEST_ASSERT(summa_cidr_parse_cstr("10.0.0.128/26", true, &rem) == SUMMA_CIDR_OK);
    SCOPED_CIDR_LIST(ex) {
        SUMMA_TEST_ASSERT(summa_cidr_exclude(&base, &rem, &ex) == SUMMA_CIDR_OK);
        SUMMA_TEST_ASSERT(ex.count == 2u);
        assert_cidr_str(&ex.items[0], "10.0.0.0/25");
        assert_cidr_str(&ex.items[1], "10.0.0.192/26");
    }
    SCOPED_CIDR_LIST(ex_all) {
        SUMMA_TEST_ASSERT(summa_cidr_exclude(&rem, &base, &ex_all) == SUMMA_CIDR_OK);
        SUMMA_TEST_ASSERT(ex_all.count == 0u);
    }
    SummaCidr other;
    SUMMA_TEST_ASSERT(summa_cidr_parse_cstr("192.168.0.0/24", true, &other) == SUMMA_CIDR_OK);
    SCOPED_CIDR_LIST(ex_none) {
        SUMMA_TEST_ASSERT(summa_cidr_exclude(&base, &other, &ex_none) == SUMMA_CIDR_OK);
        SUMMA_TEST_ASSERT(ex_none.count == 1u);
        assert_cidr_str(&ex_none.items[0], "10.0.0.0/24");
    }
}

void test_cidr_errors_and_status(void) {
    SummaCidr   c;
    SummaIpAddr v4, v6;
    SUMMA_TEST_ASSERT(summa_cidr_parse_cstr("10.0.0.0/33", false, &c) == SUMMA_CIDR_ERR_INVALID_PREFIX);
    SUMMA_TEST_ASSERT(summa_cidr_parse_cstr("10.0.0.0/08", false, &c) == SUMMA_CIDR_ERR_INVALID_PREFIX);
    SUMMA_TEST_ASSERT(summa_cidr_parse_cstr("10.0.0.0", false, &c) == SUMMA_CIDR_ERR_INVALID_PREFIX);
    SUMMA_TEST_ASSERT(summa_ip_parse_cstr("10.0.0.1", &v4) == SUMMA_CIDR_OK);
    SUMMA_TEST_ASSERT(summa_ip_parse_cstr("::1", &v6) == SUMMA_CIDR_OK);

    SCOPED_CIDR_LIST(list) {
        SUMMA_TEST_ASSERT(summa_cidr_range_to_cidrs(&v4, &v6, &list) == SUMMA_CIDR_ERR_FAMILY_MISMATCH);
    }
    char   tiny[2];
    size_t need = 0u;
    SUMMA_TEST_ASSERT(summa_ip_format(&v4, tiny, sizeof(tiny), &need) == SUMMA_CIDR_ERR_BUFFER_TOO_SMALL);
    SUMMA_TEST_ASSERT(need == 8u);
    SUMMA_TEST_ASSERT_EQ_STR("ok", summa_cidr_status_str(SUMMA_CIDR_OK));
    SUMMA_TEST_ASSERT(strlen(summa_cidr_status_str(SUMMA_CIDR_ERR_FAMILY_MISMATCH)) > 0u);
    SUMMA_TEST_ASSERT(strlen(summa_cidr_status_str((SummaCidrStatus)99)) > 0u);
}

int main(int argc, char** argv) {
    summa_test_begin("cidr", argc, argv);
    SUMMA_TEST_RUN(test_ip_parse_format_rfc5952);
    SUMMA_TEST_RUN(test_ip_classification);
    SUMMA_TEST_RUN(test_cidr_parse_contain_overlap_and_lpm);
    SUMMA_TEST_RUN(test_cidr_split_range_coalesce_exclude);
    SUMMA_TEST_RUN(test_cidr_errors_and_status);
    return summa_test_end();
}
