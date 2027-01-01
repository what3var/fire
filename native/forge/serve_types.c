/* native/forge/serve_types.c - the type derivation of the symbol index.
 * After `x.` the members of the class of `x`: `new X(...)`, `this`/`base`, variables, parameters, fields,
 * class and enum names, calls, fields and indexes on them (chained); the type of a variable from its declaration or what is assigned to it; the type
 * of a member from its declaration, the `return`s of its body or the assignments `this.f = ...` of its class. Everything else is Unknown. */

#define SV_MAX_DEPTH 8

static bool svIsPrimitiveName(const char* n) {
    return n && (strcmp(n, "bool") == 0 || strcmp(n, "int") == 0 || strcmp(n, "float") == 0 || strcmp(n, "char") == 0 || strcmp(n, "string") == 0
        || strcmp(n, "byte") == 0 || strcmp(n, "word") == 0 || strcmp(n, "any") == 0);
}

/* ---- BuiltinMembers ---- */
typedef struct SvBuiltin { const char* name; bool isProperty; const char* signature; const char* returnType; } SvBuiltin;
static const SvBuiltin svStringMembers[] = { { "Length", true, "", "int" }, { "Count", true, "", "int" }, { "ToBytes", false, "", "buffer" }, { "ToUnicode", false, "width", "buffer" } };
static const SvBuiltin svArrayMembers[] = { { "Length", true, "", "int" }, { "Count", true, "", "int" } };
static const SvBuiltin svBufferMembers[] = {
    { "Length", true, "", "int" }, { "Count", true, "", "int" }, { "littleEndian", true, "", "bool" },
    { "ToString", false, "", "string" }, { "ToUnicode", false, "[width]", "string" }, { "ToUnicodeChar", false, "[width]", "char" },
    { "ToLittleEndian", false, "", "buffer" }, { "ToBigEndian", false, "", "buffer" },
    { "ReadInt8", false, "at", "int" }, { "ReadUInt8", false, "at", "int" },
    { "ReadInt16", false, "at, [littleEndian]", "int" }, { "ReadUInt16", false, "at, [littleEndian]", "int" },
    { "ReadInt32", false, "at, [littleEndian]", "int" }, { "ReadUInt32", false, "at, [littleEndian]", "int" },
    { "ReadInt64", false, "at, [littleEndian]", "int" },
    { "ReadFloat16", false, "at, [littleEndian]", "float" }, { "ReadFloat32", false, "at, [littleEndian]", "float" }, { "ReadFloat64", false, "at, [littleEndian]", "float" },
    { "WriteInt8", false, "at, value", NULL }, { "WriteUInt8", false, "at, value", NULL },
    { "WriteInt16", false, "at, value, [littleEndian]", NULL }, { "WriteUInt16", false, "at, value, [littleEndian]", NULL },
    { "WriteInt32", false, "at, value, [littleEndian]", NULL }, { "WriteUInt32", false, "at, value, [littleEndian]", NULL },
    { "WriteInt64", false, "at, value, [littleEndian]", NULL },
    { "WriteFloat16", false, "at, value, [littleEndian]", NULL }, { "WriteFloat32", false, "at, value, [littleEndian]", NULL }, { "WriteFloat64", false, "at, value, [littleEndian]", NULL },
    { "Fill", false, "value, [start, count]", NULL },
    { "CopyTo", false, "target, targetAt, [start, count]", NULL },
    { "Slice", false, "start, [count]", "buffer" },
    { "IndexOf", false, "value, [start]", "int" },
    { "Compare", false, "other", "int" },
};
static const SvBuiltin svCharMembers[] = { { "ToByte", false, "", "int" }, { "ToUnicode", false, "width", "buffer" } };
static const SvBuiltin svIntMembers[] = { { "ToChar", false, "", "char" } };

static const SvBuiltin* svBuiltinsFor(SvType t, int* n) {
    *n = 0;
    if (t.kind == TK_PRIMITIVE && t.name) {
        if (strcmp(t.name, "string") == 0) { *n = 3; return svStringMembers; }
        if (strcmp(t.name, "char") == 0) { *n = 2; return svCharMembers; }
        if (strcmp(t.name, "int") == 0 || strcmp(t.name, "byte") == 0) { *n = 1; return svIntMembers; }
        return NULL;
    }
    if (t.kind == TK_ARRAY) {
        if (t.name && (strcmp(t.name, "byte") == 0 || strcmp(t.name, "word") == 0)) { *n = (int)(sizeof svBufferMembers / sizeof svBufferMembers[0]); return svBufferMembers; }
        *n = 1;
        return svArrayMembers;
    }
    return NULL;
}
/* The class a member of a value of a base type or of an array comes from besides the built-in ones: the interfaces `class extends IEnumerable<T>` adds
 * methods to, after the extension of the type itself (0: that one, 1: the interfaces of a string and an array; NULL: none) */
static const char* svExtensionClassOf(SvType t);
static const char* svExtensionClassAt(SvType t, int at) {
    if (at == 0) return t.kind == TK_ARRAY ? "$array" : svExtensionClassOf(t);
    if (t.kind != TK_ARRAY && !(t.kind == TK_PRIMITIVE && t.name && strcmp(t.name, "string") == 0)) return NULL;
    return at == 1 ? "IReadOnlyList" : NULL;   /* (an IReadOnlyList is an IEnumerable) */
}
static const char* svExtensionClassOf(SvType t) {
    if (t.kind != TK_PRIMITIVE || !t.name) return NULL;
    if (strcmp(t.name, "string") == 0) return "$string";
    if (strcmp(t.name, "char") == 0) return "$char";
    if (strcmp(t.name, "int") == 0 || strcmp(t.name, "byte") == 0) return "$int";
    if (strcmp(t.name, "float") == 0) return "$float";
    if (strcmp(t.name, "bool") == 0) return "$bool";
    return NULL;
}
static SvType svBuiltinToType(FcCtx* t, const char* rt) {
    size_t n;
    if (!rt) return svUnknown;
    if (strcmp(rt, "buffer") == 0) return svT(TK_ARRAY, "byte");
    n = strlen(rt);
    if (n >= 2 && strcmp(rt + n - 2, "[]") == 0) return svT(TK_ARRAY, fcStrN(t, rt, n - 2));
    return svT(TK_PRIMITIVE, rt);
}

/* ---- functions ---- */
static int svMatchForward(SvIndex* x, int open, FcTokenType o, FcTokenType cl) {
    int depth = 0, j;
    for (j = open; j < x->ntok; j++) {
        if (SVTY(x, j) == o) depth++;
        else if (SVTY(x, j) == cl && --depth == 0) return j;
    }
    return -1;
}
static int svMatchBackward(SvIndex* x, int close, FcTokenType o, FcTokenType cl) {
    int depth = 0, j;
    for (j = close; j >= 0; j--) {
        if (SVTY(x, j) == cl) depth++;
        else if (SVTY(x, j) == o && --depth == 0) return j;
    }
    return -1;
}

static int svFindBodyBrace(SvIndex* x, int afterParen) {
    int j = afterParen;
    while (j < x->ntok) {
        const FcToken* t = SVT(x, j);
        if (t->type == TT_LBrace) return j;
        if (t->newlineBefore || t->type == TT_Eof) return -1;
        switch (t->type) {
            case TT_Colon: case TT_Arrow: case TT_On: case TT_Base: case TT_This: case TT_Identifier: case TT_Dot: j++; break;
            case TT_LParen: {
                int close = svMatchForward(x, j, TT_LParen, TT_RParen);
                if (close < 0) return -1;
                j = close + 1;
                break;
            }
            default: return -1;
        }
    }
    return -1;
}

static FcList* svLambdaParamsBefore(SvIndex* x, int arrow, int* start) {
    int open;
    *start = arrow;
    if (arrow < 1) return NULL;
    if (SVTY(x, arrow - 1) == TT_Identifier) {
        FcList* r = fcListNew(x->c);
        SvParam* p = (SvParam*)fcAlloc(x->c, sizeof *p);
        p->name = SVT(x, arrow - 1)->lexeme; p->type = NULL;
        fcListAdd(x->c, r, p);
        *start = arrow - 1;
        return r;
    }
    if (SVTY(x, arrow - 1) != TT_RParen) return NULL;
    open = svMatchBackward(x, arrow - 1, TT_LParen, TT_RParen);
    if (open < 0) return NULL;
    *start = open;
    { int after; return svReadParamList(x, open, &after); }
}

static int svCmpFunc(const void* a, const void* b) {
    const SvFunc* p = *(const SvFunc* const*)a;
    const SvFunc* q = *(const SvFunc* const*)b;
    return p->bodyStartTok < q->bodyStartTok ? -1 : p->bodyStartTok > q->bodyStartTok;
}

/* AllFunctions: methods, constructors and lambdas with a block, in the order of their bodies (made once) */
static FcList* svAllFunctions(SvIndex* x) {
    FcList* result;
    FcDict bodies;
    int i;
    if (x->functions) return x->functions;
    result = fcListNew(x->c);
    fcDictInit(x->c, &bodies, FC_KEY_PTR);
    for (i = 0; i < x->ntok; i++) {
        FcTokenType type = SVTY(x, i);
        bool isKeyword, isNamed;
        int paren, afterParen, open, end, start;
        FcList* parms;
        SvFunc* f;
        if (type == TT_Arrow && i + 1 < x->ntok && SVTY(x, i + 1) == TT_LBrace && !fcDictHas(&bodies, FC_IVAL(i + 2))) {
            FcList* lp = svLambdaParamsBefore(x, i, &start);
            if (lp) {
                int lambdaEnd = svMatchBrace(x, i + 1);
                fcSetAdd(&bodies, FC_IVAL(i + 2));
                f = (SvFunc*)fcAlloc(x->c, sizeof *f);
                f->bodyStartTok = i + 1; f->bodyStartOff = svTokenOffset(x, i + 1); f->bodyEndOff = svTokenOffset(x, lambdaEnd) + 1; f->params = lp; f->bodyEndTok = lambdaEnd; f->paramTok = start;
                fcListAdd(x->c, result, f);
                continue;
            }
        }
        isKeyword = type == TT_Construct || type == TT_Func;
        isNamed = type == TT_Identifier && (i == 0 || (SVTY(x, i - 1) != TT_Dot && SVTY(x, i - 1) != TT_New));
        if (!isKeyword && !isNamed) continue;
        paren = i + 1;
        if (isNamed && paren < x->ntok && SVTY(x, paren) == TT_Lt) paren = svSkipAngleBrackets(x, paren);
        if (paren >= x->ntok || SVTY(x, paren) != TT_LParen) continue;
        parms = svReadParamList(x, paren, &afterParen);
        open = svFindBodyBrace(x, afterParen);
        if (open < 0 || !fcSetAdd(&bodies, FC_IVAL(open + 1))) continue;   /* (keys +1: 0 is no pointer) */
        end = svMatchBrace(x, open);
        f = (SvFunc*)fcAlloc(x->c, sizeof *f);
        f->bodyStartTok = open; f->bodyStartOff = svTokenOffset(x, open); f->bodyEndOff = svTokenOffset(x, end) + 1; f->params = parms; f->bodyEndTok = end; f->paramTok = paren;
        fcListAdd(x->c, result, f);
    }
    /* List.Sort is not stable; the bodies are distinct, so the order is the same */
    if (result->count > 1) qsort(result->items, (size_t)result->count, sizeof(void*), svCmpFunc);
    return x->functions = result;
}

static FcList* svEnclosingFunctions(SvIndex* x, int offset) {
    FcList* all = svAllFunctions(x);
    FcList* r = fcListNew(x->lang->tmp);
    int i;
    for (i = 0; i < all->count; i++) {
        SvFunc* f = (SvFunc*)all->items[i];
        if (offset >= f->bodyStartOff && offset <= f->bodyEndOff) fcListAdd(x->lang->tmp, r, f);
    }
    return r;
}

static FcDict* svScopeBodies(SvIndex* x) {
    FcDict* r;
    FcList* all;
    int i, k;
    if (x->scopeBodies) return x->scopeBodies;
    r = fcDictNew(x->c, FC_KEY_PTR);
    all = svAllFunctions(x);
    for (i = 0; i < all->count; i++) {
        SvFunc* f = (SvFunc*)all->items[i];
        if (!fcDictHas(r, FC_IVAL(f->bodyStartTok + 1))) fcDictAdd(r, FC_IVAL(f->bodyStartTok + 1), FC_IVAL(f->bodyEndTok));
    }
    FC_DICT_EACH(&x->classes, e) {
        SvClass* k2 = (SvClass*)e->value;
        if (k2->source != x) continue;
        for (k = 0; k < k2->bodyRanges->count; k++) {
            SvRange* rg = (SvRange*)k2->bodyRanges->items[k];
            void* known;
            if (!fcDictTry(r, FC_IVAL(rg->start + 1), &known) || (int)(intptr_t)known < rg->end) fcDictPut(r, FC_IVAL(rg->start + 1), FC_IVAL(rg->end));
        }
    }
    return x->scopeBodies = r;
}
static bool svScopeBodyEnd(SvIndex* x, int k, int* end) {
    void* v;
    if (!fcDictTry(svScopeBodies(x), FC_IVAL(k + 1), &v)) return false;
    *end = (int)(intptr_t)v;
    return true;
}
static int svSkipForeignBody(SvIndex* x, int k, int offset) {
    int end;
    if (!svScopeBodyEnd(x, k, &end)) return k;
    if (offset >= svTokenOffset(x, k) && offset <= svTokenOffset(x, end)) return k;
    return end + 1;
}
static int svScopeStart(FcList* chain) { return chain->count > 0 ? ((SvFunc*)chain->items[0])->bodyStartTok : 0; }

