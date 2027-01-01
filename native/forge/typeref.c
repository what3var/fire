/* native/forge/typeref.c - what the resolver and the type checker ask of a type and of a generic name: its text, its part in a signature, the
 * name of a specialised class and its parts, the kind of an array's elements, the declared kind. A FcKnown answers whether a name is known: a function and
 * its closure. */

typedef struct FcKnown { bool (*fn)(void* self, const char* name); void* self; } FcKnown;
static bool fcKnows(FcKnown k, const char* name) { return k.fn(k.self, name); }

#define FC_INFERRED_MARKER "var"
static bool streq0(const char* a, const char* b) { return a == b || (a && b && strcmp(a, b) == 0); }

/* GenericClassNames */
static const char* fcMangle(FcCtx* c, const char* name, int typeParamCount) { return fcFmt(c, "%s`%d", name, typeParamCount); }
static const char* fcPlainName(FcCtx* c, const char* name) {
    const char* q = strchr(name, '`');
    return q ? fcStrN(c, name, (size_t)(q - name)) : name;
}

/* `int.Parse`, `float.TryParse`, `word.Parse`: the class of the prelude with the static methods of a number type; NULL: another name */
static const char* fcNumberClass(const char* type) { return streq0(type, "int") ? "__int" : streq0(type, "float") ? "__float" : streq0(type, "word") ? "__word" : NULL; }
static const char* fcNumberClassShown(const char* name) { return name && name[0] == '_' && name[1] == '_' && fcNumberClass(name + 2) != NULL ? name + 2 : name; }   /* (__int is shown as `int`) */

static bool fcTrIsInferred(const FcTypeRef* t) { return streq0(t->baseName, FC_INFERRED_MARKER); }
static const char* fcTrRequiredUnit(const FcTypeRef* t) { return t->unit == NULL || streq0(t->unit, "any") ? NULL : t->unit; }

/* TypeRef.ResolveBaseName */
/* (from the inside out: the own namespace and the namespaces around it - `Side` in `Geo.Deep` is `Geo.Deep.Side`, then `Geo.Side` -, the name as
 * written, then the #usings; a dotted name (`Deep.Inner`) as written first) */
/* "ns.name" (asked for with every name of a type: no printf) */
static const char* fcTrDotted(FcCtx* c, const char* ns, const char* name) {
    size_t n = strlen(ns), m = strlen(name);
    char* r = (char*)fcAlloc(c, n + m + 2);
    memcpy(r, ns, n);
    r[n] = '.';
    memcpy(r + n + 1, name, m + 1);
    return r;
}
static const char* fcTrInEnclosing(FcCtx* c, const FcTypeRef* t, FcKnown known) {
    const char* ns;
    const char* dot;
    if (!(t->namespaces && t->namespaces->own)) return NULL;
    for (ns = (const char*)t->namespaces->items[0]; ns && ns[0]; ns = (dot = strrchr(ns, '.')) != NULL ? fcStrN(c, ns, (size_t)(dot - ns)) : NULL) {
        const char* cand = fcTrDotted(c, ns, t->baseName);
        if (fcKnows(known, cand)) return cand;
    }
    return NULL;
}
static const char* fcTrResolveBaseName(FcCtx* c, const FcTypeRef* t, FcKnown known) {
    int i;
    const char* cand;
    if (fcStartsWith(t->baseName, "global.")) return t->baseName + 7;
    if (!strchr(t->baseName, '.') && (cand = fcTrInEnclosing(c, t, known)) != NULL) return cand;
    if (fcKnows(known, t->baseName)) return t->baseName;
    if (t->namespaces)
        for (i = 0; i < t->namespaces->count; i++) {
            cand = fcTrDotted(c, (const char*)t->namespaces->items[i], t->baseName);
            if (fcKnows(known, cand)) return cand;
        }
    if ((cand = fcTrInEnclosing(c, t, known)) != NULL) return cand;
    return t->baseName;
}

