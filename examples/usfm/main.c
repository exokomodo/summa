#define SUMMA_USFM_IMPLEMENTATION
#include <summa/usfm/usfm.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void) {
    const char* sample = "\\id PSA - Example\n"
                         "\\h Psalm\n"
                         "\\c 23\n"
                         "\\d A Psalm of David.\n"
                         "\\q1\n"
                         "\\v 1 The \\nd \\+w LORD|strong=\"H3068\"\\+w*\\nd* is my shepherd; I shall not want.\n"
                         "\\q2\n"
                         "\\v 2 He makes me lie down in green pastures\\f + \\fr 23:2 \\ft Or, lush meadows\\f*.\n";

    SummaUsfmBook book = {0};
    if (!summa_usfm_parse_book(sample, strlen(sample), &book)) {
        fprintf(stderr, "Failed to parse USFM sample\n");
        return 1;
    }

    SummaUsfmRef ref = {0};
    if (summa_usfm_parse_ref("Psalm 23:1-2", &ref)) {
        const SummaUsfmChapter* ch = summa_usfm_book_find_chapter(&book, ref.chapter);
        if (ch) {
            char*  text = nullptr;
            size_t len  = 0u;
            if (summa_usfm_format_verse_text(ch, ref.verse_start, ref.verse_end, true, &text, &len)) {
                printf("%s %u:%u-%u\n%s\n", ref.book_code, ref.chapter, ref.verse_start, ref.verse_end, text);
                free(text);
            }
            for (size_t i = 0u; i < ch->footnote_count; ++i) {
                printf("  [%zu] %s %s\n", i + 1u, ch->footnotes[i].ref, ch->footnotes[i].text);
            }
        }
    }

    summa_usfm_book_free(&book);
    return 0;
}
