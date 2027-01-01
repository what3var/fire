/* native/forge/gen/overloads.c - overloading by parameter type - the generated code scores
 * the arguments like the VM (MethodsFor, OverloadChoice, OverloadScoreExpr, OverloadClassFunctions). The selectors of static, base and
 * constructor calls and the hints of the type checker: gen/selectors.c. */

/* (the scores: FIRE_OV_* of fire_rt.h - the VM and the type checker score alike) */
enum { FGOV_NoMatch = -1, FGOV_AnyScore = 80, FGOV_GenericScore = 160, FGOV_ObjectScore = 120, FGOV_InterfaceScore = 240, FGOV_ClassExact = 8000, FGOV_ClassStep = 8, FGOV_ExactKind = 8000,
    FGOV_IntToFloat = 7200, FGOV_IntToWord = 7600, FGOV_EnumToInt = 7680, FGOV_UndefinedScore = 8, FGOV_Loose = 4, FGOV_OfParam = 5 };

/* The implementations a call of `name` with `argc` arguments on an object of `rc` can reach */
/* (the list is made once per class, name and argc - the candidates do not change while the generator runs - and kept with them: the callers only read it) */
static FcList* MethodsFor(FgGen* g, const FcRtClass* rc, const char* name, int argc) {
    FgCands* set = fgCandidates(g->c, g->rtCands, rc, name, argc);
    FcList* l;
    int i;
    if (set->methodsFor) return set->methodsFor;
    l = (FcList*)fcAllocBeside(g->c, set, sizeof(FcList));   /* (kept with the candidates: it grows where it lives) */
    if (set->runtimeChoice) { for (i = 0; i < set->count; i++) fcListAdd(g->c, l, set->protos[i]); }
    else if (set->count > 0) fcListAdd(g->c, l, set->protos[0]);
    set->methodsFor = l;
    return l;
}
/* A method that is not generic takes no type arguments: the ones a call named are dropped (like the VM). */
static const char* ClearCallTArgs(const FcProto* proto) { return proto->typeParamCount == 0 ? "g_callTArgs = NULL; " : ""; }
static const char* OvdFn(FgGen* g, const char* name) { return fcFmt(g->c, "%sovd_%s", Px, Mangle(g, name)); }

