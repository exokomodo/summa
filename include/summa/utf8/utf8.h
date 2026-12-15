#ifndef SUMMA_UTF8_H
#define SUMMA_UTF8_H

/*
 * summa/utf8/utf8.h — Strict RFC 3629 UTF-8 codec, cursors, UTF-16 conversion, and display width.
 * Single-file STB-style C23 library. No external dependencies.
 * Define SUMMA_UTF8_IMPLEMENTATION in exactly one translation unit before
 * including this header.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ── Constants ──────────────────────────────────────────────────────────── */

#define SUMMA_UTF8_MAX_BYTES 4u
#define SUMMA_UTF8_MAX_CODEPOINT 0x10FFFFu
#define SUMMA_UTF8_REPLACEMENT_CHAR 0xFFFDu

/* ── Scalar & Encoding API ──────────────────────────────────────────────── */

/* Returns true if `cp` is a valid Unicode scalar value (U+0000..U+10FFFF excluding U+D800..U+DFFF). */
bool summa_utf8_is_valid_codepoint(uint32_t cp);

/* Returns the UTF-8 byte length (1..4) for a valid scalar value, or 0 for surrogates / > U+10FFFF. */
size_t summa_utf8_codepoint_len(uint32_t cp);

/* Encodes `cp` into `out[0..n-1]` and returns `n` (1..4), or 0 if `out` is null or `cp` is invalid. */
size_t summa_utf8_encode(uint32_t cp, char out[4]);

/* ── RFC 3629 Validation & Codepoint Cursors ────────────────────────────── */

/* Strictly validates `bytes[0..len)` against RFC 3629.
 * When `out_err_offset` is non-null, writes `len` on success or the byte offset of the first
 * ill-formed/truncated sequence on failure. */
bool summa_utf8_validate(const char* bytes, size_t len, size_t* out_err_offset);

/* Strictly decodes one codepoint at `*io_offset` within `bytes[0..len)`.
 * On success, writes `*out_cp` (if non-null), advances `*io_offset`, and returns true.
 * On end-of-input, null input, or invalid/truncated bytes, leaves `*io_offset` unchanged,
 * sets `*out_cp` to 0 (if non-null), and returns false. */
bool summa_utf8_decode(const char* bytes, size_t len, size_t* io_offset, uint32_t* out_cp);

/* Decodes one codepoint at `*io_offset` within `bytes[0..len)`, substituting U+FFFD for any
 * ill-formed sequence and advancing `*io_offset` by the Unicode maximal subpart length (1..3 bytes).
 * Returns false only at end-of-input or invalid arguments (`!io_offset`, or `!bytes && len > 0`). */
bool summa_utf8_decode_lossy(const char* bytes, size_t len, size_t* io_offset, uint32_t* out_cp);

/* Strictly decodes the codepoint immediately preceding `*io_offset` (0 < *io_offset).
 * On success, moves `*io_offset` back to the start of that codepoint, writes `*out_cp`
 * (if non-null), and returns true. On failure, leaves `*io_offset` unchanged and sets `*out_cp` to 0. */
bool summa_utf8_decode_prev(const char* bytes, size_t* io_offset, uint32_t* out_cp);

/* Counts codepoints in `bytes[0..len)`. If `out_valid` is non-null, sets it to true on valid
 * RFC 3629 input and false on error (returning 0 on error). */
size_t summa_utf8_count(const char* bytes, size_t len, bool* out_valid);

/* Finds the starting byte offset of the `cp_index`-th codepoint (0-based) in `bytes[0..len)`.
 * Sets `*out_found` (if non-null) to true when found, or false (returning 0) on invalid UTF-8
 * or when `cp_index` is out of range. */
size_t summa_utf8_byte_offset_of_cp(const char* bytes, size_t len, size_t cp_index, bool* out_found);

/* ── UTF-16 Conversion ──────────────────────────────────────────────────── */

/* Computes the number of UTF-16 code units (excluding NUL terminator) needed for valid `utf8[0..len)`. */
bool summa_utf8_to_utf16_len(const char* utf8, size_t len, size_t* out_units);

/* Converts valid `utf8[0..len)` to a heap-allocated, NUL-terminated UTF-16 buffer (free with
 * `summa_utf8_free_buf`). Sets `*out_units` (excluding NUL) if non-null. Returns nullptr on
 * invalid UTF-8 or allocation failure. */
uint16_t* summa_utf8_to_utf16(const char* utf8, size_t len, size_t* out_units);

