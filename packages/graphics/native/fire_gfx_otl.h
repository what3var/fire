/* fire native graphics: OpenType layout for a run of text in one font and one script - the tables GDEF, GSUB and GPOS (what HarfBuzz does, in a small subset).
 *
 * Substitutions (GSUB): single (1), multiple (2), ligature (4), context (5) and chaining context (6, formats 1-3) with their nested lookups, extension (7); the
 * features ccmp, locl, the Arabic forms isol/fina/medi/init, rlig, and - unless ligatures are off - liga, clig and calt. Positioning (GPOS): single (1) and pair
 * adjustment (2, formats 1 and 2) for kern, mark-to-base (4), mark-to-ligature (5, on the last component) and mark-to-mark (6) for mark/mkmk, extension (9); the
 * lookup flags (ignore bases, ligatures, marks, mark attachment classes, mark filtering sets). Not done: alternates (3), reverse chaining (8), contextual positioning,
 * cursive attachment, device tables, the shaping engines of the Indic and Southeast Asian scripts (reordering). Every read is bounds checked (fire_ttf_get*): a damaged
 * table gives no substitution, never a stray read. */
#ifndef FIRE_GFX_OTL_H
#define FIRE_GFX_OTL_H

#include "fire_gfx_ttf.h"
#include "fire_gfx_unicode.h"

/* the features, as bits of the mask of a glyph */
enum {
    FIRE_OTL_CCMP = 1 << 0, FIRE_OTL_LOCL = 1 << 1, FIRE_OTL_ISOL = 1 << 2, FIRE_OTL_FINA = 1 << 3, FIRE_OTL_MEDI = 1 << 4, FIRE_OTL_INIT = 1 << 5,
    FIRE_OTL_RLIG = 1 << 6, FIRE_OTL_LIGA = 1 << 7, FIRE_OTL_CLIG = 1 << 8, FIRE_OTL_CALT = 1 << 9, FIRE_OTL_KERN = 1 << 10, FIRE_OTL_MARK = 1 << 11,
    FIRE_OTL_MKMK = 1 << 12, FIRE_OTL_FEATURES = 13
};
static const char* const g_fireOtlTags[FIRE_OTL_FEATURES] = { "ccmp", "locl", "isol", "fina", "medi", "init", "rlig", "liga", "clig", "calt", "kern", "mark", "mkmk" };

enum { FIRE_OTL_BASE = 1, FIRE_OTL_LIGATURE = 2, FIRE_OTL_MARKCLASS = 3, FIRE_OTL_COMPONENT = 4 };
enum { FIRE_OTL_MAX_LOOKUPS = 512, FIRE_OTL_MAX_DEPTH = 6, FIRE_OTL_MAX_GLYPHS = 4096 };

typedef struct FireOtlGlyph {
    uint32_t glyph, cluster, cp;   /* the glyph, the index of its first character in the run, that character */
    uint32_t mask;                 /* the features that apply to it */
    uint8_t glyphClass;            /* FIRE_OTL_BASE ... (GDEF; without it: a mark for a combining character) */
    int32_t xAdvance, xOffset, yOffset;   /* font units */
    int32_t attach;                /* a mark: the index of the glyph it is attached to (-1: none) */
    int32_t attachX, attachY;      /* ... and where: the anchor of that glyph minus its own */
} FireOtlGlyph;

typedef struct FireOtlBuffer { FireOtlGlyph* g; uint32_t n, cap; } FireOtlBuffer;

typedef struct FireOtlFace {
    uint32_t gdef, gsub, gpos;     /* (offsets of the tables; 0 - none) */
    uint32_t classDef, markAttachDef, markSets;
    fire_gfx_int ready;
    uint8_t* digests[2];          /* (per lookup of GSUB / GPOS: 512 bytes, a bit for each glyph id mod 4096 it can start on; made when first used) */
    uint8_t* digestReady[2];
    uint32_t lookupCount[2];
    struct { uint32_t table, script, wanted; fire_gfx_int n; void* refs; } lists[6];   /* (the lookups of the last feature sets asked for) */
    fire_gfx_int nextList;
} FireOtlFace;

#define FIRE_OTL_U16(o) fire_ttf_getu16(f, (uint32_t)(o))
#define FIRE_OTL_I16(o) fire_ttf_geti16(f, (uint32_t)(o))
#define FIRE_OTL_U32(o) fire_ttf_getu32(f, (uint32_t)(o))

static void fire_otl_face(const FireTtfFont* f, FireOtlFace* face) {
    uint32_t t;
    fire_gfx_set(face, 0, sizeof *face);
    face->ready = 1;
    if (fire_ttf_gettable(f, "GSUB", &t) && fire_ttf_safe(f, t, 10) && FIRE_OTL_U16(t) == 1) face->gsub = t;
    if (fire_ttf_gettable(f, "GPOS", &t) && fire_ttf_safe(f, t, 10) && FIRE_OTL_U16(t) == 1) face->gpos = t;
    if (fire_ttf_gettable(f, "GDEF", &t) && fire_ttf_safe(f, t, 12) && FIRE_OTL_U16(t) == 1) {
        face->gdef = t;
        if (FIRE_OTL_U16(t + 4)) face->classDef = t + FIRE_OTL_U16(t + 4);
        if (FIRE_OTL_U16(t + 10)) face->markAttachDef = t + FIRE_OTL_U16(t + 10);
        if (FIRE_OTL_U16(t + 2) >= 2 && fire_ttf_safe(f, t, 14) && FIRE_OTL_U16(t + 12)) face->markSets = t + FIRE_OTL_U16(t + 12);
    }
}

