#define SUMMA_MIME_IMPLEMENTATION
#include <summa/mime/mime.h>
#include <summa/mime/mime.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <string.h>

static void destroy_buf(SummaMimeBuffer b) {
    summa_mime_buffer_free(&b);
}
#define SCOPED_BUF(var) SUMMA_TEST_SCOPED_VALUE(SummaMimeBuffer, var, (SummaMimeBuffer){0}, destroy_buf)

static void destroy_mt(SummaMimeMediaType mt) {
    summa_mime_media_type_free(&mt);
}
#define SCOPED_MT(var) SUMMA_TEST_SCOPED_VALUE(SummaMimeMediaType, var, (SummaMimeMediaType){0}, destroy_mt)

static void destroy_disp(SummaMimeDisposition d) {
    summa_mime_disposition_free(&d);
}
#define SCOPED_DISP(var) SUMMA_TEST_SCOPED_VALUE(SummaMimeDisposition, var, (SummaMimeDisposition){0}, destroy_disp)

static void destroy_mp(SummaMimeMultipart mp) {
    summa_mime_multipart_free(&mp);
}
#define SCOPED_MP(var) SUMMA_TEST_SCOPED_VALUE(SummaMimeMultipart, var, (SummaMimeMultipart){0}, destroy_mp)

void test_mime_registry_and_sniffing(void) {
    SUMMA_TEST_ASSERT_EQ_STR("image/png", summa_mime_from_extension("dir/photo.PNG"));
    SUMMA_TEST_ASSERT_EQ_STR("application/json", summa_mime_from_extension("json"));
    SUMMA_TEST_ASSERT_EQ_STR("text/html", summa_mime_from_extension("/var/www/index.html"));
    SUMMA_TEST_ASSERT_EQ_STR("application/octet-stream", summa_mime_from_extension("file.unknownext"));
    SUMMA_TEST_ASSERT_EQ_STR("application/octet-stream", summa_mime_from_extension("dir/noext"));
    SUMMA_TEST_ASSERT_EQ_STR("png", summa_mime_extension_for_type("image/png; charset=binary"));
    SUMMA_TEST_ASSERT_EQ_STR("html", summa_mime_extension_for_type("TEXT/HTML"));
    SUMMA_TEST_ASSERT(summa_mime_extension_for_type("application/x-nope") == nullptr);

    static const uint8_t PNG_DATA[]  = {0x89u, 'P', 'N', 'G', 0x0du, 0x0au, 0x1au, 0x0au, 0x00u};
    static const uint8_t JPG_DATA[]  = {0xffu, 0xd8u, 0xffu, 0xe0u};
    static const uint8_t PDF_DATA[]  = "%PDF-1.7\n";
    static const uint8_t JSON_DATA[] = "  {\"a\": 1}";
    static const uint8_t HTML_DATA[] = "<!DOCTYPE html><html></html>";
    static const uint8_t SVG_DATA[]  = "<?xml version=\"1.0\"?><svg xmlns=\"http://www.w3.org/2000/svg\"></svg>";
    static const uint8_t BIN_DATA[]  = {0x01u, 0x02u, 0x00u, 0xffu};
    SUMMA_TEST_ASSERT_EQ_STR("image/png", summa_mime_sniff(PNG_DATA, sizeof(PNG_DATA)));
    SUMMA_TEST_ASSERT_EQ_STR("image/jpeg", summa_mime_sniff(JPG_DATA, sizeof(JPG_DATA)));
    SUMMA_TEST_ASSERT_EQ_STR("application/pdf", summa_mime_sniff(PDF_DATA, sizeof(PDF_DATA) - 1u));
    SUMMA_TEST_ASSERT_EQ_STR("application/json", summa_mime_sniff(JSON_DATA, sizeof(JSON_DATA) - 1u));
    SUMMA_TEST_ASSERT_EQ_STR("text/html; charset=utf-8", summa_mime_sniff(HTML_DATA, sizeof(HTML_DATA) - 1u));
    SUMMA_TEST_ASSERT_EQ_STR("image/svg+xml", summa_mime_sniff(SVG_DATA, sizeof(SVG_DATA) - 1u));
    SUMMA_TEST_ASSERT_EQ_STR("application/octet-stream", summa_mime_sniff(BIN_DATA, sizeof(BIN_DATA)));
    SUMMA_TEST_ASSERT_EQ_STR("text/plain; charset=utf-8", summa_mime_sniff((const uint8_t*)"hello", 5u));
}

