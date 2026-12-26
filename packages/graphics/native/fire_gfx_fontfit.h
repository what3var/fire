#ifndef FIRE_GFX_FONTFIT_H
#define FIRE_GFX_FONTFIT_H

#include <stdint.h>

/* ---- the built-in bitmap fonts in other sizes ----
 * Rows are repeated or left out as whole lines (fire_gfx_bitmapRowCopies). Across, strokes are placed, not columns: a stroke 2 pixels wide in the font is `stem` pixels wide at
 * this size, in every character, a single pixel `thin`; only the places are rounded. at[a] is where a stem begins that begins in column a of the font; a longer run a..b goes from
 * the left edge of the stem that begins at a to the right edge of the one that ends at b. So the edges of the rows of a character lie above each other as in the font. The
 * character m, for example, does not fit in 7 pixels with stems of 2: it gets the next thinner stem that does. */
typedef struct FireGfxBitmapFit {
    uint32_t c;
    fire_gfx_int w, stem, thin;
    fire_gfx_int axis, sum;      /* a character that is its own mirror image (the columns c and axis - 1 - c), drawn as the mirror image at x and sum - 1 - x; 0: it is not */
    fire_gfx_int middle;         /* (axis odd: how wide a single pixel on the axis is) */
    fire_gfx_int at[7];
    fire_gfx_int plain;          /* columns repeated evenly: blocks and shades, whose halves must fill the cell */
} FireGfxBitmapFit;

/* What the rows of a character ask of the places: which are used, and how far apart two must be so that strokes of a row do not touch. */
typedef struct FireGfxBitmapNeeds {
    int16_t apart[7][7];         /* [i][j]: at[j] - at[i] is at least this (-1: anything) */
    int16_t middle[7];           /* [i]: at[i] + this is at most where the pixel on the axis begins (-1: anything) */
    fire_gfx_int between;        /* a single pixel on the axis has strokes beside it (M, W) */
    fire_gfx_int crossing;       /* where strokes cross on the axis for several rows (x): the column where that begins, else -1 */
    uint32_t used, strokes;      /* bits: the places used; those where a stroke of one or two pixels lies, not only the end of a bar */
} FireGfxBitmapNeeds;

/* The next run of set columns of a row from column *b on: [*a, *b); 0: none. */
static fire_gfx_int fire_gfx_bitmapRun(uint32_t bits, fire_gfx_int* a, fire_gfx_int* b) {
    fire_gfx_int i = *b;
    if (((bits << i) & 0xFFu) == 0) return 0;
    while (!((bits >> (7 - i)) & 1u)) i++;
    *a = i;
    while (i < 8 && ((bits >> (7 - i)) & 1u)) i++;
    *b = i;
    return 1;
}
/* On which side of a character the single pixel in column c is: -1 left (it begins where a stem does), 1 right (it ends where a stem does), 0 on the axis. */
static fire_gfx_int fire_gfx_bitmapSide(fire_gfx_int axis, fire_gfx_int c) { return axis ? (2 * c + 1 < axis ? -1 : 2 * c + 1 > axis) : (c < 4 ? -1 : 1); }
/* Do strokes cross on the axis in row y (x): three pixels there and nothing else, for more than one row? */
static fire_gfx_int fire_gfx_bitmapCrossing(fire_gfx_int axis, const uint8_t* rows, fire_gfx_int rowCount, fire_gfx_int y) {
    if (axis % 2 == 0 || y < 0 || y >= rowCount || rows[y] != 0xE0 >> (axis - 3) / 2) return 0;
    return (y > 0 && rows[y - 1] == rows[y]) || (y + 1 < rowCount && rows[y + 1] == rows[y]);
}