/* The index of `glyph` in a coverage table, -1 if it is not covered. */
static fire_gfx_int fire_otl_coverage(const FireTtfFont* f, uint32_t cov, uint32_t glyph) {
    uint32_t format = FIRE_OTL_U16(cov), count = FIRE_OTL_U16(cov + 2), lo = 0, hi = count;
    if (format == 1) {
        while (lo < hi) {
            uint32_t mid = (lo + hi) >> 1, g = FIRE_OTL_U16(cov + 4 + mid * 2);
            if (g < glyph) lo = mid + 1; else if (g > glyph) hi = mid; else return (fire_gfx_int)mid;
        }
    } else if (format == 2) {
        while (lo < hi) {
            uint32_t mid = (lo + hi) >> 1, r = cov + 4 + mid * 6, start = FIRE_OTL_U16(r), end = FIRE_OTL_U16(r + 2);
            if (end < glyph) lo = mid + 1; else if (start > glyph) hi = mid; else return (fire_gfx_int)(FIRE_OTL_U16(r + 4) + glyph - start);
        }
    }
    return -1;
}

/* The class of `glyph` in a class definition table (0 when it has none). */
static fire_gfx_int fire_otl_class(const FireTtfFont* f, uint32_t def, uint32_t glyph) {
    uint32_t format;
    if (def == 0) return 0;
    format = FIRE_OTL_U16(def);
    if (format == 1) {
        uint32_t start = FIRE_OTL_U16(def + 2), count = FIRE_OTL_U16(def + 4);
        return glyph >= start && glyph - start < count ? FIRE_OTL_U16(def + 6 + (glyph - start) * 2) : 0;
    }
    if (format == 2) {
        uint32_t count = FIRE_OTL_U16(def + 2), lo = 0, hi = count;
        while (lo < hi) {
            uint32_t mid = (lo + hi) >> 1, r = def + 4 + mid * 6, start = FIRE_OTL_U16(r), end = FIRE_OTL_U16(r + 2);
            if (end < glyph) lo = mid + 1; else if (start > glyph) hi = mid; else return FIRE_OTL_U16(r + 4);
        }
    }
    return 0;
}

static uint8_t fire_otl_glyphClass(const FireTtfFont* f, const FireOtlFace* face, uint32_t glyph, uint32_t cp) {
    fire_gfx_int c = face->classDef ? fire_otl_class(f, face->classDef, glyph) : 0;
    if (c >= 1 && c <= 4) return (uint8_t)c;
    return (uint8_t)(cp != 0 && fire_uni_isMark(cp) && c == 0 ? FIRE_OTL_MARKCLASS : FIRE_OTL_BASE);   /* (a combining character the GDEF does not classify is a mark too) */
}

/* ---- the buffer ---- */
static fire_gfx_int fire_otl_reserve(FireOtlBuffer* b, uint32_t n) {
    FireOtlGlyph* grown;
    uint32_t cap;
    if (n <= b->cap) return 1;
    if (n > FIRE_OTL_MAX_GLYPHS * 4) return 0;
    cap = b->cap ? b->cap * 2 : 64;
    while (cap < n) cap *= 2;
    grown = (FireOtlGlyph*)fire_gfx_realloc(b->g, (fire_gfx_size)b->cap * sizeof(FireOtlGlyph), (fire_gfx_size)cap * sizeof(FireOtlGlyph));
    if (grown == NULL) return 0;
    b->g = grown;
    b->cap = cap;
    return 1;
}
static void fire_otl_bufferFree(FireOtlBuffer* b) { fire_gfx_free(b->g); b->g = NULL; b->n = 0; b->cap = 0; }

/* Replaces the glyphs [at, at + count) by `k` glyphs (copies of the one at `at`, the glyph ids from `glyphs`). 0 without memory. */
static fire_gfx_int fire_otl_replace(FireOtlBuffer* b, uint32_t at, uint32_t count, const uint32_t* glyphs, uint32_t k) {
    FireOtlGlyph model = b->g[at];
    uint32_t i;
    if (k > count && !fire_otl_reserve(b, b->n + (k - count))) return 0;
    if (k != count) memmove(b->g + at + k, b->g + at + count, (b->n - at - count) * sizeof(FireOtlGlyph));
    b->n = b->n + k - count;
    for (i = 0; i < k; i++) { b->g[at + i] = model; b->g[at + i].glyph = glyphs[i]; }
    return 1;
}

/* ---- the lookups of a feature ---- */

/* The LangSys of the script `tag` (its default; else the script DFLT, else latn) of the table at `table` (GSUB or GPOS); 0: none. */
static uint32_t fire_otl_langSys(const FireTtfFont* f, uint32_t table, const char* tag) {
    static const char* const fallbacks[3] = { NULL, "DFLT", "latn" };
    uint32_t scripts = table + FIRE_OTL_U16(table + 4), count = FIRE_OTL_U16(scripts), i;
    fire_gfx_int pass;
    for (pass = 0; pass < 3; pass++) {
        const char* want = pass == 0 ? tag : fallbacks[pass];
        uint32_t key;
        if (want == NULL) continue;
        key = ((uint32_t)(uint8_t)want[0] << 24) | ((uint32_t)(uint8_t)want[1] << 16) | ((uint32_t)(uint8_t)want[2] << 8) | (uint8_t)want[3];
        for (i = 0; i < count && i < 256; i++) {
            uint32_t rec = scripts + 2 + i * 6, script, def;
            if (FIRE_OTL_U32(rec) != key) continue;
            script = scripts + FIRE_OTL_U16(rec + 4);
            def = FIRE_OTL_U16(script);
            if (def) return script + def;
            if (FIRE_OTL_U16(script + 2) > 0) return script + FIRE_OTL_U16(script + 6);   /* (no default: the first language) */
        }
    }
    return 0;
}

