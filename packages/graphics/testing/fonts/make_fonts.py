#!/usr/bin/env python3
# Writes the two small synthetic fonts of the text tests (needs fontTools: pip install fonttools) next to this file:
#   FireTest.ttf     Latin test glyphs: H x o e A V T f i l . space, a combining acute (U+0301), the ligature f_i; GSUB liga (f i), GPOS kern (AV, VA, To) and
#                    mark (the acute on A, o, e, x), GDEF classes; zones for the hinting (baseline, x-height 500 with overshooting o, cap height 700).
#   FireTestCJK.ttf  a fallback font: 中 文 (U+4E2D, U+6587) and the Hebrew letters alef, bet, gimel (U+05D0-05D2) - simple boxes and bars.
# The glyphs are rectangles and polygons, the fonts a few KB; the tests read them with Fonts.FromBytes, so that no font of the machine takes part.
import os
from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.feaLib.builder import addOpenTypeFeaturesFromString

HERE = os.path.dirname(os.path.abspath(__file__))


def poly(pen, pts):
    pen.moveTo(pts[0])
    for p in pts[1:]:
        pen.lineTo(p)
    pen.closePath()


def rect(pen, x0, y0, x1, y1):   # clockwise (TrueType: ink on the right)
    poly(pen, [(x0, y0), (x0, y1), (x1, y1), (x1, y0)])


def hole(pen, x0, y0, x1, y1):   # counter-clockwise
    poly(pen, [(x0, y0), (x1, y0), (x1, y1), (x0, y1)])


def glyph(draw):
    pen = TTGlyphPen(None)
    draw(pen)
    return pen.glyph()


def build(name, family, glyphs, cmap, advances, fea, path):
    order = list(glyphs.keys())
    fb = FontBuilder(1000, isTTF=True)
    fb.setupGlyphOrder(order)
    fb.setupCharacterMap(cmap)
    fb.setupGlyf(glyphs)
    metrics = {}
    for g in order:
        gl = glyphs[g]
        lsb = gl.xMin if hasattr(gl, "xMin") and gl.numberOfContours != 0 else 0
        metrics[g] = (advances[g], lsb)
    fb.setupHorizontalMetrics(metrics)
    fb.setupHorizontalHeader(ascent=800, descent=-200)
    fb.setupNameTable({"familyName": family, "styleName": "Regular"})
    fb.setupOS2(sTypoAscender=800, sTypoDescender=-200, usWinAscent=800, usWinDescent=200, sxHeight=500, sCapHeight=700)
    fb.setupPost()
    if fea:
        addOpenTypeFeaturesFromString(fb.font, fea)
    fb.save(path)