static void fire_gfx_bitmapNeeds(const FireGfxBitmapFit* f, const uint8_t* rows, fire_gfx_int rowCount, fire_gfx_int gap, fire_gfx_int touch, FireGfxBitmapNeeds* n) {
    fire_gfx_int y, i, k, before = 0, beside;
    for (i = 0; i < 7; i++) { n->middle[i] = -1; for (k = 0; k < 7; k++) n->apart[i][k] = -1; }
    n->used = n->strokes = 0;
    n->between = 0;
    n->crossing = -1;
    for (y = 0; y < rowCount; y++) {
        fire_gfx_int a = 0, b = 0, end = -1, endPlus = 0, from = 0, to = 0;   /* (the run before, [from, to): it ends at at[end] + endPlus) */
        if (rows[y] == before) continue;
        before = rows[y];
        beside = fire_gfx_bitmapCrossing(f->axis, rows, rowCount, y - 1) || fire_gfx_bitmapCrossing(f->axis, rows, rowCount, y + 1);
        if (fire_gfx_bitmapCrossing(f->axis, rows, rowCount, y)) n->crossing = (f->axis - 3) / 2;
        for (; fire_gfx_bitmapRun(rows[y], &a, &b); from = a, to = b) {
            fire_gfx_int first = a, plus = 0, last = b - 2, lastPlus = f->stem, d, space = gap;
            if (b - a == 1) {
                fire_gfx_int side = fire_gfx_bitmapSide(f->axis, a);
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
            if (touch && ((b - a == 1 && !(rows[y] & (0xFFu >> b))) || (to - from == 1 && !(rows[y] >> (8 - from))) ||
                          ((b - a == 1 || to - from == 1) && y + 1 < rowCount && ((uint32_t)rows[y + 1] >> (8 - a) & ((1u << (a - to)) - 1u)) == (1u << (a - to)) - 1u))) space = 0;
            d = endPlus + space - plus;
            if (end >= 0 && d > n->apart[end][first]) n->apart[end][first] = (int16_t)d;
            end = last;
            endPlus = lastPlus;
        }
    }
}
/* x / 16, rounded; a half downwards */
static fire_gfx_int fire_gfx_bitmapRound(fire_gfx_int x) { return (x + 16 * 64 + 7) / 16 - 64; }

/* The places of a character without symmetry: each as near to its place in the font as the strokes to the right of it allow. 0: the strokes do not fit in `limit` pixels. */
static fire_gfx_int fire_gfx_bitmapPlace(FireGfxBitmapFit* f, const FireGfxBitmapNeeds* n, fire_gfx_int limit, fire_gfx_int distinct) {
    fire_gfx_int low[7], i, j;
    for (j = 0; j < 7; j++) {
        low[j] = 0;
        if (!((n->used >> j) & 1u)) continue;
        for (i = 0; i < j; i++) {
            fire_gfx_int d = n->apart[i][j] > distinct ? n->apart[i][j] : distinct;
            if (((n->used >> i) & 1u) && low[i] + d > low[j]) low[j] = low[i] + d;
        }
        if (low[j] > (j == 6 ? f->w : limit) - f->stem) return 0;
    }
    for (i = 6; i >= 0; i--) {
        fire_gfx_int x = i == 6 ? f->w - f->stem : fire_gfx_bitmapRound(2 * f->w * (i + 1) - 8 * f->stem);
        if (i < 6 && x > limit - f->stem) x = limit - f->stem;
        for (j = i + 1; j < 7; j++) {
            fire_gfx_int d = n->apart[i][j] > distinct ? n->apart[i][j] : distinct;
            if (((n->used >> i) & (n->used >> j) & 1u) && f->at[j] - d < x) x = f->at[j] - d;
        }
        f->at[i] = x > low[i] ? x : low[i];
    }
    return 1;
}

/* The same for a character that is its own mirror image, with the mirror at f->sum / 2: the left half from the outside inwards, the right half is its image. */
static fire_gfx_int fire_gfx_bitmapPlaceMirrored(FireGfxBitmapFit* f, const FireGfxBitmapNeeds* n, fire_gfx_int limit) {
    fire_gfx_int both = f->sum - f->stem, last = f->axis - 2, outer = -1, before = -1, second = -1, i, j;   /* (at[i] + at[last - i] == both) */
    if (last % 2 == 0 && ((n->used >> (last / 2)) & 1u) && both % 2 != 0) return 0;   /* (a stem on the axis) */
    for (i = last > 6 ? last - 6 : 0; 2 * i <= last; i++) {
        fire_gfx_int low = 0, high = both / 2, x = fire_gfx_bitmapRound(8 * f->sum - f->w * (last - 2 * i) - 8 * f->stem);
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
                if (i != n->crossing && x > f->at[before] + (i - before) * ((f->w + 7) / 8)) x = f->at[before] + (i - before) * ((f->w + 7) / 8);
            }
            x = x < low ? low : x > high ? high : x;
            if (outer < 0) outer = i; else if (second < 0) second = i;
            before = i;
        } else if (2 * i == last) x = both / 2;
        else x = x < 0 ? 0 : x > high ? high : x;
        f->at[i] = x;
        if (last - i < 7) f->at[last - i] = both - x;
    }
    /* a bar that sticks out over the strokes (# and pi) still does */
    return !(f->stem > 1 && second >= 0 && !((n->strokes >> outer) & 1u) && f->at[second] == f->at[outer]);
}

