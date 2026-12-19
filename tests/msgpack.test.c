#define SUMMA_MSGPACK_IMPLEMENTATION
#include <summa/msgpack/msgpack.h>
#include <summa/msgpack/msgpack.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <limits.h>
#include <string.h>

typedef SummaMsgpackValue ScopedMpVal;
static void               destroy_mp_val(ScopedMpVal v) {
    summa_msgpack_value_free(&v);
}
#define SCOPED_MP_VAL(var) SUMMA_TEST_SCOPED_VALUE(ScopedMpVal, var, (ScopedMpVal){0}, destroy_mp_val)

typedef SummaMsgpackBuffer ScopedMpBuf;
static void                destroy_mp_buf(ScopedMpBuf b) {
    summa_msgpack_buffer_free(&b);
}
#define SCOPED_MP_BUF(var) SUMMA_TEST_SCOPED_VALUE(ScopedMpBuf, var, (ScopedMpBuf){0}, destroy_mp_buf)

typedef SummaMsgpackWriter ScopedMpWriter;
static void                destroy_mp_writer(ScopedMpWriter w) {
    summa_msgpack_writer_free(&w);
}
#define SCOPED_MP_WRITER(var) SUMMA_TEST_SCOPED_VALUE(ScopedMpWriter, var, (ScopedMpWriter){0}, destroy_mp_writer)

static void assert_roundtrip_wire(SummaMsgpackValue v, const uint8_t* expected, size_t expected_len) {
    SCOPED_MP_BUF(buf) {
        SUMMA_TEST_ASSERT(summa_msgpack_encode(&v, &buf) == SUMMA_MSGPACK_OK);
        SUMMA_TEST_ASSERT(buf.len == expected_len);
        if (expected && expected_len > 0u) {
            SUMMA_TEST_ASSERT(memcmp(buf.data, expected, expected_len) == 0);
        }
        SUMMA_TEST_ASSERT(summa_msgpack_validate(buf.data, buf.len));
        SCOPED_MP_VAL(dec) {
            SUMMA_TEST_ASSERT(summa_msgpack_decode(buf.data, buf.len, &dec, nullptr) == SUMMA_MSGPACK_OK);
            if (v.type == SUMMA_MSGPACK_INT && v.as.i64 >= 0) {
                SUMMA_TEST_ASSERT(dec.type == SUMMA_MSGPACK_UINT && dec.as.u64 == (uint64_t)v.as.i64);
            } else {
                SUMMA_TEST_ASSERT(summa_msgpack_value_equal(&v, &dec));
            }
        }
    }
}

