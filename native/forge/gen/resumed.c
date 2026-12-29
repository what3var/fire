/* native/forge/gen/resumed.c - how the generated code goes on behind a place that threw and was resumed (SPEC 7.5; included by cppgenerator3.c).
 *
 * throwValue comes back with the state g_unwind on (UW_RESUMED), as if the exception passed: the test the code has behind an operation that can throw anyway leads
 * out of the normal way, to a stub at the end of the function. In a statement (RP_Skip) that goes on where the statement is over: one stub for all its tests that release
 * the same (StubSkip). For the program's flow the place behind the statement is one more target of each of its operations that has a test (SkipEdge; which have one the
 * round before has found - FgFunc.skipsAt, it only grows - so a statement in which nothing throws has no such place behind it): what stands on the stack below it is
 * in its slots there, and the code knows nothing that the operations in between made or proved. Elsewhere the stub stores what the place has now - a constant the compiler
 * noted (ResumeAt, compiler.c PlaceValue) - and goes on behind the operation (RP_Value, RP_Local), or throws the same exception once more (RP_Again: the place needs a
 * value and its type has none), or leaves a setter with that state (RP_Leave). So a program without a `resume` has the same C as ever, and one with it nothing more where
 * nothing is thrown.
 *
 * A stub is a label like the exits (U<n>), from StubBase on; the end of its instruction is U<n>_e, the place behind its test U<n>_b (FIRE_UWR). */
static const char* Var(FgGen* g, FgFlow* st, int depth, int slot, FcDict* locals);
static const char* ScalarName(FgGen* g, FgFunc* f, FgFlow* st, int k);
static const char* ArrayCheckText(FgGen* g, const char* v, int elem);
static int fgKnownArrayElem(FgGen* g, FgFunc* f, const char* v);
static void Materialize(FgGen* g, FgFunc* f, FgFlow* st, int k, FgEmit* emit);
static void MaterializeAlias(FgGen* g, FgFlow* st, int k, FgEmit* emit);
static FgOut* OutOf(FgFunc* f, FgRegion* region);