def latin():
    def H(p): rect(p, 100, 0, 200, 700); rect(p, 500, 0, 600, 700); rect(p, 200, 320, 500, 400)
    def x(p): poly(p, [(40, 0), (140, 0), (470, 500), (370, 500)]); poly(p, [(370, 0), (470, 0), (140, 500), (40, 500)])
    def o(p): poly(p, [(40, 150), (40, 350), (150, 510), (350, 510), (460, 350), (460, 150), (350, -10), (150, -10)]); poly(p, [(130, 170), (190, 80), (310, 80), (370, 170), (370, 330), (310, 420), (190, 420), (130, 330)])
    def e(p): rect(p, 40, 0, 460, 500); hole(p, 130, 290, 370, 410); hole(p, 130, 90, 460, 210)
    def A(p): poly(p, [(0, 0), (290, 700), (370, 700), (660, 0), (570, 0), (330, 590), (90, 0)]); rect(p, 170, 200, 490, 270)
    def V(p): poly(p, [(0, 700), (90, 700), (330, 110), (570, 700), (660, 700), (370, 0), (290, 0)])
    def T(p): rect(p, 0, 620, 600, 700); rect(p, 260, 0, 340, 620)
    def f(p): rect(p, 100, 0, 180, 640); rect(p, 30, 420, 300, 500); rect(p, 100, 640, 360, 720)
    def i(p): rect(p, 100, 0, 180, 500); rect(p, 100, 600, 180, 690)
    def l(p): rect(p, 100, 0, 180, 720)
    def fi(p): rect(p, 100, 0, 180, 640); rect(p, 30, 420, 300, 500); rect(p, 100, 640, 520, 720); rect(p, 440, 0, 520, 500)
    def period(p): rect(p, 80, 0, 180, 100)
    def acute(p): poly(p, [(-230, 560), (-160, 560), (-60, 720), (-150, 720)])
    def notdef(p): rect(p, 50, 0, 450, 700); hole(p, 100, 50, 400, 650)
    def empty(p): pass
    glyphs = {".notdef": glyph(notdef), "space": glyph(empty), "H": glyph(H), "x": glyph(x), "o": glyph(o), "e": glyph(e), "A": glyph(A), "V": glyph(V),
              "T": glyph(T), "f": glyph(f), "i": glyph(i), "l": glyph(l), "f_i": glyph(fi), "period": glyph(period), "acutecomb": glyph(acute)}
    cmap = {0x20: "space", ord("H"): "H", ord("x"): "x", ord("o"): "o", ord("e"): "e", ord("A"): "A", ord("V"): "V", ord("T"): "T", ord("f"): "f",
            ord("i"): "i", ord("l"): "l", ord("."): "period", 0x301: "acutecomb"}
    adv = {".notdef": 500, "space": 300, "H": 700, "x": 510, "o": 500, "e": 500, "A": 660, "V": 660, "T": 600, "f": 340, "i": 280, "l": 280,
           "f_i": 600, "period": 260, "acutecomb": 0}
    fea = """
languagesystem DFLT dflt;
languagesystem latn dflt;
@BASE = [H x o e A V T f i l period];
@MARK = [acutecomb];
table GDEF { GlyphClassDef @BASE, [f_i], @MARK, ; } GDEF;
feature liga { sub f i by f_i; } liga;
feature kern { pos A V -80; pos V A -80; pos T o -70; } kern;
markClass acutecomb <anchor -145 560> @TOP;
feature mark {
  pos base A <anchor 330 700> mark @TOP;
  pos base o <anchor 250 510> mark @TOP;
  pos base e <anchor 250 500> mark @TOP;
  pos base x <anchor 255 500> mark @TOP;
} mark;
"""
    build("FireTest", "Fire Test", glyphs, cmap, adv, fea, os.path.join(HERE, "FireTest.ttf"))


def cjk():
    def zhong(p): rect(p, 100, 250, 900, 650); hole(p, 180, 330, 820, 570); rect(p, 460, -50, 540, 850)
    def wen(p): rect(p, 450, 700, 550, 850); rect(p, 100, 620, 900, 700); poly(p, [(150, -50), (250, -50), (850, 620), (750, 620)]); poly(p, [(750, -50), (850, -50), (250, 620), (150, 620)])
    def alef(p): poly(p, [(50, 0), (150, 0), (550, 500), (450, 500)]); rect(p, 60, 300, 140, 500); rect(p, 460, 0, 540, 220)
    def bet(p): rect(p, 50, 0, 550, 80); rect(p, 420, 80, 500, 500); rect(p, 50, 420, 420, 500)
    def gimel(p): rect(p, 200, 150, 280, 500); poly(p, [(100, 0), (200, 0), (280, 150), (200, 150)]); rect(p, 280, 0, 380, 80)
    def notdef(p): rect(p, 50, 0, 450, 700); hole(p, 100, 50, 400, 650)
    def empty(p): pass
    glyphs = {".notdef": glyph(notdef), "space": glyph(empty), "uni4E2D": glyph(zhong), "uni6587": glyph(wen), "alef": glyph(alef), "bet": glyph(bet), "gimel": glyph(gimel)}
    cmap = {0x20: "space", 0x4E2D: "uni4E2D", 0x6587: "uni6587", 0x5D0: "alef", 0x5D1: "bet", 0x5D2: "gimel"}
    adv = {".notdef": 500, "space": 300, "uni4E2D": 1000, "uni6587": 1000, "alef": 600, "bet": 600, "gimel": 480}
    build("FireTestCJK", "Fire Test CJK", glyphs, cmap, adv, None, os.path.join(HERE, "FireTestCJK.ttf"))


if __name__ == "__main__":
    latin()
    cjk()
    print("written to", HERE)
