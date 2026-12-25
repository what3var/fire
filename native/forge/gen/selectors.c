/* native/forge/gen/selectors.c - the rest of src/fire.Native/CppGenerator.Overloads.cs (commit 808e9788): the selectors of calls whose target is known up to
 * the overload (OverloadSelectorFor, SelectorReturnType, SelectorSignature, SelectorFunction) and the overload hints of the type checker (HintBefore,
 * HintTarget, HintHolds, ClassHolds) with src/fire/Bytecode/Overloads.cs OverloadHint (Parse, Resolve/Find). */

/* ---- OverloadHint ---- */
/* exact: the hint of a method reference (SPEC 4.2.2, "\x02name\x1f argc\x1f params\x1f type params\x1f type..."): it binds - the overload of that
 * signature on the object's class, whatever the values are (no assumptions); types: its overload descriptors */
typedef struct FgHint { const char* declaringClass; const char* method; int ordinal, paramCount, argc; FcList* assumptions; bool exact; int typeParamCount; FcList* types; } FgHint;
static bool fgHintIsConstructor(const FgHint* h) { return streq0(h->method, "#new"); }
static FgHint* fgHintParse(FcCtx* c, const char* text) {
    FcList* parts = fgSplit(c, text, '\x1f');
    FgHint* h = (FgHint*)fcAlloc(c, sizeof *h);
    int i;
    if (text[0] == '\x02') {
        parts = fgSplit(c, text + 1, '\x1f');
        h->exact = true;
        h->declaringClass = "";
        h->method = (const char*)parts->items[0];
        h->argc = parts->count > 1 ? atoi((const char*)parts->items[1]) : 0;
        h->paramCount = parts->count > 2 ? atoi((const char*)parts->items[2]) : 0;
        h->typeParamCount = parts->count > 3 ? atoi((const char*)parts->items[3]) : 0;
        h->assumptions = fcListNew(c);
        h->types = fcListNew(c);
        for (i = 4; i < parts->count; i++) fcListAdd(c, h->types, parts->items[i]);
        return h;
    }
    h->declaringClass = (const char*)parts->items[0];
    h->method = parts->count > 1 ? (const char*)parts->items[1] : "";
    h->ordinal = parts->count > 2 ? atoi((const char*)parts->items[2]) : 0;
    h->paramCount = parts->count > 3 ? atoi((const char*)parts->items[3]) : 0;
    h->argc = parts->count > 4 ? atoi((const char*)parts->items[4]) : 0;
    h->assumptions = fcListNew(c);
    for (i = 5; i < parts->count; i++) fcListAdd(c, h->assumptions, parts->items[i]);
    return h;
}
/* The overload of the exact signature of a method reference on class `rc` (as the VM's vmExactCandidate): the same descriptors, else one that overrides it */
static bool fgGenericType(const char* d) { if (*d == '&') d++; return *d == 'g'; }
static bool fgLooseType(const char* d) { if (d && *d == '&') d++; return !d || !*d || d[0] == 'g'; }
static FcProto* fgExactFind(FgGen* g, const FgHint* h, const FcRtClass* rc) {
    FgCands* set;
    int pass, k, i;
    if (h->types->count != h->paramCount) return NULL;
    if (fgHintIsConstructor(h)) {   /* (`new`: the constructors that take the call) */
        FcList* cands = fgConstructorCandidates(g->c, rc, h->argc);
        set = (FgCands*)fcAlloc(g->c, sizeof *set);
        memset(set, 0, sizeof *set);
        set->count = cands->count;
        set->protos = (FcProto**)fcAlloc(g->c, sizeof(FcProto*) * (size_t)(cands->count + 1));
        for (i = 0; i < cands->count; i++) set->protos[i] = (FcProto*)cands->items[i];
    } else set = fgCandidates(g->c, g->rtCands, rc, h->method, h->argc);
    for (pass = 0; pass < 2; pass++)
        for (k = 0; k < set->count; k++) {
            FcProto* p = set->protos[k];
            bool same = p->paramCount == h->paramCount && p->typeParamCount == h->typeParamCount;
            for (i = 0; same && i < h->paramCount; i++) {
                const char* have = fcOverloadTypeAt(p, i);
                const char* want = (const char*)h->types->items[i];
                /* (the full type: "<kind>\x07<signature>") */
                bool equal = streq0(fcOverloadJoined(g->c, have, fcSigKeyOnly(g->c, fcOverloadSigAt(p, i))), want);
                if (pass == 0) same = equal || (fgGenericType(have) && fgGenericType(want) && (*have == '&') == (*want == '&'));
                else same = equal || fgLooseType(have) || fgLooseType(want);
            }
            if (same) return p;
        }
    return NULL;
}
/* OverloadHint.Find: the overload on an object of class `rc` (for a constructor `rc` is the class itself); NULL when it cannot be found */
static FcProto* fgHintFind(FgGen* g, const FgHint* h, const FcRtClass* rc) {
    const FcRtClass* c;
    const FcRtClass* declaringRc;
    FcList* list;
    FcProto* chosen;
    FgCands* set;
    bool derives = false;
    int i;
    if (h->exact) return fgExactFind(g, h, rc);
    if (fgHintIsConstructor(h)) {
        FcList* group = fcListNew(g->c);
        FcProto* first = NULL;
        if (!streq0(rc->name, h->declaringClass)) return NULL;
        for (i = 0; i < rc->ctorArities->count; i++) if (FC_VALI(rc->ctorArities->items[i]) == h->paramCount) first = (FcProto*)rc->ctorProtos->items[i];
        if (!first) return NULL;
        fcListAdd(g->c, group, first);
        for (i = 0; i < rc->extraConstructors->count; i++) if (((FcProto*)rc->extraConstructors->items[i])->paramCount == h->paramCount) fcListAdd(g->c, group, rc->extraConstructors->items[i]);
        return h->ordinal < group->count ? (FcProto*)group->items[h->ordinal] : NULL;
    }
    for (c = rc; c; c = c->base) if (streq0(c->name, h->declaringClass)) { derives = true; break; }
    if (!derives || !(declaringRc = fgClassOf(g, h->declaringClass)) || !(list = (FcList*)fcDictGet(declaringRc->methods, h->method)) || h->ordinal >= list->count) return NULL;
    chosen = (FcProto*)list->items[h->ordinal];
    set = fgCandidates(g->c, g->rtCands, rc, h->method, h->argc);
    for (i = 0; i < set->count; i++) if (set->protos[i] == chosen) return chosen;
    for (i = 0; i < set->count; i++) if (set->protos[i]->paramCount == chosen->paramCount && fcSameSignature(set->protos[i], chosen)) return set->protos[i];
    return NULL;
}
/* The OverloadHint in front of a call instruction (before its SetTypeArgs and CopyArgs), or NULL. */
static FgHint* HintBefore(FgGen* g, FgFunc* f, const FgInstr* ins) {
    int i = f->indexOf[ins->addr] - 2;
    if (i >= 0 && f->decoded.p[i].op == OP_CopyArgs) i--;
    if (i >= 0 && f->decoded.p[i].op == OP_SetTypeArgs) i--;
    if (i < 0 || f->decoded.p[i].op != OP_OverloadHint || fgConstStr(f->chunk, f->decoded.p[i].a[0])[0] == '\x03') return NULL;   /* (\x03: of the last argument, a `ref` one) */
    return fgHintParse(g->c, fgConstStr(f->chunk, f->decoded.p[i].a[0]));
}
static FcProto* HintTarget(FgGen* g, const FgHint* hint, const FcRtClass* rc) { return fgHintFind(g, hint, rc); }
/* a copy of a hint that lives for the whole generation (between fgPermIn and fgPermOut) */
static FgHint* fgHintKeep(FgGen* g, const FgHint* hint) {
    FgHint* h = (FgHint*)fcAlloc(g->c, sizeof *h);
    int i;
    *h = *hint;
    h->declaringClass = fcStr(g->c, hint->declaringClass); h->method = fcStr(g->c, hint->method);
    h->assumptions = fcListNew(g->c);
    for (i = 0; i < hint->assumptions->count; i++) fcListAdd(g->c, h->assumptions, (void*)fcStr(g->c, (const char*)hint->assumptions->items[i]));
    if (hint->types) {
        h->types = fcListNew(g->c);
        for (i = 0; i < hint->types->count; i++) fcListAdd(g->c, h->types, (void*)fcStr(g->c, (const char*)hint->types->items[i]));
    }
    return h;
}
static const char* ClassHolds(FgGen* g, const char* v, const char* name, bool isInterface) {
    const char* enumerable;
    fcSetAdd(g->isOfTypes, name);
    enumerable = isInterface && fgIsEnumView(g, name) ? fcFmt(g->c, "%s.kind == K_Array || %s.kind == K_Buffer || %s.kind == K_String || ", v, v, v) : "";
    return fcFmt(g->c, "(%s(%s.kind == K_Class && %s(%s)))", enumerable, v, IsOfFn(g, name), v);
}
/* (a value of the enum `name`: an Int that carries it) */
static const char* EnumHolds(FgGen* g, const char* v, const char* name) {
    fcSetAdd(g->isOfTypes, name);
    return fcFmt(g->c, "(%s.kind == K_Int && %s(%s))", v, IsOfFn(g, name), v);
}
/* The C++ test that the arguments are what the hint assumed (OverloadHint.Holds). */
static const char* HintHolds(FgGen* g, const FgHint* hint, const char* (*arg)(void* ctx, int i), void* ctx) {
    FcList* tests = fcListNew(g->c);
    int i;
    for (i = 0; i < hint->assumptions->count; i++) {
        const char* a = (const char*)hint->assumptions->items[i];
        const char* v = arg(ctx, i);
        const char* test;
        if (!*a) continue;
        test = streq0(a, "u") ? fcFmt(g->c, "%s.kind == K_Undefined", v) : streq0(a, "k:int") ? fcFmt(g->c, "(%s.kind == K_Int && %s.reserved == 0)", v, v) : streq0(a, "k:float") ? fcFmt(g->c, "%s.kind == K_Float", v)
            : streq0(a, "k:bool") ? fcFmt(g->c, "%s.kind == K_Bool", v) : streq0(a, "k:char") ? fcFmt(g->c, "%s.kind == K_Char", v) : streq0(a, "k:string") ? fcFmt(g->c, "%s.kind == K_String", v)
            : streq0(a, "k:lambda") ? fcFmt(g->c, "%s.kind == K_Lambda", v) : streq0(a, "k:array") ? fcFmt(g->c, "(%s.kind == K_Array || %s.kind == K_Buffer)", v, v)
            : streq0(a, "k:class") ? fcFmt(g->c, "%s.kind == K_Class", v) : streq0(a, "k:word") ? fcFmt(g->c, "%s.kind == K_Word", v)
            : a[0] == 'e' ? EnumHolds(g, v, a + 2) : ClassHolds(g, v, a + 2, a[0] == 'i');
        fcListAdd(g->c, tests, (void*)test);
    }
    return tests->count == 0 ? "true" : fgJoin(g->c, tests, " && ");
}

