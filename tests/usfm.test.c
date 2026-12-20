#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#define SUMMA_USFM_IMPLEMENTATION
#include <summa/usfm/usfm.h>
#include <summa/usfm/usfm.h> /* verify include guard */

#include <stdlib.h>
#include <string.h>

typedef char* OwnedStr;

static void free_owned_str(OwnedStr s) {
    free(s);
}

#define SCOPED_STR(var, init) SUMMA_TEST_SCOPED_VALUE(OwnedStr, var, init, free_owned_str)

static void free_book(SummaUsfmBook b) {
    summa_usfm_book_free(&b);
}

#define SCOPED_BOOK(var) SUMMA_TEST_SCOPED_VALUE(SummaUsfmBook, var, (SummaUsfmBook){0}, free_book)

static void free_bible(SummaUsfmBible b) {
    summa_usfm_bible_free(&b);
}

#define SCOPED_BIBLE(var) SUMMA_TEST_SCOPED_VALUE(SummaUsfmBible, var, (SummaUsfmBible){0}, free_bible)

typedef struct {
    SummaUsfmSearchHit* items;
    size_t              count;
} ScopedHits;

static void free_hits(ScopedHits h) {
    free(h.items);
}

static void test_usfm_parse_bsb_kjv_brenton_features(void) {
    const char* sample =
        "\xEF\xBB\xBF\\id PSA - Sample Psalms\r\n"
        "\\h Psalms\r\n"
        "\\toc1 The Book of Psalms\r\n"
        "\\toc2 Psalms\r\n"
        "\\toc3 Psa\r\n"
        "\\mt1 Psalms\r\n"
        "\\c 1\r\n"
        "\\s1 The Way of the Righteous\r\n"
        "\\r (Jeremiah 17:5-8)\r\n"
        "\\d A psalm of David.\r\n"
        "\\q1\r\n"
        "\\v 1 \\w Blessed|strong=\"H0835\"\\w* \\add is\\add* the \\w man|strong=\"H0376\"\\w* "
        "\\f + \\fr 1:1 \\fqa Or, \\ft happy\\f*who walks\r\n"
        "\\q2 not in the counsel of the wicked,\r\n"
        "\\b\r\n"
        "\\q1\r\n"
        "\\v 2-3 but his delight \\add is\\add* in the law of the \\nd \\+w LORD|strong=\"H3068\"\\+w*\\nd*, "
        "\\x + \\xo 1:2 \\xt Josh 1:8\\x*and \\wj \"Hear me,\"\\wj* he says.\r\n"
        "\\p\r\n"
        "\\v 4 \\sc In\\sc* one \\f + \\fr 1:4 \\fqa Gr. \\ft meeting.\\f*place he stands.\r\n"
        "\\fig caption|src=\"x.png\"\\fig*\\rem ignored remark\r\n";

    SCOPED_BOOK(book) {
        SUMMA_TEST_ASSERT(summa_usfm_parse_book(sample, strlen(sample), &book));
        SUMMA_TEST_ASSERT_EQ_STR("PSA", book.code);
        SUMMA_TEST_ASSERT_EQ_STR("Psalms", book.header);
        SUMMA_TEST_ASSERT_EQ_STR("The Book of Psalms", book.toc1);
        SUMMA_TEST_ASSERT_EQ_STR("Psa", book.toc3);
        SUMMA_TEST_ASSERT_EQ(1u, book.chapter_count);

        const SummaUsfmChapter* ch = summa_usfm_book_find_chapter(&book, 1u);
        SUMMA_TEST_ASSERT(ch != nullptr);
        SUMMA_TEST_ASSERT_EQ(3u, ch->max_verse > 3u ? 3u : ch->max_verse);
        SUMMA_TEST_ASSERT_EQ(4u, ch->max_verse);
        SUMMA_TEST_ASSERT_EQ(3u, ch->footnote_count);
        SUMMA_TEST_ASSERT(!ch->footnotes[0].is_crossref);
        SUMMA_TEST_ASSERT_EQ_STR("1:1", ch->footnotes[0].ref);
        SUMMA_TEST_ASSERT(strstr(ch->footnotes[0].text, "happy") != nullptr);
        SUMMA_TEST_ASSERT(ch->footnotes[1].is_crossref);
        SUMMA_TEST_ASSERT_EQ_STR("1:2", ch->footnotes[1].ref);
        SUMMA_TEST_ASSERT(strstr(ch->footnotes[1].text, "Josh 1:8") != nullptr);

        /* Verify inline styles (\nd nested \+w, \wj, \add, \sc) */
        bool saw_nd_lord = false;
        bool saw_wj      = false;
        bool saw_add     = false;
        bool saw_sc      = false;
        for (size_t bi = 0u; bi < ch->block_count; ++bi) {
            const SummaUsfmBlock* blk = &ch->blocks[bi];
            for (size_t si = 0u; si < blk->span_count; ++si) {
                const SummaUsfmSpan* sp = &blk->spans[si];
                if ((sp->style & SUMMA_USFM_STYLE_ND) && sp->text && strstr(sp->text, "LORD") != nullptr)
                    saw_nd_lord = true;
                if ((sp->style & SUMMA_USFM_STYLE_WJ) && sp->text && strstr(sp->text, "Hear me") != nullptr)
                    saw_wj = true;
                if ((sp->style & SUMMA_USFM_STYLE_ADD) && sp->text && strstr(sp->text, "is") != nullptr)
                    saw_add = true;
                if ((sp->style & SUMMA_USFM_STYLE_SC) && sp->text && strstr(sp->text, "In") != nullptr)
                    saw_sc = true;
            }
        }
        SUMMA_TEST_ASSERT(saw_nd_lord);
        SUMMA_TEST_ASSERT(saw_wj);
        SUMMA_TEST_ASSERT(saw_add);
        SUMMA_TEST_ASSERT(saw_sc);

        char*  v1   = nullptr;
        size_t v1_l = 0u;
        SUMMA_TEST_ASSERT(summa_usfm_format_verse_text(ch, 1u, 1u, false, &v1, &v1_l));
        SCOPED_STR(sv1, v1) {
            SUMMA_TEST_ASSERT(strstr(sv1, "Blessed is the man who walks") != nullptr);
            SUMMA_TEST_ASSERT(strstr(sv1, "not in the counsel of the wicked,") != nullptr);
            SUMMA_TEST_ASSERT(strstr(sv1, "strong=") == nullptr);
        }

        char*  v2   = nullptr;
        size_t v2_l = 0u;
        SUMMA_TEST_ASSERT(summa_usfm_format_verse_text(ch, 2u, 3u, false, &v2, &v2_l));
        SCOPED_STR(sv2, v2) {
            SUMMA_TEST_ASSERT(strstr(sv2, "LORD") != nullptr);
            SUMMA_TEST_ASSERT(strstr(sv2, "Hear me") != nullptr);
        }

        char*  v4   = nullptr;
        size_t v4_l = 0u;
        SUMMA_TEST_ASSERT(summa_usfm_format_verse_text(ch, 4u, 4u, false, &v4, &v4_l));
        SCOPED_STR(sv4, v4) {
            SUMMA_TEST_ASSERT_EQ_STR("In one place he stands.", sv4);
        }
    }
}

