#ifndef FIRE_GFX_FONTFIT_H
#define FIRE_GFX_FONTFIT_H

#include <stdint.h>
#include "fire_gfx_font.h"
#include "fire_gfx_font_large.h"
#include "fire_gfx_fontscale.h"

/* The glyphs of a built-in bitmap font: `columns` x `rows` pixels, the rows of a character as numbers whose bit columns - 1 is the leftmost pixel, and the tables of
 * fire_gfx_fontscale.h. */
typedef struct FireGfxBitmapFace {
    fire_gfx_int columns, rows;
    const uint8_t* narrow;       /* (columns == 8) */
    const uint16_t* wide;        /* (columns > 8) */
    const uint32_t* smaller;     /* [k]: which rows stay in a cell of k rows */
    const uint32_t* larger;      /* [k]: which rows are drawn once more when k are left over */
} FireGfxBitmapFace;
enum { FIRE_GFX_FACE_8X14, FIRE_GFX_FACE_8X8, FIRE_GFX_FACE_8X16, FIRE_GFX_FACE_12X23, FIRE_GFX_MAX_COLUMNS = 12, FIRE_GFX_MAX_ROWS = 23 };
static const FireGfxBitmapFace g_fireGfxFaces[] = {
    { 8, 14, &g_fireGfxGlyphs8x14[0][0], NULL, g_fireGfxFontRows14[0], g_fireGfxFontRows14[1] },
    { 8, 8, &g_fireGfxGlyphs8x8[0][0], NULL, g_fireGfxFontRows8[0], g_fireGfxFontRows8[1] },
#ifndef FIRE_GFX_FEW_FONTS
    { 8, 16, &g_fireGfxGlyphs8x16[0][0], NULL, g_fireGfxFontRows16[0], g_fireGfxFontRows16[1] },
    { 12, 23, NULL, &g_fireGfxGlyphs12x23[0][0], g_fireGfxFontRows23[0], g_fireGfxFontRows23[1] }
#endif
};

/* The rows of a character (FIRE_GFX_MAX_ROWS numbers at most) into `out`. */
static void fire_gfx_faceRows(const FireGfxBitmapFace* face, uint32_t c, uint16_t* out) {
    fire_gfx_int y;
    if (face->narrow != NULL) { const uint8_t* from = face->narrow + (fire_gfx_int)c * face->rows; for (y = 0; y < face->rows; y++) out[y] = from[y]; }
    else { const uint16_t* from = face->wide + (fire_gfx_int)c * face->rows; for (y = 0; y < face->rows; y++) out[y] = from[y]; }
}

/* ---- the built-in bitmap fonts in other sizes ----
 * Rows are repeated or left out as whole lines. Across, strokes are placed, not columns: a stroke `unit` = 2 pixels wide in the font is `stem` pixels wide at this size, in
 * every character, a single pixel `thin`; only the places are rounded. at[a] is where a stem begins that begins in column a of the font; a longer run a..b goes from the left
 * edge of the stem that begins at a to the right edge of the one that ends at b. So the edges of the rows of a character lie above each other as in the font. The character m
 * of 8x14, for example, does not fit in 7 pixels with stems of 2: it gets the next thinner stem that does. */
typedef struct FireGfxBitmapFit {
    const FireGfxBitmapFace* face;
    uint32_t c;
    fire_gfx_int w, unit, stem, thin;
    fire_gfx_int axis, sum;      /* a character that is its own mirror image (the columns c and axis - 1 - c), drawn as the mirror image at x and sum - 1 - x; 0: it is not */
    fire_gfx_int middle;         /* (axis odd: how wide a single pixel on the axis is) */
    fire_gfx_int plain;          /* columns repeated evenly: blocks and shades, whose halves must fill the cell */
    int16_t at[FIRE_GFX_MAX_COLUMNS];
} FireGfxBitmapFit;