/* ---- the selectors ---- */
struct FgSelector {
    const char* name; const FcRtClass* rc; FcProto** candidates; const FcRtClass** declaring; int count; int argc; FgFuncKind kind;
    const char** denied; uint32_t addresses; const char* method; FgHint* hint;
    FcList* names;   /* (named arguments: of the last ones) */
};
typedef const char* (*FgDeniedFn)(void* ctx, const FcRtClass* declaring, int access);
static int* fgNameMap(FgGen* gg, const FcProto* proto, int argc, FcList* names);
static const char* NamedMismatch(FgGen* gg, const FcProto* proto, int argc, FcList* names);
/* `Value dvN = ...;` of a parameter without an argument, in a selector */
static void fgDefaultArg(FgGen* g, FcProto* proto, int p, FcBuf* pre, bool* calls) {
    FcProto* defaultProto = (FcProto*)proto->paramDefaults->items[p];
    const char* constant = ConstantDefault(g, defaultProto);
    if (constant) fcBufFmt(pre, "Value dv%d = %s; ", p, constant);
    else { fcBufFmt(pre, "Value dv%d = adoptV(%s(self), list); ", p, GetFunc(g, defaultProto, FK_Init, 0)->name); *calls = true; }
}
static FgSelector* OverloadSelectorFor(FgGen* g, const FcRtClass* rc, const char* name, int argc, FgFuncKind kind, FgDeniedFn denied, void* ctx, uint32_t addresses, FgHint* hint, FcList* names) {
    FcProto** protos;
    const FcRtClass** declaring;
    int n, i, p, hinted = -1;
    const char** deniedMessages;
    FcBuf key = {0};
    FgSelector* selector;
    FcProto* target;
    if (kind == FK_Ctor) {
        FcList* cands = fgConstructorCandidates(g->c, rc, argc);
        n = cands->count;
        protos = (FcProto**)fcAlloc(g->c, sizeof(FcProto*) * (size_t)(n + 1));
        declaring = (const FcRtClass**)fcAlloc(g->c, sizeof(FcRtClass*) * (size_t)(n + 1));
        for (i = 0; i < n; i++) { protos[i] = (FcProto*)cands->items[i]; declaring[i] = rc; }
    } else {
        FgCands* set = fgCandidates(g->c, g->rtCands, rc, name, argc);
        n = set->count; protos = set->protos; declaring = set->declaring;
    }
    deniedMessages = (const char**)fcAlloc(g->c, sizeof(char*) * (size_t)(n + 1));
    for (i = 0; i < n; i++) { const char* m = denied(ctx, declaring[i], protos[i]->access < 0 ? ACC_Public : protos[i]->access); deniedMessages[i] = m ? m : ""; }
    if (hint && addresses == 0 && (target = HintTarget(g, hint, rc)) != NULL) { for (i = 0; i < n; i++) if (protos[i] == target) { hinted = i; break; } }
    if (hinted < 0) hint = NULL;
    fcBufFmt(&key, "%s|%s|%d|%s|%u|", rc->name, kind == FK_Ctor ? "#new" : name, argc, kind == FK_Ctor ? "Ctor" : kind == FK_Static ? "Static" : kind == FK_Method ? "Method" : "Other", addresses);
    for (i = 0; i < n; i++) { if (i) fcBufChar(&key, '|'); fcBufStr(&key, deniedMessages[i]); }
    fcBufChar(&key, '|');
    if (hint) fcBufFmt(&key, "%s@%d", fgJoin(g->c, hint->assumptions, ","), hinted);
    if (names) fcBufFmt(&key, "|names %s", fgJoin(g->c, names, "|"));
    {
        const char* k = fcBufDone(g->c, &key);
        if ((selector = (FgSelector*)fcDictGet(g->overloadSelectors, k)) != NULL) return selector;
        for (i = 0; i < n; i++) {
            const char* args;
            if (kind == FK_Static && !protos[i]->isStatic) continue;
            GetFunc(g, protos[i], kind == FK_Method && protos[i]->isStatic ? FK_Static : kind, 0);
            if (names) {   /* (the default values of the parameters that have no argument) */
                int* argOf = fgNameMap(g, protos[i], argc, names);
                FcBuf unused = {0};
                bool calls = false;
                for (p = 0; argOf && p < protos[i]->paramCount; p++) if (argOf[p] < 0) fgDefaultArg(g, protos[i], p, &unused, &calls);
                fcBufFree(&unused);
                continue;
            }
            DefaultArgsPre(g, protos[i], argc, "self", "list", &args);
        }
        fgPermIn(g);   /* (a selector lives for the whole generation: copies of what the call made) */
        selector = (FgSelector*)fcAlloc(g->c, sizeof *selector);
        selector->name = fcFmt(g->c, "%sovs_%d", Px, fcDictCount(g->overloadSelectors));
        selector->rc = rc; selector->count = n; selector->argc = argc; selector->kind = kind;
        selector->candidates = (FcProto**)fcAlloc(g->c, sizeof(FcProto*) * (size_t)(n + 1));
        selector->declaring = (const FcRtClass**)fcAlloc(g->c, sizeof(FcRtClass*) * (size_t)(n + 1));
        selector->denied = (const char**)fcAlloc(g->c, sizeof(char*) * (size_t)(n + 1));
        for (i = 0; i < n; i++) { selector->candidates[i] = protos[i]; selector->declaring[i] = declaring[i]; selector->denied[i] = fcStr(g->c, deniedMessages[i]); }
        selector->addresses = addresses; selector->method = fcStr(g->c, name);
        if (hint) hint = fgHintKeep(g, hint);
        selector->hint = hint;
        selector->names = NULL;
        if (names) { selector->names = fcListNew(g->c); for (i = 0; i < names->count; i++) fcListAdd(g->c, selector->names, (void*)fcStr(g->c, (const char*)names->items[i])); }
        fcDictPut(g->overloadSelectors, k, selector);
        fgPermOut(g);
    }
    return selector;
}
static int SelectorReturnType(FgGen* g, const FgSelector* selector) {
    int result = INT32_MIN, i;
    if (selector->kind == FK_Ctor) return TypeUnknown;
    for (i = 0; i < selector->count; i++) {
        FcProto* proto = selector->candidates[i];
        FgFunc* target;
        int type;
        if (selector->kind == FK_Static && !proto->isStatic) continue;
        if (!(target = (FgFunc*)fcDictGet(g->funcByProto, proto))) return TypeUnknown;
        type = ReturnType(g, target);
        result = result == INT32_MIN ? type : JoinTypes(result, type);
    }
    return result == INT32_MIN ? TypeUnknown : result;
}
static const char* SelectorSignature(FgGen* g, const FgSelector* selector) {
    FcBuf b = {0};
    int i;
    fcBufFmt(&b, "FIRE_MAYBE_UNUSED static Value %s(Value self", selector->name);
    for (i = 0; i < selector->argc; i++) fcBufFmt(&b, ", Value a%d", i);
    fcBufStr(&b, ", OwnList* list)");
    return fcBufDone(g->c, &b);
}
typedef struct FgSelCtx { FgGen* g; const FgSelector* selector; } FgSelCtx;
static bool fgSelIsAddress(const FgSelector* s, int i) { return ((s->addresses >> i) & 1) != 0; }
static const char* fgSelCall(void* ctx, int c) {
    FgSelCtx* sc = (FgSelCtx*)ctx;
    FgGen* g = sc->g;
    const FgSelector* s = sc->selector;
    FcProto* proto = s->candidates[c];
    const char* pre;
    const char* defaults = "";
    FcBuf args = {0};
    const char* target;
    int i;
    if (s->kind == FK_Static && !proto->isStatic)
        return fcFmt(g->c, "{ fatal(%s); return Undef(); }", CString(g, fcFmt(g->c, "'%s' on '%s' is not a static method - 'ClassName.%s(...)' can only be used to call 'static' methods.", s->method, s->rc->name, s->method)));
    if (*s->denied[c]) return fcFmt(g->c, "return accessDenied(%s);", CString(g, s->denied[c]));
    fcBufStr(&args, "");
    if (s->names) {
        int* argOf = fgNameMap(g, proto, s->argc, s->names);
        FcBuf dv = {0};
        bool calls = false;
        if (!argOf) return fcFmt(g->c, "{ fireError(\"ArgumentException\", %s); return Undef(); }", CString(g, NamedMismatch(g, proto, s->argc, s->names)));
        fcBufStr(&dv, "");
        for (i = 0; i < proto->paramCount; i++) {
            if (argOf[i] < 0) { fgDefaultArg(g, proto, i, &dv, &calls); fcBufFmt(&args, ", dv%d", i); }
            else fcBufFmt(&args, fgSelIsAddress(s, argOf[i]) && ((proto->refMask >> i) & 1) == 0 ? ", v%d" : ", a%d", argOf[i]);
        }
        pre = KeepArgIn(g, fcBufDone(g->c, &dv), calls);
    } else pre = DefaultArgsPre(g, proto, s->argc, "self", "list", &defaults);
    for (i = 0; !s->names && i < s->argc; i++) fcBufFmt(&args, fgSelIsAddress(s, i) && ((proto->refMask >> i) & 1) == 0 ? ", v%d" : ", a%d", i);
    target = ((FgFunc*)fcDictGet(g->funcByProto, proto))->name;
    {
        const char* a = fcBufDone(g->c, &args);
        if (s->kind == FK_Ctor) return fcFmt(g->c, "{ %s%s(self%s%s); return Undef(); }", pre, target, a, defaults);
        if (s->kind == FK_Static || (s->kind == FK_Method && proto->isStatic)) { const char* all = fcFmt(g->c, "%s%s", a, defaults); while (*all == ',' || *all == ' ') all++; return fcFmt(g->c, "{ %sreturn %s(%s); }", pre, target, all); }
        return fcFmt(g->c, "{ %sreturn %s(self%s%s); }", pre, target, a, defaults);
    }
}
static const char* fgSelArgA(void* ctx, int i) { FgSelCtx* sc = (FgSelCtx*)ctx; return fcFmt(sc->g->c, "a%d", i); }
static const char* fgSelArgValue(void* ctx, int i) { FgSelCtx* sc = (FgSelCtx*)ctx; return fcFmt(sc->g->c, fgSelIsAddress(sc->selector, i) ? "v%d" : "a%d", i); }
static const char* SelectorFunction(FgGen* g, const FgSelector* selector) {
    FcBuf sb = {0};
    const char* ownerObj = selector->kind == FK_Static ? "NULL" : "(self.kind == K_Class ? objAt(self) : NULL)";
    FgSelCtx ctx;
    FcProto* hintedProto;
    int** maps = NULL;
    int i;
    ctx.g = g; ctx.selector = selector;
    fcBufFmt(&sb, "%s\n{\n", SelectorSignature(g, selector));
    fcBufStr(&sb, "    (void)self; (void)list;\n");
    for (i = 0; i < selector->argc; i++) if (fgSelIsAddress(selector, i)) fcBufFmt(&sb, "    Value v%d = derefArg(a%d);\n", i, i);
    if (selector->hint && (hintedProto = HintTarget(g, selector->hint, selector->rc)) != NULL) {
        int c = -1;
        for (i = 0; i < selector->count; i++) if (selector->candidates[i] == hintedProto) { c = i; break; }
        {
            const char* holds = HintHolds(g, selector->hint, fgSelArgA, &ctx);
            const char* clear = ClearCallTArgs(hintedProto);
            fcBufFmt(&sb, "    if (%s) { g_explicitTArgs = 0; %s%s }\n", holds, clear, fgSelCall(&ctx, c));
        }
    }
    if (selector->names) {
        maps = (int**)fcAlloc(g->c, sizeof(int*) * (size_t)(selector->count + 1));
        for (i = 0; i < selector->count; i++) {
            const FcProto* proto = selector->candidates[i];
            int* argOf = fgNameMap(g, proto, selector->argc, selector->names);
            int p;
            maps[i] = NULL;
            if (!argOf) continue;
            maps[i] = (int*)fcAlloc(g->c, sizeof(int) * (size_t)(selector->argc + 1));
            for (p = 0; p < proto->paramCount; p++) if (argOf[p] >= 0) maps[i][argOf[p]] = p;
        }
    }
    fcBufStr(&sb, OverloadChoice(g, selector->candidates, selector->count, selector->argc, ownerObj, fgSelCall, &ctx, "    ", fgSelArgValue, selector->kind == FK_Ctor ? selector->rc->name : selector->method, maps));
    fcBufStr(&sb, "}\n");
    return fcBufDone(g->c, &sb);
}

