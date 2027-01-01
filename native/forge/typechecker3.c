/* native/forge/typechecker3.c - third part: conditional access, members, access modifiers, frozen objects, lambdas, joins, calls,
 * `new`, TC031 (included by typechecker2.c). */

typedef enum FcProof { PR_Proven, PR_Unprovable, PR_Absent } FcProof;
static bool HasMethodNamed(FcTC* t, const FcST* receiver, const char* name);
static FcClassDecl* ValueExtension(FcTC* t, const FcST* target);
static bool BuiltinValueMethod(const FcST* target, const char* name, int* min, int* max, int* gap);
static bool FullyKnown(FcTC* t, const FcST* receiver);
static bool InterfaceFullyKnown(FcTC* t, const FcST* receiver);
static bool IsKnownValueType(const FcST* t);
static bool ValueHasMember(FcTC* t, const FcST* target, const char* name);
static bool EnumHasMember(FcTC* t, const char* enumName, const char* name);
static const FcST* BuiltinCallType(FcTC* t, const FcST* target, const char* name, int argc);
static bool IsUniversalMember(const char* name) { return streq0(name, "TakeLocal") || streq0(name, "TakeUpwards") || streq0(name, "TakeGlobal") || streq0(name, "TakeTo"); }

static FcProof ProveMember(FcTC* t, const FcST* ty, const char* name) {
    switch (ty->kind) {
        case STK_Class:
            if (ty->cls) {
                if (FindMember(t, ty, name) != NULL || HasMethodNamed(t, ty, name) || IsUniversalMember(name)) return PR_Proven;
                if (!FullyKnown(t, ty) && !InterfaceFullyKnown(t, ty)) return PR_Unprovable;
                FC_DICT_EACH(t->classes, e) {
                    const char* k = (const char*)e->key;
                    if (!streq0(k, ty->cls) && DerivesFrom(t, k, ty->cls) && (FindMemberOf(t, k, name) != NULL || HasMethodNamed(t, stClassOf(TC_, k, NULL), name))) return PR_Unprovable;
                }
                return PR_Absent;
            }
            return PR_Unprovable;
        case STK_String: return fcBuiltinHas(FVK_String, false, name) ? PR_Proven : PR_Absent;
        case STK_Char: return fcBuiltinHas(FVK_Char, false, name) ? PR_Proven : PR_Absent;
        case STK_Int: case STK_Float: case STK_Bool: case STK_Word:
            return ty->kind == STK_Int && fcBuiltinHas(FVK_Int, false, name) ? PR_Proven : PR_Absent;
        case STK_Enum: return fcBuiltinHas(FVK_Int, true, name) ? PR_Proven : PR_Absent;
        case STK_Array: return fcBuiltinHas(FVK_Array, false, name) ? PR_Proven : fcBuiltinHas(FVK_Buffer, false, name) ? PR_Unprovable : PR_Absent;
        case STK_Lambda: return fcBuiltinHas(FVK_Lambda, false, name) ? PR_Proven : PR_Unprovable;
        default: return PR_Unprovable;
    }
}
static const FcST* InferConditionalAccess(FcTC* t, FcConditionalAccessExpr* access) {
    const FcST* target = Infer(t, access->target);
    const FcST* on = stIsDynamic(target) ? target : stWithNull(TC_, target, NUL_Defined);
    if (access->checkMember) {
        switch (ProveMember(t, target, access->member)) {
            case PR_Proven: fcSetAdd(t->rr->provenMembers, access); break;
            case PR_Absent:
                ReportError(t, TC_NeverMemberCode, TF(t, "'%s' has no member '%s'%s - '??.' would always skip it", S_(t, target), access->member, target->kind == STK_Class ? " (nor a class derived from it)" : ""), access->h.line);
                on = ST_DYNAMIC;
                break;
            default: on = ST_DYNAMIC; break;
        }
    }
    fcDictPut(&t->placeholderTypes, access->placeholder, (void*)on);
    return stWithNull(TC_, Infer(t, access->inner), NUL_MayBeUndefined);
}

static const char* StaticClassRef(FcTC* t, FcExpr* target);
static void CheckAccess(FcTC* t, const FcST* receiver, const char* name, FcMemberUse use, int argc, int line, bool isStatic, bool exact);
static void CheckInterfaceAccessor(FcTC* t, const FcST* receiver, const char* name, FcMemberUse use, int line);
static void CheckFrozenWrite(FcTC* t, const FcST* target, const char* name, FcExpr* receiver, int line);
static void CheckReadonlyWrite(FcTC* t, const FcST* target, const char* name, FcExpr* receiver, int line);
static const char* InterfaceMissingText(FcTC* t, const FcST* receiver, const char* name, const char* what) {
    return TF(t, "'%s' has no %s '%s' (an interface type reaches only what the interface and the ones it extends declare - cast to the class to use others: 'x!ClassName')", S_(t, receiver), what, name);
}

/* The root of `E.I` that the resolver read as the type E although a variable or member E of that type is in scope (the rule of "Color Color",
 * SPEC 4.1.1): no value is read - the access is static, as for a type name */
static bool IsColorColorRoot(FcTC* t, FcExpr* e) {
    return e->kind == EK_IdentifierExpr && t->rr != NULL && t->rr->colorColor != NULL && fcDictHas(t->rr->colorColor, e);
}

/* ---- method references (SPEC 4.2.2): a method named without a call - `obj.M`, `Class.M`, `base.M`, a bare `M` in its class - used as a value ---- */
static FcTypeRef* ContextParamType(FcTC* t, const FcST* type);
static const FcST* ResultOf(FcTC* t, FcMethodDecl* method, FcDict* map);
static void Bind(FcTC* t, const FcTypeRef* type, int arrayRanks, const FcST* arg, FcDict* map, FcDict* open);
static void BindArg(FcTC* t, const FcTypeRef* type, int arrayRanks, const FcST* arg, FcDict* map, FcDict* open);
/* how a reference reaches its method: through an object, the class name, `base`, or a bare name in the class (an instance or a static method) */
typedef enum FcMethodRefHow { MR_Object, MR_Class, MR_Base, MR_ImplicitThis, MR_ImplicitStatic } FcMethodRefHow;
/* the same parameter type for the choice of an overload: the kind, the class, the element (not the unit, the width or undefined) */
static bool SameParamType(const FcST* a, const FcST* b) {
    if (a == b) return true;
    if (a == NULL || b == NULL || a->kind != b->kind) return false;
    if (a->kind == STK_Dynamic) return a->typeParam == NULL && b->typeParam == NULL;
    if ((a->kind == STK_Class || a->kind == STK_Enum) && !streq0(a->cls, b->cls)) return false;
    if (a->kind == STK_Array) return a->frozen == b->frozen && SameParamType(a->element, b->element);
    if (a->kind == STK_Lambda) {
        int i;
        if (a->paramCount != b->paramCount || a->refs != b->refs) return false;
        if (a->params && b->params) for (i = 0; i < a->params->count && i < b->params->count; i++) if (!SameParamType((const FcST*)a->params->items[i], (const FcST*)b->params->items[i])) return false;
    }
    return true;
}
/* The key of a parameter type in the origin of a reference (what two references compare by): fully qualified (`Geo.Point` written as `Point` in
 * its namespace is the same type), "" for a type that takes every value (untyped, `any`, a type parameter of the method) */
static const char* MethodRefTypeKey(FcTC* t, const FcST* s) {
    if (s == NULL) return "";
    switch (s->kind) {
        case STK_Int: return "int";
        case STK_Float: return "float";
        case STK_Bool: return "bool";
        case STK_Char: return "char";
        case STK_String: return "string";
        case STK_Word: return "word";
        case STK_Lambda: return "lambda";
        case STK_Object: return "class";
        case STK_Array: return TF(t, "%s%s[]", s->frozen ? "frozen " : "", MethodRefTypeKey(t, s->element));
        case STK_Class: case STK_Enum: return s->cls ? s->cls : "";
        default: return "";
    }
}
static const char* MethodRefParamKey(FcTC* t, FcMethodDecl* method, FcLambdaParam* p, FcDict* map) {
    if (p->byRef) { FcLambdaParam value = *p; value.byRef = false; return TF(t, "ref %s", MethodRefParamKey(t, method, &value, map)); }
    if (p->type == NULL || fcTrIsInferred(p->type)) return "";
    if (fcHasTypeParamNamed(method->typeParams, p->type->baseName) && p->type->typeArgs == NULL) return p->arrayRanks->count > 0 || p->type->arrayRank > 0 ? "[]" : "";
    return MethodRefTypeKey(t, Declared(t, p->type, p->arrayRanks->count, map));
}
/* The signature part of the origin of a reference: two references to one method compare equal (with the same target) */
static const char* MethodRefKey(FcTC* t, FcMethodDecl* method, FcDict* map) {
    FcBuf b = {0};
    int i;
    fcBufStr(&b, method->name);
    if (method->typeParams && method->typeParams->count > 0) fcBufFmt(&b, "<%d>", method->typeParams->count);
    fcBufChar(&b, '(');
    for (i = 0; i < method->params->count; i++) {
        if (i) fcBufChar(&b, ',');
        {
            const char* key = MethodRefParamKey(t, method, (FcLambdaParam*)method->params->items[i], map);
            fcBufStr(&b, *key ? key : "any");   /* (`M(x)` is not `M()`) */
        }
    }
    fcBufChar(&b, ')');
    return fcBufDone(TC_, &b);
}
/* `a` overrides `b` (or the reverse) for the origin: as many parameters, the same fully qualified types - or one of them takes every value (5.4.3) */
static bool SameMethodRefKeys(FcTC* t, FcMethodDecl* a, FcDict* amap, FcMethodDecl* b, FcDict* bmap) {
    int i;
    if (a->isStatic != b->isStatic || a->params->count != b->params->count) return false;
    if ((a->typeParams ? a->typeParams->count : 0) != (b->typeParams ? b->typeParams->count : 0)) return false;
    for (i = 0; i < a->params->count; i++) {
        const char* x = MethodRefParamKey(t, a, (FcLambdaParam*)a->params->items[i], amap);
        const char* y = MethodRefParamKey(t, b, (FcLambdaParam*)b->params->items[i], bmap);
        if (!(streq0(x, y) || !*x || !*y)) return false;
    }
    return true;
}
static int MethodRefChainIndex(FcList* chain, FcMethodDecl* method) {
    int i, k;
    for (i = 0; i < chain->count; i++) {
        FcClassDecl* d = (FcClassDecl*)((FcChainEntry*)chain->items[i])->decl;
        for (k = 0; k < d->members->count; k++) if (d->members->items[k] == (void*)method) return i;
    }
    return -1;
}
static const char* MethodRefClassKey(FcTC* t, void* decl) {
    FC_DICT_EACH(t->classes, e) if (e->value == decl) return (const char*)e->key;
    return NULL;
}
/* the methods `name` of a class (or the signatures of an interface, as methods) */
static FcList* MethodRefNamed(FcTC* t, void* decl, bool isInterface, const char* name) {
    FcList* out = fcListNew(TC_);
    int k;
    if (isInterface) {
        FcInterfaceDecl* d = (FcInterfaceDecl*)decl;
        for (k = 0; k < d->methods->count; k++) if (streq0(((FcInterfaceMethodSig*)d->methods->items[k])->name, name)) fcListAdd(TC_, out, fcSigMethod(t, (FcInterfaceMethodSig*)d->methods->items[k]));
    } else {
        FcClassDecl* d = (FcClassDecl*)decl;
        for (k = 0; k < d->members->count; k++) {
            FcStmt* s = (FcStmt*)d->members->items[k];
            if (s->kind == SK_MethodDecl && streq0(((FcMethodDecl*)s)->name, name)) fcListAdd(TC_, out, s);
        }
    }
    return out;
}
/* the interfaces of `list` (InterfaceChain entries) not yet in `out` */
static void MethodRefAddInterfaces(FcTC* t, FcList* out, FcDict* seen, FcList* list) {
    int i;
    for (i = 0; i < list->count; i++) {
        FcChainEntry* e = (FcChainEntry*)list->items[i];
        if (fcSetAdd(seen, ((FcInterfaceDecl*)e->decl)->name)) fcListAdd(TC_, out, e);
    }
}
/* a word and another number: neither becomes the other without a cast (as for a variable, TC001) */
static bool WordCrosses(const FcST* from, const FcST* to) {
    return (from->kind == STK_Word) != (to->kind == STK_Word) && (from->kind == STK_Word || stIsNumber(from) || from->kind == STK_Char) && (to->kind == STK_Word || stIsNumber(to) || to->kind == STK_Char);
}
/* `name` names a method of `target` and no field or property: a method reference - the overload is the one the target type (`expected`) chooses.
 * The result is the type of the reference; the reference itself goes to the compiler (rr->methodRefs, by `site`). `targetExpr`: the object or
 * class written before the name (NULL: a bare name). `builtin`: the declaration of a method built into the kind of the value (BuiltinRefMethod; NULL: a
 * declared method). */
static const FcST* InferMethodRef(FcTC* t, FcExpr* site, const char* name, FcExpr* targetExpr, int line, const FcST* target, FcMethodRefHow how, const FcST* expected, FcMethodDecl* builtin) {
    bool staticOnly = how == MR_Class || how == MR_ImplicitStatic;
    const char* text = staticOnly ? TF(t, "%s.%s", PlainName(t, target->cls), name) : how == MR_Base ? TF(t, "base.%s", name) : how == MR_ImplicitThis ? name
        : TF(t, "%s.%s", target->cls == NULL || target->cls[0] != '$' ? S_(t, target) : streq0(target->cls, "$array") ? S_(t, stArrayOf(TC_, (const FcST*)target->args->items[0])) : target->cls + 1, name);
    FcList* chain = builtin ? fcListNew(TC_) : Chain(t, target);
    FcList* cands;
    FcCand* best = NULL;
    FcDict* bestMap = NULL;
    FcMethodRef* ref;
    FcMethodDecl* root;
    FcDict* rootMap;
    const char* declKey = NULL;
    bool anyStatic = false, anyInstance = false, genericFailed = false, isStatic;
    const char* lastWhy = NULL;   /* (why the last overload considered does not fit - the message of a single one) */
    int i, k, n, bestRank = 1 << 20, bestCount = 0, considered = 0, declIndex;
    for (i = 0; i < chain->count; i++) {
        FcClassDecl* d = (FcClassDecl*)((FcChainEntry*)chain->items[i])->decl;
        for (k = 0; k < d->members->count; k++) {
            FcStmt* s = (FcStmt*)d->members->items[k];
            if (s->kind != SK_MethodDecl || !streq0(((FcMethodDecl*)s)->name, name)) continue;
            if (((FcMethodDecl*)s)->isStatic) anyStatic = true; else anyInstance = true;
        }
    }
    if (!anyStatic && !anyInstance) anyInstance = true;   /* (a method of an interface) */
    if (staticOnly && !anyStatic) {
        ReportError(t, TC_MethodRefCode, TF(t, "'%s' is an instance method: a reference to it needs the object it is called on ('obj.%s') - an instance method without an object cannot be used as a value", text, name), line);
        return ST_DYNAMIC;
    }
    if (expected == NULL || expected->kind != STK_Lambda || expected->paramCount < 0 || expected->selector) {
        ReportError(t, TC_MethodRefCode, TF(t, "'%s' is a method: used as a value it needs a lambda type to go to (a variable, a field, a parameter or a return value declared e.g. 'int lambda<int>'), which chooses the overload - call it with '%s(...)'", text, name), line);
        return ST_DYNAMIC;
    }
    t->methodRefTried = true;
    n = expected->paramCount;
    /* (FindMethods: the methods `name` a call with n arguments reaches - also those whose further parameters have default values, which the reference
     * fills with them) */
    if (builtin) {
        FcCand* only = (FcCand*)fcAlloc(TC_, sizeof *only);
        only->method = builtin; only->map = NULL;
        cands = fcListNew(TC_);
        fcListAdd(TC_, cands, only);
    } else cands = FindMethods(t, target, name, n);
    for (i = 0; i < cands->count; i++) {
        FcCand* cand = (FcCand*)cands->items[i];
        FcMethodDecl* md = cand->method;
        FcDict* map = cand->map;
        bool fits = true, same = true, generic = md->typeParams && md->typeParams->count > 0;
        const FcST* ret;
        int rank;
        if (builtin && md->params->count != n) continue;
        if (staticOnly && !md->isStatic) continue;
        if (how == MR_Base && md->isStatic) continue;
        {   /* (an override that spells a parameter type differently - `Point` in its namespace, `Geo.Point` outside - is no other overload) */
            bool shadowed = false;
            for (k = 0; k < i && !shadowed; k++) {
                FcCand* before = (FcCand*)cands->items[k];
                if (before->method->params->count != md->params->count) continue;
                if (SameMethodRefKeys(t, before->method, before->map, md, cand->map)) {
                    int j;
                    shadowed = true;
                    for (j = 0; j < md->params->count && shadowed; j++)
                        if (!streq0(MethodRefParamKey(t, before->method, (FcLambdaParam*)before->method->params->items[j], before->map), MethodRefParamKey(t, md, (FcLambdaParam*)md->params->items[j], cand->map))) shadowed = false;
                }
            }
            if (shadowed) continue;
        }
        considered++;
        if (generic) {   /* (its type parameters come from the target type, as a call's from its arguments) */
            FcDict* open = fcDictNew(TC_, FC_KEY_STR);
            map = map ? fcDictCopy(TC_, map) : fcDictNew(TC_, FC_KEY_STR);
            for (k = 0; k < md->typeParams->count; k++) { const char* tp = ((FcTypeParam*)md->typeParams->items[k])->name; fcSetAdd(open, tp); fcDictRemove(map, tp); }
            for (k = 0; k < n; k++) {
                FcLambdaParam* p = (FcLambdaParam*)md->params->items[k];
                const FcST* want = expected->params && k < expected->params->count ? (const FcST*)expected->params->items[k] : ST_DYNAMIC;
                Bind(t, p->type, p->arrayRanks->count, want, map, open);
            }
            if (md->returnType && expected->ret && expected->ret->kind != STK_Undefined && !stIsDynamic(expected->ret)) Bind(t, md->returnType, 0, expected->ret, map, open);
            for (k = 0; k < md->typeParams->count; k++) if (!fcDictHas(map, ((FcTypeParam*)md->typeParams->items[k])->name)) fits = false;
            if (!fits) { genericFailed = true; continue; }
        }
        for (k = 0; k < n; k++) {
            FcLambdaParam* p = (FcLambdaParam*)md->params->items[k];
            const FcST* want = expected->params && k < expected->params->count ? (const FcST*)expected->params->items[k] : ST_DYNAMIC;
            const FcST* have = DeclaredOrDynamic(t, p->type, p->arrayRanks->count, map);
            const char* why = NULL;
            bool wantRef = k < 32 && ((expected->refs >> k) & 1u) != 0;
            if (wantRef || p->byRef) {
                if (fits && wantRef != p->byRef) {
                    fits = false;
                    lastWhy = TF(t, "its parameter '%s' is '%s%s', the target's '%s%s' - 'ref' stands on both sides or on none", p->name, p->byRef ? "ref " : "", S_(t, have), wantRef ? "ref " : "", S_(t, want));
                } else if (fits && !LambdaRefFits(t, want, have, 0, &why)) {
                    fits = false;
                    lastWhy = TF(t, "its parameter '%s' is 'ref %s', the target's 'ref %s'%s - a 'ref' parameter has the same type on both sides: the method reads and writes the variable",
                        p->name, S_(t, have), S_(t, want), why ? TF(t, " (%s)", why) : "");
                }
            } else if (fits && expected->params && k < expected->params->count && (WordCrosses(want, have) || !LambdaParamTakes(t, want, have, REL_VALUE, 0, &why))) {
                fits = false;
                lastWhy = TF(t, "its parameter '%s' is '%s', the target's '%s'%s - a method used as a lambda takes at least what the lambda is called with (lambda types are '<in P..., out R>')",
                    p->name, S_(t, have), S_(t, want), why ? TF(t, " (%s)", why) : "");
            }
            if (!SameParamType(want, have)) same = false;
        }
        if (!fits) continue;
        ret = ResultOf(t, md, map);
        if (expected->ret && expected->ret->kind != STK_Undefined && !stIsDynamic(expected->ret)) {
            const char* why = NULL;
            if (ret->kind == STK_Undefined) { lastWhy = "it gives nothing, the target a result"; continue; }   /* (a method that gives nothing does not fit a target with a result) */
            if (WordCrosses(ret, expected->ret) || !TypeFitsAt(t, ret, expected->ret, REL_VALUE, 0, &why)) {
                lastWhy = TF(t, "it gives '%s', the target '%s'%s - a method used as a lambda gives at most what the lambda type gives (lambda types are '<in P..., out R>')",
                    S_(t, ret), S_(t, expected->ret), why ? TF(t, " (%s)", why) : "");
                continue;
            }
            if (!SameParamType(stWithNull(TC_, ret, NUL_Unknown), stWithNull(TC_, expected->ret, NUL_Unknown))) same = false;
        }
        /* (the closest: the parameter types exactly the target's, then as many parameters as the target (no default filled in), then not generic) */
        rank = (same ? 0 : 4) + (md->params->count == n ? 0 : 2) + (generic ? 1 : 0);
        if (rank < bestRank) { bestRank = rank; best = cand; bestMap = map; bestCount = 1; }
        else if (rank == bestRank) bestCount++;
    }
    if (best == NULL || bestCount > 1) {
        if (best != NULL)
            ReportError(t, TC_MethodRefCode, TF(t, "'%s' is ambiguous for '%s': %d overloads fit - declare the target with the parameter types of the one that is meant", text, S_(t, expected), bestCount), line);
        else if (genericFailed)
            ReportError(t, TC_MethodRefCode, TF(t, "The type parameters of '%s' cannot be inferred from '%s': the target type must give each of them (through the parameter types or the result)", text, S_(t, expected)), line);
        else if (considered == 1 && lastWhy)
            ReportError(t, TC_MethodRefCode, TF(t, "'%s' does not fit '%s': %s", text, S_(t, expected), lastWhy), line);
        else
            ReportError(t, TC_MethodRefCode, TF(t, "No overload of '%s' fits '%s': the target type chooses the method a reference refers to (its parameters, their types and the result)", text, S_(t, expected)), line);
        return ST_DYNAMIC;
    }
    t->methodRefRank = bestRank;
    isStatic = best->method->isStatic;
    if (how == MR_Base) CheckAccess(t, target, name, MU_Call, n, line, false, true);
    else if (!builtin) CheckAccess(t, target, name, MU_Call, n, line, isStatic, false);
    declIndex = MethodRefChainIndex(chain, best->method);
    if (declIndex >= 0) declKey = MethodRefClassKey(t, ((FcChainEntry*)chain->items[declIndex])->decl);
    ref = (FcMethodRef*)fcAlloc(TC_, sizeof *ref);
    memset(ref, 0, sizeof *ref);
    ref->className = isStatic ? (declKey ? declKey : target->cls) : NULL;
    ref->name = name;
    ref->isStatic = isStatic;
    ref->isBase = how == MR_Base;
    ref->throughObject = isStatic && how == MR_Object;
    ref->target = targetExpr;
    ref->method = best->method;
    ref->builtin = builtin != NULL;
    ref->classTypeParams = declIndex >= 0 ? ((FcClassDecl*)((FcChainEntry*)chain->items[declIndex])->decl)->typeParams : NULL;
    ref->paramTypes = fcListNew(TC_);
    ref->refs = expected->refs;
    for (k = 0; k < n; k++) {
        FcLambdaParam* p = (FcLambdaParam*)best->method->params->items[k];
        const FcST* have = DeclaredOrDynamic(t, p->type, p->arrayRanks->count, bestMap);
        const FcST* want = expected->params && k < expected->params->count ? (const FcST*)expected->params->items[k] : ST_DYNAMIC;
        /* (the parameter of the reference is typed like the one of a lambda that goes to the target: its value is converted and checked as for `(int x)`) */
        if (p->byRef) { fcListAdd(TC_, ref->paramTypes, stIsDynamic(want) ? NULL : ContextParamType(t, want)); continue; }
        fcListAdd(TC_, ref->paramTypes, stIsDynamic(want) || stIsDynamic(have) ? NULL : ContextParamType(t, want));
    }
    if (best->method->typeParams && best->method->typeParams->count > 0) {
        ref->typeArgTexts = fcListNew(TC_);
        for (k = 0; k < best->method->typeParams->count; k++) {
            void* found;
            fcListAdd(TC_, ref->typeArgTexts, (void*)(fcDictTry(bestMap, ((FcTypeParam*)best->method->typeParams->items[k])->name, &found) ? TypeArgTextOfType(t, (const FcST*)found) : ""));
        }
    }
    /* the origin: an instance method by the declaration it overrides or implements first - up its base classes, then the interfaces they implement (an
     * override that spells its types differently, an implementation with loosely typed parameters of an interface's method, is the same method) -, a
     * static one and one through `base` (not virtual) by the class that declares it */
    root = best->method;
    rootMap = bestMap;
    if (!isStatic && how != MR_Base) {
        FcList* levels = fcListNew(TC_);   /* (FcChainEntry: decl = the FcList of the methods `name` there) */
        FcList* ifaces = fcListNew(TC_);
        FcDict* seenIface = fcDictNew(TC_, FC_KEY_STR);
        FcList* siblings = fcListNew(TC_);   /* (the methods `name` where the root is declared) */
        if (declIndex >= 0) siblings = MethodRefNamed(t, ((FcChainEntry*)chain->items[declIndex])->decl, false, name);
        else for (i = 0; i < cands->count; i++) fcListAdd(TC_, siblings, ((FcCand*)cands->items[i])->method);
        for (i = declIndex + 1; declIndex >= 0 && i < chain->count; i++) {
            FcChainEntry* e = (FcChainEntry*)chain->items[i];
            fcListAdd(TC_, levels, fcEntry(t, MethodRefNamed(t, e->decl, false, name), e->map, NULL));
        }
        if (chain->count == 0 && !builtin) MethodRefAddInterfaces(t, ifaces, seenIface, InterfaceChain(t, target));
        for (i = 0; i < chain->count; i++) {
            FcChainEntry* e = (FcChainEntry*)chain->items[i];
            FcClassDecl* d = (FcClassDecl*)e->decl;
            if (d->baseRefs)
                for (k = 0; k < d->baseRefs->count; k++) {
                    FcTypeRef* b = (FcTypeRef*)d->baseRefs->items[k];
                    const char* bn = NameOf(t, b);
                    if (IsInterface(t, bn)) MethodRefAddInterfaces(t, ifaces, seenIface, InterfaceChain(t, stClassOf(TC_, bn, fcMapArgs(t, b->typeArgs, e->map))));
                }
        }
        for (i = 0; i < ifaces->count; i++) {
            FcChainEntry* e = (FcChainEntry*)ifaces->items[i];
            fcListAdd(TC_, levels, fcEntry(t, MethodRefNamed(t, e->decl, true, name), e->map, NULL));
        }
        for (i = 0; i < levels->count; i++) {
            FcChainEntry* e = (FcChainEntry*)levels->items[i];
            FcList* named = (FcList*)e->decl;
            FcMethodDecl* found = NULL;
            const char* rootKey = MethodRefKey(t, root, rootMap);
            bool strict = false;
            int j, matching = 0;
            for (k = 0; k < named->count; k++) {   /* (the same types first, then one with an untyped parameter on either side) */
                FcMethodDecl* md = (FcMethodDecl*)named->items[k];
                if (!SameMethodRefKeys(t, root, rootMap, md, e->map)) continue;
                if (streq0(MethodRefKey(t, md, e->map), rootKey)) { found = md; strict = true; break; }
                if (found == NULL) found = md;
            }
            if (found == NULL) continue;
            /* (a looser declaration that several overloads where the root is declared override - `M(x)` above `M(int)` and `M(string)` - joins none of them) */
            if (!strict) for (j = 0; j < siblings->count; j++) if (SameMethodRefKeys(t, (FcMethodDecl*)siblings->items[j], rootMap, found, e->map)) matching++;
            if (!strict && matching > 1) continue;
            root = found;
            rootMap = e->map;
            siblings = named;
        }
    }
    ref->origin = isStatic ? TF(t, "%s.%s", declKey ? declKey : target->cls, MethodRefKey(t, root, rootMap))
        : how == MR_Base ? TF(t, "base %s.%s", declKey ? declKey : target->cls, MethodRefKey(t, root, rootMap)) : MethodRefKey(t, root, rootMap);
    if (n < best->method->params->count) ref->origin = TF(t, "%s/%d", ref->origin, n);   /* (with defaults filled in: another function than the whole method) */
    fcDictPut(t->rr->methodRefs, site, ref);
    if (!isStatic && how != MR_Base && target->kind == STK_Class && FirstRefParam(best->method->params) != NULL && IsActorClass(t, target->cls))
        ReportOnce(t, TC_RefAwayCode, TF(t, "'%s' is a method of an actor with the 'ref' parameter '%s': the lambda type does not say that a call runs in the actor's thread, and a variable of another thread cannot go there "
            "(an ArgumentException) - call the method itself with 'await'", text, FirstRefParam(best->method->params)->name), line, false);
    return expected;
}
/* A bare method name in its class (`OnClick`, `Twice` - a call `OnClick(...)` written without the parentheses): a reference to `this.OnClick` or to
 * the static `Class.Twice` (SPEC 4.2.2); NULL: the name is no method reference */
static const FcST* InferNameMethodRef(FcTC* t, FcIdentifierExpr* id) {
    const FcST* expected = t->methodRefFor == (FcExpr*)id ? t->methodRefTarget : NULL;
    FcResolvedRef* r;
    const FcST* target;
    FcMethodRefHow how;
    if (t->methodRefFor == (FcExpr*)id) t->methodRefFor = NULL;
    if (t->inSelector || t->treeTypes != NULL || (r = (FcResolvedRef*)fcDictGet(t->refs, id)) == NULL) return NULL;
    if (r->kind == RR_ImplicitThisMember && t->cls != NULL && !IsLocal(t, id->name)) { target = ThisClass(t); how = MR_ImplicitThis; }
    else if (r->kind == RR_StaticMember && r->className != NULL && !IsLocal(t, id->name)) { target = stClassOf(TC_, r->className, NULL); how = MR_ImplicitStatic; }
    else return NULL;
    fcDictRemove(t->rr->methodRefs, id);
    if (target->kind != STK_Class || target->cls == NULL || FindMember(t, target, id->name) != NULL || !HasMethodNamed(t, target, id->name)) return NULL;
    return InferMethodRef(t, (FcExpr*)id, id->name, NULL, id->h.line, target, how, expected, NULL);
}

/* A method built into the kind of a value (`n.ToString`, `n.ToChar`, `flags.HasFlag`, `bytes.Slice`) as the declaration a method reference goes to: with as
 * many parameters as the target type has (no names to choose by, so they are untyped), and the result a call has. NULL: it takes another number of arguments. */
static FcMethodDecl* BuiltinRefMethod(FcTC* t, const FcST* target, const char* name, int n) {
    FcMethodDecl* md;
    const FcST* result;
    int min, max, gap, i;
    if (!BuiltinValueMethod(target, name, &min, &max, &gap) || n < min || n > max || n == gap) return NULL;
    result = BuiltinCallType(t, target, name, n);
    if (result == NULL && streq0(name, "ToChar")) result = ST_CHAR;
    if (result == NULL && streq0(name, "ToByte")) result = ST_INT;
    md = (FcMethodDecl*)fcAlloc(TC_, sizeof *md);
    memset(md, 0, sizeof *md);
    md->h.kind = SK_MethodDecl; md->h.source = t->source;
    md->name = name;
    md->params = fcListNew(TC_);
    for (i = 0; i < n; i++) {
        FcLambdaParam* p = (FcLambdaParam*)fcAlloc(TC_, sizeof *p);
        memset(p, 0, sizeof *p);
        p->name = TF(t, "arg%d", i);
        p->arrayRanks = fcListNew(TC_);
        fcListAdd(TC_, md->params, p);
    }
    md->returnType = result ? TypeRefOfST(t, result) : NULL;
    return md;
}
/* `names.Head` of an array, `text.Shout` of a string, `n.Twice` of a number, `c.IsDigit`, `flag.Text`: a method of `class extends T[]`, `class extends string`,
 * `class extends int`, ... or an extended interface (SPEC 4.2.2) - the class of the extension, with the element type of the array; or a method the kind has
 * built in (*builtin, the type itself) - which of the two a call with as many arguments reaches. NULL: no such method. */
