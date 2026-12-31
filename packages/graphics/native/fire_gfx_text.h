/* fire native graphics: fonts for text at pixel positions (TextFont: a built-in bitmap font or a TrueType font), the layout and drawing of text, the table of the fonts of a program with
 * the lookup by name, and the fonts installed on the system. */
#ifndef FIRE_GFX_TEXT_H
#define FIRE_GFX_TEXT_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fire_fs_c.h"   /* (the file system of io: "uses": [ "io" ] in graphics.fireproj) */
#include "fire_gfx.h"
#include "fire_gfx_fontfit.h"
#include "fire_gfx_ttf.h"
#include "fire_gfx_cff.h"   /* (the PostScript outlines that fire_gfx_ttf.h declares) */
#include "fire_gfx_hint.h"
#include "fire_gfx_unicode.h"
#include "fire_gfx_otl.h"

enum { FIRE_GFX_DEFAULT_FONT_SIZE = 14, FIRE_GFX_MAX_FONT_SIZE = 512 };

/* Rounds half up (floor(x + 0.5)). */
static fire_gfx_int fire_gfx_roundHalfUp(double x) { return (fire_gfx_int)floor(x + 0.5); }

/* The next code point of a UTF-16 text (a surrogate pair is one; a lone surrogate is U+FFFD). */
static uint32_t fire_gfx_nextCodePoint(const uint16_t* text, uint32_t n, uint32_t* i) {
    uint16_t c = text[(*i)++];
    if (c >= 0xD800 && c <= 0xDBFF && *i < n && text[*i] >= 0xDC00 && text[*i] <= 0xDFFF) {
        uint32_t cp = 0x10000 + (((uint32_t)c - 0xD800) << 10) + ((uint32_t)text[*i] - 0xDC00);
        (*i)++;
        return cp;
    }
    return (c >= 0xD800 && c <= 0xDFFF) ? 0xFFFDu : (uint32_t)c;
}

/* A copy of a text (malloc), NULL without memory. */
static char* fire_gfx_strdup(const char* s) {
    fire_gfx_size n = strlen(s);
    char* d = (char*)fire_gfx_malloc(n + 1);
    if (d != NULL) fire_gfx_copy(d, s, n + 1);
    return d;
}

/* The options of text (Renderer.TextHinting, TextGamma, TextLigatures, TextKerning, TextSubpixel): bits of the flags a renderer keeps. */
enum {
    FIRE_GFX_TEXT_HINT = 1,         /* light hinting in y (fire_gfx_hint.h) */
    FIRE_GFX_TEXT_GAMMA = 2,        /* the coverage blended in linear light, with the contrast for small sizes */
    FIRE_GFX_TEXT_LIGATURES = 4,    /* the features liga, clig and calt */
    FIRE_GFX_TEXT_KERNING = 8,      /* GPOS kern or the 'kern' table */
    FIRE_GFX_TEXT_LCD = 16,         /* sub-pixel (LCD) coverage, red green blue from left to right ... */
    FIRE_GFX_TEXT_BGR = 32,         /* ... or blue green red */
    FIRE_GFX_TEXT_BOLD = 64,        /* synthetic bold: the glyph's coverage smeared to the right (fire_gfx_boldQuarters, proportional to the size) - one image, so no anti-aliased edge is blended twice */
    FIRE_GFX_TEXT_DEFAULT = FIRE_GFX_TEXT_HINT | FIRE_GFX_TEXT_GAMMA | FIRE_GFX_TEXT_LIGATURES | FIRE_GFX_TEXT_KERNING
};
enum { FIRE_GFX_TEXT_DEFAULT_CONTRAST = 50, FIRE_GFX_SUBPIXEL_STEPS = 4 };

/* A glyph image as the cache keeps it: of one glyph at one size, one of the FIRE_GFX_SUBPIXEL_STEPS horizontal positions within a pixel, hinted or not, grey or LCD. */
typedef struct FireGfxGlyph {
    uint64_t key;                  /* 0: a free slot */
    fire_gfx_int left, top, w, h;  /* the image: its left edge from the pen (a whole pixel), its top edge from the baseline (negative: above) */
    fire_gfx_int lcd;              /* the image has 3 bytes per pixel (the coverage of red, green, blue - in that order on the screen) */
    uint8_t* image;
} FireGfxGlyph;

#if defined(ESP_PLATFORM) || defined(FIRE_GFX_SMALL_CACHE)
#define FIRE_GFX_GLYPH_SLOTS 512          /* (a power of two; at most three quarters are used) */
#define FIRE_GFX_GLYPH_BUDGET (192 * 1024)   /* bytes of images per font; more and the cache of the font starts afresh */
#define FIRE_GFX_FIT_SLOTS 32             /* (a power of two: characters of a bitmap font in another size whose places are kept) */
#else
#define FIRE_GFX_GLYPH_SLOTS 4096
#define FIRE_GFX_GLYPH_BUDGET (3 * 1024 * 1024)
#define FIRE_GFX_FIT_SLOTS 512
#endif
#define FIRE_GFX_CMAP_CACHE 256
enum { FIRE_GFX_FALLBACK_CACHE = 2048, FIRE_GFX_PAGES = 0x110000 >> 8 };

struct FireGfxFontTable;

typedef struct FireGfxTextFont {
    char* name;
    fire_gfx_int bitmap, kind, sized;   /* a built-in bitmap font: which (g_fireGfxFontKinds); sized: the console font, which one depends on the size */
    FireGfxBitmapFit* fits;    /* (its characters in other sizes, FIRE_GFX_FIT_SLOTS slots, made when the first is drawn) */
    FireTtfFont ttfFont;
    FireGfxGlyph* glyphs;      /* the cache (FIRE_GFX_GLYPH_SLOTS slots, made when the first glyph is drawn) */
    fire_gfx_size glyphCount, glyphBytes;
    FireHintGlobals hint;      /* (measured when the first glyph is hinted) */
    FireOtlFace otl;           /* (read when the font is loaded) */
    fire_gfx_int added;        /* 1: from Fonts.Add / Fonts.FromBytes, 2: loaded as a fallback */
    struct FireGfxFontTable* table;   /* the table of fonts it is in (its fallbacks), NULL: none */
    uint32_t cmapKeys[FIRE_GFX_CMAP_CACHE];   /* (the last code points looked up, 0xFFFFFFFF: none, and their glyphs) */
    uint32_t cmapValues[FIRE_GFX_CMAP_CACHE];
    uint32_t* kernPairs;       /* (kerning of the 'kern' table by pair: (left << 16 | right) + 1, the value in font units; made when first used) */
} FireGfxTextFont;

static FireGfxTextFont* fire_gfx_textFontNew(void) {
    FireGfxTextFont* f = (FireGfxTextFont*)fire_gfx_calloc(1, sizeof(FireGfxTextFont));
    fire_gfx_int i;
    if (f == NULL) return NULL;
    fire_ttf_init(&f->ttfFont);
    for (i = 0; i < FIRE_GFX_CMAP_CACHE; i++) f->cmapKeys[i] = 0xFFFFFFFFu;
    return f;
}
static void fire_gfx_glyphsClear(FireGfxTextFont* f) {
    fire_gfx_size i;
    if (f->glyphs == NULL) return;
    for (i = 0; i < FIRE_GFX_GLYPH_SLOTS; i++) { if (f->glyphs[i].key) fire_gfx_free(f->glyphs[i].image); f->glyphs[i].key = 0; f->glyphs[i].image = NULL; }
    f->glyphCount = 0;
    f->glyphBytes = 0;
}
static void fire_gfx_textFontDelete(FireGfxTextFont* f) {
    if (f == NULL) return;
    fire_gfx_glyphsClear(f);
    fire_gfx_free(f->glyphs);
    fire_gfx_free(f->kernPairs);
    fire_gfx_free(f->fits);
    fire_otl_freeDigests(&f->otl);
    fire_ttf_free(&f->ttfFont);
    fire_gfx_free(f->name);
    fire_gfx_free(f);
}
/* (after the font was loaded into ttfFont) */
static void fire_gfx_textFontLoaded(FireGfxTextFont* f) { fire_otl_face(&f->ttfFont, &f->otl); }

static fire_gfx_int fire_gfx_clampFontSize(fire_gfx_int size) { return size <= 0 ? FIRE_GFX_DEFAULT_FONT_SIZE : fire_gfx_imin(size, FIRE_GFX_MAX_FONT_SIZE); }

/* The cell of a built-in bitmap font at `size` pixels of height (0: its own size); its width follows, rounded. */
typedef struct FireGfxFontKind { const char* name; fire_gfx_int width, height, face; } FireGfxFontKind;
#ifndef FIRE_GFX_FEW_FONTS
#define FIRE_GFX_FACE_OR(face, other) (face)
#else
#define FIRE_GFX_FACE_OR(face, other) (other)   /* (without the glyphs of 8x16: those of 8x14 in its cells) */
#endif
static const FireGfxFontKind g_fireGfxFontKinds[] = {   /* (the IDs 1 to 3) */
    { "8x14", 8, 14, FIRE_GFX_FACE_8X14 }, { "8x8", 8, 8, FIRE_GFX_FACE_8X8 }, { "8x16", 8, 16, FIRE_GFX_FACE_OR(FIRE_GFX_FACE_8X16, FIRE_GFX_FACE_8X14) }
};
enum { FIRE_GFX_FONT_KINDS = 3, FIRE_GFX_CONSOLE_SIZED = 4 };   /* (ID 4: the console font in another size than its own) */

/* How a built-in bitmap font is drawn at h pixels of height: the glyphs, the width of a cell, and the rows that are kept or drawn once more. */
typedef struct FireGfxFontCell { const FireGfxBitmapFace* face; fire_gfx_int width, height; uint32_t rows; } FireGfxFontCell;
static fire_gfx_int fire_gfx_fontCellHeight(const FireGfxTextFont* f, fire_gfx_int size) { return size <= 0 ? g_fireGfxFontKinds[f->kind].height : fire_gfx_imin(size, FIRE_GFX_MAX_FONT_SIZE); }
static void fire_gfx_fontCell(const FireGfxTextFont* f, fire_gfx_int size, FireGfxFontCell* cell) {
    const FireGfxFontKind* k = &g_fireGfxFontKinds[f->kind];
    fire_gfx_int h = fire_gfx_fontCellHeight(f, size);
    cell->height = h;
#ifndef FIRE_GFX_FEW_FONTS
    if (f->sized && h >= FIRE_GFX_CONSOLE_FIRST && h <= FIRE_GFX_CONSOLE_LAST) {   /* (the console font: of the built-in ones the one that fits the size best) */
        const FireGfxConsoleSize* c = &g_fireGfxConsoleSizes[h - FIRE_GFX_CONSOLE_FIRST];
        cell->face = &g_fireGfxFaces[g_fireGfxFontKinds[c->kind].face];
        cell->width = c->width;
        cell->rows = c->rows;
        return;
    }
#endif
    cell->face = &g_fireGfxFaces[k->face];
    cell->width = fire_gfx_imax(1, (k->width * h + k->height / 2) / k->height);
    cell->rows = (h < cell->face->rows ? cell->face->smaller : cell->face->larger)[h % cell->face->rows];
}
static fire_gfx_int fire_gfx_fontCellWidth(const FireGfxTextFont* f, fire_gfx_int size) { FireGfxFontCell cell; fire_gfx_fontCell(f, size, &cell); return cell.width; }
/* How often row `y` of a glyph is drawn: whole copies, and once more what `rows` says. */
static fire_gfx_int fire_gfx_fontRowCopies(const FireGfxFontCell* cell, fire_gfx_int y) { return cell->height / cell->face->rows + (fire_gfx_int)((cell->rows >> y) & 1u); }
/* The rows of a character as they are drawn in this cell. In a small one the rows of an accent may all be among those that are left out: its last row then takes the empty one
 * between it and the letter (not in the characters of code page 437, which stay as they are). */
static void fire_gfx_fontRows(const FireGfxFontCell* cell, uint32_t c, uint16_t* rows) {
    fire_gfx_faceRows(cell->face, c, rows);
#ifndef FIRE_GFX_FEW_FONTS
    if (c >= 256 && cell->height < cell->face->rows) {
        fire_gfx_int n = cell->face->rows, y = 0;
        while (y < n && rows[y] == 0) y++;
        while (y < n && rows[y] != 0 && !((cell->rows >> y) & 1u)) y++;
        if (y > 0 && y < n && rows[y] == 0) {
            fire_gfx_int from = y - 1;
            while (y < n && rows[y] == 0 && !((cell->rows >> y) & 1u)) y++;
            if (y < n && rows[y] == 0) rows[y] = rows[from];
        }
    }
#endif
}
/* How far apart the two copies of bold text in a bitmap font are (Renderer.DrawText draws them; the same rule stands there). */
static fire_gfx_int fire_gfx_bitmapBold(fire_gfx_int h) { return fire_gfx_imax(1, h / 14); }

