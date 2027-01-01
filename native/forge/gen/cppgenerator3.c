/* native/forge/gen/cppgenerator3.c - the generator, part 3: the flow state (Flow, Out, Region), the switches of the
 * program (UseExceptions, ...), the code of a chunk (GenerateChunkCore: the two passes, the prologue, the frame of a function with catch blocks),
 * `#line`, the regions of `try`, leaving scopes, the exits, `return` through `finally`, the landing sites, and Step around StepCore. */

/* ---- Flow ---- */
/* (the flow states of a chunk live in its scratch - FcCtx.scratch, emptied when the chunk is done -, even inside FG_PERM) */
static void* fgFlowAlloc(FgGen* g, size_t n) { return g->c->scratch ? fcScratchAllocIn(g->c->scratch, n) : fbAlloc(&g->flowArena, n); }
static FgFlow* fgFlowNew(FgGen* g) { return (FgFlow*)fgFlowAlloc(g, sizeof(FgFlow)); }
static void* fgFlowDup(FgGen* g, const void* p, size_t n) { void* q; if (!n) return NULL; q = fgFlowAlloc(g, n); memcpy(q, p, n); return q; }
static FgFlow* fgFlowClone(FgGen* g, const FgFlow* o) {
    FgFlow* f = (FgFlow*)fgFlowAlloc(g, sizeof(FgFlow));
    *f = *o;
    f->scopes = (FgScope*)fgFlowDup(g, o->scopes, sizeof(FgScope) * (size_t)o->scopeCount); f->scopeCap = o->scopeCount;
    f->handlers = (FgHEntry*)fgFlowDup(g, o->handlers, sizeof(FgHEntry) * (size_t)o->handlerCount); f->handlerCap = o->handlerCount;
    f->fins = (int*)fgFlowDup(g, o->fins, sizeof(int) * (size_t)o->finCount); f->finCap = o->finCount;
    return f;
}
static void fgFlowPushScope(FgGen* g, FgFlow* f, int id, int declared) {
    if (f->scopeCount == f->scopeCap) { int cap = f->scopeCap ? f->scopeCap * 2 : 4; FgScope* n = (FgScope*)fgFlowAlloc(g, sizeof(FgScope) * (size_t)cap); if (f->scopeCount) memcpy(n, f->scopes, sizeof(FgScope) * (size_t)f->scopeCount); f->scopes = n; f->scopeCap = cap; }
    f->scopes[f->scopeCount].id = id; f->scopes[f->scopeCount].declared = declared; f->scopeCount++;
}
static void fgFlowPushHandler(FgGen* g, FgFlow* f, FgRegion* r, bool finOnly) {
    if (f->handlerCount == f->handlerCap) { int cap = f->handlerCap ? f->handlerCap * 2 : 4; FgHEntry* n = (FgHEntry*)fgFlowAlloc(g, sizeof(FgHEntry) * (size_t)cap); if (f->handlerCount) memcpy(n, f->handlers, sizeof(FgHEntry) * (size_t)f->handlerCount); f->handlers = n; f->handlerCap = cap; }
    f->handlers[f->handlerCount].region = r; f->handlers[f->handlerCount].finOnly = finOnly; f->handlerCount++;
}
static void fgFlowPushFin(FgGen* g, FgFlow* f, int addr) {
    if (f->finCount == f->finCap) { int cap = f->finCap ? f->finCap * 2 : 4; int* n = (int*)fgFlowAlloc(g, sizeof(int) * (size_t)cap); if (f->finCount) memcpy(n, f->fins, sizeof(int) * (size_t)f->finCount); f->fins = n; f->finCap = cap; }
    f->fins[f->finCount++] = addr;
}
/* Forgets the types of the slots from `from` on. */
static void fgFlowClearTypes(FgFlow* f, int from) { if (from < 0) from = 0; if (from < 64) memset(&f->types[from], 0, sizeof(int) * (size_t)(64 - from)); }
static bool fgFlowSameShape(const FgFlow* a, const FgFlow* b) {
    int i;
    if (a->depth != b->depth || a->region != b->region || a->scopeCount != b->scopeCount || a->handlerCount != b->handlerCount || a->finCount != b->finCount) return false;
    for (i = 0; i < a->scopeCount; i++) if (a->scopes[i].id != b->scopes[i].id || a->scopes[i].declared != b->scopes[i].declared) return false;
    for (i = 0; i < a->handlerCount; i++) if (a->handlers[i].region != b->handlers[i].region || a->handlers[i].finOnly != b->handlers[i].finOnly) return false;
    for (i = 0; i < a->finCount; i++) if (a->fins[i] != b->fins[i]) return false;
    return true;
}
static bool fgFlowHasArray(const FgFlow* f, const char* v) { int i; for (i = 0; i < f->arrayCount; i++) if (streq0(f->arrays[i], v)) return true; return false; }

static FgOut* fgOutNew(FgGen* g) { FgOut* o = (FgOut*)fcAlloc(g->c, sizeof *o); o->dbgLv = INT32_MIN; o->exits = fcDictNew(g->c, FC_KEY_STR); fcBufStr(&o->code, ""); fcBufStr(&o->tail, ""); return o; }

/* ---- the switches of the program ---- */
static void UseExceptions(FgGen* g) {
    if (g->usesExceptions && g->usesGlobalOwn) return;
    g->usesExceptions = true;
    g->usesGlobalOwn = true;
    g->version++;
}
/* ---- the reserve for the OutOfMemoryException (docs/spec/STACKTRACE.md section 14) ---- */
/* The targets whose runtime has the check at the entry of every function and a crash handler (fire_rt.h FIRE_GUARDS): the reserve is thrown there. */
static bool fgHasGuards(FgGen* g) {
    int i;
    if (!streq0(g->target->platform, "windows") && !streq0(g->target->platform, "posix")) return false;
    for (i = 0; i < g->target->defineCount; i++) if (streq0(g->target->defines[i], "FIRE_NO_GUARDS") || fcStartsWith(g->target->defines[i], "FIRE_NO_GUARDS=")) return false;
    return true;
}
/* The bytes of the reserve of a small target: the setting, else the target's; 0: none - also without a catch block that would take the exception (the program
 * then ends as it always did, and nothing is generated for it). A library module does not know the catch blocks of its program. */
static int fgSmallReserve(FgGen* g) {
    int n = g->program->memoryReserve ? g->program->memoryReserve - 1 : g->target->memoryReserve;
    if (fgHasGuards(g) || !(g->usesOomCatch || Modular)) return 0;
    if (g->target->wordWidth == 16 && n > 32000) n = 32000;   /* (one block of the C library) */
    return n;
}
/* The safe points for the pending OutOfMemoryException besides the entry of a function: a loop's jump back, the end of a `try` block. With the guards (the PC)
 * only in a loop that allocates without entering a function (OomPollsLoop), and only where a catch block may take the exception: elsewhere nothing is generated. */
static bool fgOomPolls(FgGen* g) { return fgSmallReserve(g) > 0 || (fgHasGuards(g) && (g->usesOomCatch || Modular)); }
/* Does a catch block of the type (NULL, "": of any) take the OutOfMemoryException? */
static bool fgTakesOom(const char* type) { return !type || !*type || streq0(type, "Exception") || streq0(type, "OutOfMemoryException"); }
static void UseOomCatch(FgGen* g, const char* type) {
    if (g->usesOomCatch || !fgTakesOom(type)) return;
    g->usesOomCatch = true;
    g->version++;
}
static void NeedTimeObj(FgGen* g) { if (g->needsTimeObj) return; g->needsTimeObj = true; g->version++; }
static void UseGraphics(FgGen* g) {
    if (g->usesGraphics) return;
    g->usesGraphics = true;
    g->usesGlobalOwn = true;
    UseExceptions(g);
    g->version++;
}
static void UseWindows(FgGen* g) {
    if (g->usesWindows) return;
    UseGraphics(g);
    g->usesWindows = true;
    g->version++;
}
static void UseThreads(FgGen* g) {
    if (!g->target->supportsThreads) FG_NOTSUP("fire threads are not supported by the platform '%s'", g->target->platform);
    if (!g->usesThreads) { g->usesThreads = true; g->version++; }
    UseExceptions(g);
}
/* A write to a global of the main program or a static field from a fire thread is a section */
static const char* SectionFor(FgGen* g, const char* variable) { return g->usesThreads && (fcStartsWith(variable, "G") || fcStartsWith(variable, "SF")) ? "bool ss_ = sectionScopeEnter(true); " : ""; }
static const char* SectionEnd(FgGen* g, const char* variable) { return *SectionFor(g, variable) ? "sectionScopeExit(ss_); " : ""; }

/* A peephole on the text of a function: `sN = X; sN = fM(sN);` (the argument slot loaded and the call right after it, on one line or on two) is `sN = fM(X);`.
 * X is a plain expression (a name, `Undef()`, a cast number, a parenthesised value: no operator, no string) that does not use sN, and the call has the one argument, so
 * the order of evaluation and what is owned are the same; the C compiler folds it at -O2, the text is shorter and -O0 (debug builds) does one store less. */
static bool fgPeepSimple(const char* a, const char* b) {
    const char* q;
    for (q = a; q < b; q++) if (!(isalnum((unsigned char)*q) || *q == '_' || *q == '(' || *q == ')' || *q == ' ')) return false;
    return b > a;
}
static bool fgPeepUses(const char* a, const char* b, const char* v, size_t n) {
    const char* q;
    for (q = a; q + n <= b; q++)
        if (memcmp(q, v, n) == 0 && !(q > a && (isalnum((unsigned char)q[-1]) || q[-1] == '_')) && !(q + n < b && (isalnum((unsigned char)q[n]) || q[n] == '_'))) return true;
    return false;
}
static void FgPeepholeCalls(FgGen* g, FcBuf* code) {
    FcBuf out = {0};
    const char* s = code->p;
    size_t n = code->len, i = 0, last = 0;
    if (!s || n == 0) return;
    fcBufStr(&out, "");
    while (i < n) {
        /* (a statement of the form `sN = X;` or `sN_n = X;` that begins after a blank or a line start) */
        if (s[i] == 's' && i + 1 < n && isdigit((unsigned char)s[i + 1]) && (i == 0 || s[i - 1] == ' ' || s[i - 1] == '\n')) {
            size_t v0 = i, v1 = i + 1, x0, x1, c0, c1, k;
            size_t vn;
            while (v1 < n && isdigit((unsigned char)s[v1])) v1++;
            if (v1 + 1 < n && s[v1] == '_' && s[v1 + 1] == 'n') v1 += 2;
            vn = v1 - v0;
            if (v1 + 3 < n && s[v1] == ' ' && s[v1 + 1] == '=' && s[v1 + 2] == ' ') {
                x0 = v1 + 3; x1 = x0;
                while (x1 < n && s[x1] != ';' && s[x1] != '\n') x1++;
                if (x1 < n && s[x1] == ';' && fgPeepSimple(s + x0, s + x1) && !fgPeepUses(s + x0, s + x1, s + v0, vn)) {
                    k = x1 + 1;
                    if (k < n && s[k] == ' ') k++;
                    else if (k < n && s[k] == '\n') { k++; while (k < n && s[k] == ' ') k++; }
                    else k = n;
                    if (k + vn + 3 < n && memcmp(s + k, s + v0, vn) == 0 && s[k + vn] == ' ' && s[k + vn + 1] == '=' && s[k + vn + 2] == ' ' && s[k + vn + 3] == 'f') {
                        c0 = k + vn + 3; c1 = c0 + 1;
                        while (c1 < n && isdigit((unsigned char)s[c1])) c1++;
                        if (c1 > c0 + 1) {
                            if (c1 + 1 < n && s[c1] == '_' && s[c1 + 1] == 'c') c1 += 2;
                            if (c1 + vn + 3 <= n && s[c1] == '(' && memcmp(s + c1 + 1, s + v0, vn) == 0 && s[c1 + 1 + vn] == ')' && s[c1 + 2 + vn] == ';') {
                                /* the one statement `sN = fM(X);` */
                                fcBufPut(&out, s + last, v1 + 3 - last);   /* (up to and with `sN = `) */
                                fcBufPut(&out, s + c0, c1 - c0);
                                fcBufStr(&out, "(");
                                fcBufPut(&out, s + x0, x1 - x0);
                                fcBufStr(&out, ");");
                                i = last = c1 + vn + 3;
                                continue;
                            }
                        }
                    }
                }
            }
        }
        i++;
    }
    (void)g;
    if (last == 0) { fcBufFree(&out); return; }
    fcBufPut(&out, s + last, n - last);
    fcBufFree(code);
    *code = out;
}

/* (not in a debug build - the debugger reads the globals by address - nor where the main program is not the program's: a library, a plugin) */
static bool PromotableGlobals(FgGen* g) { return !DebugBuild && !LibraryRole && g->main != NULL && g->cur == g->main; }
/* A function other than the main program writes (or takes the address of) a global: the main program's reads of it are no longer safe without a count of their own. */
static void NoteGlobalWrite(FgGen* g, int slot) {
    if (g->cur != g->main && fgISetAdd(g->c, g->writtenGlobals, slot)) g->version++;
}
static const char* GlobalVar(FgGen* g, int slot, FcDict* locals) {
    FgFunc* f = g->cur;
    /* (a library: the slots of a fire body of its own are its thread's variables - only a slot of the program's globals is not possible) */
    if (LibraryRole && (f->kind != FK_FireBody || slot < f->globalSlotCount)) FG_NOTSUP("the library module '%s' uses a global variable of the program", g->self->name);
    if (f->kind != FK_FireBody || slot < f->globalSlotCount) {
        /* A global that only the main program uses is a variable of fire_main (a C variable the C compiler can keep in a register, a scalar when its type is a
         * number, a typed array cached like a local's): the slots some other function (a method, a lambda, a `fire` body) touches are decided by the rounds of
         * the fixpoint - the main program is generated first, the others add to sharedGlobals, and the next round has it right (never back: the set only grows). */
        if (f->kind == FK_Main && PromotableGlobals(g) && !fgISetHas(g->c, g->sharedGlobals, slot)) {
            const char* name = fcFmt(g->c, "BG%d", slot);
            fcSetAdd(locals, name);
            fgISetAdd(g->c, g->promotedGlobals, slot);
            return name;
        }
        if (f->kind != FK_Main && fgISetAdd(g->c, g->sharedGlobals, slot)) g->version++;
        fgISetAdd(g->c, g->globals, slot);
        return fcFmt(g->c, "G%d", slot);
    }
    fgISetAdd(g->c, f->threadVars, slot);
    fcSetAdd(locals, fcFmt(g->c, "T%d", slot));
    return fcFmt(g->c, "T%d", slot);
}
static FgOut* OutOf(FgFunc* f, FgRegion* region) { return region ? region->out : f->root; }
/* The innermost region (starting at `from`) that contains the address; NULL: the function. */
static FgRegion* RegionAt(FgRegion* from, int addr) {
    FgRegion* r;
    for (r = from; r; r = r->outer) if (r->start <= addr && addr < r->end) return r;
    return NULL;
}
static int fgRegionDepthBase(const FgRegion* r) { return r->reg->depth; }
static int fgRegionScopeBase(const FgRegion* r) { return r->reg->scopeCount; }
/* The name of an operand stack slot in the code of `region`. */
static const char* SlotName(FgGen* g, FgRegion* region, int k) {
    static char names[256][8];
    static bool made = false;
    FgRegion* r;
    for (r = region; r; r = r->outer)
        if (k >= fgRegionDepthBase(r)) {
            void* v;
            if (!fgIMapTry(r->slotNames, k, &v)) { v = (void*)fcFmt(g->c, "c%d_%d", r->template_, k); fgIMapPut(g->c, r->slotNames, k, v); }
            return (const char*)v;
        }
    if (k >= 0 && k < 256) {
        if (!made) { int i; for (i = 0; i < 256; i++) snprintf(names[i], sizeof names[i], "s%d", i); made = true; }
        return names[k];
    }
    return fcFmt(g->c, "s%d", k);
}
static int ExcTypeId(FgGen* g, const char* typeName) {
    int i;
    if (!typeName) return -1;
    for (i = 0; i < g->excTypes->count; i++) if (streq0((const char*)g->excTypes->items[i], typeName)) return i;
    fcListAdd(g->c, g->excTypes, (void*)typeName);
    return g->excTypes->count - 1;
}
static bool IsTempId(int id) { return id >= TempBase || id == -11 || id == -12; }
static int TempOf(int scopeId) { return scopeId >= 0 ? scopeId + TempBase : scopeId - 10; }
static int HomeOf(int tempId) { return tempId >= TempBase ? tempId - TempBase : tempId + 10; }
static const char* ListName(FgGen* g, int scopeId) {
    if (IsTempId(scopeId)) return fcFmt(g->c, "T%s", ListName(g, HomeOf(scopeId)));
    return scopeId == FunctionScope ? "OP" : scopeId == GlobalScope ? "OG" : fcFmt(g->c, "O%d", scopeId);
}
/* The lists of the running call's scopes and their statement temporaries (what the caller owns, for `try x.Take...`). */
static FcList* CallLists(FgGen* g, FgFunc* f, FgFlow* st) {
    FcList* l = fcListNew(g->c);
    int i;
    for (i = 0; i < st->scopeCount; i++) {
        int t = TempOf(st->scopes[i].id), id = st->scopes[i].id;
        if (fgISetHas(g->c, f->needsList, t)) fcListAdd(g->c, l, (void*)fcFmt(g->c, "&%s", ListName(g, t)));
        if (fgISetHas(g->c, f->needsList, id)) fcListAdd(g->c, l, (void*)fcFmt(g->c, "&%s", ListName(g, id)));
    }
    return l;
}
/* an emitter: Action<string> */
typedef struct FgEmit { void (*fn)(struct FgEmit* e, const char* text); FcBuf* buf; const char* indent; bool cold; } FgEmit;   /* (cold: the way out of something that unwinds) */
static void fgEmitLine(FgEmit* e, const char* text) { if (e->buf) { fcBufStr(e->buf, e->indent ? e->indent : ""); fcBufStr(e->buf, text); fcBufChar(e->buf, '\n'); } }
static FgEmit fgEmitTo(FcBuf* buf, const char* indent) { FgEmit e; e.fn = fgEmitLine; e.buf = buf; e.indent = indent; e.cold = false; return e; }
/* (every emitter copies the line: the text lives in the chunk's scratch, FG_TMP) */
#define EMIT(e, ...) (e)->fn((e), fcFmt(FG_TMP, __VA_ARGS__))
#define EMITS(e, text) (e)->fn((e), (text))
/* Leaving a scope: its temporaries first (they are the youngest), then the scope's own list. (On the way out of an exception the size counts: one call.) */
static void EmitLeave(FgGen* g, FgFunc* f, int scopeId, FgEmit* emit) {
    if (emit->cold) {
        bool temps = fgISetHas(g->c, f->needsList, TempOf(scopeId)), own = fgISetHas(g->c, f->needsList, scopeId);
        if (temps && own) EMIT(emit, "leaveBoth(&%s, &%s);", ListName(g, TempOf(scopeId)), ListName(g, scopeId));
        else if (temps || own) EMIT(emit, "leaveCold(&%s);", ListName(g, temps ? TempOf(scopeId) : scopeId));
        return;
    }
    if (fgISetHas(g->c, f->needsList, TempOf(scopeId))) EMIT(emit, "leaveT(&%s);", ListName(g, TempOf(scopeId)));
    if (fgISetHas(g->c, f->needsList, scopeId)) EMIT(emit, "leave(&%s);", ListName(g, scopeId));
}

