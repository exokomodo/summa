#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#define SUMMA_UTF8_IMPLEMENTATION
#include <summa/utf8/utf8.h>
#include <summa/utf8/utf8.h> /* verify include guard */

#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef uint16_t* Utf16Buf;
typedef char*     Utf8Buf;

#define SCOPED_UTF16(var, init) SUMMA_TEST_SCOPED_VALUE(Utf16Buf, var, init, summa_utf8_free_buf)
#define SCOPED_UTF8(var, init) SUMMA_TEST_SCOPED_VALUE(Utf8Buf, var, init, summa_utf8_free_buf)

void test_valid_boundaries_and_encode(void) {
    /* Valid & invalid codepoint checks */
    SUMMA_TEST_ASSERT(summa_utf8_is_valid_codepoint(0x0000u));
    SUMMA_TEST_ASSERT(summa_utf8_is_valid_codepoint(0x007Fu));
    SUMMA_TEST_ASSERT(summa_utf8_is_valid_codepoint(0x0080u));
    SUMMA_TEST_ASSERT(summa_utf8_is_valid_codepoint(0x07FFu));
    SUMMA_TEST_ASSERT(summa_utf8_is_valid_codepoint(0x0800u));
    SUMMA_TEST_ASSERT(summa_utf8_is_valid_codepoint(0xD7FFu));
    SUMMA_TEST_ASSERT(!summa_utf8_is_valid_codepoint(0xD800u));
    SUMMA_TEST_ASSERT(!summa_utf8_is_valid_codepoint(0xDBFFu));
    SUMMA_TEST_ASSERT(!summa_utf8_is_valid_codepoint(0xDC00u));
    SUMMA_TEST_ASSERT(!summa_utf8_is_valid_codepoint(0xDFFFu));
    SUMMA_TEST_ASSERT(summa_utf8_is_valid_codepoint(0xE000u));
    SUMMA_TEST_ASSERT(summa_utf8_is_valid_codepoint(0xFFFFu));
    SUMMA_TEST_ASSERT(summa_utf8_is_valid_codepoint(0x10000u));
    SUMMA_TEST_ASSERT(summa_utf8_is_valid_codepoint(SUMMA_UTF8_MAX_CODEPOINT));
    SUMMA_TEST_ASSERT(!summa_utf8_is_valid_codepoint(0x110000u));
    SUMMA_TEST_ASSERT(!summa_utf8_is_valid_codepoint(UINT32_MAX));

    /* Codepoint byte lengths */
    SUMMA_TEST_ASSERT_EQ(1u, summa_utf8_codepoint_len(0x0000u));
    SUMMA_TEST_ASSERT_EQ(1u, summa_utf8_codepoint_len(0x007Fu));
    SUMMA_TEST_ASSERT_EQ(2u, summa_utf8_codepoint_len(0x0080u));
    SUMMA_TEST_ASSERT_EQ(2u, summa_utf8_codepoint_len(0x07FFu));
    SUMMA_TEST_ASSERT_EQ(3u, summa_utf8_codepoint_len(0x0800u));
    SUMMA_TEST_ASSERT_EQ(3u, summa_utf8_codepoint_len(0xD7FFu));
    SUMMA_TEST_ASSERT_EQ(0u, summa_utf8_codepoint_len(0xD800u));
    SUMMA_TEST_ASSERT_EQ(0u, summa_utf8_codepoint_len(0xDFFFu));
    SUMMA_TEST_ASSERT_EQ(3u, summa_utf8_codepoint_len(0xE000u));
    SUMMA_TEST_ASSERT_EQ(3u, summa_utf8_codepoint_len(0xFFFFu));
    SUMMA_TEST_ASSERT_EQ(4u, summa_utf8_codepoint_len(0x10000u));
    SUMMA_TEST_ASSERT_EQ(4u, summa_utf8_codepoint_len(0x10FFFFu));
    SUMMA_TEST_ASSERT_EQ(0u, summa_utf8_codepoint_len(0x110000u));

    /* Invalid encode arguments */
    char scratch[4] = {};
    SUMMA_TEST_ASSERT_EQ(0u, summa_utf8_encode(0x0041u, nullptr));
    SUMMA_TEST_ASSERT_EQ(0u, summa_utf8_encode(0xD800u, scratch));
    SUMMA_TEST_ASSERT_EQ(0u, summa_utf8_encode(0xDFFFu, scratch));
    SUMMA_TEST_ASSERT_EQ(0u, summa_utf8_encode(0x110000u, scratch));

    /* 1..4 byte min/max boundaries encode/validate/decode roundtrip */
    const struct {
        uint32_t cp;
        size_t   expected_len;
        uint8_t  expected_bytes[4];
    } cases[] = {
        {0x000000u, 1u, {0x00u, 0u, 0u, 0u}},
        {0x00007Fu, 1u, {0x7Fu, 0u, 0u, 0u}},
        {0x000080u, 2u, {0xC2u, 0x80u, 0u, 0u}},
        {0x0007FFu, 2u, {0xDFu, 0xBFu, 0u, 0u}},
        {0x000800u, 3u, {0xE0u, 0xA0u, 0x80u, 0u}},
        {0x00D7FFu, 3u, {0xEDu, 0x9Fu, 0xBFu, 0u}},
        {0x00E000u, 3u, {0xEEu, 0x80u, 0x80u, 0u}},
        {0x00FFFFu, 3u, {0xEFu, 0xBFu, 0xBFu, 0u}},
        {0x010000u, 4u, {0xF0u, 0x90u, 0x80u, 0x80u}},
        {0x01F600u, 4u, {0xF0u, 0x9Fu, 0x98u, 0x80u}},
        {0x10FFFFu, 4u, {0xF4u, 0x8Fu, 0xBFu, 0xBFu}},
    };

    for (size_t i = 0u; i < sizeof(cases) / sizeof(cases[0]); i++) {
        char         buf[4] = {};
        const size_t n      = summa_utf8_encode(cases[i].cp, buf);
        SUMMA_TEST_ASSERT_EQ(cases[i].expected_len, n);
        SUMMA_TEST_ASSERT_EQ(0, memcmp(buf, cases[i].expected_bytes, n));

        size_t err_off = 999u;
        SUMMA_TEST_ASSERT(summa_utf8_validate(buf, n, &err_off));
        SUMMA_TEST_ASSERT_EQ(n, err_off);

        size_t   off = 0u;
        uint32_t cp  = 0u;
        SUMMA_TEST_ASSERT(summa_utf8_decode(buf, n, &off, &cp));
        SUMMA_TEST_ASSERT_EQ(n, off);
        SUMMA_TEST_ASSERT_EQ(cases[i].cp, cp);
    }

    /* Empty, null, and embedded NUL handling */
    size_t err_off = 99u;
    SUMMA_TEST_ASSERT(summa_utf8_validate("", 0u, &err_off));
    SUMMA_TEST_ASSERT_EQ(0u, err_off);
    SUMMA_TEST_ASSERT(summa_utf8_validate(nullptr, 0u, &err_off));
    SUMMA_TEST_ASSERT_EQ(0u, err_off);
    SUMMA_TEST_ASSERT(!summa_utf8_validate(nullptr, 3u, &err_off));
    SUMMA_TEST_ASSERT_EQ(0u, err_off);
    SUMMA_TEST_ASSERT(summa_utf8_validate("ok", 2u, nullptr));

    const char nul_str[] = {'a', '\0', 'b'};
    SUMMA_TEST_ASSERT(summa_utf8_validate(nul_str, sizeof(nul_str), &err_off));
    SUMMA_TEST_ASSERT_EQ(3u, err_off);

    /* SWAR ASCII fast-path across alignments 0..15 and lengths 0..64 */
    char swar_buf[80] = {};
    for (size_t i = 0u; i < sizeof(swar_buf); i++) {
        swar_buf[i] = (char)(' ' + (i % 95u));
    }
    for (size_t align = 0u; align < 16u; align++) {
        for (size_t len = 0u; len <= 48u; len++) {
            SUMMA_TEST_ASSERT(summa_utf8_validate(swar_buf + align, len, &err_off));
            SUMMA_TEST_ASSERT_EQ(len, err_off);
        }
    }
}

