#define SUMMA_CBOR_IMPLEMENTATION
#include <summa/cbor/cbor.h>
#include <summa/cbor/cbor.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static void destroy_dec(SummaCborDecodeResult r) {
    if (r.status == SUMMA_CBOR_OK) {
        summa_cbor_free(&r.value);
    }
}
#define SCOPED_DEC(var, init) SUMMA_TEST_SCOPED_VALUE(SummaCborDecodeResult, var, init, destroy_dec)

static void destroy_enc(SummaCborEncodeResult e) {
    summa_cbor_free_encode(&e);
}
#define SCOPED_ENC(var, init) SUMMA_TEST_SCOPED_VALUE(SummaCborEncodeResult, var, init, destroy_enc)

static void destroy_val(SummaCborValue v) {
    summa_cbor_free(&v);
}
#define SCOPED_VAL(var, init) SUMMA_TEST_SCOPED_VALUE(SummaCborValue, var, init, destroy_val)

typedef char* ScopedCStr;
static void   destroy_cstr(ScopedCStr s) {
    free(s);
}
#define SCOPED_CSTR(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedCStr, var, init, destroy_cstr)

static void assert_roundtrip_hex(const SummaCborValue* val, const uint8_t* exp, size_t exp_len, const char* exp_diag) {
    SCOPED_ENC(enc, summa_cbor_encode(val)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_CBOR_OK, enc.status);
        SUMMA_TEST_ASSERT_EQ(exp_len, enc.len);
        if (enc.len == exp_len) {
            SUMMA_TEST_ASSERT(memcmp(enc.data, exp, exp_len) == 0);
        }

        SummaCborDecodeOptions strict = summa_cbor_default_decode_options();
        strict.require_deterministic  = true;
        strict.reject_duplicate_keys  = true;
        SCOPED_DEC(dec, summa_cbor_decode_opts(enc.data, enc.len, &strict)) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_CBOR_OK, dec.status);
            SUMMA_TEST_ASSERT(summa_cbor_equals(val, &dec.value));
            if (exp_diag) {
                char*  diag = nullptr;
                size_t dlen = 0u;
                SUMMA_TEST_ASSERT(summa_cbor_to_diagnostic(&dec.value, &diag, &dlen));
                SCOPED_CSTR(sd, diag) {
                    SUMMA_TEST_ASSERT_EQ_STR(exp_diag, sd);
                }
            }
        }
    }
}