/* How the character c of a built-in bitmap font is drawn in a cell w pixels wide: from the slots of the font, `local` without memory for them. */
static const FireGfxBitmapFit* fire_gfx_fontFit(FireGfxTextFont* f, const FireGfxBitmapFace* face, uint32_t c, fire_gfx_int w, FireGfxBitmapFit* local) {
    FireGfxBitmapFit* fit = local;
    if (f->fits == NULL) f->fits = (FireGfxBitmapFit*)fire_gfx_calloc(FIRE_GFX_FIT_SLOTS, sizeof(FireGfxBitmapFit));   /* (w == 0: a free slot) */
    if (f->fits != NULL) {
        fit = &f->fits[(c + 101u * (uint32_t)w) & (FIRE_GFX_FIT_SLOTS - 1)];
        if (fit->w == w && fit->c == c && fit->face == face) return fit;
    }
    fire_gfx_bitmapFit(fit, face, c, w);
    return fit;
}

static fire_gfx_int fire_gfx_fontAscent(const FireGfxTextFont* f, fire_gfx_int size) {
    FireTtfLMetrics m;
    if (f->bitmap) return fire_gfx_fontCellHeight(f, size);
    size = fire_gfx_clampFontSize(size);
    return fire_ttf_lmetrics(&f->ttfFont, size, &m) ? fire_gfx_roundHalfUp(m.ascender) : size;
}
static fire_gfx_int fire_gfx_fontLineHeight(const FireGfxTextFont* f, fire_gfx_int size) {
    FireTtfLMetrics m;
    if (f->bitmap) return fire_gfx_fontCellHeight(f, size);
    size = fire_gfx_clampFontSize(size);
    if (!fire_ttf_lmetrics(&f->ttfFont, size, &m)) return size;
    return fire_gfx_imax(1, fire_gfx_roundHalfUp(m.ascender) + fire_gfx_roundHalfUp(-m.descender) + fire_gfx_roundHalfUp(m.lineGap));
}
static fire_gfx_int fire_gfx_fontBaseline(const FireGfxTextFont* f, fire_gfx_int size) {
    FireTtfLMetrics m;
    if (!fire_ttf_lmetrics(&f->ttfFont, size, &m)) return size;
    return fire_gfx_roundHalfUp(m.ascender) + (fire_gfx_roundHalfUp(m.lineGap) >> 1);
}

/* The glyph of a code point (0: none), through a small cache. */
static uint32_t fire_gfx_fontGlyphOf(FireGfxTextFont* f, uint32_t cp) {
    uint32_t slot = (cp * 2654435761u) >> 24 & (FIRE_GFX_CMAP_CACHE - 1), g;
    if (f->cmapKeys[slot] == cp) return f->cmapValues[slot];
    if (!fire_ttf_lookup(&f->ttfFont, cp, &g)) g = 0;
    f->cmapKeys[slot] = cp;
    f->cmapValues[slot] = g;
    return g;
}

/* The advance width of a glyph in font units (0 when unknown). */
static fire_gfx_int fire_gfx_fontAdvanceUnits(const FireGfxTextFont* f, uint32_t g) {
    fire_gfx_int adv, lsb;
    return fire_ttf_horMetrics(&f->ttfFont, g, &adv, &lsb) ? adv : 0;
}

/* The kerning of the 'kern' table for a pair, in font units (cached by pair). */
static fire_gfx_int fire_gfx_fontKernUnits(FireGfxTextFont* f, uint32_t left, uint32_t right) {
    enum { SLOTS = 1024 };
    uint32_t key = ((left & 0xFFFF) << 16 | (right & 0xFFFF)) + 1, at;
    double shift;
    if (f->kernPairs == NULL) {
        f->kernPairs = (uint32_t*)fire_gfx_calloc(SLOTS * 2, sizeof(uint32_t));
        if (f->kernPairs == NULL) return 0;
    }
    at = (key * 2654435761u) >> 22 & (SLOTS - 1);
    if (f->kernPairs[at * 2] == key) return (fire_gfx_int)(int32_t)f->kernPairs[at * 2 + 1];
    if (!fire_ttf_kerning(&f->ttfFont, (double)f->ttfFont.unitsPerEm, left, right, &shift)) shift = 0;
    f->kernPairs[at * 2] = key;
    f->kernPairs[at * 2 + 1] = (uint32_t)(int32_t)fire_gfx_roundHalfUp(shift);
    return fire_gfx_roundHalfUp(shift);
}

/* How far the synthetic bold smears a glyph of `size` to the right, in quarter pixels: proportional to the font size (size / 14 pixels) but at least one pixel, so the small
 * sizes of the UI (up to 17 px) get one pixel as before and a heading of 32 px about two. Quantised (rounded down) to quarters, so a size has one smear. The text is that much wider
 * (fire_gfx_fontMeasureWith). */
#define FIRE_GFX_BOLD_DIVISOR 14
static fire_gfx_int fire_gfx_boldQuarters(fire_gfx_int size) { fire_gfx_int q = size > 0 ? size * 4 / FIRE_GFX_BOLD_DIVISOR : 0; return q < 4 ? 4 : q; }

/* The coverage image (w x h, one byte per sample) smeared `smear16` sixteenths of a sample to the right: each sample is the sum of itself and the ones before it, up to the whole part
 * of the smear back, and the fractional part of the one after those (a tap with that weight), at most 255 - a stem gets that much wider without its edges being blended twice and grows
 * continuously with the smear. A new image (width *w + the smear rounded up), the old one freed. */
static int fire_gfx_emboldenImage(uint8_t** image, fire_gfx_int* w, fire_gfx_int h, fire_gfx_int smear16) {
    fire_gfx_int whole = smear16 / 16, part = smear16 % 16, nw = *w + whole + (part ? 1 : 0), x, y, k;
    uint8_t* out = (uint8_t*)fire_gfx_calloc((fire_gfx_size)nw * h, 1);
    if (out == NULL) return 0;
    for (y = 0; y < h; y++) {
        const uint8_t* row = *image + (fire_gfx_size)y * *w;
        uint8_t* dst = out + (fire_gfx_size)y * nw;
        for (x = 0; x < nw; x++) {
            uint32_t sum = 0;
            for (k = 0; k <= whole; k++) {
                fire_gfx_int r = x - k;
                if (r >= 0 && r < *w) sum += 16u * row[r];
            }
            if (part) {
                fire_gfx_int r = x - whole - 1;
                if (r >= 0 && r < *w) sum += (uint32_t)part * row[r];
            }
            sum = (sum + 8) >> 4;
            dst[x] = (uint8_t)(sum > 255 ? 255 : sum);
        }
    }
    fire_gfx_free(*image);
    *image = out; *w = nw;
    return 1;
}

/* LCD: three samples per pixel filtered over five (FreeType's default filter: the colour fringes fade, the sum of the weights is 256). */
static const uint32_t g_fireGfxLcdFilter[5] = { 8, 77, 86, 77, 8 };

/* Renders glyph `g` at `size`, `phase` quarters of a pixel to the right, as `flags` (FIRE_GFX_TEXT_HINT, _LCD) say, into the cache entry `c`. */
static void fire_gfx_fontRender(FireGfxTextFont* f, fire_gfx_int size, uint32_t g, fire_gfx_int phase, fire_gfx_int flags, FireGfxGlyph* c) {
    FireTtfOutline o;
    double xScale = (double)size / f->ttfFont.unitsPerEm, yScale = xScale, shift = (double)phase / FIRE_GFX_SUBPIXEL_STEPS;
    uint8_t* image = NULL;
    fire_gfx_int w = 0, h = 0, left = 0, top = 0, lcd = (flags & FIRE_GFX_TEXT_LCD) != 0;
    c->image = NULL; c->w = 0; c->h = 0; c->left = 0; c->top = 0; c->lcd = 0;
    if (!fire_ttf_glyphOutline(&f->ttfFont, g, &o)) { fire_ttf_outlineFree(&o); return; }
    if (o.numPoints == 0) { fire_ttf_outlineFree(&o); return; }
    if (flags & FIRE_GFX_TEXT_HINT) {
        if (!f->hint.ready) fire_hint_globals(&f->ttfFont, &f->hint);
        if (fire_hint_apply(&f->hint, &f->ttfFont, (double)size, &o)) yScale = 1.0;
    }
    if (!fire_ttf_rasterOutline(&o, lcd ? 3 * xScale : xScale, yScale, lcd ? 3 * shift : shift, &image, &w, &h, &left, &top)) { fire_ttf_outlineFree(&o); return; }
    fire_ttf_outlineFree(&o);
    if (image == NULL) return;
    if ((flags & FIRE_GFX_TEXT_BOLD) && !fire_gfx_emboldenImage(&image, &w, h, (lcd ? 3 : 1) * 4 * fire_gfx_boldQuarters(size))) { fire_gfx_free(image); return; }
    if (lcd) {
        /* the samples into pixels: the pixel column of the first sample, the samples shifted so that a pixel's three line up, filtered */
        fire_gfx_int pixLeft = (left >= 0 ? left / 3 : -((-left + 2) / 3)) - 1, offset = left - 3 * pixLeft, wp = (offset + w + 2 + 2) / 3, x, y, t;
        uint8_t* out = (uint8_t*)fire_gfx_calloc((fire_gfx_size)wp * h * 3, 1);
        if (out == NULL) { fire_gfx_free(image); return; }
        for (y = 0; y < h; y++) {
            const uint8_t* row = image + (fire_gfx_size)y * w;
            uint8_t* dst = out + (fire_gfx_size)y * wp * 3;
            for (x = 0; x < wp * 3; x++) {
                uint32_t sum = 0;
                for (t = -2; t <= 2; t++) {
                    fire_gfx_int r = x + t - offset;
                    if (r >= 0 && r < w) sum += g_fireGfxLcdFilter[t + 2] * row[r];
                }
                sum = (sum + 128) >> 8;
                dst[(flags & FIRE_GFX_TEXT_BGR) ? (x / 3) * 3 + 2 - x % 3 : x] = (uint8_t)(sum > 255 ? 255 : sum);
            }
        }
        fire_gfx_free(image);
        image = out; w = wp; left = pixLeft;
        c->lcd = 1;
    }
    c->image = image; c->w = w; c->h = h; c->left = left; c->top = top;
}

/* The glyph image of `g` at `size`, sub-pixel `phase`, `flags`: from the cache, or rendered now. NULL only without memory. */
static const FireGfxGlyph* fire_gfx_fontGlyph(FireGfxTextFont* f, fire_gfx_int size, uint32_t g, fire_gfx_int phase, fire_gfx_int flags) {
    uint64_t key;
    fire_gfx_size mask = FIRE_GFX_GLYPH_SLOTS - 1, at;
    FireGfxGlyph* c;
    flags &= FIRE_GFX_TEXT_HINT | FIRE_GFX_TEXT_LCD | FIRE_GFX_TEXT_BGR | FIRE_GFX_TEXT_BOLD;
    key = ((uint64_t)(g & 0xFFFFFF) | ((uint64_t)size << 24) | ((uint64_t)phase << 36) | ((uint64_t)flags << 40)) + 1;
    if (f->glyphs == NULL) {
        f->glyphs = (FireGfxGlyph*)fire_gfx_calloc(FIRE_GFX_GLYPH_SLOTS, sizeof(FireGfxGlyph));
        if (f->glyphs == NULL) return NULL;
        f->glyphCount = 0; f->glyphBytes = 0;
    }
    at = (fire_gfx_size)((key * 0x9E3779B97F4A7C15ull) >> 40) & mask;
    while (f->glyphs[at].key) {
        if (f->glyphs[at].key == key) return &f->glyphs[at];
        at = (at + 1) & mask;
    }
    if (f->glyphCount >= FIRE_GFX_GLYPH_SLOTS * 3 / 4 || f->glyphBytes > FIRE_GFX_GLYPH_BUDGET) {
        fire_gfx_glyphsClear(f);
        at = (fire_gfx_size)((key * 0x9E3779B97F4A7C15ull) >> 40) & mask;
    }
    c = &f->glyphs[at];
    fire_gfx_fontRender(f, size, g, phase, flags, c);
    c->key = key;
    f->glyphCount++;
    f->glyphBytes += (fire_gfx_size)c->w * c->h * (c->lcd ? 3 : 1) + sizeof(FireGfxGlyph);
    return c;
}

/* ---- blending in linear light ---- */

static uint16_t g_fireGfxToLinear[256];    /* sRGB -> linear (0 .. 65535) */
static uint8_t g_fireGfxToSrgb[4096];      /* linear >> 4 -> sRGB */
static fire_gfx_int g_fireGfxGammaReady = 0;