void test_rfc3629_invalid_vectors(void) {
    const struct {
        size_t  len;
        uint8_t bytes[8];
        size_t  err_offset;
    } invalid[] = {
        /* Overlong 2-byte (< U+0080) */
        {2u, {0xC0u, 0x80u}, 0u},
        {2u, {0xC0u, 0xAFu}, 0u},
        {2u, {0xC1u, 0xBFu}, 0u},
        /* Overlong 3-byte (< U+0800) */
        {3u, {0xE0u, 0x80u, 0x80u}, 0u},
        {3u, {0xE0u, 0x80u, 0xAFu}, 0u},
        {3u, {0xE0u, 0x9Fu, 0xBFu}, 0u},
        /* Overlong 4-byte (< U+10000) */
        {4u, {0xF0u, 0x80u, 0x80u, 0x80u}, 0u},
        {4u, {0xF0u, 0x8Fu, 0xBFu, 0xBFu}, 0u},
        /* UTF-16 surrogates (U+D800..U+DFFF) */
        {3u, {0xEDu, 0xA0u, 0x80u}, 0u},
        {3u, {0xEDu, 0xADu, 0xBFu}, 0u},
        {3u, {0xEDu, 0xAEu, 0x80u}, 0u},
        {3u, {0xEDu, 0xBFu, 0xBFu}, 0u},
        /* Codepoints > U+10FFFF and invalid lead bytes */
        {4u, {0xF4u, 0x90u, 0x80u, 0x80u}, 0u},
        {4u, {0xF4u, 0xBFu, 0xBFu, 0xBFu}, 0u},
        {4u, {0xF5u, 0x80u, 0x80u, 0x80u}, 0u},
        {1u, {0xFEu}, 0u},
        {1u, {0xFFu}, 0u},
        /* Orphan continuation bytes */
        {1u, {0x80u}, 0u},
        {1u, {0xBFu}, 0u},
        {2u, {'a', 0x80u}, 1u},
        /* Truncated trailing sequences */
        {1u, {0xC2u}, 0u},
        {2u, {0xE0u, 0xA0u}, 0u},
        {2u, {0xE2u, 0x82u}, 0u},
        {1u, {0xF0u}, 0u},
        {2u, {0xF0u, 0x9Fu}, 0u},
        {3u, {0xF0u, 0x9Fu, 0x98u}, 0u},
        /* Non-continuation in second/third/fourth byte */
        {2u, {0xC2u, 'A'}, 0u},
        {3u, {0xE2u, 0x82u, 'A'}, 0u},
        {4u, {0xF0u, 0x9Fu, 0x98u, 'A'}, 0u},
        /* Valid prefix followed by invalid sequence */
        {5u, {0xC3u, 0xA9u, 0xEDu, 0xA0u, 0x80u}, 2u},
    };

    for (size_t i = 0u; i < sizeof(invalid) / sizeof(invalid[0]); i++) {
        size_t err_off = 999u;
        SUMMA_TEST_ASSERT(!summa_utf8_validate((const char*)invalid[i].bytes, invalid[i].len, &err_off));
        SUMMA_TEST_ASSERT_EQ(invalid[i].err_offset, err_off);

        /* Also verify after >= 16 ASCII bytes (exercising SWAR path + tail error) */
        char padded[32] = {};
        memset(padded, 'a', 17u);
        memcpy(padded + 17u, invalid[i].bytes, invalid[i].len);
        SUMMA_TEST_ASSERT(!summa_utf8_validate(padded, 17u + invalid[i].len, &err_off));
        SUMMA_TEST_ASSERT_EQ(17u + invalid[i].err_offset, err_off);
    }

    /* Strict decode leaves offset untouched and writes 0 to out_cp on failure */
    const uint8_t bad_seq[] = {0xE2u, 0x82u};
    size_t        off       = 0u;
    uint32_t      cp        = 123u;
    SUMMA_TEST_ASSERT(!summa_utf8_decode((const char*)bad_seq, sizeof(bad_seq), &off, &cp));
    SUMMA_TEST_ASSERT_EQ(0u, off);
    SUMMA_TEST_ASSERT_EQ(0u, cp);

    /* End-of-input & null checks on decode */
    off = 1u;
    cp  = 99u;
    SUMMA_TEST_ASSERT(!summa_utf8_decode("x", 1u, &off, &cp));
    SUMMA_TEST_ASSERT_EQ(1u, off);
    SUMMA_TEST_ASSERT_EQ(0u, cp);
    SUMMA_TEST_ASSERT(!summa_utf8_decode("x", 1u, nullptr, &cp));
    SUMMA_TEST_ASSERT_EQ(0u, cp);
}