static const FcST* ValueMethodRefTarget(FcTC* t, const FcST* target, const char* name, const FcST* expected, FcMethodDecl** builtin) {
    FcClassDecl* ext = NULL;
    FcList* args = NULL;
    int min, max, gap, i, n = expected != NULL && expected->kind == STK_Lambda ? expected->paramCount : -1;
    bool declared = false, isBuiltin;
    switch (target->kind) {
        case STK_String: case STK_Array:
            if (streq0(name, "Length") || streq0(name, "length") || streq0(name, "Count")) return NULL;
            break;
        case STK_Char: case STK_Int: case STK_Float: case STK_Bool: case STK_Enum: case STK_Word: break;
        default: return NULL;
    }
    if ((ext = ValueExtension(t, target)) != NULL)
        for (i = 0; i < ext->members->count && !declared; i++) {
            const FcStmt* s = (const FcStmt*)ext->members->items[i];
            declared = s->kind == SK_MethodDecl && !((const FcMethodDecl*)s)->isStatic && streq0(((const FcMethodDecl*)s)->name, name);
        }
    isBuiltin = BuiltinValueMethod(target, name, &min, &max, &gap);
    if (isBuiltin && ((*builtin = BuiltinRefMethod(t, target, name, n)) != NULL || (!declared && (*builtin = BuiltinRefMethod(t, target, name, min)) != NULL))) return target;
    if (!declared) return NULL;
    if (target->kind == STK_Array) { args = fcListNew(TC_); fcListAdd(TC_, args, (void*)(target->element != NULL ? stElementArg(TC_, target) : ST_DYNAMIC)); }
    return stClassOf(TC_, ext->name, args);
}
static const FcST* InferMember(FcTC* t, FcMemberExpr* m, FcMemberUse use) {
    FcResolvedRef* resolvedRef = (FcResolvedRef*)fcDictGet(t->refs, m);
    const FcST* expected = t->methodRefFor == (FcExpr*)m ? t->methodRefTarget : NULL;   /* (the target type of a method reference: InferExpected) */
    const FcST* target;
    bool isStatic = false;
    const char* staticClass;
    const FcST* member;
    t->methodRefFor = NULL;
    if (resolvedRef && resolvedRef->kind == RR_EnumMember && resolvedRef->enumType) return stEnumOf(TC_, resolvedRef->enumType);
    /* `I18n.CultureInfo` names the class CultureInfo of the namespace I18n, also when there is a class I18n as well: the resolver and the compiler read
     * a chain that is a class name as that class first (TryResolveStaticMemberAccess) - it is no member of the class I18n (as `Geo.Shape` is none of `Geo`) */
    if (m->target->kind == EK_IdentifierExpr || m->target->kind == EK_MemberExpr) {
        const char* qualified = StaticClassRef(t, (FcExpr*)m);
        if (qualified != NULL && strchr(qualified, '.') != NULL && !streq0(qualified, m->name)) return ST_DYNAMIC;
    }
    target = IsColorColorRoot(t, m->target) ? ST_DYNAMIC : Infer(t, m->target);
    if (streq0(m->name, "Bits") && use == MU_Read && stIsValueKind(target) && target->kind != STK_Array) {
        const char* baseName = target->kind == STK_Int ? (target->raw ? "byte" : "int") : target->kind == STK_Float ? "float" : target->kind == STK_Bool ? "bool" : target->kind == STK_Char ? "char" : "word";
        int declaredBits = target->bits != 0 ? target->bits : target->wide != 0 ? target->wide : FC_NULL_INT;
        fcDictPut(t->rr->bitsOf, m, FC_IVAL(BitsOfType(t, baseName, declaredBits) + 1));
        return stWithNull(TC_, stWithUnit(TC_, ST_INT, FC_UNITLESS, false), NUL_Defined);
    }
    if (stIsDynamic(target) && (staticClass = StaticClassRef(t, m->target)) != NULL) { target = stClassOf(TC_, staticClass, NULL); isStatic = true; }
    t->memberReceiver = target;
    fcDictRemove(t->rr->methodRefs, m);
    if (use == MU_Read && !t->inSelector && t->treeTypes == NULL) {   /* (a method named without a call: a method reference - SPEC 4.2.2) */
        const FcST* refTarget = target;
        FcMethodRefHow how = isStatic ? MR_Class : MR_Object;
        const char* baseClass;
        FcMethodDecl* builtin = NULL;
        if (m->target->kind == EK_BaseExpr && (baseClass = BaseClassName(t)) != NULL) { refTarget = stClassOf(TC_, baseClass, NULL); how = MR_Base; }
        if (refTarget->kind == STK_Class && refTarget->cls != NULL && FindMember(t, refTarget, m->name) == NULL && HasMethodNamed(t, refTarget, m->name))
            return InferMethodRef(t, (FcExpr*)m, m->name, m->target, m->h.line, refTarget, how, expected, NULL);
        if (!isStatic && (refTarget = ValueMethodRefTarget(t, target, m->name, expected, &builtin)) != NULL)
            return InferMethodRef(t, (FcExpr*)m, m->name, m->target, m->h.line, refTarget, how, expected, builtin);
    }
    CheckAccess(t, target, m->name, use, 0, m->h.line, isStatic, false);
    if (!isStatic) NoteTwinUse(t, target, &m->name);
    CheckInterfaceAccessor(t, target, m->name, use, m->h.line);
    if (use == MU_Write && !isStatic) { CheckFrozenWrite(t, target, m->name, m->target, m->h.line); CheckReadonlyWrite(t, target, m->name, m->target, m->h.line); }
    if (target->kind == STK_Class && FindMember(t, target, m->name) == NULL && !HasMethodNamed(t, target, m->name)) {
        /* (a member that a fully known class or interface does not have is always an error, read or assigned - an object has exactly the members its class
         * declares, and an interface type reaches only what the interface declares; only through 'any' is a member looked up at run time) */
        if (FullyKnown(t, target) && use == MU_Write) { ReportError(t, TC_UnknownMemberCode, TF(t, "'%s' has no field or property '%s' - it cannot be assigned", S_(t, target), m->name), m->h.line); LinkMiss(t, target->cls, LW_Write, m->name, 0, NULL, m->h.line); }
        else if (FullyKnown(t, target)) { ReportError(t, TC_UnknownMemberCode, TF(t, "'%s' has no field, property or method '%s'", S_(t, target), m->name), m->h.line); LinkMiss(t, target->cls, LW_Read, m->name, 0, NULL, m->h.line); }
        else if (InterfaceFullyKnown(t, target) && !IsUniversalMember(m->name)) { ReportError(t, TC_UnknownMemberCode, InterfaceMissingText(t, target, m->name, "property or method"), m->h.line); LinkMiss(t, target->cls, LW_Read, m->name, 0, NULL, m->h.line); }
    }
    /* (so on a value of another known type - a string, a number, an array, a lambda: only what IsKnownValueType's kinds have) */
    if (IsKnownValueType(target) && !ValueHasMember(t, target, m->name)) {
        if (target->kind == STK_Enum && EnumHasMember(t, target->cls, m->name))
            /* (`Mode.On` where `Mode` is a variable of the enum Mode - "Color Color" when the type of the variable was not known at its declaration: SPEC 4.1.1) */
            ReportError(t, TC_UnknownMemberCode, TF(t, "A value of enum '%s' has no field, property or method '%s' - '%s' is a member of the enum type, not of its values%s",
                S_(t, target), m->name, m->name, m->target->kind == EK_IdentifierExpr && streq0(((FcIdentifierExpr*)m->target)->name, PlainName(t, target->cls))
                    ? TF(t, " (here '%s' is the variable, not the enum)", ((FcIdentifierExpr*)m->target)->name) : ""), m->h.line);
        else if (use == MU_Write) ReportError(t, TC_UnknownMemberCode, TF(t, "'%s' has no field or property '%s' - it cannot be assigned", S_(t, target), m->name), m->h.line);
        else ReportError(t, TC_UnknownMemberCode, TF(t, "'%s' has no field, property or method '%s'", S_(t, target), m->name), m->h.line);
    }
    if (target->kind == STK_Class && (member = FindMember(t, target, m->name)) != NULL) {
        /* (the `Count` of an interface is an `int`, an array behind it can have more elements: it must fit) */
        if (use == MU_Read && TC_->arrayWide && t->programIntWidth == 16 && streq0(m->name, "Count") && streq0(PlainName(t, target->cls), "IReadOnlyList"))
            fcDictPut(t->rr->checkWidths, m, (void*)(intptr_t)(1 + (16 | (4 | 16) << 8)));
        return member;
    }
    if ((target->kind == STK_Array || target->kind == STK_String) && (streq0(m->name, "length") || streq0(m->name, "Length") || streq0(m->name, "Count"))) return LengthType(t);   /* (a count has no unit: `T` inferred from it is `int`, as at run time) */
    return ST_DYNAMIC;
}

static void CheckInterfaceAccessor(FcTC* t, const FcST* receiver, const char* name, FcMemberUse use, int line) {
    FcList* ic;
    int i, k;
    if (use == MU_Call) return;
    ic = InterfaceChain(t, receiver);
    for (i = 0; i < ic->count; i++) {
        FcInterfaceDecl* iface = (FcInterfaceDecl*)((FcChainEntry*)ic->items[i])->decl;
        if (!iface->properties) continue;
        for (k = 0; k < iface->properties->count; k++) {
            FcInterfacePropertySig* sig = (FcInterfacePropertySig*)iface->properties->items[k];
            if (!streq0(sig->name, name)) continue;
            if (use == MU_Write && !sig->hasSet)
                ReportError(t, TC_InterfaceAccessorCode, TF(t, "The property '%s' of interface '%s' has no 'set' - it cannot be assigned through '%s'", name, PlainName(t, iface->name), S_(t, receiver)), line);
            else if (use == MU_Read && !sig->hasGet)
                ReportError(t, TC_InterfaceAccessorCode, TF(t, "The property '%s' of interface '%s' has no 'get' - it cannot be read through '%s'", name, PlainName(t, iface->name), S_(t, receiver)), line);
            return;
        }
    }
}

static const char* ArityText(FcTC* t, FcList* parameters) {
    int min = 0, i;
    for (i = 0; i < parameters->count; i++) if (((FcLambdaParam*)parameters->items[i])->defaultValue == NULL) min++;
    return min == parameters->count ? TF(t, "%d", min) : TF(t, "%d to %d", min, parameters->count);
}
static const char* fcJoinDistinct(FcTC* t, FcList* texts, const char* sep) {
    FcList* d = fcListNew(TC_);
    FcBuf b = {0};
    int i;
    for (i = 0; i < texts->count; i++) if (!fcListHasStr(d, (const char*)texts->items[i])) fcListAdd(TC_, d, texts->items[i]);
    fcBufStr(&b, "");
    for (i = 0; i < d->count; i++) { if (i) fcBufStr(&b, sep); fcBufStr(&b, (const char*)d->items[i]); }
    return fcBufDone(TC_, &b);
}
/* an interface that is IException or derives from it (SPEC 7.1): what it holds is an Exception - it can be thrown, caught and resumed */
static bool IsExceptionInterface(FcTC* t, const char* name) { return name != NULL && IsInterface(t, name) && DerivesFrom(t, name, "IException"); }
/* `resume` on a value whose static type is known and no Exception (SPEC 7.5): an error - only an Exception (or a class derived from it, or an
 * IException) has it, and a receiver typed 'any' is looked up at run time as for every other member */
static bool ResumeOnNonException(FcTC* t, const char* name, const FcST* target) {
    if (!streq0(name, "resume") || target == NULL || stIsDynamic(target)) return false;
    switch (target->kind) {
        case STK_Class: return FullyKnown(t, target) ? !DerivesFrom(t, target->cls, "Exception") && !HasMethodNamed(t, target, "resume") : InterfaceFullyKnown(t, target) && !IsExceptionInterface(t, target->cls);
        case STK_String: case STK_Char: case STK_Int: case STK_Float: case STK_Bool: case STK_Word: case STK_Enum: case STK_Array: case STK_Lambda: return true;
        default: return false;
    }
}
/* A known type that is no exception (SPEC 7.2): not `Exception`, a class derived from it, `IException` or an interface derived from it - another class,
 * an interface that does not derive from IException (whatever object it holds at run time), a string, a number, an array, a lambda, `undefined`. A
 * type that is not fully known, `any`, `class` and a type parameter are not (the run time checks them). */
static bool NeverAnException(FcTC* t, const FcST* type) {
    if (type == NULL || stIsDynamic(type)) return false;
    switch (type->kind) {
        case STK_Class:
            if (type->cls == NULL) return false;
            if (FullyKnown(t, type)) return !DerivesFrom(t, type->cls, "Exception");
            return InterfaceFullyKnown(t, type) && !IsExceptionInterface(t, type->cls);
        case STK_Object: return false;
        default: return true;
    }
}
/* the name a declaration writes: without its namespace (`class Fake`, `interface IReport` inside `namespace Shop { ... }`) */
static const char* DeclaredName(FcTC* t, const char* name) {
    const char* plain = PlainName(t, name);
    const char* dot = strrchr(plain, '.');
    return dot ? dot + 1 : plain;
}
/* the hint for an interface that is no IException */
static const char* NoExceptionInterfaceHint(FcTC* t, const FcST* type, const char* otherwise) {
    if (type->kind != STK_Class || FullyKnown(t, type)) return "";
    return TF(t, " - interface '%s' does not derive from IException: declare it 'interface %s : IException', or %s", S_(t, type), DeclaredName(t, type->cls), otherwise);
}
/* `throw x` (SPEC 7.2): only an Exception (a class derived from it, IException or an interface derived from it) can be thrown - a value whose static type
 * is known and is none (another class, another interface, a string, a number, an array, a lambda, `undefined`) is an error, in lax mode too (since
 * December 2026). Through `any` (or `class`, a type parameter) the run time checks it: what is no Exception is the ArgumentException at the `throw`. */
static void CheckThrown(FcTC* t, const FcST* thrown, int line) {
    if (NeverAnException(t, thrown))
        ReportError(t, TC_ThrowCode, TF(t, "Only an Exception (a class derived from it, or an interface derived from IException) can be thrown, not a value of type '%s'%s",
            S_(t, thrown), NoExceptionInterfaceHint(t, thrown, "cast the value to its exception class ('x!ClassName')")), line);
}
/* `catch (T e)`, `catch threads (T e)` (SPEC 7.3): a known type that is no exception never catches anything (only exceptions are thrown) - an error, in lax
 * mode too. The type of the variable: T, or `Exception` for an untyped catch (every thrown object is one: a class that implements IException derives
 * from Exception, CheckExceptionInterfaceImplementation). */
static const FcST* CatchVariableType(FcTC* t, FcTypeRef* typeRef, int line) {
    const FcST* type;
    if (typeRef == NULL) return fcDictHas(t->classes, "Exception") ? stClassOf(TC_, "Exception", NULL) : ST_DYNAMIC;
    type = DeclaredOrDynamic(t, typeRef, 0, NULL);
    if (NeverAnException(t, type))
        ReportError(t, TC_CatchCode, TF(t, "A catch of '%s' never catches anything: only an Exception (a class derived from it, or an interface derived from IException) can be thrown%s",
            S_(t, type), NoExceptionInterfaceHint(t, type, "catch its exception class")), line);
    return type;
}
/* A class that implements IException - directly or through an interface derived from it - derives from Exception (SPEC 7.1), so every object an
 * IException holds is an Exception: what is thrown and caught always is one. An error, in lax mode too. (Checked at the class that names the interface;
 * a class derived from it inherits both.) */
static void CheckExceptionInterfaceImplementation(FcTC* t, FcClassDecl* decl) {
    int k;
    if (decl->baseRefs == NULL || !fcDictHas(t->classes, "Exception") || DerivesFrom(t, decl->name, "Exception")) return;
    for (k = 0; k < decl->baseRefs->count; k++) {
        const char* n = NameOf(t, (FcTypeRef*)decl->baseRefs->items[k]);
        if (!IsExceptionInterface(t, n)) continue;
        ReportError(t, TC_ExceptionInterfaceCode, TF(t, "Class '%s' implements %s but does not derive from Exception - only an Exception can be thrown: derive it from Exception ('class %s : Exception, %s')",
            PlainName(t, decl->name), streq0(n, "IException") ? "IException" : TF(t, "'%s' (an IException)", PlainName(t, n)), DeclaredName(t, decl->name), PlainName(t, n)), decl->h.line);
        return;
    }
}

/* ---- the members of a value whose static type is known and is no class (since December 2026): a string, a char, a number, a bool, a word, an enum
 * value, an array (a buffer), a lambda. They are the built-in ones of its kind - what the VM and the native runtime answer (vm_run.c OP_CallMethod and
 * OP_GetField, fire_builtinHas) -, the methods of the base-type extensions (`class extends string`: the prelude's and the program's, the class `$string`)
 * and the ownership methods. Every other member is an error, in lax mode too, as on a fully known class; through `any` it stays dynamic. ---- */
/* the enum `enumName` has the member `name` (`On` of `enum Mode { Off, On }`) */
static bool EnumHasMember(FcTC* t, const char* enumName, const char* name) {
    int i, k;
    if (enumName == NULL || t->program == NULL) return false;
    for (i = 0; i < t->program->count; i++) {
        FcStmt* s = (FcStmt*)t->program->items[i];
        if (s->kind != SK_EnumDecl || !streq0(((FcEnumDecl*)s)->name, enumName)) continue;
        for (k = 0; k < ((FcEnumDecl*)s)->members->count; k++) if (streq0(((FcEnumMember*)((FcEnumDecl*)s)->members->items[k])->name, name)) return true;
    }
    return false;
}
static bool IsKnownValueType(const FcST* t) {
    switch (t->kind) {
        case STK_String: case STK_Char: case STK_Int: case STK_Float: case STK_Bool: case STK_Word: case STK_Enum: case STK_Array: return true;
        /* (a selector parameter - `lambda field<C> sel` - holds the Selector of the member in the body, not the lambda: SPEC 8.13) */
        case STK_Lambda: return !t->selector;
        default: return false;
    }
}
/* an array whose value may be a buffer: of `byte` (raw int), of `word`, or of `any` (`any b[] = new byte[4]`) - `int b[]` never holds one */
static bool MayBeBuffer(const FcST* t) {
    return t->kind == STK_Array && (t->element == NULL || stIsDynamic(t->element) || t->element->kind == STK_Word || (t->element->kind == STK_Int && t->element->raw));
}
/* the ownership methods (`x.TakeTo(owner)`, also as `try x.TakeTo(owner)`), which every owned value has */
static bool IsOwnershipName(const char* name) { return IsUniversalMember(name) || (fcStartsWith(name, "try") && IsUniversalMember(name + 3)); }
/* the class of the base-type extensions of the kind (`$string`, ...), NULL when the program has none */
static FcClassDecl* ValueExtension(FcTC* t, const FcST* target) {
    const char* name = target->kind == STK_String ? "string" : target->kind == STK_Char ? "char" : target->kind == STK_Int || target->kind == STK_Enum ? "int"
        : target->kind == STK_Float ? "float" : target->kind == STK_Bool ? "bool" : target->kind == STK_Array && !target->frozen ? "array" : NULL;   /* (a `class extends T[]` may write: none for a frozen array) */
    return name == NULL ? NULL : (FcClassDecl*)fcDictGet(t->classes, fcFmt(TC_, "$%s", name));
}
/* a built-in method of the kind: true with the numbers of arguments it takes (`Fill` takes 1 or 3: `*gap` is the one between them it does not take) */
static bool BuiltinValueMethod(const FcST* target, const char* name, int* min, int* max, int* gap) {
    *gap = -1;
    if (streq0(name, "ToString")) { *min = *max = 0; return true; }
    switch (target->kind) {
        case STK_String:
            if (streq0(name, "ToBytes") || streq0(name, "GetEnumerator")) { *min = *max = 0; return true; }
            if (streq0(name, "ToUnicode")) { *min = *max = 1; return true; }
            return false;
        case STK_Char:
            if (streq0(name, "ToByte")) { *min = *max = 0; return true; }
            if (streq0(name, "ToUnicode")) { *min = *max = 1; return true; }
            return false;
        case STK_Int: case STK_Enum:
            if (streq0(name, "ToChar")) { *min = *max = 0; return true; }
            if (target->kind == STK_Enum && streq0(name, "HasFlag")) { *min = *max = 1; return true; }
            return false;
        case STK_Array:
            if (streq0(name, "GetEnumerator")) { *min = *max = 0; return true; }
            if (!MayBeBuffer(target)) return false;
            if (streq0(name, "ToUnicode") || streq0(name, "ToUnicodeChar")) { *min = 0; *max = 1; return true; }
            if (streq0(name, "ToLittleEndian") || streq0(name, "ToBigEndian")) { *min = *max = 0; return true; }
            if (streq0(name, "Fill")) { *min = 1; *max = 3; *gap = 2; return true; }
            if (streq0(name, "CopyTo")) { *min = 2; *max = 4; *gap = 3; return true; }
            if (streq0(name, "Slice") || streq0(name, "IndexOf")) { *min = 1; *max = 2; return true; }
            if (streq0(name, "Compare")) { *min = *max = 1; return true; }
            if (fcBufferMethodsHas(name)) { *min = fcStartsWith(name, "Read") ? 1 : 2; *max = *min + 1; return true; }
            return false;
        default: return false;
    }
}
/* a member read or assigned (not called): `Length`/`length` of a text or an array, `littleEndian` of a buffer, `Bits` of a number - or the name of one of
 * its methods (what a reference to it means is not this check's question) */
static bool ValueHasMember(FcTC* t, const FcST* target, const char* name) {
    FcClassDecl* ext;
    int min, max, gap, i;
    if (IsOwnershipName(name) || BuiltinValueMethod(target, name, &min, &max, &gap)) return true;
    if ((target->kind == STK_String || target->kind == STK_Array) && (streq0(name, "Length") || streq0(name, "length") || streq0(name, "Count"))) return true;
    if (MayBeBuffer(target) && streq0(name, "littleEndian")) return true;
    if (streq0(name, "Bits") && target->kind != STK_Array && target->kind != STK_Lambda && target->kind != STK_String) return true;
    if ((ext = ValueExtension(t, target)) != NULL)
        for (i = 0; i < ext->members->count; i++) {
            FcStmt* s = (FcStmt*)ext->members->items[i];
            if (s->kind == SK_MethodDecl && !((FcMethodDecl*)s)->isStatic && streq0(((FcMethodDecl*)s)->name, name)) return true;
        }
    return false;
}
static const char* ArityText(FcTC* t, FcList* parameters);
static const char* fcJoinDistinct(FcTC* t, FcList* texts, const char* sep);
/* a call on such a value that BuiltinCallType and ExtensionCallType did not type: a method it does not have, or a number of arguments no method of that
 * name takes */
static void ReportMissingValueMethod(FcTC* t, const char* name, int line, const FcST* target, int argc, void (*report)(FcTC*, const char*, const char*, int)) {
    FcClassDecl* ext = ValueExtension(t, target);
    FcList* texts = fcListNew(TC_);
    bool found = false, anyFits = false;
    int min, max, gap, i;
    if (IsOwnershipName(name)) return;
    if (BuiltinValueMethod(target, name, &min, &max, &gap)) {
        found = true;
        if (argc >= min && argc <= max && argc != gap) anyFits = true;
        fcListAdd(TC_, texts, (void*)(gap >= 0 ? TF(t, "%d or %d", min, max) : min == max ? TF(t, "%d", min) : TF(t, "%d to %d", min, max)));
    }
    if (ext != NULL)
        for (i = 0; i < ext->members->count; i++) {
            FcStmt* s = (FcStmt*)ext->members->items[i];
            if (s->kind != SK_MethodDecl || ((FcMethodDecl*)s)->isStatic || !streq0(((FcMethodDecl*)s)->name, name)) continue;
            found = true;
            if (Fits(((FcMethodDecl*)s)->params, argc)) anyFits = true;
            fcListAdd(TC_, texts, (void*)ArityText(t, ((FcMethodDecl*)s)->params));
        }
    if (!found) {
        bool property = (target->kind == STK_String || target->kind == STK_Array) && (streq0(name, "Length") || streq0(name, "length") || streq0(name, "Count"));
        report(t, TC_UnknownMemberCode, TF(t, property ? "'%s' has no method '%s' - it is a property: '.%s' without '()'" : "'%s' has no method '%s'", S_(t, target), name, name), line);
    } else if (!anyFits)
        report(t, TC_ArgumentCode, TF(t, "'%s' of '%s' takes %s argument(s), not %d", name, S_(t, target), fcJoinDistinct(t, texts, " or "), argc), line);
}

/* A call of a method that the receiver does not have, or with a number of arguments that no overload of it takes (arguments with a default value may be
 * left out). On a fully known class or interface both are errors, in lax mode too (since December 2026) - except in an expression tree, which is data
 * that a provider translates (`orders.Any(...)` for SQL): there they stay TC008/TC002 of the mode. So on a value of another known type: a string, a
 * number, an array, ... (IsKnownValueType). */
static void ReportMissingMethod(FcTC* t, const char* name, int line, const FcST* target, int argc) {
    FcList* chain;
    FcList* named;
    bool anyFits = false;
    bool tree = t->treeTypes != NULL;
    void (*report)(FcTC*, const char*, const char*, int) = tree ? Report : ReportError;
    int i, k;
    if (argc > 0 && streq0(name, "resume") && target->kind == STK_Class && !HasMethodNamed(t, target, "resume") && (DerivesFrom(t, target->cls, "Exception") || IsExceptionInterface(t, target->cls))) {
        ReportError(t, TC_ArgumentCode, "'resume' takes no argument: the program goes on behind the 'throw' - what the handler has to say goes into a field of the exception ('e.Port = 8080; e.resume()')", line);
        return;
    }
    if (ResumeOnNonException(t, name, target)) {
        ReportError(t, TC_UnknownMemberCode, TF(t, "'%s' has no method 'resume' - only an Exception (a class derived from it, or an interface derived from IException) can be resumed", S_(t, target)), line);
        return;
    }
    if (IsKnownValueType(target)) { ReportMissingValueMethod(t, name, line, target, argc, report); return; }
    if (target->kind != STK_Class || IsUniversalMember(name) || (streq0(name, "ToString") && argc == 0)) return;
    if (!FullyKnown(t, target)) {
        FcList* ic;
        FcList* sigs = fcListNew(TC_);
        if (!InterfaceFullyKnown(t, target) || FindMember(t, target, name) != NULL) return;
        if (streq0(name, "resume") && IsExceptionInterface(t, target->cls)) return;   /* (built in, as on Exception: SPEC 7.5) */
        ic = InterfaceChain(t, target);
        for (i = 0; i < ic->count; i++) {
            FcInterfaceDecl* iface = (FcInterfaceDecl*)((FcChainEntry*)ic->items[i])->decl;
            for (k = 0; k < iface->methods->count; k++) if (streq0(((FcInterfaceMethodSig*)iface->methods->items[k])->name, name)) fcListAdd(TC_, sigs, iface->methods->items[k]);
        }
        if (InterfaceExtensionMethods(t, ic, name, argc, NULL)->count > 0) return;
        if (sigs->count == 0) {
            FcList* ext = InterfaceExtensionMethods(t, ic, name, -1, NULL);
            for (i = 0; i < ext->count; i++) fcListAdd(TC_, sigs, FC_NEW(TC_, FcInterfaceMethodSig, .name = name, .params = ((FcMethodDecl*)ext->items[i])->params));
        }
        if (sigs->count == 0) { report(t, TC_UnknownMemberCode, InterfaceMissingText(t, target, name, "method"), line); LinkMiss(t, target->cls, LW_Method, name, argc, NULL, line); return; }
        for (i = 0; i < sigs->count; i++) if (Fits(((FcInterfaceMethodSig*)sigs->items[i])->params, argc)) anyFits = true;
        if (!anyFits) {
            FcList* texts = fcListNew(TC_);
            for (i = 0; i < sigs->count; i++) fcListAdd(TC_, texts, (void*)ArityText(t, ((FcInterfaceMethodSig*)sigs->items[i])->params));
            report(t, TC_ArgumentCode, TF(t, "'%s' of '%s' takes %s argument(s), not %d", name, S_(t, target), fcJoinDistinct(t, texts, " or "), argc), line);
            LinkMiss(t, target->cls, LW_Arity, name, argc, fcJoinDistinct(t, texts, " or "), line);
        }
        return;
    }
    if (streq0(name, "resume") && DerivesFrom(t, target->cls, "Exception")) return;
    if (FindMember(t, target, name) != NULL) return;
    chain = Chain(t, target);
    named = fcListNew(TC_);
    for (i = 0; i < chain->count; i++) {
        FcClassDecl* decl = (FcClassDecl*)((FcChainEntry*)chain->items[i])->decl;
        for (k = 0; k < decl->members->count; k++) {
            FcStmt* m = (FcStmt*)decl->members->items[k];
            if (m->kind == SK_MethodDecl && streq0(((FcMethodDecl*)m)->name, name)) fcListAdd(TC_, named, m);
        }
    }
    if (named->count == 0) { report(t, TC_UnknownMemberCode, TF(t, "'%s' has no method '%s'", S_(t, target), name), line); LinkMiss(t, target->cls, LW_Method, name, argc, NULL, line); return; }
    for (i = 0; i < named->count; i++) if (Fits(((FcMethodDecl*)named->items[i])->params, argc)) anyFits = true;
    if (!anyFits) {
        FcList* texts = fcListNew(TC_);
        for (i = 0; i < named->count; i++) fcListAdd(TC_, texts, (void*)ArityText(t, ((FcMethodDecl*)named->items[i])->params));
        report(t, TC_ArgumentCode, TF(t, "'%s' of '%s' takes %s argument(s), not %d", name, S_(t, target), fcJoinDistinct(t, texts, " or "), argc), line);
        LinkMiss(t, target->cls, LW_Arity, name, argc, fcJoinDistinct(t, texts, " or "), line);
    }
}

/* ---- access modifiers ---- */
static bool AccessAllowedHere(FcTC* t, const char* declaring, FcAccess access) {
    FcList* chain;
    int i;
    if (access == ACC_Public) return true;
    if (t->cls == NULL) return false;
    if (streq0(t->cls->name, "__Tests")) return true;   /* (the driver of `forge test` calls the tests whatever their access, SPEC 5.1 "Access") */
    if (access == ACC_Private) return streq0(t->cls->name, declaring);
    chain = Chain(t, stClassOf(TC_, t->cls->name, NULL));
    for (i = 0; i < chain->count; i++) if (streq0(((FcClassDecl*)((FcChainEntry*)chain->items[i])->decl)->name, declaring)) return true;
    return false;
}
/* AccessOf: 0 nothing found, 1 allowed, 2 denied (with the message) */
static int AccessOf(FcTC* t, const char* className, const char* name, FcMemberUse use, int argc, bool isStatic, const char** message) {
    FcList* chain = Chain(t, stClassOf(TC_, className, NULL));
    int i, k, j;
    if (use == MU_Call) {
        FcList* methods = fcListNew(TC_);
        FcList* declaring = fcListNew(TC_);
        FcList* seen = fcListNew(TC_);
        for (i = 0; i < chain->count; i++) {
            FcClassDecl* decl = (FcClassDecl*)((FcChainEntry*)chain->items[i])->decl;
            FcList* named = fcListNew(TC_);
            for (k = 0; k < decl->members->count; k++) {
                FcStmt* m = (FcStmt*)decl->members->items[k];
                if (m->kind == SK_MethodDecl && streq0(((FcMethodDecl*)m)->name, name) && ((FcMethodDecl*)m)->isStatic == isStatic) fcListAdd(TC_, named, m);
            }
            for (k = 0; k < named->count; k++) {
                FcMethodDecl* m = (FcMethodDecl*)named->items[k];
                bool over = false;
                if (!Fits(m->params, argc)) continue;
                for (j = 0; j < seen->count && !over; j++) if (OverridesStatic(t, (FcMethodDecl*)seen->items[j], m)) over = true;
                if (!over) { fcListAdd(TC_, methods, m); fcListAdd(TC_, declaring, (void*)decl->name); }
            }
            for (k = 0; k < named->count; k++) fcListAdd(TC_, seen, named->items[k]);
        }
        if (methods->count == 0) return 0;
        for (i = 0; i < methods->count; i++) if (AccessAllowedHere(t, (const char*)declaring->items[i], ((FcMethodDecl*)methods->items[i])->access)) return 1;
        *message = TF(t, "%s '%s' of '%s' is %s and cannot be called from here.", isStatic ? "Static method" : "Method", name, (const char*)declaring->items[0], AccessText(((FcMethodDecl*)methods->items[0])->access));
        return 2;
    }
    for (i = 0; i < chain->count; i++) {
        FcClassDecl* decl = (FcClassDecl*)((FcChainEntry*)chain->items[i])->decl;
        for (k = 0; k < decl->members->count; k++) {
            FcStmt* m = (FcStmt*)decl->members->items[k];
            if (m->kind == SK_FieldDecl && streq0(((FcFieldDecl*)m)->name, name) && ((FcFieldDecl*)m)->isStatic == isStatic) {
                if (!isStatic && t->cls != NULL && TwinHidden(t, decl, (FcFieldDecl*)m)) continue;   /* (the code of the base class means its own) */
                if (AccessAllowedHere(t, decl->name, ((FcFieldDecl*)m)->access)) return 1;
                *message = TF(t, "%s '%s' of '%s' is %s and cannot be accessed from here.", isStatic ? "Static field" : "Field", name, decl->name, AccessText(((FcFieldDecl*)m)->access));
                return 2;
            }
        }
    }
    for (i = 0; i < chain->count; i++) {
        FcClassDecl* decl = (FcClassDecl*)((FcChainEntry*)chain->items[i])->decl;
        for (k = 0; k < decl->members->count; k++) {
            FcStmt* m = (FcStmt*)decl->members->items[k];
            FcPropertyDecl* p;
            if (m->kind != SK_PropertyDecl) continue;
            p = (FcPropertyDecl*)m;
            if (streq0(p->name, name) && p->isStatic == isStatic && (use == MU_Read ? p->getter : p->setter) != NULL) {
                if (AccessAllowedHere(t, decl->name, p->access)) return 1;
                *message = TF(t, "'%s%s' of '%s' is %s and cannot be accessed from here.", use == MU_Read ? "get_" : "set_", name, decl->name, AccessText(p->access));
                return 2;
            }
        }
    }
    return 0;
}
static FcList* DerivedClasses(FcTC* t, const char* className) {
    FcList* found = (FcList*)fcDictGet(&t->derivedClasses, className);
    int i;
    if (found) return found;
    found = fcListNew(TC_);
    FC_DICT_EACH(t->classes, e) {
        FcClassDecl* c = (FcClassDecl*)e->value;
        FcList* chain;
        if (streq0(c->name, className)) continue;
        chain = Chain(t, stClassOf(TC_, c->name, NULL));
        for (i = 1; i < chain->count; i++) if (streq0(((FcClassDecl*)((FcChainEntry*)chain->items[i])->decl)->name, className)) { fcListAdd(TC_, found, (void*)c->name); break; }
    }
    fcDictPut(&t->derivedClasses, className, found);
    return found;
}
static void CheckAccess(FcTC* t, const FcST* receiver, const char* name, FcMemberUse use, int argc, int line, bool isStatic, bool exact) {
    const char* message = NULL;
    const char* className;
    int i;
    if (t->inBoundLambda && !isStatic && !exact) return;
    if (receiver->kind != STK_Class || (className = receiver->cls) == NULL || !fcDictHas(t->classes, className) || !FullyKnown(t, receiver)) return;
    if (AccessOf(t, className, name, use, argc, isStatic, &message) != 2) return;
    if (!exact && !isStatic) {
        FcList* derived = DerivedClasses(t, className);
        for (i = 0; i < derived->count; i++) { const char* m2; if (AccessOf(t, (const char*)derived->items[i], name, use, argc, false, &m2) != 2) return; }
    }
    ReportError(t, TC_AccessCode, message, line);
}
static void NoteImplicitTwinUse(FcTC* t, FcIdentifierExpr* id) {   /* (`n` for `this.n` - in a bound lambda of the object it is bound to) */
    FcResolvedRef* r = t->cls != NULL ? (FcResolvedRef*)fcDictGet(t->refs, id) : NULL;
    if (r != NULL && r->kind == RR_ImplicitThisMember && !IsLocal(t, id->name)) NoteTwinUse(t, t->inBoundLambda ? t->thisType : ThisClass(t), &id->name);
}
static void CheckImplicitThisAccess(FcTC* t, FcIdentifierExpr* id, FcMemberUse use) {
    FcResolvedRef* r;
    NoteImplicitTwinUse(t, id);
    if (t->cls != NULL && !t->inBoundLambda && (r = (FcResolvedRef*)fcDictGet(t->refs, id)) != NULL && r->kind == RR_ImplicitThisMember && !IsLocal(t, id->name)) {
        CheckAccess(t, ThisClass(t), id->name, use, 0, id->h.line, false, false);
        if (use == MU_Write) { CheckFrozenWrite(t, ThisClass(t), id->name, NULL, id->h.line); CheckReadonlyWrite(t, ThisClass(t), id->name, NULL, id->h.line); }
    }
}