void test_msgpack_primitives_and_wire_bytes(void) {
    static const uint8_t W_NIL[]  = {0xc0u};
    static const uint8_t W_F[]    = {0xc2u};
    static const uint8_t W_T[]    = {0xc3u};
    static const uint8_t W_P0[]   = {0x00u};
    static const uint8_t W_P127[] = {0x7fu};
    static const uint8_t W_N1[]   = {0xffu};
    static const uint8_t W_N32[]  = {0xe0u};
    static const uint8_t W_I8[]   = {0xd0u, 0xdfu};
    static const uint8_t W_I8M[]  = {0xd0u, 0x80u};
    static const uint8_t W_I16[]  = {0xd1u, 0xffu, 0x7fu};
    static const uint8_t W_I16M[] = {0xd1u, 0x80u, 0x00u};
    static const uint8_t W_I32[]  = {0xd2u, 0xffu, 0xffu, 0x7fu, 0xffu};
    static const uint8_t W_I64M[] = {0xd3u, 0x80u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u};
    static const uint8_t W_U8[]   = {0xccu, 0x80u};
    static const uint8_t W_U8M[]  = {0xccu, 0xffu};
    static const uint8_t W_U16[]  = {0xcdu, 0x01u, 0x00u};
    static const uint8_t W_U16M[] = {0xcdu, 0xffu, 0xffu};
    static const uint8_t W_U32[]  = {0xceu, 0x00u, 0x01u, 0x00u, 0x00u};
    static const uint8_t W_U64M[] = {0xcfu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu};

    assert_roundtrip_wire(summa_msgpack_nil(), W_NIL, sizeof(W_NIL));
    assert_roundtrip_wire(summa_msgpack_bool(false), W_F, sizeof(W_F));
    assert_roundtrip_wire(summa_msgpack_bool(true), W_T, sizeof(W_T));
    assert_roundtrip_wire(summa_msgpack_uint(0u), W_P0, sizeof(W_P0));
    assert_roundtrip_wire(summa_msgpack_uint(127u), W_P127, sizeof(W_P127));
    assert_roundtrip_wire(summa_msgpack_int(-1), W_N1, sizeof(W_N1));
    assert_roundtrip_wire(summa_msgpack_int(-32), W_N32, sizeof(W_N32));
    assert_roundtrip_wire(summa_msgpack_int(-33), W_I8, sizeof(W_I8));
    assert_roundtrip_wire(summa_msgpack_int(-128), W_I8M, sizeof(W_I8M));
    assert_roundtrip_wire(summa_msgpack_int(-129), W_I16, sizeof(W_I16));
    assert_roundtrip_wire(summa_msgpack_int(-32768), W_I16M, sizeof(W_I16M));
    assert_roundtrip_wire(summa_msgpack_int(-32769), W_I32, sizeof(W_I32));
    assert_roundtrip_wire(summa_msgpack_int(INT64_MIN), W_I64M, sizeof(W_I64M));
    assert_roundtrip_wire(summa_msgpack_uint(128u), W_U8, sizeof(W_U8));
    assert_roundtrip_wire(summa_msgpack_uint(255u), W_U8M, sizeof(W_U8M));
    assert_roundtrip_wire(summa_msgpack_uint(256u), W_U16, sizeof(W_U16));
    assert_roundtrip_wire(summa_msgpack_uint(65535u), W_U16M, sizeof(W_U16M));
    assert_roundtrip_wire(summa_msgpack_uint(65536u), W_U32, sizeof(W_U32));
    assert_roundtrip_wire(summa_msgpack_uint(UINT64_MAX), W_U64M, sizeof(W_U64M));
    assert_roundtrip_wire(summa_msgpack_int(42), (const uint8_t[]){42u}, 1u);

    SCOPED_MP_BUF(fb) {
        SUMMA_TEST_ASSERT(summa_msgpack_encode(&(SummaMsgpackValue){.type = SUMMA_MSGPACK_FLOAT32, .as.f32 = 1.5f},
                                               &fb) == SUMMA_MSGPACK_OK);
        SUMMA_TEST_ASSERT(fb.len == 5u && fb.data[0] == 0xcau);
        SCOPED_MP_VAL(dec) {
            SUMMA_TEST_ASSERT(summa_msgpack_decode(fb.data, fb.len, &dec, nullptr) == SUMMA_MSGPACK_OK);
            SUMMA_TEST_ASSERT(dec.type == SUMMA_MSGPACK_FLOAT32 && dec.as.f32 == 1.5f);
        }
    }
    SCOPED_MP_BUF(db) {
        SUMMA_TEST_ASSERT(summa_msgpack_encode(&(SummaMsgpackValue){.type = SUMMA_MSGPACK_FLOAT64, .as.f64 = 3.25},
                                               &db) == SUMMA_MSGPACK_OK);
        SUMMA_TEST_ASSERT(db.len == 9u && db.data[0] == 0xcbu);
        SCOPED_MP_VAL(dec) {
            SUMMA_TEST_ASSERT(summa_msgpack_decode(db.data, db.len, &dec, nullptr) == SUMMA_MSGPACK_OK);
            SUMMA_TEST_ASSERT(dec.type == SUMMA_MSGPACK_FLOAT64 && dec.as.f64 == 3.25);
        }
    }
}