static double fire_gfx_srgbDecode(double v) { return v <= 0.04045 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4); }
static double fire_gfx_srgbEncode(double v) { return v <= 0.0031308 ? v * 12.92 : 1.055 * pow(v, 1.0 / 2.4) - 0.055; }

static void fire_gfx_gammaInit(void) {
    fire_gfx_int i;
    if (g_fireGfxGammaReady) return;
    for (i = 0; i < 256; i++) g_fireGfxToLinear[i] = (uint16_t)floor(fire_gfx_srgbDecode(i / 255.0) * 65535.0 + 0.5);
    for (i = 0; i < 4096; i++) {
        double v = fire_gfx_srgbEncode((i * 16 + 8) / 65535.0) * 255.0 + 0.5;
        g_fireGfxToSrgb[i] = (uint8_t)(v > 255 ? 255 : v);
    }
    for (i = 0; i < 256; i++) g_fireGfxToSrgb[g_fireGfxToLinear[i] >> 4] = (uint8_t)i;   /* (a colour comes back as itself) */
    g_fireGfxGammaReady = 1;
}

/* `rgb` with coverage a (0..255, per channel for LCD: ar, ag, ab) over the opaque pixel `dst`, in linear light. */
static uint32_t fire_gfx_mixLinear3(uint32_t dst, uint32_t rgb, uint32_t ar, uint32_t ag, uint32_t ab) {
    uint32_t r = ((uint32_t)g_fireGfxToLinear[rgb & 0xFF] * ar + (uint32_t)g_fireGfxToLinear[dst & 0xFF] * (255 - ar) + 127) / 255;
    uint32_t g = ((uint32_t)g_fireGfxToLinear[(rgb >> 8) & 0xFF] * ag + (uint32_t)g_fireGfxToLinear[(dst >> 8) & 0xFF] * (255 - ag) + 127) / 255;
    uint32_t b = ((uint32_t)g_fireGfxToLinear[(rgb >> 16) & 0xFF] * ab + (uint32_t)g_fireGfxToLinear[(dst >> 16) & 0xFF] * (255 - ab) + 127) / 255;
    return (uint32_t)g_fireGfxToSrgb[r >> 4] | ((uint32_t)g_fireGfxToSrgb[g >> 4] << 8) | ((uint32_t)g_fireGfxToSrgb[b >> 4] << 16) | 0xFF000000u;
}

/* The contrast for small sizes: blended in linear light, dark text on a light ground loses weight (and light text on dark gains it); the coverage of dark text is
 * raised (c^e with e < 1, like a light stem darkening), more for small sizes and for darker colours; light text a little lowered (e > 1). `contrast` 0..100. The curves are kept (a few by key). */
typedef struct FireGfxContrastLut { fire_gfx_int key; uint8_t table[256]; } FireGfxContrastLut;
static FireGfxContrastLut g_fireGfxContrast[16];

/* (the darkness of a colour: 1 - its luminance in linear light, in 8 steps) */
static fire_gfx_int fire_gfx_darknessStep(uint32_t rgb) {
    double l;
    fire_gfx_gammaInit();
    l = (0.2126 * g_fireGfxToLinear[rgb & 0xFF] + 0.7152 * g_fireGfxToLinear[(rgb >> 8) & 0xFF] + 0.0722 * g_fireGfxToLinear[(rgb >> 16) & 0xFF]) / 65535.0;
    return (fire_gfx_int)floor((1.0 - l) * 7.0 + 0.5);
}

static const uint8_t* fire_gfx_contrastTable(fire_gfx_int contrast, fire_gfx_int size, fire_gfx_int darkness) {
    fire_gfx_int sizeStep = size <= 12 ? 0 : size >= 32 ? 20 : size - 12, key = (contrast << 16) | (sizeStep << 8) | darkness, slot = (key * 31 + (key >> 8)) & 15, i;
    FireGfxContrastLut* lut = &g_fireGfxContrast[slot];
    if (lut->key != key + 1) {
        double sizeFactor = 1.0 - 0.75 * sizeStep / 20.0, k = contrast / 100.0 * sizeFactor * (darkness / 7.0 * 1.6 - 0.6), e = 1.0 / (1.0 + 1.2 * k);
        for (i = 0; i < 256; i++) lut->table[i] = (uint8_t)floor(pow(i / 255.0, e) * 255.0 + 0.5);
        lut->key = key + 1;
    }
    return lut->table;
}

/* For a target that blends in sRGB (the GPU): the coverage that gives about the result of the blend in linear light, assuming the ground is the opposite of the text
 * (white under dark text, black under light text). 8 steps of darkness, kept. */
static uint8_t g_fireGfxPreblend[8][256];
static fire_gfx_int g_fireGfxPreblendKey[8];
static const uint8_t* fire_gfx_preblendTable(uint32_t rgb, fire_gfx_int contrast, fire_gfx_int size) {
    fire_gfx_int d = fire_gfx_darknessStep(rgb), key = contrast * 1000 + (size > 40 ? 40 : size) + 1, i;
    const uint8_t* lut;
    double t, bg;
    if (g_fireGfxPreblendKey[d] == key) return g_fireGfxPreblend[d];
    lut = fire_gfx_contrastTable(contrast, size, d);
    t = (7 - d) / 7.0;   /* (the text as grey, linear) */
    bg = d >= 4 ? 1.0 : 0.0;
    for (i = 0; i < 256; i++) {
        double a = lut[i] / 255.0, e = fire_gfx_srgbEncode(t * a + bg * (1 - a)), ts = fire_gfx_srgbEncode(t), a2;
        a2 = fabs(ts - bg) < 0.03 ? a : (e - bg) / (ts - bg);
        if (a2 < 0) a2 = 0;
        if (a2 > 1) a2 = 1;
        g_fireGfxPreblend[d][i] = (uint8_t)floor(a2 * 255.0 + 0.5);
    }
    g_fireGfxPreblendKey[d] = key;
    return g_fireGfxPreblend[d];
}

static void fire_gfx_fontDrawBitmap(FireGfxTextFont* f, FireGfxSurface* s, fire_gfx_int x, fire_gfx_int y, const uint16_t* text, uint32_t n, fire_gfx_int size, const FireGfxPixel* fg, fire_gfx_int hasBg, const FireGfxPixel* bg) {
    fire_gfx_int cw, ch, fgVisible, gx, gy, k;
    FireGfxFontCell cell;
    const FireGfxBitmapFace* face;
    uint16_t rows[FIRE_GFX_MAX_ROWS];
    fire_gfx_int rowAt[FIRE_GFX_MAX_ROWS + 1];   /* where the rows of a glyph begin */
    uint32_t i;
    if (hasBg && !fire_gfx_visible(s, bg)) hasBg = 0;
    fgVisible = fire_gfx_visible(s, fg);
    if (!fgVisible && !hasBg) return;
    fire_gfx_fontCell(f, size, &cell);
    face = cell.face; cw = cell.width; ch = cell.height;
    rowAt[0] = 0;
    for (k = 0; k < face->rows; k++) rowAt[k + 1] = rowAt[k] + fire_gfx_fontRowCopies(&cell, k);
    for (i = 0; i < n; i++) {
        uint32_t c = fire_gfx_character(text[i]);
        if (hasBg) fire_gfx_rect(s, x, y, cw, ch, bg);
        if (fgVisible) {
            FireGfxBitmapFit local;
            const FireGfxBitmapFit* fit = fire_gfx_fontFit(f, face, c, cw, &local);
            fire_gfx_fontRows(&cell, c, rows);
            for (k = 0; k < face->rows; k++) {
                fire_gfx_int a = 0, b = 0, x0, x1;
                if (rowAt[k] == rowAt[k + 1]) continue;
                while (fire_gfx_bitmapRun(rows[k], face->columns, &a, &b)) {
                    fire_gfx_bitmapSpan(fit, a, b, &x0, &x1);
                    for (gy = rowAt[k]; gy < rowAt[k + 1]; gy++)
                        for (gx = x0; gx < x1; gx++) fire_gfx_put(s, x + gx, y + gy, fg);
                }
            }
        }
        x += cw;
    }
}

/* Name for comparing: lower case letters and digits only (ASCII; everything else is dropped). malloc'd. */
static char* fire_gfx_normalizeFontName(const char* name) {
    fire_gfx_size n = strlen(name), k = 0, i;
    char* out = (char*)fire_gfx_malloc(n + 1);
    if (out == NULL) return NULL;
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)name[i];
        if (c >= 'A' && c <= 'Z') out[k++] = (char)(c + 32);
        else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) out[k++] = (char)c;
    }
    out[k] = 0;
    return out;
}

/* Is `ext` (from the dot on) .ttf/.otf, or with `ttc` also .ttc - in any case? */
static fire_gfx_int fire_gfx_fontExtension(const char* ext, fire_gfx_int ttc) {
    char lower[5];
    fire_gfx_size i, n = strlen(ext);
    if (n != 4) return 0;
    for (i = 0; i < 4; i++) lower[i] = (ext[i] >= 'A' && ext[i] <= 'Z') ? (char)(ext[i] + 32) : ext[i];
    lower[4] = 0;
    return strcmp(lower, ".ttf") == 0 || strcmp(lower, ".otf") == 0 || (ttc && strcmp(lower, ".ttc") == 0);
}

/* "fonts/Roboto-Bold.ttf" -> "Roboto-Bold" (the last part of the path without the extension .ttf/.otf/.ttc). malloc'd. */
static char* fire_gfx_fontBaseName(const char* path) {
    const char* file = path;
    const char* p;
    const char* dot = NULL;
    char* out;
    fire_gfx_size n;
    for (p = path; *p; p++) if (*p == '/' || *p == '\\') file = p + 1;
    for (p = file; *p; p++) if (*p == '.') dot = p;
    n = strlen(file);
    if (dot != NULL && dot > file && fire_gfx_fontExtension(dot, 1)) n = (fire_gfx_size)(dot - file);
    out = (char*)fire_gfx_malloc(n + 1);
    if (out == NULL) return NULL;
    fire_gfx_copy(out, file, n);
    out[n] = 0;
    return out;
}

/* ---- the fonts installed on the system: the folders FIRE_FONT_DIRS (separated by ';'), then the usual font folders of Windows, macOS and Linux ---- */
typedef struct FireGfxSystemFont {
    char* path; char* key; char* familyKey; char* fullKey; fire_gfx_int namesRead;
    fire_gfx_int regular;          /* the regular face of its family (its style: fire_gfx_styleIsRegular) */
    fire_gfx_int probed, fontId;   /* (for the fallback: probed - `pages` the 256-character pages of its cmap -, the font once loaded, -1: it cannot be) */
    uint8_t* pages;
    uint32_t face;                 /* the font of a collection (.ttc): the probe adds an entry for each face after the first */
} FireGfxSystemFont;
typedef struct FireGfxSystemFonts {
    FireGfxSystemFont* entries;
    fire_gfx_size count, cap;
    fire_gfx_int scanned;
    char* dirsKey;
} FireGfxSystemFonts;

static const char* fire_gfx_env(const char* name) { const char* v = getenv(name); return v ? v : ""; }

/* `a` + `b` (malloc). */
static char* fire_gfx_concat(const char* a, const char* b) {
    fire_gfx_size x = strlen(a), y = strlen(b);
    char* out = (char*)fire_gfx_malloc(x + y + 1);
    if (out == NULL) return NULL;
    fire_gfx_copy(out, a, x);
    fire_gfx_copy(out + x, b, y + 1);
    return out;
}
static void fire_gfx_addFolder(FireFsList* out, char* owned) { if (owned != NULL) { fire_fs_listAdd(out, owned); fire_gfx_free(owned); } }