static const FcST* InferWith(FcTC* t, FcWithExpr* with) {
    const FcST* source;
    int i;
    if (with->copy == UOP_Map) t->mapWith = with;
    source = Infer(t, with->source);
    t->mapWith = NULL;
    if (with->copy == UOP__NONE && source->kind == STK_Class && source->cls) {
        FcList* chain = Chain(t, source);
        if (chain->count > 0 && !((FcClassDecl*)((FcChainEntry*)chain->items[0])->decl)->isFrozen)
            ReportError(t, TC_WithWordCode, TF(t, "'with' without 'copy' or 'flat' is for frozen objects - '%s' is not frozen: write 'copy x with { ... }' (a deep copy) or 'flat x with { ... }'", ((FcClassDecl*)((FcChainEntry*)chain->items[0])->decl)->name), with->h.line);
    }
    for (i = 0; i < with->sets->count; i++) {
        FcWithSet* set = (FcWithSet*)with->sets->items[i];
        const FcST* target = ST_DYNAMIC;
        const FcST* value;
        if (source->kind == STK_Class) {
            const FcST* member;
            CheckAccess(t, source, set->name, MU_Write, 0, set->line, false, false);
            NoteTwinUse(t, source, &set->name);
            if ((member = FindMember(t, source, set->name)) != NULL) target = member;
            else if (FullyKnown(t, source)) { ReportError(t, TC_UnknownMemberCode, TF(t, "'%s' has no field or property '%s'", S_(t, source), set->name), set->line); LinkMiss(t, source->cls, LW_Write, set->name, 0, NULL, set->line); }
        }
        value = InferExpected(t, set->value, target);
        CheckAssignable(t, value, target, set->line, TF(t, "'%s'", set->name), TC_AssignCode, set->value);
        NoteOpenFieldStore(t, set->value, target);
        NoteLambdaStore(t, set->value, value, target);
    }
    return stWithNull(TC_, source, NUL_Defined);
}

static bool fcChainHasClass(FcTC* t, FcList* chain, const char* name) {
    int i;
    (void)t;
    for (i = 0; i < chain->count; i++) if (streq0(((FcClassDecl*)((FcChainEntry*)chain->items[i])->decl)->name, name)) return true;
    return false;
}
/* the frozen object whose field `name` is, where it must not be written; NULL: it is none, or its constructor writes it */
static FcClassDecl* FrozenOf(FcTC* t, const FcST* target, const char* name, FcExpr* receiver) {
    FcList* chain;
    FcClassDecl* first;
    bool has = false;
    int i, k;
    if (target->kind != STK_Class || target->cls == NULL) return NULL;
    chain = Chain(t, target);
    if (chain->count == 0 || !(first = (FcClassDecl*)((FcChainEntry*)chain->items[0])->decl)->isFrozen) return NULL;
    for (i = 0; i < chain->count && !has; i++) {
        FcClassDecl* d = (FcClassDecl*)((FcChainEntry*)chain->items[i])->decl;
        for (k = 0; k < d->members->count; k++) { FcStmt* m = (FcStmt*)d->members->items[k]; if (m->kind == SK_FieldDecl && streq0(((FcFieldDecl*)m)->name, name) && !((FcFieldDecl*)m)->isStatic) has = true; }
    }
    if (!has) return NULL;
    if (t->inConstructor && !t->inBoundLambda && (receiver == NULL || receiver->kind == EK_ThisExpr) && t->cls != NULL && fcChainHasClass(t, chain, t->cls->name)) return NULL;
    return first;
}
/* the class whose `readonly` field `name` is, where it must not be written; NULL: it may be, or not every member the name can mean is known */
static FcClassDecl* ReadonlyOwner(FcTC* t, const FcST* target, const char* name, FcExpr* receiver) {
    FcList* chain;
    int i, k, j;
    if (target->kind != STK_Class || target->cls == NULL || !FullyKnown(t, target)) return NULL;
    chain = Chain(t, target);
    for (i = 0; i < chain->count; i++) {
        FcClassDecl* decl = (FcClassDecl*)((FcChainEntry*)chain->items[i])->decl;
        FcStmt* member = NULL;
        FcList* derived;
        for (k = 0; k < decl->members->count && !member; k++) {
            FcStmt* m = (FcStmt*)decl->members->items[k];
            if ((m->kind == SK_FieldDecl && !((FcFieldDecl*)m)->isStatic && streq0(((FcFieldDecl*)m)->name, name))
                || (m->kind == SK_PropertyDecl && !((FcPropertyDecl*)m)->isStatic && streq0(((FcPropertyDecl*)m)->name, name))
                || (m->kind == SK_MethodDecl && !((FcMethodDecl*)m)->isStatic && streq0(((FcMethodDecl*)m)->name, name))) member = m;
        }
        if (!member) continue;
        if (!(member->kind == SK_FieldDecl && ((FcFieldDecl*)member)->isReadonly)) return NULL;
        if (t->inConstructor && !t->inBoundLambda && (receiver == NULL || receiver->kind == EK_ThisExpr) && t->cls != NULL && fcChainHasClass(t, Chain(t, ThisClass(t)), decl->name)) return NULL;
        derived = DerivedClasses(t, target->cls);
        for (j = 0; j < derived->count; j++) {
            FcClassDecl* dd = (FcClassDecl*)fcDictGet(t->classes, derived->items[j]);
            if (!dd) continue;
            for (k = 0; k < dd->members->count; k++) {
                FcStmt* m = (FcStmt*)dd->members->items[k];
                if ((m->kind == SK_FieldDecl && !((FcFieldDecl*)m)->isStatic && !((FcFieldDecl*)m)->isReadonly && streq0(((FcFieldDecl*)m)->name, name))
                    || (m->kind == SK_PropertyDecl && !((FcPropertyDecl*)m)->isStatic && streq0(((FcPropertyDecl*)m)->name, name))) return NULL;
            }
        }
        return decl;
    }
    return NULL;
}
static void CheckFrozenWrite(FcTC* t, const FcST* target, const char* name, FcExpr* receiver, int line) {
    const FcClassDecl* first = FrozenOf(t, target, name, receiver);
    if (first != NULL) ReportError(t, TC_FrozenWriteCode, TF(t, "'%s' is a field of the frozen class '%s': a frozen object is written only while it is constructed (in its constructor) - a changed copy is 'copy r with { .%s = ... }'", name, first->name, name), line);
}
static void CheckReadonlyWrite(FcTC* t, const FcST* target, const char* name, FcExpr* receiver, int line) {
    const FcClassDecl* decl = ReadonlyOwner(t, target, name, receiver);
    if (decl != NULL) ReportError(t, TC_ReadonlyWriteCode, TF(t, "'%s.%s' is 'readonly' and can only be assigned inside a constructor of its class or of a class derived from it", PlainName(t, decl->name), name), line);
}
static void CheckFrozenDecl(FcTC* t, FcClassDecl* decl) {
    int i;
    for (i = 0; i < decl->members->count; i++) {
        FcStmt* m = (FcStmt*)decl->members->items[i];
        FcFieldDecl* f;
        const FcST* type;
        bool ok;
        if (m->kind != SK_FieldDecl) continue;
        f = (FcFieldDecl*)m;
        if (f->isStatic) continue;
        type = DeclaredOrDynamic(t, f->type, f->arrayRanks->count, NULL);
        switch (type->kind) {
            case STK_Dynamic: case STK_Bool: case STK_Int: case STK_Float: case STK_Char: case STK_String: case STK_Lambda: case STK_Enum: case STK_Word: case STK_Undefined: ok = true; break;
            case STK_Class: {
                FcList* chain = type->cls ? Chain(t, type) : NULL;
                ok = chain && chain->count > 0 && ((FcClassDecl*)((FcChainEntry*)chain->items[0])->decl)->isFrozen;
                break;
            }
            case STK_Array: ok = type->frozen; break;   /* (its elements: CheckFrozenElement) */
            default: ok = false; break;
        }
        if (!ok && type->kind == STK_Array) ReportError(t, TC_FrozenFieldCode, TF(t, "The field '%s' of the frozen class '%s' is a '%s', whose elements can change: a frozen object holds a frozen array - 'frozen %s %s[]'", f->name, decl->name, S_(t, type),
            type->element ? S_(t, type->element) : "int", f->name), f->h.line);
        else if (!ok) ReportError(t, TC_FrozenFieldCode, TF(t, "The field '%s' of the frozen class '%s' is a '%s': a frozen object holds only what does not change - numbers, texts, enums, frozen objects, lambdas, frozen arrays", f->name, decl->name, S_(t, type)), f->h.line);
    }
}
static void CheckConstructorAccess(FcTC* t, const char* className, int argc, int line) {
    FcClassDecl* decl = (FcClassDecl*)fcDictGet(t->classes, className);
    FcList* ctors;
    int i;
    if (!decl) return;
    ctors = fcListNew(TC_);
    for (i = 0; i < decl->members->count; i++) {
        FcStmt* m = (FcStmt*)decl->members->items[i];
        if (m->kind == SK_ConstructorDecl && Fits(((FcConstructorDecl*)m)->params, argc)) fcListAdd(TC_, ctors, m);
    }
    if (ctors->count == 0) return;
    for (i = 0; i < ctors->count; i++) if (AccessAllowedHere(t, decl->name, ((FcConstructorDecl*)ctors->items[i])->access)) return;
    ReportError(t, TC_AccessCode, TF(t, "Constructor of '%s' is %s and cannot be called from here.", decl->name, AccessText(((FcConstructorDecl*)ctors->items[0])->access)), line);
}
static const char* BaseClassName(FcTC* t) {
    int k;
    if (!t->cls || !t->cls->baseRefs) return NULL;
    for (k = 0; k < t->cls->baseRefs->count; k++) { const char* n = NameOf(t, (FcTypeRef*)t->cls->baseRefs->items[k]); if (fcDictHas(t->classes, n)) return n; }
    return NULL;
}
/* the base class as a type, with the type arguments the class gives it (': Box<int>'): the receiver of 'base.M(...)' */
static const FcST* BaseClassType(FcTC* t, const char* plain) {
    int k;
    for (k = 0; k < t->cls->baseRefs->count; k++) {
        FcTypeRef* ref = (FcTypeRef*)t->cls->baseRefs->items[k];
        if (streq0(NameOf(t, ref), plain)) { const FcST* st = Declared(t, ref, 0, NULL); if (st && st->kind == STK_Class) return st; }
    }
    return stClassOf(TC_, plain, NULL);
}
static bool HasMethodNamed(FcTC* t, const FcST* receiver, const char* name) {
    FcList* chain = Chain(t, receiver);
    FcList* ic;
    int i, k;
    for (i = 0; i < chain->count; i++) {
        FcClassDecl* d = (FcClassDecl*)((FcChainEntry*)chain->items[i])->decl;
        for (k = 0; k < d->members->count; k++) { FcStmt* m = (FcStmt*)d->members->items[k]; if (m->kind == SK_MethodDecl && streq0(((FcMethodDecl*)m)->name, name)) return true; }
    }
    ic = InterfaceChain(t, receiver);
    for (i = 0; i < ic->count; i++) {
        FcInterfaceDecl* d = (FcInterfaceDecl*)((FcChainEntry*)ic->items[i])->decl;
        for (k = 0; k < d->methods->count; k++) if (streq0(((FcInterfaceMethodSig*)d->methods->items[k])->name, name)) return true;
    }
    return ic->count > 0 && InterfaceExtensionMethods(t, ic, name, -1, NULL)->count > 0;
}
static bool InterfaceFullyKnown(FcTC* t, const FcST* receiver) {
    FcList* closure;
    int i;
    if (receiver->cls == NULL || !IsInterface(t, receiver->cls)) return false;
    closure = InterfaceClosure(t, receiver->cls);
    for (i = 0; i < closure->count; i++) if (!fcDictHas(&t->interfaces, closure->items[i])) return false;
    return true;
}
static bool FullyKnown(FcTC* t, const FcST* receiver) {
    FcList* chain;
    int i, k;
    if (receiver->cls == NULL || !fcDictHas(t->classes, receiver->cls)) return false;
    chain = Chain(t, receiver);
    for (i = 0; i < chain->count; i++) {
        FcClassDecl* d = (FcClassDecl*)((FcChainEntry*)chain->items[i])->decl;
        if (!d->baseRefs) continue;
        for (k = 0; k < d->baseRefs->count; k++) if (!tcKnown(t, NameOf(t, (FcTypeRef*)d->baseRefs->items[k]))) return false;
    }
    return true;
}

/* ---- casts ---- */
static bool MayImplement(FcTC* t, const char* className, const char* iface) {
    const char* name = className;
    int d, k;
    for (d = 0; d < 64 && name != NULL; d++) {
        FcClassDecl* decl = (FcClassDecl*)fcDictGet(t->classes, name);
        FcTypeRef* b;
        if (!decl) return true;
        if (decl->baseRefs)
            for (k = 0; k < decl->baseRefs->count; k++) {
                FcTypeRef* br = (FcTypeRef*)decl->baseRefs->items[k];
                const char* plain = PlainName(t, br->baseName);
                const char* n = NameOf(t, br);
                FcList* closure;
                int j;
                if (streq0(plain, iface) || (!fcDictHas(t->classes, n) && !fcDictHas(&t->interfaces, plain))) return true;
                if (IsInterface(t, n)) {
                    closure = InterfaceClosure(t, n);
                    for (j = 0; j < closure->count; j++) if (streq0(PlainName(t, (const char*)closure->items[j]), iface)) return true;
                }
            }
        b = fcFirstClassBase(t, decl);
        name = b ? NameOf(t, b) : NULL;
    }
    return name != NULL;
}
static bool CastPossible(FcTC* t, const char* from, const char* to) {
    bool fromInterface = fcDictHas(&t->interfaces, PlainName(t, from)) && !fcDictHas(t->classes, from);
    bool toInterface = fcDictHas(&t->interfaces, PlainName(t, to)) && !fcDictHas(t->classes, to);
    const char* cls;
    const char* iface;
    if (fromInterface && toInterface) return true;
    if ((!fromInterface && !fcDictHas(t->classes, from)) || (!toInterface && !fcDictHas(t->classes, to))) return true;
    if (!fromInterface && !toInterface) return DerivesFrom(t, from, to) || DerivesFrom(t, to, from);
    cls = fromInterface ? to : from;
    iface = PlainName(t, fromInterface ? from : to);
    FC_DICT_EACH(t->classes, e) if (DerivesFrom(t, (const char*)e->key, cls) && MayImplement(t, (const char*)e->key, iface)) return true;
    return false;
}
static void CheckCast(FcTC* t, const FcST* operand, const FcST* target, int line) {
    if (target->kind == STK_Array) {
        /* (an array cast `x!int[]`: a value that is certainly no array, or an array whose element type can never be the cast's) */
        const FcST* have = operand;
        const FcST* want = target;
        bool never = false;
        switch (operand->kind) {
            case STK_Int: case STK_Float: case STK_Bool: case STK_Char: case STK_String: case STK_Lambda: case STK_Enum: case STK_Word: case STK_Object: never = true; break;
            case STK_Array:
                if (have->element && have->frozen != want->frozen && !stIsDynamic(have->element)) { never = true; break; }
                while (have->kind == STK_Array && want->kind == STK_Array && have->element && want->element) { have = have->element; want = want->element; }
                if (stIsDynamic(have) || stIsDynamic(want) || have->typeParam || want->typeParam) break;
                if (have->kind == STK_Array || want->kind == STK_Array) never = have->kind != want->kind;
                else if (have->kind == STK_Class && want->kind == STK_Class)
                    never = IsProgramClassOrInterface(t, have->cls) && IsProgramClassOrInterface(t, want->cls) && !RelSameName(t, have->cls, want->cls)
                        && !DerivesFrom(t, have->cls, want->cls) && !DerivesFrom(t, want->cls, have->cls);
                else if (have->kind != STK_Class && want->kind != STK_Class) never = have->kind != want->kind || ((have->kind == STK_Enum) && !streq0(have->cls, want->cls));
                break;
            default: break;
        }
        if (never)
            Report(t, TC_ImpossibleCastCode, TF(t, "A value of type '%s' can never be a '%s': the cast '!%s' always fails at run time (only undefined passes)", S_(t, operand), S_(t, target), S_(t, target)), line);
        return;
    }
    if (operand->kind != STK_Class || target->kind != STK_Class) return;
    if (CastPossible(t, operand->cls, target->cls)) {
        /* (the classes may meet, the type arguments not: `IGA<int>` to `IGA<string>` - an invariant type argument is the same type in every object, an `out` or
         * `in` one of a value type too; classes without a relation never meet - TYPING 3) */
        const FcST* low = NULL;
        const FcST* high = NULL;
        const FcST* view;
        int i;
        if (operand->args == NULL || target->args == NULL) return;
        if (RelSameName(t, operand->cls, target->cls) || DerivesFrom(t, operand->cls, target->cls)) { low = operand; high = target; }
        else if (DerivesFrom(t, target->cls, operand->cls)) { low = target; high = operand; }
        if (low == NULL || (view = RelSameName(t, low->cls, high->cls) ? low : AsBase(t, low, high->cls)) == NULL || view->args == NULL) return;
        for (i = 0; i < view->args->count && i < high->args->count; i++) {
            const FcST* x = (const FcST*)view->args->items[i];
            const FcST* y = (const FcST*)high->args->items[i];
            bool never;
            if (RelOpen(x) || RelOpen(y)) continue;
            if (RelVariance(t, high->cls, i) == 0) never = !SameTypeArg(t, x, y, 0, NULL);
            else if (IsValueOrText(x) || IsValueOrText(y)) never = !stEq(x, y);
            else never = x->kind == STK_Class && y->kind == STK_Class && IsProgramClassOrInterface(t, x->cls) && IsProgramClassOrInterface(t, y->cls) && !CastPossible(t, x->cls, y->cls);
            if (!never) continue;
            Report(t, TC_ImpossibleCastCode, TF(t, "A value of type '%s' can never be a '%s': the cast '!%s' always fails at run time (only undefined passes) - its type argument '%s' is no '%s'%s",
                S_(t, operand), S_(t, target), S_(t, target), S_(t, x), S_(t, y), RelVariance(t, high->cls, i) == 0 ? TF(t, " (the type arguments of '%s' are invariant)", PlainName(t, high->cls)) : ""), line);
            return;
        }
        return;
    }
    Report(t, TC_ImpossibleCastCode, TF(t, "A value of type '%s' can never be a '%s': the cast '!%s' always fails at run time (only undefined passes)", S_(t, operand), S_(t, target), S_(t, target)), line);
}

/* ---- expression trees (TC030) ---- */
static void CheckTreeRules(FcTC* t, FcExpr* e, int line) {
    int i;
#define NO(what) ReportError(t, TC_ExpressionTreeCode, TF(t, "An expression tree cannot hold %s", what), line)
    switch (e->kind) {
        case EK_LiteralExpr: case EK_IdentifierExpr: case EK_ThisExpr: case EK_SelfClassExpr: return;
        case EK_MemberExpr: CheckTreeRules(t, ((FcMemberExpr*)e)->target, line); return;
        case EK_IndexExpr: CheckTreeRules(t, ((FcIndexExpr*)e)->target, line); CheckTreeRules(t, ((FcIndexExpr*)e)->index, line); return;
        case EK_CallExpr: {
            FcCallExpr* call = (FcCallExpr*)e;
            if (call->awaited) { NO("an 'await'"); return; }
            CheckTreeRules(t, call->callee, line);
            for (i = 0; i < call->args->count; i++) CheckTreeRules(t, (FcExpr*)call->args->items[i], line);
            return;
        }
        case EK_BinaryExpr:
            if (((FcBinaryExpr*)e)->op == BOP_Coalesce) { NO("'?\?' (write 'a != undefined ? a : b')"); return; }
            CheckTreeRules(t, ((FcBinaryExpr*)e)->left, line); CheckTreeRules(t, ((FcBinaryExpr*)e)->right, line); return;
        case EK_UnaryExpr: {
            FcUnaryExpr* u = (FcUnaryExpr*)e;
            if (u->op == UOP_Negate || u->op == UOP_LogicalNot || u->op == UOP_BitNot) { CheckTreeRules(t, u->operand, line); return; }
            if (u->op == UOP_Take || u->op == UOP_TryTake) { NO("a 'take'"); return; }
            if (u->op == UOP_TryDelete) { NO("a 'try delete'"); return; }
            break;
        }
        case EK_ConditionalExpr: CheckTreeRules(t, ((FcConditionalExpr*)e)->condition, line); CheckTreeRules(t, ((FcConditionalExpr*)e)->then, line); CheckTreeRules(t, ((FcConditionalExpr*)e)->otherwise, line); return;
        case EK_NewExpr: for (i = 0; i < ((FcNewExpr*)e)->args->count; i++) CheckTreeRules(t, (FcExpr*)((FcNewExpr*)e)->args->items[i], line); return;
        case EK_IsOfExpr: CheckTreeRules(t, ((FcIsOfExpr*)e)->operand, line); return;
        case EK_TypeCoerceExpr: CheckTreeRules(t, ((FcTypeCoerceExpr*)e)->operand, line); return;
        case EK_ArrayLiteralExpr: for (i = 0; i < ((FcArrayLiteralExpr*)e)->elements->count; i++) CheckTreeRules(t, (FcExpr*)((FcArrayLiteralExpr*)e)->elements->items[i], line); return;
        case EK_LambdaExpr: {
            FcLambdaExpr* inner = (FcLambdaExpr*)e;
            if (inner->expressionBody && inner->onTarget == NULL) { CheckTreeRules(t, ((FcReturnStmt*)inner->body->statements->items[0])->value, line); return; }
            NO("a lambda with a block or 'on' (a nested lambda is a tree too: 'x => expression')");
            return;
        }
        case EK_AssignExpr: NO("an assignment"); return;
        case EK_CatchExpr: NO("a 'catch'"); return;
        case EK_IncDecExpr: NO("'++' or '--'"); return;
        default: break;
    }
    {
        const char* name = fcExprKindNames[e->kind];
        FcBuf b = {0};
        const char* p;
        fcBufStr(&b, "this expression (");
        /* GetType().Name.Replace("Expr", "") */
        for (p = name; *p; ) { if (strncmp(p, "Expr", 4) == 0) p += 4; else fcBufChar(&b, *p++); }
        fcBufChar(&b, ')');
        NO(fcBufDone(TC_, &b));
    }
#undef NO
}
static const FcST* InferTreeArg(FcTC* t, FcExpr* arg, FcLambdaParam* param, FcDict* map, int line) {
    FcLambdaSignature shape;
    const FcST* shapeType;
    FcLambdaExpr* lambda;
    if (param->byRef || !param->type || !param->type->lambdaSignature || !param->type->lambdaSignature->isExpression) return NULL;
    shape = *param->type->lambdaSignature;
    shape.isExpression = false;
    shapeType = DeclaredLambda(t, &shape, map);
    /* an open return type (R lambda expression<T>, R not bound yet): the tree's body gives it, as for a plain lambda (InferCall) */
    {
        void* found;
        if (shapeType && shapeType->kind == STK_Lambda && shape.returnTypeName && map && fcDictTry(map, shape.returnTypeName, &found) && (const FcST*)found == ST_DYNAMIC) {
            FcST* r = stCopy(TC_, shapeType); r->ret = NULL; shapeType = r;
        }
    }
    if (!(arg->kind == EK_LambdaExpr && ((FcLambdaExpr*)arg)->expressionBody && ((FcLambdaExpr*)arg)->onTarget == NULL)) {
        if (arg->kind != EK_LambdaExpr) {
            const FcST* passedOn = Infer(t, arg);
            if (passedOn->kind == STK_Class && streq0(passedOn->cls, "LambdaExpression")) return passedOn;
        }
        ReportError(t, TC_ExpressionTreeCode, TF(t, "'%s' is an expression tree: it takes a lambda written here with an expression body ('x => ...') or a tree (LambdaExpression), not %s", param->name,
            arg->kind == EK_LambdaExpr ? "a lambda with a block" : "a value"), line);
        return InferExpected(t, arg, shapeType);
    }
    lambda = (FcLambdaExpr*)arg;
    fcSetAdd(t->rr->treeLambdas, lambda);
    CheckTreeRules(t, ((FcReturnStmt*)lambda->body->statements->items[0])->value, line);
    {
        FcDict* saved = t->treeTypes;
        const FcST* r;
        t->treeTypes = t->rr->treeTypes;
        FC_TRY(TC_) {
            r = InferExpected(t, arg, shapeType);
        } FC_CATCH(TC_) {
            t->treeTypes = saved;
            fcRethrow(TC_);
        } FC_END_TRY;
        t->treeTypes = saved;
        return r;
    }
}

/* ---- lambdas ---- */
static const FcST* InferLambdaCore(FcTC* t, FcLambdaExpr* lam, const FcST* expected);
static const FcST* InferLambda(FcTC* t, FcLambdaExpr* lam, const FcST* expected) {
    bool previous = t->inLambda, previousBound = t->inBoundLambda;
    const FcST* previousThis = t->thisType;
    const FcST* r;
    if (lam->onTarget != NULL) t->thisType = Infer(t, lam->onTarget);
    if (lam->onTarget != NULL && t->thisType->kind == STK_Class && FirstRefParam(lam->params) != NULL && IsActorClass(t, t->thisType->cls))
        ReportOnce(t, TC_RefAwayCode, TF(t, "The lambda has the 'ref' parameter '%s' and is bound to the actor '%s': called in another thread it runs in the actor's, and a variable of that thread cannot go there "
            "(an ArgumentException) - let it return the value", FirstRefParam(lam->params)->name, S_(t, t->thisType)), lam->h.line, false);
    t->inLambda = true;
    t->inBoundLambda |= lam->onTarget != NULL;
    {
        FcList* narrows = NarrowsAside(t);   /* (a lambda runs at another time: no narrowing of the code around it) */
        FcList* along = t->lambdaNarrows;
        t->narrows = narrows;
        t->lambdaNarrows = LambdaNarrows(t, lam);
        t->narrows = NULL;
        r = InferLambdaCore(t, lam, expected);
        t->lambdaNarrows = along;
        NarrowsBack(t, narrows);
    }
    t->inLambda = previous; t->inBoundLambda = previousBound; t->thisType = previousThis;
    return r;
}
/* ContextTypeParam: the name of the open type parameter `type` stands for when that name means it at the lambda's place too - a type parameter of
 * the method the lambda is written in ("$k@") or of its class ("$k@Box"), not shadowed, and the lambda not bound to another object with 'on' (whose
 * type arguments are not the ones of `this`). `(T x)` written there is checked against the type argument the object or the call got (GuardLocalType
 * with the type parameter); a T of some other class or method is not T here and stays open (NULL). */
static const char* ContextTypeParam(FcTC* t, const FcST* type) {
    const char* tp = type->typeParam;
    const char* at;
    const char* name = NULL;
    FcList* params;
    int k;
    if (tp == NULL || tp[0] != '$' || (at = strchr(tp, '@')) == NULL || t->inBoundLambda) return NULL;
    k = atoi(tp + 1);
    if (at[1] == 0) params = t->bodyTypeParams;
    else params = t->cls && streq0(at + 1, t->cls->name) ? t->cls->typeParams : NULL;
    if (params && k >= 0 && k < params->count) name = ((FcTypeParam*)params->items[k])->name;
    return name && streq0(TypeParamRef(t, name), tp) ? name : NULL;
}
/* ContextTypeArg: a type argument of the class a parameter takes from its target (`lambda<List<int>>`), as it would be written; NULL when it cannot be */
static FcTypeRef* ContextTypeArg(FcTC* t, const FcST* type);
/* a class with a type argument whose unit is not known here, at any depth */
static bool UnitOpenInside(const FcST* type, int depth) {
    int i;
    if (type->kind != STK_Class || type->args == NULL || depth > 8) return false;
    for (i = 0; i < type->args->count; i++) {
        const FcST* arg = (const FcST*)type->args->items[i];
        if (UnitOpen(arg) || UnitOpenInside(arg, depth + 1)) return true;
    }
    return false;
}
/* ContextParamType: the declaration an untyped parameter of a lambda gets from the lambda type of its target (`int lambda<string> g = s => ...`),
 * written as the type `(string s)` would be - the compiler gives it the same entry: the conversion of a number or a string (with its width: `int[16]`,
 * `int[8]`, `byte`, `float[32]`), the check of a class (with its type arguments: `List<int>`), an enum, an array (`int[]`: arrayRank, which the
 * compiler makes the ranks of `(int a[])`), the number of parameters of a lambda (`lambda<lambda<int>>`: `(lambda<int> g)`), the unit, a type
 * parameter of the place (ContextTypeParam). NULL: nothing to check (any, a T that is not the T of the place, a selector) - the parameter stays as it
 * is. A number without a unit is unitless, as `(int x)` is, unless it was declared ': any' (`Box<int : any>`) or its unit is not known here (the run time
 * has it: `ListOf(u!int).Where(x => ...)`). */