static void GenerateChunkCore(FgGen* g, FgFunc* f);
/* (gen/debug.c) */
static FgFuncDebug* DebugBegin(FgGen* g, FgFunc* f, FgCode code, FgFlow** entry);
static void DebugBeforeInstruction(FgGen* g, FgFunc* f, FgFuncDebug* d, FcChunk* chunk, FgInstr* ins, int i, FgFlow* st, FgOut* o, bool isTarget, FcDict* locals);
static void DebugAfterInstruction(FgGen* g, FgFunc* f, FgInstr* ins, FgFlow* st, FgOut* o);
static const char* DebugPrologue(FgGen* g, FgFunc* f, FgFuncDebug* d);
static const char* DebugTables(FgGen* g, FgFunc* f, FgFuncDebug* d);
static const char* DebugWrapper(FgGen* g, FgFunc* f, const char* call);
static const char* DebugCatchWrapper(FgGen* g, FgFunc* f, const char* catchName);
/* (gen/trace.c) */
static FcList* TraceFilesOf(FgGen* g, FgFunc* f, FcChunk* chunk, FgCode code);
static void TraceBeforeInstruction(FgGen* g, FgFunc* f, FcChunk* chunk, FgInstr* ins, int i, FgOut* o, bool isTarget, FcList* files);
static const char* TraceTable(FgGen* g, FgFunc* f, FcList* files);
static void TraceStripLines(FcBuf* code);
static bool TraceCannotThrow(FgGen* g, FgFunc* f, const char* code);
static bool TraceRare(FgGen* g, FgFunc* f, const char* head, FcBuf* code, FcBuf* tail, bool* framed);
static void TraceNoteFrameless(FgGen* g, FgFunc* f, bool frameless);
static void RecursionEnd(FgGen* g, FgFunc* f, FcBuf* code);
static const char* TraceReturns(FgGen* g, const char* code, const char* leave, const char* retType);
static void PointerArgsTo(const char* code, FcBuf* out);
static const char* TraceStartAt(FgGen* g, FcChunk* chunk, FgInstr* ins);
static const char* CTypeOf(int type);
/* (gen/stats.c) */
static FgFuncStat* StatOf(FgGen* g, FgFunc* f, int valueLocals, int cLocals);
/* Runs `fn` on the scratch of the context (FcCtx.scratch): the fixpoint generates every chunk again in each round - what the generation allocates
 * lives in the scratch, emptied when `fn` is done; only what later chunks and rounds read is made in the context's arena (FG_PERM). An exception leaves
 * the scratch's blocks allocated (its message may be there). */
static void fgOnScratch(FgGen* g, void (*fn)(FgGen* g, void* arg), void* arg) {
    if (!g->c->scratch) g->c->scratch = fcScratchNew();
    g->c->scratchOn = true;
    g->permDepth = 0;
    FC_TRY(g->c) { fn(g, arg); }
    FC_CATCH(g->c) { g->c->scratchOn = false; g->permDepth = 0; fcScratchKeep(g->c->scratch); fcRethrow(g->c); }
    FC_END_TRY;
    g->c->scratchOn = false;
    g->permDepth = 0;
    fcScratchReset(g->c->scratch);
}
static void GenerateChunkOn(FgGen* g, void* f) { GenerateChunkCore(g, (FgFunc*)f); }
static void GenerateChunk(FgGen* g, FgFunc* f) {
    const char* owner;
    if (f->external) return;   /* (a member of another module: that module generates it) */
    /* (a library: what this function makes and calls counts for its class - the program follows only the classes it reaches, CollectNeeds MadeBy) */
    owner = g->demandOwner;
    g->demandOwner = LibraryRole ? DemandOwnerOf(f->chunk) : NULL;
    FC_TRY(g->c) { fgOnScratch(g, GenerateChunkOn, f); }
    FC_CATCH(g->c) { g->demandOwner = owner; fcRethrow(g->c); }
    FC_END_TRY;
    g->demandOwner = owner;
}

static FgStep StepFn(FgGen* g, FgFunc* f, FcChunk* chunk, FgInstr* ins, FgFlow* st, FcBuf* sb, FcDict* locals);
/* (gen/resumed.c) */
#define StubBase 100000   /* (the number of the first stub; the exits are below it) */
static void StubsText(FgOut* o, FcBuf* out, bool take);
static bool StubEndAt(const char* s, const char* end);
static void StubsNoCut(FgOut* o, const char** ls, int n, bool* cut, const int* labelDef, int maxLabel);
static void StubsOfPart(FgFunc* f, const char* from, const char* to, FcBuf* out);
static void Landing(FgGen* g, FgFunc* f, FgRegion* r, FcDict* locals);
static void LeaveCatchScope(FgGen* g, FgFunc* f, FgRegion* r, FcDict* locals, FgEmit* e);
static const char* CatchName(FgGen* g, FgFunc* f, FgRegion* region) { return fcFmt(g->c, "C_%s_%d", f->name, region->template_); }

/* ---- the two passes over a chunk ---- */
typedef struct FgWork { int* items; int count, cap; } FgWork;
static void fgWorkPush(FgGen* g, FgWork* w, int v) {
    if (w->count == w->cap) { int cap = w->cap ? w->cap * 2 : 64; int* n = (int*)fgFlowAlloc(g, sizeof(int) * (size_t)cap); if (w->count) memcpy(n, w->items, sizeof(int) * (size_t)w->count); w->items = n; w->cap = cap; }
    w->items[w->count++] = v;
}
typedef struct FgPropagate { FgGen* g; FgFunc* f; FgFlow** entry; FgWork* work; FcDict* finAddrs; const char* name; } FgPropagate;
static void Propagate(FgPropagate* p, int addr, FgFlow* state, int from, bool owned) {
    FgGen* g = p->g;
    FgFlow* existing;
    int target, k;
    bool typesChanged = false;
    if (addr < 0 || addr >= p->f->indexOfLen || p->f->indexOf[addr] == 0) FG_NOTSUP("jump to %d inside an instruction (%s)", addr, p->name);
    target = p->f->indexOf[addr] - 1;
    if (fgISetHas(g->c, p->finAddrs, addr)) { state = fgFlowClone(g, state); fgFlowPushFin(g, state, addr); owned = true; }
    if (!p->entry[target]) { p->entry[target] = owned ? state : fgFlowClone(g, state); fgWorkPush(g, p->work, target); return; }
    existing = p->entry[target];
    if (!fgFlowSameShape(existing, state)) FG_NOTSUP("inconsistent stack/scope state at %d (%s), reached from %d", addr, p->name, from);
    if ((existing->refs | state->refs) != existing->refs) { existing->refs |= state->refs; fgWorkPush(g, p->work, target); }
    if ((existing->tempsDirty | state->tempsDirty) != existing->tempsDirty) { existing->tempsDirty |= state->tempsDirty; fgWorkPush(g, p->work, target); }
    if ((existing->borrowed | state->borrowed) != existing->borrowed) { existing->borrowed |= state->borrowed; fgWorkPush(g, p->work, target); }
    if (existing->selfAlive && !state->selfAlive) { existing->selfAlive = false; fgWorkPush(g, p->work, target); }
    if (existing->arrayCount > 0) {
        bool except = false;
        for (k = 0; k < existing->arrayCount; k++) if (!fgFlowHasArray(state, existing->arrays[k])) except = true;
        if (except) {
            const char** kept = (const char**)fgFlowAlloc(g, sizeof(char*) * (size_t)(existing->arrayCount + 1));
            int n = 0, m;
            for (k = 0; k < existing->arrayCount; k++) {
                bool dup = false;
                if (!fgFlowHasArray(state, existing->arrays[k])) continue;
                for (m = 0; m < n; m++) if (streq0(kept[m], existing->arrays[k])) dup = true;
                if (!dup) kept[n++] = existing->arrays[k];
            }
            existing->arrays = kept; existing->arrayCount = n;
            fgWorkPush(g, p->work, target);
        }
    }
    if ((existing->scalar & state->scalar) != existing->scalar) { existing->scalar &= state->scalar; fgWorkPush(g, p->work, target); }
    for (k = 0; k < 64; k++) {
        int joined = JoinTypes(existing->types[k], state->types[k]);
        if (joined != existing->types[k]) { existing->types[k] = joined; typesChanged = true; }
    }
    if (existing->topConst != state->topConst && existing->topConst != 0) { existing->topConst = 0; typesChanged = true; }
    for (k = 0; k < 64; k++) if (existing->lam[k] != 0 && existing->lam[k] != state->lam[k]) { existing->lam[k] = 0; typesChanged = true; }
    if (existing->topPlain && !state->topPlain) { existing->topPlain = false; typesChanged = true; }
    if (typesChanged) fgWorkPush(g, p->work, target);
}

static FcList* fgSortedLocals(FgGen* g, FcDict* locals) { return fgSortedKeys(FG_TMP, locals, true); }   /* (a list of the chunk's time) */
typedef struct FgMember { const char* decl; const char* name; const char* init; } FgMember;
static void fgMemberAdd(FgGen* g, FcList* members, const char* type, const char* name, const char* init) {
    FgMember* m = (FgMember*)fcAlloc(g->c, sizeof *m);
    m->decl = fcFmt(g->c, "%s %s", type, name); m->name = name; m->init = init;
    fcListAdd(g->c, members, m);
}
/* The lists of a block are made where the block starts (`O = scopeList(poolMark())`, its temporaries' list with it), not with the others at the start of the
 * function: a block that does not run - the rare way of an `if` in a small method - costs no stores. Every way out of a block leaves its lists (ExitScope,
 * break, continue, return), so they are empty when the block starts again; not in a debug build, not where exception handlers leave scopes of their own
 * (a function with try/catch), not when optimised for size. */
static bool LazyScopeLists(FgGen* g, FgFunc* f, int at) {
    int i;
    if (DebugBuild || f->chunk->handlers->count > 0 || g->program->optimize == 1 || at < 0 || at >= f->chunk->len) return false;
    /* (not in a loop: there the block starts every round, and a whole new list costs more than its mark) */
    for (i = 0; i + 1 < f->backJumps->count; i += 2)
        if ((int)(intptr_t)f->backJumps->items[i] <= at && at <= (int)(intptr_t)f->backJumps->items[i + 1]) return false;
    return true;
}
/* The kind of a scope list: 'f' nothing of it goes into the pool, 'p' from the mark of the pool on, 'z' the whole pool */
static char ListKind(FgFunc* f, int i) { return IsTempId(i) ? 'f' : i < 0 ? 'p' : i >= f->chunk->len ? 'f' : 'z'; }
static const char* ListInit(FgFunc* f, int i) {
    char kind = ListKind(f, i);
    return kind == 'f' ? "scopeList(0xFFFFFFFFu)" : kind == 'p' ? "scopeList(poolMark())" : "scopeList(0)";
}
static int fgCmpRegion(const void* a, const void* b) { const FgRegion* x = *(const FgRegion* const*)a; const FgRegion* y = *(const FgRegion* const*)b; return x->template_ - y->template_; }
static FcList* fgRegionsSorted(FgGen* g, FgFunc* f) {
    FcList* l = fcListNew(g->c);
    FC_DICT_EACH(f->regions, e) fcListAdd(g->c, l, e->value);
    if (l->count > 1) qsort(l->items, (size_t)l->count, sizeof(void*), fgCmpRegion);
    return l;
}
/* the identifiers of a text (Regex `\b[A-Za-z_][A-Za-z0-9_]*\b`) as a set */
static FcDict* fgIdentifiers(FgGen* g, const char* text) {
    FcDict* set = fcDictNew(g->c, FC_KEY_STR);
    const char* p = text;
    while (*p) {
        if ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') || *p == '_') {
            const char* s = p;
            bool boundary = s == text || !((s[-1] >= 'A' && s[-1] <= 'Z') || (s[-1] >= 'a' && s[-1] <= 'z') || (s[-1] >= '0' && s[-1] <= '9') || s[-1] == '_' || (unsigned char)s[-1] >= 0x80);
            while ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '_') p++;
            if (boundary && !((unsigned char)*p >= 0x80)) {
                char name[64];
                size_t n = (size_t)(p - s);
                if (n < sizeof name) { memcpy(name, s, n); name[n] = 0; if (fcDictHas(set, name)) continue; }   /* (most of them: no copy) */
                fcSetAdd(set, fcStrN(g->c, s, n));
            }
        } else p++;
    }
    return set;
}

static const char* fgSuffixInFrame(void* ctx, const char* p) { return fcDictHas((FcDict*)ctx, p) ? "_in" : ""; }
static const char* fgLastLine(FgGen* g, const char* text) {
    const char* t = fgTrim(g->c, text);
    const char* nl = strrchr(t, '\n');
    return fgTrim(g->c, nl ? nl + 1 : t);
}

static const char* PointerFunction(FgGen* g, const char* name, const char* code, const char* signature);

/* ---- Parts of a large function (Teilfunktionen) ---- */
/* A function whose code is large and has no loop (no jump back) gets its body cut into parts: each part a function of its own (`fN_part3(FR)`) that the
 * function calls in its place; the variables live in the frame (a struct, as in a function with catch blocks), each part returns 0 or the unwind label it
 * leaves to (k + 1 for `Uk`), the function jumps there. The code is the same code - only where it is. A C compiler optimizes many small functions much
 * faster than one huge one (gcc -O2: the constructor of an fxml form of spark, 316 KB of C, took 56 s alone; MSVC /O2 worse). Cut only between two
 * statements at the outermost level of the body, before a `#line`, where no label is jumped over (a jump stays in its part); a statement with `return`
 * stays in the function. NATIVE_BACKEND.md "Teilfunktionen". */