static void test_usfm_parse_ref(void) {
    SummaUsfmRef r = {0};

    SUMMA_TEST_ASSERT(summa_usfm_parse_ref("Gen 1", &r));
    SUMMA_TEST_ASSERT_EQ_STR("GEN", r.book_code);
    SUMMA_TEST_ASSERT_EQ(1u, r.chapter);
    SUMMA_TEST_ASSERT(r.has_chapter);
    SUMMA_TEST_ASSERT(!r.has_verse);

    SUMMA_TEST_ASSERT(summa_usfm_parse_ref("Psalm 23:1-6", &r));
    SUMMA_TEST_ASSERT_EQ_STR("PSA", r.book_code);
    SUMMA_TEST_ASSERT_EQ(23u, r.chapter);
    SUMMA_TEST_ASSERT_EQ(1u, r.verse_start);
    SUMMA_TEST_ASSERT_EQ(6u, r.verse_end);
    SUMMA_TEST_ASSERT(r.has_verse);

    SUMMA_TEST_ASSERT(summa_usfm_parse_ref("1 Cor 13", &r));
    SUMMA_TEST_ASSERT_EQ_STR("1CO", r.book_code);
    SUMMA_TEST_ASSERT_EQ(13u, r.chapter);
    SUMMA_TEST_ASSERT(!r.has_verse);

    SUMMA_TEST_ASSERT(summa_usfm_parse_ref("1Cor 13:4", &r));
    SUMMA_TEST_ASSERT_EQ_STR("1CO", r.book_code);
    SUMMA_TEST_ASSERT_EQ(13u, r.chapter);
    SUMMA_TEST_ASSERT_EQ(4u, r.verse_start);
    SUMMA_TEST_ASSERT_EQ(4u, r.verse_end);

    SUMMA_TEST_ASSERT(summa_usfm_parse_ref("Song of Solomon 2:1", &r));
    SUMMA_TEST_ASSERT_EQ_STR("SNG", r.book_code);
    SUMMA_TEST_ASSERT_EQ(2u, r.chapter);
    SUMMA_TEST_ASSERT_EQ(1u, r.verse_start);

    SUMMA_TEST_ASSERT(summa_usfm_parse_ref("Jude 3", &r));
    SUMMA_TEST_ASSERT_EQ_STR("JUD", r.book_code);
    SUMMA_TEST_ASSERT_EQ(1u, r.chapter);
    SUMMA_TEST_ASSERT_EQ(3u, r.verse_start);
    SUMMA_TEST_ASSERT(r.has_verse);

    SUMMA_TEST_ASSERT(summa_usfm_parse_ref("GEN", &r));
    SUMMA_TEST_ASSERT_EQ_STR("GEN", r.book_code);
    SUMMA_TEST_ASSERT(!r.has_chapter);

    SUMMA_TEST_ASSERT(!summa_usfm_parse_ref("", &r));
    SUMMA_TEST_ASSERT(!summa_usfm_parse_ref("NotABook 9:9", &r));
    SUMMA_TEST_ASSERT(!summa_usfm_parse_ref("Gen 0", &r));
    SUMMA_TEST_ASSERT(!summa_usfm_parse_ref("Gen 1:5-2", &r));
}

