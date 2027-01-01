/* native/forge/gen/cppgenerator8.c - the generator, part 8: StepCore from MakeLambda on - lambdas, the guards of
 * the prologue, the type arguments, strings, arrays and buffers, ownership, pointers, exceptions and the fire threads; the end of the switch.
 * The probes and the selectors of lambdas with their reflection (gen/reflection.c). */

/* ---- the instructions from MakeLambda on ---- */

/* The helper that an element access calls when its own test at the place failed: the out-of-line part of aget_g/aset_g where IndexHelpers splits them
 * (gen/cppgenerator2.c) - their inline test would only repeat the one that failed. */
#define AgetSlow(gen) fcFmt((gen)->c, "%saget_g%s", Px, !Modular && (gen)->program->optimize != 1 ? "s" : "")
#define AsetSlow(gen) fcFmt((gen)->c, "%saset_g%s", Px, !Modular && (gen)->program->optimize != 1 && !(gen)->usesThreads ? "s" : "")
static int fgAeBits(int type) { return type == AE_I8 || type == AE_F8 || type == AE_U8 ? 8 : type == AE_I16 || type == AE_F16 ? 16 : type == AE_I32 || type == AE_F32 ? 32 : 64; }
static FgStep fgStepEdges(bool fallsThrough, const FgEdges* edges) { FgStep r = fgStepEnd(edges); r.fallsThrough = fallsThrough; return r; }
static FcList* xItemsS(FgSC* x, int first, int count, bool refs) {
    FcList* items = fcListNew(g->c);
    int i;
    for (i = first; i < first + count; i++) fcListAdd(g->c, items, (void*)(refs ? SR(i) : S(i)));
    if (items->count == 0) fcListAdd(g->c, items, (void*)"Undef()");
    return items;
}
#define ITEMS(first, count, refs) xItemsS(x, (first), (count), (refs))
/* ---- CheckWhere (feature level 8; the text: compiler.c EmitWhereChecks, the test: fire_rt.h FireWhere) ---- */
/* the parameter of a place; a small letter: a `ref` parameter, what it refers to */
static const char* xWhereSlot(FgSC* x, const char* place) {
    const char* v = Var(g, st, 0, atoi(place + 1), locals);
    return place[0] >= 'a' ? fcFmt(g->c, "derefArg(%s)", v) : v;
}
/* the type argument a place gives (NULL: none); `v`: the parameter */
static const char* xWhereInner(const char* place) { return place[0] == 'D' ? strchr(place, '\x03') + 1 : place; }   /* (deeper in a type argument, "D<steps>\x03<place>") */
static const char* xWhereSteps(FgSC* x, const char* place) {
    if (!g->targSteps) { g->targSteps = true; g->version++; }
    return CString(g, fcStrN(g->c, place + 1, strcspn(place, "\x03") - 1));
}
/* The kinds of a lambda's parameter (or result) for a condition (compiler.c WhereLambdaKinds) as the generated code tests them: the classes that are of the class or the interface, and
 * for a parameter those it derives from; `c?Dog` in a module, which does not know the classes of the others. */
static const char* xWhereKinds(FgSC* x, const char* tests, bool result) {
    FcBuf b = {0};
    const char* s = tests;
    int i;
    fcBufStr(&b, "");
    while (*s) {
        size_t n = strcspn(s, ",&|\x07");
        fcBufStr(&b, fcStrN(g->c, s, n));
        if (n > 2 && (s[0] == 'c' || s[0] == 'i') && s[1] == ':') {
            const char* cls = fcStrN(g->c, s + 2, n - 2);
            const FcRtClass* r;
            for (r = s[0] == 'c' && !result ? fgClassOf(g, cls) : NULL; r && (r = r->base) != NULL; ) fcBufFmt(&b, ",c:%s", r->name);
            for (i = 0; i < g->classList->count; i++) {
                const FcRtClass* rc = ((FgClassInfo*)g->classList->items[i])->rc;
                if (!streq0(rc->name, cls) && ViewToken(g, rc, cls, 0) != NULL) fcBufFmt(&b, ",c:%s", rc->name);
            }
            if (Modular) fcBufFmt(&b, ",c?%s", cls);
        }
        s += n;
        if (*s == '\x07') { n = strcspn(s, "&|"); fcBufStr(&b, fcStrN(g->c, s, n)); s += n; }
        if (*s) fcBufChar(&b, *s++);
    }
    return fcBufDone(g->c, &b);
}
static const char* xWherePlaceTArg(FgSC* x, const char* place, const char* v) {
    if (place[0] == 'D') return fcFmt(g->c, "(const TArg*)fireWhereStep(&wo_, %s, %s)", xWherePlaceTArg(x, xWhereInner(place), v), xWhereSteps(x, place));
    if ((place[0] & 0x5F) == 'E') return TArgOfExpr(g, "$array", 0, OwnerIn(g, v));
    {
        const char* k = strchr(place, ',') + 1;
        return fcFmt(g->c, "(%s.kind == K_Class && leafAlive(%s) ? %s : NULL)", v, v, TArgOfExpr(g, strchr(k, ',') + 1, atoi(k), OwnerIn(g, v)));
    }
}
static FgStep xCheckWhere(FgSC* x) {
    FcList* p = fgSplit(g->c, xStr(x, ins->a[0]), '\x01');
    const char* token = (const char*)p->items[3];
    const char* conds = (const char*)p->items[4];
    FcList* places = *(const char*)p->items[5] ? fgSplit(g->c, (const char*)p->items[5], ';') : fcListNew(g->c);
    bool own = token[0] == '$' && token[strlen(token) - 1] == '@';
    bool ofArray = token[0] == '$' && fcEndsWith(token, "@$array");
    int k = atoi(token + 1), n = 0, i, a;
    FcBuf b = {0}, fill = {0};
    const char* known;
    const char* keep = "";   /* (what a condition with another type parameter in it needs for the result to be kept) */
    bool open = false;
    FcList* alts = fgSplit(g->c, conds, '|');
    FgDollarAround around;
    around.open = false; around.callTArgs = f->hasCallTArgs ? "ctargs" : NULL;
    around.owner = SelfObj(f);
    fcBufStr(&fill, "");
    for (a = 0; a < alts->count; a++) {
        FcList* l = fgSplit(g->c, (const char*)alts->items[a], '&');
        for (i = 0; i < l->count; i++, n++) {
            const char* t = (const char*)l->items[i];
            const char* want = "NULL";
            const char* unit = "0";
            const char* text = "NULL";
            char form = t[0];
            if (form == 'W') text = CString(g, t + 1);
            else if (form == 'I') unit = UnitC(g, UnitId(g, DemandUnit(g, t + 1)));
            else if (form == 'T' && t[1] == '$') {
                FcList* q = fgSplit(g->c, t + 1, '\x02');
                const char* tok = (const char*)q->items[0];
                const char* place = q->count > 1 ? (const char*)q->items[1] : "";
                want = TArgText(DollarAround(g, tok, &around));
                open = true;
                if (tok[strlen(tok) - 1] == '@') {
                    if (own) keep = fcFmt(g->c, "%s && ctargs[%d]", keep, atoi(tok + 1)); else keep = " && 0";
                    if (*place) want = fcFmt(g->c, "(%s ? %s : %s)", want, want, xWherePlaceTArg(x, place, xWhereSlot(x, xWhereInner(place))));
                } else keep = " && 0";
            } else if (form == 'T' && strchr(t, '$')) {   /* (`is of List<K>`: with a K that is not known here, any List) */
                const char* s;
                const char* all = "1";
                for (s = t; (s = strchr(s, '$')) != NULL; ) {
                    size_t tl = strcspn(s, ",<>");
                    all = fcFmt(g->c, "%s && %s", all, TArgText(DollarAround(g, fcStrN(g->c, s, tl), &around)));
                    s += tl;
                }
                want = fcFmt(g->c, "((%s) ? %s : %s)", all, TArgText(TokenCExpr(g, t + 1, DollarAround, &around)), TArgRef(g, fcStrN(g->c, t + 1, strcspn(t + 1, "<"))));
                open = true;
                keep = " && 0";
            } else if (form == 'T' && !streq0(t, "Tany")) want = TArgRef(g, t + 1);
            fcBufFmt(&fill, " w_[%d].form = '%c'; w_[%d].last = %s; w_[%d].want = %s; w_[%d].text = %s; w_[%d].unit = %s;", n, form, n, i + 1 == l->count ? "true" : "false", n, want, n, text, n, unit);
        }
    }
    known = own ? (f->hasCallTArgs ? fcFmt(g->c, "(ctargs ? ctargs[%d] : NULL)", k) : "NULL") : token[0] != '$' ? TArgText(TokenCExpr(g, token, DollarAround, &around)) : fgHasSelf(f) ? TArgOfExpr(g, token + fgIndexOf(token, '@') + 1, k, SelfObj(f)) : "NULL";
    fcBufFmt(&b, "{ static const void* ok_; static const FireWhereOps wo_ = { fireWhereTArgType, fireWhereTArgValue, (const void* (*)(Value))%s, fireWhereTArgDisplay, fireWhereTArgShown, %s }; const TArg* h_ = %s; const void* k_ = %s; if (FIRE_UNLIKELY(%s ok_ != k_)) { FireWhere w_[%d]; FireWhereAsk q_; int r_ = -1;%s"
        " q_.ops = &wo_; q_.w = w_; q_.n = %d; q_.method = %s; q_.param = %s; q_.says = %s;",
        (TArgOfExpr(g, "$array", 0, OwnerIn(g, "v")), TArgOfFn(g, "$array", 0)), g->targSteps ? fcFmt(g->c, "%stargStep", Px) : "NULL", known, own && f->hasCallTArgs ? "(const void*)ctargs" : "(const void*)h_", own && !places->count ? "h_ &&" : "!h_ ||", n, fcBufDone(g->c, &fill), n, CString(g, (const char*)p->items[0]), CString(g, (const char*)p->items[1]), CString(g, (const char*)p->items[2]));
    fcBufFmt(&b, " if (h_) { r_ = fireWhereKnown(&q_, h_); if (r_ > 0%s) ok_ = k_; }", keep);
    if (!own) {
        if (ofArray) fcBufFmt(&b, " if (r_ < 0) fireWhereArray(&q_, self, 1, %s);", open ? "NULL" : "&ok_");
        else fcBufStr(&b, " if (!h_) fireWhereKnown(&q_, NULL);");
    } else {
        for (i = 0; i < places->count; i++) {
            const char* place = (const char*)places->items[i];
            int slot = atoi(xWhereInner(place) + 1), j;
            const char* v;
            const char* ok = open ? "NULL" : "&ok_";
            bool typed = false;
            for (j = 0; f->specParams && j < f->specParams->count; j++) if (((FgSpecParam*)f->specParams->items[j])->slot == slot && ((FgSpecParam*)f->specParams->items[j])->kind != 0) typed = true;
            if (typed) continue;   /* (a copy for type arguments that are known) */
            v = xWhereSlot(x, xWhereInner(place));
            fcBufFmt(&b, " if (%s) ", i ? "r_ < 0 && !g_unwind.active" : "r_ < 0");
            if ((place[0] & 0x5F) == 'V') fcBufFmt(&b, "fireWhereValue(&q_, %s);", v);
            else if (place[0] == 'D') fcBufFmt(&b, "fireWhereDeep(&q_, %s, %s, %s, %s);", v, xWherePlaceTArg(x, xWhereInner(place), v), xWhereSteps(x, place), ok);
            else if ((place[0] & 0x5F) == 'L') {
                const char* at = strchr(place, ',') + 1;
                fcBufFmt(&b, "fireWhereLambda(&q_, %s, %d, %s, NULL, NULL);", v, atoi(at), CString(g, xWhereKinds(x, strchr(at, ',') + 1, atoi(at) < 0)));
            }
            else if ((place[0] & 0x5F) == 'E') fcBufFmt(&b, "fireWhereArray(&q_, %s, %d, %s);", v, atoi(strchr(place, ',') + 1), ok);
            else fcBufFmt(&b, "fireWhereObject(&q_, %s, %s, %s);", v, xWherePlaceTArg(x, place, v), ok);
        }
    }
    fcBufStr(&b, " } }");
    xE(x, fcBufDone(g->c, &b));
    xCheck(x);
    g->kindsKept = true;
    return xNext(x);
}

/* The text of CheckLambdaTypes for the C (TYPING phase 4): a declared class `c:X` also takes the classes X derives from (the VM asks its classes); a
 * parameter of a type parameter `t:$k@Class` / `t:$k@` becomes `t:c<i>` / `t:m<i>`, the i-th of the type arguments `*fill` puts into `lt_` (DECISIONS
 * Nachtrag 21.12.2026 (5); `*count` of them) */
typedef struct FgLamT { FgSC* x; FcBuf fb; int n; FgDollarAround around; } FgLamT;
static void xLamTParam(void* ctx, const char* alt, FcBuf* out) {
    FgLamT* t = (FgLamT*)ctx;
    FgSC* x = t->x;
    size_t al = strlen(alt);
    /* (`$k@$array`, the element type of the array of `class extends T[]`: like a call's type argument, not checked where the array
     * carries none at run time - an `int[][]` as an `any a[]`, as in the VM (vmLamTRes)) */
    fcBufFmt(out, "t:%c%d", alt[al - 1] == '@' || (al > 7 && streq0(alt + al - 7, "@$array")) ? 'm' : 'c', t->n);
    fcBufFmt(&t->fb, " lt_[%d] = %s;", t->n, TArgText(TokenCExpr(g, alt + 2, DollarAround, &t->around)));
    t->n++;
}
static const char* xLamTypesText(FgSC* x, const char* text, const char** fill, int* count) {
    FgLamT t;
    const char* r;
    memset(&t, 0, sizeof t);
    t.x = x;
    t.around.callTArgs = f->hasCallTArgs ? "ctargs" : NULL;
    t.around.owner = SelfObj(f);
    fcBufStr(&t.fb, "");
    r = fgLamTypesText(g, text, xLamTParam, &t);
    *fill = fcBufDone(g->c, &t.fb);
    *count = t.n;
    return r;
}

static FgStep xMakeLambda(FgSC* x) {
    bool capturing = ins->op == OP_MakeLambdaCapturing, hasOn = ins->a[1] != 0, anyDefault = false;
    int captures = capturing ? ins->a[2] : 0, first, i;
    FcProto* proto;
    FgFunc* target;
    FcBuf defaultsInit = {0};
    FcBuf caps = {0};
    const char* lambdaTArgs;
    Need(captures + (hasOn ? 1 : 0));
    proto = (FcProto*)x->chunk->functions->items[ins->a[0]];
    target = GetFunc(g, proto, FK_Lambda, captures);
    fcBufStr(&defaultsInit, "");
    fcBufStr(&caps, "");
    if (proto->selectorPath) {
        const char* key = fgJoin(g->c, proto->selectorPath, "\x01");
        FgSelectorPath* sp = (FgSelectorPath*)fcDictGet(g->selectorPaths, key);
        UseReflection(g);
        if (!sp) {
            fgPermIn(g);
            sp = (FgSelectorPath*)fcAlloc(g->c, sizeof *sp);
            sp->name = fcFmt(g->c, "%skSel%d", Px, fcDictCount(g->selectorPaths));
            sp->path = proto->selectorPath;
            fcDictPut(g->selectorPaths, key, sp);
            fgPermOut(g);
            g->version++;
        }
        fcBufFmt(&defaultsInit, " l->sel = %s; l->nsel = %d;", sp->name, proto->selectorPath->count);
    }
    for (i = 0; proto->paramDefaults && i < proto->paramDefaults->count; i++) if (proto->paramDefaults->items[i]) anyDefault = true;
    if (anyDefault) {
        int required = 0;
        for (i = 0; i < proto->paramDefaults->count; i++) if (proto->paramDefaults->items[i]) GetFunc(g, (FcProto*)proto->paramDefaults->items[i], FK_Init, 0);
        while (required < proto->paramCount && (required >= proto->paramDefaults->count || !proto->paramDefaults->items[required])) required++;
        fcBufFmt(&defaultsInit, " l->nreq = %d; l->dflt = %s_d;", required, target->name);
        fcSetAdd(g->lambdaDefaults, target);
    }
    first = d - captures - (hasOn ? 1 : 0);
    for (i = 0; i < captures; i++) { const char* s = S(first + i); fcBufFmt(&caps, " lamCaps(l)[%d] = %s; retain(%s);", i, s, s); }
    if (captures > 0) fcBufFmt(&caps, " lamOwnStore(l, &%s);", OwnerList());
    lambdaTArgs = g->pendingLambdaTArgs ? fcFmt(g->c, " l->targs = %s;", g->pendingLambdaTArgs) : "";
    g->pendingLambdaTArgs = NULL;
    {
        const char* owner = OwnerList();
        const char* on = hasOn ? S(d - 1) : "Undef()";
        const char* dI = fcBufDone(g->c, &defaultsInit);
        const char* cI = fcBufDone(g->c, &caps);
        const char* pt = "";
        if (proto->paramTypes && proto->paramTypes->count == proto->paramCount) {   /* (the types of its parameters: CheckLambdaTypes - TYPING phase 4) */
            FcList* items = fcListNew(g->c);
            bool typed = false;
            for (i = 0; i < proto->paramTypes->count; i++) {
                const char* t = (const char*)proto->paramTypes->items[i];
                if (t && *t) typed = true;
                fcListAdd(g->c, items, (void*)CString(g, t ? t : ""));
            }
            if (typed) pt = fcFmt(g->c, " static const char* const pt[] = {%s}; l->ptypes = pt;", fgJoin(g->c, items, ", "));
        } else if (proto->paramTypes && proto->paramTypes->count == proto->paramCount + 1) {   /* (with its full signature: the result last - Lam.psigs) */
            FcList* items = fcListNew(g->c);
            FcList* sigs = fcListNew(g->c);
            for (i = 0; i < proto->paramTypes->count; i++) {
                const char* t = (const char*)proto->paramTypes->items[i];
                const char* sg = proto->paramSigs && i < proto->paramSigs->count ? (const char*)proto->paramSigs->items[i] : "";
                fcListAdd(g->c, items, (void*)CString(g, i == proto->paramCount || (t && t[0] == '&') ? fgLamResultDesc(g, t) : t ? t : ""));
                fcListAdd(g->c, sigs, (void*)CString(g, sg ? sg : ""));
                fgLamUnit(g, sg);
            }
            /* (one array: its address stands for the types and the signature - lamTypesSeen) */
            pt = fcFmt(g->c, " static const char* const pt[] = {%s, %s}; l->ptypes = pt; l->psigs = pt + %d;", fgJoin(g->c, items, ", "), fgJoin(g->c, sigs, ", "), proto->paramTypes->count);
        }
        if (proto->refMask != 0) dI = fcFmt(g->c, " l->refs = %uu;%s", (unsigned)proto->refMask, dI);
        E("{ Lam* l = allocLam(%d, %d, %s_t, &%s); lamSetOn(l, %s);%s%s%s%s %s = LamV(l); }", proto->paramCount, captures, target->name, owner, on, dI, lambdaTArgs, cI, pt, S(first));
    }
    d = first + 1; SetR(first, true);
    if (ScalarsOn && !Wrapped && target->index < 0xFFFF && g->funcs->items[target->index] == target) { SetT(first, TypeOf(KindLam, target->index + 1)); g->kindsKept = true; }
    return Next();
}

