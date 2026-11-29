/* fire native graphics: the Unicode properties that laying out a line of text needs - combining marks, grapheme clusters (UAX #29, for the caret), the bidirectional
 * classes and the levels of a line (UAX #9 without the explicit embeddings), the joining of Arabic letters, mirrored brackets, the script of a character, characters
 * that are not drawn. The tables are compact ranges (const: in flash on a microcontroller), close to Unicode 15 for the scripts in use; a character outside them gets
 * the default (a letter, left to right, no joining). */
#ifndef FIRE_GFX_UNICODE_H
#define FIRE_GFX_UNICODE_H

#include <stdint.h>
#include "fire_gfx_mem.h"

typedef struct FireUniRange { uint32_t lo, hi; } FireUniRange;
typedef struct FireUniRangeV { uint32_t lo, hi; uint8_t v; } FireUniRangeV;

static fire_gfx_int fire_uni_in(const FireUniRange* t, fire_gfx_int n, uint32_t cp) {
    fire_gfx_int lo = 0, hi = n - 1;
    while (lo <= hi) {
        fire_gfx_int mid = (lo + hi) >> 1;
        if (cp < t[mid].lo) hi = mid - 1;
        else if (cp > t[mid].hi) lo = mid + 1;
        else return 1;
    }
    return 0;
}
static fire_gfx_int fire_uni_value(const FireUniRangeV* t, fire_gfx_int n, uint32_t cp, fire_gfx_int otherwise) {
    fire_gfx_int lo = 0, hi = n - 1;
    while (lo <= hi) {
        fire_gfx_int mid = (lo + hi) >> 1;
        if (cp < t[mid].lo) hi = mid - 1;
        else if (cp > t[mid].hi) lo = mid + 1;
        else return t[mid].v;
    }
    return otherwise;
}
#define FIRE_UNI_COUNT(t) ((fire_gfx_int)(sizeof(t) / sizeof((t)[0])))

/* Combining marks (general categories Mn, Mc, Me): they belong to the character before them. */
static const FireUniRange g_fireUniMarks[] = {
    {0x0300, 0x036F}, {0x0483, 0x0489}, {0x0591, 0x05BD}, {0x05BF, 0x05BF}, {0x05C1, 0x05C2}, {0x05C4, 0x05C5}, {0x05C7, 0x05C7}, {0x0610, 0x061A},
    {0x064B, 0x065F}, {0x0670, 0x0670}, {0x06D6, 0x06DC}, {0x06DF, 0x06E4}, {0x06E7, 0x06E8}, {0x06EA, 0x06ED}, {0x0711, 0x0711}, {0x0730, 0x074A},
    {0x07A6, 0x07B0}, {0x07EB, 0x07F3}, {0x07FD, 0x07FD}, {0x0816, 0x0819}, {0x081B, 0x0823}, {0x0825, 0x0827}, {0x0829, 0x082D}, {0x0859, 0x085B},
    {0x0898, 0x089F}, {0x08CA, 0x08E1}, {0x08E3, 0x0903}, {0x093A, 0x093C}, {0x093E, 0x094F}, {0x0951, 0x0957}, {0x0962, 0x0963}, {0x0981, 0x0983},
    {0x09BC, 0x09BC}, {0x09BE, 0x09CD}, {0x09D7, 0x09D7}, {0x09E2, 0x09E3}, {0x09FE, 0x09FE}, {0x0A01, 0x0A03}, {0x0A3C, 0x0A51}, {0x0A70, 0x0A71},
    {0x0A75, 0x0A75}, {0x0A81, 0x0A83}, {0x0ABC, 0x0ABC}, {0x0ABE, 0x0ACD}, {0x0AE2, 0x0AE3}, {0x0AFA, 0x0AFF}, {0x0B01, 0x0B03}, {0x0B3C, 0x0B3C},
    {0x0B3E, 0x0B57}, {0x0B62, 0x0B63}, {0x0B82, 0x0B82}, {0x0BBE, 0x0BCD}, {0x0BD7, 0x0BD7}, {0x0C00, 0x0C04}, {0x0C3C, 0x0C3C}, {0x0C3E, 0x0C56},
    {0x0C62, 0x0C63}, {0x0C81, 0x0C83}, {0x0CBC, 0x0CBC}, {0x0CBE, 0x0CD6}, {0x0CE2, 0x0CE3}, {0x0D00, 0x0D03}, {0x0D3B, 0x0D3C}, {0x0D3E, 0x0D4D},
    {0x0D57, 0x0D57}, {0x0D62, 0x0D63}, {0x0D81, 0x0D83}, {0x0DCA, 0x0DDF}, {0x0DF2, 0x0DF3}, {0x0E31, 0x0E31}, {0x0E34, 0x0E3A}, {0x0E47, 0x0E4E},
    {0x0EB1, 0x0EB1}, {0x0EB4, 0x0EBC}, {0x0EC8, 0x0ECE}, {0x0F18, 0x0F19}, {0x0F35, 0x0F35}, {0x0F37, 0x0F37}, {0x0F39, 0x0F39}, {0x0F3E, 0x0F3F},
    {0x0F71, 0x0F84}, {0x0F86, 0x0F87}, {0x0F8D, 0x0FBC}, {0x0FC6, 0x0FC6}, {0x102B, 0x103E}, {0x1056, 0x1059}, {0x105E, 0x1060}, {0x1062, 0x1064},
    {0x1067, 0x106D}, {0x1071, 0x1074}, {0x1082, 0x108D}, {0x108F, 0x108F}, {0x109A, 0x109D}, {0x135D, 0x135F}, {0x1712, 0x1715}, {0x1732, 0x1734},
    {0x1752, 0x1753}, {0x1772, 0x1773}, {0x17B4, 0x17D3}, {0x17DD, 0x17DD}, {0x180B, 0x180D}, {0x180F, 0x180F}, {0x1885, 0x1886}, {0x18A9, 0x18A9},
    {0x1920, 0x193B}, {0x1A17, 0x1A1B}, {0x1A55, 0x1A7F}, {0x1AB0, 0x1ACE}, {0x1B00, 0x1B04}, {0x1B34, 0x1B44}, {0x1B6B, 0x1B73}, {0x1B80, 0x1B82},
    {0x1BA1, 0x1BAD}, {0x1BE6, 0x1BF3}, {0x1C24, 0x1C37}, {0x1CD0, 0x1CD2}, {0x1CD4, 0x1CE8}, {0x1CED, 0x1CED}, {0x1CF4, 0x1CF4}, {0x1CF7, 0x1CF9},
    {0x1DC0, 0x1DFF}, {0x20D0, 0x20F0}, {0x2CEF, 0x2CF1}, {0x2D7F, 0x2D7F}, {0x2DE0, 0x2DFF}, {0x302A, 0x302F}, {0x3099, 0x309A}, {0xA66F, 0xA672},
    {0xA674, 0xA67D}, {0xA69E, 0xA69F}, {0xA6F0, 0xA6F1}, {0xA802, 0xA802}, {0xA806, 0xA806}, {0xA80B, 0xA80B}, {0xA823, 0xA827}, {0xA82C, 0xA82C},
    {0xA880, 0xA881}, {0xA8B4, 0xA8C5}, {0xA8E0, 0xA8F1}, {0xA8FF, 0xA8FF}, {0xA926, 0xA92D}, {0xA947, 0xA953}, {0xA980, 0xA983}, {0xA9B3, 0xA9C0},
    {0xAA29, 0xAA36}, {0xAA43, 0xAA43}, {0xAA4C, 0xAA4D}, {0xAAEB, 0xAAEF}, {0xAAF5, 0xAAF6}, {0xABE3, 0xABEA}, {0xABEC, 0xABED}, {0xFB1E, 0xFB1E},
    {0xFE00, 0xFE0F}, {0xFE20, 0xFE2F}, {0x101FD, 0x101FD}, {0x10A01, 0x10A0F}, {0x10A38, 0x10A3F}, {0x11000, 0x11002}, {0x11038, 0x11046},
    {0x1D165, 0x1D169}, {0x1D16D, 0x1D172}, {0x1D17B, 0x1D182}, {0x1D185, 0x1D18B}, {0x1D1AA, 0x1D1AD}, {0x1E8D0, 0x1E8D6}, {0x1E944, 0x1E94A},
    {0xE0100, 0xE01EF}
};
static fire_gfx_int fire_uni_isMark(uint32_t cp) { return cp >= 0x0300 && fire_uni_in(g_fireUniMarks, FIRE_UNI_COUNT(g_fireUniMarks), cp); }
/* The combining diacritics proper (placed over or under the letter before; positioned by the font, or centred over it when the font does not say). */
static fire_gfx_int fire_uni_isDiacritic(uint32_t cp) {
    return (cp >= 0x0300 && cp <= 0x036F) || (cp >= 0x1AB0 && cp <= 0x1AFF) || (cp >= 0x1DC0 && cp <= 0x1DFF) || (cp >= 0x20D0 && cp <= 0x20FF) || (cp >= 0xFE20 && cp <= 0xFE2F);
}