static SvFunc* svEnclosingFunction(SvIndex* x, int offset) {
    FcList* all = svAllFunctions(x);
    SvFunc* best = NULL;
    int i;
    for (i = 0; i < all->count; i++) {
        SvFunc* f = (SvFunc*)all->items[i];
        if (offset >= f->bodyStartOff && offset <= f->bodyEndOff) best = f;
    }
    return best;
}

static int svLastTokenBefore(SvIndex* x, int offset) {
    int lo = 0, hi = x->ntok - 1, best = -1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (svTokenOffset(x, mid) < offset) { best = mid; lo = mid + 1; } else hi = mid - 1;
    }
    return best;
}
static int svFindTokenIndex(SvIndex* x, int offset) {
    int lo = 0, hi = x->ntok - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2, o = svTokenOffset(x, mid);
        if (o == offset) return mid;
        if (o < offset) lo = mid + 1; else hi = mid - 1;
    }
    return -1;
}

/* ---- types ---- */
static SvType* svBox(SvIndex* x, SvType t) { SvType* r = (SvType*)fcAlloc(x->lang->tmp, sizeof *r); *r = t; r->viaThis = false; return r; }
static SvType svArrayOf(SvIndex* x, SvType e) { SvType t = svT(TK_ARRAY, e.name); t.of = svBox(x, e); return t; }
static SvType svEvalExprRange(SvIndex* x, int startIdx, int endIdx, int depth, bool keepViaThis);
static SvType svEval(SvIndex* x, int s, int e, int depth);
static SvType svResolveName(SvIndex* x, const char* name, int offset, int depth);

/* what stands for the type parameters: names (const char*) and types (SvType*) by place; `open`: the names whose argument is looked for (TK_OPEN) */
typedef struct SvSub { FcList* names; FcList* types; FcList* open; } SvSub;
static SvSub svNoSub(void) { SvSub s; s.names = s.types = s.open = NULL; return s; }

typedef struct SvTypeText { SvIndex* x; const char* p; FcList* context; const SvSub* sub; int depth; } SvTypeText;
static bool svTextWordChar(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || (unsigned char)c >= 0x80; }
static const char* svTextWord(SvTypeText* r, bool take) {
    const char* p = r->p;
    const char* a;
    while (*p == ' ') p++;
    a = p;
    while (svTextWordChar(*p)) p++;
    if (take) r->p = p;
    return p == a ? NULL : fcStrN(r->x->lang->tmp, a, (size_t)(p - a));
}
static bool svTextIs(SvTypeText* r, char c) { while (*r->p == ' ') r->p++; if (*r->p != c) return false; r->p++; return true; }

static SvType svNamedType(SvIndex* x, const char* name, FcList* context) {
    const char* key;
    if (svIsPrimitiveName(name)) return svT(TK_PRIMITIVE, name);
    if ((key = svResolveClassKey(x, name, context, true)) != NULL) return svT(TK_INSTANCE, key);
    if ((key = svResolveEnumKey(x, name, context)) != NULL) return svT(TK_PRIMITIVE, key);
    return svUnknown;
}
static SvType svReadType(SvTypeText* r);
static FcList* svReadTypeArgs(SvTypeText* r) {
    FcList* args = fcListNew(r->x->lang->tmp);
    for (;;) {
        const char* before;
        while (*r->p == ' ') r->p++;
        if (*r->p == '>' || !*r->p) break;
        before = r->p;
        fcListAdd(r->x->lang->tmp, args, svBox(r->x, svReadType(r)));
        if (svTextIs(r, ',')) continue;
        if (r->p == before) r->p++;
        while (*r->p && *r->p != ',' && *r->p != '>') r->p++;
        if (!svTextIs(r, ',')) break;
    }
    svTextIs(r, '>');
    return args;
}
/* a type as it is written (`defined List<Dog>`, `int[8][]`, `float:m`, `T lambda<int, T>`), the names looked up in `context` */
static SvType svReadType(SvTypeText* r) {
    static const char* const before[] = { "defined", "frozen", "generic", "ref", "out", "in", "take", "readonly", "params", "class" };
    SvIndex* x = r->x;
    SvType t = svUnknown;
    const char* word;
    bool none;   /* (`undefined lambda<...>`) */
    int i;
    if (++r->depth > 12) return svUnknown;
    for (;;) {
        SvTypeText ahead;
        bool modifier = false;
        word = svTextWord(r, false);
        if (!word) break;
        ahead = *r;
        svTextWord(&ahead, true);
        for (i = 0; i < (int)(sizeof before / sizeof before[0]); i++) if (strcmp(word, before[i]) == 0) modifier = true;
        if (strcmp(word, "undefined") == 0) { const char* next = svTextWord(&ahead, false); modifier = next && strcmp(next, "lambda") != 0; }
        else if (modifier) modifier = svTextWord(&ahead, false) != NULL;
        if (!modifier) break;
        svTextWord(r, true);
    }
    word = svTextWord(r, true);
    none = word && strcmp(word, "undefined") == 0;
    if (word) {
        while (r->p[0] == '.' && svTextWordChar(r->p[1])) { r->p++; word = fcFmt(x->lang->tmp, "%s.%s", word, svTextWord(r, true)); }
        if (r->sub && r->sub->names) for (i = 0; i < r->sub->names->count && i < r->sub->types->count; i++) if (strcmp((const char*)r->sub->names->items[i], word) == 0) { t = *(const SvType*)r->sub->types->items[i]; goto named; }
        if (r->sub && r->sub->open && fcListHasStr(r->sub->open, word)) { t = svT(TK_OPEN, word); goto named; }
        t = svNamedType(x, word, r->context);
    named:
        if (svTextIs(r, '<')) { FcList* args = svReadTypeArgs(r); if (t.kind == TK_INSTANCE) t.args = args; }
    }
    for (;;) {
        while (*r->p == ' ') r->p++;
        if (*r->p == '[') {
            const char* q = r->p + 1;
            bool digits = *q >= '0' && *q <= '9';
            while (*q >= '0' && *q <= '9') q++;
            if (*q != ']') break;
            r->p = q + 1;
            if (!digits) t = svArrayOf(x, t);
            continue;
        }
        if (*r->p == '*') { r->p++; t = svUnknown; continue; }
        if (*r->p == ':') {   /* a unit */
            r->p++;
            for (;;) {
                const char* unit = svTextWord(r, false);
                if (unit && strcmp(unit, "lambda") == 0) break;
                if (unit) { svTextWord(r, true); continue; }
                if (*r->p == '/' || *r->p == '*' || *r->p == '^' || *r->p == '-') { r->p++; continue; }
                break;
            }
            continue;
        }
        word = svTextWord(r, false);
        if (word && strcmp(word, "lambda") == 0) {
            SvType l = svT(TK_LAMBDA, NULL);
            svTextWord(r, true);
            word = svTextWord(r, false);
            if (word && strcmp(word, "lambda") != 0) svTextWord(r, true);   /* (`lambda expression<T>`, `lambda field<T>`) */
            l.of = svBox(x, t);
            if (none) { l.name = "undefined"; none = false; }
            if (svTextIs(r, '<')) l.args = svReadTypeArgs(r);
            t = l;
            continue;
        }
        break;
    }
    r->depth--;
    return t;
}
static SvType svTypeOfText(SvIndex* x, const char* text, FcList* context, const SvSub* sub) {
    SvTypeText r;
    if (!text) return svUnknown;
    r.x = x; r.p = text; r.context = context; r.sub = sub; r.depth = 0;
    return svReadType(&r);
}
static SvType svFromTypeName(SvIndex* x, const char* name, bool isArray, FcList* context) {
    SvType t = svTypeOfText(x, name, context, NULL);
    return isArray && t.kind != TK_UNKNOWN ? svArrayOf(x, t) : t;
}
/* the type as it is written in a program: `List<Person>`, `int[]` (for hover and the details of the completion) */
static void svWriteType(FcBuf* b, SvType t, int depth) {
    int i;
    if (depth > 6) { fcBufStr(b, "any"); return; }
    switch (t.kind) {
        case TK_ARRAY: if (t.of) svWriteType(b, *t.of, depth + 1); else fcBufStr(b, t.name ? t.name : "any"); fcBufStr(b, "[]"); break;
        case TK_LAMBDA:
            if (t.of && t.of->kind != TK_UNKNOWN) svWriteType(b, *t.of, depth + 1); else fcBufStr(b, t.name ? t.name : "any");
            fcBufStr(b, " lambda");
            break;
        case TK_UNKNOWN: fcBufStr(b, "any"); return;
        default: fcBufStr(b, t.name ? t.name : "any"); break;
    }
    if (t.kind != TK_ARRAY && t.args && t.args->count > 0) {
        fcBufChar(b, '<');
        for (i = 0; i < t.args->count; i++) { if (i) fcBufStr(b, ", "); svWriteType(b, *(const SvType*)t.args->items[i], depth + 1); }
        fcBufChar(b, '>');
    }
}
static const char* svWrittenType(SvIndex* x, SvType t) { FcBuf b = {0}; fcBufStr(&b, ""); svWriteType(&b, t, 0); return fcBufDone(x->lang->tmp, &b); }

/* the type arguments `t` has as its base (or itself) `owner`: `List<Dog>` as IEnumerable<T> -> `Dog`; NULL: not known */
static FcList* svArgsAs(SvIndex* x, SvType t, const char* owner, int depth) {
    SvClass* k;
    SvSub sub;
    int i;
    if (!owner || depth > SV_MAX_DEPTH) return NULL;
    if (t.kind == TK_ARRAY || (t.kind == TK_PRIMITIVE && t.name && strcmp(t.name, "string") == 0)) {   /* (an IReadOnlyList of its elements) */
        FcList* one = fcListNew(x->lang->tmp);
        fcListAdd(x->lang->tmp, one, t.kind == TK_ARRAY ? (t.of ? (void*)t.of : svBox(x, svUnknown)) : svBox(x, svT(TK_PRIMITIVE, "char")));
        return one;
    }
    if ((t.kind != TK_INSTANCE && t.kind != TK_STATIC) || !t.name) return NULL;
    if (strcmp(t.name, owner) == 0) return t.args;
    k = svClassGet(x, t.name);
    if (!k) return NULL;
    sub = svNoSub();
    if (k->typeParams && t.args) { sub.names = k->typeParams; sub.types = t.args; }
    for (i = 0; i < k->baseTexts->count; i++) {
        SvType base = svTypeOfText(x, (const char*)k->baseTexts->items[i], k->context, &sub);
        FcList* r = base.kind == TK_INSTANCE ? svArgsAs(x, base, owner, depth + 1) : NULL;
        if (r) return r;
    }
    return NULL;
}

/* predicates for svFirstMember */
typedef struct SvNameKind { const char* name; int which; int args; } SvNameKind;   /* which: 0 method, 1 field/property, 2 any of the name; args: a method that takes so many (-1: any) */
static bool svPredName(const SvMember* m, const void* a) {
    const SvNameKind* nk = (const SvNameKind*)a;
    if (strcmp(m->name, nk->name) != 0) return false;
    if (nk->args >= 0 && m->paramCount != nk->args) return false;
    if (nk->which == 0) return m->kind == SM_METHOD;
    if (nk->which == 1) return m->kind == SM_FIELD || m->kind == SM_PROPERTY;
    return true;
}
static SvMember* svFindMember(SvIndex* x, const char* cls, const char* name, int which) {
    SvNameKind nk;
    nk.name = name; nk.which = which; nk.args = -1;
    return svFirstMember(x, cls, svPredName, &nk);
}