/* The C++ expression of the score of the value `v` for a parameter with this descriptor (vmScore). */
static const char* GenericFitsTest(FgGen* g, const char* spec, FgOwner owner, bool generic, bool* usesOwnerOut);
static const char* OverloadKindScoreExpr(FgGen* g, const char* v, const char* descriptor, FgOwner owner, bool generic) {
    const char* orUndefined = fcFmt(g->c, "%s.kind == K_Undefined ? %d : %d", v, FGOV_UndefinedScore, FGOV_NoMatch);
#define FG_EXACT(test) fcFmt(g->c, "(%s ? %d : %s)", (test), FGOV_ExactKind, orUndefined)
    const char* name;
    if (!descriptor || !*descriptor) return fcFmt(g->c, "(%s.kind == K_Undefined ? %d : %d)", v, FGOV_UndefinedScore, FGOV_AnyScore);
    /* (a value of an enum - an Int with its enum in `reserved` - fits an `int` parameter below one of its enum, like the VM: SPEC 5.4.3) */
    if (streq0(descriptor, "k:int")) return fcFmt(g->c, "(%s.kind == K_Int ? (%s.reserved == 0 ? %d : %d) : %s)", v, v, FGOV_ExactKind, FGOV_EnumToInt, orUndefined);
    if (streq0(descriptor, "k:float")) return fcFmt(g->c, "(%s.kind == K_Float ? %d : %s.kind == K_Int ? %d : %s)", v, FGOV_ExactKind, v, FGOV_IntToFloat, orUndefined);
    if (streq0(descriptor, "k:bool")) return FG_EXACT(fcFmt(g->c, "%s.kind == K_Bool", v));
    if (streq0(descriptor, "k:char")) return FG_EXACT(fcFmt(g->c, "%s.kind == K_Char", v));
    if (streq0(descriptor, "k:string")) return FG_EXACT(fcFmt(g->c, "%s.kind == K_String", v));
    if (streq0(descriptor, "k:lambda")) return FG_EXACT(fcFmt(g->c, "%s.kind == K_Lambda", v));
    if (streq0(descriptor, "k:array")) return FG_EXACT(fcFmt(g->c, "(%s.kind == K_Array || %s.kind == K_Buffer)", v, v));
    /* (`class` takes an object, an array and a buffer - TYPING 2) */
    if (streq0(descriptor, "k:class")) return fcFmt(g->c, "(%s.kind == K_Class || %s.kind == K_Array || %s.kind == K_Buffer ? %d : %s)", v, v, v, FGOV_ObjectScore, orUndefined);
    if (streq0(descriptor, "k:word")) return fcFmt(g->c, "(%s.kind == K_Word ? %d : %s.kind == K_Int ? %d : %s)", v, FGOV_ExactKind, v, FGOV_IntToWord, orUndefined);
#undef FG_EXACT
    name = descriptor + 2;
    switch (descriptor[0]) {
        case 'c':
            fcSetAdd(g->ovClassNames, name);
            return fcFmt(g->c, "(%s.kind == K_Class ? %s(%s) : %s)", v, OvdFn(g, name), v, orUndefined);
        case 'e':   /* (an enum parameter: a value of exactly that enum) */
            fcSetAdd(g->isOfTypes, name);
            return fcFmt(g->c, "(%s.kind == K_Int && %s(%s) ? %d : %s)", v, IsOfFn(g, name), v, FGOV_ExactKind, orUndefined);
        case 'i': {
            const char* enumerable;
            fcSetAdd(g->isOfTypes, name);
            enumerable = fgIsEnumView(g, name) ? fcFmt(g->c, "%s.kind == K_Array || %s.kind == K_Buffer || %s.kind == K_String || ", v, v, v) : "";
            return fcFmt(g->c, "(%s%s(%s) ? %d : %s)", enumerable, IsOfFn(g, name), v, FGOV_InterfaceScore, orUndefined);
        }
        case 'g': {
            const char* testName;
            bool usesOwner = false;
            if (!*name) return fcFmt(g->c, "(%s.kind == K_Undefined ? %d : %d)", v, FGOV_UndefinedScore, FGOV_GenericScore);
            testName = GenericFitsTest(g, name, owner, generic, &usesOwner);
            return fcFmt(g->c, "(%s.kind == K_Undefined ? %d : %s(%s, %s) ? %d : %d)", v, FGOV_UndefinedScore, testName, v, usesOwner ? owner.obj : "NULL", FGOV_GenericScore, FGOV_NoMatch);
        }
    }
    return fcFmt(g->c, "(%s.kind == K_Undefined ? %d : %d)", v, FGOV_UndefinedScore, FGOV_AnyScore);
}