/* Computes the number of UTF-8 bytes (excluding NUL terminator) needed for valid `utf16[0..units)`. */
bool summa_utf8_from_utf16_len(const uint16_t* utf16, size_t units, size_t* out_bytes);

/* Converts valid `utf16[0..units)` (strictly rejecting lone surrogates) to a heap-allocated,
 * NUL-terminated UTF-8 buffer (free with `summa_utf8_free_buf`). Sets `*out_bytes` (excluding NUL)
 * if non-null. Returns nullptr on invalid UTF-16 or allocation failure. */
char* summa_utf8_from_utf16(const uint16_t* utf16, size_t units, size_t* out_bytes);

/* Releases a buffer returned by `summa_utf8_to_utf16` or `summa_utf8_from_utf16`. */
void summa_utf8_free_buf(void* p);

/* ── Display Width ──────────────────────────────────────────────────────── */

/* Returns terminal column width of scalar `cp`:
 *   -1 for C0/DEL/C1 control characters and invalid codepoints (surrogates / > U+10FFFF),
 *    0 for combining and zero-width format characters,
 *    2 for East Asian Wide / Fullwidth / Hangul / Emoji blocks,
 *    1 otherwise. */
int summa_utf8_char_width(uint32_t cp);

/* Computes total terminal display width of `bytes[0..len)` lossily:
 * ill-formed maximal subparts decode as U+FFFD (width 1), zero-width marks contribute 0,
 * and control characters (width -1) contribute 0. Returns 0 if `!bytes && len > 0`. */
size_t summa_utf8_display_width(const char* bytes, size_t len);

/* Strictly computes terminal display width of `bytes[0..len)`.
 * Sets `*out_width` (if non-null) and returns true on valid UTF-8 with no control characters.
 * Returns false and sets `*out_width` to 0 on invalid arguments, ill-formed UTF-8, or any control
 * character (`summa_utf8_char_width(cp) < 0`). */
bool summa_utf8_display_width_strict(const char* bytes, size_t len, size_t* out_width);

#endif /* SUMMA_UTF8_H */

/* ── Implementation ─────────────────────────────────────────────────────── */

#ifdef SUMMA_UTF8_IMPLEMENTATION
#ifndef SUMMA_UTF8_IMPLEMENTATION_ONCE
#define SUMMA_UTF8_IMPLEMENTATION_ONCE

#include <stdlib.h>
#include <string.h>

typedef struct {
    uint32_t first;
    uint32_t last;
} SummaUtf8Range;

