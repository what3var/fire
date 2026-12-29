/* native/forge/util.c - the context, texts, lists, exceptions, the classes of characters, reading files (forge.h). */
#include "unicode.inc"

void fcBufPut(FcBuf* b, const char* s, size_t n) {
    if (b->len + n + 1 > b->cap) {
        size_t cap = b->cap ? b->cap * 2 : 256;
        while (cap < b->len + n + 1) cap *= 2;
        b->p = (char*)realloc(b->p, cap);
        if (!b->p) { fbOutOfMemory(); return; }
        b->cap = cap;
    }
    if (n) memcpy(b->p + b->len, s, n);
    b->len += n;
    b->p[b->len] = 0;
}
void fcBufStr(FcBuf* b, const char* s) { fcBufPut(b, s, strlen(s)); }
void fcBufChar(FcBuf* b, char c) { fcBufPut(b, &c, 1); }
/* What nearly every format of the generator is made of - text, %s, %d, %% - without vsnprintf (a fifth of its time); as vsnprintf: the length of the whole, what
 * fits written with a 0 behind it. -1: the format has more than that. */
static int fcFmtPlain(char* out, size_t cap, const char* fmt, va_list ap) {
    size_t n = 0;
    for (;;) {
        const char* s = fmt;
        char number[16];
        size_t k;
        while (*fmt && *fmt != '%') fmt++;
        k = (size_t)(fmt - s);
        if (k) { if (n + k < cap) memcpy(out + n, s, k); n += k; }
        if (!*fmt) break;
        if (fmt[1] == 's') { s = va_arg(ap, const char*); if (!s) s = "(null)"; k = strlen(s); }
        else if (fmt[1] == 'd') {
            int v = va_arg(ap, int);
            unsigned u = v < 0 ? 0u - (unsigned)v : (unsigned)v;
            char* p = number + sizeof number;
            do { *--p = (char)('0' + u % 10); u /= 10; } while (u);
            if (v < 0) *--p = '-';
            s = p; k = (size_t)(number + sizeof number - p);
        }
        else if (fmt[1] == '%') { s = "%"; k = 1; }
        else return -1;
        if (k) { if (n + k < cap) memcpy(out + n, s, k); n += k; }
        fmt += 2;
    }
    if (n < cap) out[n] = 0;
    return n > 0x7FFFFFFE ? -1 : (int)n;
}
void fcBufFmt(FcBuf* b, const char* fmt, ...) {
    char small[256];
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = fcFmtPlain(small, sizeof small, fmt, ap);
    va_end(ap);
    if (n < 0) {
        va_start(ap, fmt);
        n = vsnprintf(small, sizeof small, fmt, ap);
        va_end(ap);
    }
    if (n < 0) return;
    if ((size_t)n < sizeof small) { fcBufPut(b, small, (size_t)n); return; }
    {
        char* big = (char*)malloc((size_t)n + 1);
        if (!big) { fbOutOfMemory(); return; }
        va_start(ap, fmt);
        vsnprintf(big, (size_t)n + 1, fmt, ap);
        va_end(ap);
        fcBufPut(b, big, (size_t)n);
        free(big);
    }
}
void fcBufUnit(FcBuf* b, uint16_t c) {
    char t[3];
    if (c == 0) { t[0] = (char)0xC0; t[1] = (char)0x80; fcBufPut(b, t, 2); }
    else if (c < 0x80) fcBufChar(b, (char)c);
    else if (c < 0x800) { t[0] = (char)(0xC0 | (c >> 6)); t[1] = (char)(0x80 | (c & 0x3F)); fcBufPut(b, t, 2); }
    else { t[0] = (char)(0xE0 | (c >> 12)); t[1] = (char)(0x80 | ((c >> 6) & 0x3F)); t[2] = (char)(0x80 | (c & 0x3F)); fcBufPut(b, t, 3); }
}
void fcBufFree(FcBuf* b) { free(b->p); b->p = NULL; b->len = b->cap = 0; }