typedef struct FireOtlLookupRef { uint16_t index; uint32_t mask; } FireOtlLookupRef;

/* The lookups of the features of `wanted` (a mask of FIRE_OTL_*) in the LangSys, sorted by index with the mask of the features that name them; their count. */
static fire_gfx_int fire_otl_collect(const FireTtfFont* f, uint32_t table, uint32_t langSys, uint32_t wanted, FireOtlLookupRef* out, fire_gfx_int max) {
    uint32_t features = table + FIRE_OTL_U16(table + 6), featureCount = FIRE_OTL_U16(features), count, i, k;
    fire_gfx_int n = 0, a, b;
    if (langSys == 0) return 0;
    count = FIRE_OTL_U16(langSys + 4);
    for (i = 0; i <= count && i < 512; i++) {
        uint32_t fi = i == count ? FIRE_OTL_U16(langSys + 2) : FIRE_OTL_U16(langSys + 6 + i * 2), rec, tag, feature, lookups;
        fire_gfx_int bit = -1, t;
        if (fi == 0xFFFF || fi >= featureCount) continue;   /* (i == count: the required feature, if there is one) */
        rec = features + 2 + fi * 6;
        tag = FIRE_OTL_U32(rec);
        for (t = 0; t < FIRE_OTL_FEATURES; t++) {
            const char* s = g_fireOtlTags[t];
            if (tag == (((uint32_t)(uint8_t)s[0] << 24) | ((uint32_t)(uint8_t)s[1] << 16) | ((uint32_t)(uint8_t)s[2] << 8) | (uint8_t)s[3])) { bit = t; break; }
        }
        if (bit < 0 || !(wanted & (1u << bit))) continue;
        feature = features + FIRE_OTL_U16(rec + 4);
        lookups = FIRE_OTL_U16(feature + 2);
        for (k = 0; k < lookups && k < 1024; k++) {
            uint32_t li = FIRE_OTL_U16(feature + 4 + k * 2);
            fire_gfx_int j, found = 0;
            for (j = 0; j < n; j++) if (out[j].index == li) { out[j].mask |= 1u << bit; found = 1; break; }
            if (!found && n < max) { out[n].index = (uint16_t)li; out[n].mask = 1u << bit; n++; }
        }
    }
    for (a = 1; a < n; a++) { FireOtlLookupRef v = out[a]; b = a - 1; while (b >= 0 && out[b].index > v.index) { out[b + 1] = out[b]; b--; } out[b + 1] = v; }
    return n;
}

/* fire_otl_collect for the LangSys of `script`, kept per face (the last six sets). NULL without memory. */
static const FireOtlLookupRef* fire_otl_lookups(const FireTtfFont* f, FireOtlFace* face, uint32_t table, const char* script, uint32_t wanted, fire_gfx_int* n) {
    FireOtlLookupRef* refs;
    uint32_t key = ((uint32_t)(uint8_t)script[0] << 24) | ((uint32_t)(uint8_t)script[1] << 16) | ((uint32_t)(uint8_t)script[2] << 8) | (uint8_t)script[3];
    fire_gfx_int k, slot;
    for (k = 0; k < 6; k++)
        if (face->lists[k].refs != NULL && face->lists[k].table == table && face->lists[k].script == key && face->lists[k].wanted == wanted) { *n = face->lists[k].n; return (const FireOtlLookupRef*)face->lists[k].refs; }
    /* (collected on the heap: a small stack - a microcontroller's task - must not hold 512 of them) */
    refs = (FireOtlLookupRef*)fire_gfx_malloc(FIRE_OTL_MAX_LOOKUPS * sizeof(FireOtlLookupRef));
    if (refs == NULL) { *n = 0; return NULL; }
    *n = fire_otl_collect(f, table, fire_otl_langSys(f, table, script), wanted, refs, FIRE_OTL_MAX_LOOKUPS);
    slot = face->nextList;
    face->nextList = (slot + 1) % 6;
    fire_gfx_free(face->lists[slot].refs);
    face->lists[slot].refs = fire_gfx_malloc((fire_gfx_size)(*n ? *n : 1) * sizeof(FireOtlLookupRef));
    if (face->lists[slot].refs == NULL) { *n = 0; fire_gfx_free(refs); return NULL; }
    fire_gfx_copy(face->lists[slot].refs, refs, (fire_gfx_size)*n * sizeof(FireOtlLookupRef));
    fire_gfx_free(refs);
    face->lists[slot].table = table; face->lists[slot].script = key; face->lists[slot].wanted = wanted; face->lists[slot].n = *n;
    return (const FireOtlLookupRef*)face->lists[slot].refs;
}

/* The lookup `index` of the table: its offset, type and flag (an extension lookup's real type comes from its first subtable). 0: no such lookup. */
static uint32_t fire_otl_lookup(const FireTtfFont* f, uint32_t table, uint32_t index, uint32_t* type, uint32_t* flag) {
    uint32_t list = table + FIRE_OTL_U16(table + 8), lookup;
    if (index >= FIRE_OTL_U16(list)) return 0;
    lookup = list + FIRE_OTL_U16(list + 2 + index * 2);
    *type = FIRE_OTL_U16(lookup);
    *flag = FIRE_OTL_U16(lookup + 2);
    return lookup;
}
/* Subtable k of a lookup, through an extension (GSUB 7, GPOS 9) when it is one; its type into *type. */
static uint32_t fire_otl_subtable(const FireTtfFont* f, uint32_t lookup, uint32_t k, uint32_t extType, uint32_t* type) {
    uint32_t sub = lookup + FIRE_OTL_U16(lookup + 6 + k * 2);
    *type = FIRE_OTL_U16(lookup);
    if (*type == extType) { *type = FIRE_OTL_U16(sub + 2); sub = sub + FIRE_OTL_U32(sub + 4); }
    return sub;
}