static const SummaUtf8Range summa_utf8__zero_width_ranges[] = {
    {0x00300u, 0x0036Fu}, /* Combining Diacritical Marks */
    {0x00483u, 0x00489u}, /* Cyrillic combining marks */
    {0x00591u, 0x005BDu}, /* Hebrew accents/points */
    {0x005BFu, 0x005BFu}, /* Hebrew Rafe */
    {0x005C1u, 0x005C2u}, /* Hebrew Shin/Sin dot */
    {0x005C4u, 0x005C5u}, /* Hebrew Upper/Lower dot */
    {0x005C7u, 0x005C7u}, /* Hebrew Qamats Qatan */
    {0x00610u, 0x0061Au}, /* Arabic honorifics */
    {0x0061Cu, 0x0061Cu}, /* Arabic Letter Mark */
    {0x0064Bu, 0x0065Fu}, /* Arabic tashkeel */
    {0x00670u, 0x00670u}, /* Arabic Superscript Alef */
    {0x006D6u, 0x006DCu}, /* Arabic Koranic marks */
    {0x006DFu, 0x006E4u}, /* Arabic small marks */
    {0x006E7u, 0x006E8u}, /* Arabic small marks */
    {0x006EAu, 0x006EDu}, /* Arabic empty centre / small marks */
    {0x00711u, 0x00711u}, /* Syriac Superscript Alaph */
    {0x00730u, 0x0074Au}, /* Syriac vowel marks */
    {0x007A6u, 0x007B0u}, /* Thaana combining marks */
    {0x007EBu, 0x007F3u}, /* NKo combining marks */
    {0x007FDu, 0x007FDu}, /* NKo Dantayalan */
    {0x00816u, 0x00819u}, /* Samaritan marks */
    {0x0081Bu, 0x00823u}, /* Samaritan marks */
    {0x00825u, 0x00827u}, /* Samaritan marks */
    {0x00829u, 0x0082Du}, /* Samaritan marks */
    {0x00859u, 0x0085Bu}, /* Mandaic marks */
    {0x008D3u, 0x008E1u}, /* Arabic Extended-A marks */
    {0x008E3u, 0x00902u}, /* Arabic Extended-A / Devanagari Anusvara */
    {0x0093Au, 0x0093Au}, /* Devanagari Vowel Sign Oe */
    {0x0093Cu, 0x0093Cu}, /* Devanagari Sign Nukta */
    {0x00941u, 0x00948u}, /* Devanagari vowel signs */
    {0x0094Du, 0x0094Du}, /* Devanagari Sign Virama */
    {0x00951u, 0x00957u}, /* Devanagari stress/vowel signs */
    {0x00962u, 0x00963u}, /* Devanagari vocalic signs */
    {0x01160u, 0x011FFu}, /* Hangul Jamo medial vowels & trailing consonants */
    {0x01AB0u, 0x01AFFu}, /* Combining Diacritical Marks Extended */
    {0x01DC0u, 0x01DFFu}, /* Combining Diacritical Marks Supplement */
    {0x0200Bu, 0x0200Fu}, /* Zero-width spaces/joiners & bidi marks */
    {0x0202Au, 0x0202Eu}, /* Bidi embeddings & overrides */
    {0x02060u, 0x0206Fu}, /* Word Joiner & invisible format chars */
    {0x020D0u, 0x020FFu}, /* Combining Diacritical Marks for Symbols */
    {0x0302Au, 0x0302Du}, /* Ideographic tone marks */
    {0x03099u, 0x0309Au}, /* Combining Katakana-Hiragana voiced sound marks */
    {0x0FE00u, 0x0FE0Fu}, /* Variation Selectors 1..16 */
    {0x0FE20u, 0x0FE2Fu}, /* Combining Half Marks */
    {0x0FEFFu, 0x0FEFFu}, /* Zero Width No-Break Space */
    {0xE0100u, 0xE01EFu}, /* Variation Selectors Supplement */
};