static FcTypeRef* ContextParamType(FcTC* t, const FcST* type) {
    FcTypeRef* r;
    const char* name;
    int ranks = 0, plainRanks = 0;
    bool frozen = false;
    bool inferred = true;   /* (its unit may be one that is not known here) */
    if (type == NULL) return NULL;
    while (type->kind == STK_Array) {
        if (type->element == NULL) return NULL;
        inferred = !type->closedArray && !type->argBits;
        if (type->frozen) frozen = true; else if (!frozen) plainRanks++;
        type = type->element;
        ranks++;
    }
    switch (type->kind) {
        case STK_Int: name = "int"; break;
        case STK_Float: name = "float"; break;
        case STK_Word: name = "word"; break;
        case STK_Bool: name = "bool"; break;
        case STK_Char: name = "char"; break;
        case STK_String: name = "string"; break;
        case STK_Enum: name = type->cls; break;
        case STK_Class: name = type->cls; break;
        case STK_Lambda: name = type->lambdaShape && type->paramCount >= 0 && ranks == 0 ? "lambda" : NULL; break;
        case STK_Dynamic: name = ContextTypeParam(t, type); break;
        default: name = NULL; break;
    }
    if (name == NULL) return NULL;
    r = fcTcTypeRef(t, name, FC_NULL_INT);
    r->arrayRank = ranks;
    if (frozen) { r->frozen = -1; r->plainRanks = plainRanks; }
    if (type->kind == STK_Lambda) {
        FcLambdaSignature* signature = (FcLambdaSignature*)fcAlloc(TC_, sizeof *signature);
        int i;
        signature->paramTypeNames = fcListNew(TC_);
        signature->selectorKind = "member";
        for (i = 0; i < type->paramCount; i++) fcListAdd(TC_, signature->paramTypeNames, (void*)(i < 32 && ((type->refs >> i) & 1u) ? "ref any" : "any"));
        if (type->refs != 0) {   /* (which of them are `ref` is checked: their types say it - an unknown one takes every type) */
            signature->paramTypes = fcListNew(TC_);
            for (i = 0; i < type->paramCount; i++) fcListAdd(TC_, signature->paramTypes, SigParamRef(t, NULL, i < 32 && ((type->refs >> i) & 1u)));
        }
        r->lambdaSignature = signature;
        return r;
    }
    if (type->kind == STK_Class && UnitOpenInside(type, 0)) r->anyArgs = true;   /* (`List<int>` or `List<int : cm>`: only the run time knows - `generic List`) */
    else if (type->kind == STK_Class && type->args != NULL) {
        int i;
        r->typeArgs = fcListNew(TC_);
        for (i = 0; i < type->args->count; i++) {
            FcTypeRef* arg = ContextTypeArg(t, (const FcST*)type->args->items[i]);
            if (arg == NULL) return NULL;
            fcListAdd(TC_, r->typeArgs, arg);
        }
        r->typeArgCount = r->typeArgs->count;
    }
    if (type->kind == STK_Int && type->raw) { r->bitWidth = 8; r->isUnsigned = true; }
    else if (type->kind == STK_Int && (type->wide == 32 || type->wide == 64)) r->bitWidth = type->wide;
    else if (type->kind == STK_Int && (type->bits == 8 || type->bits == 16)) r->bitWidth = type->bits;
    else if (type->kind == STK_Float && (type->bits == 8 || type->bits == 16 || type->bits == 32)) r->bitWidth = type->bits;
    if ((type->kind == STK_Int || type->kind == STK_Float) && !type->raw && type->unit != NULL && !fcUIsUnitless(type->unit)) {
        const char* text = DemandTextOf(t, type->unit);
        if (text == NULL) return NULL;
        r->unit = type->unitIsDimension ? TF(t, "any %s", text) : text;
    } else if ((type->kind == STK_Int || type->kind == STK_Float) && !type->raw && type->unit == NULL && (type->anyUnit || inferred)) {   /* (an array written `float ys[]`: numbers without a unit) */
        if (ranks > 0 && !type->anyUnit) return NULL;   /* (`[u!int]`: an `int[]` or an `int : cm[]`, only the run time knows) */
        r->unit = "any";
    }
    r->nonNull = type->nul == NUL_Defined && !type->da && (type->kind == STK_Int || type->kind == STK_Float || type->kind == STK_Bool || type->kind == STK_Word || type->kind == STK_Char);
    return r;
}
static FcTypeRef* ContextTypeArg(FcTC* t, const FcST* type) {
    /* 'any' (or a type the checker does not know) is the type argument that names no type; an array, a lambda: what the run time does not check either */
    if (type->kind == STK_Dynamic && type->typeParam == NULL) return fcTcTypeRef(t, "any", FC_NULL_INT);
    if (type->kind == STK_Array || type->kind == STK_Lambda || type->kind == STK_Undefined || type->kind == STK_Object) return NULL;
    {
        FcTypeRef* r = ContextParamType(t, stNoDa(TC_, type));
        if (r != NULL) r->nonNull = type->da;
        return r;
    }
}
/* what a `return` of a lambda gives is what its target says (a class, an array): the call has nothing to check */
static bool ResultProven(FcTC* t, const FcST* value, const FcST* target) {
    if (value->kind == STK_Undefined) return true;
    if (target->kind == STK_Class) return !fcGuardNeeded(t, value, target);
    return value->kind == STK_Array && value->closedArray && !value->elemBits && value->element != NULL && target->element != NULL && stIsNumber(value->element)
        && stEq(value->element, target->element) && !AnyUnitDiffers(value->element, target->element);
}
static const FcST* InferLambdaCore(FcTC* t, FcLambdaExpr* lam, const FcST* expected) {
    bool resultProven;
    bool toTarget = t->lambdaToTarget;
    bool anyLoose = t->anyArgsLoose;
    FcList* context = expected && expected->kind == STK_Lambda && expected->params && expected->params->count == lam->params->count ? expected->params : NULL;
    const FcST* expectedReturn = expected && expected->kind == STK_Lambda && expected->ret && expected->ret->kind != STK_Undefined ? expected->ret : NULL;
    FcList* parameterTypes = fcListNew(TC_);
    const FcST* previousReturn;
    FcTypeRef* previousReturnRef;
    FcList* previousCollected;
    const FcStmt* previousExprReturn;
    bool previousInLambda, previousLambdaUndefined, previousPlainReturn;
    FcList* previousNotes;
    FcDict* previousPlain;
    FcList* returns;
    FcDict* outerCopies;
    FcResolvedRef* lamRef;
    FcList* values;
    const FcST* returned;
    bool anyDefault = false, refLoose = t->refLoose;
    unsigned refs = 0;
    int i;
    t->lambdaToTarget = false;
    t->refLoose = false;
    t->anyArgsLoose = false;   /* (a lambda inside the body: its own target) */
    for (i = 0; i < lam->params->count; i++) {
        FcLambdaParam* p = (FcLambdaParam*)lam->params->items[i];
        const FcST* declared = Declared(t, p->type, p->arrayRanks->count, NULL);
        bool wantRef = context != NULL && i < 32 && ((expected->refs >> i) & 1u) != 0;
        if (p->byRef && i < 32) refs |= 1u << i;
        if (context && wantRef != p->byRef) {
            /* (`ref` is written on both sides: without it `x => { x++ }` would look like a lambda that changes its own copy) */
            ReportError(t, TC_ArgumentCode, wantRef ? TF(t, "The lambda gets the variable for its parameter '%s' by 'ref' ('%s'): write '(ref %s) => ...' - what it stores there changes the variable of the caller", p->name, S_(t, expected), p->name)
                : TF(t, "Parameter '%s' of the lambda is a 'ref' parameter, but the lambda is called with a value%s", p->name, toTarget ? TF(t, " ('%s') - 'ref' stands on both sides or on none", S_(t, expected)) : ""), lam->h.line);
            if (p->type == NULL) fcDictRemove(t->rr->contextParamTypes, p);
            fcListAdd(TC_, parameterTypes, declared ? (void*)declared : context->items[i]);
            continue;
        }
        if (declared) {
            const char* why = NULL;
            if (wantRef) {
                bool fits;
                t->refLoose = refLoose;
                fits = LambdaRefFits(t, (const FcST*)context->items[i], declared, 0, &why);
                t->refLoose = false;
                if (!fits)
                    ReportError(t, TC_ArgumentCode, TF(t, "Parameter '%s' of the lambda is of type 'ref %s', but the lambda is called with 'ref %s'%s - a 'ref' parameter has the same type on both sides: the lambda reads and writes the variable",
                        p->name, S_(t, declared), S_(t, (const FcST*)context->items[i]), why ? TF(t, " (%s)", why) : ""), lam->h.line);
            } else if (context && !(toTarget && !anyLoose ? LambdaParamTakes(t, (const FcST*)context->items[i], declared, REL_VALUE, 0, &why)   /* (a lambda type: TYPING 3.3) */
                    : TypeFitsAt(t, (const FcST*)context->items[i], declared, REL_VALUE, 0, &why)))   /* (the values of 'await on', 'fire on': an argument, checked when it is called) */
                ReportError(t, TC_ArgumentCode, TF(t, "Parameter '%s' of the lambda is of type '%s', but the lambda is called with '%s'%s", p->name, S_(t, declared), S_(t, (const FcST*)context->items[i]),
                    why ? TF(t, ": %s - a lambda takes at least what it is called with (lambda types are '<in P..., out R>')", why) : ""), lam->h.line);
            fcListAdd(TC_, parameterTypes, (void*)declared);
        } else if (context) {
            FcTypeRef* contextType;
            fcListAdd(TC_, parameterTypes, context->items[i]);
            /* the type of the target is the parameter's declaration (12-lambdas.md): compiled like `(string s)`; a lambda without a typed target (the
             * arguments of 'await on', of a post to the globals) keeps its parameters as they are */
            if (p->type == NULL && p->arrayRanks->count == 0) {
                if (toTarget && (contextType = ContextParamType(t, (const FcST*)context->items[i])) != NULL) {
                    fcDictPut(t->rr->contextParamTypes, p, contextType);
                    if (p->byRef && ((contextType->bitWidth != FC_NULL_INT && contextType->bitWidth != 64) || (contextType->unit != NULL && !UnitOpen((const FcST*)context->items[i]))) && contextType->arrayRank == 0)
                        /* (the resolver makes the stores of a `ref` parameter from its written type: they keep the width and the unit of the variable) */
                        ReportError(t, TC_ArgumentCode, TF(t, "Write the type of the 'ref' parameter '%s' of the lambda (it has a width or a unit): what is stored through it is checked by the written type",
                            p->name), lam->h.line);
                }
                else fcDictRemove(t->rr->contextParamTypes, p);
            }
        } else {
            if (!(expected && expected->kind == STK_Lambda))
                Report(t, TC_UntypedCode, TF(t, "Parameter '%s' of the lambda has no type and is assumed to be 'any'. Please add a type (use 'any' if every type is allowed).", p->name), lam->h.line);
            fcListAdd(TC_, parameterTypes, (void*)ST_DYNAMIC);
            if (p->type == NULL) fcDictRemove(t->rr->contextParamTypes, p);
        }
    }
    previousReturn = t->returnType;
    previousReturnRef = t->returnTypeRef;
    t->returnTypeRef = NULL;
    previousCollected = t->collectedReturns;
    previousNotes = t->retNotes;
    previousPlain = t->plainParams;
    t->retNotes = NULL;
    t->plainParams = NULL;
    t->returnType = expectedReturn;
    previousExprReturn = t->exprReturn;
    previousInLambda = t->returnInLambda;
    t->narrows = t->lambdaNarrows; t->lambdaNarrows = NULL;
    t->exprReturn = lam->expressionBody && lam->body && lam->body->statements->count > 0 ? (const FcStmt*)lam->body->statements->items[0] : NULL;
    t->returnInLambda = true;
    previousPlainReturn = t->returnPlain;
    t->returnPlain = expectedReturn != NULL && expected->plainResult;
    previousLambdaUndefined = t->lambdaUndefined;
    t->lambdaUndefined = expected && expected->kind == STK_Lambda && expected->ret && expected->ret->kind == STK_Undefined;
    returns = fcListNew(TC_);
    for (i = 0; i < lam->params->count; i++) CheckDefaultValue(t, (FcLambdaParam*)lam->params->items[i]);
    t->collectedReturns = returns;
    Push(t);
    for (i = 0; i < lam->params->count; i++) {
        FcLambdaParam* p = (FcLambdaParam*)lam->params->items[i];
        FcTypeRef* given = p->type != NULL && !fcTrIsInferred(p->type) ? p->type : (FcTypeRef*)fcDictGet(t->rr->contextParamTypes, p);
        Declare(t, p->name, (const FcST*)parameterTypes->items[i]);
        DeclareParam(t, p, given != NULL || p->type != NULL ? given : GuardTypeOf(t, (const FcST*)parameterTypes->items[i]));
    }
    outerCopies = t->implicitCopies;
    t->implicitCopies = NULL;
    lamRef = (FcResolvedRef*)fcDictGet(t->refs, lam);
    if (lamRef && lamRef->kind == RR_LambdaCaptures && lamRef->implicitNames && lamRef->implicitNames->count > 0) {
        t->implicitCopies = fcDictNew(TC_, FC_KEY_STR);
        for (i = 0; i < lamRef->implicitNames->count; i++) fcSetAdd(t->implicitCopies, lamRef->implicitNames->items[i]);
        if (fcSetAdd(&t->reportedLambdas, lam))
            for (i = 0; i < lamRef->implicitNames->count; i++) {
                const char* name = (const char*)lamRef->implicitNames->items[i];
                FcSKind k = Lookup(t, name)->kind;
                const char* deep = k == STK_Class || k == STK_Object || k == STK_Array || k == STK_Dynamic
                    ? " If it holds an object or an array, the copy is deep, with everything it owns: what the lambda gives back of it belongs to the copy and dies with it - pass the object as a parameter of the lambda to use it itself." : "";
                Report(t, TC_ImplicitCaptureCode, TF(t, "The lambda uses '%s' of the code around it: it gets a copy of it, made with the lambda - a change does not reach '%s' outside, and a later change outside is not seen.%s Write 'taking %s' where it is used (a copy), 'handover %s' (moved into the lambda), or bind an object with 'on'.",
                    name, name, deep, name, name), lam->h.line);
            }
    }
    {
        bool outerSelector = t->inSelector;
        t->inSelector = expected != NULL && expected->kind == STK_Lambda && expected->selector;
        for (i = 0; i < lam->body->statements->count; i++) {
            KillStmt(t, (FcStmt*)lam->body->statements->items[i]);
            Check(t, (FcStmt*)lam->body->statements->items[i]);
        }
        t->inSelector = outerSelector;
    }
    t->implicitCopies = outerCopies;
    Pop(t);
    t->returnType = previousReturn;
    t->exprReturn = previousExprReturn;
    t->returnInLambda = previousInLambda;
    t->returnPlain = previousPlainReturn;
    t->lambdaUndefined = previousLambdaUndefined;
    t->returnTypeRef = previousReturnRef;
    t->collectedReturns = previousCollected;
    t->retNotes = previousNotes;
    t->plainParams = previousPlain;
    values = fcListNew(TC_);
    for (i = 0; i < returns->count; i++) if (((const FcST*)returns->items[i])->kind != STK_Undefined) fcListAdd(TC_, values, returns->items[i]);
    if (expectedReturn) returned = expectedReturn;
    else if (values->count == 0) returned = ST_UNDEFINED;
    else { const FcST* joined = Join(t, values, NULL); returned = stIsDynamic(joined) ? NULL : joined; }
    if (expectedReturn == NULL && returned != NULL && stIsNumber(returned) && returned->unit) fcDictPut(&t->lambdaNumbers, lam, (void*)returned);   /* (LiteralLambdaUnits) */
    {   /* (what the lambda itself gives - not what its target says: the lambda carries it at run time, rr->lambdaResults) */
        FcTypeRef* own = NULL;
        if (values->count == 0) own = fcTcTypeRef(t, "undefined", FC_NULL_INT);
        else {
            const FcST* joined = Join(t, values, NULL);
            if (!stIsDynamic(joined) && joined->typeParam == NULL) {
                if (joined->kind == STK_Char || joined->kind == STK_String || joined->kind == STK_Word)
                    own = fcTcTypeRef(t, joined->kind == STK_Char ? "char" : joined->kind == STK_String ? "string" : "word", FC_NULL_INT);
                else if (joined->kind == STK_Int || joined->kind == STK_Float) {   /* (its unit, where it is known; `:any`: only the call says it) */
                    own = fcTcTypeRef(t, joined->kind == STK_Int ? "int" : "float", FC_NULL_INT);
                    if (joined->unit == NULL || joined->anyUnit) own->unit = "any";
                    else if (!fcUIsUnitless(joined->unit)) own->unit = joined->unitIsDimension ? TF(t, "any %s", fcUText(TC_, joined->unit)) : fcUText(TC_, joined->unit);
                }
                else own = GuardTypeOf(t, joined);
            }
        }
        if (own) fcDictPut(t->rr->lambdaResults, lam, own); else fcDictRemove(t->rr->lambdaResults, lam);
    }
    resultProven = expectedReturn != NULL && (expectedReturn->kind == STK_Class || expectedReturn->kind == STK_Array);
    for (i = 0; i < returns->count && resultProven; i++) if (!ResultProven(t, (const FcST*)returns->items[i], expectedReturn)) resultProven = false;
    for (i = 0; i < lam->params->count; i++) if (((FcLambdaParam*)lam->params->items[i])->defaultValue) anyDefault = true;
    if (anyDefault) {
        /* (a lambda with default values takes from the number of the parameters without one up to all of them: CallLambda checks that range) */
        FcST* r = stCopy(TC_, stLambdaOf(TC_, -1, returned, parameterTypes));
        r->refs = refs;
        r->required = 1;
        for (i = 0; i < lam->params->count; i++) if (((FcLambdaParam*)lam->params->items[i])->defaultValue == NULL) r->required++;
        return r;
    }
    {
        const FcST* r = stLambdaOf(TC_, lam->params->count, returned, parameterTypes);
        if (refs != 0 || resultProven) { FcST* w = stCopy(TC_, r); w->refs = refs; w->resultProven = resultProven; r = w; }
        return r;
    }
}

static const FcST* CommonBase(FcTC* t, FcList* types);
/* Two arrays of one type: their elements are as defined as those of the less defined one, at every depth (`[["a"], [undefined]]`: stEq does not look at it) */
static const FcST* MeetElements(FcTC* t, const FcST* a, const FcST* b) {
    static const int sure[] = { 1, 3, 2, 0 };   /* (by FcNull: unknown, defined, inferred, may be undefined) */
    const FcST* element;
    FcST* r;
    if (a == b || a->kind != STK_Array || b->kind != STK_Array || !a->element || !b->element) return a;
    element = MeetElements(t, a->element, b->element);
    if (sure[b->element->nul] < sure[element->nul]) {
        FcST* e = stCopy(TC_, element);
        e->nul = b->element->nul; e->pin = b->element->pin;
        element = e;
    }
    if (element == a->element) return a;
    r = stCopy(TC_, a);
    r->element = element;
    return r;
}
static const FcST* Join(FcTC* t, FcList* types, FcExpr* site) {
    FcList* known = fcListNew(TC_);
    const FcST* first;
    bool all, anyUnit = false;   /* (one of them is `int : any`: so is what they have in common) */
    int i;
    for (i = 0; i < types->count; i++) if (((const FcST*)types->items[i])->kind != STK_Undefined) { fcListAdd(TC_, known, types->items[i]); if (stIsNumber((const FcST*)types->items[i]) && ((const FcST*)types->items[i])->anyUnit) anyUnit = true; }
    if (known->count == 0) return ST_DYNAMIC;
    for (i = 0; i < known->count; i++) if (stIsDynamic((const FcST*)known->items[i])) return ST_DYNAMIC;
    first = (const FcST*)known->items[0];
    if (stIsNumber(first))   /* (`int[16]` and `int` have `int` in common, whichever comes first) */
        for (i = 1; i < known->count; i++) {
            const FcST* k = (const FcST*)known->items[i];
            if (k->kind == first->kind && (k->bits != first->bits || k->wide != first->wide || k->raw != first->raw)) {
                FcST* plain = stCopy(TC_, first);
                plain->bits = 0; plain->raw = false; plain->wide = k->wide > first->wide ? k->wide : first->wide;
                first = plain;
            }
        }
    for (all = true, i = 0; i < known->count; i++) if (!stEq((const FcST*)known->items[i], first)) all = false;
    if (all) for (i = 0; i < known->count; i++) first = MeetElements(t, first, (const FcST*)known->items[i]);
    if (all) return anyUnit && !first->anyUnit ? stWithAnyUnit(TC_, first) : first;
    for (all = true, i = 0; i < known->count; i++) { const FcST* k = (const FcST*)known->items[i]; if (!(stIsNumber(k) && k->kind == first->kind)) all = false; }
    if (all) return anyUnit ? stWithAnyUnit(TC_, first) : stWithUnit(TC_, first, NULL, false);
    for (all = true, i = 0; i < known->count; i++) if (!stIsNumber((const FcST*)known->items[i])) all = false;
    if (all) return anyUnit ? stWithAnyUnit(TC_, ST_FLOAT) : ST_FLOAT;
    for (all = true, i = 0; i < known->count; i++) { FcSKind k = ((const FcST*)known->items[i])->kind; if (k != STK_Class && k != STK_Object) all = false; }
    if (all) {
        bool allClass = true;
        const FcST* common;
        for (i = 0; i < known->count; i++) if (((const FcST*)known->items[i])->kind != STK_Class) allClass = false;
        if (allClass && (common = CommonBase(t, known)) != NULL) return common;
        return ST_OBJECT;
    }
    if (site) {
        FcList* texts = fcListNew(TC_);
        for (i = 0; i < known->count; i++) fcListAdd(TC_, texts, (void*)S_(t, (const FcST*)known->items[i]));
        fcDictPut(&t->mixedJoins, site, (void*)fcJoinDistinct(t, texts, ", "));
    }
    return ST_DYNAMIC;
}
/* ---- the common type of `c ? a : b` and `a ?? b` (SPEC 5.10.3; DECISIONS "Lücken der Typisierung", 1) ----
 * Two values become one number type, and the value is really converted at the end of its branch (what the expression gives is what its type says): an int and
 * a float a float, of two widths the longer one (`int[32]` beside an `int` of 64 bits: `int`; `int[64]` beside an `int` of 32: `int[64]`), a word and an int
 * an int where it holds every word, else a float; a char beside a number is its code. Two units of one dimension: as for `a + b` - of two whole numbers the
 * finer one, else the one of the first. Classes: the common base or interface. Everything else has no type in common: `any`. */
static int JoinWidth(const FcST* x, int program) {
    int w = x->raw ? 8 : x->bits ? x->bits : x->kind == STK_Int ? x->wide : 0;
    return w ? w : program > 0 ? program : 64;
}
static const FcST* JoinInts(FcTC* t, const FcST* a, const FcST* b) {
    int program = t->programIntWidth > 0 ? t->programIntWidth : 64, wa = JoinWidth(a, program), wb = JoinWidth(b, program), w = wa > wb ? wa : wb;
    FcST* r;
    if (a->raw && b->raw) return a;
    r = stCopy(TC_, a->raw ? b : a);
    r->raw = false;
    if (a->raw != b->raw && w == 8) w = program;   /* (a byte beside an `int[8]`: neither holds the other) */
    r->bits = w == program ? 0 : w;
    r->wide = w == program ? (a->wide == w || b->wide == w ? w : 0) : w >= 32 ? w : 0;
    return r;
}
static const FcST* JoinFloats(FcTC* t, const FcST* a, const FcST* b) {
    int program = t->programFloatWidth > 0 ? t->programFloatWidth : 64;
    int wa = a->kind == STK_Float ? JoinWidth(a, program) : program, wb = b->kind == STK_Float ? JoinWidth(b, program) : program, w = wa > wb ? wa : wb;
    FcST* r = stCopy(TC_, a->kind == STK_Float ? a : b);
    r->bits = w == program ? 0 : w;
    return r;
}
static void JoinConvert(FcTC* t, FcExpr* e, const FcST* have, const FcST* to, const FcU* unit) {
    const char* demand = NULL;
    bool code = to->kind == STK_Int && (have->kind == STK_Char || have->kind == STK_Word);
    int wide = 0;
    if (have->kind == STK_Char && to->kind == STK_Float) code = true;
    if (code) fcDictPut(t->rr->widenChars, e, (void*)1); else fcDictRemove(t->rr->widenChars, e);
    if (to->kind == STK_Word && have->kind != STK_Word) fcDictPut(t->rr->wordLiterals, e, (void*)1); else fcDictRemove(t->rr->wordLiterals, e);
    if (to->kind == STK_Int && !to->raw && have->kind != STK_Undefined && JoinWidth(to, t->programIntWidth) != JoinWidth(have, t->programIntWidth)
        && (to->wide > t->programIntWidth || (have->wide && !to->wide))) wide = JoinWidth(to, t->programIntWidth);
    if (wide) fcDictPut(t->rr->checkWidths, e, (void*)(intptr_t)(1 + (wide | 4 << 8))); else fcDictRemove(t->rr->checkWidths, e);
    if (unit != NULL && (have->unit == NULL || !fcUEquals(have->unit, unit))) demand = DemandTextOf(t, unit);
    if (to->kind == STK_Float && (demand || have->kind != STK_Float)) demand = demand ? TF(t, "#%s", demand) : "#any";
    if (demand) fcDictPut(t->rr->unitChecks, e, (void*)demand); else fcDictRemove(t->rr->unitChecks, e);
}
static bool JoinIsNumber(const FcST* x) { return stIsNumber(x) || x->kind == STK_Word || x->kind == STK_Char; }
/* a number that a word holds: a byte, a constant, a value proven to be in its range */
static bool JoinFitsWord(FcTC* t, const FcST* x, FcExpr* e) {
    double lo, hi, wlo, whi;
    if (x->kind == STK_Float || (x->unit != NULL && !fcUIsUnitless(x->unit))) return false;
    return NumberRange(t, e, &lo, &hi, 0) && NumberTypeRange(t, ST_WORD, &wlo, &whi) && lo >= 0 && hi <= whi;
}
static bool InBits(FcTC* t, const FcExpr* e) { uint64_t v; bool pattern = false; return PatternBits(t, e, 64, &v, &pattern) && pattern; }   /* (a hexadecimal or binary literal, `~` of one) */
static const FcST* JoinNumbers(FcTC* t, const FcST* a, const FcST* b, FcExpr* ea, FcExpr* eb) {
    const FcST* r;
    const FcST* ka = a->kind == STK_Char ? stWithUnit(TC_, ST_INT, FC_UNITLESS, false) : a;
    const FcST* kb = b->kind == STK_Char ? stWithUnit(TC_, ST_INT, FC_UNITLESS, false) : b;
    const FcU* unit = NULL;
    /* (`dark ? color : 0xFF202020`, `color ?? 0xFF202020`: a literal takes the width of the other value, SPEC 1.1a) */
    if (a->kind == STK_Int && b->kind == STK_Int) {
        int program = t->programIntWidth > 0 ? t->programIntWidth : 64;
        if (!a->raw && JoinWidth(a, program) < 64 && !IsConstantValue(ea) && InBits(t, eb) && TakesPattern(t, eb, JoinWidth(a, program), false)) kb = b = ka;
        else if (!b->raw && JoinWidth(b, program) < 64 && !IsConstantValue(eb) && InBits(t, ea) && TakesPattern(t, ea, JoinWidth(b, program), false)) ka = a = kb;
    }
    if (a->kind == STK_Word || b->kind == STK_Word) {
        const FcST* other = a->kind == STK_Word ? kb : ka;
        if (other->kind == STK_Word || JoinFitsWord(t, other, a->kind == STK_Word ? eb : ea)) r = ST_WORD;
        else if (other->kind == STK_Int && JoinWidth(other, t->programIntWidth) > (t->programWordWidth > 0 ? t->programWordWidth : 64)) r = other;
        else r = stWithUnit(TC_, ST_FLOAT, other->unit, other->unitIsDimension);
        if (r != ST_WORD && other->anyUnit) r = stWithAnyUnit(TC_, r);
        else if (r != ST_WORD && (other->unit == NULL || !fcUIsUnitless(other->unit))) r = stWithUnit(TC_, r, NULL, false);
    } else {
        r = ka->kind == STK_Int && kb->kind == STK_Int ? JoinInts(t, ka, kb) : JoinFloats(t, ka, kb);
        if (ka->anyUnit || kb->anyUnit) r = stWithAnyUnit(TC_, r);
        else if (ka->unit == NULL || kb->unit == NULL || ka->unitIsDimension || kb->unitIsDimension)
            r = stWithUnit(TC_, r, ka->unit && kb->unit && fcUEquals(ka->unit, kb->unit) && ka->unitIsDimension == kb->unitIsDimension ? ka->unit : NULL, ka->unitIsDimension && kb->unitIsDimension);
        else if (fcUEquals(ka->unit, kb->unit)) r = stWithUnit(TC_, r, ka->unit, false);
        else if (fcUCompatible(ka->unit, kb->unit) && !fcUIsUnitless(ka->unit)) {
            unit = r->kind == STK_Int ? fcUFiner(ka->unit, kb->unit) : ka->unit;
            r = stWithUnit(TC_, r, unit, false);
        } else r = stWithUnit(TC_, r, NULL, false);   /* (another dimension, a unit and none: each value keeps its own, where any unit is taken - NoteUnitMix) */
        if (r->unit == NULL) r = stWithUnit(TC_, r, NULL, false);
    }
    JoinConvert(t, ea, a, r, unit);
    JoinConvert(t, eb, b, r, unit);
    return r;
}
/* Two values in units that nothing converts into each other (`c ? 1m : 2s`, `c ? 1m : 2`): there is no common type; fine where the target takes any unit, else an
 * error, in lax mode too (DECISIONS "Lücken der Typisierung", the owner on 26 Dec 2026). The target is known later than the value: said at the end. */
static void NoteUnitMix(FcTC* t, const FcST* a, const FcST* b, FcExpr* site) {
    const FcU* ua = a->kind == STK_Char || a->kind == STK_Word ? FC_UNITLESS : a->unit;
    const FcU* ub = b->kind == STK_Char || b->kind == STK_Word ? FC_UNITLESS : b->unit;
    FcUnitMix* mix;
    if (ua == NULL || ub == NULL || (stIsNumber(a) && a->anyUnit) || (stIsNumber(b) && b->anyUnit) || fcUCompatible(ua, ub)
        || (fcUIsUnitless(ua) && ub->u.unitlessConverter != NULL) || (fcUIsUnitless(ub) && ua->u.unitlessConverter != NULL)) { fcDictRemove(&t->unitMixes, site); return; }
    mix = (FcUnitMix*)fcAlloc(TC_, sizeof *mix);
    mix->source = t->source; mix->line = site->line;
    mix->text = TF(t, "The two values of '%s' have the units '%s' and '%s', which cannot be converted into each other: give both the same unit, or the target one that takes any ('float x : any', 'any x')",
        site->kind == EK_ConditionalExpr ? "?:" : "??", UnitText(t, ua), UnitText(t, ub));
    fcDictPut(&t->unitMixes, site, mix);
}
static void CheckUnitMixes(FcTC* t) {
    int source = t->source;
    FC_DICT_EACH(&t->unitMixes, e) {
        const FcUnitMix* mix = (const FcUnitMix*)e->value;
        if (fcDictHas(&t->anyUnitSites, e->key)) continue;
        t->source = mix->source;
        ReportError(t, TC_UnitCode, mix->text, mix->line);
    }
    t->source = source;
}
static const FcST* JoinBranches(FcTC* t, const FcST* a, const FcST* b, FcExpr* ea, FcExpr* eb, FcExpr* site) {
    FcList* both;
    const FcST* joined;
    if (JoinIsNumber(a) && JoinIsNumber(b)) NoteUnitMix(t, a, b, site); else fcDictRemove(&t->unitMixes, site);
    if (JoinIsNumber(a) && JoinIsNumber(b) && !(a->kind == STK_Char && b->kind == STK_Char)) return JoinNumbers(t, a, b, ea, eb);
    both = fcListNew(TC_);
    fcListAdd(TC_, both, (void*)a); fcListAdd(TC_, both, (void*)b);
    joined = Join(t, both, site);
    if (joined->kind == STK_Object && !(a->kind == STK_Object && b->kind == STK_Object) && a->kind != STK_Undefined && b->kind != STK_Undefined) {
        FcList* texts = fcListNew(TC_);
        fcListAdd(TC_, texts, (void*)S_(t, a)); fcListAdd(TC_, texts, (void*)S_(t, b));
        fcDictPut(&t->mixedJoins, site, (void*)fcJoinDistinct(t, texts, ", "));
        return ST_DYNAMIC;
    }
    return joined;
}

static const FcST* CommonBase(FcTC* t, FcList* types) {
    const FcST* first = (const FcST*)types->items[0];
    FcList* candidates = fcListNew(TC_);
    FcClassDecl* decl;
    FcList* distinct = fcListNew(TC_);
    const FcST* best = NULL;   /* (the first one of the class of the first value; an interface that extends it, common too, says more) */
    int i, k, j;
    fcListAdd(TC_, candidates, (void*)first->cls);
    if ((decl = (FcClassDecl*)fcDictGet(t->classes, first->cls)) != NULL) {
        FcList* bases = BaseClassesOf(t, decl);
        FcList* all = fcListNew(TC_);
        for (i = 0; i < bases->count; i++) fcListAdd(TC_, candidates, (void*)((FcClassDecl*)bases->items[i])->name);
        fcListAdd(TC_, all, decl);
        for (i = 0; i < bases->count; i++) fcListAdd(TC_, all, bases->items[i]);
        for (i = 0; i < all->count; i++) {
            FcClassDecl* c = (FcClassDecl*)all->items[i];
            if (!c->baseRefs) continue;
            for (k = 0; k < c->baseRefs->count; k++) {
                const char* n = NameOf(t, (FcTypeRef*)c->baseRefs->items[k]);
                if (IsInterface(t, n)) { FcList* cl = InterfaceClosure(t, n); for (j = 0; j < cl->count; j++) fcListAdd(TC_, candidates, cl->items[j]); }
            }
        }
    } else if (IsInterface(t, first->cls)) { FcList* cl = InterfaceClosure(t, first->cls); for (j = 0; j < cl->count; j++) fcListAdd(TC_, candidates, cl->items[j]); }
    for (i = 0; i < candidates->count; i++) if (!fcListHasStr(distinct, (const char*)candidates->items[i])) fcListAdd(TC_, distinct, candidates->items[i]);
    for (i = 0; i < distinct->count; i++) {
        const char* name = (const char*)distinct->items[i];
        bool allDerive = true, sameArgs = true;
        FcList* args;
        const FcST* v0;
        for (k = 0; k < types->count; k++) if (!DerivesFrom(t, ((const FcST*)types->items[k])->cls, name)) allDerive = false;
        if (!allDerive) continue;
        v0 = streq0(first->cls, name) ? first : AsBase(t, first, name);
        args = v0 ? v0->args : NULL;
        for (k = 0; k < types->count; k++) {
            const FcST* ty = (const FcST*)types->items[k];
            const FcST* v = streq0(ty->cls, name) ? ty : AsBase(t, ty, name);
            if (v == NULL || !(v->args == NULL ? args == NULL : args != NULL && stListEq(v->args, args))) sameArgs = false;
        }
        if (best == NULL || (IsInterface(t, best->cls) && DerivesFrom(t, name, best->cls))) best = stClassOf(TC_, name, sameArgs ? args : NULL);
    }
    return best;
}

/* ---- calls ---- */
static const FcST* BuiltinCallType(FcTC* t, const FcST* target, const char* name, int argc) {
    FcST* byteT = stCopy(TC_, ST_INT);
    const FcST* bytes;
    const FcST* number;
    byteT->unit = FC_UNITLESS; byteT->raw = true;
    bytes = stArrayOf(TC_, byteT);
    if (streq0(name, "ToString") && argc == 0 && (target->kind == STK_String || target->kind == STK_Int || target->kind == STK_Float || target->kind == STK_Bool || target->kind == STK_Char
        || target->kind == STK_Word || target->kind == STK_Enum || target->kind == STK_Array || target->kind == STK_Lambda)) return ST_STRING;
    if (streq0(name, "HasFlag") && argc == 1 && target->kind == STK_Enum) return stWithNull(TC_, ST_BOOL, NUL_Defined);
    if (target->kind == STK_String) return streq0(name, "ToBytes") && argc == 0 ? bytes : NULL;
    if (target->kind != STK_Array || !target->element || target->element->kind != STK_Int || !target->element->raw) return NULL;
    number = stWithNull(TC_, stWithUnit(TC_, fcStartsWith(name, "ReadFloat") ? ST_FLOAT : ST_INT, FC_UNITLESS, false), NUL_Defined);
    if ((streq0(name, "ReadInt8") || streq0(name, "ReadUInt8")) && argc == 1) return number;
    if ((streq0(name, "ReadInt16") || streq0(name, "ReadUInt16") || streq0(name, "ReadInt32") || streq0(name, "ReadUInt32") || streq0(name, "ReadInt64")
        || streq0(name, "ReadFloat16") || streq0(name, "ReadFloat32") || streq0(name, "ReadFloat64")) && (argc == 1 || argc == 2)) return number;
    if (streq0(name, "Slice") && (argc == 1 || argc == 2)) return bytes;
    if (streq0(name, "IndexOf") && (argc == 1 || argc == 2)) return stWithNull(TC_, stWithUnit(TC_, ST_INT, FC_UNITLESS, false), NUL_Defined);
    if (streq0(name, "Compare") && argc == 1) return stWithNull(TC_, stWithUnit(TC_, ST_INT, FC_UNITLESS, false), NUL_Defined);
    return NULL;
}
/* What a computation gives (owner, 23.12.2026, points 3 and 4 of four). linq marks its methods for it - two attributes of the standard packages, no part of
 * the language: [__Sum] `T Sum()`: a `T` that is an integer narrower than `int` (byte, int[8], int[16]; int[32] where the program's int has 64 bits) is
 * summed up as an `int`, any other `T` stays (int[64], float[32]), each with its unit; [__Average] `T Average()`: a `float` in the unit of `T`. */