static void fcU16Room(FcU16* b, int n) {
    if (b->len + n + 1 > b->cap) {
        int cap = b->cap ? b->cap * 2 : 256;
        while (cap < b->len + n + 1) cap *= 2;
        b->p = (uint16_t*)realloc(b->p, (size_t)cap * sizeof(uint16_t));
        if (!b->p) { fbOutOfMemory(); return; }
        b->cap = cap;
    }
}
void fcU16Put(FcU16* b, const uint16_t* s, int n) {
    fcU16Room(b, n);
    if (n) memcpy(b->p + b->len, s, (size_t)n * sizeof(uint16_t));
    b->len += n;
    b->p[b->len] = 0;
}
void fcU16Unit(FcU16* b, uint16_t c) { fcU16Put(b, &c, 1); }
void fcU16Free(FcU16* b) { free(b->p); b->p = NULL; b->len = b->cap = 0; }

void fcCtxInit(FcCtx* c) {
    memset(c, 0, sizeof *c);
    c->symbols = fcListNew(c);
    c->diags = fcListNew(c);
    c->declared = fcListNew(c);
    c->customUnits = fcListNew(c);
}
void fcCtxFree(FcCtx* c) {
    fbMapFree(&c->customTable);
    fbMapFree(&c->declaredNamespaces);
    fbMapFree(&c->exceptionNames);
    fbMapFree(&c->unitWords);
    fcScratchFree(c->scratch);
    c->scratch = NULL;
    fcScratchFreeOwned(c->scratchOwned);
    c->scratchOwned = NULL;
    c->scratchOn = false;
    fbArenaFree(&c->arena);
}

/* ---- the scratch arena (FcCtx.scratch) ----
 * Blocks of at least 1 MB, every one a range of addresses the scratch knows (a sorted table: fcScratchHas is a binary search - a list or a dictionary
 * of the context's arena grows there even while the scratch is on). Emptied, the blocks of the standard size are used again (a few); the others go.
 * FORGE_ARENA_POISON=1: no block is used again - on POSIX each is given back to the system and made inaccessible (PROT_NONE: a pointer that escaped
 * faults where it is read), elsewhere filled with 0xA5; and fcScratchEscape reports what is stored into the context's memory from the scratch. */