void test_decode_lossy_maximal_subpart(void) {
    /* Truncated 3-byte prefix \xE2\x82 -> 1 U+FFFD */
    {
        const uint8_t in[] = {0xE2u, 0x82u};
        size_t        off  = 0u;
        uint32_t      cp   = 0u;
        SUMMA_TEST_ASSERT(summa_utf8_decode_lossy((const char*)in, sizeof(in), &off, &cp));
        SUMMA_TEST_ASSERT_EQ(SUMMA_UTF8_REPLACEMENT_CHAR, cp);
        SUMMA_TEST_ASSERT_EQ(2u, off);
        SUMMA_TEST_ASSERT(!summa_utf8_decode_lossy((const char*)in, sizeof(in), &off, &cp));
        SUMMA_TEST_ASSERT_EQ(0u, cp);
    }

    /* Truncated 4-byte prefix \xF0\x9F\x98 -> 1 U+FFFD */
    {
        const uint8_t in[] = {0xF0u, 0x9Fu, 0x98u};
        size_t        off  = 0u;
        uint32_t      cp   = 0u;
        SUMMA_TEST_ASSERT(summa_utf8_decode_lossy((const char*)in, sizeof(in), &off, &cp));
        SUMMA_TEST_ASSERT_EQ(SUMMA_UTF8_REPLACEMENT_CHAR, cp);
        SUMMA_TEST_ASSERT_EQ(3u, off);
        SUMMA_TEST_ASSERT(!summa_utf8_decode_lossy((const char*)in, sizeof(in), &off, &cp));
    }

    /* \xE2\x82A -> U+FFFD (2 bytes) + 'A' (1 byte) */
    {
        const uint8_t in[] = {0xE2u, 0x82u, 'A'};
        size_t        off  = 0u;
        uint32_t      cp   = 0u;
        SUMMA_TEST_ASSERT(summa_utf8_decode_lossy((const char*)in, sizeof(in), &off, &cp));
        SUMMA_TEST_ASSERT_EQ(SUMMA_UTF8_REPLACEMENT_CHAR, cp);
        SUMMA_TEST_ASSERT_EQ(2u, off);
        SUMMA_TEST_ASSERT(summa_utf8_decode_lossy((const char*)in, sizeof(in), &off, &cp));
        SUMMA_TEST_ASSERT_EQ((uint32_t)'A', cp);
        SUMMA_TEST_ASSERT_EQ(3u, off);
    }

    /* Overlong \xC0\xAF -> 2 U+FFFDs */
    {
        const uint8_t in[] = {0xC0u, 0xAFu};
        size_t        off  = 0u;
        uint32_t      cp   = 0u;
        SUMMA_TEST_ASSERT(summa_utf8_decode_lossy((const char*)in, sizeof(in), &off, &cp));
        SUMMA_TEST_ASSERT_EQ(SUMMA_UTF8_REPLACEMENT_CHAR, cp);
        SUMMA_TEST_ASSERT_EQ(1u, off);
        SUMMA_TEST_ASSERT(summa_utf8_decode_lossy((const char*)in, sizeof(in), &off, &cp));
        SUMMA_TEST_ASSERT_EQ(SUMMA_UTF8_REPLACEMENT_CHAR, cp);
        SUMMA_TEST_ASSERT_EQ(2u, off);
        SUMMA_TEST_ASSERT(!summa_utf8_decode_lossy((const char*)in, sizeof(in), &off, &cp));
    }

    /* Surrogate \xED\xA0\x80 -> 3 U+FFFDs */
    {
        const uint8_t in[] = {0xEDu, 0xA0u, 0x80u};
        size_t        off  = 0u;
        uint32_t      cp   = 0u;
        for (size_t step = 1u; step <= 3u; step++) {
            SUMMA_TEST_ASSERT(summa_utf8_decode_lossy((const char*)in, sizeof(in), &off, &cp));
            SUMMA_TEST_ASSERT_EQ(SUMMA_UTF8_REPLACEMENT_CHAR, cp);
            SUMMA_TEST_ASSERT_EQ(step, off);
        }
        SUMMA_TEST_ASSERT(!summa_utf8_decode_lossy((const char*)in, sizeof(in), &off, &cp));
    }

    /* Out-of-range \xF4\x90\x80\x80 -> 4 U+FFFDs */
    {
        const uint8_t in[] = {0xF4u, 0x90u, 0x80u, 0x80u};
        size_t        off  = 0u;
        uint32_t      cp   = 0u;
        for (size_t step = 1u; step <= 4u; step++) {
            SUMMA_TEST_ASSERT(summa_utf8_decode_lossy((const char*)in, sizeof(in), &off, &cp));
            SUMMA_TEST_ASSERT_EQ(SUMMA_UTF8_REPLACEMENT_CHAR, cp);
            SUMMA_TEST_ASSERT_EQ(step, off);
        }
        SUMMA_TEST_ASSERT(!summa_utf8_decode_lossy((const char*)in, sizeof(in), &off, &cp));
    }

    /* Mixed valid + invalid + valid */
    {
        const uint8_t  in[]       = {'Z', 0xF0u, 0x9Fu, 0xC3u, 0xA9u, 0xF0u, 0x9Fu, 0x98u, 0x80u};
        const uint32_t expected[] = {'Z', SUMMA_UTF8_REPLACEMENT_CHAR, 0x00E9u, 0x1F600u};
        size_t         off        = 0u;
        uint32_t       cp         = 0u;
        for (size_t i = 0u; i < sizeof(expected) / sizeof(expected[0]); i++) {
            SUMMA_TEST_ASSERT(summa_utf8_decode_lossy((const char*)in, sizeof(in), &off, &cp));
            SUMMA_TEST_ASSERT_EQ(expected[i], cp);
        }
        SUMMA_TEST_ASSERT_EQ(sizeof(in), off);
        SUMMA_TEST_ASSERT(!summa_utf8_decode_lossy((const char*)in, sizeof(in), &off, &cp));
    }
}