/* `ovg_N(v, own)`: the value fits the DeclaredType `spec` (a parameter of a type parameter, `g:...`; the type arguments of a parameter `List<int>`) */
static const char* GenericFitsTest(FgGen* g, const char* spec, FgOwner owner, bool generic, bool* usesOwnerOut) {
    FgSpec* parsed = FG_SPEC(spec);
    FcBuf fits = {0};
    const char* typeArg = NULL;
    const char* byTypeArg;
    const char* body;
    const char* testName;
    const char* fitsText;
    bool usesOwner = false;
    int a, i;
    if (parsed->altCount == 0) fcBufStr(&fits, "true");
    for (a = 0; a < parsed->altCount; a++) {
        if (a) fcBufStr(&fits, " || ");
        fcBufChar(&fits, '(');
        for (i = 0; i < parsed->alts[a].count; i++) { if (i) fcBufStr(&fits, " && "); fcBufStr(&fits, HoldsExpr(g, "ovc", parsed->alts[a].conds[i])); }
        fcBufChar(&fits, ')');
    }
    if (parsed->typeParamIndex >= 0) {
        int k = parsed->typeParamIndex;
        usesOwner = *parsed->typeParamClass && owner.obj;
        typeArg = *parsed->typeParamClass ? (usesOwner ? TArgOfExpr(g, parsed->typeParamClass, k, OwnerObj("own")) : NULL)
            : (generic ? fcFmt(g->c, "(g_callTArgs ? ((TArgs)g_callTArgs)[%d] : NULL)", k) : NULL);
    }
    byTypeArg = typeArg ? fcFmt(g->c, "const TArg* tga = %s; if (tga) return fitsTArg(&ovc, tga); ", typeArg) : "";
    fitsText = fcBufDone(g->c, &fits);
    body = fcFmt(g->c, "{ (void)own; %sreturn %s; }", byTypeArg, fitsText);
    {   /* (the type arguments of a parameter `List<int>`, `IShape<Dog>`: as the declaration checks them - ClassGuardCheck: invariant, an interface by
         * its declared variance, the raw form is no `List<int>`) */
        const FcRtClass* genericRc = NULL;
        const char* single = fgSpecSingleName(parsed);
        if (parsed->typeParamIndex < 0 && parsed->typeArgs && ((genericRc = DeclaredClass(g, spec)) != NULL || (single && fgIsInterfaceName(g, single)))) {
            const char* declaredName = genericRc ? genericRc->name : single;
            const char* variance = fgVarianceText(g, declaredName);
            FgDollarAround around;
            FcBuf fill = {0};
            bool anyKnown = false;
            int n = parsed->typeArgs->count;
            around.open = false; around.callTArgs = generic ? "((TArgs)g_callTArgs)" : NULL;
            around.owner = owner.obj ? OwnerObj("own") : fgNoOwner;
            fcBufStr(&fill, "");
            for (i = 0; i < n; i++) {
                const char* token = (const char*)parsed->typeArgs->items[i];
                const char* w = streq0(token, "any") ? "FIRE_TARG_ANY" : (around.open = token[0] != '$', TokenCExpr(g, token, DollarAround, &around).c);
                if (w) anyKnown = true;
                if (strchr(token, '@') && owner.obj) usesOwner = true;
                fcBufFmt(&fill, " tw_[%d] = %s; th_[%d] = %s;", i, OrNull(w), i, TArgOfExpr(g, declaredName, i, OwnerIn(g, "ovc")));
            }
            if (anyKnown)
                body = fcFmt(g->c, "{ (void)own; if (!(%s)) return false; if (ovc.kind == K_Class && leafAlive(ovc)) { const TArg* tw_[%d]; const TArg* th_[%d]; int ti_;%s "
                    "for (ti_ = 0; ti_ < %d; ti_++) if (tw_[ti_] != NULL && tw_[ti_] != th_[ti_] && !targFitsVar(tw_[ti_], th_[ti_], %d, %s[ti_], 0)) return false; } return true; }",
                    fitsText, n, n, fcBufDone(g->c, &fill), n, Modular ? 1 : 0, CString(g, variance ? variance : fcFmt(g->c, "%.*s", n, "================")));
        }
    }
    if (!(testName = (const char*)fcDictGet(g->ovGenericTests, body))) {
        fgPermIn(g);   /* (it lives for the whole generation: the selectors and the dispatchers of a build with modules are written between the chunks) */
        testName = fcFmt(g->c, "%sovg_%d", Px, fcDictCount(g->ovGenericTests));
        fcDictPut(g->ovGenericTests, fcStr(g->c, body), (void*)testName);
        fgPermOut(g);
    }
    *usesOwnerOut = usesOwner;
    return testName;
}
/* The score by the full type of the parameter (SPEC 5.4.3): the kind, then the test of its descriptor (`op`, the compiler's OverloadSigOf) - as the
 * VM's vmScoreFull. */