static const FcConst* PlaceConst(const FcChunk* chunk, const FcResumeAt* place) { return place->index >= RP_Undef ? NULL : fgConst(chunk, place->index); }
/* the operands that stay when the statement is left: counted from the frame - a catch block has one of its own */
static int SkipKeeps(const FgFlow* st, const FcResumeAt* place) { return (st->region ? fgRegionDepthBase(st->region) : 0) + place->pops; }
/* (these end always: no way out of the statement) */
static bool SkipNever(const FgInstr* ins) {
    switch (ins->op) {
        case OP_LoadConst: case OP_LoadLocal: case OP_Pop: case OP_Dup: case OP_Swap: case OP_StoreLocal: case OP_StoreLocalPop: case OP_DeclareLocal:
        case OP_Jump: return true;
        default: return false;
    }
}
/* The label for a test in a statement that is left (or where the exception is thrown once more) */
static const char* StubSkip(FgGen* g, FgFunc* f, const FgFlow* st, const char* exit) {
    const FcResumeAt* place = g->stepPlace;
    FgOut* o = OutOf(f, st->region);
    const char* key;
    FgStub* s;
    FcBuf post = {0};
    void* v;
    int k, keeps = SkipKeeps(st, place);
    if (g->stepNever) fcThrow(g->c, FC_ERR_NOTSUPPORTED, 0, 0, NULL, fcFmt(g->c, "internal error: an operation that never throws (%s) has a test in %s", g->stepNever, f->name));
    fcBufStr(&post, "");
    if (place->kind == RP_Skip) {
        if (!f->skipsAt || !fgISetHas(g->c, f->skipsAt, g->stepAt)) {   /* (the edge is there from the next round on) */
            fgPermIn(g);
            if (!f->skipsAt) f->skipsAt = fcDictNew(g->c, FC_KEY_STR);
            fgISetAdd(g->c, f->skipsAt, g->stepAt);
            fgPermOut(g);
            g->version++;
        }
        for (k = 0; k < keeps && k < 64; k++) {
            if (((st->scalar >> k) & 1) != 0)
                fcBufFmt(&post, "%s = %s; ", SlotName(g, st->region, k), ScalarValueOf(g, BaseKindOfType(st->types[k]), UnitOfType(st->types[k]), ScalarName(g, f, (FgFlow*)st, k)));
            else if (st->alias[k]) fcBufFmt(&post, "%s = %s; ", SlotName(g, st->region, k), st->alias[k]);
        }
        if (place->index != RP_None) {
            const FcConst* c = PlaceConst(f->chunk, place);
            fcBufFmt(&post, "%s = %s; ", SlotName(g, st->region, keeps), c == NULL ? "Undef()" : Constant(g, c));
        }
    }
    s = (FgStub*)fcAlloc(g->c, sizeof *s);
    s->exit = exit;
    s->post = fcBufDone(g->c, &post);
    s->again = place->kind == RP_Again;
    if (!s->again) { s->target = place->slot; s->to = fcFmt(g->c, "L%d", place->slot); }
    if (!o->skips) o->skips = fcDictNew(g->c, FC_KEY_STR);
    key = fcFmt(g->c, "%s %d %s", exit, s->target, s->post);
    if (fcDictTry(o->skips, key, &v)) return fcFmt(g->c, "U%d", FC_VALI(v));
    s->id = StubBase + g->stubCount++;
    fcDictPut(o->skips, key, FC_IVAL(s->id));
    if (!o->stubs) o->stubs = fcListNew(g->c);
    fcListAdd(g->c, o->stubs, s);
    return fcFmt(g->c, "U%d", s->id);
}
/* The way of the instruction out of its statement, from the state before it (`pre`); `st`: the one behind it */
static void SkipEdge(FgGen* g, FgFunc* f, FgFlow* pre, const FgFlow* st, FgStep* result) {
    const FcResumeAt* place = g->stepPlace;
    FgEdge* edges;
    int d = SkipKeeps(pre, place), k;
    if (d > pre->depth) fcThrow(g->c, FC_ERR_NOTSUPPORTED, 0, 0, NULL, fcFmt(g->c, "internal error: a statement leaves more on the stack than there is (%s)", f->name));
    if (pre->scopeCount == st->scopeCount) pre->tempsDirty |= st->tempsDirty;
    pre->depth = d;
    pre->scalar = 0; pre->selfAlive = false; pre->arrays = NULL; pre->arrayCount = 0; pre->topConst = 0; pre->topPlain = false;
    for (k = 0; k < 64; k++) { pre->alias[k] = NULL; if (k >= d) pre->lam[k] = 0; }
    if (d < 64) { pre->refs &= (1ULL << d) - 1; pre->borrowed &= (1ULL << d) - 1; }
    fgFlowClearTypes(pre, d);
    if (place->index != RP_None) {
        const FcConst* c = PlaceConst(f->chunk, place);
        if (d < 64) {
            pre->types[d] = c == NULL ? TypeUndefined : TypeOfConstant(g, c);
            if (c != NULL && c->kind == CK_String) pre->refs |= 1ULL << d;
        }
        pre->depth++;
    }
    edges = (FgEdge*)fgFlowAlloc(g, sizeof(FgEdge) * (size_t)(result->extraCount + 1));
    if (result->extraCount) memcpy(edges, result->extra, sizeof(FgEdge) * (size_t)result->extraCount);
    edges[result->extraCount].addr = place->slot; edges[result->extraCount].state = pre;
    result->extra = edges; result->extraCount++;
}

/* The label for a test of the instruction that is written: to NULL - its end, "b" - right behind the test (with a place: its end as well), else a label. fix: C that
 * is run first, NULL: none. Outside of a program with a `resume`: the exit. */