void test_forward_and_backward_cursors(void) {
    /* Mix 1-byte, embedded NUL, 2-byte, 3-byte, 4-byte codepoints */
    const uint32_t cps[] = {'H', 0x0000u, 0x00E9u, 0x20ACu, 0x1F600u, 0x4E2Du, 0x10FFFFu, '!'};
    char           buf[32];
    size_t         offsets[9] = {};
    size_t         total      = 0u;

    for (size_t i = 0u; i < sizeof(cps) / sizeof(cps[0]); i++) {
        offsets[i] = total;
        total += summa_utf8_encode(cps[i], buf + total);
    }
    offsets[8] = total;

    /* Forward iteration */
    size_t off = 0u;
    for (size_t i = 0u; i < sizeof(cps) / sizeof(cps[0]); i++) {
        uint32_t cp = 0u;
        SUMMA_TEST_ASSERT(summa_utf8_decode(buf, total, &off, &cp));
        SUMMA_TEST_ASSERT_EQ(cps[i], cp);
        SUMMA_TEST_ASSERT_EQ(offsets[i + 1u], off);
    }
    uint32_t eof_cp = 77u;
    SUMMA_TEST_ASSERT(!summa_utf8_decode(buf, total, &off, &eof_cp));
    SUMMA_TEST_ASSERT_EQ(0u, eof_cp);

    /* Backward iteration (exact inverse identity) */
    for (size_t i = sizeof(cps) / sizeof(cps[0]); i > 0u; i--) {
        uint32_t cp = 0u;
        SUMMA_TEST_ASSERT(summa_utf8_decode_prev(buf, &off, &cp));
        SUMMA_TEST_ASSERT_EQ(cps[i - 1u], cp);
        SUMMA_TEST_ASSERT_EQ(offsets[i - 1u], off);
    }
    SUMMA_TEST_ASSERT_EQ(0u, off);

    /* At offset 0 or nullptr fails cleanly */
    uint32_t fail_cp = 55u;
    SUMMA_TEST_ASSERT(!summa_utf8_decode_prev(buf, &off, &fail_cp));
    SUMMA_TEST_ASSERT_EQ(0u, off);
    SUMMA_TEST_ASSERT_EQ(0u, fail_cp);
    off = 1u;
    SUMMA_TEST_ASSERT(!summa_utf8_decode_prev(nullptr, &off, &fail_cp));
    SUMMA_TEST_ASSERT_EQ(1u, off);
    SUMMA_TEST_ASSERT_EQ(0u, fail_cp);
    SUMMA_TEST_ASSERT(!summa_utf8_decode_prev(buf, nullptr, &fail_cp));

    /* Backward rejection on mid-sequence offset and malformed tails */
    const size_t mid_offset = offsets[4] + 2u; /* inside 4-byte emoji */
    off                     = mid_offset;
    SUMMA_TEST_ASSERT(!summa_utf8_decode_prev(buf, &off, &fail_cp));
    SUMMA_TEST_ASSERT_EQ(mid_offset, off);
    SUMMA_TEST_ASSERT_EQ(0u, fail_cp);

    const uint8_t bad_cases[][6] = {
        {0x80u, 0x80u, 0x80u, 0x80u},      /* 4 continuations */
        {'A', 0x80u, 0x80u, 0x80u, 0x80u}, /* valid + 4 continuations */
        {'A', 0x80u},                      /* valid + orphan continuation */
        {0xC0u, 0xAFu},                    /* overlong */
        {0xEDu, 0xA0u, 0x80u},             /* surrogate */
        {0xF4u, 0x90u, 0x80u, 0x80u},      /* > U+10FFFF */
    };
    const size_t bad_lens[] = {4u, 5u, 2u, 2u, 3u, 4u};
    for (size_t i = 0u; i < sizeof(bad_lens) / sizeof(bad_lens[0]); i++) {
        off     = bad_lens[i];
        fail_cp = 11u;
        SUMMA_TEST_ASSERT(!summa_utf8_decode_prev((const char*)bad_cases[i], &off, &fail_cp));
        SUMMA_TEST_ASSERT_EQ(bad_lens[i], off);
        SUMMA_TEST_ASSERT_EQ(0u, fail_cp);
    }
}

