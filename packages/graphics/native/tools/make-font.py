#!/usr/bin/env python3
"""Makes ../fire_gfx_font.h: the glyphs of the built-in fonts 8x14 (IBM EGA), 8x8 (IBM CGA) and 8x16 (IBM VGA) and which character has which.

The first 256 glyphs are code page 437; they stay as they are in the file (the small targets have no others). Behind them come the characters which the
"Plus" fonts of the Ultimate Oldschool PC Font Pack (https://int10h.org/oldschool-pc-fonts/, PxPlus_IBM_EGA_8x14.ttf, PxPlus_IBM_CGA.ttf, PxPlus_IBM_VGA_8x16.ttf) have
beyond it: Latin for the languages of Europe and Turkish, Greek, Cyrillic, Hebrew letters, signs. Their pixels are exact squares at 16 pixels (8x8: 8 pixels).
Needs fontTools and Pillow. Run: python3 make-font.py <folder with the three files>. make-font-scale.py is not needed after it: it looks at the first 256 only.
"""
import os, re, sys, unicodedata
from fontTools.ttLib import TTFont
from PIL import Image, ImageDraw, ImageFont

here = os.path.dirname(os.path.abspath(__file__))
target = os.path.join(here, "..", "fire_gfx_font.h")
FONTS = (("8x14", 14, 16, "PxPlus_IBM_EGA_8x14.ttf"), ("8x8", 8, 8, "PxPlus_IBM_CGA.ttf"), ("8x16", 16, 16, "PxPlus_IBM_VGA_8x16.ttf"))
# code page 437: the pictures of the control characters, the house at 127, the rest as Python knows it
LOW = "\0☺☻♥♦♣♠•◘○◙♂♀♪♫☼►◄↕‼¶§▬↨↑↓→←∟↔▲▼"
# These stick out of the cell by one row, at the top or (cedillas) at the bottom: the row that is left out, counted from the top of the cell (-1: the one above it). In 8x16
# and 8x14 one of equal rows or of the accent; in 8x8 the empty one below the accent, as IBM's own letters with accents have none.
LEFT_OUT = {"8x16": {"ÀÁÂǾ": 10}, "8x14": {"ÀÁ": -1, "Â": 1, "ĺ": 8, "Ů": 9, "Ǿ": 7, "ΐΰ": 3},
            "8x8": {"ÀÁÄÒÓÖǿЌЙ": 0, "ÔĈĴ": 1, "ŅņŖ": 8}}
# These are in code page 437, but the "Plus" fonts draw them differently, to match the other letters: they have a second glyph behind the 256. The signs that have code points of
# their own (the sum, the ohm, the micro sign) keep the glyph of the code page. The small targets have that one only.
REDRAWN = "ÄÖßαΓπΣστΦΘΩδφε"
# letters with an accent the fonts do not have: drawn as the letter without it (the ranges of the table)
BASES = ((0x01A0, 0x0233), (0x1E00, 0x1EF9))


def character(c):
    return LOW[c] if c < 32 else "⌂" if c == 127 else bytes([c]).decode("cp437")


def glyph(font, name, height, cp):
    """The rows of the character as bytes; it lies at (8, 4) of the picture, so that what sticks out of the cell is seen"""
    image = Image.new("1", (24, height + 8), 0)
    draw = ImageDraw.Draw(image)
    draw.fontmode = "1"
    draw.text((8, 4), chr(cp), font=font, fill=1)
    rows = [sum(1 << (23 - x) for x in range(24) if image.getpixel((x, y))) for y in range(height + 8)]
    if any(row & ~0xFF00 for row in rows):
        sys.exit("%s: U+%04X is wider than its cell" % (name, cp))
    rows = [row >> 8 for row in rows]
    without = [row for letters, row in LEFT_OUT[name].items() if chr(cp) in letters]
    if without:
        at = 4 + without[0]
        rows = rows[:at] + rows[at + 1:] + [0] if without[0] >= height else [0] + rows[:at] + rows[at + 1:]
    if any(rows[:4]) or any(rows[4 + height:]):
        sys.exit("%s: U+%04X is higher than its cell" % (name, cp))
    return tuple(rows[4:4 + height])