static const char* StubLabel(FgGen* g, FgFunc* f, FgFlow* st, FcDict* locals, const char* to, const char* fix) {
    const char* exit = ExitLabel(g, f, st, locals);
    FgStub* s;
    FcBuf arrays = {0};
    int k;
    if (!ResumeOn || !g->stepStubs) return exit;
    if (g->stepPlace && g->stepPlace->kind == RP_Leave) return exit;   /* (the call returns with the state on: the assignment that called the setter goes on) */
    if (g->stepPlace && (g->stepPlace->kind == RP_Skip || g->stepPlace->kind == RP_Again) && !(to && *to == 'b' && fix)) return StubSkip(g, f, st, exit);   /* ("b" with a fix: the check of a parameter at the call, xCheckZero) */
    s = (FgStub*)fcAlloc(g->c, sizeof *s);
    s->id = StubBase + g->stubCount++;
    s->exit = exit;
    s->to = to && !fix && *to == 'b' && g->stepPlace ? NULL : to;
    s->fix = fix;
    if (s->to) {
        fcBufStr(&arrays, "");
        for (k = 0; k < st->arrayCount; k++) fcBufFmt(&arrays, " %s", ArrayCheckText(g, st->arrays[k], fgKnownArrayElem(g, f, st->arrays[k])));
        s->arrays = fcBufDone(g->c, &arrays);
    }
    fcListAdd(g->c, g->stepStubs, s);
    return fcFmt(g->c, "U%d", s->id);
}
/* Does the stub go on right behind its test? */
static bool StubBack(FgGen* g, const char* label) {
    int id = atoi(label + 1), i;
    for (i = g->stepStubs ? g->stepStubs->count - 1 : -1; i >= 0; i--) {
        const FgStub* s = (const FgStub*)g->stepStubs->items[i];
        if (s->id == id) return s->to && *s->to == 'b';
    }
    return false;
}
static const char* StubTest(FgGen* g, const char* label) { return fcFmt(g->c, StubBack(g, label) ? "FIRE_UWR(%s);" : "FIRE_UW(%s);", label); }
static const char* StubGoto(FgGen* g, const char* label) { return StubBack(g, label) ? fcFmt(g->c, "goto %s; %s_b:;", label, label) : fcFmt(g->c, "goto %s;", label); }