void test_count_and_byte_offset_of_cp(void) {
    bool valid = false;
    SUMMA_TEST_ASSERT_EQ(0u, summa_utf8_count("", 0u, &valid));
    SUMMA_TEST_ASSERT(valid);
    SUMMA_TEST_ASSERT_EQ(0u, summa_utf8_count(nullptr, 0u, &valid));
    SUMMA_TEST_ASSERT(valid);
    SUMMA_TEST_ASSERT_EQ(0u, summa_utf8_count(nullptr, 5u, &valid));
    SUMMA_TEST_ASSERT(!valid);

    /* Pure ASCII (exercises SWAR loop + tail) */
    const char* ascii = "0123456789abcdefXYZ";
    SUMMA_TEST_ASSERT_EQ(19u, summa_utf8_count(ascii, strlen(ascii), &valid));
    SUMMA_TEST_ASSERT(valid);

    /* Mixed lengths + embedded NUL: "a" (1) + "\0" (1) + U+00E9 (2) + U+4E2D (3) + U+1F600 (4) */
    const uint8_t mixed[] = {'a', 0x00u, 0xC3u, 0xA9u, 0xE4u, 0xB8u, 0xADu, 0xF0u, 0x9Fu, 0x98u, 0x80u};
    SUMMA_TEST_ASSERT_EQ(5u, summa_utf8_count((const char*)mixed, sizeof(mixed), &valid));
    SUMMA_TEST_ASSERT(valid);

    const size_t expected_offsets[] = {0u, 1u, 2u, 4u, 7u};
    for (size_t idx = 0u; idx < 5u; idx++) {
        bool         found = false;
        const size_t off   = summa_utf8_byte_offset_of_cp((const char*)mixed, sizeof(mixed), idx, &found);
        SUMMA_TEST_ASSERT(found);
        SUMMA_TEST_ASSERT_EQ(expected_offsets[idx], off);
    }

    /* Out-of-range cp_index & empty string */
    bool found = true;
    SUMMA_TEST_ASSERT_EQ(0u, summa_utf8_byte_offset_of_cp((const char*)mixed, sizeof(mixed), 5u, &found));
    SUMMA_TEST_ASSERT(!found);
    SUMMA_TEST_ASSERT_EQ(0u, summa_utf8_byte_offset_of_cp("", 0u, 0u, &found));
    SUMMA_TEST_ASSERT(!found);

    /* Invalid UTF-8 rejected in count and byte_offset_of_cp */
    const uint8_t bad[] = {'a', 'b', 0xFFu, 'c'};
    valid               = true;
    SUMMA_TEST_ASSERT_EQ(0u, summa_utf8_count((const char*)bad, sizeof(bad), &valid));
    SUMMA_TEST_ASSERT(!valid);

    found = true;
    SUMMA_TEST_ASSERT_EQ(0u, summa_utf8_byte_offset_of_cp((const char*)bad, sizeof(bad), 2u, &found));
    SUMMA_TEST_ASSERT(!found);

    /* Optional out pointers may be nullptr */
    SUMMA_TEST_ASSERT_EQ(5u, summa_utf8_count((const char*)mixed, sizeof(mixed), nullptr));
    SUMMA_TEST_ASSERT_EQ(7u, summa_utf8_byte_offset_of_cp((const char*)mixed, sizeof(mixed), 4u, nullptr));
}