/* ---- calls: the arguments and what they say about the type parameters of the method ---- */
typedef struct SvCall { int paren; int close; const char* typeArgs; } SvCall;   /* the tokens of `(` and `)`; `<A, B>` in front of it as written (NULL: none) */
static int svCallArg(SvIndex* x, const SvCall* call, int index, int* end) {
    int k = call->paren + 1, level = 0, at = 0, start = k;
    for (; k <= call->close; k++) {
        FcTokenType t = SVTY(x, k);
        if (k == call->close || (t == TT_Comma && level == 0)) {
            if (at == index) { *end = k - 1; return k > start ? start : -1; }
            at++; start = k + 1;
            continue;
        }
        if (t == TT_LParen || t == TT_LBracket || t == TT_LBrace) level++;
        else if (t == TT_RParen || t == TT_RBracket || t == TT_RBrace) level--;
        else if (t == TT_Lt && k > 0 && SVTY(x, k - 1) == TT_Identifier) { int after = svSkipAngleBrackets(x, k); if (after > k + 1 && after < call->close && SVTY(x, after) == TT_LParen) k = after - 1; }
    }
    return -1;
}
static int svCallArgCount(SvIndex* x, const SvCall* call) { int n = 0, e; while (n < 64 && svCallArg(x, call, n, &e) >= 0) n++; return n; }

static void svUnify(SvIndex* x, SvType open, SvType with, FcDict* found, int depth) {
    int i;
    if (depth > SV_MAX_DEPTH || with.kind == TK_UNKNOWN) return;
    switch (open.kind) {
        case TK_OPEN: if (!fcDictHas(found, open.name)) fcDictAdd(found, open.name, svBox(x, with)); return;
        case TK_ARRAY: if (with.kind == TK_ARRAY && open.of && with.of) svUnify(x, *open.of, *with.of, found, depth + 1); return;
        case TK_LAMBDA:
            if (with.kind != TK_LAMBDA) return;
            if (open.of && with.of) svUnify(x, *open.of, *with.of, found, depth + 1);
            if (open.args && with.args) for (i = 0; i < open.args->count && i < with.args->count; i++) svUnify(x, *(SvType*)open.args->items[i], *(SvType*)with.args->items[i], found, depth + 1);
            return;
        case TK_INSTANCE: {
            FcList* given = open.args ? svArgsAs(x, with, open.name, 0) : NULL;
            if (given) for (i = 0; i < open.args->count && i < given->count; i++) svUnify(x, *(SvType*)open.args->items[i], *(SvType*)given->items[i], found, depth + 1);
            return;
        }
        default: return;
    }
}

static SvType svInferReturnType(SvIndex* x, SvMember* m, int depth);
static SvType svInferFieldType(SvIndex* x, SvMember* m, int depth);

/* what the type parameters of the class around `m` stand for when it is reached through `receiver` */
static SvSub svSubOf(SvIndex* x, SvType receiver, SvMember* m) {
    SvSub sub = svNoSub();
    FcList* given;
    if (!m->ownerParams) return sub;
    given = svArgsAs(x, receiver, m->owner && m->owner[0] == '$' ? "IReadOnlyList" : m->owner, 0);
    if (given) { sub.names = m->ownerParams; sub.types = given; }
    return sub;
}
/* the same with the type parameters of the method: what `<A, B>` or the arguments of the `call` in `x` say about them (NULL: none or not known) */
static SvSub svSubOfCall(SvIndex* x, SvType receiver, SvMember* m, const SvCall* call, int depth) {
    SvClass* owner = svClassGet(x, m->owner);
    FcList* context = owner ? owner->context : NULL;
    SvSub sub = svSubOf(x, receiver, m);
    if (m->typeParams && m->typeParams->count > 0 && m->fullType) {
        FcDict found;
        SvSub all = sub;
        int i, e;
        fcDictInit(x->lang->tmp, &found, FC_KEY_STR);
        all.names = sub.names ? fcListCopy(x->lang->tmp, sub.names) : fcListNew(x->lang->tmp);
        all.types = sub.types ? fcListCopy(x->lang->tmp, sub.types) : fcListNew(x->lang->tmp);
        while (all.types->count < all.names->count) fcListAdd(x->lang->tmp, all.types, svBox(x, svUnknown));
        all.types->count = all.names->count;
        if (call && call->typeArgs) {
            SvTypeText r;
            FcList* written;
            r.x = x; r.p = call->typeArgs + 1; r.context = svContextAt(x, svTokenOffset(x, call->paren)); r.sub = NULL; r.depth = 0;
            written = svReadTypeArgs(&r);
            for (i = 0; i < written->count && i < m->typeParams->count; i++) fcDictPut(&found, m->typeParams->items[i], written->items[i]);
        } else if (call) {
            all.open = m->typeParams;
            for (i = 0; i < m->paramFulls->count; i++) {
                int s = svCallArg(x, call, i, &e);
                if (s < 0) break;
                if (m->paramFulls->items[i]) svUnify(x, svTypeOfText(x, (const char*)m->paramFulls->items[i], context, &all), svEval(x, s, e, depth + 1), &found, 0);
            }
            all.open = NULL;
        }
        for (i = 0; i < m->typeParams->count; i++) {
            void* t = fcDictGet(&found, m->typeParams->items[i]);
            fcListAdd(x->lang->tmp, all.names, m->typeParams->items[i]);
            fcListAdd(x->lang->tmp, all.types, t ? t : svBox(x, svUnknown));
        }
        sub = all;
    }
    return sub;
}
/* the type of a member reached through `receiver`; `call`: the call of a method in `x`, NULL: none or not known */
static SvType svTypeOfMemberIn(SvIndex* x, SvType receiver, SvMember* m, const SvCall* call, int depth) {
    SvClass* owner;
    SvType declared;
    SvIndex* source;
    SvSub sub;
    FcList* context;
    if (depth > SV_MAX_DEPTH) return svUnknown;
    owner = svClassGet(x, m->owner);
    context = owner ? owner->context : NULL;
    sub = svSubOfCall(x, receiver, m, call, depth);
    declared = svTypeOfText(x, m->fullType, context, &sub);
    if (declared.kind != TK_UNKNOWN || m->fullType) return declared;
    source = m->source ? m->source : x;
    if (m->kind == SM_METHOD) return svInferReturnType(source, m, depth + 1);
    if (m->kind == SM_FIELD) return svInferFieldType(source, m, depth + 1);
    return svUnknown;
}
static SvType svTypeOfMember(SvIndex* x, SvMember* m, int depth) { return svTypeOfMemberIn(x, svUnknown, m, NULL, depth); }

/* the method of a call: of the overloads the one with as many parameters as it has arguments goes first */
static SvMember* svMethodOfCall(SvIndex* x, const char* cls, const char* name, const SvCall* call) {
    SvMember* m;
    if (call) {
        SvNameKind nk;
        nk.name = name; nk.which = 0; nk.args = svCallArgCount(x, call);
        if ((m = svFirstMember(x, cls, svPredName, &nk)) != NULL) return m;
    }
    return svFindMember(x, cls, name, 0);
}

static SvType svMemberType(SvIndex* x, SvType receiver, const char* name, const SvCall* call, int depth) {
    bool isCall = call != NULL;
    switch (receiver.kind) {
        case TK_INSTANCE: case TK_STATIC: {
            SvMember* m;
            /* (a class and a namespace of the same name - `class I18n` beside `namespace I18n { class CultureInfo }`: `I18n.CultureInfo` is the class
             * of the namespace, as the compiler reads such a chain (TryResolveStaticMemberAccess) and the type checker (InferMember)) */
            if (receiver.kind == TK_STATIC && !isCall && svDictKey(&x->namespaces, receiver.name) != NULL) {
                SvType inNamespace = svMemberType(x, svT(TK_NAMESPACE, svDictKey(&x->namespaces, receiver.name)), name, NULL, depth);
                if (inNamespace.kind != TK_UNKNOWN) return inNamespace;
            }
            m = isCall ? svMethodOfCall(x, receiver.name, name, call) : svFindMember(x, receiver.name, name, 1);
            if (!m && isCall && (m = svFindMember(x, receiver.name, name, 1)) != NULL) {   /* (a field that holds a lambda) */
                SvType held = svTypeOfMemberIn(x, receiver, m, NULL, depth);
                return held.kind == TK_LAMBDA && held.of ? *held.of : svUnknown;
            }
            return m ? svTypeOfMemberIn(x, receiver, m, call, depth) : svUnknown;
        }
        case TK_ENUM: {
            FcList* members = (FcList*)fcDictGet(&x->enumMembers, receiver.name);
            return members && fcListHasStr(members, name) ? svT(TK_PRIMITIVE, receiver.name) : svUnknown;
        }
        case TK_NAMESPACE: {
            const char* full = fcFmt(x->lang->tmp, "%s.%s", receiver.name, name);
            const char* k;
            if (isCall) return svUnknown;
            if ((k = svDictKey(&x->classes, full)) != NULL) return svT(TK_STATIC, k);
            if ((k = svDictKey(&x->enumMembers, full)) != NULL) return svT(TK_ENUM, k);
            if ((k = svDictKey(&x->namespaces, full)) != NULL) return svT(TK_NAMESPACE, k);
            return svUnknown;
        }
        case TK_PRIMITIVE: case TK_ARRAY: {
            int n, i;
            const SvBuiltin* b = svBuiltinsFor(receiver, &n);
            if (strcmp(name, "length") == 0) name = "Length";   /* (both spellings are in use) */
            const char* ext;
            for (i = 0; i < n; i++) if (strcmp(b[i].name, name) == 0 && b[i].isProperty == !isCall) {
                SvType t = svBuiltinToType(x->lang->tmp, b[i].returnType);
                return t.kind == TK_ARRAY ? svArrayOf(x, svT(TK_PRIMITIVE, t.name)) : t;
            }
            for (i = 0; isCall && i < 2; i++) {
                SvMember* m = (ext = svExtensionClassAt(receiver, i)) != NULL && fcDictHas(&x->classes, ext) ? svMethodOfCall(x, ext, name, call) : NULL;
                if (m && (i == 0 || m->extension)) return svTypeOfMemberIn(x, receiver, m, call, depth);
            }
            return svUnknown;
        }
        case TK_LAMBDA: return svUnknown;
        default: return svUnknown;
    }
}

/* what `container[i]` is */
static SvType svElementType(SvIndex* x, SvType container, int depth) {
    switch (container.kind) {
        case TK_ARRAY: return container.of ? *container.of : svFromTypeName(x, container.name, false, NULL);
        case TK_PRIMITIVE: if (container.name && strcmp(container.name, "string") == 0) return svT(TK_PRIMITIVE, "char"); return svUnknown;
        case TK_INSTANCE: {
            SvMember* m = svFindMember(x, container.name, "operator[]", 2);
            FcList* args = svArgsAs(x, container, "Dictionary", 0);
            if (args && args->count == 2) return *(const SvType*)args->items[1];
            return m ? svTypeOfMemberIn(x, container, m, NULL, depth) : svUnknown;
        }
        default: return svUnknown;
    }
}
/* what a `foreach` over it gives */
static SvType svIteratedType(SvIndex* x, SvType container, int depth) {
    FcList* args;
    if (container.kind == TK_ARRAY || container.kind == TK_PRIMITIVE) return svElementType(x, container, depth);
    if (container.kind != TK_INSTANCE) return svUnknown;
    args = svArgsAs(x, container, "IEnumerable", 0);
    if (!args) args = svArgsAs(x, container, "IEnumerator", 0);
    return args && args->count > 0 ? *(const SvType*)args->items[args->count - 1] : svUnknown;
}

/* ---- expressions ---- */
/* the end (exclusive) of the type that begins at the token i, -1: none begins there */
static int svTypeEnd(SvIndex* x, int i, int limit) {
    int j = i;
    while (j + 1 < limit && !SVT(x, j + 1)->newlineBefore && (SVTY(x, j + 1) == TT_Identifier || svIsTypeKeyword(SVTY(x, j + 1))) && !svLex(x, j + 1, "lambda")
           && (SVTY(x, j) == TT_Undefined || (SVTY(x, j) == TT_Identifier && (svLex(x, j, "defined") || svLex(x, j, "frozen") || svLex(x, j, "generic") || svLex(x, j, "ref"))))) j++;
    if (j >= limit) return -1;
    if (svIsTypeKeyword(SVTY(x, j)) || SVTY(x, j) == TT_Undefined) j++;
    else if (SVTY(x, j) == TT_Identifier) {
        j++;
        while (j + 1 < limit && SVTY(x, j) == TT_Dot && SVTY(x, j + 1) == TT_Identifier) j += 2;
    } else return -1;
    if (j < limit && SVTY(x, j) == TT_Lt) { int after = svSkipAngleBrackets(x, j); if (after == j + 1) return -1; j = after; }
    for (;;) {
        if (j + 1 < limit && SVTY(x, j) == TT_LBracket && SVTY(x, j + 1) == TT_RBracket) { j += 2; continue; }
        if (j + 2 < limit && SVTY(x, j) == TT_LBracket && SVTY(x, j + 1) == TT_IntLiteral && SVTY(x, j + 2) == TT_RBracket && svIsTypeKeyword(SVTY(x, j - 1))) { j += 3; continue; }
        if (j + 1 < limit && SVTY(x, j) == TT_Colon && svIsTypeKeyword(SVTY(x, i)) && SVTY(x, j + 1) == TT_Identifier) { j = svSkipUnit(x, j + 1, limit); continue; }
        if (j < limit && SVTY(x, j) == TT_Identifier && svLex(x, j, "lambda") && !SVT(x, j)->newlineBefore) {
            j++;
            if (j + 1 < limit && SVTY(x, j) == TT_Identifier && SVTY(x, j + 1) == TT_Lt) j++;
            if (j < limit && SVTY(x, j) == TT_Lt) j = svSkipAngleBrackets(x, j);
            continue;
        }
        break;
    }
    return j;
}
static SvType svTypeAtTokens(SvIndex* x, int from, int to) { return svTypeOfText(x, svTypeTextOf(x, from, to), svContextAt(x, svTokenOffset(x, from)), NULL); }

