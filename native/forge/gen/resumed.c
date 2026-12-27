/* native/forge/gen/resumed.c - how the generated code goes on behind a place that threw and was resumed (SPEC 7.5; included by cppgenerator3.c).
 *
 * throwValue comes back with the state g_unwind on (UW_RESUMED), as if the exception passed: the test the code has behind an operation that can throw anyway leads
 * out of the normal way, to a stub at the end of the function. It stores what the place has now - a constant the compiler noted (ResumeAt, compiler.c PlaceValue) - and
 * goes on behind the operation (RP_Value, RP_Local) or behind the assignment it is part of (RP_Past), or throws the same exception once more (RP_Again: the place
 * needs a value and its type has none), or leaves a setter with that state (RP_Leave). So a program without a `resume` has the same C as ever, and one with it nothing more where nothing is thrown.
 *
 * A stub is a label like the exits (U<n>), from StubBase on; the end of its instruction (RP_Past: of the assignment) is U<n>_e, the place behind its test U<n>_b
 * (FIRE_UWR). */
static const char* Var(FgGen* g, FgFlow* st, int depth, int slot, FcDict* locals);
static const char* ScalarName(FgGen* g, FgFunc* f, FgFlow* st, int k);
static const char* ArrayCheckText(FgGen* g, const char* v, int elem);
static int fgKnownArrayElem(FgGen* g, FgFunc* f, const char* v);
static void Materialize(FgGen* g, FgFunc* f, FgFlow* st, int k, FgEmit* emit);
static void MaterializeAlias(FgGen* g, FgFlow* st, int k, FgEmit* emit);

/* The label for a test of the instruction that is written: to NULL - its end, "b" - right behind the test (with a place: its end as well), else a label. fix: C that
 * is run first, NULL: none. Outside of a program with a `resume`: the exit. */
