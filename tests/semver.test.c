#define SUMMA_SEMVER_IMPLEMENTATION
#include <summa/semver/semver.h>
#include <summa/semver/semver.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <stdint.h>
#include <string.h>

static void destroy_semver(SummaSemver v) {
    summa_semver_free(&v);
}
#define SCOPED_SEMVER(var) SUMMA_TEST_SCOPED_VALUE(SummaSemver, var, ((SummaSemver){0}), destroy_semver)

static void destroy_semver_buf(SummaSemverBuffer b) {
    summa_semver_buffer_free(&b);
}
#define SCOPED_SEMVER_BUF(var) \
    SUMMA_TEST_SCOPED_VALUE(SummaSemverBuffer, var, ((SummaSemverBuffer){0}), destroy_semver_buf)

typedef SummaSemverRange* ScopedSemverRange;
static void               destroy_semver_range(ScopedSemverRange r) {
    summa_semver_range_free(r);
}
#define SCOPED_SEMVER_RANGE(var) SUMMA_TEST_SCOPED_VALUE(ScopedSemverRange, var, nullptr, destroy_semver_range)

void test_semver_parse_format_and_errors(void) {
    SCOPED_SEMVER(v) {
        SUMMA_TEST_ASSERT(summa_semver_parse_cstr("1.2.3-alpha.1+001.sha", &v) == SUMMA_SEMVER_OK);
        SUMMA_TEST_ASSERT(v.major == 1u && v.minor == 2u && v.patch == 3u);
        SUMMA_TEST_ASSERT_EQ_INT(2, (int)v.prerelease_count);
        SUMMA_TEST_ASSERT(!v.prerelease[0].is_numeric);
        SUMMA_TEST_ASSERT(v.prerelease[1].is_numeric && v.prerelease[1].num == 1u);
        SUMMA_TEST_ASSERT_EQ_INT(2, (int)v.build_count);

        SCOPED_SEMVER_BUF(buf) {
            SUMMA_TEST_ASSERT(summa_semver_format(&v, &buf) == SUMMA_SEMVER_OK);
            SUMMA_TEST_ASSERT_EQ_STR("1.2.3-alpha.1+001.sha", buf.data);
        }
    }

    SCOPED_SEMVER(len) {
        const char* s = "  v2.0.1-rc.0  ";
        SUMMA_TEST_ASSERT(summa_semver_parse_lenient(s, strlen(s), &len) == SUMMA_SEMVER_OK);
        SUMMA_TEST_ASSERT(len.major == 2u && len.minor == 0u && len.patch == 1u);
    }

    const char* bad_syntax[] = {"", "v1.2.3", "1.2", "01.2.3", "1.02.3", "1.2.03", "1.2.3-01", "1.2.3-", "1.2.3+"};
    for (size_t i = 0u; i < sizeof(bad_syntax) / sizeof(bad_syntax[0]); ++i) {
        SCOPED_SEMVER(tmp) {
            SUMMA_TEST_ASSERT(summa_semver_parse_cstr(bad_syntax[i], &tmp) == SUMMA_SEMVER_ERR_SYNTAX);
        }
    }
    SCOPED_SEMVER(ovf) {
        SUMMA_TEST_ASSERT(summa_semver_parse_cstr("99999999999999999999999.0.0", &ovf) == SUMMA_SEMVER_ERR_OVERFLOW);
    }
}

void test_semver_precedence_bump_and_sort(void) {
    /* Official SemVer 2.0.0 §11.4.4 precedence chain. */
    const char* ordered[] = {
        "1.0.0-alpha",
        "1.0.0-alpha.1",
        "1.0.0-alpha.beta",
        "1.0.0-beta",
        "1.0.0-beta.2",
        "1.0.0-beta.11",
        "1.0.0-rc.1",
        "1.0.0",
    };
    const size_t n = sizeof(ordered) / sizeof(ordered[0]);
    SummaSemver  vers[8];
    memset(vers, 0, sizeof(vers));
    for (size_t i = 0u; i < n; ++i) {
        SUMMA_TEST_ASSERT(summa_semver_parse_cstr(ordered[n - 1u - i], &vers[i]) == SUMMA_SEMVER_OK);
    }
    summa_semver_sort(vers, n);
    for (size_t i = 0u; i < n; ++i) {
        SCOPED_SEMVER_BUF(buf) {
            SUMMA_TEST_ASSERT(summa_semver_format(&vers[i], &buf) == SUMMA_SEMVER_OK);
            SUMMA_TEST_ASSERT_EQ_STR(ordered[i], buf.data);
        }
        if (i + 1u < n) {
            SUMMA_TEST_ASSERT(summa_semver_compare(&vers[i], &vers[i + 1u]) < 0);
        }
        summa_semver_free(&vers[i]);
    }

    SCOPED_SEMVER(b1)
    SCOPED_SEMVER(b2) {
        SUMMA_TEST_ASSERT(summa_semver_parse_cstr("1.0.0+build.1", &b1) == SUMMA_SEMVER_OK);
        SUMMA_TEST_ASSERT(summa_semver_parse_cstr("1.0.0+build.2", &b2) == SUMMA_SEMVER_OK);
        SUMMA_TEST_ASSERT_EQ_INT(0, summa_semver_compare(&b1, &b2));
        SUMMA_TEST_ASSERT(!summa_semver_equal_with_build(&b1, &b2));
    }

    SCOPED_SEMVER(pre)
    SCOPED_SEMVER(bm)
    SCOPED_SEMVER(bn)
    SCOPED_SEMVER(bp) {
        SUMMA_TEST_ASSERT(summa_semver_parse_cstr("2.0.0-rc.1", &pre) == SUMMA_SEMVER_OK);
        SUMMA_TEST_ASSERT(summa_semver_bump_major(&pre, &bm) == SUMMA_SEMVER_OK);
        SUMMA_TEST_ASSERT(bm.major == 2u && bm.minor == 0u && bm.patch == 0u && bm.prerelease_count == 0u);
        SUMMA_TEST_ASSERT(summa_semver_bump_minor(&pre, &bn) == SUMMA_SEMVER_OK);
        SUMMA_TEST_ASSERT(bn.major == 2u && bn.minor == 0u && bn.patch == 0u && bn.prerelease_count == 0u);
        SUMMA_TEST_ASSERT(summa_semver_bump_patch(&pre, &bp) == SUMMA_SEMVER_OK);
        SUMMA_TEST_ASSERT(bp.major == 2u && bp.minor == 0u && bp.patch == 0u && bp.prerelease_count == 0u);
    }

    SCOPED_SEMVER(maxv)
    SCOPED_SEMVER(out) {
        maxv.major = UINT64_MAX;
        SUMMA_TEST_ASSERT(summa_semver_bump_major(&maxv, &out) == SUMMA_SEMVER_ERR_OVERFLOW);
    }
}