void test_mime_media_type_and_disposition(void) {
    static const char MT[] = "Text/HTML; Charset=\"utf-8\"; Note=\"a \\\"quoted\\\" val\"";
    SCOPED_MT(mt) {
        SUMMA_TEST_ASSERT(summa_mime_parse_media_type(MT, strlen(MT), &mt) == SUMMA_MIME_OK);
        SUMMA_TEST_ASSERT_EQ_STR("text", mt.type);
        SUMMA_TEST_ASSERT_EQ_STR("html", mt.subtype);
        SUMMA_TEST_ASSERT_EQ_STR("utf-8", summa_mime_media_type_param(&mt, "charset"));
        SUMMA_TEST_ASSERT_EQ_STR("a \"quoted\" val", summa_mime_media_type_param(&mt, "NOTE"));
        SCOPED_BUF(fmt) {
            SUMMA_TEST_ASSERT(summa_mime_format_media_type(&mt, &fmt) == SUMMA_MIME_OK);
            SCOPED_MT(rt) {
                SUMMA_TEST_ASSERT(summa_mime_parse_media_type((const char*)fmt.data, fmt.len, &rt) == SUMMA_MIME_OK);
                SUMMA_TEST_ASSERT_EQ_STR("a \"quoted\" val", summa_mime_media_type_param(&rt, "note"));
            }
        }
    }

    static const char CD[] =
        "form-data; name=\"file\"; filename=\"fallback.txt\"; filename*=UTF-8''caf%C3%A9%20report.pdf";
    SCOPED_DISP(d) {
        SUMMA_TEST_ASSERT(summa_mime_parse_disposition(CD, strlen(CD), &d) == SUMMA_MIME_OK);
        SUMMA_TEST_ASSERT_EQ_STR("form-data", d.disposition);
        SUMMA_TEST_ASSERT_EQ_STR("file", summa_mime_disposition_param(&d, "name"));
        SUMMA_TEST_ASSERT_EQ_STR("caf\xc3\xa9 report.pdf", summa_mime_disposition_filename(&d));
    }

    SCOPED_MT(bad) {
        SUMMA_TEST_ASSERT(summa_mime_parse_media_type("text", 4u, &bad) == SUMMA_MIME_ERR_SYNTAX);
        SUMMA_TEST_ASSERT(summa_mime_parse_media_type("text/plain; a=\"unterminated", 27u, &bad) ==
                          SUMMA_MIME_ERR_SYNTAX);
        SUMMA_TEST_ASSERT(summa_mime_parse_media_type("text/plain; x*=UTF-8''%ZZ", 25u, &bad) ==
                          SUMMA_MIME_ERR_ENCODING);
    }
}

void test_mime_qp_and_rfc2047(void) {
    static const char TEXT[] =
        "Caf\xc3\xa9 = delicious! Trailing space \r\n"
        "This is a deliberately long line exceeding seventy-six characters to verify soft wrapping works.";
    SCOPED_BUF(enc)
    SCOPED_BUF(dec) {
        SUMMA_TEST_ASSERT(summa_mime_qp_encode((const uint8_t*)TEXT, strlen(TEXT), false, &enc) == SUMMA_MIME_OK);
        SUMMA_TEST_ASSERT(strstr((const char*)enc.data, "=\r\n") != nullptr);
        SUMMA_TEST_ASSERT(summa_mime_qp_decode(enc.data, enc.len, false, &dec) == SUMMA_MIME_OK);
        SUMMA_TEST_ASSERT_EQ_STR(TEXT, (const char*)dec.data);
    }

    static const char UTF8_HDR[] = "H\xc3\xa9llo W\xc3\xb6rld — caf\xc3\xa9 cr\xc3\xa8me";
    SCOPED_BUF(wb)
    SCOPED_BUF(wq)
    SCOPED_BUF(db)
    SCOPED_BUF(dq) {
        SUMMA_TEST_ASSERT(summa_mime_encode_word(UTF8_HDR, strlen(UTF8_HDR), true, &wb) == SUMMA_MIME_OK);
        SUMMA_TEST_ASSERT(summa_mime_encode_word(UTF8_HDR, strlen(UTF8_HDR), false, &wq) == SUMMA_MIME_OK);
        SUMMA_TEST_ASSERT(summa_mime_decode_words((const char*)wb.data, wb.len, &db) == SUMMA_MIME_OK);
        SUMMA_TEST_ASSERT(summa_mime_decode_words((const char*)wq.data, wq.len, &dq) == SUMMA_MIME_OK);
        SUMMA_TEST_ASSERT_EQ_STR(UTF8_HDR, (const char*)db.data);
        SUMMA_TEST_ASSERT_EQ_STR(UTF8_HDR, (const char*)dq.data);
    }

    static const char ADJ[] = "=?UTF-8?Q?foo?=   =?UTF-8?B?YmFy?= baz";
    SCOPED_BUF(adj_out) {
        SUMMA_TEST_ASSERT(summa_mime_decode_words(ADJ, strlen(ADJ), &adj_out) == SUMMA_MIME_OK);
        SUMMA_TEST_ASSERT_EQ_STR("foobar baz", (const char*)adj_out.data);
    }

    SCOPED_BUF(bad_qp) {
        SUMMA_TEST_ASSERT(summa_mime_qp_decode((const uint8_t*)"=GG", 3u, false, &bad_qp) == SUMMA_MIME_ERR_ENCODING);
    }
}

