#!/usr/bin/env python3
"""Makes ../fire_gfx_fontscale.h: which rows and columns of the built-in bitmap fonts (fire_gfx_font.h) are drawn how often when the text gets another size.

Plain nearest neighbour takes every k-th row, whatever is on it: the bar of an `e` or the foot of an `E` is lost at one size and there at the next. Here the choice is
made once for each size and font, for all characters alike (so the letters keep one baseline), from what is on the lines of the letters:
  smaller   the rows (columns) that are kept are those that lose least - a stroke of a letter that would vanish altogether costs most;
  larger    a row (column) drawn once more is one that lengthens strokes rather than thickens them, and they are spread evenly.
Sizes above twice the font repeat the choice on top of whole copies. Run it after a change of the font: python3 make-font-scale.py
"""
import itertools, os, re

here = os.path.dirname(os.path.abspath(__file__))
source = open(os.path.join(here, "..", "fire_gfx_font.h"), encoding="utf-8").read()


def glyphs(name, rows):
    body = source[source.index("g_fireGfxGlyphs" + name + "[256]"):]
    found = re.findall(r"\{((?:0x[0-9a-f]{2}(?:, )?){%d})\}" % rows, body)[:256]
    return [[int(x, 16) for x in g.split(", ")] for g in found]


# how much a character counts: the letters of running text most, capitals and digits less, the signs least (no frames, no blocks: they are lines right through)
def weight(c):
    ch = bytes([c]).decode("cp437")
    if c < 33 or c == 127 or 0xB0 <= c <= 0xDF:
        return 0
    if ch in "etaoinsrhldcumfpgwybvkxjqz":
        return 6 if ch in "etaoinsrhl" else 4
    return 3 if ch.isalnum() and c < 128 else 1


def lines_of(font, columns):
    out = []
    for c, g in enumerate(font):
        w = weight(c)
        if w == 0:
            continue
        if columns:
            out.append((w, [tuple((row >> (7 - x)) & 1 for row in g) for x in range(8)]))
        else:
            out.append((w, [tuple((row >> (7 - x)) & 1 for x in range(8)) for row in g]))
    return out


def runs(lines):
    """[(first, last)] of equal lines that follow each other"""
    out, a = [], 0
    for i in range(1, len(lines) + 1):
        if i == len(lines) or lines[i] != lines[a]:
            out.append((a, i - 1))
            a = i
    return out


def differ(a, b):
    return sum(x != y for x, y in zip(a, b))


def spread(chosen, n):
    """how unevenly `chosen` lie among n lines"""
    k = len(chosen)
    return sum(((i + 0.5) * n / k - 0.5 - c) ** 2 for i, c in enumerate(chosen)) / k


def tables(items, n, wrap):
    """(smaller[1..n-1]: the lines kept, larger[1..n-1]: the lines drawn once more)"""
    blank = tuple([0] * len(items[0][1][0]))
    # what it costs when a run of equal lines vanishes (by the mask of the run), what when a line is doubled
    vanish, double, total = {}, [0.0] * n, sum(w for w, _ in items)
    for w, lines in items:
        rs = runs(lines)
        for i, (a, b) in enumerate(rs):
            before = lines[a - 1] if a > 0 else (lines[n - 1] if wrap else blank)
            after = lines[b + 1] if b + 1 < n else (lines[0] if wrap else blank)
            if lines[a] == blank and not wrap and (a == 0 or b == n - 1):
                continue  # (the room above and below)
            cost = w * min(differ(lines[a], before), differ(lines[a], after))
            mask = sum(1 << k for k in range(a, b + 1))
            vanish[mask] = vanish.get(mask, 0) + cost
            # a stroke across (more set than the lines beside it) gets thick, a stroke along gets longer
            ink = sum(lines[a]) - min(sum(before), sum(after))
            for k in range(a, b + 1):
                double[k] += w * (max(0, ink) + 0.5 * differ(lines[k], after if k == b else lines[k])) / (b - a + 1)
    smaller, larger = [0], [0]
    for size in range(1, n):
        best = None
        for chosen in itertools.combinations(range(n), size):
            mask = sum(1 << k for k in chosen)
            cost = sum(c for m, c in vanish.items() if not m & mask) / total + 0.12 * spread(chosen, n)
            if best is None or cost < best[0] - 1e-9:
                best = (cost, mask)
        smaller.append(best[1])
        best = None
        for chosen in itertools.combinations(range(n), size):
            cost = sum(double[k] for k in chosen) / total / size + 0.5 * spread(chosen, n)
            if best is None or cost < best[0] - 1e-9:
                best = (cost, sum(1 << k for k in chosen))
        larger.append(best[1])
    return smaller, larger


def write():
    big, small = glyphs("8x14", 14), glyphs("8x8", 8)
    assert len(big) == 256 and len(small) == 256
    parts = [
        ("Rows14", "the rows of 8x14", tables(lines_of(big, False), 14, False)),
        ("Columns14", "the columns of 8x14", tables(lines_of(big, True), 8, True)),
        ("Rows8", "the rows of 8x8", tables(lines_of(small, False), 8, False)),
        ("Columns8", "the columns of 8x8", tables(lines_of(small, True), 8, True)),
    ]
    out = ["/* Generated by tools/make-font-scale.py from fire_gfx_font.h - do not edit. The lines (rows from the top, columns from the left; bit 0 is the first) of the",
           " * built-in bitmap fonts for text of another size: [0][k] the k lines that are kept in a cell of k lines, [1][k] the k lines that are drawn once more than the",
           " * others when k lines are left over. The tool says how they are chosen. */",
           "#ifndef FIRE_GFX_FONTSCALE_H", "#define FIRE_GFX_FONTSCALE_H", "", "#include <stdint.h>", ""]
    for name, what, (smaller, larger) in parts:
        f = lambda v: "{" + ", ".join("0x%0*x" % (4 if len(v) > 8 else 2, m) for m in v) + "}"
        out.append("static const uint16_t g_fireGfxFont%s[2][%d] = {   /* %s */" % (name, len(smaller), what))
        out.append("    " + f(smaller) + ",")
        out.append("    " + f(larger) + "};")
    out += ["", "#endif", ""]
    open(os.path.join(here, "..", "fire_gfx_fontscale.h"), "w", encoding="utf-8", newline="\n").write("\n".join(out))
    return big, small, parts


if __name__ == "__main__":
    write()