static const SummaUtf8Range summa_utf8__wide_ranges[] = {
    {0x01100u, 0x0115Fu}, /* Hangul Jamo initial consonants */
    {0x0231Au, 0x0231Bu}, /* Watch, Hourglass */
    {0x02329u, 0x0232Au}, /* Left/Right-Pointing Angle Bracket */
    {0x023E9u, 0x023ECu}, /* Fast-forward/Rewind/Up/Down triangles */
    {0x023F0u, 0x023F0u}, /* Alarm Clock */
    {0x023F3u, 0x023F3u}, /* Hourglass with Flowing Sand */
    {0x025FDu, 0x025FEu}, /* White/Black Medium Small Square */
    {0x02614u, 0x02615u}, /* Umbrella with Rain Drops, Hot Beverage */
    {0x02648u, 0x02653u}, /* Zodiac signs */
    {0x0267Fu, 0x0267Fu}, /* Wheelchair Symbol */
    {0x02693u, 0x02693u}, /* Anchor */
    {0x026A1u, 0x026A1u}, /* High Voltage */
    {0x026AAu, 0x026ABu}, /* Medium White/Black Circle */
    {0x026BDu, 0x026BEu}, /* Soccer Ball, Baseball */
    {0x026C4u, 0x026C5u}, /* Snowman Without Snow, Sun Behind Cloud */
    {0x026CEu, 0x026CEu}, /* Ophiuchus */
    {0x026D4u, 0x026D4u}, /* No Entry */
    {0x026EAu, 0x026EAu}, /* Church */
    {0x026F2u, 0x026F3u}, /* Fountain, Flag in Hole */
    {0x026F5u, 0x026F5u}, /* Sailboat */
    {0x026FAu, 0x026FAu}, /* Tent */
    {0x026FDu, 0x026FDu}, /* Fuel Pump */
    {0x02705u, 0x02705u}, /* White Heavy Check Mark */
    {0x0270Au, 0x0270Bu}, /* Raised Fist, Raised Hand */
    {0x02728u, 0x02728u}, /* Sparkles */
    {0x0274Cu, 0x0274Cu}, /* Cross Mark */
    {0x0274Eu, 0x0274Eu}, /* Negative Squared Cross Mark */
    {0x02753u, 0x02755u}, /* Question/Exclamation Ornaments */
    {0x02757u, 0x02757u}, /* Heavy Exclamation Mark Symbol */
    {0x02795u, 0x02797u}, /* Heavy Plus/Minus/Division */
    {0x027B0u, 0x027B0u}, /* Curly Loop */
    {0x027BFu, 0x027BFu}, /* Double Curly Loop */
    {0x02B1Bu, 0x02B1Cu}, /* Black/White Large Square */
    {0x02B50u, 0x02B50u}, /* White Medium Star */
    {0x02B55u, 0x02B55u}, /* Heavy Large Circle */
    {0x02E80u, 0x03029u}, /* CJK Radicals .. Hangzhou Numerals */
    {0x0302Eu, 0x0303Eu}, /* Hangul tone marks .. Ideographic Variation Indicator */
    {0x03040u, 0x03098u}, /* Hiragana */
    {0x0309Bu, 0x03247u}, /* Katakana-Hiragana voiced marks .. Enclosed CJK */
    {0x03250u, 0x04DBFu}, /* Enclosed CJK .. CJK Unified Ideographs Ext A */
    {0x04E00u, 0x0A4CFu}, /* CJK Unified Ideographs .. Yi Radicals */
    {0x0A960u, 0x0A97Fu}, /* Hangul Jamo Extended-A */
    {0x0AC00u, 0x0D7A3u}, /* Hangul Syllables */
    {0x0F900u, 0x0FAFFu}, /* CJK Compatibility Ideographs */
    {0x0FE10u, 0x0FE19u}, /* Vertical Forms */
    {0x0FE30u, 0x0FE6Fu}, /* CJK Compatibility Forms .. Small Form Variants */
    {0x0FF01u, 0x0FF60u}, /* Fullwidth ASCII Variants */
    {0x0FFE0u, 0x0FFE6u}, /* Fullwidth Symbol Variants */
    {0x16FE0u, 0x16FE4u}, /* Ideographic Symbols and Punctuation */
    {0x17000u, 0x187F7u}, /* Tangut */
    {0x18800u, 0x18CD5u}, /* Tangut Components & Khitan Small Script */
    {0x1B000u, 0x1B2FFu}, /* Kana Supplement, Kana Extended-A, Nushu */
    {0x1F004u, 0x1F004u}, /* Mahjong Tile Red Dragon */
    {0x1F0CFu, 0x1F0CFu}, /* Playing Card Black Joker */
    {0x1F18Eu, 0x1F18Eu}, /* Negative Squared AB */
    {0x1F191u, 0x1F19Au}, /* Squared CL .. VS */
    {0x1F200u, 0x1F2FFu}, /* Enclosed Ideographic Supplement */
    {0x1F300u, 0x1F64Fu}, /* Misc Symbols & Pictographs, Emoticons */
    {0x1F680u, 0x1F6FFu}, /* Transport & Map Symbols */
    {0x1F7E0u, 0x1F7EBu}, /* Geometric Shapes Extended colored circles/squares */
    {0x1F900u, 0x1F9FFu}, /* Supplemental Symbols & Pictographs */
    {0x1FA70u, 0x1FAFFu}, /* Symbols & Pictographs Extended-A */
    {0x20000u, 0x2FFFDu}, /* CJK Unified Ideographs SIP */
    {0x30000u, 0x3FFFDu}, /* CJK Unified Ideographs TIP */
};

static bool summa_utf8__in_ranges(const uint32_t cp, const SummaUtf8Range* const ranges, const size_t count) {
    size_t lo = 0u;
    size_t hi = count;
    while (lo < hi) {
        const size_t mid = lo + (hi - lo) / 2u;
        if (cp < ranges[mid].first) {
            hi = mid;
        } else if (cp > ranges[mid].last) {
            lo = mid + 1u;
        } else {
            return true;
        }
    }
    return false;
}

static bool summa_utf8__is_cont(const unsigned char b) {
    return (b & 0xC0u) == 0x80u;
}

static bool summa_utf8__is_printable_ascii_word(const uint64_t word) {
    return (word & 0x8080808080808080ULL) == 0u && ((word - 0x2020202020202020ULL) & 0x8080808080808080ULL) == 0u &&
           ((word + 0x0101010101010101ULL) & 0x8080808080808080ULL) == 0u;
}

/* Decodes one UTF-8 sequence at `offset < len`.
 * Returns true for a valid RFC 3629 sequence (`*out_cp` = scalar, `*out_advance` = 1..4).
 * Returns false for an ill-formed/truncated sequence (`*out_cp` = U+FFFD,
 * `*out_advance` = Unicode maximal subpart length 1..3). */