/* TypeRef.AmbiguousCandidates */
static FcList* fcTrAmbiguousCandidates(FcCtx* c, const FcTypeRef* t, FcKnown known, const char* ownNamespace) {
    FcList* matches = fcListNew(c);
    int i;
    if (t->namespaces == NULL || t->namespaces->count < 2 || fcKnows(known, t->baseName)) return matches;
    if (ownNamespace != NULL && streq0((const char*)t->namespaces->items[0], ownNamespace) && fcKnows(known, fcFmt(c, "%s.%s", ownNamespace, t->baseName))) return matches;
    if (!strchr(t->baseName, '.') && fcTrInEnclosing(c, t, known) != NULL) return matches;   /* (a namespace around the code has it: that one) */
    for (i = 0; i < t->namespaces->count; i++) {
        const char* cand = fcTrDotted(c, (const char*)t->namespaces->items[i], t->baseName);
        if (fcKnows(known, cand) && !fcListHasStr(matches, cand)) fcListAdd(c, matches, (void*)cand);
    }
    if (matches->count <= 1) matches->count = 0;
    return matches;
}

/* TypeRef.ToString */
static void fcTrText(FcBuf* b, const FcTypeRef* t) {
    int i;
    if (t->lambdaSignature) {
        const FcLambdaSignature* s = t->lambdaSignature;
        if (s->returnType) { fcTrText(b, s->returnType); if (s->returnType->unit && !s->returnType->lambdaSignature) fcBufFmt(b, ":%s", s->returnType->unit); fcBufChar(b, ' '); }
        else if (s->returnTypeName) { fcBufStr(b, s->returnTypeName); fcBufChar(b, ' '); }
        fcBufStr(b, "lambda");
        if (s->paramTypeNames && s->paramTypeNames->count > 0) {
            fcBufChar(b, '<');
            for (i = 0; i < s->paramTypeNames->count; i++) { if (i) fcBufStr(b, ", "); fcBufStr(b, (const char*)s->paramTypeNames->items[i]); }
            fcBufChar(b, '>');
        }
        return;
    }
    fcBufStr(b, t->baseName);   /* (`generic List` is "List" here: the text the run time and the metadata know) */
    if (t->bitWidth != FC_NULL_INT) fcBufFmt(b, "[%d]", t->bitWidth);
    if (t->typeArgs && t->typeArgs->count > 0) {
        fcBufChar(b, '<');
        for (i = 0; i < t->typeArgs->count; i++) { if (i) fcBufStr(b, ", "); if (((const FcTypeRef*)t->typeArgs->items[i])->nonNull) fcBufStr(b, "defined "); fcTrText(b, (const FcTypeRef*)t->typeArgs->items[i]); }
        fcBufChar(b, '>');
    }
    for (i = 0; i < t->pointerDepth; i++) fcBufChar(b, '*');
}
FC_LATER static const char* fcTrString(FcCtx* c, const FcTypeRef* t) { FcBuf b = {0}; fcBufStr(&b, ""); fcTrText(&b, t); return fcBufDone(c, &b); }

/* fcResolveNewTarget */
typedef struct FcKnownMangled { FcCtx* c; FcKnown inner; int count; } FcKnownMangled;
static bool fcKnownOrMangled(void* self, const char* n) {
    FcKnownMangled* k = (FcKnownMangled*)self;
    return fcKnows(k->inner, n) || fcKnows(k->inner, fcMangle(k->c, n, k->count));
}
static const char* fcResolveNewTarget(FcCtx* c, const FcTypeRef* classRef, int typeArgCount, FcKnown known) {
    FcKnownMangled km;
    FcKnown k2;
    const char* plain;
    const char* mangled;
    if (typeArgCount == 0) return fcTrResolveBaseName(c, classRef, known);
    km.c = c; km.inner = known; km.count = typeArgCount;
    k2.fn = fcKnownOrMangled; k2.self = &km;
    plain = fcTrResolveBaseName(c, classRef, k2);
    mangled = fcMangle(c, plain, typeArgCount);
    return fcKnows(known, mangled) ? mangled : plain;
}

/* ArrayElem: the codes of the element types */
enum { AE_None = 0, AE_I8 = 1, AE_I16 = 2, AE_I32 = 3, AE_I64 = 4, AE_F8 = 5, AE_F16 = 6, AE_F32 = 7, AE_F64 = 8, AE_Bool = 9, AE_Char = 10, AE_U8 = 11, AE_Word = 12, AE_Class = 13,
    AE_Untyped = 14 /* (`any a[]`: an array without an element type and no other - DECISIONS Nachtrag 22.12.2026 (2), rule 1) */,
    AE_W64 = 15 /* (`int[64] a[]` of a program whose `int` is narrower: 64 bits per element; with 64 bits it is AE_I64, the plain kind) */ };