static void fire_gfx_fontFolders(FireFsList* out) {
    const char* dirs = fire_gfx_env("FIRE_FONT_DIRS");
    const char* win = fire_gfx_env("WINDIR");
    const char* local = fire_gfx_env("LOCALAPPDATA");
    const char* home = fire_gfx_env("HOME");
    const char* xdg = fire_gfx_env("XDG_DATA_HOME");
    const char* start = dirs;
    while (*dirs) {
        const char* end = strchr(start, ';');
        fire_gfx_size n = end == NULL ? strlen(start) : (fire_gfx_size)(end - start);
        if (n > 0) {
            char* part = (char*)fire_gfx_malloc(n + 1);
            if (part != NULL) { fire_gfx_copy(part, start, n); part[n] = 0; fire_fs_listAdd(out, part); fire_gfx_free(part); }
        }
        if (end == NULL) break;
        start = end + 1;
    }
#if defined(FIRE_FS_DRIVES) && !defined(_WIN32)
    /* DOS and Windows 3.x: only the folders of Windows - its TrueType fonts lie in SYSTEM (3.1) or FONTS - and FIRE_FONT_DIRS; not the folders of other
     * systems, which a DOS emulator may well show (Wine: the root of Linux is drive Z:, its hundreds of fonts would be read one by one) */
    if (!*win) win = fire_gfx_env("windir");   /* (Windows 3.x writes the name in lower case) */
    if (*win) { fire_gfx_addFolder(out, fire_gfx_concat(win, "/SYSTEM")); fire_gfx_addFolder(out, fire_gfx_concat(win, "/FONTS")); }
    (void)local; (void)home; (void)xdg;
#else
    if (*win) fire_gfx_addFolder(out, fire_gfx_concat(win, "/Fonts"));
    if (*local) fire_gfx_addFolder(out, fire_gfx_concat(local, "/Microsoft/Windows/Fonts"));
    fire_fs_listAdd(out, "/System/Library/Fonts");
    fire_fs_listAdd(out, "/System/Library/Fonts/Supplemental");
    fire_fs_listAdd(out, "/Library/Fonts");
    fire_fs_listAdd(out, "/usr/share/fonts");
    fire_fs_listAdd(out, "/usr/local/share/fonts");
    if (*home) {
        fire_gfx_addFolder(out, fire_gfx_concat(home, "/Library/Fonts"));
        fire_gfx_addFolder(out, fire_gfx_concat(home, "/.fonts"));
        fire_gfx_addFolder(out, fire_gfx_concat(home, "/.local/share/fonts"));
    }
    if (*xdg) fire_gfx_addFolder(out, fire_gfx_concat(xdg, "/fonts"));
#endif
}

/* The bytes of a file (malloc'd into *bytes, *size); 0 when it cannot be opened. */
static fire_gfx_int fire_gfx_readFile(const char* path, uint8_t** bytes, fire_gfx_size* size) {
    FireFsStatus status;
    FILE* f;
    uint8_t chunk[4096];
    fire_gfx_size got, n = 0, cap = 0;
    uint8_t* data = NULL;
    fire_gfx_set(&status, 0, sizeof status);
    f = fire_fs_open(path, 0, 0, &status);
    *bytes = NULL; *size = 0;
    if (!f) return 0;
    while ((got = fread(chunk, 1, sizeof chunk, f)) > 0) {
        if (n + got > cap) {
            fire_gfx_size c = cap ? cap * 2 : 65536;
            uint8_t* grown;
            while (c < n + got) c *= 2;
            grown = (uint8_t*)fire_gfx_realloc(data, cap, c);
            if (grown == NULL) { fire_gfx_free(data); fclose(f); return 0; }
            data = grown;
            cap = c;
        }
        fire_gfx_copy(data + n, chunk, got);
        n += got;
    }
    fclose(f);
    *bytes = data;
    *size = n;
    return 1;
}

static void fire_gfx_systemFontsClear(FireGfxSystemFonts* s) {
    fire_gfx_size i;
    for (i = 0; i < s->count; i++) { fire_gfx_free(s->entries[i].path); fire_gfx_free(s->entries[i].key); fire_gfx_free(s->entries[i].familyKey); fire_gfx_free(s->entries[i].fullKey); fire_gfx_free(s->entries[i].pages); }
    s->count = 0;
}

static void fire_gfx_systemFontsScan(FireGfxSystemFonts* s) {
    const char* key = fire_gfx_env("FIRE_FONT_DIRS");
    FireFsList folders = {NULL, 0, 0};
    fire_gfx_size i;
    if (s->scanned && s->dirsKey != NULL && strcmp(key, s->dirsKey) == 0) return;
    fire_gfx_systemFontsClear(s);
    fire_gfx_fontFolders(&folders);
    for (i = 0; i < folders.count; i++) {
        FireFsList files = {NULL, 0, 0}, wanted = {NULL, 0, 0};
        FireFsStatus st;
        fire_gfx_size k;
        fire_gfx_set(&st, 0, sizeof st);
        if (!fire_fs_list(folders.items[i], "*", 1, 0, &files, &st)) { fire_fs_listFree(&files); continue; }
        for (k = 0; k < files.count; k++) {
            const char* dot = strrchr(files.items[k], '.');
            if (dot == NULL) continue;
            if (fire_gfx_fontExtension(dot, 1)) fire_fs_listAdd(&wanted, files.items[k]);
        }
        fire_fs_listSort(&wanted);
        for (k = 0; k < wanted.count; k++) {
            FireGfxSystemFont e;
            char* base;
            if (!fire_gfx_grow((void**)&s->entries, &s->cap, s->count, sizeof(FireGfxSystemFont))) break;
            e.path = fire_gfx_strdup(wanted.items[k]);
            base = fire_gfx_fontBaseName(wanted.items[k]);
            e.key = base ? fire_gfx_normalizeFontName(base) : NULL;
            fire_gfx_free(base);
            e.familyKey = NULL; e.fullKey = NULL; e.namesRead = 0; e.regular = 0; e.probed = 0; e.fontId = 0; e.pages = NULL; e.face = 0;
            if (e.path == NULL || e.key == NULL) { fire_gfx_free(e.path); fire_gfx_free(e.key); continue; }
            s->entries[s->count++] = e;
        }
        fire_fs_listFree(&files);
        fire_fs_listFree(&wanted);
    }
    fire_fs_listFree(&folders);
    fire_gfx_free(s->dirsKey);
    s->dirsKey = fire_gfx_strdup(key);
    s->scanned = 1;
}

/* Reads the file and checks that it is a TrueType font (`out` NULL: a font of its own for the check). On success the caller frees *bytes. */
static fire_gfx_int fire_gfx_tryLoadFont(const char* path, uint8_t** bytes, fire_gfx_size* size, FireTtfFont* out) {
    FireTtfFont probe;
    FireTtfFont* f = out ? out : &probe;
    fire_gfx_int ok;
    if (!fire_gfx_readFile(path, bytes, size)) return 0;
    if (!out) fire_ttf_init(&probe);
    ok = fire_ttf_load(f, *bytes, *size);
    if (!out) fire_ttf_free(&probe);
    if (!ok) { fire_gfx_free(*bytes); *bytes = NULL; *size = 0; }
    return ok;
}

static fire_gfx_int fire_gfx_keyIs(const char* key, const char* name) { return key != NULL && strcmp(key, name) == 0; }

/* (the normalised style name of a font: the upright one of normal weight) */
static fire_gfx_int fire_gfx_styleIsRegular(const char* key) {
    return fire_gfx_keyIs(key, "regular") || fire_gfx_keyIs(key, "book") || fire_gfx_keyIs(key, "normal") || fire_gfx_keyIs(key, "roman");
}

/* The names of a system font (familyKey, fullKey, regular), read once. Only the directory of the file and its table 'name' are read: a system has hundreds of fonts, some of
 * them with tens of megabytes, and whoever looks for one by its name ("Segoe UI Bold" is segoeuib.ttf) asks them all. */
static void fire_gfx_systemFontNames(FireGfxSystemFont* e) {
    FireFsStatus st;
    FILE* file;
    uint8_t head[12], entry[16], off[4];
    uint32_t base = 0, tables, i, at = 0, len = 0;
    uint8_t* mem;
    if (e->namesRead) return;
    e->namesRead = 1;
    fire_gfx_set(&st, 0, sizeof st);
    file = fire_fs_open(e->path, 0, 0, &st);
    if (!file) return;
    if (fread(head, 1, 12, file) == 12) {
        uint32_t tag = ((uint32_t)head[0] << 24) | ((uint32_t)head[1] << 16) | ((uint32_t)head[2] << 8) | head[3];
        fire_gfx_int ok = 1;
        if (tag == 0x74746366u) {   /* a collection: the directory of the face */
            ok = fire_fs_seek(file, (int64_t)12 + 4 * (int64_t)e->face, SEEK_SET) && fread(off, 1, 4, file) == 4;
            if (ok) {
                base = ((uint32_t)off[0] << 24) | ((uint32_t)off[1] << 16) | ((uint32_t)off[2] << 8) | off[3];
                ok = fire_fs_seek(file, (int64_t)base, SEEK_SET) && fread(head, 1, 12, file) == 12;
            }
        }
        tables = ok ? ((uint32_t)head[4] << 8) | head[5] : 0;
        for (i = 0; i < tables && fread(entry, 1, 16, file) == 16; i++) {
            if (memcmp(entry, "name", 4) != 0) continue;
            at = ((uint32_t)entry[8] << 24) | ((uint32_t)entry[9] << 16) | ((uint32_t)entry[10] << 8) | entry[11];
            len = ((uint32_t)entry[12] << 24) | ((uint32_t)entry[13] << 16) | ((uint32_t)entry[14] << 8) | entry[15];
            break;
        }
    }
    /* (a font that has only this table: its names are read by the code that reads those of a loaded font) */
    if (len >= 6 && len <= 1024u * 1024u && (mem = (uint8_t*)fire_gfx_calloc(28 + (fire_gfx_size)len, 1)) != NULL) {
        FireTtfFont f;
        if (fire_fs_seek(file, (int64_t)at, SEEK_SET) && fread(mem + 28, 1, len, file) == len) {
            char* family;
            char* full;
            char* style;
            char* styleKey;
            fire_ttf_init(&f);
            fire_gfx_copy(mem, head, 4);
            mem[5] = 1;
            fire_gfx_copy(mem + 12, "name", 4);
            mem[23] = 28;
            fire_gfx_copy(mem + 24, entry + 12, 4);
            f.mem = mem;
            f.size = 28 + (fire_gfx_size)len;
            family = fire_ttf_name(&f, 1);
            full = fire_ttf_name(&f, 4);
            style = fire_ttf_name(&f, 2);
            styleKey = style ? fire_gfx_normalizeFontName(style) : NULL;
            e->regular = fire_gfx_styleIsRegular(styleKey);
            fire_gfx_free(e->familyKey); fire_gfx_free(e->fullKey);
            e->familyKey = family ? fire_gfx_normalizeFontName(family) : NULL;
            e->fullKey = full ? fire_gfx_normalizeFontName(full) : NULL;
            fire_gfx_free(family); fire_gfx_free(full); fire_gfx_free(style); fire_gfx_free(styleKey);
        }
        fire_gfx_free(mem);
    }
    fclose(file);
}

/* The bytes of the font file for a normalized name: a file with this name first, then a font whose full name it is, then one whose family name it is (its regular face
 * first). */
static fire_gfx_int fire_gfx_systemFontsFind(FireGfxSystemFonts* s, const char* name, uint8_t** bytes, fire_gfx_size* size) {
    fire_gfx_size i;
    fire_gfx_systemFontsScan(s);
    for (i = 0; i < s->count; i++)
        if (fire_gfx_keyIs(s->entries[i].key, name) && fire_gfx_tryLoadFont(s->entries[i].path, bytes, size, NULL)) return 1;
    for (i = 0; i < s->count; i++) fire_gfx_systemFontNames(&s->entries[i]);
    for (i = 0; i < s->count; i++)
        if (fire_gfx_keyIs(s->entries[i].fullKey, name) && fire_gfx_tryLoadFont(s->entries[i].path, bytes, size, NULL)) return 1;
    /* (a family: its regular face, not the first file of the folder - Inter-Black.otf, NotoSans-Bold.ttf) */
    for (i = 0; i < s->count; i++)
        if (s->entries[i].regular && fire_gfx_keyIs(s->entries[i].familyKey, name) && fire_gfx_tryLoadFont(s->entries[i].path, bytes, size, NULL)) return 1;
    for (i = 0; i < s->count; i++)
        if (fire_gfx_keyIs(s->entries[i].familyKey, name) && fire_gfx_tryLoadFont(s->entries[i].path, bytes, size, NULL)) return 1;
    return 0;
}

/* ---- the fonts of a program: ID 1 to 3 = the built-in 8x14, 8x8 and 8x16, ID 4 = the console font in other sizes than
 * its own, then the loaded ones (an ID is never used twice). 0 = the font of the renderer (no entry), -1 = none. */
typedef struct FireGfxFontName { char* key; fire_gfx_int id; } FireGfxFontName;
typedef struct FireGfxFontTable {
    FireGfxTextFont** fonts;
    fire_gfx_size count, cap;
    FireGfxFontName* names;
    fire_gfx_size nameCount, nameCap;
    char** systemMisses;
    fire_gfx_size missCount, missCap;
    FireGfxSystemFonts system;
    char** fallbackNames;              /* the chain of Fonts.SetFallback (normalised names; NULL: the default list) */
    fire_gfx_size fallbackCount;
    fire_gfx_int fallbackSystem, fallbackOff;   /* any system font may serve (default) / no fallback at all */
    uint32_t* fallbackKeys;            /* (code point -> font ID, 0: none; FIRE_GFX_FALLBACK_CACHE pairs) */
    fire_gfx_size fallbackUsed;
} FireGfxFontTable;