static bool summa_utf8__decode_step(const char* const bytes,
                                    const size_t      len,
                                    const size_t      offset,
                                    uint32_t* const   out_cp,
                                    size_t* const     out_advance) {
    const unsigned char b0    = (unsigned char)bytes[offset];
    const size_t        avail = len - offset;

    if (b0 <= 0x7Fu) {
        *out_cp      = (uint32_t)b0;
        *out_advance = 1u;
        return true;
    }

    if (b0 >= 0xC2u && b0 <= 0xDFu) {
        if (avail < 2u || !summa_utf8__is_cont((unsigned char)bytes[offset + 1u])) {
            *out_cp      = SUMMA_UTF8_REPLACEMENT_CHAR;
            *out_advance = 1u;
            return false;
        }
        const unsigned char b1 = (unsigned char)bytes[offset + 1u];
        *out_cp                = ((uint32_t)(b0 & 0x1Fu) << 6) | (uint32_t)(b1 & 0x3Fu);
        *out_advance           = 2u;
        return true;
    }

    if (b0 >= 0xE0u && b0 <= 0xEFu) {
        const unsigned char b1_lo = (b0 == 0xE0u) ? 0xA0u : 0x80u;
        const unsigned char b1_hi = (b0 == 0xEDu) ? 0x9Fu : 0xBFu;
        if (avail < 2u) {
            *out_cp      = SUMMA_UTF8_REPLACEMENT_CHAR;
            *out_advance = 1u;
            return false;
        }
        const unsigned char b1 = (unsigned char)bytes[offset + 1u];
        if (b1 < b1_lo || b1 > b1_hi) {
            *out_cp      = SUMMA_UTF8_REPLACEMENT_CHAR;
            *out_advance = 1u;
            return false;
        }
        if (avail < 3u || !summa_utf8__is_cont((unsigned char)bytes[offset + 2u])) {
            *out_cp      = SUMMA_UTF8_REPLACEMENT_CHAR;
            *out_advance = 2u;
            return false;
        }
        const unsigned char b2 = (unsigned char)bytes[offset + 2u];
        *out_cp      = ((uint32_t)(b0 & 0x0Fu) << 12) | ((uint32_t)(b1 & 0x3Fu) << 6) | (uint32_t)(b2 & 0x3Fu);
        *out_advance = 3u;
        return true;
    }

    if (b0 >= 0xF0u && b0 <= 0xF4u) {
        const unsigned char b1_lo = (b0 == 0xF0u) ? 0x90u : 0x80u;
        const unsigned char b1_hi = (b0 == 0xF4u) ? 0x8Fu : 0xBFu;
        if (avail < 2u) {
            *out_cp      = SUMMA_UTF8_REPLACEMENT_CHAR;
            *out_advance = 1u;
            return false;
        }
        const unsigned char b1 = (unsigned char)bytes[offset + 1u];
        if (b1 < b1_lo || b1 > b1_hi) {
            *out_cp      = SUMMA_UTF8_REPLACEMENT_CHAR;
            *out_advance = 1u;
            return false;
        }
        if (avail < 3u || !summa_utf8__is_cont((unsigned char)bytes[offset + 2u])) {
            *out_cp      = SUMMA_UTF8_REPLACEMENT_CHAR;
            *out_advance = 2u;
            return false;
        }
        if (avail < 4u || !summa_utf8__is_cont((unsigned char)bytes[offset + 3u])) {
            *out_cp      = SUMMA_UTF8_REPLACEMENT_CHAR;
            *out_advance = 3u;
            return false;
        }
        const unsigned char b2 = (unsigned char)bytes[offset + 2u];
        const unsigned char b3 = (unsigned char)bytes[offset + 3u];
        *out_cp = ((uint32_t)(b0 & 0x07u) << 18) | ((uint32_t)(b1 & 0x3Fu) << 12) | ((uint32_t)(b2 & 0x3Fu) << 6) |
                  (uint32_t)(b3 & 0x3Fu);
        *out_advance = 4u;
        return true;
    }

    *out_cp      = SUMMA_UTF8_REPLACEMENT_CHAR;
    *out_advance = 1u;
    return false;
}

bool summa_utf8_is_valid_codepoint(const uint32_t cp) {
    return cp <= SUMMA_UTF8_MAX_CODEPOINT && (cp < 0xD800u || cp > 0xDFFFu);
}