#define AE_DefinedFlag 0x40
#define AE_FrozenFlag 0x80   /* (`frozen int a[]`: the array never changes - feature level 26, docs/spec/FROZEN_ARRAYS.md) */
static int fcArrayElemOf(const FcCtx* c, const FcTypeRef* t) {
    if (t == NULL || t->pointerDepth > 0 || t->lambdaSignature != NULL || t->typeArgCount > 0) return AE_None;
    if (streq0(t->baseName, "int")) {
        if (t->isUnsigned) return t->bitWidth == 8 ? AE_U8 : AE_None;
        switch (t->bitWidth) { case FC_NULL_INT: return AE_I64; case 64: return c->wideElems ? AE_W64 : AE_I64; case 32: return AE_I32; case 16: return AE_I16; case 8: return AE_I8; default: return AE_None; }
    }
    if (streq0(t->baseName, "float")) {
        switch (t->bitWidth) { case FC_NULL_INT: case 64: return AE_F64; case 32: return AE_F32; case 16: return AE_F16; case 8: return AE_F8; default: return AE_None; }
    }
    if (streq0(t->baseName, "byte")) return AE_U8;
    if (streq0(t->baseName, "word")) return AE_Word;
    if (streq0(t->baseName, "bool")) return AE_Bool;
    if (streq0(t->baseName, "char")) return AE_Char;
    return AE_None;
}

/* The marks before the brackets in the text of an array type: "int~[]" a `frozen int[]`, "int![]" a `defined int[]`, "int~![]" both; each rank has its own
 * ("int~[][]": an array of frozen arrays). The length of the text of the elements (fireArrTextElem of the run time); is the array a frozen one? */
static size_t fcArrTextElem(const char* t) {
    size_t n = strlen(t) - 2;
    if (n > 0 && t[n - 1] == '!') n--;
    if (n > 0 && t[n - 1] == '~') n--;
    return n;
}
static bool fcIsFrozenArrText(const char* t) {
    size_t n = strlen(t);
    return n > 3 && t[n - 1] == ']' && t[n - 2] == '[' && (t[n - 3] == '~' || (t[n - 3] == '!' && t[n - 4] == '~'));
}
/* the text of an array type whose elements `defined` can say something of: one rank ("int[]", "List<int>[]"), no buffer, no elements of `any`, no lambdas */
static bool fcIsDefinableArrayText(const char* t) {
    size_t n = strlen(t), e;
    if (n < 3 || t[n - 1] != ']' || t[n - 2] != '[' || t[n - 3] == '!') return false;
    e = fcArrTextElem(t);
    if (e > 2 && t[e - 1] == ']' && t[e - 2] == '[') return false;
    return !(n == 6 && (!strncmp(t, "byte", 4) || !strncmp(t, "word", 4))) && !(n == 5 && !strncmp(t, "any", 3)) && !(n == 7 && !strncmp(t, "class", 5)) && strncmp(t, "lambda/", 7);
}
#define FC_WORD_WIDTH_CODE 0x400
/* TypeRef.WidthCode */
static int fcTrWidthCode(const FcTypeRef* t) {
    int bits = t->bitWidth;
    if (t->pointerDepth > 0 || t->arrayRank > 0) return 0;
    if (streq0(t->baseName, "word") && bits == FC_NULL_INT) return FC_WORD_WIDTH_CODE;
    if (bits == FC_NULL_INT) return 0;
    if (streq0(t->baseName, "int") && (bits == 8 || bits == 16 || bits == 32)) return bits | (t->isUnsigned ? 0x200 : 0);
    if (streq0(t->baseName, "int") && bits == 64 && !t->isUnsigned) return 64;
    if (streq0(t->baseName, "float") && (bits == 8 || bits == 16 || bits == 32)) return bits | 0x100;
    return 0;
}
/* TypeRef.ArrayWidthCode */
static int fcTrArrayWidthCode(const FcCtx* c, const FcTypeRef* t, int rank) {
    int elem;
    if (!(rank > 0 && rank < 256 && t->pointerDepth == 0 && t->arrayRank == 0) || (t->frozen && t->plainRanks)) return 0;   /* (an array of frozen ones: ClassArrayCode) */
    elem = fcArrayElemOf(c, t);
    if (elem == 0) return 0;
    return 0x10000 | (rank << 8) | elem | (t->nonNull && elem != AE_U8 && elem != AE_Word ? AE_DefinedFlag : 0) | (t->frozen ? AE_FrozenFlag : 0);
}

