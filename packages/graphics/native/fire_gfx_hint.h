/* fire native graphics: light hinting of TrueType outlines - vertical only, in the manner of an autohinter (FreeType's "light" mode), not the bytecode of the font.
 *
 * Why this and not the TrueType instructions: an interpreter of the bytecode (200 instructions, the graphics state, the CVT, fpgm/prep, many fonts with broken or no
 * instructions - most CJK fonts are unhinted) is large, and what it does best - fitting stems horizontally to whole pixels - is what text at sub-pixel positions does
 * not want: it changes the widths of the glyphs. Hinting in y alone keeps the layout exact horizontally and gives what makes small text crisp: the baseline, the
 * x-height and the cap height on the pixel grid, horizontal stems (the bars of e, t, H, the tops of serifs) a whole number of pixels thick.
 *
 * What it does, per font (once): the blue zones - the flat and the round (overshooting) height of the baseline, the x-height, the cap height, the ascender and the
 * descender - measured on the glyphs o x H O l d p (the Latin letters: a font without them, CJK for one, is not hinted). Per size: the vertical scale is changed a
 * little so that the x-height falls on a pixel; the zones are rounded, overshoots below half a pixel vanish. Per glyph: the horizontal edges of the outline (runs of
 * points at one height, straight or the extremum of a curve), stems from pairs of edges facing each other; an edge in a zone goes to the zone, a stem keeps a rounded
 * width (at least one pixel) next to its aligned edge or around its centre, other edges are rounded; all other points move linearly between the edges they lie between
 * (above the topmost and below the lowest with the scale). Only y changes; advance widths and x stay as designed. */
#ifndef FIRE_GFX_HINT_H
#define FIRE_GFX_HINT_H

#include "fire_gfx_ttf.h"

enum { FIRE_HINT_BASELINE = 0, FIRE_HINT_XHEIGHT = 1, FIRE_HINT_CAPS = 2, FIRE_HINT_ASCENDER = 3, FIRE_HINT_DESCENDER = 4, FIRE_HINT_ZONES = 5 };
enum { FIRE_HINT_MAX_EDGES = 64, FIRE_HINT_MAX_SIZE = 60 };

typedef struct FireHintZone { double ref, shoot; fire_gfx_int valid, top; } FireHintZone;   /* font units: the flat height and the round one (overshoot) */
typedef struct FireHintGlobals { fire_gfx_int ready, usable; FireHintZone zones[FIRE_HINT_ZONES]; } FireHintGlobals;

/* The highest (top) or lowest y of the outline points of the glyph of `cp`; 0: the font has no such glyph. */
static fire_gfx_int fire_hint_extreme(const FireTtfFont* f, uint32_t cp, fire_gfx_int top, double* y) {
    uint32_t g;
    FireTtfOutline o;
    fire_gfx_size i;
    fire_gfx_int ok = 0;
    if (!fire_ttf_lookup(f, cp, &g) || g == 0) return 0;
    if (!fire_ttf_glyphOutline(f, g, &o)) { fire_ttf_outlineFree(&o); return 0; }
    for (i = 0; i < o.numPoints; i++)
        if (!ok || (top ? o.points[i].y > *y : o.points[i].y < *y)) { *y = o.points[i].y; ok = 1; }
    fire_ttf_outlineFree(&o);
    return ok;
}

/* The zone from the flat letters `flat` and the round ones `round` (each the first found; the round height defaults to the flat one). */
static void fire_hint_zone(const FireTtfFont* f, FireHintZone* z, const char* flat, const char* round, fire_gfx_int top) {
    double y = 0;
    const char* p;
    z->valid = 0; z->top = top;
    for (p = flat; *p; p++) if (fire_hint_extreme(f, (uint8_t)*p, top, &y)) { z->ref = y; z->shoot = y; z->valid = 1; break; }
    if (!z->valid) return;
    for (p = round; *p; p++)
        if (fire_hint_extreme(f, (uint8_t)*p, top, &y)) {
            /* an overshoot goes beyond the flat height, by a little (else the measurement is something else) */
            if ((top ? y > z->ref : y < z->ref) && fabs(y - z->ref) < f->unitsPerEm / 20.0) z->shoot = y;
            break;
        }
}