void test_utf16_roundtrip_and_errors(void) {
    /* Empty / null zero-length roundtrip */
    size_t units = 99u;
    SCOPED_UTF16(empty_u16, summa_utf8_to_utf16("", 0u, &units)) {
        SUMMA_TEST_ASSERT_NOT_NULL(empty_u16);
        SUMMA_TEST_ASSERT_EQ(0u, units);
        SUMMA_TEST_ASSERT_EQ(0u, empty_u16[0]);
    }
    SCOPED_UTF16(null_zero_u16, summa_utf8_to_utf16(nullptr, 0u, &units)) {
        SUMMA_TEST_ASSERT_NOT_NULL(null_zero_u16);
        SUMMA_TEST_ASSERT_EQ(0u, units);
        SUMMA_TEST_ASSERT_EQ(0u, null_zero_u16[0]);
    }

    size_t bytes = 99u;
    SCOPED_UTF8(empty_u8, summa_utf8_from_utf16(nullptr, 0u, &bytes)) {
        SUMMA_TEST_ASSERT_NOT_NULL(empty_u8);
        SUMMA_TEST_ASSERT_EQ(0u, bytes);
        SUMMA_TEST_ASSERT_EQ('\0', empty_u8[0]);
    }

    /* Mixed BMP + supplementary planes + embedded NUL */
    const uint32_t cps[]          = {'A', 0x0000u, 0x00E9u, 0x4E2Du, 0x10000u, 0x1D11Eu, 0x1F600u, 0x10FFFFu};
    const uint16_t expected_u16[] = {
        0x0041u,
        0x0000u,
        0x00E9u,
        0x4E2Du,
        0xD800u,
        0xDC00u, /* U+10000 */
        0xD834u,
        0xDD1Eu, /* U+1D11E */
        0xD83Du,
        0xDE00u, /* U+1F600 */
        0xDBFFu,
        0xDFFFu, /* U+10FFFF */
    };
    char   src_utf8[32];
    size_t src_len = 0u;
    for (size_t i = 0u; i < sizeof(cps) / sizeof(cps[0]); i++) {
        src_len += summa_utf8_encode(cps[i], src_utf8 + src_len);
    }

    size_t sized_units = 0u;
    SUMMA_TEST_ASSERT(summa_utf8_to_utf16_len(src_utf8, src_len, &sized_units));
    SUMMA_TEST_ASSERT_EQ(sizeof(expected_u16) / sizeof(uint16_t), sized_units);

    SCOPED_UTF16(u16, summa_utf8_to_utf16(src_utf8, src_len, &units)) {
        SUMMA_TEST_ASSERT_NOT_NULL(u16);
        SUMMA_TEST_ASSERT_EQ(sized_units, units);
        SUMMA_TEST_ASSERT_EQ(0u, u16[units]);
        SUMMA_TEST_ASSERT_EQ(0, memcmp(u16, expected_u16, sizeof(expected_u16)));

        size_t sized_bytes = 0u;
        SUMMA_TEST_ASSERT(summa_utf8_from_utf16_len(u16, units, &sized_bytes));
        SUMMA_TEST_ASSERT_EQ(src_len, sized_bytes);

        SCOPED_UTF8(roundtrip, summa_utf8_from_utf16(u16, units, &bytes)) {
            SUMMA_TEST_ASSERT_NOT_NULL(roundtrip);
            SUMMA_TEST_ASSERT_EQ(src_len, bytes);
            SUMMA_TEST_ASSERT_EQ('\0', roundtrip[bytes]);
            SUMMA_TEST_ASSERT_EQ(0, memcmp(roundtrip, src_utf8, src_len));
        }
    }

    /* Invalid UTF-8 rejected in to_utf16 */
    const uint8_t bad_u8[] = {'a', 0xEDu, 0xA0u, 0x80u};
    SUMMA_TEST_ASSERT(!summa_utf8_to_utf16_len((const char*)bad_u8, sizeof(bad_u8), &sized_units));
    SUMMA_TEST_ASSERT_EQ(0u, sized_units);
    SCOPED_UTF16(bad_u16, summa_utf8_to_utf16((const char*)bad_u8, sizeof(bad_u8), &units)) {
        SUMMA_TEST_ASSERT_NULL(bad_u16);
        SUMMA_TEST_ASSERT_EQ(0u, units);
    }
    SUMMA_TEST_ASSERT(!summa_utf8_to_utf16_len(nullptr, 2u, &sized_units));
    SCOPED_UTF16(null_err_u16, summa_utf8_to_utf16(nullptr, 2u, &units)) {
        SUMMA_TEST_ASSERT_NULL(null_err_u16);
    }

    /* Lone high, lone low, reversed surrogates, and high followed by BMP rejected */
    const uint16_t bad_u16_cases[][3] = {
        {0xD800u, 0u, 0u},          /* truncated high surrogate */
        {0xDBFFu, 0x0041u, 0u},     /* high surrogate + BMP */
        {0xDC00u, 0u, 0u},          /* lone low surrogate */
        {0xDFFFu, 0u, 0u},          /* lone low surrogate max */
        {0xDC00u, 0xD800u, 0u},     /* reversed surrogate pair */
        {0xD83Du, 0xD83Du, 0xDE00}, /* high + high + low */
    };
    const size_t bad_u16_lens[] = {1u, 2u, 1u, 1u, 2u, 3u};

    for (size_t i = 0u; i < sizeof(bad_u16_lens) / sizeof(bad_u16_lens[0]); i++) {
        size_t out_b = 99u;
        SUMMA_TEST_ASSERT(!summa_utf8_from_utf16_len(bad_u16_cases[i], bad_u16_lens[i], &out_b));
        SUMMA_TEST_ASSERT_EQ(0u, out_b);
        SCOPED_UTF8(bad_str, summa_utf8_from_utf16(bad_u16_cases[i], bad_u16_lens[i], &bytes)) {
            SUMMA_TEST_ASSERT_NULL(bad_str);
            SUMMA_TEST_ASSERT_EQ(0u, bytes);
        }
    }
    SUMMA_TEST_ASSERT(!summa_utf8_from_utf16_len(nullptr, 1u, &bytes));
    SCOPED_UTF8(null_err_u8, summa_utf8_from_utf16(nullptr, 1u, &bytes)) {
        SUMMA_TEST_ASSERT_NULL(null_err_u8);
    }

    /* free_buf(nullptr) must be safe */
    summa_utf8_free_buf(nullptr);
}