/* What the rows of a character ask of the places: which are used, and how far apart two must be so that strokes of a row do not touch. */
typedef struct FireGfxBitmapNeeds {
    int16_t apart[FIRE_GFX_MAX_COLUMNS][FIRE_GFX_MAX_COLUMNS];   /* [i][j]: at[j] - at[i] is at least this (-1: anything) */
    int16_t middle[FIRE_GFX_MAX_COLUMNS];                        /* [i]: at[i] + this is at most where the pixel on the axis begins (-1: anything) */
    fire_gfx_int between;        /* a single pixel on the axis has strokes beside it (M, W) */
    fire_gfx_int crossing;       /* where strokes cross on the axis for several rows (x): the column where that begins, else -1 */
    uint32_t used, strokes;      /* bits: the places used; those where a stroke of one or two pixels lies, not only the end of a bar */
} FireGfxBitmapNeeds;

/* The next run of set pixels of a row of `columns` from column *b on: [*a, *b); 0: none. */
static fire_gfx_int fire_gfx_bitmapRun(uint32_t bits, fire_gfx_int columns, fire_gfx_int* a, fire_gfx_int* b) {
    fire_gfx_int i = *b;
    uint32_t bit = i < columns ? 1u << (columns - 1 - i) : 0;
    if ((bits & (bit | (bit - 1u))) == 0 || bit == 0) return 0;
    while (!(bits & bit)) { bit >>= 1; i++; }
    *a = i;
    while (bits & bit) { bit >>= 1; i++; }
    *b = i;
    return 1;
}
/* On which side of a character the single pixel in column c is: -1 left (it begins where a stem does), 1 right (it ends where a stem does), 0 on the axis. */
static fire_gfx_int fire_gfx_bitmapSide(const FireGfxBitmapFit* f, fire_gfx_int c) { return f->axis ? (2 * c + 1 < f->axis ? -1 : 2 * c + 1 > f->axis) : (2 * c < f->face->columns ? -1 : 1); }
/* Do strokes cross on the axis in row y (x): three pixels there and nothing else, for more than one row? */
static fire_gfx_int fire_gfx_bitmapCrossing(const FireGfxBitmapFit* f, const uint16_t* rows, fire_gfx_int rowCount, fire_gfx_int y) {
    if (f->axis % 2 == 0 || y < 0 || y >= rowCount || rows[y] != (7u << (f->face->columns - 3)) >> (f->axis - 3) / 2) return 0;
    return (y > 0 && rows[y - 1] == rows[y]) || (y + 1 < rowCount && rows[y + 1] == rows[y]);
}

