/* native/forge/gen/resumed.c - the value a `resume` gives, at the place that threw (SPEC 7.5; included by cppgenerator3.c).
 *
 * throwValue comes back with the state g_unwind on (UW_RESUMED), as if the exception passed: the test the code has behind an operation that can throw anyway leads
 * out of the normal way, to a stub at the end of the function. It takes the value, looks at it with the function the compiler made for the place (ResumePlace), and
 * goes on behind the operation. So a program without a `resume` has the same C as ever, and one with it nothing more where nothing is thrown.
 *
 * A stub is a label like the exits (U<n>), from StubBase on; the end of its instruction is U<n>_e, the place behind its test U<n>_b (FIRE_UWR). */
static const char* Var(FgGen* g, FgFlow* st, int depth, int slot, FcDict* locals);
static const char* ScalarName(FgGen* g, FgFunc* f, FgFlow* st, int k);
static const char* ArrayCheckText(FgGen* g, const char* v, int elem);
static int fgKnownArrayElem(FgGen* g, FgFunc* f, const char* v);

/* The label for a test of the instruction that is written: to NULL - its end (its value is then the one of the `resume`), "b" - right behind the test (with a
 * place: its end as well), else a label. Outside of a program with a `resume`: the exit. */
static const char* StubLabel(FgGen* g, FgFunc* f, FgFlow* st, FcDict* locals, const char* to, const char* fix) {
    const char* exit = ExitLabel(g, f, st, locals);
    FgStub* s;
    FcBuf arrays = {0};
    int k;
    if (!ResumeOn || !g->stepStubs) return exit;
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

static FcList* StubsBegin(FgGen* g, FcChunk* chunk, const FgInstr* ins, const FgFlow* st, FcBuf* sb, FgFlow** pre) {
    const FcResumeAt* place = fcChunkResumeAt(chunk, ins->next);
    g->stepPlace = place;
    g->stepTo = NULL;
    g->stepStubs = sb ? fcListNew(g->c) : NULL;
    if (sb && place && place->kind == RP_Skip) *pre = fgFlowClone(g, st);
    /* (the function of the place is one of the program, from the first round on) */
    if (place && (place->kind == RP_Local || place->kind == RP_Store || (place->kind == RP_Value && place->index != 0xFFFF))) GetFunc(g, (FcProto*)chunk->functions->items[place->index], FK_Method, 0);
    return g->stepStubs;
}
/* `v_` into the slot k of the state `st`: what the code behind it knows of the slot holds. `exit`: where an exception leaves to (a value that cannot be there) */
static const char* StubIntoSlot(FgGen* g, FgFunc* f, FgFlow* st, int k, const char* exit, bool looked) {
    FcBuf b = {0};
    int type = k < 64 ? st->types[k] : TypeUnknown, kind = BaseKindOfType(type);
    bool ref = k >= 64 || ((st->refs >> k) & 1ULL) != 0;
    const char* test = NULL;
    const char* zero = NULL;
    const char* slot = SlotName(g, st->region, k);
    fcBufStr(&b, "");
    if ((type & TypeNone) != 0) kind = KindUnknown;
    if (k < 64 && ((st->scalar >> k) & 1) != 0) {
        const char* c = kind == KindFloat ? "f" : kind == KindWord ? "w" : "i";
        const char* k0 = kind == KindFloat ? "K_Float" : kind == KindWord ? "K_Word" : kind == KindBool ? "K_Bool" : "K_Int";
        return fcFmt(g->c, "%s = v_.kind == %s ? (%s)v_.%s : 0;", ScalarName(g, f, st, k), k0, kind == KindFloat ? "Real" : kind == KindWord ? "FireWord" : kind == KindBool ? "bool" : "FireInt", c);
    }
    switch (kind) {
        case KindInt: test = fcFmt(g->c, "v_.kind == K_Int && v_.reserved == 0 && v_.unit == %s%s", UnitC(g, UnitOfType(type)), type & (NarrowBit | CutBit) ? " && (FireInt)v_.i == v_.i" : ""); break;
        case KindFloat: test = fcFmt(g->c, "v_.kind == K_Float && v_.unit == %s", UnitC(g, UnitOfType(type))); break;
        case KindBool: test = "v_.kind == K_Bool"; break;
        case KindWord: test = "v_.kind == K_Word"; break;
        case KindChar: test = "v_.kind == K_Char"; zero = "Char(0)"; break;
        case KindEnum: test = fcFmt(g->c, "v_.kind == K_Int && v_.reserved == %d", UnitOfType(type) + 1); break;
        case KindStr: test = "v_.kind == K_String"; break;
        case KindObj:
            if (!looked && ExactTArgsOf(g, type)) test = "0";
            else {
                const char* name = InterfaceOfType(g, type) ? InterfaceOfType(g, type) : ObjClass(g, type)->name;
                fcSetAdd(g->isOfTypes, name);
                test = fcFmt(g->c, "v_.kind == K_Class && (!leafAlive(v_) || %s(v_))", IsOfFn(g, name));
            }
            break;
        case KindArr: test = looked ? "v_.kind == K_Array" : "0"; break;
        case KindBuf: test = looked ? "v_.kind == K_Buffer" : "0"; break;
        case KindUnknown: break;
        default: test = "0"; break;
    }
    if (test) {
        /* (no object, no array where the code knows of one: the test every access has whether it is destroyed finds that, destroyedError; in #performance nothing
         * is tested, there it is what a destroyed object is) */
        bool gone = kind == KindObj || kind == KindArr || kind == KindBuf || kind == KindStr;
        if (kind == KindInt || kind == KindFloat || kind == KindBool || kind == KindWord) zero = ScalarValueOf(g, kind, UnitOfType(type), "0");
        if (IsNullable(type)) zero = "Undef()";
        else if (zero && kind != KindChar)   /* (written as a number: the C compiler goes on knowing that the slot has one) */
            return fcFmt(g->c, "%s = %s;", slot, ScalarValueOf(g, kind, UnitOfType(type), fcFmt(g->c, "(%s ? v_.%s : 0)", test, kind == KindFloat ? "f" : kind == KindWord ? "w" : "i")));
        fcBufFmt(&b, "if (!(%s)%s) %s ", test, IsNullable(type) || gone ? " && v_.kind != K_Undefined" : "",
            zero ? fcFmt(g->c, "v_ = %s;", zero) : fcFmt(g->c, "{ resumeMisfit(); goto %s; }", exit));
    }
    else if (!ref) fcBufStr(&b, "if (isRef(v_)) retain(v_); ");   /* (a text where the code counts none: it is never freed) */
    if ((kind == KindStr || kind == KindObj || kind == KindArr || kind == KindBuf) && !IsNullable(type))
        fcBufFmt(&b, "if (v_.kind == K_Undefined) v_ = %s(); ", kind == KindStr ? "resumeNoText" : "resumeNothing");
    fcBufFmt(&b, "%s = v_;", slot);
    return fcBufDone(g->c, &b);
}
/* `v_` into the variable `v` (the function of the place saw to its type) */
static const char* StubIntoVar(FgGen* g, FgFunc* f, const char* v) {
    if (ScalarVarOf(g, f, v)) {
        const char* c = ScalarVarCType(g, f, v);
        bool real = streq0(c, "Real"), word = streq0(c, "FireWord");
        return fcFmt(g->c, "%s = (%s)(v_.kind != K_Undefined ? v_.%s : 0);", v, c, real ? "f" : word ? "w" : "i");
    }
    return VarRef(g, VarKey(g, f, v)) ? fcFmt(g->c, "{ Value o_ = %s; %s = v_; retain(v_); release(o_); }", v, v) : fcFmt(g->c, "if (isRef(v_)) retain(v_); %s = v_;", v);
}
/* the constant of a check that was resumed, into the variable or the slot */
static const char* StubZero(FgGen* g, FgFunc* f, FcChunk* chunk, FgFlow* st, FcDict* locals, const FcResumeAt* place) {
    const FcConst* k = fgConst(chunk, place->index);
    const char* v = place->slot != 0xFFFF ? Var(g, st, 0, place->slot, locals) : st->depth <= 64 ? st->alias[st->depth - 1] : NULL;
    int at = st->depth - 1;
    const char* number = k->kind == CK_Undefined ? "0" : fcFmt(g->c, "(%s).%s", Constant(g, k), k->kind == CK_Float ? "f" : k->kind == CK_Word ? "w" : "i");
    if (v) {
        if (ScalarVarOf(g, f, v)) return fcFmt(g->c, "%s = (%s)%s;", v, ScalarVarCType(g, f, v), number);
        return VarRef(g, VarKey(g, f, v)) ? fcFmt(g->c, "{ Value o_ = %s; %s = %s; retain(%s); release(o_); }", v, v, Constant(g, k), v) : fcFmt(g->c, "%s = %s;", v, Constant(g, k));
    }
    if (at < 64 && ((st->scalar >> at) & 1) != 0) return fcFmt(g->c, "%s = %s;", ScalarName(g, f, st, at), number);
    return fcFmt(g->c, "%s = %s;", SlotName(g, st->region, at), Constant(g, k));
}
/* A store that was resumed stores nothing; the assignment has its value all the same */
static const char* StubSkip(FgGen* g, FgFunc* f, const FgInstr* ins, FgFlow* pre, FgFlow* st) {
    int to = st->depth - 1, from = pre->depth - 1;
    const char* v;
    if (ins->op == OP_SetStaticField || ins->op == OP_SetStaticFieldOnInit || ins->op == OP_SetFieldOnThis || to < 0) return "";
    if (to < 64 && st->alias[to]) return "";
    if (from < 64 && ((pre->scalar >> from) & 1) != 0) {
        const char* n = ScalarName(g, f, pre, from);
        if (to < 64 && ((st->scalar >> to) & 1) != 0) return fcFmt(g->c, "%s = %s;", ScalarName(g, f, st, to), n);
        v = ScalarValueOf(g, KindOfType(pre->types[from]), UnitOfType(pre->types[from]), n);
    }
    else v = from < 64 && pre->alias[from] ? pre->alias[from] : SlotName(g, pre->region, from);
    return fcFmt(g->c, "%s = %s;", SlotName(g, st->region, to), v);
}
/* The list of the scope `depth` for an object that a `resume` gives to a variable of it. No list is made for this: the code without an exception would have to look
 * after it. Then the next scope outside that has one takes the object. */
static const char* StubOwner(FgGen* g, FgFunc* f, const FgFlow* st, int depth) {
    int k = st->scopeCount - 1 - depth;
    if (k < 0) k = 0;
    if (depth != RP_Global) for (; k >= 0; k--) if (st->scopes[k].id != GlobalScope && fgISetHas(g->c, f->needsList, st->scopes[k].id)) return fcFmt(g->c, "&%s", ListName(g, st->scopes[k].id));
    return "g_globalOwn";
}
/* The instruction is written: the stubs of its tests */
static void StubsEnd(FgGen* g, FgFunc* f, FcChunk* chunk, const FgInstr* ins, FgFlow* st, FcBuf* sb, FcDict* locals, FcList* stubs, FgFlow* pre, const FgStep* result) {
    const FcResumeAt* place = g->stepPlace;
    FgFlow* after = g->stepTo && result->jumpState ? result->jumpState : st;
    FgOut* o;
    const char* arrays;
    const char* list = NULL;
    FcBuf ab = {0};
    int i, k;
    g->stepStubs = NULL;
    if (!sb || !stubs || stubs->count == 0) return;
    o = OutOf(f, st->region);
    if (!o->stubs) o->stubs = fcListNew(g->c);
    for (k = st->scopeCount - 1; k >= 0 && !list; k--)
        if (fgISetHas(g->c, f->needsList, TempOf(st->scopes[k].id))) list = fcFmt(g->c, "&%s", ListName(g, TempOf(st->scopes[k].id)));
        else if (fgISetHas(g->c, f->needsList, st->scopes[k].id)) list = fcFmt(g->c, "&%s", ListName(g, st->scopes[k].id));
    if (!list) list = "g_globalOwn";
    fcBufStr(&ab, "");
    for (k = 0; k < after->arrayCount; k++) fcBufFmt(&ab, " %s", ArrayCheckText(g, after->arrays[k], fgKnownArrayElem(g, f, after->arrays[k])));
    arrays = fcBufDone(g->c, &ab);
    for (i = 0; i < stubs->count; i++) {
        FgStub* s = (FgStub*)stubs->items[i];
        int line, src;
        s->end = ((FgStub*)stubs->items[0])->id;
        s->list = list;
        fgLocation(chunk, ins->addr, &src, &line);
        s->line = line > 0 ? line : 0;
        if (!s->to) {
            s->arrays = arrays;
            if (g->stepTo) s->to = g->stepTo;
        }
        if (s->call || (s->fix && strstr(s->fix, "v_")) || !place || (s->to && !g->stepTo)) {}   /* (no value of its own) */
        else if (place->kind == RP_Value || place->kind == RP_Local || place->kind == RP_Store) {
            bool looked = place->index != 0xFFFF;
            const char* v;
            if (looked) s->call = fcFmt(g->c, "%s(%s, v_)", GetFunc(g, (FcProto*)chunk->functions->items[place->index], FK_Method, 0)->name, fgCallerInstance(f));
            if (place->kind == RP_Local || (place->kind == RP_Value && place->slot != RP_Temp)) s->list = StubOwner(g, f, st, place->kind == RP_Local ? 0 : place->slot);
            if (place->kind == RP_Local) s->post = StubIntoVar(g, f, Var(g, st, 0, place->slot, locals));
            else if (place->kind == RP_Store) {
                const char* field = fgConstStr(chunk, ins->a[0]);
                s->post = fcFmt(g->c, "if (v_.kind != K_Undefined) { claimToHolder(self, v_, %s); %s(self, v_%s); FIRE_TAKE_RESUMED(); FIRE_UW(%s); }", s->list, FieldFn(g, "sf", field),
                    FieldTail(g, field, f, FieldHasList(g, field) ? s->list : NULL), s->exit);
            }
            else if (after->depth <= 64 && (v = after->alias[after->depth - 1]) != NULL) s->post = StubIntoVar(g, f, v);
            else s->post = StubIntoSlot(g, f, after, after->depth - 1, s->exit, looked);
        }
        else if (place->kind == RP_Zero) s->post = StubZero(g, f, chunk, st, locals, place);
        else s->post = StubSkip(g, f, ins, pre, st);
        fcListAdd(g->c, o->stubs, s);
    }
    fcBufFmt(sb, "U%d_e: FIRE_UNUSED_LABEL;\n", ((FgStub*)stubs->items[0])->id);
}
static bool StubsCall(const FgOut* o) {
    int i;
    for (i = 0; o->stubs && i < o->stubs->count; i++) if (((const FgStub*)o->stubs->items[i])->call) return true;
    return false;
}
static void StubText(FgGen* g, FgFunc* f, const FgStub* s, bool rare, FcBuf* out) {
    bool value = s->call || (s->fix && strstr(s->fix, "v_")) || (s->post && strstr(s->post, "v_"));
    fcBufFmt(out, "U%d: FIRE_UNUSED_LABEL;\n    if (g_unwind.kind != UW_RESUMED) goto %s;\n", s->id, s->exit);
    if (value) fcBufFmt(out, "    { Value v_ = resumeTake(%s);\n", s->list);
    else fcBufStr(out, "    clearUnwind();\n");
    if (s->fix) fcBufFmt(out, "    %s\n", s->fix);
    /* (a function that has its frame only where something throws: here as well) */
    if (s->call && rare) fcBufFmt(out, "    v_ = (FIRE_TF_RARE(TF, &kFI_%s[0], %d%s) ? Undef() : (tfv_ = %s, FIRE_TF_LEAVE(TF), tfv_));", f->name, s->line, g->program->noStackGuard ? ", 0" : ", FIRE_STACK_LOW()", s->call);
    else if (s->call) fcBufFmt(out, "    v_ = %s;", s->call);
    if (s->call) fcBufFmt(out, " FIRE_UW(%s); adopt(v_, %s);\n", s->exit, s->list);
    if (s->post && *s->post) fcBufFmt(out, "    %s\n", s->post);
    if (value) fcBufStr(out, "    }\n");
    if (s->arrays && *s->arrays) fcBufFmt(out, "   %s\n", s->arrays);
    if (!s->to) fcBufFmt(out, "    goto U%d_e;\n", s->end);
    else if (streq0(s->to, "b")) fcBufFmt(out, "    goto U%d_b;\n", s->id);
    else fcBufFmt(out, "    goto %s;\n", s->to);
}
/* The stubs of the code `o` (that no part has taken) */
static void StubsText(FgGen* g, FgFunc* f, FgOut* o, bool rare, FcBuf* out, bool take) {
    int i;
    for (i = 0; o->stubs && i < o->stubs->count; i++) {
        FgStub* s = (FgStub*)o->stubs->items[i];
        if (s->taken) continue;
        StubText(g, f, s, rare, out);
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
static void StubsOfPart(FgGen* g, FgFunc* f, const char* from, const char* to, FcBuf* out) {
    const char* q;
    for (q = from; q < to; q++)
        if (q[0] == 'U' && isdigit((unsigned char)q[1]) && atoi(q + 1) >= StubBase) {
            FgStub* s = StubById(f->root, atoi(q + 1));
            if (!s || s->taken) continue;
            s->taken = true;
            StubText(g, f, s, false, out);
        }
}