static const FcST* ComputedType(FcTC* t, FcMethodDecl* method, const FcST* type) {
    FcST* r;
    if (method->attributes == NULL) return type;
    if (FindAttribute(method->attributes, "__Average")) {
        r = stCopy(TC_, ST_FLOAT);
        r->nul = NUL_Defined;
        if (type->kind == STK_Int || type->kind == STK_Float) { r->unit = type->raw ? FC_UNITLESS : type->unit; r->unitIsDimension = type->unitIsDimension; r->anyUnit = type->anyUnit; }
        return r;
    }
    if (!FindAttribute(method->attributes, "__Sum")) return type;
    if (type->kind == STK_Dynamic && type->typeParam != NULL) { r = stCopy(TC_, type); r->computed = true; return r; }   /* (a `T` not known here: an `int` where it is a byte - checked where a `T` is declared) */
    if (type->kind != STK_Int) return type;
    if (!type->raw && type->bits == 0 && !(type->wide == 32 && (t->programIntWidth <= 0 || t->programIntWidth == 64))) return type;
    r = stCopy(TC_, type);
    if (type->raw) r->unit = FC_UNITLESS;
    r->raw = false; r->bits = 0; r->wide = 0;
    return r;
}
static const FcST* ResultOf(FcTC* t, FcMethodDecl* method, FcDict* map) {
    const FcST* type = ComputedType(t, method, DeclaredOrDynamic(t, method->returnType, 0, map));
    return Checked(method->h.source) ? MayBeUndefined(t, type) : type;
}
static const FcST* ExtensionCallType(FcTC* t, const FcST* target, const char* name, int argc) {
    const char* typeName = target->kind == STK_String ? "string" : target->kind == STK_Char ? "char" : target->kind == STK_Int ? "int" : target->kind == STK_Float ? "float" : target->kind == STK_Bool ? "bool" : NULL;
    FcClassDecl* ext;
    const FcST* result = NULL;
    int i, k;
    if (typeName == NULL || !(ext = (FcClassDecl*)fcDictGet(t->classes, fcFmt(TC_, "$%s", typeName)))) return NULL;
    for (i = 0; i < ext->members->count; i++) {
        FcStmt* s = (FcStmt*)ext->members->items[i];
        FcMethodDecl* md;
        bool restDefault = true;
        const FcST* type;
        if (s->kind != SK_MethodDecl) continue;
        md = (FcMethodDecl*)s;
        for (k = argc; k < md->params->count; k++) if (((FcLambdaParam*)md->params->items[k])->defaultValue == NULL) restDefault = false;
        if (md->isStatic || !streq0(md->name, name) || md->params->count < argc || !restDefault) continue;
        if (md->returnType == NULL || fcTrIsInferred(md->returnType)) return NULL;
        type = ResultOf(t, md, NULL);
        if (stIsDynamic(type)) return NULL;
        if (result != NULL && !stEq(result, type)) return NULL;
        result = type;
    }
    return result;
}

static const FcST* InferCallCore(FcTC* t, FcCallExpr* c);
/* Math.Abs/Min/Max/Clamp of values of one number type (the same unit), Math.Round/Floor/Ceiling of one: a value of that type - the prelude declares them
   `any` (they keep int, float and the unit of what they get), and the value they give needs no cast where its arguments say what it is (SPEC 5.1) */
static const FcST* MathResult(FcTC* t, FcCallExpr* c, const FcST* type) {
    static const char* const same[] = { "Abs", "Min", "Max", "Clamp", "Round", "Floor", "Ceiling" };
    FcMemberExpr* m;
    const FcST* first = NULL;
    const char* text = NULL;
    bool known = false, defined = true;
    int i, before;
    if (type->kind != STK_Dynamic || !type->declaredAny || c->callee->kind != EK_MemberExpr || !c->args || c->args->count < 1 || c->args->count > 3) return type;
    m = (FcMemberExpr*)c->callee;
    if (m->target->kind != EK_IdentifierExpr || !streq0(((FcIdentifierExpr*)m->target)->name, "Math")) return type;
    for (i = 0; i < (int)(sizeof same / sizeof same[0]); i++) if (streq0(m->name, same[i])) known = true;
    if (!known || c->args->count != (streq0(m->name, "Min") || streq0(m->name, "Max") ? 2 : streq0(m->name, "Clamp") ? 3 : 1)) return type;
    /* (the arguments were checked by the call: their types again, without reporting anything twice) */
    before = t->diagnostics->count;
    for (i = 0; i < c->args->count; i++) {
        const FcST* a = InferLoose(t, (FcExpr*)c->args->items[i]);
        const char* at;
        if (a->kind != STK_Int && a->kind != STK_Float) { first = NULL; break; }
        if (a->nul != NUL_Defined) defined = false;
        at = S_(t, stWithNull(TC_, a, NUL_Defined));
        if (!first) { first = a; text = at; }
        else if (!streq0(text, at)) { first = NULL; break; }
    }
    t->diagnostics->count = before;
    if (!first) return type;
    return stWithNull(TC_, first, defined ? NUL_Defined : NUL_Unknown);
}

/* `Mode.Name(v)` of an enum `Mode`: a text (the prelude gives no type to it) */
static const FcST* EnumNameResult(FcTC* t, FcCallExpr* c, const FcST* type) {
    const char* id;
    int i;
    if (type->kind != STK_Dynamic || type->declaredAny || c->callee->kind != EK_MemberExpr || !streq0(((FcMemberExpr*)c->callee)->name, "Name") || !c->args || c->args->count != 1
        || ((FcMemberExpr*)c->callee)->target->kind != EK_IdentifierExpr || t->program == NULL) return type;
    id = ((FcIdentifierExpr*)((FcMemberExpr*)c->callee)->target)->name;
    for (i = 0; i < t->program->count; i++) {
        FcStmt* s = (FcStmt*)t->program->items[i];
        const char* n;
        size_t a, b;
        if (s->kind != SK_EnumDecl) continue;
        n = ((FcEnumDecl*)s)->name;
        a = strlen(n); b = strlen(id);
        if (streq0(n, id) || (a > b && n[a - b - 1] == '.' && streq0(n + a - b, id))) return stWithNull(TC_, ST_STRING, NUL_Defined);
    }
    return type;
}

static const FcST* InferCall(FcTC* t, FcCallExpr* c) {
    if (c->callee->kind == EK_MemberExpr) CheckResourceSize(t, c);
    const FcST* type = EnumNameResult(t, c, MathResult(t, c, InferCallCore(t, c)));
    const char* name = c->callee->kind == EK_MemberExpr ? ((FcMemberExpr*)c->callee)->name : c->callee->kind == EK_IdentifierExpr ? ((FcIdentifierExpr*)c->callee)->name : NULL;
    if (!fcDictHas(&t->notedCalls, c) && name) fcSetAdd(&t->unseenNames, name);
    if (NoteRefArgs(t, name, c->args)) {
        if (fcDictHas(&t->notedCalls, c)) fcDictRemove(t->rr->refUnknownCalls, c); else fcSetAdd(t->rr->refUnknownCalls, c);
    }
    if (c->callee->kind == EK_MemberExpr && ((FcMemberExpr*)c->callee)->target->kind == EK_ArrayLiteralExpr) {   /* (`[1m, 2m].Select(...)`: its method asks what T is) */
        FcLitArray* lit = (FcLitArray*)fcDictGet(t->rr->literalArrays, ((FcMemberExpr*)c->callee)->target);
        if (lit != NULL && lit->unit == NULL && lit->types != NULL && lit->types->count > 0) {
            int i;
            for (i = 0; i < lit->types->count; i++) {
                const FcST* x = (const FcST*)lit->types->items[i];
                if (stIsNumber(x) && x->unit != NULL && !fcUIsUnitless(x->unit)) lit->ofVar = true;
            }
        } else if (lit != NULL && lit->unit != NULL) lit->ofVar = true;
    }
    return type;
}

/* NativeTypeRef: the type of a native's `returns`, written as in a declaration; NULL for `any` and what cannot be read */
static FcTypeRef* NativeTypeRef(FcTC* t, const char* text) {
    FcTypeRef* volatile type = NULL;
    const char* dot = t->cls != NULL ? strrchr(t->cls->name, '.') : NULL;
    FC_TRY(TC_) {
        FcTokens tokens = fcTokenizeFc8(TC_, fcFmt(TC_, "%s __result", text));   /* (a name behind it, as in a declaration: `defined string` is read by it) */
        FcParser* p = fcParserNew(TC_, tokens);
        if (dot != NULL) fcListAdd(TC_, p->usingNamespaces, (void*)fcStrN(TC_, t->cls->name, (size_t)(dot - t->cls->name)));   /* (a class of the package that calls it) */
        type = ParseTypeRef(p, true);
        if (!WordAt(p, 0, "__result") || PeekAt(p, 1)->type != TT_Eof) type = NULL;
    } FC_CATCH(TC_) {
        type = NULL;
    } FC_END_TRY;
    if (type != NULL && streq0(type->baseName, "any") && type->arrayRank == 0) return NULL;
    return type;
}

static const char* fcDottedName(FcTC* t, FcExpr* e) {
    if (e->kind == EK_IdentifierExpr) return ((FcIdentifierExpr*)e)->name;
    if (e->kind == EK_MemberExpr) {
        const char* prefix = fcDottedName(t, ((FcMemberExpr*)e)->target);
        return prefix ? fcFmt(TC_, "%s.%s", prefix, ((FcMemberExpr*)e)->name) : NULL;
    }
    return NULL;
}
static const char* StaticClassRef(FcTC* t, FcExpr* target) {
    FcExpr* root = target;
    FcIdentifierExpr* first;
    const char* name;
    const char* dotted;
    const char* dot;
    while (root->kind == EK_MemberExpr) root = ((FcMemberExpr*)root)->target;
    if (root->kind != EK_IdentifierExpr) return NULL;
    first = (FcIdentifierExpr*)root;
    if ((IsLocal(t, first->name) || (t->cls != NULL && FindMember(t, ThisClass(t), first->name) != NULL)) && !IsColorColorRoot(t, (FcExpr*)first)) return NULL;
    name = target->kind == EK_MemberExpr ? ((FcMemberExpr*)target)->name : ((FcIdentifierExpr*)target)->name;
    if (target == root && fcNumberClass(name) != NULL && !fcDictHas(t->classes, name)) return fcDictHas(t->classes, fcNumberClass(name)) ? fcNumberClass(name) : NULL;   /* (`int.Parse`) */
    dotted = fcDottedName(t, target);
    if (dotted && !streq0(dotted, name) && fcDictHas(t->classes, dotted)) return dotted;
    if (t->cls && (dot = strrchr(t->cls->name, '.')) != NULL && dot > t->cls->name) {
        const char* full = fcFmt(TC_, "%.*s.%s", (int)(dot - t->cls->name), t->cls->name, dotted ? dotted : name);
        if (fcDictHas(t->classes, full)) return full;
    }
    if (fcDictHas(t->classes, name)) return name;
    /* (a class of an imported library by its short name, as the resolver finds it: InNamespacesFrom) */
    if (TC_->sourceImportNamespaces && t->source >= 0 && t->source < TC_->sourceImportNamespaces->count && TC_->sourceImportNamespaces->items[t->source]) {
        const FcList* imported = (const FcList*)TC_->sourceImportNamespaces->items[t->source];
        int i;
        for (i = 0; i < imported->count; i++) {
            const char* full = fcFmt(TC_, "%s.%s", (const char*)imported->items[i], dotted ? dotted : name);
            if (fcDictHas(t->classes, full)) return full;
        }
    }
    return NULL;
}
/* the lambda called is written in place or in a variable that holds it since (FlowOf): what it returns was checked where it is written */
static bool CalleeProven(FcTC* t, const FcCallExpr* c) {
    const FcST* known = c->callee->kind == EK_IdentifierExpr ? FlowOf(t, ((const FcIdentifierExpr*)c->callee)->name) : NULL;
    return known != NULL && known->kind == STK_Lambda && known->resultProven;
}
/* the type a lambda type names as its result, for the check of the call; NULL: nothing to check. A type argument with a unit that is not known here
 * (inferred, SPEC 5.8) leaves the class: `generic List` */
static FcTypeRef* ResultTypeRef(FcTC* t, const FcST* r, bool written) {
    FcList* places = t->unitPlaces;
    FcTypeRef* tr;
    bool open;
    t->unitPlaces = NULL; t->unitOpen = false;
    tr = TypeArgRefOf(t, r, 0);
    open = t->unitOpen;
    t->unitPlaces = places;
    if (tr == NULL || !open || written) return tr;
    if (r->kind != STK_Class) return NULL;
    tr = fcTcTypeRef(t, r->cls, FC_NULL_INT);
    tr->anyArgs = true;
    return tr;
}
/* A call of a lambda value whose type is known: a number of arguments its type does not take is an error, in lax mode too (since December 2026) - the
 * run time refuses it as well (ArgumentException). A lambda with default values takes from those without one up to all; through `any` it stays dynamic. */
static const FcST* CallLambda(FcTC* t, const FcST* lambda, FcList* args, FcCallExpr* c, const char* name) {
    void (*report)(FcTC*, const char*, const char*, int) = t->treeTypes != NULL ? Report : ReportError;   /* (a call in an expression tree: of the mode) */
    if (lambda->paramCount >= 0 && args->count != lambda->paramCount)
        report(t, TC_ArgumentCode, TF(t, "'%s' (%s) takes %d argument(s), not %d", name, S_(t, lambda), lambda->paramCount, args->count), c->h.line);
    else if (lambda->paramCount < 0 && lambda->required > 0 && lambda->params && c->argNames == NULL && (args->count < lambda->required - 1 || args->count > lambda->params->count))
        report(t, TC_ArgumentCode, TF(t, "'%s' (%s) takes %d to %d argument(s), not %d", name, S_(t, lambda), lambda->required - 1, lambda->params->count, args->count), c->h.line);
    else if (lambda->params && c->argNames == NULL) {
        int i;
        for (i = 0; i < args->count && i < lambda->params->count; i++)
        {   /* (as an argument of a method - TC002, TC037) */
            FcExpr* ae = (FcExpr*)c->args->items[i];
            if (i < 32 && ((lambda->refs >> i) & 1u)) {
                const FcST* wants = (const FcST*)lambda->params->items[i];
                CheckRefArgument(t, (const FcST*)args->items[i], stIsDynamic(wants) && wants->typeParam == NULL && !wants->silent ? NULL : wants, ae, TF(t, "the 'ref' parameter %d of %s", i + 1, name && !streq0(name, "the lambda") ? TF(t, "the lambda '%s'", name) : "the lambda"),
                    TF(t, "parameter %d of the lambda", i + 1), "lambda");
                continue;
            }
            const char* what = name && !streq0(name, "the lambda") ? TF(t, "parameter %d of the lambda '%s'", i + 1, name) : TF(t, "parameter %d of the lambda", i + 1);
            if (t->treeTypes != NULL) CheckNumberAsText(t, (const FcST*)args->items[i], (const FcST*)lambda->params->items[i], what, ae->line);
            else CheckAssignable(t, (const FcST*)args->items[i], (const FcST*)lambda->params->items[i], ae->line, what, TC_ArgumentCode, ae);
        }
    }
    if (lambda->paramCount >= 0 || lambda->params != NULL) fcDictPut(t->rr->lambdaCallRefs, c, FC_IVAL((int)lambda->refs + 1)); else fcDictRemove(t->rr->lambdaCallRefs, c);
    /* (the result: what the lambda gives is not known before the call - a lambda from `any`, one typed by its context - so the call checks it against
     * the lambda type's result, `out` - TYPING phase 4) */
    if (t->treeTypes == NULL && lambda->ret) {
        const FcST* r = lambda->ret;
        const char* param = ContextTypeParam(t, r);   /* (`T lambda<int>` in the class of the T: what T stands for there) */
        const char* base = param ? param : r->kind == STK_Int ? "int" : r->kind == STK_Float ? "float" : r->kind == STK_Bool ? "bool" : r->kind == STK_Char ? "char"
            : r->kind == STK_String ? "string" : (r->kind == STK_Class && r->args == NULL) || r->kind == STK_Enum ? r->cls : NULL;
        if (base != NULL && !r->raw && !r->declaredAny) {
            FcTypeRef* tr = (FcTypeRef*)fcAlloc(TC_, sizeof *tr);
            memset(tr, 0, sizeof *tr);
            tr->baseName = base; tr->bitWidth = FC_NULL_INT;
            tr->mayUndef = param != NULL;
            fcPutGuard(t, (FcExpr*)c, tr, name && !streq0(name, "the lambda") ? TF(t, "The result of the lambda '%s'", name) : "The result of the lambda");
            /* (`int lambda<...>`: a number without a unit, as an `int` a method returns - a lambda that came through `any` may give another) */
            if (lambda->plainResult) ((FcLocalGuard*)fcDictGet(t->rr->localGuards, c))->unitless = true;
            /* (the field `T lambda<int>` of a `Box<int:s>`, of a `Box<int>`: the unit of the type argument, or none) */
            else if (stIsNumber(r) && r->unit && fcUIsUnitless(r->unit)) ((FcLocalGuard*)fcDictGet(t->rr->localGuards, c))->unitless = true;
            else if (stIsNumber(r) && r->unit) {
                const char* demand = DemandTextOf(t, r->unit);
                if (demand && r->unitIsDimension) demand = TF(t, "any %s", demand);
                if (demand) fcDictPut(t->rr->unitChecks, c, (void*)(r->kind == STK_Float ? TF(t, "#%s", demand) : demand));
            }
        } else if (((r->kind == STK_Class && r->cls != NULL && r->args != NULL) || r->kind == STK_Array || r->kind == STK_Lambda) && !CalleeProven(t, c)) {
            /* (`List<int> lambda<any>`, `int[] lambda<any>`, a lambda that gives one: the whole type, as a method declared so checks what it returns) */
            FcTypeRef* tr = ResultTypeRef(t, r, lambda->writtenResult);
            if (tr != NULL) {
                fcPutGuard(t, (FcExpr*)c, tr, name && !streq0(name, "the lambda") ? TF(t, "The result of the lambda '%s'", name) : "The result of the lambda");
                ((FcLocalGuard*)fcDictGet(t->rr->localGuards, c))->whole = tr->arrayRank > 0 || tr->lambdaSignature != NULL;
            }
        }
    }
    /* (a result of a width - `byte lambda<any>`, `word lambda<any>`, the `R` of a type argument `byte`: the number must fit) */
    if (t->treeTypes == NULL && lambda->ret && (lambda->byteResult || lambda->ret->kind == STK_Word || (lambda->ret->kind == STK_Int && (lambda->ret->raw || lambda->ret->bits)))) {
        const FcST* r = lambda->ret;
        bool byte = lambda->byteResult || (r->kind == STK_Int && r->raw);
        fcDictPut(t->rr->checkWidths, c, (void*)(intptr_t)(1 + ((byte ? 8 : r->kind == STK_Word ? 0 : r->bits) | (4 | 16 | (byte ? 2 : r->kind == STK_Word ? 8 : 0)) << 8)));
        if (byte && !r->raw) { FcST* b = stCopy(TC_, r); b->raw = true; b->unit = FC_UNITLESS; b->unitIsDimension = false; return b; }
    }
    /* (`undefined lambda<...>`: a lambda that gives a value fits the declaration, as a method's result may be left unused - the call gives nothing, the
     * value is discarded; a call that is a statement discards it anyway, typechecker2.c SK_ExprStmt - DECISIONS Nachtrag 21.12.2026 (7), point 3) */
    if (t->treeTypes == NULL && lambda->ret && lambda->ret->kind == STK_Undefined) fcSetAdd(t->rr->discardedResults, c);
    /* (a lambda type does not say `defined`: a result `T` may be undefined) */
    if (lambda->ret && lambda->ret->typeParam != NULL && lambda->ret->nul == NUL_Unknown) return stWithNull(TC_, lambda->ret, NUL_MayBeUndefined);
    return lambda->ret && lambda->ret->kind != STK_Undefined ? lambda->ret : ST_DYNAMIC;
}
static bool IsLocal(FcTC* t, const char* name) {
    int i;
    for (i = t->scopes->count - 1; i >= 1; i--) if (fcDictHas((FcDict*)t->scopes->items[i], name)) return true;
    return false;
}

static FcDict* WithOpen(FcTC* t, FcDict* map, FcDict* open) {
    FcDict* result = fcDictCopy(TC_, map);
    FC_DICT_EACH(open, e) fcDictAdd(result, e->key, (void*)ST_DYNAMIC);
    return result;
}
/* What a lambda written as an argument gives for the type parameter it decides: there is no value before it runs. A number whose unit is not known here
 * (`(any x) => x!int`) keeps whatever unit it has: it is an `int : any`. */
static const FcST* ResultAnyUnit(FcTC* t, const FcST* ret) {
    if (ret != NULL && UnitOpen(ret)) return stWithAnyUnit(TC_, ret);
    if (ret != NULL && ret->kind == STK_Array && ret->literal == 3 && UnitOpen(ret->element)) { FcST* r = stCopy(TC_, ret); r->element = stWithAnyUnit(TC_, ret->element); return r; }
    return ret;
}
/* Bind for the argument `i` of a call with `argc` ones: the unit of a number that is not known here is looked up in the value (OpenUnitText) */
static void BindValue(FcTC* t, const FcTypeRef* type, int arrayRanks, const FcExpr* e, const FcST* arg, int i, int argc, FcDict* map, FcDict* open) {
    if (e != NULL && e->kind == EK_LambdaExpr && arg->kind == STK_Lambda) {
        const FcST* ret = ResultAnyUnit(t, arg->ret);
        if (ret != arg->ret) { FcST* r = stCopy(TC_, arg); r->ret = ret; arg = r; }
    }
    t->bindArg = argc - i;
    t->bindPath[0] = 0;
    Bind(t, type, arrayRanks, arg, map, open);
    t->bindArg = 0;
}
/* (a sum wider than the program's `int` - `w + 1` of an `int[64] w` - is one as a type argument too: `T` is `int[64]`, else its place would cut it) */
static const FcST* WideTypeArg(FcTC* t, const FcST* s) {
    FcST* r;
    if (s->kind != STK_Int || s->raw || s->bits != 0 || s->wide <= t->programIntWidth || t->programIntWidth <= 0) return s;
    r = stCopy(TC_, s);
    r->bits = s->wide;
    return r;
}
static void BindPlace(FcTC* t, const char* name, const FcST* arg) {
    FcList* places;
    if (t->bindArg == 0 || arg->kind == STK_Undefined) return;
    if (t->bindPlaces == NULL) t->bindPlaces = fcDictNew(TC_, FC_KEY_STR);
    if ((places = (FcList*)fcDictGet(t->bindPlaces, name)) == NULL) { places = fcListNew(TC_); fcDictPut(t->bindPlaces, name, places); }
    fcListAdd(TC_, places, (void*)fcFmt(TC_, "%d%s", t->bindArg, t->bindPath));
}
/* one step into the argument; false: no room for it */
static size_t BindStep(FcTC* t, const char* step) {
    size_t n = strlen(t->bindPath);
    if (n + strlen(step) + 1 > sizeof t->bindPath) t->bindArg = 0; else memcpy(t->bindPath + n, step, strlen(step) + 1);
    return n;
}
static void Bind(FcTC* t, const FcTypeRef* type, int arrayRanks, const FcST* arg, FcDict* map, FcDict* open) {
    /* (`T` from a value of `defined int`: `int`, as the run time finds it - `defined` comes only from a type argument, a `List<defined int>`) */
    BindArg(t, type, arrayRanks, stNoDa(TC_, arg), map, open);
}
static void BindArg(FcTC* t, const FcTypeRef* type, int arrayRanks, const FcST* arg, FcDict* map, FcDict* open) {
    int ranks;
    if (type == NULL || (stIsDynamic(arg) && type->typeArgs == NULL)) {
        if (type != NULL && fcDictHas(open, type->baseName) && arrayRanks + type->arrayRank == 0) fcDictAdd(map, type->baseName, (void*)arg);
        return;
    }
    ranks = arrayRanks + type->arrayRank;
    if (ranks > 0) {
        if (arg->kind == STK_Array) { FcTypeRef copy = *type; size_t path = BindStep(t, "/*"); copy.arrayRank = 0; Bind(t, &copy, ranks - 1, stElementArg(TC_, arg), map, open); t->bindPath[path] = 0; }
        return;
    }
    if (fcDictHas(open, type->baseName) && type->typeArgs == NULL) {
        void* found;
        arg = WideTypeArg(t, arg);
        BindPlace(t, type->baseName, arg);
        if (arg->kind == STK_Float && fcDictTry(map, type->baseName, &found) && ((const FcST*)found)->kind == STK_Int) fcDictPut(map, type->baseName, (void*)arg);
        else if (arg->kind != STK_Undefined) fcDictAdd(map, type->baseName, (void*)(type->mayUndef && arg->da && arg->kind != STK_Array ? stWithNull(TC_, stNoDa(TC_, arg), NUL_Unknown) : arg));
        return;
    }
    if (streq0(type->baseName, "lambda") && type->lambdaSignature && !type->lambdaSignature->isSelector && arg->kind == STK_Lambda) {
        FcLambdaSignature* signature = type->lambdaSignature;
        int i;
        if (signature->returnTypeName && fcDictHas(open, signature->returnTypeName) && arg->ret && arg->ret->kind != STK_Undefined) fcDictAdd(map, signature->returnTypeName, (void*)WideTypeArg(t, arg->ret));
        if (arg->params)
            for (i = 0; i < signature->paramTypeNames->count && i < arg->params->count; i++)
            {
                const char* tp = (const char*)signature->paramTypeNames->items[i];
                if (fcStartsWith(tp, "ref ")) tp += 4;
                if (fcDictHas(open, tp) && !stIsDynamic((const FcST*)arg->params->items[i])) fcDictAdd(map, tp, arg->params->items[i]);
            }
        return;
    }
    if (type->typeArgs && type->typeArgs->count > 0) {
        const char* generic = NameOf(t, type);   /* (as resolved where the parameter is declared: `Shelf<T>` in the namespace of `Shelf`) */
        FcList* actual = NULL;
        int i;
        if (arg->kind == STK_String && (streq0(PlainName(t, type->baseName), "IEnumerable") || streq0(PlainName(t, type->baseName), "IReadOnlyList"))) { actual = fcListNew(TC_); fcListAdd(TC_, actual, (void*)ST_CHAR); }
        else if (arg->kind == STK_Array && (streq0(PlainName(t, type->baseName), "IEnumerable") || streq0(PlainName(t, type->baseName), "IReadOnlyList"))) { actual = fcListNew(TC_); fcListAdd(TC_, actual, (void*)stElementArg(TC_, arg)); }
        else if (arg->kind == STK_Class) { const FcST* v = streq0(arg->cls, generic) ? arg : AsBase(t, arg, generic); actual = v ? v->args : NULL; }
        if (actual == NULL) return;
        for (i = 0; i < type->typeArgs->count && i < actual->count; i++) {
            size_t path = BindStep(t, arg->kind == STK_Class ? fcFmt(TC_, "/%d:%s", i, generic) : "/*");
            BindArg(t, (FcTypeRef*)type->typeArgs->items[i], 0, (const FcST*)actual->items[i], map, open);
            t->bindPath[path] = 0;
        }
    }
}

static FcList* TreeOverloads(FcTC* t, FcCallExpr* c, FcList* candidates) {
    int i, k;
    for (i = 0; i < c->args->count; i++) {
        FcExpr* a = (FcExpr*)c->args->items[i];
        bool tree;
        FcList* kept;
        if (a->kind != EK_LambdaExpr) continue;
        tree = ((FcLambdaExpr*)a)->expressionBody && ((FcLambdaExpr*)a)->onTarget == NULL;
        kept = fcListNew(TC_);
        for (k = 0; k < candidates->count; k++) {
            FcMethodDecl* m = ((FcCand*)candidates->items[k])->method;
            bool isTree = i < m->params->count && ((FcLambdaParam*)m->params->items[i])->type && ((FcLambdaParam*)m->params->items[i])->type->lambdaSignature
                && ((FcLambdaParam*)m->params->items[i])->type->lambdaSignature->isExpression;
            if (isTree == tree) fcListAdd(TC_, kept, candidates->items[k]);
        }
        if (kept->count > 0) candidates = kept;
    }
    return candidates;
}

static void CheckStoredArguments(FcTC* t, FcMethodDecl* method, FcList* argParams, FcList* args);
static void CheckStoredTemporaries(FcTC* t, FcConstructorDecl* ctor, FcList* argParams, FcList* args, const char* className);
static FcList* fcTakeParams(FcTC* t, FcList* params, int n) {
    FcList* l = fcListNew(TC_);
    int i;
    for (i = 0; i < n && i < params->count; i++) fcListAdd(TC_, l, params->items[i]);
    return l;
}

/* (no value says the unit of a type argument - the result of a lambda that runs later: it is a number without a unit, what the call takes is checked against it) */
static const FcST* NoUnitOpen(FcTC* t, const FcST* s, int depth) {
    FcST* r;
    int i;
    if (s == NULL || depth > 8) return s;
    if (stIsNumber(s)) return s->raw || s->unit != NULL || s->anyUnit ? s : stWithUnit(TC_, s, FC_UNITLESS, false);
    if (s->kind == STK_Array && s->element != NULL) {
        r = stCopy(TC_, s);
        if (ArrayUnitOpen(s)) r->argBits = ST_PlainBits;   /* (as `int[]` is written) */
        else r->element = NoUnitOpen(t, s->element, depth + 1);
        return r;
    }
    if (s->kind != STK_Class || s->args == NULL) return s;
    r = stCopy(TC_, s);
    r->args = fcListNew(TC_);
    for (i = 0; i < s->args->count; i++) fcListAdd(TC_, r->args, (void*)NoUnitOpen(t, (const FcST*)s->args->items[i], depth + 1));
    return r;
}
/* _methodTypeArgs[c]: the type arguments found, as the run time takes them */
static void fcPutMethodTypeArgs(FcTC* t, FcExpr* c, FcList* typeParams, FcDict* map) {
    FcList* texts = fcListNew(TC_);
    int i;
    for (i = 0; i < typeParams->count; i++) {
        const char* name = ((FcTypeParam*)typeParams->items[i])->name;
        const char* text = "";
        void* found;
        if (fcDictTry(map, name, &found)) {
            t->unitPlaces = t->bindPlaces ? (FcList*)fcDictGet(t->bindPlaces, name) : NULL;
            t->unitPath = NULL;
            text = TypeArgTextOfType(t, (const FcST*)found);
            if (t->unitPlaces == NULL) fcDictPut(map, name, (void*)NoUnitOpen(t, (const FcST*)found, 0));
            t->unitPlaces = NULL;
        }
        fcListAdd(TC_, texts, (void*)text);
    }
    fcDictPut(t->rr->methodTypeArgs, c, texts);
    t->bindPlaces = NULL;
}

/* OverloadLambdaTarget: the type a lambda written as argument `index` of an overloaded call (a method or a constructor) takes from its parameter
 * (12-lambdas.md) - only when exactly one of the candidates can take a lambda there at all, with a lambda type: whichever overload the run time
 * picks (vmScore: a lambda matches 'k:lambda', 'any' or no type, a type parameter) is then that one, so its parameter is the lambda's
 * typed target. NULL (the lambda stays untyped, as before): a second candidate could take it too ('any', no type, an open T, an unknown type,
 * another lambda type, an expression tree), or none has a lambda type there. The other parameter types (int, float, bool, char, string, word,
 * an enum, an array, a class or an interface) take no lambda. */
static const FcST* OverloadLambdaTarget(FcTC* t, FcList* candidates, int index) {
    const FcST* found = NULL;
    int k;
    for (k = 0; k < candidates->count; k++) {
        FcCand* cand = (FcCand*)candidates->items[k];
        FcMethodDecl* m = cand->method;
        FcLambdaParam* p;
        const FcST* declared;
        if (index >= m->params->count) continue;
        p = (FcLambdaParam*)m->params->items[index];
        if (p->byRef || p->type == NULL || fcTrIsInferred(p->type) || p->type->pointerDepth > 0) return NULL;
        if (cand->map && fcDictHas(cand->map, p->type->baseName)) return NULL;
        if (m->typeParams && fcHasTypeParamNamed(m->typeParams, p->type->baseName)) return NULL;
        declared = Declared(t, p->type, p->arrayRanks->count, NULL);
        if (declared == NULL || stIsDynamic(declared)) return NULL;
        if (declared->kind == STK_Class && streq0(declared->cls, "LambdaExpression")) return NULL;
        if (declared->kind != STK_Lambda) continue;
        if (found != NULL || (p->type->lambdaSignature && (p->type->lambdaSignature->isSelector || p->type->lambdaSignature->isExpression))) return NULL;
        {
            FcDict* map = cand->map;
            if (m->typeParams && m->typeParams->count > 0) {
                FcDict* open = fcDictNew(TC_, FC_KEY_STR);
                int q;
                for (q = 0; q < m->typeParams->count; q++) fcSetAdd(open, ((FcTypeParam*)m->typeParams->items[q])->name);
                map = WithOpen(t, map ? map : fcDictNew(TC_, FC_KEY_STR), open);
            }
            found = Declared(t, p->type, p->arrayRanks->count, map);
        }
    }
    return found;
}
/* PickOverload for the arguments `exprs` of a call (NULL: their expressions are not known in the order of the parameters - named arguments). What the
 * choice leaves for the run time is noted: an array that goes to a typed array parameter is typed as the parameter types it before the call (an array
 * without an element type - a literal - would fit no typed overload there, SPEC 5.4.3); a call whose overload the types of a lambda chose names it
 * exactly (`call`: a method call; the run time knows a lambda by the number of its parameters). A literal that fits two overloads alike is TC056. */