#define PartMinBytes (32 * 1024)   /* (a body this large or larger: in parts; FIRE_PART_KB) */
#define PartBytes (12 * 1024)      /* (the size of a part) */
typedef struct FgPart { const char* code; int* exits; int exitCount, exitCap; } FgPart;
static int fgPartsMinBytes(void) {
    static int v = -1;
    if (v < 0) { const char* e = getenv("FIRE_PART_KB"); v = e && *e ? atoi(e) * 1024 : PartMinBytes; }
    return v;
}
/* (one line of the body: its depth of braces at its end; `in` the state of a block comment) */
static int fgPartDepth(const char* p, const char* end, int depth, bool* in) {
    const char* q = p;
    while (q < end && (*q == ' ' || *q == '\t')) q++;
    if (!*in && q < end && *q == '#') return depth;
    for (; q < end; q++) {
        if (*in) { if (q[0] == '*' && q + 1 < end && q[1] == '/') { *in = false; q++; } continue; }
        if (*q == '"' || *q == '\'') { char c = *q; for (q++; q < end && *q != c; q++) if (*q == '\\') q++; continue; }
        if (q[0] == '/' && q + 1 < end && q[1] == '/') break;
        if (q[0] == '/' && q + 1 < end && q[1] == '*') { *in = true; q++; continue; }
        if (*q == '{') depth++;
        else if (*q == '}') depth--;
    }
    return depth;
}
static bool fgPartIdAt(const char* s, const char* p, const char* word) {
    size_t n = strlen(word);
    if (strncmp(p, word, n) != 0) return false;
    if (p > s && (isalnum((unsigned char)p[-1]) || p[-1] == '_')) return false;
    return !(isalnum((unsigned char)p[n]) || p[n] == '_');
}
/* (a line that starts with a declaration: two names in a row, `T x` or `T* x`, the first no keyword) */
static bool fgPartDeclares(const char* s, const char* e) {
    static const char* const words[] = { "return", "goto", "if", "else", "case", "default", "switch", "do", "while", "for", "break", "continue" };
    const char* a = s;
    const char* b;
    size_t k;
    if (s >= e || !(isalpha((unsigned char)*s) || *s == '_')) return false;
    while (a < e && (isalnum((unsigned char)*a) || *a == '_')) a++;
    for (k = 0; k < sizeof words / sizeof words[0]; k++) if (strlen(words[k]) == (size_t)(a - s) && strncmp(words[k], s, (size_t)(a - s)) == 0) return false;
    b = a;
    while (b < e && (*b == ' ' || *b == '*')) b++;
    return b > a && b < e && (isalpha((unsigned char)*b) || *b == '_');
}
/* The parts of the body of f (NULL: it stays whole); the body gets the calls in their place. */
static FcList* SplitParts(FgGen* g, FgFunc* f) {
    const char* code;
    const char* p;
    int n = 0, i, k, cap = 0, depth = 0;
    const char** ls = NULL;   /* (the lines: start, and the end at ls[i + 1]) */
    int* labelDef;            /* (per label number: the line it is on, -1) */
    int* labelLo;
    int* labelHi;
    int maxLabel = -1;
    bool in = false, ok = true;
    bool* cut;                /* (a cut is allowed before line i) */
    bool* barrier;            /* (line i stays in the function) */
    FcList* parts;
    FcBuf out = {0};
    /* (FIRE_PART_KB smaller than the default - the tests: smaller parts as well) */
    size_t partBytes = (size_t)fgPartsMinBytes() / 2 < PartBytes ? (size_t)fgPartsMinBytes() / 2 + 64 : PartBytes;
    if (f->root->code.len < (size_t)fgPartsMinBytes() || !f->root->code.p) return NULL;
    code = f->root->code.p;
    for (p = code; *p; ) {
        const char* e = strchr(p, '\n');
        if (n + 2 > cap) { cap = cap ? cap * 2 : 1024; ls = (const char**)realloc(ls, sizeof(char*) * (size_t)cap); }
        ls[n++] = p;
        p = e ? e + 1 : p + strlen(p);
    }
    ls[n] = p;
    {
        /* (the size: of the code, without the `#line`s) */
        size_t codeBytes = 0;
        for (i = 0; i < n; i++) if (strncmp(ls[i], "#line ", 6) != 0) codeBytes += (size_t)(ls[i + 1] - ls[i]);
        if (codeBytes < (size_t)fgPartsMinBytes()) { free(ls); return NULL; }
    }
    /* the labels: where each is, the lines between it and its jumps */
    for (i = 0; i < n && ok; i++) {
        const char* s = ls[i];
        const char* e = ls[i + 1];
        const char* q;
        while (s < e && (*s == ' ' || *s == '\t')) s++;
        if (*s == 'L' && isdigit((unsigned char)s[1])) { int l = atoi(s + 1); if (l > maxLabel) maxLabel = l; }
        else if ((isalpha((unsigned char)*s) || *s == '_') && *s != '#') {
            /* (another label at the start of a line: not cut) */
            for (q = s; q < e && (isalnum((unsigned char)*q) || *q == '_'); q++) {}
            if (q < e && *q == ':' && (q + 1 >= e || q[1] != ':') && !StubEndAt(s, q)) ok = false;
        }
        for (q = ls[i]; q < e; q++)
            if (q[0] == 'g' && fgPartIdAt(code, q, "goto")) {
                const char* t = q + 4;
                while (*t == ' ') t++;
                if (*t == 'L' && isdigit((unsigned char)t[1])) { int l = atoi(t + 1); if (l > maxLabel) maxLabel = l; }
                else if (!(*t == 'U' && isdigit((unsigned char)t[1]))) ok = false;
            }
    }
    if (!ok) { free(ls); return NULL; }
    labelDef = (int*)malloc(sizeof(int) * (size_t)(maxLabel + 2));
    labelLo = (int*)malloc(sizeof(int) * (size_t)(maxLabel + 2));
    labelHi = (int*)malloc(sizeof(int) * (size_t)(maxLabel + 2));
    for (k = 0; k <= maxLabel; k++) { labelDef[k] = -1; labelLo[k] = n; labelHi[k] = -1; }
    cut = (bool*)calloc((size_t)n + 1, sizeof(bool));
    barrier = (bool*)calloc((size_t)n + 1, sizeof(bool));
    for (i = 0; i < n && ok; i++) {
        const char* s = ls[i];
        const char* e = ls[i + 1];
        const char* q;
        while (s < e && (*s == ' ' || *s == '\t')) s++;
        if (*s == 'L' && isdigit((unsigned char)s[1])) {
            int l = atoi(s + 1);
            labelDef[l] = i;
            if (i < labelLo[l]) labelLo[l] = i;
            if (i > labelHi[l]) labelHi[l] = i;
        }
        for (q = ls[i]; q < e; q++) {
            if (q[0] == 'g' && fgPartIdAt(code, q, "goto")) {
                const char* t = q + 4;
                while (*t == ' ') t++;
                if (*t == 'L') {
                    int l = atoi(t + 1);
                    if (i < labelLo[l]) labelLo[l] = i;
                    if (i > labelHi[l]) labelHi[l] = i;
                    if (labelDef[l] >= 0) ok = false;   /* (a jump back to a label above it: a loop) */
                }
            }
            if (q[0] == 'r' && fgPartIdAt(code, q, "return")) barrier[i] = true;
        }
        cut[i] = !in && depth == 0 && strncmp(s, "#line ", 6) == 0;
        if (!in && depth == 0 && fgPartDeclares(s, e)) ok = false;   /* (a variable of the body itself - `TArgs ctargs = ...`: the parts would not see it) */
        depth = fgPartDepth(ls[i], e, depth, &in);
    }
    /* a jump back: a loop - the function stays whole (its variables stay in registers); a jump over a cut: no cut there */
    for (k = 0; k <= maxLabel && ok; k++) {
        if (labelDef[k] < 0) { if (labelHi[k] >= 0) ok = false; continue; }
        for (i = labelLo[k] + 1; i <= labelHi[k]; i++) cut[i] = false;
    }
    if (ok && f->root->stubs) StubsNoCut(f->root, ls, n, cut, labelDef, maxLabel);
    /* a statement with a return (over several lines: up to the cut after it) stays in the function */
    for (i = 0; i < n && ok; i++)
        if (barrier[i]) {
            int a = i, b = i;
            while (a > 0 && !cut[a]) a--;
            while (b + 1 < n && !cut[b + 1]) b++;
            for (k = a; k <= b; k++) barrier[k] = true;
        }
    parts = fcListNew(g->c);
    if (ok) {
        int start = -1;
        size_t size = 0;
        fcBufStr(&out, "");
        for (i = 0; i <= n; i++) {
            bool boundary = i == n || cut[i] || barrier[i];
            if (start >= 0 && boundary && (size >= partBytes || i == n || barrier[i])) {
                if (size >= partBytes / 4) {
                    /* the lines [start, i) as a part */
                    FgPart* part = (FgPart*)fcAlloc(g->c, sizeof(FgPart));
                    FcBuf pb = {0};
                    const char* q;
                    const char* firstLine = ls[start];
                    const char* firstEnd = ls[start + 1];
                    memset(part, 0, sizeof *part);
                    fcBufPut(&pb, ls[start], (size_t)(ls[i] - ls[start]));
                    if (f->root->stubs) {   /* (the stubs of its instructions belong to the part) */
                        fcBufStr(&pb, "    return 0;\n");
                        StubsOfPart(f, ls[start], ls[i], &pb);
                    }
                    for (q = pb.p; *q; q++) {
                        const char* t = NULL;
                        if (q[0] == 'g' && fgPartIdAt(pb.p, q, "goto")) { t = q + 4; while (*t == ' ') t++; if (*t != 'U') t = NULL; }
                        else if (q[0] == 'F' && strncmp(q, "FIRE_UW(U", 9) == 0 && fgPartIdAt(pb.p, q, "FIRE_UW")) t = q + 8;
                        if (t && atoi(t + 1) >= StubBase) t = NULL;
                        if (t) {
                            int u = atoi(t + 1), m;
                            bool have = false;
                            for (m = 0; m < part->exitCount; m++) if (part->exits[m] == u) have = true;
                            if (!have) {   /* (as many as there are: giving up here would lose the stubs the parts have taken already) */
                                if (part->exitCount == part->exitCap) {
                                    int* more = (int*)fcAlloc(g->c, sizeof(int) * (size_t)(part->exitCap ? part->exitCap * 2 : 32));
                                    if (part->exitCount) memcpy(more, part->exits, sizeof(int) * (size_t)part->exitCount);
                                    part->exits = more;
                                    part->exitCap = part->exitCap ? part->exitCap * 2 : 32;
                                }
                                part->exits[part->exitCount++] = u;
                            }
                        }
                    }
                    part->code = fcBufDone(g->c, &pb);
                    fcListAdd(g->c, parts, part);
                    /* the call in its place, on the fire line of its first line */
                    fcBufPut(&out, firstLine, (size_t)(firstEnd - firstLine));
                    if (part->exitCount == 0) fcBufFmt(&out, "    (void)%s_part%d(FR);\n", f->name, parts->count - 1);
                    else if (part->exitCount == 1) fcBufFmt(&out, "    if (%s_part%d(FR)) goto U%d;\n", f->name, parts->count - 1, part->exits[0]);
                    else {
                        fcBufFmt(&out, "    switch (%s_part%d(FR)) {", f->name, parts->count - 1);
                        for (k = 0; k < part->exitCount; k++) fcBufFmt(&out, " case %d: goto U%d;", part->exits[k] + 1, part->exits[k]);
                        fcBufStr(&out, " default: break; }\n");
                    }
                }
                else fcBufPut(&out, ls[start], (size_t)(ls[i] - ls[start]));
                start = -1; size = 0;
            }
            if (i == n) break;
            if (barrier[i]) { fcBufPut(&out, ls[i], (size_t)(ls[i + 1] - ls[i])); continue; }
            if (start < 0) {
                if (!cut[i]) { fcBufPut(&out, ls[i], (size_t)(ls[i + 1] - ls[i])); continue; }
                start = i;
            }
            if (strncmp(ls[i], "#line ", 6) != 0) size += (size_t)(ls[i + 1] - ls[i]);   /* (the size of its code) */
        }
    }
    free(ls); free(labelDef); free(labelLo); free(labelHi); free(cut); free(barrier);
    if (!ok || parts->count == 0) { fcBufFree(&out); return NULL; }
    fcBufFree(&f->root->code);
    f->root->code = out;
    return parts;
}
/* The text of the parts (after the function; the frame's macros name the variables) */
static void PartsText(FgGen* g, FgFunc* f, FcList* parts, const char* frame, FcBuf* sb) {
    int i, k;
    for (i = 0; i < parts->count; i++) {
        FgPart* part = (FgPart*)parts->items[i];
        fcBufFmt(sb, "static FIRE_NOINLINE int %s_part%d(%s* FR)\n{\n    (void)FR;\n", f->name, i, frame);
        fcBufStr(sb, part->code);
        fcBufStr(sb, "    return 0;\n");
        for (k = 0; k < part->exitCount; k++) fcBufFmt(sb, "U%d:;\n    return %d;\n", part->exits[k], part->exits[k] + 1);
        fcBufStr(sb, "}\n");
        if (g->target->lineDirectives) fcBufStr(sb, LineResetMarker "\n");
    }
}