size_t summa_utf8_codepoint_len(const uint32_t cp) {
    if (cp <= 0x7Fu) {
        return 1u;
    }
    if (cp <= 0x7FFu) {
        return 2u;
    }
    if (cp >= 0xD800u && cp <= 0xDFFFu) {
        return 0u;
    }
    if (cp <= 0xFFFFu) {
        return 3u;
    }
    if (cp <= SUMMA_UTF8_MAX_CODEPOINT) {
        return 4u;
    }
    return 0u;
}

size_t summa_utf8_encode(const uint32_t cp, char out[4]) {
    if (!out || !summa_utf8_is_valid_codepoint(cp)) {
        return 0u;
    }
    if (cp <= 0x7Fu) {
        out[0] = (char)(unsigned char)cp;
        return 1u;
    }
    if (cp <= 0x7FFu) {
        out[0] = (char)(unsigned char)(0xC0u | (cp >> 6));
        out[1] = (char)(unsigned char)(0x80u | (cp & 0x3Fu));
        return 2u;
    }
    if (cp <= 0xFFFFu) {
        out[0] = (char)(unsigned char)(0xE0u | (cp >> 12));
        out[1] = (char)(unsigned char)(0x80u | ((cp >> 6) & 0x3Fu));
        out[2] = (char)(unsigned char)(0x80u | (cp & 0x3Fu));
        return 3u;
    }
    out[0] = (char)(unsigned char)(0xF0u | (cp >> 18));
    out[1] = (char)(unsigned char)(0x80u | ((cp >> 12) & 0x3Fu));
    out[2] = (char)(unsigned char)(0x80u | ((cp >> 6) & 0x3Fu));
    out[3] = (char)(unsigned char)(0x80u | (cp & 0x3Fu));
    return 4u;
}

bool summa_utf8_validate(const char* const bytes, const size_t len, size_t* const out_err_offset) {
    if (!bytes && len > 0u) {
        if (out_err_offset) {
            *out_err_offset = 0u;
        }
        return false;
    }

    size_t off = 0u;
    while (off < len) {
        while (len - off >= sizeof(uint64_t)) {
            uint64_t word = 0u;
            memcpy(&word, bytes + off, sizeof(word));
            if ((word & 0x8080808080808080ULL) != 0u) {
                break;
            }
            off += sizeof(uint64_t);
        }
        if (off >= len) {
            break;
        }
        if ((unsigned char)bytes[off] <= 0x7Fu) {
            off += 1u;
            continue;
        }
        uint32_t cp  = 0u;
        size_t   adv = 0u;
        if (!summa_utf8__decode_step(bytes, len, off, &cp, &adv)) {
            if (out_err_offset) {
                *out_err_offset = off;
            }
            return false;
        }
        off += adv;
    }

    if (out_err_offset) {
        *out_err_offset = len;
    }
    return true;
}

bool summa_utf8_decode(const char* const bytes, const size_t len, size_t* const io_offset, uint32_t* const out_cp) {
    if (!io_offset || *io_offset >= len || !bytes) {
        if (out_cp) {
            *out_cp = 0u;
        }
        return false;
    }

    uint32_t cp  = 0u;
    size_t   adv = 0u;
    if (!summa_utf8__decode_step(bytes, len, *io_offset, &cp, &adv)) {
        if (out_cp) {
            *out_cp = 0u;
        }
        return false;
    }

    *io_offset += adv;
    if (out_cp) {
        *out_cp = cp;
    }
    return true;
}

bool summa_utf8_decode_lossy(const char* const bytes,
                             const size_t      len,
                             size_t* const     io_offset,
                             uint32_t* const   out_cp) {
    if (!io_offset || *io_offset >= len || (!bytes && len > 0u)) {
        if (out_cp) {
            *out_cp = 0u;
        }
        return false;
    }

    uint32_t cp  = 0u;
    size_t   adv = 0u;
    (void)summa_utf8__decode_step(bytes, len, *io_offset, &cp, &adv);
    *io_offset += adv;
    if (out_cp) {
        *out_cp = cp;
    }
    return true;
}

bool summa_utf8_decode_prev(const char* const bytes, size_t* const io_offset, uint32_t* const out_cp) {
    if (!io_offset || *io_offset == 0u || !bytes) {
        if (out_cp) {
            *out_cp = 0u;
        }
        return false;
    }

    const size_t end   = *io_offset;
    size_t       start = end - 1u;
    size_t       steps = 0u;
    while (start > 0u && steps < 3u && summa_utf8__is_cont((unsigned char)bytes[start])) {
        start--;
        steps++;
    }

    size_t   probe = start;
    uint32_t cp    = 0u;
    if (!summa_utf8_decode(bytes, end, &probe, &cp) || probe != end) {
        if (out_cp) {
            *out_cp = 0u;
        }
        return false;
    }

    *io_offset = start;
    if (out_cp) {
        *out_cp = cp;
    }
    return true;
}