static fire_gfx_int fire_gfx_fontsPush(FireGfxFontTable* t, FireGfxTextFont* f) {
    if (!fire_gfx_grow((void**)&t->fonts, &t->cap, t->count, sizeof(FireGfxTextFont*))) return -1;
    t->fonts[t->count++] = f;
    return (fire_gfx_int)t->count - 1;
}

static void fire_gfx_fontTableInit(FireGfxFontTable* t) {
    fire_gfx_int i;
    fire_gfx_set(t, 0, sizeof *t);
    fire_gfx_fontsPush(t, NULL);
    for (i = 0; i <= FIRE_GFX_FONT_KINDS; i++) {
        FireGfxTextFont* f = fire_gfx_textFontNew();
        if (f) {
            f->name = fire_gfx_strdup(i < FIRE_GFX_FONT_KINDS ? g_fireGfxFontKinds[i].name : "console");
            f->bitmap = 1;
            if (i < FIRE_GFX_FONT_KINDS) f->kind = i; else f->sized = 1;
        }
        fire_gfx_fontsPush(t, f);
    }
    t->fallbackSystem = 1;
}

static FireGfxTextFont* fire_gfx_fontTableGet(const FireGfxFontTable* t, int64_t id) { return id > 0 && (fire_gfx_size)id < t->count ? t->fonts[(fire_gfx_size)id] : NULL; }

static fire_gfx_int fire_gfx_fontTableLoadFace(FireGfxFontTable* t, const uint8_t* data, fire_gfx_size size, uint32_t face) {
    FireGfxTextFont* f = fire_gfx_textFontNew();
    fire_gfx_int id;
    if (f == NULL) return -1;
    if (!fire_ttf_loadFace(&f->ttfFont, data, size, face)) { fire_gfx_textFontDelete(f); return -1; }
    f->name = fire_ttf_name(&f->ttfFont, 4);
    if (f->name != NULL && f->name[0] == 0) { fire_gfx_free(f->name); f->name = fire_ttf_name(&f->ttfFont, 1); }
    f->table = t;
    fire_gfx_textFontLoaded(f);
    id = fire_gfx_fontsPush(t, f);
    if (id < 0) fire_gfx_textFontDelete(f);
    return id;
}
static fire_gfx_int fire_gfx_fontTableLoad(FireGfxFontTable* t, const uint8_t* data, fire_gfx_size size) { return fire_gfx_fontTableLoadFace(t, data, size, 0); }

/* names[key] = id (the key is taken over). */
static void fire_gfx_fontTableSetName(FireGfxFontTable* t, char* key, fire_gfx_int id) {
    fire_gfx_size i;
    for (i = 0; i < t->nameCount; i++) if (strcmp(t->names[i].key, key) == 0) { t->names[i].id = id; fire_gfx_free(key); return; }
    if (!fire_gfx_grow((void**)&t->names, &t->nameCap, t->nameCount, sizeof(FireGfxFontName))) { fire_gfx_free(key); return; }
    t->names[t->nameCount].key = key;
    t->names[t->nameCount].id = id;
    t->nameCount++;
}
static const FireGfxFontName* fire_gfx_fontTableFindName(const FireGfxFontTable* t, const char* key) {
    fire_gfx_size i;
    for (i = 0; i < t->nameCount; i++) if (strcmp(t->names[i].key, key) == 0) return &t->names[i];
    return NULL;
}

static void fire_gfx_fontTableRegister(FireGfxFontTable* t, const char* name, fire_gfx_int id) {
    char* key;
    if (name == NULL) return;
    key = fire_gfx_normalizeFontName(name);
    if (key == NULL) return;
    if (key[0] == 0) { fire_gfx_free(key); return; }
    fire_gfx_fontTableSetName(t, key, id);
}

static fire_gfx_int fire_gfx_fontTableAdd(FireGfxFontTable* t, const uint8_t* data, fire_gfx_size size, const char* alias) {
    fire_gfx_int id = fire_gfx_fontTableLoad(t, data, size);
    char* text;
    if (id < 0) return -1;
    t->fonts[(fire_gfx_size)id]->added = 1;
    if (t->fallbackKeys) { fire_gfx_set(t->fallbackKeys, 0xFF, FIRE_GFX_FALLBACK_CACHE * 2 * sizeof(uint32_t)); t->fallbackUsed = 0; }
    text = fire_gfx_fontBaseName(alias);
    fire_gfx_fontTableRegister(t, text, id);
    fire_gfx_free(text);
    text = fire_ttf_name(&t->fonts[(fire_gfx_size)id]->ttfFont, 1);
    fire_gfx_fontTableRegister(t, text, id);
    fire_gfx_free(text);
    text = fire_ttf_name(&t->fonts[(fire_gfx_size)id]->ttfFont, 4);
    fire_gfx_fontTableRegister(t, text, id);
    fire_gfx_free(text);
    return id;
}

static fire_gfx_int fire_gfx_fontTableOpen(FireGfxFontTable* t, const char* name) {
    char* key = fire_gfx_normalizeFontName(name);
    const FireGfxFontName* known;
    uint8_t* bytes = NULL;
    fire_gfx_size size = 0, i;
    fire_gfx_int id;
    if (key == NULL) return -1;
    if (key[0] == 0 || strcmp(key, "console") == 0 || strcmp(key, "default") == 0) { fire_gfx_free(key); return 0; }
    if (strcmp(key, "14x8") == 0) { fire_gfx_free(key); return 1; }
    for (id = 0; id < FIRE_GFX_FONT_KINDS; id++) if (strcmp(key, g_fireGfxFontKinds[id].name) == 0) { fire_gfx_free(key); return id + 1; }
    known = fire_gfx_fontTableFindName(t, key);
    if (known != NULL) { id = known->id; fire_gfx_free(key); return id; }
    for (i = 0; i < t->missCount; i++) if (strcmp(t->systemMisses[i], key) == 0) { fire_gfx_free(key); return -1; }
    id = fire_gfx_systemFontsFind(&t->system, key, &bytes, &size) ? fire_gfx_fontTableLoad(t, bytes, size) : -1;
    fire_gfx_free(bytes);
    if (id < 0) {
        if (fire_gfx_grow((void**)&t->systemMisses, &t->missCap, t->missCount, sizeof(char*))) t->systemMisses[t->missCount++] = key;
        else fire_gfx_free(key);
        return -1;
    }
    fire_gfx_fontTableSetName(t, key, id);
    return id;
}

static fire_gfx_int fire_gfx_fontTableDestroy(FireGfxFontTable* t, int64_t id) {
    fire_gfx_size i, k = 0;
    if (id <= FIRE_GFX_CONSOLE_SIZED || (fire_gfx_size)id >= t->count || !t->fonts[(fire_gfx_size)id]) return 0;
    fire_gfx_textFontDelete(t->fonts[(fire_gfx_size)id]);
    t->fonts[(fire_gfx_size)id] = NULL;
    if (t->fallbackKeys) { fire_gfx_set(t->fallbackKeys, 0xFF, FIRE_GFX_FALLBACK_CACHE * 2 * sizeof(uint32_t)); t->fallbackUsed = 0; }
    for (i = 0; i < t->nameCount; i++) {
        if (t->names[i].id == id) fire_gfx_free(t->names[i].key);
        else t->names[k++] = t->names[i];
    }
    t->nameCount = k;
    return 1;
}


/* ---- fallback fonts: where a character the font has no glyph for is taken from ----
 * The chain: the names of Fonts.SetFallback (else the default list below: the fonts of Windows, macOS and Linux for Latin, Greek and Cyrillic, Arabic and Hebrew,
 * Chinese, Japanese and Korean, symbols and emoji, in that order), then the fonts added by the program (Fonts.Add / FromBytes), then - unless switched off - any font
 * of the system whose cmap has the character. To find those without reading hundreds of files whole, the system fonts are probed once: the cmap (which 256-character
 * pages it covers) and the names are read from each file. The answer for a code point is kept. */
static const char* const g_fireGfxFallbackDefault[] = {
    "Segoe UI", "Noto Sans", "DejaVu Sans", "Liberation Sans", "Arial", "Helvetica Neue", "Helvetica", "FreeSans",
    "Noto Sans Arabic", "Noto Naskh Arabic", "Noto Sans Hebrew", "Tahoma", "Geeza Pro", "Arial Hebrew",
    "Microsoft YaHei", "Microsoft YaHei UI", "PingFang SC", "Noto Sans CJK SC", "Noto Sans SC", "Source Han Sans SC", "WenQuanYi Zen Hei", "WenQuanYi Micro Hei",
    "Droid Sans Fallback", "Hiragino Sans GB", "SimSun", "Yu Gothic UI", "Meiryo", "MS Gothic", "Hiragino Sans", "IPAGothic", "IPAPGothic", "Noto Sans CJK JP",
    "Malgun Gothic", "Apple SD Gothic Neo", "Noto Sans CJK KR", "NanumGothic",
    "Segoe UI Symbol", "Segoe UI Emoji", "Noto Sans Symbols", "Noto Sans Symbols 2", "Noto Emoji", "Symbola", "Apple Symbols", "FreeSerif", "Unifont"
};

static uint32_t fire_gfx_rd16(const uint8_t* p) { return ((uint32_t)p[0] << 8) | p[1]; }
static uint32_t fire_gfx_rd32(const uint8_t* p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }
static void fire_gfx_setPages(uint8_t* pages, uint32_t lo, uint32_t hi) {
    uint32_t p;
    if (lo > hi) return;
    if (hi > 0x10FFFF) hi = 0x10FFFF;
    for (p = lo >> 8; p <= hi >> 8 && p < FIRE_GFX_PAGES; p++) pages[p >> 3] |= (uint8_t)(1u << (p & 7));
}

/* Reads `len` bytes at `offset` of the file (malloc'd); NULL when it cannot. */
static uint8_t* fire_gfx_readAt(FILE* file, uint32_t offset, uint32_t len) {
    uint8_t* data;
    if (len == 0 || len > 16 * 1024 * 1024 || !fire_fs_seek(file, (int64_t)offset, SEEK_SET)) return NULL;
    data = (uint8_t*)fire_gfx_malloc(len);
    if (data == NULL) return NULL;
    if (fread(data, 1, len, file) != len) { fire_gfx_free(data); return NULL; }
    return data;
}

/* The pages of the cmap subtable at `t` (of `len` bytes) - formats 4, 6 and 12. */
static void fire_gfx_cmapPages(const uint8_t* t, uint32_t len, uint8_t* pages) {
    uint32_t format, i;
    if (len < 8) return;
    format = fire_gfx_rd16(t);
    if (format == 4) {
        uint32_t segX2 = fire_gfx_rd16(t + 6);
        if (14 + segX2 * 2 + 2 > len) return;
        for (i = 0; i < segX2 / 2; i++) {
            uint32_t end = fire_gfx_rd16(t + 14 + i * 2), start = fire_gfx_rd16(t + 16 + segX2 + i * 2);
            if (start == 0xFFFF) continue;
            fire_gfx_setPages(pages, start, end);
        }
    } else if (format == 6) {
        uint32_t first = fire_gfx_rd16(t + 6), count = fire_gfx_rd16(t + 8);
        if (count) fire_gfx_setPages(pages, first, first + count - 1);
    } else if (format == 12 && len >= 16) {
        uint32_t groups = fire_gfx_rd32(t + 12);
        for (i = 0; i < groups && 16 + i * 12 + 12 <= len; i++) fire_gfx_setPages(pages, fire_gfx_rd32(t + 16 + i * 12), fire_gfx_rd32(t + 20 + i * 12));
    }
}

/* A name of the 'name' table (UTF-16 records of Windows, or Macintosh Roman) as a key for comparing (normalised); NULL if there is none. */
static char* fire_gfx_nameKey(const uint8_t* t, uint32_t len, uint32_t nameId) {
    uint32_t count, strings, i;
    char ascii[256];
    if (len < 6) return NULL;
    count = fire_gfx_rd16(t + 2); strings = fire_gfx_rd16(t + 4);
    for (i = 0; i < count && 6 + i * 12 + 12 <= len; i++) {
        const uint8_t* rec = t + 6 + i * 12;
        uint32_t platform = fire_gfx_rd16(rec), id = fire_gfx_rd16(rec + 6), length = fire_gfx_rd16(rec + 8), offset = fire_gfx_rd16(rec + 10), k, n = 0;
        if (id != nameId || strings + offset + length > len) continue;
        if (platform == 3 || platform == 0) { for (k = 0; k + 1 < length && n < 255; k += 2) { uint32_t c = fire_gfx_rd16(t + strings + offset + k); ascii[n++] = c < 128 ? (char)c : '_'; } }
        else if (platform == 1) { for (k = 0; k < length && n < 255; k++) ascii[n++] = (char)(t[strings + offset + k] & 0x7F); }
        else continue;
        ascii[n] = 0;
        return fire_gfx_normalizeFontName(ascii);
    }
    return NULL;
}