void test_msgpack_str_bin_array_map(void) {
    char long_str[300];
    memset(long_str, 'x', sizeof(long_str));
    uint8_t bin_buf[300];
    for (size_t i = 0u; i < sizeof(bin_buf); ++i) {
        bin_buf[i] = (uint8_t)(i & 0xffu);
    }

    SCOPED_MP_VAL(root)
    SCOPED_MP_BUF(enc)
    SCOPED_MP_VAL(dec) {
        root                = summa_msgpack_map();
        SummaMsgpackValue k = {0}, v = {0};
        SUMMA_TEST_ASSERT(summa_msgpack_cstr("short", &k) == SUMMA_MSGPACK_OK);
        SUMMA_TEST_ASSERT(summa_msgpack_cstr("hello", &v) == SUMMA_MSGPACK_OK);
        SUMMA_TEST_ASSERT(summa_msgpack_map_set(&root, k, v) == SUMMA_MSGPACK_OK);

        SUMMA_TEST_ASSERT(summa_msgpack_cstr("long", &k) == SUMMA_MSGPACK_OK);
        SUMMA_TEST_ASSERT(summa_msgpack_str(long_str, sizeof(long_str), &v) == SUMMA_MSGPACK_OK);
        SUMMA_TEST_ASSERT(summa_msgpack_map_set(&root, k, v) == SUMMA_MSGPACK_OK);

        SUMMA_TEST_ASSERT(summa_msgpack_cstr("bin", &k) == SUMMA_MSGPACK_OK);
        SUMMA_TEST_ASSERT(summa_msgpack_bin(bin_buf, sizeof(bin_buf), &v) == SUMMA_MSGPACK_OK);
        SUMMA_TEST_ASSERT(summa_msgpack_map_set(&root, k, v) == SUMMA_MSGPACK_OK);

        /* Array with 18 items exercises array16 */
        SummaMsgpackValue arr = summa_msgpack_array();
        for (uint64_t i = 0u; i < 18u; ++i) {
            SUMMA_TEST_ASSERT(summa_msgpack_array_push(&arr, summa_msgpack_uint(i)) == SUMMA_MSGPACK_OK);
        }
        SUMMA_TEST_ASSERT(summa_msgpack_cstr("arr", &k) == SUMMA_MSGPACK_OK);
        SUMMA_TEST_ASSERT(summa_msgpack_map_set(&root, k, arr) == SUMMA_MSGPACK_OK);

        /* Map with 17 entries exercises map16 */
        SummaMsgpackValue bigmap = summa_msgpack_map();
        for (uint64_t i = 0u; i < 17u; ++i) {
            SUMMA_TEST_ASSERT(summa_msgpack_map_set(&bigmap,
                                                    summa_msgpack_uint(i),
                                                    summa_msgpack_bool(i % 2u == 0u)) == SUMMA_MSGPACK_OK);
        }
        SUMMA_TEST_ASSERT(summa_msgpack_cstr("big", &k) == SUMMA_MSGPACK_OK);
        SUMMA_TEST_ASSERT(summa_msgpack_map_set(&root, k, bigmap) == SUMMA_MSGPACK_OK);

        SUMMA_TEST_ASSERT(summa_msgpack_encode(&root, &enc) == SUMMA_MSGPACK_OK);
        SUMMA_TEST_ASSERT(summa_msgpack_validate(enc.data, enc.len));
        SUMMA_TEST_ASSERT(summa_msgpack_decode(enc.data, enc.len, &dec, nullptr) == SUMMA_MSGPACK_OK);
        SUMMA_TEST_ASSERT(summa_msgpack_value_equal(&root, &dec));

        const SummaMsgpackValue* got = summa_msgpack_map_get_cstr(&dec, "short");
        SUMMA_TEST_ASSERT(got != nullptr && got->type == SUMMA_MSGPACK_STR);
        SUMMA_TEST_ASSERT_EQ_STR("hello", got->as.str.data);
        SUMMA_TEST_ASSERT(summa_msgpack_map_get_cstr(&dec, "missing") == nullptr);
    }
}