size_t summa_utf8_count(const char* const bytes, const size_t len, bool* const out_valid) {
    if (out_valid) {
        *out_valid = false;
    }
    if (!bytes && len > 0u) {
        return 0u;
    }

    size_t count = 0u;
    size_t off   = 0u;
    while (off < len) {
        while (len - off >= sizeof(uint64_t)) {
            uint64_t word = 0u;
            memcpy(&word, bytes + off, sizeof(word));
            if ((word & 0x8080808080808080ULL) != 0u) {
                break;
            }
            off += sizeof(uint64_t);
            count += sizeof(uint64_t);
        }
        if (off >= len) {
            break;
        }
        if ((unsigned char)bytes[off] <= 0x7Fu) {
            off += 1u;
            count += 1u;
            continue;
        }
        uint32_t cp  = 0u;
        size_t   adv = 0u;
        if (!summa_utf8__decode_step(bytes, len, off, &cp, &adv)) {
            return 0u;
        }
        off += adv;
        count += 1u;
    }

    if (out_valid) {
        *out_valid = true;
    }
    return count;
}

size_t
summa_utf8_byte_offset_of_cp(const char* const bytes, const size_t len, const size_t cp_index, bool* const out_found) {
    if (out_found) {
        *out_found = false;
    }
    if (!bytes && len > 0u) {
        return 0u;
    }

    size_t off = 0u;
    size_t idx = 0u;
    while (off < len) {
        const size_t start = off;
        uint32_t     cp    = 0u;
        if (!summa_utf8_decode(bytes, len, &off, &cp)) {
            return 0u;
        }
        if (idx == cp_index) {
            if (out_found) {
                *out_found = true;
            }
            return start;
        }
        idx++;
    }
    return 0u;
}

bool summa_utf8_to_utf16_len(const char* const utf8, const size_t len, size_t* const out_units) {
    if (out_units) {
        *out_units = 0u;
    }
    if (!utf8 && len > 0u) {
        return false;
    }

    size_t units = 0u;
    size_t off   = 0u;
    while (off < len) {
        uint32_t cp = 0u;
        if (!summa_utf8_decode(utf8, len, &off, &cp)) {
            return false;
        }
        const size_t add = cp <= 0xFFFFu ? 1u : 2u;
        if (units > SIZE_MAX - add) {
            return false;
        }
        units += add;
    }

    if (out_units) {
        *out_units = units;
    }
    return true;
}

uint16_t* summa_utf8_to_utf16(const char* const utf8, const size_t len, size_t* const out_units) {
    if (out_units) {
        *out_units = 0u;
    }
    size_t units = 0u;
    if (!summa_utf8_to_utf16_len(utf8, len, &units)) {
        return nullptr;
    }
    if (units > (SIZE_MAX / sizeof(uint16_t)) - 1u) {
        return nullptr;
    }

    uint16_t* const out = (uint16_t*)malloc((units + 1u) * sizeof(uint16_t));
    if (!out) {
        return nullptr;
    }

    size_t off = 0u;
    size_t pos = 0u;
    while (off < len) {
        uint32_t cp = 0u;
        if (!summa_utf8_decode(utf8, len, &off, &cp)) {
            free(out);
            return nullptr;
        }
        if (cp <= 0xFFFFu) {
            out[pos++] = (uint16_t)cp;
        } else {
            const uint32_t v = cp - 0x10000u;
            out[pos++]       = (uint16_t)(0xD800u + (v >> 10));
            out[pos++]       = (uint16_t)(0xDC00u + (v & 0x3FFu));
        }
    }
    out[pos] = 0u;
    if (out_units) {
        *out_units = pos;
    }
    return out;
}