void test_cbor_rfc8949_scalars_and_floats(void) {
    const uint8_t v_0[]       = {0x00u};
    const uint8_t v_23[]      = {0x17u};
    const uint8_t v_24[]      = {0x18u, 0x18u};
    const uint8_t v_1000[]    = {0x19u, 0x03u, 0xE8u};
    const uint8_t v_1e6[]     = {0x1Au, 0x00u, 0x0Fu, 0x42u, 0x40u};
    const uint8_t v_u64max[]  = {0x1Bu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu};
    const uint8_t v_m1[]      = {0x20u};
    const uint8_t v_m100[]    = {0x38u, 0x63u};
    const uint8_t v_m1000[]   = {0x39u, 0x03u, 0xE7u};
    const uint8_t v_nintmax[] = {0x3Bu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu};

    SummaCborValue c;
    c = summa_cbor_uint(0u);
    assert_roundtrip_hex(&c, v_0, sizeof(v_0), "0");
    c = summa_cbor_uint(23u);
    assert_roundtrip_hex(&c, v_23, sizeof(v_23), "23");
    c = summa_cbor_uint(24u);
    assert_roundtrip_hex(&c, v_24, sizeof(v_24), "24");
    c = summa_cbor_uint(1000u);
    assert_roundtrip_hex(&c, v_1000, sizeof(v_1000), "1000");
    c = summa_cbor_uint(1000000u);
    assert_roundtrip_hex(&c, v_1e6, sizeof(v_1e6), "1000000");
    c = summa_cbor_uint(UINT64_MAX);
    assert_roundtrip_hex(&c, v_u64max, sizeof(v_u64max), "18446744073709551615");
    c = summa_cbor_int(-1);
    assert_roundtrip_hex(&c, v_m1, sizeof(v_m1), "-1");
    c = summa_cbor_int(-100);
    assert_roundtrip_hex(&c, v_m100, sizeof(v_m100), "-100");
    c = summa_cbor_int(-1000);
    assert_roundtrip_hex(&c, v_m1000, sizeof(v_m1000), "-1000");
    c = summa_cbor_nint(UINT64_MAX);
    assert_roundtrip_hex(&c, v_nintmax, sizeof(v_nintmax), "-18446744073709551616");

    /* IEEE 754 binary16 / binary32 / binary64 preferred encodings */
    const uint8_t f_p0[]    = {0xF9u, 0x00u, 0x00u};
    const uint8_t f_n0[]    = {0xF9u, 0x80u, 0x00u};
    const uint8_t f_1[]     = {0xF9u, 0x3Cu, 0x00u};
    const uint8_t f_1_5[]   = {0xF9u, 0x3Eu, 0x00u};
    const uint8_t f_65504[] = {0xF9u, 0x7Bu, 0xFFu};
    const uint8_t f_sub[]   = {0xF9u, 0x00u, 0x01u};
    const uint8_t f_1e5[]   = {0xFAu, 0x47u, 0xC3u, 0x50u, 0x00u};
    const uint8_t f_1_1[]   = {0xFBu, 0x3Fu, 0xF1u, 0x99u, 0x99u, 0x99u, 0x99u, 0x99u, 0x9Au};
    const uint8_t f_pinf[]  = {0xF9u, 0x7Cu, 0x00u};
    const uint8_t f_ninf[]  = {0xF9u, 0xFCu, 0x00u};
    const uint8_t f_nan[]   = {0xF9u, 0x7Eu, 0x00u};

    c = summa_cbor_float(0.0);
    assert_roundtrip_hex(&c, f_p0, sizeof(f_p0), "0.0");
    c = summa_cbor_float(-0.0);
    assert_roundtrip_hex(&c, f_n0, sizeof(f_n0), "-0.0");
    c = summa_cbor_float(1.0);
    assert_roundtrip_hex(&c, f_1, sizeof(f_1), "1.0");
    c = summa_cbor_float(1.5);
    assert_roundtrip_hex(&c, f_1_5, sizeof(f_1_5), "1.5");
    c = summa_cbor_float(65504.0);
    assert_roundtrip_hex(&c, f_65504, sizeof(f_65504), "65504.0");
    c = summa_cbor_float(5.960464477539063e-8);
    assert_roundtrip_hex(&c, f_sub, sizeof(f_sub), nullptr);
    c = summa_cbor_float(100000.0);
    assert_roundtrip_hex(&c, f_1e5, sizeof(f_1e5), "100000.0");
    c = summa_cbor_float(1.1);
    assert_roundtrip_hex(&c, f_1_1, sizeof(f_1_1), "1.1");
    c = summa_cbor_float(INFINITY);
    assert_roundtrip_hex(&c, f_pinf, sizeof(f_pinf), "Infinity");
    c = summa_cbor_float(-INFINITY);
    assert_roundtrip_hex(&c, f_ninf, sizeof(f_ninf), "-Infinity");
    c = summa_cbor_float(NAN);
    assert_roundtrip_hex(&c, f_nan, sizeof(f_nan), "NaN");

    /* Simple values */
    const uint8_t s_false[] = {0xF4u};
    const uint8_t s_true[]  = {0xF5u};
    const uint8_t s_null[]  = {0xF6u};
    const uint8_t s_undef[] = {0xF7u};
    const uint8_t s_16[]    = {0xF0u};
    const uint8_t s_255[]   = {0xF8u, 0xFFu};

    c = summa_cbor_bool(false);
    assert_roundtrip_hex(&c, s_false, sizeof(s_false), "false");
    c = summa_cbor_bool(true);
    assert_roundtrip_hex(&c, s_true, sizeof(s_true), "true");
    c = summa_cbor_null();
    assert_roundtrip_hex(&c, s_null, sizeof(s_null), "null");
    c = summa_cbor_undefined();
    assert_roundtrip_hex(&c, s_undef, sizeof(s_undef), "undefined");
    c = summa_cbor_simple(16u);
    assert_roundtrip_hex(&c, s_16, sizeof(s_16), "simple(16)");
    c = summa_cbor_simple(255u);
    assert_roundtrip_hex(&c, s_255, sizeof(s_255), "simple(255)");
}