static void fire_hint_globals(const FireTtfFont* f, FireHintGlobals* g) {
    FireHintZone* zs = g->zones;
    g->ready = 1; g->usable = 0;
    if (f->unitsPerEm == 0 || !fire_ttf_hasOutlines(f)) return;
    fire_hint_zone(f, &zs[FIRE_HINT_BASELINE], "xzHE", "oOc", 0);
    if (zs[FIRE_HINT_BASELINE].valid && fabs(zs[FIRE_HINT_BASELINE].ref) > f->unitsPerEm / 40.0) zs[FIRE_HINT_BASELINE].valid = 0;
    if (zs[FIRE_HINT_BASELINE].valid) zs[FIRE_HINT_BASELINE].ref = 0;
    fire_hint_zone(f, &zs[FIRE_HINT_XHEIGHT], "xzvw", "oe", 1);
    fire_hint_zone(f, &zs[FIRE_HINT_CAPS], "HEZT", "OC", 1);
    fire_hint_zone(f, &zs[FIRE_HINT_ASCENDER], "lkhb", "", 1);
    fire_hint_zone(f, &zs[FIRE_HINT_DESCENDER], "pq", "", 0);
    /* (an ascender at the cap height is the same zone) */
    if (zs[FIRE_HINT_ASCENDER].valid && zs[FIRE_HINT_CAPS].valid && fabs(zs[FIRE_HINT_ASCENDER].ref - zs[FIRE_HINT_CAPS].ref) < f->unitsPerEm / 100.0) zs[FIRE_HINT_ASCENDER].valid = 0;
    g->usable = zs[FIRE_HINT_BASELINE].valid && (zs[FIRE_HINT_XHEIGHT].valid || zs[FIRE_HINT_CAPS].valid);
}

/* A horizontal edge of a glyph: y in font units, `dir` +1 when the ink is below it (a top), -1 when it is above (a bottom); its x extent and length. */
typedef struct FireHintEdge { double y, x0, x1, len, pos; fire_gfx_int dir, fixed, stem; } FireHintEdge;

static void fire_hint_addPiece(FireHintEdge* edges, fire_gfx_int* count, double tol, FireTtfPoint a, FireTtfPoint b, double minLen) {
    double dx = b.x - a.x, len = fabs(dx), y = 0.5 * (a.y + b.y), x0 = a.x < b.x ? a.x : b.x, x1 = a.x < b.x ? b.x : a.x;
    fire_gfx_int dir, i;
    if (fabs(b.y - a.y) > tol || len < minLen) return;
    dir = dx > 0 ? 1 : -1;
    for (i = 0; i < *count; i++) {
        FireHintEdge* e = &edges[i];
        if (e->dir == dir && fabs(e->y - y) <= tol) {
            if (len > e->len) e->y = y;   /* (the height of the longest piece) */
            if (x0 < e->x0) e->x0 = x0;
            if (x1 > e->x1) e->x1 = x1;
            e->len += len;
            return;
        }
    }
    if (*count >= FIRE_HINT_MAX_EDGES) return;
    edges[*count].y = y; edges[*count].x0 = x0; edges[*count].x1 = x1; edges[*count].len = len; edges[*count].dir = dir;
    edges[*count].fixed = 0; edges[*count].stem = -1; edges[*count].pos = 0;
    (*count)++;
}

static fire_gfx_int fire_hint_round(double v) { return (fire_gfx_int)floor(v + 0.5); }

/* Hints the outline (font units) for `size` pixels: afterwards its y are in pixels (y up from the baseline) - rasterise it with a y scale of 1 (x is not touched: its
 * scale stays size / units per em). 0: not hinted (the font has no zones, or the size is large) - the outline is unchanged. */