/* `<` at k opens type arguments (`new Box<Dog>()`, `Parse<int>(s)`): the token behind the `>`; -1: a comparison */
static int svTypeArgsEnd(SvIndex* x, int k, int limit) {
    int after, q;
    FcTokenType t;
    if (k < 1 || SVTY(x, k) != TT_Lt || SVTY(x, k - 1) != TT_Identifier) return -1;
    after = svSkipAngleBrackets(x, k);
    if (after == k + 1 || after > limit) return -1;
    for (q = k + 1; q < after - 1; q++) { t = SVTY(x, q); if (t == TT_And || t == TT_Or || t == TT_StringLiteral || t == TT_Assign || t == TT_Semicolon) return -1; }
    if (after == limit) return after;
    t = SVTY(x, after);
    return t == TT_LParen || t == TT_LBracket || t == TT_Dot || t == TT_RParen || t == TT_Comma ? after : -1;
}

static SvType svLambdaType(SvIndex* x, int arrow, int e, int depth) {
    SvType l = svT(TK_LAMBDA, NULL), body = svUnknown;
    int start, i;
    FcList* ps = svLambdaParamsBefore(x, arrow, &start);
    if (arrow + 1 <= e) {
        if (SVTY(x, arrow + 1) == TT_LBrace) {
            SvMember m;
            memset(&m, 0, sizeof m);
            m.bodyStart = arrow + 1; m.bodyEnd = svMatchBrace(x, arrow + 1);
            body = svInferReturnType(x, &m, depth + 1);
        } else body = svEval(x, arrow + 1, e, depth + 1);
    }
    l.of = svBox(x, body);
    if (ps) {
        l.args = fcListNew(x->lang->tmp);
        for (i = 0; i < ps->count; i++) fcListAdd(x->lang->tmp, l.args, svBox(x, svFromTypeName(x, ((SvParam*)ps->items[i])->full, false, svContextAt(x, svTokenOffset(x, arrow)))));
    }
    return l;
}

static bool svIsNumber(SvType t) { return t.kind == TK_PRIMITIVE && t.name && (strcmp(t.name, "int") == 0 || strcmp(t.name, "float") == 0 || strcmp(t.name, "byte") == 0 || strcmp(t.name, "word") == 0); }
static SvType svBoolType(void) { return svT(TK_PRIMITIVE, "bool"); }

/* a value and what follows it: `a.b(...).c[...]!T`; *next: the token behind it */
static SvType svEvalPostfix(SvIndex* x, int s, int e, int depth, int* next) {
    SvType cur = svUnknown;
    int i = s, offset = svTokenOffset(x, s), close, after;
    SvCall call;
    *next = s;
    if (s > e || depth > SV_MAX_DEPTH) return svUnknown;
    switch (SVTY(x, s)) {
        case TT_StringLiteral: case TT_InterpolatedStringLiteral: cur = svT(TK_PRIMITIVE, "string"); i = s + 1; break;
        case TT_IntLiteral: cur = svT(TK_PRIMITIVE, "int"); i = s + 1; break;
        case TT_FloatLiteral: cur = svT(TK_PRIMITIVE, "float"); i = s + 1; break;
        case TT_CharLiteral: cur = svT(TK_PRIMITIVE, "char"); i = s + 1; break;
        case TT_True: case TT_False: cur = svBoolType(); i = s + 1; break;
        case TT_LParen:
            close = svMatchForward(x, s, TT_LParen, TT_RParen);
            if (close < 0 || close > e) return svUnknown;
            cur = svEval(x, s + 1, close - 1, depth + 1);
            i = close + 1;
            break;
        case TT_LBracket: {
            SvCall list;
            int es, ee, n;
            close = svMatchForward(x, s, TT_LBracket, TT_RBracket);
            if (close < 0 || close > e) return svUnknown;
            list.paren = s; list.close = close; list.typeArgs = NULL;
            for (n = 0; n < 8 && cur.kind == TK_UNKNOWN && (es = svCallArg(x, &list, n, &ee)) >= 0; n++) cur = svEval(x, es, ee, depth + 1);
            cur = svArrayOf(x, cur);
            i = close + 1;
            break;
        }
        case TT_New:
            after = svTypeEnd(x, s + 1, e + 1);
            if (after < 0) return svUnknown;
            /* (`new int[8]`: the brackets are the length) */
            if (after > s + 4 && SVTY(x, after - 1) == TT_RBracket && SVTY(x, after - 2) == TT_IntLiteral && !(after <= e && SVTY(x, after) == TT_LBracket)) after -= 3;
            cur = svTypeAtTokens(x, s + 1, after);
            i = after;
            if (i <= e && SVTY(x, i) == TT_LBracket) {
                close = svMatchForward(x, i, TT_LBracket, TT_RBracket);
                if (close < 0 || close > e) return svUnknown;
                cur = svArrayOf(x, cur);
                i = close + 1;
            } else if (i <= e && SVTY(x, i) == TT_LParen) {
                close = svMatchForward(x, i, TT_LParen, TT_RParen);
                if (close < 0 || close > e) return svUnknown;
                i = close + 1;
            }
            break;
        case TT_This: {
            const char* cls = svEnclosingClassAt(x, offset);
            SvClass* info = svClassGet(x, cls);
            cur = cls ? svT(TK_INSTANCE, cls) : svUnknown;
            cur.viaThis = cls != NULL;
            (void)info;
            i = s + 1;
            break;
        }
        case TT_Base: {
            SvClass* info = svClassGet(x, svEnclosingClassAt(x, offset));
            int b;
            for (b = 0; info && b < info->baseTexts->count && cur.kind == TK_UNKNOWN; b++) {
                SvType base = svTypeOfText(x, (const char*)info->baseTexts->items[b], info->context, NULL);
                SvClass* k = base.kind == TK_INSTANCE ? svClassGet(x, base.name) : NULL;
                if (k && !k->isInterface) { cur = base; cur.viaThis = true; }
            }
            i = s + 1;
            break;
        }
        case TT_KwInt: case TT_KwFloat: case TT_KwWord:   /* (`int.Parse`) */
            cur = svResolveName(x, SVT(x, s)->lexeme, offset, depth + 1);
            i = s + 1;
            break;
        case TT_Identifier: {
            const char* name = SVT(x, s)->lexeme;
            after = s + 1;
            call.typeArgs = NULL;
            if (after <= e && SVTY(x, after) == TT_Lt && (after = svTypeArgsEnd(x, s + 1, e + 1)) < 0) after = s + 1;
            if (after > s + 1) call.typeArgs = svTypeTextOf(x, s + 1, after);
            if (after <= e && SVTY(x, after) == TT_LParen && !SVT(x, after)->newlineBefore) {
                const char* cls = svEnclosingClassAt(x, offset);
                close = svMatchForward(x, after, TT_LParen, TT_RParen);
                if (close < 0 || close > e) return svUnknown;
                call.paren = after; call.close = close;
                if (cls && svFindMember(x, cls, name, 0)) cur = svMemberType(x, svT(TK_INSTANCE, cls), name, &call, depth + 1);
                else {
                    SvType held = svResolveName(x, name, offset, depth + 1);
                    cur = held.kind == TK_LAMBDA && held.of ? *held.of : svUnknown;
                }
                i = close + 1;
            } else {
                cur = svResolveName(x, name, offset, depth + 1);
                if (call.typeArgs && cur.kind == TK_STATIC) {   /* (`Box<int>.Size`) */
                    SvTypeText r;
                    r.x = x; r.p = call.typeArgs + 1; r.context = svContextAt(x, offset); r.sub = NULL; r.depth = 0;
                    cur.args = svReadTypeArgs(&r);
                }
                i = after;
            }
            break;
        }
        default: return svUnknown;
    }
    while (i <= e) {
        FcTokenType t = SVTY(x, i);
        if ((t == TT_Dot || t == TT_QuestionDot || t == TT_QuestionQuestionDot) && i + 1 <= e && SVTY(x, i + 1) != TT_Eof && SVT(x, i + 1)->lexeme[0] && svTextWordChar(SVT(x, i + 1)->lexeme[0])) {
            const char* name = SVT(x, i + 1)->lexeme;
            after = i + 2;
            call.typeArgs = NULL;
            if (after <= e && SVTY(x, after) == TT_Lt) { int a = svTypeArgsEnd(x, after, e + 1); if (a > 0) { call.typeArgs = svTypeTextOf(x, after, a); after = a; } }
            if (after <= e && SVTY(x, after) == TT_LParen && !SVT(x, after)->newlineBefore) {
                close = svMatchForward(x, after, TT_LParen, TT_RParen);
                if (close < 0 || close > e) return svUnknown;
                call.paren = after; call.close = close;
                cur = svMemberType(x, cur, name, &call, depth + 1);
                i = close + 1;
            } else { cur = svMemberType(x, cur, name, NULL, depth + 1); i = after; }
            continue;
        }
        if (t == TT_LBracket && !SVT(x, i)->newlineBefore) {
            close = svMatchForward(x, i, TT_LBracket, TT_RBracket);
            if (close < 0 || close > e) return svUnknown;
            cur = svElementType(x, cur, depth + 1);
            i = close + 1;
            continue;
        }
        if (t == TT_LParen && !SVT(x, i)->newlineBefore) {
            close = svMatchForward(x, i, TT_LParen, TT_RParen);
            if (close < 0 || close > e) return svUnknown;
            cur = cur.kind == TK_LAMBDA && cur.of ? *cur.of : svUnknown;
            i = close + 1;
            continue;
        }
        if ((t == TT_Bang || t == TT_Dollar) && i + 1 <= e) {
            after = svTypeEnd(x, i + 1, e + 1);
            if (after < 0) break;
            cur = svTypeAtTokens(x, i + 1, after);
            i = after;
            continue;
        }
        if (t == TT_PlusPlus || t == TT_MinusMinus) { i++; continue; }
        break;
    }
    *next = i;
    return cur;
}

/* `catch expr`, `catch IOException expr` (SPEC 7.7): the place of expr. `at`: the token behind the `catch` */
static int svCatchValue(SvIndex* x, int at, int endIdx) {
    int last = at;
    FcTokenType next;
    if (SVTY(x, at) != TT_Identifier) return at;
    while (last + 2 <= endIdx && SVTY(x, last + 1) == TT_Dot && SVTY(x, last + 2) == TT_Identifier) last += 2;
    next = last < endIdx ? SVTY(x, last + 1) : TT_Eof;
    if (next == TT_Identifier || next == TT_New || next == TT_This || next == TT_Base || next == TT_Catch || next == TT_Take || next == TT_Copy || next == TT_Flat || next == TT_IntLiteral
        || next == TT_FloatLiteral || next == TT_StringLiteral || next == TT_InterpolatedStringLiteral || next == TT_CharLiteral || next == TT_True || next == TT_False
        || ((next == TT_LParen || next == TT_LBracket) && svDerivesFrom(x, SVT(x, last)->lexeme, "Exception"))) return last + 1;
    return at;
}

/* how tightly the operator at k binds, 0: none (the lower, the later) */
static int svOperatorLevel(SvIndex* x, int k) {
    switch (SVTY(x, k)) {
        case TT_Assign: case TT_PlusAssign: case TT_MinusAssign: case TT_StarAssign: case TT_SlashAssign: return 1;
        case TT_With: return 2;
        case TT_Question: return 3;
        case TT_QuestionQuestion: return 4;
        case TT_Or: return 5;
        case TT_And: return 6;
        case TT_Pipe: return 7;
        case TT_Amp: return 8;
        case TT_Eq: case TT_NotEq: return 9;
        case TT_Lt: case TT_Gt: case TT_LtEq: case TT_GtEq: case TT_In: return 10;
        case TT_Identifier: return svLex(x, k, "is") ? 10 : 0;
        case TT_DotDot: return 11;
        case TT_Plus: case TT_Minus: return 12;
        case TT_Star: case TT_Slash: case TT_Percent: case TT_Hash: return 13;
        case TT_Caret: return 14;
        default: return 0;
    }
}
static bool svEndsValue(FcTokenType t) {
    return t == TT_Identifier || t == TT_RParen || t == TT_RBracket || t == TT_RBrace || t == TT_This || t == TT_Undefined || t == TT_True || t == TT_False || t == TT_IntLiteral
        || t == TT_FloatLiteral || t == TT_CharLiteral || t == TT_StringLiteral || t == TT_InterpolatedStringLiteral || t == TT_Gt || svIsTypeKeyword(t);
}