static void LamBefore(FgGen* gg, FgFunc* ff, FcChunk* chunk, const FgInstr* i, FgFlow* fst) {
    FgSC xs = { gg, ff, NULL, NULL, NULL, NULL, NULL, 0, NULL, -1 };
    FgSC* x = &xs;
    int op = i->op;
    if (!(op == OP_SetField || op == OP_SetFieldClaim || op == OP_SetFieldOnThis) || fst->depth < 1 || fst->depth > 64) return;
    st = fst; d = fst->depth;
    xNoteLam(x, fcFmt(FG_TMP, "F.%s", fgConstStr(chunk, i->a[0])), fst->depth - 1);
}
static void LamAfter(FgGen* gg, FgFunc* ff, FcChunk* chunk, const FgInstr* i, FgFlow* fst, int before, FcDict* flocals) {
    FgSC xs = { gg, ff, NULL, NULL, NULL, NULL, NULL, 0, NULL, -1 };
    FgSC* x = &xs;
    int top = fst->depth - 1, k, lam = 0;
    st = fst; d = fst->depth;
    switch (i->op) {
        case OP_ClaimToScope: case OP_ReleaseTemps: case OP_CheckUnit: case OP_CheckLambdaSignature: case OP_CheckLambdaTypes: case OP_GuardTopType: case OP_EnterScope: case OP_ExitScope:
        case OP_CopyArgs: case OP_Jump: case OP_GuardTop:
            return;
        case OP_LoadLocal: lam = xLamGuess(x, VarKey(gg, ff, Var(gg, fst, i->a[0], i->a[1], flocals))); break;
        case OP_LoadGlobal: lam = xLamGuess(x, VarKey(gg, ff, GlobalVar(gg, i->a[0], flocals))); break;
        case OP_GetField: lam = xLamGuess(x, fcFmt(FG_TMP, "F.%s", fgConstStr(chunk, i->a[0]))); break;
        case OP_Dup: if (top >= 1 && top < 64) lam = fst->lam[top - 1]; break;
        default: break;
    }
    for (k = before < top ? before : top; k < 64; k++) if (k >= 0) fst->lam[k] = 0;
    if (top >= 0 && top < 64) fst->lam[top] = (unsigned short)lam;
}

/* May the body of a lambda run other code of the program (then what it is called through can go meanwhile), given arguments that are numbers? Only what loads,
 * computes with and compares its parameters is taken. */
static bool xLamOnlyComputes(FgSC* x, const FgFunc* target) {
    FgCode code = fgDecodedOf(g, target->chunk);
    int i;
    for (i = 0; i < code.n; i++)
        switch (code.p[i].op) {
            case OP_LoadConst: case OP_LoadLocal: case OP_StoreLocal: case OP_StoreLocalPop: case OP_DeclareLocal: case OP_Pop: case OP_Dup: case OP_Return: case OP_Jump:
            case OP_JumpIfFalse: case OP_JumpIfFalsePeek: case OP_JumpIfTruePeek: case OP_JumpIfNotLt: case OP_JumpIfNotLtEq: case OP_JumpIfNotGt: case OP_JumpIfNotGtEq:
            case OP_JumpIfNotEq: case OP_JumpIfNotNotEq: case OP_AndRight: case OP_OrRight: case OP_LogicalNot: case OP_Neg: case OP_Add: case OP_Sub: case OP_Mul: case OP_Div:
            case OP_Mod: case OP_Lt: case OP_LtEq: case OP_Gt: case OP_GtEq: case OP_Eq: case OP_NotEq: case OP_BitAnd: case OP_BitOr: case OP_BitXor: case OP_ShiftLeft:
            case OP_ShiftRight: case OP_ShiftRightLogical: case OP_EnterScope: case OP_ExitScope: case OP_ReleaseTemps: case OP_ClaimToScope: case OP_GuardLocal: case OP_GuardTop:
            case OP_CheckUnit: case OP_ArithLocalConstPop: case OP_IsOfType: case OP_ConvertWidth:
                break;
            default: return false;
        }
    return target->captureCount == 0;
}
/* The copy for numbers a call of the lambda in `slot` can go to; `*test`: what the arguments must be besides (a parameter that may be undefined); NULL: none */
static FgFunc* xLambdaCopy(FgSC* x, int slot, int argc, FgFunc** literal, const char** test) {
    int lam = xLamOf(x, slot), types[16], i, place;
    const char* owner;
    FgFunc* target;
    FgFunc* copy;
    *test = ""; *literal = NULL;
    if (lam <= 0 || lam > g->funcs->count || argc == 0 || argc > 16 || !SlotScalars()) return NULL;
    target = (FgFunc*)g->funcs->items[lam - 1];
    if (target->kind != FK_Lambda || !target->proto || target->proto->paramCount != argc || target->proto->refMask != 0) return NULL;
    for (i = 0; i < argc; i++) {
        int type = Ty(slot + 1 + i), kind = BaseKindOfType(type);
        if ((type & TypeNone) != 0) return NULL;   /* (a round that does not know the argument yet) */
        if (IsNullable(type) && (kind == KindInt ? (type & (NarrowBit | CutBit)) != 0 : kind == KindFloat || kind == KindBool)) type = TypeOf(kind, UnitOfType(type)) | (kind == KindInt ? NarrowBit : 0);
        types[i] = type;
    }
    if (!(copy = NumberCopy(g, target, types, argc, &owner, &place)) || owner) return NULL;
    for (i = 0; i < argc; i++) {
        int type = CAbiOf(g, copy)->paramType[i];
        if (type != 0 && IsNullable(Ty(slot + 1 + i))) *test = fcFmt(g->c, "%s && %s.kind == %s", *test, S(slot + 1 + i), KindOfType(type) == KindInt ? "K_Int" : KindOfType(type) == KindFloat ? "K_Float" : "K_Bool");
    }
    *literal = target;
    return copy;
}
static const char* xLamArg(FgSC* x, int type, int k) {
    const char* v;
    if (IsScalar(k)) return KindOfType(type) == KindFloat ? SF(k) : KindOfType(type) == KindBool ? SB(k) : SN(k);
    v = S(k);
    return KindOfType(type) == KindFloat ? fcFmt(g->c, "%s.f", v) : KindOfType(type) == KindBool ? fcFmt(g->c, "FIRE_TRUTH(%s.i)", v) : fcFmt(g->c, "(FireInt)%s.i", v);
}
/* `f(args)` where f probably (or certainly: KindLam) is a lambda made from a literal of this program, and its arguments are plain numbers: one test that it is
 * this lambda, alive and bound to no object, then the call of its copy for numbers; else the call as everywhere. A lambda that is certainly this one gives what
 * the copy gives on both ways (the same code runs), so the result is a number of the program again - unless an argument
 * may be undefined, which only the other way takes. */
static bool xCallKnownLambda(FgSC* x, int slot, int argc, FgStep* r) {
    FgFunc* literal;
    const char* test;
    const char* s;
    const char* owner;
    const char* call;
    const char* decl;
    const char* hold = "";
    FcList* items;
    FgFunc* copy = xLambdaCopy(x, slot, argc, &literal, &test);
    bool sure = copy && !*test && BK(slot) == KindLam && (Ty(slot) & TypeNone) == 0;
    int i, ret, type;
    if (!copy) return false;
    s = S(slot);
    NoteCopyCall(g, copy, f, ins->addr);
    items = fcListNew(g->c);
    for (i = 0; i < argc; i++) { int pt = CAbiOf(g, copy)->paramType[i]; fcListAdd(g->c, items, (void*)(pt == 0 ? S(slot + 1 + i) : xLamArg(x, pt, slot + 1 + i))); }
    call = fcFmt(g->c, "%s(%s, %s)", CName(g, copy), s, fgJoin(g->c, items, ", "));
    items = fcListNew(g->c);
    for (i = 0; i < argc; i++) fcListAdd(g->c, items, (void*)S(slot + 1 + i));
    decl = CArray(g, "Value", "args", items);
    owner = OwnerList();
    if (g->holdCallee) hold = fcFmt(g->c, "holdTemp(%s, &%s); ", s, owner);
    ret = CAbiOf(g, copy)->retType;
    type = ReturnType(g, copy);
    if (sure && ret != 0) {
        const char* shadow;
        const char* rest = fcFmt(g->c, "%s%scallLamU(%s, %d, args, &%s)", "", "", s, argc, owner);
        SetT(slot, ret);
        shadow = ScalarName(g, f, st, slot);
        E("if (FIRE_LIKELY(lamIs(%s, %s_t)%s)) %s = %s; else { %s%s%s = %s; }", s, literal->name, test, shadow, call, hold, decl, shadow,
            KindOfType(ret) == KindBool ? fcFmt(g->c, "(%s.i != 0)", rest) : CNumberOf(g, ret, rest));
        SetR(slot, false);
        if (slot < 64) { st->alias[slot] = NULL; st->scalar |= 1ULL << slot; }
        g->kindsKept = true;
        Check();
        d = slot + 1; *r = Next(); return true;
    }
    if (sure && IsPlainType(type)) {
        E("if (FIRE_LIKELY(lamIs(%s, %s_t)%s)) %s = %s; else { %s%s%s = callLamU(%s, %d, args, &%s); }", s, literal->name, test, s, xCopyValue(x, copy, call), hold, decl, s, s, argc, owner);
        Check();
        SetR(slot, false); SetT(slot, type); g->kindsKept = true;
    }
    else {
        const char* adopted = IsPlainType(type) && type != TypeNone ? "" : fcFmt(g->c, " adopt(%s, &%s);", s, owner);
        E("if (FIRE_LIKELY(lamIs(%s, %s_t)%s)) { %s = %s;%s } else { %s%s%s = callLamU(%s, %d, args, &%s); adopt(%s, &%s); }", s, literal->name, test, s, xCopyValue(x, copy, call), adopted, hold, decl, s, s, argc, owner, s, owner);
        Check();
        SetR(slot, true); SetT(slot, sure ? type : TypeUnknown); g->kindsKept = true;
    }
    d = slot + 1; *r = Next(); return true;
}

static bool xLamHeldLater(FgSC* x, int slot, int argc) {
    FgFunc* literal;
    const char* test;
    FgFunc* copy = ArgMask() == 0 ? xLambdaCopy(x, slot, argc, &literal, &test) : NULL;
    int i;
    if (!copy) return false;
    for (i = 0; i < argc; i++) if (CAbiOf(g, copy)->paramType[i] == 0) return false;   /* (an argument that is no number: its operators run code) */
    return xLamOnlyComputes(x, literal);
}
static FgStep xCall(FgSC* x) {
    int argc = ins->a[0], slot, i;
    const char* owner;
    int64_t lamMask;
    FcList* argItems;
    unsigned addresses = 0;
    bool anyTake = false;
    Need(argc + 1);
    slot = d - argc - 1;
    if (ArgMask() == 0) { FgStep r; if (xCallKnownLambda(x, slot, argc, &r)) return r; }
    owner = OwnerList();
    lamMask = ArgMask();
    for (i = 0; i < (argc < 16 ? argc : 16); i++) {
        int bits = (int)((lamMask >> (4 * i)) & 15);
        if (bits == 3) addresses |= 1u << i;   /* (an address: a `ref` parameter, callLamRefs) */
        if (bits == 1 || bits == 2) {
            const char* s = S(slot + 1 + i);
            E("%s = copyValue(%s, %s, &%s);", s, s, bits == 2 ? "true" : "false", owner);
            Check();
        }
        else if (bits == 8) {   /* (`f(take x)`: x belongs to the call - the lambda has it like a function has its argument, and what it leaves dies at the end of the call) */
            f->needsArgList = true; anyTake = true;
            ES(xTryTakeStmt(x, S(slot + 1 + i), fcFmt(g->c, "takeArg(%s, &%s, &AL);", S(slot + 1 + i), owner)));
            Check();
        }
        else if (bits == 5) {
            f->needsArgList = true; anyTake = true;
            E("if (takeAlive(%s)) takeArg(%s, &%s, &AL);", S(slot + 1 + i), S(slot + 1 + i), owner);
            Check();
        }
    }
    argItems = fcListNew(g->c);
    if (argc == 0) fcListAdd(g->c, argItems, (void*)"Undef()");
    for (i = slot + 1; i < slot + 1 + argc; i++) fcListAdd(g->c, argItems, (void*)S(i));
    {
        const char* decl = CArray(g, "Value", "args", argItems);
        const char* s = S(slot);
        if (addresses != 0) E("{ %s%s = callLamRefs(%s, %d, args, %uu, &%s); }", decl, s, s, argc, addresses, owner);
        else E("{ %s%s = callLamU(%s, %d, args, &%s); }", decl, s, s, argc, owner);
    }
    if (anyTake) E("finishArgs(%s, &AL);", S(slot));
    Check();
    AdoptResult(slot, TypeUnknown);
    d = slot + 1; return Next();
}

/* What a declared type (`spec`: a class, an interface) says of a value that passed its check; -1: nothing */
static int TypeOfSpec(FgGen* gg, const char* spec) {
    const FcRtClass* rc = DeclaredClass(gg, spec);
    return rc ? ObjType(gg, rc) | (fgParseSpec(gg->c, gg->specCache, gg->condCache, spec)->nonNull ? 0 : NullableBit) : InterfaceType(gg, spec);
}
/* The type of a value after that check, `had` the one before it: the nearer of the two classes - the value is of both. holds: TypesHold. */
static int GuardedType(FgGen* gg, bool holds, const char* spec, int had) {
    int t = holds ? TypeOfSpec(gg, spec) : -1;
    if (t == -1 || had == TypeNone || had == TypeUndefined) return had;
    if (had == TypeUnknown) return t;
    if (BaseKindOfType(had) != KindObj) return had;
    if (!IsNullable(t)) had &= ~NullableBit;
    if (InterfaceOfType(gg, t) || (!InterfaceOfType(gg, had) && ClassIs(ObjClass(gg, had), ObjClass(gg, t)->name))) return had;
    return IsNullable(had) ? t : t & ~NullableBit;
}
static FgStep xGuardLocal(FgSC* x) {
    const char* v = Var(g, st, 0, ins->a[0], locals);
    int declared = ((((ins->a[1] & 0x7F) + 1) | (ins->a[1] & DK_UnitlessBit)) & 0xFF);
    bool cParam = f->cabi && ins->a[0] < f->cabi->paramCount && f->cabi->paramType[ins->a[0]] != 0;
    int kind;
    if (cParam && f->numberCopy) { g->kindsKept = true; return Next(); }   /* (NumberFitsGuard) */
    if (!cParam && fgDkIsString(declared)) {
        const char* guardExit = xCheckExit(x);
        const char* exitText = guardExit ? fcFmt(g->c, " %s", StubTest(g, guardExit)) : "";
        E("if (FIRE_UNLIKELY(%s.kind != K_String && %s.kind != K_Undefined)) { Value o_ = %s; %s = guardStr(%s); retain(%s); release(o_);%s }", v, v, v, v, v, v, exitText);
    }
    else if (!cParam) ES(GuardStmt(g, v, declared, Str(ins->a[2]), xCheckExit(x)));
    kind = KindOfDeclared(declared);
    JoinVarType(g, VarKey(g, f, v), kind == KindBool || kind == KindWord ? DeclaredValueType(g, declared, NULL)
        : ins->a[3] == 0xFFFF ? TypeUnknown : DeclaredValueType(g, (declared & ~DK_UnitlessBit) & 0xFF, Str(ins->a[3])));
    g->kindsKept = true;
    return Next();
}

static FgStep xCheckUnit(FgSC* x) {
    const char* unitText;
    const char* onVariable;
    const char* inPlace;
    int cu;
    Need(1);
    unitText = Str(ins->a[0]);
    if (IsNum(K(d - 1)) && xTypedAdaptUnit(x, unitText)) return Next();
    if (((streq0(unitText, "unitless") && IsNum(BK(d - 1))) || ((streq0(unitText, "#unitless") || streq0(unitText, "#any")) && BK(d - 1) == KindFloat) || (streq0(unitText, "any") && IsNum(BK(d - 1))))
        && IsNullable(Ty(d - 1)) && (Ty(d - 1) & TypeNone) == 0 && (UnitOfType(Ty(d - 1)) == 0 || fcEndsWith(unitText, "any"))) { g->kindsKept = true; return Next(); }
    cu = f->indexOf[ins->addr] - 1;
    if (!(g->stepPlace && g->stepPlace->kind == RP_Skip) && d - 1 < 64 && st->alias[d - 1] && cu + 2 < f->decoded.n && f->decoded.p[cu + 1].op == OP_StoreLocal && f->decoded.p[cu + 2].op == OP_Pop
        && !fgISetHas(g->c, f->targets, f->decoded.p[cu + 1].addr) && !fgISetHas(g->c, f->targets, f->decoded.p[cu + 2].addr)) {
        const char* checkedVar = st->alias[d - 1];
        const FgInstr* back = &f->decoded.p[cu + 1];
        if (streq0(Var(g, st, back->a[0], back->a[1], locals), checkedVar) && (onVariable = AdaptUnitStmt(g, checkedVar, unitText, xCheckExit(x))) != NULL) {
            FgEmit e = xEmitter(x);
            int k;
            for (k = 0; k < 64; k++) if (k != d - 1 && st->alias[k] && streq0(st->alias[k], checkedVar)) MaterializeAlias(g, st, k, &e);
            ES(onVariable);
            return Next();
        }
    }
    {
        const char* s = S(d - 1);
        if ((inPlace = AdaptUnitStmt(g, s, unitText, xCheckExit(x))) != NULL) { ES(inPlace); return Next(); }
        E("%s = %s;", s, AdaptUnitCall(g, S(d - 1), unitText));
    }
    Check();
    return Next();
}

static FgStep xNewArray(FgSC* x) {
    int at, n;
    const FgInstr* p;
    Need(1);
    at = f->indexOf[ins->addr];
    n = f->decoded.n;
    p = f->decoded.p;
    if (at < n && p[at].op == OP_TypeArray && p[at].a[1] == 1 && p[at].a[0] == AE_U8) {
        const char* s = S(d - 1);
        E("%s = FIRE_UNLIKELY(%s.kind == K_Int && %s.i < 0) ? sizeError(%s.i, false) : newBuffer(%s, &%s);", s, s, s, s, s, OwnerList());
        Check();
        SetR(d - 1, true); SetT(d - 1, TypeOf(KindBuf, BufBytes)); g->kindsKept = true; return Next();
    }
    else if (at < n && p[at].op == OP_TypeArray && p[at].a[1] == 1 && p[at].a[0] == AE_Word) {
        const char* s = S(d - 1);
        E("%s = newWordBuffer(%s, &%s);", s, s, OwnerList());
        Check();
        SetR(d - 1, true); SetT(d - 1, TypeOf(KindBuf, BufWords)); g->kindsKept = true; return Next();
    }
    else if (at < n && p[at].op == OP_TypeArray && p[at].a[1] == 1 && fgAeTypeOf(p[at].a[0]) != AE_Class && fgAeTypeOf(p[at].a[0]) != AE_Untyped) {   /* (`any a[] = new any[n]`: no element type) */
        const FgInstr* typed = &p[at];
        const char* s = S(d - 1);
        const char* unitArgs = TypeArrayUnitArgs(g, x->chunk, typed->a[2], typed->a[0]);
        E("%s = newTypedArray(%s, %d, %s, &%s);", s, s, fgAeTypeOf(typed->a[0]), unitArgs, OwnerList());
        Check();
        SetR(d - 1, true);
        if (typed->a[2] == 0xFFFF) { SetT(d - 1, TypeOf(KindArr, typed->a[0])); g->kindsKept = true; }
        return Next();
    }
    else if (at < n && p[at].op == OP_TypeArrayOfParam) {
        const char* targs = TArgsExpr(g, f, Str(p[at].a[0]));
        const char* s = S(d - 1);
        const char* unitArgs = TypeArrayUnitArgs(g, x->chunk, 0xFFFF, 0);
        const char* owner = OwnerList();
        E("{ TArgs ta_ = %s; %s = ta_ && ta_[0] && ta_[0]->arrElem && !ta_[0]->arrClass ? newTypedArray(%s, (uint8_t)(ta_[0]->arrElem - 1), %s, &%s) : newArray(%s, &%s); }", targs, s, s, unitArgs, owner, s, owner);
    }
    else { const char* s = S(d - 1); E("%s = newArray(%s, &%s);", s, s, OwnerList()); }
    Check();
    SetR(d - 1, true); return Next();
}