void test_cbor_deterministic_map_sort_and_indefinite(void) {
    /* RFC 8949 §4.2.1 bytewise lexicographic sorting: 10 (0a), 100 (1864), -1 (20), "z" (617a), "aa" (626161), false
     * (f4) */
    SCOPED_VAL(map, summa_cbor_map()) {
        SUMMA_TEST_ASSERT(summa_cbor_map_set(&map, summa_cbor_bool(false), summa_cbor_uint(6u)));
        SUMMA_TEST_ASSERT(summa_cbor_map_set_text(&map, "aa", summa_cbor_uint(5u)));
        SUMMA_TEST_ASSERT(summa_cbor_map_set_text(&map, "z", summa_cbor_uint(4u)));
        SUMMA_TEST_ASSERT(summa_cbor_map_set_int(&map, -1, summa_cbor_uint(3u)));
        SUMMA_TEST_ASSERT(summa_cbor_map_set_int(&map, 100, summa_cbor_uint(2u)));
        SUMMA_TEST_ASSERT(summa_cbor_map_set_int(&map, 10, summa_cbor_uint(1u)));

        const uint8_t exp[] = {
            0xA6u,
            0x0Au,
            0x01u,
            0x18u,
            0x64u,
            0x02u,
            0x20u,
            0x03u,
            0x61u,
            'z',
            0x04u,
            0x62u,
            'a',
            'a',
            0x05u,
            0xF4u,
            0x06u,
        };
        assert_roundtrip_hex(&map, exp, sizeof(exp), nullptr);
    }

    /* Indefinite byte string, text string, array, map */
    const uint8_t indef_bytes[] = {0x5Fu, 0x42u, 0x01u, 0x02u, 0x43u, 0x03u, 0x04u, 0x05u, 0xFFu};
    SCOPED_DEC(db, summa_cbor_decode(indef_bytes, sizeof(indef_bytes))) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_CBOR_OK, db.status);
        SUMMA_TEST_ASSERT_EQ(SUMMA_CBOR_BYTES, db.value.type);
        SUMMA_TEST_ASSERT_EQ(5u, db.value.as.bytes.len);
        SUMMA_TEST_ASSERT_EQ(0x05u, db.value.as.bytes.data[4]);
    }
    const uint8_t indef_text[] = {0x7Fu, 0x65u, 's', 't', 'r', 'e', 'a', 0x64u, 'm', 'i', 'n', 'g', 0xFFu};
    SCOPED_DEC(dt, summa_cbor_decode(indef_text, sizeof(indef_text))) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_CBOR_OK, dt.status);
        SUMMA_TEST_ASSERT_EQ_STR("streaming", dt.value.as.text.data);
    }
    const uint8_t indef_arr[] = {0x9Fu, 0x01u, 0x02u, 0xFFu};
    SCOPED_DEC(da, summa_cbor_decode(indef_arr, sizeof(indef_arr))) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_CBOR_OK, da.status);
        SUMMA_TEST_ASSERT_EQ(2u, summa_cbor_array_len(&da.value));
    }
    const uint8_t indef_map[] = {0xBFu, 0x61u, 'a', 0x01u, 0xFFu};
    SCOPED_DEC(dm, summa_cbor_decode(indef_map, sizeof(indef_map))) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_CBOR_OK, dm.status);
        SUMMA_TEST_ASSERT_EQ(1u, summa_cbor_map_get_text(&dm.value, "a")->as.uint_val);
    }

    /* Tag + bytes diagnostic */
    bool tok = false;
    SCOPED_VAL(tv, summa_cbor_tag(1u, summa_cbor_uint(1363896240u), &tok)) {
        SUMMA_TEST_ASSERT(tok);
        const uint8_t exp_tag[] = {0xC1u, 0x1Au, 0x51u, 0x4Bu, 0x67u, 0xB0u};
        assert_roundtrip_hex(&tv, exp_tag, sizeof(exp_tag), "1(1363896240)");
    }
}