/* Is the glyph skipped by a lookup with this flag (and mark filtering set)? */
static fire_gfx_int fire_otl_skipped(const FireTtfFont* f, const FireOtlFace* face, const FireOtlGlyph* g, uint32_t flag, uint32_t markSet) {
    if (g->glyphClass == FIRE_OTL_BASE && (flag & 0x2)) return 1;
    if (g->glyphClass == FIRE_OTL_LIGATURE && (flag & 0x4)) return 1;
    if (g->glyphClass == FIRE_OTL_MARKCLASS) {
        if (flag & 0x8) return 1;
        if ((flag & 0xFF00) && face->markAttachDef && (uint32_t)fire_otl_class(f, face->markAttachDef, g->glyph) != (flag >> 8)) return 1;
        if ((flag & 0x10) && face->markSets) {
            uint32_t sets = face->markSets;
            if (markSet >= FIRE_OTL_U16(sets + 2)) return 0;
            return fire_otl_coverage(f, sets + FIRE_OTL_U32(sets + 4 + markSet * 4), g->glyph) < 0;
        }
    }
    return 0;
}

/* The next glyph after `i` (step +1) or before it (-1) that the lookup does not skip; -1 if there is none. */
static fire_gfx_int fire_otl_step(const FireTtfFont* f, const FireOtlFace* face, const FireOtlBuffer* b, fire_gfx_int i, fire_gfx_int step, uint32_t flag, uint32_t markSet) {
    for (i += step; i >= 0 && (uint32_t)i < b->n; i += step)
        if (!fire_otl_skipped(f, face, &b->g[i], flag, markSet)) return i;
    return -1;
}

/* The mark filtering set of a lookup (after its subtable offsets), when its flag says it has one. */
static uint32_t fire_otl_markSet(const FireTtfFont* f, uint32_t lookup, uint32_t flag) {
    return (flag & 0x10) ? FIRE_OTL_U16(lookup + 6 + FIRE_OTL_U16(lookup + 4) * 2) : 0;
}

/* ---- the digests of the lookups ---- */
enum { FIRE_OTL_DIGEST_BYTES = 512 };
static void fire_otl_digestCoverage(const FireTtfFont* f, uint32_t cov, uint8_t* d) {
    uint32_t format = FIRE_OTL_U16(cov), count = FIRE_OTL_U16(cov + 2), i, g;
    if (format == 1) for (i = 0; i < count; i++) { g = FIRE_OTL_U16(cov + 4 + i * 2) & 4095; d[g >> 3] |= (uint8_t)(1u << (g & 7)); }
    else if (format == 2)
        for (i = 0; i < count; i++) {
            uint32_t start = FIRE_OTL_U16(cov + 4 + i * 6), end = FIRE_OTL_U16(cov + 6 + i * 6);
            if (end < start) continue;
            if (end - start >= 4095) { fire_gfx_set(d, 0xFF, FIRE_OTL_DIGEST_BYTES); return; }
            for (g = start; g <= end; g++) d[(g & 4095) >> 3] |= (uint8_t)(1u << (g & 7));
        }
    else fire_gfx_set(d, 0xFF, FIRE_OTL_DIGEST_BYTES);
}
static void fire_otl_freeDigests(FireOtlFace* face) {
    fire_gfx_int k;
    for (k = 0; k < 6; k++) { fire_gfx_free(face->lists[k].refs); face->lists[k].refs = NULL; face->lists[k].table = 0; }
    for (k = 0; k < 2; k++) { fire_gfx_free(face->digests[k]); fire_gfx_free(face->digestReady[k]); face->digests[k] = NULL; face->digestReady[k] = NULL; }
}
/* The digest of lookup `index` of GSUB (which 0) or GPOS (1); NULL when it cannot be made (then every glyph is tried). */
static const uint8_t* fire_otl_digest(const FireTtfFont* f, FireOtlFace* face, fire_gfx_int which, uint32_t index) {
    uint32_t table = which ? face->gpos : face->gsub, type, flag, lookup, k, subCount;
    uint8_t* d;
    if (face->digests[which] == NULL) {
        uint32_t list = table + FIRE_OTL_U16(table + 8), count = FIRE_OTL_U16(list);
        if (count == 0 || count > 4096) return NULL;
        face->digests[which] = (uint8_t*)fire_gfx_calloc(count, FIRE_OTL_DIGEST_BYTES);
        face->digestReady[which] = (uint8_t*)fire_gfx_calloc(count, 1);
        if (face->digests[which] == NULL || face->digestReady[which] == NULL) { fire_otl_freeDigests(face); return NULL; }
        face->lookupCount[which] = count;
    }
    if (index >= face->lookupCount[which]) return NULL;
    d = face->digests[which] + (fire_gfx_size)index * FIRE_OTL_DIGEST_BYTES;
    if (face->digestReady[which][index]) return d;
    face->digestReady[which][index] = 1;
    lookup = fire_otl_lookup(f, table, index, &type, &flag);
    if (lookup == 0) return d;
    subCount = FIRE_OTL_U16(lookup + 4);
    for (k = 0; k < subCount && k < 256; k++) {
        uint32_t stype, sub = fire_otl_subtable(f, lookup, k, which ? 9 : 7, &stype), format = FIRE_OTL_U16(sub);
        if ((stype == 5 || stype == 6) && format == 3 && !which) {
            uint32_t back = stype == 6 ? FIRE_OTL_U16(sub + 2) : 0;
            fire_otl_digestCoverage(f, sub + FIRE_OTL_U16(stype == 6 ? sub + 6 + back * 2 : sub + 6), d);
        } else if (stype >= 1 && stype <= 8) fire_otl_digestCoverage(f, sub + FIRE_OTL_U16(sub + 2), d);
        else fire_gfx_set(d, 0xFF, FIRE_OTL_DIGEST_BYTES);
    }
    return d;
}
static fire_gfx_int fire_otl_inDigest(const uint8_t* d, uint32_t glyph) { return d == NULL || ((d[(glyph & 4095) >> 3] >> (glyph & 7)) & 1); }