static FgStep xTypeArray(FgSC* x) {
    if ((ins->a[0] == AE_U8 || ins->a[0] == AE_Word) && ins->a[1] == 1 && K(d - 1) == KindBuf && U(d - 1) == (ins->a[0] == AE_U8 ? BufBytes : BufWords)) { Need(1); g->kindsKept = true; return Next(); }
    if (ins->a[0] == AE_U8) {
        const char* s;
        Need(1); s = S(d - 1); E("%s = typeBuffer(%s, %d, &%s);", s, s, ins->a[1], OwnerList()); Check();
        if (ins->a[1] > 1) { E("(void)(true%s);", TypeArrayOuter(g, s, ins->a[0], ins->a[1], NULL)); Check(); }
        if (ins->a[1] == 1) { SetT(d - 1, TypeOf(KindBuf, BufBytes) | NullableBit); g->kindsKept = true; }
        return Next();
    }
    if (ins->a[0] == AE_Word) {
        const char* s;
        Need(1); s = S(d - 1); E("%s = typeWordBuffer(%s, %d, &%s);", s, s, ins->a[1], OwnerList()); Check();
        if (ins->a[1] > 1) { E("(void)(true%s);", TypeArrayOuter(g, s, ins->a[0], ins->a[1], NULL)); Check(); }
        if (ins->a[1] == 1) { SetT(d - 1, TypeOf(KindBuf, BufWords) | NullableBit); g->kindsKept = true; }
        return Next();
    }
    if (fgAeTypeOf(ins->a[0]) == AE_Untyped) {   /* (`any a[]`: an array without an element type - nothing is typed, nothing is known of its elements) */
        Need(1);
        E("typeArray(%s, %d, %d, 0, 0, Undef(), 1);", S(d - 1), AE_Untyped, ins->a[1]); Check();
        return Next();
    }
    if (fgAeTypeOf(ins->a[0]) == AE_Class && ins->a[1] == 1 && ins->a[2] != 0xFFFF && ArrTextOfParam(fgConstStr(x->chunk, ins->a[2]))) {   /* (`List<T> ls[]`: what `T` stands for here) */
        const char* s;
        const char* list;
        Need(1);
        s = S(d - 1);
        list = OwnerList();
        E("%s = %s;", s, TypeArrayOfParamText(g, s, fgConstStr(x->chunk, ins->a[2]), ins->a[0], f->hasCallTArgs ? "ctargs" : NULL, SelfObj(f),
            fcFmt(g->c, "%d, &%s, %s", ins->a[4] & 6, list, (ins->a[4] & 1) ? fcFmt(g->c, "&%s", ScopeList()) : "NULL")));
        Check();
        return Next();
    }
    {
        bool known;
        int classArr = -1;
        Need(1);
        known = ins->a[1] == 1 && ins->a[2] == 0xFFFF;
        if (ins->a[1] == 1 && ins->a[2] != 0xFFFF && fgAeTypeOf(ins->a[0]) == AE_Class && !(ins->a[0] & 0x80)) classArr = ClassArrType(g, fgConstStr(x->chunk, ins->a[2]));
        if (known && BK(d - 1) == KindArr && U(d - 1) == ins->a[0] && (Ty(d - 1) & TypeNone) == 0) { g->kindsKept = true; return Next(); }
        if (classArr != -1 && !fgAeIsDefined(ins->a[0]) && (Ty(d - 1) | NullableBit) == classArr) { g->kindsKept = true; return Next(); }
        {
            const char* s = S(d - 1);
            if (ins->a[1] > 1)   /* (the arrays above the innermost ones carry their element type too) */
                E("(void)(typeArray(%s, %d, %d, %s, 1)%s);", s, fgAeTypeOf(ins->a[0]), ins->a[1], TypeArrayUnitArgs(g, x->chunk, ins->a[2], ins->a[0]),
                  TypeArrayOuter(g, s, ins->a[0], ins->a[1], ins->a[2] == 0xFFFF ? NULL : fgConstStr(x->chunk, ins->a[2])));
            else   /* (rank 1: a defined array and a plain declaration, a[4] the mode of the site - typeArrayAt, docs/spec/DEFINED_LITERALS.md) */
            {
                const char* list = OwnerList();
                E("%s = typeArrayAt(%s, %d, 1, %s, %d, &%s, %s);", s, s, fgAeTypeOf(ins->a[0]), TypeArrayUnitArgs(g, x->chunk, ins->a[2], ins->a[0]), ins->a[4] & 6, list,
                    (ins->a[4] & 1) ? fcFmt(g->c, "&%s", ScopeList()) : "NULL");
            }
        }
        Check();
        /* (a site that keeps a defined array for a plain declaration, a[4] & 2: the value is not known to be the plain array - its type stays what it was) */
        if (known && !((ins->a[4] & 2) && !fgAeIsDefined(ins->a[0]))) { SetT(d - 1, TypeOf(KindArr, ins->a[0]) | NullableBit); g->kindsKept = true; }
        else if (classArr != -1) { SetT(d - 1, classArr); g->kindsKept = true; }
        return Next();
    }
}

static FgStep xMakeArrayLiteral(FgSC* x, uint32_t partsMask, bool parts) {
    int count = ins->a[0], first, i;
    FcBuf items = {0};
    FcBuf partText = {0};
    Need(count);
    first = d - count;
    fcBufStr(&items, ""); fcBufStr(&partText, "");
    for (i = 0; i < count; i++) { const char* s = S(first + i); fcBufFmt(&items, " arrItems(a)[%d] = %s; retain(%s);", i, s, s); }
    if (parts) for (i = 0; i < count; i++) if (((partsMask >> i) & 1) != 0) fcBufFmt(&partText, " attachPart(ArrV(a), arrItems(a)[%d]);", i);
    {
        const char* owner = OwnerList();
        const char* it = fcBufDone(g->c, &items);
        const char* pt = fcBufDone(g->c, &partText);
        const char* s = S(first);
        E("{ Arr* a = allocArr(%d, &%s);%s%s %s = ArrV(a); claimElements(%s, &%s); }", count, owner, it, pt, s, s, OwnerList());
    }
    d = first + 1; SetR(first, true); return Next();
}

/* A part of a long literal: the array under the values keeps its place */
static FgStep xArrayLiteralPart(FgSC* x) {
    int at = (int)((uint32_t)ins->a[0] | ((uint32_t)ins->a[1] << 16)), count = ins->a[2], first;
    Need(count + 1);
    first = d - count;
    {
        const char* decl = CArray(g, "Value", "part", ITEMS(first, count, false));
        E("{ %sarrayLiteralPart(%s, part, %d, %d, &%s); }", decl, S(first - 1), at, count, OwnerList());
    }
    d = first; SetR(first - 1, true); return Next();
}

/* ArrayGet / ArraySet on a buffer, a typed array or an object with typed specializations of its operator */
static bool xArrayGetBuffer(FgSC* x, FgStep* r) {
    const char* isBuf;
    bool wordsGet;
    if (!(BK(d - 2) == KindBuf && (Ty(d - 2) & TypeNone) == 0 && (U(d - 2) == BufBytes || U(d - 2) == BufWords) && K(d - 1) == KindInt)) return false;
    isBuf = IsNullable(Ty(d - 2)) ? fcFmt(g->c, "%s.kind == K_Buffer && ", S(d - 2)) : "";
    Need(2);
    wordsGet = U(d - 2) == BufWords;
    if (SlotScalars() && (NarrowInt(d - 1) || K(d - 1) == KindInt) && U(d - 1) == 0) {
        const char* ab = S(d - 2);
        const char* ib = NarrowInt(d - 1) ? SN(d - 1) : fcFmt(g->c, "(FireInt)%s.i", S(d - 1));
        const char* elem = wordsGet ? fcFmt(g->c, "(FireWord)FIRE_BUF_LD(&bufWords(bufOf(%s))[%s])", ab, ib) : fcFmt(g->c, "(FireInt)FIRE_BUF_LD(&bufOf(%s)->data[%s])", ab, ib);
        int elemType = wordsGet ? TypeOf(KindWord, 0) : TypeOf(KindInt, 0) | NarrowBit;
        const char* idxValue = NarrowInt(d - 1) ? fcFmt(g->c, "Int(%s)", ib) : S(d - 1);
        const char* shadow;
        SetT(d - 2, elemType); SetR(d - 2, false); g->kindsKept = true;
        shadow = ScalarName(g, f, st, d - 2);
        E("if (FIRE_LIKELY(%sleafAlive(%s) && (uint64_t)(int64_t)%s < bufOf(%s)->length)) %s = %s; else { Value e_ = %s(%s, %s, NULL); %s = %s;%s }", isBuf, ab, ib, ab, shadow, elem, AgetSlow(g), ab, idxValue, shadow, wordsGet ? "(FireWord)e_.w" : "(FireInt)e_.i", xCheckIn(x));
        st->scalar |= 1ULL << (d - 2);
        d--; *r = Next(); return true;
    }
    {
        const char* a = S(d - 2);
        const char* i = S(d - 1);
        const char* load = wordsGet ? fcFmt(g->c, "WordV((uint64_t)FIRE_BUF_LD(&bufWords(bufOf(%s))[%s.i]))", a, i) : fcFmt(g->c, "Int(FIRE_BUF_LD(&bufOf(%s)->data[%s.i]))", a, i);
        E("if (FIRE_LIKELY(%sleafAlive(%s) && (uint64_t)%s.i < bufOf(%s)->length)) %s = %s; else { %s = %s(%s, %s, NULL);%s }", isBuf, a, i, a, a, load, a, AgetSlow(g), a, i, xCheckIn(x));
    }
    d--; SetR(d - 1, false); SetT(d - 1, TypeOf(wordsGet ? KindWord : KindInt, 0) | (wordsGet ? 0 : NarrowBit)); g->kindsKept = true; *r = Next(); return true;
}
/* (threads: behind the tests of a store at the place, `ra_` the array - a fire thread stores into an array of the globals through the helper: in a section, and
 * what goes in belongs to the main program) */