static SvType svEval(SvIndex* x, int s, int e, int depth) {
    int k, level = 0, op = -1, best = 99, next, arrow = -1;
    SvType left, right;
    if (depth > SV_MAX_DEPTH || s < 0 || s > e || e >= x->ntok) return svUnknown;
    switch (SVTY(x, s)) {
        case TT_Flat: case TT_Copy: case TT_Take: case TT_Identifier: {
            bool map = SVTY(x, s) == TT_Identifier && svLex(x, s, "map"), copy = SVTY(x, s) == TT_Flat || SVTY(x, s) == TT_Copy;
            if ((map || copy) && s + 2 <= e && (SVTY(x, s + 1) == TT_Bang || SVTY(x, s + 1) == TT_Dollar)) {   /* (`copy!List<Dog> x`, `map!Dto x`) */
                int after = svTypeEnd(x, s + 2, e + 1);
                if (after > 0 && (after <= e || !map)) return svTypeAtTokens(x, s + 2, after);
            }
            if (SVTY(x, s) != TT_Identifier) return s < e ? svEval(x, s + 1, e, depth + 1) : svUnknown;
            if (s < e && (svLex(x, s, "await") || svLex(x, s, "trust")) && !SVT(x, s + 1)->newlineBefore && SVTY(x, s + 1) != TT_Dot && SVTY(x, s + 1) != TT_LParen) return svEval(x, s + 1, e, depth + 1);
            break;
        }
        case TT_Catch: {
            int at = svCatchValue(x, s + 1, e);
            return svEval(x, at, e, depth + 1);
        }
        case TT_Try: if (s < e && (svLex(x, s + 1, "delete") || SVTY(x, s + 1) == TT_Take)) return svBoolType(); break;   /* (whether it went) */
        default: break;
    }
    for (k = s; k <= e; k++) {
        FcTokenType t = SVTY(x, k);
        int l;
        if (t == TT_LParen || t == TT_LBracket || t == TT_LBrace) { level++; continue; }
        if (t == TT_RParen || t == TT_RBracket || t == TT_RBrace) { level--; continue; }
        if (level != 0) continue;
        if (t == TT_Arrow) { arrow = k; break; }
        if (t == TT_Lt && (next = svTypeArgsEnd(x, k, e + 1)) > 0) { k = next - 1; continue; }
        if (t == TT_New || ((t == TT_Bang || t == TT_Dollar) && k > s && svEndsValue(SVTY(x, k - 1)))) { next = svTypeEnd(x, k + 1, e + 1); if (next > k + 1) k = next - 1; continue; }
        l = svOperatorLevel(x, k);
        if (l == 0 || k == s || !svEndsValue(SVTY(x, k - 1))) continue;
        if (l < best || (l == best && l >= 5)) { best = l; op = k; }
    }
    if (arrow >= 0) return svLambdaType(x, arrow, e, depth);
    if (op < 0) {
        if (SVTY(x, s) == TT_Bang) return svBoolType();
        if (SVTY(x, s) == TT_Minus || SVTY(x, s) == TT_Tilde || SVTY(x, s) == TT_PlusPlus || SVTY(x, s) == TT_MinusMinus) return svEval(x, s + 1, e, depth + 1);
        left = svEvalPostfix(x, s, e, depth, &next);
        return next == e + 1 ? left : svUnknown;
    }
    switch (best) {
        case 1: return svEval(x, op + 1, e, depth + 1);
        case 2: return svEval(x, s, op - 1, depth + 1);
        case 3: {
            int colon = -1, q = 0;
            for (k = op + 1, level = 0; k <= e; k++) {
                FcTokenType t = SVTY(x, k);
                if (t == TT_LParen || t == TT_LBracket || t == TT_LBrace) level++;
                else if (t == TT_RParen || t == TT_RBracket || t == TT_RBrace) level--;
                else if (level == 0 && t == TT_Question) q++;
                else if (level == 0 && t == TT_Colon) { if (q == 0) { colon = k; break; } q--; }
            }
            if (colon < 0) return svUnknown;
            left = svEval(x, op + 1, colon - 1, depth + 1);
            right = svEval(x, colon + 1, e, depth + 1);
            if (left.kind == TK_UNKNOWN) return right;
            if (left.kind == TK_INSTANCE && right.kind == TK_INSTANCE && left.name != right.name && svDerivesFrom(x, left.name, right.name)) return right;   /* (the base of the two) */
            return left;
        }
        case 4:
            left = svEval(x, s, op - 1, depth + 1);
            return left.kind != TK_UNKNOWN ? left : svEval(x, op + 1, e, depth + 1);
        case 5: case 6: case 9: case 10: return svBoolType();
        case 11: return svUnknown;
        default: {
            const char* name = NULL;
            left = svEval(x, s, op - 1, depth + 1);
            if (left.kind == TK_INSTANCE) {
                SvMember* m;
                name = fcFmt(x->lang->tmp, "operator%s", SVT(x, op)->lexeme);
                m = svFindMember(x, left.name, name, 0);
                if (m) return svTypeOfMemberIn(x, left, m, NULL, depth + 1);
            }
            right = svEval(x, op + 1, e, depth + 1);
            if (SVTY(x, op) == TT_Plus && ((left.kind == TK_PRIMITIVE && left.name && strcmp(left.name, "string") == 0) || (right.kind == TK_PRIMITIVE && right.name && strcmp(right.name, "string") == 0))) return svT(TK_PRIMITIVE, "string");
            if (right.kind == TK_INSTANCE) return right;
            if (svIsNumber(left) && svIsNumber(right) && strcmp(right.name, "float") == 0) return right;
            return svIsNumber(left) ? left : svUnknown;
        }
    }
}
static SvType svEvalExprRange(SvIndex* x, int startIdx, int endIdx, int depth, bool keepViaThis) {
    SvType t = svEval(x, startIdx, endIdx, depth);
    if (t.viaThis && !keepViaThis) t.viaThis = false;
    return t;
}

/* where the value that ends at the token `endIdx` begins: `a.b(...)[i]` -> `a`, `(x!Dog)` -> `(`, `new Box<int>()` -> `new` */
static int svFirstTokenOfChainEndingAt(SvIndex* x, int endIdx) {
    int j = endIdx;
    while (j >= 0) {
        FcTokenType t = SVTY(x, j);
        if (t == TT_RParen || t == TT_RBracket || t == TT_Gt) {
            FcTokenType before;
            int open = t == TT_RParen ? svMatchBackward(x, j, TT_LParen, TT_RParen) : t == TT_RBracket ? svMatchBackward(x, j, TT_LBracket, TT_RBracket) : svMatchBackward(x, j, TT_Lt, TT_Gt);
            if (open <= 0) return open == 0 ? 0 : endIdx;
            before = SVTY(x, open - 1);
            if (t == TT_Gt) { if (before != TT_Identifier) return endIdx; j = open - 1; continue; }
            if (!SVT(x, open)->newlineBefore && (before == TT_Identifier || before == TT_RParen || before == TT_RBracket || before == TT_This || before == TT_Base || before == TT_Gt || svIsTypeKeyword(before))
                && !(before == TT_Identifier && t == TT_RBracket && (svLex(x, open - 1, "in") || svLex(x, open - 1, "is")))) { j = open - 1; continue; }
            return open;
        }
        if (j > 0 && (SVTY(x, j - 1) == TT_Dot || SVTY(x, j - 1) == TT_QuestionDot || SVTY(x, j - 1) == TT_QuestionQuestionDot)) { if (j < 2) return j; j -= 2; continue; }
        if (j > 0 && SVTY(x, j - 1) == TT_New) return j - 1;
        return j;
    }
    return endIdx;
}

static SvType svInferReturnType(SvIndex* x, SvMember* m, int depth) {
    int k;
    if (depth > SV_MAX_DEPTH || m->bodyStart < 0) return svUnknown;
    for (k = m->bodyStart + 1; k < m->bodyEnd; k++) {
        int start, end;
        SvType t;
        if (SVTY(x, k) == TT_LBrace && SVTY(x, k - 1) == TT_Arrow) { k = svMatchBrace(x, k); continue; }   /* (the `return`s of a lambda inside are its own) */
        if (SVTY(x, k) != TT_Return) continue;
        start = k + 1;
        if (start >= m->bodyEnd || SVT(x, start)->newlineBefore) continue;
        end = svExpressionEnd(x, start, m->bodyEnd);
        t = svEvalExprRange(x, start, end - 1, depth + 1, false);
        if (t.kind != TK_UNKNOWN) return t;
    }
    return svUnknown;
}

static SvType svInferFieldType(SvIndex* x, SvMember* field, int depth) {
    SvClass* owner;
    int r, k;
    if (depth > SV_MAX_DEPTH || !(owner = svClassGet(x, field->owner))) return svUnknown;
    for (r = 0; r < owner->bodyRanges->count; r++) {
        SvRange* rg = (SvRange*)owner->bodyRanges->items[r];
        for (k = rg->start + 1; k + 3 < rg->end; k++) {
            int vs, ve;
            SvType t;
            if (SVTY(x, k) != TT_This || SVTY(x, k + 1) != TT_Dot || SVTY(x, k + 2) != TT_Identifier || !svLex(x, k + 2, field->name) || SVTY(x, k + 3) != TT_Assign) continue;
            vs = k + 4;
            ve = svExpressionEnd(x, vs, rg->end);
            t = svEvalExprRange(x, vs, ve - 1, depth + 1, false);
            if (t.kind != TK_UNKNOWN) return t;
        }
    }
    return svUnknown;
}

/* ---- lambda parameters ---- */
typedef struct SvLambdaParam { const char* name; SvType type; const char* typeName; bool isTree; const char* target; const char* method; } SvLambdaParam;

/* `\blambda\s+expression\b` */
static bool svIsTreeTarget(const char* s) {
    const char* p;
    for (p = s; (p = strstr(p, "lambda")) != NULL; p += 6) {
        const char* q = p + 6;
        bool before = p == s || !(isalnum((unsigned char)p[-1]) || p[-1] == '_');
        if (!before || !(*q == ' ' || *q == '\t' || *q == '\n' || *q == '\r')) continue;
        while (*q == ' ' || *q == '\t' || *q == '\n' || *q == '\r') q++;
        if (strncmp(q, "expression", 10) == 0 && !(isalnum((unsigned char)q[10]) || q[10] == '_')) return true;
    }
    return false;
}

/* the lambda parameter type of the method (or constructor) `name` of `cls` at `argIndex` for a lambda with `params` parameters; NULL: none takes a lambda there */
static void svAddOverloads(SvIndex* x, const char* cls, const char* name, bool onlyExtensions, FcList* out, int depth);
static SvMember* svLambdaMethod(SvIndex* x, const char* cls, const char* name, bool isNew, int argIndex, int params, int args) {
    FcList* all = fcListNew(x->lang->tmp);
    SvMember* best = NULL;
    int i, bestFit = -1;
    svAddOverloads(x, cls, isNew ? NULL : name, false, all, 0);
    for (i = 0; i < all->count; i++) {
        SvMember* m = (SvMember*)all->items[i];
        const char* text;
        SvType t;
        int fit;
        if (m->paramFulls->count <= argIndex || !(text = (const char*)m->paramFulls->items[argIndex]) || !strstr(text, "lambda")) continue;
        t = svTypeOfText(x, text, NULL, NULL);
        fit = (t.args ? t.args->count : 0) == params ? 2 : 0;
        if (m->paramCount == args) fit++;
        if (fit > bestFit) { bestFit = fit; best = m; }
    }
    return best;
}