static void fire_gfx_bitmapNeeds(const FireGfxBitmapFit* f, const uint16_t* rows, fire_gfx_int rowCount, fire_gfx_int gap, fire_gfx_int touch, FireGfxBitmapNeeds* n) {
    fire_gfx_int columns = f->face->columns, y, i, k, before = 0, beside;
    for (i = 0; i < columns; i++) { n->middle[i] = -1; for (k = 0; k < columns; k++) n->apart[i][k] = -1; }
    n->used = n->strokes = 0;
    n->between = 0;
    n->crossing = -1;
    for (y = 0; y < rowCount; y++) {
        fire_gfx_int a = 0, b = 0, end = -1, endPlus = 0, from = 0, to = 0;   /* (the run before, [from, to): it ends at at[end] + endPlus) */
        if (rows[y] == before) continue;
        before = rows[y];
        beside = fire_gfx_bitmapCrossing(f, rows, rowCount, y - 1) || fire_gfx_bitmapCrossing(f, rows, rowCount, y + 1);
        if (fire_gfx_bitmapCrossing(f, rows, rowCount, y)) n->crossing = (f->axis - 3) / 2;
        for (; fire_gfx_bitmapRun(rows[y], columns, &a, &b); from = a, to = b) {
            fire_gfx_int first = a, plus = 0, last = b - f->unit, lastPlus = f->stem, d, space = gap;
            if (b - a < f->unit) {
                fire_gfx_int side = fire_gfx_bitmapSide(f, a);
                if (side == 0) {
                    if (end >= 0) n->between = 1;
                    if (end >= 0 && endPlus + gap > n->middle[end]) n->middle[end] = (int16_t)(endPlus + gap);
                    end = -1;   /* (what comes after it is the mirror image) */
                    continue;
                }
                if (side < 0) { last = a; lastPlus = f->thin; } else { first = a - 1; plus = f->stem - f->thin; }
            }
            n->used |= 1u << first | 1u << last;
            if (b - a <= 2) n->strokes |= 1u << first;
            if (beside) space = 0;   /* (the arms of the x may touch where they meet) */
            /* a single pixel at the end of a row (the spur of the G) or one that grows together with its neighbour in the row below (the tail of the Q) may touch it */
            if (touch && ((b - a == 1 && !(rows[y] & ((1u << (columns - b)) - 1u))) || (to - from == 1 && !((uint32_t)rows[y] >> (columns - from))) ||
                          ((b - a == 1 || to - from == 1) && y + 1 < rowCount && ((uint32_t)rows[y + 1] >> (columns - a) & ((1u << (a - to)) - 1u)) == (1u << (a - to)) - 1u))) space = 0;
            d = endPlus + space - plus;
            if (end >= 0 && d > n->apart[end][first]) n->apart[end][first] = (int16_t)d;
            end = last;
            endPlus = lastPlus;
        }
    }
}
/* x / by, rounded; a half downwards */
static fire_gfx_int fire_gfx_bitmapRound(fire_gfx_int x, fire_gfx_int by) { return (2 * x + 128 * by + by - 1) / (2 * by) - 64; }

/* The places of a character without symmetry: each as near to its place in the font as the strokes to the right of it allow. 0: the strokes do not fit in `limit` pixels. */
static fire_gfx_int fire_gfx_bitmapPlace(FireGfxBitmapFit* f, const FireGfxBitmapNeeds* n, fire_gfx_int limit, fire_gfx_int distinct) {
    fire_gfx_int low[FIRE_GFX_MAX_COLUMNS], last = f->face->columns - f->unit, i, j;
    for (j = 0; j <= last; j++) {
        low[j] = 0;
        if (!((n->used >> j) & 1u)) continue;
        for (i = 0; i < j; i++) {
            fire_gfx_int d = n->apart[i][j] > distinct ? n->apart[i][j] : distinct;
            if (((n->used >> i) & 1u) && low[i] + d > low[j]) low[j] = low[i] + d;
        }
        if (low[j] > (j == last ? f->w : limit) - f->stem) return 0;
    }
    for (i = last; i >= 0; i--) {   /* (the middle of a stem stays where it is) */
        fire_gfx_int x = i == last ? f->w - f->stem : fire_gfx_bitmapRound(f->w * (2 * i + f->unit) - f->face->columns * f->stem, 2 * f->face->columns);
        if (i < last && x > limit - f->stem) x = limit - f->stem;
        for (j = i + 1; j <= last; j++) {
            fire_gfx_int d = n->apart[i][j] > distinct ? n->apart[i][j] : distinct;
            if (((n->used >> i) & (n->used >> j) & 1u) && f->at[j] - d < x) x = f->at[j] - d;
        }
        f->at[i] = (int16_t)(x > low[i] ? x : low[i]);
    }
    return 1;
}