static const char* ArrayAwayTest(FgGen* g_) { return g_->usesThreads ? " && !((FIRE_FLAGS_READ(&ra_->h) & 64) && FIRE_DOM_THREAD)" : ""; }
static bool xArraySetBuffer(FgSC* x, FgStep* r) {
    const char* isSetBuf;
    bool wordsSet;
    int storedType;
    if (!(BK(d - 3) == KindBuf && (Ty(d - 3) & TypeNone) == 0 && (U(d - 3) == BufBytes || U(d - 3) == BufWords) && K(d - 2) == KindInt
        && ((K(d - 1) == KindWord && U(d - 3) == BufWords) || (K(d - 1) == KindInt && (U(d - 3) == BufBytes || U(d - 1) == 0))))) return false;
    isSetBuf = IsNullable(Ty(d - 3)) ? fcFmt(g->c, "%s.kind == K_Buffer && ", S(d - 3)) : "";
    Need(3);
    wordsSet = U(d - 3) == BufWords;
    {
        const char* a = S(d - 3);
        const char* i = S(d - 2);
        const char* v = S(d - 1);
        const char* bits = K(d - 1) == KindWord ? fcFmt(g->c, "%s.w", v) : fcFmt(g->c, "(uint64_t)(int64_t)%s.i", v);
        if (wordsSet)
            E("if (FIRE_LIKELY(%sleafAlive(%s) && (uint64_t)%s.i < bufOf(%s)->length)) { %s = WordV(%s); FIRE_BUF_ST(&bufWords(bufOf(%s))[%s.i], (FireWord)%s.w); } else %s = %s(%s, %s, %s, NULL);", isSetBuf, a, i, a, v, bits, a, i, v, v, AsetSlow(g), a, i, v);
        else
            E("if (FIRE_LIKELY(%sleafAlive(%s) && (uint64_t)%s.i < bufOf(%s)->length)) FIRE_BUF_ST(&bufOf(%s)->data[%s.i], (uint8_t)(%s)); else %s = %s(%s, %s, %s, NULL);", isSetBuf, a, i, a, a, i, bits, v, AsetSlow(g), a, i, v);
        Check();
        storedType = wordsSet ? TypeOf(KindWord, 0) : Ty(d - 1);
        E("%s = %s;", a, v);
    }
    d -= 2; SetR(d - 1, false); SetT(d - 1, storedType); g->kindsKept = true; *r = Next(); return true;
}
static bool xArrayGetTyped(FgSC* x, FgStep* r) {
    int getCode = ArrSlot(d - 2), getElem, getKind;
    const char* ka;
    if (!(getCode != 0 && ArrElemKind(fgAeTypeOf(getCode)) != KindUnknown && g->program->optimize == 0)) return false;
    Need(2);
    getElem = fgAeTypeOf(getCode);
    getKind = ArrElemKind(getElem);
    if (fgAeIsDefined(getCode) && !ArrElemWide(g, getElem) && SlotScalars() && NarrowInt(d - 1) && U(d - 1) == 0) {   /* (a scalar holds the program's int: not a wider one) */
        const char* fast;
        const char* slow;
        int elemType = getKind == KindFloat ? TypeOf(KindFloat, 0) : getKind == KindBool ? TypeOf(KindBool, 0) : TypeOf(KindInt, 0) | NarrowBit;
        slow = getKind == KindFloat ? "(Real)e_.f" : getKind == KindBool ? "(e_.i != 0)" : "(FireInt)e_.i";
        if ((ka = xKnownArray(x, d - 2, getElem)) != NULL) {
            const char* ki = SN(d - 1);
            const char* kLoad = fcFmt(g->c, "((%s*)%s_d)[%s]", ArrElemCType(getElem), ka, ki);
            const char* kShadow;
            fast = getKind == KindFloat ? fcFmt(g->c, "(Real)%s", kLoad) : getKind == KindBool ? fcFmt(g->c, "(%s != 0)", kLoad) : fcFmt(g->c, "(FireInt)%s", kLoad);
            st->alias[d - 2] = NULL;
            SetT(d - 2, elemType); SetR(d - 2, false); g->kindsKept = true;
            kShadow = ScalarName(g, f, st, d - 2);
            E("if (FIRE_LIKELY(%s_ok && (uint64_t)(int64_t)%s < %s_len)) %s = %s; else { Value e_ = %s(%s, Int(%s), NULL); %s = %s;%s }", ka, ki, ka, kShadow, fast, AgetSlow(g), ka, ki, kShadow, slow, xCheckIn(x));
            st->scalar |= 1ULL << (d - 2);
            d--; *r = Next(); return true;
        }
        {
            const char* da = S(d - 2);
            const char* di = SN(d - 1);
            const char* dIsArr = IsNullable(Ty(d - 2)) ? fcFmt(g->c, "%s.kind == K_Array && ", da) : "";
            const char* load = fcFmt(g->c, "((%s*)ra_->typed->data)[%s]", ArrElemCType(getElem), di);
            const char* shadow;
            SetT(d - 2, elemType); SetR(d - 2, false); g->kindsKept = true;
            if (d - 2 < 64) st->alias[d - 2] = NULL;
            shadow = ScalarName(g, f, st, d - 2);
            fast = getKind == KindFloat ? fcFmt(g->c, "(Real)%s", load) : getKind == KindBool ? fcFmt(g->c, "(%s != 0)", load) : fcFmt(g->c, "(FireInt)%s", load);
            E("{ Arr* ra_ = NULL; if (FIRE_LIKELY(%sleafAlive(%s) && (uint64_t)(int64_t)%s < (ra_ = arrOf(%s))->length && ra_->typed && ra_->typed->packed)) %s = %s; else { Value e_ = %s(%s, Int(%s), NULL); %s = %s;%s } }",
                dIsArr, da, di, da, shadow, fast, AgetSlow(g), da, di, shadow, slow, xCheckIn(x));
            st->scalar |= 1ULL << (d - 2);
            d--; *r = Next(); return true;
        }
    }
    if ((ka = xKnownArray(x, d - 2, getElem)) != NULL) {
        const char* kv = S(d - 1);
        const char* ks;
        st->alias[d - 2] = NULL;
        ks = SlotName(g, st->region, d - 2);
        E("if (FIRE_LIKELY(%s_ok && %s.kind == K_Int && (uint64_t)%s.i < %s_len)) %s = arrPackedAt(%s_a, (FireLen)%s.i, %d); else { if (typeArray(%s, %d, 1, %s, 1)) %s = %s(%s, %s, NULL);%s }",
            ka, kv, kv, ka, ks, ka, kv, getElem, ka, getElem, TypeArrayUnitArgsOf(g, NULL, getCode), ks, AgetSlow(g), ka, kv, xCheckIn(x));
        d--; SetR(d - 1, false); SetT(d - 1, TypeOf(getKind, 0) | (fgAeIsDefined(getCode) ? 0 : NullableBit) | (getKind == KindInt && !ArrElemWide(g, getElem) ? NarrowBit : 0)); g->kindsKept = true; *r = Next(); return true;
    }
    {
        const char* a = S(d - 2);
        const char* i = S(d - 1);
        E("{ Arr* ra_ = NULL; if (FIRE_LIKELY(%s.kind == K_Array && %s.kind == K_Int && leafAlive(%s) && (uint64_t)%s.i < (ra_ = arrOf(%s))->length && ra_->typed && ra_->typed->packed && ra_->typed->elem == %d)) %s = arrPackedAt(ra_, (FireLen)%s.i, %d); else { if (typeArray(%s, %d, 1, %s, 1)) %s = %s(%s, %s, NULL);%s } }",
            a, i, a, i, a, getElem, a, i, getElem, a, getElem, TypeArrayUnitArgsOf(g, NULL, getCode), a, AgetSlow(g), a, i, xCheckIn(x));
    }
    d--; SetR(d - 1, false); SetT(d - 1, TypeOf(getKind, 0) | (fgAeIsDefined(getCode) ? 0 : NullableBit) | (getKind == KindInt && !ArrElemWide(g, getElem) ? NarrowBit : 0)); g->kindsKept = true; *r = Next(); return true;
}
static bool xArraySetScalar(FgSC* x, FgStep* r) {
    int scalarCode, se, vk, storedKind;
    const char* ka;
    const char* a;
    const char* i;
    const char* isArr;
    const char* ct;
    const char* xv;
    const char* conv;
    const char* hintTest;
    const char* valueOf;
    const char* stored;
    const char* away = ArrayAwayTest(g);
    int at = f->indexOf[ins->addr];
    scalarCode = ArrSlot(d - 3);
    if (!(scalarCode != 0 && !(scalarCode & 0x80) && SlotScalars() && IsScalar(d - 1) && NarrowInt(d - 2) && U(d - 2) == 0 && xScalarElemFits(x, fgAeTypeOf(scalarCode), d - 1) && g->program->optimize == 0)) return false;
    se = fgAeTypeOf(scalarCode);
    /* (`a[i] = x` as a value is the converted one, 64 bits: only where nobody asks for it the scalar is enough) */
    if (ArrElemWide(g, se) && !(at + 1 < f->decoded.n && f->decoded.p[at + 1].op == OP_Pop)) return false;
    Need(3);
    /* (an array whose state the function knows - `_ok`, its length and data in variables, as the reads use them: no test of its handle and its type; the slot
     * stays the variable's alias, OP_ArraySet keeps it - gen/cppgenerator5.c) */
    ka = xKnownArray(x, d - 3, se);
    if (ka) { a = ka; st->alias[d - 3] = NULL; } else a = S(d - 3);
    i = SN(d - 2);
    isArr = IsNullable(Ty(d - 3)) ? fcFmt(g->c, "%s.kind == K_Array && ", a) : "";
    ct = ArrElemCType(se);
    vk = K(d - 1);
    xv = vk == KindFloat ? SF(d - 1) : vk == KindBool ? SB(d - 1) : SN(d - 1);
    switch (ArrElemKind(se)) {
        case KindBool: conv = fcFmt(g->c, "(uint8_t)(%s ? 1 : 0)", xv); break;
        case KindFloat: {
            const char* real = vk == KindFloat ? xv : fcFmt(g->c, "(Real)%s", xv);
            conv = se == AE_F16 || se == AE_F8 ? fcFmt(g->c, "(float)roundFloatToWidth((double)(%s), %d)", real, fgAeBits(se)) : fcFmt(g->c, "(%s)(%s)", ct, real);
            break;
        }
        default: conv = fcFmt(g->c, "(%s)(%s)", ct, xv); break;
    }
    hintTest = se == AE_I8 ? "cv_ != INT8_MIN" : se == AE_I16 ? "cv_ != INT16_MIN" : se == AE_I32 ? "cv_ != INT32_MIN" : se == AE_I64 ? "cv_ != FIRE_INT_UNDEF" : se == AE_W64 ? "cv_ != INT64_MIN"
        : se == AE_F8 || se == AE_F16 || se == AE_F32 ? "!fire_f32IsHint(cv_)" : se == AE_F64 ? "!fire_realIsHint(cv_)" : "1";
    valueOf = vk == KindFloat ? fcFmt(g->c, "Float(%s)", xv) : vk == KindBool ? fcFmt(g->c, "Bool(%s)", xv) : fcFmt(g->c, "Int(%s)", xv);
    /* (the store at the place can throw nothing: the test of the unwinding is the other way's; an array whose state the function knows - `_ok`, its length and
     * data in variables, as the reads use them - needs no test of its handle and its type) */
    {
        if (ka)
            E("{ %s cv_ = %s; if (FIRE_LIKELY(%s_ok && (uint64_t)(int64_t)%s < %s_len && !%s_a->typed->real%s && %s)) ((%s*)%s_d)[%s] = cv_; else { (void)%s(%s, Int(%s), %s, NULL);%s } }",
                ct, conv, ka, i, ka, ka, g->usesThreads ? fcFmt(g->c, " && !(%s_dom && FIRE_DOM_THREAD)", ka) : "", hintTest, ct, ka, i, AsetSlow(g), a, i, valueOf, xCheckIn(x));
        else
            E("{ Arr* ra_ = NULL; %s cv_ = %s; if (FIRE_LIKELY(%sleafAlive(%s) && (uint64_t)(int64_t)%s < (ra_ = arrOf(%s))->length && ra_->typed && ra_->typed->packed && ra_->typed->elem == %d && !ra_->typed->real%s && %s)) ((%s*)ra_->typed->data)[%s] = cv_; else { (void)%s(%s, Int(%s), %s, NULL);%s } }",
                ct, conv, isArr, a, i, a, se, away, hintTest, ct, i, AsetSlow(g), a, i, valueOf, xCheckIn(x));
    }
    storedKind = ArrElemKind(se);
    stored = storedKind == KindFloat ? fcFmt(g->c, "(Real)(%s)", conv) : storedKind == KindBool ? fcFmt(g->c, "(%s)", xv) : fcFmt(g->c, "(FireInt)(%s)", conv);
    SetScalar(d - 3, storedKind == KindFloat ? TypeOf(KindFloat, 0) : storedKind == KindBool ? TypeOf(KindBool, 0) : TypeOf(KindInt, 0) | NarrowBit, stored);
    d -= 2; *r = Next(); return true;
}
static bool xArraySetTyped(FgSC* x, FgStep* r) {
    int setCode, setElem, ek, storedType;
    const char* a;
    const char* i;
    const char* v;
    const char* kindTest;
    const char* convert;
    const char* put;
    const char* away = ArrayAwayTest(g);
    setCode = ArrSlot(d - 3);
    if (!(setCode != 0 && !(setCode & 0x80) && ((ek = ArrElemKind(fgAeTypeOf(setCode))) == KindInt || ek == KindBool || ek == KindFloat) && BK(d - 1) == ek && U(d - 1) == 0 && g->program->optimize == 0)) return false;
    Need(3);
    setElem = fgAeTypeOf(setCode);
    if (setElem == AE_I64 && g->program->intWidth < 64 && !NarrowInt(d - 1)) return false;   /* (a wider number: the check is in the runtime) */
    a = S(d - 3); i = S(d - 2); v = S(d - 1);
    kindTest = IsNullable(Ty(d - 1)) ? fcFmt(g->c, "%s.kind == %s && ", v, BK(d - 1) == KindFloat ? "K_Float" : BK(d - 1) == KindBool ? "K_Bool" : "K_Int") : "";
    switch (ArrElemKind(setElem)) {
        case KindInt: convert = fcFmt(g->c, "%s.reserved = 0; %s = intToWidth(%s, %d, false); ", v, v, v, ArrElemBits(setElem)); break;
        case KindFloat: convert = setElem == AE_F64 ? "" : fcFmt(g->c, "%s.f = (Real)roundFloatToWidth((double)%s.f, %d); ", v, v, fgAeBits(setElem)); break;
        default: convert = ""; break;
    }
    if (setElem == AE_I64) put = fcFmt(g->c, "FireInt cv_ = (FireInt)%s.i; if (FIRE_LIKELY(cv_ != FIRE_INT_UNDEF && !ra_->typed->real)) ((FireInt*)ra_->typed->data)[%s.i] = cv_; else arrPackedSet(ra_, (FireLen)%s.i, %s);", v, i, i, v);
    else if (setElem == AE_W64) put = fcFmt(g->c, "%s.reserved = 0; %s.wide = 64; if (FIRE_LIKELY(%s.i != INT64_MIN && !ra_->typed->real)) ((int64_t*)ra_->typed->data)[%s.i] = %s.i; else arrPackedSet(ra_, (FireLen)%s.i, %s);", v, v, v, i, v, i, v);
    else if (setElem == AE_F64) put = fcFmt(g->c, "Real cv_ = %s.f; if (FIRE_LIKELY(!fire_realIsHint(cv_) && !ra_->typed->real)) ((Real*)ra_->typed->data)[%s.i] = cv_; else arrPackedSet(ra_, (FireLen)%s.i, %s);", v, i, i, v);
    else put = fcFmt(g->c, "%sarrPackedSet(ra_, (FireLen)%s.i, %s);", convert, i, v);
    E("{ Arr* ra_ = NULL; if (FIRE_LIKELY(%s%s.kind == K_Array && %s.kind == K_Int && leafAlive(%s) && (uint64_t)%s.i < (ra_ = arrOf(%s))->length && ra_->typed && ra_->typed->packed && ra_->typed->elem == %d%s)) { %s } else %s = %s(%s, %s, %s, NULL); }",
        kindTest, a, i, a, i, a, setElem, away, put, v, AsetSlow(g), a, i, v);
    Check();
    storedType = ArrElemWide(g, setElem) ? Ty(d - 1) & ~(NarrowBit | CutBit) : Ty(d - 1);
    E("%s = %s;", a, v);
    d -= 2; SetR(d - 1, false); SetT(d - 1, storedType); g->kindsKept = true; *r = Next(); return true;
}
/* ---- `foreach` by an index (SPEC 8.5: arrays, classes with `[RawList]`; the bytecode: CompileForeach of the compiler) ----
 * The slots are [collection, number, index]; the number and the index the loop counts with are the C variables fe<n>_n (-1: the enumerator goes) and fe<n>_i,
 * n the address of the ForeachBegin. What is known when the code is made is the type of the slot of the number: KindWord - always the index, KindInt - always
 * the enumerator, unknown - fe<n>_n says it. */
static const FgInstr* xForeachOf(FgSC* x) {   /* (no other `foreach` begins between the ForeachBegin and its ForeachItem) */
    int k = f->indexOf[ins->addr] - 1;
    while (k >= 0 && f->decoded.p[k].op != OP_ForeachBegin) k--;
    if (k < 0) FG_NOTSUP("ForeachNext/ForeachItem without ForeachBegin at %d in %s", ins->addr, x->fn);
    return &f->decoded.p[k];
}
static const char* xForeachVar(FgSC* x, const FgInstr* begin, const char* which) {
    const char* name = fcFmt(g->c, "fe%d_%s", begin->addr, which);
    if (!fcDictHas(f->scalars, name)) fcDictPut(f->scalars, name, (void*)(g->program->intWidth == 64 || g->program->arrayWide == 64 ? "int64_t" : "int32_t"));
    return name;
}
/* (the slots an instruction uses above those it leaves) */
static void xForeachSlots(FgSC* x, int depth) { FgOut* o = OutOf(f, st->region); if (depth > o->maxDepth) o->maxDepth = depth; }
static bool xForeachIsArray(int type) { return (type & TypeNone) == 0 && (BaseKindOfType(type) == KindArr || BaseKindOfType(type) == KindBuf); }
/* The number of the helpers of a class with `[RawList]` (ForeachHelpers; ModForeachHelpers); -1: no such class here - its enumerator goes */
static int xForeachRaw(FgSC* x, const FgInstr* begin) {
    const char* key;
    void* number;
    if (begin->a[0] == 0xFFFF || !FindClass(g, Str(begin->a[0]))) return -1;
    key = fcFmt(g->c, "%s\x01%s\x01%s", Str(begin->a[0]), Str(begin->a[1]), begin->a[2] == 0xFFFF ? "" : Str(begin->a[2]));
    if (fcDictTry(g->foreachRaws, key, &number)) return FC_VALI(number) - 1;
    fgPermIn(g);
    fcDictPut(g->foreachRaws, fcStr(g->c, key), FC_IVAL(fcDictCount(g->foreachRaws) + 1));
    fgPermOut(g);
    if (Modular) ForeachRawId(g, FindClass(g, Str(begin->a[0])));   /* (its id and its module are used) */
    g->version++;
    return fcDictCount(g->foreachRaws) - 1;
}
/* A list the program knows by its class - a parameter, a field, the result of a call: `type` is the prelude's List or a class derived from it, and no class of the
 * program between them reads its elements in a way of its own (ForeachRawClass). It counts an index whenever it is there; where it is not (undefined, destroyed) the
 * call of GetEnumerator is an exception anyway (foreachRefused), so no enumerator is needed. It says nothing about whose list it is - the array is asked for before
 * every element. Not with threads, there the list of the main program and that of an actor have their enumerator (foreachElsewhere), and not in a module, where classes
 * nobody knows here may derive from List. */
static bool xForeachKnown(FgSC* x, const FgInstr* begin, int type) {
    FcRtClass* raw;
    int i;
    if (Modular || g->usesThreads || DebugBuild || begin->a[0] == 0xFFFF || begin->a[2] == 0xFFFF || BaseKindOfType(type) != KindObj || (type & TypeNone) != 0 || InterfaceOfType(g, type)) return false;
    raw = FindClass(g, Str(begin->a[0]));
    if (!raw || !IsPreludeList(g, raw) || !ForeachRawClass(ObjClass(g, type), raw)) return false;
    for (i = 0; i < g->classList->count; i++) {
        const FcRtClass* rc = ((FgClassInfo*)g->classList->items[i])->rc;
        if (ClassIs(rc, ObjClass(g, type)->name) && !ForeachRawClass(rc, raw)) return false;
    }
    return true;
}
static FgStep xForeachBegin(FgSC* x) {
    bool known;
    int type, raw = -1;
    const char* n;
    const char* i;
    const char* v;
    const char* test;
    bool always;
    FgStep step;
    FgFlow* jump;
    Need(1);
    type = Ty(d - 1);
    if (type == TypeNone) type = TypeUnknown;
    /* always: a value the program knows as an array, or a list it made itself (`new List<int>()`, whose array lives as long as it does) */
    always = xForeachIsArray(type) || (ins->a[0] != 0xFFFF && ExactTArgsOf(g, type) != NULL);
    if (ins->a[0] == 0xFFFF && !always && type != TypeUnknown) {
        E("%s = -1;", xForeachVar(x, ins, "n"));   /* (behind a `try` the type of the slot is not known any more: ForeachNext asks) */
        g->kindsKept = true;
        return Next();
    }
    if (ins->a[0] != 0xFFFF && (raw = xForeachRaw(x, ins)) < 0) { g->kindsKept = true; return Next(); }
    xForeachSlots(x, d + 2);
    v = S(d - 1);
    n = xForeachVar(x, ins, "n");
    i = xForeachVar(x, ins, "i");
    known = raw >= 0 && !always && xForeachKnown(x, ins, type);
    always = always || known;
    /* (known: the number alone - an array that is gone is the exception of the element that is read) */
    test = raw >= 0 ? fcFmt(g->c, "%s%d(%s, &%s_)", ForeachName(g, known ? 'n' : 'b'), raw, v, n) : fcFmt(g->c, "foreachArray(%s, &%s_)", v, n);
    if (always) E("{ int64_t %s_ = 0; if (FIRE_UNLIKELY(!%s)) %s %s = %s_; %s = 0; }", n, test, xThrower(x, fcFmt(g->c, "foreachRefused(%s);", v)), n, n, i);
    else E("{ int64_t %s_ = -1; if (%s) { %s = %s_; %s = 0; %s = Int(0); %s = Int(0); goto L%d; } %s = -1; }", n, test, n, n, i, S(d), S(d + 1), ins->a[3], n);
    if (always) E("%s = Int(0); %s = Int(0); goto L%d;", S(d), S(d + 1), ins->a[3]);
    st->depth = d;
    g->kindsKept = true;
    if (st->scalar != 0) { FgEmit e = xEmitter(x); MaterializeAll(g, f, st, &e, -1, -1); }
    jump = fgFlowClone(g, st);
    jump->depth = d + 2;
    for (raw = d; raw < d + 2 && raw < 64; raw++) {
        jump->refs &= ~(1ULL << raw); jump->borrowed &= ~(1ULL << raw); jump->alias[raw] = NULL;
        jump->types[raw] = raw == d ? (always ? TypeOf(KindWord, 0) : TypeUnknown) : TypeOf(KindInt, 0) | NarrowBit;
    }
    step = fgStepJump(ins->a[3], !always);
    step.jumpState = jump;
    return step;
}
/* the enumerator once more on top of the stack, for the call of its method */
static void xForeachEnumerator(FgSC* x) {
    E("%s = %s;", S(d), S(d - 3));
    SetR(d, R(d - 3)); SetT(d, Ty(d - 3));
    d++; st->depth = d;
}
static bool xForeachCounts(FgSC* x) { return (Ty(d - 2) & TypeNone) == 0 && BaseKindOfType(Ty(d - 2)) == KindWord; }
static bool xForeachEnumerates(FgSC* x, const FgInstr* begin) {
    if (begin->a[0] != 0xFFFF && xForeachRaw(x, begin) < 0) return true;   /* (as ForeachBegin decided) */
    return (Ty(d - 2) & TypeNone) == 0 && BaseKindOfType(Ty(d - 2)) == KindInt;
}
/* Is the value a ClaimToScope looks at an element that a `foreach` read by its index, behind the check of its class? It is in no list of temporaries: only what an
 * enumerator made is, and what a check converted (a class check converts nothing). */
static bool xForeachElement(FgSC* x) {
    int at = f->indexOf[ins->addr] - 1;
    if (DebugBuild || d < 4 || at < 3 || ins->a[0] != 0 || ins->a[1] != 1 || BaseKindOfType(Ty(d - 1)) != KindObj || (Ty(d - 1) & TypeNone) != 0) return false;
    if (f->decoded.p[at - 1].op != OP_GuardTopType || f->decoded.p[at - 2].op != OP_CallMethod || f->decoded.p[at - 3].op != OP_ForeachItem) return false;
    d--;
    at = xForeachCounts(x);
    d++;
    return at != 0;
}
static FgStep xForeachNext(FgSC* x) {
    const FgInstr* begin = xForeachOf(x);
    FgStep step;
    Need(3);
    g->kindsKept = true;
    if (xForeachEnumerates(x, begin)) { xForeachEnumerator(x); return Next(); }
    {
        const char* n = xForeachVar(x, begin, "n");
        const char* i = xForeachVar(x, begin, "i");
        bool counts = xForeachCounts(x);
        if (counts) E("if (%s < %s) goto L%d; goto L%d;", i, n, ins->a[0], ins->a[1]);
        else E("if (%s >= 0) { if (%s < %s) goto L%d; goto L%d; }", n, i, n, ins->a[0], ins->a[1]);
        step = fgStepJump(ins->a[0], !counts);
        step.jumpTarget2 = ins->a[1];
        if (counts) { st->depth = d; return step; }
    }
    st->depth = d;
    step.jumpState = fgFlowClone(g, st);
    xForeachEnumerator(x);
    return step;
}
/* the element of the array `a` of a list: where the check behind it wants an int or a float (the loop variable of a List<int>) read as one at the place - the
 * array itself says that its elements are such numbers (foreachInt, foreachReal of the runtime), every other one goes the way of every value */