static bool SigArrayTyped(FcTC* t, FcLambdaParam* p, FcMethodDecl* m) {
    const char* key;
    size_t n;
    int rank = p->arrayRanks->count + (p->type ? p->type->arrayRank : 0);
    /* (an array of numbers with a unit of rank above 1, of numbers of `: any` unit: the run time does not tell them apart - as the compiler's OverloadSigOf) */
    if (p->byRef || p->type == NULL || rank == 0) return false;
    if (p->type->unit && (streq0(p->type->baseName, "int") || streq0(p->type->baseName, "float")) && (rank > 1 || fcStartsWith(p->type->unit, "any"))) return false;
    key = ParamSig(t, p, m, true);
    n = strlen(key);
    if (strchr(key, '$') || n < 2 * (size_t)rank) return false;
    n -= 2 * (size_t)rank;
    return !(n == 3 && !strncmp(key, "any", 3));
}
static bool SigLambdaTyped(FcLambdaParam* p) {
    return !p->byRef && p->type != NULL && p->arrayRanks->count == 0 && p->type->arrayRank == 0 && p->type->lambdaSignature != NULL && !p->type->lambdaSignature->isExpression
        && !p->type->lambdaSignature->isSelector;
}
static FcCand* PickOverloadFor(FcTC* t, FcList* candidates, FcList* args, FcList* exprs, FcExpr* call, const char* what, int line) {
    FcList* saved = t->ovExprs;
    FcCand* picked;
    int i, k;
    t->ovExprs = exprs;
    picked = PickOverload(t, candidates, args);
    t->ovExprs = saved;
    t->ovExprsFor = args; t->ovExprsOf = exprs;
    if (picked == NULL) {
        if (t->ovLiteralArg >= 0 && exprs != NULL && t->ovLiteralArg < exprs->count) {
            FcExpr* e = (FcExpr*)exprs->items[t->ovLiteralArg];
            bool lambda = e->kind == EK_LambdaExpr;
            ReportError(t, TC_OverloadLiteralCode, TF(t, "Argument %d of %s does not say which overload is meant: %s fits more than one of them - %s", t->ovLiteralArg + 1, what,
                lambda ? "a lambda whose parameters have no types" : e->kind == EK_ArrayLiteralExpr && ((FcArrayLiteralExpr*)e)->elements->count == 0 ? "the empty literal '[]'"
                    : "the literal, which takes the element type of its parameter,",
                lambda ? "write the types of its parameters ('(int x) => ...') or a cast ('f!(int lambda<int>)')." : e->kind == EK_ArrayLiteralExpr && ((FcArrayLiteralExpr*)e)->elements->count == 0 ? "write a cast ('[]!int[]') or pass a variable of the type."
                    : "write a cast ('[1, 2]!byte[]') or pass a variable of the type."), line);
            t->ovLiteralArg = -1;
        }
        /* (the values choose at run time - an argument of type `any` beside it: an array whose static type is the one array type the fitting
         * candidates declare there is typed as that parameter all the same, so that `F(x, a!float[])` says the element type as the cast means it -
         * an array without an element type fits no typed overload, SPEC 5.4.3) */
        if (exprs != NULL) {
            FcExpr* savedExpr = t->ovExpr;
            for (i = 0; i < exprs->count && i < args->count; i++) {
                const FcST* a = (const FcST*)args->items[i];
                FcLambdaParam* only = NULL;
                const char* sig = NULL;
                bool one = true;
                if (a->kind != STK_Array) continue;
                for (k = 0; k < candidates->count && one; k++) {
                    FcCand* cand = (FcCand*)candidates->items[k];
                    FcLambdaParam* p;
                    int score;
                    if (i >= cand->method->params->count) continue;
                    p = (FcLambdaParam*)cand->method->params->items[i];
                    t->ovExpr = (FcExpr*)exprs->items[i];
                    score = StaticScore(t, a, p, cand->method, cand->map);
                    if (score == TC_NoMatch || score == TC_Unknown) continue;
                    if (!SigArrayTyped(t, p, cand->method) || (cand->map && p->type && fcDictHas(cand->map, p->type->baseName))) { one = false; break; }
                    if (sig == NULL) { sig = ParamSig(t, p, cand->method, true); only = p; }
                    else if (!streq0(sig, ParamSig(t, p, cand->method, true))) one = false;
                }
                if (one && only) fcDictPut(t->rr->overloadArrayArgs, exprs->items[i], only);
            }
            t->ovExpr = savedExpr;
            t->ovGuess = false; t->ovLitGuess = false;
        }
        return NULL;
    }
    if (exprs == NULL) return picked;
    for (i = 0; i < exprs->count && i < args->count && i < picked->method->params->count; i++) {
        FcLambdaParam* p = (FcLambdaParam*)picked->method->params->items[i];
        const FcST* a = (const FcST*)args->items[i];
        if (a->kind == STK_Array && SigArrayTyped(t, p, picked->method) && !(picked->map && p->type && fcDictHas(picked->map, p->type->baseName)))
            fcDictPut(t->rr->overloadArrayArgs, exprs->items[i], p);
        if (call != NULL && a->kind == STK_Lambda && SigLambdaTyped(p)) {
            const char* mine = ParamSig(t, p, picked->method, true);
            int np = p->type->lambdaSignature->paramTypeNames ? p->type->lambdaSignature->paramTypeNames->count : 0;
            for (k = 0; k < candidates->count; k++) {
                FcMethodDecl* om = ((FcCand*)candidates->items[k])->method;
                FcLambdaParam* q;
                if (om == picked->method || i >= om->params->count) continue;
                q = (FcLambdaParam*)om->params->items[i];
                if (SigLambdaTyped(q) && (q->type->lambdaSignature->paramTypeNames ? q->type->lambdaSignature->paramTypeNames->count : 0) == np && !streq0(mine, ParamSig(t, q, om, true)))
                    fcDictPut(t->rr->overloadExact, call, picked->method);
            }
        }
    }
    return picked;
}
/* A method reference as argument `index` of a call whose overloads declare different lambda types there (SPEC 4.2.2, DECISIONS Nachtrag 22.12.2026 (5),
 * point 5): the overload whose lambda type the method's signature fits - of an overloaded method the pair that fits; a pair whose types are exactly
 * the method's before one that fits by the relation; several pairs alike: TC056. NULL: the argument is no method reference, or the overloads leave
 * nothing to choose here (the caller infers as before). */
static const FcST* InferOverloadMethodRef(FcTC* t, FcList* candidates, FcExpr* arg, int index) {
    FcList* targets = fcListNew(TC_);
    const FcST* best = NULL;
    const FcST* first;
    int k, j, bestRank = 1 << 20, bestCount = 0, saved;
    for (k = 0; k < candidates->count; k++) {
        FcCand* cand = (FcCand*)candidates->items[k];
        FcMethodDecl* m = cand->method;
        FcLambdaParam* p;
        const FcST* declared;
        bool seen = false;
        if (index >= m->params->count) continue;
        p = (FcLambdaParam*)m->params->items[index];
        if (!SigLambdaTyped(p)) continue;
        if (ParamMentionsTypeParam(t, p, m) || (cand->map && p->type && fcDictHas(cand->map, p->type->baseName))) return NULL;
        declared = Declared(t, p->type, p->arrayRanks->count, cand->map);
        if (declared == NULL || declared->kind != STK_Lambda || declared->paramCount < 0 || declared->selector) continue;
        for (j = 0; j < targets->count; j++) if (stEq((const FcST*)targets->items[j], declared)) seen = true;
        if (!seen) fcListAdd(TC_, targets, (void*)declared);
    }
    if (targets->count < 2) return NULL;
    saved = t->diagnostics->count;
    for (k = 0; k < targets->count; k++) {
        const FcST* target = (const FcST*)targets->items[k];
        const FcST* r;
        t->methodRefTried = false;
        t->methodRefRank = 0;
        r = InferExpected(t, arg, target);
        if (!t->methodRefTried) return k == 0 ? r : NULL;   /* (a field, a variable: no method reference - its own type) */
        if (fcDictGet(t->rr->methodRefs, arg) != NULL) {
            int rank = t->methodRefRank & 4;   /* (exactly the target's types, or fitting by the relation) */
            if (rank < bestRank) { bestRank = rank; best = target; bestCount = 1; }
            else if (rank == bestRank) bestCount++;
        }
        t->diagnostics->count = saved;   /* (a trial: what it reported is not said) */
        fcDictRemove(t->rr->methodRefs, arg);
    }
    first = (const FcST*)targets->items[0];
    if (bestCount == 1) return InferExpected(t, arg, best);
    {
        FcBuf b = {0};
        const char* name = arg->kind == EK_MemberExpr ? ((FcMemberExpr*)arg)->name : ((FcIdentifierExpr*)arg)->name;
        fcBufStr(&b, "");
        for (k = 0; k < targets->count; k++) fcBufFmt(&b, "%s'%s'", k ? ", " : "", S_(t, (const FcST*)targets->items[k]));
        if (bestCount > 1)
            ReportError(t, TC_OverloadLiteralCode, TF(t, "Argument %d does not say which overload is meant: the method '%s' fits more than one of their lambda types (%s) - "
                "pass a variable of the lambda type that is meant, or a lambda that calls the method ('(int x) => %s(x)').", index + 1, name, fcBufDone(TC_, &b), name), arg->line);
        else
            ReportError(t, TC_MethodRefCode, TF(t, "The method '%s' fits none of the lambda types the overloads declare for argument %d (%s): the lambda type chooses the method a reference "
                "refers to (its parameters, their types and the result)", name, index + 1, fcBufDone(TC_, &b)), arg->line);
    }
    (void)first;
    return ST_DYNAMIC;
}
static const FcST* InferOverloadArg(FcTC* t, FcList* candidates, FcList* argNames, FcExpr* arg, int index) {
    const FcST* target;
    AnyUnitTaken(t, arg, true);   /* (the parameter of the chosen overload decides: CheckArguments) */
    if ((arg->kind == EK_MemberExpr || arg->kind == EK_IdentifierExpr) && argNames == NULL && t->treeTypes == NULL && !t->inSelector
        && (target = InferOverloadMethodRef(t, candidates, arg, index)) != NULL) return target;
    if ((arg->kind != EK_LambdaExpr && arg->kind != EK_MemberExpr && arg->kind != EK_IdentifierExpr) || argNames != NULL || (target = OverloadLambdaTarget(t, candidates, index)) == NULL) return Infer(t, arg);
    return InferExpected(t, arg, target);
}

/* ---- no overload fits (SPEC 5.4.3, DECISIONS Nachtrag 14.12.2026): a call whose arguments all have a known type that no candidate takes ----
 * The verdict is the run time's (vmSelect): the same scores (StaticScore), so where it says "none" the run time would throw the
 * ArgumentException. Not decided here (false): an argument whose type is not known (`any`, a number of either kind, a class that is not fully known),
 * a candidate that may take one (TC_Unknown: a class or an interface the value may be at run time), a parameter typed by a type parameter of the
 * class (its type argument is checked at run time). */
static bool fcArgKnown(FcTC* t, const FcST* a) {
    if (stIsDynamic(a)) return false;
    return !(a->kind == STK_Class && (a->cls == NULL || (!fcDictHas(&t->interfaces, a->cls) && !FullyKnown(t, a))));
}
static bool fcArgsAllKnown(FcTC* t, FcList* args) {
    int i;
    for (i = 0; i < args->count; i++) if (!fcArgKnown(t, (const FcST*)args->items[i])) return false;
    return true;
}
/* 1: none of the arguments rules the candidate out (it fits, or may), 0: one does */
static bool fcCandidateMayTake(FcTC* t, FcMethodDecl* m, FcDict* map, FcList* args) {
    int i;
    for (i = 0; i < args->count && i < m->params->count; i++) {
        FcLambdaParam* p = (FcLambdaParam*)m->params->items[i];
        int score;
        if (p->type && map && fcDictHas(map, p->type->baseName)) continue;
        {   /* (the expressions of the call PickOverloadFor chose for: a literal is judged as there) */
            FcExpr* saved = t->ovExpr;
            t->ovExpr = t->ovExprsFor == args && t->ovExprsOf != NULL && i < t->ovExprsOf->count ? (FcExpr*)t->ovExprsOf->items[i] : NULL;
            score = StaticScore(t, (const FcST*)args->items[i], p, m, map);
            t->ovExpr = saved;
        }
        if (score == TC_NoMatch) return false;
    }
    return true;
}
static bool NoOverloadFits(FcTC* t, FcList* candidates, FcList* args) {
    int c;
    if (candidates->count == 0 || !fcArgsAllKnown(t, args)) return false;
    for (c = 0; c < candidates->count; c++) {
        FcCand* cand = (FcCand*)candidates->items[c];
        if (fcCandidateMayTake(t, cand->method, cand->map, args)) return false;
    }
    return true;
}
/* A class below `cls` (or one that implements the interface `cls`) whose own method `name` may take the arguments: the object of a virtual call
 * may be one of them, and the run time chooses among its methods */
static bool SubtypeMayTake(FcTC* t, const char* cls, const char* name, FcList* args) {
    int k;
    FC_DICT_EACH(t->classes, e) {
        const char* key = (const char*)e->key;
        FcClassDecl* d = (FcClassDecl*)e->value;
        if (streq0(key, cls) || !(ClassDistance(t, key, cls) > 0 || Implements(t, key, cls))) continue;
        for (k = 0; k < d->members->count; k++) {
            FcMethodDecl* m = (FcMethodDecl*)d->members->items[k];
            if (m->h.kind != SK_MethodDecl || m->isStatic || !streq0(m->name, name) || !Fits(m->params, args->count)) continue;
            if (fcCandidateMayTake(t, m, NULL, args)) return true;
        }
    }
    return false;
}
static void fcTypeRefShort(FcTC* t, FcBuf* b, FcTypeRef* r) {
    int i;
    fcBufStr(b, fcPlainName(TC_, r->baseName));
    if (r->typeArgs && r->typeArgs->count > 0) {
        fcBufChar(b, '<');
        for (i = 0; i < r->typeArgs->count; i++) { if (i) fcBufStr(b, ", "); if (((FcTypeRef*)r->typeArgs->items[i])->nonNull) fcBufStr(b, "defined "); fcTypeRefShort(t, b, (FcTypeRef*)r->typeArgs->items[i]); }
        fcBufChar(b, '>');
    }
    for (i = 0; i < r->arrayRank; i++) fcBufStr(b, "[]");
}
/* `H(ColorMode, int = …)`: the parameter types of a candidate (`= …`: one with a default value) */
static const char* CandidateText(FcTC* t, const char* name, FcList* params) {
    FcBuf b = {0};
    int i, k;
    fcBufStr(&b, name);
    fcBufChar(&b, '(');
    for (i = 0; i < params->count; i++) {
        FcLambdaParam* p = (FcLambdaParam*)params->items[i];
        if (i) fcBufStr(&b, ", ");
        if (p->byRef) fcBufStr(&b, "ref ");
        if (p->type == NULL || fcTrIsInferred(p->type)) fcBufStr(&b, "any");
        else if (p->type->lambdaSignature != NULL || p->type->unit != NULL || p->type->bitWidth != 0 || p->type->anyArgs) {
            /* (a lambda type, a unit, a width, `generic X`: overloads differ by them - the whole type, as the arguments are written; SPEC 5.4.3) */
            const FcST* whole = Declared(t, p->type, p->arrayRanks->count, NULL);
            if (whole != NULL) { fcBufStr(&b, S_(t, whole)); if (p->defaultValue) fcBufStr(&b, " = \xe2\x80\xa6"); continue; }
            fcTypeRefShort(t, &b, p->type);
        }
        else fcTypeRefShort(t, &b, p->type);
        for (k = 0; k < p->arrayRanks->count; k++) fcBufStr(&b, "[]");
        if (p->defaultValue) fcBufStr(&b, " = \xe2\x80\xa6");
    }
    fcBufChar(&b, ')');
    return fcBufDone(TC_, &b);
}
/* The text of a call no overload takes: "No overload of 'H' of 'G' takes (bool) - the candidates are H(ColorMode), H(Shade)" */
static const char* NoOverloadText(FcTC* t, const char* what, const char* shown, FcList* candidates, FcList* args) {
    FcBuf types = {0};
    FcList* texts = fcListNew(TC_);
    int i;
    fcBufStr(&types, "");
    for (i = 0; i < args->count; i++) { if (i) fcBufStr(&types, ", "); fcBufStr(&types, S_(t, (const FcST*)args->items[i])); }
    for (i = 0; i < candidates->count && i < 8; i++) fcListAdd(TC_, texts, (void*)CandidateText(t, shown, ((FcCand*)candidates->items[i])->method->params));
    if (candidates->count > 8) fcListAdd(TC_, texts, (void*)"\xe2\x80\xa6");
    return TF(t, "No %s takes (%s) - the candidates are %s", what, fcBufDone(TC_, &types), fcJoinDistinct(t, texts, ", "));
}

/* The methods `name` of a base-type extension (`class extends string { ... }`, SPEC 5.5.1) for a string, a number, an enum value, an array, that take
 * argc arguments (default values filled in); none where a built-in method of the name takes them (it decides alone) */
static FcList* ExtensionCandidates(FcTC* t, const FcST* target, const char* name, int argc) {
    FcList* candidates = fcListNew(TC_);
    FcClassDecl* ext;
    int i, min, max, gap;
    if (!IsKnownValueType(target) || (ext = ValueExtension(t, target)) == NULL) return candidates;
    if (BuiltinValueMethod(target, name, &min, &max, &gap) && argc >= min && argc <= max && argc != gap) return candidates;
    for (i = 0; i < ext->members->count; i++) {
        FcMethodDecl* m = (FcMethodDecl*)ext->members->items[i];
        if (m->h.kind == SK_MethodDecl && !m->isStatic && streq0(m->name, name) && Fits(m->params, argc)) fcListAdd(TC_, candidates, fcCand(t, m, NULL));
    }
    return candidates;
}
/* `class extends T[] { ... }` (docs/spec/ARRAY_EXTENSIONS.md): the methods `name` of the extension of arrays for an array, with `T` bound to its element
 * type (`int` for an `int[]`, `int[8]` for an `int[8][]`, `byte` for a byte buffer, `any` for an array whose element type is not known) - the call is
 * checked like the call of a method of a `List<int>`. None where a built-in method of the name takes the arguments. */
static FcList* ArrayExtensionCandidates(FcTC* t, const FcST* target, const char* name, int argc) {
    FcList* candidates = fcListNew(TC_);
    FcClassDecl* ext = (FcClassDecl*)fcDictGet(t->classes, "$array");
    FcList* elem;
    FcDict* map;
    int i, min, max, gap;
    if (target->kind != STK_Array || ext == NULL || !ext->typeParams || ext->typeParams->count != 1) return candidates;
    if (BuiltinValueMethod(target, name, &min, &max, &gap) && argc >= min && argc <= max && argc != gap) return candidates;
    elem = fcListNew(TC_);
    /* (`T` is the element type of the array's static type: `int` for an `int[]`, `int[]` for an `int[][]`, the lambda type of an array of lambdas; an
     * array of `any` binds `any` - ARRAY_EXTENSIONS 3, DECISIONS Nachtrag 22.12.2026 (2)) */
    fcListAdd(TC_, elem, (void*)(target->element != NULL ? stElementArg(TC_, target) : ST_DYNAMIC));
    map = MapFor(t, ext->typeParams, elem);
    for (i = 0; i < ext->members->count; i++) {
        FcMethodDecl* m = (FcMethodDecl*)ext->members->items[i];
        if (m->h.kind == SK_MethodDecl && !m->isStatic && streq0(m->name, name) && Fits(m->params, argc)) fcListAdd(TC_, candidates, fcCand(t, m, map));
    }
    return candidates;
}
/* the methods `name` a string has from extensions of interfaces alone (NULL: none, or `class extends string` has one too) */
static FcList* InterfaceMethodsOfString(FcTC* t, const FcST* target, const char* name, int argc) {
    FcList* l = ExtensionCandidates(t, target, name, argc);
    int i;
    for (i = 0; i < l->count; i++) if (!((FcCand*)l->items[i])->method->ofInterface) return NULL;
    return l->count > 0 ? l : NULL;
}
/* The parameter of the single extension method an argument is checked against (DECISIONS Nachtrag 14.12.2026 (3)): only an argument whose type is
 * known (`any` stays the run time's), not a lambda or an array literal inferred without the parameter's type, not a generic or a lambda parameter */
static FcLambdaParam* ExtensionCheckedParam(FcTC* t, FcMethodDecl* m, int i, const FcST* arg, FcExpr* ae) {
    FcLambdaParam* p = i < m->params->count ? (FcLambdaParam*)m->params->items[i] : NULL;
    if (p == NULL || p->byRef || p->type == NULL || fcTrIsInferred(p->type) || !fcArgKnown(t, arg)) return NULL;
    if (fcHasTypeParamNamed(m->typeParams, p->type->baseName) || (p->type->typeArgs && p->type->typeArgs->count > 0)) return NULL;
    if (streq0(p->type->baseName, "lambda") || p->type->lambdaSignature != NULL) return NULL;
    if (ae != NULL && (ae->kind == EK_LambdaExpr || ae->kind == EK_ArrayLiteralExpr)) return NULL;
    return p;
}
/* The argument check of a call (CheckAssignable) for the arguments of the single extension method, without what it notes for the code (the run-time
 * unit checks): a class or an array that does not fit, a value of another kind (TC002), a number for a 'string' parameter (TC037) */
static void CheckExtensionArgument(FcTC* t, FcMethodDecl* m, FcLambdaParam* p, const FcST* arg, FcExpr* ae) {
    const FcST* declared = Declared(t, p->type, p->arrayRanks->count, NULL);
    const char* what = TF(t, "parameter '%s' of '%s'", p->name, m->name);
    if (declared == NULL || stIsDynamic(declared) || arg->kind == STK_Undefined) return;
    if (CheckClassAssignable(t, arg, declared, ae->line, what, TC_ArgumentCode, ae) || CheckArrayKeepsType(t, arg, declared, ae->line, what)) return;
    if (!TypeFits(t, arg, declared)) { ReportError(t, TC_ArgumentCode, TF(t, "Cannot assign a value of type '%s' to %s of type '%s'", S_(t, arg), what, S_(t, declared)), ae->line); return; }
    CheckNumberAsText(t, arg, declared, what, ae->line);
}
/* An argument whose type is not known (`any`) for the single extension method: what every single method says of it - a warning in lax mode, an error in
 * strict mode (DECISIONS Nachtrag 14.12.2026 (4)); the parameters ExtensionCheckedParam leaves to the run time are left */
static void ExtensionDynamicArgument(FcTC* t, FcMethodDecl* m, int i, const FcST* arg, FcExpr* ae) {
    FcLambdaParam* p = i < m->params->count ? (FcLambdaParam*)m->params->items[i] : NULL;
    const FcST* declared;
    if (p == NULL || p->byRef || p->type == NULL || fcTrIsInferred(p->type) || fcHasTypeParamNamed(m->typeParams, p->type->baseName)
        || (p->type->typeArgs && p->type->typeArgs->count > 0) || streq0(p->type->baseName, "lambda") || p->type->lambdaSignature != NULL) return;
    if ((declared = Declared(t, p->type, p->arrayRanks->count, NULL)) == NULL || stIsDynamic(declared)) return;
    CheckDynamicAssignable(t, arg, declared, ae->line, TF(t, "parameter '%s' of '%s'", p->name, m->name), TC_ArgumentCode, ae);
}
/* The arguments of a call of a base-type extension's method: one method of the name - the argument check of every call for the arguments whose
 * type is known; two or more - TC002 where none takes the types of the arguments (SPEC 5.4.3) */
static void ExtensionNoOverloadFits(FcTC* t, const FcST* target, const char* name, FcList* args, FcList* argExprs, int line) {
    FcList* candidates = ExtensionCandidates(t, target, name, args->count);
    if (candidates->count == 1) {
        FcMethodDecl* m = ((FcCand*)candidates->items[0])->method;
        int i;
        for (i = 0; i < args->count; i++) {
            FcExpr* ae = (FcExpr*)argExprs->items[i];
            FcLambdaParam* p = ExtensionCheckedParam(t, m, i, (const FcST*)args->items[i], ae);
            if (p) CheckExtensionArgument(t, m, p, (const FcST*)args->items[i], ae);
            else if (IsDynamicValue((const FcST*)args->items[i]) && t->treeTypes == NULL) ExtensionDynamicArgument(t, m, i, (const FcST*)args->items[i], ae);
        }
        return;
    }
    if (candidates->count < 2) return;
    /* (the run time chooses among them: what the choice here leaves for it is noted - an array for a typed array parameter is typed before the call) */
    if (PickOverloadFor(t, candidates, args, argExprs, NULL, TF(t, "'%s'", name), line) != NULL || !NoOverloadFits(t, candidates, args)) return;
    (t->treeTypes != NULL ? Report : ReportError)(t, TC_ArgumentCode, NoOverloadText(t, TF(t, "overload of '%s' of '%s'", name, S_(t, target)), name, candidates, args), line);
}

/* ---- the operators of a class (SPEC 5.11, 5.4.3; DECISIONS Nachtrag 14.12.2026 (3)) ----
 * `a * b` calls the `operator*` of the class of the left operand, chosen among its overloads by the right one as a call is; an object without one (and
 * a right operand that is an object, whatever the left one is) goes to the built-in operator, which takes no object except for `==`/`!=` and a `+`
 * with a string on the right. Where the types are known and nothing takes them: TC002, in lax mode too. */
/* a class below `cls` (or one implementing the interface `cls`) declares a method `name`: the object may be one of them */
static bool SubtypeDeclares(FcTC* t, const char* cls, const char* name) {
    FC_DICT_EACH(t->classes, e) {
        const char* key = (const char*)e->key;
        if (!streq0(key, cls) && DerivesFrom(t, key, cls) && HasMethodNamed(t, stClassOf(TC_, key, NULL), name)) return true;
    }
    return false;
}
static void ReportOperator(FcTC* t, const char* text, int line) { (t->treeTypes != NULL ? Report : ReportError)(t, TC_ArgumentCode, text, line); }
/* The candidates of the operator `name` (operator*, GetIndex, SetIndex) of the left operand's class for these operands: the result type of the one
 * that runs where the types decide (NULL: not known here); TC002 where none takes them */
/* (`colors[0xFF202020]` of a Dictionary<int[32], ...>: the literal is the pattern of the parameter's width) */
static void OperandTakesPattern(FcTC* t, const FcList* candidates, const FcST* arg, FcExpr* e) {
    const FcCand* c = (const FcCand*)candidates->items[0];
    const FcLambdaParam* p = c->method->params->count > 0 ? (const FcLambdaParam*)c->method->params->items[0] : NULL;
    const FcST* declared = arg->kind == STK_Int && p != NULL && !p->byRef ? Declared(t, p->type, p->arrayRanks->count, c->map) : NULL;
    if (declared != NULL && declared->kind == STK_Int && !declared->raw) TakesPattern(t, e, JoinWidth(declared, t->programIntWidth), true);
}
static const FcST* ClassOperator(FcTC* t, const FcST* receiver, const char* name, const char* symbol, int argc, FcList* args, FcExpr* firstExpr, int line) {
    FcList* candidates = FindMethods(t, receiver, name, argc);
    const FcST* same = NULL;
    FcCand* picked;
    int i;
    if (candidates->count == 0) return NULL;
    if (firstExpr != NULL && firstExpr->kind != EK_IdentifierExpr) OperandTakesPattern(t, candidates, (const FcST*)args->items[0], firstExpr);
    if (candidates->count == 1) {
        /* (one operator: the argument check of a single method - a value of a known type that its parameter never takes; a number into a 'string'
         * becomes its text, TC037) */
        FcCand* c = (FcCand*)candidates->items[0];
        for (i = 0; i < args->count && i < c->method->params->count; i++) {
            FcLambdaParam* p = (FcLambdaParam*)c->method->params->items[i];
            const FcST* arg = (const FcST*)args->items[i];
            const FcST* declared;
            if (p->byRef || (p->type && c->map && fcDictHas(c->map, p->type->baseName))) continue;
            if (!fcArgKnown(t, arg)) {
                /* (an operand whose type is not known: what a single method says of such an argument - a warning in lax mode, an error in strict mode,
                 * DECISIONS Nachtrag 14.12.2026 (4); the run time checks it) */
                if (IsDynamicValue(arg) && t->treeTypes == NULL && (declared = Declared(t, p->type, p->arrayRanks->count, c->map)) != NULL && !stIsDynamic(declared))
                    CheckDynamicAssignable(t, arg, declared, line, TF(t, "parameter '%s' of 'operator%s' of '%s'", p->name, symbol, S_(t, receiver)), TC_ArgumentCode,
                        i == 0 ? firstExpr : NULL);
                continue;
            }
            declared = Declared(t, p->type, p->arrayRanks->count, c->map);
            if (declared == NULL || stIsDynamic(declared) || StaticScore(t, arg, p, c->method, c->map) != TC_NoMatch || TypeFits(t, arg, declared)) continue;
            if (SubtypeMayTake(t, receiver->cls, name, args)) break;
            ReportOperator(t, TF(t, "Cannot assign a value of type '%s' to parameter '%s' of 'operator%s' of '%s' of type '%s'", S_(t, arg), p->name, symbol, S_(t, receiver),
                S_(t, declared)), line);
            break;
        }
        return ResultOf(t, c->method, c->map);
    }
    {
        FcList* exprs = NULL;
        if (firstExpr != NULL && args->count == 1) { exprs = fcListNew(TC_); fcListAdd(TC_, exprs, firstExpr); }
        picked = PickOverloadFor(t, candidates, args, exprs, NULL, TF(t, "'operator%s'", symbol), line);
    }
    if (picked != NULL) return ResultOf(t, picked->method, picked->map);
    if (NoOverloadFits(t, candidates, args) && !SubtypeMayTake(t, receiver->cls, name, args)) {
        ReportOperator(t, NoOverloadText(t, TF(t, "operator '%s' of '%s'", symbol, S_(t, receiver)), TF(t, "operator%s", symbol), candidates, args), line);
        return NULL;
    }
    /* (the values decide: the result of all of them, where they have one) */
    for (i = 0; i < candidates->count; i++) {
        FcCand* c = (FcCand*)candidates->items[i];
        const FcST* r = ResultOf(t, c->method, c->map);
        if (stIsDynamic(r) || (same != NULL && !stEq(same, r))) return NULL;
        same = r;
    }
    return same;
}
/* `x[i]` (GetIndex, argc 1) and `x[i] = v` (SetIndex, argc 2; value NULL: the index alone is checked) of an object: the result of the `operator[]`
 * that runs where the types decide; TC002 where the types are known and none takes them */
static const FcST* IndexOperator(FcTC* t, const FcST* target, const char* name, int argc, const FcST* index, const FcST* value, FcExpr* indexExpr, int line) {
    FcList* args = fcListNew(TC_);
    if (target->cls == NULL || IsInterface(t, target->cls) || !FullyKnown(t, target)) return NULL;
    fcListAdd(TC_, args, (void*)index);
    if (value) fcListAdd(TC_, args, (void*)value);
    return ClassOperator(t, target, name, "[]", argc, args, indexExpr, line);
}
/* A binary operator a class may declare: the type of its result where an operator of the left operand's class runs (NULL: the built-in one, or not
 * known); TC002 where the operands are known and neither an operator of the class nor the built-in one takes them */
static const FcST* InferClassOperator(FcTC* t, FcBinaryOp op, const char* symbol, const FcST* left, const FcST* right, FcExpr* rightExpr, int line) {
    const char* name = TF(t, "operator%s", symbol);
    bool equality = op == BOP_Eq || op == BOP_NotEq;
    FcList* args = fcListNew(TC_);
    const FcST* result;
    fcListAdd(TC_, args, (void*)right);
    if (left->kind != STK_Class) {
        /* (an object on the right only: the built-in operator - the class of the left operand alone is asked) */
        bool plain = left->kind == STK_Int || left->kind == STK_Float || left->kind == STK_Bool || left->kind == STK_Char || left->kind == STK_Word
            || left->kind == STK_Enum || left->kind == STK_Array || left->kind == STK_Lambda || (left->kind == STK_String && op != BOP_Add);
        if (plain && !equality && right->kind == STK_Class && right->cls != NULL)
            ReportOperator(t, TF(t, "The built-in operator '%s' takes no object ('%s' %s '%s') - an operator of a class is chosen by its left operand only: write the object on the left",
                symbol, S_(t, left), symbol, S_(t, right)), line);
        return NULL;
    }
    if (left->cls == NULL || IsInterface(t, left->cls) || !FullyKnown(t, left)) return NULL;
    if ((result = ClassOperator(t, left, name, symbol, 1, args, rightExpr, line)) != NULL) return result;
    if (FindMethods(t, left, name, 1)->count > 0 || equality || !fcArgKnown(t, right) || right->kind == STK_Undefined || (op == BOP_Add && right->kind == STK_String)
        || SubtypeDeclares(t, left->cls, name)) return NULL;
    ReportOperator(t, TF(t, "No operator '%s' of '%s' takes (%s) - '%s' declares no 'operator%s', and the built-in '%s' takes no object", symbol, S_(t, left), S_(t, right),
        S_(t, left), symbol, symbol), line);
    return NULL;
}

/* ---- the `where` conditions of a type parameter (SPEC 5.8, TYPING 4) ----
 * Compared by the type relation, not by name: the condition is a whole type (`is of IEnumerable<int>`, `is of int[]`, `is of K` with another type parameter),
 * the argument too - an array is not its element type, a type parameter of the place counts as what its own conditions say. A plain value type in a
 * condition takes every width and unit of it (`is of float`: `float[32]`, `float:m`), nothing is converted (an `int` is no `float` here);
 * `is of generic List` takes a List with any type arguments, `is of generic IEnumerable` an array, a buffer and a string too. */