/* Each instruction as a comment in the C (`// 41: Add`): in a debug build, and with FIRE_C_COMMENTS=1 */
static bool InstructionComments(FgGen* g) {
    static int env = -1;
    if (env < 0) { const char* v = getenv("FIRE_C_COMMENTS"); env = v && streq0(v, "1") ? 1 : 0; }
    return env == 1 || DebugBuild;
}
static const char* RawAddEntry(FgGen* g, FgFunc* f);   /* (cppgenerator4.c) */
static void GenerateChunkCore(FgGen* g, FgFunc* f) {
    FcChunk* chunk = f->chunk;
    FgCode code;
    FcDict* finAddrs;
    FgFlow** entry;
    FgFlow* start;
    FcDict* scalarParams;
    FcDict* targets;
    FcDict* locals;
    FgWork work = {0};
    FgPropagate prop;
    FcList* catchRegions;
    FcList* regionsSorted;
    FcList* members;
    FcBuf pre = {0};
    bool frameless = false;
    size_t guardAt, guardsLen;   /* (the guards in `pre` a function without a frame of its own does without: gen/trace.c TraceRare) */
    FcBuf decl = {0};
    FcBuf post = {0};
    FcBuf sb = {0};
    FcBuf catchCode = {0};
    FcBuf partsCode = {0};
    FcList* parts;
    FcDict* bodyIds;
    FcList* listMacros;
    FcList* plain;
    FcDict* inFrame;
    const char* name;
    const char* defName;
    const char* frame;
    const char* defSignature;
    bool framed, traced;
    FgFuncDebug* dbg;
    FcList* traceFiles;
    int i, k;
    g->cur = f;
    f->cabi = CAbiOf(g, f);
    f->csig = NULL;
    name = f->name;
    /* (the instructions once per chunk: the fixpoint generates the function again in every round, its bytecode does not change - nothing writes them) */
    if (f->decodedFrom != chunk || !f->indexOf || f->indexOfLen != chunk->len + 1) {
        code = fgDecodedOf(g, chunk);
        f->decoded = code;
        f->decodedFrom = chunk;
        f->indexOfLen = chunk->len + 1;
        f->indexOf = (int*)fcAllocBeside(g->c, f, sizeof(int) * (size_t)f->indexOfLen);   /* (kept for the next rounds) */
        for (i = 0; i < code.n; i++) f->indexOf[code.p[i].addr] = i + 1;
    }
    code = f->decoded;
    f->hasCallTArgs = false;
    for (i = 0; i < code.n; i++) if (code.p[i].op == OP_TakeCallTypeArgs) f->hasCallTArgs = true;
    g->pendingNewTArgs = NULL; g->pendingNewTArgsText = NULL;
    g->pendingLambdaTArgs = NULL;
    CollectTArgTexts(g, f);
    f->regions = fcDictNew(g->c, FC_KEY_STR);
    f->root = fgOutNew(g);
    g->stubCount = 0;
    f->allocates = NULL;
    f->needsList = fcDictNew(g->c, FC_KEY_STR);
    f->lazyLists = fcDictNew(g->c, FC_KEY_STR);
    f->backJumps = fcListNew(g->c);
    f->hoists = fcListNew(g->c);
    if (f->kind == FK_Lambda && f->captureCount > 0 && (f->captureCount > 64 || ((f->proto ? f->proto->captureCopyMask : 0) & ~(f->proto ? f->proto->captureMovedMask : 0)) != 0))
        fgISetAdd(g->c, f->needsList, FunctionScope);
    finAddrs = fcDictNew(g->c, FC_KEY_STR);
    for (i = 0; i < chunk->handlers->count; i++) { FcHandler* t = (FcHandler*)chunk->handlers->items[i]; if (t->finallyAddr >= 0) fgISetAdd(g->c, finAddrs, t->finallyAddr); }

    entry = (FgFlow**)fgFlowAlloc(g, sizeof(FgFlow*) * (size_t)(code.n + 1));
    f->entry = entry;
    start = fgFlowNew(g);
    start->selfAlive = f->kind == FK_Ctor && fgHasSelf(f);
    if (fgIsTop(f)) fgFlowPushScope(g, start, GlobalScope, f->kind == FK_FireBody ? f->proto->paramCount : 0);
    else fgFlowPushScope(g, start, FunctionScope, fgParamLike(f));
    entry[0] = start;
    /* the guards of the parameters: slot -> the address of the later one */
    f->guardAddr = fcDictNew(g->c, FC_KEY_STR);
    for (i = 0; i < code.n; i++)
        if (code.p[i].op == OP_GuardLocal || code.p[i].op == OP_GuardLocalType) {
            void* v;
            if (!fgIMapTry(f->guardAddr, code.p[i].a[0], &v) || FC_VALI(v) < code.p[i].addr) fgIMapPut(g->c, f->guardAddr, code.p[i].a[0], FC_IVAL(code.p[i].addr));
        }
    for (k = 0; k + 2 < code.n; k++) {
        bool prefix = true;
        int m;
        if (!(code.p[k].op == OP_LoadLocal && code.p[k].a[0] == 0 && code.p[k].a[1] < fgParamLike(f) && code.p[k + 1].op == OP_TypeArray
            && code.p[k + 2].op == OP_StoreLocal && code.p[k + 2].a[0] == 0 && code.p[k + 2].a[1] == code.p[k].a[1] && !fgIMapTry(f->guardAddr, code.p[k].a[1], NULL))) continue;
        for (m = 0; m < k; m++) {
            int op = code.p[m].op;
            if (!(op == OP_LoadLocal || op == OP_TypeArray || op == OP_StoreLocal || op == OP_Pop || op == OP_ConvertWidth || op == OP_CopyArgs || op == OP_RawAdd || op == OP_TakeCallTypeArgs || op == OP_ClaimToScope)) { prefix = false; break; }
        }
        if (prefix) fgIMapPut(g->c, f->guardAddr, code.p[k].a[1], FC_IVAL(code.p[k + 2].addr));
    }
    scalarParams = fcDictNew(g->c, FC_KEY_STR);
    for (i = 0; i < code.n; i++) if (code.p[i].op == OP_GuardLocal && code.p[i].a[0] < fgParamLike(f) && (code.p[i].a[1] & 0x1F) != TAG_String) fgISetAdd(g->c, scalarParams, code.p[i].a[0]);
    for (i = 0; i < fgParamLike(f); i++) {
        const char* p = fcFmt(g->c, "P%d", i);
        const FgSpecParam* number = f->numberCopy ? SpecParamOf(f, i) : NULL;
        if (number) { JoinVarType(g, VarKey(g, f, p), TypeOf(number->kind, number->unit) | number->bits); continue; }
        if (!fgISetHas(g->c, scalarParams, i)) MarkVarRef(g, VarKey(g, f, p));
        if (!fgIMapTry(f->guardAddr, i, NULL)) JoinVarType(g, VarKey(g, f, p), TypeUnknown);
        else if (f->cabi && i < f->cabi->paramCount && f->cabi->paramType[i] != 0) JoinVarType(g, VarKey(g, f, p), f->cabi->paramType[i]);
    }
    if (fgIsTop(f) && (g->usesGlobalOwn || f->kind == FK_FireBody)) fgISetAdd(g->c, f->needsList, GlobalScope);

    targets = f->targets = fcDictNew(g->c, FC_KEY_STR);
    f->scalars = fcDictNew(g->c, FC_KEY_STR);
    fgWorkPush(g, &work, 0);
    locals = fcDictNew(g->c, FC_KEY_STR);
    for (i = 0; i < fgThreadArgs(f); i++) {
        const char* t = fcFmt(g->c, "T%d", f->globalSlotCount + i);
        fcSetAdd(locals, t);
        fgISetAdd(g->c, f->threadVars, f->globalSlotCount + i);
        MarkVarRef(g, VarKey(g, f, t));
        JoinVarType(g, VarKey(g, f, t), TypeUnknown);
    }
    prop.g = g; prop.f = f; prop.entry = entry; prop.work = &work; prop.finAddrs = finAddrs; prop.name = name;

    /* Pass 1: propagate states (and find out which scopes can own objects); pass 2: emit with the states found. */
    for (;;) {
        int signature = fgFinSignature(g, f);
        while (work.count > 0) {
            int idx = work.items[--work.count];
            FgFlow* state = fgFlowClone(g, entry[idx]);
            FgInstr* ins = &code.p[idx];
            FgStep step = StepFn(g, f, chunk, ins, state, NULL, locals);
            FgOut* o = OutOf(f, entry[idx]->region);
            int e2 = entry[idx]->depth > state->depth ? entry[idx]->depth : state->depth;
            if (e2 > o->maxDepth) o->maxDepth = e2;
            if (step.hasJump && step.jumpTarget <= ins->addr) { fcListAdd(g->c, f->backJumps, (void*)(intptr_t)step.jumpTarget); fcListAdd(g->c, f->backJumps, (void*)(intptr_t)ins->addr); }
            if (step.hasJump) { fgISetAdd(g->c, targets, step.jumpTarget); Propagate(&prop, step.jumpTarget, step.jumpState ? step.jumpState : state, ins->addr, false); }
            if (step.jumpTarget2) { fgISetAdd(g->c, targets, step.jumpTarget2); Propagate(&prop, step.jumpTarget2, step.jumpState ? step.jumpState : state, ins->addr, false); }
            for (k = 0; k < step.extraCount; k++) { fgISetAdd(g->c, targets, step.extra[k].addr); Propagate(&prop, step.extra[k].addr, step.extra[k].state, ins->addr, false); }
            if (step.fallsThrough) {
                if (idx + 1 >= code.n) FG_NOTSUP("code of %s runs past its end", name);
                Propagate(&prop, code.p[idx + 1].addr, state, ins->addr, true);
            }
        }
        if (fgFinSignature(g, f) == signature) break;
        for (i = 0; i < code.n; i++) if (entry[i]) fgWorkPush(g, &work, i);
    }
    /* a hoist needs the list of its target only when a scope it hoists from can own something */
    for (i = 0; i < f->hoists->count; i++) {
        FgHoist* h = (FgHoist*)f->hoists->items[i];
        bool any = false;
        for (k = 0; k < h->sourceCount; k++) if (fgISetHas(g->c, f->needsList, h->sources[k])) any = true;
        if (any) fgISetAdd(g->c, f->needsList, h->target);
    }

    dbg = DebugBuild ? DebugBegin(g, f, code, entry) : NULL;
    /* (stack traces: the descriptors of the function - one per file its code is in; NULL: no frame, gen/trace.c) */
    traceFiles = TraceOn ? TraceFilesOf(g, f, chunk, code) : NULL;
    for (i = 0; i < code.n; i++) {
        FgInstr* ins = &code.p[i];
        FgOut* o;
        FgFlow* state;
        const char* comment;
        FcBuf cb = {0};
        if (!entry[i]) continue;
        o = OutOf(f, entry[i]->region);
        if (fgISetHas(g->c, targets, ins->addr)) fcBufFmt(&o->code, "L%d:;\n", ins->addr);
        if (dbg) DebugBeforeInstruction(g, f, dbg, chunk, ins, i, entry[i], o, fgISetHas(g->c, targets, ins->addr), locals);
        if (traceFiles) TraceBeforeInstruction(g, f, chunk, ins, i, o, fgISetHas(g->c, targets, ins->addr), traceFiles);
        /* (the instruction as a comment: a debug build, or FIRE_C_COMMENTS=1 - in the others it only made the C longer) */
        if (InstructionComments(g)) {
            fcBufFmt(&cb, "// %d: %s", ins->addr, fgOpName(ins->op));
            for (k = 0; k < ins->n; k++) fcBufFmt(&cb, "%s%d", k ? "," : " ", ins->a[k]);
            comment = fcBufDone(FG_TMP, &cb);   /* (the comment and the #line go into the code at once) */
        }
        else comment = NULL;
        g->lineDir = NULL;
        if (g->target->lineDirectives) {
            int src, line;
            fgLocation(chunk, ins->addr, &src, &line);
            if (line > 0) o->lineDir = fcFmt(FG_TMP, "#line %d %s", line, LineFileLiteral(g, src));
            g->lineDir = o->lineDir;
        }
        if (g->lineDir) { fcBufFmt(&o->code, comment ? "%s %s\n" : "%s\n", g->lineDir, comment); g->lineFresh = true; }
        else if (comment) fcBufFmt(&o->code, "    %s\n", comment);
        state = fgFlowClone(g, entry[i]);
        StepFn(g, f, chunk, ins, state, &o->code, locals);
        if (dbg) DebugAfterInstruction(g, f, ins, entry[i], o);
        g->lineDir = NULL;
    }
    regionsSorted = fgRegionsSorted(g, f);
    for (i = 0; i < regionsSorted->count; i++) Landing(g, f, (FgRegion*)regionsSorted->items[i], locals);

    /* (the names the code uses: a variable it names needs no `(void)x`) */
    {
        FcBuf all = {0};
        fcBufStr(&all, "");
        fcBufPut(&all, f->root->code.p, f->root->code.len); fcBufPut(&all, f->root->tail.p, f->root->tail.len);
        StubsText(f->root, &all, false);
        bodyIds = fgIdentifiers(g, all.p);
        fcBufFree(&all);
    }
    /* A function with catch blocks keeps its variables in a frame (a struct) */
    catchRegions = fcListNew(g->c);
    for (i = 0; i < regionsSorted->count; i++) if (((FgRegion*)regionsSorted->items[i])->catchCount > 0) fcListAdd(g->c, catchRegions, regionsSorted->items[i]);
    /* a large function without loops: its body in parts (SplitParts) - with its variables in a frame as well */
    parts = !dbg && regionsSorted->count == 0 && !fgIsTop(f) && !f->cabi ? SplitParts(g, f) : NULL;
    framed = catchRegions->count > 0 || parts != NULL;
    members = fcListNew(g->c);
    defName = Wrapped && (f->kind != FK_Main || DebugBuild) ? fcFmt(g->c, "%s_b", f->name) : f->name;
    if (framed) { FcList* pn = fgParamNames(g, f); for (i = 0; i < pn->count; i++) fgMemberAdd(g, members, "Value", (const char*)pn->items[i], fcFmt(g->c, "%s_in", (const char*)pn->items[i])); }
    /* a debug build: the frame of the function on the shadow stack (its wrapper pushed it; the catch blocks reach it through the frame struct) */
    if (dbg && framed) fgMemberAdd(g, members, "DbgFrame*", "DF", "g_dbgTop");
    /* the frame of the stack traces (the catch blocks make it the top while they run) */
    if (traceFiles && framed) fgMemberAdd(g, members, "FireTFrame", "TF", NULL);

    fcBufStr(&pre, ""); fcBufStr(&decl, ""); fcBufStr(&post, "");
    fcBufStr(&pre, RawAddEntry(g, f));
    fcBufStr(&pre, Trampoline(g, f));
    if (fgHasSelf(f)) fcBufStr(&pre, "    (void)self;\n");
    if (IsSetterFunc(g, f)) {
        if (framed) fgMemberAdd(g, members, "OwnList*", "MYAL", "accTakeHandOff()"); else fcBufStr(&decl, "    OwnList* const MYAL = accTakeHandOff(); (void)MYAL;\n");
    }
    if (f->accTrack) {
        if (framed) fgMemberAdd(g, members, "uint32_t", "ACCB", "g_acc.top"); else fcBufStr(&decl, "    uint32_t const ACCB = g_acc.top;\n");
    }
    if (f->kind == FK_FireBody) fcBufStr(&pre, "    (void)args;\n");
    /* the guards at the entry (docs/spec/STACKTRACE.md section 14): the stack in its reserve (StackOverflowException) or an OutOfMemoryException pending -
     * not without the stack guard (`--stack-guard off`, Performance: FcLinked.noStackGuard - a pending OutOfMemoryException waits for a safe point then) */
    guardAt = pre.len;
    if (!fgIsTop(f) && !g->program->noStackGuard) fcBufFmt(&pre, "    FIRE_STACK_GUARD(%s);\n", UndefReturnOf(f->cabi));
    if (!fgIsTop(f) && g->usesThreads) fcBufFmt(&pre, "    FIRE_POLL_GUARD(%s);\n", UndefReturnOf(f->cabi));
    if (!fgIsTop(f) && g->usesThreads && fgHasSelf(f) && f->kind == FK_Method) fcBufFmt(&pre, "    FIRE_SELF_GUARD(self, %s);\n", UndefReturnOf(f->cabi));
    guardsLen = pre.len - guardAt;
    if (f->kind == FK_Lambda) {
        uint64_t copyMask = f->proto ? f->proto->captureCopyMask : 0, movedMask = f->proto ? f->proto->captureMovedMask : 0;
        if (framed) fgMemberAdd(g, members, "Value", "self", "lamOn(lam)"); else fcBufStr(&decl, "    Value self = lamOn(lam); (void)self;\n");
        for (i = 0; i < f->captureCount; i++) {
            bool moved = i < 64 && ((movedMask >> i) & 1) != 0, copied = i >= 64 || ((copyMask >> i) & 1) != 0;
            const char* init = moved ? fcFmt(g->c, "lamCaptureLent(lam, %d)", i) : fcFmt(g->c, "lamCapture(lam, %d)", i);
            int p = fgParamCount(f) + i;
            if (framed) fgMemberAdd(g, members, "Value", fcFmt(g->c, "P%d", p), init); else fcBufFmt(&decl, "    Value P%d = %s; (void)P%d;\n", p, init, p);
            if (copied && !moved) {
                fgISetAdd(g->c, f->needsList, FunctionScope);
                fcBufFmt(&post, "    P%d = lamCaptureCopy(lam, %d, &OP);\n", p, i);
            }
        }
    }
    if (f->cabi)
        for (i = 0; i < fgParamCount(f); i++)
            if (f->cabi->paramType[i] != 0 && !ScalarVarOf(g, f, fcFmt(g->c, "P%d", i)))
                fcBufFmt(&pre, "    Value P%d = %s;\n", i, ScalarValueOf(g, KindOfType(f->cabi->paramType[i]), UnitOfType(f->cabi->paramType[i]), fcFmt(g->c, "P%d_c", i)));
    for (i = 0; i < fgParamCount(f); i++) fcBufFmt(&pre, "    (void)P%d;\n", i);
    if (dbg && !framed) fcBufStr(&pre, "    DbgFrame* const DF = g_dbgTop;\n");
    if (g->usesTryDepth) {
        /* (a setter: the value of a property assignment travels in the list the assignment handed over - MYAL - not in g_argIn: `this.f = try take value` owns it) */
        if (f->usesTryTake) {
            const char* myArgs = IsSetterFunc(g, f) ? "g_argIn ? g_argIn : MYAL" : "g_argIn";
            if (framed) fgMemberAdd(g, members, "OwnList*", "MYARGS", myArgs); else fcBufFmt(&decl, "    OwnList* const MYARGS = %s;\n", myArgs);
        }
        fcBufStr(&post, "    g_argIn = NULL;\n");
    }
    if (f->root->maxDepth > 0) {
        if (framed) for (i = 0; i < f->root->maxDepth; i++) fgMemberAdd(g, members, "Value", fcFmt(g->c, "s%d", i), NULL);
        else {
            fcBufStr(&decl, "    Value ");
            for (i = 0; i < f->root->maxDepth; i++) fcBufFmt(&decl, "%ss%d", i ? ", " : "", i);
            fcBufStr(&decl, ";\n");
            /* ((void)x: only for a variable the code does not name - against the warning of a variable never used) */
            FcBuf voids = {0};
            for (i = 0; i < f->root->maxDepth; i++) if (!fcDictHas(bodyIds, fcFmt(FG_TMP, "s%d", i))) fcBufFmt(&voids, "(void)s%d; ", i);
            if (voids.len > 0) { fcBufStr(&post, "    "); fcBufPut(&post, voids.p, voids.len); fcBufStr(&post, "\n"); }
            fcBufFree(&voids);
        }
    }
    {
        FcList* all = fgSortedLocals(g, locals);
        FcList* localsToDeclare = fcListNew(g->c);
        FcList* scalarLocals = fcListNew(g->c);
        FcList* scalarNames = fcListNew(g->c);
        FcList* scalarTypes = fcListNew(g->c);
        FcList* scalarKeys;
        for (i = 0; i < all->count; i++) {
            const char* l = (const char*)all->items[i];
            if (l[0] == 'P' && atoi(l + 1) < fgParamLike(f)) continue;
            if (ScalarVarOf(g, f, l)) fcListAdd(g->c, scalarLocals, (void*)l);
            else fcListAdd(g->c, localsToDeclare, (void*)l);
        }
        if (localsToDeclare->count > 0) {
            if (framed) for (i = 0; i < localsToDeclare->count; i++) fgMemberAdd(g, members, "Value", (const char*)localsToDeclare->items[i], "Undef()");
            else {
                fcBufStr(&decl, "    Value ");
                for (i = 0; i < localsToDeclare->count; i++) fcBufFmt(&decl, "%s%s = Undef()", i ? ", " : "", (const char*)localsToDeclare->items[i]);
                fcBufStr(&decl, ";\n");
            }
        }
        for (i = 0; i < scalarLocals->count; i++) { fcListAdd(g->c, scalarNames, scalarLocals->items[i]); fcListAdd(g->c, scalarTypes, (void*)ScalarVarCType(g, f, (const char*)scalarLocals->items[i])); }
        scalarKeys = fgSortedKeys(g->c, f->scalars, true);
        for (i = 0; i < scalarKeys->count; i++) { fcListAdd(g->c, scalarNames, scalarKeys->items[i]); fcListAdd(g->c, scalarTypes, fcDictGet(f->scalars, scalarKeys->items[i])); }
        if (g->collectStats) f->stat = FG_PERM(FgFuncStat*, StatOf(g, f, localsToDeclare->count, scalarLocals->count));   /* (read when the sources are put together, after the scratch of the chunk is gone: --stats crashed) */
        for (i = 0; i < scalarNames->count; i++) {
            const char* sn = (const char*)scalarNames->items[i];
            const char* stype = (const char*)scalarTypes->items[i];
            const char* zero = streq0(stype, "bool") ? "false" : "0";
            if (framed) fgMemberAdd(g, members, stype, sn, zero);
            else { fcBufFmt(&decl, "    %s %s = %s;\n", stype, sn, zero); if (!fcDictHas(bodyIds, sn)) fcBufFmt(&post, "    (void)%s;\n", sn); }
        }
    }
    listMacros = fcListNew(g->c);
    if (fcDictCount(f->needsList) > 0) {
        int n, *ordered = fgISetItems(g->c, f->needsList, true, &n);
        if (framed) for (i = 0; i < n; i++) fgMemberAdd(g, members, "OwnList", ListName(g, ordered[i]), ListInit(f, ordered[i]));
        else if (g->program->optimize == 1 && n >= 2 && n < 200) {
            FcBuf kinds = {0};
            FcBuf head = {0};
            for (i = 0; i < n; i++) {
                int home = -1;
                fcBufChar(&kinds, ListKind(f, ordered[i]));
                if (IsTempId(ordered[i])) for (k = 0; k < n; k++) if (ordered[k] == HomeOf(ordered[i])) { home = k; break; }
                fcBufUnit(&kinds, (uint16_t)(home < 0 ? '-' : '0' + home));   /* (a UTF-16 unit: above 0x7F two bytes of UTF-8) */
            }
            fcBufFmt(&decl, "    OwnList OL_[%d];\n", n);
            for (k = 0; k < n; k++) { fcListAdd(g->c, listMacros, (void*)ListName(g, ordered[k])); fcBufFmt(&decl, "#define %s (OL_[%d])\n", ListName(g, ordered[k]), k); }
            fcBufFmt(&head, "    scopeListsInit(OL_, %d, %s);\n", n, CString(g, fcBufDone(g->c, &kinds)));
            fcBufPut(&head, post.p, post.len);
            fcBufFree(&post);
            post = head;
        }
        else {
            /* (a list that its block makes where it starts - LazyScopeLists - has no value before: a block that is not entered costs nothing) */
            fcBufStr(&decl, "    OwnList ");
            for (i = 0; i < n; i++)
                if (fgISetHas(g->c, f->lazyLists, ordered[i])) fcBufFmt(&decl, "%s%s", i ? ", " : "", ListName(g, ordered[i]));
                else fcBufFmt(&decl, "%s%s = %s", i ? ", " : "", ListName(g, ordered[i]), ListInit(f, ordered[i]));
            fcBufStr(&decl, ";\n");
        }
    }
    if (f->needsArgList) {
        if (framed) fgMemberAdd(g, members, "OwnList", "AL", "scopeList(0)"); else fcBufStr(&decl, fcDictHas(bodyIds, "AL") ? "    OwnList AL = {NULL, NULL, 0, 0, NULL, NULL, NULL};\n" : "    OwnList AL = {NULL, NULL, 0, 0, NULL, NULL, NULL}; (void)AL;\n");
    }
    for (i = 0; i < regionsSorted->count; i++) {
        FgRegion* region = (FgRegion*)regionsSorted->items[i];
        if (framed) fgMemberAdd(g, members, "Handler", fcFmt(g->c, "H%d", region->template_), NULL); else fcBufFmt(&decl, "    Handler H%d;\n", region->template_);
        if (region->tempsMarked) { if (framed) fgMemberAdd(g, members, "const Owned*", fcFmt(g->c, "HT%d", region->template_), NULL); else fcBufFmt(&decl, "    const Owned* HT%d;\n", region->template_); }
        if (region->catchCount > 0) for (k = fgRegionDepthBase(region); k < region->out->maxDepth; k++) fgMemberAdd(g, members, "Value", fcFmt(g->c, "c%d_%d", region->template_, k), NULL);
    }
    if (f->kind == FK_Main && g->usesThreads) fcBufStr(&post, Modular ? "    gilAcquire();\n    g_domainRoot = &OG;\n#ifdef FIRE_STR_CROSS\n    g_domShareGlobals = fire_shareGlobals;\n#endif\n" : "    gilAcquire();\n    g_domainRoot = &OG;\n#ifdef FIRE_STR_CROSS\n    g_domShareGlobals = fire_shareGlobals;\n#endif\n#ifdef FIRE_NO_GIL\n    fire_pkgLocksInit();\n#endif\n");
    if (fgIsTop(f) && (g->usesGlobalOwn || f->kind == FK_FireBody)) fcBufStr(&post, "    g_globalOwn = &OG;\n");
    if (f->kind == FK_FireBody) {
        fcBufStr(&post, "    adoptTravel(&OG);\n");
        for (i = 0; i < fgThreadArgs(f); i++) {
            int t = f->globalSlotCount + i;
            if (VarRef(g, VarKey(g, f, fcFmt(g->c, "T%d", t)))) fcBufFmt(&post, "    T%d = args[%d]; retain(T%d);\n", t, i, t);
            else fcBufFmt(&post, "    T%d = args[%d];\n", t, i);
        }
    }
    if (listMacros->count == 0) {
        int n, *ordered = fgISetItems(g->c, f->needsList, true, &n);
        for (i = 0; i < n; i++)
            if (IsTempId(ordered[i]) && fgISetHas(g->c, f->needsList, HomeOf(ordered[i])) && !fgISetHas(g->c, f->lazyLists, ordered[i])) fcBufFmt(&post, "    %s.home = &%s;\n", ListName(g, ordered[i]), ListName(g, HomeOf(ordered[i])));
    }
    if (!fgIsTop(f) && g->usesTakeUpwards && fgISetHas(g->c, f->needsList, FunctionScope)) fcBufStr(&post, "    OP.parent = g_globalOwn;   // the parent scope of a function scope is the global scope\n");
    for (i = 0; i < fgParamLike(f); i++)
        if (VarRef(g, VarKey(g, f, fcFmt(g->c, "P%d", i)))) fcBufFmt(&post, "    retain(P%d);\n", i);
    if (dbg) fcBufStr(&post, DebugPrologue(g, f, dbg));
    /* (the setting `calls` of the program: its traces without lines; `off` with modules: the frames of a library built with them are not shown) */
    if (f->kind == FK_Main && (g->program->stackTrace == STM_Calls || (g->program->stackTrace == STM_Off && Modular)))
        fcBufFmt(&post, "    g_stackTrace = %s;\n", g->program->stackTrace == STM_Calls ? "FIRE_TRACE_CALLS" : "FIRE_TRACE_OFF");

    fcBufStr(&sb, "");
    if (dbg) fcBufStr(&sb, DebugTables(g, f, dbg));
    /* stack traces: a function that cannot throw has no frame (its positions go); the others push theirs at the start */
    FgPeepholeCalls(g, &f->root->code);
    traced = traceFiles != NULL;
    if (traced && !framed) {
        FcBuf all = {0};
        fcBufStr(&all, "");
        fcBufPut(&all, pre.p, pre.len); fcBufPut(&all, decl.p, decl.len); fcBufPut(&all, post.p, post.len);
        fcBufPut(&all, f->root->code.p, f->root->code.len); fcBufPut(&all, f->root->tail.p, f->root->tail.len);
        frameless = TraceCannotThrow(g, f, all.p);
        fcBufFree(&all);
        TraceNoteFrameless(g, f, frameless);
        if (frameless) {
            traced = false;
            TraceStripLines(&f->root->code);
        }
        else {
            FcBuf head = {0};
            bool calls = false;
            fcBufStr(&head, "");
            fcBufPut(&head, pre.p, pre.len); fcBufPut(&head, decl.p, decl.len); fcBufPut(&head, post.p, post.len);
            if (TraceRare(g, f, head.p, &f->root->code, &f->root->tail, &calls)) {   /* (the frame where something can throw, gen/trace.c) */
                if (guardsLen) { memmove(pre.p + guardAt, pre.p + guardAt + guardsLen, pre.len - guardAt - guardsLen + 1); pre.len -= guardsLen; }
                if (calls) {
                    fcBufStr(&sb, TraceTable(g, f, traceFiles));
                    fcBufStr(&decl, "    FireTFrame TF; Value tfv_; bool tfb_; (void)tfv_; (void)tfb_;\n");
                }
                traced = false;
            }
            fcBufFree(&head);
        }
    }
    else if (traced) TraceNoteFrameless(g, f, false);
    if (traced) {
        FcBuf head = {0};
        fcBufStr(&sb, TraceTable(g, f, traceFiles));
        if (!framed) fcBufStr(&decl, "    FireTFrame TF;\n");
        fcBufFmt(&head, "    FIRE_TF_ENTER(TF, &kFI_%s[0]);\n", f->name);
        fcBufPut(&head, post.p, post.len);
        fcBufFree(&post);
        post = head;
    }
    /* (what stands behind the tests that found a `resume`: at the end, none of the texts above looks at it) */
    StubsText(f->root, &f->root->tail, true);
    for (i = 0; i < regionsSorted->count; i++) { FgRegion* region = (FgRegion*)regionsSorted->items[i]; StubsText(region->out, &region->out->tail, true); }
    for (i = 0; i < regionsSorted->count; i++) {
        FgRegion* region = (FgRegion*)regionsSorted->items[i];
        FcList* types = fcListNew(g->c);
        for (k = 0; k < region->catchCount; k++) fcListAdd(g->c, types, (void*)fcFmt(g->c, "%d", ExcTypeId(g, region->catches[k].type)));
        fcBufFmt(&sb, "static const int32_t HT_%s_%d[] = {%s};\n", name, region->template_, types->count == 0 ? "0" : fgJoin(g->c, types, ", "));
        fcBufFmt(&sb, "static const HandlerInfo HI_%s_%d = {%d, HT_%s_%d, %d, %s};\n", name, region->template_, region->catchCount, name, region->template_, region->hasFinally ? 1 : 0, LibraryRole ? fcFmt(g->c, "fire_exct_%s", g->self->id) : "NULL");
    }
    frame = fcFmt(g->c, "FR_%s", f->name);
    fcBufStr(&partsCode, "");
    if (parts) PartsText(g, f, parts, frame, &partsCode);
    fcBufStr(&catchCode, "");
    for (i = 0; i < catchRegions->count; i++) {
        FgRegion* region = (FgRegion*)catchRegions->items[i];
        const char* catchVar = fcFmt(g->c, "B%d_0", region->catchScopeId);
        fcBufFmt(&catchCode, "static void %s%s(void* ctx_, uint32_t ci, Value e)\n", CatchName(g, f, region), dbg ? "_b" : "");
        fcBufStr(&catchCode, "{\n");
        fcBufFmt(&catchCode, "    %s* FR = (%s*)ctx_;\n", frame, frame);
        if (g->program->program->usesResume) {
            /* (left by the `resume` of a throw inside its own `try`: no landing comes - throwValueR) */
            FgEmit left = fgEmitTo(&catchCode, "        ");
            fcBufStr(&catchCode, "    if (FIRE_UNLIKELY(ci == FIRE_CATCH_LEFT)) {\n");
            if (region->deferCatchRelease) LeaveCatchScope(g, f, region, locals, &left);
            fcBufStr(&catchCode, "        return;\n    }\n");
        }
        if (traced) fcBufStr(&catchCode, "    FIRE_TF_CATCH(TF);\n");
        fcBufStr(&catchCode, "    switch (ci) {\n");
        for (k = 0; k < region->catchCount; k++) {
            const char* init = fcFmt(g->c, "%s%s", fcDictHas(locals, catchVar) ? fcFmt(g->c, "%s = e; ", catchVar) : "(void)e; ",
                fgISetHas(g->c, f->needsList, region->catchScopeId) ? fcFmt(g->c, "%s.mark = poolMark(); %sexcCatch(e, &%s); ", ListName(g, region->catchScopeId),
                    g->usesTakeUpwards ? fcFmt(g->c, "%s.parent = &%s; ", ListName(g, region->catchScopeId), ListName(g, region->reg->scopes[region->reg->scopeCount - 1].id)) : "",
                    ListName(g, region->catchScopeId)) : "");
            fcBufFmt(&catchCode, "    case %d: { %sgoto L%d; }\n", k, init, region->catches[k].addr);
        }
        fcBufStr(&catchCode, "    default: break;\n");
        fcBufStr(&catchCode, "    }\n");
        if (traced) {
            FcBuf body = {0};
            fcBufStr(&body, "");
            fcBufPut(&body, region->out->code.p, region->out->code.len);
            fcBufPut(&body, region->out->tail.p, region->out->tail.len);
            fcBufStr(&catchCode, TraceReturns(g, body.p, "FIRE_TF_CATCH_END(TF)", NULL));
            fcBufFree(&body);
        }
        else {
            fcBufPut(&catchCode, region->out->code.p, region->out->code.len);
            fcBufPut(&catchCode, region->out->tail.p, region->out->tail.len);
        }
        fcBufStr(&catchCode, "    fatal(\"control flow fell off the end of a catch block\");\n");
        fcBufStr(&catchCode, "}\n");
    }
    plain = fcListNew(g->c);
    if (framed && !dbg) {   /* (a debug build keeps them all in the frame: the debugger reads them from the catch blocks too) */
        FcDict* used = fgIdentifiers(g, fcFmt(g->c, "%s%s", catchCode.p ? catchCode.p : "", partsCode.p));
        FcList* kept = fcListNew(g->c);
        for (i = 0; i < members->count; i++) {
            FgMember* m = (FgMember*)members->items[i];
            if (!fcDictHas(used, m->name) && !fcStartsWith(m->decl, "Handler ")) fcListAdd(g->c, plain, m);
            else fcListAdd(g->c, kept, m);
        }
        members = kept;
    }
    inFrame = fcDictNew(g->c, FC_KEY_STR);
    for (i = 0; i < members->count; i++) fcSetAdd(inFrame, ((FgMember*)members->items[i])->name);
    defSignature = framed ? fgSignatureOfFn(g, f, defName, fgSuffixInFrame, inFrame) : fgSignatureOf(g, f, defName, "");
    if (f->cabi) {
        /* (the prototypes read it when the file is put together: the text of the round before stays when it is the same) */
        defSignature = CSignature(g, f, f->cabi);
        if (!f->csigKept || strcmp(f->csigKept, defSignature) != 0) f->csigKept = FG_PERM(const char*, fcStr(g->c, defSignature));
        f->csig = f->csigKept;
    }
    if (framed) {
        fcBufFmt(&sb, "typedef struct %s { ", frame);
        for (i = 0; i < members->count; i++) fcBufFmt(&sb, "%s%s;", i ? " " : "", ((FgMember*)members->items[i])->decl);
        fcBufFmt(&sb, " } %s;\n", frame);
        for (i = 0; i < catchRegions->count; i++) fcBufFmt(&sb, "static void %s(void* ctx_, uint32_t ci, Value e);\n", CatchName(g, f, (FgRegion*)catchRegions->items[i]));
        if (dbg) for (i = 0; i < catchRegions->count; i++) fcBufFmt(&sb, "static void %s_b(void* ctx_, uint32_t ci, Value e);\n", CatchName(g, f, (FgRegion*)catchRegions->items[i]));
        for (i = 0; i < members->count; i++) { const char* mn = ((FgMember*)members->items[i])->name; fcBufFmt(&sb, "#define %s (FR->%s)\n", mn, mn); }
        if (parts) for (i = 0; i < parts->count; i++) fcBufFmt(&sb, "static FIRE_NOINLINE int %s_part%d(%s* FR);\n", f->name, i, frame);
    }
    if (frameless && f->cabi && !dbg && !ResumeOn && g->usesExceptions && streq0(defName, f->name)) RecursionEnd(g, f, &f->root->code);
    fcBufFmt(&sb, "%s\n", defSignature);
    fcBufStr(&sb, "{\n");
    if (framed) {
        FcList* pn = fgParamNames(g, f);
        fcBufFmt(&sb, "    %s FRv; %s* FR = &FRv;\n", frame, frame);
        for (i = 0; i < members->count; i++) { FgMember* m = (FgMember*)members->items[i]; if (m->init) fcBufFmt(&sb, "    %s = %s;\n", m->name, m->init); }
        for (i = 0; i < plain->count; i++) {
            FgMember* m = (FgMember*)plain->items[i];
            if (fcListHasStr(pn, m->name)) continue;
            if (!m->init) fcBufFmt(&sb, "    %s;", m->decl); else fcBufFmt(&sb, "    %s = %s;", m->decl, m->init);
            fcBufFmt(&sb, " (void)%s;\n", m->name);
        }
    }
    fcBufPut(&sb, pre.p, pre.len);
    fcBufPut(&sb, decl.p, decl.len);
    {
        const char* lastLine = fgLastLine(g, f->root->tail.len > 0 ? fcStrN(g->c, f->root->tail.p, f->root->tail.len) : fcStrN(g->c, f->root->code.p ? f->root->code.p : "", f->root->code.len));
        bool endsClosed = fcStartsWith(lastLine, "return") || fcStartsWith(lastLine, "goto ");
        if (traced) {
            /* (every return takes the frame off; the top level also at its end) */
            const char* retType = fgIsTop(f) ? NULL : f->cabi && f->cabi->retType != 0 ? CTypeOf(f->cabi->retType) : "Value";
            FcBuf body = {0};
            fcBufStr(&body, "");
            fcBufPut(&body, post.p, post.len);
            fcBufPut(&body, f->root->code.p, f->root->code.len);
            fcBufPut(&body, f->root->tail.p, f->root->tail.len);
            fcBufStr(&sb, TraceReturns(g, body.p, "FIRE_TF_LEAVE(TF)", retType));
            fcBufFree(&body);
            if (fgIsTop(f) && !endsClosed) fcBufStr(&sb, "    FIRE_TF_LEAVE(TF);\n");
        }
        else {
            fcBufPut(&sb, post.p, post.len);
            fcBufPut(&sb, f->root->code.p, f->root->code.len);
            fcBufPut(&sb, f->root->tail.p, f->root->tail.len);
        }
        if (!fgIsTop(f) && !endsClosed) fcBufStr(&sb, "    fatal(\"control flow fell off the end of a function\");\n");
    }
    fcBufStr(&sb, "}\n");
    if (g->target->lineDirectives) fcBufStr(&sb, LineResetMarker "\n");
    fcBufPut(&sb, catchCode.p, catchCode.len);
    if (g->target->lineDirectives && catchCode.len > 0) fcBufStr(&sb, LineResetMarker "\n");
    fcBufPut(&sb, partsCode.p, partsCode.len);
    if (framed) for (i = 0; i < members->count; i++) fcBufFmt(&sb, "#undef %s\n", ((FgMember*)members->items[i])->name);
    for (i = 0; i < listMacros->count; i++) fcBufFmt(&sb, "#undef %s\n", (const char*)listMacros->items[i]);
    if (dbg) for (i = 0; i < catchRegions->count; i++) fcBufFmt(&sb, "%s\n", DebugCatchWrapper(g, f, CatchName(g, f, (FgRegion*)catchRegions->items[i])));
    if (f->cabi && !f->numberCopy) fcBufStr(&sb, CAbiWrapper(g, f, f->cabi));   /* (a copy for numbers is only called with them) */
    if (!f->numberCopy) fcBufStr(&sb, CExportCode(g, f));
    if (!streq0(defName, f->name)) {
        FcList* args = fcListNew(g->c);
        FcList* pn = fgParamNames(g, f);
        if (f->kind == FK_FireBody) fcListAdd(g->c, args, (void*)"args");
        for (i = 0; i < pn->count; i++) fcListAdd(g->c, args, pn->items[i]);
        fcBufFmt(&sb, "%s\n", fgSignature(g, f));
        if (dbg) fcBufFmt(&sb, "%s\n", DebugWrapper(g, f, fcFmt(g->c, "%s(%s)", defName, fgJoin(g->c, args, ", "))));
        else fcBufFmt(&sb, f->kind == FK_FireBody ? "{ %s(%s); }\n" : "{ return %s(%s); }\n", defName, fgJoin(g->c, args, ", "));
    }
    {
        /* (the fixpoint generates the function again in every round: its text lives in memory of its own - the text of the round before is kept when it
         * is the same, freed when it is not; the file takes it when it is put together, FgFuncTextDone) */
        FcBuf text = {0};
        PointerArgsTo(sb.p ? sb.p : "", &text);
        fcBufFree(&sb);
        if (f->codeOwned && strcmp(f->codeOwned, text.p) == 0) fcBufFree(&text);
        else {
            char* t = (char*)realloc(text.p, text.len + 1);   /* (at its size) */
            free(f->codeOwned);
            f->codeOwned = t ? t : text.p;
        }
        f->codeArgs = f->codeOwned;
        f->code = f->codeArgs;
    }
    fcBufFree(&pre); fcBufFree(&decl); fcBufFree(&post); fcBufFree(&catchCode); fcBufFree(&partsCode);
    fcBufFree(&f->root->code); fcBufFree(&f->root->tail);
    for (i = 0; i < regionsSorted->count; i++) { FgRegion* r = (FgRegion*)regionsSorted->items[i]; fcBufFree(&r->out->code); fcBufFree(&r->out->tail); }
    if (PointerCallsOn && !framed && !dbg && streq0(defName, f->name) && !f->exportName && !f->external && !(f->kind == FK_Main || f->kind == FK_FireBody)) {
        f->code = PointerFunction(g, f->cabi ? CName(g, f) : f->name, f->code, defSignature);
        if (f->cabi && !f->numberCopy) f->code = PointerFunction(g, f->name, f->code, fgSignature(g, f));
        if (f->code != f->codeArgs) f->code = FG_PERM(const char*, fcStr(g->c, f->code));
    }
    NoteCReturn(g, f);
    fbArenaFree(&g->flowArena);
    memset(&g->flowArena, 0, sizeof g->flowArena);
    fcScratchReset(g->tmp.scratch);
    f->entry = NULL;
}