static FcList* StubsBegin(FgGen* g, const FgFunc* f, FcChunk* chunk, const FgInstr* ins, const FgFlow* st, FcBuf* sb, FgFlow** pre) {
    const FcResumeAt* place = fcChunkResumeAt(chunk, ins->next);   /* (the place of an instruction: the one whose end it reaches) */
    g->stepPlace = place;
    g->stepTo = NULL;
    g->stepNever = SkipNever(ins) ? fgOpName(ins->op) : NULL;
    g->stepStubs = sb ? fcListNew(g->c) : NULL;
    g->stepAt = ins->addr;
    if (place && place->kind == RP_Skip && f->skipsAt && fgISetHas(g->c, f->skipsAt, ins->addr)) *pre = fgFlowClone(g, st);
    return g->stepStubs;
}
/* the number of a constant in C (undefined: 0) */
static const char* StubNumber(FgGen* g, const FcConst* k) {
    return k == NULL || k->kind == CK_Undefined ? "0" : fcFmt(g->c, "(%s).%s", Constant(g, k), k->kind == CK_Float ? "f" : k->kind == CK_Word ? "w" : "i");
}
/* The constant (NULL: undefined) into the slot k of the state `st`: what the code behind it knows of the slot holds */
static const char* StubIntoSlot(FgGen* g, FgFunc* f, FgFlow* st, int k, const FcConst* c) {
    int type = k < 64 ? st->types[k] : TypeUnknown, kind = BaseKindOfType(type);
    const char* slot = SlotName(g, st->region, k);
    if ((type & TypeNone) != 0) kind = KindUnknown;
    if (k < 64 && ((st->scalar >> k) & 1) != 0) return fcFmt(g->c, "%s = %s;", ScalarName(g, f, st, k), StubNumber(g, c));
    if ((c == NULL || c->kind == CK_Undefined) && !IsNullable(type)) switch (kind) {   /* (the code knows of a value there) */
        case KindInt: case KindFloat: case KindBool: case KindWord: return fcFmt(g->c, "%s = %s;", slot, ScalarValueOf(g, kind, UnitOfType(type), "0"));
        case KindChar: return fcFmt(g->c, "%s = Char(0);", slot);
        /* (no object, no array where the code knows of one: the test every access has whether it is destroyed finds that, destroyedError; in #performance nothing
         * is tested, there it is what a destroyed object is) */
        case KindStr: return fcFmt(g->c, "%s = resumeNoText();", slot);
        case KindObj: case KindArr: case KindBuf: return fcFmt(g->c, "%s = resumeNothing();", slot);
        default: break;
    }
    return fcFmt(g->c, "%s = %s;", slot, c == NULL ? "Undef()" : Constant(g, c));
}
/* ... into the variable `v` */
static const char* StubIntoVar(FgGen* g, FgFunc* f, const char* v, const FcConst* c) {
    const char* value = c == NULL ? "Undef()" : Constant(g, c);
    if (ScalarVarOf(g, f, v)) return fcFmt(g->c, "%s = (%s)%s;", v, ScalarVarCType(g, f, v), StubNumber(g, c));
    return VarRef(g, VarKey(g, f, v)) ? fcFmt(g->c, "{ Value o_ = %s; %s = %s; retain(%s); release(o_); }", v, v, value, v) : fcFmt(g->c, "%s = %s;", v, value);
}
/* The slot k may hold this constant (NULL: undefined) instead of what the operation gives: it is no variable any more, and no C number where `undefined` may be in it */
static void MayBeLeft(FgGen* g, FgFunc* f, FgFlow* st, int k, const FcConst* c, FgEmit* emit) {
    MaterializeAlias(g, st, k, emit);
    if ((c != NULL && c->kind != CK_Undefined) || IsNullable(st->types[k])) return;
    Materialize(g, f, st, k, emit);
    if (st->types[k] != TypeUnknown) st->types[k] |= NullableBit;
}
/* The instruction is analysed (and written): what the code behind it knows of a value that may be the one of its place */
static void PlaceEnds(FgGen* g, FgFunc* f, const FcChunk* chunk, FgFlow* st, FgEmit* emit) {
    const FcResumeAt* place = g->stepPlace;
    int top = st->depth - 1;
    if (place && place->kind == RP_Value && place->index != RP_None && top >= 0 && top < 64) MayBeLeft(g, f, st, top, PlaceConst(chunk, place), emit);
}
/* The instruction is written: the stubs of its tests */
static void StubsEnd(FgGen* g, FgFunc* f, FcChunk* chunk, FgFlow* st, FcBuf* sb, FcDict* locals, FcList* stubs, const FgStep* result) {
    const FcResumeAt* place = g->stepPlace;
    FgFlow* after = g->stepTo && result->jumpState ? result->jumpState : st;
    FgOut* o;
    const char* arrays;
    FcBuf ab = {0};
    int i, k, first;
    g->stepStubs = NULL;
    if (!sb || !stubs || stubs->count == 0) return;
    o = OutOf(f, st->region);
    if (!o->stubs) o->stubs = fcListNew(g->c);
    fcBufStr(&ab, "");
    for (k = 0; k < after->arrayCount; k++) fcBufFmt(&ab, " %s", ArrayCheckText(g, after->arrays[k], fgKnownArrayElem(g, f, after->arrays[k])));
    arrays = fcBufDone(g->c, &ab);
    first = ((FgStub*)stubs->items[0])->id;
    for (i = 0; i < stubs->count; i++) {
        FgStub* s = (FgStub*)stubs->items[i];
        const FcConst* c = place ? PlaceConst(chunk, place) : NULL;
        const char* v;
        s->end = first;
        if (!s->to) {
            s->arrays = arrays;
            if (g->stepTo) s->to = g->stepTo;
        }
        if (!s->post && place && place->index != RP_None && (!s->to || g->stepTo)) {
            if (place->kind == RP_Local) s->post = StubIntoVar(g, f, Var(g, st, 0, place->slot, locals), c);
            else if (after->depth <= 64 && (v = after->alias[after->depth - 1]) != NULL) s->post = StubIntoVar(g, f, v, c);
            else s->post = StubIntoSlot(g, f, after, after->depth - 1, c);
        }
        fcListAdd(g->c, o->stubs, s);
    }
    fcBufFmt(sb, "U%d_e: FIRE_UNUSED_LABEL;\n", first);
}
static void StubText(const FgStub* s, FcBuf* out) {
    if (s->again) { fcBufFmt(out, "U%d: FIRE_UNUSED_LABEL;\n    if (g_unwind.kind == UW_RESUMED) resumedAgain();\n    goto %s;\n", s->id, s->exit); return; }
    fcBufFmt(out, "U%d: FIRE_UNUSED_LABEL;\n    if (!resumedTo()) goto %s;\n", s->id, s->exit);
    if (s->fix && *s->fix) fcBufFmt(out, "    %s\n", s->fix);
    if (s->post && *s->post) fcBufFmt(out, "    %s\n", s->post);
    if (s->arrays && *s->arrays) fcBufFmt(out, "   %s\n", s->arrays);
    if (!s->to) fcBufFmt(out, "    goto U%d_e;\n", s->end);
    else if (streq0(s->to, "b")) fcBufFmt(out, "    goto U%d_b;\n", s->id);
    else fcBufFmt(out, "    goto %s;\n", s->to);
}
/* The stubs of the code `o` (that no part has taken) */
static void StubsText(FgOut* o, FcBuf* out, bool take) {
    int i;
    for (i = 0; o->stubs && i < o->stubs->count; i++) {
        FgStub* s = (FgStub*)o->stubs->items[i];
        if (s->taken) continue;
        StubText(s, out);
        if (take) s->taken = true;
    }
}