static const char* xForeachGet(FgSC* x, bool list) {
    const FgInstr* guard = NULL;
    int at = f->indexOf[ins->a[0]] - 1, kind;
    if (at >= 0) guard = &f->decoded.p[at];
    if (!list || !guard || guard->op != OP_GuardTop || g->program->optimize != 0 || !ScalarsOn) return "foreachGet";
    kind = KindOfDeclared((guard->a[0] + 1) & 0xFF);
    return kind == KindInt ? "foreachInt" : kind == KindFloat ? "foreachReal" : "foreachGet";
}
static FgStep xForeachItem(FgSC* x) {
    const FgInstr* begin = xForeachOf(x);
    const char* n;
    const char* i;
    const char* exact;
    int raw = -1, type, to;
    bool counts;
    FgFlow* before = NULL;
    FgStep step, r;
    Need(3);
    g->kindsKept = true;
    if (xForeachEnumerates(x, begin)) { xForeachEnumerator(x); return Next(); }
    xForeachSlots(x, d + 2);
    counts = xForeachCounts(x);
    n = xForeachVar(x, begin, "n");
    i = xForeachVar(x, begin, "i");
    if (begin->a[0] != 0xFFFF) raw = xForeachRaw(x, begin);
    type = Ty(d - 3);
    exact = ExactTArgsOf(g, type);
    if (!counts) {
        st->depth = d;
        before = fgFlowClone(g, st);
        E("if (%s >= 0) {", n);
    }
    /* (an element of the array is in no list of temporaries: the claim of the loop variable is only for what an enumerator made) */
    to = ins->a[0];
    {
        int at = f->indexOf[ins->a[0]] - 1;
        if (!DebugBuild && at >= 0 && at + 1 < f->decoded.n && f->decoded.p[at].op == OP_ClaimToScope && f->decoded.p[at].a[0] == 0 && f->decoded.p[at].a[1] == 1) to = f->decoded.p[at + 1].addr;
    }
    g->stepTo = fcFmt(g->c, "L%d", to);
    /* the array: the collection, or the field of it every time (one that grows replaces its array) */
    {
        const char* v = S(d - 3);
        const char* a = S(d);
        if (raw >= 0) {
            E("if (FIRE_UNLIKELY(!leafAlive(%s))) %s", v, xThrowerFix(x, fcFmt(g->c, "destroyedError(%s);", v), fcFmt(g->c, "%s++;", i)));   /* (resumed: the element is that value, the loop goes on with the next) */
            E("%s = %s%d(%s);", a, ForeachName(g, 'a'), raw, v);
            type = counts && exact && (streq0(exact, "int") || streq0(exact, "float") || streq0(exact, "bool")) ? TypeOf(KindArr, fgTypedElementOf(exact) & 0xFF) | NullableBit : TypeUnknown;
        }
        else {
            E("%s = %s;", a, v);
            if (!xForeachIsArray(type)) type = TypeUnknown;
        }
        SetR(d, false); SetT(d, type);
        d++;
        if (g->program->intWidth != 16) SetScalar(d, TypeOf(KindInt, 0) | NarrowBit, fcFmt(g->c, "(FireInt)%s++", i));
        d++;
    }
    if (g->program->intWidth == 16) {   /* (an array may be longer than an `int` of 16 bits counts: the index stays the C variable of the loop, no FireInt) */
        int elemType = type == TypeUnknown ? -1 : ClassArrElemType(type);
        E("%s = %s(%s, %s++);", S(d - 2), xForeachGet(x, true), S(d - 2), i);
        d--; SetR(d - 1, true); SetT(d - 1, elemType != -1 ? elemType : TypeUnknown);
        Check();
        if (d < 64) st->scalar &= ~(1ULL << d);
        if (d - 1 < 64) st->borrowed |= 1ULL << (d - 1);
    }
    else if (type == TypeUnknown || !(xArrayGetBuffer(x, &r) || xArrayGetTyped(x, &r))) {
        int elemType = type == TypeUnknown ? -1 : ClassArrElemType(type);
        E("%s = %s(%s, %s);", S(d - 2), xForeachGet(x, raw >= 0), S(d - 2), SN(d - 1));
        d--; SetR(d - 1, true); SetT(d - 1, elemType != -1 ? elemType : TypeUnknown);
        Check();
        if (d < 64) st->scalar &= ~(1ULL << d);
        if (d - 1 < 64) st->borrowed |= 1ULL << (d - 1);
    }
    g->kindsKept = true;
    st->depth = d;
    if (st->scalar != 0) { FgEmit e = xEmitter(x); MaterializeAll(g, f, st, &e, -1, -1); }
    E("goto L%d;", to);
    step = fgStepJump(to, !counts);
    if (counts) return step;
    E("}");
    step.jumpState = fgFlowClone(g, st);
    *st = *before;
    d = st->depth;
    xForeachEnumerator(x);
    return step;
}
static const char* fgReceiverArgs(const FcChunk* chunk, int addr) {
    int i;
    if (!chunk->receiverOffsets) return NULL;
    for (i = 0; i < chunk->receiverOffsets->count; i++) if (FC_VALI(chunk->receiverOffsets->items[i]) == addr) return (const char*)chunk->receiverTexts->items[i];
    return NULL;
}
/* `l[i]` of the prelude's List with an int as the index: the element read at the place of the call (rawIntAt, rawRealAt, rawValueAt of the runtime give its address,
 * NULL: the call, which knows every other case) - `return this.items[index]` is all the operator does. `type`: the static type of the result where the
 * type of the list is known (a List<int>: an int or undefined), else TypeUnknown. The condition, `e_` is the element; NULL: only the call. */
static const char* ListElementHere(FgSC* x, const FcProto* getIndex, const char* recv, int at, int type) {
    const FcRtClass* rc = getIndex->chunk->ownerClass;
    int items, slot, half, kind = BaseKindOfType(type);
    if (g->program->optimize != 0 || fgDebugBuild(g) || !SlotScalars() || !IsPreludeList(g, rc) || !IsPreludeClass(rc, "GetIndex", 1, g)) return NULL;
    if (!NarrowInt(at) || U(at) != 0 || (items = fgFieldIndexOf(g, rc, "items")) < 0 || RawRef(g, rc, items, "o") || MayBeProbed(g, rc, "items")) return NULL;
    FieldPlace(g, rc, items, &slot, &half);
    if (half >= 0 || (type != TypeUnknown && (type & TypeNone) != 0) || (type != TypeUnknown && kind != KindInt && kind != KindFloat)) return NULL;
    return fcFmt(g->c, "%sleafAlive(%s) && (e_ = raw%sAt(objAt(%s), %d, %s)) != NULL", g->usesThreads ? fcFmt(g->c, "!(FIRE_DOM_THREAD && sharedValue(%s)) && ", recv) : "", recv,
        type == TypeUnknown ? "Value" : kind == KindInt ? "Int" : "Real", recv, slot, SN(at));
}
static bool xArrayGetSpec(FgSC* x, FgStep* r) {
    FcProto* getIndex;
    const char* grecv;
    const char* gidx;
    FcList* getCalls;
    FgFunc* generic;
    FcBuf arms = {0};
    int resultType, i, hi = -1;
    const char* receiverArgs;
    const char* away = "";
    const char* awayCall = NULL;
    if (!(ObjSlot(d - 2) && (Ty(d - 2) & TypeNone) == 0 && !(g->usesReflection && fcDictHas(ReflectionMethodNames(g), "GetIndex"))
        && (getIndex = DirectMethod(g, ObjClass(g, Ty(d - 2)), "GetIndex", 1, f)) != NULL && getIndex->specializations && getIndex->paramCount == 1)) return false;
    Need(2);
    grecv = S(d - 2); gidx = S(d - 1);
    if (IsNullable(Ty(d - 2))) { E("if (FIRE_UNLIKELY(%s.kind != K_Class)) %s = %saget_g(%s, %s, NULL);", grecv, grecv, Px, grecv, gidx); Check(); }
    getCalls = HandSpecCalls(g, getIndex->specializations, grecv);
    generic = GetFunc(g, getIndex, FK_Method, 0);
    resultType = ReturnType(g, generic);
    if (g->usesThreads) { awayCall = xAwayCall(x, getIndex, "GetIndex", 1, grecv); away = fcFmt(g->c, "if (%s) %s = %s; else ", xAwayTest(x, grecv), grecv, awayCall); }
    fcBufStr(&arms, "");
    for (i = 0; i < getCalls->count; i++) {
        FgHandSpec* gc = (FgHandSpec*)getCalls->items[i];
        const char* idxTest = SpecArgTest(g, gc->spec, 0, gidx, Ty(d - 1), grecv);
        FgCAbi* gabi;
        FgCAbi* rabi;
        const char* call;
        if (SlotScalars() && (gabi = CAbiOf(g, gc->callee)) != NULL && xProvenCArgs(x, gabi, d - 1, 1)) {
            const char* inner = fcFmt(g->c, "%s(%s, %s)", CName(g, gc->callee), grecv, gabi->paramType[0] == 0 ? gidx : SN(d - 1));
            call = gabi->retType == 0 ? inner : ScalarValueOf(g, BaseKindOfType(gabi->retType), UnitOfType(gabi->retType), inner);
        }
        else call = fcFmt(g->c, "%s(%s, %s)", gc->callee->name, grecv, gidx);
        fcBufFmt(&arms, "(%s) ? %s : ", SpecTest(g, gc, idxTest), call);
        rabi = CAbiOf(g, gc->callee);
        resultType = JoinTypes(resultType, rabi && rabi->retType != 0 ? rabi->retType : ReturnType(g, gc->callee));
    }
    if ((receiverArgs = fgReceiverArgs(f->chunk, ins->addr)) != NULL) {
        for (i = 0; i < getCalls->count; i++) {
            FgHandSpec* gc = (FgHandSpec*)getCalls->items[i];
            if (gc->callee->proto && gc->callee->proto->specArgs && SpecArgsFit(g, gc->callee->proto->specArgs, receiverArgs)) { hi = i; break; }
        }
    }
    if (hi >= 0) {
        FgHandSpec* hc = (FgHandSpec*)getCalls->items[hi];
        const char* idxTest = SpecArgTest(g, hc->spec, 0, gidx, Ty(d - 1), grecv);
        const char* what = fcFmt(g->c, "The result of '[]' of a %s<%s>", fcPlainName(g->c, getIndex->chunk->ownerClass ? getIndex->chunk->ownerClass->name : ""), fgReplace(g->c, receiverArgs, "|", ", "));
        FgCAbi* habi;
        int declared, specType;
        if (SlotScalars() && (habi = CAbiOf(g, hc->callee)) != NULL && habi->retType != 0 && xProvenCArgs(x, habi, d - 1, 1)) {
            const char* cidx = habi->paramType[0] == 0 ? gidx : SN(d - 1);
            const char* checkedGeneric;
            E("if (FIRE_UNLIKELY(!leafAlive(%s))) %s = destroyedError(%s);", grecv, grecv, grecv);
            Check();
            checkedGeneric = CNumberOf(g, habi->retType, fcFmt(g->c, "(%s)", GuardKindCall(g, fcFmt(g->c, "%s(%s, %s)", generic->name, grecv, gidx), CDeclared(habi->retType), what)));
            d--;
            if (g->usesThreads) checkedGeneric = fcFmt(g->c, "(%s) ? %s : %s", xAwayTest(x, grecv), CNumberOf(g, habi->retType, fcFmt(g->c, "(%s)", awayCall)), checkedGeneric);
            SetScalar(d - 1, habi->retType, fcFmt(g->c, "(%s%s) ? %s(%s, %s) : %s", g->usesThreads ? fcFmt(g->c, "!(%s) && ", xAwayTest(x, grecv)) : "", SpecTest(g, hc, idxTest), CName(g, hc->callee), grecv, cidx, checkedGeneric));
            Check();
            *r = Next(); return true;
        }
        if ((declared = DeclaredReturn(g, hc->callee->proto)) != -1 && (specType = DeclaredResultType(declared)) != TypeUnknown) {
            const char* checkedGeneric = GuardKindCall(g, fcFmt(g->c, "%s(%s, %s)", generic->name, grecv, gidx), declared, what);
            FgCAbi* vabi;
            const char* here = UnitOfType(specType) == 0 ? ListElementHere(x, getIndex, grecv, d - 1, specType) : NULL;
            const char* specCall = SlotScalars() && (vabi = CAbiOf(g, hc->callee)) != NULL && vabi->retType == 0 && xProvenCArgs(x, vabi, d - 1, 1)
                ? fcFmt(g->c, "%s(%s, %s)", CName(g, hc->callee), grecv, vabi->paramType[0] == 0 ? gidx : SN(d - 1)) : fcFmt(g->c, "%s(%s, %s)", hc->callee->name, grecv, gidx);
            if (*away) ES(away);
            if (here) E("{ const %s* e_; if (FIRE_LIKELY(%s)) %s = %s(*e_); else", BaseKindOfType(specType) == KindInt ? "FireInt" : "Real", here, grecv, BaseKindOfType(specType) == KindInt ? "Int" : "Float");
            E("{ if (FIRE_UNLIKELY(!leafAlive(%s))) %s = destroyedError(%s); else %s = (%s) ? %s : %s; }%s", grecv, grecv, grecv, grecv, SpecTest(g, hc, idxTest), specCall, checkedGeneric, here ? " }" : "");
            Check();
            d--;
            AdoptResult(d - 1, specType);
            *r = Next(); return true;
        }
    }
    {
        const char* here = ListElementHere(x, getIndex, grecv, d - 1, TypeUnknown);
        if (*away) ES(away);
        if (here) E("{ const Value* e_; if (FIRE_LIKELY(%s)) { %s = *e_; retain(%s); } else", here, grecv, grecv);   /* (the count a call gives with its result) */
        E("{ if (FIRE_UNLIKELY(!leafAlive(%s))) %s = destroyedError(%s); else %s = %s%s(%s, %s); }%s", grecv, grecv, grecv, grecv, fcBufDone(g->c, &arms), generic->name, grecv, gidx, here ? " }" : "");
    }
    Check();
    d--;
    AdoptResult(d - 1, resultType);
    *r = Next(); return true;
}
/* (in a program others extend: `(object of just this class, with these type arguments) ? List.GetIndex<int>(...) : ` in front of the general way; "": none) */
static const char* xOpenGetSpec(FgSC* x) {
    FcProto* getIndex;
    const char* guard;
    const char* recv;
    const char* idx;
    FcList* calls;
    FcBuf arms = {0};
    int i;
    if (!ObjSlot(d - 2) || (Ty(d - 2) & TypeNone) != 0 || (g->usesReflection && fcDictHas(ReflectionMethodNames(g), "GetIndex"))) return "";
    recv = S(d - 2); idx = S(d - 1);
    getIndex = GuardedMethod(g, ObjClass(g, Ty(d - 2)), "GetIndex", 1, f, recv, &guard);
    if (!getIndex || !getIndex->specializations || getIndex->paramCount != 1) return "";
    calls = HandSpecCalls(g, getIndex->specializations, recv);
    fcBufStr(&arms, "");
    for (i = 0; i < calls->count; i++) {
        FgHandSpec* h = (FgHandSpec*)calls->items[i];
        int declared = DeclaredReturn(g, h->callee->proto);
        if (declared == -1 || DeclaredResultType(declared) == TypeUnknown || !IsPlainType(DeclaredResultType(declared))) continue;   /* (an object it gives needs an owner: the general way) */
        fcBufFmt(&arms, "(%s%s) ? %s(%s, %s) : ", guard, SpecTest(g, h, SpecArgTest(g, h->spec, 0, idx, Ty(d - 1), recv)), h->callee->name, recv, idx);
    }
    return fcBufDone(g->c, &arms);
}
static bool xArraySetSpec(FgSC* x, FgStep* r) {
    FcProto* setIndex;
    const char* guard = NULL;
    const char* srecv;
    const char* sidx;
    const char* sval;
    FcList* setCalls;
    FcBuf sarms = {0};
    bool direct, generic;
    int i, k;
    if (!(ObjSlot(d - 3) && (Ty(d - 3) & TypeNone) == 0 && !(g->usesReflection && fcDictHas(ReflectionMethodNames(g), "SetIndex")) && (Ty(d - 1) & TypeNone) == 0
        && ((setIndex = DirectMethod(g, ObjClass(g, Ty(d - 3)), "SetIndex", 2, f)) != NULL
            || (setIndex = GuardedMethod(g, ObjClass(g, Ty(d - 3)), "SetIndex", 2, f, S(d - 3), &guard)) != NULL) && setIndex->specializations && setIndex->paramCount == 2)) return false;
    Need(3);
    srecv = S(d - 3); sidx = S(d - 2); sval = S(d - 1);
    direct = guard == NULL;
    if (direct) guard = fcFmt(g->c, "%sleafAlive(%s) && ", g->usesThreads ? "!g_isThread && " : "", srecv);
    generic = IsPlainType(ReturnType(g, GetFunc(g, setIndex, FK_Method, 0)));
    if (IsNullable(Ty(d - 3))) { E("if (FIRE_UNLIKELY(%s.kind != K_Class)) (void)%saset_g(%s, %s, %s, NULL);", srecv, Px, srecv, sidx, sval); Check(); }
    setCalls = HandSpecCalls(g, setIndex->specializations, srecv);
    fcBufStr(&sarms, "");
    for (i = 0; i < setCalls->count; i++) {
        FgHandSpec* sc = (FgHandSpec*)setCalls->items[i];
        FcBuf tests = {0};
        FgCAbi* sabi;
        const char* call;
        /* (a value whose type is not known here: only where the test says that it is a number - nothing to own) */
        if (!IsPlainType(Ty(d - 1)) && !(sc->spec->specParamKinds && sc->spec->specParamKindCount > 1 && sc->spec->specParamKinds[1] != 0)) continue;
        fcBufStr(&tests, "");
        for (k = 0; k < 2; k++) { const char* v = S(d - 2 + k); fcBufStr(&tests, SpecArgTest(g, sc->spec, k, v, Ty(d - 2 + k), srecv)); }
        if (SlotScalars() && (sabi = CAbiOf(g, sc->callee)) != NULL && xProvenCArgs(x, sabi, d - 2, 2)) {
            FcBuf b = {0};
            fcBufStr(&b, "");
            for (k = 0; k < 2; k++) {
                int pt = sabi->paramType[k];
                fcBufFmt(&b, ", %s", pt == 0 ? S(d - 2 + k) : KindOfType(pt) == KindFloat ? SF(d - 2 + k) : KindOfType(pt) == KindWord ? SW(d - 2 + k) : SN(d - 2 + k));
            }
            call = fcFmt(g->c, "%s(%s%s)", CName(g, sc->callee), srecv, fcBufDone(g->c, &b));
        }
        else call = fcFmt(g->c, "%s(%s, %s, %s)", sc->callee->name, srecv, sidx, sval);
        fcBufFmt(&sarms, "if (%s%s) (void)%s; else ", guard, SpecTest(g, sc, fcBufDone(g->c, &tests)), call);
    }
    /* (a key and a value that own nothing - numbers, texts: the method itself; the rest has to pass its owner on, `aset_g`) */
    if (generic) fcBufFmt(&sarms, "if (%sFIRE_OWNLESS(%s) && FIRE_OWNLESS(%s)) (void)%s(%s, %s, %s); else ", guard, sidx, sval, GetFunc(g, setIndex, FK_Method, 0)->name, srecv, sidx, sval);
    E("{ %s%s = %saset_g(%s, %s, %s, &%s); }", fcBufDone(g->c, &sarms), sval, Px, srecv, sidx, sval, OwnerList());
    Check();
    E("%s = %s;", srecv, sval);
    SetR(d - 3, R(d - 1)); SetT(d - 3, Ty(d - 1)); g->kindsKept = true;
    d -= 2; *r = Next(); return true;
}