bool summa_utf8_from_utf16_len(const uint16_t* const utf16, const size_t units, size_t* const out_bytes) {
    if (out_bytes) {
        *out_bytes = 0u;
    }
    if (!utf16 && units > 0u) {
        return false;
    }

    size_t bytes = 0u;
    size_t i     = 0u;
    while (i < units) {
        const uint16_t u0  = utf16[i++];
        size_t         add = 0u;
        if (u0 >= 0xD800u && u0 <= 0xDBFFu) {
            if (i >= units) {
                return false;
            }
            const uint16_t u1 = utf16[i++];
            if (u1 < 0xDC00u || u1 > 0xDFFFu) {
                return false;
            }
            add = 4u;
        } else if (u0 >= 0xDC00u && u0 <= 0xDFFFu) {
            return false;
        } else {
            add = summa_utf8_codepoint_len((uint32_t)u0);
        }
        if (bytes > SIZE_MAX - add) {
            return false;
        }
        bytes += add;
    }

    if (out_bytes) {
        *out_bytes = bytes;
    }
    return true;
}

char* summa_utf8_from_utf16(const uint16_t* const utf16, const size_t units, size_t* const out_bytes) {
    if (out_bytes) {
        *out_bytes = 0u;
    }
    size_t bytes = 0u;
    if (!summa_utf8_from_utf16_len(utf16, units, &bytes)) {
        return nullptr;
    }
    if (bytes == SIZE_MAX) {
        return nullptr;
    }

    char* const out = (char*)malloc(bytes + 1u);
    if (!out) {
        return nullptr;
    }

    size_t i   = 0u;
    size_t pos = 0u;
    while (i < units) {
        const uint16_t u0 = utf16[i++];
        uint32_t       cp = 0u;
        if (u0 >= 0xD800u && u0 <= 0xDBFFu) {
            const uint16_t u1 = utf16[i++];
            cp                = 0x10000u + (((uint32_t)(u0 - 0xD800u) << 10) | (uint32_t)(u1 - 0xDC00u));
        } else {
            cp = (uint32_t)u0;
        }
        char         tmp[4] = {};
        const size_t n      = summa_utf8_encode(cp, tmp);
        memcpy(out + pos, tmp, n);
        pos += n;
    }
    out[pos] = '\0';
    if (out_bytes) {
        *out_bytes = pos;
    }
    return out;
}

void summa_utf8_free_buf(void* const p) {
    free(p);
}

int summa_utf8_char_width(const uint32_t cp) {
    if (cp >= 0x20u && cp <= 0x7Eu) {
        return 1;
    }
    if (cp < 0x20u || (cp >= 0x7Fu && cp <= 0x9Fu) || !summa_utf8_is_valid_codepoint(cp)) {
        return -1;
    }
    if (summa_utf8__in_ranges(
            cp, summa_utf8__zero_width_ranges, sizeof(summa_utf8__zero_width_ranges) / sizeof(SummaUtf8Range))) {
        return 0;
    }
    if (summa_utf8__in_ranges(cp, summa_utf8__wide_ranges, sizeof(summa_utf8__wide_ranges) / sizeof(SummaUtf8Range))) {
        return 2;
    }
    return 1;
}

static bool
summa_utf8__display_width_impl(const char* const bytes, const size_t len, const bool strict, size_t* const out_width) {
    if (out_width) {
        *out_width = 0u;
    }
    if (!bytes && len > 0u) {
        return false;
    }

    size_t width = 0u;
    size_t off   = 0u;
    while (off < len) {
        while (len - off >= sizeof(uint64_t)) {
            uint64_t word = 0u;
            memcpy(&word, bytes + off, sizeof(word));
            if (!summa_utf8__is_printable_ascii_word(word)) {
                break;
            }
            off += sizeof(uint64_t);
            width += sizeof(uint64_t);
        }
        if (off >= len) {
            break;
        }
        uint32_t   cp = 0u;
        const bool ok =
            strict ? summa_utf8_decode(bytes, len, &off, &cp) : summa_utf8_decode_lossy(bytes, len, &off, &cp);
        if (!ok) {
            return false;
        }
        const int w = summa_utf8_char_width(cp);
        if (w < 0) {
            if (strict) {
                return false;
            }
            continue;
        }
        width += (size_t)w;
    }

    if (out_width) {
        *out_width = width;
    }
    return true;
}

size_t summa_utf8_display_width(const char* const bytes, const size_t len) {
    size_t width = 0u;
    (void)summa_utf8__display_width_impl(bytes, len, false, &width);
    return width;
}

bool summa_utf8_display_width_strict(const char* const bytes, const size_t len, size_t* const out_width) {
    return summa_utf8__display_width_impl(bytes, len, true, out_width);
}

#endif /* SUMMA_UTF8_IMPLEMENTATION_ONCE */
#endif /* SUMMA_UTF8_IMPLEMENTATION */