/* the declared kind of a type: 0 when the declaration is no number, bool, defined word or defined char */
static int fcDeclaredKindOf(const FcTypeRef* t) {
    if (!t || t->pointerDepth != 0 || t->arrayRank != 0 || t->lambdaSignature != NULL) return 0;
    if (streq0(t->baseName, "int") || streq0(t->baseName, "float") || streq0(t->baseName, "bool")) return 1;
    if ((streq0(t->baseName, "word") || streq0(t->baseName, "char")) && t->nonNull) return 1;
    return 0;
}

/* ---- The full type of a parameter: the signature of an overload (SPEC 5.4.3, docs/spec/ARRAY_OVERLOADS.md) ----
 * One text per parameter that the duplicate check (E4000), the type checker (which method hides, replaces or equals another) and the overload
 * descriptors of the program file compare: an array with its element type at every depth (`int[]`, `Dog[][]`, `int[8][]`, `byte[]`), a generic class
 * or interface with its type arguments (`List<int>`), `generic List`, a lambda type with its parameters and its result (`(bool lambda<int>)`), a number
 * with its unit (`float:m`); the names of classes, interfaces and enums fully qualified (`resolve`). Not in it: the name of the parameter, its default
 * value and `defined` (SPEC 8.10b). "any": a parameter that takes every value (no type, `any`, `ref`, a type parameter alone).
 * `rt`: the text as the run time can tell two types apart - without what a value does not carry: the width of a single number (`int[8] x`). A type
 * argument has its whole text (`List<byte>` is no `List<int>`, `List<int[8][]>` no `List<int[]>`: feature levels 7 and 9, fcSigTextA `targ`). Two parameters whose full texts differ and whose `rt` texts are equal cannot be overloads (E4000 with the reason). */
typedef struct FcSigCtx { FcCtx* c; const char* (*resolve)(void* self, const FcTypeRef* t); bool (*isTypeParam)(void* self, const FcTypeRef* t); void* self; } FcSigCtx;
static bool fcSigIsBasic(const char* n) {
    return streq0(n, "int") || streq0(n, "float") || streq0(n, "bool") || streq0(n, "char") || streq0(n, "string") || streq0(n, "word") || streq0(n, "byte")
        || streq0(n, "class") || streq0(n, "any") || streq0(n, "undefined") || streq0(n, "lambda");
}
enum { SIG_Plain, SIG_TArg /* a type argument */, SIG_Result /* the result or a parameter of a lambda type */ };
static void fcSigTextA(const FcSigCtx* x, FcBuf* b, const FcTypeRef* t, int ranks, bool rt, int depth, int place);
static void fcSigText(const FcSigCtx* x, FcBuf* b, const FcTypeRef* t, int ranks, bool rt, int depth) { fcSigTextA(x, b, t, ranks, rt, depth, SIG_Plain); }
static void fcSigName(const FcSigCtx* x, FcBuf* b, const char* name, FcList* namespaces, bool rt, int depth) {
    FcTypeRef r;
    memset(&r, 0, sizeof r);
    r.baseName = name ? name : "any"; r.bitWidth = FC_NULL_INT; r.namespaces = namespaces;
    fcSigText(x, b, &r, 0, rt, depth);
}
/* `targ`: the type is a type argument of a generic class or interface (`List<byte>`): a single number there carries its width at run time too (the type
 * argument texts say it since feature level 7, TYPING "width of a type argument"). SIG_Result: the result and the parameters of a lambda type have their
 * unit at run time too (`(float:m lambda<int:cm>)`, DECISIONS Nachtrag 25.12.2026 (10), "Lücken der Typisierung" 9) */
