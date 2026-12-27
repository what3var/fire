/* fire scene3d: a coarser mesh from a finer one (Model.Simplified, for Object.AddLod) - plain C99, used only by a program that asks for it.
 *
 * Edges are collapsed, the cheapest first: a corner goes to the place of a neighbour, and what that changes is measured by the planes of the triangles that met there (quadrics,
 * Garland and Heckbert). A corner never gets a new place, so its normal and texture coordinates stay true. Corners at the same place (the seam of a texture, a hard edge) are one
 * point with several "wedges": a point moves only along an edge that all of its wedges have, so seams and hard edges stay closed; the rim of an open mesh keeps its line. */
#ifndef FIRE_S3D_SIMPLIFY_H
#define FIRE_S3D_SIMPLIFY_H
#ifndef FIRE_S3D_ENGINE_H
#include "s3d_engine.h"
#endif

typedef struct S3dCollapse { float cost; uint32_t from, to; } S3dCollapse;
typedef struct S3dSimplify {
    S3dVec3* p;              /* a place per corner of the mesh, in units of the size of the mesh around its middle */
    uint32_t* point;         /* corner -> the first corner at the same place */
    uint32_t* tri; s3d_size triN;   /* the triangles that are left (corners) */
    float (*q)[10];          /* per point: the sum of the planes (a quadric, symmetric 4 x 4) */
    uint32_t* start;         /* per point: its triangles are list[start[p] .. start[p + 1] - 1] */
    uint32_t* list;
    uint8_t* touched;        /* per point: something around it changed in this pass */
} S3dSimplify;