static bool add_stub_book_chapters(SummaUsfmBible* bible, const char* code, uint16_t max_ch) {
    char buf[4096];
    int  pos = snprintf(buf, sizeof(buf), "\\id %s\n", code);
    for (uint16_t c = 1u; c <= max_ch && pos + 32 < (int)sizeof(buf); ++c) {
        pos +=
            snprintf(buf + pos, sizeof(buf) - (size_t)pos, "\\c %u\n\\p\n\\v 1 Verse %u.\n", (unsigned)c, (unsigned)c);
    }
    SummaUsfmBook b = {0};
    if (!summa_usfm_parse_book(buf, (size_t)pos, &b))
        return false;
    return summa_usfm_bible_add_book(bible, &b);
}

static void test_usfm_canon_and_versification_mapping(void) {
    SCOPED_BIBLE(masoretic)
    SCOPED_BIBLE(lxx) {
        summa_usfm_bible_init(&masoretic);
        summa_usfm_bible_init(&lxx);

        SUMMA_TEST_ASSERT(add_stub_book_chapters(&masoretic, "EZR", 10u));
        SUMMA_TEST_ASSERT(add_stub_book_chapters(&masoretic, "NEH", 13u));
        SUMMA_TEST_ASSERT(add_stub_book_chapters(&masoretic, "EST", 10u));
        SUMMA_TEST_ASSERT(add_stub_book_chapters(&masoretic, "PSA", 150u));
        SUMMA_TEST_ASSERT(add_stub_book_chapters(&masoretic, "DAN", 12u));
        SUMMA_TEST_ASSERT(!masoretic.is_lxx);

        SUMMA_TEST_ASSERT(add_stub_book_chapters(&lxx, "EZR", 23u));
        SUMMA_TEST_ASSERT(add_stub_book_chapters(&lxx, "ESG", 10u));
        SUMMA_TEST_ASSERT(add_stub_book_chapters(&lxx, "PSA", 151u));
        SUMMA_TEST_ASSERT(add_stub_book_chapters(&lxx, "DAG", 12u));
        SUMMA_TEST_ASSERT(lxx.is_lxx);

        char     oc[4] = {0};
        uint16_t och   = 0u;
        uint16_t ov    = 0u;

        /* Masoretic NEH 1:1 -> Brenton EZR 11:1 */
        SUMMA_TEST_ASSERT(summa_usfm_map_anchor(&lxx, "NEH", 1u, 1u, false, oc, &och, &ov));
        SUMMA_TEST_ASSERT_EQ_STR("EZR", oc);
        SUMMA_TEST_ASSERT_EQ(11u, och);

        /* Brenton EZR 12:1 -> Masoretic NEH 2:1 */
        SUMMA_TEST_ASSERT(summa_usfm_map_anchor(&masoretic, "EZR", 12u, 1u, true, oc, &och, &ov));
        SUMMA_TEST_ASSERT_EQ_STR("NEH", oc);
        SUMMA_TEST_ASSERT_EQ(2u, och);

        /* EST <-> ESG and DAN <-> DAG */
        SUMMA_TEST_ASSERT(summa_usfm_map_anchor(&lxx, "EST", 4u, 1u, false, oc, &och, &ov));
        SUMMA_TEST_ASSERT_EQ_STR("ESG", oc);
        SUMMA_TEST_ASSERT(summa_usfm_map_anchor(&masoretic, "ESG", 4u, 1u, true, oc, &och, &ov));
        SUMMA_TEST_ASSERT_EQ_STR("EST", oc);
        SUMMA_TEST_ASSERT(summa_usfm_map_anchor(&lxx, "DAN", 6u, 1u, false, oc, &och, &ov));
        SUMMA_TEST_ASSERT_EQ_STR("DAG", oc);
        SUMMA_TEST_ASSERT(summa_usfm_map_anchor(&masoretic, "DAG", 6u, 1u, true, oc, &och, &ov));
        SUMMA_TEST_ASSERT_EQ_STR("DAN", oc);

        /* Masoretic Ps 23:1 <-> LXX Ps 22:1 */
        SUMMA_TEST_ASSERT(summa_usfm_map_anchor(&lxx, "PSA", 23u, 1u, false, oc, &och, &ov));
        SUMMA_TEST_ASSERT_EQ_STR("PSA", oc);
        SUMMA_TEST_ASSERT_EQ(22u, och);
        SUMMA_TEST_ASSERT(summa_usfm_map_anchor(&masoretic, "PSA", 22u, 1u, true, oc, &och, &ov));
        SUMMA_TEST_ASSERT_EQ_STR("PSA", oc);
        SUMMA_TEST_ASSERT_EQ(23u, och);

        /* LXX Ps 151 missing in Masoretic */
        SUMMA_TEST_ASSERT(!summa_usfm_map_anchor(&masoretic, "PSA", 151u, 1u, true, oc, &och, &ov));
    }
}