#if !defined(_WIN32)
#include <sys/mman.h>
#endif
typedef struct FcScratchBlock { struct FcScratchBlock* next; char* base; size_t used, cap; } FcScratchBlock;
struct FcScratch {
    FcScratchBlock* head;    /* the block in use first */
    FcScratchBlock* spare;   /* emptied blocks of the standard size */
    int spareCount;
    uintptr_t* ranges;       /* [lo, hi) of the blocks in use and spare, sorted by lo */
    int rangeCount, rangeCap;
    int poison;
    struct FcScratch* nextOwned;   /* (fcScratchNewOwned: the other scratches the same context frees) */
};
#define FC_SCRATCH_BLOCK ((size_t)1 << 20)
#define FC_SCRATCH_SPARE 8
bool fcScratchPoison(void) {
    static int on = -1;
    if (on < 0) { const char* v = getenv("FORGE_ARENA_POISON"); on = v && *v && strcmp(v, "0") != 0; }
    return on != 0;
}
FcScratch* fcScratchNew(void) {
    FcScratch* s = (FcScratch*)calloc(1, sizeof *s);
    if (!s) { fbOutOfMemory(); return NULL; }
    s->poison = fcScratchPoison();
    return s;
}
static int fcScratchFind(const FcScratch* s, uintptr_t p) {   /* the index of the last range with lo <= p, or -1 */
    int lo = 0, hi = s->rangeCount - 1, at = -1;
    while (lo <= hi) { int m = (lo + hi) / 2; if (s->ranges[2 * m] <= p) { at = m; lo = m + 1; } else hi = m - 1; }
    return at;
}
void fcScratchFreeOwned(FcScratch* s) { while (s) { FcScratch* next = s->nextOwned; fcScratchFree(s); s = next; } }
FcScratch* fcScratchNewOwned(FcCtx* owner) { FcScratch* s = fcScratchNew(); s->nextOwned = owner->scratchOwned; owner->scratchOwned = s; return s; }
bool fcScratchHas(const FcScratch* s, const void* p) {
    int at;
    if (!s || !s->rangeCount) return false;
    at = fcScratchFind(s, (uintptr_t)p);
    return at >= 0 && (uintptr_t)p < s->ranges[2 * at + 1];
}
static void fcScratchRangeAdd(FcScratch* s, char* base, size_t cap) {
    int at = fcScratchFind(s, (uintptr_t)base) + 1;
    if (s->rangeCount == s->rangeCap) {
        int cap2 = s->rangeCap ? s->rangeCap * 2 : 64;
        uintptr_t* r = (uintptr_t*)realloc(s->ranges, sizeof(uintptr_t) * 2 * (size_t)cap2);
        if (!r) { fbOutOfMemory(); return; }
        s->ranges = r; s->rangeCap = cap2;
    }
    memmove(s->ranges + 2 * at + 2, s->ranges + 2 * at, sizeof(uintptr_t) * 2 * (size_t)(s->rangeCount - at));
    s->ranges[2 * at] = (uintptr_t)base; s->ranges[2 * at + 1] = (uintptr_t)base + cap;
    s->rangeCount++;
}
static void fcScratchRangeRemove(FcScratch* s, char* base) {
    int at = fcScratchFind(s, (uintptr_t)base);
    if (at < 0 || s->ranges[2 * at] != (uintptr_t)base) return;
    memmove(s->ranges + 2 * at, s->ranges + 2 * at + 2, sizeof(uintptr_t) * 2 * (size_t)(s->rangeCount - at - 1));
    s->rangeCount--;
}
static char* fcScratchMap(size_t cap) {
#if !defined(_WIN32)
    void* p = mmap(NULL, cap, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    return p == MAP_FAILED ? NULL : (char*)p;
#else
    return (char*)malloc(cap);
#endif
}
static void fcScratchUnmap(char* base, size_t cap) {
#if !defined(_WIN32)
    munmap(base, cap);
#else
    (void)cap; free(base);
#endif
}
static void fcScratchBlockGone(FcScratch* s, FcScratchBlock* b) {   /* (poison mode: the memory goes, the addresses stay taken and inaccessible) */
    fcScratchRangeRemove(s, b->base);
#if !defined(_WIN32)
    madvise(b->base, b->cap, MADV_DONTNEED);
    mprotect(b->base, b->cap, PROT_NONE);
#else
    memset(b->base, 0xA5, b->cap);
#endif
    free(b);
}
static void* fcScratchAlloc(FcScratch* s, size_t n) {
    FcScratchBlock* b = s->head;
    void* p;
    n = (n + 15u) & ~(size_t)15u;
    if (!b || b->used + n > b->cap) {
        if (n <= FC_SCRATCH_BLOCK && s->spare) { b = s->spare; s->spare = b->next; s->spareCount--; b->used = 0; }
        else {
            /* (poison mode: no block is used again - small ones, the addresses they take stay taken) */
            size_t cap = n <= FC_SCRATCH_BLOCK && !s->poison ? FC_SCRATCH_BLOCK : (n + 65535u) & ~(size_t)65535u;
            b = (FcScratchBlock*)malloc(sizeof *b);
            if (!b || !(b->base = fcScratchMap(cap))) { fbOutOfMemory(); return NULL; }
            b->cap = cap; b->used = 0;
            fcScratchRangeAdd(s, b->base, cap);
        }
        b->next = s->head;
        s->head = b;
    }
    p = b->base + b->used;
    b->used += n;
    memset(p, 0, n);
    return p;
}
void fcScratchReset(FcScratch* s) {
    FcScratchBlock* b = s->head;
    s->head = NULL;
    while (b) {
        FcScratchBlock* next = b->next;
        if (s->poison) fcScratchBlockGone(s, b);
        else if (b->cap == FC_SCRATCH_BLOCK && s->spareCount < FC_SCRATCH_SPARE) { b->next = s->spare; s->spare = b; s->spareCount++; }
        else { fcScratchRangeRemove(s, b->base); fcScratchUnmap(b->base, b->cap); free(b); }
        b = next;
    }
}
void fcScratchKeep(FcScratch* s) {
    /* (the blocks stay allocated and readable, but leave the scratch: what points into them - the message of an exception - stays valid) */
    FcScratchBlock* b = s->head;
    s->head = NULL;
    while (b) { FcScratchBlock* next = b->next; fcScratchRangeRemove(s, b->base); free(b); b = next; }
}
void fcScratchFree(FcScratch* s) {
    FcScratchBlock* b;
    if (!s) return;
    fcScratchReset(s);
    b = s->spare;
    while (b) { FcScratchBlock* next = b->next; fcScratchUnmap(b->base, b->cap); free(b); b = next; }
    free(s->ranges);
    free(s);
}
void* fcScratchAllocIn(FcScratch* s, size_t n) { return fcScratchAlloc(s, n); }
void* fcAllocBeside(FcCtx* c, const void* owner, size_t n) {
    if (c->scratchOn && fcScratchHas(c->scratch, owner)) return fcScratchAlloc(c->scratch, n);
    if (c->region && fcScratchHas(c->region, owner)) return fcScratchAlloc(c->region, n);
    if (c->scratchOn || c->region) return fbAlloc(&c->arena, n);
    return fcAlloc(c, n);
}
const char* fcStrBeside(FcCtx* c, const void* owner, const char* s) {
    size_t n;
    char* d;
    if (!s) return NULL;
    n = strlen(s);
    d = (char*)fcAllocBeside(c, owner, n + 1);
    memcpy(d, s, n + 1);
    return d;
}
int fcScratchPause(FcCtx* c, const void* owner) {
    int was = c->scratchOn ? 1 : 0;
    bool inScratch = was && fcScratchHas(c->scratch, owner);
    if (was && !inScratch) c->scratchOn = false;
    /* (a region: what is made for an owner outside it goes into the context's arena too) */
    if (c->region && !inScratch && !fcScratchHas(c->region, owner)) { c->regionPaused = c->region; c->region = NULL; was |= 2; }
    return was;
}
void fcScratchResume(FcCtx* c, int was) {
    c->scratchOn = (was & 1) != 0;
    if (was & 2) { c->region = c->regionPaused; c->regionPaused = NULL; }
}
void fcScratchEscape(FcCtx* c, const void* owner, const void* value, const char* what) {
    FcScratch* r = c->region ? c->region : c->regionPaused;
    if (r && value && fcScratchHas(r, value) && !fcScratchHas(r, owner) && !(c->scratch && fcScratchHas(c->scratch, owner))) {
        fprintf(stderr, "forge-c: FORGE_ARENA_POISON: %s of the context's memory (%p) gets a value of a region (%p)\n", what, owner, value);
        abort();
    }
    if (!c->scratch || !value || !fcScratchHas(c->scratch, value) || fcScratchHas(c->scratch, owner)) return;
    fprintf(stderr, "forge-c: FORGE_ARENA_POISON: %s of the context's memory (%p) gets a value of the scratch (%p)\n", what, owner, value);
    abort();
}

void* fcAlloc(FcCtx* c, size_t n) { return c->scratchOn ? fcScratchAlloc(c->scratch, n) : c->region ? fcScratchAlloc(c->region, n) : fbAlloc(&c->arena, n); }

/* ---- regions (FcCtx.region): a part of the work whose memory goes when it is done (the generation of one library module, one round of the program,
 * gen/staticlinkage.c) - what it makes with the scratch off is made in the region instead of the context's arena; a list or a dictionary of the arena
 * grows there, a cache of the arena (fcScratchPause) is filled there. FORGE_ARENA_POISON=1: the region's blocks are made inaccessible when it ends, and a
 * value of the region stored into a list or a dictionary of the arena is reported. One region at a time. */
FcScratch* fcRegionBegin(FcCtx* c) {
    if (c->region || c->regionPaused || c->scratchOn) return NULL;
    c->region = fcScratchNew();
    return c->region;
}
void fcRegionEnd(FcCtx* c, FcScratch* r, bool keep) {
    if (!r) return;
    if (c->region == r) c->region = NULL;
    if (c->regionPaused == r) c->regionPaused = NULL;
    if (keep) { r->nextOwned = c->scratchOwned; c->scratchOwned = r; }   /* (its blocks stay until the context goes) */
    else fcScratchFree(r);
}
bool fcRegionHas(const FcCtx* c, const void* p) { FcScratch* r = c->region ? c->region : c->regionPaused; return r && fcScratchHas(r, p); }
/* a scratch of fcScratchNewOwned given back before its context goes (a generator that is done) */
void fcScratchReleaseOwned(FcCtx* owner, FcScratch* s) {
    FcScratch** at;
    for (at = &owner->scratchOwned; *at; at = &(*at)->nextOwned) if (*at == s) { *at = s->nextOwned; s->nextOwned = NULL; fcScratchFree(s); return; }
}
const char* fcStrN(FcCtx* c, const char* s, size_t n) { char* d = (char*)fcAlloc(c, n + 1); if (n) memcpy(d, s, n); d[n] = 0; return d; }
const char* fcStr(FcCtx* c, const char* s) { return s ? fcStrN(c, s, strlen(s)) : NULL; }
const char* fcFmt(FcCtx* c, const char* fmt, ...) {
    char small[512];
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = fcFmtPlain(small, sizeof small, fmt, ap);
    va_end(ap);
    if (n < 0) {
        va_start(ap, fmt);
        n = vsnprintf(small, sizeof small, fmt, ap);
        va_end(ap);
    }
    if (n < 0) return "";
    if ((size_t)n < sizeof small) return fcStrN(c, small, (size_t)n);
    {
        char* d = (char*)fcAlloc(c, (size_t)n + 1);
        va_start(ap, fmt);
        vsnprintf(d, (size_t)n + 1, fmt, ap);
        va_end(ap);
        return d;
    }
}
const char* fcBufDone(FcCtx* c, FcBuf* b) {
    const char* s = fcStrN(c, b->p ? b->p : "", b->len);
    fcBufFree(b);
    return s;
}

FcList* fcListNew(FcCtx* c) { return (FcList*)fcAlloc(c, sizeof(FcList)); }
void fcListAdd(FcCtx* c, FcList* l, void* item) { fcListInsert(c, l, l->count, item); }
void fcListInsert(FcCtx* c, FcList* l, int at, void* item) {
    if (fcScratchPoison()) fcScratchEscape(c, l, item, "a list");
    if (l->count == l->cap) {
        int cap = l->cap ? l->cap * 2 : 4;
        void** items = (void**)fcAllocBeside(c, l, (size_t)cap * sizeof(void*));   /* (a list of the context's arena grows there) */
        if (l->count) memcpy(items, l->items, (size_t)l->count * sizeof(void*));
        l->items = items;
        l->cap = cap;
    }
    memmove(l->items + at + 1, l->items + at, (size_t)(l->count - at) * sizeof(void*));
    l->items[at] = item;
    l->count++;
}
void fcListRemoveAt(FcList* l, int at) {
    memmove(l->items + at, l->items + at + 1, (size_t)(l->count - at - 1) * sizeof(void*));
    l->count--;
}
FcList* fcListCopy(FcCtx* c, const FcList* l) {
    FcList* r = fcListNew(c);
    int i;
    if (!l) return r;
    for (i = 0; i < l->count; i++) fcListAdd(c, r, l->items[i]);
    return r;
}
bool fcListHasStr(const FcList* l, const char* s) {
    int i;
    if (!l) return false;
    for (i = 0; i < l->count; i++) if (strcmp((const char*)l->items[i], s) == 0) return true;
    return false;
}

/* ---- texts ---- */
const char* fc8FromU16(FcCtx* c, const uint16_t* u, int n) {
    FcBuf b = {0};
    int i;
    for (i = 0; i < n && u[i] != 0 && u[i] < 0x80; i++) { }
    if (i == n) {   /* (ASCII, nearly every text) */
        char* s = (char*)fcAlloc(c, (size_t)(n > 0 ? n : 0) + 1);
        for (i = 0; i < n; i++) s[i] = (char)u[i];
        return s;
    }
    fcBufPut(&b, "", 0);
    for (i = 0; i < n; i++) fcBufUnit(&b, u[i]);
    return fcBufDone(c, &b);
}
/* the next unit of an fc8 text */
static uint16_t fc8Next(const unsigned char** s) {
    const unsigned char* p = *s;
    uint16_t u;
    if (p[0] < 0x80) { u = p[0]; *s = p + 1; }
    else if ((p[0] & 0xE0) == 0xC0 && p[1]) { u = (uint16_t)(((p[0] & 0x1F) << 6) | (p[1] & 0x3F)); *s = p + 2; }
    else if ((p[0] & 0xF0) == 0xE0 && p[1] && p[2]) { u = (uint16_t)(((p[0] & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F)); *s = p + 3; }
    else { u = 0xFFFD; *s = p + 1; }
    return u;
}
int fcU16FromFc8(const char* s, FcU16* out) {
    const unsigned char* p = (const unsigned char*)s;
    int n = 0;
    while (*p) { fcU16Unit(out, fc8Next(&p)); n++; }
    return n;
}
int fc8Units(const char* s) {
    const unsigned char* p = (const unsigned char*)s;
    int n = 0;
    while (*p) { fc8Next(&p); n++; }
    return n;
}
static void fcPutCodePoint(FcBuf* out, uint32_t cp) {
    char t[4];
    if (cp < 0x80) fcBufChar(out, (char)cp);
    else if (cp < 0x800) { t[0] = (char)(0xC0 | (cp >> 6)); t[1] = (char)(0x80 | (cp & 0x3F)); fcBufPut(out, t, 2); }
    else if (cp < 0x10000) { t[0] = (char)(0xE0 | (cp >> 12)); t[1] = (char)(0x80 | ((cp >> 6) & 0x3F)); t[2] = (char)(0x80 | (cp & 0x3F)); fcBufPut(out, t, 3); }
    else { t[0] = (char)(0xF0 | (cp >> 18)); t[1] = (char)(0x80 | ((cp >> 12) & 0x3F)); t[2] = (char)(0x80 | ((cp >> 6) & 0x3F)); t[3] = (char)(0x80 | (cp & 0x3F)); fcBufPut(out, t, 4); }
}
void fcOut8(FcBuf* out, const char* s) {
    const unsigned char* p = (const unsigned char*)s;
    while (*p) {
        uint16_t u = fc8Next(&p);
        if (u >= 0xD800 && u <= 0xDBFF) {
            const unsigned char* q = p;
            uint16_t lo = *q ? fc8Next(&q) : 0;
            if (lo >= 0xDC00 && lo <= 0xDFFF) { fcPutCodePoint(out, 0x10000u + (((uint32_t)u - 0xD800u) << 10) + (lo - 0xDC00u)); p = q; continue; }
            fcPutCodePoint(out, 0xFFFD);
            continue;
        }
        if (u >= 0xDC00 && u <= 0xDFFF) { fcPutCodePoint(out, 0xFFFD); continue; }
        fcPutCodePoint(out, u);
    }
}
void fcEsc(FcBuf* out, const char* s) {
    const unsigned char* p = (const unsigned char*)s;
    fcBufChar(out, '"');
    while (*p) {
        uint16_t u = fc8Next(&p);
        if (u == '\\') fcBufStr(out, "\\\\");
        else if (u == '"') fcBufStr(out, "\\\"");
        else if (u >= 0x20 && u < 0x7F) fcBufChar(out, (char)u);
        else fcBufFmt(out, "\\u%04X", u);
    }
    fcBufChar(out, '"');
}
bool fcStartsWith(const char* s, const char* prefix) { return strncmp(s, prefix, strlen(prefix)) == 0; }
bool fcEndsWith(const char* s, const char* suffix) {
    size_t n = strlen(s), m = strlen(suffix);
    return n >= m && memcmp(s + n - m, suffix, m) == 0;
}

static bool fcInRanges(const uint16_t (*r)[2], int n, uint16_t c) {
    int lo = 0, hi = n - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (c < r[mid][0]) hi = mid - 1;
        else if (c > r[mid][1]) lo = mid + 1;
        else return true;
    }
    return false;
}
bool fcIsLetter(uint16_t c) {
    if (c < 0x80) return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    return fcInRanges(fcLetterRanges, (int)(sizeof fcLetterRanges / sizeof fcLetterRanges[0]), c);
}
bool fcIsDigit(uint16_t c) {
    if (c < 0x80) return c >= '0' && c <= '9';
    return fcInRanges(fcDigitRanges, (int)(sizeof fcDigitRanges / sizeof fcDigitRanges[0]), c);
}
bool fcIsLetterOrDigit(uint16_t c) { return fcIsLetter(c) || fcIsDigit(c); }
bool fcIsWhiteSpace(uint16_t c) {
    return c == ' ' || (c >= 0x09 && c <= 0x0D) || c == 0x85 || c == 0xA0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200A)
        || c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000;
}

