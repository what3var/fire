/* fire native graphics: the PostScript outlines of OpenType fonts (the 'CFF ' table, Type 2 charstrings) as outlines of fire_gfx_ttf.h - Noto Sans CJK, Source
 * Han Sans, Cantarell, Inter and the other .otf fonts. Name-keyed and CID-keyed fonts (FDArray, FDSelect formats 0 and 3, the local subroutines of each font
 * dict); the operators of drawing, the hints are skipped (hstem/vstem counted for the masks), subroutines nest up to 10 deep. A cubic Bezier becomes two or four
 * quadratic ones (the rasteriser and the hinter know only those). Every read is bounds checked: a damaged charstring ends the glyph, nothing worse. CFF2
 * (variable fonts) is not read. */
#ifndef FIRE_GFX_CFF_H
#define FIRE_GFX_CFF_H

#include "fire_gfx_ttf.h"

/* An INDEX of the CFF: its count, the size of its offsets, where the offsets and the data start; 0 if it does not fit. */
typedef struct FireCffIndex { uint32_t count, offSize, offsets, data, end; } FireCffIndex;

static uint32_t fire_cff_offset(const FireTtfFont* f, uint32_t at, uint32_t size) {
    uint32_t v = 0, i;
    for (i = 0; i < size; i++) v = (v << 8) | fire_ttf_getu8(f, at + i);
    return v;
}
static fire_gfx_int fire_cff_index(const FireTtfFont* f, uint32_t at, FireCffIndex* x) {
    x->count = fire_ttf_getu16(f, at);
    if (x->count == 0) { x->offSize = 0; x->offsets = at + 2; x->data = at + 2; x->end = at + 2; return fire_ttf_safe(f, at, 2); }
    x->offSize = fire_ttf_getu8(f, at + 2);
    if (x->offSize < 1 || x->offSize > 4) return 0;
    x->offsets = at + 3;
    x->data = x->offsets + (x->count + 1) * x->offSize - 1;
    x->end = x->data + fire_cff_offset(f, x->offsets + x->count * x->offSize, x->offSize);
    return fire_ttf_safe(f, at, x->end - at);
}
/* Item i of an INDEX: [*start, *end). */
static fire_gfx_int fire_cff_item(const FireTtfFont* f, const FireCffIndex* x, uint32_t i, uint32_t* start, uint32_t* end) {
    if (i >= x->count) return 0;
    *start = x->data + fire_cff_offset(f, x->offsets + i * x->offSize, x->offSize);
    *end = x->data + fire_cff_offset(f, x->offsets + (i + 1) * x->offSize, x->offSize);
    return *start <= *end && *end <= x->end;
}

/* Reads a DICT [at, end) and gives the operands of the operator `op` (12 xx: 1200 + xx); the count of operands found, -1 if there is no such operator. */
static fire_gfx_int fire_cff_dict(const FireTtfFont* f, uint32_t at, uint32_t end, uint32_t op, double* out, fire_gfx_int max) {
    double stack[48];
    fire_gfx_int n = 0;
    while (at < end) {
        uint32_t b = fire_ttf_getu8(f, at);
        if (b <= 21) {
            uint32_t o = b;
            at++;
            if (b == 12) { o = 1200 + fire_ttf_getu8(f, at); at++; }
            if (o == op) { fire_gfx_int k; for (k = 0; k < n && k < max; k++) out[k] = stack[k]; return n; }
            n = 0;
            continue;
        }
        if (n >= 48) return -1;
        if (b == 28) { stack[n++] = (int16_t)fire_ttf_getu16(f, at + 1); at += 3; }
        else if (b == 29) { stack[n++] = (int32_t)fire_ttf_getu32(f, at + 1); at += 5; }
        else if (b == 30) {
            /* a real: nibbles; read for its value roughly (these operands are not used here) */
            double v = 0;
            at++;
            for (;;) {
                uint32_t byte = fire_ttf_getu8(f, at++), k;
                fire_gfx_int stop = 0;
                for (k = 0; k < 2; k++) {
                    uint32_t nib = k == 0 ? byte >> 4 : byte & 15;
                    if (nib <= 9) v = v * 10 + nib;
                    if (nib == 15) stop = 1;
                }
                if (stop || at >= end) break;
            }
            stack[n++] = v;
        } else if (b >= 32 && b <= 246) { stack[n++] = (double)b - 139; at++; }
        else if (b >= 247 && b <= 250) { stack[n++] = (double)(b - 247) * 256 + fire_ttf_getu8(f, at + 1) + 108; at += 2; }
        else if (b >= 251 && b <= 254) { stack[n++] = -(double)(b - 251) * 256 - fire_ttf_getu8(f, at + 1) - 108; at += 2; }
        else at++;
    }
    return -1;
}