/* Characters that are not drawn when the font has no glyph for them (Default_Ignorable_Code_Point): joiners, marks of direction, variation selectors, ... */
static const FireUniRange g_fireUniIgnorable[] = {
    {0x00AD, 0x00AD}, {0x034F, 0x034F}, {0x061C, 0x061C}, {0x115F, 0x1160}, {0x17B4, 0x17B5}, {0x180B, 0x180F}, {0x200B, 0x200F}, {0x202A, 0x202E},
    {0x2060, 0x206F}, {0x3164, 0x3164}, {0xFE00, 0xFE0F}, {0xFEFF, 0xFEFF}, {0xFFA0, 0xFFA0}, {0x1BCA0, 0x1BCA3}, {0x1D173, 0x1D17A}, {0xE0000, 0xE0FFF}
};
static fire_gfx_int fire_uni_isIgnorable(uint32_t cp) { return cp >= 0xAD && fire_uni_in(g_fireUniIgnorable, FIRE_UNI_COUNT(g_fireUniIgnorable), cp); }

/* Extended_Pictographic (emoji and their relatives) */
static const FireUniRange g_fireUniPictographic[] = {
    {0x00A9, 0x00A9}, {0x00AE, 0x00AE}, {0x203C, 0x203C}, {0x2049, 0x2049}, {0x2122, 0x2122}, {0x2139, 0x2139}, {0x2194, 0x2199}, {0x21A9, 0x21AA},
    {0x231A, 0x231B}, {0x2328, 0x2328}, {0x2388, 0x2388}, {0x23CF, 0x23CF}, {0x23E9, 0x23F3}, {0x23F8, 0x23FA}, {0x24C2, 0x24C2}, {0x25AA, 0x25AB},
    {0x25B6, 0x25B6}, {0x25C0, 0x25C0}, {0x25FB, 0x25FE}, {0x2600, 0x2605}, {0x2607, 0x2612}, {0x2614, 0x2685}, {0x2690, 0x2705}, {0x2708, 0x2712},
    {0x2714, 0x2714}, {0x2716, 0x2716}, {0x271D, 0x271D}, {0x2721, 0x2721}, {0x2728, 0x2728}, {0x2733, 0x2734}, {0x2744, 0x2744}, {0x2747, 0x2747},
    {0x274C, 0x274C}, {0x274E, 0x274E}, {0x2753, 0x2755}, {0x2757, 0x2757}, {0x2763, 0x2767}, {0x2795, 0x2797}, {0x27A1, 0x27A1}, {0x27B0, 0x27B0},
    {0x27BF, 0x27BF}, {0x2934, 0x2935}, {0x2B05, 0x2B07}, {0x2B1B, 0x2B1C}, {0x2B50, 0x2B50}, {0x2B55, 0x2B55}, {0x3030, 0x3030}, {0x303D, 0x303D},
    {0x3297, 0x3297}, {0x3299, 0x3299}, {0x1F000, 0x1F0FF}, {0x1F10D, 0x1F10F}, {0x1F12F, 0x1F12F}, {0x1F16C, 0x1F171}, {0x1F17E, 0x1F17F},
    {0x1F18E, 0x1F18E}, {0x1F191, 0x1F19A}, {0x1F1AD, 0x1F1E5}, {0x1F201, 0x1F20F}, {0x1F21A, 0x1F21A}, {0x1F22F, 0x1F22F}, {0x1F232, 0x1F23A},
    {0x1F23C, 0x1F23F}, {0x1F249, 0x1F3FA}, {0x1F400, 0x1F53D}, {0x1F546, 0x1F64F}, {0x1F680, 0x1F6FF}, {0x1F774, 0x1F77F}, {0x1F7D5, 0x1F7FF},
    {0x1F80C, 0x1F80F}, {0x1F848, 0x1F84F}, {0x1F85A, 0x1F85F}, {0x1F888, 0x1F88F}, {0x1F8AE, 0x1F8FF}, {0x1F90C, 0x1F93A}, {0x1F93C, 0x1F945},
    {0x1F947, 0x1FAFF}, {0x1FC00, 0x1FFFD}
};
static fire_gfx_int fire_uni_isPictographic(uint32_t cp) { return cp >= 0xA9 && fire_uni_in(g_fireUniPictographic, FIRE_UNI_COUNT(g_fireUniPictographic), cp); }

/* ---- grapheme clusters (UAX #29): what the caret steps over, what Backspace and Delete take as one ---- */
enum { FIRE_GB_OTHER, FIRE_GB_CR, FIRE_GB_LF, FIRE_GB_CONTROL, FIRE_GB_EXTEND, FIRE_GB_ZWJ, FIRE_GB_RI, FIRE_GB_L, FIRE_GB_V, FIRE_GB_T, FIRE_GB_LV, FIRE_GB_LVT, FIRE_GB_PICT };

static fire_gfx_int fire_uni_graphemeClass(uint32_t cp) {
    if (cp == 0x0D) return FIRE_GB_CR;
    if (cp == 0x0A) return FIRE_GB_LF;
    if (cp < 0x20 || (cp >= 0x7F && cp < 0xA0) || cp == 0x2028 || cp == 0x2029) return FIRE_GB_CONTROL;
    if (cp < 0xA9) return FIRE_GB_OTHER;
    if (cp == 0x200D) return FIRE_GB_ZWJ;
    if (cp == 0x200C || fire_uni_isMark(cp) || (cp >= 0x1F3FB && cp <= 0x1F3FF) || (cp >= 0xE0020 && cp <= 0xE007F)) return FIRE_GB_EXTEND;
    if (cp >= 0x1F1E6 && cp <= 0x1F1FF) return FIRE_GB_RI;
    if ((cp >= 0x1100 && cp <= 0x115F) || (cp >= 0xA960 && cp <= 0xA97C)) return FIRE_GB_L;
    if ((cp >= 0x1160 && cp <= 0x11A7) || (cp >= 0xD7B0 && cp <= 0xD7C6)) return FIRE_GB_V;
    if ((cp >= 0x11A8 && cp <= 0x11FF) || (cp >= 0xD7CB && cp <= 0xD7FB)) return FIRE_GB_T;
    if (cp >= 0xAC00 && cp <= 0xD7A3) return ((cp - 0xAC00) % 28) == 0 ? FIRE_GB_LV : FIRE_GB_LVT;
    if (fire_uni_isPictographic(cp)) return FIRE_GB_PICT;
    return FIRE_GB_OTHER;
}