/* How the character c (code page 437) of a built-in bitmap font is drawn in a cell w pixels wide. */
static void fire_gfx_bitmapFit(FireGfxBitmapFit* f, const uint8_t* rows, fire_gfx_int rowCount, uint32_t c, fire_gfx_int w) {
    static const uint8_t frame[2] = { 0x36, 0x18 };   /* (the lines of all frames together: they get the same places, so that they join) */
    fire_gfx_int gap = w / 8 > 1 ? w / 8 : 1, full = 1, y, i, m;
    FireGfxBitmapNeeds n;
    uint32_t any = 0;
    f->c = c;
    f->w = w;
    f->axis = f->sum = f->middle = 0;
    f->plain = (c >= 0xB0 && c <= 0xB2) || (c >= 0xDB && c <= 0xDF);
    if (f->plain) return;
    f->stem = (w + 1) / 4 > 1 ? (w + 1) / 4 : 1;   /* (w / 4 rounded, a half downwards) */
    f->thin = (w + 3) / 8 > 1 ? (w + 3) / 8 : 1;
    if (w % 8 == 0) { for (i = 0; i < 7; i++) f->at[i] = i * (w / 8); return; }   /* (whole multiples: every pixel repeated) */
    if (c >= 0xB3 && c <= 0xDA) { rows = frame; rowCount = 2; }
    else {
        uint32_t axes = 0x3E0;   /* (bits: 5 to 9) */
        for (y = 0; y < rowCount; y++) {
            uint32_t r = rows[y], v;
            if (r == 0 || (y > 0 && rows[y - 1] == r)) continue;
            any |= r;
            if (axes == 0) continue;
            v = (r & 0x55u) << 1 | (r >> 1 & 0x55u);   /* (the row the other way round) */
            v = (v & 0x33u) << 2 | (v >> 2 & 0x33u);
            v = (v & 0x0Fu) << 4 | v >> 4;
            for (m = 5; m <= 9; m++) if (((axes >> m) & 1u) && ((m <= 8 ? v << (8 - m) : (v & 1u) ? 0x100u : v >> 1) != r)) axes &= ~(1u << m);
        }
        if (any) for (m = 5; m <= 9; m++) if ((axes >> m) & 1u) f->axis = m;
    }
    for (;;) {
        /* the last column stays empty when it is in the font, so that characters do not touch */
        fire_gfx_int limit = (any & 1u) ? w : w - gap;
        fire_gfx_bitmapNeeds(f, rows, rowCount, gap, 0, &n);
        if (f->axis) {
            fire_gfx_int best = (2 * f->axis * w + 7) / 16, k;
            for (k = full && n.between ? 0 : 5; k < 10; k++) {   /* (the nearest place of the mirror first; the middle stroke of M and W: the nearest one where it is not wider than others) */
                fire_gfx_int off = (k % 5 + 1) / 2, up = 8 * best < f->axis * w;
                f->sum = best + ((k % 5 % 2 != 0) == up ? off : -off);
                if (k < 5 && (f->sum - f->thin) % 2 != 0) continue;
                f->middle = f->thin;
                if ((f->sum - f->middle) % 2 != 0) f->middle += (8 * f->thin <= w || f->thin == 1) ? 1 : -1;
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
    if (f->plain) { *x0 = a * f->w / 8; *x1 = b * f->w / 8; return; }
    if (b - a > 1) { *x0 = f->at[a]; *x1 = f->at[b - 2] + f->stem; return; }
    {
        fire_gfx_int side = fire_gfx_bitmapSide(f->axis, a);
        if (side == 0) *x0 = (f->sum - f->middle) / 2;
        else *x0 = side < 0 ? (a < 7 ? f->at[a] : f->w - f->thin) : f->at[a - 1] + f->stem - f->thin;
        *x1 = *x0 + (side == 0 ? f->middle : f->thin);
    }
}

#endif
