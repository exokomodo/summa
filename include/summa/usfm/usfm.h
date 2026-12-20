#ifndef SUMMA_USFM_H
#define SUMMA_USFM_H

/*
 * summa/usfm/usfm.h — Zero-dependency C23 USFM 3.0 & VPL Bible parser/serializer.
 * Single-file STB-style C23 library. No external dependencies.
 *
 * Define SUMMA_USFM_IMPLEMENTATION in exactly one translation unit before
 * including this header.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ── Constants ────────────────────────────────────────────────────────────── */

#define SUMMA_USFM_STYLE_WJ (1u << 0)
#define SUMMA_USFM_STYLE_ND (1u << 1)
#define SUMMA_USFM_STYLE_ADD (1u << 2)
#define SUMMA_USFM_STYLE_QT (1u << 3)
#define SUMMA_USFM_STYLE_SC (1u << 4)
#define SUMMA_USFM_STYLE_ITALIC (1u << 5)
#define SUMMA_USFM_STYLE_BOLD (1u << 6)

/* ── Types ────────────────────────────────────────────────────────────────── */

typedef enum {
    SUMMA_USFM_TESTAMENT_UNKNOWN = 0,
    SUMMA_USFM_OT,
    SUMMA_USFM_NT,
    SUMMA_USFM_DEUTEROCANON,
    SUMMA_USFM_NON_SCRIPTURE,
} SummaUsfmTestament;

typedef struct {
    const char*        code;
    const char*        name;
    uint8_t            order;
    SummaUsfmTestament testament;
    bool               single_chapter;
} SummaUsfmBookMeta;

typedef struct {
    char     book_code[4];
    uint16_t chapter;
    uint16_t verse_start;
    uint16_t verse_end;
    bool     has_chapter;
    bool     has_verse;
} SummaUsfmRef;

typedef enum {
    SUMMA_USFM_BLK_SECTION = 0,
    SUMMA_USFM_BLK_REF,
    SUMMA_USFM_BLK_DESC,
    SUMMA_USFM_BLK_PARA,
    SUMMA_USFM_BLK_POETRY,
    SUMMA_USFM_BLK_LIST,
    SUMMA_USFM_BLK_BLANK,
} SummaUsfmBlockKind;

typedef struct {
    uint16_t verse_start;
    uint16_t verse_end;
    char     verse_label[16];
    uint16_t style;
    uint32_t footnote_idx; /* 0 = normal text, 1-based index into chapter->footnotes */
    char*    text;
    size_t   len;
} SummaUsfmSpan;

typedef struct {
    SummaUsfmBlockKind kind;
    uint8_t            level;
    SummaUsfmSpan*     spans;
    size_t             span_count;
    size_t             span_cap;
} SummaUsfmBlock;

typedef struct {
    bool     is_crossref;
    uint16_t verse_num;
    char     caller[8];
    char     ref[64];
    char*    text;
    size_t   len;
} SummaUsfmFootnote;

typedef struct {
    uint16_t           number;
    uint16_t           max_verse;
    SummaUsfmBlock*    blocks;
    size_t             block_count;
    size_t             block_cap;
    SummaUsfmFootnote* footnotes;
    size_t             footnote_count;
    size_t             footnote_cap;
} SummaUsfmChapter;

typedef struct {
    char              code[4];
    char              header[128];
    char              toc1[160];
    char              toc2[128];
    char              toc3[64];
    char              main_title[160];
    SummaUsfmChapter* chapters;
    size_t            chapter_count;
    size_t            chapter_cap;
} SummaUsfmBook;

typedef struct {
    SummaUsfmBook* books;
    size_t         book_count;
    size_t         book_cap;
    bool           is_lxx;
} SummaUsfmBible;

typedef struct {
    char     book_code[4];
    uint16_t chapter;
    uint16_t verse;
    char     snippet[160];
} SummaUsfmSearchHit;

/* ── API ──────────────────────────────────────────────────────────────────── */

const SummaUsfmBookMeta* summa_usfm_book_meta(const char* code);
const SummaUsfmBookMeta* summa_usfm_book_meta_by_index(size_t index);
size_t                   summa_usfm_book_meta_count(void);
bool                     summa_usfm_book_is_scripture(const char* code);
const char*              summa_usfm_resolve_book_code(const char* name_or_alias);
bool                     summa_usfm_parse_ref(const char* input, SummaUsfmRef* out);
bool                     summa_usfm_map_anchor(const SummaUsfmBible* target,
                                               const char*           src_code,
                                               uint16_t              src_ch,
                                               uint16_t              src_v,
                                               bool                  src_is_lxx,
                                               char                  out_code[4],
                                               uint16_t*             out_ch,
                                               uint16_t*             out_v);

bool                    summa_usfm_parse_book(const char* data, size_t len, SummaUsfmBook* out);
void                    summa_usfm_book_free(SummaUsfmBook* book);
const SummaUsfmChapter* summa_usfm_book_find_chapter(const SummaUsfmBook* book, uint16_t chapter);
bool                    summa_usfm_format_verse_text(const SummaUsfmChapter* ch,
                                                     uint16_t                verse_start,
                                                     uint16_t                verse_end,
                                                     bool                    include_verse_nums,
                                                     char**                  out_text,
                                                     size_t*                 out_len);

void                 summa_usfm_bible_init(SummaUsfmBible* bible);
void                 summa_usfm_bible_free(SummaUsfmBible* bible);
bool                 summa_usfm_bible_add_book(SummaUsfmBible* bible, SummaUsfmBook* book_move);
void                 summa_usfm_bible_sort_canonical(SummaUsfmBible* bible);
const SummaUsfmBook* summa_usfm_bible_find_book(const SummaUsfmBible* bible, const char* code_or_name);
bool                 summa_usfm_bible_search(
    const SummaUsfmBible* bible, const char* query, size_t max_hits, SummaUsfmSearchHit** out_hits, size_t* out_count);

bool summa_usfm_from_vpl(const char* vpl_text, size_t len, SummaUsfmBible* out_bible);
bool summa_usfm_book_to_usfm(const SummaUsfmBook* book, char** out_usfm, size_t* out_len);

#endif /* SUMMA_USFM_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_USFM_IMPLEMENTATION
#ifndef SUMMA_USFM_IMPLEMENTATION_ONCE
#define SUMMA_USFM_IMPLEMENTATION_ONCE

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ── Internal String Buffer ───────────────────────────────────────────────── */

typedef struct {
    char*  data;
    size_t len;
    size_t cap;
} SummaUsfmStrBuf;

static void summa_usfm__sb_free(SummaUsfmStrBuf* sb) {
    free(sb->data);
    sb->data = nullptr;
    sb->len  = 0u;
    sb->cap  = 0u;
}

static bool summa_usfm__sb_reserve(SummaUsfmStrBuf* sb, size_t extra) {
    size_t need = sb->len + extra + 1u;
    if (need < sb->len)
        return false;
    if (need <= sb->cap)
        return true;
    size_t next = sb->cap ? sb->cap : 64u;
    while (next < need) {
        if (next > (SIZE_MAX / 2u)) {
            next = need;
            break;
        }
        next *= 2u;
    }
    char* grown = realloc(sb->data, next);
    if (!grown)
        return false;
    sb->data = grown;
    sb->cap  = next;
    return true;
}

static bool summa_usfm__sb_append_n(SummaUsfmStrBuf* sb, const char* s, size_t n) {
    if (n == 0u)
        return true;
    if (!summa_usfm__sb_reserve(sb, n))
        return false;
    memcpy(sb->data + sb->len, s, n);
    sb->len += n;
    sb->data[sb->len] = '\0';
    return true;
}

static bool summa_usfm__sb_append_ch(SummaUsfmStrBuf* sb, char ch) {
    return summa_usfm__sb_append_n(sb, &ch, 1u);
}

static bool summa_usfm__sb_append_cstr(SummaUsfmStrBuf* sb, const char* s) {
    return s ? summa_usfm__sb_append_n(sb, s, strlen(s)) : true;
}

static void summa_usfm__sb_rtrim(SummaUsfmStrBuf* sb) {
    while (sb->len > 0u &&
           (sb->data[sb->len - 1u] == ' ' || sb->data[sb->len - 1u] == '\t' || sb->data[sb->len - 1u] == '\r')) {
        sb->len--;
    }
    if (sb->data)
        sb->data[sb->len] = '\0';
}

static void summa_usfm__copy_trim(char* dst, size_t cap, const char* src, size_t len) {
    if (!dst || cap == 0u)
        return;
    size_t a = 0u;
    while (a < len && (src[a] == ' ' || src[a] == '\t' || src[a] == '\r' || src[a] == '\n'))
        a++;
    size_t b = len;
    while (b > a && (src[b - 1u] == ' ' || src[b - 1u] == '\t' || src[b - 1u] == '\r' || src[b - 1u] == '\n'))
        b--;
    size_t n = b - a;
    if (n >= cap)
        n = cap - 1u;
    if (n > 0u)
        memcpy(dst, src + a, n);
    dst[n] = '\0';
}