void test_mime_multipart_build_and_parse(void) {
    static const uint8_t BIN_FILE[] = {0x89u, 'P', 'N', 'G', 0x00u, 0x01u, 0x02u, 0xffu};
    static const char    BOUNDARY[] = "----SummaTestBoundary7MA4YWxkTrZu0gW";
    SCOPED_MP(src) {
        summa_mime_multipart_init(&src);
        SUMMA_TEST_ASSERT(summa_mime_multipart_add_field(&src, "title", "hello world", 11u) == SUMMA_MIME_OK);
        SUMMA_TEST_ASSERT(summa_mime_multipart_add_file(
                              &src, "upload", "img.png", "image/png", BIN_FILE, sizeof(BIN_FILE)) == SUMMA_MIME_OK);

        SCOPED_BUF(wire) {
            SUMMA_TEST_ASSERT(summa_mime_multipart_write(&src, BOUNDARY, &wire) == SUMMA_MIME_OK);
            SCOPED_MP(parsed) {
                SUMMA_TEST_ASSERT(summa_mime_multipart_parse(wire.data, wire.len, BOUNDARY, &parsed) == SUMMA_MIME_OK);
                SUMMA_TEST_ASSERT_EQ_INT(2, (int)parsed.count);

                const SummaMimePart* f1 = summa_mime_multipart_find(&parsed, "title");
                SUMMA_TEST_ASSERT(f1 != nullptr);
                SUMMA_TEST_ASSERT_EQ_INT(11, (int)f1->body_len);
                SUMMA_TEST_ASSERT(memcmp(f1->body, "hello world", 11u) == 0);

                const SummaMimePart* f2 = summa_mime_multipart_find(&parsed, "upload");
                SUMMA_TEST_ASSERT(f2 != nullptr);
                SUMMA_TEST_ASSERT_EQ_STR("img.png", f2->filename);
                SUMMA_TEST_ASSERT_EQ_STR("image/png", f2->content_type);
                SUMMA_TEST_ASSERT_EQ_INT((int)sizeof(BIN_FILE), (int)f2->body_len);
                SUMMA_TEST_ASSERT(memcmp(f2->body, BIN_FILE, sizeof(BIN_FILE)) == 0);
            }
        }
    }
}

void test_mime_multipart_edge_cases_and_errors(void) {
    static const char RAW[] = "preamble ignored\r\n"
                              "--bnd\r\n"
                              "Content-Disposition: form-data;\r\n"
                              "  name=\"msg\"\r\n"
                              "X-Note: folded\r\n"
                              "\tvalue\r\n"
                              "\r\n"
                              "body line\r\n"
                              "--bnd--\r\n"
                              "epilogue ignored\r\n";

    SCOPED_MP(mp) {
        SUMMA_TEST_ASSERT(summa_mime_multipart_parse((const uint8_t*)RAW, strlen(RAW), "bnd", &mp) == SUMMA_MIME_OK);
        SUMMA_TEST_ASSERT_EQ_INT(1, (int)mp.count);
        const SummaMimePart* p = summa_mime_multipart_find(&mp, "msg");
        SUMMA_TEST_ASSERT(p != nullptr);
        SUMMA_TEST_ASSERT_EQ_STR("folded value", summa_mime_part_header(p, "x-note"));
        SUMMA_TEST_ASSERT_EQ_STR("body line", (const char*)p->body);
    }

    SCOPED_MP(bad) {
        SUMMA_TEST_ASSERT(summa_mime_multipart_parse((const uint8_t*)"--bnd\r\n\r\nhi\r\n", 13u, "bnd", &bad) ==
                          SUMMA_MIME_ERR_BOUNDARY);
        SUMMA_TEST_ASSERT(summa_mime_multipart_add_field(&bad, "bad\r\nname", "x", 1u) == SUMMA_MIME_ERR_INVALID_ARG);
        SUMMA_TEST_ASSERT(summa_mime_multipart_parse((const uint8_t*)"--x--\r\n", 7u, "", &bad) ==
                          SUMMA_MIME_ERR_INVALID_ARG);
        SUMMA_TEST_ASSERT(strcmp(summa_mime_status_str(SUMMA_MIME_OK), "ok") == 0);
    }
}

int main(int argc, char** argv) {
    summa_test_begin("mime", argc, argv);
    SUMMA_TEST_RUN(test_mime_registry_and_sniffing);
    SUMMA_TEST_RUN(test_mime_media_type_and_disposition);
    SUMMA_TEST_RUN(test_mime_qp_and_rfc2047);
    SUMMA_TEST_RUN(test_mime_multipart_build_and_parse);
    SUMMA_TEST_RUN(test_mime_multipart_edge_cases_and_errors);
    return summa_test_end();
}