void test_msgpack_ext_and_timestamps(void) {
    static const uint8_t E1[1]   = {0x11u};
    static const uint8_t E2[2]   = {0x11u, 0x22u};
    static const uint8_t E4[4]   = {1u, 2u, 3u, 4u};
    static const uint8_t E8[8]   = {1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u};
    static const uint8_t E16[16] = {0};
    static const uint8_t E3[3]   = {0xaau, 0xbbu, 0xccu};

    const struct {
        const uint8_t* data;
        size_t         len;
        uint8_t        tag;
    } EXTS[] = {
        {E1, 1u, 0xd4u},
        {E2, 2u, 0xd5u},
        {E4, 4u, 0xd6u},
        {E8, 8u, 0xd7u},
        {E16, 16u, 0xd8u},
        {E3, 3u, 0xc7u},
    };
    for (size_t i = 0u; i < sizeof(EXTS) / sizeof(EXTS[0]); ++i) {
        SCOPED_MP_VAL(ev)
        SCOPED_MP_BUF(buf)
        SCOPED_MP_VAL(dec) {
            SUMMA_TEST_ASSERT(summa_msgpack_ext(7, EXTS[i].data, EXTS[i].len, &ev) == SUMMA_MSGPACK_OK);
            SUMMA_TEST_ASSERT(summa_msgpack_encode(&ev, &buf) == SUMMA_MSGPACK_OK);
            SUMMA_TEST_ASSERT(buf.data[0] == EXTS[i].tag);
            SUMMA_TEST_ASSERT(summa_msgpack_decode(buf.data, buf.len, &dec, nullptr) == SUMMA_MSGPACK_OK);
            SUMMA_TEST_ASSERT(summa_msgpack_value_equal(&ev, &dec));
        }
    }

    /* Timestamp 32 (6 bytes), 64 (10 bytes), 96 negative (15 bytes), 96 >34-bit (15 bytes) */
    const struct {
        int64_t  sec;
        uint32_t nsec;
        size_t   wire_len;
        uint8_t  tag;
    } TS[] = {
        {1700000000LL, 0u, 6u, 0xd6u},
        {1700000000LL, 123456789u, 10u, 0xd7u},
        {-1000LL, 500u, 15u, 0xc7u},
        {(1LL << 36), 999999999u, 15u, 0xc7u},
    };
    for (size_t i = 0u; i < sizeof(TS) / sizeof(TS[0]); ++i) {
        SCOPED_MP_VAL(tv)
        SCOPED_MP_BUF(buf)
        SCOPED_MP_VAL(dec) {
            SUMMA_TEST_ASSERT(summa_msgpack_timestamp(TS[i].sec, TS[i].nsec, &tv) == SUMMA_MSGPACK_OK);
            SUMMA_TEST_ASSERT(summa_msgpack_encode(&tv, &buf) == SUMMA_MSGPACK_OK);
            SUMMA_TEST_ASSERT(buf.len == TS[i].wire_len && buf.data[0] == TS[i].tag);
            SUMMA_TEST_ASSERT(summa_msgpack_validate(buf.data, buf.len));
            SUMMA_TEST_ASSERT(summa_msgpack_decode(buf.data, buf.len, &dec, nullptr) == SUMMA_MSGPACK_OK);
            SUMMA_TEST_ASSERT(summa_msgpack_value_equal(&tv, &dec));
        }
    }

    /* Reject out-of-range nanoseconds on both construct and decode */
    SummaMsgpackValue bad = {0};
    SUMMA_TEST_ASSERT(summa_msgpack_timestamp(10, 1000000000u, &bad) == SUMMA_MSGPACK_ERR_INVALID_ARG);
    static const uint8_t BAD_TS96[] = {
        0xc7u, 0x0cu, 0xffu, 0x3bu, 0x9au, 0xcau, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x01u};
    SUMMA_TEST_ASSERT(!summa_msgpack_validate(BAD_TS96, sizeof(BAD_TS96)));
    SUMMA_TEST_ASSERT(summa_msgpack_decode(BAD_TS96, sizeof(BAD_TS96), &bad, nullptr) ==
                      SUMMA_MSGPACK_ERR_INVALID_FORMAT);
}

void test_msgpack_streaming_and_concatenated(void) {
    SCOPED_MP_WRITER(w) {
        summa_msgpack_writer_init(&w);
        SUMMA_TEST_ASSERT(summa_msgpack_write_cstr(&w, "pkt") == SUMMA_MSGPACK_OK);
        SUMMA_TEST_ASSERT(summa_msgpack_write_int(&w, -42) == SUMMA_MSGPACK_OK);
        SUMMA_TEST_ASSERT(summa_msgpack_write_timestamp(&w, 1700000000LL, 0u) == SUMMA_MSGPACK_OK);

        size_t pos = 0u, consumed = 0u;
        SCOPED_MP_VAL(v1)
        SCOPED_MP_VAL(v2)
        SCOPED_MP_VAL(v3) {
            SUMMA_TEST_ASSERT(summa_msgpack_decode(w.buf.data + pos, w.buf.len - pos, &v1, &consumed) ==
                              SUMMA_MSGPACK_OK);
            pos += consumed;
            SUMMA_TEST_ASSERT(v1.type == SUMMA_MSGPACK_STR && strcmp(v1.as.str.data, "pkt") == 0);

            SUMMA_TEST_ASSERT(summa_msgpack_decode(w.buf.data + pos, w.buf.len - pos, &v2, &consumed) ==
                              SUMMA_MSGPACK_OK);
            pos += consumed;
            SUMMA_TEST_ASSERT(v2.type == SUMMA_MSGPACK_INT && v2.as.i64 == -42);

            SUMMA_TEST_ASSERT(summa_msgpack_decode(w.buf.data + pos, w.buf.len - pos, &v3, &consumed) ==
                              SUMMA_MSGPACK_OK);
            pos += consumed;
            SUMMA_TEST_ASSERT(v3.type == SUMMA_MSGPACK_TIMESTAMP && v3.as.timestamp.seconds == 1700000000LL &&
                              v3.as.timestamp.nanoseconds == 0u);
            SUMMA_TEST_ASSERT(pos == w.buf.len);
        }
    }
}