static FgStep xRegisterHandler(FgSC* x) {
    int t = ins->a[0], i;
    FgRegion* region;
    FgEdges edges = {0};
    UseExceptions(g);
    region = GetRegion(g, f, t, st);
    for (i = 0; i < region->catchCount; i++) UseOomCatch(g, region->catches[i].type);
    if (region->catchCount > 0) fgISetAdd(g->c, f->needsList, region->catchScopeId);   /* (the exception belongs to the scope of its handler) */
    if (g->usesTakeUpwards && region->catchCount > 0) fgISetAdd(g->c, f->needsList, st->scopes[st->scopeCount - 1].id);
    if (region->catchCount > 0) E("H%d.fn = %s; H%d.ctx = FR;", t, CatchName(g, f, region), t);
    else E("H%d.fn = NULL; H%d.ctx = NULL;", t, t);
    E("H%d.info = &HI_%s_%d; pushHandler(&H%d);", t, x->fn, t, t);
    if (region->catchCount == 1 && !region->hasFinally) {
        /* (the handler of a `catch expr`: LoadLocal 0 0; ClearPendingResume; ExitScope and the value - a `try` goes on with a Jump or its finally) */
        const FgInstr* h = &f->decoded.p[f->indexOf[region->catches[0].addr] - 1];
        int home = st->scopeCount - 1;
        if (h[0].op == OP_LoadLocal && h[1].op == OP_ClearPendingResume && h[2].op == OP_ExitScope && h[3].op == OP_LoadConst) {
            region->tempsOf = st->scopes[home].id;
            region->tempsMarked = fgISetHas(g->c, f->needsList, TempOf(region->tempsOf)) && (home >= 64 || ((st->tempsDirty >> home) & 1) != 0);
            if (region->tempsMarked) {
                E("HT%d = %s.tail;", t, ListName(g, TempOf(region->tempsOf)));
            }
        }
    }
    for (i = 0; i < region->catchCount; i++) {
        FgFlow* catchFlow = fgFlowClone(g, st);
        catchFlow->region = region;
        if (region->hasFinally) fgFlowPushHandler(g, catchFlow, region, true);
        fgFlowPushScope(g, catchFlow, region->catchScopeId, 1);
        fgEdgeAdd(g, &edges, region->catches[i].addr, catchFlow);
    }
    if (region->hasFinally) {
        FgFlow* finallyFlow = fgFlowClone(g, st);
        finallyFlow->depth = d + 2;
        fgEdgeAdd(g, &edges, region->finallyAddr, finallyFlow);
    }
    fgFlowPushHandler(g, st, region, false);
    st->depth = d;
    return fgStepEdges(true, &edges);
}

static FgStep xEndFinally(FgSC* x) {
    int fin;
    const char* payload;
    const char* kind;
    bool payloadRef;
    FgFlow* after;
    FgEdges edges = {0};
    void* jumps;
    Need(2);
    if (st->finCount == 0) FG_NOTSUP("EndFinally outside of a finally block at %d in %s", ins->addr, x->fn);
    fin = st->fins[st->finCount - 1];
    payload = S(d - 2); kind = S(d - 1);
    payloadRef = R(d - 2);
    after = fgFlowClone(g, st);
    after->finCount--;
    after->depth = d - 2;
    /* (a number of the generator: the portable Open Watcom 2.0 switches over no 64-bit value) */
    E("switch ((int)%s.i) {", kind);
    ES("case 0: break;");
    E("case 1: throwValue(%s, false);", payload);
    if (sb && g->usesExceptions) E("    goto %s;", ExitLabel(g, f, after, locals));
    else ES("    break;");
    if (fgISetHas(g->c, f->finReturn, fin)) {
        FgEmit pe = xEmitterPrefix(x, "    ");
        ES("case 2: {");
        E("    Value r = %s; (void)r;", payload);
        ReturnSeq(g, f, after, payloadRef, false, sb ? &pe : NULL, locals, &edges);
        ES("}");
    }
    if (fgIMapTry(f->finJumps, fin, &jumps)) {
        int n, k;
        int* targets = fgISetItems(g->c, (FcDict*)jumps, true, &n);
        E("case 3: switch ((int)%s.i) {", payload);
        for (k = 0; k < n; k++) {
            E("    case %d: goto L%d;", targets[k], targets[k]);
            fgEdgeAdd(g, &edges, targets[k], after);
        }
        ES("    default: break;");
        ES("    }");
        ES("    break;");
    }
    if (g->usesThreads) {
        ES("case 4:");
        ES("    startLeave();");
        if (sb) E("    goto %s;", ExitLabel(g, f, after, locals));
        else ES("    break;");
    }
    ES("default: break;");
    ES("}");
    st->finCount--;
    d -= 2;
    st->depth = d;
    return fgStepEdges(true, &edges);
}

static FgStep xFire(FgSC* x) {
    int takingCount = ins->a[2], withCount, handoverCount, copyCount, argc, first, i, w;
    bool dedicatedThread;
    FgFunc* body;
    FcBuf sbf = {0};
    UseThreads(g);
    withCount = (ins->a[3] & 1) == 0 ? 0 : ((ins->a[3] >> 2) > 1 ? ins->a[3] >> 2 : 1);
    dedicatedThread = (ins->a[3] & 2) != 0;
    handoverCount = ins->a[4];
    copyCount = takingCount - handoverCount;
    argc = takingCount + withCount;
    Need(argc);
    if (withCount > 0) NoteFireWith(g);
    body = GetFunc(g, (FcProto*)x->chunk->functions->items[ins->a[0]], FK_FireBody, 0);
    body->globalSlotCount = ins->a[1];
    first = d - argc;
    if (takingCount > 0) {
        FcList* items = fcListNew(g->c);
        for (i = first; i < first + takingCount; i++) fcListAdd(g->c, items, (void*)S(i));
        fcBufFmt(&sbf, "{ %sif (", CArray(g, "Value", "tv", items));
        if (copyCount > 0) fcBufFmt(&sbf, "takingNoCopyFree(tv, %d)", copyCount);
        if (copyCount > 0 && handoverCount > 0) fcBufStr(&sbf, " && ");
        if (handoverCount > 0) fcBufFmt(&sbf, "handoverFree(tv + %d, %d)", copyCount, handoverCount);
        fcBufStr(&sbf, ") ");
    }
    fcBufFmt(&sbf, "{ OwnList* travel = newTravel(); Value av[%d]; av[0] = Undef(); ", argc > 1 ? argc : 1);
    for (i = 0; i < copyCount; i++) fcBufFmt(&sbf, "av[%d] = takeCopy(%s, travel); ", i, S(first + i));
    if (handoverCount > 0) fcBufFmt(&sbf, "handOverAll(tv + %d, av + %d, %d, travel); ", copyCount, copyCount, handoverCount);
    for (w = 0; w < withCount; w++) {
        int k = takingCount + w;
        const char* isChannel;
        fcBufFmt(&sbf, "av[%d] = %s; ", k, S(first + takingCount + w));
        if ((isChannel = ChannelLikeTest(g, fcFmt(g->c, "av[%d]", k))) != NULL)
            fcBufFmt(&sbf, "if (%s) { Value e_ = %s(av[%d]%s); Owned* eo_ = ownedOf(e_); if (eo_) { if (eo_->owner) ownUnlink(eo_); ownLink(travel, eo_); } av[%d] = e_; } ", isChannel, CallFn(g, "__End", 0, "call_"), k, DispatchTail(g, "__End", 0, "travel", "0xFFFFFFFFu"), k);
    }
    fcBufFmt(&sbf, "ensureDomain(); %s%s(%s, av, %d, travel); }", TraceStartAt(g, x->chunk, ins), dedicatedThread ? "fireThreadDedicated" : "fireThread", body->name, argc);
    if (takingCount > 0) fcBufStr(&sbf, " }");
    ES(fcBufDone(g->c, &sbf));
    if (takingCount > 0) Check();
    d = first;
    return Next();
}

static FgStep xPostGlobal(FgSC* x) {
    int argc = ins->a[0] & 0x3F, first, jobWith, k;
    bool onTarget = (ins->a[0] & 0x80) != 0, awaitJob = (ins->a[0] & 0x40) != 0;
    const char* av;
    UseThreads(g);
    Need(argc + 1);
    first = d - argc - 1;
    av = CArray(g, "Value", "av", ITEMS(first, argc, true));
    if (awaitJob) {
        const char* onLam = SR(d - 1);
        const char* t = T(first);
        E("{ %s%s = adoptV(awaitOnJob(%s, av, %d), &%s); }", av, t, onLam, argc, OwnerList());
        Check();
        d = first + 1;
        SetR(first, false);
        SetT(first, TypeUnknown);
        return Next();
    }
    jobWith = ins->n > 1 ? ins->a[1] : 0;
    if (jobWith > 0) {
        FcBuf ends = {0};
        NoteFireWith(g);
        fcBufStr(&ends, "");
        if (ChannelLikeTest(g, "av[0]"))
            for (k = argc - jobWith; k < argc; k++) {
                const char* test = ChannelLikeTest(g, fcFmt(g->c, "av[%d]", k));
                const char* tail = DispatchTail(g, "__End", 0, fcFmt(g->c, "&%s", OwnerList()), "0xFFFFFFFFu");
                fcBufFmt(&ends, "if (%s) av[%d] = adoptV(%s(av[%d]%s), &%s); ", test, k, CallFn(g, "__End", 0, "call_"), k, tail, OwnerList());
            }
        {
            const char* en = fcBufDone(g->c, &ends);
            const char* s = S(d - 1);
            E("{ %s%spostJobWith(%s, av, %d, %s, %d, &%s); }", av, en, s, argc, onTarget ? "true" : "false", jobWith, OwnerList());
        }
    }
    else E("{ %spostJobEx(%s, av, %d, %s, NULL); }", av, S(d - 1), argc, onTarget ? "true" : "false");
    if (argc > 0) Check();
    d = first;
    return Next();
}