/* The code point at UTF-16 index i (a pair of surrogates is one; a lone one is U+FFFD) and its length in units. */
static uint32_t fire_uni_at(const uint16_t* text, uint32_t n, uint32_t i, uint32_t* units) {
    uint16_t c = text[i];
    *units = 1;
    if (c >= 0xD800 && c <= 0xDBFF && i + 1 < n && text[i + 1] >= 0xDC00 && text[i + 1] <= 0xDFFF) { *units = 2; return 0x10000 + (((uint32_t)c - 0xD800) << 10) + ((uint32_t)text[i + 1] - 0xDC00); }
    return (c >= 0xD800 && c <= 0xDFFF) ? 0xFFFDu : (uint32_t)c;
}

/* The end of the grapheme cluster that starts at `i` (UTF-16 indices; n for the last). */
static uint32_t fire_uni_nextCluster(const uint16_t* text, uint32_t n, uint32_t i) {
    uint32_t units, cp;
    fire_gfx_int prev, riCount, pictChain;
    if (i >= n) return n;
    cp = fire_uni_at(text, n, i, &units);
    prev = fire_uni_graphemeClass(cp);
    i += units;
    riCount = prev == FIRE_GB_RI ? 1 : 0;
    pictChain = prev == FIRE_GB_PICT;   /* (GB11: a pictograph, Extend*, ZWJ - before another pictograph) */
    while (i < n) {
        fire_gfx_int cls = fire_uni_graphemeClass(fire_uni_at(text, n, i, &units)), join = 0;
        if (prev == FIRE_GB_CR) join = cls == FIRE_GB_LF;                                                         /* GB3, GB4 */
        else if (prev == FIRE_GB_LF || prev == FIRE_GB_CONTROL || cls == FIRE_GB_CR || cls == FIRE_GB_LF || cls == FIRE_GB_CONTROL) join = 0;   /* GB4, GB5 */
        else if (prev == FIRE_GB_L && (cls == FIRE_GB_L || cls == FIRE_GB_V || cls == FIRE_GB_LV || cls == FIRE_GB_LVT)) join = 1;           /* GB6 */
        else if ((prev == FIRE_GB_LV || prev == FIRE_GB_V) && (cls == FIRE_GB_V || cls == FIRE_GB_T)) join = 1;                            /* GB7 */
        else if ((prev == FIRE_GB_LVT || prev == FIRE_GB_T) && cls == FIRE_GB_T) join = 1;                                                 /* GB8 */
        else if (cls == FIRE_GB_EXTEND || cls == FIRE_GB_ZWJ) join = 1;                                                                    /* GB9, GB9a */
        else if (prev == FIRE_GB_ZWJ && cls == FIRE_GB_PICT && pictChain) join = 1;                                                        /* GB11 */
        else if (prev == FIRE_GB_RI && cls == FIRE_GB_RI && (riCount & 1)) join = 1;                                                       /* GB12, GB13 */
        if (!join) break;
        if (cls == FIRE_GB_RI) riCount++;
        if (cls != FIRE_GB_EXTEND && cls != FIRE_GB_ZWJ) pictChain = cls == FIRE_GB_PICT;
        prev = cls;
        i += units;
    }
    return i;
}

/* The start of the grapheme cluster that ends at `i` (0 for the first). */
static uint32_t fire_uni_previousCluster(const uint16_t* text, uint32_t n, uint32_t i) {
    uint32_t start, at, last;
    fire_gfx_int steps = 0;
    if (i == 0) return 0;
    if (i > n) i = n;
    /* back to a character that surely starts a cluster: not a mark, joiner, Hangul jamo, regional indicator or a pictograph after a joiner (at most 64 units back) */
    start = i - 1;
    while (start > 0 && steps < 64) {
        uint32_t units, cp;
        fire_gfx_int cls;
        if (text[start] >= 0xDC00 && text[start] <= 0xDFFF && start > 0) { start--; steps++; continue; }
        cp = fire_uni_at(text, n, start, &units);
        cls = fire_uni_graphemeClass(cp);
        if (cls == FIRE_GB_OTHER || cls == FIRE_GB_CONTROL || cls == FIRE_GB_CR || cls == FIRE_GB_LF || (cls == FIRE_GB_PICT && !(start > 0 && text[start - 1] == 0x200D))) {
            if (!(cls == FIRE_GB_LF && start > 0 && text[start - 1] == 0x0D)) break;
        }
        start--;
        steps++;
    }
    at = start; last = start;
    while (at < i) { last = at; at = fire_uni_nextCluster(text, n, at); }
    return last;
}

/* ---- the bidirectional algorithm (UAX #9) for one line: classes, levels, the visual order ---- */
enum { FIRE_BIDI_L, FIRE_BIDI_R, FIRE_BIDI_AL, FIRE_BIDI_EN, FIRE_BIDI_ES, FIRE_BIDI_ET, FIRE_BIDI_AN, FIRE_BIDI_CS, FIRE_BIDI_NSM, FIRE_BIDI_BN, FIRE_BIDI_B,
       FIRE_BIDI_S, FIRE_BIDI_WS, FIRE_BIDI_ON };

