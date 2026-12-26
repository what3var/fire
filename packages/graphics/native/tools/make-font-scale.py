#!/usr/bin/env python3
"""Makes ../fire_gfx_fontscale.h: which rows of the built-in bitmap fonts (fire_gfx_font.h, fire_gfx_font_large.h) are drawn how often when the text gets another size.

Plain nearest neighbour takes every k-th row, whatever is on it: the bar of an `e` or the foot of an `E` is lost at one size and there at the next. Here the choice is
made once for each size and font, for all characters alike (so the letters keep one baseline), from what is on the lines of the letters:
  smaller   the rows that are kept are those that lose least - a stroke of a letter that would vanish altogether costs most;
  larger    a row drawn once more is one that lengthens strokes rather than thickens them, and they are spread evenly.
Sizes above twice the font repeat the choice on top of whole copies. The columns have no table: ../fire_gfx_fontfit.h places the strokes, so that they stay equally wide. Run it after a change of the font: python3 make-font-scale.py
"""
import os, re

here = os.path.dirname(os.path.abspath(__file__))
source = "".join(open(os.path.join(here, "..", name), encoding="utf-8").read() for name in ("fire_gfx_font.h", "fire_gfx_font_large.h"))


def glyphs(name, columns, rows):
    body = source[source.index("g_fireGfxGlyphs" + name + "[256]"):]
    found = re.findall(r"\{((?:0x[0-9a-f]{2,3}(?:, )?){%d})\}" % rows, body)[:256]
    assert len(found) == 256
    return [[tuple((int(x, 16) >> (columns - 1 - i)) & 1 for i in range(columns)) for x in g.split(", ")] for g in found]


# how much a character counts: the letters of running text most, capitals and digits less, the signs least (no frames, no blocks: they are lines right through)
def weight(c):
    ch = bytes([c]).decode("cp437")
    if c < 33 or c == 127 or 0xB0 <= c <= 0xDF:
        return 0
    if ch in "etaoinsrhldcumfpgwybvkxjqz":
        return 6 if ch in "etaoinsrhl" else 4
    return 3 if ch.isalnum() and c < 128 else 1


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


def choose(n, k, one, skipped):
    """k of n lines with the least cost: one[i] what line i costs when it is chosen, skipped[a][b] what it costs that none of the lines a..b-1 is, and how unevenly they
    lie: the i-th best at (i + 0.5) * n / k. Of equal costs the one with the smallest numbers."""
    best = {-1: (0.0, ())}   # the last chosen line -> (cost, the lines chosen)
    for i in range(k):
        step = {}
        for last, (cost, chosen) in best.items():
            for c in range(last + 1, n - k + i + 1):
                now = (cost + one(i, c) + skipped[last + 1][c], chosen + (c,))
                if c not in step or now[0] < step[c][0] - 1e-9 or (now[0] < step[c][0] + 1e-9 and now[1] < step[c][1]):
                    step[c] = now
        best = step
    ends = [(cost + skipped[last + 1][n], chosen) for last, (cost, chosen) in best.items()]
    least = min(cost for cost, _ in ends)
    return sum(1 << c for c in min(chosen for cost, chosen in ends if cost < least + 1e-9))


def costs(font, n, bars):
    """(gone[a][b]: what it costs when the lines a..b-1 are left out, double[i]: when line i is drawn once more); bars: the strokes across are two lines thick and should stay so"""
    items = [(weight(c), g) for c, g in enumerate(font) if weight(c)]
    blank = tuple([0] * len(items[0][1][0]))
    # what it costs when a run of equal lines vanishes, what when a line of a stroke across is left out, what when a line is doubled
    vanish, thinner, double, total = {}, [0.0] * n, [0.0] * n, sum(w for w, _ in items)
    for w, lines in items:
        for a, b in runs(lines):
            before = lines[a - 1] if a > 0 else blank
            after = lines[b + 1] if b + 1 < n else blank
            if lines[a] == blank and (a == 0 or b == n - 1):
                continue  # (the room above and below)
            vanish[a, b] = vanish.get((a, b), 0) + w * min(differ(lines[a], before), differ(lines[a], after))
            # a stroke across (more set than the lines beside it) gets thick, a stroke along gets longer
            ink = sum(lines[a]) - min(sum(before), sum(after))
            for k in range(a, b + 1):
                double[k] += w * (max(0, ink) + 0.5 * differ(lines[k], after if k == b else lines[k])) / (b - a + 1)
                if bars:
                    thinner[k] += w * max(0, ink) / (b - a + 1)
    gone = [[sum(c for (x, y), c in vanish.items() if a <= x and y < b) + sum(thinner[a:b]) for b in range(n + 1)] for a in range(n + 1)]
    return [[c / total for c in row] for row in gone], [c / total for c in double]