void test_semver_ranges_and_max_satisfying(void) {
    SUMMA_TEST_ASSERT(summa_semver_satisfies_cstr("1.5.0", "^1.2.3"));
    SUMMA_TEST_ASSERT(!summa_semver_satisfies_cstr("2.0.0-alpha.1", "^1.2.3"));
    SUMMA_TEST_ASSERT(summa_semver_satisfies_cstr("0.2.9", "^0.2.3"));
    SUMMA_TEST_ASSERT(!summa_semver_satisfies_cstr("0.3.0", "^0.2.3"));
    SUMMA_TEST_ASSERT(summa_semver_satisfies_cstr("0.0.3", "^0.0.3"));
    SUMMA_TEST_ASSERT(!summa_semver_satisfies_cstr("0.0.4", "^0.0.3"));
    SUMMA_TEST_ASSERT(summa_semver_satisfies_cstr("0.0.9", "^0.0"));
    SUMMA_TEST_ASSERT(!summa_semver_satisfies_cstr("0.1.0", "^0.0"));

    SUMMA_TEST_ASSERT(summa_semver_satisfies_cstr("1.2.9", "~1.2.3"));
    SUMMA_TEST_ASSERT(!summa_semver_satisfies_cstr("1.3.0", "~1.2.3"));
    SUMMA_TEST_ASSERT(summa_semver_satisfies_cstr("1.9.0", "~1"));
    SUMMA_TEST_ASSERT(summa_semver_satisfies_cstr("2.3.4", "1.2.3 - 2.3.4"));
    SUMMA_TEST_ASSERT(summa_semver_satisfies_cstr("2.3.9", "1.2 - 2.3"));
    SUMMA_TEST_ASSERT(!summa_semver_satisfies_cstr("2.4.0", "1.2 - 2.3"));
    SUMMA_TEST_ASSERT(summa_semver_satisfies_cstr("1.4.0", "1.x"));
    SUMMA_TEST_ASSERT(summa_semver_satisfies_cstr("3.1.0", ">=1.0.0 <2.0.0 || >=3.0.0, <4.0.0"));
    SUMMA_TEST_ASSERT(!summa_semver_satisfies_cstr("2.5.0", ">=1.0.0 <2.0.0 || >=3.0.0, <4.0.0"));

    /* Prerelease gating on matching tuple vs include_prerelease. */
    SUMMA_TEST_ASSERT(summa_semver_satisfies_cstr("0.2.3-beta.3", "^0.2.3-beta.2"));
    SUMMA_TEST_ASSERT(!summa_semver_satisfies_cstr("0.2.4-alpha.1", "^0.2.3-beta.2"));

    SCOPED_SEMVER_RANGE(rng) {
        SUMMA_TEST_ASSERT(summa_semver_range_parse("^1.0.0", 6u, &rng) == SUMMA_SEMVER_OK);
        const char* pool[] = {"0.9.0", "1.2.0", "1.9.5", "2.0.0-alpha.1", "2.1.0"};
        SummaSemver vers[5];
        memset(vers, 0, sizeof(vers));
        for (size_t i = 0u; i < 5u; ++i) {
            SUMMA_TEST_ASSERT(summa_semver_parse_cstr(pool[i], &vers[i]) == SUMMA_SEMVER_OK);
        }
        SUMMA_TEST_ASSERT_EQ_INT(2, (int)summa_semver_max_satisfying(vers, 5u, rng, false));
        SUMMA_TEST_ASSERT_EQ_INT(2, (int)summa_semver_max_satisfying(vers, 5u, rng, true));
        for (size_t i = 0u; i < 5u; ++i) {
            summa_semver_free(&vers[i]);
        }
    }
}

int main(int argc, char** argv) {
    summa_test_begin("semver", argc, argv);
    SUMMA_TEST_RUN(test_semver_parse_format_and_errors);
    SUMMA_TEST_RUN(test_semver_precedence_bump_and_sort);
    SUMMA_TEST_RUN(test_semver_ranges_and_max_satisfying);
    return summa_test_end();
}