static const FireUniRangeV g_fireUniBidi[] = {
    {0x0000, 0x0008, FIRE_BIDI_BN}, {0x0009, 0x0009, FIRE_BIDI_S}, {0x000A, 0x000A, FIRE_BIDI_B}, {0x000B, 0x000B, FIRE_BIDI_S}, {0x000C, 0x000C, FIRE_BIDI_WS},
    {0x000D, 0x000D, FIRE_BIDI_B}, {0x000E, 0x001B, FIRE_BIDI_BN}, {0x001C, 0x001E, FIRE_BIDI_B}, {0x001F, 0x001F, FIRE_BIDI_S}, {0x0020, 0x0020, FIRE_BIDI_WS},
    {0x0021, 0x0022, FIRE_BIDI_ON}, {0x0023, 0x0025, FIRE_BIDI_ET}, {0x0026, 0x002A, FIRE_BIDI_ON}, {0x002B, 0x002B, FIRE_BIDI_ES}, {0x002C, 0x002C, FIRE_BIDI_CS},
    {0x002D, 0x002D, FIRE_BIDI_ES}, {0x002E, 0x002F, FIRE_BIDI_CS}, {0x0030, 0x0039, FIRE_BIDI_EN}, {0x003A, 0x003A, FIRE_BIDI_CS}, {0x003B, 0x0040, FIRE_BIDI_ON},
    {0x005B, 0x0060, FIRE_BIDI_ON}, {0x007B, 0x007E, FIRE_BIDI_ON}, {0x007F, 0x0084, FIRE_BIDI_BN}, {0x0085, 0x0085, FIRE_BIDI_B}, {0x0086, 0x009F, FIRE_BIDI_BN},
    {0x00A0, 0x00A0, FIRE_BIDI_CS}, {0x00A1, 0x00A1, FIRE_BIDI_ON}, {0x00A2, 0x00A5, FIRE_BIDI_ET}, {0x00A6, 0x00A9, FIRE_BIDI_ON}, {0x00AB, 0x00AC, FIRE_BIDI_ON},
    {0x00AD, 0x00AD, FIRE_BIDI_BN}, {0x00AE, 0x00AF, FIRE_BIDI_ON}, {0x00B0, 0x00B1, FIRE_BIDI_ET}, {0x00B2, 0x00B3, FIRE_BIDI_EN}, {0x00B4, 0x00B4, FIRE_BIDI_ON},
    {0x00B6, 0x00B8, FIRE_BIDI_ON}, {0x00B9, 0x00B9, FIRE_BIDI_EN}, {0x00BB, 0x00BF, FIRE_BIDI_ON}, {0x00D7, 0x00D7, FIRE_BIDI_ON}, {0x00F7, 0x00F7, FIRE_BIDI_ON},
    {0x02B9, 0x02BA, FIRE_BIDI_ON}, {0x02C2, 0x02CF, FIRE_BIDI_ON}, {0x02D2, 0x02DF, FIRE_BIDI_ON}, {0x02E5, 0x02ED, FIRE_BIDI_ON}, {0x02EF, 0x02FF, FIRE_BIDI_ON},
    {0x0300, 0x036F, FIRE_BIDI_NSM}, {0x0374, 0x0375, FIRE_BIDI_ON}, {0x037E, 0x037E, FIRE_BIDI_ON}, {0x0384, 0x0385, FIRE_BIDI_ON}, {0x0387, 0x0387, FIRE_BIDI_ON},
    {0x03F6, 0x03F6, FIRE_BIDI_ON}, {0x0483, 0x0489, FIRE_BIDI_NSM}, {0x058A, 0x058A, FIRE_BIDI_ON}, {0x058D, 0x058E, FIRE_BIDI_ON}, {0x058F, 0x058F, FIRE_BIDI_ET},
    {0x0590, 0x0590, FIRE_BIDI_R}, {0x0591, 0x05BD, FIRE_BIDI_NSM}, {0x05BE, 0x05BE, FIRE_BIDI_R}, {0x05BF, 0x05BF, FIRE_BIDI_NSM}, {0x05C0, 0x05C0, FIRE_BIDI_R},
    {0x05C1, 0x05C2, FIRE_BIDI_NSM}, {0x05C3, 0x05C3, FIRE_BIDI_R}, {0x05C4, 0x05C5, FIRE_BIDI_NSM}, {0x05C6, 0x05C6, FIRE_BIDI_R}, {0x05C7, 0x05C7, FIRE_BIDI_NSM},
    {0x05C8, 0x05FF, FIRE_BIDI_R}, {0x0600, 0x0605, FIRE_BIDI_AN}, {0x0606, 0x0607, FIRE_BIDI_ON}, {0x0608, 0x0608, FIRE_BIDI_AL}, {0x0609, 0x060A, FIRE_BIDI_ET},
    {0x060B, 0x060B, FIRE_BIDI_AL}, {0x060C, 0x060C, FIRE_BIDI_CS}, {0x060D, 0x060D, FIRE_BIDI_AL}, {0x060E, 0x060F, FIRE_BIDI_ON}, {0x0610, 0x061A, FIRE_BIDI_NSM},
    {0x061B, 0x064A, FIRE_BIDI_AL}, {0x064B, 0x065F, FIRE_BIDI_NSM}, {0x0660, 0x0669, FIRE_BIDI_AN}, {0x066A, 0x066A, FIRE_BIDI_ET}, {0x066B, 0x066C, FIRE_BIDI_AN},
    {0x066D, 0x066F, FIRE_BIDI_AL}, {0x0670, 0x0670, FIRE_BIDI_NSM}, {0x0671, 0x06D5, FIRE_BIDI_AL}, {0x06D6, 0x06DC, FIRE_BIDI_NSM}, {0x06DD, 0x06DD, FIRE_BIDI_AN},
    {0x06DE, 0x06DE, FIRE_BIDI_ON}, {0x06DF, 0x06E4, FIRE_BIDI_NSM}, {0x06E5, 0x06E6, FIRE_BIDI_AL}, {0x06E7, 0x06E8, FIRE_BIDI_NSM}, {0x06E9, 0x06E9, FIRE_BIDI_ON},
    {0x06EA, 0x06ED, FIRE_BIDI_NSM}, {0x06EE, 0x06EF, FIRE_BIDI_AL}, {0x06F0, 0x06F9, FIRE_BIDI_EN}, {0x06FA, 0x0710, FIRE_BIDI_AL}, {0x0711, 0x0711, FIRE_BIDI_NSM},
    {0x0712, 0x072F, FIRE_BIDI_AL}, {0x0730, 0x074A, FIRE_BIDI_NSM}, {0x074B, 0x07A5, FIRE_BIDI_AL}, {0x07A6, 0x07B0, FIRE_BIDI_NSM}, {0x07B1, 0x07BF, FIRE_BIDI_AL},
    {0x07C0, 0x07EA, FIRE_BIDI_R}, {0x07EB, 0x07F3, FIRE_BIDI_NSM}, {0x07F4, 0x07F5, FIRE_BIDI_R}, {0x07F6, 0x07F9, FIRE_BIDI_ON}, {0x07FA, 0x07FC, FIRE_BIDI_R},
    {0x07FD, 0x07FD, FIRE_BIDI_NSM}, {0x07FE, 0x0815, FIRE_BIDI_R}, {0x0816, 0x082D, FIRE_BIDI_NSM}, {0x082E, 0x0858, FIRE_BIDI_R}, {0x0859, 0x085B, FIRE_BIDI_NSM},
    {0x085C, 0x085F, FIRE_BIDI_R}, {0x0860, 0x0897, FIRE_BIDI_AL}, {0x0898, 0x089F, FIRE_BIDI_NSM}, {0x08A0, 0x08C9, FIRE_BIDI_AL}, {0x08CA, 0x08E1, FIRE_BIDI_NSM},
    {0x08E2, 0x08E2, FIRE_BIDI_AN}, {0x08E3, 0x0902, FIRE_BIDI_NSM}, {0x093A, 0x093A, FIRE_BIDI_NSM}, {0x093C, 0x093C, FIRE_BIDI_NSM}, {0x0941, 0x0948, FIRE_BIDI_NSM},
    {0x094D, 0x094D, FIRE_BIDI_NSM}, {0x0951, 0x0957, FIRE_BIDI_NSM}, {0x0962, 0x0963, FIRE_BIDI_NSM}, {0x0E31, 0x0E31, FIRE_BIDI_NSM}, {0x0E34, 0x0E3A, FIRE_BIDI_NSM},
    {0x0E3F, 0x0E3F, FIRE_BIDI_ET}, {0x0E47, 0x0E4E, FIRE_BIDI_NSM}, {0x1680, 0x1680, FIRE_BIDI_WS}, {0x1AB0, 0x1ACE, FIRE_BIDI_NSM}, {0x1DC0, 0x1DFF, FIRE_BIDI_NSM},
    {0x2000, 0x200A, FIRE_BIDI_WS}, {0x200B, 0x200D, FIRE_BIDI_BN}, {0x200E, 0x200E, FIRE_BIDI_L}, {0x200F, 0x200F, FIRE_BIDI_R}, {0x2010, 0x2027, FIRE_BIDI_ON},
    {0x2028, 0x2028, FIRE_BIDI_WS}, {0x2029, 0x2029, FIRE_BIDI_B}, {0x202A, 0x202E, FIRE_BIDI_BN}, {0x202F, 0x202F, FIRE_BIDI_CS}, {0x2030, 0x2034, FIRE_BIDI_ET},
    {0x2035, 0x2043, FIRE_BIDI_ON}, {0x2044, 0x2044, FIRE_BIDI_CS}, {0x2045, 0x205E, FIRE_BIDI_ON}, {0x205F, 0x205F, FIRE_BIDI_WS}, {0x2060, 0x206F, FIRE_BIDI_BN},
    {0x2070, 0x2070, FIRE_BIDI_EN}, {0x2074, 0x2079, FIRE_BIDI_EN}, {0x207A, 0x207B, FIRE_BIDI_ES}, {0x207C, 0x207E, FIRE_BIDI_ON}, {0x2080, 0x2089, FIRE_BIDI_EN},
    {0x208A, 0x208B, FIRE_BIDI_ES}, {0x208C, 0x208E, FIRE_BIDI_ON}, {0x20A0, 0x20CF, FIRE_BIDI_ET}, {0x20D0, 0x20F0, FIRE_BIDI_NSM}, {0x2100, 0x2101, FIRE_BIDI_ON},
    {0x2103, 0x2106, FIRE_BIDI_ON}, {0x2108, 0x2109, FIRE_BIDI_ON}, {0x2114, 0x2114, FIRE_BIDI_ON}, {0x2116, 0x2118, FIRE_BIDI_ON}, {0x211E, 0x2123, FIRE_BIDI_ON},
    {0x2125, 0x2125, FIRE_BIDI_ON}, {0x2127, 0x2127, FIRE_BIDI_ON}, {0x2129, 0x2129, FIRE_BIDI_ON}, {0x212E, 0x212E, FIRE_BIDI_ET}, {0x213A, 0x213B, FIRE_BIDI_ON},
    {0x2140, 0x2144, FIRE_BIDI_ON}, {0x214A, 0x214D, FIRE_BIDI_ON}, {0x2150, 0x215F, FIRE_BIDI_ON}, {0x2189, 0x218B, FIRE_BIDI_ON}, {0x2190, 0x2211, FIRE_BIDI_ON},
    {0x2212, 0x2212, FIRE_BIDI_ES}, {0x2213, 0x2213, FIRE_BIDI_ET}, {0x2214, 0x2335, FIRE_BIDI_ON}, {0x237B, 0x2394, FIRE_BIDI_ON}, {0x2396, 0x2426, FIRE_BIDI_ON},
    {0x2440, 0x244A, FIRE_BIDI_ON}, {0x2460, 0x2487, FIRE_BIDI_ON}, {0x2488, 0x249B, FIRE_BIDI_EN}, {0x24EA, 0x26AB, FIRE_BIDI_ON}, {0x26AD, 0x27FF, FIRE_BIDI_ON},
    {0x2900, 0x2B73, FIRE_BIDI_ON}, {0x2B76, 0x2BFF, FIRE_BIDI_ON}, {0x2CEF, 0x2CF1, FIRE_BIDI_NSM}, {0x2DE0, 0x2DFF, FIRE_BIDI_NSM}, {0x2E00, 0x2E5D, FIRE_BIDI_ON},
    {0x2E80, 0x2FFB, FIRE_BIDI_ON}, {0x3000, 0x3000, FIRE_BIDI_WS}, {0x3001, 0x3004, FIRE_BIDI_ON}, {0x3008, 0x3020, FIRE_BIDI_ON}, {0x302A, 0x302D, FIRE_BIDI_NSM},
    {0x3030, 0x3030, FIRE_BIDI_ON}, {0x3099, 0x309A, FIRE_BIDI_NSM}, {0x309B, 0x309C, FIRE_BIDI_ON}, {0x30A0, 0x30A0, FIRE_BIDI_ON}, {0x30FB, 0x30FB, FIRE_BIDI_ON},
    {0xFB1D, 0xFB1D, FIRE_BIDI_R}, {0xFB1E, 0xFB1E, FIRE_BIDI_NSM}, {0xFB1F, 0xFB28, FIRE_BIDI_R}, {0xFB29, 0xFB29, FIRE_BIDI_ES}, {0xFB2A, 0xFB4F, FIRE_BIDI_R},
    {0xFB50, 0xFD3D, FIRE_BIDI_AL}, {0xFD3E, 0xFD4F, FIRE_BIDI_ON}, {0xFD50, 0xFDCF, FIRE_BIDI_AL}, {0xFDF0, 0xFDFC, FIRE_BIDI_AL}, {0xFDFD, 0xFDFF, FIRE_BIDI_ON},
    {0xFE00, 0xFE0F, FIRE_BIDI_NSM}, {0xFE10, 0xFE19, FIRE_BIDI_ON}, {0xFE20, 0xFE2F, FIRE_BIDI_NSM}, {0xFE30, 0xFE4F, FIRE_BIDI_ON}, {0xFE50, 0xFE50, FIRE_BIDI_CS},
    {0xFE51, 0xFE51, FIRE_BIDI_ON}, {0xFE52, 0xFE52, FIRE_BIDI_CS}, {0xFE54, 0xFE54, FIRE_BIDI_ON}, {0xFE55, 0xFE55, FIRE_BIDI_CS}, {0xFE56, 0xFE5E, FIRE_BIDI_ON},
    {0xFE5F, 0xFE5F, FIRE_BIDI_ET}, {0xFE60, 0xFE61, FIRE_BIDI_ON}, {0xFE62, 0xFE63, FIRE_BIDI_ES}, {0xFE64, 0xFE68, FIRE_BIDI_ON}, {0xFE69, 0xFE6A, FIRE_BIDI_ET},
    {0xFE6B, 0xFE6B, FIRE_BIDI_ON}, {0xFE70, 0xFEFE, FIRE_BIDI_AL}, {0xFEFF, 0xFEFF, FIRE_BIDI_BN}, {0xFF01, 0xFF02, FIRE_BIDI_ON}, {0xFF03, 0xFF05, FIRE_BIDI_ET},
    {0xFF06, 0xFF0A, FIRE_BIDI_ON}, {0xFF0B, 0xFF0B, FIRE_BIDI_ES}, {0xFF0C, 0xFF0C, FIRE_BIDI_CS}, {0xFF0D, 0xFF0D, FIRE_BIDI_ES}, {0xFF0E, 0xFF0F, FIRE_BIDI_CS},
    {0xFF10, 0xFF19, FIRE_BIDI_EN}, {0xFF1A, 0xFF1A, FIRE_BIDI_CS}, {0xFF1B, 0xFF20, FIRE_BIDI_ON}, {0xFF3B, 0xFF40, FIRE_BIDI_ON}, {0xFF5B, 0xFF65, FIRE_BIDI_ON},
    {0xFFE0, 0xFFE1, FIRE_BIDI_ET}, {0xFFE2, 0xFFE4, FIRE_BIDI_ON}, {0xFFE5, 0xFFE6, FIRE_BIDI_ET}, {0xFFE8, 0xFFEE, FIRE_BIDI_ON}, {0xFFF9, 0xFFFD, FIRE_BIDI_ON},
    {0x10800, 0x10CFF, FIRE_BIDI_R}, {0x10D00, 0x10D23, FIRE_BIDI_AL}, {0x10D24, 0x10D27, FIRE_BIDI_NSM}, {0x10D30, 0x10D39, FIRE_BIDI_AN}, {0x10E60, 0x10E7E, FIRE_BIDI_AN},
    {0x10E80, 0x10FFF, FIRE_BIDI_R}, {0x1D167, 0x1D169, FIRE_BIDI_NSM}, {0x1D173, 0x1D17A, FIRE_BIDI_BN}, {0x1D7CE, 0x1D7FF, FIRE_BIDI_EN}, {0x1E800, 0x1EC6F, FIRE_BIDI_R},
    {0x1EC70, 0x1ECBF, FIRE_BIDI_AL}, {0x1ED00, 0x1ED4F, FIRE_BIDI_AL}, {0x1EE00, 0x1EEFF, FIRE_BIDI_AL}, {0x1EF00, 0x1EFFF, FIRE_BIDI_R}, {0x1F000, 0x1F0FF, FIRE_BIDI_ON},
    {0x1F100, 0x1F10A, FIRE_BIDI_EN}, {0x1F10B, 0x1F10F, FIRE_BIDI_ON}, {0x1F12F, 0x1F12F, FIRE_BIDI_ON}, {0x1F16A, 0x1F16F, FIRE_BIDI_ON}, {0x1F1AD, 0x1F1AD, FIRE_BIDI_ON},
    {0x1F260, 0x1F265, FIRE_BIDI_ON}, {0x1F300, 0x1FBEF, FIRE_BIDI_ON}, {0x1FBF0, 0x1FBF9, FIRE_BIDI_EN}, {0xE0001, 0xE007F, FIRE_BIDI_BN}, {0xE0100, 0xE01EF, FIRE_BIDI_NSM}
};