static SvLambdaParam* svDescribeLambdaParam(SvIndex* x, const char* name, int index, const char* writtenType, int nparams, int lambdaStart, int offset, int depth) {
    FcCtx* t = x->lang->tmp;
    FcList* context = svContextAt(x, offset);
    int argIndex = 0, level = 0, open = -1, k;
    SvMember* method = NULL;
    SvType receiver = svUnknown, want = svUnknown, type = svUnknown;
    const char* target = NULL;
    SvLambdaParam* r;
    if (writtenType) type = svTypeOfText(x, writtenType, context, NULL);
    for (k = lambdaStart - 1; k >= 0; k--) {
        FcTokenType ty = SVTY(x, k);
        if (ty == TT_RParen || ty == TT_RBracket || ty == TT_RBrace) level++;
        else if (ty == TT_LParen || ty == TT_LBracket) { if (level == 0) { open = ty == TT_LParen ? k : -1; break; } level--; }
        else if (ty == TT_LBrace) { if (level == 0) break; level--; }
        else if (ty == TT_Comma && level == 0) argIndex++;
        else if (ty == TT_Gt && level == 0) { int lt = svMatchBackward(x, k, TT_Lt, TT_Gt); if (lt > 0 && svTypeArgsEnd(x, lt, x->ntok) == k + 1) k = lt; }
        else if (ty == TT_Semicolon && level == 0) break;
        else if (ty == TT_Assign && level == 0 && argIndex == 0 && k == lambdaStart - 1 && k > 0) {   /* (`int lambda<Dog> f = d => `, `button.Click = e => `) */
            int s = svFirstTokenOfChainEndingAt(x, k - 1);
            want = svEval(x, s, k - 1, depth + 1);
            break;
        }
        else if (level == 0 && ty == TT_Return) break;
    }
    if (open > 0) {
        int callee = open - 1, args = 1, q, lv = 0;
        const char* typeArgs = NULL;
        bool isNew;
        for (q = open + 1; q < x->ntok && lv >= 0; q++) {
            FcTokenType ty = SVTY(x, q);
            if (ty == TT_LParen || ty == TT_LBracket || ty == TT_LBrace) lv++;
            else if (ty == TT_RParen || ty == TT_RBracket || ty == TT_RBrace) lv--;
            else if (ty == TT_Comma && lv == 0) args++;
            else if (ty == TT_Lt) { int after = svTypeArgsEnd(x, q, x->ntok); if (after > 0) q = after - 1; }
        }
        if (SVTY(x, callee) == TT_Gt) { int lt = svMatchBackward(x, callee, TT_Lt, TT_Gt); if (lt > 0) { typeArgs = svTypeTextOf(x, lt, callee + 1); callee = lt - 1; } }
        if (callee >= 0 && SVTY(x, callee) == TT_Identifier) {
            const char* methodName = SVT(x, callee)->lexeme;
            int chain = svFirstTokenOfChainEndingAt(x, callee);
            const char* own;
            isNew = SVTY(x, chain) == TT_New && svTypeEnd(x, chain + 1, x->ntok) >= callee + 1 && svTypeEnd(x, chain + 1, x->ntok) <= open;
            if (isNew) receiver = svTypeAtTokens(x, chain + 1, open);
            else if (callee >= 2 && (SVTY(x, callee - 1) == TT_Dot || SVTY(x, callee - 1) == TT_QuestionDot)) receiver = svEval(x, chain, callee - 2, depth + 1);
            else if ((own = svEnclosingClassAt(x, offset)) != NULL) receiver = svT(TK_INSTANCE, own);
            for (q = 0; q < 2 && !method; q++) {
                const char* cls = receiver.kind == TK_INSTANCE || receiver.kind == TK_STATIC ? (q == 0 ? receiver.name : NULL) : svExtensionClassAt(receiver, q);
                if (cls && fcDictHas(&x->classes, cls)) method = svLambdaMethod(x, cls, methodName, isNew, argIndex, nparams, args);
            }
            if (method) {
                SvClass* owner = svClassGet(x, method->owner);
                SvSub sub = svSubOf(x, receiver, method);
                target = (const char*)method->paramFulls->items[argIndex];
                if (method->typeParams && method->typeParams->count > 0) {   /* (what the other arguments or `<A>` say about the type parameters of the method) */
                    FcDict found;
                    SvSub all = sub;
                    SvCall call;
                    int e, a;
                    fcDictInit(t, &found, FC_KEY_STR);
                    all.names = sub.names ? fcListCopy(t, sub.names) : fcListNew(t);
                    all.types = sub.types ? fcListCopy(t, sub.types) : fcListNew(t);
                    while (all.types->count < all.names->count) fcListAdd(t, all.types, svBox(x, svUnknown));
                    all.types->count = all.names->count;
                    call.paren = open; call.close = svMatchForward(x, open, TT_LParen, TT_RParen); call.typeArgs = typeArgs;
                    if (call.close < 0) call.close = lambdaStart;
                    if (typeArgs) {
                        SvTypeText tt;
                        FcList* written;
                        tt.x = x; tt.p = typeArgs + 1; tt.context = context; tt.sub = NULL; tt.depth = 0;
                        written = svReadTypeArgs(&tt);
                        for (a = 0; a < written->count && a < method->typeParams->count; a++) fcDictPut(&found, method->typeParams->items[a], written->items[a]);
                    }
                    all.open = method->typeParams;
                    for (a = 0; a < argIndex; a++) {
                        int s = svCallArg(x, &call, a, &e);
                        if (s >= 0 && method->paramFulls->items[a]) svUnify(x, svTypeOfText(x, (const char*)method->paramFulls->items[a], owner ? owner->context : NULL, &all), svEval(x, s, e, depth + 1), &found, 0);
                    }
                    all.open = NULL;
                    for (a = 0; a < method->typeParams->count; a++) {
                        void* f = fcDictGet(&found, method->typeParams->items[a]);
                        fcListAdd(t, all.names, method->typeParams->items[a]);
                        fcListAdd(t, all.types, f ? f : svBox(x, svUnknown));
                    }
                    sub = all;
                }
                want = svTypeOfText(x, target, owner ? owner->context : NULL, &sub);
            } else if (!isNew && callee == chain) {   /* (a lambda in a variable) */
                SvType held = svResolveName(x, methodName, offset, depth + 1);
                if (held.kind == TK_LAMBDA && held.args && argIndex < held.args->count) want = *(const SvType*)held.args->items[argIndex];
            }
        }
    }
    if (type.kind == TK_UNKNOWN && want.kind == TK_LAMBDA && want.args && index < want.args->count) type = *(const SvType*)want.args->items[index];
    r = (SvLambdaParam*)fcAlloc(t, sizeof *r);
    r->name = name;
    r->type = type;
    r->typeName = writtenType ? writtenType : type.kind != TK_UNKNOWN ? svWrittenType(x, type) : NULL;
    r->isTree = target && svIsTreeTarget(target);
    r->target = target;
    r->method = method ? fcFmt(t, "%s.%s", method->owner, method->name) : NULL;
    return r;
}

/* whether the token k starts a statement on a line of its own: a name or a keyword behind the end of an expression - so a lambda with an expression body,
 * `g = x => x + 1`, ends with its line, also without a `;` */
static bool svIsNextStatement(SvIndex* x, int k) {
    FcTokenType t, p;
    if (k < 1 || k >= x->ntok || !SVT(x, k)->newlineBefore) return false;
    t = SVTY(x, k); p = SVTY(x, k - 1);
    if (t != TT_Identifier && t != TT_Var && t != TT_Undefined && t != TT_This && t != TT_If && t != TT_For && t != TT_Foreach && t != TT_While && t != TT_Return && t != TT_Throw && t != TT_Try && t != TT_Catch && !svIsTypeKeyword(t)) return false;
    if (t == TT_Identifier && (svLex(x, k, "is") || svLex(x, k, "of") || svLex(x, k, "from") || svLex(x, k, "under") || svLex(x, k, "where"))) return false;   /* (words inside an expression) */
    return p == TT_Identifier || p == TT_RParen || p == TT_RBracket || p == TT_This || p == TT_Undefined || p == TT_True || p == TT_False
        || p == TT_IntLiteral || p == TT_FloatLiteral || p == TT_CharLiteral || p == TT_StringLiteral || p == TT_InterpolatedStringLiteral;
}

static SvLambdaParam* svLambdaParameterAt(SvIndex* x, const char* name, int offset, int depth) {
    int j, level = 0;
    bool sibling = false;
    if (depth > SV_MAX_DEPTH) return NULL;
    for (j = svLastTokenBefore(x, offset); j >= 0; j--) {
        if (svIsNextStatement(x, j + 1)) return NULL;
        switch (SVTY(x, j)) {
            case TT_RParen: case TT_RBracket: level++; continue;
            case TT_LParen: case TT_LBracket: if (level > 0) level--; else sibling = false; continue;
            case TT_Semicolon: case TT_LBrace: case TT_RBrace: if (level == 0) return NULL; continue;
            case TT_Comma: if (level == 0) sibling = true; continue;
            case TT_Arrow:
                if (level == 0 && !sibling) {
                    int lambdaStart, at;
                    FcList* ps = svLambdaParamsBefore(x, j, &lambdaStart);
                    if (ps)
                        for (at = 0; at < ps->count; at++)
                            if (strcmp(((SvParam*)ps->items[at])->name, name) == 0)
                                return svDescribeLambdaParam(x, name, at, ((SvParam*)ps->items[at])->full, ps->count, lambdaStart, offset, depth);
                }
                continue;
            default: continue;
        }
    }
    return NULL;
}

static FcList* svEnclosingFunctionParams(SvIndex* x, int offset) {
    SvFunc* f = svEnclosingFunction(x, offset);
    return f ? f->params : fcListNew(x->lang->tmp);
}

static bool svIsInStaticMethod(SvIndex* x, int offset) {
    const char* cls = svEnclosingClassAt(x, offset);
    SvClass* info = svClassGet(x, cls);
    int at, i;
    if (!info) return false;
    at = svLastTokenBefore(x, offset);
    for (i = 0; i < info->members->count; i++) {
        SvMember* m = (SvMember*)info->members->items[i];
        if (m->source == x && m->kind == SM_METHOD && m->bodyStart >= 0 && at >= m->bodyStart && at <= m->bodyEnd) return m->isStatic;
    }
    return false;
}

/* ---- public entry points ---- */
static SvType svResolveReceiver(SvIndex* x, int dotOffset) {
    int dotIdx = svFindTokenIndex(x, dotOffset);
    if (dotIdx < 0) dotIdx = svFindTokenIndex(x, dotOffset - 1);   /* (`a?.b`: the token begins with the `?`) */
    if (dotIdx <= 0 || (SVTY(x, dotIdx) != TT_Dot && SVTY(x, dotIdx) != TT_QuestionDot && SVTY(x, dotIdx) != TT_QuestionQuestionDot)) return svUnknown;
    return svEvalExprRange(x, svFirstTokenOfChainEndingAt(x, dotIdx - 1), dotIdx - 1, 0, true);
}

/* `is of T p` at `k`: the token of the name `p` (`name`: only that one); -1: no pattern with a name there */
static int svPatternName(SvIndex* x, int k, const char* name) {
    int end;
    if (k + 3 >= x->ntok || SVTY(x, k) != TT_Identifier || !svLex(x, k, "is") || SVTY(x, k + 1) != TT_Identifier || !svLex(x, k + 1, "of")) return -1;
    end = svTypeEnd(x, k + 2, x->ntok);
    return end >= 0 && end < x->ntok && SVTY(x, end) == TT_Identifier && !SVT(x, end)->newlineBefore && (name == NULL || svLex(x, end, name)) ? end : -1;
}
static void svCollectDeclaredNames(SvIndex* x, int from, int until, int offset, FcList* result, bool topLevelOnly) {
    int n = x->ntok, k;
    for (k = from; k < n - 1; k++) {
        int skipped, bodyEnd;
        const FcToken* t;
        const char* declared = NULL;
        if (svTokenOffset(x, k) >= until) break;
        skipped = topLevelOnly && svScopeBodyEnd(x, k, &bodyEnd) ? bodyEnd + 1 : svSkipForeignBody(x, k, offset);
        if (skipped != k) { k = skipped - 1; continue; }
        t = SVT(x, k);
        if (t->type == TT_Var && SVTY(x, k + 1) == TT_Identifier) declared = SVT(x, k + 1)->lexeme;
        else if (t->type == TT_Foreach && k + 3 < n && SVTY(x, k + 1) == TT_LParen && SVTY(x, k + 2) == TT_Identifier && SVTY(x, k + 3) == TT_In) declared = SVT(x, k + 2)->lexeme;
        else if (svPatternName(x, k, NULL) >= 0) declared = SVT(x, svPatternName(x, k, NULL))->lexeme;
        else if ((t->type == TT_Identifier || svIsTypeKeyword(t->type)) && SVTY(x, k + 1) == TT_Identifier && (k == 0 || (SVTY(x, k - 1) != TT_Dot && SVTY(x, k - 1) != TT_New))
                 && !SVT(x, k + 1)->newlineBefore
                 && (svIsPrimitiveName(t->lexeme) || svResolveClassKey(x, t->lexeme, svContextAt(x, offset), true) || svResolveEnumKey(x, t->lexeme, svContextAt(x, offset))))
            declared = SVT(x, k + 1)->lexeme;
        if (declared && svTokenOffset(x, k + 1) < until && !fcListHasStr(result, declared)) fcListAdd(x->lang->tmp, result, (void*)declared);
    }
}

static FcList* svLocalVarsBeforeCursor(SvIndex* x, int offset) {
    FcList* result = fcListNew(x->lang->tmp);
    FcList* chain = svEnclosingFunctions(x, offset);
    int c2, p;
    for (c2 = 0; c2 + 1 < chain->count; c2++) {
        FcList* ps = ((SvFunc*)chain->items[c2])->params;
        for (p = 0; p < ps->count; p++) if (!fcListHasStr(result, ((SvParam*)ps->items[p])->name)) fcListAdd(x->lang->tmp, result, (void*)((SvParam*)ps->items[p])->name);
    }
    svCollectDeclaredNames(x, svScopeStart(chain), offset, offset, result, false);
    if (chain->count > 0) svCollectDeclaredNames(x, 0, INT32_MAX, offset, result, true);
    return result;
}