static fire_gfx_int fire_hint_apply(const FireHintGlobals* g, const FireTtfFont* f, double size, FireTtfOutline* o) {
    FireHintEdge edges[FIRE_HINT_MAX_EDGES];
    fire_gfx_int count = 0, i, k, order[FIRE_HINT_MAX_EDGES], zonePx[FIRE_HINT_ZONES], shootPx[FIRE_HINT_ZONES];
    double scale = size / f->unitsPerEm, upem = f->unitsPerEm, tol = upem / 256.0, area = 0;
    fire_gfx_size p;
    if (!g->usable || size > FIRE_HINT_MAX_SIZE || o->numPoints == 0) return 0;
    /* the vertical scale: the x-height (else the cap height) on a whole pixel - rounded up a little more readily than down, as the autohinter does */
    {
        const FireHintZone* z = g->zones[FIRE_HINT_XHEIGHT].valid ? &g->zones[FIRE_HINT_XHEIGHT] : &g->zones[FIRE_HINT_CAPS];
        double h = z->ref * scale;
        double r = floor(h + 0.6);
        if (h > 0.5 && r >= 1) scale = scale * r / h;
    }
    for (k = 0; k < FIRE_HINT_ZONES; k++) {
        const FireHintZone* z = &g->zones[k];
        double d;
        zonePx[k] = z->valid ? fire_hint_round(z->ref * scale) : 0;
        d = (z->shoot - z->ref) * scale;
        shootPx[k] = zonePx[k] + (fabs(d) < 0.55 ? 0 : fire_hint_round(d));
    }
    /* the pieces: straight lines, and the tangents at the ends of curves (the extrema of round shapes); which way the contours turn decides what is a top */
    for (p = 0; p < o->numLines; p++) {
        FireTtfPoint a = o->points[o->lines[p].beg], b = o->points[o->lines[p].end];
        area += (b.x - a.x) * (b.y + a.y);
        fire_hint_addPiece(edges, &count, tol, a, b, upem / 40.0);
    }
    for (p = 0; p < o->numCurves; p++) {
        FireTtfPoint a = o->points[o->curves[p].beg], c = o->points[o->curves[p].ctrl], b = o->points[o->curves[p].end];
        area += (c.x - a.x) * (c.y + a.y) + (b.x - c.x) * (b.y + c.y);
        fire_hint_addPiece(edges, &count, tol, a, c, upem / 80.0);
        fire_hint_addPiece(edges, &count, tol, c, b, upem / 80.0);
    }
    if (count == 0) return 0;
    if (area < 0) for (i = 0; i < count; i++) edges[i].dir = -edges[i].dir;   /* (counter-clockwise outer contours: the other way round) */
    /* sorted by height */
    for (i = 0; i < count; i++) order[i] = i;
    for (i = 1; i < count; i++) { fire_gfx_int v = order[i]; k = i - 1; while (k >= 0 && edges[order[k]].y > edges[v].y) { order[k + 1] = order[k]; k--; } order[k + 1] = v; }
    /* stems: a bottom (ink above) with the nearest top above it that overlaps it */
    for (i = 0; i < count; i++) {
        FireHintEdge* e = &edges[order[i]];
        fire_gfx_int best = -1;
        if (e->dir != -1) continue;
        for (k = i + 1; k < count; k++) {
            FireHintEdge* t = &edges[order[k]];
            if (t->y - e->y > upem / 5.0) break;
            if (t->dir == 1 && t->stem < 0 && t->x0 < e->x1 && e->x0 < t->x1) { best = order[k]; break; }
        }
        if (best >= 0) { e->stem = best; edges[best].stem = order[i]; }
    }
    /* edges in a zone: a top near a top zone, a bottom near a bottom zone */
    for (i = 0; i < count; i++) {
        FireHintEdge* e = &edges[i];
        fire_gfx_int bestZone = -1;
        double bestDist = upem / 50.0;
        for (k = 0; k < FIRE_HINT_ZONES; k++) {
            const FireHintZone* z = &g->zones[k];
            double lo, hi, d;
            if (!z->valid || (z->top ? e->dir != 1 : e->dir != -1)) continue;
            lo = z->ref < z->shoot ? z->ref : z->shoot; hi = z->ref < z->shoot ? z->shoot : z->ref;
            d = e->y < lo ? lo - e->y : e->y > hi ? e->y - hi : 0;
            if (d < bestDist) { bestDist = d; bestZone = k; }
        }
        if (bestZone >= 0) {
            const FireHintZone* z = &g->zones[bestZone];
            e->pos = fabs(e->y - z->ref) <= fabs(e->y - z->shoot) ? zonePx[bestZone] : shootPx[bestZone];
            e->fixed = 1;
        }
    }
    /* stems keep a rounded width: next to an aligned edge, or around their centre */
    for (i = 0; i < count; i++) {
        FireHintEdge* e = &edges[i];
        FireHintEdge* t;
        double w;
        fire_gfx_int wr;
        if (e->stem < 0 || e->dir != -1) continue;
        t = &edges[e->stem];
        w = (t->y - e->y) * scale;
        wr = fire_hint_round(w);
        if (wr < 1) wr = 1;
        if (e->fixed && t->fixed) continue;
        if (e->fixed) { t->pos = e->pos + wr; t->fixed = 1; }
        else if (t->fixed) { e->pos = t->pos - wr; e->fixed = 1; }
        else {
            double c = 0.5 * (e->y + t->y) * scale;
            e->pos = (double)fire_hint_round(c - 0.5 * wr); t->pos = e->pos + wr;
            e->fixed = 1; t->fixed = 1;
        }
    }
    /* the other edges: rounded */
    for (i = 0; i < count; i++) if (!edges[i].fixed) { edges[i].pos = fire_hint_round(edges[i].y * scale); edges[i].fixed = 1; }
    /* the order of the edges stays (an edge never passes the one below it) */
    for (i = 1; i < count; i++) {
        FireHintEdge* lo = &edges[order[i - 1]];
        FireHintEdge* e = &edges[order[i]];
        if (e->pos < lo->pos) e->pos = lo->pos;
    }
    /* every point: linear between the edges around it */
    for (p = 0; p < o->numPoints; p++) {
        double y = o->points[p].y, v;
        const FireHintEdge* lo = NULL;
        const FireHintEdge* hi = NULL;
        for (i = 0; i < count; i++) {
            const FireHintEdge* e = &edges[order[i]];
            if (e->y <= y) lo = e;
            if (e->y >= y) { hi = e; break; }
        }
        if (lo == NULL) v = hi->pos + (y - hi->y) * scale;
        else if (hi == NULL) v = lo->pos + (y - lo->y) * scale;
        else if (hi->y - lo->y < 1e-9) v = lo->pos;
        else v = lo->pos + (hi->pos - lo->pos) * (y - lo->y) / (hi->y - lo->y);
        o->points[p].y = v;
    }
    return 1;
}

#endif