static fire_gfx_int fire_uni_bidiClass(uint32_t cp) {
    if (cp >= 0x41 && cp <= 0x7A && (cp <= 0x5A || cp >= 0x61)) return FIRE_BIDI_L;
    if (fire_uni_isMark(cp) && !(cp >= 0x0900 && cp <= 0x0DFF)) {
        /* (marks of the scripts that are not in the table) */
        fire_gfx_int v = fire_uni_value(g_fireUniBidi, FIRE_UNI_COUNT(g_fireUniBidi), cp, -1);
        return v >= 0 ? v : FIRE_BIDI_NSM;
    }
    return fire_uni_value(g_fireUniBidi, FIRE_UNI_COUNT(g_fireUniBidi), cp, FIRE_BIDI_L);
}
static fire_gfx_int fire_uni_isRtlClass(fire_gfx_int c) { return c == FIRE_BIDI_R || c == FIRE_BIDI_AL || c == FIRE_BIDI_AN; }

/* Does the text need the bidirectional algorithm at all (a character of a right-to-left script or an Arabic number)? */
static fire_gfx_int fire_uni_needsBidi(const uint32_t* cps, uint32_t n) {
    uint32_t i;
    for (i = 0; i < n; i++) if (cps[i] >= 0x0590 && fire_uni_isRtlClass(fire_uni_bidiClass(cps[i]))) return 1;
    return 0;
}