static bool svIsStatementStart(SvIndex* x, int k) {
    FcTokenType p;
    if (k == 0 || SVT(x, k)->newlineBefore) return true;
    p = SVTY(x, k - 1);
    return p == TT_Semicolon || p == TT_LBrace || p == TT_RBrace || p == TT_RParen || p == TT_Else;
}

/* the first token of the type in front of the declared name at `nameIdx` (`List<Dog> dogs`, `ui.Button b`, `int lambda<Dog> f`); -1: no declaration */
static int svTypeStartBefore(SvIndex* x, int nameIdx) {
    int s, best = -1, level = 0;
    if (nameIdx < 1 || SVT(x, nameIdx)->newlineBefore) return -1;
    for (s = nameIdx - 1; s >= 0 && s > nameIdx - 60; s--) {
        FcTokenType t = SVTY(x, s);
        if (t == TT_Gt) level++;
        else if (t == TT_Lt) { if (--level < 0) break; }
        else if (t == TT_Identifier) { if (svLex(x, s, "is") || svLex(x, s, "of") || svLex(x, s, "trust") || svLex(x, s, "await") || svLex(x, s, "probe")) break; }
        else if (!svIsTypeKeyword(t) && t != TT_Dot && t != TT_Comma && t != TT_LBracket && t != TT_RBracket && t != TT_Undefined && t != TT_IntLiteral && t != TT_Colon && t != TT_Slash && t != TT_Star && t != TT_Caret && t != TT_Minus) break;
        if (level == 0 && t == TT_Comma) break;
        if (level == 0 && svTypeEnd(x, s, nameIdx) == nameIdx) best = s;
        if (SVT(x, s)->newlineBefore) break;
    }
    if (best > 0 && (SVTY(x, best - 1) == TT_Dot || SVTY(x, best - 1) == TT_New || SVTY(x, best - 1) == TT_Bang || SVTY(x, best - 1) == TT_Dollar || (SVTY(x, best - 1) == TT_Identifier && !SVT(x, best)->newlineBefore))) return -1;
    return best;
}
/* `a..b` between the tokens: a range of ints */
static bool svRangeIn(SvIndex* x, int from, int to) {
    int level = 0, k;
    for (k = from; k < to; k++) {
        FcTokenType t = SVTY(x, k);
        if (t == TT_LParen || t == TT_LBracket) level++;
        else if (t == TT_RParen || t == TT_RBracket) level--;
        else if (t == TT_DotDot && level == 0) return true;
    }
    return false;
}
/* `name is of T` (`name is T`) where it holds at `offset`: further on in the same condition behind an `&&`, or in the block of the `if` */
static SvType svNarrowedAt(SvIndex* x, const char* name, int from, int offset) {
    SvType result = svUnknown;
    int last = svLastTokenBefore(x, offset), k;
    for (k = from; k + 2 <= last; k++) {
        int at, end, q, level = 0;
        bool holds = false;
        if (SVTY(x, k) != TT_Identifier || !svLex(x, k, name) || SVTY(x, k + 1) != TT_Identifier || !svLex(x, k + 1, "is") || (k > 0 && (SVTY(x, k - 1) == TT_Dot || SVTY(x, k - 1) == TT_Bang))) continue;
        at = k + 2;
        if (!(SVTY(x, at) == TT_Identifier && svLex(x, at, "of"))) continue;
        at++;
        end = svTypeEnd(x, at, x->ntok);
        if (end < 0) continue;
        for (q = end; q < x->ntok; q++) {
            FcTokenType t = SVTY(x, q);
            if (svTokenOffset(x, q) >= offset) { holds = true; break; }
            if (t == TT_Or || t == TT_Question || t == TT_Semicolon) break;
            if (t == TT_LParen) level++;
            else if (t == TT_RParen && --level < 0) {
                if (q + 1 < x->ntok && SVTY(x, q + 1) == TT_LBrace) holds = offset <= svTokenOffset(x, svMatchBrace(x, q + 1)); 
                else { int stop = svExpressionEnd(x, q + 1, x->ntok); holds = q + 1 < x->ntok && (stop >= x->ntok || offset <= svTokenOffset(x, stop)); }
                break;
            }
        }
        if (holds) result = svTypeAtTokens(x, at, end);
    }
    return result;
}
static SvType svScanDeclarations(SvIndex* x, const char* name, int from, int until, int offset, int depth, FcList* context, bool* found, SvType result, bool explicitType, bool topLevelOnly) {
    int n = x->ntok, k;
    for (k = from; k < n; k++) {
        int skipped, bodyEnd, loopVar;
        const FcToken* t;
        if (svTokenOffset(x, k) >= until) break;
        skipped = topLevelOnly && svScopeBodyEnd(x, k, &bodyEnd) ? bodyEnd + 1 : svSkipForeignBody(x, k, offset);
        if (skipped != k) { k = skipped - 1; continue; }
        t = SVT(x, k);
        if (t->type == TT_Var && k + 1 < n && SVTY(x, k + 1) == TT_Identifier && svLex(x, k + 1, name) && !(k >= 2 && SVTY(x, k - 1) == TT_LParen && SVTY(x, k - 2) == TT_Foreach)) {
            int statementEnd = svExpressionEnd(x, k + 1, n), q;
            *found = true;
            result = svUnknown;
            explicitType = false;
            for (q = k + 2; q < statementEnd; q++)
                if (SVTY(x, q) == TT_Assign) { result = svEvalExprRange(x, q + 1, svExpressionEnd(x, q + 1, n) - 1, depth + 1, false); break; }
            continue;
        }
        if (svPatternName(x, k, name) >= 0) {   /* `x is of Person p` */
            *found = true;
            result = svTypeAtTokens(x, k + 2, svTypeEnd(x, k + 2, n));
            explicitType = true;
            continue;
        }
        if (t->type == TT_Catch && k + 2 < n && SVTY(x, k + 1) == TT_LParen && SVTY(x, k + 2) == TT_Identifier && svLex(x, k + 2, name) && k + 3 < n && SVTY(x, k + 3) == TT_RParen) {
            *found = true;
            result = svFromTypeName(x, "Exception", false, NULL);
            explicitType = true;
            continue;
        }
        loopVar = t->type == TT_Foreach && k + 3 < n && SVTY(x, k + 1) == TT_LParen ? (SVTY(x, k + 2) == TT_Var ? k + 3 : k + 2) : -1;
        if (loopVar > 0 && loopVar + 1 < n && SVTY(x, loopVar) == TT_Identifier && svLex(x, loopVar, name) && SVTY(x, loopVar + 1) == TT_In) {
            int close = svMatchForward(x, k + 1, TT_LParen, TT_RParen);
            SvType iterable = close > loopVar + 2 && svRangeIn(x, loopVar + 2, close) ? svUnknown : close > loopVar + 2 ? svEvalExprRange(x, loopVar + 2, close - 1, depth + 1, false) : svUnknown;
            *found = true;
            explicitType = false;
            result = close > 0 && svRangeIn(x, loopVar + 2, close) ? svT(TK_PRIMITIVE, "int") : svIteratedType(x, iterable, depth + 1);
            continue;
        }
        if (k + 1 < n && SVTY(x, k + 1) == TT_Identifier && svLex(x, k + 1, name) && !SVT(x, k + 1)->newlineBefore) {
            int typeStart = svTypeStartBefore(x, k + 1);
            if (typeStart >= 0) {
                result = svTypeAtTokens(x, typeStart, k + 1);
                if (k + 3 < n && SVTY(x, k + 2) == TT_LBracket && SVTY(x, k + 3) == TT_RBracket) result = svArrayOf(x, result);
                else if (k + 4 < n && SVTY(x, k + 2) == TT_LBracket && !SVT(x, k + 2)->newlineBefore && svIsTypeKeyword(t->type)) result = svArrayOf(x, result);
                *found = true;
                explicitType = result.kind != TK_UNKNOWN;
                continue;
            }
        }
        if (!explicitType && t->type == TT_Identifier && svLex(x, k, name) && k + 1 < n && SVTY(x, k + 1) == TT_Assign && svIsStatementStart(x, k)) {
            SvType assigned = svEvalExprRange(x, k + 2, svExpressionEnd(x, k + 2, n) - 1, depth + 1, false);
            if (assigned.kind != TK_UNKNOWN) { *found = true; result = assigned; }
        }
    }
    return result;
}

static SvType svFindLocal(SvIndex* x, const char* name, int offset, int depth, bool* found) {
    SvType result = svUnknown;
    bool explicitType = false;
    SvLambdaParam* lp;
    FcList* context;
    FcList* chain;
    int f, p;
    *found = false;
    if ((lp = svLambdaParameterAt(x, name, offset, depth)) != NULL) { *found = true; return lp->type; }
    context = svContextAt(x, offset);
    chain = svEnclosingFunctions(x, offset);
    for (f = 0; f < chain->count; f++) {
        FcList* ps = ((SvFunc*)chain->items[f])->params;
        for (p = 0; p < ps->count; p++) {
            SvParam* prm = (SvParam*)ps->items[p];
            if (strcmp(prm->name, name) != 0) continue;
            *found = true;
            result = svFromTypeName(x, prm->full, false, context);
            explicitType = result.kind != TK_UNKNOWN;
            if (!prm->full && depth < SV_MAX_DEPTH) {   /* (`x => { ... }`: from where the lambda goes) */
                const SvFunc* fn = (const SvFunc*)chain->items[f];
                result = svDescribeLambdaParam(x, name, p, NULL, ps->count, fn->paramTok, svTokenOffset(x, fn->paramTok), depth + 1)->type;
                explicitType = result.kind != TK_UNKNOWN;
            }
        }
    }
    result = svScanDeclarations(x, name, svScopeStart(chain), offset, offset, depth, context, found, result, explicitType, false);
    { SvType narrowed = svNarrowedAt(x, name, svScopeStart(chain), offset); if (narrowed.kind != TK_UNKNOWN) { *found = true; return narrowed; } }
    return result;
}

static SvType svFindGlobal(SvIndex* x, const char* name, int offset, int depth, bool* found) {
    *found = false;
    if (svEnclosingFunctions(x, offset)->count == 0) return svUnknown;
    return svScanDeclarations(x, name, 0, INT32_MAX, offset, depth, x->usings, found, svUnknown, false, true);
}

/* "Color Color" (SPEC 4.1.1): a variable or member E of the class named E reaches the static members of the class as well (the compiler reads `E.I` as the
 * type when I is one of them) - the completion lists both, as after `this.` */
static SvType svColorColor(SvIndex* x, const char* name, SvType t) {
    const char* k;
    if (t.kind == TK_INSTANCE && t.name && (k = svDictKey(&x->classes, name)) != NULL && strcmp(k, t.name) == 0) t.viaThis = true;
    return t;
}
static SvType svResolveName(SvIndex* x, const char* name, int offset, int depth) {
    bool found;
    SvType local, global;
    const char* enclosing;
    const char* k;
    FcList* context;
    int i;
    if (depth > SV_MAX_DEPTH) return svUnknown;
    local = svFindLocal(x, name, offset, depth, &found);
    if (found) return svColorColor(x, name, local);
    enclosing = svEnclosingClassAt(x, offset);
    if (enclosing) {
        SvMember* m = svFindMember(x, enclosing, name, 1);
        if (m) return svColorColor(x, name, svTypeOfMember(x, m, depth));
    }
    global = svFindGlobal(x, name, offset, depth, &found);
    if (found) return global;
    context = svContextAt(x, offset);
    if ((k = svResolveClassKey(x, name, context, false)) != NULL) return svT(TK_STATIC, k);
    if ((k = svResolveEnumKey(x, name, context)) != NULL) return svT(TK_ENUM, k);
    if ((k = svDictKey(&x->namespaces, name)) != NULL) return svT(TK_NAMESPACE, k);
    for (i = 0; i < context->count; i++) if ((k = svDictKey(&x->namespaces, fcFmt(x->lang->tmp, "%s.%s", (const char*)context->items[i], name))) != NULL) return svT(TK_NAMESPACE, k);
    /* (`int.Parse`: the static methods of the number types are those of the prelude's class __int, SPEC 8.12) */
    if ((strcmp(name, "int") == 0 || strcmp(name, "float") == 0 || strcmp(name, "word") == 0) && (k = svDictKey(&x->classes, fcFmt(x->lang->tmp, "__%s", name))) != NULL) return svT(TK_STATIC, k);
    return svUnknown;
}