void test_display_width(void) {
    /* Controls and invalid codepoints -> -1 */
    SUMMA_TEST_ASSERT_EQ_INT(-1, summa_utf8_char_width(0x0000u));
    SUMMA_TEST_ASSERT_EQ_INT(-1, summa_utf8_char_width('\n'));
    SUMMA_TEST_ASSERT_EQ_INT(-1, summa_utf8_char_width('\r'));
    SUMMA_TEST_ASSERT_EQ_INT(-1, summa_utf8_char_width('\t'));
    SUMMA_TEST_ASSERT_EQ_INT(-1, summa_utf8_char_width(0x001Fu));
    SUMMA_TEST_ASSERT_EQ_INT(-1, summa_utf8_char_width(0x007Fu));
    SUMMA_TEST_ASSERT_EQ_INT(-1, summa_utf8_char_width(0x0080u));
    SUMMA_TEST_ASSERT_EQ_INT(-1, summa_utf8_char_width(0x009Fu));
    SUMMA_TEST_ASSERT_EQ_INT(-1, summa_utf8_char_width(0xD800u));
    SUMMA_TEST_ASSERT_EQ_INT(-1, summa_utf8_char_width(0x110000u));

    /* ASCII printable -> 1 */
    SUMMA_TEST_ASSERT_EQ_INT(1, summa_utf8_char_width(' '));
    SUMMA_TEST_ASSERT_EQ_INT(1, summa_utf8_char_width('A'));
    SUMMA_TEST_ASSERT_EQ_INT(1, summa_utf8_char_width('~'));
    SUMMA_TEST_ASSERT_EQ_INT(1, summa_utf8_char_width(0x00E9u));
    SUMMA_TEST_ASSERT_EQ_INT(1, summa_utf8_char_width(0xFFFDu));

    /* Combining & format zero-width -> 0 */
    SUMMA_TEST_ASSERT_EQ_INT(0, summa_utf8_char_width(0x0300u));
    SUMMA_TEST_ASSERT_EQ_INT(0, summa_utf8_char_width(0x0301u));
    SUMMA_TEST_ASSERT_EQ_INT(0, summa_utf8_char_width(0x036Fu));
    SUMMA_TEST_ASSERT_EQ_INT(0, summa_utf8_char_width(0x1AB0u));
    SUMMA_TEST_ASSERT_EQ_INT(0, summa_utf8_char_width(0x1DC0u));
    SUMMA_TEST_ASSERT_EQ_INT(0, summa_utf8_char_width(0x200Bu));
    SUMMA_TEST_ASSERT_EQ_INT(0, summa_utf8_char_width(0x200Du));
    SUMMA_TEST_ASSERT_EQ_INT(0, summa_utf8_char_width(0x20D0u));
    SUMMA_TEST_ASSERT_EQ_INT(0, summa_utf8_char_width(0xFE0Fu));
    SUMMA_TEST_ASSERT_EQ_INT(0, summa_utf8_char_width(0xFE20u));
    SUMMA_TEST_ASSERT_EQ_INT(0, summa_utf8_char_width(0xE0100u));

    /* East Asian Wide / Hangul / CJK / Fullwidth / Emoji -> 2 */
    SUMMA_TEST_ASSERT_EQ_INT(2, summa_utf8_char_width(0x1100u));
    SUMMA_TEST_ASSERT_EQ_INT(2, summa_utf8_char_width(0x3042u)); /* Hiragana A */
    SUMMA_TEST_ASSERT_EQ_INT(2, summa_utf8_char_width(0x4E2Du)); /* CJK */
    SUMMA_TEST_ASSERT_EQ_INT(2, summa_utf8_char_width(0xAC00u)); /* Hangul syllable */
    SUMMA_TEST_ASSERT_EQ_INT(2, summa_utf8_char_width(0xFF01u)); /* Fullwidth '!' */
    SUMMA_TEST_ASSERT_EQ_INT(2, summa_utf8_char_width(0x1F600u));
    SUMMA_TEST_ASSERT_EQ_INT(2, summa_utf8_char_width(0x1F980u));
    SUMMA_TEST_ASSERT_EQ_INT(2, summa_utf8_char_width(0x20000u));

    /* String display width: ASCII + combining + CJK + emoji */
    const char* combined = "e\xCC\x81"; /* e + U+0301 -> 1 col */
    SUMMA_TEST_ASSERT_EQ(1u, summa_utf8_display_width(combined, strlen(combined)));
    size_t strict_w = 0u;
    SUMMA_TEST_ASSERT(summa_utf8_display_width_strict(combined, strlen(combined), &strict_w));
    SUMMA_TEST_ASSERT_EQ(1u, strict_w);

    /* "Hi 日本語 😀" -> 2 + 1 + 6 + 1 + 2 = 12 cols */
    const char* mixed = "Hi \xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E \xF0\x9F\x98\x80";
    SUMMA_TEST_ASSERT_EQ(12u, summa_utf8_display_width(mixed, strlen(mixed)));
    SUMMA_TEST_ASSERT(summa_utf8_display_width_strict(mixed, strlen(mixed), &strict_w));
    SUMMA_TEST_ASSERT_EQ(12u, strict_w);

    /* SWAR printable-ASCII boundary test across all 8 byte positions */
    const uint8_t boundaries[] = {0x00u, 0x1Fu, 0x20u, 0x7Eu, 0x7Fu, 0x80u};
    for (size_t pos = 0u; pos < 8u; pos++) {
        for (size_t b = 0u; b < sizeof(boundaries); b++) {
            char word[8];
            memset(word, 'A', sizeof(word));
            word[pos]               = (char)boundaries[b];
            const bool is_printable = (boundaries[b] >= 0x20u && boundaries[b] <= 0x7Eu);
            if (is_printable) {
                SUMMA_TEST_ASSERT_EQ(8u, summa_utf8_display_width(word, sizeof(word)));
                SUMMA_TEST_ASSERT(summa_utf8_display_width_strict(word, sizeof(word), &strict_w));
                SUMMA_TEST_ASSERT_EQ(8u, strict_w);
            } else {
                const size_t expected_lossy = (boundaries[b] == 0x80u) ? 8u : 7u;
                SUMMA_TEST_ASSERT_EQ(expected_lossy, summa_utf8_display_width(word, sizeof(word)));
                strict_w = 99u;
                SUMMA_TEST_ASSERT(!summa_utf8_display_width_strict(word, sizeof(word), &strict_w));
                SUMMA_TEST_ASSERT_EQ(0u, strict_w);
            }
        }
    }

    /* Controls and invalid UTF-8 in display_width vs display_width_strict */
    const char* with_ctrl = "ab\ncd";
    SUMMA_TEST_ASSERT_EQ(4u, summa_utf8_display_width(with_ctrl, strlen(with_ctrl)));
    strict_w = 99u;
    SUMMA_TEST_ASSERT(!summa_utf8_display_width_strict(with_ctrl, strlen(with_ctrl), &strict_w));
    SUMMA_TEST_ASSERT_EQ(0u, strict_w);

    const uint8_t with_bad[] = {'a', 0xE2u, 0x82u, 'b'}; /* 'a' + U+FFFD + 'b' = 3 */
    SUMMA_TEST_ASSERT_EQ(3u, summa_utf8_display_width((const char*)with_bad, sizeof(with_bad)));
    SUMMA_TEST_ASSERT(!summa_utf8_display_width_strict((const char*)with_bad, sizeof(with_bad), &strict_w));
    SUMMA_TEST_ASSERT_EQ(0u, strict_w);

    SUMMA_TEST_ASSERT_EQ(0u, summa_utf8_display_width(nullptr, 0u));
    SUMMA_TEST_ASSERT_EQ(0u, summa_utf8_display_width(nullptr, 4u));
    SUMMA_TEST_ASSERT(summa_utf8_display_width_strict(nullptr, 0u, &strict_w));
    SUMMA_TEST_ASSERT_EQ(0u, strict_w);
    SUMMA_TEST_ASSERT(!summa_utf8_display_width_strict(nullptr, 4u, &strict_w));
}

int main(int argc, char** argv) {
    summa_test_begin("utf8", argc, argv);
    SUMMA_TEST_RUN(test_valid_boundaries_and_encode);
    SUMMA_TEST_RUN(test_rfc3629_invalid_vectors);
    SUMMA_TEST_RUN(test_decode_lossy_maximal_subpart);
    SUMMA_TEST_RUN(test_forward_and_backward_cursors);
    SUMMA_TEST_RUN(test_count_and_byte_offset_of_cp);
    SUMMA_TEST_RUN(test_utf16_roundtrip_and_errors);
    SUMMA_TEST_RUN(test_display_width);
    return summa_test_end();
}