/* Probes a system font: the pages its cmap covers (none for a font without outlines - only colour bitmaps) and its family and full name; the first face of
 * a collection adds an entry for each of its other faces (up to 16) to `s`. */
static void fire_gfx_probeSystemFont(FireGfxSystemFonts* s, fire_gfx_size index) {
    FireGfxSystemFont* e = &s->entries[index];
    uint32_t faces = 1;
    FireFsStatus st;
    FILE* file;
    uint8_t head[12];
    uint8_t* dir = NULL;
    uint32_t base = 0, numTables, i, cmapOff = 0, cmapLen = 0, nameOff = 0, nameLen = 0, outlines = 0;
    e->probed = 1;
    e->pages = (uint8_t*)fire_gfx_calloc(FIRE_GFX_PAGES / 8, 1);
    if (e->pages == NULL) return;
    fire_gfx_set(&st, 0, sizeof st);
    file = fire_fs_open(e->path, 0, 0, &st);
    if (!file) return;
    if (fread(head, 1, 12, file) == 12 && fire_gfx_rd32(head) == 0x74746366u) {   /* a collection: the directory of the face */
        uint8_t* off = fire_gfx_readAt(file, 12 + 4 * e->face, 4);
        faces = fire_gfx_rd32(head + 8);
        if (off) { base = fire_gfx_rd32(off); fire_gfx_free(off); }
        if (!fire_fs_seek(file, (int64_t)base, SEEK_SET) || fread(head, 1, 12, file) != 12) { fclose(file); return; }
    }
    numTables = fire_gfx_rd16(head + 4);
    if (fire_gfx_rd32(head) == 0x00010000u || fire_gfx_rd32(head) == 0x74727565u || fire_gfx_rd32(head) == 0x4F54544Fu) dir = fire_gfx_readAt(file, base + 12, numTables * 16);
    if (dir != NULL) {
        for (i = 0; i < numTables; i++) {
            uint32_t tag = fire_gfx_rd32(dir + i * 16), off = fire_gfx_rd32(dir + i * 16 + 8), len = fire_gfx_rd32(dir + i * 16 + 12);
            if (tag == 0x636D6170u) { cmapOff = off; cmapLen = len; }          /* cmap */
            else if (tag == 0x6E616D65u) { nameOff = off; nameLen = len; }    /* name */
            else if (tag == 0x676C7966u || tag == 0x43464620u) outlines = 1;   /* glyf, 'CFF ' */
        }
        fire_gfx_free(dir);
    }
    if (nameLen && !e->namesRead) {
        uint8_t* names = fire_gfx_readAt(file, nameOff, nameLen);
        if (names) {
            fire_gfx_free(e->familyKey); fire_gfx_free(e->fullKey);
            e->familyKey = fire_gfx_nameKey(names, nameLen, 1);
            e->fullKey = fire_gfx_nameKey(names, nameLen, 4);
            { char* style = fire_gfx_nameKey(names, nameLen, 2); e->regular = fire_gfx_styleIsRegular(style); fire_gfx_free(style); }
            e->namesRead = 1;
            fire_gfx_free(names);
        }
    }
    if (outlines && cmapLen >= 4) {
        uint8_t* cmap = fire_gfx_readAt(file, cmapOff, cmapLen);
        if (cmap) {
            uint32_t entries = fire_gfx_rd16(cmap + 2);
            fire_gfx_int pass;
            for (pass = 0; pass < 2; pass++)
                for (i = 0; i < entries && 4 + i * 8 + 8 <= cmapLen; i++) {
                    uint32_t platform = fire_gfx_rd16(cmap + 4 + i * 8), encoding = fire_gfx_rd16(cmap + 6 + i * 8), off = fire_gfx_rd32(cmap + 8 + i * 8);
                    fire_gfx_int full = (platform == 0 && encoding == 4) || (platform == 3 && encoding == 10), bmp = (platform == 0 && encoding == 3) || (platform == 3 && encoding == 1);
                    if ((pass == 0 && full) || (pass == 1 && bmp)) { if (off < cmapLen) fire_gfx_cmapPages(cmap + off, cmapLen - off, e->pages); pass = 2; break; }
                }
            fire_gfx_free(cmap);
        }
    }
    fclose(file);
    if (e->face == 0 && faces > 1) {
        uint32_t k;
        for (k = 1; k < faces && k < 16; k++) {
            FireGfxSystemFont more;
            if (!fire_gfx_grow((void**)&s->entries, &s->cap, s->count, sizeof(FireGfxSystemFont))) break;
            e = &s->entries[index];   /* (the array may have moved) */
            more = *e;
            more.path = fire_gfx_strdup(e->path); more.key = e->key ? fire_gfx_strdup(e->key) : NULL;
            more.familyKey = NULL; more.fullKey = NULL; more.namesRead = 0; more.regular = 0; more.probed = 0; more.fontId = 0; more.pages = NULL; more.face = k;
            if (more.path == NULL) { fire_gfx_free(more.key); break; }
            s->entries[s->count++] = more;
        }
    }
}

static fire_gfx_int fire_gfx_hasPage(const uint8_t* pages, uint32_t cp) { uint32_t p = cp >> 8; return pages != NULL && p < FIRE_GFX_PAGES && (pages[p >> 3] >> (p & 7)) & 1; }


/* The font of a system font entry (loaded now if it was not; -1 if it cannot be). */
static fire_gfx_int fire_gfx_systemFontId(FireGfxFontTable* t, FireGfxSystemFont* e) {
    uint8_t* bytes;
    fire_gfx_size size;
    if (e->fontId != 0) return e->fontId;
    e->fontId = -1;
    if (fire_gfx_readFile(e->path, &bytes, &size)) {
        fire_gfx_int id = fire_gfx_fontTableLoadFace(t, bytes, size, e->face);
        fire_gfx_free(bytes);
        if (id > 0) { e->fontId = id; t->fonts[(fire_gfx_size)id]->added = 2; }
    }
    return e->fontId;
}

static fire_gfx_int fire_gfx_fontHas(FireGfxFontTable* t, fire_gfx_int id, uint32_t cp) {
    FireGfxTextFont* f = fire_gfx_fontTableGet(t, id);
    return f != NULL && !f->bitmap && fire_ttf_hasOutlines(&f->ttfFont) && fire_gfx_fontGlyphOf(f, cp) != 0;
}

static void fire_gfx_probeAll(FireGfxFontTable* t) {
    fire_gfx_size i;
    fire_gfx_systemFontsScan(&t->system);
    for (i = 0; i < t->system.count; i++) if (!t->system.entries[i].probed) fire_gfx_probeSystemFont(&t->system, i);
}

/* A name of the chain: the font with this name that has `cp` - a font of the program by that name, else a system font (by file name, full name, family name - its regular face first). */
static fire_gfx_int fire_gfx_fallbackByName(FireGfxFontTable* t, const char* key, uint32_t cp) {
    const FireGfxFontName* known = fire_gfx_fontTableFindName(t, key);
    fire_gfx_size i;
    fire_gfx_int pass;
    if (known != NULL) return fire_gfx_fontHas(t, known->id, cp) ? known->id : -1;
    for (pass = 0; pass < 4; pass++)
        for (i = 0; i < t->system.count; i++) {
            FireGfxSystemFont* e = &t->system.entries[i];
            const char* k = pass == 0 ? e->key : pass == 1 ? e->fullKey : e->familyKey;
            fire_gfx_int id;
            if (pass == 2 && !e->regular) continue;
            if (!fire_gfx_keyIs(k, key) || !fire_gfx_hasPage(e->pages, cp)) continue;
            id = fire_gfx_systemFontId(t, e);
            if (id > 0 && fire_gfx_fontHas(t, id, cp)) return id;
        }
    return -1;
}

/* The font of the chain for code point `cp` (not `primary`); 0: none has it. */
static fire_gfx_int fire_gfx_fallbackFind(FireGfxFontTable* t, uint32_t cp) {
    fire_gfx_size i;
    if (t->fallbackOff) return 0;
    fire_gfx_probeAll(t);
    if (t->fallbackNames != NULL) {
        for (i = 0; i < t->fallbackCount; i++) { fire_gfx_int id = fire_gfx_fallbackByName(t, t->fallbackNames[i], cp); if (id > 0) return id; }
    } else {
        for (i = 0; i < sizeof g_fireGfxFallbackDefault / sizeof g_fireGfxFallbackDefault[0]; i++) {
            char* key = fire_gfx_normalizeFontName(g_fireGfxFallbackDefault[i]);
            fire_gfx_int id = key ? fire_gfx_fallbackByName(t, key, cp) : -1;
            fire_gfx_free(key);
            if (id > 0) return id;
        }
    }
    for (i = 3; i < t->count; i++) if (t->fonts[i] != NULL && t->fonts[i]->added == 1 && fire_gfx_fontHas(t, (fire_gfx_int)i, cp)) return (fire_gfx_int)i;
    if (t->fallbackSystem)
        for (i = 0; i < t->system.count; i++) {
            FireGfxSystemFont* e = &t->system.entries[i];
            fire_gfx_int id;
            if (!fire_gfx_hasPage(e->pages, cp)) continue;
            id = fire_gfx_systemFontId(t, e);
            if (id > 0 && fire_gfx_fontHas(t, id, cp)) return id;
        }
    return 0;
}

/* The fallback font for `cp`, kept per code point; NULL: none. */
static FireGfxTextFont* fire_gfx_fallback(FireGfxFontTable* t, uint32_t cp) {
    uint32_t at;
    fire_gfx_int id;
    if (t == NULL || t->fallbackOff) return NULL;
    if (t->fallbackKeys == NULL) {
        t->fallbackKeys = (uint32_t*)fire_gfx_malloc(FIRE_GFX_FALLBACK_CACHE * 2 * sizeof(uint32_t));
        if (t->fallbackKeys == NULL) return NULL;
        fire_gfx_set(t->fallbackKeys, 0xFF, FIRE_GFX_FALLBACK_CACHE * 2 * sizeof(uint32_t));
        t->fallbackUsed = 0;
    }
    at = (cp * 2654435761u >> 21) & (FIRE_GFX_FALLBACK_CACHE - 1);
    while (t->fallbackKeys[at * 2] != 0xFFFFFFFFu) {
        if (t->fallbackKeys[at * 2] == cp) { id = (fire_gfx_int)t->fallbackKeys[at * 2 + 1]; return id > 0 ? fire_gfx_fontTableGet(t, id) : NULL; }
        at = (at + 1) & (FIRE_GFX_FALLBACK_CACHE - 1);
    }
    id = fire_gfx_fallbackFind(t, cp);
    if (t->fallbackUsed >= FIRE_GFX_FALLBACK_CACHE / 2) {
        fire_gfx_set(t->fallbackKeys, 0xFF, FIRE_GFX_FALLBACK_CACHE * 2 * sizeof(uint32_t));
        t->fallbackUsed = 0;
        at = (cp * 2654435761u >> 21) & (FIRE_GFX_FALLBACK_CACHE - 1);
    }
    t->fallbackKeys[at * 2] = cp;
    t->fallbackKeys[at * 2 + 1] = (uint32_t)id;
    t->fallbackUsed++;
    return id > 0 ? fire_gfx_fontTableGet(t, id) : NULL;
}

/* Sets the chain: `names` the font names separated by ';' (NULL or "": the default list), `system` whether any system font may serve, `off` no fallback at all. */
static void fire_gfx_fontTableSetFallback(FireGfxFontTable* t, const char* names, fire_gfx_int system, fire_gfx_int off) {
    fire_gfx_size i;
    for (i = 0; i < t->fallbackCount; i++) fire_gfx_free(t->fallbackNames[i]);
    fire_gfx_free(t->fallbackNames);
    t->fallbackNames = NULL; t->fallbackCount = 0;
    if (names != NULL && *names) {
        fire_gfx_size cap = 0;
        const char* start = names;
        for (;;) {
            const char* end = strchr(start, ';');
            fire_gfx_size n = end ? (fire_gfx_size)(end - start) : strlen(start);
            char* part = (char*)fire_gfx_malloc(n + 1);
            if (part != NULL) {
                char* key;
                fire_gfx_copy(part, start, n); part[n] = 0;
                key = fire_gfx_normalizeFontName(part);
                fire_gfx_free(part);
                if (key != NULL && key[0] && fire_gfx_grow((void**)&t->fallbackNames, &cap, t->fallbackCount, sizeof(char*))) t->fallbackNames[t->fallbackCount++] = key;
                else fire_gfx_free(key);
            }
            if (end == NULL) break;
            start = end + 1;
        }
        if (t->fallbackNames == NULL) { t->fallbackNames = (char**)fire_gfx_malloc(sizeof(char*)); }
    }
    t->fallbackSystem = system;
    t->fallbackOff = off;
    if (t->fallbackKeys) { fire_gfx_set(t->fallbackKeys, 0xFF, FIRE_GFX_FALLBACK_CACHE * 2 * sizeof(uint32_t)); t->fallbackUsed = 0; }
}