/* Strict: written type arguments (`new`, a base, a declared type, a call). Inferred: found from the arguments of a call; what is not known is left to the run
 * time. Element: the type argument of the receiver, for a method with a condition on it; what is not known is left to the run time. */
enum { WM_Strict, WM_Inferred, WM_Element };
static FcTypeParam* WhereParamOf(FcTC* t, const FcST* arg) {   /* the type parameter of the place an argument names (its conditions), NULL: not known here */
    const char* tp = arg->typeParam;
    const char* at;
    FcList* params;
    FcTypeParam* own;
    int k;
    if (tp == NULL || tp[0] != '$' || (at = strchr(tp, '@')) == NULL) return NULL;
    params = at[1] == 0 ? t->bodyTypeParams : t->cls && streq0(at + 1, t->cls->name) ? t->cls->typeParams : NULL;
    k = atoi(tp + 1);
    if (params == NULL || k < 0 || k >= params->count) return NULL;
    own = (FcTypeParam*)params->items[k];
    if (at[1] != 0 && t->bodyReceiverWhere != NULL)   /* (in a method that asks something of the `T` of its class: the conditions of both) */
        for (k = 0; k < t->bodyReceiverWhere->count; k++) {
            const FcTypeParam* asked = (const FcTypeParam*)t->bodyReceiverWhere->items[k];
            FcTypeParam* both;
            int g, h, q;
            if (!streq0(asked->name, own->name)) continue;
            if (own->constraintGroups->count == 0) return (FcTypeParam*)asked;
            both = (FcTypeParam*)fcAlloc(TC_, sizeof *both);
            *both = *own;
            both->constraintGroups = fcListNew(TC_);
            for (g = 0; g < own->constraintGroups->count; g++)
                for (h = 0; h < asked->constraintGroups->count; h++) {
                    FcTypeConstraintGroup* joined = (FcTypeConstraintGroup*)fcAlloc(TC_, sizeof *joined);
                    FcList* more = ((FcTypeConstraintGroup*)asked->constraintGroups->items[h])->constraints;
                    joined->constraints = fcListCopy(TC_, ((FcTypeConstraintGroup*)own->constraintGroups->items[g])->constraints);
                    for (q = 0; q < more->count; q++) fcListAdd(TC_, joined->constraints, more->items[q]);
                    fcListAdd(TC_, both->constraintGroups, joined);
                }
            return both;
        }
    return own;
}
static bool WhereUnit(FcTC* t, const char* have, const FcTypeConstraint* tc) { return have != NULL && fcUnitsCompatible(TC_, have, tc->name); }
static bool WhereIsOf(FcTC* t, const FcST* arg, const FcTypeConstraint* tc, FcDict* map, int mode, int depth);
static bool WhereImplies(FcTC* t, const FcTypeConstraint* have, const FcTypeConstraint* want, FcDict* map, int mode, int depth) {
    if (have->kind != want->kind) return false;
    if (have->kind == TCK_IsIn) return WhereUnit(t, have->name, want);
    return WhereIsOf(t, DeclaredOrDynamic(t, have->type, 0, NULL), want, map, mode, depth + 1);
}
/* one condition for a type parameter of the place: each of its own alternatives (`,`) says it */
static bool WhereParamImplies(FcTC* t, const FcTypeParam* own, const FcTypeConstraint* want, FcDict* map, int mode, int depth) {
    int g, k;
    if (own->constraintGroups->count == 0) return false;
    for (g = 0; g < own->constraintGroups->count; g++) {
        FcList* have = ((FcTypeConstraintGroup*)own->constraintGroups->items[g])->constraints;
        bool said = false;
        for (k = 0; k < have->count && !said; k++) said = WhereImplies(t, (const FcTypeConstraint*)have->items[k], want, map, mode, depth);
        if (!said) return false;
    }
    return true;
}
static bool WhereIsOf(FcTC* t, const FcST* arg, const FcTypeConstraint* tc, FcDict* map, int mode, int depth) {
    const FcTypeRef* ref = tc->type;
    const FcST* want;
    bool fromMap;
    if (depth > 16) return true;
    fromMap = map != NULL && fcDictHas(map, ref->baseName);
    want = stOpenArray(TC_, DeclaredOrDynamic(t, ref, 0, map));
    if (want->declaredAny && want->typeParam == NULL) return true;   /* (`is of any`, or `is of K` with an `any` for K) */
    if (arg->typeParam != NULL) {
        FcTypeParam* own;
        if (want->typeParam != NULL && streq0(arg->typeParam, want->typeParam)) return true;
        own = WhereParamOf(t, arg);
        if (own == NULL) return mode >= WM_Inferred;
        return WhereParamImplies(t, own, tc, map, mode, depth);
    }
    if (want->typeParam != NULL) return false;   /* (`is of K`, K a type parameter of the place: only K itself) */
    if (stIsDynamic(want)) return fromMap;       /* (a type that is not known: nothing is one) */
    if (stIsDynamic(arg) || arg->kind == STK_Undefined) return false;
    switch (want->kind) {
        case STK_Int: case STK_Float: case STK_Word: case STK_Bool: case STK_Char: case STK_String:
            if (arg->kind != want->kind) return false;
            if (want->raw && !arg->raw) return false;
            if (!fromMap && ref->unit == NULL) return ref->bitWidth == FC_NULL_INT || want->raw || SameWidth(t, arg, want);
            return SameValueType(arg, want) && SameWidth(t, arg, want);
        case STK_Enum: return arg->kind == STK_Enum && streq0(arg->cls, want->cls);
        case STK_Object: return arg->kind == STK_Object || arg->kind == STK_Class || arg->kind == STK_Array;
        case STK_Lambda: return arg->kind == STK_Lambda && TypeFits(t, arg, want);
        case STK_Array: return arg->kind == STK_Array && SameTypeArg(t, stNoDa(TC_, arg), stNoDa(TC_, want), 0, NULL);   /* (a `defined int[]` is of `int[]`) */
        case STK_Class: {
            FcList* params;
            if (arg->kind == STK_Array || arg->kind == STK_String) {
                if (want->args == NULL) return IsEnumerableName(t, want->cls);   /* (`is of generic IEnumerable`: an array is an `IEnumerable<int>`) */
                return TypeFits(t, arg, want);
            }
            if (arg->kind != STK_Class) return false;
            if (!streq0(arg->cls, want->cls) && !DerivesFrom(t, arg->cls, want->cls)) return false;
            if (want->args == NULL || want->args->count == 0) return true;
            params = TaTypeParams(t, arg->cls);
            if ((arg->args == NULL || arg->args->count == 0) && params != NULL && params->count > 0) return false;   /* (`is of List` says nothing of `is of List<int>`) */
            return TypeFits(t, arg, want);
        }
        default: return false;
    }
}
static void WhereRefText(FcBuf* b, const FcTypeRef* r) {   /* a type as it is written, with its arrays and units (fcTrString leaves them out) */
    int i;
    if (r->frozen) fcBufStr(b, "frozen ");
    if (r->nonNull) fcBufStr(b, "defined ");
    if (r->mayUndef) fcBufStr(b, "undefined ");
    if (r->lambdaSignature) { fcTrText(b, r); return; }
    if (r->anyArgs) fcBufStr(b, "generic ");
    if (r->isUnsigned && r->bitWidth == 8 && streq0(r->baseName, "int")) fcBufStr(b, "byte");
    else { fcBufStr(b, r->baseName); if (r->bitWidth != FC_NULL_INT) fcBufFmt(b, "[%d]", r->bitWidth); }
    if (r->typeArgs && r->typeArgs->count > 0) {
        fcBufChar(b, '<');
        for (i = 0; i < r->typeArgs->count; i++) { if (i) fcBufStr(b, ", "); WhereRefText(b, (const FcTypeRef*)r->typeArgs->items[i]); }
        fcBufChar(b, '>');
    }
    if (r->unit) fcBufFmt(b, ":%s", r->unit);
    for (i = 0; i < r->pointerDepth; i++) fcBufChar(b, '*');
    for (i = 0; i < r->arrayRank; i++) fcBufStr(b, "[]");
}
static const char* WhereRefString(FcTC* t, const FcTypeRef* r) { FcBuf b = {0}; fcBufStr(&b, ""); WhereRefText(&b, r); return fcBufDone(TC_, &b); }
static const char* WhereText(FcTC* t, const FcTypeParam* tp) {   /* the conditions as they are written */
    FcBuf b = {0};
    int g, k;
    for (g = 0; g < tp->constraintGroups->count; g++) {
        FcList* l = ((FcTypeConstraintGroup*)tp->constraintGroups->items[g])->constraints;
        if (g) fcBufStr(&b, ", ");
        for (k = 0; k < l->count; k++) {
            const FcTypeConstraint* tc = (const FcTypeConstraint*)l->items[k];
            if (k) fcBufStr(&b, " : ");
            if (tc->kind == TCK_IsIn) fcBufFmt(&b, "is in \"%s\"", tc->name);
            else { fcBufStr(&b, "is of "); WhereRefText(&b, tc->type); }
        }
    }
    return fcBufDone(TC_, &b);
}
static const char* WhereArgText(FcTC* t, const FcST* arg) { const FcTypeParam* own = arg->typeParam ? WhereParamOf(t, arg) : NULL; return own ? own->name : ArgS_(t, arg); }
/* a type parameter of the place as the argument: each alternative (`,`) of its own conditions satisfies one of `tp` */
static bool WhereParamMet(FcTC* t, const FcTypeParam* own, const FcTypeParam* tp, FcDict* map, int mode) {
    int o, g, k, h;
    if (own->constraintGroups->count == 0) return false;
    for (o = 0; o < own->constraintGroups->count; o++) {
        FcList* have = ((FcTypeConstraintGroup*)own->constraintGroups->items[o])->constraints;
        bool met = false;
        for (g = 0; g < tp->constraintGroups->count && !met; g++) {
            FcList* want = ((FcTypeConstraintGroup*)tp->constraintGroups->items[g])->constraints;
            met = true;
            for (k = 0; k < want->count && met; k++) {
                bool said = false;
                for (h = 0; h < have->count && !said; h++) said = WhereImplies(t, (const FcTypeConstraint*)have->items[h], (const FcTypeConstraint*)want->items[k], map, mode, 0);
                met = said;
            }
        }
        if (!met) return false;
    }
    return true;
}
/* An argument for a type parameter against its conditions. `ref`: as written (NULL: found from the arguments of the call or the receiver). */
static bool WhereMet(FcTC* t, const FcTypeParam* tp, const FcST* arg, const FcTypeRef* ref, FcDict* map, int mode) {
    const char* unit;
    int g, k;
    if (tp->constraintGroups->count == 0) return true;
    if (mode >= WM_Inferred && (arg == NULL || arg->kind == STK_Undefined || (stIsDynamic(arg) && arg->typeParam == NULL))) return true;
    if (arg->typeParam != NULL) {
        const FcTypeParam* own = WhereParamOf(t, arg);
        if (own == NULL) return mode >= WM_Inferred;
        if (WhereParamMet(t, own, tp, map, mode)) return true;   /* (else `is of K` with K itself, below) */
    }
    /* (`P<mm>`: a unit stands as the type argument; `P<float:mm>`) */
    unit = ref == NULL ? (arg->unit && !fcUIsUnitless(arg->unit) ? fcUText(TC_, arg->unit) : NULL) : ref->unit == NULL ? ref->baseName : fcStartsWith(ref->unit, "any ") ? ref->unit + 4 : ref->unit;
    if (ref == NULL && stIsNumber(arg) && arg->unit == NULL) { if (mode < WM_Inferred) mode = WM_Inferred; }
    for (g = 0; g < tp->constraintGroups->count; g++) {
        FcList* l = ((FcTypeConstraintGroup*)tp->constraintGroups->items[g])->constraints;
        bool all = true;
        for (k = 0; k < l->count && all; k++) {
            const FcTypeConstraint* tc = (const FcTypeConstraint*)l->items[k];
            if (tc->kind == TCK_IsOf) all = WhereIsOf(t, arg, tc, map, mode, 0);
            else if (arg->typeParam != NULL) all = false;
            else if (ref == NULL && stIsNumber(arg) && arg->unit == NULL) all = true;   /* (its unit is not known) */
            else all = WhereUnit(t, unit, tc);
        }
        if (all) return true;
    }
    return false;
}
static bool WhereOnce(FcTC* t, const void* site) {   /* (an expression is typed more than once) */
    if (t->reportedWhere == NULL) t->reportedWhere = fcDictNew(TC_, FC_KEY_PTR);
    return fcSetAdd(t->reportedWhere, site);
}
/* written type arguments: `new Box<Dog>()`, `class Kennel : Box<Dog>`, `Pick<Dog>(x)` */
static void CheckWhere(FcTC* t, FcList* typeParams, FcList* refs, const char* of, const void* site, int line) {
    FcList* args = fcListNew(TC_);
    FcDict* map;
    int i;
    if (typeParams == NULL || refs == NULL || t->source < t->reportFrom) return;
    for (i = 0; i < refs->count; i++) fcListAdd(TC_, args, (void*)stOpenArray(TC_, DeclaredOrDynamic(t, (const FcTypeRef*)refs->items[i], 0, NULL)));
    map = MapFor(t, typeParams, args);
    for (i = 0; i < typeParams->count && i < refs->count; i++) {
        const FcTypeParam* tp = (const FcTypeParam*)typeParams->items[i];
        const FcTypeRef* ref = (const FcTypeRef*)refs->items[i];
        if (WhereMet(t, tp, (const FcST*)args->items[i], ref, map, WM_Strict) || !WhereOnce(t, site)) continue;
        ReportError(t, TC_WhereCode, TF(t, "Type argument '%s' for type parameter '%s' of '%s' does not satisfy any of the 'where' conditions (%s)", WhereRefString(t, ref), tp->name, of,
            WhereText(t, tp)), line);
    }
}
static FcTypeRef* WhereCastRef(FcTC* t, const FcTypeRef* type, const char* name, const FcTypeRef* by, bool* used);
static FcTypeRef* fcTrNew(FcCtx* c, const char* name);
static bool ParamsShow(FcTC* t, const FcMethodDecl* method, const char* name) {
    bool shown = false;
    int i;
    for (i = 0; i < method->params->count && !shown; i++) {
        const FcLambdaParam* p = (const FcLambdaParam*)method->params->items[i];
        if (p != NULL && p->type != NULL && p->type->lambdaSignature != NULL && (p->type->lambdaSignature->isSelector || p->type->lambdaSignature->isExpression)) return true;
        if (p != NULL && p->type != NULL) WhereCastRef(t, p->type, name, fcTrNew(TC_, name), &shown);
    }
    return shown;
}
/* the call of a generic method (its type arguments written or found from the arguments, `map`), and what a method of `class extends T[]` asks of `T` */
static void CheckWhereOfCall(FcTC* t, FcCallExpr* c, FcMethodDecl* method, FcDict* map) {
    void* found;
    int i;
    if (t->source < t->reportFrom || (map == NULL && !(method->ofInterface && method->receiverWhere))) return;
    if (method->typeParams && map != NULL)
        for (i = 0; i < method->typeParams->count; i++) {
            const FcTypeParam* tp = (const FcTypeParam*)method->typeParams->items[i];
            const FcTypeRef* ref = c->typeArgs && i < c->typeArgs->count ? (const FcTypeRef*)c->typeArgs->items[i] : NULL;
            /* (a type parameter no parameter shows - `T Make<T>() where T is of Animal`: `Make()` says nothing of it, and nothing asks its condition) */
            if (ref == NULL && tp->constraintGroups->count > 0 && !ParamsShow(t, method, tp->name)) {
                if (WhereOnce(t, c))
                    Report(t, TC_ArgumentCode, TF(t, "'%s' asks 'where %s %s', and no argument says what '%s' is - write the type arguments, '%s<...>(...)'", method->name, tp->name, WhereText(t, tp), tp->name, method->name), c->h.line);
                continue;
            }
            if (!fcDictTry(map, tp->name, &found) || WhereMet(t, tp, (const FcST*)found, ref, map, ref == NULL ? WM_Inferred : WM_Strict) || !WhereOnce(t, c)) continue;
            ReportError(t, TC_WhereCode, TF(t, "Type argument '%s' for type parameter '%s' of '%s' does not satisfy any of the 'where' conditions (%s)",
                ref ? WhereRefString(t, ref) : WhereArgText(t, (const FcST*)found), tp->name, method->name, WhereText(t, tp)), c->h.line);
        }
    if (method->receiverWhere)
        for (i = 0; i < method->receiverWhere->count; i++) {
            const FcTypeParam* tp = (const FcTypeParam*)method->receiverWhere->items[i];
            FcClassDecl* owner;
            if (tp->stands) found = (void*)DeclaredOrDynamic(t, tp->stands, 0, map);
            else if (!fcDictTry(map, tp->name, &found)) continue;
            /* (a `List<any>`, an `any[]`: an `any` is cast, as where it is an argument - CheckWhereAnyArguments; not a type parameter of the code around) */
            if (stIsDynamic((const FcST*)found) && ((const FcST*)found)->typeParam == NULL && tp->constraintGroups->count > 0) {
                const FcExpr* on = c->callee->kind == EK_MemberExpr ? ((const FcMemberExpr*)c->callee)->target : NULL;
                FcList* first = ((FcTypeConstraintGroup*)tp->constraintGroups->items[0])->constraints;
                const FcTypeRef* by = first->count > 0 ? ((const FcTypeConstraint*)first->items[0])->type : NULL;
                FcBuf cast = {0};
                if (on == NULL || on->kind == EK_ArrayLiteralExpr || on->kind == EK_ThisExpr || !WhereOnce(t, c)) continue;
                if (by && by->typeArgs == NULL && by->arrayRank == 0) { fcBufStr(&cast, ", 'x!"); WhereRefText(&cast, by); fcBufStr(&cast, "'"); }
                Report(t, TC_ArgumentCode, TF(t, "'%s' is a method 'where %s %s', and '%s' is 'any' here - cast the elements%s, or declare their type", method->name, tp->name, WhereText(t, tp), tp->name, fcBufDone(TC_, &cast)), c->h.line);
                continue;
            }
            if (WhereMet(t, tp, (const FcST*)found, NULL, map, WM_Element) || !WhereOnce(t, c)) continue;
            owner = (FcClassDecl*)fcDictGet(t->classes, "$array");
            if (owner && fcListHasPtr(owner->members, method))
                ReportError(t, TC_WhereCode, TF(t, "'%s' is a method of arrays 'where %s %s' - the element type '%s' of this array does not satisfy it", method->name, tp->name, WhereText(t, tp),
                    WhereArgText(t, (const FcST*)found)), c->h.line);
            else
                ReportError(t, TC_WhereCode, TF(t, "'%s' is a method 'where %s %s' - the type argument '%s' for '%s' does not satisfy it", method->name, tp->name, WhereText(t, tp),
                    WhereArgText(t, (const FcST*)found), tp->name), c->h.line);
        }
}

/* A value of type `any` for a parameter whose type uses a type parameter with conditions (`Feed<T>(T a) where T is of Animal`): what an `int` parameter says of
 * it - the run time checks the value, the cast says it (the owner, 23.12.2026: "Cast verlangen"). `T` in the type replaced by what a condition names. */
static FcTypeRef* fcTrCopy(FcCtx* c, const FcTypeRef* t);
static FcTypeRef* fcTrNew(FcCtx* c, const char* name);
static FcTypeRef* WhereCastRef(FcTC* t, const FcTypeRef* type, const char* name, const FcTypeRef* by, bool* used) {
    FcTypeRef* r;
    int i;
    if (streq0(type->baseName, name) && type->lambdaSignature == NULL) {
        r = fcTrCopy(TC_, by);
        r->byRef = type->byRef;
        r->arrayRank += type->arrayRank;
        if (r->frozen) r->plainRanks += type->arrayRank;
        *used = true;
        return r;
    }
    r = fcTrCopy(TC_, type);
    if (type->lambdaSignature && !type->lambdaSignature->isSelector && !type->lambdaSignature->isExpression) {   /* (`R lambda<T>`) */
        FcLambdaSignature* ls = (FcLambdaSignature*)fcAlloc(TC_, sizeof *ls);
        const FcTypeRef* result = type->lambdaSignature->returnType ? type->lambdaSignature->returnType : NULL;
        *ls = *type->lambdaSignature;
        ls->paramTypeNames = fcListNew(TC_);
        ls->paramTypes = fcListNew(TC_);
        for (i = 0; type->lambdaSignature->paramTypes && i < type->lambdaSignature->paramTypes->count; i++) {
            FcTypeRef* p = WhereCastRef(t, (const FcTypeRef*)type->lambdaSignature->paramTypes->items[i], name, by, used);
            fcListAdd(TC_, ls->paramTypes, p);
            fcListAdd(TC_, ls->paramTypeNames, (void*)TF(t, "%s%s", p->byRef ? "ref " : "", WhereRefString(t, p)));
        }
        if (result == NULL && streq0(ls->returnTypeName, name)) result = fcTrNew(TC_, name);
        if (result != NULL) ls->returnType = WhereCastRef(t, result, name, by, used);
        r->lambdaSignature = ls;
        return r;
    }
    if (type->typeArgs) {
        r->typeArgs = fcListNew(TC_);
        for (i = 0; i < type->typeArgs->count; i++) fcListAdd(TC_, r->typeArgs, WhereCastRef(t, (const FcTypeRef*)type->typeArgs->items[i], name, by, used));
    }
    return r;
}
/* The elements of `arg` for a parameter type that uses `name` are `any`: an `any[]` for a `T[]`, a `List<any>` for a `List<T>` or an `IEnumerable<T>` */
static bool WhereAnyInside(FcTC* t, const FcTypeRef* whole, const char* name, const FcST* arg) {
    int i, rank = whole->arrayRank;
    if (streq0(whole->baseName, name) && rank > 0) {
        for (; rank > 0 && arg != NULL && arg->kind == STK_Array; rank--) arg = arg->element;
        return rank == 0 && arg != NULL && RelDeclaredAny(arg);
    }
    if (rank > 0 || whole->typeArgs == NULL) return false;
    if (arg->kind == STK_Array) return whole->typeArgs->count == 1 && streq0(((const FcTypeRef*)whole->typeArgs->items[0])->baseName, name) && ((const FcTypeRef*)whole->typeArgs->items[0])->arrayRank == 0
        && arg->element != NULL && RelDeclaredAny(arg->element);
    if (arg->kind != STK_Class || arg->cls == NULL) return false;
    if ((arg = AsBase(t, arg, NameOf(t, whole))) == NULL || arg->args == NULL) return false;
    for (i = 0; i < whole->typeArgs->count && i < arg->args->count; i++) {
        const FcTypeRef* a = (const FcTypeRef*)whole->typeArgs->items[i];
        if (streq0(a->baseName, name) && a->arrayRank == 0 && a->lambdaSignature == NULL && RelDeclaredAny((const FcST*)arg->args->items[i])) return true;
        if (a->lambdaSignature == NULL && arg->args->items[i] != NULL && (a->arrayRank > 0 || a->typeArgs != NULL) && WhereAnyInside(t, a, name, (const FcST*)arg->args->items[i])) return true;   /* (`List<List<any>>`) */
    }
    return false;
}
/* (the arguments for the check of the declared types: one reported here is not reported there again) */
static FcList* CheckWhereAnyArguments(FcTC* t, FcCallExpr* c, FcMethodDecl* method, FcDict* map, FcList* params, FcList* args) {
    FcList* rest = args;
    int i, k, g, j;
    if (method->typeParams == NULL || (c->typeArgs && c->typeArgs->count > 0)) return args;
    for (i = 0; i < args->count && i < params->count; i++) {
        const FcLambdaParam* p = (const FcLambdaParam*)params->items[i];
        const FcST* arg = (const FcST*)args->items[i];
        const FcExpr* ae = (const FcExpr*)c->args->items[i];
        if (p == NULL || p->byRef || p->type == NULL || (!IsDynamicValue(arg) && (p->type->lambdaSignature != NULL || (arg->kind != STK_Array && arg->kind != STK_Class)))) continue;
        for (k = 0; k < method->typeParams->count; k++) {
            const FcTypeParam* tp = (const FcTypeParam*)method->typeParams->items[k];
            const char* name = ae->kind == EK_IdentifierExpr ? ((const FcIdentifierExpr*)ae)->name : "x";
            FcBuf casts = {0};
            FcBuf shown = {0};
            FcTypeRef* whole;
            bool uses = false, inside;
            if (tp->constraintGroups->count == 0) continue;
            whole = fcTrCopy(TC_, p->type);
            whole->arrayRank += p->arrayRanks->count;
            WhereCastRef(t, whole, tp->name, fcTrNew(TC_, tp->name), &uses);
            inside = !IsDynamicValue(arg);
            if (!uses || (inside && (ae->kind == EK_ArrayLiteralExpr || !WhereAnyInside(t, whole, tp->name, arg)))) continue;
            for (g = 0; g < tp->constraintGroups->count; g++) {
                FcList* l = ((FcTypeConstraintGroup*)tp->constraintGroups->items[g])->constraints;
                FcTypeRef* by = NULL;
                const char* unit = NULL;
                bool named = true;
                for (j = 0; j < l->count; j++) {
                    const FcTypeConstraint* tc = (const FcTypeConstraint*)l->items[j];
                    if (tc->kind == TCK_IsIn) unit = tc->name; else if (by == NULL) by = tc->type;
                }
                if (by == NULL) by = fcTrNew(TC_, "float");
                if (unit && by->unit == NULL && by->arrayRank == 0) { by = fcTrCopy(TC_, by); by->unit = unit; }
                /* (`where B is of A`: what the call has for A - `x!Dog` -; where that is not known no cast can name it) */
                for (j = 0; j < method->typeParams->count && named; j++) {
                    bool names = false;
                    void* has;
                    const char* other = ((const FcTypeParam*)method->typeParams->items[j])->name;
                    WhereCastRef(t, by, other, by, &names);
                    if (names && (map == NULL || !fcDictTry(map, other, &has) || stIsDynamic((const FcST*)has))) named = false;
                }
                if (!named) continue;
                if (map != NULL && TypeMentions(by, map, 0)) {
                    const FcST* bound = DeclaredOrDynamic(t, by, 0, map);
                    if (whole->arrayRank == 0 && streq0(whole->baseName, tp->name) && CastWanted(t, bound)) { fcBufFmt(&casts, "%s'%s!%s'", casts.len ? " or " : "", name, CastTypeText(t, bound)); continue; }
                    named = false;
                }
                for (j = 0; j < method->typeParams->count && named; j++) {
                    bool names = false;
                    WhereCastRef(t, by, ((const FcTypeParam*)method->typeParams->items[j])->name, by, &names);
                    if (names) named = false;
                }
                if (!named) continue;
                /* (a `List<any>` is no `List<float>` and no cast makes one of it: a copy does) */
                if (inside && arg->kind == STK_Class) {
                    FcTypeRef* list;
                    if (!streq0(PlainName(t, arg->cls), "List") || whole->typeArgs == NULL || whole->typeArgs->count != 1) continue;
                    list = fcTrCopy(TC_, whole);
                    list->baseName = "List";
                    fcBufFmt(&casts, "%s'copy!", casts.len ? " or " : "");
                    WhereRefText(&casts, WhereCastRef(t, list, tp->name, by, &uses));
                    fcBufFmt(&casts, " %s'", name);
                    continue;
                }
                fcBufFmt(&casts, "%s'%s!", casts.len ? " or " : "", name);
                if (whole->lambdaSignature) {   /* (`R lambda<T>`: what is not known is `any`) */
                    FcTypeRef* cast = WhereCastRef(t, whole, tp->name, by, &uses);
                    for (j = 0; j < method->typeParams->count; j++) if (j != k) cast = WhereCastRef(t, cast, ((const FcTypeParam*)method->typeParams->items[j])->name, fcTrNew(TC_, "any"), &uses);
                    fcBufChar(&casts, '(');
                    WhereRefText(&casts, cast);
                    fcBufChar(&casts, ')');
                } else WhereRefText(&casts, WhereCastRef(t, whole, tp->name, by, &uses));
                fcBufChar(&casts, '\'');
            }
            WhereRefText(&shown, whole);
            Report(t, TC_ArgumentCode, TF(t, "Cannot assign %s to parameter '%s' of '%s' of type '%s' ('where %s %s') without a cast - write %s where the value certainly is one",
                inside ? TF(t, "a value of type '%s'", S_(t, arg)) : arg->declaredAny ? "a value of type 'any'" : "a value whose type is not known here ('any')", p->name, method->name, fcBufDone(TC_, &shown), tp->name, WhereText(t, tp),
                casts.len ? fcBufDone(TC_, &casts) : inside ? "a copy with the type it needs" : TF(t, "a cast to its type ('%s!...')", name)), ae->line);
            if (!inside) {
                FcST* quiet = stCopy(TC_, arg);
                quiet->silent = true;
                if (rest == args) rest = fcListCopy(TC_, args);
                rest->items[i] = quiet;
            }
            break;
        }
    }
    return rest;
}

static const FcST* InferOverloadedCall(FcTC* t, FcCallExpr* c, FcList* candidates, const char* receiverClass, bool virtualCall, const FcST* receiver) {
    FcList* args = fcListNew(TC_);
    FcCand* picked;
    FcMethodDecl* method;
    FcDict* map;
    const char* hint;
    int i;
    for (i = 0; i < c->args->count; i++) fcListAdd(TC_, args, (void*)InferOverloadArg(t, candidates, c->argNames, (FcExpr*)c->args->items[i], i));
    if (!(picked = PickOverloadFor(t, candidates, args, c->argNames == NULL ? c->args : NULL, (FcExpr*)c, TF(t, "'%s'", ((FcCand*)candidates->items[0])->method->name), c->h.line))) {
        const char* name = ((FcCand*)candidates->items[0])->method->name;
        if (receiver != NULL && receiver->kind == STK_Class && receiver->cls != NULL && c->argNames == NULL && (FullyKnown(t, receiver) || InterfaceFullyKnown(t, receiver))
            && NoOverloadFits(t, candidates, args) && !(virtualCall && SubtypeMayTake(t, receiver->cls, name, args)))
            (t->treeTypes != NULL ? Report : ReportError)(t, TC_ArgumentCode, NoOverloadText(t, TF(t, "overload of '%s' of '%s'", name, S_(t, receiver)), name, candidates, args), c->h.line);
        return ST_DYNAMIC;
    }
    method = picked->method;
    map = picked->map;
    if (receiverClass != NULL && (hint = OverloadHintFor(t, method, candidates, args, receiverClass, virtualCall)) != NULL) fcDictPut(t->rr->overloadHints, c, (void*)hint);
    if (method->typeParams && method->typeParams->count > 0) {
        map = map ? fcDictCopy(TC_, map) : fcDictNew(TC_, FC_KEY_STR);
        if (c->typeArgs && c->typeArgs->count > 0)
            for (i = 0; i < method->typeParams->count; i++) fcDictPut(map, ((FcTypeParam*)method->typeParams->items[i])->name, (void*)TypeArgOf(t, (FcTypeRef*)c->typeArgs->items[i], map));
        else {
            FcDict* open = fcDictNew(TC_, FC_KEY_STR);
            for (i = 0; i < method->typeParams->count; i++) fcSetAdd(open, ((FcTypeParam*)method->typeParams->items[i])->name);
            FC_DICT_EACH(open, e) fcDictRemove(map, e->key);
            t->bindPlaces = NULL;
            for (i = 0; i < args->count && i < method->params->count; i++)
                BindValue(t, ((FcLambdaParam*)method->params->items[i])->type, ((FcLambdaParam*)method->params->items[i])->arrayRanks->count, (const FcExpr*)c->args->items[i],
                    (const FcST*)args->items[i], i, args->count, map, open);
            BindRefArguments(t, method->params, args, c->args, map, open);
            fcPutMethodTypeArgs(t, (FcExpr*)c, method->typeParams, map);
            CheckWhereOfCall(t, c, method, map);
            map = WithOpen(t, map, open);
        }
        if (c->typeArgs && c->typeArgs->count > 0) CheckWhereOfCall(t, c, method, map);
    } else CheckWhereOfCall(t, c, method, map);
    CheckArguments(t, method->params, CheckWhereAnyArguments(t, c, method, map, method->params, args), c->args, method->name, map);
    CheckRefAcross(t, c, method, receiver, method->params);
    NoteCallFull(t, (FcExpr*)c, MethodKey(t, method->name, method->params->count), method->params, fcTakeParams(t, method->params, args->count), args, c->args, method);
    CheckStoredArguments(t, method, fcTakeParams(t, method->params, args->count), c->args);
    return ResultOf(t, method, map);
}