void test_cbor_rejections_and_dom_clone(void) {
    SummaCborDecodeOptions strict = summa_cbor_default_decode_options();
    strict.require_deterministic  = true;
    strict.reject_duplicate_keys  = true;

    const uint8_t nonmin_int[]  = {0x18u, 0x01u};
    const uint8_t noncan_f32[]  = {0xFAu, 0x3Fu, 0x80u, 0x00u, 0x00u};
    const uint8_t noncan_nan[]  = {0xF9u, 0x7Eu, 0x01u};
    const uint8_t unsorted[]    = {0xA2u, 0x61u, 'b', 0x01u, 0x61u, 'a', 0x02u};
    const uint8_t dup_key[]     = {0xA2u, 0x61u, 'a', 0x01u, 0x61u, 'a', 0x02u};
    const uint8_t indef_arr[]   = {0x9Fu, 0x01u, 0xFFu};
    const uint8_t bad_utf8[]    = {0x62u, 0xC3u, 0x28u};
    const uint8_t bad_simple[]  = {0xF8u, 0x1Fu};
    const uint8_t reserved_ai[] = {0x1Cu};
    const uint8_t truncated[]   = {0x18u};
    const uint8_t trailing[]    = {0x01u, 0x02u};
    const uint8_t deep[]        = {0x81u, 0x81u, 0x81u, 0x00u};

    SCOPED_DEC(r1, summa_cbor_decode_opts(nonmin_int, sizeof(nonmin_int), &strict)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_CBOR_ERR_NON_CANONICAL, r1.status);
    }
    SCOPED_DEC(r2, summa_cbor_decode_opts(noncan_f32, sizeof(noncan_f32), &strict)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_CBOR_ERR_NON_CANONICAL, r2.status);
    }
    SCOPED_DEC(r3, summa_cbor_decode_opts(noncan_nan, sizeof(noncan_nan), &strict)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_CBOR_ERR_NON_CANONICAL, r3.status);
    }
    SCOPED_DEC(r4, summa_cbor_decode_opts(unsorted, sizeof(unsorted), &strict)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_CBOR_ERR_NON_CANONICAL, r4.status);
    }
    SCOPED_DEC(r5, summa_cbor_decode_opts(dup_key, sizeof(dup_key), &strict)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_CBOR_ERR_DUPLICATE_KEY, r5.status);
    }
    SCOPED_DEC(r6, summa_cbor_decode_opts(indef_arr, sizeof(indef_arr), &strict)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_CBOR_ERR_INDEFINITE_FORBIDDEN, r6.status);
    }
    SCOPED_DEC(r7, summa_cbor_decode(bad_utf8, sizeof(bad_utf8))) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_CBOR_ERR_INVALID_UTF8, r7.status);
    }
    SCOPED_DEC(r8, summa_cbor_decode(bad_simple, sizeof(bad_simple))) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_CBOR_ERR_SYNTAX, r8.status);
    }
    SCOPED_DEC(r9, summa_cbor_decode(reserved_ai, sizeof(reserved_ai))) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_CBOR_ERR_SYNTAX, r9.status);
    }
    SCOPED_DEC(r10, summa_cbor_decode(truncated, sizeof(truncated))) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_CBOR_ERR_TRUNCATED, r10.status);
    }
    SCOPED_DEC(r11, summa_cbor_decode(trailing, sizeof(trailing))) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_CBOR_ERR_TRAILING_BYTES, r11.status);
    }
    SummaCborDecodeOptions shallow = summa_cbor_default_decode_options();
    shallow.max_depth              = 2u;
    SCOPED_DEC(r12, summa_cbor_decode_opts(deep, sizeof(deep), &shallow)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_CBOR_ERR_DEPTH_EXCEEDED, r12.status);
    }

    /* Clone, remove & equality */
    SCOPED_VAL(m, summa_cbor_map()) {
        const uint8_t raw[3] = {0xDEu, 0xADu, 0xBEu};
        SUMMA_TEST_ASSERT(summa_cbor_map_set_text(&m, "bin", summa_cbor_bytes(raw, 3u)));
        SUMMA_TEST_ASSERT(summa_cbor_map_set_text(&m, "drop", summa_cbor_bool(true)));
        bool ok = false;
        SCOPED_VAL(cp, summa_cbor_clone(&m, &ok)) {
            SUMMA_TEST_ASSERT(ok);
            SUMMA_TEST_ASSERT(summa_cbor_equals(&m, &cp));
            SummaCborValue k = summa_cbor_text("drop");
            SUMMA_TEST_ASSERT(summa_cbor_map_remove(&cp, &k));
            summa_cbor_free(&k);
            SUMMA_TEST_ASSERT(!summa_cbor_equals(&m, &cp));
        }
    }
}

int main(int argc, char** argv) {
    summa_test_begin("cbor", argc, argv);
    SUMMA_TEST_RUN(test_cbor_rfc8949_scalars_and_floats);
    SUMMA_TEST_RUN(test_cbor_deterministic_map_sort_and_indefinite);
    SUMMA_TEST_RUN(test_cbor_rejections_and_dom_clone);
    return summa_test_end();
}