/* ---- the layout of a line: characters -> fonts -> runs (one font, script and direction) -> glyphs (GSUB) -> positions (GPOS / kern) -> the visual order ---- */

/* A glyph of a laid out line: its font, its pen position (x from the start of the line, y up from the baseline - for marks), the character it comes from (UTF-16 index). */
typedef struct FireGfxPlaced { FireGfxTextFont* font; uint32_t glyph; double x, y; uint32_t cluster; } FireGfxPlaced;
#if defined(ESP_PLATFORM) || defined(FIRE_GFX_SMALL_CACHE)
enum { FIRE_GFX_LINE_LOCAL = 24, FIRE_GFX_LAYOUT_LOCAL = 32 };   /* (what a line keeps on the stack before it takes the heap) */
#else
enum { FIRE_GFX_LINE_LOCAL = 128, FIRE_GFX_LAYOUT_LOCAL = 256 };
#endif
typedef struct FireGfxLine {
    FireGfxPlaced* g;
    uint32_t n, cap;
    double width;
    FireGfxPlaced local[FIRE_GFX_LINE_LOCAL];
} FireGfxLine;

static void fire_gfx_lineInit(FireGfxLine* l) { l->g = l->local; l->n = 0; l->cap = FIRE_GFX_LINE_LOCAL; l->width = 0; }
static void fire_gfx_lineFree(FireGfxLine* l) { if (l->g != l->local) fire_gfx_free(l->g); fire_gfx_lineInit(l); }
static FireGfxPlaced* fire_gfx_linePush(FireGfxLine* l) {
    if (l->n == l->cap) {
        uint32_t cap = l->cap * 2;
        FireGfxPlaced* grown = (FireGfxPlaced*)fire_gfx_malloc((fire_gfx_size)cap * sizeof(FireGfxPlaced));
        if (grown == NULL) return NULL;
        fire_gfx_copy(grown, l->g, (fire_gfx_size)l->n * sizeof(FireGfxPlaced));
        if (l->g != l->local) fire_gfx_free(l->g);
        l->g = grown;
        l->cap = cap;
    }
    return &l->g[l->n++];
}

static const char* fire_gfx_scriptTag(fire_gfx_int script) {
    switch (script) {
        case FIRE_SCRIPT_LATIN: return "latn";
        case FIRE_SCRIPT_GREEK: return "grek";
        case FIRE_SCRIPT_CYRILLIC: return "cyrl";
        case FIRE_SCRIPT_HEBREW: return "hebr";
        case FIRE_SCRIPT_ARABIC: return "arab";
        case FIRE_SCRIPT_HAN: return "hani";
        case FIRE_SCRIPT_KANA: return "kana";
        case FIRE_SCRIPT_HANGUL: return "hang";
        case FIRE_SCRIPT_THAI: return "thai";
        case FIRE_SCRIPT_DEVANAGARI: return "dev2";
        default: return "DFLT";
    }
}

/* (a run of characters: [start, end) of the arrays of the line, one font, one level, one script) */
typedef struct FireGfxTextRun { uint32_t start, end; FireGfxTextFont* font; uint8_t level; fire_gfx_int script; FireOtlBuffer glyphs; } FireGfxTextRun;

/* Shapes a run into its glyph buffer: the glyphs, the substitutions, the advances and positions in font units. */
static void fire_gfx_shapeRun(FireGfxTextRun* run, const uint32_t* cps, fire_gfx_int flags) {
    FireGfxTextFont* f = run->font;
    const FireTtfFont* ttf = &f->ttfFont;
    FireOtlBuffer* b = &run->glyphs;
    uint32_t n = run->end - run->start, i, global = FIRE_OTL_CCMP | FIRE_OTL_LOCL | FIRE_OTL_RLIG;
    const char* script = fire_gfx_scriptTag(run->script);
    fire_gfx_int positioned = 0;
    if (flags & FIRE_GFX_TEXT_LIGATURES) global |= FIRE_OTL_LIGA | FIRE_OTL_CLIG | FIRE_OTL_CALT;
    b->n = 0;
    if (!fire_otl_reserve(b, n)) return;
    for (i = 0; i < n; i++) {
        uint32_t cp = cps[run->start + i];
        FireOtlGlyph* g = &b->g[i];
        if (run->level & 1) cp = fire_uni_mirror(cp);
        g->cp = cp; g->cluster = i; g->mask = global;
        g->glyph = fire_gfx_fontGlyphOf(f, cp);
        g->glyphClass = fire_otl_glyphClass(ttf, &f->otl, g->glyph, cp);
        g->xOffset = 0; g->yOffset = 0; g->attach = -1; g->attachX = 0; g->attachY = 0;
    }
    b->n = n;
    if (f->otl.gsub) {
        if (run->script == FIRE_SCRIPT_ARABIC) {
            uint8_t localForms[FIRE_GFX_LAYOUT_LOCAL];
            uint8_t* forms = n <= FIRE_GFX_LAYOUT_LOCAL ? localForms : (uint8_t*)fire_gfx_malloc(n);
            if (forms != NULL) {
                fire_uni_arabicForms(cps + run->start, n, forms);
                for (i = 0; i < n; i++) {
                    static const uint32_t bits[5] = { 0, FIRE_OTL_ISOL, FIRE_OTL_FINA, FIRE_OTL_MEDI, FIRE_OTL_INIT };
                    b->g[i].mask |= bits[forms[i]];
                }
                if (forms != localForms) fire_gfx_free(forms);
            }
        }
        fire_otl_substitute(ttf, &f->otl, b, script, global | FIRE_OTL_ISOL | FIRE_OTL_FINA | FIRE_OTL_MEDI | FIRE_OTL_INIT);
    }
    for (i = 0; i < b->n; i++) { b->g[i].xAdvance = fire_gfx_fontAdvanceUnits(f, b->g[i].glyph); b->g[i].mask |= FIRE_OTL_KERN | FIRE_OTL_MARK | FIRE_OTL_MKMK; }
    if (f->otl.gpos) positioned = fire_otl_position(ttf, &f->otl, b, script, ((flags & FIRE_GFX_TEXT_KERNING) ? FIRE_OTL_KERN : 0) | FIRE_OTL_MARK | FIRE_OTL_MKMK);
    if ((flags & FIRE_GFX_TEXT_KERNING) && !(positioned & 2))
        for (i = 0; i + 1 < b->n; i++) {
            uint32_t k = i + 1;
            if (b->g[i].glyphClass == FIRE_OTL_MARKCLASS) continue;
            while (k < b->n && b->g[k].glyphClass == FIRE_OTL_MARKCLASS) k++;
            if (k < b->n) b->g[i].xAdvance += fire_gfx_fontKernUnits(f, b->g[i].glyph, b->g[k].glyph);
        }
    /* marks: attached ones have no advance; a combining diacritic the font does not position (or gives an advance) goes centred over the glyph before it (above a
     * capital: higher) */
    for (i = 0; i < b->n; i++) {
        FireOtlGlyph* g = &b->g[i];
        fire_gfx_int j, mb[4], bb[4];
        if (g->attach >= 0) { g->xAdvance = 0; continue; }
        if (!fire_uni_isDiacritic(g->cp)) continue;
        for (j = (fire_gfx_int)i - 1; j >= 0 && b->g[j].glyphClass == FIRE_OTL_MARKCLASS; j--) {}
        if (j < 0 || !fire_ttf_glyphBox(ttf, g->glyph, mb) || !fire_ttf_glyphBox(ttf, b->g[j].glyph, bb)) continue;
        g->attach = j;
        g->attachX = (bb[0] + bb[2]) / 2 - (mb[0] + mb[2]) / 2;
        g->attachY = 0;
        {
            double xh;
            if (!f->hint.ready) fire_hint_globals(ttf, &f->hint);
            xh = f->hint.zones[FIRE_HINT_XHEIGHT].valid ? f->hint.zones[FIRE_HINT_XHEIGHT].ref : ttf->unitsPerEm * 0.5;
            if (mb[1] >= xh * 0.6 && bb[3] > xh) g->attachY = (int32_t)(bb[3] - xh);
            else if (mb[3] <= 0 && bb[1] < 0) g->attachY = bb[1];
        }
        g->xAdvance = 0;
    }
}

/* Lays out a line of TrueType text in `f` at `size`: the glyphs into `line` (in visual order), its width (fractions kept) into line->width. */
static void fire_gfx_layoutLine(FireGfxTextFont* f, const uint16_t* text, uint32_t n, fire_gfx_int size, fire_gfx_int flags, FireGfxLine* line) {
    enum { LOCAL = FIRE_GFX_LAYOUT_LOCAL };
    uint32_t localCps[LOCAL], localAt[LOCAL];
    FireGfxTextFont* localFonts[LOCAL];
    uint8_t localLevels[LOCAL], localTypes[LOCAL];
    FireGfxTextRun localRuns[16];
    uint32_t* cps = localCps;
    uint32_t* at = localAt;
    FireGfxTextFont** fonts = localFonts;
    uint8_t* levels = localLevels;
    uint8_t* types = localTypes;
    FireGfxTextRun* runs = localRuns;
    uint32_t count = 0, i = 0, runCount = 0, runCap = 16, r;
    uint32_t localOrder[16];
    uint32_t* order = localOrder;
    uint8_t localRunLevels[16];
    uint8_t* runLevels = localRunLevels;
    double pen = 0;
    FireGfxTextFont* last = f;
    fire_gfx_int bidi;
    fire_gfx_lineInit(line);
    if (n > LOCAL) {
        cps = (uint32_t*)fire_gfx_malloc(n * sizeof(uint32_t)); at = (uint32_t*)fire_gfx_malloc(n * sizeof(uint32_t));
        fonts = (FireGfxTextFont**)fire_gfx_malloc(n * sizeof(FireGfxTextFont*)); levels = (uint8_t*)fire_gfx_malloc(n); types = (uint8_t*)fire_gfx_malloc(n);
        if (!cps || !at || !fonts || !levels || !types) goto done;
    }
    /* the characters and their fonts */
    while (i < n) {
        uint32_t start = i, cp = fire_gfx_nextCodePoint(text, n, &i);
        FireGfxTextFont* font = f;
        if (cp < 0x20) continue;
        if (fire_gfx_fontGlyphOf(f, cp) == 0) {
            if (fire_uni_isIgnorable(cp)) continue;   /* (a joiner, a variation selector: not drawn) */
            if (fire_uni_isMark(cp) && last != f && fire_gfx_fontGlyphOf(last, cp) != 0) font = last;
            else { FireGfxTextFont* other = fire_gfx_fallback(f->table, cp); if (other != NULL) font = other; }
        }
        cps[count] = cp; at[count] = start; fonts[count] = font;
        last = font;
        count++;
    }
    if (count == 0) goto done;
    bidi = fire_uni_needsBidi(cps, count);
    if (bidi) fire_uni_bidiLevels(cps, count, levels, types);
    else fire_gfx_set(levels, 0, count);
    /* the runs */
    i = 0;
    while (i < count) {
        uint32_t k = i + 1;
        fire_gfx_int script = fire_uni_script(cps[i]);
        while (k < count && fonts[k] == fonts[i] && levels[k] == levels[i]) {
            fire_gfx_int s = fire_uni_script(cps[k]);
            if (s != FIRE_SCRIPT_COMMON && script != FIRE_SCRIPT_COMMON && s != script) break;
            if (script == FIRE_SCRIPT_COMMON) script = s;
            k++;
        }
        if (runCount == runCap) {
            FireGfxTextRun* grown = (FireGfxTextRun*)fire_gfx_malloc(runCap * 2 * sizeof(FireGfxTextRun));
            if (grown == NULL) break;
            fire_gfx_copy(grown, runs, runCount * sizeof(FireGfxTextRun));
            if (runs != localRuns) fire_gfx_free(runs);
            runs = grown;
            runCap *= 2;
        }
        runs[runCount].start = i; runs[runCount].end = k; runs[runCount].font = fonts[i]; runs[runCount].level = levels[i]; runs[runCount].script = script;
        runs[runCount].glyphs.g = NULL; runs[runCount].glyphs.n = 0; runs[runCount].glyphs.cap = 0;
        runCount++;
        i = k;
    }
    for (r = 0; r < runCount; r++) fire_gfx_shapeRun(&runs[r], cps, flags);
    /* the visual order of the runs (L2 on runs), the glyphs of a right-to-left run backwards */
    if (runCount > 16) {
        order = (uint32_t*)fire_gfx_malloc(runCount * sizeof(uint32_t)); runLevels = (uint8_t*)fire_gfx_malloc(runCount);
        if (!order || !runLevels) goto freeRuns;
    }
    for (r = 0; r < runCount; r++) runLevels[r] = runs[r].level;
    fire_uni_bidiOrder(runLevels, runCount, order);
    for (r = 0; r < runCount; r++) {
        FireGfxTextRun* run = &runs[order[r]];
        FireOtlBuffer* b = &run->glyphs;
        double scale = (double)size / run->font->ttfFont.unitsPerEm;
        uint32_t first = line->n, k;
        fire_gfx_int rtl = run->level & 1;
        for (k = 0; k < b->n; k++) {
            const FireOtlGlyph* g = &b->g[rtl ? b->n - 1 - k : k];
            FireGfxPlaced* p = fire_gfx_linePush(line);
            if (p == NULL) break;
            p->font = run->font; p->glyph = g->glyph;
            p->x = pen + g->xOffset * scale; p->y = g->yOffset * scale;
            p->cluster = at[run->start + (g->cluster < run->end - run->start ? g->cluster : 0)];
            pen += g->xAdvance * scale;
        }
        /* the marks on their glyphs */
        for (k = 0; k < b->n && first + k < line->n; k++) {
            const FireOtlGlyph* g = &b->g[rtl ? b->n - 1 - k : k];
            uint32_t base;
            if (g->attach < 0 || (uint32_t)g->attach >= b->n) continue;
            base = rtl ? b->n - 1 - (uint32_t)g->attach : (uint32_t)g->attach;
            if (first + base >= line->n) continue;
            line->g[first + k].x = line->g[first + base].x + g->attachX * scale + g->xOffset * scale;
            line->g[first + k].y = line->g[first + base].y + g->attachY * scale + g->yOffset * scale;
        }
    }
    line->width = pen;
    if (order != localOrder) fire_gfx_free(order);
    if (runLevels != localRunLevels) fire_gfx_free(runLevels);
freeRuns:
    for (r = 0; r < runCount; r++) fire_otl_bufferFree(&runs[r].glyphs);
    if (runs != localRuns) fire_gfx_free(runs);
done:
    if (cps != localCps) { fire_gfx_free(cps); fire_gfx_free(at); fire_gfx_free(fonts); fire_gfx_free(levels); fire_gfx_free(types); }
}