/* ---- GSUB ---- */

static fire_gfx_int fire_otl_substAt(const FireTtfFont* f, const FireOtlFace* face, FireOtlBuffer* b, uint32_t lookupIndex, fire_gfx_int at, fire_gfx_int depth, uint32_t* covered);

/* (one item of a rule against a glyph: kind 0 a glyph id, 1 a class of `classDef`, 2 a coverage table at base + the offset) */
static fire_gfx_int fire_otl_matches(const FireTtfFont* f, fire_gfx_int kind, uint32_t item, uint32_t base, uint32_t classDef, uint32_t glyph) {
    uint32_t v = FIRE_OTL_U16(item);
    if (kind == 0) return v == glyph;
    if (kind == 1) return v == (uint32_t)fire_otl_class(f, classDef, glyph);
    return fire_otl_coverage(f, base + v, glyph) >= 0;
}

/* Matches `count` items (at `items`, 2 bytes each) against the glyphs from `from` on in direction `step` (skipping what the lookup skips); the positions into `pos`
 * (may be NULL). 1: all matched. */
static fire_gfx_int fire_otl_matchRun(const FireTtfFont* f, const FireOtlFace* face, const FireOtlBuffer* b, fire_gfx_int from, fire_gfx_int step, uint32_t flag, uint32_t markSet,
                                      fire_gfx_int kind, uint32_t items, uint32_t count, uint32_t base, uint32_t classDef, fire_gfx_int* pos) {
    uint32_t k;
    fire_gfx_int i = from;
    for (k = 0; k < count; k++) {
        i = fire_otl_step(f, face, b, i, step, flag, markSet);
        if (i < 0 || !fire_otl_matches(f, kind, items + k * 2, base, classDef, b->g[i].glyph)) return 0;
        if (pos) pos[k] = i;
    }
    return 1;
}

/* Applies the nested lookups of a matched context: `records` (count records of 4 bytes: the index in the input, the lookup) on the input at `pos` (inputCount). */
static void fire_otl_applyRecords(const FireTtfFont* f, const FireOtlFace* face, FireOtlBuffer* b, fire_gfx_int* pos, uint32_t inputCount, uint32_t records, uint32_t count, fire_gfx_int depth) {
    uint32_t r;
    for (r = 0; r < count && r < 64; r++) {
        uint32_t seq = FIRE_OTL_U16(records + r * 4), lookup = FIRE_OTL_U16(records + r * 4 + 2), before = b->n, covered = 0, k;
        if (seq >= inputCount) continue;
        if (fire_otl_substAt(f, face, b, lookup, pos[seq], depth + 1, &covered) && b->n != before) {
            /* (glyphs came or went: the later positions move along) */
            fire_gfx_int delta = (fire_gfx_int)b->n - (fire_gfx_int)before;
            for (k = seq + 1; k < inputCount; k++) pos[k] += delta;
        }
    }
}