/* The same for a character that is its own mirror image, with the mirror at f->sum / 2: the left half from the outside inwards, the right half is its image. */
static fire_gfx_int fire_gfx_bitmapPlaceMirrored(FireGfxBitmapFit* f, const FireGfxBitmapNeeds* n, fire_gfx_int limit) {
    fire_gfx_int columns = f->face->columns, both = f->sum - f->stem, last = f->axis - f->unit, outer = -1, before = -1, second = -1, i, j;   /* (at[i] + at[last - i] == both) */
    if (last % 2 == 0 && ((n->used >> (last / 2)) & 1u) && both % 2 != 0) return 0;   /* (a stem on the axis) */
    for (i = f->axis > columns ? f->axis - columns : 0; 2 * i <= last; i++) {
        fire_gfx_int low = 0, high = both / 2, x = fire_gfx_bitmapRound(columns * (f->sum - f->stem) - f->w * (last - 2 * i), 2 * columns);
        if (((n->used >> i) & 1u) && 2 * i < last) {
            if (outer < 0 && f->sum - limit > low) low = f->sum - limit;
            if (n->middle[i] >= 0 && (f->sum - f->middle) / 2 - n->middle[i] < high) high = (f->sum - f->middle) / 2 - n->middle[i];
            for (j = 0; j <= i; j++) {
                fire_gfx_int d = n->apart[j][last - i];
                if (!((n->used >> j) & 1u)) continue;
                if (d >= 0 && (j == i ? (both - d) / 2 : both - d - f->at[j]) < high) high = j == i ? (both - d >= 0 ? (both - d) / 2 : -1) : both - d - f->at[j];
                if (j < i && f->at[j] + (n->apart[j][i] > 0 ? n->apart[j][i] : 0) > low) low = f->at[j] + (n->apart[j][i] > 0 ? n->apart[j][i] : 0);
            }
            if (last % 2 == 0 && n->apart[i][last / 2] >= 0 && both / 2 - n->apart[i][last / 2] < high) high = both / 2 - n->apart[i][last / 2];
            if (high < low) return 0;
            if (before >= 0) {   /* (neighbouring columns stay different where there is room, and near to each other) */
                if (x <= f->at[before]) x = f->at[before] + 1;
                if (i != n->crossing && x > f->at[before] + (i - before) * ((f->w + columns - 1) / columns)) x = f->at[before] + (i - before) * ((f->w + columns - 1) / columns);
            }
            x = x < low ? low : x > high ? high : x;
            if (outer < 0) outer = i; else if (second < 0) second = i;
            before = i;
        } else if (2 * i == last) x = both / 2;
        else x = x < 0 ? 0 : x > high ? high : x;
        f->at[i] = (int16_t)x;
        f->at[last - i] = (int16_t)(both - x);
    }
    /* a bar that sticks out over the strokes (# and pi) still does */
    return !(f->stem > 1 && second >= 0 && !((n->strokes >> outer) & 1u) && f->at[second] == f->at[outer]);
}