/* The tables of the CFF that the glyphs need, found once at loading (fire_cff_init). */
static fire_gfx_int fire_cff_init(FireTtfFont* f, uint32_t cff) {
    FireCffIndex names, tops, strings, gsubrs, chars;
    uint32_t topStart, topEnd;
    double v[4];
    if (!fire_ttf_safe(f, cff, 4) || fire_ttf_getu8(f, cff) != 1) return 0;
    if (!fire_cff_index(f, cff + fire_ttf_getu8(f, cff + 2), &names) || !fire_cff_index(f, names.end, &tops) || !fire_cff_index(f, tops.end, &strings)
        || !fire_cff_index(f, strings.end, &gsubrs)) return 0;
    if (!fire_cff_item(f, &tops, 0, &topStart, &topEnd)) return 0;
    f->cffGlobalSubrs = strings.end;
    if (fire_cff_dict(f, topStart, topEnd, 17, v, 1) != 1) return 0;   /* CharStrings */
    f->cffCharStrings = cff + (uint32_t)v[0];
    if (!fire_cff_index(f, f->cffCharStrings, &chars)) return 0;
    f->cffPrivate = 0; f->cffPrivateEnd = 0; f->cffFdArray = 0; f->cffFdSelect = 0;
    if (fire_cff_dict(f, topStart, topEnd, 1236, v, 1) == 1 && fire_cff_dict(f, topStart, topEnd, 1237, v + 1, 1) == 1) {   /* FDArray, FDSelect: CID-keyed */
        f->cffFdArray = cff + (uint32_t)v[0];
        f->cffFdSelect = cff + (uint32_t)v[1];
    } else if (fire_cff_dict(f, topStart, topEnd, 18, v, 2) == 2) {   /* Private: size, offset */
        f->cffPrivate = cff + (uint32_t)v[1];
        f->cffPrivateEnd = f->cffPrivate + (uint32_t)v[0];
    }
    f->cffBase = cff;
    if (f->numGlyphs == 0 || f->numGlyphs > chars.count) f->numGlyphs = chars.count;
    return 1;
}

/* The local subroutines of a glyph (the Private DICT of the font, or of its font dict): their INDEX; 0 if there are none. */
static fire_gfx_int fire_cff_localSubrs(const FireTtfFont* f, uint32_t glyph, FireCffIndex* subrs) {
    uint32_t priv = f->cffPrivate, privEnd = f->cffPrivateEnd;
    double v[2];
    if (f->cffFdArray) {
        FireCffIndex fds;
        uint32_t fd = 0, format = fire_ttf_getu8(f, f->cffFdSelect), fdStart, fdEnd;
        if (format == 0) fd = fire_ttf_getu8(f, f->cffFdSelect + 1 + glyph);
        else if (format == 3) {
            uint32_t ranges = fire_ttf_getu16(f, f->cffFdSelect + 1), lo = 0, hi = ranges;
            while (lo < hi) {
                uint32_t mid = (lo + hi) >> 1, first = fire_ttf_getu16(f, f->cffFdSelect + 3 + mid * 3);
                if (first <= glyph) lo = mid + 1; else hi = mid;
            }
            if (lo == 0) return 0;
            fd = fire_ttf_getu8(f, f->cffFdSelect + 3 + (lo - 1) * 3 + 2);
        }
        if (!fire_cff_index(f, f->cffFdArray, &fds) || !fire_cff_item(f, &fds, fd, &fdStart, &fdEnd)) return 0;
        if (fire_cff_dict(f, fdStart, fdEnd, 18, v, 2) != 2) return 0;
        priv = f->cffBase + (uint32_t)v[1];
        privEnd = priv + (uint32_t)v[0];
    }
    if (priv == 0 || fire_cff_dict(f, priv, privEnd, 19, v, 1) != 1) return 0;
    return fire_cff_index(f, priv + (uint32_t)v[0], subrs);
}