def base(cp):
    """the letter without its accents, 0: none"""
    text = unicodedata.normalize("NFD", chr(cp))
    first = {"Ơ": "O", "ơ": "o", "Ư": "U", "ư": "u"}.get(text[0], text[0])
    return ord(first) if ord(first) < 0x80 and first.isalpha() and (len(text) > 1 or first != text[0]) else 0


def table(rows, per):
    return ["    " + ", ".join(rows[i:i + per]) + "," for i in range(0, len(rows), per)]


old = open(target, encoding="utf-8").read()
glyphs, fonts, known = {}, {}, None
for name, height, size, file in FONTS:
    body = old[old.index("g_fireGfxGlyphs%s[" % name):]
    glyphs[name] = [tuple(int(x, 16) for x in g.split(", ")) for g in re.findall(r"\{((?:0x[0-9a-f]{2}(?:, )?){%d})\}" % height, body)[:256]]
    path = os.path.join(sys.argv[1], file)
    fonts[name] = ImageFont.truetype(path, size, layout_engine=ImageFont.Layout.BASIC)
    cmap = set(TTFont(path).getBestCmap())
    known = cmap if known is None else known & cmap


# code page 437 by code point: the table of the small targets (the glyphs in hexadecimal) stays as it is in the file; the pictures of the control characters are the same characters in Unicode
few = [tuple(int(x, 16) for x in pair) for pair in re.findall(r"\{0x([0-9A-F]{4}), 0x([0-9A-F]{2})\}", old[old.index("g_fireGfxCharacters[]"):])]
index = {cp: c for cp, c in few if cp != 0x20AC and chr(cp) not in REDRAWN}   # (the euro sign: the epsilon there)
index.update({ord(character(c)): c for c in (*range(1, 32), 127)})
seen = {}
for c in range(256):
    seen.setdefault(tuple(glyphs[name][c] for name in glyphs), c)
new = []
for cp in sorted(known):
    if cp < 0x80 or cp in index:
        continue
    pixels = tuple(glyph(fonts[name], name, height, cp) for name, height, _, _ in FONTS)
    if pixels not in seen:   # (many letters look alike: the A of Latin, Greek and Cyrillic)
        seen[pixels] = 256 + len(new)
        new.append(cp)
        for (name, _, _, _), rows in zip(FONTS, pixels):
            glyphs[name].append(rows)
    index[cp] = seen[pixels]
index[ord("ẞ")] = index[ord("ß")]   # (the fonts have no large one)
pairs = sorted(index.items())
bases = [[0 if cp in index else base(cp) for cp in range(first, last + 1)] for first, last in BASES]


def pixels(name, rows, first):
    out = []
    for i, g in enumerate(rows, first):
        note = "" if i < 256 else "   /* %s */" % chr(new[i - 256])
        out.append("    {" + ", ".join("0x%02x" % row for row in g) + "}," + note)
    return out