/* ---- the call around a place, the type a place wants ---- */
/* the methods `name` (constructors: NULL) of a class and its bases, every overload; an override stands for the method it overrides */
static void svAddOverloads(SvIndex* x, const char* cls, const char* name, bool onlyExtensions, FcList* out, int depth) {
    SvClass* k = svClassGet(x, cls);
    FcList* bases;
    int i, q, p;
    if (!k || depth > SV_MAX_DEPTH) return;
    for (i = 0; i < k->members->count; i++) {
        SvMember* m = (SvMember*)k->members->items[i];
        bool hidden = false;
        if (name ? m->kind != SM_METHOD || strcmp(m->name, name) != 0 : m->kind != SM_CONSTRUCTOR) continue;
        if (onlyExtensions && !m->extension) continue;
        for (q = 0; q < out->count && !hidden; q++) {
            SvMember* o = (SvMember*)out->items[q];
            hidden = o->owner != m->owner && o->paramFulls->count == m->paramFulls->count;
            for (p = 0; hidden && p < m->paramFulls->count; p++) {
                const char* a = (const char*)o->paramFulls->items[p];
                const char* b = (const char*)m->paramFulls->items[p];
                hidden = strcmp(a ? a : "", b ? b : "") == 0;
            }
        }
        if (!hidden) fcListAdd(x->lang->tmp, out, m);
    }
    if (!name) return;
    bases = svResolvedBases(x, k);
    for (i = 0; i < bases->count; i++) svAddOverloads(x, (const char*)bases->items[i], name, onlyExtensions, out, depth + 1);
}
/* the overloads of what stands before the `(` at the token `open`; *receiver: what it is called on; *typeArgs: `<A>` as written. An unknown callee: an empty list */
static FcList* svOverloadsAt(SvIndex* x, int open, SvType* receiver, const char** typeArgs, const char** name, bool* isNew) {
    FcCtx* t = x->lang->tmp;
    FcList* r = fcListNew(t);
    int callee = open - 1, chain, q, i;
    const char* own = svEnclosingClassAt(x, svTokenOffset(x, open));
    *receiver = svUnknown; *typeArgs = NULL; *name = NULL; *isNew = false;
    if (callee >= 0 && SVTY(x, callee) == TT_Gt) { int lt = svMatchBackward(x, callee, TT_Lt, TT_Gt); if (lt > 0) { *typeArgs = svTypeTextOf(x, lt, callee + 1); callee = lt - 1; } }
    if (callee < 0) return r;
    if (SVTY(x, callee) == TT_Base) {   /* (`construct(...) : base(`) */
        SvClass* k = svClassGet(x, own);
        for (i = 0; k && i < k->baseTexts->count && receiver->kind == TK_UNKNOWN; i++) {
            SvType b = svTypeOfText(x, (const char*)k->baseTexts->items[i], k->context, NULL);
            SvClass* bk = b.kind == TK_INSTANCE ? svClassGet(x, b.name) : NULL;
            if (bk && !bk->isInterface) *receiver = b;
        }
        *isNew = true;
        *name = "";
    } else if (SVTY(x, callee) != TT_Identifier) return r;
    else {
        *name = SVT(x, callee)->lexeme;
        chain = svFirstTokenOfChainEndingAt(x, callee);
        *isNew = SVTY(x, chain) == TT_New && svTypeEnd(x, chain + 1, x->ntok) == open;
        if (*isNew) *receiver = svTypeAtTokens(x, chain + 1, open);
        else if (callee >= 2 && (SVTY(x, callee - 1) == TT_Dot || SVTY(x, callee - 1) == TT_QuestionDot || SVTY(x, callee - 1) == TT_QuestionQuestionDot)) *receiver = svEval(x, chain, callee - 2, 0);
        else if (own) *receiver = svT(TK_INSTANCE, own);
    }
    for (q = 0; q < 2; q++) {
        const char* cls = receiver->kind == TK_INSTANCE || receiver->kind == TK_STATIC ? (q == 0 ? receiver->name : NULL) : svExtensionClassAt(*receiver, q);
        if (cls) svAddOverloads(x, cls, *isNew ? NULL : *name, q == 1, r, 0);
    }
    return r;
}
/* the `(` around the token k (exclusive) and the number of the argument it is in; -1: none (a `{`, a `[`, a statement before it) */
static int svCallAround(SvIndex* x, int k, int* arg) {
    int level = 0;
    *arg = 0;
    for (; k >= 0; k--) {
        FcTokenType t = SVTY(x, k);
        if (t == TT_RParen || t == TT_RBracket || t == TT_RBrace) level++;
        else if (t == TT_LParen || t == TT_LBracket || t == TT_LBrace) { if (level == 0) return t == TT_LParen ? k : -1; level--; }
        else if (t == TT_Comma && level == 0) (*arg)++;
        else if (t == TT_Gt && level == 0) { int lt = svMatchBackward(x, k, TT_Lt, TT_Gt); if (lt > 0 && svTypeArgsEnd(x, lt, x->ntok) == k + 1) k = lt; }
        else if (t == TT_Semicolon && level == 0) return -1;
    }
    return -1;
}

/* `value with { .X` : the token of the dot behind the `{` or a `,` of it; what `value` is */
static SvType svWithReceiver(SvIndex* x, int dot) {
    int k, level = 0, s;
    if (dot < 2 || (SVTY(x, dot - 1) != TT_LBrace && SVTY(x, dot - 1) != TT_Comma)) return svUnknown;
    for (k = dot - 1; k > 0; k--) {
        FcTokenType t = SVTY(x, k);
        if (t == TT_RBrace || t == TT_RParen || t == TT_RBracket) level++;
        else if (t == TT_LBrace || t == TT_LParen || t == TT_LBracket) { if (level == 0) break; level--; }
    }
    if (k < 2 || SVTY(x, k) != TT_LBrace || SVTY(x, k - 1) != TT_With) return svUnknown;
    for (s = k - 2, level = 0; s > 0; s--) {   /* (back to where the expression begins) */
        FcTokenType t = SVTY(x, s), b = SVTY(x, s - 1);
        if (t == TT_RBrace || t == TT_RParen || t == TT_RBracket) level++;
        else if (t == TT_LBrace || t == TT_LParen || t == TT_LBracket) level--;
        if (level == 0 && (SVT(x, s)->newlineBefore || b == TT_Assign || b == TT_Comma || b == TT_LParen || b == TT_LBracket || b == TT_LBrace || b == TT_Return || b == TT_Semicolon || b == TT_Arrow || b == TT_Colon)) break;
    }
    return svEval(x, s, k - 2, 0);
}

/* the type a value has that begins at `offset`: of the variable or member it is assigned to, of the other side of a comparison, of the parameter it is an
 * argument for, of the method it is returned from, of the value of the `switch` whose `case` it is. Unknown: nothing says it */
static SvType svExpectedAt(SvIndex* x, int offset) {
    int k = svLastTokenBefore(x, offset), s, i;
    if (k < 0) return svUnknown;
    if (SVTY(x, k) == TT_New) k--;
    if (k < 1) return svUnknown;
    switch (SVTY(x, k)) {
        case TT_Assign: case TT_Eq: case TT_NotEq: case TT_QuestionQuestion:
            if (SVTY(x, k) == TT_Assign && SVTY(x, k - 1) == TT_RBracket && k >= 3 && SVTY(x, k - 2) == TT_LBracket && svTypeStartBefore(x, k - 3) >= 0) return svUnknown;
            if (SVTY(x, k) == TT_Assign && SVTY(x, k - 1) == TT_Identifier && (s = svTypeStartBefore(x, k - 1)) >= 0) return svTypeAtTokens(x, s, k - 1);
            if (SVTY(x, k) == TT_Assign && k >= 3 && SVTY(x, k - 2) == TT_Dot && (SVTY(x, k - 3) == TT_LBrace || SVTY(x, k - 3) == TT_Comma)) {   /* (`with { .Color = `) */
                SvType of = svWithReceiver(x, k - 2);
                return of.kind == TK_INSTANCE ? svMemberType(x, of, SVT(x, k - 1)->lexeme, NULL, 0) : svUnknown;
            }
            return svEval(x, svFirstTokenOfChainEndingAt(x, k - 1), k - 1, 0);
        case TT_Case: {
            int level = 0;
            for (; k >= 0; k--) {
                FcTokenType t = SVTY(x, k);
                if (t == TT_RBrace) level++;
                else if (t == TT_LBrace && level-- == 0) {
                    int open;
                    if (k < 1 || SVTY(x, k - 1) != TT_RParen) return svUnknown;
                    open = svMatchBackward(x, k - 1, TT_LParen, TT_RParen);
                    if (open < 1 || SVTY(x, open - 1) != TT_Switch) return svUnknown;
                    return svEval(x, open + 1, k - 2, 0);
                }
            }
            return svUnknown;
        }
        case TT_Return: {
            SvClass* info = svClassGet(x, svEnclosingClassAt(x, offset));
            for (i = 0; info && i < info->members->count; i++) {
                SvMember* m = (SvMember*)info->members->items[i];
                if (m->source == x && m->kind == SM_METHOD && m->bodyStart >= 0 && m->bodyStart < k && k < m->bodyEnd) return svTypeOfMember(x, m, 0);
            }
            return svUnknown;
        }
        case TT_LParen: case TT_Comma: case TT_Colon: {
            SvType receiver;
            const char* typeArgs;
            const char* name;
            const char* named = NULL;
            bool isNew;
            int arg, open, count = 0, best = -1, e;
            FcList* all;
            SvCall call;
            SvMember* m = NULL;
            if (SVTY(x, k) == TT_Colon) {
                if (k < 2 || SVTY(x, k - 1) != TT_Identifier || (SVTY(x, k - 2) != TT_LParen && SVTY(x, k - 2) != TT_Comma)) return svUnknown;
                named = SVT(x, k - 1)->lexeme;
                k -= 2;
            }
            open = svCallAround(x, k, &arg);
            if (open < 1) return svUnknown;
            all = svOverloadsAt(x, open, &receiver, &typeArgs, &name, &isNew);
            call.paren = open; call.close = k + 1 < x->ntok ? k + 1 : k; call.typeArgs = typeArgs;
            for (count = 0; count < arg && svCallArg(x, &call, count, &e) >= 0; count++) {}
            for (i = 0; i < all->count; i++) {
                SvMember* o = (SvMember*)all->items[i];
                int at = arg, p;
                if (named) for (at = -1, p = 0; p < o->paramNames->count; p++) if (strcmp((const char*)o->paramNames->items[p], named) == 0) at = p;
                if (at < 0 || at >= o->paramFulls->count || !o->paramFulls->items[at]) continue;
                if (!m || o->paramCount < m->paramCount) { m = o; best = at; }
            }
            if (m) {
                SvClass* owner = svClassGet(x, m->owner);
                SvSub sub = svSubOf(x, receiver, m);
                return svTypeOfText(x, (const char*)m->paramFulls->items[best], owner ? owner->context : NULL, &sub);
            }
            return svUnknown;
        }
        default: return svUnknown;
    }
}
/* behind a default value that begins at `p`: the comma outside of its brackets and texts, or the end */
static const char* svDefaultEnd(const char* p) {
    int level = 0;
    char quote = 0;
    for (; *p; p++) {
        if (quote) { if (*p == '\\' && p[1]) p++; else if (*p == quote) quote = 0; continue; }
        if (*p == '"' || *p == '\'') quote = *p;
        else if (*p == '(' || *p == '[' || *p == '{') level++;
        else if (*p == ')' || *p == ']' || *p == '}') level--;
        else if (*p == ',' && level <= 0) break;
    }
    return p;
}
/* the text of a type or of a list of parameters (`named`: each ends with a name) with the type parameters replaced that are known */
static const char* svWithTypes(SvIndex* x, const char* text, const SvSub* sub, bool named) {
    FcBuf b = {0};
    const char* p = text;
    int i;
    if (!sub->names) return text;
    fcBufStr(&b, "");
    while (*p) {
        const char* a = p;
        const SvType* with = NULL;
        if (named && *p == ' ' && p[1] == '=') {   /* (a default value stays as it is written) */
            for (a = svDefaultEnd(p); p < a; p++) fcBufChar(&b, *p);
            continue;
        }
        while (svTextWordChar(*p)) p++;
        if (p == a) { fcBufChar(&b, *p++); continue; }
        for (i = 0; i < sub->names->count && i < sub->types->count; i++) {
            const char* name = (const char*)sub->names->items[i];
            if (strlen(name) == (size_t)(p - a) && strncmp(name, a, (size_t)(p - a)) == 0) with = (const SvType*)sub->types->items[i];
        }
        if (with && with->kind != TK_UNKNOWN && !(named && (*p == ',' || !*p || (*p == ' ' && p[1] == '=')) && a > text && a[-1] == ' ')) fcBufStr(&b, svWrittenType(x, *with));
        else for (; a < p; a++) fcBufChar(&b, *a);
    }
    return fcBufDone(x->lang->tmp, &b);
}