/* The runtime functions that only read a Value take it by its address when it is a variable or a slot (fire_rt.h `leafAliveP`, ...) */
static bool fgIsIdChar(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'; }
static bool fgIsIdStart(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_'; }
static void PointerArgsTo(const char* code, FcBuf* out);
static const char* PointerArgs(FgGen* g, const char* code) {
    FcBuf b = {0};
    PointerArgsTo(code, &b);
    return fcBufDone(g->c, &b);
}
static void PointerArgsTo(const char* code, FcBuf* out) {
    static const struct { const char* name; int n; bool list; } fns[] = {   /* (list: `f(v, ...`, else `f(v)`) */
        { "leafAlive", 9, false }, { "destroyedError", 14, false }, { "retain", 6, false }, { "release", 7, false }, { "truthy", 6, false }, { "objAt", 5, false }, { "ctorEnd", 7, false },
        { "adopt", 5, true }, { "hoistFrom", 9, true }, { "transferTree", 12, true }, { "finishArgs", 10, true }, { "claimToList", 11, true },
    };
    const char* p = code;
    const char* from = code;   /* (the text up to here is written) */
    fcBufStr(out, "");
    while ((p = strchr(p, '(')) != NULL) {
        const char* name = p++;
        const char* e;
        const char* q = p;
        size_t k;
        int n;
        while (name > code && fgIsIdChar(name[-1])) name--;
        n = (int)(p - 1 - name);
        if (n < 5 || n > 14 || !fgIsIdStart(*q)) continue;
        for (k = 0; k < sizeof fns / sizeof fns[0]; k++) if (fns[k].n == n && memcmp(name, fns[k].name, (size_t)n) == 0) break;
        if (k == sizeof fns / sizeof fns[0]) continue;
        while (fgIsIdChar(*q)) q++;
        if (fns[k].list ? q[0] != ',' || q[1] != ' ' : *q != ')') continue;
        e = p;
        fcBufPut(out, from, (size_t)(p - 1 - from));
        fcBufStr(out, "P(&");
        from = e;
        p = q;
    }
    fcBufStr(out, from);
}

/* ---- `#line` ---- */
/* The file name of a source in `#line`: its path; `fire:prelude/N` for the prelude and the preludes of imports, `fire:source/N` for a source without a file. */
static const char* LineFileLiteral(FgGen* g, int sourceIndex) {
    void* v;
    const char* file = NULL;
    const char* nameText;
    const char* literal;
    if (fgIMapTry(g->lineFiles, sourceIndex, &v)) return (const char*)v;
    if (g->program->sourceFiles && sourceIndex < g->program->sourceFiles->count) file = (const char*)g->program->sourceFiles->items[sourceIndex];
    nameText = file ? file : sourceIndex < g->program->firstUserSource ? fcFmt(g->c, "fire:prelude/%d", sourceIndex) : fcFmt(g->c, "fire:source/%d", sourceIndex);
    literal = fcFmt(g->c, "\"%s\"", fgReplace(g->c, fgReplace(g->c, nameText, "\\", "\\\\"), "\"", "\\\""));
    literal = fcStrBeside(g->c, g->lineFiles, literal);   /* (made once) */
    fgIMapPut(g->c, g->lineFiles, sourceIndex, (void*)literal);
    return literal;
}
/* Replaces the markers after the functions with `#line` directives that name the C file and its own line again. */
/* The file a `#line` line names (`#line N "file"`): its quoted text (with the quotes) and its length; NULL when the line is no such directive */
static const char* fgLineFileOf(const char* p, const char* next, size_t* n) {
    const char* q;
    const char* e;
    if (strncmp(p, "#line ", 6) != 0) return NULL;
    for (q = p + 6; q < next && *q >= '0' && *q <= '9'; q++) {}
    if (q == p + 6 || q + 1 >= next || q[0] != ' ' || q[1] != '"') return NULL;
    for (e = q + 2; e < next && *e != '"'; e++) if (*e == '\\' && e + 1 < next) e++;
    if (e >= next) return NULL;
    *n = (size_t)(e + 1 - (q + 1));
    return q + 1;
}
/* (a directive of the preprocessor that may leave the file the next `#line` would keep unknown: a conditional - its group may be skipped, the `#line`s in it
 * are not seen - or an `#include`) */
static bool fgLineFileForgets(const char* p) {
    while (*p == ' ' || *p == '\t') p++;
    if (*p != '#') return false;
    p++;
    while (*p == ' ' || *p == '\t') p++;
    return strncmp(p, "if", 2) == 0 || strncmp(p, "el", 2) == 0 || strncmp(p, "endif", 5) == 0 || strncmp(p, "include", 7) == 0;
}
/* Whether the next line of C may join this one (the last pass, fgResolveLineResetsTo): not a directive or an empty line, not with a line comment, not
 * continued with a backslash, not starting or ending inside a block comment. `inComment`: inside a block comment at its start, and then at its end; the
 * scan knows string and character literals. */
static bool fgLineJoinable(const char* p, const char* end, bool* inComment) {
    bool in = *inComment, ok = !in;
    const char* q = p;
    while (q < end && (*q == ' ' || *q == '\t')) q++;
    if (q == end || *q == '#') ok = false;
    for (; q < end; q++) {
        if (in) { if (q[0] == '*' && q + 1 < end && q[1] == '/') { in = false; q++; } continue; }
        if (*q == '"' || *q == '\'') {
            char quote = *q;
            for (q++; q < end && *q != quote; q++) if (*q == '\\' && q + 1 < end) q++;
            if (q >= end) { ok = false; break; }
            continue;
        }
        if (q[0] == '/' && q + 1 < end && q[1] == '/') { ok = false; break; }
        if (q[0] == '/' && q + 1 < end && q[1] == '*') { in = true; q++; }
    }
    if (in || (end > p && end[-1] == '\\')) ok = false;
    *inComment = in;
    return ok;
}
#define LineJoinMax 4000   /* (the longest line the pass makes by joining: far below the limits of the compilers) */
/* The last pass on the text of a file: each reset marker becomes `#line` with the file's own name and line again, and a `#line` that names the file the one
 * before it named keeps only its number (C: `#line n` keeps the presumed file) - the lines of a function are in one file, its name once. The file of a `#line`
 * is known only up to a conditional or an #include (fgLineFileForgets): the next one names it again.
 * The generator writes a `#line` before each line of C of an instruction (all of them on its fire line). Here a `#line n` that only repeats the line the
 * line of C before it is on goes, and the next line of C joins that one (after a space): each statement keeps its fire line, the lines after them keep
 * theirs (gdb, the messages of the compiler). Not joined: a directive, a line in or with a comment, a continued line, past LineJoinMax. A `#line` right
 * before another one (an instruction without code) goes as well - it names no line (the file it names passes to the next one). */
static void fgResolveLineResetsTo(const char* text, const char* fileName, FcBuf* result) {
    size_t ml = strlen(LineResetMarker);
    int outNo = 0;              /* (the lines written so far) */
    const char* p = text;
    const char* known = NULL;   /* (the quoted name the last `#line` gave, NULL: not known) */
    size_t knownLen = 0;
    FcBuf self = {0};           /* (the quoted name of the file itself: what a reset names) */
    bool inComment = false;
    /* the `#line` not written yet (pendNo > 0): its number, and the quoted name it gives (NULL: none) */
    int pendNo = 0;
    const char* pendFile = NULL;
    size_t pendLen = 0;
    /* the line written last: its presumed line (lastKnown: the number is known - not after a conditional), whether the next one may join it, where it starts */
    int lastLine = 0;
    bool lastKnown = true, lastJoinable = false;
    size_t lastStart = 0;
    fcBufFmt(&self, "\"%s\"", fileName);
    while (*p) {
        const char* end = strchr(p, '\n');
        const char* next = end ? end + 1 : p + strlen(p);
        const char* lineEnd = end ? end : next;
        const char* file;
        size_t n = 0;
        if (strncmp(p, LineResetMarker, ml) == 0) {
            pendNo = 0;   /* (a `#line` right before it names no line) */
            if (known && knownLen == self.len && memcmp(known, self.p, knownLen) == 0) fcBufFmt(result, "#line %d\n", outNo + 2);
            else fcBufFmt(result, "#line %d %s\n", outNo + 2, self.p);
            known = self.p; knownLen = self.len;
            outNo++; lastLine = outNo; lastKnown = true; lastJoinable = false;
        }
        else if ((file = fgLineFileOf(p, next, &n)) != NULL || (strncmp(p, "#line ", 6) == 0 && p[6] >= '0' && p[6] <= '9')) {
            const char* rest = file ? file + n : p + 6;   /* (what follows the number or the name: a comment) */
            int no = atoi(p + 6);
            if (!file) {
                while (rest < lineEnd && *rest >= '0' && *rest <= '9') rest++;
                if (pendNo > 0) { file = pendFile; n = pendLen; }   /* (the name of the one before it, not written) */
            }
            while (rest < lineEnd && (*rest == ' ' || *rest == '\t')) rest++;
            pendNo = no; pendFile = file; pendLen = n;
            if (rest < lineEnd) {
                /* with a comment (a debug build): written now, the name only when it changes */
                if (file && !(known && knownLen == n && memcmp(known, file, n) == 0)) {
                    fcBufFmt(result, "#line %d ", no); fcBufPut(result, file, n); fcBufChar(result, ' ');
                    known = file; knownLen = n;
                }
                else fcBufFmt(result, "#line %d ", no);
                fcBufPut(result, rest, (size_t)(lineEnd - rest));
                if (end) fcBufChar(result, '\n');
                outNo++; lastLine = no - 1; lastKnown = true; lastJoinable = false;
                pendNo = 0;
            }
        }
        else {
            bool wasIn = inComment;
            bool joinable = fgLineJoinable(p, lineEnd, &inComment);
            bool sameFile = pendFile == NULL || (known && knownLen == pendLen && memcmp(known, pendFile, pendLen) == 0);
            const char* t = p;
            while (t < lineEnd && (*t == ' ' || *t == '\t')) t++;
            if (pendNo > 0 && lastJoinable && lastKnown && lastLine == pendNo && sameFile && !wasIn && t < lineEnd && *t != '#'
                && result->len > lastStart && result->p[result->len - 1] == '\n' && (size_t)(lineEnd - t) + (result->len - lastStart) < LineJoinMax) {
                /* the same fire line as the line before it: joins it */
                result->len--;
                fcBufChar(result, ' ');
                fcBufPut(result, t, (size_t)(lineEnd - t));
                if (end) fcBufChar(result, '\n');
                lastJoinable = joinable;
            }
            else {
                if (pendNo > 0) {
                    if (pendFile && !sameFile) {
                        fcBufFmt(result, "#line %d ", pendNo); fcBufPut(result, pendFile, pendLen); fcBufChar(result, '\n');
                        known = pendFile; knownLen = pendLen;
                    }
                    else fcBufFmt(result, "#line %d\n", pendNo);
                    outNo++; lastLine = pendNo - 1; lastKnown = true;
                }
                lastStart = result->len;
                fcBufPut(result, p, (size_t)(lineEnd - p));
                if (end) fcBufChar(result, '\n');
                outNo++; lastLine++;
                lastJoinable = joinable;
            }
            pendNo = 0;
            if (fgLineFileForgets(p)) { known = NULL; lastKnown = false; lastJoinable = false; }
        }
        p = next;
    }
    if (pendNo > 0) {   /* (a `#line` at the very end: kept as it was) */
        if (pendFile && !(known && knownLen == pendLen && memcmp(known, pendFile, pendLen) == 0)) { fcBufFmt(result, "#line %d ", pendNo); fcBufPut(result, pendFile, pendLen); }
        else fcBufFmt(result, "#line %d", pendNo);
        if (text[0] && text[strlen(text) - 1] == '\n') fcBufChar(result, '\n');
    }
    fcBufFree(&self);
}
static const char* ResolveLineResets(FgGen* g, const char* text, const char* fileName) {
    FcBuf result = {0};
    if (!strstr(text, LineResetMarker) && !strstr(text, "#line ")) return text;
    fcBufStr(&result, "");
    fgResolveLineResetsTo(text, fileName, &result);
    return fcBufDone(g->c, &result);
}
/* (the same on the text of a buffer: the buffer gets the result) */
static void ResolveLineResetsInto(FgGen* g, FcBuf* b, const char* fileName) {
    FcBuf result = {0};
    (void)g;
    fcBufStr(b, "");
    if (!strstr(b->p, LineResetMarker) && !strstr(b->p, "#line ")) return;
    fcBufStr(&result, "");
    fgResolveLineResetsTo(b->p, fileName, &result);
    fcBufFree(b);
    *b = result;
}

/* ---- Exceptions: unwinding, landing sites, return through `finally` ---- */
static FgRegion* GetRegion(FgGen* g, FgFunc* f, int template_, FgFlow* st) {
    void* v;
    FgRegion* region;
    FcHandler* t;
    int i;
    if (fgIMapTry(f->regions, template_, &v)) return (FgRegion*)v;
    t = (FcHandler*)f->chunk->handlers->items[template_];
    region = (FgRegion*)fcAlloc(g->c, sizeof *region);
    region->template_ = template_;
    region->outer = st->region;
    region->reg = fgFlowClone(g, st);
    region->catchScopeId = f->chunk->len + template_;
    region->hasFinally = t->finallyAddr >= 0;
    region->hasFinallyAddr = t->finallyAddr >= 0;
    region->finallyAddr = t->finallyAddr;
    region->start = region->end = -1;
    region->tempsOf = NoScope;
    region->exitLabels = fcDictNew(g->c, FC_KEY_STR);
    region->out = fgOutNew(g);
    region->slotNames = fcDictNew(g->c, FC_KEY_STR);
    region->catchCount = t->catchAddrs->count;
    region->catches = (FgCatch*)fcAlloc(g->c, sizeof(FgCatch) * (size_t)(region->catchCount + 1));
    for (i = 0; i < region->catchCount; i++) { region->catches[i].type = (const char*)t->catchTypes->items[i]; region->catches[i].addr = FC_VALI(t->catchAddrs->items[i]); }
    if (region->catchCount > 0) {
        FgInstr* before;
        region->start = region->catches[0].addr;
        before = &f->decoded.p[f->indexOf[region->start] - 2];
        if (before->op != OP_Jump) FG_NOTSUP("unexpected layout of a try statement in %s", f->name);
        region->end = before->a[0];
    }
    fgIMapPut(g->c, f->regions, template_, region);
    return region;
}
/* The state while a catch block runs: the registers of the `try` are there, only its `finally` is still armed. */
static FgFlow* LandingFlow(FgGen* g, FgRegion* region) {
    FgFlow* flow = fgFlowClone(g, region->reg);
    if (region->hasFinally) fgFlowPushHandler(g, flow, region, true);
    return flow;
}
/* The variables that belong to a scope of the function (parameters and base-scope locals for the function scope). */
/* (a list of the chunk's time, FG_TMP: its callers only read it) */
static FcList* ScopeVariables(FgGen* g, FgFunc* f, int scopeId, FcDict* locals) {
    FcList* l = fcListNew(FG_TMP);
    FcList* sorted;
    int i;
    if (scopeId == GlobalScope) return l;
    sorted = fgSortedLocals(g, locals);
    if (scopeId == FunctionScope) {
        for (i = 0; i < fgParamLike(f); i++) fcListAdd(FG_TMP, l, (void*)fcFmt(FG_TMP, "P%d", i));
        for (i = 0; i < sorted->count; i++) { const char* s = (const char*)sorted->items[i]; if (s[0] == 'P' && atoi(s + 1) >= fgParamLike(f)) fcListAdd(FG_TMP, l, (void*)s); }
        return l;
    }
    {
        char prefix[32];
        snprintf(prefix, sizeof prefix, "B%d_", scopeId);
        for (i = 0; i < sorted->count; i++) if (fcStartsWith((const char*)sorted->items[i], prefix)) fcListAdd(FG_TMP, l, sorted->items[i]);
    }
    return l;
}
/* Leaves the scopes [downTo, fromCount) of `st` (innermost first) */
static void ReleaseScopes(FgGen* g, FgFunc* f, FgFlow* st, int fromCount, int downTo, bool reset, FcDict* locals, FgEmit* emit, const char* transfer) {
    int i, k;
    if (transfer) {
        FcList* leaving = fcListNew(g->c);
        for (i = fromCount - 1; i >= downTo; i--) {
            if (fgISetHas(g->c, f->needsList, TempOf(st->scopes[i].id))) fcListAdd(g->c, leaving, (void*)fcFmt(g->c, "&%s", ListName(g, TempOf(st->scopes[i].id))));
            if (fgISetHas(g->c, f->needsList, st->scopes[i].id)) fcListAdd(g->c, leaving, (void*)fcFmt(g->c, "&%s", ListName(g, st->scopes[i].id)));
        }
        if (leaving->count > 0) EMIT(emit, "{ %stransferTree(%s, T_, %d); }", CArray(g, "OwnList*", "T_", leaving), transfer, leaving->count);
    }
    for (i = fromCount - 1; i >= downTo; i--) {
        int id = st->scopes[i].id;
        FcList* vars;
        if (st->region && id == st->region->catchScopeId && i == fgRegionScopeBase(st->region)) {
            st->region->deferCatchRelease = true;
            if (!transfer) {   /* (a `resume` of its own throw ends the handler at once: the scope does not wait for the landing, the throw site goes on) */
                EMITS(emit, "if (resumeHere()) {");
                EmitLeave(g, f, id, emit);
                vars = ScopeVariables(g, f, id, locals);
                for (k = 0; k < vars->count; k++) { const char* v = (const char*)vars->items[k]; if (VarRef(g, VarKey(g, f, v))) EMIT(emit, "    release(%s); %s = Undef();", v, v); }
                EMITS(emit, "}");
            }
            continue;
        }
        EmitLeave(g, f, id, emit);
        vars = ScopeVariables(g, f, id, locals);
        for (k = 0; k < vars->count; k++) {
            const char* v = (const char*)vars->items[k];
            if (VarRef(g, VarKey(g, f, v))) EMIT(emit, emit->cold ? (reset ? "releaseCounted(%s); %s = Undef();" : "releaseCounted(%s);") : reset ? "release(%s); %s = Undef();" : "release(%s);", v, v);
        }
    }
}
/* The end of the program: the global scope is released like any other (destructors run), then what the globals hold. */
static void HaltCode(FgGen* g, FgFunc* f, FgEmit* emit) {
    int n, i, *items;
    if (f->kind == FK_FireBody) {
        if (fgSmallReserve(g) > 0) EMITS(emit, "if (FIRE_UNLIKELY(g_guard)) (void)fire_oomPoll();");
        EMITS(emit, "g_leaving = 1;");
        if (fgISetHas(g->c, f->needsList, TempOf(GlobalScope))) EMIT(emit, "leaveT(&%s);", ListName(g, TempOf(GlobalScope)));
        EMITS(emit, "leave(&OG);");
        items = fgISetItems(g->c, f->threadVars, true, &n);
        for (i = 0; i < n; i++) if (VarRef(g, VarKey(g, f, fcFmt(g->c, "T%d", items[i])))) EMIT(emit, "release(T%d);", items[i]);
        return;
    }
    if (fgSmallReserve(g) > 0) EMITS(emit, "if (FIRE_UNLIKELY(g_guard)) (void)fire_oomPoll();");   /* (an OutOfMemoryException that no safe point threw is not lost) */
    if (g->usesThreads) EMITS(emit, "mainFinish();");
    if (DebugBuild && !LibraryRole) EMITS(emit, "fire_dbgEnding();");
    if (g->collectStats && !Modular) EMITS(emit, "fire_heapReport();");
    if (g->usesExceptions) {
        /* (the globals are destroyed now: a destructor that throws stops the program - unless it ends because of an exception already: then the unwinding is on while they
         * are destroyed - mainFinish ended it - and what a destructor throws is reported and dropped, SPEC 7.6) */
        EMITS(emit, "g_halting = 1;");
        if (g->usesThreads) EMITS(emit, "if (g_failExit) unwindTo(UW_LEAVE, NULL, Undef(), 0);");
    }
    EmitLeave(g, f, GlobalScope, emit);
    if (g->openWorld) EMITS(emit, "firePluginsEnd();");   /* (then the scopes of the plugins it loaded, in their order - docs/spec/PLUGINS.md) */
    {
        /* (the globals in the order of their slots: the main program's own variables among them, as before they were the variables of the program) */
        int pn, *promoted = fgISetItems(g->c, g->promotedGlobals, true, &pn), p = 0;
        items = fgISetItems(g->c, g->globals, true, &n);
        i = 0;
        while (i < n || p < pn) {
            bool takePromoted = p < pn && (i >= n || promoted[p] < items[i]);
            if (takePromoted) {
                if (!fgISetHas(g->c, g->sharedGlobals, promoted[p]) && VarRef(g, VarKey(g, f, fcFmt(g->c, "BG%d", promoted[p])))) EMIT(emit, "release(BG%d);", promoted[p]);
                p++;
            } else {
                if (VarRef(g, fcFmt(g->c, "G%d", items[i]))) EMIT(emit, "release(G%d);", items[i]);
                i++;
            }
        }
    }
    {
        FcList* byIndex = fgByValue(g, g->staticFields);
        for (i = 0; i < byIndex->count; i++) {
            FcList* parts = fgSplit(g->c, (const char*)((FcDictEntry*)byIndex->items[i])->key, '\x01');
            const char* sfv = StaticFieldVar(g, (const char*)parts->items[0], (const char*)parts->items[1]);
            if (VarRef(g, sfv)) EMIT(emit, "release(%s);", sfv);
        }
    }
}
/* The code that runs when something is unwinding through this point; returns the label. */
static const char* ExitLabel(FgGen* g, FgFunc* f, FgFlow* st, FcDict* locals) {
    FgOut* o = OutOf(f, st->region);
    FcBuf body = {0};
    FgEmit e = fgEmitTo(&body, "    ");
    FgHEntry* local = st->handlerCount > 0 && st->handlers[st->handlerCount - 1].region->outer == st->region ? &st->handlers[st->handlerCount - 1] : NULL;
    int baseCount = st->region ? fgRegionScopeBase(st->region) : (fgIsTop(f) ? 1 : 0);
    int downTo = local ? fgRegionScopeBase(local->region) : baseCount;
    const char* text;
    void* v;
    int id;
    fcBufStr(&body, "");
    e.cold = !fgIsTop(f);   /* (the end of the main program goes through its exits as well) */
    if (st->scopeCount > downTo) {
        FgFlow* outer;
        ReleaseScopes(g, f, st, st->scopeCount, st->scopeCount - 1, local != NULL || st->region != NULL, locals, &e, NULL);
        outer = fgFlowClone(g, st);
        outer->scopeCount--;
        EMIT(&e, "goto %s;", ExitLabel(g, f, outer, locals));
    }
    else ReleaseScopes(g, f, st, st->scopeCount, downTo, local != NULL || st->region != NULL, locals, &e, NULL);
    if (st->scopeCount > downTo) {}
    else if (local) EMIT(&e, "goto LAND%d;", local->region->template_);
    else if (st->region) EMITS(&e, "return;");
    else if (fgIsTop(f)) { HaltCode(g, f, &e); EMITS(&e, "return;"); }
    else { if (f->accTrack) EMITS(&e, "if (g_acc.top > ACCB) g_acc.top = ACCB;"); EMIT(&e, "return %s;", UndefReturnOf(f->cabi)); }
    text = fcBufDone(FG_TMP, &body);   /* (a key of the exits of this chunk, copied into its tail) */
    if (fcDictTry(o->exits, text, &v)) id = FC_VALI(v);
    else {
        id = fcDictCount(o->exits);
        fcDictPut(o->exits, text, FC_IVAL(id));
        fcBufFmt(&o->tail, "U%d:;\n", id);
        fcBufStr(&o->tail, text);
    }
    return fcFmt(g->c, "U%d", id);
}
#include "resumed.c"
/* A `return` of the C variable `r` from the code described by `st`; returns the edges of the flow graph (the entries of the finally blocks). */
typedef struct FgEdges { FgEdge* items; int count, cap; } FgEdges;
static void fgEdgeAdd(FgGen* g, FgEdges* es, int addr, FgFlow* st) {
    if (es->count == es->cap) { int cap = es->cap ? es->cap * 2 : 4; FgEdge* n = (FgEdge*)fgFlowAlloc(g, sizeof(FgEdge) * (size_t)cap); if (es->count) memcpy(n, es->items, sizeof(FgEdge) * (size_t)es->count); es->items = n; es->cap = cap; }
    es->items[es->count].addr = addr; es->items[es->count].state = st; es->count++;
}
static void ReturnSeq(FgGen* g, FgFunc* f, FgFlow* st, bool rIsRef, bool retain, FgEmit* emit, FcDict* locals, FgEdges* edges) {
    bool isCtor = f->kind == FK_Ctor;
    const char* transfer = isCtor ? NULL : "r";
    bool accPull;
    int hi;
    FgEmit none = fgEmitTo(NULL, NULL);
    if (!emit) emit = &none;
    if (retain && rIsRef && !isCtor) EMITS(emit, "retain(r);");
    accPull = f->accTrack && !isCtor && st->scopeCount > 0;
    if (accPull) EMIT(emit, "accReturn(r, self, ACCB, &%s, false);", ListName(g, st->scopes[0].id));
    for (hi = st->handlerCount - 1; hi >= 0 && st->handlers[hi].region->outer == st->region; hi--) {
        FgRegion* region = st->handlers[hi].region;
        int fin;
        uint64_t below;
        FgFlow* fs;
        if (!st->handlers[hi].finOnly) EMITS(emit, "popHandler();");
        if (!region->hasFinally) continue;
        fin = region->finallyAddr;
        ReleaseScopes(g, f, st, st->scopeCount, fgRegionScopeBase(region), true, locals, emit, transfer);
        EMIT(emit, "%s = r; %s = Int(2); goto L%d;", SlotName(g, st->region, fgRegionDepthBase(region)), SlotName(g, st->region, fgRegionDepthBase(region) + 1), fin);
        fgISetAdd(g->c, f->finReturn, fin);
        below = fgRegionDepthBase(region) >= 64 ? ~0ULL : (1ULL << fgRegionDepthBase(region)) - 1;
        fs = fgFlowNew(g);
        fs->depth = fgRegionDepthBase(region) + 2;
        fs->scopes = (FgScope*)fgFlowDup(g, st->scopes, sizeof(FgScope) * (size_t)fgRegionScopeBase(region)); fs->scopeCount = fs->scopeCap = fgRegionScopeBase(region);
        fs->handlers = (FgHEntry*)fgFlowDup(g, st->handlers, sizeof(FgHEntry) * (size_t)hi); fs->handlerCount = fs->handlerCap = hi;
        fs->region = st->region;
        fs->fins = (int*)fgFlowDup(g, region->reg->fins, sizeof(int) * (size_t)region->reg->finCount); fs->finCount = fs->finCap = region->reg->finCount;
        fs->refs = (st->refs & below) | (rIsRef && fgRegionDepthBase(region) < 64 ? 1ULL << fgRegionDepthBase(region) : 0);
        fgEdgeAdd(g, edges, fin, fs);
        return;
    }
    if (!st->region) {
        if (f->accTrack) EMITS(emit, "if (g_acc.top > ACCB) g_acc.top = ACCB;");
        ReleaseScopes(g, f, st, st->scopeCount, 0, false, locals, emit, transfer);
        EMITS(emit, isCtor ? "return self;" : "return r;");
    } else {
        ReleaseScopes(g, f, st, st->scopeCount, fgRegionScopeBase(st->region), true, locals, emit, transfer);
        EMIT(emit, "exitReturn(&H%d, r); return;", st->region->template_);
        st->region->returnExit = true;
        ReturnSeq(g, f, LandingFlow(g, st->region), true, false, NULL, locals, edges);
    }
}
/* The scope of the catch blocks of `r`, after the scopes of the throw site */
static void LeaveCatchScope(FgGen* g, FgFunc* f, FgRegion* r, FcDict* locals, FgEmit* e) {
    FcList* vars;
    int k;
    EmitLeave(g, f, r->catchScopeId, e);
    vars = ScopeVariables(g, f, r->catchScopeId, locals);
    for (k = 0; k < vars->count; k++) { const char* v = (const char*)vars->items[k]; if (VarRef(g, VarKey(g, f, v))) EMIT(e, "release(%s); %s = Undef();", v, v); }
}
/* Where unwinding arrives at the function that owns a `try` */
static void Landing(FgGen* g, FgFunc* f, FgRegion* r, FcDict* locals) {
    FgOut* o = OutOf(f, r->outer);
    int t = r->template_, i, k;
    FcBuf lt = {0};
    FgEmit e = fgEmitTo(&lt, "    ");
    FgFlow* reg = r->reg;
    const char* exit;
    fcBufFmt(&lt, "LAND%d: FIRE_UNUSED_LABEL;\n", t);
    if (r->tempsOf != NoScope && fgISetHas(g->c, f->needsList, TempOf(r->tempsOf)))
        EMIT(&e, "if (g_unwind.kind == UW_JUMP && g_unwind.target == &H%d) leaveTempsAfter(&%s, %s);", t, ListName(g, TempOf(r->tempsOf)), r->tempsMarked ? fcFmt(g->c, "HT%d", t) : "NULL");
    if (r->deferCatchRelease) LeaveCatchScope(g, f, r, locals, &e);
    if (fcDictCount(r->exitLabels) > 0) {
        int n, *labels = fgISetItems(g->c, r->exitLabels, true, &n);
        EMIT(&e, "if (g_unwind.kind == UW_JUMP && g_unwind.target == &H%d) {", t);
        EMITS(&e, "    uint32_t lab = g_unwind.label; clearUnwind();");
        EMITS(&e, "    switch (lab) {");
        for (i = 0; i < n; i++) {
            int target = labels[i];
            FgFlow* te = f->entry[f->indexOf[target] - 1];
            bool here;
            FgEmit inner = fgEmitTo(&lt, "            ");
            if (!te) FG_NOTSUP("catch block leaves to unreachable code (%s)", f->name);
            here = te->region == r->outer;
            EMIT(&e, "    case %d: {", target);
            ReleaseScopes(g, f, reg, reg->scopeCount, here ? te->scopeCount : r->outer ? fgRegionScopeBase(r->outer) : 0, true, locals, &inner, NULL);
            if (here) {
                /* (what the `try` block and its catch block made is destroyed now: there may be room for the reserve again) */
                if (fgOomPolls(g))
                    for (k = 0; k < r->catchCount; k++) if (fgTakesOom(r->catches[k].type)) { EMITS(&e, "        if (FIRE_UNLIKELY(g_guard)) fire_oomRetake();"); break; }
                for (k = fgRegionDepthBase(r); k < te->depth; k++) EMIT(&e, "        %s = g_unwind.regs[%d];", SlotName(g, r->outer, k), k - fgRegionDepthBase(r));
                EMIT(&e, "        goto L%d;", target);
            }
            else EMIT(&e, "        exitJump(&H%d, %d); return;", r->outer->template_, target);
            EMITS(&e, "    }");
        }
        EMITS(&e, "    default: fatal(\"internal error: unknown landing label\");");
        EMITS(&e, "    }");
        EMITS(&e, "}");
    }
    if (r->returnExit) {
        FgEdges edges = {0};
        FgEmit inner = fgEmitTo(&lt, "        ");
        EMIT(&e, "if (g_unwind.kind == UW_RETURN && g_unwind.target == &H%d) {", t);
        EMITS(&e, "    Value r = g_unwind.value; (void)r; clearUnwind();");
        ReturnSeq(g, f, LandingFlow(g, r), true, false, &inner, locals, &edges);
        EMITS(&e, "}");
    }
    exit = ExitLabel(g, f, reg, locals);
    if (g->usesThreads) {
        EMITS(&e, "if (g_unwind.kind == UW_LEAVE) {");
        EMIT(&e, "    g_handlers = H%d.prev;", t);
        if (r->hasFinally) EMIT(&e, "    clearUnwind(); %s = Undef(); %s = Int(4); goto L%d;", SlotName(g, r->outer, fgRegionDepthBase(r)), SlotName(g, r->outer, fgRegionDepthBase(r) + 1), r->finallyAddr);
        else EMIT(&e, "    goto %s;", exit);
        EMITS(&e, "}");
    }
    EMIT(&e, "if (g_unwind.kind == UW_RETHROW && g_unwind.target == &H%d) {", t);
    EMITS(&e, "    Value x = g_unwind.value; clearUnwind();");
    if (r->hasFinally) EMIT(&e, "    %s = x; %s = Int(1); goto L%d;", SlotName(g, r->outer, fgRegionDepthBase(r)), SlotName(g, r->outer, fgRegionDepthBase(r) + 1), r->finallyAddr);
    else { EMITS(&e, "    throwValue(x, false);"); EMIT(&e, "    goto %s;", exit); }
    EMITS(&e, "}");
    EMIT(&e, "goto %s;", exit);
    fcBufPut(&o->tail, lt.p, lt.len);
    fcBufFree(&lt);
}

static const char* Var(FgGen* g, FgFlow* st, int depth, int slot, FcDict* locals) {
    int scopeIndex = st->scopeCount - 1 - depth, id;
    const char* v;
    if (scopeIndex < 0) FG_NOTSUP("access to a variable outside of the function (closures are not supported yet)");
    id = st->scopes[scopeIndex].id;
    if (id == GlobalScope) return GlobalVar(g, slot, locals);
    v = id == FunctionScope ? fcFmt(g->c, "P%d", slot) : fcFmt(g->c, "B%d_%d", id, slot);
    fcSetAdd(locals, v);
    return v;
}

/* ---- the scalar shadows, the aliases ---- */
static bool ScalarVarOf(FgGen* g, FgFunc* f, const char* v) {
    int type;
    if (!ScalarsOn) return false;
    if (v[0] == 'B') {}
    else if (v[0] == 'P') {
        int pi = atoi(v + 1);
        if (!(pi >= fgParamLike(f) || (f->cabi && pi < f->cabi->paramCount && f->cabi->paramType[pi] != 0))) return false;
    }
    else return false;
    if (!fgVarTypeTry(g, VarKey(g, f, v), &type)) return false;
    if (!(IsNarrowIntType(type) || KindOfType(type) == KindWord || KindOfType(type) == KindFloat)) return false;
    return !VarRef(g, VarKey(g, f, v));
}
static const char* ScalarName(FgGen* g, FgFunc* f, FgFlow* st, int k) {
    int kind = BaseKindOfType(st->types[k]);
    const char* name = fcFmt(g->c, "%s%s", SlotName(g, st->region, k), kind == KindBool ? "_b" : kind == KindWord ? "_w" : kind == KindFloat ? "_f" : "_n");
    if (!fcDictHas(f->scalars, name)) fcDictPut(f->scalars, name, (void*)ScalarCType(kind));
    else *fcDictRef(f->scalars, name) = (void*)ScalarCType(kind);
    return name;
}
/* The Value of a scalar `c` of the kind (its unit is static: the type's). */
static const char* ScalarValueOf(FgGen* g, int kind, int unit, const char* c) {
    switch (kind) {
        case KindBool: return fcFmt(g->c, "Bool(%s)", c);
        case KindWord: return fcFmt(g->c, "WordV((uint64_t)%s)", c);
        case KindFloat: return unit == 0 ? fcFmt(g->c, "Float(%s)", c) : fcFmt(g->c, "Float(%s, %s)", c, UnitC(g, unit));
        default: return unit == 0 ? fcFmt(g->c, "Int(%s)", c) : fcFmt(g->c, "Int(%s, %s)", c, UnitC(g, unit));
    }
}
/* Slot k gets its Value from its scalar shadow (and is a Value again). */
static void Materialize(FgGen* g, FgFunc* f, FgFlow* st, int k, FgEmit* emit) {
    const char* shadow;
    int kind;
    if (k < 0 || k >= 64 || ((st->scalar >> k) & 1) == 0) return;
    shadow = ScalarName(g, f, st, k);
    st->scalar &= ~(1ULL << k);
    kind = BaseKindOfType(st->types[k]);
    EMIT(emit, "%s = %s;", SlotName(g, st->region, k), ScalarValueOf(g, kind, UnitOfType(st->types[k]), shadow));
}
/* Slot k gets the value of the variable it is an alias of (and is a Value of its own again). */
static void MaterializeAlias(FgGen* g, FgFlow* st, int k, FgEmit* emit) {
    const char* variable;
    if (k < 0 || k >= 64 || !(variable = st->alias[k])) return;
    st->alias[k] = NULL;
    EMIT(emit, "%s = %s;", SlotName(g, st->region, k), variable);
}
/* Every alias slot (only those of `variable`, when given: it is about to be written) becomes a Value of its own. */
static void MaterializeAliases(FgGen* g, FgFlow* st, FgEmit* emit, const char* variable) {
    int k;
    for (k = 0; k < 64; k++) if (st->alias[k] && (!variable || streq0(st->alias[k], variable))) MaterializeAlias(g, st, k, emit);
}
/* The C that sets the helpers of a variable in Flow.Arrays from its array */
static const char* ArrayCheckText(FgGen* g, const char* v, int elem) {
    if (g->usesThreads)
        return fcFmt(g->c, "{ Arr* ra_ = NULL; %s_ok = %s.kind == K_Array && leafAlive(%s) && (ra_ = arrOf(%s))->typed && ra_->typed->packed && ra_->typed->elem == %d; %s_dom = false; if (%s_ok) { %s_a = ra_; %s_len = ra_->length; %s_d = ra_->typed->data; %s_dom = (FIRE_FLAGS_READ(&ra_->h) & 64) != 0; %s_seen = fire_domSeen(); } }",
            v, v, v, v, elem, v, v, v, v, v, v, v);
    return fcFmt(g->c, "{ Arr* ra_ = NULL; %s_ok = %s.kind == K_Array && leafAlive(%s) && (ra_ = arrOf(%s))->typed && ra_->typed->packed && ra_->typed->elem == %d; if (%s_ok) { %s_a = ra_; %s_len = ra_->length; %s_d = ra_->typed->data; } }",
        v, v, v, v, elem, v, v, v, v);
}
static const char* ArrayRecheckText(FgGen* g, const char* v, int elem) { return fcFmt(g->c, "if (FIRE_UNLIKELY(%s_dom) && FIRE_DOM_STALE(%s_seen)) %s", v, v, ArrayCheckText(g, v, elem)); }
static int fgKnownArrayElem(FgGen* g, FgFunc* f, const char* v) { void* e; return fcDictTry(g->knownArrayElem, fcFmt(g->c, "%p\x01%s", (void*)f, v), &e) ? FC_VALI(e) - 1 : 0; }
static void fgSetKnownArrayElem(FgGen* g, FgFunc* f, const char* v, int elem) {
    const char* key = fcFmt(g->c, "%p\x01%s", (void*)f, v);
    if (fcDictHas(g->knownArrayElem, key)) *fcDictRef(g->knownArrayElem, key) = FC_IVAL(elem + 1); else fcDictPut(g->knownArrayElem, key, FC_IVAL(elem + 1));
}
static bool IsLoopJump(int op) {
    return op == OP_Jump || op == OP_JumpIfFalse || op == OP_JumpIfFalsePeek || op == OP_JumpIfTruePeek || op == OP_JumpIfNotLt || op == OP_JumpIfNotLtEq
        || op == OP_JumpIfNotGt || op == OP_JumpIfNotGtEq || op == OP_JumpIfNotEq || op == OP_JumpIfNotNotEq;
}
/* Can a run of the loop `from`..`to` (addresses) allocate? Without a call, `new`, a text being made it cannot, and its jump back is no safe point for the
 * OutOfMemoryException: one that is pending from before waits for the next. (What is rare is not counted: a string plus a constant number.) */
static bool LoopAllocates(FgFunc* f, int from, int to) {
    int i;
    for (i = f->indexOf[from] - 1; i >= 0 && i < f->decoded.n && f->decoded.p[i].addr <= to; i++) {
        const FgInstr* ins = &f->decoded.p[i];
        switch (ins->op) {
            case OP_Add: case OP_FormatValue: case OP_Call: case OP_CallNative: case OP_CallExtern: case OP_CallMethod: case OP_CallBaseMethod:
            case OP_CallProtoWithThis: case OP_CallStaticMethod: case OP_NewObject: case OP_NewObjectOwned: case OP_NewArray: case OP_NewJagged: case OP_MakeArrayLiteral:
            case OP_MakeArrayLiteralParts: case OP_MakeBuffer: case OP_MakeLambda: case OP_MakeLambdaCapturing: case OP_MethodRef: case OP_CopyValue: case OP_CopyValueOwned:
            case OP_Fire: case OP_AwaitReply: case OP_Probe: return true;
            case OP_ArithLocalConstPop: if (fgConst(f->chunk, ins->a[2])->kind == CK_String) return true; break;
            case OP_ArithGlobalConstPop: if (fgConst(f->chunk, ins->a[1])->kind == CK_String) return true; break;
            default: break;
        }
    }
    return false;
}
/* With the guards every fire function looks at the pending exception at its entry: what is left are the instructions that allocate by themselves. They are known
 * by the types of their operands (`before`: the depth in front of it) - a loop over numbers has none, and nothing is generated at its jump back. */
static bool fgPlainAt(const int* types, int k);
static void NoteAllocation(FgGen* g, FgFunc* f, const FgInstr* ins, const FgFlow* st, int before, bool plainOperands) {
    switch (ins->op) {
        case OP_Add: if (plainOperands) return; break;
        case OP_ArithLocalConstPop: if (fgConst(f->chunk, ins->a[2])->kind != CK_String) return; break;
        case OP_ArithGlobalConstPop: if (fgConst(f->chunk, ins->a[1])->kind != CK_String) return; break;
        case OP_CallNative: case OP_CallExtern: if (st->depth <= before && fgPlainAt(st->types, st->depth - 1)) return; break;
        case OP_FormatValue: case OP_NewObject: case OP_NewObjectOwned: case OP_NewArray: case OP_NewJagged: case OP_MakeArrayLiteral: case OP_MakeArrayLiteralParts:
        case OP_MakeBuffer: case OP_MakeLambda: case OP_MakeLambdaCapturing: case OP_MethodRef: case OP_CopyValue: case OP_CopyValueOwned: break;
        default: return;
    }
    if (!f->allocates) f->allocates = fcDictNew(g->c, FC_KEY_STR);
    fgISetAdd(g->c, f->allocates, ins->addr);
}
/* Is the jump back `from`..`to` a safe point for the OutOfMemoryException? */
static bool OomPollsLoop(FgGen* g, FgFunc* f, int from, int to) {
    int i;
    if (fgSmallReserve(g) > 0) return LoopAllocates(f, from, to);
    if (!f->allocates || !fgOomPolls(g)) return false;
    for (i = f->indexOf[from] - 1; i >= 0 && i < f->decoded.n && f->decoded.p[i].addr <= to; i++) if (fgISetHas(g->c, f->allocates, f->decoded.p[i].addr)) return true;
    return false;
}
static bool SelfNeutral(int op) {
    return op == OP_LoadConst || op == OP_LoadLocal || op == OP_LoadThis || op == OP_LoadGlobal || op == OP_Pop || op == OP_Dup || op == OP_StoreLocal || op == OP_StoreLocalPop
        || op == OP_DeclareLocal || op == OP_ClaimToScope || op == OP_CopyArgs || op == OP_GuardTop || op == OP_GuardLocal || op == OP_GuardLocalType || op == OP_CheckWhere;
}
static bool fgPlainAt(const int* types, int k) { return k >= 0 && k < 64 && types[k] != TypeUnknown && IsPlainType(types[k]); }
static bool fgArrayAt(const int* types, int k) { return k >= 0 && k < 64 && (types[k] & TypeNone) == 0 && (BaseKindOfType(types[k]) == KindArr || BaseKindOfType(types[k]) == KindBuf); }
static bool SelfNeutralHere(int op, const int* types, int depth) {
    switch (op) {
        case OP_Jump: case OP_EnterScope: case OP_JumpIfFalse: case OP_JumpIfFalsePeek: case OP_JumpIfTruePeek: return true;
        case OP_Neg: case OP_LogicalNot: case OP_CheckUnit: return fgPlainAt(types, depth - 1);
        case OP_Add: case OP_Sub: case OP_Mul: case OP_Div: case OP_Mod: case OP_BitAnd:
        case OP_Eq: case OP_NotEq: case OP_EqCase: case OP_Lt: case OP_LtEq: case OP_Gt: case OP_GtEq:
        case OP_JumpIfNotLt: case OP_JumpIfNotLtEq: case OP_JumpIfNotGt: case OP_JumpIfNotGtEq: case OP_JumpIfNotEq: case OP_JumpIfNotNotEq:
            return fgPlainAt(types, depth - 1) && fgPlainAt(types, depth - 2);
        case OP_ArrayGet: return fgArrayAt(types, depth - 2) && fgPlainAt(types, depth - 1);
        case OP_GetField: return fgArrayAt(types, depth - 1);
        default: return false;
    }
}
static bool AnyAlias(const FgFlow* st) { int k; for (k = 0; k < 64; k++) if (st->alias[k]) return true; return false; }
static bool AliasOn(FgGen* g, FgFunc* f) {
    int i;
    if (DebugBuild || f->chunk->handlers->count != 0) return false;
    for (i = 0; i < f->decoded.n; i++) if (f->decoded.p[i].op == OP_AddressOfLocal) return false;
    return true;
}
static bool AliasAware(int op) {
    switch (op) {
        case OP_LoadConst: case OP_LoadLocal: case OP_LoadThis: case OP_LoadGlobal: case OP_Pop: case OP_Dup: case OP_StoreLocal: case OP_StoreLocalPop: case OP_DeclareLocal:
        case OP_StoreGlobal: case OP_StoreGlobalPop: case OP_GetField: case OP_SetField: case OP_SetFieldClaim: case OP_SetFieldOnThis: case OP_GetStaticField:
        case OP_CallMethod: case OP_CallStaticMethod: case OP_CallNative: case OP_NewObject: case OP_CallProtoWithThis: case OP_ClaimToScope: case OP_ReleaseTemps:
        case OP_CopyArgs: case OP_CheckUnit: case OP_GuardTop: case OP_Add: case OP_Sub: case OP_Mul: case OP_Div: case OP_Mod: case OP_Neg: case OP_LogicalNot:
        case OP_Eq: case OP_NotEq: case OP_EqCase: case OP_Lt: case OP_LtEq: case OP_Gt: case OP_GtEq: case OP_Return: return true;
        default: return false;
    }
}
/* Every scalar slot (but `except1`, `except2`) becomes a Value again */
static void MaterializeAll(FgGen* g, FgFunc* f, FgFlow* st, FgEmit* emit, int except1, int except2) {
    int k;
    for (k = 0; k < 64 && st->scalar != 0; k++) if (k != except1 && k != except2) Materialize(g, f, st, k, emit);
}
/* A GuardTop of `defined int` (`float`, `bool`, `word`) whose slot certainly holds such a number already: nothing to check. */
static bool GuardTopProven(const FgFlow* st, const FgInstr* ins) {
    int declared, type;
    if (ins->op != OP_GuardTop || st->depth < 1 || st->depth > 64) return false;
    declared = (ins->a[0] + 1) & 0xFF;
    type = st->types[st->depth - 1];
    /* (a nullable `int`/`float` without a unit: a number of the program of that kind or undefined passes - the loop variable over a List<int> the function made) */
    if (!fgDkIsNonNull(declared)) {
        if (KindOfDeclared(declared) == KindBool) return (type & TypeNone) == 0 && BaseKindOfType(type) == KindBool;
        if (!fgDkIsUnitless(declared) || (type & TypeNone) != 0 || UnitOfType(type) != 0) return false;
        switch (KindOfDeclared(declared)) {
            case KindInt: return BaseKindOfType(type) == KindInt && (type & (NarrowBit | CutBit)) != 0 && !fgDkKeepsWidth(declared);
            case KindFloat: return BaseKindOfType(type) == KindFloat;
            default: return false;
        }
    }
    if (fgDkIsString(declared)) return KindOfType(type) == KindStr;
    switch (KindOfDeclared(declared)) {
        case KindInt: return IsNarrowIntType(type) && !fgDkKeepsWidth(declared);
        case KindFloat: return KindOfType(type) == KindFloat;
        case KindBool: return KindOfType(type) == KindBool;
        case KindWord: return KindOfType(type) == KindWord;
        default: return false;
    }
}
static bool ScalarAware(int op) {
    switch (op) {
        case OP_LoadConst: case OP_LoadLocal: case OP_StoreLocal: case OP_StoreLocalPop: case OP_DeclareLocal: case OP_Add: case OP_Sub: case OP_Mul: case OP_Mod:
        case OP_Lt: case OP_LtEq: case OP_Gt: case OP_GtEq: case OP_Eq: case OP_NotEq: case OP_EqCase: case OP_JumpIfFalse: case OP_JumpIfNotLt: case OP_JumpIfNotLtEq: case OP_JumpIfNotGt:
        case OP_JumpIfNotGtEq: case OP_JumpIfNotEq: case OP_JumpIfNotNotEq: case OP_Pop: case OP_ReleaseTemps: case OP_EnterScope: case OP_ExitScope: case OP_ClaimToScope:
        case OP_ArithLocalConstPop: case OP_BitAnd: case OP_BitOr: case OP_BitXor: case OP_ShiftLeft: case OP_ShiftRight: case OP_ShiftRightLogical: case OP_ConvertWidth:
        case OP_ArrayGet: case OP_Div: case OP_Neg: case OP_LogicalNot: case OP_CheckUnit: case OP_Dup: case OP_StepAdd: case OP_StepSub: case OP_Trust: case OP_Power:
        case OP_PowerFloat: case OP_CoerceType: case OP_BitNot: case OP_ClaimToArray: case OP_ArraySet: case OP_CopyArgs: case OP_LoadThis:
        /* (they touch only their own slot: the numbers in the shadows of the others stay C numbers - a loop in the main program, over its globals) */
        case OP_LoadGlobal: case OP_StoreGlobal: case OP_StoreGlobalPop: return true;
        default: return false;
    }
}
static bool MarksBorrowed(int op) { return op == OP_LoadGlobal || op == OP_GetStaticField || op == OP_GetField || op == OP_ArrayGet || op == OP_PtrRead; }
/* When the operation may run fire code: how many slots on top of the stack it takes as its operands; -1: it runs no fire code. */
static int RunsFireCode(const FgInstr* ins) {
    switch (ins->op) {
        case OP_CallStaticMethod: return ins->a[2];
        case OP_CallBaseMethod: return ins->a[2];
        case OP_CallMethod: return ins->a[1] + 1;
        case OP_CallProtoWithThis: return ins->a[1] + 1;
        case OP_Call: return ins->a[0];
        case OP_FirstValue: return 0;
        case OP_TryDelete: return 1;   /* (a destructor) */
        case OP_NewObject: return ins->a[1];
        case OP_NewObjectOwned: return ins->a[1] + 1;
        case OP_CallNative: case OP_CallExtern: return ins->a[1];
        default: return -1;
    }
}

/* ---- the static types of the type checker (FcChunk.typeNotes; docs/spec/TYPED_CODEGEN.md) ----
 * What the type checker proved of the value an instruction leaves on top of the stack, as a type of the generator: TypeUnknown where it says nothing the
 * generator can use. An int is one of the program's width where the program has C numbers (ScalarsOn), a possibly undefined one CutBit; in a program with
 * narrower numbers nothing: the type of `big * 2` is `int` there too, the value an int[64] where `big` is one. A class of the
 * program, or an interface one of its classes implements - not IEnumerable and IReadOnlyList, which an array and a text are of as well. */
static int NotedType(FgGen* g, const FcTypeNote* note) {
    int type;
    switch (note->kind) {
        case 'I': return g->program->intWidth != 64 ? TypeUnknown : TypeOf(KindInt, 0) | (note->defined ? (ScalarsOn ? NarrowBit : 0) : NullableBit | (ScalarsOn ? CutBit : 0));
        case 'F': if (g->program->floatWidth != 64) return TypeUnknown; type = TypeOf(KindFloat, 0); break;
        case 'B': type = TypeOf(KindBool, 0); break;
        case 'W': type = TypeOf(KindWord, 0); break;
        case 'S': type = TypeOf(KindStr, 0); break;
        case 'C': type = TypeOf(KindChar, 0); break;
        case 'E': type = EnumType(g, note->cls); break;
        case 'O':
            if (fgClassOf(g, note->cls)) { type = ObjTypeNamed(g, note->cls); break; }
            if (fgIsEnumView(g, note->cls)) return TypeUnknown;
            type = TypeUnknown;
            FC_DICT_EACH(g->program->program->classes, e) if (fcListHasStr(((FcRtClass*)e->value)->interfaces, note->cls)) { type = ObjTypeNamed(g, note->cls); break; }
            if (type == TypeUnknown) return type;
            break;
        default: return TypeUnknown;
    }
    return note->defined ? type : type | NullableBit;
}
/* The assert mode (FIRE_TYPE_ASSERT=1 in the environment of the forge that generates; for the tests of forge, in no build that is given away): the C
 * tests every static type at the place it belongs to, also where the generator knew the type itself, and ends the program with the function, the address in
 * its bytecode and what the value is instead. */
static void AssertNotedType(FgGen* g, FgFunc* f, const FcTypeNote* note, const char* v, int at, FcBuf* sb) {
    const char* test;
    if (NotedType(g, note) == TypeUnknown) return;
    switch (note->kind) {
        case 'I': test = fcFmt(g->c, "%s.kind == K_Int && %s.unit == 0 && %s.reserved == 0 && %s.wide == 0", v, v, v, v); break;
        case 'F': test = fcFmt(g->c, "%s.kind == K_Float && %s.unit == 0 && %s.wide == 0", v, v, v); break;
        case 'B': test = fcFmt(g->c, "%s.kind == K_Bool && (%s.i == 0 || %s.i == 1)", v, v, v); break;
        case 'W': test = fcFmt(g->c, "%s.kind == K_Word", v); break;
        case 'S': test = fcFmt(g->c, "%s.kind == K_String", v); break;
        case 'C': test = fcFmt(g->c, "%s.kind == K_Char", v); break;
        case 'E': test = fcFmt(g->c, "%s.kind == K_Int && %s.reserved != 0 && (!enumOf(%s) || strcmp(enumOf(%s)->name, %s) == 0)", v, v, v, v, CString(g, note->cls)); break;
        case 'O':
            /* (of a destroyed object nothing is known any more but that it was an object) */
            fcSetAdd(g->isOfTypes, note->cls);
            test = fcFmt(g->c, "%s.kind == K_Class && (!leafAlive(%s) || %s(%s))", v, v, IsOfFn(g, note->cls), v);
            break;
        default: return;
    }
    fcBufFmt(sb, "    if (!((%s)%s)) { fprintf(stderr, \"FIRE_TYPE_ASSERT: %%s, address %d: the type is %s%c%s, the value %%s (%%d %%d %%d)\\n\", %s, kindName(%s), (int)%s.unit, (int)%s.reserved, (int)%s.wide); fflush(stderr); abort(); }\n",
        test, note->defined ? "" : fcFmt(g->c, " || %s.kind == K_Undefined", v), at, note->defined ? "defined " : "", note->kind, note->cls ? fcFmt(g->c, " %s", note->cls) : "",
        CString(g, f->proto ? Describe(g, f->proto) : "the main program"), v, v, v, v);
}
/* The type of the value on top of the stack from the type checker, where the generator itself knows none; its own type goes before: it is as true and says more
 * (the type arguments of an object made here, the width of an int). An array of the type checker is not among them: what it says of the elements is no
 * statement about how the array holds them. The reference of an object stays with its slot (FgFlow.refs) - only a number has none. */
static void RefineByNote(FgGen* g, FgFunc* f, const FcChunk* chunk, const FgInstr* ins, FgFlow* st, FcBuf* sb) {
    const FcTypeNote* note;
    int k = st->depth - 1, type;
    if (k < 0 || k >= 64 || !(note = fcChunkTypeAt(chunk, ins->next))) return;
    /* (a value the next instruction throws away is not always in its slot) */
    if (g->typeAssert && sb && ((st->scalar >> k) & 1) == 0 && !(ins->next < chunk->len && chunk->code[ins->next] == OP_Pop))
        AssertNotedType(g, f, note, st->alias[k] ? st->alias[k] : SlotName(g, st->region, k), ins->next, sb);
    if ((type = NotedType(g, note)) == TypeUnknown) return;
    if (st->types[k] != TypeUnknown) {   /* (never undefined - a `defined` field, which the generator knows by what is stored in it: that it says too) */
        if (note->defined && IsNullable(st->types[k]) && (st->types[k] & TypeNone) == 0 && BaseKindOfType(st->types[k]) == BaseKindOfType(type) && (((st->scalar >> k) & 1) == 0)) {
            if ((st->types[k] & CutBit) != 0) st->types[k] = (st->types[k] & ~CutBit) | NarrowBit;
            st->types[k] &= ~NullableBit;
        }
        return;
    }
    st->types[k] = type;
    if (IsPlainType(type)) st->refs &= ~(1ULL << k);
}
static FgStep StepCore(FgGen* g, FgFunc* f, FcChunk* chunk, FgInstr* ins, FgFlow* st, FcBuf* sb, FcDict* locals);
/* The lambda literals the slots probably hold (FgFlow.lam): what a field or a variable was given, so that a call can test for that one and go there directly */
static void LamBefore(FgGen* g, FgFunc* f, FcChunk* chunk, const FgInstr* ins, FgFlow* st);
static void LamAfter(FgGen* g, FgFunc* f, FcChunk* chunk, const FgInstr* ins, FgFlow* st, int before, FcDict* locals);
/* Applies the effect of one instruction to `st`; with a builder it also emits the C. */
static FgStep StepFn(FgGen* g, FgFunc* f, FcChunk* chunk, FgInstr* ins, FgFlow* st, FcBuf* sb, FcDict* locals) {
    int before = st->depth, k;
    bool fromNone = false, selfAliveBefore, neutralHere, arraysNeutralHere;
    FcList* stubs = NULL;
    FgFlow* pre = NULL;
    FgStep result;
    FgEmit line = fgEmitTo(sb, "    ");
    g->kindsKept = false;
    for (k = before - 3 > 0 ? before - 3 : 0; k < (before < 64 ? before : 64); k++) fromNone |= st->types[k] == TypeNone;
    selfAliveBefore = st->selfAlive;
    g->selfAliveAfter = -1;
    g->neutralAfter = false;
    g->noBorrow = false;
    neutralHere = (selfAliveBefore || st->arrayCount > 0) && SelfNeutralHere(ins->op, st->types, before);
    arraysNeutralHere = (st->arrayCount > 0 && ins->op == OP_ArraySet && before >= 3 && before <= 64
            && (st->types[before - 3] & TypeNone) == 0 && BaseKindOfType(st->types[before - 3]) == KindArr
            && st->types[before - 2] != TypeUnknown && IsPlainType(st->types[before - 2]) && st->types[before - 1] != TypeUnknown && IsPlainType(st->types[before - 1]))
        || (st->arrayCount > 0 && ins->op == OP_ClaimToArray && before >= 1 && before <= 64 && st->types[before - 1] != TypeUnknown && IsPlainType(st->types[before - 1]))
        || (st->arrayCount > 0 && ins->op == OP_NewArray);
    g->topConst = st->topConst; g->topPlain = st->topPlain; st->topConst = 0; st->topPlain = false;   /* (known for the next instruction only) */
    LamBefore(g, f, chunk, ins, st);
    {
        bool plainOperands = fgPlainAt(st->types, before - 1) && fgPlainAt(st->types, before - 2);
        if (ResumeOn) stubs = StubsBegin(g, f, chunk, ins, st, sb, &pre);
        result = StepCore(g, f, chunk, ins, st, sb, locals);
        if (fgOomPolls(g)) NoteAllocation(g, f, ins, st, before, plainOperands);
    }
    LamAfter(g, f, chunk, ins, st, before, locals);
    st->borrowed &= st->depth >= 64 ? ~0ULL : (1ULL << (st->depth > 0 ? st->depth : 0)) - 1;
    if (result.fallsThrough && MarksBorrowed(ins->op) && !g->noBorrow && st->depth >= 1 && st->depth <= 64 && ((st->refs >> (st->depth - 1)) & 1ULL) != 0 && ((st->scalar >> (st->depth - 1)) & 1ULL) == 0)
        st->borrowed |= 1ULL << (st->depth - 1);
    if (st->arrayCount > 0 && (ins->op == OP_TypeArray || ins->op == OP_TypeArrayOfParam) && result.fallsThrough) {
        for (k = 0; k < st->arrayCount; k++) if (sb) fcBufFmt(sb, "    %s\n", ArrayCheckText(g, st->arrays[k], fgKnownArrayElem(g, f, st->arrays[k])));
        g->neutralAfter = true;
    }
    if (st->arrayCount > 0 && !(SelfNeutral(ins->op) || neutralHere || arraysNeutralHere || g->neutralAfter)) { st->arrays = NULL; st->arrayCount = 0; }
    st->selfAlive = g->selfAliveAfter >= 0 ? g->selfAliveAfter == 1 : (selfAliveBefore && (SelfNeutral(ins->op) || neutralHere));
    if (ins->n > 0 && ins->a[0] <= ins->addr && IsLoopJump(ins->op) && (g->usesThreads || OomPollsLoop(g, f, ins->a[0], ins->addr))) st->selfAlive = false;   /* (a safe point: a `resume` may have run anything) */
    st->scalar &= st->depth >= 64 ? ~0ULL : (1ULL << (st->depth > 0 ? st->depth : 0)) - 1;
    for (k = st->depth > 0 ? st->depth : 0; k < 64; k++) st->alias[k] = NULL;
    st->tempsDirty &= st->scopeCount >= 64 ? ~0ULL : (1ULL << st->scopeCount) - 1;
    {
        int at = f->indexOf[ins->addr] - 1;
        bool nextIsTarget = at >= 0 && at + 1 < f->decoded.n && fgISetHas(g->c, f->targets, f->decoded.p[at + 1].addr);
        if (result.fallsThrough && AnyAlias(st) && nextIsTarget) MaterializeAliases(g, st, &line, NULL);
        if (st->scalar != 0 && result.fallsThrough && nextIsTarget) MaterializeAll(g, f, st, &line, -1, -1);
    }
    if (!g->kindsKept) {
        int from = st->depth > before ? before : st->depth - 1;
        uint64_t keep = st->scalar;
        int kept[64];
        if (keep) memcpy(kept, st->types, sizeof kept);
        fgFlowClearTypes(st, from);
        if (keep) for (k = from > 0 ? from : 0; k < 64; k++) if ((keep >> k) & 1) st->types[k] = kept[k];
        if (fromNone) for (k = from > 0 ? from : 0; k < (st->depth < 64 ? st->depth : 64); k++) st->types[k] = TypeNone;
    }
    for (k = 0; k < result.extraCount; k++) fgFlowClearTypes(result.extra[k].state, 0);
    if (result.fallsThrough && chunk->typeNoteCount > 0 && TypesHold) RefineByNote(g, f, chunk, ins, st, sb);
    if (ResumeOn && result.fallsThrough) PlaceEnds(g, f, chunk, st, &line);
    if (ResumeOn) StubsEnd(g, f, chunk, st, sb, locals, stubs, &result);
    if (pre) SkipEdge(g, f, pre, st, &result);
    return result;
}

static bool KeyHash(FgGen* g, FgFunc* f, const FgInstr* ins) {
    int at;
    const FcConst* c;
    if (ins->op != OP_CallNative || ins->a[1] != 2 || ins->a[0] >= g->natives->count || !streq0((const char*)g->natives->items[ins->a[0]], "__MathCall")) return false;
    at = f->indexOf[ins->addr] - 1;
    if (at < 2 || f->decoded.p[at - 2].op != OP_LoadConst) return false;
    c = fgConst(f->chunk, f->decoded.p[at - 2].a[0]);
    return c->kind == CK_Int && c->i == 15;
}
static bool IntKeyHash(FgGen* g, FgFunc* f, FgFlow* st, const FgInstr* ins) {
    int key = st->depth - 1;
    return KeyHash(g, f, ins) && key >= 0 && key < 64 && ((st->scalar >> key) & 1) != 0 && KindOfType(st->types[key]) == KindInt && UnitOfType(st->types[key]) == 0;
}
static bool TypedNativeCall(FgGen* g, const FgInstr* ins) {
    FgPkgNative* pn;
    const char* native;
    int i;
    if (ins->op != OP_CallNative || ins->a[0] >= g->natives->count || !(pn = (FgPkgNative*)fcDictGet(g->packageNatives, (native = (const char*)g->natives->items[ins->a[0]]))) || pn->argc != ins->a[1]) return false;
    if (!fgNativeIsTyped(pn->fn, pn->isC) || !NativeIsHere(g, fcDictGet(g->nativeImportOf, native) ? (const char*)fcDictGet(g->nativeImportOf, native) : "")) return false;
    if (PkgLock(g, native) >= 0) return false;   /* (its call is a statement between the package's lock) */
    for (i = 0; i < pn->argc; i++) if (!fgNativeParamCType(pn->fn, i)) return false;
    return true;
}