void test_msgpack_validation_and_errors(void) {
    static const uint8_t UNUSED[]   = {0xc1u};
    static const uint8_t TRUNC[]    = {0xa5u, 'h', 'i'};
    static const uint8_t HUGE_ARR[] = {0xddu, 0xffu, 0xffu, 0xffu, 0xffu};
    static const uint8_t TRAILING[] = {0xc0u, 0xc3u};
    uint8_t              deep[140];
    memset(deep, 0x91u, 139u);
    deep[139] = 0xc0u;

    SummaMsgpackValue v = {0};
    SUMMA_TEST_ASSERT(!summa_msgpack_validate(UNUSED, sizeof(UNUSED)));
    SUMMA_TEST_ASSERT(summa_msgpack_decode(UNUSED, sizeof(UNUSED), &v, nullptr) == SUMMA_MSGPACK_ERR_INVALID_FORMAT);
    SUMMA_TEST_ASSERT(!summa_msgpack_validate(TRUNC, sizeof(TRUNC)));
    SUMMA_TEST_ASSERT(summa_msgpack_decode(TRUNC, sizeof(TRUNC), &v, nullptr) == SUMMA_MSGPACK_ERR_TRUNCATED);
    SUMMA_TEST_ASSERT(!summa_msgpack_validate(HUGE_ARR, sizeof(HUGE_ARR)));
    SUMMA_TEST_ASSERT(summa_msgpack_decode(HUGE_ARR, sizeof(HUGE_ARR), &v, nullptr) == SUMMA_MSGPACK_ERR_TRUNCATED);
    SUMMA_TEST_ASSERT(!summa_msgpack_validate(TRAILING, sizeof(TRAILING)));
    SUMMA_TEST_ASSERT(summa_msgpack_decode(TRAILING, sizeof(TRAILING), &v, nullptr) ==
                      SUMMA_MSGPACK_ERR_TRAILING_DATA);
    SUMMA_TEST_ASSERT(!summa_msgpack_validate(deep, sizeof(deep)));
    SUMMA_TEST_ASSERT(summa_msgpack_decode(deep, sizeof(deep), &v, nullptr) == SUMMA_MSGPACK_ERR_DEPTH_LIMIT);
    SUMMA_TEST_ASSERT(summa_msgpack_decode(nullptr, 0u, &v, nullptr) == SUMMA_MSGPACK_ERR_TRUNCATED);
    SUMMA_TEST_ASSERT_EQ_STR("ok", summa_msgpack_status_str(SUMMA_MSGPACK_OK));
    SUMMA_TEST_ASSERT(strlen(summa_msgpack_status_str(SUMMA_MSGPACK_ERR_DEPTH_LIMIT)) > 0u);
    SUMMA_TEST_ASSERT(strlen(summa_msgpack_status_str((SummaMsgpackStatus)99)) > 0u);
}

int main(int argc, char** argv) {
    summa_test_begin("msgpack", argc, argv);
    SUMMA_TEST_RUN(test_msgpack_primitives_and_wire_bytes);
    SUMMA_TEST_RUN(test_msgpack_str_bin_array_map);
    SUMMA_TEST_RUN(test_msgpack_ext_and_timestamps);
    SUMMA_TEST_RUN(test_msgpack_streaming_and_concatenated);
    SUMMA_TEST_RUN(test_msgpack_validation_and_errors);
    return summa_test_end();
}