static uint32_t fire_uni_mirror(uint32_t cp);

/* (the paired brackets of N0) */
static fire_gfx_int fire_uni_isOpening(uint32_t c) {
    return c == 0x28 || c == 0x5B || c == 0x7B || c == 0x2045 || c == 0x207D || c == 0x208D || c == 0x2308 || c == 0x230A || c == 0x2329 || c == 0x27E6 || c == 0x27E8
        || (c >= 0x3008 && c <= 0x3010 && !(c & 1)) || c == 0xFF08 || c == 0xFF3B || c == 0xFF5B;
}
static fire_gfx_int fire_uni_isClosing(uint32_t c) {
    return c == 0x29 || c == 0x5D || c == 0x7D || c == 0x2046 || c == 0x207E || c == 0x208E || c == 0x2309 || c == 0x230B || c == 0x232A || c == 0x27E7 || c == 0x27E9
        || (c >= 0x3009 && c <= 0x3011 && (c & 1)) || c == 0xFF09 || c == 0xFF3D || c == 0xFF5D;
}

/* The embedding levels of the characters of one line (`levels`, n entries; `types` n bytes of scratch): the paragraph level from the first strong character (P2, P3),
 * the weak and neutral types resolved (W1-W7, N1, N2), the implicit levels (I1, I2) and the whitespace at the end of the line at the paragraph level (L1). The explicit
 * embeddings and isolates (LRE ... PDI) are ignored (as boundary neutrals). The paragraph level is returned. */
static fire_gfx_int fire_uni_bidiLevels(const uint32_t* cps, uint32_t n, uint8_t* levels, uint8_t* types) {
    uint32_t i, k;
    fire_gfx_int para = 0, last;
    for (i = 0; i < n; i++) types[i] = (uint8_t)fire_uni_bidiClass(cps[i]);
    for (i = 0; i < n; i++) if (types[i] == FIRE_BIDI_L || types[i] == FIRE_BIDI_R || types[i] == FIRE_BIDI_AL) { para = types[i] == FIRE_BIDI_L ? 0 : 1; break; }
    /* X9: the boundary neutrals take the type of the character before them (so that they do not split sequences) */
    for (i = 0; i < n; i++) if (types[i] == FIRE_BIDI_BN) types[i] = i > 0 ? types[i - 1] : (uint8_t)(para ? FIRE_BIDI_R : FIRE_BIDI_L);
    /* W1: NSM takes the type before it */
    for (i = 0; i < n; i++) if (types[i] == FIRE_BIDI_NSM) types[i] = i > 0 ? types[i - 1] : (uint8_t)(para ? FIRE_BIDI_R : FIRE_BIDI_L);
    /* W2: EN after AL is AN; W3: AL is R */
    last = para ? FIRE_BIDI_R : FIRE_BIDI_L;
    for (i = 0; i < n; i++) {
        if (types[i] == FIRE_BIDI_L || types[i] == FIRE_BIDI_R || types[i] == FIRE_BIDI_AL) last = types[i];
        else if (types[i] == FIRE_BIDI_EN && last == FIRE_BIDI_AL) types[i] = FIRE_BIDI_AN;
    }
    for (i = 0; i < n; i++) if (types[i] == FIRE_BIDI_AL) types[i] = FIRE_BIDI_R;
    /* W4: a single separator between two numbers of a kind */
    for (i = 1; i + 1 < n; i++) {
        if (types[i] == FIRE_BIDI_ES && types[i - 1] == FIRE_BIDI_EN && types[i + 1] == FIRE_BIDI_EN) types[i] = FIRE_BIDI_EN;
        else if (types[i] == FIRE_BIDI_CS && types[i - 1] == FIRE_BIDI_EN && types[i + 1] == FIRE_BIDI_EN) types[i] = FIRE_BIDI_EN;
        else if (types[i] == FIRE_BIDI_CS && types[i - 1] == FIRE_BIDI_AN && types[i + 1] == FIRE_BIDI_AN) types[i] = FIRE_BIDI_AN;
    }
    /* W5: terminators next to a European number are numbers */
    for (i = 0; i < n; i++) {
        if (types[i] != FIRE_BIDI_ET) continue;
        k = i;
        while (k < n && types[k] == FIRE_BIDI_ET) k++;
        if ((i > 0 && types[i - 1] == FIRE_BIDI_EN) || (k < n && types[k] == FIRE_BIDI_EN)) { uint32_t j; for (j = i; j < k; j++) types[j] = FIRE_BIDI_EN; }
        i = k > i ? k - 1 : i;
    }
    /* W6: the remaining separators and terminators are neutral */
    for (i = 0; i < n; i++) if (types[i] == FIRE_BIDI_ES || types[i] == FIRE_BIDI_ET || types[i] == FIRE_BIDI_CS) types[i] = FIRE_BIDI_ON;
    /* W7: EN after L (or at the start of a left-to-right paragraph) is L */
    last = para ? FIRE_BIDI_R : FIRE_BIDI_L;
    for (i = 0; i < n; i++) {
        if (types[i] == FIRE_BIDI_L || types[i] == FIRE_BIDI_R) last = types[i];
        else if (types[i] == FIRE_BIDI_EN && last == FIRE_BIDI_L) types[i] = FIRE_BIDI_L;
    }
    /* N0: a pair of brackets takes the direction of what is inside it - the paragraph's if that is inside, else the other one when the text before the pair has it */
    {
        uint32_t stack[63], opens[64], closes[64];
        fire_gfx_int depth = 0, pairs = 0, p, e = para ? FIRE_BIDI_R : FIRE_BIDI_L;
        for (i = 0; i < n && pairs < 64; i++) {
            uint32_t c = cps[i];
            if (types[i] != FIRE_BIDI_ON) continue;
            if (fire_uni_isOpening(c)) { if (depth < 63) stack[depth++] = i; else break; }
            else if (fire_uni_isClosing(c)) {
                fire_gfx_int d;
                for (d = depth - 1; d >= 0; d--) if (fire_uni_mirror(cps[stack[d]]) == c) break;
                if (d >= 0) { opens[pairs] = stack[d]; closes[pairs] = i; pairs++; depth = d; }
            }
        }
        /* (in the order of the opening brackets) */
        for (p = 1; p < pairs; p++) {
            uint32_t o = opens[p], c = closes[p];
            fire_gfx_int q = p - 1;
            while (q >= 0 && opens[q] > o) { opens[q + 1] = opens[q]; closes[q + 1] = closes[q]; q--; }
            opens[q + 1] = o; closes[q + 1] = c;
        }
        for (p = 0; p < pairs; p++) {
            fire_gfx_int sameDir = 0, other = 0, set = -1;
            for (k = opens[p] + 1; k < closes[p]; k++) {
                fire_gfx_int t = types[k] == FIRE_BIDI_L ? FIRE_BIDI_L : (types[k] == FIRE_BIDI_R || types[k] == FIRE_BIDI_EN || types[k] == FIRE_BIDI_AN) ? FIRE_BIDI_R : -1;
                if (t == e) sameDir = 1; else if (t >= 0) other = 1;
            }
            if (sameDir) set = e;
            else if (other) {
                fire_gfx_int before = e;
                for (k = opens[p]; k > 0; k--) {
                    fire_gfx_int t = types[k - 1];
                    if (t == FIRE_BIDI_L) { before = FIRE_BIDI_L; break; }
                    if (t == FIRE_BIDI_R || t == FIRE_BIDI_EN || t == FIRE_BIDI_AN) { before = FIRE_BIDI_R; break; }
                }
                set = before != e ? before : e;
            }
            if (set >= 0) { types[opens[p]] = (uint8_t)set; types[closes[p]] = (uint8_t)set; }
        }
    }
    /* N1, N2: neutrals between characters of the same direction take it (numbers count as R), the others the paragraph's */
    for (i = 0; i < n; i++) {
        fire_gfx_int before, after, t = types[i];
        uint32_t j;
        if (!(t == FIRE_BIDI_ON || t == FIRE_BIDI_WS || t == FIRE_BIDI_S || t == FIRE_BIDI_B)) continue;
        k = i;
        while (k < n && (types[k] == FIRE_BIDI_ON || types[k] == FIRE_BIDI_WS || types[k] == FIRE_BIDI_S || types[k] == FIRE_BIDI_B)) k++;
        before = i == 0 ? (para ? FIRE_BIDI_R : FIRE_BIDI_L) : (types[i - 1] == FIRE_BIDI_L ? FIRE_BIDI_L : FIRE_BIDI_R);
        after = k >= n ? (para ? FIRE_BIDI_R : FIRE_BIDI_L) : (types[k] == FIRE_BIDI_L ? FIRE_BIDI_L : FIRE_BIDI_R);
        for (j = i; j < k; j++) types[j] = (uint8_t)(before == after ? before : (para ? FIRE_BIDI_R : FIRE_BIDI_L));
        i = k - 1;
    }
    /* I1, I2 */
    for (i = 0; i < n; i++) {
        fire_gfx_int t = types[i], level = para;
        if (para == 0) level = t == FIRE_BIDI_R ? 1 : (t == FIRE_BIDI_AN || t == FIRE_BIDI_EN) ? 2 : 0;
        else level = (t == FIRE_BIDI_L || t == FIRE_BIDI_EN || t == FIRE_BIDI_AN) ? 2 : 1;
        levels[i] = (uint8_t)level;
    }
    /* L1: whitespace (and tabs) at the end of the line go back to the paragraph level */
    for (i = n; i > 0; i--) {
        fire_gfx_int c = fire_uni_bidiClass(cps[i - 1]);
        if (c != FIRE_BIDI_WS && c != FIRE_BIDI_S && c != FIRE_BIDI_BN) break;
        levels[i - 1] = (uint8_t)para;
    }
    return para;
}