/* A context (GSUB 5) or chaining context (GSUB 6) subtable at `at`; 1 when it matched (and its nested lookups ran). */
static fire_gfx_int fire_otl_context(const FireTtfFont* f, const FireOtlFace* face, FireOtlBuffer* b, uint32_t sub, uint32_t type, uint32_t flag, uint32_t markSet, fire_gfx_int at, fire_gfx_int depth) {
    fire_gfx_int pos[64];
    uint32_t format = FIRE_OTL_U16(sub), glyph = b->g[at].glyph;
    pos[0] = at;
    if (format == 3) {
        uint32_t o = sub + 2, back, input, ahead, subst;
        if (type == 5) {
            input = FIRE_OTL_U16(o); subst = FIRE_OTL_U16(o + 2);
            if (input == 0 || input > 64 || fire_otl_coverage(f, sub + FIRE_OTL_U16(o + 4), glyph) < 0) return 0;
            if (!fire_otl_matchRun(f, face, b, at, 1, flag, markSet, 2, o + 6, input - 1, sub, 0, pos + 1)) return 0;
            fire_otl_applyRecords(f, face, b, pos, input, o + 4 + input * 2, subst, depth);
            return 1;
        }
        back = FIRE_OTL_U16(o);
        input = FIRE_OTL_U16(o + 2 + back * 2);
        ahead = FIRE_OTL_U16(o + 4 + back * 2 + input * 2);
        subst = FIRE_OTL_U16(o + 6 + back * 2 + input * 2 + ahead * 2);
        if (input == 0 || input > 64) return 0;
        if (fire_otl_coverage(f, sub + FIRE_OTL_U16(o + 4 + back * 2), glyph) < 0) return 0;
        if (!fire_otl_matchRun(f, face, b, at, 1, flag, markSet, 2, o + 6 + back * 2, input - 1, sub, 0, pos + 1)) return 0;
        if (!fire_otl_matchRun(f, face, b, at, -1, flag, markSet, 2, o + 2, back, sub, 0, NULL)) return 0;
        if (!fire_otl_matchRun(f, face, b, pos[input - 1], 1, flag, markSet, 2, o + 6 + back * 2 + input * 2, ahead, sub, 0, NULL)) return 0;
        fire_otl_applyRecords(f, face, b, pos, input, o + 8 + back * 2 + input * 2 + ahead * 2, subst, depth);
        return 1;
    }
    if (format == 1 || format == 2) {
        fire_gfx_int index = fire_otl_coverage(f, sub + FIRE_OTL_U16(sub + 2), glyph), kind = format == 1 ? 0 : 1;
        uint32_t backDef = 0, inputDef = 0, aheadDef = 0, setIndex, sets, set, rules, r;
        if (index < 0) return 0;
        if (format == 2) {
            if (type == 5) inputDef = sub + FIRE_OTL_U16(sub + 4);
            else { backDef = sub + FIRE_OTL_U16(sub + 4); inputDef = sub + FIRE_OTL_U16(sub + 6); aheadDef = sub + FIRE_OTL_U16(sub + 8); }
            setIndex = (uint32_t)fire_otl_class(f, inputDef, glyph);
            sets = type == 5 ? sub + 6 : sub + 10;
        } else { setIndex = (uint32_t)index; sets = sub + 4; }
        if (setIndex >= FIRE_OTL_U16(sets)) return 0;
        if (FIRE_OTL_U16(sets + 2 + setIndex * 2) == 0) return 0;
        set = sub + FIRE_OTL_U16(sets + 2 + setIndex * 2);
        rules = FIRE_OTL_U16(set);
        for (r = 0; r < rules && r < 1024; r++) {
            uint32_t rule = set + FIRE_OTL_U16(set + 2 + r * 2), back = 0, input, ahead = 0, subst, o = rule;
            if (type == 6) { back = FIRE_OTL_U16(o); o += 2 + back * 2; }
            input = FIRE_OTL_U16(o);
            if (input == 0 || input > 64) continue;
            if (type == 5) {
                subst = FIRE_OTL_U16(o + 2);
                if (!fire_otl_matchRun(f, face, b, at, 1, flag, markSet, kind, o + 4, input - 1, 0, inputDef, pos + 1)) continue;
                fire_otl_applyRecords(f, face, b, pos, input, o + 4 + (input - 1) * 2, subst, depth);
                return 1;
            }
            ahead = FIRE_OTL_U16(o + 2 + (input - 1) * 2);
            subst = FIRE_OTL_U16(o + 4 + (input - 1) * 2 + ahead * 2);
            if (!fire_otl_matchRun(f, face, b, at, 1, flag, markSet, kind, o + 2, input - 1, 0, inputDef, pos + 1)) continue;
            if (!fire_otl_matchRun(f, face, b, at, -1, flag, markSet, kind, rule + 2, back, 0, backDef, NULL)) continue;
            if (!fire_otl_matchRun(f, face, b, pos[input - 1], 1, flag, markSet, kind, o + 4 + (input - 1) * 2, ahead, 0, aheadDef, NULL)) continue;
            fire_otl_applyRecords(f, face, b, pos, input, o + 6 + (input - 1) * 2 + ahead * 2, subst, depth);
            return 1;
        }
    }
    return 0;
}

/* Applies the lookup `lookupIndex` of GSUB at glyph `at` (the first subtable that applies). 1: applied; *covered: how many glyphs it now stands for at `at` (the main loop
 * goes on after them). */
static fire_gfx_int fire_otl_substAt(const FireTtfFont* f, const FireOtlFace* face, FireOtlBuffer* b, uint32_t lookupIndex, fire_gfx_int at, fire_gfx_int depth, uint32_t* covered) {
    uint32_t type, flag, lookup, subCount, k, markSet;
    *covered = 1;
    if (depth > FIRE_OTL_MAX_DEPTH || at < 0 || (uint32_t)at >= b->n) return 0;
    lookup = fire_otl_lookup(f, face->gsub, lookupIndex, &type, &flag);
    if (lookup == 0) return 0;
    markSet = fire_otl_markSet(f, lookup, flag);
    if (fire_otl_skipped(f, face, &b->g[at], flag, markSet)) return 0;
    subCount = FIRE_OTL_U16(lookup + 4);
    for (k = 0; k < subCount && k < 256; k++) {
        uint32_t stype, sub = fire_otl_subtable(f, lookup, k, 7, &stype), glyph = b->g[at].glyph, format = FIRE_OTL_U16(sub);
        fire_gfx_int index;
        if (stype == 1 || stype == 2 || stype == 4) {
            index = fire_otl_coverage(f, sub + FIRE_OTL_U16(sub + 2), glyph);
            if (index < 0) continue;
            if (stype == 1) {
                uint32_t to;
                if (format == 1) to = (glyph + (uint32_t)FIRE_OTL_U16(sub + 4)) & 0xFFFF;
                else if (format == 2 && (uint32_t)index < FIRE_OTL_U16(sub + 4)) to = FIRE_OTL_U16(sub + 6 + index * 2);
                else continue;
                b->g[at].glyph = to;
                b->g[at].glyphClass = fire_otl_glyphClass(f, face, to, b->g[at].cp);
                return 1;
            }
            if (stype == 2) {
                uint32_t seq, count, glyphs[16], i;
                if (format != 1 || (uint32_t)index >= FIRE_OTL_U16(sub + 4)) continue;
                seq = sub + FIRE_OTL_U16(sub + 6 + index * 2);
                count = FIRE_OTL_U16(seq);
                if (count == 0 || count > 16) continue;   /* (a deletion is not done) */
                for (i = 0; i < count; i++) glyphs[i] = FIRE_OTL_U16(seq + 2 + i * 2);
                if (!fire_otl_replace(b, (uint32_t)at, 1, glyphs, count)) return 0;
                for (i = 0; i < count; i++) b->g[at + i].glyphClass = fire_otl_glyphClass(f, face, glyphs[i], i == 0 ? b->g[at].cp : 0);
                *covered = count;
                return 1;
            }
            {
                /* a ligature: the first of the set whose components follow */
                uint32_t set, ligs, l;
                if (format != 1 || (uint32_t)index >= FIRE_OTL_U16(sub + 4)) continue;
                set = sub + FIRE_OTL_U16(sub + 6 + index * 2);
                ligs = FIRE_OTL_U16(set);
                for (l = 0; l < ligs && l < 512; l++) {
                    uint32_t lig = set + FIRE_OTL_U16(set + 2 + l * 2), comps = FIRE_OTL_U16(lig + 2), c, to = FIRE_OTL_U16(lig);
                    fire_gfx_int pos[16], removed = 0;
                    if (comps == 0 || comps > 16) continue;
                    if (!fire_otl_matchRun(f, face, b, at, 1, flag, markSet, 0, lig + 4, comps - 1, 0, 0, pos)) continue;
                    b->g[at].glyph = to;
                    b->g[at].glyphClass = face->classDef ? fire_otl_glyphClass(f, face, to, 0) : (uint8_t)FIRE_OTL_LIGATURE;
                    for (c = 0; c + 1 < comps; c++) {
                        fire_gfx_int p = pos[c] - removed;
                        memmove(b->g + p, b->g + p + 1, (b->n - (uint32_t)p - 1) * sizeof(FireOtlGlyph));
                        b->n--;
                        removed++;
                    }
                    return 1;
                }
            }
            continue;
        }
        if (stype == 5 || stype == 6) {
            uint32_t before = b->n;
            if (fire_otl_context(f, face, b, sub, stype, flag, markSet, at, depth)) {
                *covered = b->n >= before ? 1 + (b->n - before) : 1;
                return 1;
            }
        }
    }
    return 0;
}