static FgStep StepCore4(FgSC* x) {
    FgStep r;
    switch (ins->op) {
        case OP_MakeLambda:
        case OP_MakeLambdaCapturing: return xMakeLambda(x);
        case OP_Call: return xCall(x);
        case OP_GuardLocal: return xGuardLocal(x);
        case OP_SetTypeArgs: {
            const char* typeArgs;
            g->argSlots = x;
            typeArgs = TArgsExpr(g, f, Str(ins->a[0]));
            g->argSlots = NULL;
            if (ins->a[1] == 1) E("g_callTArgs = %s;", typeArgs);
            else if (ins->a[1] == 3) E("g_callTArgs = %s; g_explicitTArgs = %d;", typeArgs, fgSplit(g->c, Str(ins->a[0]), '|')->count);
            else if (ins->a[1] == 2) g->pendingLambdaTArgs = typeArgs;
            else { g->pendingNewTArgs = typeArgs; g->pendingNewTArgsText = Str(ins->a[0]); }
            g->kindsKept = true;
            return Next();
        }
        case OP_OverloadHint: {
            const char* hint = fgConstStr(f->chunk, ins->a[0]);
            if (hint[0] == '\x03' && d >= 1)   /* (the address on top carries the declared type of its variable: ovRefType) */
                E("{ static uint8_t rt_; if (!rt_) rt_ = ovRefType(%s); %s.wide = rt_; }", CString(g, hint + 1), S(d - 1));
            return Next();
        }
        case OP_CancelPush: {
            int n, first;
            UseThreads(g);
            n = ins->a[0] & 0x7F;
            Need(n);
            first = d - n;
            E("{ %sfire_untilPush(lv, %d, %s); }", CArray(g, "Value", "lv", ITEMS(first, n, true)), n, (ins->a[0] & 0x80) != 0 ? "true" : "false");
            d = first;
            return Next();
        }
        case OP_CancelPop: ES("fire_untilPop();"); return Next();
        case OP_Dedicate: if (g->usesThreads) ES("fire_dedicateEnter();"); return Next();
        case OP_Undedicate: if (g->usesThreads) ES("fire_dedicateLeave();"); return Next();
        case OP_AwaitReply: {
            int k, receiver, i;
            const FgInstr* p = f->decoded.p;
            bool anyActor = false;
            if (!g->usesActors) return Next();
            k = f->indexOf[ins->addr];
            while (k < f->decoded.n && (p[k].op == OP_CopyArgs || p[k].op == OP_ArgNames || p[k].op == OP_OverloadHint || p[k].op == OP_SetTypeArgs)) k++;
            if (k >= f->decoded.n || p[k].op != OP_CallMethod) return Next();
            receiver = d - p[k].a[1] - 1;
            if (receiver < 0) return Next();
            if (ObjSlot(receiver)) {
                FcList* inst = InstancesOf(g, ObjClass(g, Ty(receiver)));
                for (i = 0; i < inst->count; i++) if (((FgClassInfo*)inst->items[i])->rc->isActor) anyActor = true;
                if (!anyActor) return Next();
            }
            E("g_awaitReplyTo = %s;", S(receiver));
            return Next();
        }
        case OP_ArgNames: return Next();
        case OP_RawAdd: g->kindsKept = true; return Next();   /* (RawAddEntry: at the head of the function) */
        case OP_TakeCallTypeArgs:
            if (f->kind == FK_Lambda) ES("TArgs ctargs = lamOf(lam)->targs; (void)ctargs;");
            else E("TArgs ctargs = %s; g_callTArgs = NULL; g_explicitTArgs = 0; (void)ctargs;", f->specTArgs ? TArgsExpr(g, f, f->specTArgs) : "((TArgs)g_callTArgs)");
            g->kindsKept = true;
            return Next();
        case OP_Trust:
            if (!DebugBuild && d >= 1 && d <= 64) {
                int tt = Ty(d - 1), tk = BaseKindOfType(tt);
                if (tk == KindInt && (tt & (CutBit | NarrowBit)) != 0) SetT(d - 1, (tt & ~(NullableBit | TypeNone | CutBit)) | NarrowBit);
                else if (tk == KindFloat || tk == KindBool || tk == KindWord) SetT(d - 1, tt & ~(NullableBit | TypeNone));
                g->kindsKept = true;
            }
            return Next();
        case OP_GuardTop: {
            int declared, kind;
            if (GuardTopProven(st, ins)) { SetR(d - 1, false); g->kindsKept = true; return Next(); }
            Need(1);
            declared = (ins->a[0] + 1) & 0xFF;
            {
                const char* s = S(d - 1);
                ES(GuardStmt(g, s, declared, Str(ins->a[1]), xCheckExit(x)));
            }
            kind = KindOfDeclared(declared);
            if (kind == KindInt || kind == KindFloat || kind == KindBool || kind == KindWord) { SetR(d - 1, false); st->topPlain = true; }
            if (fgDkIsString(declared)) { SetR(d - 1, true); if (Ty(d - 1) != TypeNone) SetT(d - 1, TypesHold ? TypeOf(KindStr, 0) | (fgDkIsNonNull(declared) ? 0 : NullableBit) : TypeUnknown); g->kindsKept = true; return Next(); }
            if (Ty(d - 1) == TypeNone) { g->kindsKept = true; return Next(); }   /* (a round that does not know the result of a call yet: a variable it is stored in keeps its type) */
            if (fgDkIsNonNull(declared) && (kind == KindInt || kind == KindFloat) && KindOfType(Ty(d - 1)) == kind)
                SetT(d - 1, (Ty(d - 1) & ~(NullableBit | TypeNone | CutBit)) | (kind == KindInt && !fgDkKeepsWidth(declared) ? NarrowBit : 0));
            else if (fgDkIsNonNull(declared) && (kind == KindBool || kind == KindWord)) SetT(d - 1, TypeOf(kind, 0));
            /* (what the check let through: a number of that kind without a unit, or undefined - DeclaredResultType; a unit the declaration takes: unknown) */
            else if (KindOfType(Ty(d - 1)) != kind) SetT(d - 1, kind == KindBool ? TypeOf(KindBool, 0) | NullableBit : DeclaredResultType(declared));
            g->kindsKept = true;
            return Next();
        }
        case OP_GuardTopType: {
            Need(1);
            if (Str(ins->a[0])[0] == '\x07') {   /* (the class is proven: only a destroyed object - SPEC 2.5, the VM's GuardTopType) */
                const char* s = S(d - 1);
                ES(fcFmt(g->c, "if (FIRE_UNLIKELY(%s!leafAlive(%s))) destroyedError(%s);", ObjSlot(d - 1) && !IsNullable(Ty(d - 1)) ? "" : fcFmt(g->c, "%s.kind == K_Class && ", s), s, s));
                Check();
                g->kindsKept = true;
                return Next();
            }
            if (Str(ins->a[0])[0] == '\x06') {   /* (`trust x`, a `defined` field that may have no object yet - SPEC 8.10b, the VM's GuardTopType) */
                if (d <= 64 && Ty(d - 1) != TypeUnknown && (Ty(d - 1) & (TypeNone | NullableBit)) == 0) { g->kindsKept = true; return Next(); }   /* (it is proven) */
                ES(fcFmt(g->c, "if (FIRE_UNLIKELY(%s.kind == K_Undefined)) fireError(\"ArgumentException\", %s);", S(d - 1), CString(g, Str(ins->a[1]))));
                Check();
                if (d <= 64 && Ty(d - 1) != TypeUnknown && Ty(d - 1) != TypeNone) {
                    int tt = Ty(d - 1);
                    if (BaseKindOfType(tt) == KindInt && (tt & CutBit) != 0) SetT(d - 1, (tt & ~(NullableBit | CutBit)) | NarrowBit);
                    else SetT(d - 1, tt & ~NullableBit);
                }
                g->kindsKept = true;
                return Next();
            }
            if (Str(ins->a[0])[0] == '\x10') {   /* (`&x`: what the variable is declared as - SPEC 8.3, the VM's GuardTopType) */
                const char* spec = Str(ins->a[0]) + 1;
                const char* s = S(d - 1);
                if (*spec == 'T')
                    ES(fcFmt(g->c, "if (%s.kind == K_PtrVar) { static FireFieldPtr* made_; %s = varPtrOpen(%s, &made_, %s, %s); }", s, s, s, PointedCheckFn(g, spec, Str(ins->a[1])),
                        TArgsExpr(g, f, fcStrN(g->c, spec + 1, (size_t)(strchr(spec, '\x11') - spec - 1)))));
                else if (*spec == '=' || *spec == '[')
                    ES(fcFmt(g->c, "if (%s.kind == K_PtrVar) { static FireFieldPtr d_ = {\"\", 0, 0, 0, 0, 0, {0}, 0, NULL, %s}; %s = fieldPtrV(%s, &d_); }", s, PointedCheckFn(g, spec, Str(ins->a[1])), s, s));
                else E("if (%s.kind == K_PtrVar) %s.reserved |= %s;", s, s, spec);
                return Next();
            }
            if (Str(ins->a[0])[0] == '\x08') {   /* (the loop variable of `foreach`: a destroyed element passes, as enumerating gives it - SPEC 2.5; the VM's GuardTopType) */
                const char* s = S(d - 1);
                g->deadPasses = true;   /* (also one that another thread destroys while the guard looks at it: a frozen object lent through a channel) */
                ES(fcFmt(g->c, "if (!(%s.kind == K_Class && !leafAlive(%s))) { %s }", s, s, ClassGuard(g, s, Str(ins->a[0]) + 1, WhatText(g, Str(ins->a[1])), SelfObj(f), f->hasCallTArgs ? "ctargs" : NULL, "")));
                g->deadPasses = false;
                Check();
                SetT(d - 1, GuardedType(g, TypesHold, Str(ins->a[0]) + 1, Ty(d - 1)));
                if (FG_SPEC(Str(ins->a[0]) + 1)->typeParamIndex >= 0) xAfterTypeParam(x);
                g->kindsKept = true;
                return Next();
            }
            if (Str(ins->a[0])[0] == '\x05') {   /* (what a sum of `T`s gives - FC_COMPUTED_MARK, the VM's GuardTopType) */
                const char* s = S(d - 1);
                const char* spec = Str(ins->a[0]) + 1;
                const char* ta = TypeArgOfSpec(g, FG_SPEC(spec), SelfObj(f), f->hasCallTArgs ? "ctargs" : NULL);
                const char* guard = ClassGuard(g, s, spec, WhatText(g, Str(ins->a[1])), SelfObj(f), f->hasCallTArgs ? "ctargs" : NULL, "");
                ES(ta ? fcFmt(g->c, "if (!fireComputedOf(&%s, %s)) { %s }", s, ta, guard) : guard);
                Check();
                if (FG_SPEC(spec)->typeParamIndex >= 0) xAfterTypeParam(x);
                g->kindsKept = true;
                return Next();
            }
            if (Str(ins->a[0])[0] == '\x0f') {   /* (the result of a native: nothing is converted - SPEC 8.1, the VM's GuardTopType) */
                const char* s = S(d - 1);
                const char* spec = Str(ins->a[0]) + 1;
                const FgSpec* parsed = FG_SPEC(spec);
                const FgCond* one = parsed->altCount == 1 && parsed->alts[0].count == 1 && !parsed->alts[0].conds[0]->isUnit ? parsed->alts[0].conds[0] : NULL;
                const char* fits = !one ? NULL : streq0(one->name, "undefined") ? "" : streq0(one->name, "string") ? fcFmt(g->c, "%s.kind == K_String", s) : streq0(one->name, "word") ? fcFmt(g->c, "%s.kind == K_Word", s) : streq0(one->name, "any[]") ? fcFmt(g->c, "arrIsAny(%s)", s)
                    : fgIsArrayText(one->name) || fgLambdaParamsOf(one->name) >= 0 ? HoldsExpr(g, s, one) : NULL;
                if (!fits) ES(ClassGuard(g, s, spec, WhatText(g, Str(ins->a[1])), SelfObj(f), f->hasCallTArgs ? "ctargs" : NULL, ""));   /* (a class, an interface, an enum: as a declaration) */
                else ES(fcFmt(g->c, "if (FIRE_UNLIKELY(%s%s%s%s%s)) guardNativeFailed(%s, %s, %s);",
                    parsed->nonNull ? "" : fcFmt(g->c, "%s.kind != K_Undefined", s), parsed->nonNull || !*fits ? "" : " && ", *fits ? "!(" : "", fits, *fits ? ")" : "", s, CString(g, parsed->display), CString(g, Str(ins->a[1]))));
                Check();
                if (!fits) SetT(d - 1, GuardedType(g, TypesHold, spec, Ty(d - 1)));
                g->kindsKept = true;
                return Next();
            }
            if (d <= 64 && FitsTextType(g, Ty(d - 1), Str(ins->a[0]))) { g->kindsKept = true; return Next(); }
            if (d <= 64 && Ty(d - 1) != TypeUndefined && TypesHold && FitsClassType(g, Ty(d - 1), Str(ins->a[0]))) {   /* (the class is proven, as behind \x07) */
                const char* s = S(d - 1);
                ES(fcFmt(g->c, "if (FIRE_UNLIKELY(%s!leafAlive(%s))) destroyedError(%s);", IsNullable(Ty(d - 1)) ? fcFmt(g->c, "%s.kind == K_Class && ", s) : "", s, s));
                Check();
                g->kindsKept = true;
                return Next();
            }
            {
                const char* s = S(d - 1);
                ES(ClassGuard(g, s, Str(ins->a[0]), WhatText(g, Str(ins->a[1])), SelfObj(f), f->hasCallTArgs ? "ctargs" : NULL, ""));
            }
            Check();
            SetT(d - 1, GuardedType(g, TypesHold, Str(ins->a[0]), Ty(d - 1)));
            if (FG_SPEC(Str(ins->a[0]))->typeParamIndex >= 0) xAfterTypeParam(x);
            g->kindsKept = true;
            return Next();
        }
        case OP_GuardLocalType: {
            const char* v = Var(g, st, 0, ins->a[0], locals);
            const char* spec = Str(ins->a[1]);
            int i, it;
            if (f->specParams) {
                for (i = 0; i < f->specParams->count; i++) {
                    FgSpecParam* p = (FgSpecParam*)f->specParams->items[i];
                    if (p->slot != ins->a[0]) continue;
                    if (p->kind != 0) { JoinVarType(g, VarKey(g, f, v), TypeOf(p->kind, p->unit) | p->bits); g->kindsKept = true; return Next(); }
                    break;
                }
            }
            g->guardOwn = fcFmt(g->c, "&%s", ScopeList());
            ES(ClassGuard(g, v, spec, WhatText(g, Str(ins->a[2])), SelfObj(f), f->hasCallTArgs ? "ctargs" : NULL, FG_SPEC(spec)->typeParamIndex >= 0 ? fcFmt(g->c, " retain(%s); release(o_);", v) : ""));
            g->guardOwn = NULL;
            Check();
            it = TypeOfSpec(g, spec);
            JoinVarType(g, VarKey(g, f, v), it == -1 ? TypeUnknown : it);
            g->kindsKept = true;
            return Next();
        }
        case OP_MethodTarget: {   /* (the object of a method reference: `undefined` or a destroyed object is the exception of its call - SPEC 4.2.2) */
            const char* v;
            Need(1);
            v = S(d - 1);
            E("if (FIRE_UNLIKELY(!methodTargetOk(%s))) missingMethod(%s, %s, %d);", v, v, CString(g, fgConstStr(x->chunk, ins->a[0])), ins->a[1]);
            Check();
            return Next();
        }
        case OP_MethodRef: Need(1); E("lamOf(%s)->origin = %s;", S(d - 1), CString(g, fgConstStr(x->chunk, ins->a[0]))); return Next();   /* (a method reference: SPEC 4.2.2) */
        case OP_CheckLambdaSignature: Need(1); E("checkLambda(%s, %d);", S(d - 1), ins->a[0]); Check(); if (BK(d - 1) == KindLam) g->kindsKept = true; return Next();
        case OP_CheckLambdaTypes: {   /* (TYPING phase 4: a declared class `c:X` also takes the classes X derives from - the VM asks its classes) */
            const char* fill;
            const char* text;
            int n;
            Need(1);
            text = xLamTypesText(x, fgConstStr(x->chunk, ins->a[0]), &fill, &n);
            if (n == 0) E("{ static const char* const* volatile ok_; if (FIRE_UNLIKELY(!lamTypesSeen(%s, FIRE_BUF_LD(&ok_)))) checkLambdaTypesAt(%s, %s, &ok_); }", S(d - 1), S(d - 1), CString(g, text));
            else E("{ const TArg* lt_[%d];%s checkLambdaTypesT(%s, %s, fireLamTRes, (void*)lt_, NULL, NULL); }", n, fill, S(d - 1), CString(g, text));
            Check(); if (BK(d - 1) == KindLam) g->kindsKept = true; return Next();
        }
        case OP_CheckWhere: return xCheckWhere(x);
        case OP_CheckUnit: return xCheckUnit(x);
        case OP_FormatValue: {
            const char* spec;
            Need(1);
            spec = Str(ins->a[0]);
            (void)spec;   /* (a specifier that is not one is the ArgumentException of formatValue at run time, as in the VM) */
            {
                const char* s = S(d - 1);
                const char* c = Constant(g, fgConst(x->chunk, ins->a[0]));
                E("%s = formatValue(%s, %s, &%s);", s, s, c, OwnerList());
            }
            Check();
            SetR(d - 1, true);
            return Next();
        }
        case OP_NewArray: return xNewArray(x);
        case OP_TypeArray: return xTypeArray(x);
        case OP_TookResult:
            fcDictPut(f->scalars, "took_", (void*)"bool");
            SetScalar(d, TypeOf(KindBool, 0), "took_");
            d++;
            return Next();
        case OP_TypeParamIsOf: {
            const char* targs = TArgsExpr(g, f, Str(ins->a[0]));
            const char* t = T(d);
            E("{ TArgs ta_ = %s; %s = Bool(ta_ && ta_[0] && ta_[0]->display && typeNameIn(targPlain(ta_[0])->display, %s)); }", targs, t, TypeIsOfTable(g, Str(ins->a[1])));
            SetR(d, false);
            d++;
            return Next();
        }
        case OP_FirstValue: {   /* (what a `T v` without a value starts with - SPEC 5.8) */
            const char* targs = TArgsExpr(g, f, Str(ins->a[0]));
            const char* t = T(d);
            if (!g->usesFirstValue) { g->usesFirstValue = true; g->version++; }
            E("{ TArgs ta_ = %s; Value fv_ = fireFirstValue(ta_ ? ta_[0] : NULL, &%s); %s = fv_; }", targs, OwnerList(), t);
            Check();
            SetR(d, false);
            d++;
            return Next();
        }
        case OP_TypeArrayOfParam: {
            const char* targs;
            Need(1);
            g->argSlots = x;   /* ("$=int=1/ *": by the array itself, vmTypeArrayOfValue) */
            targs = TArgsExpr(g, f, Str(ins->a[0]));
            g->argSlots = NULL;
            E("{ TArgs ta_ = %s; if (ta_ && ta_[0] && (ta_[0]->arrElem || (ta_[0]->numOf && ta_[0]->numOf->arrElem))) typeArrayOfArg(%s, ta_[0]); }", targs, S(d - 1));
            Check();
            return Next();
        }
        case OP_MakeBuffer: {
            const char* s;
            Need(1); s = S(d - 1); E("%s = newBuffer(%s, &%s);", s, s, OwnerList()); Check(); SetR(d - 1, true); SetT(d - 1, TypeOf(KindBuf, BufBytes)); g->kindsKept = true; return Next();
        }
        case OP_MakeArrayLiteral: return xMakeArrayLiteral(x, 0, false);
        case OP_MakeArrayLiteralParts: return xMakeArrayLiteral(x, (uint32_t)ins->a[1] | ((uint32_t)ins->a[2] << 16), true);
        case OP_ArrayLiteralPart: return xArrayLiteralPart(x);
        case OP_NewJagged: {
            int ranks = ins->a[0], first;
            Need(ranks);
            first = d - ranks;
            {
                const char* decl = CArray(g, "Value", "sz", ITEMS(first, ranks, false));
                E("{ %s%s = newJaggedV(sz, %d, &%s); }", decl, S(first), ranks, OwnerList());
            }
            Check();
            d = first + 1; SetR(first, true); return Next();
        }
        case OP_HoistValue: {
            const char* target;
            int i;
            Need(1);
            g->kindsKept = true;
            if (IsPlainType(Ty(d - 1))) return Next();
            target = ListName(g, st->scopes[0].id);
            if (!sb) {
                FgHoist* h = (FgHoist*)fcAlloc(g->c, sizeof *h);
                h->target = st->scopes[0].id;
                h->sourceCount = st->scopeCount - 1;
                h->sources = (int*)fcAlloc(g->c, sizeof(int) * (size_t)(h->sourceCount + 1));
                for (i = 1; i < st->scopeCount; i++) h->sources[i - 1] = st->scopes[i].id;
                fcListAdd(g->c, f->hoists, h);
            }
            for (i = 1; i < st->scopeCount; i++)
                if (fgISetHas(g->c, f->needsList, st->scopes[i].id)) E("hoistFrom(%s, &%s, &%s);", S(d - 1), ListName(g, st->scopes[i].id), target);
            return Next();
        }
        case OP_TakeToScope:
        case OP_TryTakeToScope: {
            int depth;
            const char* list;
            Need(1);
            depth = ins->a[0];
            if (depth == 0xFFFF) { if (!g->usesGlobalOwn) { g->usesGlobalOwn = true; g->version++; } list = "g_globalOwn"; }
            else {
                int at = st->scopeCount - 1 - depth > 0 ? st->scopeCount - 1 - depth : 0;
                fgISetAdd(g->c, f->needsList, st->scopes[at].id);
                list = fcFmt(g->c, "&%s", ListName(g, st->scopes[at].id));
            }
            if (ins->op == OP_TryTakeToScope) { const char* s = S(d - 1); ES(xTryTakeStmt(x, s, fcFmt(g->c, "takeToList(%s, %s);", S(d - 1), list))); }
            else { const char* s = S(d - 1); E("if (takeAlive(%s)) takeToList(%s, %s);", s, s, list); }
            if (depth == 0xFFFF && g->usesThreads) E("noteGlobalTake(%s);", S(d - 1));
            Check();
            return Next();
        }
        case OP_TakeCheck: return Next();
        case OP_ClaimToObject: {
            const char* a;
            const char* b;
            Need(2);
            a = S(d - 2); b = S(d - 1);
            E("claimToHolder(%s, %s, &%s); %s = %s;", a, b, OwnerList(), a, b);
            SetR(d - 2, R(d - 1)); SetT(d - 2, Ty(d - 1)); g->kindsKept = true;
            d--; return Next();
        }
        case OP_ClaimToArray: {
            const char* a;
            const char* b;
            Need(3);
            if (IsScalar(d - 1) || IsPlainType(Ty(d - 1))) { g->kindsKept = true; return Next(); }
            a = S(d - 3); b = S(d - 1);
            /* (an array for the SetIndex of an object is claimed by `aset_g`, behind the call: until then nobody holds it - a `defined int v[]` takes it) */
            E("if (%s.kind != K_Array || %s.kind != K_Class) claimToHolder(%s, %s, &%s);", b, a, a, b, OwnerList());
            return Next();
        }
        case OP_TakeToObject: {
            const char* a;
            const char* b;
            Need(2);
            a = S(d - 2); b = S(d - 1);
            E("if (FIRE_UNLIKELY(%s.kind != K_Class)) takeHolderError(%s); else if (takeAlive(%s)) takeToHolder(%s, %s);", a, a, b, a, b);
            Check();
            return Next();
        }
        case OP_TryTakeToObject: {
            const char* a;
            const char* b;
            Need(2);
            a = S(d - 2); b = S(d - 1);
            E("if (FIRE_UNLIKELY(%s.kind != K_Class)) takeHolderError(%s); else { %s }", a, a, xTryTakeStmt(x, b, fcFmt(g->c, "takeToHolder(%s, %s);", a, b)));
            Check();
            return Next();
        }
        case OP_TakeToArray: {
            const char* a;
            const char* b;
            Need(3);
            b = S(d - 1); a = S(d - 3);
            E("if (takeAlive(%s)) takeToHolder(%s, %s);", b, a, b);
            Check();
            return Next();
        }
        case OP_TryTakeToArray: {
            const char* a;
            const char* b;
            Need(3);
            b = S(d - 1); a = S(d - 3);
            ES(xTryTakeStmt(x, b, fcFmt(g->c, "takeToHolder(%s, %s);", a, b)));
            Check();
            return Next();
        }
        case OP_OwnValue: {
            int i;
            Need(2);
            for (i = 0; i < st->scopeCount; i++) fgISetAdd(g->c, f->needsList, st->scopes[i].id);
            if (st->scopeCount == 0) { const char* a = S(d - 2); E("%s = ownValueN(%s, %s, NULL, 0);", a, a, S(d - 1)); }
            else {
                FcList* items = fcListNew(g->c);
                const char* decl;
                const char* a;
                for (i = 0; i < st->scopeCount; i++) fcListAdd(g->c, items, (void*)fcFmt(g->c, "&%s", ListName(g, st->scopes[i].id)));
                decl = CArray(g, "OwnList*", "VL_", items);
                a = S(d - 2);
                E("{ %s%s = ownValueN(%s, %s, VL_, %d); }", decl, a, a, S(d - 1), st->scopeCount);
            }
            SetR(d - 2, true);
            d--; return Next();
        }
        case OP_Delete:
            Need(1);
            E("deleteValue(%s);", S(d - 1));
            Check();
            d--; return Next();
        case OP_TryDelete: {
            const char* decl;
            const char* args;
            const char* s;
            Need(1);
            s = S(d - 1);
            args = xOwnedByCallArgs(x, &decl);
            E("{ %s%s = Bool(tryDeleteValue(%s, %s)); }", decl, s, s, args);
            Check();
            SetR(d - 1, false);
            SetT(d - 1, TypeOf(KindBool, 0)); g->kindsKept = true;
            return Next();
        }
        case OP_ReplaceOld: {
            bool replaceStatic = ins->a[0] == 1;
            int oldAt;
            const char* oldSlot;
            const char* notNow;
            const char* owned;
            Need(replaceStatic ? 2 : 3);
            oldAt = d - (replaceStatic ? 2 : 3);
            if (SlotScalars() && IsScalar(oldAt)) { d = oldAt; return Next(); }
            oldSlot = S(oldAt);
            notNow = SlotScalars() && IsScalar(d - 1) ? "" : fcFmt(g->c, " && !sameRef(%s, %s)", oldSlot, S(d - 1));
            if (replaceStatic) { if (!g->usesGlobalOwn) { g->usesGlobalOwn = true; g->version++; } owned = fcFmt(g->c, "isFromGlobal(%s)", oldSlot); }
            else { const char* h = S(d - 2); owned = fcFmt(g->c, "%s.kind == K_Class && isFrom(%s, %s, false)", h, oldSlot, h); }
            E("if (%s%s) { deleteValue(%s); }", owned, notNow, oldSlot);
            Check();
            d -= replaceStatic ? 2 : 3; return Next();
        }
        case OP_ArrayGet: {
            int elemType;
            if (xArrayGetBuffer(x, &r) || xArrayGetTyped(x, &r) || xArrayGetSpec(x, &r)) return r;
            Need(2);
            elemType = ClassArrElemType(Ty(d - 2));
            {
                const char* a = S(d - 2);
                const char* i = S(d - 1);
                /* (a char of a text, inside of it, at the place) */
                if (BK(d - 2) == KindStr && g->program->optimize == 0)
                    E("%s = FIRE_LIKELY(%s.kind == K_String && %s.kind == K_Int && (uint64_t)%s.i < strOf(%s)->length) ? Char(strOf(%s)->data[%s.i]) : %saget_g(%s, %s, &%s);", a, a, i, i, a, a, i, Px, a, i, OwnerList());
                else { const char* typed = xOpenGetSpec(x); E("%s = %s%saget_g(%s, %s, &%s);", a, typed, Px, a, i, OwnerList()); }
            }
            Check(); d--; SetR(d - 1, true);
            if (elemType != -1) { SetT(d - 1, elemType); g->kindsKept = true; }
            return Next();
        }
        case OP_ForeachBegin: return xForeachBegin(x);
        case OP_ForeachNext: return xForeachNext(x);
        case OP_ForeachItem: return xForeachItem(x);
        case OP_CheckElementWidth:   /* [array, index, value] through an array whose type is not known: the value fits the element's width (TYPING 8 phase 4) */
            Need(3);
            {
                const char* v = S(d - 1);
                const char* a = S(d - 3);
                E("if (%s(%s.kind == K_Buffer || %s.kind == K_Array)) %s = checkElementWidth(%s, %s);", ins->checked ? fcFmt(g->c, "%s.kind != K_Float && ", v) : "", a, a, v, a, v);
            }
            Check();
            SetT(d - 1, TypeUnknown);
            return Next();
        case OP_ArraySet:
            if (xArraySetBuffer(x, &r) || xArraySetScalar(x, &r) || xArraySetTyped(x, &r) || xArraySetSpec(x, &r)) return r;
            Need(3);
            {
                const char* v = S(d - 1);
                const char* a = S(d - 3);
                const char* i = S(d - 2);
                /* (an array - no object with an `operator[]=` that could make something - and a number: nothing to own) */
                bool plain = BK(d - 3) == KindArr && (Ty(d - 3) & TypeNone) == 0 && Ty(d - 1) != TypeUnknown && Ty(d - 1) != TypeNone && IsPlainType(Ty(d - 1));
                if (plain) E("%s = %saset_g(%s, %s, %s, NULL);", v, Px, a, i, v);
                else E("%s = %saset_g(%s, %s, %s, &%s);", v, Px, a, i, v, OwnerList());
            }
            Check(); E("%s = %s;", S(d - 3), S(d - 1));
            /* (the array may have made a text of the number for a `string a[]`: only a number in an array of numbers is certainly none) */
            SetR(d - 3, R(d - 1) || ArrSlot(d - 3) == 0 || ArrElemKind(fgAeTypeOf(ArrSlot(d - 3))) == KindUnknown); d -= 2; return Next();
        case OP_IncDecIndex: {
            bool increment = (ins->a[0] & 1) != 0, prefix = ins->a[1] != 0;
            const char* list;
            const char* guard;
            Need(2);
            list = fcFmt(g->c, "&%s", OwnerList());
            /* (its variables do not outlive the jump: a store that is resumed ends the instruction, SPEC 7.5) */
            guard = g->usesExceptions ? fcFmt(g->c, "%s ", !sb ? "FIRE_UW(X);" : StubTest(g, StubLabel(g, f, st, locals, NULL, NULL))) : "";
            {
                const char* a = S(d - 2);
                const char* i = S(d - 1);
                if ((ins->a[0] & 2) != 0)
                    E("{ Value o = %saget_g(%s, %s, %s); %sValue n = fire_step(o, %s, %s); if ((%s.kind == K_Buffer || %s.kind == K_Array) && n.kind != K_Float) n = checkElementWidth(%s, n); %sn = %saset_g(%s, %s, n, %s); %s = %s; }",
                        Px, a, i, list, guard, increment ? "false" : "true", list, a, a, a, guard, Px, a, i, list, a, prefix ? "n" : "o");
                else E("{ Value o = %saget_g(%s, %s, %s); %sValue n = fire_stepCut(o, %s, %d); n = %saset_g(%s, %s, n, %s); %s = %s; }", Px, a, i, list, guard, increment ? "false" : "true", ins->a[0] >> 2, Px, a, i, list, a, prefix ? "n" : "o");
            }
            Check();
            d--; SetR(d - 1, false); return Next();
        }
        case OP_Probe: {
            const char* member;
            Need(2); UseProbes(g);
            NoteProbeTarget(g, ObjSlot(d - 2) ? ObjClass(g, Ty(d - 2)) : NULL, (ins->a[1] & 2) != 0 ? NULL : Str(ins->a[0]));
            member = (ins->a[1] & 2) != 0 ? "NULL" : CString(g, Str(ins->a[0]));
            {
                const char* target = S(d - 2);
                const char* handler = S(d - 1);
                const char* store = S(d - 2);
                E("{ char err[500]; int64_t id = rf_probeAdd(%s, %s, %s, %s, err, sizeof err); if (id == -2) { } else if (id < 0) { fireError(strstr(err, \"has no member\") ? \"MissingMemberException\" : \"ArgumentException\", err); } else %s = Int(id); }",
                    target, member, (ins->a[1] & 1) != 0 ? "true" : "false", handler, store);
            }
            Check();
            d--; SetR(d - 1, false); return Next();
        }
        case OP_SilenceMember: {
            const char* member;
            Need(1); UseProbes(g);
            member = ins->a[1] != 0 ? "NULL" : CString(g, Str(ins->a[0]));
            E("{ char err[500]; if (!rf_silenceCore(%s, %s, err, sizeof err)) fireError(\"ArgumentException\", err); }", S(d - 1), member);
            Check();
            d--; return Next();
        }
        case OP_SilenceValue:
            Need(1); UseProbes(g);
            E("{ char err[500]; if (!rf_silenceValue(%s, err, sizeof err)) fireError(\"ArgumentException\", err); }", S(d - 1));
            Check();
            d--; return Next();
        case OP_CopyValue: {
            const char* s;
            Need(1);
            s = S(d - 1);
            E("%s = copyValue(%s, %s, &%s);", s, s, (ins->a[0] & 1) != 0 ? "true" : "false", OwnerList());
            Check();
            return Next();
        }
        case OP_CopyValueOwned: {
            const char* a;
            Need(2);
            a = S(d - 2);
            E("%s = copyOwned(%s, %s, %s);", a, a, S(d - 1), (ins->a[0] & 1) != 0 ? "true" : "false");
            Check();
            d--; SetR(d - 1, R(d)); return Next();
        }
        case OP_CopyArgs: g->kindsKept = true; return Next();
        case OP_AddressOfLocal: {
            const char* v = Var(g, st, ins->a[0], ins->a[1], locals);
            MarkVarRef(g, VarKey(g, f, v));
            JoinVarType(g, VarKey(g, f, v), TypeUnknown);
            E("%s = PtrV(&%s);", S(d), v);
            SetR(d, false); d++; return Next();
        }
        case OP_AddressOfGlobal: {
            const char* gv;
            NoteGlobalWrite(g, ins->a[0]);
            if (fgISetAdd(g->c, g->sharedGlobals, ins->a[0])) g->version++;   /* (a pointer to it: the variable stays a global of the program, not a variable of fire_main) */
            gv = GlobalVar(g, ins->a[0], locals);
            MarkVarRef(g, VarKey(g, f, gv));
            JoinVarType(g, VarKey(g, f, gv), TypeUnknown);
            E("%s = %s(&%s);", S(d), g->usesThreads && gv[0] == 'G' ? "GlobalPtrV" : "PtrV", gv);
            SetR(d, false); d++; return Next();
        }
        case OP_AddressOfStatic: {
            FcRtClass* rc = FindClass(g, Str(ins->a[0]));
            const char* field = Str(ins->a[1]);
            const FcRtClass* owner = fgFindStaticFieldOwner(rc, field);
            const FcRtClass* declaring;
            const char* sfVar;
            const char* place;
            int access, kind;
            if (!owner) FG_NOTSUP("static field '%s.%s' not found", rc->name, field);
            if ((declaring = fgFieldAccess(rc, field, &access)) != NULL)
                xAccessCheck(x, declaring, access, fcFmt(g->c, "Static field '%s' of '%s' is %s and cannot be accessed from here.", field, declaring->name, DescribeAccess(access)));
            sfVar = StaticFieldVar(g, rc->name, field);
            MarkVarRef(g, sfVar);
            JoinVarType(g, sfVar, TypeUnknown);
            place = fcFmt(g->c, "%s(&%s)", g->usesThreads ? "GlobalPtrV" : "PtrV", sfVar);
            kind = fgFieldRequiredKind(owner, field);
            if (kind != 0 && fgDkIsNonNull(kind) && !fgDkIsString(kind)) {   /* (declared `defined`: what goes through the address is checked like an assignment - FieldPtrExpr) */
                const char* demand = fgFieldRequiredUnit(owner, field);
                int unit = demand ? DemandedUnitId(g, demand) : 0;
                const char* plain = demand ? fgTrimStart(demand, '#') : NULL;
                const char* text = Constant(g, fcMakeString(g->c, UnitDemandDisplay(g, plain && !fcStartsWith(plain, "any") ? plain : "unitless")));
                E("{ static FireFieldPtr d_ = {%s, 0, %s, %d, %d, 0, {0}, 0}; d_.unit = %s; d_.text = %s; %s = fieldPtrV(%s, &d_); }",
                    CString(g, field), KindConstant(kind), fgDkIsUnitless(kind) ? 1 : 0, unit > 0 ? 1 : 0, unit > 0 ? UnitC(g, unit) : "0", text, S(d), place);
            }
            else E("%s = %s;", S(d), place);
            SetR(d, false); d++; return Next();
        }
        case OP_AddressOfField: {
            const char* field;
            const char* s;
            Need(1);
            field = Str(ins->a[0]);
            fcSetAdd(g->fieldNames, field);
            if (fcSetAdd(g->fieldAddressTaken, field)) g->version++;
            if (!g->usesElementPointers) { g->usesElementPointers = true; g->version++; }   /* (the pointer finds its object in the slot table) */
            s = S(d - 1);
            {   /* (`&obj.x` of an `unsafe` block: the mark that follows says so - `*p = v` is the assignment to the field, FieldPutHelper) */
                int next = f->indexOf[ins->addr];   /* (the instruction after this one) */
                const FgInstr* mark = next < f->decoded.n ? &f->decoded.p[next] : NULL;
                if (mark && mark->op == OP_GuardTopType && Str(mark->a[0])[0] == '\x10') {
                    if (fcSetAdd(g->fieldPutTaken, field)) g->version++;
                    E("%s = %s(%s, %s);", s, FieldFn(g, "fpc", field), s, FieldHasCaller(g, field) ? CallerId(g, f) : "0");
                }
                else E("%s = %s(%s);", s, FieldFn(g, "fp", field), s);
            }
            /* (a destroyed object, not an object, a missing field: the exception goes on as with every other access - not on into the callee, whose
             * `ref` parameter would get the undefined of the failed access instead of an address) */
            Check();
            SetR(d - 1, false);
            return Next();
        }
        case OP_AddressOfIndex: {
            const char* a;
            if (!g->usesElementPointers) { g->usesElementPointers = true; g->version++; }
            Need(2); a = S(d - 2); E("%s = addressOfIndex(%s, %s);", a, a, S(d - 1)); Check(); d--; SetR(d - 1, false); return Next();
        }
        case OP_PtrRead: { const char* s; Need(1); s = S(d - 1); E("%s = ptrRead(%s);", s, s); Check(); SetR(d - 1, true); return Next(); }
        case OP_PtrWrite: {
            const char* a;
            const char* b;
            Need(2);
            a = S(d - 2); b = S(d - 1);
            E("ptrWrite(%s, %s);", a, b);
            Check();
            E("%s = %s;", S(d - 2), S(d - 1));
            SetR(d - 2, R(d - 1));
            d--; return Next();
        }
        case OP_RequireRefParam: {
            const char* v = Var(g, st, 0, ins->a[0], locals);
            const char* rd = f->proto ? fcOverloadTypeAt(f->proto, ins->a[0]) : "";
            const char* ta = rd[0] == '&' && rd[1] == 'g' && rd[2] == ':' && rd[3] ? TypeArgOfSpec(g, FG_SPEC(rd + 3), SelfObj(f), f->hasCallTArgs ? "ctargs" : NULL) : NULL;
            if (ta) E("requireRefTArg(%s, %s, %s.wide && %s != NULL ? (%s)->display : NULL);", v, CString(g, fgConstStr(x->chunk, ins->a[1])), v, ta, ta);
            else if (rd[0] == '&') E("requireRefOf(%s, %s, %s, %s);", v, CString(g, fgConstStr(x->chunk, ins->a[1])), CString(g, rd + 1), CString(g, fcSigKeyOnly(g->c, fcOverloadSigAt(f->proto, ins->a[0]))));
            else E("requireRef(%s, %s);", v, CString(g, fgConstStr(x->chunk, ins->a[1])));
            Check();
            return Next();
        }
        case OP_RegisterHandler: return xRegisterHandler(x);
        case OP_UnregisterHandler:
            if (st->handlerCount == 0) FG_NOTSUP("UnregisterHandler without handler at %d in %s", ins->addr, x->fn);
            xOomPoll(x);   /* (the end of the `try` block: what ran out in it is thrown in it) */
            st->handlerCount--;
            ES("popHandler();");
            return Next();
        case OP_Throw: {
            const char* s;
            UseExceptions(g); Need(1);
            s = S(d - 1);
            if (ResumeOn) {
                E("throwAt(%s, &%s);", s, OwnerList());
                if (sb) E("if (FIRE_LIKELY(g_unwind.active)) goto %s;", StubLabel(g, f, st, locals, NULL, NULL));
                E("%s = Undef();", s);
                SetR(d - 1, false);
                return Next();
            }
            E("%s = throwValue(%s);", s, s);
            Check();
            E("adopt(%s, &%s);", S(d - 1), OwnerList());
            SetR(d - 1, true);
            return Next();
        }
        case OP_ResumeException: {   /* (a program file from before the feature level Resumes) */
            const char* a;
            UseExceptions(g); Need(2);
            a = S(d - 2);
            E("resumeValue(%s, %s);", a, S(d - 1));
            if (sb) E("if (FIRE_LIKELY(g_unwind.active)) goto %s;", StubLabel(g, f, st, locals, NULL, fcFmt(g->c, "%s = Undef();", a)));
            E("%s = Undef();", a);
            d--; SetR(d - 1, false); return Next();
        }
        case OP_Resume: {
            const char* s;
            UseExceptions(g); Need(1);
            s = S(d - 1);
            E("resumeThrow(%s);", s);
            if (sb) E("if (FIRE_LIKELY(g_unwind.active)) goto %s;", StubLabel(g, f, st, locals, NULL, fcFmt(g->c, "%s = Undef();", s)));
            E("%s = Undef();", s);
            SetR(d - 1, false);
            return Next();
        }
        case OP_ClearPendingResume: Need(1); E("clearPending(%s);", S(d - 1)); d--; return Next();
        case OP_EnterFinallyNormal: {
            const char* a = S(d);
            E("%s = Undef(); %s = Int(0);", a, S(d + 1));
            SetR(d, false); SetR(d + 1, false);
            d += 2; return Next();
        }
        case OP_PushJump: {
            const FgInstr* next = &f->decoded.p[f->indexOf[ins->addr]];
            void* jumps;
            if (next->op != OP_Jump) FG_NOTSUP("PushJump without Jump at %d in %s", ins->addr, x->fn);
            if (!fgIMapTry(f->finJumps, next->a[0], &jumps)) { jumps = FG_PERM(FcDict*, fcDictNew(g->c, FC_KEY_STR)); fgIMapPut(g->c, f->finJumps, next->a[0], jumps); }   /* (kept for the rounds) */
            fgISetAdd(g->c, (FcDict*)jumps, ins->a[0]);
            {
                const char* a = S(d);
                E("%s = Int(%d); %s = Int(3);", a, ins->a[0], S(d + 1));
            }
            SetR(d, false); SetR(d + 1, false);
            d += 2; return Next();
        }
        case OP_EndFinally: return xEndFinally(x);
        case OP_FinallyHold: {   /* (the exception that travels through the finally belongs to the scope of its block meanwhile, SPEC 7.6) */
            int sid = st->scopes[st->scopeCount - 1].id;
            Need(2);
            fgISetAdd(g->c, f->needsList, sid);
            E("if (%s.i == 1 || %s.i == 2) finallyHold(%s, &%s, %s);", S(d - 1), S(d - 1), S(d - 2), ListName(g, sid), ins->a[0] == 0 ? "true" : "false");
            return Next();
        }
        case OP_Fire: return xFire(x);
        case OP_Sync: {
            const char* s;
            UseThreads(g); Need(1);
            s = S(d - 1);
            E("%s = syncValue(%s, %s, %s);", s, s, (ins->a[0] & 2) != 0 ? "true" : "false", (ins->a[0] & 1) != 0 ? "true" : "false");
            Check();
            SetR(d - 1, false);
            return Next();
        }
        case OP_Process:
            UseThreads(g); Need(1);
            E("processMsg(%s, true, &%s);", S(d - 1), OwnerList());
            Check();
            d--; return Next();
        case OP_TryProcess: {
            const char* s;
            UseThreads(g); Need(1);
            s = S(d - 1);
            E("%s = Bool(processMsg(%s, false, &%s) > 0);", s, s, OwnerList());
            Check();
            SetR(d - 1, false); return Next();
        }
        case OP_Leave:
            UseThreads(g);
            ES("leaveNow();");
            if (sb) E("goto %s;", ExitLabel(g, f, st, locals));
            return fgStepEnd(NULL);
        case OP_Terminate:
            UseThreads(g); Need(1);
            E("terminateNow(%s);", S(d - 1));
            if (sb) E("goto %s;", ExitLabel(g, f, st, locals));
            d--; st->depth = d;
            return fgStepEnd(NULL);
        case OP_RegisterThreadsCatch:
        case OP_RegisterTerminateCatch: {
            FgFunc* handler;
            const char* lambda;
            int paramCount;
            UseThreads(g);
            handler = GetFunc(g, (FcProto*)x->chunk->functions->items[ins->a[0]], FK_Static, 0);
            lambda = fcFmt(g->c, "%scb_%s", Px, handler->name);
            paramCount = handler->proto ? handler->proto->paramCount : 0;
            fcDictPut(g->catchCallbacks, lambda, (void*)fcStrBeside(g->c, g->catchCallbacks, paramCount >= 1 ? fcFmt(g->c, "return %s(e);", handler->name) : fcFmt(g->c, "(void)e; return %s();", handler->name)));
            if (ins->op == OP_RegisterThreadsCatch) E("registerThreadsCatch(%s, %s);", ins->a[1] == 0 ? "-1" : LibraryRole ? fcFmt(g->c, "fire_exct_%s[%d]", g->self->id, ExcTypeId(g, Str(ins->a[2]))) : fcFmt(g->c, "%d", ExcTypeId(g, Str(ins->a[2]))), lambda);
            else E("registerTerminateCatch(%s);", lambda);
            return Next();
        }
        case OP_SyncGlobals:
            UseThreads(g);
            E("%s = Int(syncGlobals());", S(d));
            Check();
            SetR(d, false); d++; return Next();
        case OP_SectionEnter: UseThreads(g); ES("sectionEnterOp();"); return Next();
        case OP_SectionExit: UseThreads(g); ES("sectionExitOp();"); return Next();
        case OP_PostGlobal: return xPostGlobal(x);
        default:
            FG_NOTSUP("opcode %s (in %s at %d)", fgOpName(ins->op), x->fn, ins->addr);
    }
}
#undef ITEMS

#undef g
#undef f
#undef ins
#undef st
#undef sb
#undef locals
#undef d
#undef E
#undef ES
#undef S
#undef SR
#undef T
#undef VR
#undef R
#undef K
#undef U
#undef BK

/* the argument of the call at `depth` from the top of the stack, as a Value (TArgOfArguments) */
static const char* ArgumentValue(FgGen* g, int depth) {
    FgSC* x = (FgSC*)g->argSlots;
    return x != NULL && depth <= x->d ? xS(x, x->d - depth) : "Undef()";
}