/* A method reference calls exactly its overload (SPEC 4.2.2) also where the call is a message to an actor or a job of the main program: a dispatcher of its own
 * for the reference, whose message runs that overload - the one of the method name chooses by the values. `addresses`: arguments by `ref` (bit i). */
struct FgExactCall { int index; const char* name; int argc; const FgHint* hint; unsigned addresses; };
static const char* ExactPrefix(FgGen* g, const FgExactCall* x, const char* prefix) { return fcFmt(g->c, "x%d%s", x->index, prefix); }
static const FgExactCall* ExactCallOf(FgGen* g, const FgHint* hint, const char* name, int argc, unsigned addresses) {
    const char* key = fcFmt(g->c, "%s/%d/%u/%d/%d/%s", name, argc, addresses, hint->paramCount, hint->typeParamCount, fgJoin(g->c, hint->types, ";"));
    FgExactCall* x = (FgExactCall*)fcDictGet(g->exactCalls, key);
    if (x) return x;
    fgPermIn(g);
    x = (FgExactCall*)fcAlloc(g->c, sizeof *x);
    x->index = fcDictCount(g->exactCalls); x->name = fcStr(g->c, name); x->argc = argc; x->hint = fgHintKeep(g, hint); x->addresses = addresses;
    fcDictPut(g->exactCalls, key, x);
    fgPermOut(g);
    return x;
}
static const char* ExactDispatcher(FgGen* g, const FgExactCall* x) {
    FcBuf sb = {0};
    FcList* protos = fcListNew(g->c);
    const char* tail = DispatchTail(g, x->name, x->argc, "list", "caller");
    int i, k;
    fcBufFmt(&sb, "%s\n{\n    if (self.kind == K_Class && leafAlive(self)) switch (asObj(self)->cls) {\n", DispatcherSignature(g, x->name, x->argc, ExactPrefix(g, x, "direct_")));
    for (i = 0; i < g->classList->count; i++) {
        FcProto* p = HintTarget(g, x->hint, ((FgClassInfo*)g->classList->items[i])->rc);
        if (p && !p->isStatic && fcDictHas(g->funcByProto, p)) {
            for (k = 0; k < protos->count && protos->items[k] != p; k++) { }
            if (k == protos->count) fcListAdd(g->c, protos, p);
        }
    }
    for (k = 0; k < protos->count; k++) {
        FcProto* p = (FcProto*)protos->items[k];
        const char* defaults = "";
        const char* pre = DefaultArgsPre(g, p, x->argc, "self", "list", &defaults);
        for (i = 0; i < g->classList->count; i++) {
            FgClassInfo* c = (FgClassInfo*)g->classList->items[i];
            if (HintTarget(g, x->hint, c->rc) == p) fcBufFmt(&sb, "        case %d:\n", c->id);
        }
        fcBufFmt(&sb, "        { g_explicitTArgs = 0; %s%sreturn %s(self", ClearCallTArgs(p), pre, ((FgFunc*)fcDictGet(g->funcByProto, p))->name);
        for (i = 0; i < x->argc; i++) fcBufFmt(&sb, i < 32 && ((x->addresses >> i) & 1) && !((p->refMask >> i) & 1) ? ", derefArg(a%d)" : ", a%d", i);
        fcBufFmt(&sb, "%s); }\n", defaults);
    }
    fcBufFmt(&sb, "        default: break;\n    }\n    return %s(self", CallFn(g, x->name, x->argc, "direct_"));
    for (i = 0; i < x->argc; i++) fcBufFmt(&sb, ", a%d", i);
    fcBufFmt(&sb, "%s);\n}\n", tail);
    fcBufStr(&sb, ActorWrapperOf(g, x->name, x->argc, ExactPrefix(g, x, "call_"), ExactPrefix(g, x, "direct_"), ExactPrefix(g, x, "msg_")));
    return fcBufDone(g->c, &sb);
}
static const char* ExactPrototypes(FgGen* g, const FgExactCall* x) {
    return fcFmt(g->c, "%s;\n%s;\nstatic Value %s(Value self, const Value* a, OwnList* list);\n", DispatcherSignature(g, x->name, x->argc, ExactPrefix(g, x, "call_")),
        DispatcherSignature(g, x->name, x->argc, ExactPrefix(g, x, "direct_")), CallFn(g, x->name, x->argc, ExactPrefix(g, x, "msg_")));
}