static fire_gfx_int fire_cff_bias(uint32_t count) { return count < 1240 ? 107 : count < 33900 ? 1131 : 32768; }

/* (the state of the interpreter of a glyph) */
typedef struct FireCffRun {
    double stack[48];
    fire_gfx_int n, stems, haveWidth, open, ok, depth;
    double x, y;
    uint16_t start, last;       /* the first and the last point of the contour */
    FireCffIndex global, local;
    FireTtfOutline* o;
    fire_gfx_int curveSplits;
} FireCffRun;

static fire_gfx_int fire_cff_point(FireCffRun* r, double x, double y, uint16_t* index) {
    FireTtfPoint p;
    if (r->o->numPoints >= 0xFFF0) return 0;
    p.x = x; p.y = y;
    *index = (uint16_t)r->o->numPoints;
    return fire_ttf_pushPoint(r->o, p);
}
static void fire_cff_close(FireCffRun* r) {
    if (r->open && r->last != r->start) {
        FireTtfPoint a = r->o->points[r->last], b = r->o->points[r->start];
        if (a.x != b.x || a.y != b.y) fire_ttf_pushLine(r->o, r->last, r->start);
    }
    r->open = 0;
}
static void fire_cff_moveTo(FireCffRun* r, double dx, double dy) {
    uint16_t i;
    fire_cff_close(r);
    r->x += dx; r->y += dy;
    if (!fire_cff_point(r, r->x, r->y, &i)) { r->ok = 0; return; }
    r->start = i; r->last = i; r->open = 1;
}
static void fire_cff_lineTo(FireCffRun* r, double dx, double dy) {
    uint16_t i;
    if (!r->open) fire_cff_moveTo(r, 0, 0);
    r->x += dx; r->y += dy;
    if (!fire_cff_point(r, r->x, r->y, &i) || !fire_ttf_pushLine(r->o, r->last, i)) { r->ok = 0; return; }
    r->last = i;
}
/* A cubic piece as quadratics: split in halves (de Casteljau) `splits` times, each piece's control point (3 (c1 + c2) - p0 - p3) / 4. */
static void fire_cff_cubic(FireCffRun* r, FireTtfPoint p0, FireTtfPoint c1, FireTtfPoint c2, FireTtfPoint p3, fire_gfx_int splits) {
    uint16_t ci, ei;
    if (splits > 0) {
        FireTtfPoint a = fire_ttf_midpoint(p0, c1), b = fire_ttf_midpoint(c1, c2), c = fire_ttf_midpoint(c2, p3);
        FireTtfPoint ab = fire_ttf_midpoint(a, b), bc = fire_ttf_midpoint(b, c), m = fire_ttf_midpoint(ab, bc);
        fire_cff_cubic(r, p0, a, ab, m, splits - 1);
        fire_cff_cubic(r, m, bc, c, p3, splits - 1);
        return;
    }
    if (!fire_cff_point(r, (3 * (c1.x + c2.x) - p0.x - p3.x) / 4, (3 * (c1.y + c2.y) - p0.y - p3.y) / 4, &ci) || !fire_cff_point(r, p3.x, p3.y, &ei)
        || !fire_ttf_pushCurve(r->o, r->last, ei, ci)) { r->ok = 0; return; }
    r->last = ei;
}
static void fire_cff_curveTo(FireCffRun* r, double dx1, double dy1, double dx2, double dy2, double dx3, double dy3) {
    FireTtfPoint p0, c1, c2, p3;
    if (!r->open) fire_cff_moveTo(r, 0, 0);
    p0.x = r->x; p0.y = r->y;
    c1.x = p0.x + dx1; c1.y = p0.y + dy1;
    c2.x = c1.x + dx2; c2.y = c1.y + dy2;
    p3.x = c2.x + dx3; p3.y = c2.y + dy3;
    r->x = p3.x; r->y = p3.y;
    fire_cff_cubic(r, p0, c1, c2, p3, r->curveSplits);
}

static void fire_cff_run(const FireTtfFont* f, FireCffRun* r, uint32_t at, uint32_t end);