/* L2: the visual order of the characters (`order[visual] = logical`) from their levels. */
static void fire_uni_bidiOrder(const uint8_t* levels, uint32_t n, uint32_t* order) {
    uint32_t i;
    fire_gfx_int high = 0, lowOdd = 255, level;
    for (i = 0; i < n; i++) {
        order[i] = i;
        if (levels[i] > high) high = levels[i];
        if ((levels[i] & 1) && levels[i] < lowOdd) lowOdd = levels[i];
    }
    for (level = high; level >= lowOdd && level > 0; level--) {
        i = 0;
        while (i < n) {
            uint32_t a, b;
            if (levels[order[i]] < level) { i++; continue; }
            a = i;
            while (i < n && levels[order[i]] >= level) i++;
            b = i - 1;
            while (a < b) { uint32_t t = order[a]; order[a] = order[b]; order[b] = t; a++; b--; }
        }
    }
}

/* The mirror of a bracket (in a right-to-left run): its partner, or the character itself. */
static uint32_t fire_uni_mirror(uint32_t cp) {
    static const uint32_t pairs[][2] = {
        {0x28, 0x29}, {0x3C, 0x3E}, {0x5B, 0x5D}, {0x7B, 0x7D}, {0xAB, 0xBB}, {0x2039, 0x203A}, {0x2045, 0x2046}, {0x207D, 0x207E}, {0x208D, 0x208E},
        {0x2208, 0x220B}, {0x2264, 0x2265}, {0x226A, 0x226B}, {0x2282, 0x2283}, {0x2286, 0x2287}, {0x2308, 0x2309}, {0x230A, 0x230B}, {0x2329, 0x232A},
        {0x27E6, 0x27E7}, {0x27E8, 0x27E9}, {0x3008, 0x3009}, {0x300A, 0x300B}, {0x300C, 0x300D}, {0x300E, 0x300F}, {0x3010, 0x3011}, {0xFF08, 0xFF09},
        {0xFF3B, 0xFF3D}, {0xFF5B, 0xFF5D}
    };
    fire_gfx_size i;
    for (i = 0; i < sizeof pairs / sizeof pairs[0]; i++) {
        if (pairs[i][0] == cp) return pairs[i][1];
        if (pairs[i][1] == cp) return pairs[i][0];
    }
    return cp;
}

/* ---- Arabic joining: the type of a character and the form it takes ---- */
enum { FIRE_JOIN_U, FIRE_JOIN_R, FIRE_JOIN_D, FIRE_JOIN_C, FIRE_JOIN_T };
enum { FIRE_FORM_NONE, FIRE_FORM_ISOL, FIRE_FORM_FINA, FIRE_FORM_MEDI, FIRE_FORM_INIT };