static char* summa_usfm__strdup_n(const char* s, size_t n) {
    char* p = malloc(n + 1u);
    if (!p)
        return nullptr;
    if (n > 0u)
        memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

static bool summa_usfm__streq_ci(const char* a, const char* b) {
    if (!a || !b)
        return false;
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return false;
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

static bool summa_usfm__is_space_ch(char ch) {
    return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
}

static bool summa_usfm__is_punct_no_space_before(char ch) {
    return ch == ',' || ch == '.' || ch == ';' || ch == ':' || ch == '!' || ch == '?' || ch == ')' || ch == ']';
}

/* ── Canonical Book Metadata & Alias Table ────────────────────────────────── */

static const SummaUsfmBookMeta SUMMA_USFM__BOOKS[] = {
    /* Old Testament (1..39) */
    {"GEN", "Genesis", 1, SUMMA_USFM_OT, false},
    {"EXO", "Exodus", 2, SUMMA_USFM_OT, false},
    {"LEV", "Leviticus", 3, SUMMA_USFM_OT, false},
    {"NUM", "Numbers", 4, SUMMA_USFM_OT, false},
    {"DEU", "Deuteronomy", 5, SUMMA_USFM_OT, false},
    {"JOS", "Joshua", 6, SUMMA_USFM_OT, false},
    {"JDG", "Judges", 7, SUMMA_USFM_OT, false},
    {"RUT", "Ruth", 8, SUMMA_USFM_OT, false},
    {"1SA", "1 Samuel", 9, SUMMA_USFM_OT, false},
    {"2SA", "2 Samuel", 10, SUMMA_USFM_OT, false},
    {"1KI", "1 Kings", 11, SUMMA_USFM_OT, false},
    {"2KI", "2 Kings", 12, SUMMA_USFM_OT, false},
    {"1CH", "1 Chronicles", 13, SUMMA_USFM_OT, false},
    {"2CH", "2 Chronicles", 14, SUMMA_USFM_OT, false},
    {"EZR", "Ezra", 15, SUMMA_USFM_OT, false},
    {"NEH", "Nehemiah", 16, SUMMA_USFM_OT, false},
    {"EST", "Esther", 17, SUMMA_USFM_OT, false},
    {"JOB", "Job", 18, SUMMA_USFM_OT, false},
    {"PSA", "Psalm", 19, SUMMA_USFM_OT, false},
    {"PRO", "Proverbs", 20, SUMMA_USFM_OT, false},
    {"ECC", "Ecclesiastes", 21, SUMMA_USFM_OT, false},
    {"SNG", "Song of Solomon", 22, SUMMA_USFM_OT, false},
    {"ISA", "Isaiah", 23, SUMMA_USFM_OT, false},
    {"JER", "Jeremiah", 24, SUMMA_USFM_OT, false},
    {"LAM", "Lamentations", 25, SUMMA_USFM_OT, false},
    {"EZK", "Ezekiel", 26, SUMMA_USFM_OT, false},
    {"DAN", "Daniel", 27, SUMMA_USFM_OT, false},
    {"HOS", "Hosea", 28, SUMMA_USFM_OT, false},
    {"JOL", "Joel", 29, SUMMA_USFM_OT, false},
    {"AMO", "Amos", 30, SUMMA_USFM_OT, false},
    {"OBA", "Obadiah", 31, SUMMA_USFM_OT, true},
    {"JON", "Jonah", 32, SUMMA_USFM_OT, false},
    {"MIC", "Micah", 33, SUMMA_USFM_OT, false},
    {"NAM", "Nahum", 34, SUMMA_USFM_OT, false},
    {"HAB", "Habakkuk", 35, SUMMA_USFM_OT, false},
    {"ZEP", "Zephaniah", 36, SUMMA_USFM_OT, false},
    {"HAG", "Haggai", 37, SUMMA_USFM_OT, false},
    {"ZEC", "Zechariah", 38, SUMMA_USFM_OT, false},
    {"MAL", "Malachi", 39, SUMMA_USFM_OT, false},
    /* Deuterocanon / Apocrypha (40..57) */
    {"TOB", "Tobit", 40, SUMMA_USFM_DEUTEROCANON, false},
    {"JDT", "Judith", 41, SUMMA_USFM_DEUTEROCANON, false},
    {"ESG", "Esther (Greek)", 42, SUMMA_USFM_DEUTEROCANON, false},
    {"WIS", "Wisdom of Solomon", 43, SUMMA_USFM_DEUTEROCANON, false},
    {"SIR", "Sirach", 44, SUMMA_USFM_DEUTEROCANON, false},
    {"BAR", "Baruch", 45, SUMMA_USFM_DEUTEROCANON, false},
    {"LJE", "Epistle of Jeremy", 46, SUMMA_USFM_DEUTEROCANON, true},
    {"S3Y", "Song of the Three Young Men", 47, SUMMA_USFM_DEUTEROCANON, true},
    {"SUS", "Susanna", 48, SUMMA_USFM_DEUTEROCANON, true},
    {"BEL", "Bel and the Dragon", 49, SUMMA_USFM_DEUTEROCANON, true},
    {"1MA", "1 Maccabees", 50, SUMMA_USFM_DEUTEROCANON, false},
    {"2MA", "2 Maccabees", 51, SUMMA_USFM_DEUTEROCANON, false},
    {"1ES", "1 Esdras", 52, SUMMA_USFM_DEUTEROCANON, false},
    {"MAN", "Prayer of Manasseh", 53, SUMMA_USFM_DEUTEROCANON, true},
    {"3MA", "3 Maccabees", 54, SUMMA_USFM_DEUTEROCANON, false},
    {"4MA", "4 Maccabees", 55, SUMMA_USFM_DEUTEROCANON, false},
    {"2ES", "2 Esdras", 56, SUMMA_USFM_DEUTEROCANON, false},
    {"DAG", "Daniel (Greek)", 57, SUMMA_USFM_DEUTEROCANON, false},
    /* New Testament (58..84) */
    {"MAT", "Matthew", 58, SUMMA_USFM_NT, false},
    {"MRK", "Mark", 59, SUMMA_USFM_NT, false},
    {"LUK", "Luke", 60, SUMMA_USFM_NT, false},
    {"JHN", "John", 61, SUMMA_USFM_NT, false},
    {"ACT", "Acts", 62, SUMMA_USFM_NT, false},
    {"ROM", "Romans", 63, SUMMA_USFM_NT, false},
    {"1CO", "1 Corinthians", 64, SUMMA_USFM_NT, false},
    {"2CO", "2 Corinthians", 65, SUMMA_USFM_NT, false},
    {"GAL", "Galatians", 66, SUMMA_USFM_NT, false},
    {"EPH", "Ephesians", 67, SUMMA_USFM_NT, false},
    {"PHP", "Philippians", 68, SUMMA_USFM_NT, false},
    {"COL", "Colossians", 69, SUMMA_USFM_NT, false},
    {"1TH", "1 Thessalonians", 70, SUMMA_USFM_NT, false},
    {"2TH", "2 Thessalonians", 71, SUMMA_USFM_NT, false},
    {"1TI", "1 Timothy", 72, SUMMA_USFM_NT, false},
    {"2TI", "2 Timothy", 73, SUMMA_USFM_NT, false},
    {"TIT", "Titus", 74, SUMMA_USFM_NT, false},
    {"PHM", "Philemon", 75, SUMMA_USFM_NT, true},
    {"HEB", "Hebrews", 76, SUMMA_USFM_NT, false},
    {"JAS", "James", 77, SUMMA_USFM_NT, false},
    {"1PE", "1 Peter", 78, SUMMA_USFM_NT, false},
    {"2PE", "2 Peter", 79, SUMMA_USFM_NT, false},
    {"1JN", "1 John", 80, SUMMA_USFM_NT, false},
    {"2JN", "2 John", 81, SUMMA_USFM_NT, true},
    {"3JN", "3 John", 82, SUMMA_USFM_NT, true},
    {"JUD", "Jude", 83, SUMMA_USFM_NT, true},
    {"REV", "Revelation", 84, SUMMA_USFM_NT, false},
};

typedef struct {
    const char* alias;
    const char* code;
} SummaUsfmAlias;

/* Normalized lowercase alnum-only aliases (spaces and periods stripped). */
static const SummaUsfmAlias SUMMA_USFM__ALIASES[] = {
    {"ge", "GEN"},
    {"gen", "GEN"},
    {"gn", "GEN"},
    {"ex", "EXO"},
    {"exo", "EXO"},
    {"exod", "EXO"},
    {"le", "LEV"},
    {"lev", "LEV"},
    {"lv", "LEV"},
    {"nu", "NUM"},
    {"num", "NUM"},
    {"nm", "NUM"},
    {"de", "DEU"},
    {"deu", "DEU"},
    {"deut", "DEU"},
    {"dt", "DEU"},
    {"jos", "JOS"},
    {"josh", "JOS"},
    {"jdg", "JDG"},
    {"jdgs", "JDG"},
    {"judg", "JDG"},
    {"jg", "JDG"},
    {"ru", "RUT"},
    {"rut", "RUT"},
    {"ruth", "RUT"},
    {"1sa", "1SA"},
    {"1sm", "1SA"},
    {"1sam", "1SA"},
    {"isamu", "1SA"},
    {"isamuel", "1SA"},
    {"2sa", "2SA"},
    {"2sm", "2SA"},
    {"2sam", "2SA"},
    {"iisamuel", "2SA"},
    {"1ki", "1KI"},
    {"1kg", "1KI"},
    {"1kgs", "1KI"},
    {"1kin", "1KI"},
    {"2ki", "2KI"},
    {"2kg", "2KI"},
    {"2kgs", "2KI"},
    {"2kin", "2KI"},
    {"1ch", "1CH"},
    {"1chr", "1CH"},
    {"1chron", "1CH"},
    {"2ch", "2CH"},
    {"2chr", "2CH"},
    {"2chron", "2CH"},
    {"ezr", "EZR"},
    {"ezra", "EZR"},
    {"ne", "NEH"},
    {"neh", "NEH"},
    {"es", "EST"},
    {"est", "EST"},
    {"esth", "EST"},
    {"esg", "ESG"},
    {"esthergreek", "ESG"},
    {"jb", "JOB"},
    {"job", "JOB"},
    {"ps", "PSA"},
    {"psa", "PSA"},
    {"psalm", "PSA"},
    {"psalms", "PSA"},
    {"pr", "PRO"},
    {"pro", "PRO"},
    {"prov", "PRO"},
    {"prv", "PRO"},
    {"ec", "ECC"},
    {"ecc", "ECC"},
    {"eccl", "ECC"},
    {"eccles", "ECC"},
    {"qoh", "ECC"},
    {"ssol", "SNG"},
    {"sng", "SNG"},
    {"sol", "SNG"},
    {"song", "SNG"},
    {"sos", "SNG"},
    {"cant", "SNG"},
    {"canticles", "SNG"},
    {"songofsongs", "SNG"},
    {"songofsolomon", "SNG"},
    {"is", "ISA"},
    {"isa", "ISA"},
    {"je", "JER"},
    {"jer", "JER"},
    {"la", "LAM"},
    {"lam", "LAM"},
    {"ez", "EZK"},
    {"eze", "EZK"},
    {"ezk", "EZK"},
    {"ezek", "EZK"},
    {"da", "DAN"},
    {"dan", "DAN"},
    {"dng", "DAN"},
    {"dag", "DAG"},
    {"danielgreek", "DAG"},
    {"ho", "HOS"},
    {"hos", "HOS"},
    {"jl", "JOL"},
    {"joe", "JOL"},
    {"joel", "JOL"},
    {"jol", "JOL"},
    {"am", "AMO"},
    {"amo", "AMO"},
    {"amos", "AMO"},
    {"ob", "OBA"},
    {"oba", "OBA"},
    {"obad", "OBA"},
    {"jon", "JON"},
    {"jonah", "JON"},
    {"jnh", "JON"},
    {"mi", "MIC"},
    {"mic", "MIC"},
    {"na", "NAM"},
    {"nah", "NAM"},
    {"nam", "NAM"},
    {"nahum", "NAM"},
    {"hab", "HAB"},
    {"zep", "ZEP"},
    {"zeph", "ZEP"},
    {"hag", "HAG"},
    {"zec", "ZEC"},
    {"zech", "ZEC"},
    {"mal", "MAL"},
    {"tob", "TOB"},
    {"tobit", "TOB"},
    {"jdt", "JDT"},
    {"jdth", "JDT"},
    {"judith", "JDT"},
    {"wis", "WIS"},
    {"wisdom", "WIS"},
    {"sir", "SIR"},
    {"sirach", "SIR"},
    {"ecclus", "SIR"},
    {"ecclesiasticus", "SIR"},
    {"bensira", "SIR"},
    {"bar", "BAR"},
    {"baruch", "BAR"},
    {"lje", "LJE"},
    {"epj", "LJE"},
    {"epistleofjeremy", "LJE"},
    {"letterofjeremiah", "LJE"},
    {"s3y", "S3Y"},
    {"sus", "SUS"},
    {"bel", "BEL"},
    {"1ma", "1MA"},
    {"1mac", "1MA"},
    {"1macc", "1MA"},
    {"2ma", "2MA"},
    {"2mac", "2MA"},
    {"2macc", "2MA"},
    {"3ma", "3MA"},
    {"3mac", "3MA"},
    {"3macc", "3MA"},
    {"4ma", "4MA"},
    {"4mac", "4MA"},
    {"4macc", "4MA"},
    {"1es", "1ES"},
    {"1esd", "1ES"},
    {"1esdras", "1ES"},
    {"2es", "2ES"},
    {"2esd", "2ES"},
    {"2esdras", "2ES"},
    {"man", "MAN"},
    {"prm", "MAN"},
    {"mt", "MAT"},
    {"mat", "MAT"},
    {"matt", "MAT"},
    {"mk", "MRK"},
    {"mrk", "MRK"},
    {"mark", "MRK"},
    {"lk", "LUK"},
    {"luk", "LUK"},
    {"luke", "LUK"},
    {"jn", "JHN"},
    {"jhn", "JHN"},
    {"joh", "JHN"},
    {"john", "JHN"},
    {"ac", "ACT"},
    {"act", "ACT"},
    {"acts", "ACT"},
    {"ro", "ROM"},
    {"rom", "ROM"},
    {"1co", "1CO"},
    {"1cor", "1CO"},
    {"2co", "2CO"},
    {"2cor", "2CO"},
    {"ga", "GAL"},
    {"gal", "GAL"},
    {"ep", "EPH"},
    {"eph", "EPH"},
    {"php", "PHP"},
    {"phi", "PHP"},
    {"phil", "PHP"},
    {"col", "COL"},
    {"1th", "1TH"},
    {"1thes", "1TH"},
    {"1thess", "1TH"},
    {"2th", "2TH"},
    {"2thes", "2TH"},
    {"2thess", "2TH"},
    {"1ti", "1TI"},
    {"1tim", "1TI"},
    {"2ti", "2TI"},
    {"2tim", "2TI"},
    {"tit", "TIT"},
    {"titus", "TIT"},
    {"phm", "PHM"},
    {"phmn", "PHM"},
    {"philem", "PHM"},
    {"phlm", "PHM"},
    {"heb", "HEB"},
    {"jas", "JAS"},
    {"jam", "JAS"},
    {"jm", "JAS"},
    {"1pe", "1PE"},
    {"1pet", "1PE"},
    {"1pt", "1PE"},
    {"2pe", "2PE"},
    {"2pet", "2PE"},
    {"2pt", "2PE"},
    {"1jn", "1JN"},
    {"1jhn", "1JN"},
    {"1john", "1JN"},
    {"2jn", "2JN"},
    {"2jhn", "2JN"},
    {"2john", "2JN"},
    {"3jn", "3JN"},
    {"3jhn", "3JN"},
    {"3john", "3JN"},
    {"jud", "JUD"},
    {"jude", "JUD"},
    {"re", "REV"},
    {"rev", "REV"},
    {"apoc", "REV"},
};

static size_t summa_usfm__normalize_name(const char* src, char* dst, size_t cap) {
    size_t n = 0u;
    if (!src || !dst || cap == 0u)
        return 0u;
    for (size_t i = 0u; src[i] != '\0' && n + 1u < cap; ++i) {
        unsigned char c = (unsigned char)src[i];
        if (isalnum(c))
            dst[n++] = (char)tolower(c);
    }
    dst[n] = '\0';
    return n;
}

size_t summa_usfm_book_meta_count(void) {
    return sizeof(SUMMA_USFM__BOOKS) / sizeof(SUMMA_USFM__BOOKS[0]);
}

const SummaUsfmBookMeta* summa_usfm_book_meta_by_index(size_t index) {
    size_t n = summa_usfm_book_meta_count();
    return index < n ? &SUMMA_USFM__BOOKS[index] : nullptr;
}

const SummaUsfmBookMeta* summa_usfm_book_meta(const char* code) {
    if (!code || !code[0])
        return nullptr;
    size_t n = summa_usfm_book_meta_count();
    for (size_t i = 0u; i < n; ++i) {
        if (summa_usfm__streq_ci(SUMMA_USFM__BOOKS[i].code, code))
            return &SUMMA_USFM__BOOKS[i];
    }
    return nullptr;
}

bool summa_usfm_book_is_scripture(const char* code) {
    const SummaUsfmBookMeta* m = summa_usfm_book_meta(code);
    return m != nullptr && m->testament != SUMMA_USFM_NON_SCRIPTURE;
}

const char* summa_usfm_resolve_book_code(const char* name_or_alias) {
    char norm[64];
    if (summa_usfm__normalize_name(name_or_alias, norm, sizeof(norm)) == 0u)
        return nullptr;

    /* 1. Exact USFM code */
    const size_t book_count = summa_usfm_book_meta_count();
    for (size_t i = 0u; i < book_count; ++i) {
        char bnorm[16];
        summa_usfm__normalize_name(SUMMA_USFM__BOOKS[i].code, bnorm, sizeof(bnorm));
        if (strcmp(norm, bnorm) == 0)
            return SUMMA_USFM__BOOKS[i].code;
    }

    /* 2. Exact alias */
    const size_t alias_count = sizeof(SUMMA_USFM__ALIASES) / sizeof(SUMMA_USFM__ALIASES[0]);
    for (size_t i = 0u; i < alias_count; ++i) {
        if (strcmp(norm, SUMMA_USFM__ALIASES[i].alias) == 0)
            return SUMMA_USFM__ALIASES[i].code;
    }

    /* 3. Exact canonical name */
    for (size_t i = 0u; i < book_count; ++i) {
        char bnorm[64];
        summa_usfm__normalize_name(SUMMA_USFM__BOOKS[i].name, bnorm, sizeof(bnorm));
        if (strcmp(norm, bnorm) == 0)
            return SUMMA_USFM__BOOKS[i].code;
    }

    /* 4. Case-insensitive prefix match against canonical names */
    size_t norm_len = strlen(norm);
    for (size_t i = 0u; i < book_count; ++i) {
        char bnorm[64];
        summa_usfm__normalize_name(SUMMA_USFM__BOOKS[i].name, bnorm, sizeof(bnorm));
        if (strncmp(bnorm, norm, norm_len) == 0)
            return SUMMA_USFM__BOOKS[i].code;
    }

    return nullptr;
}

static uint16_t summa_usfm__parse_u16(const char** pp, bool* ok) {
    const char* p = *pp;
    if (!isdigit((unsigned char)*p)) {
        *ok = false;
        return 0u;
    }
    uint32_t v = 0u;
    while (isdigit((unsigned char)*p)) {
        v = v * 10u + (uint32_t)(*p - '0');
        if (v > 65535u)
            v = 65535u;
        p++;
    }
    *pp = p;
    *ok = true;
    return (uint16_t)v;
}

bool summa_usfm_parse_ref(const char* input, SummaUsfmRef* out) {
    if (!input || !out)
        return false;
    memset(out, 0, sizeof(*out));

    while (*input && summa_usfm__is_space_ch(*input))
        input++;
    if (!*input)
        return false;

    const char* p = input;
    const char* q = input;

    /* Find where the trailing chapter[:verse[-end]] portion starts.
     * Note leading ordinal digits like "1 Cor 13" or "2 John" belong to the book name. */
    const char* num_start = nullptr;
    if (isdigit((unsigned char)*q)) {
        while (isdigit((unsigned char)*q))
            q++;
        while (*q && summa_usfm__is_space_ch(*q))
            q++;
    }
    while (*q) {
        if (isdigit((unsigned char)*q)) {
            num_start = q;
            break;
        }
        q++;
    }

    char   book_part[64];
    size_t blen = num_start ? (size_t)(num_start - p) : strlen(p);
    summa_usfm__copy_trim(book_part, sizeof(book_part), p, blen);

    const char* code = summa_usfm_resolve_book_code(book_part);
    if (!code)
        return false;
    memcpy(out->book_code, code, 4u);

    const SummaUsfmBookMeta* meta = summa_usfm_book_meta(code);

    if (!num_start) {
        out->chapter     = 1u;
        out->verse_start = 1u;
        out->verse_end   = 1u;
        out->has_chapter = false;
        out->has_verse   = false;
        return true;
    }

    bool     ok1 = false;
    uint16_t n1  = summa_usfm__parse_u16(&num_start, &ok1);
    if (!ok1 || n1 == 0u)
        return false;

    while (*num_start && summa_usfm__is_space_ch(*num_start))
        num_start++;

    if (*num_start == ':' || *num_start == '.') {
        num_start++;
        while (*num_start && summa_usfm__is_space_ch(*num_start))
            num_start++;
        bool     ok2 = false;
        uint16_t v1  = summa_usfm__parse_u16(&num_start, &ok2);
        if (!ok2 || v1 == 0u)
            return false;
        uint16_t v2 = v1;
        while (*num_start && summa_usfm__is_space_ch(*num_start))
            num_start++;
        if (*num_start == '-') {
            num_start++;
            while (*num_start && summa_usfm__is_space_ch(*num_start))
                num_start++;
            bool     ok3 = false;
            uint16_t ve  = summa_usfm__parse_u16(&num_start, &ok3);
            if (!ok3 || ve < v1)
                return false;
            v2 = ve;
        }
        out->chapter     = n1;
        out->verse_start = v1;
        out->verse_end   = v2;
        out->has_chapter = true;
        out->has_verse   = true;
    } else if (*num_start == '\0') {
        if (meta && meta->single_chapter) {
            out->chapter     = 1u;
            out->verse_start = n1;
            out->verse_end   = n1;
            out->has_chapter = true;
            out->has_verse   = true;
        } else {
            out->chapter     = n1;
            out->verse_start = 1u;
            out->verse_end   = 1u;
            out->has_chapter = true;
            out->has_verse   = false;
        }
    } else if (*num_start == '-' && meta && meta->single_chapter) {
        num_start++;
        bool     ok2 = false;
        uint16_t v2  = summa_usfm__parse_u16(&num_start, &ok2);
        if (!ok2 || v2 < n1)
            return false;
        out->chapter     = 1u;
        out->verse_start = n1;
        out->verse_end   = v2;
        out->has_chapter = true;
        out->has_verse   = true;
    } else {
        return false;
    }

    while (*num_start && summa_usfm__is_space_ch(*num_start))
        num_start++;
    return *num_start == '\0';
}

/* ── Cross-Canon & Versification Mapping ──────────────────────────────────── */

static uint16_t summa_usfm__psa_masoretic_to_lxx(uint16_t ch) {
    if (ch <= 8u)
        return ch;
    if (ch == 9u || ch == 10u)
        return 9u;
    if (ch <= 113u)
        return (uint16_t)(ch - 1u);
    if (ch == 114u || ch == 115u)
        return 113u;
    if (ch == 116u)
        return 114u;
    if (ch <= 146u)
        return (uint16_t)(ch - 1u);
    if (ch == 147u)
        return 146u;
    return ch;
}

static uint16_t summa_usfm__psa_lxx_to_masoretic(uint16_t ch) {
    if (ch <= 8u)
        return ch;
    if (ch == 9u)
        return 9u;
    if (ch <= 112u)
        return (uint16_t)(ch + 1u);
    if (ch == 113u)
        return 114u;
    if (ch == 114u || ch == 115u)
        return 116u;
    if (ch <= 145u)
        return (uint16_t)(ch + 1u);
    if (ch == 146u || ch == 147u)
        return 147u;
    if (ch <= 150u)
        return ch;
    return 0u; /* Psalm 151 does not exist in Masoretic */
}

bool summa_usfm_map_anchor(const SummaUsfmBible* target,
                           const char*           src_code,
                           uint16_t              src_ch,
                           uint16_t              src_v,
                           bool                  src_is_lxx,
                           char                  out_code[4],
                           uint16_t*             out_ch,
                           uint16_t*             out_v) {
    if (!target || !src_code || !out_code || !out_ch || !out_v || src_ch == 0u)
        return false;

    const char* dst_code = src_code;
    uint16_t    dst_ch   = src_ch;
    uint16_t    dst_v    = src_v > 0u ? src_v : 1u;

    const SummaUsfmBook* target_ezr = summa_usfm_bible_find_book(target, "EZR");
    const SummaUsfmBook* target_neh = summa_usfm_bible_find_book(target, "NEH");

    /* 1. Ezra / Nehemiah combining in Brenton LXX (EZR ch. 1-10 = Ezra, ch. 11-23 = Nehemiah) */
    if (summa_usfm__streq_ci(src_code, "NEH") && !target_neh && target_ezr && target_ezr->chapter_count >= 23u) {
        dst_code = "EZR";
        dst_ch   = (uint16_t)(10u + src_ch);
    } else if (summa_usfm__streq_ci(src_code, "EZR") && src_ch > 10u && target_neh &&
               (!target_ezr || target_ezr->chapter_count <= 10u)) {
        dst_code = "NEH";
        dst_ch   = (uint16_t)(src_ch - 10u);
    }

    /* 2. EST <-> ESG */
    if (summa_usfm__streq_ci(dst_code, "EST") && !summa_usfm_bible_find_book(target, "EST") &&
        summa_usfm_bible_find_book(target, "ESG")) {
        dst_code = "ESG";
    } else if (summa_usfm__streq_ci(dst_code, "ESG") && !summa_usfm_bible_find_book(target, "ESG") &&
               summa_usfm_bible_find_book(target, "EST")) {
        dst_code = "EST";
    }

    /* 3. DAN <-> DAG */
    if (summa_usfm__streq_ci(dst_code, "DAN") && !summa_usfm_bible_find_book(target, "DAN") &&
        summa_usfm_bible_find_book(target, "DAG")) {
        dst_code = "DAG";
    } else if (summa_usfm__streq_ci(dst_code, "DAG") && !summa_usfm_bible_find_book(target, "DAG") &&
               summa_usfm_bible_find_book(target, "DAN")) {
        dst_code = "DAN";
    }

    /* 4. Masoretic <-> LXX Psalm chapter numbering */
    if (summa_usfm__streq_ci(dst_code, "PSA") && src_is_lxx != target->is_lxx) {
        dst_ch = src_is_lxx ? summa_usfm__psa_lxx_to_masoretic(src_ch) : summa_usfm__psa_masoretic_to_lxx(src_ch);
        if (dst_ch == 0u)
            return false;
    }

    const SummaUsfmBook* bk = summa_usfm_bible_find_book(target, dst_code);
    if (!bk)
        return false;
    const SummaUsfmChapter* ch = summa_usfm_book_find_chapter(bk, dst_ch);
    if (!ch)
        return false;

    if (ch->max_verse > 0u && dst_v > ch->max_verse)
        dst_v = ch->max_verse;

    memcpy(out_code, bk->code, 4u);
    *out_ch = dst_ch;
    *out_v  = dst_v;
    return true;
}

/* ── Ownership / Allocation Helpers ───────────────────────────────────────── */

static SummaUsfmChapter* summa_usfm__book_add_chapter(SummaUsfmBook* book, uint16_t number) {
    for (size_t i = 0u; i < book->chapter_count; ++i) {
        if (book->chapters[i].number == number)
            return &book->chapters[i];
    }
    if (book->chapter_count >= book->chapter_cap) {
        size_t            next  = book->chapter_cap ? book->chapter_cap * 2u : 16u;
        SummaUsfmChapter* grown = realloc(book->chapters, next * sizeof(SummaUsfmChapter));
        if (!grown)
            return nullptr;
        book->chapters    = grown;
        book->chapter_cap = next;
    }
    SummaUsfmChapter* ch = &book->chapters[book->chapter_count++];
    memset(ch, 0, sizeof(*ch));
    ch->number = number;
    return ch;
}

static SummaUsfmBlock* summa_usfm__ch_add_block(SummaUsfmChapter* ch, SummaUsfmBlockKind kind, uint8_t level) {
    if (ch->block_count >= ch->block_cap) {
        size_t          next  = ch->block_cap ? ch->block_cap * 2u : 16u;
        SummaUsfmBlock* grown = realloc(ch->blocks, next * sizeof(SummaUsfmBlock));
        if (!grown)
            return nullptr;
        ch->blocks    = grown;
        ch->block_cap = next;
    }
    SummaUsfmBlock* blk = &ch->blocks[ch->block_count++];
    memset(blk, 0, sizeof(*blk));
    blk->kind  = kind;
    blk->level = level;
    return blk;
}

static bool summa_usfm__blk_add_span(SummaUsfmBlock* blk,
                                     uint16_t        v_start,
                                     uint16_t        v_end,
                                     const char*     v_label,
                                     uint16_t        style,
                                     uint32_t        fn_idx,
                                     const char*     text,
                                     size_t          len) {
    if (fn_idx == 0u && len == 0u)
        return true;

    /* Coalesce consecutive plain spans with identical metadata */
    if (fn_idx == 0u && blk->span_count > 0u) {
        SummaUsfmSpan* prev = &blk->spans[blk->span_count - 1u];
        if (prev->footnote_idx == 0u && prev->verse_start == v_start && prev->verse_end == v_end &&
            prev->style == style && strcmp(prev->verse_label, v_label ? v_label : "") == 0) {
            char* grown = realloc(prev->text, prev->len + len + 1u);
            if (!grown)
                return false;
            memcpy(grown + prev->len, text, len);
            prev->len += len;
            grown[prev->len] = '\0';
            prev->text       = grown;
            return true;
        }
    }

    if (blk->span_count >= blk->span_cap) {
        size_t         next  = blk->span_cap ? blk->span_cap * 2u : 8u;
        SummaUsfmSpan* grown = realloc(blk->spans, next * sizeof(SummaUsfmSpan));
        if (!grown)
            return false;
        blk->spans    = grown;
        blk->span_cap = next;
    }
    SummaUsfmSpan* sp = &blk->spans[blk->span_count++];
    memset(sp, 0, sizeof(*sp));
    sp->verse_start  = v_start;
    sp->verse_end    = v_end;
    sp->style        = style;
    sp->footnote_idx = fn_idx;
    if (v_label && v_label[0])
        summa_usfm__copy_trim(sp->verse_label, sizeof(sp->verse_label), v_label, strlen(v_label));
    sp->text = summa_usfm__strdup_n(text ? text : "", len);
    if (!sp->text) {
        blk->span_count--;
        return false;
    }
    sp->len = len;
    return true;
}

static uint32_t summa_usfm__ch_add_footnote(SummaUsfmChapter* ch,
                                            bool              is_crossref,
                                            uint16_t          verse_num,
                                            const char*       caller,
                                            const char*       ref,
                                            const char*       text,
                                            size_t            len) {
    if (ch->footnote_count >= ch->footnote_cap) {
        size_t             next  = ch->footnote_cap ? ch->footnote_cap * 2u : 8u;
        SummaUsfmFootnote* grown = realloc(ch->footnotes, next * sizeof(SummaUsfmFootnote));
        if (!grown)
            return 0u;
        ch->footnotes    = grown;
        ch->footnote_cap = next;
    }
    SummaUsfmFootnote* fn = &ch->footnotes[ch->footnote_count++];
    memset(fn, 0, sizeof(*fn));
    fn->is_crossref = is_crossref;
    fn->verse_num   = verse_num;
    if (caller && caller[0])
        summa_usfm__copy_trim(fn->caller, sizeof(fn->caller), caller, strlen(caller));
    if (ref && ref[0])
        summa_usfm__copy_trim(fn->ref, sizeof(fn->ref), ref, strlen(ref));
    fn->text = summa_usfm__strdup_n(text ? text : "", len);
    fn->len  = fn->text ? len : 0u;
    return (uint32_t)ch->footnote_count; /* 1-based */
}

void summa_usfm_book_free(SummaUsfmBook* book) {
    if (!book)
        return;
    for (size_t ci = 0u; ci < book->chapter_count; ++ci) {
        SummaUsfmChapter* ch = &book->chapters[ci];
        for (size_t bi = 0u; bi < ch->block_count; ++bi) {
            SummaUsfmBlock* blk = &ch->blocks[bi];
            for (size_t si = 0u; si < blk->span_count; ++si) {
                free(blk->spans[si].text);
            }
            free(blk->spans);
        }
        free(ch->blocks);
        for (size_t fi = 0u; fi < ch->footnote_count; ++fi) {
            free(ch->footnotes[fi].text);
        }
        free(ch->footnotes);
    }
    free(book->chapters);
    memset(book, 0, sizeof(*book));
}

const SummaUsfmChapter* summa_usfm_book_find_chapter(const SummaUsfmBook* book, uint16_t chapter) {
    if (!book)
        return nullptr;
    for (size_t i = 0u; i < book->chapter_count; ++i) {
        if (book->chapters[i].number == chapter)
            return &book->chapters[i];
    }
    return nullptr;
}

/* ── USFM 3.0 Parser ──────────────────────────────────────────────────────── */

typedef struct {
    char     tag[16];
    uint16_t style_bit;
    bool     is_word;
    bool     skip_content;
} SummaUsfmStyleFrame;

typedef struct {
    SummaUsfmBook*      book;
    SummaUsfmChapter*   ch;
    SummaUsfmBlock*     blk;
    uint16_t            v_start;
    uint16_t            v_end;
    char                v_label[16];
    SummaUsfmStyleFrame styles[16];
    size_t              style_depth;
    bool                skip_block_text;
    bool                in_word_attrs; /* inside |... tail of \w */
    bool                last_was_space;
    bool                at_block_start;
} SummaUsfmParser;

static uint16_t summa_usfm__active_style(const SummaUsfmParser* ps) {
    uint16_t mask = 0u;
    for (size_t i = 0u; i < ps->style_depth; ++i)
        mask |= ps->styles[i].style_bit;
    return mask;
}

static bool summa_usfm__is_skipping(const SummaUsfmParser* ps) {
    if (ps->skip_block_text || ps->in_word_attrs)
        return true;
    for (size_t i = 0u; i < ps->style_depth; ++i) {
        if (ps->styles[i].skip_content)
            return true;
    }
    return false;
}

static void summa_usfm__trim_block_tail(SummaUsfmBlock* blk) {
    if (!blk || blk->span_count == 0u)
        return;
    for (size_t i = blk->span_count; i > 0u; --i) {
        SummaUsfmSpan* sp = &blk->spans[i - 1u];
        if (sp->footnote_idx != 0u)
            break;
        while (sp->len > 0u && (sp->text[sp->len - 1u] == ' ' || sp->text[sp->len - 1u] == '\t'))
            sp->len--;
        sp->text[sp->len] = '\0';
        if (sp->len > 0u)
            break;
    }
}

static bool summa_usfm__emit_text(SummaUsfmParser* ps, const char* s, size_t n) {
    if (n == 0u || !ps->ch || summa_usfm__is_skipping(ps))
        return true;
    if (!ps->blk) {
        ps->blk = summa_usfm__ch_add_block(ps->ch, SUMMA_USFM_BLK_PARA, 0u);
        if (!ps->blk)
            return false;
        ps->at_block_start = true;
        ps->last_was_space = true;
    }
    SummaUsfmStrBuf out = {0};
    for (size_t i = 0u; i < n; ++i) {
        char ch = s[i];
        if (ch == '\r')
            continue;
        if (ch == '\n' || ch == '\t' || ch == ' ') {
            if (!ps->at_block_start && !ps->last_was_space) {
                summa_usfm__sb_append_ch(&out, ' ');
                ps->last_was_space = true;
            }
            continue;
        }
        /* Handle tilde non-breaking space in USFM */
        if (ch == '~') {
            if (!ps->at_block_start) {
                summa_usfm__sb_append_ch(&out, ' ');
                ps->last_was_space = true;
            }
            continue;
        }
        if (summa_usfm__is_punct_no_space_before(ch) && out.len > 0u && out.data[out.len - 1u] == ' ') {
            out.len--;
            out.data[out.len] = '\0';
        } else if (summa_usfm__is_punct_no_space_before(ch) && out.len == 0u && ps->blk->span_count > 0u) {
            SummaUsfmSpan* prev = &ps->blk->spans[ps->blk->span_count - 1u];
            if (prev->footnote_idx == 0u && prev->len > 0u && prev->text[prev->len - 1u] == ' ') {
                prev->len--;
                prev->text[prev->len] = '\0';
            }
        }
        summa_usfm__sb_append_ch(&out, ch);
        ps->at_block_start = false;
        ps->last_was_space = false;
    }
    bool ok = true;
    if (out.len > 0u) {
        ok = summa_usfm__blk_add_span(
            ps->blk, ps->v_start, ps->v_end, ps->v_label, summa_usfm__active_style(ps), 0u, out.data, out.len);
    }
    summa_usfm__sb_free(&out);
    return ok;
}

static size_t summa_usfm__read_tag(const char* data, size_t len, size_t pos, char* out, size_t cap, bool* out_close) {
    /* data[pos] == '\\' */
    size_t i = pos + 1u;
    if (i < len && data[i] == '+')
        i++;
    size_t n = 0u;
    while (i < len && isalnum((unsigned char)data[i])) {
        if (n + 1u < cap)
            out[n++] = data[i];
        i++;
    }
    out[n]        = '\0';
    bool is_close = false;
    if (i < len && data[i] == '*') {
        is_close = true;
        i++;
    }
    if (out_close)
        *out_close = is_close;
    return i;
}

static size_t summa_usfm__parse_note(SummaUsfmParser* ps, const char* data, size_t len, size_t pos, bool is_crossref) {
    const char* end_tag = is_crossref ? "\\x*" : "\\f*";
    size_t      i       = pos;
    while (i < len && (data[i] == ' ' || data[i] == '\t'))
        i++;

    /* Optional caller token (+, -, or short symbol) */
    char caller[8] = "";
    if (i < len && data[i] != '\\') {
        size_t cs = i;
        while (i < len && !summa_usfm__is_space_ch(data[i]) && data[i] != '\\')
            i++;
        summa_usfm__copy_trim(caller, sizeof(caller), data + cs, i - cs);
    }

    char            ref[64] = "";
    SummaUsfmStrBuf body    = {0};
    bool            in_ref  = false;
    bool            in_attr = false;
    bool            sp_pend = false;

    while (i < len) {
        if (data[i] == '\\') {
            if (i + 3u <= len && memcmp(data + i, end_tag, 3u) == 0) {
                i += 3u;
                break;
            }
            char tag[16];
            bool is_close = false;
            i             = summa_usfm__read_tag(data, len, i, tag, sizeof(tag), &is_close);
            if (!is_close) {
                if (strcmp(tag, "fr") == 0 || strcmp(tag, "xo") == 0) {
                    in_ref = true;
                } else if (strcmp(tag, "ft") == 0 || strcmp(tag, "fq") == 0 || strcmp(tag, "fqa") == 0 ||
                           strcmp(tag, "fv") == 0 || strcmp(tag, "fk") == 0 || strcmp(tag, "xt") == 0 ||
                           strcmp(tag, "xk") == 0 || strcmp(tag, "xq") == 0) {
                    in_ref = false;
                    if (body.len > 0u)
                        sp_pend = true;
                } else {
                    in_ref = false;
                }
            } else {
                in_attr = false;
            }
            if (i < len && data[i] == ' ')
                i++;
            continue;
        }
        if (data[i] == '|') {
            in_attr = true;
            i++;
            continue;
        }
        if (in_attr) {
            i++;
            continue;
        }
        char ch = data[i++];
        if (ch == '\r')
            continue;
        if (ch == '\n' || ch == '\t' || ch == ' ') {
            if (in_ref) {
                size_t rl = strlen(ref);
                if (rl > 0u && rl + 1u < sizeof(ref) && ref[rl - 1u] != ' ') {
                    ref[rl]      = ' ';
                    ref[rl + 1u] = '\0';
                }
            } else if (body.len > 0u) {
                sp_pend = true;
            }
            continue;
        }
        if (in_ref) {
            size_t rl = strlen(ref);
            if (rl + 1u < sizeof(ref)) {
                ref[rl]      = ch;
                ref[rl + 1u] = '\0';
            }
        } else {
            if (sp_pend && !summa_usfm__is_punct_no_space_before(ch))
                summa_usfm__sb_append_ch(&body, ' ');
            sp_pend = false;
            summa_usfm__sb_append_ch(&body, ch);
        }
    }

    summa_usfm__sb_rtrim(&body);
    if (ps->ch && !summa_usfm__is_skipping(ps)) {
        uint32_t fn_idx =
            summa_usfm__ch_add_footnote(ps->ch, is_crossref, ps->v_start, caller, ref, body.data, body.len);
        if (fn_idx > 0u) {
            if (!ps->blk) {
                ps->blk = summa_usfm__ch_add_block(ps->ch, SUMMA_USFM_BLK_PARA, 0u);
                if (ps->blk) {
                    ps->at_block_start = true;
                    ps->last_was_space = true;
                }
            }
            if (ps->blk) {
                summa_usfm__blk_add_span(ps->blk, ps->v_start, ps->v_end, ps->v_label, 0u, fn_idx, "", 0u);
            }
        }
    }
    summa_usfm__sb_free(&body);
    return i;
}

static size_t summa_usfm__read_to_eol(const char* data, size_t len, size_t pos, size_t* out_end) {
    size_t i = pos;
    while (i < len && data[i] != '\n' && data[i] != '\r')
        i++;
    *out_end = i;
    while (i < len && (data[i] == '\r' || data[i] == '\n'))
        i++;
    return i;
}

static size_t summa_usfm__skip_until_close(const char* data, size_t len, size_t pos, const char* close_tag) {
    size_t tlen = strlen(close_tag);
    size_t i    = pos;
    while (i < len) {
        if (data[i] == '\\' && i + tlen <= len && memcmp(data + i, close_tag, tlen) == 0)
            return i + tlen;
        i++;
    }
    return len;
}

static uint16_t summa_usfm__style_bit_for_tag(const char* tag) {
    if (strcmp(tag, "wj") == 0)
        return SUMMA_USFM_STYLE_WJ;
    if (strcmp(tag, "nd") == 0)
        return SUMMA_USFM_STYLE_ND;
    if (strcmp(tag, "add") == 0)
        return SUMMA_USFM_STYLE_ADD;
    if (strcmp(tag, "qt") == 0)
        return SUMMA_USFM_STYLE_QT;
    if (strcmp(tag, "sc") == 0)
        return SUMMA_USFM_STYLE_SC;
    if (strcmp(tag, "it") == 0 || strcmp(tag, "em") == 0 || strcmp(tag, "qs") == 0 || strcmp(tag, "tl") == 0 ||
        strcmp(tag, "bk") == 0) {
        return SUMMA_USFM_STYLE_ITALIC;
    }
    if (strcmp(tag, "bd") == 0)
        return SUMMA_USFM_STYLE_BOLD;
    if (strcmp(tag, "bdit") == 0)
        return (uint16_t)(SUMMA_USFM_STYLE_BOLD | SUMMA_USFM_STYLE_ITALIC);
    return 0u;
}

static bool summa_usfm__is_para_tag(const char* tag, SummaUsfmBlockKind* out_kind, uint8_t* out_level) {
    if (strcmp(tag, "p") == 0 || strcmp(tag, "m") == 0 || strcmp(tag, "pmo") == 0 || strcmp(tag, "pm") == 0 ||
        strcmp(tag, "pmc") == 0 || strcmp(tag, "pmr") == 0 || strcmp(tag, "nb") == 0 || strcmp(tag, "pc") == 0 ||
        strcmp(tag, "pr") == 0 || strcmp(tag, "cls") == 0 || strcmp(tag, "mi") == 0) {
        *out_kind  = SUMMA_USFM_BLK_PARA;
        *out_level = 0u;
        return true;
    }
    if (strncmp(tag, "pi", 2u) == 0) {
        *out_kind  = SUMMA_USFM_BLK_PARA;
        *out_level = (tag[2] >= '1' && tag[2] <= '4') ? (uint8_t)(tag[2] - '0') : 1u;
        return true;
    }
    if (strcmp(tag, "q") == 0 || strcmp(tag, "q1") == 0) {
        *out_kind  = SUMMA_USFM_BLK_POETRY;
        *out_level = 1u;
        return true;
    }
    if (strcmp(tag, "q2") == 0 || strcmp(tag, "q3") == 0 || strcmp(tag, "q4") == 0) {
        *out_kind  = SUMMA_USFM_BLK_POETRY;
        *out_level = (uint8_t)(tag[1] - '0');
        return true;
    }
    if (strcmp(tag, "qr") == 0 || strcmp(tag, "qc") == 0 || strcmp(tag, "qa") == 0 || strncmp(tag, "qm", 2u) == 0) {
        *out_kind  = SUMMA_USFM_BLK_POETRY;
        *out_level = (tag[1] == 'm' && tag[2] >= '1' && tag[2] <= '3') ? (uint8_t)(tag[2] - '0') : 1u;
        return true;
    }
    if (strncmp(tag, "li", 2u) == 0 && (tag[2] == '\0' || (tag[2] >= '1' && tag[2] <= '4'))) {
        *out_kind  = SUMMA_USFM_BLK_LIST;
        *out_level = (tag[2] >= '1' && tag[2] <= '4') ? (uint8_t)(tag[2] - '0') : 1u;
        return true;
    }
    if (strcmp(tag, "b") == 0) {
        *out_kind  = SUMMA_USFM_BLK_BLANK;
        *out_level = 0u;
        return true;
    }
    if (tag[0] == 's' && (tag[1] == '\0' || (tag[1] >= '1' && tag[1] <= '4'))) {
        *out_kind  = SUMMA_USFM_BLK_SECTION;
        *out_level = (tag[1] >= '1' && tag[1] <= '4') ? (uint8_t)(tag[1] - '0') : 1u;
        return true;
    }
    if (strncmp(tag, "ms", 2u) == 0 && (tag[2] == '\0' || (tag[2] >= '1' && tag[2] <= '3'))) {
        *out_kind  = SUMMA_USFM_BLK_SECTION;
        *out_level = 0u;
        return true;
    }
    if (strcmp(tag, "r") == 0 || strcmp(tag, "sr") == 0 || strcmp(tag, "mr") == 0) {
        *out_kind  = SUMMA_USFM_BLK_REF;
        *out_level = 0u;
        return true;
    }
    if (strcmp(tag, "d") == 0 || strcmp(tag, "sp") == 0) {
        *out_kind  = SUMMA_USFM_BLK_DESC;
        *out_level = 0u;
        return true;
    }
    return false;
}

static bool summa_usfm__is_skipped_para_tag(const char* tag) {
    return strcmp(tag, "rem") == 0 || strcmp(tag, "ide") == 0 || strcmp(tag, "usfm") == 0 || strcmp(tag, "sts") == 0 ||
           strcmp(tag, "ip") == 0 || strcmp(tag, "ipi") == 0 || strcmp(tag, "im") == 0 || strcmp(tag, "imi") == 0 ||
           strcmp(tag, "ipq") == 0 || strcmp(tag, "imq") == 0 || strcmp(tag, "ipr") == 0 || strcmp(tag, "iq") == 0 ||
           strcmp(tag, "iq1") == 0 || strcmp(tag, "iq2") == 0 || strcmp(tag, "ib") == 0 || strcmp(tag, "ili") == 0 ||
           strcmp(tag, "ili1") == 0 || strcmp(tag, "ili2") == 0 || strcmp(tag, "iot") == 0 || strcmp(tag, "io") == 0 ||
           strcmp(tag, "io1") == 0 || strcmp(tag, "io2") == 0 || strcmp(tag, "io3") == 0 || strcmp(tag, "io4") == 0 ||
           strcmp(tag, "iex") == 0 || strcmp(tag, "ie") == 0 || strcmp(tag, "imt") == 0 || strcmp(tag, "imt1") == 0 ||
           strcmp(tag, "imt2") == 0 || strcmp(tag, "is") == 0 || strcmp(tag, "is1") == 0 || strcmp(tag, "is2") == 0 ||
           strcmp(tag, "cl") == 0 || strcmp(tag, "cd") == 0;
}

bool summa_usfm_parse_book(const char* data, size_t len, SummaUsfmBook* out) {
    if (!data || !out)
        return false;
    memset(out, 0, sizeof(*out));

    size_t pos = 0u;
    if (len >= 3u && (uint8_t)data[0] == 0xEFu && (uint8_t)data[1] == 0xBBu && (uint8_t)data[2] == 0xBFu)
        pos = 3u;

    SummaUsfmParser ps = {.book = out, .at_block_start = true, .last_was_space = true};

    while (pos < len) {
        if (data[pos] == '\\') {
            char   tag[16];
            bool   is_close = false;
            size_t next_pos = summa_usfm__read_tag(data, len, pos, tag, sizeof(tag), &is_close);
            pos             = next_pos;

            if (tag[0] == '\0')
                continue;

            if (is_close) {
                /* Pop matching style frame (or top if nested mismatch) */
                for (size_t i = ps.style_depth; i > 0u; --i) {
                    if (strcmp(ps.styles[i - 1u].tag, tag) == 0) {
                        if (ps.styles[i - 1u].is_word)
                            ps.in_word_attrs = false;
                        for (size_t j = i - 1u; j + 1u < ps.style_depth; ++j)
                            ps.styles[j] = ps.styles[j + 1u];
                        ps.style_depth--;
                        break;
                    }
                }
                continue;
            }

            /* Header / identification lines */
            if (strcmp(tag, "id") == 0) {
                size_t eol = pos;
                pos        = summa_usfm__read_to_eol(data, len, pos, &eol);
                size_t s   = next_pos;
                while (s < eol && (data[s] == ' ' || data[s] == '\t'))
                    s++;
                size_t cl = 0u;
                while (s + cl < eol && !summa_usfm__is_space_ch(data[s + cl]) && cl < 3u) {
                    out->code[cl] = (char)toupper((unsigned char)data[s + cl]);
                    cl++;
                }
                out->code[cl] = '\0';
                continue;
            }
            if (strcmp(tag, "h") == 0) {
                size_t eol = pos;
                pos        = summa_usfm__read_to_eol(data, len, pos, &eol);
                summa_usfm__copy_trim(out->header, sizeof(out->header), data + next_pos, eol - next_pos);
                continue;
            }
            if (strcmp(tag, "toc1") == 0) {
                size_t eol = pos;
                pos        = summa_usfm__read_to_eol(data, len, pos, &eol);
                summa_usfm__copy_trim(out->toc1, sizeof(out->toc1), data + next_pos, eol - next_pos);
                continue;
            }
            if (strcmp(tag, "toc2") == 0) {
                size_t eol = pos;
                pos        = summa_usfm__read_to_eol(data, len, pos, &eol);
                summa_usfm__copy_trim(out->toc2, sizeof(out->toc2), data + next_pos, eol - next_pos);
                continue;
            }
            if (strcmp(tag, "toc3") == 0) {
                size_t eol = pos;
                pos        = summa_usfm__read_to_eol(data, len, pos, &eol);
                summa_usfm__copy_trim(out->toc3, sizeof(out->toc3), data + next_pos, eol - next_pos);
                continue;
            }
            if (strcmp(tag, "mt") == 0 || strcmp(tag, "mt1") == 0) {
                size_t eol = pos;
                pos        = summa_usfm__read_to_eol(data, len, pos, &eol);
                summa_usfm__copy_trim(out->main_title, sizeof(out->main_title), data + next_pos, eol - next_pos);
                continue;
            }
            if (strncmp(tag, "mt", 2u) == 0 || strcmp(tag, "mte") == 0 || strncmp(tag, "mte", 3u) == 0) {
                size_t eol = pos;
                pos        = summa_usfm__read_to_eol(data, len, pos, &eol);
                continue;
            }

            /* Chapter */
            if (strcmp(tag, "c") == 0) {
                summa_usfm__trim_block_tail(ps.blk);
                while (pos < len && (data[pos] == ' ' || data[pos] == '\t'))
                    pos++;
                uint32_t cnum = 0u;
                while (pos < len && isdigit((unsigned char)data[pos])) {
                    cnum = cnum * 10u + (uint32_t)(data[pos] - '0');
                    pos++;
                }
                if (cnum > 0u && cnum <= 65535u) {
                    ps.ch              = summa_usfm__book_add_chapter(out, (uint16_t)cnum);
                    ps.blk             = nullptr;
                    ps.v_start         = 0u;
                    ps.v_end           = 0u;
                    ps.v_label[0]      = '\0';
                    ps.skip_block_text = false;
                    ps.style_depth     = 0u;
                    ps.in_word_attrs   = false;
                    ps.at_block_start  = true;
                    ps.last_was_space  = true;
                }
                continue;
            }

            /* Verse */
            if (strcmp(tag, "v") == 0) {
                while (pos < len && (data[pos] == ' ' || data[pos] == '\t'))
                    pos++;
                size_t vs = pos;
                while (pos < len && !summa_usfm__is_space_ch(data[pos]) && data[pos] != '\\')
                    pos++;
                summa_usfm__copy_trim(ps.v_label, sizeof(ps.v_label), data + vs, pos - vs);
                if (pos < len && (data[pos] == ' ' || data[pos] == '\t'))
                    pos++;
                const char* lp  = ps.v_label;
                bool        okv = false;
                uint16_t    v1  = summa_usfm__parse_u16(&lp, &okv);
                uint16_t    v2  = v1;
                if (okv && *lp == '-') {
                    lp++;
                    bool     okv2 = false;
                    uint16_t ve   = summa_usfm__parse_u16(&lp, &okv2);
                    if (okv2 && ve >= v1)
                        v2 = ve;
                }
                if (okv) {
                    ps.v_start = v1;
                    ps.v_end   = v2;
                    if (ps.ch && v2 > ps.ch->max_verse)
                        ps.ch->max_verse = v2;
                }
                ps.skip_block_text = false;
                if (ps.ch && !ps.blk) {
                    ps.blk            = summa_usfm__ch_add_block(ps.ch, SUMMA_USFM_BLK_PARA, 0u);
                    ps.at_block_start = true;
                    ps.last_was_space = true;
                }
                continue;
            }

            /* Footnotes & cross-references */
            if (strcmp(tag, "f") == 0 || strcmp(tag, "fe") == 0) {
                pos = summa_usfm__parse_note(&ps, data, len, pos, false);
                continue;
            }
            if (strcmp(tag, "x") == 0) {
                pos = summa_usfm__parse_note(&ps, data, len, pos, true);
                continue;
            }

            /* Skipped inline paired tags */
            if (strcmp(tag, "fig") == 0) {
                pos = summa_usfm__skip_until_close(data, len, pos, "\\fig*");
                continue;
            }
            if (strcmp(tag, "va") == 0) {
                pos = summa_usfm__skip_until_close(data, len, pos, "\\va*");
                continue;
            }
            if (strcmp(tag, "vp") == 0) {
                pos = summa_usfm__skip_until_close(data, len, pos, "\\vp*");
                continue;
            }
            if (strcmp(tag, "ca") == 0) {
                pos = summa_usfm__skip_until_close(data, len, pos, "\\ca*");
                continue;
            }
            if (strcmp(tag, "cp") == 0) {
                pos = summa_usfm__skip_until_close(data, len, pos, "\\cp*");
                continue;
            }

            /* Skipped intro / remark paragraphs */
            if (summa_usfm__is_skipped_para_tag(tag)) {
                ps.skip_block_text = true;
                size_t eol         = pos;
                pos                = summa_usfm__read_to_eol(data, len, pos, &eol);
                continue;
            }

            /* Structural paragraph / poetry / heading blocks */
            SummaUsfmBlockKind bkind = SUMMA_USFM_BLK_PARA;
            uint8_t            blev  = 0u;
            if (summa_usfm__is_para_tag(tag, &bkind, &blev)) {
                summa_usfm__trim_block_tail(ps.blk);
                ps.skip_block_text = false;
                ps.in_word_attrs   = false;
                ps.style_depth     = 0u;
                if (ps.ch) {
                    ps.blk            = summa_usfm__ch_add_block(ps.ch, bkind, blev);
                    ps.at_block_start = true;
                    ps.last_was_space = true;
                }
                /* Headings reset verse context only if empty; continuation paras preserve current verse */
                if (bkind == SUMMA_USFM_BLK_SECTION || bkind == SUMMA_USFM_BLK_REF || bkind == SUMMA_USFM_BLK_DESC) {
                    ps.v_start    = 0u;
                    ps.v_end      = 0u;
                    ps.v_label[0] = '\0';
                }
                if (pos < len && (data[pos] == ' ' || data[pos] == '\t'))
                    pos++;
                continue;
            }

            /* Inline word / character style markers */
            if (strcmp(tag, "w") == 0) {
                if (ps.style_depth < (sizeof(ps.styles) / sizeof(ps.styles[0]))) {
                    SummaUsfmStyleFrame* fr = &ps.styles[ps.style_depth++];
                    memset(fr, 0, sizeof(*fr));
                    memcpy(fr->tag, "w", 2u);
                    fr->is_word = true;
                }
                if (pos < len && data[pos] == ' ')
                    pos++;
                continue;
            }
            uint16_t sbit = summa_usfm__style_bit_for_tag(tag);
            if (sbit != 0u) {
                if (ps.style_depth < (sizeof(ps.styles) / sizeof(ps.styles[0]))) {
                    SummaUsfmStyleFrame* fr = &ps.styles[ps.style_depth++];
                    memset(fr, 0, sizeof(*fr));
                    summa_usfm__copy_trim(fr->tag, sizeof(fr->tag), tag, strlen(tag));
                    fr->style_bit = sbit;
                }
                if (pos < len && data[pos] == ' ')
                    pos++;
                continue;
            }

            /* Unknown transparent inline tag — consume optional single space */
            if (pos < len && data[pos] == ' ')
                pos++;
            continue;
        }

        if (data[pos] == '|' && ps.style_depth > 0u && ps.styles[ps.style_depth - 1u].is_word) {
            ps.in_word_attrs = true;
            pos++;
            continue;
        }

        /* Plain text run up to next '\\' or '|' inside \w */
        size_t start = pos;
        while (pos < len && data[pos] != '\\') {
            if (data[pos] == '|' && ps.style_depth > 0u && ps.styles[ps.style_depth - 1u].is_word)
                break;
            pos++;
        }
        if (pos > start)
            summa_usfm__emit_text(&ps, data + start, pos - start);
    }

    summa_usfm__trim_block_tail(ps.blk);

    /* Ensure metadata header fallback from canonical table */
    if (!out->header[0] && out->code[0]) {
        const SummaUsfmBookMeta* m = summa_usfm_book_meta(out->code);
        if (m)
            summa_usfm__copy_trim(out->header, sizeof(out->header), m->name, strlen(m->name));
    }
    return true;
}

/* ── Formatting & Bible Collection API ────────────────────────────────────── */

bool summa_usfm_format_verse_text(const SummaUsfmChapter* ch,
                                  uint16_t                verse_start,
                                  uint16_t                verse_end,
                                  bool                    include_verse_nums,
                                  char**                  out_text,
                                  size_t*                 out_len) {
    if (!ch || !out_text || verse_start == 0u)
        return false;
    if (verse_end < verse_start)
        verse_end = verse_start;

    SummaUsfmStrBuf sb       = {0};
    uint16_t        last_v   = 0u;
    bool            need_sep = false;

    for (size_t bi = 0u; bi < ch->block_count; ++bi) {
        const SummaUsfmBlock* blk = &ch->blocks[bi];
        if (blk->kind == SUMMA_USFM_BLK_SECTION || blk->kind == SUMMA_USFM_BLK_REF ||
            blk->kind == SUMMA_USFM_BLK_DESC || blk->kind == SUMMA_USFM_BLK_BLANK) {
            continue;
        }
        bool blk_wrote = false;
        for (size_t si = 0u; si < blk->span_count; ++si) {
            const SummaUsfmSpan* sp = &blk->spans[si];
            if (sp->footnote_idx != 0u || sp->len == 0u)
                continue;
            if (sp->verse_end < verse_start || sp->verse_start > verse_end)
                continue;
            if (need_sep && sb.len > 0u && sb.data[sb.len - 1u] != ' ') {
                summa_usfm__sb_append_ch(&sb, ' ');
            }
            need_sep = false;
            if (include_verse_nums && sp->verse_start != last_v) {
                char num[24];
                snprintf(num, sizeof(num), "%u ", (unsigned)sp->verse_start);
                summa_usfm__sb_append_cstr(&sb, num);
                last_v = sp->verse_start;
            }
            summa_usfm__sb_append_n(&sb, sp->text, sp->len);
            blk_wrote = true;
        }
        if (blk_wrote)
            need_sep = true;
    }

    summa_usfm__sb_rtrim(&sb);
    if (!sb.data) {
        sb.data = summa_usfm__strdup_n("", 0u);
        if (!sb.data)
            return false;
    }
    *out_text = sb.data;
    if (out_len)
        *out_len = sb.len;
    return true;
}

void summa_usfm_bible_init(SummaUsfmBible* bible) {
    if (bible)
        memset(bible, 0, sizeof(*bible));
}

void summa_usfm_bible_free(SummaUsfmBible* bible) {
    if (!bible)
        return;
    for (size_t i = 0u; i < bible->book_count; ++i)
        summa_usfm_book_free(&bible->books[i]);
    free(bible->books);
    memset(bible, 0, sizeof(*bible));
}

static void summa_usfm__refresh_lxx_flag(SummaUsfmBible* bible) {
    const SummaUsfmBook* psa = summa_usfm_bible_find_book(bible, "PSA");
    if (psa && psa->chapter_count >= 151u) {
        bible->is_lxx = true;
        return;
    }
    const SummaUsfmBook* ezr = summa_usfm_bible_find_book(bible, "EZR");
    const SummaUsfmBook* neh = summa_usfm_bible_find_book(bible, "NEH");
    if (ezr && !neh && ezr->chapter_count >= 23u)
        bible->is_lxx = true;
}

bool summa_usfm_bible_add_book(SummaUsfmBible* bible, SummaUsfmBook* book_move) {
    if (!bible || !book_move)
        return false;
    if (bible->book_count >= bible->book_cap) {
        size_t         next  = bible->book_cap ? bible->book_cap * 2u : 16u;
        SummaUsfmBook* grown = realloc(bible->books, next * sizeof(SummaUsfmBook));
        if (!grown)
            return false;
        bible->books    = grown;
        bible->book_cap = next;
    }
    bible->books[bible->book_count++] = *book_move;
    memset(book_move, 0, sizeof(*book_move));
    summa_usfm__refresh_lxx_flag(bible);
    return true;
}

static int summa_usfm__cmp_book(const void* a, const void* b) {
    const SummaUsfmBook*     ba = (const SummaUsfmBook*)a;
    const SummaUsfmBook*     bb = (const SummaUsfmBook*)b;
    const SummaUsfmBookMeta* ma = summa_usfm_book_meta(ba->code);
    const SummaUsfmBookMeta* mb = summa_usfm_book_meta(bb->code);
    int                      oa = ma ? (int)ma->order : 255;
    int                      ob = mb ? (int)mb->order : 255;
    if (oa != ob)
        return oa - ob;
    return strcmp(ba->code, bb->code);
}

void summa_usfm_bible_sort_canonical(SummaUsfmBible* bible) {
    if (!bible || bible->book_count < 2u)
        return;
    qsort(bible->books, bible->book_count, sizeof(SummaUsfmBook), summa_usfm__cmp_book);
}

const SummaUsfmBook* summa_usfm_bible_find_book(const SummaUsfmBible* bible, const char* code_or_name) {
    if (!bible || !code_or_name || !code_or_name[0])
        return nullptr;
    const char* code = summa_usfm_resolve_book_code(code_or_name);
    for (size_t i = 0u; i < bible->book_count; ++i) {
        if (summa_usfm__streq_ci(bible->books[i].code, code_or_name) ||
            (code && summa_usfm__streq_ci(bible->books[i].code, code))) {
            return &bible->books[i];
        }
    }
    return nullptr;
}

static const char* summa_usfm__strstr_ci(const char* hay, const char* needle, size_t nlen) {
    if (!hay || !needle || nlen == 0u)
        return nullptr;
    for (const char* p = hay; *p; ++p) {
        size_t k = 0u;
        while (k < nlen && p[k] && tolower((unsigned char)p[k]) == tolower((unsigned char)needle[k]))
            k++;
        if (k == nlen)
            return p;
    }
    return nullptr;
}

bool summa_usfm_bible_search(const SummaUsfmBible* bible,
                             const char*           query,
                             size_t                max_hits,
                             SummaUsfmSearchHit**  out_hits,
                             size_t*               out_count) {
    if (!bible || !query || !query[0] || !out_hits || !out_count)
        return false;
    *out_hits  = nullptr;
    *out_count = 0u;
    if (max_hits == 0u)
        max_hits = 500u;

    size_t              qlen  = strlen(query);
    SummaUsfmSearchHit* hits  = nullptr;
    size_t              count = 0u;
    size_t              cap   = 0u;

    for (size_t bi = 0u; bi < bible->book_count && count < max_hits; ++bi) {
        const SummaUsfmBook* bk = &bible->books[bi];
        for (size_t ci = 0u; ci < bk->chapter_count && count < max_hits; ++ci) {
            const SummaUsfmChapter* ch = &bk->chapters[ci];
            for (uint16_t v = 1u; v <= ch->max_verse && count < max_hits; ++v) {
                char*  vtxt = nullptr;
                size_t vlen = 0u;
                if (!summa_usfm_format_verse_text(ch, v, v, false, &vtxt, &vlen))
                    continue;
                if (vlen > 0u && summa_usfm__strstr_ci(vtxt, query, qlen) != nullptr) {
                    if (count >= cap) {
                        size_t              next  = cap ? cap * 2u : 32u;
                        SummaUsfmSearchHit* grown = realloc(hits, next * sizeof(SummaUsfmSearchHit));
                        if (!grown) {
                            free(vtxt);
                            free(hits);
                            return false;
                        }
                        hits = grown;
                        cap  = next;
                    }
                    SummaUsfmSearchHit* h = &hits[count++];
                    memset(h, 0, sizeof(*h));
                    memcpy(h->book_code, bk->code, 4u);
                    h->chapter = ch->number;
                    h->verse   = v;
                    summa_usfm__copy_trim(h->snippet, sizeof(h->snippet), vtxt, vlen);
                }
                free(vtxt);
            }
        }
    }

    *out_hits  = hits;
    *out_count = count;
    return true;
}

/* ── VPL Input & USFM Serialization ───────────────────────────────────────── */

bool summa_usfm_from_vpl(const char* vpl_text, size_t len, SummaUsfmBible* out_bible) {
    if (!vpl_text || !out_bible)
        return false;
    summa_usfm_bible_init(out_bible);

    size_t pos = 0u;
    if (len >= 3u && (uint8_t)vpl_text[0] == 0xEFu && (uint8_t)vpl_text[1] == 0xBBu && (uint8_t)vpl_text[2] == 0xBFu)
        pos = 3u;

    while (pos < len) {
        size_t eol      = pos;
        size_t next_pos = summa_usfm__read_to_eol(vpl_text, len, pos, &eol);
        size_t a        = pos;
        pos             = next_pos;
        while (a < eol && (vpl_text[a] == ' ' || vpl_text[a] == '\t'))
            a++;
        if (a >= eol || vpl_text[a] == '#')
            continue;

        /* Token 1: book code/abbreviation */
        size_t bs = a;
        while (a < eol && vpl_text[a] != ' ' && vpl_text[a] != '\t')
            a++;
        char tok_book[32];
        summa_usfm__copy_trim(tok_book, sizeof(tok_book), vpl_text + bs, a - bs);
        const char* code = summa_usfm_resolve_book_code(tok_book);
        if (!code)
            continue;

        while (a < eol && (vpl_text[a] == ' ' || vpl_text[a] == '\t'))
            a++;
        if (a >= eol)
            continue;

        /* Either "CH:V text" or "CH\tV\ttext" */
        uint16_t ch_num = 0u;
        uint16_t v_num  = 0u;
        size_t   rs     = a;
        while (a < eol && vpl_text[a] != ' ' && vpl_text[a] != '\t')
            a++;
        char ref_tok[32];
        summa_usfm__copy_trim(ref_tok, sizeof(ref_tok), vpl_text + rs, a - rs);
        const char* rp  = ref_tok;
        bool        okc = false;
        ch_num          = summa_usfm__parse_u16(&rp, &okc);
        if (!okc || ch_num == 0u)
            continue;
        if (*rp == ':') {
            rp++;
            bool okv = false;
            v_num    = summa_usfm__parse_u16(&rp, &okv);
            if (!okv || v_num == 0u)
                continue;
        } else {
            while (a < eol && (vpl_text[a] == ' ' || vpl_text[a] == '\t'))
                a++;
            size_t vs = a;
            while (a < eol && vpl_text[a] != ' ' && vpl_text[a] != '\t')
                a++;
            char vtok[16];
            summa_usfm__copy_trim(vtok, sizeof(vtok), vpl_text + vs, a - vs);
            const char* vp  = vtok;
            bool        okv = false;
            v_num           = summa_usfm__parse_u16(&vp, &okv);
            if (!okv || v_num == 0u)
                continue;
        }

        while (a < eol && (vpl_text[a] == ' ' || vpl_text[a] == '\t'))
            a++;
        if (a >= eol)
            continue;

        SummaUsfmBook* bk = nullptr;
        for (size_t i = 0u; i < out_bible->book_count; ++i) {
            if (strcmp(out_bible->books[i].code, code) == 0) {
                bk = &out_bible->books[i];
                break;
            }
        }
        if (!bk) {
            SummaUsfmBook nb;
            memset(&nb, 0, sizeof(nb));
            memcpy(nb.code, code, 4u);
            const SummaUsfmBookMeta* meta = summa_usfm_book_meta(code);
            if (meta) {
                summa_usfm__copy_trim(nb.header, sizeof(nb.header), meta->name, strlen(meta->name));
                summa_usfm__copy_trim(nb.main_title, sizeof(nb.main_title), meta->name, strlen(meta->name));
            }
            if (!summa_usfm_bible_add_book(out_bible, &nb)) {
                summa_usfm_book_free(&nb);
                summa_usfm_bible_free(out_bible);
                return false;
            }
            bk = &out_bible->books[out_bible->book_count - 1u];
        }

        SummaUsfmChapter* ch = summa_usfm__book_add_chapter(bk, ch_num);
        if (!ch) {
            summa_usfm_bible_free(out_bible);
            return false;
        }
        if (v_num > ch->max_verse)
            ch->max_verse = v_num;
        SummaUsfmBlock* blk = ch->block_count > 0u ? &ch->blocks[ch->block_count - 1u]
                                                   : summa_usfm__ch_add_block(ch, SUMMA_USFM_BLK_PARA, 0u);
        if (!blk) {
            summa_usfm_bible_free(out_bible);
            return false;
        }
        char vlabel[16];
        snprintf(vlabel, sizeof(vlabel), "%u", (unsigned)v_num);
        char*  trimmed = nullptr;
        size_t tlen    = eol - a;
        while (tlen > 0u && (vpl_text[a + tlen - 1u] == ' ' || vpl_text[a + tlen - 1u] == '\t' ||
                             vpl_text[a + tlen - 1u] == '\r')) {
            tlen--;
        }
        trimmed = summa_usfm__strdup_n(vpl_text + a, tlen);
        if (!trimmed) {
            summa_usfm_bible_free(out_bible);
            return false;
        }
        summa_usfm__blk_add_span(blk, v_num, v_num, vlabel, 0u, 0u, trimmed, tlen);
        free(trimmed);
    }

    summa_usfm__refresh_lxx_flag(out_bible);
    summa_usfm_bible_sort_canonical(out_bible);
    return out_bible->book_count > 0u;
}

bool summa_usfm_book_to_usfm(const SummaUsfmBook* book, char** out_usfm, size_t* out_len) {
    if (!book || !out_usfm)
        return false;
    SummaUsfmStrBuf sb = {0};
    summa_usfm__sb_append_cstr(&sb, "\\id ");
    summa_usfm__sb_append_cstr(&sb, book->code[0] ? book->code : "UNK");
    if (book->header[0]) {
        summa_usfm__sb_append_cstr(&sb, " ");
        summa_usfm__sb_append_cstr(&sb, book->header);
    }
    summa_usfm__sb_append_ch(&sb, '\n');
    if (book->header[0]) {
        summa_usfm__sb_append_cstr(&sb, "\\h ");
        summa_usfm__sb_append_cstr(&sb, book->header);
        summa_usfm__sb_append_ch(&sb, '\n');
    }
    if (book->main_title[0]) {
        summa_usfm__sb_append_cstr(&sb, "\\mt1 ");
        summa_usfm__sb_append_cstr(&sb, book->main_title);
        summa_usfm__sb_append_ch(&sb, '\n');
    }

    for (size_t ci = 0u; ci < book->chapter_count; ++ci) {
        const SummaUsfmChapter* ch = &book->chapters[ci];
        char                    cbuf[32];
        snprintf(cbuf, sizeof(cbuf), "\\c %u\n", (unsigned)ch->number);
        summa_usfm__sb_append_cstr(&sb, cbuf);
        uint16_t last_v = 0u;
        for (size_t bi = 0u; bi < ch->block_count; ++bi) {
            const SummaUsfmBlock* blk = &ch->blocks[bi];
            switch (blk->kind) {
            case SUMMA_USFM_BLK_SECTION:
                summa_usfm__sb_append_cstr(&sb, "\\s1 ");
                break;
            case SUMMA_USFM_BLK_REF:
                summa_usfm__sb_append_cstr(&sb, "\\r ");
                break;
            case SUMMA_USFM_BLK_DESC:
                summa_usfm__sb_append_cstr(&sb, "\\d ");
                break;
            case SUMMA_USFM_BLK_POETRY: {
                char qbuf[16];
                snprintf(qbuf, sizeof(qbuf), "\\q%u\n", (unsigned)(blk->level ? blk->level : 1u));
                summa_usfm__sb_append_cstr(&sb, qbuf);
                break;
            }
            case SUMMA_USFM_BLK_LIST:
                summa_usfm__sb_append_cstr(&sb, "\\li1\n");
                break;
            case SUMMA_USFM_BLK_BLANK:
                summa_usfm__sb_append_cstr(&sb, "\\b\n");
                continue;
            case SUMMA_USFM_BLK_PARA:
            default:
                summa_usfm__sb_append_cstr(&sb, "\\p\n");
                break;
            }
            for (size_t si = 0u; si < blk->span_count; ++si) {
                const SummaUsfmSpan* sp = &blk->spans[si];
                if (sp->footnote_idx > 0u && sp->footnote_idx <= ch->footnote_count) {
                    const SummaUsfmFootnote* fn = &ch->footnotes[sp->footnote_idx - 1u];
                    summa_usfm__sb_append_cstr(&sb, fn->is_crossref ? "\\x + " : "\\f + ");
                    if (fn->ref[0]) {
                        summa_usfm__sb_append_cstr(&sb, fn->is_crossref ? "\\xo " : "\\fr ");
                        summa_usfm__sb_append_cstr(&sb, fn->ref);
                        summa_usfm__sb_append_ch(&sb, ' ');
                    }
                    summa_usfm__sb_append_cstr(&sb, fn->is_crossref ? "\\xt " : "\\ft ");
                    if (fn->text)
                        summa_usfm__sb_append_n(&sb, fn->text, fn->len);
                    summa_usfm__sb_append_cstr(&sb, fn->is_crossref ? "\\x*" : "\\f*");
                    continue;
                }
                if (sp->verse_start > 0u && sp->verse_start != last_v && blk->kind != SUMMA_USFM_BLK_SECTION &&
                    blk->kind != SUMMA_USFM_BLK_REF && blk->kind != SUMMA_USFM_BLK_DESC) {
                    if (last_v > 0u)
                        summa_usfm__sb_append_ch(&sb, '\n');
                    summa_usfm__sb_append_cstr(&sb, "\\v ");
                    if (sp->verse_label[0]) {
                        summa_usfm__sb_append_cstr(&sb, sp->verse_label);
                    } else {
                        char vbuf[16];
                        snprintf(vbuf, sizeof(vbuf), "%u", (unsigned)sp->verse_start);
                        summa_usfm__sb_append_cstr(&sb, vbuf);
                    }
                    summa_usfm__sb_append_ch(&sb, ' ');
                    last_v = sp->verse_start;
                }
                if (sp->style & SUMMA_USFM_STYLE_WJ)
                    summa_usfm__sb_append_cstr(&sb, "\\wj ");
                if (sp->style & SUMMA_USFM_STYLE_ND)
                    summa_usfm__sb_append_cstr(&sb, "\\nd ");
                if (sp->style & SUMMA_USFM_STYLE_ADD)
                    summa_usfm__sb_append_cstr(&sb, "\\add ");
                if (sp->text && sp->len > 0u)
                    summa_usfm__sb_append_n(&sb, sp->text, sp->len);
                if (sp->style & SUMMA_USFM_STYLE_ADD)
                    summa_usfm__sb_append_cstr(&sb, "\\add*");
                if (sp->style & SUMMA_USFM_STYLE_ND)
                    summa_usfm__sb_append_cstr(&sb, "\\nd*");
                if (sp->style & SUMMA_USFM_STYLE_WJ)
                    summa_usfm__sb_append_cstr(&sb, "\\wj*");
            }
            summa_usfm__sb_append_ch(&sb, '\n');
        }
    }

    if (!sb.data)
        return false;
    *out_usfm = sb.data;
    if (out_len)
        *out_len = sb.len;
    return true;
}

#endif /* SUMMA_USFM_IMPLEMENTATION_ONCE */
#endif /* SUMMA_USFM_IMPLEMENTATION */