/* (the stem hints: counted, an odd operand count starts with the width) */
static void fire_cff_stems(FireCffRun* r) {
    r->haveWidth = 1;
    r->stems += r->n / 2;
    r->n = 0;
}

static void fire_cff_run(const FireTtfFont* f, FireCffRun* r, uint32_t at, uint32_t end) {
    double* s = r->stack;
    if (++r->depth > 10) { r->ok = 0; return; }
    while (at < end && r->ok) {
        uint32_t b = fire_ttf_getu8(f, at++);
        fire_gfx_int i, base;
        if (b >= 32 || b == 28) {
            double v;
            if (b == 28) { v = (int16_t)fire_ttf_getu16(f, at); at += 2; }
            else if (b <= 246) v = (double)b - 139;
            else if (b <= 250) { v = (double)(b - 247) * 256 + fire_ttf_getu8(f, at) + 108; at++; }
            else if (b <= 254) { v = -(double)(b - 251) * 256 - fire_ttf_getu8(f, at) - 108; at++; }
            else { v = (int32_t)fire_ttf_getu32(f, at) / 65536.0; at += 4; }
            if (r->n < 48) s[r->n++] = v; else { r->ok = 0; return; }
            continue;
        }
        base = 0;
        switch (b) {
            case 1: case 3: case 18: case 23: fire_cff_stems(r); break;                         /* hstem vstem hstemhm vstemhm */
            case 19: case 20:                                                                  /* hintmask cntrmask: the implicit vstem, the mask bytes */
                fire_cff_stems(r);
                at += (uint32_t)(r->stems + 7) / 8;
                break;
            case 21:                                                                           /* rmoveto */
                if (r->n > 2 && !r->haveWidth) base = 1;
                r->haveWidth = 1;
                fire_cff_moveTo(r, s[base], s[base + 1]); r->n = 0; break;
            case 22:                                                                           /* hmoveto */
                if (r->n > 1 && !r->haveWidth) base = 1;
                r->haveWidth = 1;
                fire_cff_moveTo(r, s[base], 0); r->n = 0; break;
            case 4:                                                                            /* vmoveto */
                if (r->n > 1 && !r->haveWidth) base = 1;
                r->haveWidth = 1;
                fire_cff_moveTo(r, 0, s[base]); r->n = 0; break;
            case 5: for (i = 0; i + 1 < r->n; i += 2) fire_cff_lineTo(r, s[i], s[i + 1]); r->n = 0; break;     /* rlineto */
            case 6: case 7:                                                                    /* hlineto vlineto: alternating */
                for (i = 0; i < r->n; i++) { if (((i & 1) == 0) == (b == 6)) fire_cff_lineTo(r, s[i], 0); else fire_cff_lineTo(r, 0, s[i]); }
                r->n = 0; break;
            case 8: for (i = 0; i + 5 < r->n; i += 6) fire_cff_curveTo(r, s[i], s[i + 1], s[i + 2], s[i + 3], s[i + 4], s[i + 5]); r->n = 0; break;   /* rrcurveto */
            case 24:                                                                           /* rcurveline */
                for (i = 0; i + 5 < r->n - 2; i += 6) fire_cff_curveTo(r, s[i], s[i + 1], s[i + 2], s[i + 3], s[i + 4], s[i + 5]);
                if (i + 1 < r->n) fire_cff_lineTo(r, s[i], s[i + 1]);
                r->n = 0; break;
            case 25:                                                                           /* rlinecurve */
                for (i = 0; i + 1 < r->n - 6; i += 2) fire_cff_lineTo(r, s[i], s[i + 1]);
                if (i + 5 < r->n) fire_cff_curveTo(r, s[i], s[i + 1], s[i + 2], s[i + 3], s[i + 4], s[i + 5]);
                r->n = 0; break;
            case 26:                                                                           /* vvcurveto */
                i = 0;
                { double dx1 = 0; if (r->n & 1) { dx1 = s[0]; i = 1; }
                  for (; i + 3 < r->n; i += 4) { fire_cff_curveTo(r, dx1, s[i], s[i + 1], s[i + 2], 0, s[i + 3]); dx1 = 0; } }
                r->n = 0; break;
            case 27:                                                                           /* hhcurveto */
                i = 0;
                { double dy1 = 0; if (r->n & 1) { dy1 = s[0]; i = 1; }
                  for (; i + 3 < r->n; i += 4) { fire_cff_curveTo(r, s[i], dy1, s[i + 1], s[i + 2], s[i + 3], 0); dy1 = 0; } }
                r->n = 0; break;
            case 30: case 31: {                                                                /* vhcurveto hvcurveto: alternating */
                fire_gfx_int horizontal = b == 31;
                for (i = 0; i + 3 < r->n; i += 4) {
                    double last = (r->n - i == 5) ? s[i + 4] : 0;
                    if (horizontal) fire_cff_curveTo(r, s[i], 0, s[i + 1], s[i + 2], last, s[i + 3]);
                    else fire_cff_curveTo(r, 0, s[i], s[i + 1], s[i + 2], s[i + 3], last);
                    horizontal = !horizontal;
                }
                r->n = 0; break;
            }
            case 10: case 29: {                                                                /* callsubr callgsubr */
                const FireCffIndex* x = b == 10 ? &r->local : &r->global;
                uint32_t a, e;
                fire_gfx_int k;
                if (r->n == 0) { r->ok = 0; return; }
                k = (fire_gfx_int)s[--r->n] + fire_cff_bias(x->count);
                if (k < 0 || !fire_cff_item(f, x, (uint32_t)k, &a, &e)) { r->ok = 0; return; }
                fire_cff_run(f, r, a, e);
                if (r->depth < 0) return;   /* (endchar inside the subroutine) */
                break;
            }
            case 11: r->depth--; return;                                                       /* return */
            case 14: fire_cff_close(r); r->depth = -100; return;                               /* endchar */
            case 12: {
                uint32_t op = fire_ttf_getu8(f, at++);
                if (op == 35 && r->n >= 12) {                                                  /* flex */
                    fire_cff_curveTo(r, s[0], s[1], s[2], s[3], s[4], s[5]); fire_cff_curveTo(r, s[6], s[7], s[8], s[9], s[10], s[11]);
                } else if (op == 34 && r->n >= 7) {                                            /* hflex */
                    fire_cff_curveTo(r, s[0], 0, s[1], s[2], s[3], 0); fire_cff_curveTo(r, s[4], 0, s[5], -s[2], s[6], 0);
                } else if (op == 36 && r->n >= 9) {                                            /* hflex1 */
                    fire_cff_curveTo(r, s[0], s[1], s[2], s[3], s[4], 0); fire_cff_curveTo(r, s[5], 0, s[6], s[7], s[8], -(s[1] + s[3] + s[7]));
                } else if (op == 37 && r->n >= 11) {                                           /* flex1 */
                    double dx = s[0] + s[2] + s[4] + s[6] + s[8], dy = s[1] + s[3] + s[5] + s[7] + s[9];
                    double lx = fabs(dx) > fabs(dy) ? s[10] : -dx, ly = fabs(dx) > fabs(dy) ? -dy : s[10];
                    fire_cff_curveTo(r, s[0], s[1], s[2], s[3], s[4], s[5]); fire_cff_curveTo(r, s[6], s[7], s[8], s[9], lx, ly);
                }
                r->n = 0;   /* (the arithmetic operators are not used by real fonts' outlines: dropped) */
                break;
            }
            default: r->n = 0; break;
        }
    }
    r->depth--;
}

/* The outline of a CFF glyph in font units into `outl`. 0: it could not be read. */
static fire_gfx_int fire_cff_outline(const FireTtfFont* f, uint32_t glyph, FireTtfOutline* outl) {
    FireCffIndex chars;
    FireCffRun r;
    uint32_t a, e;
    fire_gfx_set(outl, 0, sizeof *outl);
    if (!fire_cff_index(f, f->cffCharStrings, &chars) || !fire_cff_item(f, &chars, glyph, &a, &e)) return 0;
    fire_gfx_set(&r, 0, sizeof r);
    r.ok = 1; r.o = outl;
    r.curveSplits = 1;
    if (!fire_cff_index(f, f->cffGlobalSubrs, &r.global)) return 0;
    if (!fire_cff_localSubrs(f, glyph, &r.local)) { r.local.count = 0; }
    fire_cff_run(f, &r, a, e);
    fire_cff_close(&r);
    return r.ok;
}

#endif