static int s3d_collapseOrder(const void* a, const void* b) {
    const S3dCollapse *x = (const S3dCollapse*)a, *y = (const S3dCollapse*)b;
    if (x->cost != y->cost) return x->cost < y->cost ? -1 : 1;
    if (x->from != y->from) return x->from < y->from ? -1 : 1;
    return x->to < y->to ? -1 : x->to > y->to;
}
static void s3d_quadricAdd(float* q, S3dVec3 n, float d, float w) {
    q[0] += w * n.x * n.x; q[1] += w * n.x * n.y; q[2] += w * n.x * n.z; q[3] += w * n.x * d;
    q[4] += w * n.y * n.y; q[5] += w * n.y * n.z; q[6] += w * n.y * d;
    q[7] += w * n.z * n.z; q[8] += w * n.z * d; q[9] += w * d * d;
}
static float s3d_quadricAt(const float* q, S3dVec3 p) {
    return q[0] * p.x * p.x + q[4] * p.y * p.y + q[7] * p.z * p.z + q[9]
         + 2 * (q[1] * p.x * p.y + q[2] * p.x * p.z + q[3] * p.x + q[5] * p.y * p.z + q[6] * p.y + q[8] * p.z);
}
/* The triangles on the edge between two points. */
static int s3d_edgeTriangles(const S3dSimplify* s, uint32_t a, uint32_t b) {
    uint32_t i;
    int n = 0, k;
    for (i = s->start[a]; i < s->start[a + 1]; i++)
        for (k = 0; k < 3; k++) if (s->point[s->tri[s->list[i] * 3 + k]] == b) { n++; break; }
    return n;
}
static int s3d_isTriangle(const S3dSimplify* s, uint32_t a, uint32_t b, uint32_t c) {
    uint32_t i;
    for (i = s->start[a]; i < s->start[a + 1]; i++) {
        const uint32_t* t = &s->tri[s->list[i] * 3];
        uint32_t p = s->point[t[0]], q = s->point[t[1]], r = s->point[t[2]];
        if ((p == b || q == b || r == b) && (p == c || q == c || r == c)) return 1;
    }
    return 0;
}
static int s3d_onRim(const S3dSimplify* s, uint32_t a) {
    uint32_t i;
    int k;
    for (i = s->start[a]; i < s->start[a + 1]; i++)
        for (k = 0; k < 3; k++) {
            uint32_t b = s->point[s->tri[s->list[i] * 3 + k]];
            if (b != a && s3d_edgeTriangles(s, a, b) == 1) return 1;
        }
    return 0;
}
/* The corner at point `b` that the corner `c` (at point `a`) becomes: the one it has an edge with; 0xFFFFFFFF: none. */
static uint32_t s3d_wedgeOf(const S3dSimplify* s, uint32_t a, uint32_t b, uint32_t c) {
    uint32_t i;
    int k, has;
    for (i = s->start[a]; i < s->start[a + 1]; i++) {
        const uint32_t* t = &s->tri[s->list[i] * 3];
        uint32_t other = 0xFFFFFFFFu;
        for (k = 0, has = 0; k < 3; k++) { if (t[k] == c) has = 1; if (s->point[t[k]] == b) other = t[k]; }
        if (has && other != 0xFFFFFFFFu) return other;
    }
    return 0xFFFFFFFFu;
}
/* Moves the point `a` to the point `b` when nothing breaks: 1, else 0. */
static int s3d_collapse(S3dSimplify* s, uint32_t a, uint32_t b) {
    uint32_t i;
    int k, edge = s3d_edgeTriangles(s, a, b), rim = s3d_onRim(s, a);
    if (edge == 0 || edge > 2 || (rim && edge != 1) || (edge == 1 && !rim)) return 0;
    for (i = s->start[a]; i < s->start[a + 1]; i++) {
        const uint32_t* t = &s->tri[s->list[i] * 3];
        S3dVec3 was[3], is[3], n0, n1;
        int gone = 0;
        for (k = 0; k < 3; k++) {
            uint32_t q = s->point[t[k]];
            was[k] = is[k] = s->p[q];
            if (q == a) { is[k] = s->p[b]; if (s3d_wedgeOf(s, a, b, t[k]) == 0xFFFFFFFFu) return 0; }
            if (q == b) gone = 1;
        }
        if (gone) continue;
        /* (two sides that would come to lie on each other: the body would be flat there) */
        for (k = 0; k < 3; k++) {
            uint32_t q = s->point[t[k]], r = s->point[t[(k + 1) % 3]];
            if (q == a) continue;
            if (r != a && s3d_isTriangle(s, b, q, r)) return 0;
            if (s3d_edgeTriangles(s, b, q) > 0 && !s3d_isTriangle(s, a, b, q)) return 0;
        }
        /* (a triangle that would turn over, or fold) */
        n0 = s3d_normalize(s3d_cross(s3d_sub(was[1], was[0]), s3d_sub(was[2], was[0])));
        n1 = s3d_cross(s3d_sub(is[1], is[0]), s3d_sub(is[2], is[0]));
        if (s3d_length(n1) < 1e-9f || s3d_dot(n0, s3d_normalize(n1)) < 0.25f) return 0;
    }
    for (i = s->start[a]; i < s->start[a + 1]; i++) {   /* (what is measured around here is no longer true) */
        const uint32_t* t = &s->tri[s->list[i] * 3];
        for (k = 0; k < 3; k++) s->touched[s->point[t[k]]] = 1;
    }
    for (;;) {
        /* one wedge after the other: all of its triangles at once */
        uint32_t from = 0xFFFFFFFFu, to = 0;
        for (i = s->start[a]; i < s->start[a + 1] && from == 0xFFFFFFFFu; i++)
            for (k = 0; k < 3; k++) if (s->point[s->tri[s->list[i] * 3 + k]] == a) { from = s->tri[s->list[i] * 3 + k]; break; }
        if (from == 0xFFFFFFFFu) break;
        to = s3d_wedgeOf(s, a, b, from);
        if (to == 0xFFFFFFFFu) to = b;
        for (i = s->start[a]; i < s->start[a + 1]; i++)
            for (k = 0; k < 3; k++) if (s->tri[s->list[i] * 3 + k] == from) s->tri[s->list[i] * 3 + k] = to;
    }
    for (k = 0; k < 10; k++) s->q[b][k] += s->q[a][k];
    return edge;
}

static uint32_t s3d_placeHash(const S3dMesh* m, s3d_size i, uint32_t mask) {
    S3dVec3 p = s3d_meshPos(m, i);
    uint32_t h[3], k;
    float f[3];
    f[0] = p.x + 0.0f; f[1] = p.y + 0.0f; f[2] = p.z + 0.0f;   /* (-0 is 0) */
    memcpy(h, f, sizeof h);
    k = (h[0] * 73856093u) ^ (h[1] * 19349663u) ^ (h[2] * 83492791u);
    return (k ^ (k >> 15)) & mask;
}