static void test_usfm_vpl_roundtrip_and_search(void) {
    const char* vpl = "Ge 1:1 In the beginning God created the heaven and the earth.\n"
                      "Psa 23:1 The LORD is my shepherd; I shall not want.\n"
                      "SSol 2:1 I am the rose of Sharon.\n";

    SCOPED_BIBLE(bible) {
        SUMMA_TEST_ASSERT(summa_usfm_from_vpl(vpl, strlen(vpl), &bible));
        SUMMA_TEST_ASSERT_EQ(3u, bible.book_count);
        SUMMA_TEST_ASSERT_EQ_STR("GEN", bible.books[0].code);
        SUMMA_TEST_ASSERT_EQ_STR("PSA", bible.books[1].code);
        SUMMA_TEST_ASSERT_EQ_STR("SNG", bible.books[2].code);

        /* Serialize PSA back to USFM and re-parse */
        char*  usfm_txt = nullptr;
        size_t usfm_len = 0u;
        SUMMA_TEST_ASSERT(summa_usfm_book_to_usfm(&bible.books[1], &usfm_txt, &usfm_len));
        SCOPED_STR(s_usfm, usfm_txt) {
            SCOPED_BOOK(reparsed) {
                SUMMA_TEST_ASSERT(summa_usfm_parse_book(s_usfm, usfm_len, &reparsed));
                SUMMA_TEST_ASSERT_EQ_STR("PSA", reparsed.code);
                const SummaUsfmChapter* ch = summa_usfm_book_find_chapter(&reparsed, 23u);
                SUMMA_TEST_ASSERT(ch != nullptr);
                char*  vt = nullptr;
                size_t vl = 0u;
                SUMMA_TEST_ASSERT(summa_usfm_format_verse_text(ch, 1u, 1u, false, &vt, &vl));
                SCOPED_STR(svt, vt) {
                    SUMMA_TEST_ASSERT(strstr(svt, "shepherd") != nullptr);
                }
            }
        }

        /* Case-insensitive full-text search */
        SummaUsfmSearchHit* hits_raw = nullptr;
        size_t              hcnt     = 0u;
        SUMMA_TEST_ASSERT(summa_usfm_bible_search(&bible, "SHEPHERD", 10u, &hits_raw, &hcnt));
        ScopedHits hbox = {.items = hits_raw, .count = hcnt};
        SUMMA_TEST_SCOPED_VALUE(ScopedHits, hits, hbox, free_hits) {
            SUMMA_TEST_ASSERT_EQ(1u, hits.count);
            SUMMA_TEST_ASSERT_EQ_STR("PSA", hits.items[0].book_code);
            SUMMA_TEST_ASSERT_EQ(23u, hits.items[0].chapter);
            SUMMA_TEST_ASSERT_EQ(1u, hits.items[0].verse);
        }
    }
}

int main(int argc, char** argv) {
    summa_test_begin("usfm", argc, argv);
    SUMMA_TEST_RUN(test_usfm_parse_bsb_kjv_brenton_features);
    SUMMA_TEST_RUN(test_usfm_parse_ref);
    SUMMA_TEST_RUN(test_usfm_canon_and_versification_mapping);
    SUMMA_TEST_RUN(test_usfm_vpl_roundtrip_and_search);
    return summa_test_end();
}