/* a signature text with the plain names of its classes ("Geo.List<Geo.Dog>" -> "List<Dog>"): what the element type of an array displays */
static const char* fgPlainSig(FcCtx* c, const char* text) {
    FcBuf b = {0};
    const char* s = text;
    fcBufStr(&b, "");
    while (*s) {
        if ((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || *s == '_') {
            const char* e = s;
            const char* last = s;
            while ((*e >= 'a' && *e <= 'z') || (*e >= 'A' && *e <= 'Z') || (*e >= '0' && *e <= '9') || *e == '_' || (*e == '.' && e[1] != '.' && e[1])) { if (*e == '.') last = e + 1; e++; }
            fcBufStr(&b, fcStrN(c, last, (size_t)(e - last)));
            s = e;
        } else fcBufChar(&b, *s++);
    }
    return fcBufDone(c, &b);
}
static const char* fgLamTypesText(FgGen* g, const char* text, void (*tparam)(void* ctx, const char* alt, FcBuf* out), void* ctx);
static const char* OverloadScoreExpr(FgGen* g, const char* v, const char* descriptor, const char* op, FgOwner owner, bool generic) {
    const char* base = OverloadKindScoreExpr(g, v, descriptor, owner, generic);
    if (!descriptor || !*descriptor) return base;
    if (streq0(descriptor, "k:array")) {
        if (!*op) return fcFmt(g->c, "(%s.kind == K_Undefined ? %d : ovAnyArrayScore(%s))", v, FGOV_UndefinedScore, v);
        if (op[0] == 'X') return fcFmt(g->c, "(%s.kind == K_Undefined ? %d : ovUntypedArrayScore(%s))", v, FGOV_UndefinedScore, v);
        if (op[0] == 'G') return fcFmt(g->c, "ovMinus(%s, %d)", base, FGOV_OfParam);
        if (op[0] == 'A') {
            const char* type = op + 1;
            size_t n = strlen(type);
            int rank = 0;
            const char* elem;
            while (n >= 2 && type[n - 1] == ']' && type[n - 2] == '[') { n -= 2; rank++; }
            elem = fcStrN(g->c, type, n);
            if (fcStartsWith(elem, "frozen ") && strchr(elem, ':') && !strchr(elem, '<')) {
                const char* colon = strchr(elem, ':');
                return fcFmt(g->c, "(%s.kind == K_Undefined ? %d : ovArrayScoreU(%s, %s, %s, %d, NULL, %s))", v, FGOV_UndefinedScore, v, CString(g, fcStrN(g->c, elem, (size_t)(colon - elem))),
                    CString(g, rank > 1 ? fcStrN(g->c, type, strlen(type) - 2) : fcStrN(g->c, elem, (size_t)(colon - elem))), rank, UnitC(g, UnitId(g, DemandUnit(g, colon + 1))));
            }
            if ((fcStartsWith(elem, "int") || fcStartsWith(elem, "float")) && strchr(elem, ':') && !strchr(elem, '<')) {   /* (an array of numbers with a unit: the unit apart, as the VM's vmOvArray) */
                const char* colon = strchr(elem, ':');
                const char* kind = fcStrN(g->c, elem, (size_t)(colon - elem));
                return fcFmt(g->c, "(%s.kind == K_Undefined ? %d : ovArrayScoreU(%s, %s, %s, %d, NULL, %s))", v, FGOV_UndefinedScore, v, CString(g, kind), CString(g, rank > 1 ? fcStrN(g->c, type, strlen(type) - 2) : kind), rank,
                    UnitC(g, UnitId(g, DemandUnit(g, colon + 1))));
            }
            if (elem[0] == '(' || strchr(elem, '<') || fcStartsWith(elem, "generic ") || streq0(elem, "class"))   /* (a lambda type, a class with type arguments, `class`: by the element type the array carries) */
                return fcFmt(g->c, "(%s.kind == K_Undefined ? %d : ovArrayScore(%s, %s, %s, %d, NULL))", v, FGOV_UndefinedScore, v, CString(g, elem), CString(g, fgPlainSig(g->c, elem)), rank);
            return fcFmt(g->c, "(%s.kind == K_Undefined ? %d : ovArrayScore(%s, %s, %s, %d, %s))", v, FGOV_UndefinedScore, v, CString(g, elem), CString(g, fcPlainName(g->c, elem)), rank,
                ArrayElemIsOfFn(g, elem));
        }
        return base;
    }
    if (streq0(descriptor, "k:lambda")) {
        const char* text = op[0] == 'L' ? strchr(op, '|') : NULL;
        if (op[0] != 'L') return base;
        /* (with the full signature of the lambda type; one that names a type parameter is ranked by the number of parameters, as in the VM) */
        if (text && !strstr(text + 1, "t:$"))
            return fcFmt(g->c, "(%s.kind == K_Undefined ? %d : ovLambdaSigScore(%s, %d, %s, NULL, NULL, NULL, NULL))", v, FGOV_UndefinedScore, v, atoi(op + 1), CString(g, fgLamTypesText(g, text + 1, NULL, NULL)));
        return fcFmt(g->c, "(%s.kind == K_Undefined ? %d : ovLambdaScore(%s, %d))", v, FGOV_UndefinedScore, v, atoi(op + 1));
    }
    if (streq0(descriptor, "k:int") || streq0(descriptor, "k:float")) {
        const char* unit;
        if (op[0] != 'U') return fcFmt(g->c, "ovWithUnit(%s, %s, 0, 0)", base, v);
        unit = fgTrimStart(op + 1, '#');
        if (streq0(unit, "any")) return fcFmt(g->c, "ovWithUnit(%s, %s, 3, 0)", base, v);
        return fcFmt(g->c, "ovWithUnit(%s, %s, %d, %s)", base, v, fcStartsWith(unit, "any ") ? 2 : 1, UnitC(g, UnitId(g, DemandUnit(g, unit))));
    }
    if (descriptor[0] == 'c' || descriptor[0] == 'i') {
        if (op[0] == 'N') return fcFmt(g->c, "ovMinus(%s, %d)", base, FGOV_Loose);
        if (op[0] == 'D' || op[0] == 'P') {
            bool usesOwner = false;
            const char* testName = GenericFitsTest(g, op + 1, owner, generic, &usesOwner);
            const char* fits = fcFmt(g->c, "(%s.kind == K_Class && !%s(%s, %s) ? %d : %s)", v, testName, v, usesOwner ? owner.obj : "NULL", FGOV_NoMatch, base);
            return op[0] == 'P' ? fcFmt(g->c, "ovMinus(%s, %d)", fits, FGOV_OfParam) : fits;
        }
    }
    return base;
}

/* The text of CheckLambdaTypes as the generated code checks it (lambdaSigFits has no classes to ask there): a declared class `c:X` of a parameter also
 * takes the classes X derives from - what the lambda's parameter may be. The full types (`\x07...`) and the result (`\x08...`: the lambda lists the
 * classes its result derives from, fgLamResultDesc) stay as they are. `tparam`: called for a parameter of a type parameter (`t:...`), NULL: kept. */
static const char* fgLamResultDesc(FgGen* g, const char* d) {
    FcBuf b = {0};
    const FcRtClass* r;
    const char* name = d && d[0] == '&' ? d + 1 : d;   /* (a `ref` parameter: "&c:Dog", with the classes it derives from as well) */
    if (!d || name[0] != 'c' || name[1] != ':') return d ? d : "";
    fcBufStr(&b, d);
    for (r = fgClassOf(g, name + 2); r && (r = r->base) != NULL; ) fcBufFmt(&b, ",c:%s", r->name);
    return fcBufDone(g->c, &b);
}
/* The unit in the full type of a lambda's result or parameter ("float:m"): it belongs to the units of the program - the run time looks it up there by its text (lamUnitId) */
static void fgLamUnit(FgGen* g, const char* sig) {
    const char* unit;
    if (sig == NULL) return;
    if (*sig == '\x07') sig++;
    if (fcStartsWith(sig, "ref ")) sig += 4;
    if (!(fcStartsWith(sig, "int:") || fcStartsWith(sig, "float:")) || strchr(sig, '[')) return;
    unit = strchr(sig, ':') + 1;
    if (fcStartsWith(unit, "any ")) unit += 4;
    if (!streq0(unit, "any")) UnitId(g, fcUParse(g->c, unit));
}
static const char* fgLamTypesText(FgGen* g, const char* text, void (*tparam)(void* ctx, const char* alt, FcBuf* out), void* ctx) {
    FcBuf b = {0};
    const char* s = text;
    fcBufStr(&b, "");
    while (*s && *s != '\x08') {
        const char* end = s;
        const char* sig;
        const char* a;
        while (*end && *end != ';' && *end != '\x08') end++;
        sig = (const char*)memchr(s, '\x07', (size_t)(end - s));
        if (!sig) sig = end;
        for (a = s; a < sig; ) {
            const char* sep = (const char*)memchr(a, ',', (size_t)(sig - a));
            const char* ae = sep ? sep : sig;
            const char* alt = fcStrN(g->c, a, (size_t)(ae - a));
            const FcRtClass* r;
            if (a != s) fcBufChar(&b, ',');
            if (alt[0] == '&' && alt[1] == 't') { fcBufChar(&b, '&'); alt++; }
            if (alt[0] == 't' && alt[1] == ':' && tparam) tparam(ctx, alt, &b);
            else {
                fcBufStr(&b, alt);
                if (alt[0] == 'c' && alt[1] == ':') for (r = fgClassOf(g, alt + 2); r && (r = r->base) != NULL; ) fcBufFmt(&b, ",c:%s", r->name);
            }
            a = sep ? sep + 1 : sig;
        }
        fcBufStr(&b, fcStrN(g->c, sig, (size_t)(end - sig)));
        if (sig < end) fgLamUnit(g, fcStrN(g->c, sig, (size_t)(end - sig)));
        if (*end == ';') { fcBufChar(&b, ';'); end++; }
        s = end;
    }
    fcBufStr(&b, s);
    if (*s) fgLamUnit(g, strchr(s, '\x07'));
    return fcBufDone(g->c, &b);
}

/* The statements that pick a candidate by the scores of the arguments `a0` ... and run `call(index)` (a statement that returns). */
static bool fgLambdaSigsDiffer(const FcProto* p, const FcProto* q, int i, int j) {
    return streq0(fcOverloadTypeAt(p, i), "k:lambda") && streq0(fcOverloadTypeAt(q, j), "k:lambda") && *fcOverloadSigAt(p, i) && *fcOverloadSigAt(q, j)
        && !fcSameSigKey(fcOverloadSigAt(p, i), fcOverloadSigAt(q, j));
}
/* the score of an argument for a `ref` parameter ("&k:int"): `a` as it was passed (its address carries the type of the variable), `v` what the variable holds */
static const char* fgRefScoreExpr(FgGen* g, const char* a, const char* v, const FcProto* p, int i, FgOwner owner) {
    const char* d = fcOverloadTypeAt(p, i) + 1;
    return fcFmt(g->c, "(isPtr(%s) ? ovRefScore(%s, %s, %s, %s) : %d)", a, a, CString(g, d), CString(g, fcSigKeyOnly(g->c, fcOverloadSigAt(p, i))),
        OverloadScoreExpr(g, v, d, fcOverloadOpAt(p, i), owner, p->typeParamCount > 0), FGOV_NoMatch);
}
/* maps: named arguments - per candidate the parameter of each argument, NULL: the names do not fit it; maps NULL: argument i goes to parameter i */
#define OV_AT(c, i) (maps ? maps[c][i] : (i))
#define OV_ARGS(c, i) (maps ? maps[c] != NULL && (i) < argc : (i) < argc && (i) < candidates[c]->paramCount)
static const char* OverloadChoice(FgGen* g, FcProto** candidates, int count, int argc, FgOwner owner, const char* (*call)(void* ctx, int c), void* ctx, const char* indent,
    const char* (*argValue)(void* ctx, int i), const char* name, int** maps) {
    FcBuf sb = {0};
    int c, c2, i, fallback = 0;
    bool typedArrays = false, lambdaPairs = false, refs = false;
    for (c = 0; c < count; c++) {
        for (i = 0; OV_ARGS(c, i); i++) {
            if (fcOverloadOpAt(candidates[c], OV_AT(c, i))[0] == 'A') typedArrays = true;
            if (fcOverloadTypeAt(candidates[c], OV_AT(c, i))[0] == '&') refs = true;
            for (c2 = c + 1; c2 < count; c2++) if (OV_ARGS(c2, i) && fgLambdaSigsDiffer(candidates[c], candidates[c2], OV_AT(c, i), OV_AT(c2, i))) lambdaPairs = true;
        }
    }
    fcBufFmt(&sb, "%sint ovN = g_explicitTArgs; g_explicitTArgs = 0; (void)ovN;\n", indent);
    fcBufFmt(&sb, "%sint64_t ovBest = INT64_MIN; int ovWin = -1;%s%s\n", indent, typedArrays ? " int ovU = 0;" : "", lambdaPairs ? " int ovTie = -1;" : "");
    for (c = 0; c < count; c++) {
        FcProto* proto = candidates[c];
        const char* typeCondition;
        if (maps && !maps[c]) continue;
        typeCondition = proto->typeParamCount == 0 ? "ovN == 0" : fcFmt(g->c, "ovN == 0 || ovN == %d", proto->typeParamCount);
        fcBufFmt(&sb, "%sdo { if (!(%s)) break; int64_t t = 0; int s; (void)s;", indent, typeCondition);
        for (i = 0; OV_ARGS(c, i); i++)
            fcBufFmt(&sb, " s = %s; if (s < 0) %s t += s;", fcOverloadTypeAt(proto, OV_AT(c, i))[0] == '&'
                ? fgRefScoreExpr(g, fcFmt(g->c, "a%d", i), argValue ? argValue(ctx, i) : fcFmt(g->c, "derefArg(a%d)", i), proto, OV_AT(c, i), owner)
                : OverloadScoreExpr(g, argValue ? argValue(ctx, i) : fcFmt(g->c, "a%d", i), fcOverloadTypeAt(proto, OV_AT(c, i)), fcOverloadOpAt(proto, OV_AT(c, i)), owner, proto->typeParamCount > 0), typedArrays ? "{ if (s == FIRE_OV_UNTYPED) ovU = 1; break; }" : "break;");
        if (lambdaPairs) fcBufFmt(&sb, " if (t > ovBest) { ovBest = t; ovWin = %d; ovTie = -1; } else if (t == ovBest) ovTie = %d; } while (0);\n", c, c);
        else fcBufFmt(&sb, " if (t > ovBest) { ovBest = t; ovWin = %d; } } while (0);\n", c);
    }
    /* (no overload takes the call, and one refused an array without an element type: the exception asks for the cast - SPEC 5.4.3, like the VM) */
    if (typedArrays) fcBufFmt(&sb, "%sif (ovWin < 0 && ovU) { ovUntypedArrayError(%s); return Undef(); }\n", indent, CString(g, name));
    if (refs) {
        bool any = false;   /* (no overload fits: the first whose `ref` parameters have the types of the variables says what does not - as vmSelect) */
        fcBufFmt(&sb, "%sif (ovWin < 0) {\n", indent);
        for (c = 0; c < count; c++) {
            if (maps && !maps[c]) continue;
            fcBufFmt(&sb, "%s    %sif (%s", indent, any ? "else " : "", candidates[c]->typeParamCount == 0 ? "ovN == 0" : fcFmt(g->c, "(ovN == 0 || ovN == %d)", candidates[c]->typeParamCount));
            for (i = 0; OV_ARGS(c, i); i++)
                if (fcOverloadTypeAt(candidates[c], OV_AT(c, i))[0] == '&')
                    fcBufFmt(&sb, " && ovRefMay(a%d, %s, %s)", i, CString(g, fcOverloadTypeAt(candidates[c], OV_AT(c, i)) + 1), CString(g, fcSigKeyOnly(g->c, fcOverloadSigAt(candidates[c], OV_AT(c, i)))));
            fcBufFmt(&sb, ") ovWin = %d;\n", c);
            any = true;
        }
        fcBufFmt(&sb, "%s    else { ovRefError(%s); return Undef(); }\n%s}\n", indent, CString(g, name), indent);
    }
    /* (two overloads that differ in the types of a lambda type take the lambda alike: the run time knows it by the number of its parameters) */
    if (lambdaPairs)
        for (c = 0; c < count; c++)
            for (c2 = c + 1; c2 < count; c2++)
                for (i = 0; OV_ARGS(c, i) && OV_ARGS(c2, i); i++)
                    if (fgLambdaSigsDiffer(candidates[c], candidates[c2], OV_AT(c, i), OV_AT(c2, i)))
                        fcBufFmt(&sb, "%sif (ovWin == %d && ovTie == %d && %s.kind == K_Lambda) { ovLambdaTieError(%s); return Undef(); }\n", indent, c, c2,
                            argValue ? argValue(ctx, i) : fcFmt(g->c, "a%d", i), CString(g, name));
    if (maps) for (c = count - 1; c >= 0; c--) if (maps[c]) fallback = c;   /* (nothing fits by its types: the first the names fit says what does not) */
    fcBufFmt(&sb, "%sswitch (ovWin) {\n", indent);
    for (c = 0; c < count; c++) if (c != fallback) fcBufFmt(&sb, "%s    case %d: %s%s\n", indent, c, ClearCallTArgs(candidates[c]), call(ctx, c));
    fcBufFmt(&sb, "%s    default: %s%s\n", indent, ClearCallTArgs(candidates[fallback]), call(ctx, fallback));
    fcBufFmt(&sb, "%s}\n", indent);
    return fcBufDone(g->c, &sb);
}

/* `ovd_Name(v)`: the score of an object for a parameter of class Name */
static const char* OverloadClassFunctions(FgGen* g, bool classScores) {
    FcBuf sb = {0};
    fcBufStr(&sb, "");
    FC_DICT_EACH(g->ovGenericTests, e) fcBufFmt(&sb, "FIRE_MAYBE_UNUSED static bool %s(Value ovc, Obj* own) %s\n", (const char*)e->value, (const char*)e->key);
    if (classScores) {
        FcList* names = fgSortedKeys(g->c, g->ovClassNames, true);
        int n, i;
        for (n = 0; n < names->count; n++) {
            const char* name = (const char*)names->items[n];
            FcBuf cases = {0};
            if (Modular) { fcBufStr(&sb, ModClassScore(g, name)); continue; }
            fcBufFmt(&sb, "FIRE_MAYBE_UNUSED %sint ovd_%s(Value v) {\n", HelperStorage, Mangle(g, name));
            fcBufFmt(&sb, "    if (!leafAlive(v)) return %d;\n", FGOV_UndefinedScore);
            for (i = 0; i < g->classList->count; i++) {
                FgClassInfo* cls = (FgClassInfo*)g->classList->items[i];
                const FcRtClass* rc;
                int distance = 0;
                for (rc = cls->rc; rc; rc = rc->base, distance++)
                    if (streq0(rc->name, name)) { fcBufFmt(&cases, "case %d: return %d; ", cls->id, FGOV_ClassExact - FGOV_ClassStep * distance); break; }
            }
            if (cases.len == 0) fcBufFmt(&sb, "    return %d;\n", FGOV_NoMatch);
            else fcBufFmt(&sb, "    switch (objAt(v)->cls) { %sdefault: return %d; }\n", fcBufDone(g->c, &cases), FGOV_NoMatch);
            fcBufStr(&sb, "}\n");
        }
    }
    return fcBufDone(g->c, &sb);
}