/* The mesh with about `keep` (0..1) of its triangles; what cannot go without breaking the shape stays. NULL: the memory. */
static S3dMesh* s3d_meshSimplify(const S3dMesh* m, float keep) {
    s3d_size n = m->posN / 3, i, target, candidates;
    S3dSimplify s;
    S3dCollapse* c = NULL;
    uint32_t *slots = NULL, *name = NULL, mask = 15;
    S3dMesh* out = NULL;
    S3dVec3 mid = s3d_scale(s3d_add(m->bmin, m->bmax), 0.5f), size = s3d_sub(m->bmax, m->bmin);
    float unit = s3d_max3f(size.x, size.y, size.z);
    int k, pass, ok;
    memset(&s, 0, sizeof s);
    s.triN = m->idxN / 3;
    target = (s3d_size)((float)s.triN * s3d_minf(1.0f, s3d_maxf(0.0f, keep)) + 0.5f);
    while ((s3d_size)mask + 1 < n * 2) mask = mask * 2 + 1;
    s.p = (S3dVec3*)S3D_MALLOC((n + 1) * sizeof(S3dVec3));
    s.point = (uint32_t*)S3D_MALLOC((n + 1) * sizeof(uint32_t));
    s.tri = (uint32_t*)S3D_MALLOC((s.triN * 3 + 1) * sizeof(uint32_t));
    s.list = (uint32_t*)S3D_MALLOC((s.triN * 3 + 1) * sizeof(uint32_t));
    s.start = (uint32_t*)S3D_MALLOC((n + 2) * sizeof(uint32_t));
    s.q = (float (*)[10])s3d_calloc(n + 1, 10 * sizeof(float));
    s.touched = (uint8_t*)S3D_MALLOC(n + 1);
    name = (uint32_t*)S3D_MALLOC((n + 1) * sizeof(uint32_t));
    slots = (uint32_t*)s3d_calloc((s3d_size)mask + 1, sizeof(uint32_t));
    c = (S3dCollapse*)S3D_MALLOC((s.triN * 6 + 1) * sizeof(S3dCollapse));
    ok = s.p && s.point && s.tri && s.list && s.start && s.q && s.touched && name && slots && c;
    if ((s3d_size)(size_t)((s.triN * 6 + 1) * sizeof *c) != (s.triN * 6 + 1) * sizeof *c) ok = 0;   /* (16 bit: qsort sorts at most 64 KB) */
    if (!ok) goto done;
    for (i = 0; i < n; i++) {
        uint32_t h = s3d_placeHash(m, i, mask);
        S3dVec3 p = s3d_meshPos(m, i);
        while (slots[h]) {
            S3dVec3 o = s3d_meshPos(m, slots[h] - 1);
            if (o.x == p.x && o.y == p.y && o.z == p.z) break;
            h = (h + 1) & mask;
        }
        if (!slots[h]) slots[h] = (uint32_t)i + 1;
        s.point[i] = slots[h] - 1;
        s.p[i] = unit > 0 ? s3d_scale(s3d_sub(p, mid), 1.0f / unit) : p;
    }
    for (i = 0; i < s.triN * 3; i++) { s.tri[i] = s3d_meshIdx(m, i); if (s.tri[i] >= n) { ok = 0; goto done; } }
    for (pass = 0; pass < 100; pass++) {
        s3d_size left = 0, gone = 0;
        /* the triangles that are left, and those of each point */
        for (i = 0; i < s.triN; i++) {
            uint32_t a = s.tri[i * 3], b = s.tri[i * 3 + 1], d = s.tri[i * 3 + 2];
            if (s.point[a] == s.point[b] || s.point[b] == s.point[d] || s.point[a] == s.point[d]) continue;
            s.tri[left * 3] = a; s.tri[left * 3 + 1] = b; s.tri[left * 3 + 2] = d;
            left++;
        }
        s.triN = left;
        if (s.triN <= target) break;
        for (i = 0; i <= n + 1; i++) s.start[i] = 0;
        for (i = 0; i < s.triN * 3; i++) s.start[s.point[s.tri[i]] + 1]++;
        for (i = 0; i < n; i++) s.start[i + 1] += s.start[i];
        for (i = 0; i < n; i++) name[i] = 0;
        for (i = 0; i < s.triN * 3; i++) { uint32_t p = s.point[s.tri[i]]; s.list[s.start[p] + name[p]++] = (uint32_t)(i / 3); }
        if (pass == 0)
            for (i = 0; i < s.triN; i++) {
                uint32_t v[3];
                S3dVec3 f;
                float area;
                for (k = 0; k < 3; k++) v[k] = s.point[s.tri[i * 3 + k]];
                f = s3d_cross(s3d_sub(s.p[v[1]], s.p[v[0]]), s3d_sub(s.p[v[2]], s.p[v[0]]));
                area = s3d_length(f);
                if (area < 1e-12f) continue;
                f = s3d_scale(f, 1.0f / area);
                for (k = 0; k < 3; k++) {
                    s3d_quadricAdd(s.q[v[k]], f, -s3d_dot(f, s.p[v[0]]), area);
                    if (s3d_edgeTriangles(&s, v[k], v[(k + 1) % 3]) == 1) {   /* the rim: a plane upright on it holds its line */
                        S3dVec3 e = s3d_sub(s.p[v[(k + 1) % 3]], s.p[v[k]]), r = s3d_normalize(s3d_cross(e, f));
                        float w = s3d_dot(e, e) * 4, d = -s3d_dot(r, s.p[v[k]]);
                        s3d_quadricAdd(s.q[v[k]], r, d, w); s3d_quadricAdd(s.q[v[(k + 1) % 3]], r, d, w);
                    }
                }
            }
        candidates = 0;
        for (i = 0; i < s.triN; i++)
            for (k = 0; k < 6; k++) {
                uint32_t a = s.point[s.tri[i * 3 + k % 3]], b = s.point[s.tri[i * 3 + (k + (k < 3 ? 1 : 2)) % 3]];
                S3dVec3 e = s3d_sub(s.p[a], s.p[b]);
                c[candidates].cost = s3d_maxf(0, s3d_quadricAt(s.q[a], s.p[b]) + s3d_quadricAt(s.q[b], s.p[b])) + 1e-7f * s3d_dot(e, e);   /* (all flat: the short ones first) */
                c[candidates].from = a; c[candidates].to = b;
                candidates++;
            }
        qsort(c, (size_t)candidates, sizeof *c, s3d_collapseOrder);
        S3D_ZERO(s.touched, n);
        /* the cheapest third of a pass at most: what is dearer may be cheaper than what a collapse made next to it */
        for (i = 0; i < candidates && i < candidates / 3 + 8 && s.triN - gone > target; i++)
            if (!s.touched[c[i].from] && !s.touched[c[i].to]) gone += (s3d_size)s3d_collapse(&s, c[i].from, c[i].to);
        if (gone == 0) {
            for (; i < candidates && gone == 0; i++) gone += (s3d_size)s3d_collapse(&s, c[i].from, c[i].to);
            if (gone == 0) break;
        }
    }
    out = s3d_meshNew();
    if (out == NULL) goto done;
    if (!S3D_GROW(out->idx, out->idxCap, s.triN * 3 + 1)) { ok = 0; goto done; }
    for (i = 0; i < n; i++) name[i] = 0;
    for (i = 0; i < s.triN * 3; i++) {
        uint32_t v = s.tri[i];
        if (name[v] == 0) {
            S3dVec3 p = s3d_meshPos(m, v);
            float tu, tv;
            s3d_meshUv(m, v, &tu, &tv);
            s3d_addVertex(out, p.x, p.y, p.z, tu, tv);
            name[v] = (uint32_t)(out->posN / 3);
        }
        out->idx[i] = name[v] - 1;
    }
    out->idxN = s.triN * 3;
    /* (the normals of the fine mesh: the light on the coarse one stays the same) */
    out->nrm = (float*)S3D_MALLOC((out->posN + 1) * sizeof(float));
    if (out->nrm != NULL) {
        out->nrmGiven = 1;
        for (i = 0; i < n; i++) if (name[i]) { S3dVec3 v = s3d_meshNrm(m, i); float* to = &out->nrm[(name[i] - 1) * 3]; to[0] = v.x; to[1] = v.y; to[2] = v.z; }
    }
    ok = s3d_meshFinish(out);
done:
    S3D_FREE(s.p); S3D_FREE(s.point); S3D_FREE(s.tri); S3D_FREE(s.list); S3D_FREE(s.start); S3D_FREE(s.q); S3D_FREE(s.touched);
    S3D_FREE(name); S3D_FREE(slots); S3D_FREE(c);
    if (!ok && out) { s3d_meshFree(out); out = NULL; }
    return out;
}

#endif /* FIRE_S3D_SIMPLIFY_H */