static fire_gfx_int fire_gfx_fontMeasureWith(FireGfxTextFont* f, const uint16_t* text, uint32_t n, fire_gfx_int size, fire_gfx_int flags) {
    FireGfxLine line;
    double w;
    if (f->bitmap) return (fire_gfx_int)n * fire_gfx_fontCellWidth(f, size) + ((flags & FIRE_GFX_TEXT_BOLD) ? fire_gfx_bitmapBold(fire_gfx_fontCellHeight(f, size)) : 0);   /* (bold: drawn twice by Renderer.DrawText) */
    size = fire_gfx_clampFontSize(size);
    fire_gfx_layoutLine(f, text, n, size, flags, &line);
    w = line.width;
    fire_gfx_lineFree(&line);
    if (flags & FIRE_GFX_TEXT_BOLD) w += fire_gfx_boldQuarters(size) / 4.0;   /* (the smear is part of the width, rounded with it: one pixel up to 17 px) */
    return fire_gfx_roundHalfUp(w);
}
static fire_gfx_int fire_gfx_fontMeasure(FireGfxTextFont* f, const uint16_t* text, uint32_t n, fire_gfx_int size) { return fire_gfx_fontMeasureWith(f, text, n, size, FIRE_GFX_TEXT_DEFAULT); }

/* The pixel where a placed glyph is drawn: its whole pixel column and the sub-pixel phase (quarters), the row of its baseline. */
static void fire_gfx_placeAt(const FireGfxPlaced* p, fire_gfx_int x, fire_gfx_int base, fire_gfx_int* px, fire_gfx_int* phase, fire_gfx_int* py) {
    double q = floor((x + p->x) * FIRE_GFX_SUBPIXEL_STEPS + 0.5);
    fire_gfx_int qi = (fire_gfx_int)q;
    *px = qi >= 0 ? qi / FIRE_GFX_SUBPIXEL_STEPS : -((-qi + FIRE_GFX_SUBPIXEL_STEPS - 1) / FIRE_GFX_SUBPIXEL_STEPS);
    *phase = qi - *px * FIRE_GFX_SUBPIXEL_STEPS;
    *py = base - fire_gfx_roundHalfUp(p->y);
}

/* Draws a glyph image at (gx, gy) in `rgb` with alpha `alpha`: blended in linear light over opaque pixels when `lut` (the contrast curve) is given, else as before. */
static void fire_gfx_glyphBlit(FireGfxSurface* s, const FireGfxGlyph* g, fire_gfx_int gx, fire_gfx_int gy, uint32_t rgb, uint32_t alpha, uint8_t index, const uint8_t* lut) {
    fire_gfx_int x0 = fire_gfx_imax(gx, s->clipLeft), x1 = fire_gfx_imin(gx + g->w, s->clipRight), y0 = fire_gfx_imax(gy, s->clipTop), y1 = fire_gfx_imin(gy + g->h, s->clipBottom), x, y;
    fire_gfx_int bpp = g->lcd ? 3 : 1, plain = s->indices != NULL || !s->blend;
    for (y = y0; y < y1; y++) {
        const uint8_t* row = g->image + ((fire_gfx_size)(y - gy) * g->w) * bpp;
        uint32_t* dst = s->pixels ? s->pixels + (fire_gfx_size)y * s->width : NULL;
        for (x = x0; x < x1; x++) {
            const uint8_t* c = row + (fire_gfx_size)(x - gx) * bpp;
            uint32_t cr = c[0], cg = bpp == 3 ? c[1] : cr, cb = bpp == 3 ? c[2] : cr, d;
            if ((cr | cg | cb) == 0) continue;
            if (plain || (dst[x] >> 24) != 255) {
                /* a palette, no blending or a translucent pixel: the coverage as alpha (LCD as grey) */
                uint32_t cov = bpp == 3 ? (cr + cg + cb + 1) / 3 : cr, a = (alpha * cov + 127) / 255;
                FireGfxPixel p;
                if (a == 0 && s->blend) continue;
                p.rgba = rgb | (a << 24); p.index = index;
                fire_gfx_put(s, x, y, &p);
                continue;
            }
            d = dst[x];
            if (lut != NULL) {
                uint32_t ar = (alpha * lut[cr] + 127) / 255, ag = (alpha * lut[cg] + 127) / 255, ab = (alpha * lut[cb] + 127) / 255;
                dst[x] = (ar == 255 && ag == 255 && ab == 255) ? (rgb | 0xFF000000u) : fire_gfx_mixLinear3(d, rgb, ar, ag, ab);
            } else {
                uint32_t ar = (alpha * cr + 127) / 255, ag = (alpha * cg + 127) / 255, ab = (alpha * cb + 127) / 255;
                uint32_t r = ((rgb & 0xFF) * ar + (d & 0xFF) * (255 - ar) + 127) / 255;
                uint32_t gg = (((rgb >> 8) & 0xFF) * ag + ((d >> 8) & 0xFF) * (255 - ag) + 127) / 255;
                uint32_t b = (((rgb >> 16) & 0xFF) * ab + ((d >> 16) & 0xFF) * (255 - ab) + 127) / 255;
                dst[x] = r | (gg << 8) | (b << 16) | 0xFF000000u;
            }
        }
    }
}

/* What the drawing of a line of TrueType text does for each glyph: `draw(ctx, font, glyph image, x, y)` at the pixel of the image's top left corner. */
typedef void (*FireGfxDrawGlyph)(void* ctx, FireGfxTextFont* font, const FireGfxGlyph* glyph, fire_gfx_int x, fire_gfx_int y);
/* Lays out and visits the glyphs of a line whose box starts at (x, y). */
static void fire_gfx_fontVisit(FireGfxTextFont* f, const uint16_t* text, uint32_t n, fire_gfx_int size, fire_gfx_int flags, fire_gfx_int x, fire_gfx_int y, FireGfxDrawGlyph draw, void* ctx) {
    FireGfxLine line;
    fire_gfx_int base = y + fire_gfx_fontBaseline(f, size);
    uint32_t i;
    fire_gfx_layoutLine(f, text, n, size, flags, &line);
    for (i = 0; i < line.n; i++) {
        fire_gfx_int px, phase, py;
        const FireGfxGlyph* g;
        fire_gfx_placeAt(&line.g[i], x, base, &px, &phase, &py);
        g = fire_gfx_fontGlyph(line.g[i].font, size, line.g[i].glyph, phase, flags);
        if (g == NULL) break;
        if (g->image != NULL) draw(ctx, line.g[i].font, g, px + g->left, py + g->top);
    }
    fire_gfx_lineFree(&line);
}

typedef struct FireGfxTtfDraw { FireGfxSurface* s; uint32_t rgb, alpha; uint8_t index; const uint8_t* lut; } FireGfxTtfDraw;
static void fire_gfx_ttfDrawGlyph(void* ctx, FireGfxTextFont* font, const FireGfxGlyph* g, fire_gfx_int x, fire_gfx_int y) {
    const FireGfxTtfDraw* d = (const FireGfxTtfDraw*)ctx;
    (void)font;
    fire_gfx_glyphBlit(d->s, g, x, y, d->rgb, d->alpha, d->index, d->lut);
}

/* The flags for drawing on a surface: LCD only on an RGBA target with blending (else grey). */
static fire_gfx_int fire_gfx_textFlagsFor(const FireGfxSurface* s, fire_gfx_int flags) {
    if (s->indices != NULL || !s->blend) flags &= ~(FIRE_GFX_TEXT_LCD | FIRE_GFX_TEXT_BGR);
    if (!(flags & FIRE_GFX_TEXT_LCD)) flags &= ~FIRE_GFX_TEXT_BGR;
    return flags;
}

static void fire_gfx_fontDrawTrueType(FireGfxTextFont* f, FireGfxSurface* s, fire_gfx_int x, fire_gfx_int y, const uint16_t* text, uint32_t n, fire_gfx_int size, const FireGfxPixel* fg, fire_gfx_int hasBg, const FireGfxPixel* bg,
                                      fire_gfx_int flags, fire_gfx_int contrast) {
    fire_gfx_int fgVisible;
    FireGfxTtfDraw d;
    size = fire_gfx_clampFontSize(size);
    flags = fire_gfx_textFlagsFor(s, flags);
    if (hasBg && !fire_gfx_visible(s, bg)) hasBg = 0;
    fgVisible = fire_gfx_visible(s, fg);
    if (!fgVisible && !hasBg) return;
    if (hasBg) fire_gfx_rect(s, x, y, fire_gfx_fontMeasureWith(f, text, n, size, flags), fire_gfx_fontLineHeight(f, size), bg);
    if (!fgVisible) return;
    d.s = s;
    d.rgb = fg->rgba & 0x00FFFFFFu; d.alpha = fg->rgba >> 24;
    d.index = fg->index;
    d.lut = NULL;
    if ((flags & FIRE_GFX_TEXT_GAMMA) && s->indices == NULL && s->blend) { fire_gfx_gammaInit(); d.lut = fire_gfx_contrastTable(contrast, size, fire_gfx_darknessStep(d.rgb)); }
    fire_gfx_fontVisit(f, text, n, size, flags, x, y, fire_gfx_ttfDrawGlyph, &d);
}
/* Text in a font at pixel coordinates (`font` NULL = the font of the renderer): the glyph pixels in the color of `fg`, with `bg` (NULL = none) the cell or the line below. */
static void fire_gfx_drawTextIn(FireGfxRenderer* r, FireGfxTextFont* font, fire_gfx_int size, fire_gfx_int x, fire_gfx_int y, const uint16_t* text, uint32_t n, const FireGfxBrush* fg, const FireGfxBrush* bg) {
    FireGfxSurface s;
    FireGfxPixel f, b;
    if (!font) { fire_gfx_rendererDrawText(r, x, y, text, n, fg, bg); return; }
    s = fire_gfx_rendererSurface(r);
    f = fire_gfx_resolve(&s, fg->color);
    b = bg ? fire_gfx_resolve(&s, bg->color) : fire_gfx_pixelNone();
    if (font->bitmap) fire_gfx_fontDrawBitmap(font, &s, x, y, text, n, size, &f, bg != NULL, &b);
    else fire_gfx_fontDrawTrueType(font, &s, x, y, text, n, size, &f, bg != NULL, &b, r->textFlags, r->textContrast);
}

#endif
