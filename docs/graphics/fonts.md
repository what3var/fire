# Fonts: bitmap and TrueType text (`#import "graphics"`)

`Renderer.DrawText` draws text with the **console font** of the renderer (14 pixels high the built-in 8x14 bitmap font, or 8x8) unless it is told another font. A font can be

- one of the **built-in bitmap fonts**: `"8x8"`, `"8x14"` (also written `"14x8"`) and `"8x16"` - any size, in whole pixels ([below](#the-bitmap-fonts-in-other-sizes)); without one
  their own 8, 14 and 16 ([their characters](#the-characters-of-the-bitmap-fonts)),
- a **TrueType or OpenType font** (`.ttf`, `.otf`, a collection `.ttc`; outlines in the `glyf` format or PostScript outlines - `CFF`, name-keyed and CID-keyed
  like Noto Sans CJK, `fire_gfx_cff.h`; not `CFF2`): any size
  in pixels, anti-aliased with gamma-correct blending, lightly hinted, at sub-pixel positions, kerned and shaped (ligatures, combining marks, Arabic joining,
  right-to-left text), with **fallback fonts** for what it lacks (see [Text quality](#text-quality) and [Shaping](#shaping-fallback-fonts-bidi)). The outlines
  are rasterised by a port of [libschrift](https://github.com/tomolt/libschrift) 0.10.2 (ISC license, `packages/graphics/native/LICENSE-libschrift.md`) to C
  (`fire_gfx_ttf.h`); everything is the same C in the VM and in a native program, so the pixels of a text are the same in both.

```
#import "graphics"

var fb = new Framebuffer(320, 100)
var r = new Renderer(fb)
var ink = new SolidBrush(0xFFFFFFFF)

Fonts.Add(new Resource("fonts/Roboto-Regular.ttf"))            // embedded in the program (docs/stdlib/resources.md), now findable by name
r.DrawText(8, 8, "Hello, world", ink, undefined, Fonts.Get("Roboto-Regular"), 24)
r.DrawText(8, 48, "Hello, world", ink, undefined, Fonts.Get("DejaVu Sans"), 16)   // a font installed on the system
r.DrawText(8, 72, "Hello, world", ink)                                           // the console font
```

## Finding a font: `Fonts.Get(name)`

`Fonts.Get` looks the name up in this order (names are compared **without case, spaces and punctuation**: `"DejaVu Sans"` = `"dejavusans"` = `"DejaVu-Sans"`):

1. `""` (or `"console"`) - the font of the renderer;
2. `"8x8"`, `"8x14"`, `"14x8"`, `"8x16"` - the built-in bitmap fonts;
3. a font that was **added with `Fonts.Add`** anywhere in the program: by its alias (the second argument), by the **file name** of the resource without folder and extension (`fonts/Roboto-Regular.ttf` ->
   `Roboto-Regular`), by the family name or by the full name stored in the font;
4. a font **installed on the system**: the files `*.ttf`/`*.otf` in the font folders - `%WINDIR%\Fonts` and `%LOCALAPPDATA%\Microsoft\Windows\Fonts` (Windows), `/System/Library/Fonts`,
   `/System/Library/Fonts/Supplemental`, `/Library/Fonts`, `~/Library/Fonts` (macOS), `/usr/share/fonts`, `/usr/local/share/fonts`, `~/.fonts`, `~/.local/share/fonts` (Linux) - looked up by the file name first, then
   by the full name, then by the family name (the regular face of the family: `"Inter"` is Inter Regular). The environment variable **`FIRE_FONT_DIRS`** (folders separated by `;`) adds folders in front of these - handy for a portable program that ships its fonts next to it.
   A board without a file system (ESP32 without a mounted partition) has no system fonts: embed the font with `Fonts.Add`;
5. otherwise the **console font** - text never fails because a font is missing. `Fonts.Has(name)` tells whether the name was found.

```
class Fonts {
    public static Font Add(any resource, string alias = "")   // an embedded .ttf; GraphicsException if it is not a TrueType font
    public static Font FromBytes(byte data[])            // the bytes of a .ttf (a byte buffer); no name to find it by
    public static Font Get(string name)                   // see above
    public static bool Has(string name)
    public static Font Console()                          // the font of the renderer
}
class Font { string Name(); bool IsBitmap(); undefined Release() }    // Release frees a font from Add/FromBytes; the built-in ones stay
```

A `Font` is only a handle: you do not need to keep it or destroy it. The fonts are shared by the whole program.

## Drawing and measuring

```
renderer.DrawText(x, y, text, foreground, background = undefined, font = undefined, size = 0)
renderer.TextWidth(text, font = undefined, size = 0)     // pixels
renderer.TextHeight(font = undefined, size = 0)          // the height of a line of text
renderer.TextAscent(font = undefined, size = 0)          // from the top of the line to the baseline
```

`(x, y)` is the **upper left corner of the line of text**; `size` is the height of the letters in pixels (the em of the font; `0` or less = 14 - a bitmap font: its own size -, at most 512). With a `background` brush the line box (width of the text,
height of a line) is filled first. The glyph pixels are blended with the coverage (anti-aliasing) times the alpha of the brush, so the usual rules of `AlphaBlending` apply: with blending off the
pixels are copied with their alpha, in a **palette** framebuffer a pixel is drawn from alpha 128 on (no anti-aliasing - text on a palette framebuffer is better set in a bitmap font).

The layout is exact and the same in the VM and natively: the line is `Ascent + Descent + LineGap` pixels high (each rounded half up from the `hhea` table scaled to
`size`); the baseline is `Ascent + LineGap / 2` below the top; the pen starts at `x` and moves on by the advance width of each glyph plus its kerning (fractions of a
pixel are kept), and each glyph is drawn at the pen position rounded to a **quarter of a pixel** (four sub-pixel positions, each its own glyph image). Characters
below U+0020 are skipped; a character no font of the chain has is drawn as glyph 0 of the font (usually an empty box); a character that is not meant to be seen
(joiners, variation selectors, marks of direction - Default_Ignorable) is not drawn when the font has no glyph for it; a pair of surrogates is one character.
A damaged font gives "no glyph" instead of an error.

## Text quality

**License.** The built-in bitmap fonts are the fonts IBM CGA 8x8, EGA 8x14 and VGA 8x16 (with the characters of their "Plus" versions) of [The Ultimate Oldschool PC Font Pack](https://int10h.org/oldschool-pc-fonts/) by VileR, under
[CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/). A program that uses the graphics library contains them: when you pass it on, name VileR, that address and the license.

## The characters of the bitmap fonts

The three built-in fonts and the console font have the same characters, 701 glyphs for 781 characters:

| Script | What is there |
|---|---|
| Latin | ASCII, Latin-1 (Western and Northern Europe), Latin Extended-A complete (Polish, Czech, Slovak, Hungarian, Turkish, Croatian, Baltic languages, Maltese, Esperanto, Welsh), Romanian with the comma below, `ﬁ` `ﬂ`; `ẞ` is drawn as `ß` |
| other Latin letters | a letter with an accent that is not there (`ả`, `ế`, `ǎ`; Vietnamese, Pinyin) is drawn as the letter without it |
| Cyrillic | Russian, Ukrainian, Belarusian, Bulgarian, Serbian, Macedonian (U+0400 to U+045F, `Ґ` `ґ`) |
| Greek | modern Greek with accents and diaeresis; no polytonic Greek |
| Hebrew | the letters, from left to right as they stand in the text: the bitmap fonts do not lay text out |
| Signs | quotation marks, dashes, `…` `•` `€` `™` `№`, fractions, superscripts, arrows, mathematical signs, frames, blocks, the symbols of code page 437 |

Everything else shows as `?` (a combining mark and each half of a surrogate pair, too). The first 256 glyphs are those of code page 437, so the characters U+0001 to U+001F draw its
symbols. Fifteen letters among them - `Ä` `Ö` `ß` and the Greek `α` `δ` `ε` `π` `σ` `τ` `φ` `Γ` `Θ` `Σ` `Φ` `Ω`, which were meant as mathematical signs there - are drawn in the shapes of the
"Plus" fonts, so that they match the other letters. Signs with a code point of their own (`∑` U+2211, `Ω` U+2126, `∈` U+2208, `µ` U+00B5) keep those of code page 437; a sign without one
here, like `π`, is the letter everywhere. Small boards and targets with 16 bits have only the 256 glyphs of code page 437 (`FIRE_GFX_FEW_FONTS`). The tables are made by `packages/graphics/native/tools/make-font.py`: 30 KB of constants, 6 KB on the small targets.

`Renderer.Print` draws the same characters in its cells.

## The bitmap fonts in other sizes

The console font and the built-in ones have a `size`, too: the height of the cell in pixels. A font chosen by its name keeps its own glyphs in every size, and the width
follows (`"8x14"`: 8/14 of the height, rounded). The **console font** takes the glyphs that fit the size best:

| Size | Drawn from | Width of a cell |
|---|---|---|
| up to 13 | 8x14, smaller | 8/14 of the height, rounded (12 and 13: 7) |
| 14 | 8x14 | 8 |
| 15, 16 | 8x16 | 8 |
| 17 to 25 | 8x16, larger | 9 to 13 (half the height, rounded) |
| 26, 27 | 8x14, larger | 15 |
| 28 to 30 / 31, 32 | 8x14 / 8x16, twice | 16 |
| 33 to 41 | 8x16, larger | 17 to 21 (half the height, rounded) |
| 42 to 44 / 45 to 48 | 8x14 / 8x16, three times | 24 |
| 49 to 53 | 8x16, larger | 25 to 27 (half the height, rounded) |
| 54, 55 | 8x14, larger | 31 |
| from 56 on | 8x14, larger | 8/14 of the height, rounded |

So 14, 16 and their multiples up to 56 are the fonts pixel for pixel, and a cell never gets narrower when the size grows. The fonts have their baselines at different heights;
the rows are chosen so that the baseline of the console font moves down by 0 or 1 pixel from size to size. On small boards and
targets with 16 bits 8x16 is left out (`FIRE_GFX_FEW_FONTS`): there everything is drawn from 8x14 (and `"8x8"`), `"8x16"` in the
cells of this font. A console of 8x8 cells is drawn from 8x8 in every size.

The bitmap fonts are never smoothed. At a multiple of its own size every pixel of the font is repeated. Between the multiples plain nearest neighbour would double or drop rows and columns wherever
the count falls: the bar of an `e` would be missing at one size and there at the next, and one letter would have thicker strokes than its neighbour. So:

- **Rows** are doubled or dropped by a table for each size, for all characters alike: a smaller size keeps the rows whose loss would take a stroke from the letters, a
  larger one doubles rows that make strokes longer, not thicker (`packages/graphics/native/fire_gfx_fontscale.h`, made by `native/tools/make-font-scale.py` from the fonts).
- **Across**, strokes are placed instead of columns (`packages/graphics/native/fire_gfx_fontfit.h`): each size has one width for the strokes that are 2 pixels wide in the
  font (a quarter of the cell, rounded) and one for those of 1 pixel, in every character. Only where a stroke begins is rounded, so that strokes do not touch, characters
  that are their own mirror image stay so, and the lines of frames join. The exception is a cell 7 pixels wide (sizes 12 and 13 of 8x14, 13 and 14 of 8x16, 7 of 8x8): `m`, `w`, `M`, `W` and
  `#` do not fit in it with strokes of 2 pixels and get strokes of 1.

In a cell lower than the font the rows of the accent of a capital letter may all be among those that are left out; the letters beyond code page 437 then get its last row in the empty one below it.

Readable from about 8 pixels on. With `Renderer.Scale` (a scaled
desktop) the text grows with everything else. The grid of `Renderer.Print` keeps its cells of 8x14 or 8x8 pixels.

In `ui` an element's `FontSize` therefore works with the console font as well; an element that chooses `"8x8"` or `"8x16"` and no size keeps their 8 or 16 pixels.

## Options for TrueType text

The renderer has options for TrueType text (the bitmap fonts are not affected; bold text in them is drawn twice, size / 14 pixels apart, rounded down, at least one):

| Property | Default | What it does |
|---|---|---|
| `TextHinting` | `true` | light hinting, vertical only (below) |
| `TextGamma` | `true` | the coverage of the glyphs is blended in **linear light** (sRGB decoded, mixed, encoded again) over opaque pixels, with `TextContrast` |
| `TextContrast` | `50` | 0..100: in linear light dark text on a light ground gets thinner; its coverage is raised (`c^e`, e < 1 - like a light stem darkening), fully up to 12 px, falling to a quarter at 32 px, more for darker colours; light text on a dark ground (which gains weight in linear light) is made a little thinner |
| `TextSubpixel` | `0` | **LCD** anti-aliasing: 1 RGB, 2 BGR stripes - three samples per pixel, filtered (FreeType's 5-tap filter), blended per channel. Only over opaque pixels of an RGBA framebuffer; a translucent pixel, a palette, a renderer without blending and the GPU get grey |
| `TextKerning` | `true` | the pair adjustments of the font: GPOS `kern`, else the `kern` table |
| `TextBold` | `false` | **synthetic bold** for a font without a bold face: the glyph is emboldened in the rasterizer - its coverage image is smeared to the right by a width that **grows with the font size**: size / 14 pixels, at least one pixel (so the small sizes of the UI, up to 17 px, get one pixel; 24 px 1.5, 32 px 2.25, 48 px 3.25, 96 px 6.75), quantised down to quarter pixels. Each sample is the sum of itself and the ones before it up to the whole pixels of the smear, plus the fraction of a pixel as the weight of the next one, cut at full coverage - so the bold grows continuously and not in steps; a narrow stem gets solid and no anti-aliased edge is blended twice, which drawing the text a second time one pixel to the right does (it leaves a lighter column inside the stems). The same image is used with sub-pixel text (`TextSubpixel`, the smear counted in the three samples per pixel) and for the glyph atlas of the GPU. `TextWidth` counts the smear (the text is that much wider: the width plus the smear, rounded); the bitmap fonts draw the text twice, one pixel apart (their pixels are opaque). With a bold face of the family (`Fonts.Get("Segoe UI Bold")`) draw with that font instead: the UI does (`UI.Element.DrawBoldString`) |
| `TextLigatures` | `true` | the features `liga`, `clig` and `calt` (`fi`, `ffl`, the ligatures of programming fonts); off, every character shows as typed |

**Hinting.** Not the bytecode of the font: an interpreter of the TrueType instructions is large (the graphics state, CVT, fpgm/prep, many fonts with poor or no
instructions - most CJK fonts are unhinted), and what it does best - fitting stems horizontally to whole pixels - changes the widths of the glyphs, which text at
sub-pixel positions does not want. Instead an autohinter in the manner of FreeType's *light* mode, in y only (`fire_gfx_hint.h`): per font the **blue zones** are
measured on the glyphs (baseline, x-height, cap height, ascender, descender, each flat and round - the overshoot of `o`, `O`); per size the vertical scale is
changed a little so that the **x-height falls on a pixel** and the zones are rounded (an overshoot below half a pixel vanishes); per glyph the horizontal edges of
the outline are found (runs of points at one height, straight or the extremum of a curve), pairs facing each other are stems: an edge in a zone goes to the zone,
a stem keeps a rounded width (at least a pixel), the other edges are rounded, everything between moves linearly. Advance widths and x stay as designed - the layout
does not depend on hinting. Fonts without the Latin letters of the zones (CJK) and sizes above 60 px are not hinted.

**The glyph cache.** Per font, keyed by glyph, size, sub-pixel position (4), hinting and LCD/BGR: at most 4096 slots (three quarters used) and 3 MB of images per font
(ESP32: 512 slots, 192 KB); beyond that the cache of the font starts afresh. Advances are not cached (they come from `hmtx`), the cmap and the pairs of the `kern`
table are cached in small tables, the lookups of GSUB/GPOS per script and set of features, and per lookup a digest of the glyphs it can start on (as HarfBuzz does),
so that a lookup is not tried on a glyph it cannot apply to.

**On the GPU** (a framebuffer with a twin on Vulkan) the glyphs come from the same cache; the GPU blends in sRGB, so the coverage is corrected for the colour of the
text before it goes to the atlas (as if over the opposite ground: white under dark text, black under light text - the approach of Skia). LCD is grey there.

**Speed** (`tests/ui-bench/textdraw.fire`, a page of code - 80 x 50 characters of DejaVu Sans Mono 13 px - drawn 50 times, Linux x64, gcc): see
[ROADMAP_IDE.md](../ROADMAP_IDE.md#stand-f0-spur-5-textrendering-29112026).

## Shaping, fallback fonts, bidi

A line is laid out in these steps (`fire_gfx_text.h`, `fire_gfx_otl.h`, `fire_gfx_unicode.h`):

1. **Fonts per character**: the font, else - for a combining mark - the font of the character before it if that has the mark, else the **fallback chain**.
2. **Bidi** (UAX #9 for one line, without explicit embeddings): the paragraph direction from the first strong character, the weak types (W1-W7), the paired
   brackets (N0), the neutrals (N1, N2), the implicit levels, trailing white space (L1), and the visual order (L2); brackets in right-to-left runs are mirrored.
   A line with no right-to-left character skips all of it.
3. **Runs** of one font, one level and one script; each is shaped with the OpenType tables of its font for its script:
   GSUB - `ccmp`, `locl`, the Arabic forms `isol`/`fina`/`medi`/`init` from the joining types of the characters, `rlig`, and (with `TextLigatures`) `liga`, `clig`,
   `calt` (lookup types single, multiple, ligature, context and chaining context with nested lookups, extension; the lookup flags and mark filtering sets);
   GPOS - `kern` (single and pair adjustment), `mark`/`mkmk` (mark-to-base, mark-to-ligature, mark-to-mark). A font without GPOS kerning uses its `kern` table;
   a combining diacritic the font does not attach goes centred over the glyph before it (higher over a capital).
4. The glyphs are placed in visual order; marks on the glyphs they are attached to.

Not done: the shaping engines that reorder (Indic scripts, Khmer, Myanmar), cursive attachment, contextual positioning, vertical text, explicit embeddings and
isolates (LRE ... PDI are ignored), colour glyphs (emoji are drawn monochrome when a font has outlines for them - `NotoColorEmoji` has only bitmaps and is skipped).

**Fallback fonts.** `Fonts.SetFallback(names = "", system = true, enabled = true)`:

- the fonts named (separated by `;`), looked up like `Fonts.Get` - fonts of the program first, then the system's by file, full or family name; `""` takes the
  default list: Segoe UI, Noto Sans, DejaVu Sans, Liberation Sans, Arial, Helvetica Neue, Helvetica, FreeSans; Noto Sans/Naskh Arabic, Noto Sans Hebrew, Tahoma,
  Geeza Pro, Arial Hebrew; Microsoft YaHei, PingFang SC, Noto Sans CJK SC, Noto Sans SC, Source Han Sans SC, WenQuanYi Zen Hei/Micro Hei, Droid Sans Fallback,
  Hiragino Sans GB, SimSun, Yu Gothic UI, Meiryo, MS Gothic, Hiragino Sans, IPAGothic, Noto Sans CJK JP; Malgun Gothic, Apple SD Gothic Neo, Noto Sans CJK KR,
  NanumGothic; Segoe UI Symbol/Emoji, Noto Sans Symbols (2), Noto Emoji, Symbola, Apple Symbols, FreeSerif, Unifont;
- then the fonts the program added (`Fonts.Add`, `Fonts.FromBytes`);
- then, with `system`, any font of the system whose cmap has the character.

So that this does not read hundreds of font files whole, the system fonts are **probed** once, when the first character needs a fallback: from each file only the
table directory, the `cmap` (which 256-character pages it covers) and the `name` table are read. A font is loaded only when it is the answer; the answer is kept
per code point. `Font.FontFor(text)` says which font draws the first character of a text (`""`: none). Fallback glyphs have the size of the text and sit on its
baseline; the height of the line is that of the font.

**For tests and tools**: `font.Shape(text, size, ligatures, kerning)` gives the laid out glyphs (`"glyph@index:x,y"` in visual order, separated by `;`, positions in 1/64 pixel);
`Graphemes.Next(text, index)` / `Graphemes.Previous(text, index)` the grapheme clusters (UAX #29: a letter with its marks, a pair of surrogates, emoji sequences with
joiners and modifiers, flags, Hangul jamo, CR LF) - the text fields of `ui` move the caret and delete by them.

## In the UI

Every `UI.Element` has `Font` (a name for `Fonts.Get`, `""` = inherit) and `FontSize` (pixels, `0` = inherit): a font set on a panel applies to everything inside it, a menu opened from an element takes the font of that
element, and `root.Theme.Font` / `root.Theme.FontSize` (default `""` and `14`) are the last resort. Without any of them the console font is used. In markup: `Font="Roboto-Regular" FontSize="18"`.
Labels, buttons, check boxes, text fields, lists, trees, radio buttons and menus measure and draw their text with the font of the element; a text field with a proportional font measures the text up to the
caret and under the mouse, and steps by grapheme clusters. `Element.Ligatures` turns ligatures off for an element (the code editor does); `Theme.TextSubpixel` and
`Theme.TextContrast` set `TextSubpixel` and `TextContrast` of the root's renderer (LCD only while the window is opaque).

## Limits

- Variable fonts (`CFF2`, `gvar`) are drawn in their default instance at best (CFF2 not at all). `Fonts.Get` takes the first font of a collection (`.ttc`); the
  fallback chain probes every font of it (up to 16) - "Noto Sans CJK SC" finds the Chinese face of `NotoSansCJK-Regular.ttc`. No italic synthesis; bold can be
  synthesised (`TextBold`), a real bold face looks better where there is one (`Fonts.Get("DejaVu Sans Bold")`).
- A **family name** finds one file of the family, not necessarily the regular one: `Fonts.Get("Noto Sans")` can give *Noto Sans Bold*. Name the
  file when it matters (`Fonts.Get("NotoSans-Regular")`). The same applies to the font of the system theme (KDE's default "Noto Sans").
- One line, laid out as above: no line breaking by the library, no reordering scripts (Indic), no explicit bidi embeddings.
- The bitmap fonts have [their own characters](#the-characters-of-the-bitmap-fonts), what they lack shows as `?`; fallback is for TrueType fonts.