/* ---- in a function in parts (SplitParts) ---- */
static bool StubEndAt(const char* s, const char* end) { return *s == 'U' && atoi(s + 1) >= StubBase && end - s > 2 && end[-1] == 'e' && end[-2] == '_'; }
static int fgCmpStubId(const void* a, const void* b) { return (*(const FgStub* const*)a)->id - (*(const FgStub* const*)b)->id; }
static FgStub* StubById(const FgOut* o, int id) {   /* (they are in the order of their numbers) */
    int lo = 0, hi = o->stubs->count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        FgStub* s = (FgStub*)o->stubs->items[mid];
        if (s->id == id) return s;
        if (s->id < id) lo = mid + 1; else hi = mid - 1;
    }
    return NULL;
}
/* (an instruction with a stub stays in one part: no cut between its first test and its end - of the statement, where the stub leaves it) */
static void StubsNoCut(FgOut* o, const char** ls, int n, bool* cut, const int* labelDef, int maxLabel) {
    int i, k, first = -1, end = -1;
    qsort(o->stubs->items, (size_t)o->stubs->count, sizeof(void*), fgCmpStubId);
    for (i = 0; i < n; i++) {
        const char* q;
        bool ends = false;
        for (q = ls[i]; q < ls[i + 1]; q++)
            if (q[0] == 'U' && isdigit((unsigned char)q[1]) && atoi(q + 1) >= StubBase && !(q > ls[0] && (isalnum((unsigned char)q[-1]) || q[-1] == '_'))) {
                const FgStub* s = StubById(o, atoi(q + 1));
                const char* e = q + 1;
                if (s && s->target) {
                    for (k = i + 1; s->target <= maxLabel && k <= labelDef[s->target]; k++) cut[k] = false;
                    continue;
                }
                while (isdigit((unsigned char)*e)) e++;
                if (first < 0) { first = i; end = s ? s->end : -1; }
                if (e[0] == '_' && e[1] == 'e' && atoi(q + 1) == end) ends = true;
            }
        if (ends) { for (k = first + 1; k <= i; k++) cut[k] = false; first = -1; }
    }
}
static void StubsOfPart(FgFunc* f, const char* from, const char* to, FcBuf* out) {
    const char* q;
    for (q = from; q < to; q++)
        if (q[0] == 'U' && isdigit((unsigned char)q[1]) && atoi(q + 1) >= StubBase) {
            FgStub* s = StubById(f->root, atoi(q + 1));
            if (!s || s->taken) continue;
            s->taken = true;
            StubText(s, out);
        }
}