static const char* StubLabel(FgGen* g, FgFunc* f, FgFlow* st, FcDict* locals, const char* to, const char* fix) {
    const char* exit = ExitLabel(g, f, st, locals);
    FgStub* s;
    FcBuf arrays = {0};
    int k;
    if (!ResumeOn || !g->stepStubs) return exit;
    if (g->stepPlace && g->stepPlace->kind == RP_Leave) return exit;   /* (the call returns with the state on: the assignment that called the setter goes on) */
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

/* the place of an instruction: the one whose end it reaches; an operation of an assignment (RP_Past) has its own */
static const FcResumeAt* StubPlaceOf(const FcChunk* chunk, const FgInstr* ins) { return fcChunkResumeAt(chunk, ins->next); }
static FcList* StubsBegin(FgGen* g, FcChunk* chunk, const FgInstr* ins, const FgFlow* st, FcBuf* sb, FgFlow** pre) {
    const FcResumeAt* place = StubPlaceOf(chunk, ins);
    g->stepPlace = place;
    g->stepTo = NULL;
    g->stepStubs = sb ? fcListNew(g->c) : NULL;
    if (sb && place && place->kind == RP_Past) *pre = fgFlowClone(g, st);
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
/* What stands below an assignment, as the code behind it knows it (`to`) - at one of its operations it was still a variable, a C number (`from`) */
static void StubBridge(FgGen* g, FgFunc* f, FgFlow* from, const FgFlow* to, int count, FcBuf* out) {
    int k;
    for (k = 0; k < count && k < 64; k++) {
        const char* slot = SlotName(g, from->region, k);
        if (((from->scalar >> k) & 1) != 0 && ((to->scalar >> k) & 1) == 0)
            fcBufFmt(out, "%s = %s; ", slot, ScalarValueOf(g, BaseKindOfType(from->types[k]), UnitOfType(from->types[k]), ScalarName(g, f, from, k)));
        else if (from->alias[k] && !to->alias[k]) fcBufFmt(out, "%s = %s; ", slot, from->alias[k]);
    }
}
static const FcConst* PlaceConst(const FcChunk* chunk, const FcResumeAt* place) { return place->index >= RP_Undef ? NULL : fgConst(chunk, place->index); }
/* The slot k may hold this constant (NULL: undefined) instead of what the operation gives: it is no variable any more, and no C number where `undefined` may be in it */
static void MayBeLeft(FgGen* g, FgFunc* f, FgFlow* st, int k, const FcConst* c, FgEmit* emit) {
    MaterializeAlias(g, st, k, emit);
    if ((c != NULL && c->kind != CK_Undefined) || IsNullable(st->types[k])) return;
    Materialize(g, f, st, k, emit);
    if (st->types[k] != TypeUnknown) st->types[k] |= NullableBit;
}
/* The instruction is analysed (and written): an operation that ends here may have left its place without a value, an assignment that ends here may have been left without a value - what the code behind it knows of the one it leaves */
static void PastEnds(FgGen* g, FgFunc* f, const FcChunk* chunk, const FgInstr* ins, FgFlow* st, FgEmit* emit) {
    const FcResumeAt* place = StubPlaceOf(chunk, ins);
    int i, top = st->depth - 1;
    if (place && place->kind == RP_Value && place->index != RP_None && top >= 0 && top < 64) MayBeLeft(g, f, st, top, PlaceConst(chunk, place), emit);
    for (i = 0; chunk->resumePlaces && i < chunk->resumePlaces->count; i++) {
        const FcResumeAt* p = (const FcResumeAt*)chunk->resumePlaces->items[i];
        if (p->kind != RP_Past || p->slot != ins->next) continue;
        st->selfAlive = false;   /* (the handler may have destroyed the object, and nothing looked at it since) */
        if (p->index == RP_None || top < 0 || top >= 64) continue;
        MayBeLeft(g, f, st, top, PlaceConst(chunk, p), emit);
    }
}
/* The instruction is written: the stubs of its tests */
static void StubsEnd(FgGen* g, FgFunc* f, FcChunk* chunk, const FgInstr* ins, FgFlow* st, FcBuf* sb, FcDict* locals, FcList* stubs, FgFlow* pre, const FgStep* result) {
    const FcResumeAt* place = g->stepPlace;
    FgFlow* after = g->stepTo && result->jumpState ? result->jumpState : st;
    FgOut* o;
    const char* arrays;
    FcBuf ab = {0};
    int i, k, first = 0;
    g->stepStubs = NULL;
    if (!sb || !stubs) return;
    o = OutOf(f, st->region);
    if (stubs->count == 0 && !o->past) return;
    if (!o->stubs) o->stubs = fcListNew(g->c);
    fcBufStr(&ab, "");
    for (k = 0; k < after->arrayCount; k++) fcBufFmt(&ab, " %s", ArrayCheckText(g, after->arrays[k], fgKnownArrayElem(g, f, after->arrays[k])));
    arrays = fcBufDone(g->c, &ab);
    for (i = 0; i < stubs->count; i++) {
        FgStub* s = (FgStub*)stubs->items[i];
        const FcConst* c = place ? PlaceConst(chunk, place) : NULL;
        const char* v;
        s->end = first ? first : (first = ((FgStub*)stubs->items[0])->id);
        if (place && place->kind == RP_Past && !s->to) {   /* (the code goes on behind the assignment: PastEnd) */
            s->place = place;
            s->pre = pre;
            if (!o->past) o->past = fcListNew(g->c);
            fcListAdd(g->c, o->past, s);
            fcListAdd(g->c, o->stubs, s);
            continue;
        }
        if (!s->to) {
            s->arrays = arrays;
            if (g->stepTo) s->to = g->stepTo;
        }
        if (!s->post && !s->again && place && (!s->to || g->stepTo)) {
            if (place->kind == RP_Again) s->again = true;
            else if (place->kind == RP_Local) s->post = StubIntoVar(g, f, Var(g, st, 0, place->slot, locals), c);
            else if (after->depth <= 64 && (v = after->alias[after->depth - 1]) != NULL) s->post = StubIntoVar(g, f, v, c);
            else s->post = StubIntoSlot(g, f, after, after->depth - 1, c);
        }
        fcListAdd(g->c, o->stubs, s);
    }
    if (first && !(place && place->kind == RP_Past)) fcBufFmt(sb, "U%d_e: FIRE_UNUSED_LABEL;\n", first);
    if (o->past && o->past->count > 0) {   /* the assignment ends here */
        int left = 0;
        for (i = first = 0; i < o->past->count; i++) {
            FgStub* s = (FgStub*)o->past->items[i];
            FcBuf b = {0};
            bool leaves = s->place->index != RP_None;
            if (s->place->slot > ins->next) { o->past->items[left++] = s; continue; }
            if (s->place->slot < ins->next) fcThrow(g->c, FC_ERR_NOTSUPPORTED, 0, 0, NULL, fcFmt(g->c, "internal error: the end of an assignment (%d) is missing in %s", s->place->slot, f->name));
            if (!first) { first = s->id; fcBufFmt(sb, "U%d_e: FIRE_UNUSED_LABEL;\n", first); }
            s->end = first;
            fcBufStr(&b, "");
            StubBridge(g, f, s->pre, st, leaves ? st->depth - 1 : st->depth, &b);
            if (leaves) fcBufStr(&b, StubIntoSlot(g, f, st, st->depth - 1, PlaceConst(chunk, s->place)));
            s->post = fcBufDone(g->c, &b);
            s->arrays = arrays;
        }
        o->past->count = left;
    }
}
static void StubText(const FgStub* s, FcBuf* out) {
    fcBufFmt(out, "U%d: FIRE_UNUSED_LABEL;\n    if (g_unwind.kind != UW_RESUMED) goto %s;\n", s->id, s->exit);
    if (s->again) { fcBufFmt(out, "    resumedAgain(); goto %s;\n", s->exit); return; }
    fcBufStr(out, "    resumedGo();\n");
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
/* (an instruction with a stub stays in one part: no cut between its first test and its end) */
static void StubsNoCut(FgOut* o, const char** ls, int n, bool* cut) {
    int i, k, first = -1, end = -1;
    qsort(o->stubs->items, (size_t)o->stubs->count, sizeof(void*), fgCmpStubId);
    for (i = 0; i < n; i++) {
        const char* q;
        bool ends = false;
        for (q = ls[i]; q < ls[i + 1]; q++)
            if (q[0] == 'U' && isdigit((unsigned char)q[1]) && atoi(q + 1) >= StubBase && !(q > ls[0] && (isalnum((unsigned char)q[-1]) || q[-1] == '_'))) {
                const FgStub* s = StubById(o, atoi(q + 1));
                const char* e = q + 1;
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