static const FireUniRangeV g_fireUniJoining[] = {
    {0x0620, 0x0620, FIRE_JOIN_D}, {0x0622, 0x0625, FIRE_JOIN_R}, {0x0626, 0x0626, FIRE_JOIN_D}, {0x0627, 0x0627, FIRE_JOIN_R}, {0x0628, 0x0628, FIRE_JOIN_D},
    {0x0629, 0x0629, FIRE_JOIN_R}, {0x062A, 0x062E, FIRE_JOIN_D}, {0x062F, 0x0632, FIRE_JOIN_R}, {0x0633, 0x063F, FIRE_JOIN_D}, {0x0640, 0x0640, FIRE_JOIN_C},
    {0x0641, 0x0647, FIRE_JOIN_D}, {0x0648, 0x0648, FIRE_JOIN_R}, {0x0649, 0x064A, FIRE_JOIN_D}, {0x066E, 0x066F, FIRE_JOIN_D}, {0x0671, 0x0673, FIRE_JOIN_R},
    {0x0675, 0x0677, FIRE_JOIN_R}, {0x0678, 0x0687, FIRE_JOIN_D}, {0x0688, 0x0699, FIRE_JOIN_R}, {0x069A, 0x06BF, FIRE_JOIN_D}, {0x06C0, 0x06C0, FIRE_JOIN_R},
    {0x06C1, 0x06C2, FIRE_JOIN_D}, {0x06C3, 0x06CB, FIRE_JOIN_R}, {0x06CC, 0x06CC, FIRE_JOIN_D}, {0x06CD, 0x06CD, FIRE_JOIN_R}, {0x06CE, 0x06CE, FIRE_JOIN_D},
    {0x06CF, 0x06CF, FIRE_JOIN_R}, {0x06D0, 0x06D1, FIRE_JOIN_D}, {0x06D2, 0x06D3, FIRE_JOIN_R}, {0x06D5, 0x06D5, FIRE_JOIN_R}, {0x06EE, 0x06EF, FIRE_JOIN_R},
    {0x06FA, 0x06FC, FIRE_JOIN_D}, {0x06FF, 0x06FF, FIRE_JOIN_D}, {0x0710, 0x0710, FIRE_JOIN_R}, {0x0712, 0x0714, FIRE_JOIN_D}, {0x0715, 0x0719, FIRE_JOIN_R},
    {0x071A, 0x071D, FIRE_JOIN_D}, {0x071E, 0x071E, FIRE_JOIN_R}, {0x071F, 0x0727, FIRE_JOIN_D}, {0x0728, 0x0728, FIRE_JOIN_R}, {0x0729, 0x0729, FIRE_JOIN_D},
    {0x072A, 0x072A, FIRE_JOIN_R}, {0x072B, 0x072B, FIRE_JOIN_D}, {0x072C, 0x072C, FIRE_JOIN_R}, {0x072D, 0x072E, FIRE_JOIN_D}, {0x072F, 0x072F, FIRE_JOIN_R},
    {0x074D, 0x074D, FIRE_JOIN_R}, {0x074E, 0x0758, FIRE_JOIN_D}, {0x0759, 0x075B, FIRE_JOIN_R}, {0x075C, 0x076A, FIRE_JOIN_D}, {0x076B, 0x076C, FIRE_JOIN_R},
    {0x076D, 0x0770, FIRE_JOIN_D}, {0x0771, 0x0771, FIRE_JOIN_R}, {0x0772, 0x0772, FIRE_JOIN_D}, {0x0773, 0x0774, FIRE_JOIN_R}, {0x0775, 0x0777, FIRE_JOIN_D},
    {0x0778, 0x0779, FIRE_JOIN_R}, {0x077A, 0x077F, FIRE_JOIN_D}, {0x08A0, 0x08A9, FIRE_JOIN_D}, {0x08AA, 0x08AC, FIRE_JOIN_R}, {0x08AE, 0x08AE, FIRE_JOIN_R},
    {0x08AF, 0x08B0, FIRE_JOIN_D}, {0x08B1, 0x08B2, FIRE_JOIN_R}, {0x08B3, 0x08B8, FIRE_JOIN_D}, {0x08B9, 0x08B9, FIRE_JOIN_R}, {0x08BA, 0x08C8, FIRE_JOIN_D},
    {0x200D, 0x200D, FIRE_JOIN_C}
};
static fire_gfx_int fire_uni_joining(uint32_t cp) {
    if (cp < 0x0600 || cp > 0x200D) return FIRE_JOIN_U;
    if (fire_uni_isMark(cp)) return FIRE_JOIN_T;
    return fire_uni_value(g_fireUniJoining, FIRE_UNI_COUNT(g_fireUniJoining), cp, FIRE_JOIN_U);
}

/* The forms of the characters of a run in logical order (`forms`, n bytes): FIRE_FORM_* for a joining character, FIRE_FORM_NONE for the others. */
static void fire_uni_arabicForms(const uint32_t* cps, uint32_t n, uint8_t* forms) {
    uint32_t i;
    fire_gfx_int prevJoins = 0;   /* (the character before - to the right - joins towards this one) */
    fire_gfx_int prevIndex = -1;
    for (i = 0; i < n; i++) forms[i] = FIRE_FORM_NONE;
    for (i = 0; i < n; i++) {
        fire_gfx_int t = fire_uni_joining(cps[i]);
        if (t == FIRE_JOIN_T) continue;
        if (t == FIRE_JOIN_R || t == FIRE_JOIN_D) forms[i] = (uint8_t)(prevJoins ? FIRE_FORM_FINA : FIRE_FORM_ISOL);
        /* the one before becomes initial / medial when this one joins on its right side */
        if (prevJoins && prevIndex >= 0 && (t == FIRE_JOIN_R || t == FIRE_JOIN_D || t == FIRE_JOIN_C)) {
            if (forms[prevIndex] == FIRE_FORM_ISOL) forms[prevIndex] = FIRE_FORM_INIT;
            else if (forms[prevIndex] == FIRE_FORM_FINA) forms[prevIndex] = FIRE_FORM_MEDI;
        }
        prevJoins = t == FIRE_JOIN_D || t == FIRE_JOIN_C;
        prevIndex = (fire_gfx_int)i;
        if (t == FIRE_JOIN_U) prevIndex = -1;
    }
}

/* ---- scripts (for the OpenType features of a run) ---- */
enum { FIRE_SCRIPT_COMMON, FIRE_SCRIPT_LATIN, FIRE_SCRIPT_GREEK, FIRE_SCRIPT_CYRILLIC, FIRE_SCRIPT_HEBREW, FIRE_SCRIPT_ARABIC, FIRE_SCRIPT_HAN, FIRE_SCRIPT_KANA,
       FIRE_SCRIPT_HANGUL, FIRE_SCRIPT_THAI, FIRE_SCRIPT_DEVANAGARI, FIRE_SCRIPT_OTHER };
static fire_gfx_int fire_uni_script(uint32_t cp) {
    if (cp < 0x41) return FIRE_SCRIPT_COMMON;
    if (cp < 0x0250) return ((cp >= 0x41 && cp <= 0x5A) || (cp >= 0x61 && cp <= 0x7A) || cp >= 0xC0) && cp != 0xD7 && cp != 0xF7 ? FIRE_SCRIPT_LATIN : FIRE_SCRIPT_COMMON;
    if (cp >= 0x1E00 && cp <= 0x1EFF) return FIRE_SCRIPT_LATIN;
    if (cp >= 0x0370 && cp <= 0x03FF) return FIRE_SCRIPT_GREEK;
    if (cp >= 0x1F00 && cp <= 0x1FFF) return FIRE_SCRIPT_GREEK;
    if (cp >= 0x0400 && cp <= 0x052F) return FIRE_SCRIPT_CYRILLIC;
    if (cp >= 0x0590 && cp <= 0x05FF) return FIRE_SCRIPT_HEBREW;
    if (cp >= 0xFB1D && cp <= 0xFB4F) return FIRE_SCRIPT_HEBREW;
    if ((cp >= 0x0600 && cp <= 0x06FF) || (cp >= 0x0750 && cp <= 0x077F) || (cp >= 0x08A0 && cp <= 0x08FF) || (cp >= 0xFB50 && cp <= 0xFDFF) || (cp >= 0xFE70 && cp <= 0xFEFF))
        return cp == 0x060C || cp == 0x061B || cp == 0x061F || cp == 0x0640 ? FIRE_SCRIPT_COMMON : FIRE_SCRIPT_ARABIC;
    if (cp >= 0x0900 && cp <= 0x097F) return FIRE_SCRIPT_DEVANAGARI;
    if (cp >= 0x0E00 && cp <= 0x0E7F) return FIRE_SCRIPT_THAI;
    if ((cp >= 0x1100 && cp <= 0x11FF) || (cp >= 0x3130 && cp <= 0x318F) || (cp >= 0xAC00 && cp <= 0xD7FF)) return FIRE_SCRIPT_HANGUL;
    if ((cp >= 0x3040 && cp <= 0x30FF) || (cp >= 0x31F0 && cp <= 0x31FF)) return FIRE_SCRIPT_KANA;
    if ((cp >= 0x2E80 && cp <= 0x2FDF) || (cp >= 0x3400 && cp <= 0x9FFF) || (cp >= 0xF900 && cp <= 0xFAFF) || (cp >= 0x20000 && cp <= 0x3FFFF)) return FIRE_SCRIPT_HAN;
    if ((cp >= 0x2000 && cp <= 0x2BFF) || (cp >= 0x3000 && cp <= 0x303F) || (cp >= 0xFE30 && cp <= 0xFE4F) || (cp >= 0xFF00 && cp <= 0xFFEF) || (cp >= 0x1F000 && cp <= 0x1FBFF))
        return FIRE_SCRIPT_COMMON;
    if (fire_uni_isMark(cp)) return FIRE_SCRIPT_COMMON;
    return FIRE_SCRIPT_OTHER;
}

#endif