void fcSeen(FcCtx* c, const char* path) { if (c->fileSeen) c->fileSeen(c, path); }
bool fcReadText(const char* path, FcU16* out) {
    size_t n = 0;
    uint8_t* b = fbReadFile(path, &n);
    if (!b) return false;
    fcDecodeText(b, n, out);
    free(b);
    return true;
}
/* the bytes of a text as File.ReadAllText decodes them */
void fcDecodeText(const uint8_t* b, size_t n, FcU16* out) {
    size_t i = 0;
    fcU16Put(out, NULL, 0);
    if (n >= 2 && ((b[0] == 0xFF && b[1] == 0xFE) || (b[0] == 0xFE && b[1] == 0xFF))) {
        bool le = b[0] == 0xFF;
        for (i = 2; i + 1 < n; i += 2) fcU16Unit(out, le ? (uint16_t)(b[i] | (b[i + 1] << 8)) : (uint16_t)((b[i] << 8) | b[i + 1]));
        return;
    }
    if (n >= 3 && b[0] == 0xEF && b[1] == 0xBB && b[2] == 0xBF) i = 3;
    while (i < n) {
        uint8_t c = b[i];
        uint32_t cp;
        int len, k;
        if (c < 0x80) {
            size_t end = i + 1, k2;
            uint16_t* to;
            while (end < n && end - i < 65536u && b[end] < 0x80) end++;
            fcU16Room(out, (int)(end - i));
            to = out->p + out->len;
            for (k2 = i; k2 < end; k2++) *to++ = b[k2];
            *to = 0;
            out->len += (int)(end - i);
            i = end;
            continue;
        }
        if ((c & 0xE0) == 0xC0 && c >= 0xC2) { len = 2; cp = c & 0x1F; }
        else if ((c & 0xF0) == 0xE0) { len = 3; cp = c & 0x0F; }
        else if ((c & 0xF8) == 0xF0 && c <= 0xF4) { len = 4; cp = c & 0x07; }
        else { fcU16Unit(out, 0xFFFD); i++; continue; }
        for (k = 1; k < len; k++) {
            if (i + (size_t)k >= n || (b[i + k] & 0xC0) != 0x80) break;
            cp = (cp << 6) | (b[i + k] & 0x3F);
        }
        if (k < len || (len == 3 && (cp < 0x800 || (cp >= 0xD800 && cp <= 0xDFFF))) || (len == 4 && (cp < 0x10000 || cp > 0x10FFFF))) {
            fcU16Unit(out, 0xFFFD);
            i += (size_t)(k > 1 ? k : 1);
            continue;
        }
        if (cp >= 0x10000) { cp -= 0x10000; fcU16Unit(out, (uint16_t)(0xD800 + (cp >> 10))); fcU16Unit(out, (uint16_t)(0xDC00 + (cp & 0x3FF))); }
        else fcU16Unit(out, (uint16_t)cp);
        i += (size_t)len;
    }
}

/* ---- exceptions ---- */
/* fcFatal: set by a process that must not end with a signal (forge serve) - an exception without a handler or the end of the memory ends it there, with a
 * message and an exit code; NULL: abort() as always (a core to look at) */
void (*fcFatal)(const char* what, const char* detail);
void fcRethrow(FcCtx* c) {
    if (!c->tryTop && fcFatal) fcFatal("an exception without a handler", c->err.message ? c->err.message : "?");
    if (!c->tryTop) { fprintf(stderr, "forge-c: an exception without a handler: %s\n", c->err.message ? c->err.message : "?"); abort(); }
    longjmp(c->tryTop->jb, 1);
}
void fcThrow(FcCtx* c, FcErrKind kind, int line, int column, const char* file, const char* message) {
    c->err.kind = kind;
    c->err.line = line;
    c->err.column = column;
    c->err.file = file;
    c->err.message = message;
    c->err.source = -1;
    c->err.list = NULL;
    fcRethrow(c);
}