/* Runs the substitutions of the features in each glyph's mask over the buffer. */
static void fire_otl_substitute(const FireTtfFont* f, FireOtlFace* face, FireOtlBuffer* b, const char* script, uint32_t wanted) {
    const FireOtlLookupRef* refs;
    fire_gfx_int n, r;
    if (face->gsub == 0 || b->n == 0) return;
    refs = fire_otl_lookups(f, face, face->gsub, script, wanted, &n);
    for (r = 0; r < n; r++) {
        uint32_t i = 0;
        const uint8_t* digest = fire_otl_digest(f, face, 0, refs[r].index);
        while (i < b->n) {
            uint32_t covered = 1;
            if ((b->g[i].mask & refs[r].mask) && fire_otl_inDigest(digest, b->g[i].glyph) && fire_otl_substAt(f, face, b, refs[r].index, (fire_gfx_int)i, 0, &covered)) i += covered ? covered : 1;
            else i++;
        }
    }
}

/* ---- GPOS ---- */

static uint32_t fire_otl_valueSize(uint32_t format) {
    uint32_t n = 0;
    for (; format; format >>= 1) n += format & 1;
    return n * 2;
}
/* Adds a value record to a glyph (placement and advance; the device tables are not used). */
static void fire_otl_value(const FireTtfFont* f, uint32_t format, uint32_t at, FireOtlGlyph* g) {
    if (format & 1) { g->xOffset += FIRE_OTL_I16(at); at += 2; }
    if (format & 2) { g->yOffset += FIRE_OTL_I16(at); at += 2; }
    if (format & 4) { g->xAdvance += FIRE_OTL_I16(at); at += 2; }
}
static void fire_otl_anchor(const FireTtfFont* f, uint32_t at, int32_t* x, int32_t* y) { *x = FIRE_OTL_I16(at + 2); *y = FIRE_OTL_I16(at + 4); }

/* A pair adjustment (GPOS 2) of the glyph at `i` and the next one the lookup does not skip; 1 when it applied. */
static fire_gfx_int fire_otl_pair(const FireTtfFont* f, const FireOtlFace* face, FireOtlBuffer* b, uint32_t sub, uint32_t flag, uint32_t markSet, fire_gfx_int i) {
    uint32_t format = FIRE_OTL_U16(sub), vf1 = FIRE_OTL_U16(sub + 4), vf2 = FIRE_OTL_U16(sub + 6), s1 = fire_otl_valueSize(vf1), s2 = fire_otl_valueSize(vf2);
    fire_gfx_int index = fire_otl_coverage(f, sub + FIRE_OTL_U16(sub + 2), b->g[i].glyph), j;
    if (index < 0) return 0;
    j = fire_otl_step(f, face, b, i, 1, flag, markSet);
    if (j < 0) return 0;
    if (format == 1) {
        uint32_t set, count, lo = 0, hi, second = b->g[j].glyph, rec = 2 + s1 + s2;
        if ((uint32_t)index >= FIRE_OTL_U16(sub + 8)) return 0;
        set = sub + FIRE_OTL_U16(sub + 10 + index * 2);
        count = FIRE_OTL_U16(set);
        hi = count;
        while (lo < hi) {
            uint32_t mid = (lo + hi) >> 1, at = set + 2 + mid * rec, g = FIRE_OTL_U16(at);
            if (g < second) lo = mid + 1;
            else if (g > second) hi = mid;
            else { fire_otl_value(f, vf1, at + 2, &b->g[i]); fire_otl_value(f, vf2, at + 2 + s1, &b->g[j]); return 1; }
        }
        return 0;
    }
    if (format == 2) {
        uint32_t c1 = (uint32_t)fire_otl_class(f, sub + FIRE_OTL_U16(sub + 8), b->g[i].glyph), c2 = (uint32_t)fire_otl_class(f, sub + FIRE_OTL_U16(sub + 10), b->g[j].glyph);
        uint32_t n1 = FIRE_OTL_U16(sub + 12), n2 = FIRE_OTL_U16(sub + 14), at;
        if (c1 >= n1 || c2 >= n2) return 0;
        at = sub + 16 + (c1 * n2 + c2) * (s1 + s2);
        fire_otl_value(f, vf1, at, &b->g[i]);
        fire_otl_value(f, vf2, at + s1, &b->g[j]);
        return 1;
    }
    return 0;
}