/* How the character c (code page 437) of a built-in bitmap font is drawn in a cell w pixels wide. */
static void fire_gfx_bitmapFit(FireGfxBitmapFit* f, const FireGfxBitmapFace* face, uint32_t c, fire_gfx_int w) {
    /* the lines of all frames together: they get the same places, so that they join */
    static const uint16_t frame8[2] = { 0x36, 0x18 }, frame12[3] = { 0x048, 0x020, 0x04C };
    uint16_t own[FIRE_GFX_MAX_ROWS];
    const uint16_t* rows = own;
    fire_gfx_int columns = face->columns, rowCount = face->rows, gap = w / columns > 1 ? w / columns : 1, full = 1, y, i, m;
    FireGfxBitmapNeeds n;
    uint32_t any = 0;
    f->face = face;
    f->c = c;
    f->w = w;
    f->unit = 2;
    f->axis = f->sum = f->middle = 0;
    f->plain = (c >= 0xB0 && c <= 0xB2) || (c >= 0xDB && c <= 0xDF);
    if (f->plain) return;
    f->stem = fire_gfx_imax(1, fire_gfx_bitmapRound(2 * w, columns));
    f->thin = fire_gfx_imax(1, fire_gfx_bitmapRound(w, columns));
    if (c >= 0xB3 && c <= 0xDA) {
        if (columns == 8) { rows = frame8; rowCount = 2; }
        else { rows = frame12; rowCount = 2; f->unit = 1; f->stem = f->thin; }   /* (the frames of 12x23 are one pixel wide) */
    }
    if (w % columns == 0) { for (i = 0; i <= columns - f->unit; i++) f->at[i] = (int16_t)(i * (w / columns)); return; }   /* (whole multiples: every pixel repeated) */
    if (rows == own) {
        uint32_t axes = 0;   /* (bits) */
        fire_gfx_faceRows(face, c, own);
        for (m = 5; m <= columns + 1; m++) axes |= 1u << m;
        for (y = 0; y < rowCount; y++) {
            uint32_t r = rows[y], v = 0;
            if (r == 0 || (y > 0 && rows[y - 1] == r)) continue;
            any |= r;
            if (axes == 0) continue;
            for (i = 0; i < columns; i++) v = v << 1 | ((r >> i) & 1u);   /* (the row the other way round) */
            for (m = 5; m <= columns + 1; m++) if (((axes >> m) & 1u) && ((m <= columns ? v << (columns - m) : (v & 1u) ? 0xFFFFFFFFu : v >> 1) != r)) axes &= ~(1u << m);
        }
        if (any) for (m = 5; m <= columns + 1; m++) if ((axes >> m) & 1u) f->axis = m;
    }
    for (;;) {
        /* the last column stays empty when it is in the font, so that characters do not touch */
        fire_gfx_int limit = (any & 1u) ? w : w - gap;
        fire_gfx_bitmapNeeds(f, rows, rowCount, gap, 0, &n);
        if (f->axis) {
            fire_gfx_int best = fire_gfx_bitmapRound(f->axis * w, columns), k;
            for (k = full && n.between ? 0 : 5; k < 10; k++) {   /* (the nearest place of the mirror first; the middle stroke of M and W: the nearest one where it is not wider than others) */
                fire_gfx_int off = (k % 5 + 1) / 2, up = columns * best < f->axis * w;
                f->sum = best + ((k % 5 % 2 != 0) == up ? off : -off);
                if (k < 5 && (f->sum - f->thin) % 2 != 0) continue;
                f->middle = f->thin;
                if ((f->sum - f->middle) % 2 != 0) f->middle += (columns * f->thin <= w || f->thin == 1) ? 1 : -1;
                if (f->sum > 0 && fire_gfx_bitmapPlaceMirrored(f, &n, limit)) return;
            }
        } else {
            if (fire_gfx_bitmapPlace(f, &n, limit, 1) || fire_gfx_bitmapPlace(f, &n, limit, 0)) return;
            fire_gfx_bitmapNeeds(f, rows, rowCount, gap, 1, &n);
            if (fire_gfx_bitmapPlace(f, &n, limit, 0)) return;
        }
        full = 0;
        if (f->stem > 1) { f->stem--; if (f->thin > f->stem) f->thin = f->stem; }   /* (m, w at some widths: thinner strokes rather than none between them) */
        else if (gap > 0) gap = 0;
        else break;
    }
    /* (narrower than a character has strokes) */
    f->plain = 1;
}

/* Where the run of the columns [a, b) of a row is drawn: from *x0 to before *x1. */
static void fire_gfx_bitmapSpan(const FireGfxBitmapFit* f, fire_gfx_int a, fire_gfx_int b, fire_gfx_int* x0, fire_gfx_int* x1) {
    fire_gfx_int columns = f->face->columns;
    if (f->plain) { *x0 = a * f->w / columns; *x1 = b * f->w / columns; return; }
    if (b - a >= f->unit) { *x0 = f->at[a]; *x1 = f->at[b - f->unit] + f->stem; return; }
    {
        fire_gfx_int side = fire_gfx_bitmapSide(f, a);
        if (side == 0) *x0 = (f->sum - f->middle) / 2;
        else *x0 = side < 0 ? f->at[a] : f->at[a - 1] + f->stem - f->thin;
        *x1 = *x0 + (side == 0 ? f->middle : f->thin);
    }
}

#endif