static const char* fcSigUnit(FcCtx* c, const char* unit) {   /* (one text for `m/s/s` and `m/s^2`) */
    const char* volatile text = unit;
    bool any = fcStartsWith(unit, "any ");
    if (streq0(unit, "any")) return unit;
    FC_TRY(c) { const FcU* u = fcUParse(c, any ? unit + 4 : unit); text = !any && fcUIsUnitless(u) ? "" : fcFmt(c, "%s%s", any ? "any " : "", fcUText(c, u)); }
    FC_CATCH(c) { text = unit; }
    FC_END_TRY;
    return text;
}
static void fcSigTextA(const FcSigCtx* x, FcBuf* b, const FcTypeRef* t, int ranks, bool rt, int depth, int place) {
    bool targ = place == SIG_TArg;
    int total, i;
    bool top = depth == 0;
    bool elem;   /* (the element of the parameter's own array - the run time tells it by the element type the array carries: a class with its type arguments,
                  * a lambda type with its types, `class`, a number with its width and its unit; DECISIONS Nachtrag 22.12.2026 (5), point 4) */
    if (t == NULL || fcTrIsInferred(t) || t->pointerDepth > 0 || depth > 16) { fcBufStr(b, "any"); for (i = 0; i < ranks; i++) fcBufStr(b, "[]"); return; }
    total = ranks + t->arrayRank;
    if (t->frozen && total > 0) fcBufStr(b, t->plainRanks ? "(frozen " : "frozen ");
    elem = rt && top && total > 0;
    (void)elem;
    if (t->lambdaSignature) {
        const FcLambdaSignature* s = t->lambdaSignature;
        if (s->isExpression) fcBufStr(b, "LambdaExpression");
        else {
            int n = s->paramTypeNames ? s->paramTypeNames->count : 0;
            fcBufChar(b, '(');
            if (s->isSelector) fcBufFmt(b, "selector %s ", s->selectorKind ? s->selectorKind : "");
            if (s->returnAnyArgs) fcBufStr(b, "generic ");
            if (s->returnType) fcSigTextA(x, b, s->returnType, 0, rt, depth + 1, SIG_Result);
            else fcSigName(x, b, s->returnTypeName, s->namespaces, rt, depth + 1);
            fcBufStr(b, " lambda<");
            for (i = 0; i < n; i++) {
                const FcTypeRef* p = s->paramTypes && i < s->paramTypes->count ? (const FcTypeRef*)s->paramTypes->items[i] : NULL;
                if (i) fcBufChar(b, ',');
                if (p && p->byRef) fcBufStr(b, "ref ");
                if (p) fcSigTextA(x, b, p, 0, rt, depth + 1, SIG_Result);
                else fcSigName(x, b, (const char*)s->paramTypeNames->items[i], s->namespaces, rt, depth + 1);
            }
            fcBufStr(b, ">)");
        }
    } else if (streq0(t->baseName, "any")) fcBufStr(b, "any");
    else if (!fcSigIsBasic(t->baseName) && !(t->typeArgs && t->typeArgs->count > 0) && !t->anyArgs && x->isTypeParam && x->isTypeParam(x->self, t))
        fcBufStr(b, top && total == 0 ? "any" : "$");
    else if (streq0(t->baseName, "int") || streq0(t->baseName, "float") || streq0(t->baseName, "byte")) {
        bool isByte = streq0(t->baseName, "byte") || (streq0(t->baseName, "int") && t->isUnsigned && t->bitWidth == 8);
        bool element = top && total > 0;   /* (the element of the parameter's own array: a typed array carries its width and its unit) */
        bool single = targ && total == 0;   /* (a single number as a type argument) */
        if (isByte) fcBufStr(b, !rt || total > 0 || single ? "byte" : "int");
        else {
            fcBufStr(b, t->baseName);
            if (t->bitWidth != FC_NULL_INT && (!rt || ((element || targ) && (t->bitWidth != 64 || (x->c->wideElems && *t->baseName == 'i'))))) fcBufFmt(b, "[%s%d]", t->isUnsigned ? "u" : "", t->bitWidth);
        }
        if (t->unit && place == SIG_Result) { const char* unit = fcSigUnit(x->c, t->unit); if (*unit) fcBufFmt(b, ":%s", unit); }
        else if (t->unit && !(rt && !top && !targ)) fcBufFmt(b, ":%s", t->unit);
    } else if (fcSigIsBasic(t->baseName)) fcBufStr(b, t->baseName);
    else {
        if (t->anyArgs) fcBufStr(b, "generic ");
        fcBufStr(b, x->resolve ? x->resolve(x->self, t) : t->baseName);
        if (t->typeArgs && t->typeArgs->count > 0) {
            fcBufChar(b, '<');
            for (i = 0; i < t->typeArgs->count; i++) { if (i) fcBufChar(b, ','); fcSigTextA(x, b, (const FcTypeRef*)t->typeArgs->items[i], 0, rt, depth + 1, SIG_TArg); }
            fcBufChar(b, '>');
        }
    }
    for (i = 0; i < total; i++) { if (t->frozen && t->plainRanks && i == total - t->plainRanks) fcBufChar(b, ')'); fcBufStr(b, "[]"); }
}
/* the signature text of a parameter (`rt`: as the run time tells it apart) */
static const char* fcSigOfParam(const FcSigCtx* x, const FcLambdaParam* p, bool rt) {
    FcBuf b = {0};
    if (p->type == NULL) return "any";
    fcBufStr(&b, "");
    fcSigText(x, &b, p->type, p->arrayRanks ? p->arrayRanks->count : 0, rt, 0);
    /* (`ref int` is another type than `int` and `ref string` - SPEC 5.4.3; `ref any`, `ref T` are told apart from nothing that takes every value) */
    if (p->byRef && b.len > 0 && strcmp(b.p, "any") != 0 && strcmp(b.p, "$") != 0) return fcFmt(x->c, "&%s", fcBufDone(x->c, &b));
    return fcBufDone(x->c, &b);
}
/* Does the type name a type parameter (inside its type arguments, its element, its lambda type)? */
static bool fcSigMentionsTypeParam(const FcSigCtx* x, const FcTypeRef* t, int depth);
static bool fcSigNameIsTypeParam(const FcSigCtx* x, const char* name, FcList* namespaces) {
    FcTypeRef r;
    if (!name || fcSigIsBasic(name)) return false;
    memset(&r, 0, sizeof r);
    r.baseName = name; r.bitWidth = FC_NULL_INT; r.namespaces = namespaces;
    return x->isTypeParam(x->self, &r);
}
static bool fcSigMentionsTypeParam(const FcSigCtx* x, const FcTypeRef* t, int depth) {
    int i;
    if (t == NULL || depth > 16 || !x->isTypeParam) return false;
    if (t->lambdaSignature) {
        const FcLambdaSignature* s = t->lambdaSignature;
        int n = s->paramTypeNames ? s->paramTypeNames->count : 0;
        if (s->returnType ? fcSigMentionsTypeParam(x, s->returnType, depth + 1) : fcSigNameIsTypeParam(x, s->returnTypeName, s->namespaces)) return true;
        for (i = 0; i < n; i++) {
            const FcTypeRef* p = s->paramTypes && i < s->paramTypes->count ? (const FcTypeRef*)s->paramTypes->items[i] : NULL;
            if (p ? fcSigMentionsTypeParam(x, p, depth + 1) : fcSigNameIsTypeParam(x, (const char*)s->paramTypeNames->items[i], s->namespaces)) return true;
        }
        return false;
    }
    if (t->typeArgs && t->typeArgs->count > 0) {
        for (i = 0; i < t->typeArgs->count; i++) if (fcSigMentionsTypeParam(x, (const FcTypeRef*)t->typeArgs->items[i], depth + 1)) return true;
        return false;
    }
    return !t->anyArgs && t->baseName && !fcSigIsBasic(t->baseName) && x->isTypeParam(x->self, t);
}
/* Does the signature of the parameter say more than its kind (an element type, type arguments, `generic`, a lambda's types, a unit)? */
static bool fcSigIsFull(const FcLambdaParam* p) {
    const FcTypeRef* t = p->type;
    if (p->byRef || t == NULL || fcTrIsInferred(t) || t->pointerDepth > 0) return false;
    if ((p->arrayRanks && p->arrayRanks->count > 0) || t->arrayRank > 0) return true;
    if (t->lambdaSignature) return !t->lambdaSignature->isExpression;
    if (t->typeArgs && t->typeArgs->count > 0) return true;
    if (t->anyArgs) return true;
    return t->unit != NULL && (streq0(t->baseName, "int") || streq0(t->baseName, "float"));
}