/* Mark attachment (GPOS 4, 5, 6) of the mark at `i` to the base, ligature or mark before it. */
static fire_gfx_int fire_otl_markAttach(const FireTtfFont* f, FireOtlBuffer* b, uint32_t sub, uint32_t type, fire_gfx_int i) {
    uint32_t markCov = sub + FIRE_OTL_U16(sub + 2), baseCov = sub + FIRE_OTL_U16(sub + 4), classCount = FIRE_OTL_U16(sub + 6);
    uint32_t markArray = sub + FIRE_OTL_U16(sub + 8), baseArray = sub + FIRE_OTL_U16(sub + 10), markClass, base;
    fire_gfx_int mi = fire_otl_coverage(f, markCov, b->g[i].glyph), bi, j;
    int32_t mx, my, bx, by;
    if (mi < 0 || (uint32_t)mi >= FIRE_OTL_U16(markArray)) return 0;
    /* the glyph it goes on: for 4 and 5 the first one before that is not a mark, for 6 the mark right before */
    j = i - 1;
    if (type != 6) while (j >= 0 && b->g[j].glyphClass == FIRE_OTL_MARKCLASS) j--;
    if (j < 0 || (type == 6 && b->g[j].glyphClass != FIRE_OTL_MARKCLASS)) return 0;
    bi = fire_otl_coverage(f, baseCov, b->g[j].glyph);
    if (bi < 0) return 0;
    markClass = FIRE_OTL_U16(markArray + 2 + mi * 4);
    if (markClass >= classCount) return 0;
    fire_otl_anchor(f, markArray + FIRE_OTL_U16(markArray + 4 + mi * 4), &mx, &my);
    if (type == 5) {
        /* a ligature: the anchor of its last component */
        uint32_t lig, comps, anchorOffset;
        if ((uint32_t)bi >= FIRE_OTL_U16(baseArray)) return 0;
        lig = baseArray + FIRE_OTL_U16(baseArray + 2 + bi * 2);
        comps = FIRE_OTL_U16(lig);
        if (comps == 0) return 0;
        anchorOffset = FIRE_OTL_U16(lig + 2 + ((comps - 1) * classCount + markClass) * 2);
        if (anchorOffset == 0) return 0;
        fire_otl_anchor(f, lig + anchorOffset, &bx, &by);
    } else {
        uint32_t anchorOffset;
        if ((uint32_t)bi >= FIRE_OTL_U16(baseArray)) return 0;
        anchorOffset = FIRE_OTL_U16(baseArray + 2 + (bi * classCount + markClass) * 2);
        if (anchorOffset == 0) return 0;
        base = baseArray + anchorOffset;
        fire_otl_anchor(f, base, &bx, &by);
    }
    b->g[i].attach = j;
    b->g[i].attachX = bx - mx;
    b->g[i].attachY = by - my;
    return 1;
}

/* Runs the positioning of the features in each glyph's mask (advances and offsets in the buffer start as the font's advances, 0). The result has bit 1 set when
 * the font has mark lookups for the script, bit 2 when it has kern lookups. */
static fire_gfx_int fire_otl_position(const FireTtfFont* f, FireOtlFace* face, FireOtlBuffer* b, const char* script, uint32_t wanted) {
    const FireOtlLookupRef* refs;
    fire_gfx_int n, r, marks = 0;
    if (face->gpos == 0 || b->n == 0) return 0;
    refs = fire_otl_lookups(f, face, face->gpos, script, wanted, &n);
    for (r = 0; r < n; r++) {
        uint32_t type, flag, lookup = fire_otl_lookup(f, face->gpos, refs[r].index, &type, &flag), subCount, markSet, i;
        const uint8_t* digest;
        if (lookup == 0) continue;
        digest = fire_otl_digest(f, face, 1, refs[r].index);
        if (refs[r].mask & FIRE_OTL_KERN) marks |= 2;
        if (refs[r].mask & (FIRE_OTL_MARK | FIRE_OTL_MKMK)) marks |= 1;
        markSet = fire_otl_markSet(f, lookup, flag);
        subCount = FIRE_OTL_U16(lookup + 4);
        for (i = 0; i < b->n; i++) {
            uint32_t k;
            if (!(b->g[i].mask & refs[r].mask) || !fire_otl_inDigest(digest, b->g[i].glyph) || fire_otl_skipped(f, face, &b->g[i], flag, markSet)) continue;
            for (k = 0; k < subCount && k < 256; k++) {
                uint32_t stype, sub = fire_otl_subtable(f, lookup, k, 9, &stype);
                if (stype == 1) {
                    uint32_t format = FIRE_OTL_U16(sub), vf = FIRE_OTL_U16(sub + 4);
                    fire_gfx_int index = fire_otl_coverage(f, sub + FIRE_OTL_U16(sub + 2), b->g[i].glyph);
                    if (index < 0) continue;
                    if (format == 1) fire_otl_value(f, vf, sub + 6, &b->g[i]);
                    else if (format == 2 && (uint32_t)index < FIRE_OTL_U16(sub + 6)) fire_otl_value(f, vf, sub + 8 + index * fire_otl_valueSize(vf), &b->g[i]);
                    break;
                }
                if (stype == 2) { if (fire_otl_pair(f, face, b, sub, flag, markSet, (fire_gfx_int)i)) break; continue; }
                if (stype == 4 || stype == 5 || stype == 6) {
                    if (b->g[i].glyphClass == FIRE_OTL_MARKCLASS && fire_otl_markAttach(f, b, sub, stype, (fire_gfx_int)i)) break;
                }
            }
        }
    }
    return marks;
}

#endif