out = ["""/* Generated by tools/make-font.py - do not edit. The built-in bitmap fonts 8x14, 8x8 and 8x16: one byte per row, the highest bit is the leftmost pixel. The first 256 glyphs
 * are code page 437, then come the other characters (fire_gfx_character says which glyph a character has). The IBM EGA, CGA and VGA fonts of the Ultimate Oldschool PC Font
 * Pack by VileR (int10h.org), CC BY-SA 4.0, see LICENSE-oldschool-fonts.md next to this file. The tables are `const`: they stay in flash on a microcontroller. Small boards
 * and 16-bit targets have the 256 characters in 8x14 and 8x8 only (FIRE_GFX_FEW_FONTS): there the glyphs of 8x14 are drawn in the cells of 8x16. */
#ifndef FIRE_GFX_FONT_H
#define FIRE_GFX_FONT_H

#include <limits.h>
#include <stdint.h>

#if !defined(FIRE_GFX_FEW_FONTS) && (defined(ESP_PLATFORM) || defined(FIRE_GFX_SMALL_CACHE) || INT_MAX < 0x7FFFFFFF)
#define FIRE_GFX_FEW_FONTS 1
#endif
#ifndef FIRE_GFX_FEW_FONTS
enum { FIRE_GFX_GLYPHS = %d };
#else
enum { FIRE_GFX_GLYPHS = 256 };
#endif
""" % len(glyphs["8x14"])]
for name, height, _, _ in FONTS:
    if name == "8x16":
        out.append("#ifndef FIRE_GFX_FEW_FONTS")
    out.append("static const uint8_t g_fireGfxGlyphs%s[FIRE_GFX_GLYPHS][%d] = {" % (name, height))
    out += pixels(name, glyphs[name][:256], 0)
    if name != "8x16":
        out.append("#ifndef FIRE_GFX_FEW_FONTS")
    out += pixels(name, glyphs[name][256:], 256)
    if name != "8x16":
        out.append("#endif")
    out.append("};")
    if name == "8x16":
        out.append("#endif")
    out.append("")
out += ["/* Unicode -> glyph, sorted by code point for a binary search (an 'ä' U+00E4 is glyph 0x84). */", "static const uint16_t g_fireGfxCharacters[][2] = {",
        "#ifndef FIRE_GFX_FEW_FONTS"]
out += table(["{0x%04X, %d}" % p for p in pairs], 10)
out += ["#else   /* (code page 437; the euro sign, which it lacks, takes the closest shape) */"]
out += table(["{0x%04X, 0x%02X}" % p for p in few], 8)
out += ["#endif", "};", "", "#ifndef FIRE_GFX_FEW_FONTS",
        "/* Letters with an accent that the fonts do not have (Vietnamese, for example): the letter without it, 0: none. */"]
for (first, last), row in zip(BASES, bases):
    out.append("static const char g_fireGfxBases%04X[] = {" % first)
    out += table(["'%c'" % c if c else "0" for c in row], 40)
    out.append("};")
out += ["static uint32_t fire_gfx_letterWithoutAccent(uint32_t cp) {"]
for first, _ in BASES:
    out.append("    if (cp >= 0x%04X && cp < 0x%04X + sizeof g_fireGfxBases%04X && g_fireGfxBases%04X[cp - 0x%04X] != 0) return (uint32_t)g_fireGfxBases%04X[cp - 0x%04X];" % ((first,) * 7))
out += ["    return '?';", "}", "#endif", "", """/* The glyph of a character in the built-in bitmap fonts (less than FIRE_GFX_GLYPHS). ASCII and the control range (the symbols of code page 437) are themselves; '?': there is none. */
static uint32_t fire_gfx_character(uint32_t cp) {
    int lo = 0, hi = (int)(sizeof(g_fireGfxCharacters) / sizeof(g_fireGfxCharacters[0])) - 1;
    if (cp < 0x80) return cp;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (g_fireGfxCharacters[mid][0] == cp) return g_fireGfxCharacters[mid][1];
        if (g_fireGfxCharacters[mid][0] < cp) lo = mid + 1; else hi = mid - 1;
    }
#ifndef FIRE_GFX_FEW_FONTS
    return fire_gfx_letterWithoutAccent(cp);
#else
    return '?';
#endif
}

#endif
"""]
open(target, "w", encoding="utf-8", newline="\n").write("\n".join(out))
count = len(glyphs["8x14"])
print("%d glyphs, %d characters beyond ASCII; %d bytes of glyphs, %d of the table, %d of letters without accent"
      % (count, len(pairs), count * (14 + 8 + 16), 4 * len(pairs), sum(map(len, bases))))