static const FcST* InferCallCore(FcTC* t, FcCallExpr* c) {
    const char* receiverClass = NULL;
    bool virtualCall = true;
    FcMethodDecl* method = NULL;
    FcDict* map = NULL;
    const FcST* lambda = NULL;
    const char* name = "the lambda";
    const FcST* calleeTarget = NULL;
    const FcST* implicitClass = NULL;
    FcList* candidates = NULL;
    FcList* argParams;
    FcDict* open = NULL;
    FcDict* places = NULL;
    FcList* args;
    int i, k;
    if (c->callee->kind == EK_MemberExpr && ((FcMemberExpr*)c->callee)->target->kind == EK_IdentifierExpr) {
        bool anyTake = false;
        for (i = 0; i < c->args->count; i++) if (fcIsTakeExpr((FcExpr*)c->args->items[i])) anyTake = true;
        if (anyTake) CheckTakeIntoCopy(t, ((FcIdentifierExpr*)((FcMemberExpr*)c->callee)->target)->name, c->h.line);
    }
    if (c->callee->kind == EK_MemberExpr) {
        FcMemberExpr* m = (FcMemberExpr*)c->callee;
        const FcST* target = IsColorColorRoot(t, m->target) ? ST_DYNAMIC : Infer(t, m->target);
        bool staticCall = false;
        const char* staticClass;
        const char* baseClass;
        const FcST* builtin;
        const FcST* extended;
        if (stIsDynamic(target) && (staticClass = StaticClassRef(t, m->target)) != NULL) { target = stClassOf(TC_, staticClass, NULL); staticCall = true; virtualCall = false; }
        if (m->target->kind == EK_BaseExpr) virtualCall = false;
        /* (base.M(...): the arguments are checked against the method of the base class as at every call - DECISIONS 21.12.2026 (6), point 7) */
        if (m->target->kind == EK_BaseExpr && stIsDynamic(target) && (baseClass = BaseClassName(t)) != NULL) target = BaseClassType(t, baseClass);
        if (staticCall) CheckAccess(t, target, m->name, MU_Call, c->args->count, m->h.line, true, false);
        else if (m->target->kind == EK_BaseExpr && (baseClass = BaseClassName(t)) != NULL) CheckAccess(t, stClassOf(TC_, baseClass, NULL), m->name, MU_Call, c->args->count, m->h.line, false, true);
        else { CheckAccess(t, target, m->name, MU_Call, c->args->count, m->h.line, false, false); if (!HasMethodNamed(t, target, m->name)) NoteTwinUse(t, target, &m->name); }   /* (the lambda in a field) */
        receiverClass = target->cls;
        calleeTarget = target;
        if (!staticCall) NoteReceiverTypeArgs(t, (FcExpr*)c, target);
        if ((builtin = BuiltinCallType(t, target, m->name, c->args->count)) != NULL) { for (i = 0; i < c->args->count; i++) InferLoose(t, (FcExpr*)c->args->items[i]); return builtin; }
        /* (a string has the methods of `class extends IEnumerable<T>` with `char` for T: checked like the call of a method of an array) */
        if (!staticCall && target->kind == STK_String && (candidates = InterfaceMethodsOfString(t, target, m->name, c->args->count)) != NULL) virtualCall = false;
        else if (!staticCall && (extended = ExtensionCallType(t, target, m->name, c->args->count)) != NULL) {
            FcList* inferred = fcListNew(TC_);
            for (i = 0; i < c->args->count; i++) fcListAdd(TC_, inferred, (void*)InferLoose(t, (FcExpr*)c->args->items[i]));
            ExtensionNoOverloadFits(t, target, m->name, inferred, c->args, c->h.line);
            return extended;
        }
        if (target->kind == STK_Class) {
            const FcST* field;
            candidates = FindMethods(t, target, m->name, c->args->count);
            if (candidates->count == 0 && (field = FindMember(t, target, m->name)) != NULL && field->kind == STK_Lambda) { lambda = field; name = m->name; }
            if (candidates->count == 0 && streq0(m->name, "ToString") && c->args->count == 0 && FullyKnown(t, target)) {
                bool overridden = false;
                FC_DICT_EACH(t->classes, e) if (DerivesFrom(t, (const char*)e->key, target->cls) && HasMethodNamed(t, stClassOf(TC_, (const char*)e->key, NULL), "ToString")) overridden = true;
                if (!overridden) { for (i = 0; i < c->args->count; i++) InferLoose(t, (FcExpr*)c->args->items[i]); return ST_STRING; }
            }
        } else if (!staticCall && target->kind == STK_Array) {
            candidates = ArrayExtensionCandidates(t, target, m->name, c->args->count);
            if (candidates->count > 0 && target->frozen && !((FcCand*)candidates->items[0])->method->ofInterface)   /* (linq and every other extension of an interface an array is only reads) */
                ReportError(t, TC_FrozenWriteCode, TF(t, "'%s' comes from 'class extends T[]', whose methods may write the array - a '%s' never changes: extend 'IEnumerable<T>' where the method only reads, or call it on a copy that can be written ('copy!%s xs')",
                    m->name, S_(t, target), S_(t, stThawed(TC_, target))), c->h.line);
            if (candidates->count > 0) virtualCall = false; else candidates = NULL;
            /* (the receiver is the method's `T this[]`: typed like a parameter of that type, see arrayReceivers - an array of arrays by its innermost
             * element, with its rank) */
            if (candidates != NULL && t->treeTypes == NULL && t->rr->arrayReceivers != NULL) {
                const FcST* e = target->element;
                FcTypeRef* ref;
                const char* unit = NULL;
                bool buffer = false, anyUnit = false, ofValue = false;
                { const FcST* a = target; while (a != NULL && a->kind == STK_Array && a->element != NULL && a->element->kind == STK_Array) a = a->element; buffer = a != NULL && MayBeBuffer(a); e = a ? a->element : NULL;
                  if (e != NULL && stIsNumber(e) && a->literal != 0) { anyUnit = e->anyUnit; ofValue = a->literal == 3 && UnitOpen(e);
                      if (a != target && e->unit != NULL && !fcUIsUnitless(e->unit) && !e->unitIsDimension) unit = DemandTextOf(t, e->unit); } }   /* (`[[5cm]].ToList()`) */
                ref = e != NULL && !buffer && e->typeParam == NULL && !e->raw && (e->unit == NULL || fcUIsUnitless(e->unit) || unit != NULL) && (anyUnit || !e->anyUnit)
                    && (e->kind == STK_Int || e->kind == STK_Float || e->kind == STK_Bool || e->kind == STK_Char || e->kind == STK_String || e->kind == STK_Enum || e->kind == STK_Class)
                    ? TypeRefOfST(t, target) : NULL;   /* (of the array: it has the width of an `int[8] a[]`) */
                if (ref != NULL && ref->arrayRank < 1) ref = NULL;
                if (ref != NULL && (anyUnit || unit != NULL)) ref->unit = anyUnit ? "any" : unit;
                if (ref != NULL && ofValue) ref->unit = "=";   /* (`[u!int].ToList()`: the unit of the first element, as for an argument - SPEC 5.8) */
                if (ref != NULL) fcDictPut(t->rr->arrayReceivers, c, ref); else fcDictRemove(t->rr->arrayReceivers, c);
            }
        }
    } else if (c->callee->kind == EK_IdentifierExpr && fcDictGet(t->refs, c->callee) && ((FcResolvedRef*)fcDictGet(t->refs, c->callee))->kind == RR_Native
               && t->nativeReturns && fcDictGet(t->nativeReturns, ((FcIdentifierExpr*)c->callee)->name)) {
        const char* native = ((FcIdentifierExpr*)c->callee)->name;
        const char* written = (const char*)fcDictGet(t->nativeReturns, native);
        FcTypeRef* returnsRef = NativeTypeRef(t, written);
        if (returnsRef != NULL) {
            const FcST* returned;
            for (i = 0; i < c->args->count; i++) InferLoose(t, (FcExpr*)c->args->items[i]);
            returned = DeclaredOrDynamic(t, returnsRef, 0, NULL);
            /* (what it gives is checked once, here: the program believes the type from then on - DECISIONS Nachtrag 25.12.2026 (11)) */
            if (!stIsDynamic(returned)) {
                FcLocalGuard* g;
                fcPutGuard(t, (FcExpr*)c, returnsRef, TF(t, "The result of '%s'", native));
                g = (FcLocalGuard*)fcDictGet(t->rr->localGuards, c);
                if (returned->kind == STK_Int || returned->kind == STK_Float || returned->kind == STK_Bool || returned->kind == STK_Char) {
                    if (stIsNumber(returned) && returned->unit != NULL && !fcUIsUnitless(returned->unit) && !returned->anyUnit) {
                        const char* demand = DemandTextOf(t, returned->unit);
                        if (demand && returned->unitIsDimension) demand = TF(t, "any %s", demand);
                        if (demand) fcDictPut(t->rr->unitChecks, c, (void*)(returned->kind == STK_Float ? TF(t, "#%s", demand) : demand));
                    }
                } else g->native = written;
            }
            return stIsNumber(returned) && returned->unit == NULL ? stWithUnit(TC_, returned, FC_UNITLESS, false) : returned;
        }
        goto plainIdentifier;
    } else if (c->callee->kind == EK_IdentifierExpr) {
        FcIdentifierExpr* id;
        const FcST* variable;
    plainIdentifier:
        id = (FcIdentifierExpr*)c->callee;
        if (t->cls != NULL && !IsLocal(t, id->name)) {
            FcResolvedRef* bare;
            candidates = FindMethods(t, ThisClass(t), id->name, c->args->count);
            receiverClass = ThisClass(t)->cls;
            if ((bare = (FcResolvedRef*)fcDictGet(t->refs, id)) != NULL && bare->kind == RR_ImplicitThisMember) {
                CheckAccess(t, ThisClass(t), id->name, MU_Call, c->args->count, id->h.line, false, false);
                if (!HasMethodNamed(t, ThisClass(t), id->name)) NoteImplicitTwinUse(t, id);
            }
            /* (`Run(1, 2)` in a class, of a method of this class (or of the class of the static method the resolver found): checked as `this.Run(1, 2)` for
             * its number of arguments - not in a lambda, where a name without `this.` may be a member of the object it is bound to (`func () on d => Run()`) */
            if (bare != NULL && bare->kind == RR_StaticMember && bare->className != NULL && HasMethodNamed(t, stClassOf(TC_, bare->className, NULL), id->name))
                implicitClass = stClassOf(TC_, bare->className, NULL);
            else if (bare != NULL && bare->kind == RR_ImplicitThisMember && !t->inLambda && t->thisType == NULL && HasMethodNamed(t, ThisClass(t), id->name))
                implicitClass = ThisClass(t);
        }
        if (!(candidates && candidates->count > 0) && (variable = Lookup(t, id->name))->kind == STK_Lambda) { lambda = variable; name = id->name; implicitClass = NULL; }
    } else {
        const FcST* callee = Infer(t, c->callee);
        if (callee->kind == STK_Lambda) lambda = callee;
    }

    if (c->typeArgs && c->typeArgs->count > 0 && candidates != NULL) {
        FcList* kept = fcListNew(TC_);
        for (i = 0; i < candidates->count; i++) {
            FcMethodDecl* m = ((FcCand*)candidates->items[i])->method;
            if (m->typeParams && m->typeParams->count == c->typeArgs->count) fcListAdd(TC_, kept, candidates->items[i]);
        }
        candidates = kept;
        if (candidates->count == 0) {
            const char* callee = c->callee->kind == EK_MemberExpr ? ((FcMemberExpr*)c->callee)->name : c->callee->kind == EK_IdentifierExpr ? ((FcIdentifierExpr*)c->callee)->name : "";
            Report(t, TC_ArgumentCode, TF(t, "No generic method '%s' with %d type parameter(s) takes %d argument(s)", callee, c->typeArgs->count, c->args->count), c->h.line);
            for (i = 0; i < c->args->count; i++) InferLoose(t, (FcExpr*)c->args->items[i]);
            return ST_DYNAMIC;
        }
    }
    if (c->argNames && candidates && candidates->count > 1) {
        FcList* named = fcListNew(TC_);
        for (i = 0; i < candidates->count; i++) {
            FcMethodDecl* m = ((FcCand*)candidates->items[i])->method;
            bool all = true;
            for (k = 0; k < c->argNames->count && all; k++) {
                const char* n = (const char*)c->argNames->items[k];
                int q;
                bool has = false;
                if (!n) continue;
                for (q = 0; q < m->params->count; q++) if (streq0(((FcLambdaParam*)m->params->items[q])->name, n)) has = true;
                if (!has) all = false;
            }
            if (all) fcListAdd(TC_, named, candidates->items[i]);
        }
        if (named->count > 1) { for (i = 0; i < c->args->count; i++) InferLoose(t, (FcExpr*)c->args->items[i]); return ST_DYNAMIC; }
        if (named->count == 1) candidates = named;
    }
    if (candidates && candidates->count > 1 && c->argNames == NULL) candidates = TreeOverloads(t, c, candidates);
    if (candidates && candidates->count > 1)
        return InferOverloadedCall(t, c, candidates, receiverClass, virtualCall, c->callee->kind == EK_MemberExpr ? calleeTarget : implicitClass);
    if (candidates && candidates->count == 1) { method = ((FcCand*)candidates->items[0])->method; map = ((FcCand*)candidates->items[0])->map; }
    argParams = method == NULL ? NULL : ArgParams(t, method->params, c->argNames, c->args->count, method->name, c->h.line);

    if (method && method->typeParams && method->typeParams->count > 0 && c->typeArgs && c->typeArgs->count > 0) {
        map = map ? fcDictCopy(TC_, map) : fcDictNew(TC_, FC_KEY_STR);
        for (i = 0; i < method->typeParams->count; i++) fcDictPut(map, ((FcTypeParam*)method->typeParams->items[i])->name, (void*)TypeArgOf(t, (FcTypeRef*)c->typeArgs->items[i], map));
    } else if (method && method->typeParams && method->typeParams->count > 0) {
        map = map ? fcDictCopy(TC_, map) : fcDictNew(TC_, FC_KEY_STR);
        open = fcDictNew(TC_, FC_KEY_STR);
        for (i = 0; i < method->typeParams->count; i++) fcSetAdd(open, ((FcTypeParam*)method->typeParams->items[i])->name);
        FC_DICT_EACH(open, e) fcDictRemove(map, e->key);
    }
    args = fcListNew(TC_);
    for (i = 0; i < c->args->count; i++) {
        const FcST* expected = NULL;
        FcLambdaParam* param = argParams ? (FcLambdaParam*)argParams->items[i] : NULL;
        const FcST* arg = NULL;
        FcExpr* ae = (FcExpr*)c->args->items[i];
        if (param && !param->byRef) {
            expected = Declared(t, param->type, param->arrayRanks->count, open == NULL ? map : WithOpen(t, map, open));
            if (open && param->type && param->type->typeArgs == NULL && fcDictHas(open, param->type->baseName) && param->arrayRanks->count + param->type->arrayRank == 0) {
                void* soFar;
                if (fcDictTry(map, param->type->baseName, &soFar) && ((const FcST*)soFar)->kind == STK_Int) expected = NULL;
            }
            if (open && expected && expected->kind == STK_Lambda && param->type && param->type->lambdaSignature && param->type->lambdaSignature->returnTypeName
                && fcDictHas(open, param->type->lambdaSignature->returnTypeName) && !fcDictHas(map, param->type->lambdaSignature->returnTypeName)) {
                FcST* r = stCopy(TC_, expected); r->ret = NULL; expected = r;
            }
        } else if (lambda && lambda->params && i < lambda->params->count && c->argNames == NULL) expected = (const FcST*)lambda->params->items[i];
        if (param) arg = InferTreeArg(t, ae, param, open == NULL ? map : WithOpen(t, map, open), c->h.line);
        if (!arg) {
            bool loose = t->refLoose;
            if (ae->kind == EK_LambdaExpr) {   /* (a `ref` parameter of a type parameter that a later argument - or this one - decides: checked with the bound types below) */
                t->refLoose = false;
                if (open) FC_DICT_EACH(open, e) if (!fcDictHas(map, e->key)) t->refLoose = true;
            }
            arg = InferExpected(t, ae, expected);
            t->refLoose = loose;
        }
        fcListAdd(TC_, args, (void*)arg);
        if (open && param) {
            t->bindPlaces = places;   /* (the arguments between may be calls of their own) */
            BindValue(t, param->type, param->arrayRanks->count, ae, arg, i, c->args->count, map, open);
            places = t->bindPlaces;
        }
        if (i == 0 && c->callee->kind == EK_MemberExpr && streq0(((FcMemberExpr*)c->callee)->name, "Send") && calleeTarget && calleeTarget->kind == STK_Class && streq0(calleeTarget->cls, "Channel")
            && c->args->count == 1 && (arg->kind == STK_Class || arg->kind == STK_Object || arg->kind == STK_Array) && !IsFreshOrWorded(ae)) {
            bool frozen = false;
            if (arg->kind == STK_Class && arg->cls) { FcList* ch = Chain(t, arg); frozen = ch->count > 0 && ((FcClassDecl*)((FcChainEntry*)ch->items[0])->decl)->isFrozen; }
            if (!frozen) ReportError(t, TC_ChannelWordCode, "An object goes into a channel only with a word: 'Send(copy x)' (a copy) or 'Send(take x)' (moved) - or fresh ('new', 'new T[n]', an array literal, the result of a call)", c->h.line);
        }
    }
    if (open) {
        t->bindPlaces = places;
        BindRefArguments(t, argParams, args, c->args, map, open);
        fcPutMethodTypeArgs(t, (FcExpr*)c, method->typeParams, map);
        for (i = 0; i < c->args->count; i++) {
            FcLambdaParam* p = (FcLambdaParam*)argParams->items[i];
            void* found;
            if (p && !p->byRef && p->type && p->type->typeArgs == NULL && p->type->arrayRank == 0 && p->arrayRanks->count == 0 && fcDictHas(open, p->type->baseName)
                && fcDictTry(map, p->type->baseName, &found) && ((const FcST*)found)->kind == STK_Float && ((const FcST*)args->items[i])->kind == STK_Int)
                fcDictAdd(t->rr->unitChecks, c->args->items[i], (void*)"#any");
        }
        CheckWhereOfCall(t, c, method, map);
        map = WithOpen(t, map, open);
    } else if (method) CheckWhereOfCall(t, c, method, map);
    if (lambda) return CallLambda(t, lambda, args, c, name);
    if (method == NULL) {
        if (c->callee->kind == EK_MemberExpr && calleeTarget) {
            ExtensionNoOverloadFits(t, calleeTarget, ((FcMemberExpr*)c->callee)->name, args, c->args, c->h.line);
            ReportMissingMethod(t, ((FcMemberExpr*)c->callee)->name, ((FcMemberExpr*)c->callee)->h.line, calleeTarget, c->args->count);
        }
        else if (implicitClass) ReportMissingMethod(t, ((FcIdentifierExpr*)c->callee)->name, ((FcIdentifierExpr*)c->callee)->h.line, implicitClass, c->args->count);
        return ST_DYNAMIC;
    }
    CheckArguments(t, argParams, CheckWhereAnyArguments(t, c, method, map, argParams, args), c->args, method->name, map);
    CheckRefAcross(t, c, method, c->callee->kind == EK_MemberExpr ? calleeTarget : t->inBoundLambda ? t->thisType : t->cls != NULL ? ThisClass(t) : NULL, argParams);
    NoteCallFull(t, (FcExpr*)c, MethodKey(t, method->name, method->params->count), method->params, argParams, args, c->args, method);
    CheckStoredArguments(t, method, argParams, c->args);
    return ResultOf(t, method, map);
}

/* ---- new ---- */
static const FcST* InferNewCore(FcTC* t, FcNewExpr* n);
static const FcST* InferNew(FcTC* t, FcNewExpr* n) {
    const FcST* type = InferNewCore(t, n);
    NoteRefArgs(t, "#new", n->args);
    if (!fcDictHas(&t->notedCalls, n) && type->kind == STK_Class && type->cls) fcSetAdd(&t->unseenCtors, type->cls);
    return type;
}
/* `new List<int:m>([1m, 50cm])`: the constructor takes `any` and adds the elements one by one, each is converted into the unit of T - what an `int:m a[]` says
 * of them (TC007, TC006); the literal is not made in its own finest unit */
static void CheckListElements(FcTC* t, FcNewExpr* n, const FcST* list, FcList* args) {
    const FcST* e = list->args != NULL && list->args->count == 1 ? (const FcST*)list->args->items[0] : NULL;
    const FcST* v = args->count == 1 ? (const FcST*)args->items[0] : NULL;
    if (e != NULL && e->kind == STK_Int && !e->raw && v != NULL && v->kind == STK_Array && ((FcExpr*)n->args->items[0])->kind == EK_ArrayLiteralExpr) {
        /* (`new List<int[32]>([0xFF0000FF])`: the bits of an element, as in `int[32] a[] = [0xFF0000FF]`) */
        FcList* elements = ((FcArrayLiteralExpr*)n->args->items[0])->elements;
        int i;
        for (i = 0; i < elements->count; i++) TakesPattern(t, (FcExpr*)elements->items[i], JoinWidth(e, t->programIntWidth), true);
    }
    if (e == NULL || !stIsNumber(e) || e->unit == NULL || v == NULL || v->kind != STK_Array) return;
    if (!fcUIsUnitless(e->unit)) LiteralKeepsUnits(t, (FcExpr*)n->args->items[0]);
    CheckUnitAssignable(t, v, stArrayOf(TC_, e), n->h.line, TF(t, "'new %s'", S_(t, list)), (FcExpr*)n->args->items[0]);
}
static const FcST* InferNewCore(FcTC* t, FcNewExpr* n) {
    FcList* typeArgs = NULL;
    const char* plain;
    FcClassDecl* decl;
    FcDict* map;
    FcList* ctors;
    FcConstructorDecl* ctor;
    FcList* args;
    int i, k;
    if (n->classRef->typeArgs && n->classRef->typeArgs->count > 0) {
        typeArgs = fcListNew(TC_);
        for (i = 0; i < n->classRef->typeArgs->count; i++) fcListAdd(TC_, typeArgs, (void*)TypeArgOf(t, (FcTypeRef*)n->classRef->typeArgs->items[i], NULL));
    }
    plain = typeArgs ? GenericName(t, PlainName(t, n->classRef->baseName), typeArgs->count) : PlainName(t, n->classRef->baseName);
    if (n->classRef->namespaces && n->classRef->namespaces->count > 0) {   /* (the class of the namespace goes before one of the same name outside) */
        const char* resolved = NameOf(t, n->classRef);
        if (fcDictHas(t->classes, resolved)) plain = resolved;
    }
    if (!(decl = (FcClassDecl*)fcDictGet(t->classes, plain))) { for (i = 0; i < n->args->count; i++) InferLoose(t, (FcExpr*)n->args->items[i]); return ST_DYNAMIC; }
    CheckConstructorAccess(t, plain, n->args->count, n->h.line);
    CheckWhere(t, decl->typeParams, n->classRef->typeArgs, PlainName(t, plain), n, n->h.line);
    map = MapFor(t, decl->typeParams, typeArgs);
    ctors = fcListNew(TC_);
    for (i = 0; i < decl->members->count; i++) {
        FcStmt* m = (FcStmt*)decl->members->items[i];
        if (m->kind == SK_ConstructorDecl && Fits(((FcConstructorDecl*)m)->params, n->args->count)) fcListAdd(TC_, ctors, m);
    }
    if (ctors->count == 0) {
        /* no constructor takes that many arguments - always an error (a class without a constructor has the empty one; constructors are not inherited) */
        FcList* texts = fcListNew(TC_);
        for (i = 0; i < decl->members->count; i++) {
            FcStmt* m = (FcStmt*)decl->members->items[i];
            if (m->kind == SK_ConstructorDecl) fcListAdd(TC_, texts, (void*)ArityText(t, ((FcConstructorDecl*)m)->params));
        }
        if (texts->count == 0 && n->args->count > 0) fcListAdd(TC_, texts, (void*)"0");
        if (texts->count > 0) {
            ReportError(t, TC_ArgumentCode, TF(t, "No constructor of '%s' takes %d argument(s) - it takes %s", PlainName(t, plain), n->args->count, fcJoinDistinct(t, texts, " or ")), n->h.line);
            LinkMiss(t, plain, LW_Constructor, "new", n->args->count, fcJoinDistinct(t, texts, " or "), n->h.line);
        }
        if (texts->count > 0) { for (i = 0; i < n->args->count; i++) InferLoose(t, (FcExpr*)n->args->items[i]); return stClassOf(TC_, plain, typeArgs); }
    }
    if (n->argNames) {
        FcList* kept = fcListNew(TC_);
        FcList* named;
        FcList* namedArgs;
        const char* callee = TF(t, "new %s", PlainName(t, plain));
        for (i = 0; i < ctors->count; i++) {
            FcConstructorDecl* kc = (FcConstructorDecl*)ctors->items[i];
            bool all = true;
            for (k = 0; k < n->argNames->count && all; k++) {
                const char* nm = (const char*)n->argNames->items[k];
                int q;
                bool has = false;
                if (!nm) continue;
                for (q = 0; q < kc->params->count; q++) if (streq0(((FcLambdaParam*)kc->params->items[q])->name, nm)) has = true;
                if (!has) all = false;
            }
            if (all) fcListAdd(TC_, kept, kc);
        }
        ctors = kept;
        if (ctors->count == 0) {
            FcBuf b = {0};
            bool first = true;
            for (k = 0; k < n->argNames->count; k++) if (n->argNames->items[k]) { if (!first) fcBufStr(&b, ", "); first = false; fcBufFmt(&b, "'%s'", (const char*)n->argNames->items[k]); }
            fcBufStr(&b, "");
            ReportError(t, TC_NamedArgumentCode, TF(t, "No constructor of '%s' has parameters named %s", PlainName(t, plain), fcBufDone(TC_, &b)), n->h.line);
        }
        if (ctors->count != 1) { for (i = 0; i < n->args->count; i++) InferLoose(t, (FcExpr*)n->args->items[i]); return stClassOf(TC_, plain, typeArgs); }
        named = ArgParams(t, ((FcConstructorDecl*)ctors->items[0])->params, n->argNames, n->args->count, callee, n->h.line);
        namedArgs = fcListNew(TC_);
        for (i = 0; i < n->args->count; i++) {
            FcLambdaParam* tp = (FcLambdaParam*)named->items[i];
            FcExpr* a = (FcExpr*)n->args->items[i];
            const FcST* r = tp ? InferTreeArg(t, a, tp, map, n->h.line) : NULL;
            if (!r) r = InferExpected(t, a, tp && !tp->byRef ? Declared(t, tp->type, tp->arrayRanks->count, map) : NULL);
            fcListAdd(TC_, namedArgs, (void*)r);
        }
        CheckArguments(t, named, namedArgs, n->args, callee, map);
        NoteCallFull(t, (FcExpr*)n, CtorKey(t, plain, ((FcConstructorDecl*)ctors->items[0])->params->count), ((FcConstructorDecl*)ctors->items[0])->params, named, namedArgs, n->args, NULL);
        CheckStoredTemporaries(t, (FcConstructorDecl*)ctors->items[0], named, n->args, plain);
        return stClassOf(TC_, plain, typeArgs);
    }
    ctor = ctors->count == 1 ? (FcConstructorDecl*)ctors->items[0] : NULL;
    if (ctors->count > 1) {
        FcList* ordered = fcListCopy(TC_, ctors);
        FcList* asMethods = fcListNew(TC_);
        FcList* ctorArgs = fcListNew(TC_);
        FcCand* picked;
        for (i = 1; i < ordered->count; i++)
            for (k = i; k > 0; k--) {
                FcConstructorDecl* a = (FcConstructorDecl*)ordered->items[k - 1];
                FcConstructorDecl* b = (FcConstructorDecl*)ordered->items[k];
                int ka = a->params->count == n->args->count ? 0 : 1, kb = b->params->count == n->args->count ? 0 : 1;
                if (ka < kb || (ka == kb && a->params->count <= b->params->count)) break;
                ordered->items[k - 1] = b; ordered->items[k] = a;
            }
        for (i = 0; i < ordered->count; i++) {
            FcConstructorDecl* kc = (FcConstructorDecl*)ordered->items[i];
            FcMethodDecl* md = FC_NEW(TC_, FcMethodDecl, .h = {SK_MethodDecl, kc->h.source, kc->h.line}, .returnType = NULL, .name = "#new", .params = kc->params, .body = kc->body);
            fcListAdd(TC_, asMethods, fcCand(t, md, map));
        }
        for (i = 0; i < n->args->count; i++) fcListAdd(TC_, ctorArgs, (void*)InferOverloadArg(t, asMethods, NULL, (FcExpr*)n->args->items[i], i));
        if ((picked = PickOverloadFor(t, asMethods, ctorArgs, n->argNames == NULL ? n->args : NULL, n->argNames == NULL ? (FcExpr*)n : NULL, TF(t, "'new %s'", PlainName(t, plain)), n->h.line)) != NULL) {
            FcConstructorDecl* chosen = NULL;
            for (i = 0; i < asMethods->count; i++) if (((FcCand*)asMethods->items[i])->method == picked->method) { chosen = (FcConstructorDecl*)ordered->items[i]; break; }
            CheckArguments(t, chosen->params, ctorArgs, n->args, TF(t, "new %s", PlainName(t, plain)), map);
            NoteCallFull(t, (FcExpr*)n, CtorKey(t, plain, chosen->params->count), chosen->params, fcTakeParams(t, chosen->params, ctorArgs->count), ctorArgs, n->args, NULL);
            CheckStoredTemporaries(t, chosen, fcTakeParams(t, chosen->params, ctorArgs->count), n->args, plain);
            {
                FcList* methods = fcListNew(TC_);
                const char* hint;
                for (i = 0; i < asMethods->count; i++) fcListAdd(TC_, methods, ((FcCand*)asMethods->items[i])->method);
                if ((hint = ConstructorHint(t, decl, plain, chosen, methods, ctorArgs)) != NULL) fcDictPut(t->rr->overloadHints, n, (void*)hint);
            }
        } else if (NoOverloadFits(t, asMethods, ctorArgs))
            (t->treeTypes != NULL ? Report : ReportError)(t, TC_ArgumentCode,
                NoOverloadText(t, TF(t, "constructor of '%s'", PlainName(t, plain)), TF(t, "new %s", PlainName(t, plain)), asMethods, ctorArgs), n->h.line);
        if (streq0(plain, "List")) CheckListElements(t, n, stClassOf(TC_, plain, typeArgs), ctorArgs);
        return stClassOf(TC_, plain, typeArgs);
    }
    args = fcListNew(TC_);
    for (i = 0; i < n->args->count; i++) {
        FcExpr* a = (FcExpr*)n->args->items[i];
        const FcST* r = NULL;
        if (ctor && i < ctor->params->count) r = InferTreeArg(t, a, (FcLambdaParam*)ctor->params->items[i], map, n->h.line);
        if (!r) {
            FcLambdaParam* p = ctor && i < ctor->params->count ? (FcLambdaParam*)ctor->params->items[i] : NULL;
            r = InferExpected(t, a, p && !p->byRef ? Declared(t, p->type, p->arrayRanks->count, map) : NULL);
        }
        fcListAdd(TC_, args, (void*)r);
    }
    if (ctor) {
        CheckArguments(t, ctor->params, args, n->args, TF(t, "new %s", PlainName(t, plain)), map);
        NoteCallFull(t, (FcExpr*)n, CtorKey(t, plain, ctor->params->count), ctor->params, fcTakeParams(t, ctor->params, args->count), args, n->args, NULL);
        CheckStoredTemporaries(t, ctor, fcTakeParams(t, ctor->params, args->count), n->args, plain);
    }
    if (streq0(plain, "List")) CheckListElements(t, n, stClassOf(TC_, plain, typeArgs), args);
    return stClassOf(TC_, plain, typeArgs);
}

/* `: base(a, b)` (DECISIONS Nachtrag 21.12.2026 (6), point 7): the arguments go to the base class's constructor as those of a `new` do - checked against its
 * parameters with the type arguments of the base class (`IntBox : Box<int>`), `any` into a typed parameter wants a cast (TC002) */
static void CheckBaseArgs(FcTC* t, FcList* baseArgs, int line) {
    const char* plain = BaseClassName(t);
    FcClassDecl* decl;
    const FcST* baseType = NULL;
    FcDict* map;
    FcList* ctors;
    FcList* args = fcListNew(TC_);
    const char* callee;
    int i, k;
    if (!plain || !(decl = (FcClassDecl*)fcDictGet(t->classes, plain))) { for (i = 0; i < baseArgs->count; i++) Infer(t, (FcExpr*)baseArgs->items[i]); return; }
    for (k = 0; k < t->cls->baseRefs->count && baseType == NULL; k++) {
        FcTypeRef* ref = (FcTypeRef*)t->cls->baseRefs->items[k];
        if (streq0(NameOf(t, ref), plain)) baseType = Declared(t, ref, 0, NULL);
    }
    map = MapFor(t, decl->typeParams, baseType && baseType->kind == STK_Class ? baseType->args : NULL);
    callee = TF(t, "base %s", PlainName(t, plain));
    ctors = fcListNew(TC_);
    for (i = 0; i < decl->members->count; i++) {
        FcStmt* m = (FcStmt*)decl->members->items[i];
        if (m->kind == SK_ConstructorDecl && Fits(((FcConstructorDecl*)m)->params, baseArgs->count)) fcListAdd(TC_, ctors, m);
    }
    if (ctors->count == 1) {
        FcConstructorDecl* ctor = (FcConstructorDecl*)ctors->items[0];
        for (i = 0; i < baseArgs->count; i++) {
            FcLambdaParam* p = i < ctor->params->count ? (FcLambdaParam*)ctor->params->items[i] : NULL;
            fcListAdd(TC_, args, (void*)InferExpected(t, (FcExpr*)baseArgs->items[i], p && !p->byRef ? Declared(t, p->type, p->arrayRanks->count, map) : NULL));
        }
        CheckArguments(t, ctor->params, args, baseArgs, callee, map);
        return;
    }
    if (ctors->count > 1) {
        FcList* asMethods = fcListNew(TC_);
        FcCand* picked;
        for (i = 0; i < ctors->count; i++) {
            FcConstructorDecl* kc = (FcConstructorDecl*)ctors->items[i];
            FcMethodDecl* md = FC_NEW(TC_, FcMethodDecl, .h = {SK_MethodDecl, kc->h.source, kc->h.line}, .returnType = NULL, .name = "#new", .params = kc->params, .body = kc->body);
            fcListAdd(TC_, asMethods, fcCand(t, md, map));
        }
        for (i = 0; i < baseArgs->count; i++) fcListAdd(TC_, args, (void*)InferOverloadArg(t, asMethods, NULL, (FcExpr*)baseArgs->items[i], i));
        if ((picked = PickOverloadFor(t, asMethods, args, baseArgs, NULL, TF(t, "the constructor of the base class ('%s')", callee), line)) != NULL) CheckArguments(t, picked->method->params, args, baseArgs, callee, map);
        (void)line;
        return;
    }
    for (i = 0; i < baseArgs->count; i++) Infer(t, (FcExpr*)baseArgs->items[i]);
}

#include "mapping.c"
#include "typechecker4.c"