def tables(font, n, bars):
    """(smaller[0..n-1]: the lines kept, larger[0..n-1]: the lines drawn once more)"""
    gone, double = costs(font, n, bars)
    none = [[0.0] * (n + 1) for _ in range(n + 1)]
    smaller, larger = [0], [0]
    for k in range(1, n):
        off = lambda i, c: ((i + 0.5) * n / k - 0.5 - c) ** 2 / k   # how unevenly
        smaller.append(choose(n, k, lambda i, c: 0.12 * off(i, c), gone))
        larger.append(choose(n, k, lambda i, c: double[c] / k + 0.5 * off(i, c), none))
    return smaller, larger


# ---- the console font: which font for which size ----
FONTS = {"8x14": (0, 8, 14, 11), "8x16": (2, 8, 16, 12), "12x23": (3, 12, 23, 16)}   # number, columns, rows, the rows above the baseline
FIRST, LAST = 15, 55
# up to this size: the font whose rows and columns fit best, and the width of the cell (0: as the font has it). Between two whole multiples of one width the cell keeps it, so
# that only rows change; the cells never get narrower.
CONSOLE = [(20, "8x16", 0), (27, "12x23", 0), (30, "8x14", 16), (32, "8x16", 16), (41, "8x16", 0), (44, "8x14", 24), (46, "12x23", 24), (55, "12x23", 0)]
# whole multiples: pixel for pixel, so their baselines are given; those of the sizes between lie between them
BASE = [(14, 11), (16, 12), (23, 16), (28, 22), (32, 24), (42, 33), (46, 32), (56, 44)]


def console():
    """[(size, number of the font, width, the rows kept or drawn once more)]"""
    out = []
    for size in range(FIRST, LAST + 1):
        name, width = next((name, width) for last, name, width in CONSOLE if size <= last)
        number, columns, n, above = FONTS[name]
        width = width or (columns * size + n // 2) // n
        (a, x), (b, y) = next((p, q) for p, q in zip(BASE, BASE[1:]) if p[0] <= size <= q[0])
        base = int(x + (y - x) * (size - a) / (b - a) + 0.5)
        whole, k = divmod(size, n)
        if k == 0:
            out.append((size, number, width, 0))
            continue
        gone, double = costs(glyphs(name, columns, n), n, n == 23)
        first = max(0, k - (n - above), min(k, above, base - whole * above))   # so many of the k rows above the baseline

        def one(i, c):
            if (i < first) != (c < above):
                return 1e6
            best = (i + 0.5) * above / first if i < first else above + (i - first + 0.5) * (n - above) / (k - first)
            off = (best - 0.5 - c) ** 2 / k
            return 0.12 * off if whole == 0 else double[c] / k + 0.5 * off
        out.append((size, number, width, choose(n, k, one, gone if whole == 0 else [[0.0] * (n + 1) for _ in range(n + 1)])))
    assert all(p[2] <= q[2] for p, q in zip(out, out[1:])) and 8 <= out[0][2] and out[-1][2] <= 32
    return out


def write():
    out = ["/* Generated by tools/make-font-scale.py from fire_gfx_font.h and fire_gfx_font_large.h - do not edit. The rows (from the top; bit 0 is the first) of the",
           " * built-in bitmap fonts for text of another size: [0][k] the k rows that are kept in a cell of k rows, [1][k] the k rows that are drawn once more than the",
           " * others when k rows are left over. The tool says how they are chosen; the columns: fire_gfx_fontfit.h. */",
           "#ifndef FIRE_GFX_FONTSCALE_H", "#define FIRE_GFX_FONTSCALE_H", "", "#include <stdint.h>", ""]
    for columns, rows, bars in ((8, 14, False), (8, 8, False), (8, 16, False), (12, 23, True)):
        name = "%dx%d" % (columns, rows)
        if rows == 16:
            out.append("#ifndef FIRE_GFX_FEW_FONTS")
        out.append("static const uint32_t g_fireGfxFontRows%d[2][%d] = {   /* the rows of %s */" % (rows, rows, name))
        digits = (rows + 3) // 4
        out.append(",\n".join("    {" + ", ".join("0x%0*x" % (digits, m) for m in table) + "}" for table in tables(glyphs(name, columns, rows), rows, bars)) + "};")
    out += ["/* The console font in the sizes %d to %d: which of the built-in fonts (0 8x14, 2 8x16, 3 12x23), the width of its cell, the rows as above - so that the baseline moves" % (FIRST, LAST),
            " * evenly with the size although the fonts have theirs at different heights. Smaller and larger ones are drawn from 8x14. */",
            "enum { FIRE_GFX_CONSOLE_FIRST = %d, FIRE_GFX_CONSOLE_LAST = %d };" % (FIRST, LAST),
            "typedef struct FireGfxConsoleSize { uint32_t rows; uint8_t kind, width; } FireGfxConsoleSize;",
            "static const FireGfxConsoleSize g_fireGfxConsoleSizes[] = {"]
    out += ["    { 0x%06x, %d, %d },   /* %d */" % (rows, number, width, size) for size, number, width, rows in console()]
    out += ["};", "#endif", "", "#endif", ""]
    open(os.path.join(here, "..", "fire_gfx_fontscale.h"), "w", encoding="utf-8", newline="\n").write("\n".join(out))


if __name__ == "__main__":
    write()
