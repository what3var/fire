/* native/forge/serve_nav.c - the questions about a place of `forge serve` (docs/spec/FORGE_SERVE.md): src/fire.Editor/Language/NavigationEngine.cs
 * (commit 1c549476: TryResolveSymbol, FindOpenCall, TryResolveCall, ResolvedSymbol.Header, PickOverload) for `hover`, `definition` and `signature`;
 * new on the same index: `references` (every identifier of the document whose resolution is the same declaration), `symbols` (the outline of the
 * document's own classes, enums and namespaces), `folding` (blocks, comment runs, `#if`), `preludeSource`. The `///` comments go out raw (the client
 * parses them: DocComments.Parse). Included in serve.c after the server's types. */

typedef struct SvResolved {
    const char* file;      /* the file of the declaration: NULL the document, else a file of the project or an #include */
    int line;
    const char* prelude;   /* a prelude: `standard` or an import */
    SvClass* cls;
    SvMember* member;
    const char* text;      /* a header of its own (a lambda parameter, a local) */
    int localTok;          /* a local (SV_LOCAL_* in localKind): the token of its declaration in the document; -1: none */
    int localKind;
    FcDict* family;        /* a method or property and its overrides/implementations (svMemberFamily): the set of the classes that declare one; NULL: just it */
    bool familyInPrelude;  /* one of them is declared in a prelude */
    const char* doc;       /* a documentation of its own */
    bool include;          /* an #include line: `file` is the path as written */
} SvResolved;

static bool svNavIdent(uint16_t ch) { return fcIsLetterOrDigit(ch) || ch == '_'; }

static SvResolved* svResolvedNew(FcCtx* t, const char* file, int line, const char* prelude) {
    SvResolved* r = (SvResolved*)fcAlloc(t, sizeof *r);
    r->file = file; r->line = line; r->prelude = prelude;
    r->localTok = -1;
    return r;
}
static SvResolved* svClassTarget(FcCtx* t, SvClass* k) { SvResolved* r = svResolvedNew(t, k->source ? k->source->filePath : NULL, k->declLine, k->preludeName); r->cls = k; return r; }
static SvResolved* svMemberTarget(FcCtx* t, SvMember* m) { SvResolved* r = svResolvedNew(t, m->source ? m->source->filePath : NULL, m->declLine, m->source ? m->source->preludeName : NULL); r->member = m; return r; }
static SvResolved* svEnumTarget(SvIndex* x, const char* key) {
    void* line = fcDictGet(&x->enumDeclLines, key);
    return svResolvedNew(x->lang->tmp, (const char*)fcDictGet(&x->enumFiles, key), (int)(intptr_t)line, (const char*)fcDictGet(&x->enumPreludes, key));
}
static bool svEnumHas(SvIndex* x, const char* key, const char* name) { FcList* l = (FcList*)fcDictGet(&x->enumMembers, key); return l && fcListHasStr(l, name); }

typedef struct SvNamePred { const char* name; } SvNamePred;
static bool svPredNameLine(const SvMember* m, const void* a) { return strcmp(m->name, ((const SvNamePred*)a)->name) == 0 && m->declLine > 0; }
static SvMember* svNavFindMember(SvIndex* x, const char* cls, const char* name) { SvNamePred p; p.name = name; return svFirstMember(x, cls, svPredNameLine, &p); }

static SvResolved* svResolveMemberOfType(SvIndex* x, SvType type, const char* identifier) {
    FcCtx* t = x->lang->tmp;
    switch (type.kind) {
        case TK_INSTANCE: case TK_STATIC: { SvMember* m = svNavFindMember(x, type.name, identifier); return m ? svMemberTarget(t, m) : NULL; }
        case TK_ENUM: return svEnumHas(x, type.name, identifier) && fcDictHas(&x->enumDeclLines, type.name) ? svEnumTarget(x, type.name) : NULL;
        case TK_NAMESPACE: {
            const char* full = fcFmt(t, "%s.%s", type.name, identifier);
            SvClass* k = svClassGet(x, full);
            if (k && k->declLine > 0) return svClassTarget(t, k);
            if (fcDictHas(&x->enumDeclLines, full)) return svEnumTarget(x, full);
            return NULL;
        }
        case TK_PRIMITIVE: case TK_ARRAY: {
            const char* key = svExtensionClassOf(type);
            if (key && fcDictHas(&x->classes, key)) { SvMember* m = svNavFindMember(x, key, identifier); if (m) return svMemberTarget(t, m); }
            return NULL;
        }
        default: return NULL;
    }
}

static const char* svReadIdentifierAt(SvIndex* x, int offset, int* idStart) {
    const uint16_t* s = x->src;
    int start = offset, end = offset;
    *idStart = 0;
    while (start > 0 && svNavIdent(s[start - 1])) start--;
    while (end < x->srcLen && svNavIdent(s[end])) end++;
    if (start >= end || fcIsDigit(s[start])) return NULL;
    *idStart = start;
    return fc8FromU16(x->lang->tmp, s + start, end - start);
}
static const char* svReadDottedNameBefore(SvIndex* x, int dotIdx) {
    const uint16_t* s = x->src;
    int end = dotIdx, start = dotIdx, i;
    while (start > 0 && (svNavIdent(s[start - 1]) || s[start - 1] == '.')) start--;
    if (start >= end) return NULL;
    if (s[start] == '.' || s[end - 1] == '.' || fcIsDigit(s[start])) return NULL;
    for (i = start; i + 1 < end; i++) if (s[i] == '.' && s[i + 1] == '.') return NULL;
    return fc8FromU16(x->lang->tmp, s + start, end - start);
}
static const char* svReadIdentifierBeforeDot(SvIndex* x, int idStart) {
    const uint16_t* s = x->src;
    int end, start;
    if (idStart <= 0 || s[idStart - 1] != '.') return NULL;
    end = idStart - 1;
    start = end;
    while (start > 0 && svNavIdent(s[start - 1])) start--;
    if (start >= end) return NULL;
    return fc8FromU16(x->lang->tmp, s + start, end - start);
}
static int svLineOfOffset(SvIndex* x, int offset) {
    int line = 1, i;
    for (i = 0; i < offset && i < x->srcLen; i++) if (x->src[i] == '\n') line++;
    return line;
}

/* ---- locals (F1 of ROADMAP_IDE, additive): local variables and the parameters of methods, constructors and lambdas ----
 * A name without a receiver is a local when a declaration of it is in scope where it stands: a parameter of a lambda with an expression body (found as
 * hover finds it), then from the innermost function outwards the last declaration of the function's own body before the name (`var x`, `T x`,
 * `List<T> x`, `foreach (x in` / `foreach (var x in`, `catch (E x)`; the bodies and parameter lists of other functions are skipped), else a parameter
 * of the function. Code outside every function (the globals of a script) has no locals. The declaration is a token of the document - two names are
 * the same local when they resolve to the same token -, so a local lives only in its document.
 * Globals (additive, capability `globals`): a name declared in the top-level code of the document (outside every function and class body: `var x`,
 * `T x`, `foreach (x in` / `foreach (var x in`) is a global of the script - the first such declaration of the name. A name that is no local and no
 * member of the enclosing class resolves to it, in the top-level code and in every function of the script; like a local it lives in its document. */

enum { SV_LOCAL_VARIABLE = 1, SV_LOCAL_PARAMETER = 2, SV_LOCAL_LAMBDA = 3, SV_LOCAL_GLOBAL = 4 };

/* the token of the parameter `name` in the parameter list at `paren` (a `(`, or the one identifier of `x =>`); -1: none */
static int svParamTokIn(SvIndex* x, int paren, const char* name) {
    int j, depth = 0, angles = 0;
    if (paren < 0 || paren >= x->ntok) return -1;
    if (SVTY(x, paren) == TT_Identifier) return svLex(x, paren, name) ? paren : -1;
    if (SVTY(x, paren) != TT_LParen) return -1;
    for (j = paren; j < x->ntok; j++) {
        FcTokenType t = SVTY(x, j);
        if (t == TT_LParen || t == TT_LBracket) { depth++; continue; }
        if (t == TT_RParen || t == TT_RBracket) { if (--depth == 0) return -1; continue; }
        if (t == TT_Eof || t == TT_LBrace) return -1;
        if (depth != 1) continue;
        if (t == TT_Lt) { angles++; continue; }
        if (t == TT_Gt && angles > 0) { angles--; continue; }
        if (t == TT_Identifier && angles == 0 && svLex(x, j, name) && j + 1 < x->ntok) {
            int k = j + 1;
            while (k + 1 < x->ntok && SVTY(x, k) == TT_LBracket && SVTY(x, k + 1) == TT_RBracket) k += 2;
            if (SVTY(x, k) == TT_Comma || SVTY(x, k) == TT_RParen || SVTY(x, k) == TT_Assign) return j;
        }
    }
    return -1;
}

/* whether the identifier token k declares a local variable (not a parameter): `var k`, `foreach (k in`, `T k`, `A.B k`, `List<T> k`, `catch (E k)` */
static bool svDeclaresLocal(SvIndex* x, int k) {
    const FcToken* p;
    if (k < 1 || SVTY(x, k) != TT_Identifier || SVT(x, k)->newlineBefore) return false;
    if (SVTY(x, k - 1) == TT_Var) return true;
    if (k >= 2 && SVTY(x, k - 1) == TT_LParen && SVTY(x, k - 2) == TT_Foreach && k + 1 < x->ntok && SVTY(x, k + 1) == TT_In) return true;
    p = SVT(x, k - 1);
    if (p->type == TT_Identifier || svIsTypeKeyword(p->type)) {
        int typeStart = k - 1;
        FcTokenType before;
        while (typeStart >= 2 && SVTY(x, typeStart - 1) == TT_Dot && SVTY(x, typeStart - 2) == TT_Identifier) typeStart -= 2;
        if (typeStart > 0 && (SVTY(x, typeStart - 1) == TT_Dot || SVTY(x, typeStart - 1) == TT_New)) return false;
        before = typeStart > 0 ? SVTY(x, typeStart - 1) : TT_Semicolon;
        if (svIsTypeKeyword(p->type) || svIsPrimitiveName(p->lexeme)) return true;
        if (before == TT_LParen || svIsStatementStart(x, typeStart)) return true;
        if (svResolveClassKey(x, p->lexeme, svContextAt(x, svTokenOffset(x, k)), true) || svResolveEnumKey(x, p->lexeme, svContextAt(x, svTokenOffset(x, k)))) return true;
        return false;
    }
    if (p->type == TT_Gt) {
        int lt = svMatchBackward(x, k - 1, TT_Lt, TT_Gt);
        if (lt > 0 && SVTY(x, lt - 1) == TT_Identifier && (svIsStatementStart(x, lt - 1) || (lt >= 2 && SVTY(x, lt - 2) == TT_LParen))) return true;
    }
    return false;
}

/* the function whose parameter list starts at token k (-1: none) - to skip the parameter lists of other functions */
static SvFunc* svFunctionWithParams(SvIndex* x, int k) {
    FcList* all = svAllFunctions(x);
    int i;
    for (i = 0; i < all->count; i++) if (((SvFunc*)all->items[i])->paramTok == k) return (SvFunc*)all->items[i];
    return NULL;
}

/* the last declaration of the local `name` in the body of `f` before the token `use` (bodies and parameter lists of other functions skipped); -1: none */
static int svLastLocalDecl(SvIndex* x, SvFunc* f, const char* name, int use, int offset) {
    int k, found = -1;
    for (k = f->bodyStartTok + 1; k < use && k < f->bodyEndTok; k++) {
        int skipped = svSkipForeignBody(x, k, offset);
        SvFunc* g;
        FcTokenType t = SVTY(x, k);
        if (skipped != k) { k = skipped - 1; continue; }
        if ((g = svFunctionWithParams(x, k)) != NULL && g != f && g->bodyStartTok > k) { k = g->bodyStartTok - 1; continue; }
        if (t == TT_LParen) {
            int close = svMatchForward(x, k, TT_LParen, TT_RParen);
            if (close > k && close + 1 < x->ntok && SVTY(x, close + 1) == TT_Arrow) { k = close; continue; }   /* (the parameters of an expression lambda) */
        }
        if (t == TT_Identifier && svLex(x, k, name) && svDeclaresLocal(x, k)) found = k;
    }
    return found;
}

/* the lambda with an expression body whose parameter `name` the token at `offset` means (svLambdaParameterAt): the token of that parameter; -1: none */
static int svExpressionLambdaParam(SvIndex* x, const char* name, int offset) {
    int j, level = 0;
    bool sibling = false;
    for (j = svLastTokenBefore(x, offset); j >= 0; j--) {
        switch (SVTY(x, j)) {
            case TT_RParen: case TT_RBracket: level++; continue;
            case TT_LParen: case TT_LBracket: if (level > 0) level--; else sibling = false; continue;
            case TT_Semicolon: case TT_LBrace: case TT_RBrace: if (level == 0) return -1; continue;
            case TT_Comma: if (level == 0) sibling = true; continue;
            case TT_Arrow:
                if (level == 0 && !sibling) {
                    int start, p;
                    FcList* ps = svLambdaParamsBefore(x, j, &start);
                    if (ps && !(start > 0 && SVTY(x, start - 1) == TT_On) && (p = svParamTokIn(x, start, name)) >= 0) return p;   /* (`on c =>`: c is no parameter) */
                }
                continue;
            default: continue;
        }
    }
    return -1;
}

/* the local that the identifier token `k` (named `name`) is or means: the token of its declaration (*kind: SV_LOCAL_*), -1: none */
static int svLocalAt(SvIndex* x, int k, const char* name, int* kind) {
    int offset = svTokenOffset(x, k), c, p;
    FcList* chain;
    *kind = 0;
    if (k < 0 || SVTY(x, k) != TT_Identifier) return -1;
    if (k > 0 && (SVTY(x, k - 1) == TT_Dot || SVTY(x, k - 1) == TT_New)) return -1;
    /* the parameter of a lambda with an expression body: the declaration itself (`x =>`, `(int x, y) =>`) or a use in the body */
    if (k + 1 < x->ntok && SVTY(x, k + 1) == TT_Arrow && (k == 0 || (SVTY(x, k - 1) != TT_RParen && SVTY(x, k - 1) != TT_On))) { *kind = SV_LOCAL_LAMBDA; return k; }
    {
        int j, depth = 0;
        for (j = k + 1; j < x->ntok && j < k + 64; j++) {
            FcTokenType t = SVTY(x, j);
            if (t == TT_LParen || t == TT_LBracket) depth++;
            else if (t == TT_RBracket) depth--;
            else if (t == TT_RParen) {
                if (depth-- == 0) {
                    int open = svMatchBackward(x, j, TT_LParen, TT_RParen);
                    if (open >= 0 && j + 1 < x->ntok && (SVTY(x, j + 1) == TT_Arrow || svFunctionWithParams(x, open)) && svParamTokIn(x, open, name) == k) {
                        SvFunc* g = svFunctionWithParams(x, open);
                        *kind = g && SVTY(x, g->bodyStartTok - 1) != TT_Arrow ? SV_LOCAL_PARAMETER : SV_LOCAL_LAMBDA;
                        return k;
                    }
                    break;
                }
            } else if (t == TT_LBrace || t == TT_RBrace || t == TT_Semicolon || t == TT_Eof) break;
        }
    }
    if ((p = svExpressionLambdaParam(x, name, offset)) >= 0) { *kind = SV_LOCAL_LAMBDA; return p; }
    chain = svEnclosingFunctions(x, offset);
    for (c = chain->count - 1; c >= 0; c--) {
        SvFunc* f = (SvFunc*)chain->items[c];
        if (k <= f->bodyStartTok) continue;   /* (a name in the parameter list - its default - is not in the body) */
        if (svDeclaresLocal(x, k)) { *kind = SV_LOCAL_VARIABLE; return k; }   /* (the declaration itself) */
        if ((p = svLastLocalDecl(x, f, name, k, offset)) >= 0) { *kind = SV_LOCAL_VARIABLE; return p; }
        if ((p = svParamTokIn(x, f->paramTok, name)) >= 0) {
            *kind = SVTY(x, f->bodyStartTok - 1) == TT_Arrow ? SV_LOCAL_LAMBDA : SV_LOCAL_PARAMETER;
            return p;
        }
    }
    return -1;
}

/* the first declaration of the global `name` in the top-level code of the document (svDeclaresLocal outside the bodies of functions and classes, not
 * in a parameter list, not the name of a function); -1: none */
static int svGlobalDecl(SvIndex* x, const char* name) {
    int k;
    for (k = 0; k < x->ntok; k++) {
        int end;
        SvFunc* g;
        FcTokenType t = SVTY(x, k);
        if (svScopeBodyEnd(x, k, &end)) { k = end; continue; }
        if ((g = svFunctionWithParams(x, k)) != NULL && g->bodyStartTok > k) { k = g->bodyStartTok - 1; continue; }
        if (t == TT_LParen) {
            int close = svMatchForward(x, k, TT_LParen, TT_RParen);
            if (close > k && close + 1 < x->ntok && SVTY(x, close + 1) == TT_Arrow) { k = close; continue; }   /* (the parameters of an expression lambda) */
        }
        if (t != TT_Identifier || !svLex(x, k, name)) continue;
        if (k + 1 < x->ntok && (SVTY(x, k + 1) == TT_LParen || SVTY(x, k + 1) == TT_Lt)) continue;   /* (a function) */
        if (svDeclaresLocal(x, k)) return k;
    }
    return -1;
}

/* the written type of a declaration token (a local `T x`, a parameter `T x`); NULL: none (`var`, `x =>`) */
static const char* svWrittenTypeBefore(SvIndex* x, int k) {
    FcCtx* t = x->lang->tmp;
    if (k < 1) return NULL;
    if (SVTY(x, k - 1) == TT_Identifier || svIsTypeKeyword(SVTY(x, k - 1))) {
        int s = k - 1, q;
        FcBuf b = {0};
        while (s >= 2 && SVTY(x, s - 1) == TT_Dot && SVTY(x, s - 2) == TT_Identifier) s -= 2;
        fcBufStr(&b, "");
        for (q = s; q < k; q++) fcBufStr(&b, SVT(x, q)->lexeme);
        if (k + 1 < x->ntok && SVTY(x, k + 1) == TT_LBracket) fcBufStr(&b, "[]");
        return fcBufDone(t, &b);
    }
    if (SVTY(x, k - 1) == TT_Gt) {
        int lt = svMatchBackward(x, k - 1, TT_Lt, TT_Gt), q;
        FcBuf b = {0};
        if (lt < 1) return NULL;
        fcBufStr(&b, "");
        for (q = lt - 1; q < k; q++) { if (q > lt && SVTY(x, q - 1) == TT_Comma) fcBufChar(&b, ' '); fcBufStr(&b, SVT(x, q)->lexeme); }
        return fcBufDone(t, &b);
    }
    return NULL;
}

static const char* svTypeText(FcCtx* t, SvType ty) {
    switch (ty.kind) {
        case TK_INSTANCE: case TK_STATIC: case TK_ENUM: case TK_PRIMITIVE: case TK_NAMESPACE: return ty.name;
        case TK_ARRAY: return fcFmt(t, "%s[]", ty.name);
        default: return NULL;
    }
}

/* the resolution of a local: the line of its declaration, a header of its own */
static SvResolved* svLocalTarget(SvIndex* x, int decl, int kind, int use) {
    FcCtx* t = x->lang->tmp;
    const char* name = SVT(x, decl)->lexeme;
    const char* type = svWrittenTypeBefore(x, decl);
    SvResolved* r = svResolvedNew(t, NULL, SVT(x, decl)->line, NULL);
    bool found = false;
    r->localTok = decl;
    r->localKind = kind;
    if (!type && kind != SV_LOCAL_GLOBAL) {
        SvType inferred = svFindLocal(x, name, svTokenOffset(x, use), 0, &found);
        type = found ? svTypeText(t, inferred) : NULL;
    }
    if (!type && kind == SV_LOCAL_GLOBAL) {
        SvType inferred = svScanDeclarations(x, name, 0, INT32_MAX, svTokenOffset(x, use), 0, x->usings, &found, svUnknown, false, true);
        type = found ? svTypeText(t, inferred) : NULL;
    }
    r->text = fcFmt(t, "(%s) %s : %s", kind == SV_LOCAL_VARIABLE ? "local variable" : kind == SV_LOCAL_PARAMETER ? "parameter" : kind == SV_LOCAL_GLOBAL ? "global variable" : "lambda parameter", name,
                    type ? type : kind == SV_LOCAL_VARIABLE || kind == SV_LOCAL_GLOBAL ? "var" : "any");
    r->doc = NULL;
    return r;
}

/* TryResolveSymbol */
static SvResolved* svResolveSymbol(SvIndex* x, int offset) {
    FcCtx* t = x->lang->tmp;
    int line, idStart, i;
    const char* identifier;
    const char* receiver;
    const char* key;
    SvLambdaParam* lp;
    SvClass* k;
    if (offset < 0 || offset > x->srcLen) return NULL;
    line = svLineOfOffset(x, offset);
    for (i = 0; i < x->includes->count; i++) {
        SvInclude* inc = (SvInclude*)x->includes->items[i];
        if (inc->line == line) { SvResolved* r = svResolvedNew(t, inc->path, 1, NULL); r->include = true; return r; }
    }
    identifier = svReadIdentifierAt(x, offset, &idStart);
    if (!identifier) return NULL;
    receiver = svReadIdentifierBeforeDot(x, idStart);
    if (!receiver && idStart > 0 && x->src[idStart - 1] == '.') receiver = "";
    if (receiver) {
        const char* dotted = svReadDottedNameBefore(x, idStart - 1);
        SvType type;
        SvResolved* via;
        const char* className;
        const char* receiverEnum;
        if (dotted) {
            const char* qualified = fcFmt(t, "%s.%s", dotted, identifier);
            const char* qc = svTryFindClass(x, qualified, offset);
            const char* qe;
            if (qc && (k = svClassGet(x, qc)) != NULL && k->declLine > 0) return svClassTarget(t, k);
            qe = svTryFindEnum(x, qualified, offset);
            if (qe && fcDictHas(&x->enumDeclLines, qe)) return svEnumTarget(x, qe);
        }
        type = svResolveReceiver(x, idStart - 1);
        via = svResolveMemberOfType(x, type, identifier);
        if (via) return via;
        if (!receiver[0]) return NULL;
        if (strcmp(receiver, "this") == 0) className = svEnclosingClassAt(x, offset);
        else { SvType rt = svResolveName(x, receiver, offset, 0); className = rt.kind == TK_INSTANCE ? rt.name : NULL; }
        if (!className) className = svTryFindClass(x, receiver, offset);
        if (className) { SvMember* m = svNavFindMember(x, className, identifier); if (m) return svMemberTarget(t, m); }
        receiverEnum = svTryFindEnum(x, receiver, offset);
        if (receiverEnum && svEnumHas(x, receiverEnum, identifier)) return svEnumTarget(x, receiverEnum);
        return NULL;
    }
    {
        int kind, tok = svFindTokenIndex(x, idStart), decl = tok >= 0 ? svLocalAt(x, tok, identifier, &kind) : -1;
        if (decl >= 0) {
            SvResolved* r = svLocalTarget(x, decl, kind, tok);
            if (kind == SV_LOCAL_LAMBDA && (lp = svLambdaParameterAt(x, identifier, idStart, 0)) != NULL) {
                const char* type = lp->typeName ? lp->typeName : "any";
                r->text = fcFmt(t, "(lambda parameter) %s : %s%s", lp->name, type, lp->isTree ? " - expression tree" : "");
                r->doc = lp->isTree
                    ? fcFmt(t, "The lambda goes to %s as an expression tree (%s): the method gets what the body reads, compares and calls - next to its compiled code. Only an expression body; no assignment, ++ or take.", lp->method, lp->target)
                    : lp->method ? fcFmt(t, "The lambda goes to %s (%s).", lp->method, lp->target) : "A parameter of the lambda.";
            } else if (kind == SV_LOCAL_LAMBDA) r->doc = "A parameter of the lambda.";
            return r;
        }
    }
    if ((lp = svLambdaParameterAt(x, identifier, idStart, 0)) != NULL) {
        SvResolved* r = svResolvedNew(t, NULL, line, NULL);
        const char* type = lp->typeName ? lp->typeName : "any";
        r->text = fcFmt(t, "(lambda parameter) %s : %s%s", lp->name, type, lp->isTree ? " - expression tree" : "");
        r->doc = lp->isTree
            ? fcFmt(t, "The lambda goes to %s as an expression tree (%s): the method gets what the body reads, compares and calls - next to its compiled code. Only an expression body; no assignment, ++ or take.", lp->method, lp->target)
            : lp->method ? fcFmt(t, "The lambda goes to %s (%s).", lp->method, lp->target) : "A parameter of the lambda.";
        return r;
    }
    key = svTryFindClass(x, identifier, offset);
    if (key && (k = svClassGet(x, key)) != NULL && k->declLine > 0) return svClassTarget(t, k);
    key = svTryFindEnum(x, identifier, offset);
    if (key && fcDictHas(&x->enumDeclLines, key)) return svEnumTarget(x, key);
    key = svEnclosingClassAt(x, offset);
    if (key) { SvMember* m = svNavFindMember(x, key, identifier); if (m) return svMemberTarget(t, m); }
    {
        int tok = svFindTokenIndex(x, idStart), decl;
        if (tok >= 0 && !(tok > 0 && (SVTY(x, tok - 1) == TT_Dot || SVTY(x, tok - 1) == TT_New)) && (decl = svGlobalDecl(x, identifier)) >= 0)
            return svLocalTarget(x, decl, SV_LOCAL_GLOBAL, tok);
    }
    return NULL;
}

/* ResolvedSymbol.Header */
static const char* svHeader(FcCtx* t, const SvResolved* r) {
    if (r->text) return r->text;
    if (r->member) {
        const SvMember* m = r->member;
        const char* type = m->typeName ? fcFmt(t, "%s%s", m->typeName, m->typeIsArray ? "[]" : "") : "";
        const char* owner = m->owner[0] ? fcFmt(t, "%s.", m->owner) : "";
        switch (m->kind) {
            case SM_METHOD: return fcFmt(t, "(method) %s%s(%s)%s%s", owner, m->name, m->signature ? m->signature : "", type[0] ? " \xE2\x86\x92 " : "", type);
            case SM_CONSTRUCTOR: return fcFmt(t, "(constructor) new %s(%s)", m->owner, m->signature ? m->signature : "");
            case SM_PROPERTY: return fcFmt(t, "(property) %s%s%s%s", owner, m->name, type[0] ? " : " : "", type);
            default: return fcFmt(t, "(field) %s%s%s%s", owner, m->name, type[0] ? " : " : "", type);
        }
    }
    if (r->cls) {
        FcBuf b = {0};
        int i;
        fcBufFmt(&b, "%s%s", r->cls->isInterface ? "interface " : "class ", r->cls->simpleName);
        for (i = 0; i < r->cls->baseNames->count; i++) fcBufFmt(&b, "%s%s", i ? ", " : " : ", (const char*)r->cls->baseNames->items[i]);
        return fcBufDone(t, &b);
    }
    return "";
}
static const char* svResolvedDoc(FcCtx* t, const SvResolved* r) {
    if (r->doc) return r->doc;
    if (r->member) return svDocAt(r->member->source, t, r->member->declLine);
    if (r->cls) return svDocAt(r->cls->source, t, r->cls->declLine);
    return NULL;
}

/* FindOpenCall: the innermost `(` not closed yet before the caret; *required: the arguments started */
static int svFindOpenCall(SvIndex* x, int caret, int* required) {
    const uint16_t* s = x->src;
    int limit = caret - 3000 > 0 ? caret - 3000 : 0, start = limit, i, n = 0;
    int pos[256], commas[256];
    bool text[256];
    if (caret < 0 || caret > x->srcLen) return -1;
    for (i = caret - 1; i >= limit; i--) if (s[i] == ';' || s[i] == '{' || s[i] == '}') { start = i + 1; break; }
    for (i = start; i < caret; i++) {
        uint16_t c = s[i];
        if (c == '"' || c == '\'') {
            uint16_t q = c;
            i++;
            while (i < caret && s[i] != q && s[i] != '\n') { if (s[i] == '\\') i++; i++; }
            if (n > 0) text[n - 1] = true;
        } else if (c == '/' && i + 1 < caret && s[i + 1] == '/') {
            while (i < caret && s[i] != '\n') i++;
        } else if (c == '/' && i + 1 < caret && s[i + 1] == '*') {
            int close = -1, k;
            for (k = i + 2; k + 1 < x->srcLen; k++) if (s[k] == '*' && s[k + 1] == '/') { close = k; break; }
            if (close < 0 || close + 1 >= caret) return -1;
            i = close + 1;
        } else if (c == '(') {
            if (n > 0) text[n - 1] = true;
            if (n < 256) { pos[n] = i; commas[n] = 0; text[n] = false; n++; }
        } else if (c == ')') {
            if (n > 0) n--;
            if (n > 0) text[n - 1] = true;
        } else if (c == ',' && n > 0) {
            commas[n - 1]++;
            text[n - 1] = false;
        } else if (!fcIsWhiteSpace(c)) {
            if (n > 0) text[n - 1] = true;
        }
    }
    if (n == 0) return -1;
    *required = commas[n - 1] > 0 || text[n - 1] ? commas[n - 1] + 1 : 0;
    return pos[n - 1];
}

static SvMember* svPickOverload(FcList* overloads, int required) {
    SvMember* best = NULL;
    int i;
    for (i = 0; i < overloads->count; i++) {
        SvMember* m = (SvMember*)overloads->items[i];
        if (m->paramCount >= required && (!best || m->paramCount < best->paramCount)) best = m;
    }
    if (best) return best;
    for (i = 0; i < overloads->count; i++) {
        SvMember* m = (SvMember*)overloads->items[i];
        if (!best || m->paramCount > best->paramCount) best = m;
    }
    return best;
}

/* TryResolveCall */
static SvResolved* svResolveCall(SvIndex* x, int paren, int required) {
    FcCtx* t = x->lang->tmp;
    const uint16_t* s = x->src;
    int end = paren, nameStart, before, i;
    bool isNew;
    SvResolved* symbol;
    while (end > 0 && fcIsWhiteSpace(s[end - 1])) end--;
    if (end <= 0 || !svNavIdent(s[end - 1])) return NULL;
    symbol = svResolveSymbol(x, end - 1);
    if (!symbol) return NULL;
    nameStart = end;
    while (nameStart > 0 && (svNavIdent(s[nameStart - 1]) || s[nameStart - 1] == '.')) nameStart--;
    before = nameStart;
    while (before > 0 && fcIsWhiteSpace(s[before - 1])) before--;
    isNew = before >= 3 && s[before - 3] == 'n' && s[before - 2] == 'e' && s[before - 1] == 'w' && (before == 3 || !svNavIdent(s[before - 4]));
    if (isNew && symbol->cls) {
        FcList* ctors = fcListNew(t);
        SvMember* chosen;
        for (i = 0; i < symbol->cls->members->count; i++) {
            SvMember* m = (SvMember*)symbol->cls->members->items[i];
            if (m->kind == SM_CONSTRUCTOR && svDocAt(m->source, t, m->declLine)) fcListAdd(t, ctors, m);
        }
        chosen = svPickOverload(ctors, required);
        if (chosen) { SvResolved* r = svResolvedNew(t, symbol->file, symbol->line, symbol->prelude); r->member = chosen; return r; }
        return symbol;
    }
    if (symbol->member && symbol->member->kind == SM_METHOD) {
        FcList* all = svMembersOfWithDepth(x, symbol->member->owner);
        FcList* overloads = fcListNew(t);
        SvMember* chosen;
        for (i = 0; i < all->count; i++) {
            SvMember* m = ((SvMemberAt*)all->items[i])->m;
            if (strcmp(m->name, symbol->member->name) == 0 && m->kind == SM_METHOD && svDocAt(m->source, t, m->declLine)) fcListAdd(t, overloads, m);
        }
        chosen = svPickOverload(overloads, required);
        return chosen ? svMemberTarget(t, chosen) : symbol;
    }
    return symbol;
}

/* ---- the answers ---- */
static void svTargetJson(SvServer* S, SvDoc* d, const SvResolved* r, FcBuf* b) {
    if (r->prelude) { fcBufStr(b, "\"prelude\":"); svJsonEsc(b, r->prelude); }
    else if (r->include) {
        FcCtx* t = S->lang.tmp;
        fcBufStr(b, "\"path\":");
        svJsonEsc(b, fcFullPath(t, d->base ? d->base : fcDirectoryName(t, fcFullPath(t, ".", d->path)), r->file));
    } else { fcBufStr(b, "\"path\":"); svJsonEsc(b, r->file ? r->file : d->path); }
    fcBufFmt(b, ",\"line\":%d", r->line);
}

static void svSymbolJson(SvServer* S, SvDoc* d, const SvResolved* r, FcBuf* b) {
    FcCtx* t = S->lang.tmp;
    const char* doc = svResolvedDoc(t, r);
    const char* kind = r->localKind == SV_LOCAL_VARIABLE ? "local" : r->localKind == SV_LOCAL_PARAMETER ? "parameter" : r->localKind == SV_LOCAL_GLOBAL ? "global" : r->text ? "lambdaParameter" : r->member ? (r->member->kind == SM_METHOD ? "method" : r->member->kind == SM_CONSTRUCTOR ? "constructor" : r->member->kind == SM_PROPERTY ? "property" : "field")
        : r->cls ? (r->cls->isInterface ? "interface" : "class") : r->include ? "include" : "enum";
    fcBufStr(b, "{\"header\":");
    svJsonEsc(b, svHeader(t, r));
    fcBufFmt(b, ",\"kind\":\"%s\",\"doc\":", kind);
    svJsonEsc(b, doc);
    fcBufChar(b, ',');
    svTargetJson(S, d, r, b);
    fcBufChar(b, '}');
}

/* the same declaration */
static bool svSameTarget(const SvResolved* a, const SvResolved* b) {
    if (a->localTok >= 0 || b->localTok >= 0) return a->localTok == b->localTok;
    if (a->member || b->member) return a->member == b->member;
    if (a->cls || b->cls) return a->cls == b->cls;
    return a->line == b->line && fcSameText(a->file, b->file) && fcSameText(a->prelude, b->prelude) && !a->text && !b->text;
}

static void svReferences(SvServer* S, SvDoc* d, SvIndex* x, int offset, FcBuf* b) {
    SvResolved* target = svResolveSymbol(x, offset);
    int idStart, i, n = 0;
    const char* name = svReadIdentifierAt(x, offset, &idStart);
    fcBufChar(b, '[');
    if (target && name && !target->include)
        for (i = 0; i < x->ntok; i++) {
            const FcToken* tk = SVT(x, i);
            SvResolved* r;
            if (tk->type != TT_Identifier || strcmp(tk->lexeme, name) != 0) continue;
            r = svResolveSymbol(x, svTokenOffset(x, i));
            if (!r || !svSameTarget(r, target)) continue;
            if (n++) fcBufChar(b, ',');
            fcBufStr(b, "{\"path\":");
            svJsonEsc(b, d->path);
            fcBufFmt(b, ",\"offset\":%d,\"line\":%d,\"column\":%d,\"length\":%d}", svTokenOffset(x, i), tk->line, tk->column, tk->length);
        }
    fcBufChar(b, ']');
    (void)S;
}

/* ---- references in the whole project and rename (F1 of ROADMAP_IDE, additive): `references` with "scope":"project", `rename` ----
 * The other files of the document's project are indexed as if each were the document (its project files around it, the open documents as overlay);
 * a name there is the same declaration when it is declared in the same file, at the same line, with the same name and owner - the indexes of two files
 * have copies of their classes and members of their own, so pointers do not compare. A file whose text does not contain the name is not indexed. */

/* the file a declaration is in, as a key: its prelude, its file, or (NULL) the document of the index it was found in */
static const char* svDeclFileKey(const SvResolved* r, const char* docPath) { return r->prelude ? r->prelude : r->file ? r->file : docPath; }

/* ---- overrides and implementations (F1 of ROADMAP_IDE, additive: "hierarchy" of `references` with scope project and of `rename`) ----
 * A method or property M of a class C belongs together with every M of the same name, kind and number of parameters that overrides it, that it
 * overrides, that implements it or that it implements: the roots of M are the topmost classes and interfaces above C (transitively) that declare
 * it (C itself when none does); the family are all classes declaring M whose roots meet the roots of the family - grown until nothing changes, so a
 * class that implements two interfaces with M joins them both. Classes are compared by their full names (one name is one class in a program). */

static bool svDeclaresLike(SvClass* k, const SvMember* like) {
    int i;
    if (!k) return false;
    for (i = 0; i < k->members->count; i++) {
        const SvMember* m = (const SvMember*)k->members->items[i];
        if (m->kind == like->kind && m->paramCount == like->paramCount && strcmp(m->name, like->name) == 0) return true;
    }
    return false;
}

/* the roots of `like` seen from the class `key` into the set `roots`; true when a class at or above `key` declares it */
static bool svMemberRoots(SvIndex* x, const char* key, const SvMember* like, FcDict* roots, FcDict* visiting, int depth) {
    SvClass* k = svClassGet(x, key);
    FcList* bases;
    bool above = false;
    int i;
    if (!k || depth > 64 || !fcSetAdd(visiting, key)) return false;
    bases = svResolvedBases(x, k);
    for (i = 0; i < bases->count; i++) if (svMemberRoots(x, (const char*)bases->items[i], like, roots, visiting, depth + 1)) above = true;
    fcDictRemove(visiting, key);
    if (above) return true;
    if (!svDeclaresLike(k, like)) return false;
    fcSetAdd(roots, k->name);
    return true;
}

/* the family of the member `m` (see above) as a set of class names in t; *inPrelude: one of them is a class of a prelude */
static FcDict* svMemberFamily(SvIndex* x, const SvMember* m, bool* inPrelude) {
    FcCtx* t = x->lang->tmp;
    FcDict* family = fcDictNew(t, FC_KEY_STR);
    FcDict rootSet, visiting;
    bool grew = true;
    *inPrelude = false;
    fcDictInit(t, &rootSet, FC_KEY_STR);
    fcDictInit(t, &visiting, FC_KEY_STR);
    if (m->kind != SM_METHOD && m->kind != SM_PROPERTY) { fcSetAdd(family, m->owner); return family; }
    svMemberRoots(x, m->owner, m, &rootSet, &visiting, 0);
    fcSetAdd(family, m->owner);
    while (grew) {
        grew = false;
        FC_DICT_EACH(&x->classes, e) {
            SvClass* k = (SvClass*)e->value;
            FcDict mine;
            bool meets = false;
            if (fcDictHas(family, k->name)) continue;
            if (!svDeclaresLike(k, m)) continue;
            fcDictInit(t, &mine, FC_KEY_STR);
            svMemberRoots(x, k->name, m, &mine, &visiting, 0);
            FC_DICT_EACH(&mine, r) if (fcDictHas(&rootSet, r->key)) meets = true;
            if (!meets) continue;
            FC_DICT_EACH(&mine, r) if (fcSetAdd(&rootSet, r->key)) grew = true;
            if (fcSetAdd(family, k->name)) grew = true;
        }
    }
    FC_DICT_EACH(family, e) { SvClass* k = svClassGet(x, (const char*)e->key); if (k && k->preludeName) *inPrelude = true; }
    return family;
}

/* gives a resolved method or property its family (when `hierarchy`) */
static void svWithFamily(SvIndex* x, SvResolved* r, bool hierarchy) {
    if (!r || !hierarchy || !r->member || r->localTok >= 0) return;
    r->family = svMemberFamily(x, r->member, &r->familyInPrelude);
    if (fcDictCount(r->family) <= 1) r->family = NULL;
}

static bool svSameDecl(const SvResolved* a, const char* aDoc, const SvResolved* b, const char* bDoc) {
    const char* fa;
    const char* fb;
    if (a->localTok >= 0 || b->localTok >= 0) return a->localTok == b->localTok && svSamePath(aDoc, bDoc);   /* (a local: only in its document) */
    if (b->family && a->member && b->member && a->member->kind == b->member->kind && a->member->paramCount == b->member->paramCount
        && strcmp(a->member->name, b->member->name) == 0 && fcDictHas(b->family, a->member->owner)) return true;
    if (a->text || b->text || a->include || b->include) return false;
    if ((a->member != NULL) != (b->member != NULL) || (a->cls != NULL) != (b->cls != NULL) || (a->prelude != NULL) != (b->prelude != NULL)) return false;
    fa = svDeclFileKey(a, aDoc);
    fb = svDeclFileKey(b, bDoc);
    if (!fa || !fb || !(a->prelude ? strcmp(fa, fb) == 0 : svSamePath(fa, fb))) return false;
    if (a->member) return a->member->kind == b->member->kind && a->member->declLine == b->member->declLine && strcmp(a->member->name, b->member->name) == 0
                          && strcmp(a->member->owner, b->member->owner) == 0;
    if (a->cls) return a->cls->declLine == b->cls->declLine && strcmp(a->cls->name, b->cls->name) == 0;
    return a->line == b->line;
}

/* every identifier `name` of the index that resolves to `target` (found in the document `targetDoc`), as {"path","offset","line","column","length"} */
static int svEmitOccurrences(SvIndex* x, const char* path, const char* name, const SvResolved* target, const char* targetDoc, FcBuf* b, int n) {
    int i;
    for (i = 0; i < x->ntok; i++) {
        const FcToken* tk = SVT(x, i);
        SvResolved* r;
        if (tk->type != TT_Identifier || strcmp(tk->lexeme, name) != 0) continue;
        r = svResolveSymbol(x, svTokenOffset(x, i));
        if (!r || !svSameDecl(r, path, target, targetDoc)) continue;
        if (n++) fcBufChar(b, ',');
        fcBufStr(b, "{\"path\":");
        svJsonEsc(b, path);
        fcBufFmt(b, ",\"offset\":%d,\"line\":%d,\"column\":%d,\"length\":%d}", svTokenOffset(x, i), tk->line, tk->column, tk->length);
    }
    return n;
}

/* whether a text contains the (ASCII) name at all; a name with other letters: always (no filter) */
static bool svTextHasName(const SvText* t, const char* name) {
    int n = (int)strlen(name), i, k;
    for (k = 0; k < n; k++) if ((unsigned char)name[k] >= 0x80) return true;
    for (i = 0; i + n <= t->len; i++) {
        for (k = 0; k < n && t->p[i + k] == (uint16_t)(unsigned char)name[k]; k++) { }
        if (k == n) return true;
    }
    return false;
}

/* the index of the file `at` of a project as if it were the document: the other files around it (the open documents' texts), then the files of the
 * libraries it imports - what svDocIndex gives a document of the project */
static SvIndex* svProjectFileIndex(SvServer* S, SvProject* p, int at) {
    FcCtx* t = S->lang.tmp;
    SvText* me = svOverlay(S, &p->files[at]);
    FcList* imports = fcListNew(t);
    SvFile* files;
    int cap = p->nfiles + 1, n = 0, i, k;
    for (i = 0; i < p->nlibs; i++) cap += p->libs[i].nfiles;
    files = (SvFile*)fcAlloc(t, sizeof(SvFile) * (size_t)cap);
    svTextImports(me, t, imports);
    for (i = 0; i < p->nfiles; i++) {
        SvText* o;
        if (i == at || svSamePath(p->files[i].path, p->files[at].path)) continue;
        o = svOverlay(S, &p->files[i]);
        files[n].path = fcStr(t, p->files[i].path); files[n].text = o->p; files[n].len = o->len;
        n++;
        svTextImports(o, t, imports);
    }
    for (i = 0; i < p->nlibs; i++) {
        bool imported = false;
        for (k = 0; k < imports->count; k++) if (svEqIC((const char*)imports->items[k], p->libs[i].import)) imported = true;
        if (!imported) continue;
        for (k = 0; k < p->libs[i].nfiles; k++) {
            SvText* o = svOverlay(S, &p->libs[i].files[k]);
            files[n].path = fcStr(t, p->libs[i].files[k].path); files[n].text = o->p; files[n].len = o->len;
            n++;
        }
    }
    return svBuild(&S->lang, me->p, me->len, NULL, files, n);
}

/* the index of the file `at` of the library `lib` of a project as if it were a document of the library: the other files of the library around it,
 * then the files of the other libraries its files import */
static SvIndex* svLibraryFileIndex(SvServer* S, SvProject* p, SvPLib* lib, int at) {
    FcCtx* t = S->lang.tmp;
    SvText* me = svOverlay(S, &lib->files[at]);
    FcList* imports = fcListNew(t);
    SvFile* files;
    int cap = lib->nfiles + 1, n = 0, i, k;
    for (i = 0; i < p->nlibs; i++) cap += p->libs[i].nfiles;
    files = (SvFile*)fcAlloc(t, sizeof(SvFile) * (size_t)cap);
    svTextImports(me, t, imports);
    for (i = 0; i < lib->nfiles; i++) {
        SvText* o;
        if (i == at) continue;
        o = svOverlay(S, &lib->files[i]);
        files[n].path = fcStr(t, lib->files[i].path); files[n].text = o->p; files[n].len = o->len;
        n++;
        svTextImports(o, t, imports);
    }
    for (i = 0; i < p->nlibs; i++) {
        bool imported = false;
        if (&p->libs[i] == lib) continue;
        for (k = 0; k < imports->count; k++) if (svEqIC((const char*)imports->items[k], p->libs[i].import)) imported = true;
        if (!imported) continue;
        for (k = 0; k < p->libs[i].nfiles; k++) {
            SvText* o = svOverlay(S, &p->libs[i].files[k]);
            files[n].path = fcStr(t, p->libs[i].files[k].path); files[n].text = o->p; files[n].len = o->len;
            n++;
        }
    }
    return svBuild(&S->lang, me->p, me->len, NULL, files, n);
}

/* the library of the project `p` one of whose files is `path`; NULL: none */
static SvPLib* svLibraryOfFile(SvProject* p, const char* path) {
    int i, k;
    if (!p || !path) return NULL;
    for (i = 0; i < p->nlibs; i++)
        for (k = 0; k < p->libs[i].nfiles; k++) if (svSamePath(p->libs[i].files[k].path, path)) return &p->libs[i];
    return NULL;
}

/* whether `path` is one of the files of the project `p` itself */
static bool svProjectHasFile(SvProject* p, const char* path) {
    int i;
    if (!p || !path) return false;
    for (i = 0; i < p->nfiles; i++) if (svSamePath(p->files[i].path, path)) return true;
    return false;
}

/* the places of `target` (the declaration under the offset of the document) in the document and in the other files of its project: a JSON array;
 * *count their number. With `libraries` (rename, refused before when a declaration is outside the solution): also the files of the libraries that
 * are projects of the solution (`inSolution` of a library of the `project` message) and the files of the other projects the client sent that use
 * one of them - a declaration of such a library is renamed everywhere in the solution the server knows. */
static void svProjectReferencesIn(SvServer* S, SvDoc* d, SvIndex* x, const SvResolved* target, const char* name, FcBuf* b, int* count, bool libraries) {
    SvProject* p = svFindProject(S, d->project);
    FcCtx* t = S->lang.tmp;
    FcDict seen;
    int i, k, q, n = 0;
    fcBufChar(b, '[');
    fcDictInit(t, &seen, FC_KEY_STR);
    if (target && name && !target->include && (!target->text || target->localTok >= 0)) {
        n = svEmitOccurrences(x, d->path, name, target, d->path, b, n);
        fcSetAdd(&seen, svCanonicalKey(t, d->path));
        if (p && target->localTok < 0) {
            for (i = 0; i < p->nfiles; i++) {
                SvIndex* other;
                if (!fcSetAdd(&seen, svCanonicalKey(t, p->files[i].path)) || !svTextHasName(svOverlay(S, &p->files[i]), name)) continue;
                other = svProjectFileIndex(S, p, i);
                n = svEmitOccurrences(other, p->files[i].path, name, target, d->path, b, n);
                svIndexFree(&S->lang, other);
            }
            if (libraries) {
                for (k = 0; k < p->nlibs; k++) {
                    SvPLib* lib = &p->libs[k];
                    if (!lib->inSolution) continue;
                    for (i = 0; i < lib->nfiles; i++) {
                        SvIndex* other;
                        if (!fcSetAdd(&seen, svCanonicalKey(t, lib->files[i].path)) || !svTextHasName(svOverlay(S, &lib->files[i]), name)) continue;
                        other = svLibraryFileIndex(S, p, lib, i);
                        n = svEmitOccurrences(other, lib->files[i].path, name, target, d->path, b, n);
                        svIndexFree(&S->lang, other);
                    }
                }
                /* the other projects of the solution that use a library of it that this project has (or this project, a library) */
                for (q = 0; q < S->nprojects; q++) {
                    SvProject* o = S->projects[q];
                    bool uses = false;
                    if (o == p) continue;
                    for (k = 0; k < o->nlibs && !uses; k++) {
                        if (p->ownImport && p->projectFile && o->libs[k].projectFile && svSamePath(o->libs[k].projectFile, p->projectFile)) uses = true;
                        for (i = 0; i < p->nlibs && !uses; i++)
                            if (p->libs[i].inSolution && p->libs[i].projectFile && o->libs[k].projectFile && svSamePath(p->libs[i].projectFile, o->libs[k].projectFile)) uses = true;
                    }
                    if (!uses) continue;
                    for (i = 0; i < o->nfiles; i++) {
                        SvIndex* other;
                        if (!fcSetAdd(&seen, svCanonicalKey(t, o->files[i].path)) || !svTextHasName(svOverlay(S, &o->files[i]), name)) continue;
                        other = svProjectFileIndex(S, o, i);
                        n = svEmitOccurrences(other, o->files[i].path, name, target, d->path, b, n);
                        svIndexFree(&S->lang, other);
                    }
                }
            }
        }
    }
    fcBufChar(b, ']');
    if (count) *count = n;
}
static void svProjectReferences(SvServer* S, SvDoc* d, SvIndex* x, const SvResolved* target, const char* name, FcBuf* b, int* count) {
    svProjectReferencesIn(S, d, x, target, name, b, count, false);
}

/* where a class of the index is declared, for a refusal: NULL inside the solution (the document, a file of the project, a library of the
 * solution, an #include), else a text for the message: "the package 'x'" / "the library 'y', which is not a project of the solution" */
static const char* svOutsideSolution(SvServer* S, SvProject* p, const char* prelude, const char* file) {
    FcCtx* t = S->lang.tmp;
    SvPLib* lib;
    if (prelude) return strcmp(prelude, "standard") == 0 ? "the standard library" : fcFmt(t, "the package '%s'", prelude);
    if (!file || svProjectHasFile(p, file)) return NULL;
    lib = svLibraryOfFile(p, file);
    if (lib && !lib->inSolution) return fcFmt(t, "the library '%s', which is not a project of the solution", lib->name ? lib->name : lib->import);
    return NULL;
}

/* why the declaration `target` (named `name`) cannot be renamed (refused: it is declared outside the solution, or a method or property that it
 * overrides or implements is); NULL: it can */
static const char* svRenameRefusal(SvServer* S, SvDoc* d, SvIndex* x, SvResolved* target, const char* name) {
    FcCtx* t = S->lang.tmp;
    SvProject* p = svFindProject(S, d->project);
    const char* where;
    if (target->localTok >= 0 || target->include) return NULL;
    where = svOutsideSolution(S, p, target->prelude, target->file);
    if (where) return fcFmt(t, "'%s' is declared in %s - only names declared in the solution can be renamed", name, where);
    if (target->member && (target->member->kind == SM_METHOD || target->member->kind == SM_PROPERTY)) {
        bool inPrelude;
        FcDict* family = svMemberFamily(x, target->member, &inPrelude);
        int pass;
        /* named: an interface it implements, else a class it overrides, else any other of its family */
        for (pass = 0; pass < 3; pass++)
            FC_DICT_EACH(family, e) {
                SvClass* k = svClassGet(x, (const char*)e->key);
                const char* how;
                if (!k || strcmp(k->name, target->member->owner) == 0) continue;
                if (pass == 0 && !k->isInterface) continue;
                if (pass == 1 && !svDerivesFrom(x, target->member->owner, k->name)) continue;
                where = svOutsideSolution(S, p, k->preludeName, k->source ? k->source->filePath : NULL);
                if (!where) continue;
                how = pass == 0 ? "implements" : pass == 1 ? "overrides" : "belongs with (an override or implementation of the same member)";
                return fcFmt(t, "'%s' %s '%s.%s', which is declared in %s - renaming it would break that; only names declared in the solution can be renamed",
                             name, how, k->name, name, where);
            }
    }
    return NULL;
}

/* a name a declaration can get: a letter or `_`, then letters, digits, `_` - not a keyword */
static bool svIsNewName(const char* s) {
    const unsigned char* c = (const unsigned char*)s;
    if (!s || !*s || (*c >= '0' && *c <= '9')) return false;
    for (; *c; c++) if (!(isalnum(*c) || *c == '_' || *c >= 0x80)) return false;
    return !fcIsKeyword(s);
}

/* rename: the declaration under `offset` and every place of it in the project - or null (no name there, a name of a prelude, an #include, a lambda
 * parameter, a generated class) */
static void svRename(SvServer* S, SvDoc* d, SvIndex* x, int offset, const char* newName, bool hierarchy, FcBuf* b) {
    SvResolved* target = svResolveSymbol(x, offset);
    int idStart, n = 0;
    const char* name = svReadIdentifierAt(x, offset, &idStart);
    FcBuf places = {0};
    const char* refusal;
    svWithFamily(x, target, hierarchy);
    if (!target || !name || target->include || (target->text && target->localTok < 0) || (!target->prelude && target->line <= 0) || (target->cls && target->cls->isGenerated)) {
        fcBufStr(b, "null");
        return;
    }
    if ((refusal = svRenameRefusal(S, d, x, target, name)) != NULL) {
        fcBufStr(b, "{\"name\":");
        svJsonEsc(b, name);
        fcBufStr(b, ",\"newName\":");
        svJsonEsc(b, newName);
        fcBufChar(b, ',');
        svTargetJson(S, d, target, b);
        fcBufStr(b, ",\"count\":0,\"edits\":[],\"refused\":");
        svJsonEsc(b, refusal);
        fcBufChar(b, '}');
        return;
    }
    fcBufStr(&places, "");
    svProjectReferencesIn(S, d, x, target, name, &places, &n, true);
    fcBufStr(b, "{\"name\":");
    svJsonEsc(b, name);
    fcBufStr(b, ",\"newName\":");
    svJsonEsc(b, newName);
    fcBufChar(b, ',');
    svTargetJson(S, d, target, b);
    fcBufFmt(b, ",\"count\":%d,\"edits\":%s}", n, places.p);
    fcBufFree(&places);
}

static int svCmpClassLine(const void* a, const void* b) {
    const SvClass* p = *(const SvClass* const*)a;
    const SvClass* q = *(const SvClass* const*)b;
    return p->declLine - q->declLine;
}
static void svSymbols(SvServer* S, SvIndex* x, FcBuf* b) {
    FcCtx* t = S->lang.tmp;
    FcList* own = fcListNew(t);
    int i, k, n = 0;
    FC_DICT_EACH(&x->classes, e) { SvClass* c = (SvClass*)e->value; if (c->source == x && c->declLine > 0) fcListAdd(t, own, c); }
    if (own->count > 1) qsort(own->items, (size_t)own->count, sizeof(void*), svCmpClassLine);
    fcBufChar(b, '[');
    FC_DICT_EACH(&x->namespaces, e) {
        for (i = 0; i < x->nsRanges->count; i++) {
            SvNsRange* r = (SvNsRange*)x->nsRanges->items[i];
            if (strcmp(r->name, (const char*)e->key) != 0) continue;
            if (n++) fcBufChar(b, ',');
            fcBufStr(b, "{\"name\":");
            svJsonEsc(b, r->name);
            fcBufFmt(b, ",\"kind\":\"namespace\",\"offset\":%d,\"children\":[]}", r->start);
            break;
        }
    }
    for (i = 0; i < own->count; i++) {
        SvClass* c = (SvClass*)own->items[i];
        int m = 0;
        if (n++) fcBufChar(b, ',');
        fcBufStr(b, "{\"name\":");
        svJsonEsc(b, c->name);
        fcBufFmt(b, ",\"kind\":\"%s\",\"line\":%d,\"children\":[", c->isInterface ? "interface" : "class", c->declLine);
        for (k = 0; k < c->members->count; k++) {
            SvMember* mb = (SvMember*)c->members->items[k];
            SvResolved r;
            if (mb->source != x) continue;
            memset(&r, 0, sizeof r);
            r.member = mb;
            if (m++) fcBufChar(b, ',');
            fcBufStr(b, "{\"name\":");
            svJsonEsc(b, mb->name);
            fcBufFmt(b, ",\"kind\":\"%s\",\"line\":%d,\"detail\":", mb->kind == SM_METHOD ? "method" : mb->kind == SM_CONSTRUCTOR ? "constructor" : mb->kind == SM_PROPERTY ? "property" : "field", mb->declLine);
            svJsonEsc(b, svHeader(t, &r));
            fcBufStr(b, "}");
        }
        fcBufStr(b, "]}");
    }
    FC_DICT_EACH(&x->enumMembers, e) {
        void* line;
        if (fcDictHas(&x->enumPreludes, e->key) || fcDictHas(&x->enumFiles, e->key) || !fcDictTry(&x->enumDeclLines, e->key, &line)) continue;
        if (n++) fcBufChar(b, ',');
        fcBufStr(b, "{\"name\":");
        svJsonEsc(b, (const char*)e->key);
        fcBufFmt(b, ",\"kind\":\"enum\",\"line\":%d,\"children\":[]}", (int)(intptr_t)line);
    }
    fcBufChar(b, ']');
}

static void svFolding(SvIndex* x, FcBuf* b) {
    int* stack = (int*)malloc(sizeof(int) * (size_t)(x->ntok + 1));
    int sp = 0, i, n = 0, line;
    fcBufChar(b, '[');
    for (i = 0; i < x->ntok; i++) {
        if (SVTY(x, i) == TT_LBrace) stack[sp++] = i;
        else if (SVTY(x, i) == TT_RBrace && sp > 0) {
            int open = stack[--sp];
            if (SVT(x, i)->line > SVT(x, open)->line) {
                if (n++) fcBufChar(b, ',');
                fcBufFmt(b, "{\"start\":%d,\"end\":%d,\"kind\":\"block\"}", SVT(x, open)->line, SVT(x, i)->line);
            }
        }
    }
    free(stack);
    /* comment runs and #if ... #endif, by lines */
    {
        int runStart = 0, ifStack[64], ifs = 0;
        for (line = 1; line <= x->nLines + 1; line++) {
            bool comment = false;
            if (line <= x->nLines) {
                int s = x->lineStarts[line - 1], e = line < x->nLines ? x->lineStarts[line] : x->srcLen;
                while (s < e && fcIsWhiteSpace(x->src[s])) s++;
                comment = s + 1 < e && x->src[s] == '/' && x->src[s + 1] == '/';
                if (s < e && x->src[s] == '#') {
                    if (s + 3 <= e && x->src[s + 1] == 'i' && x->src[s + 2] == 'f' && (s + 3 == e || !svNavIdent(x->src[s + 3]))) { if (ifs < 64) ifStack[ifs++] = line; }
                    else if (s + 6 <= e && x->src[s + 1] == 'e' && x->src[s + 2] == 'n' && x->src[s + 3] == 'd' && x->src[s + 4] == 'i' && x->src[s + 5] == 'f' && ifs > 0) {
                        int from = ifStack[--ifs];
                        if (n++) fcBufChar(b, ',');
                        fcBufFmt(b, "{\"start\":%d,\"end\":%d,\"kind\":\"region\"}", from, line);
                    }
                }
            }
            if (comment && !runStart) runStart = line;
            if (!comment && runStart) {
                if (line - 1 > runStart) { if (n++) fcBufChar(b, ','); fcBufFmt(b, "{\"start\":%d,\"end\":%d,\"kind\":\"comment\"}", runStart, line - 1); }
                runStart = 0;
            }
        }
    }
    fcBufChar(b, ']');
}

/* "declarations": where the type declarations of the document stand, for a refactoring that moves them into files of their own (spark: Split into class
 * files) - docs/spec/FORGE_SERVE.md. Walked on the tokens (strings, comments and nested braces are no problem): the top of the file and the blocks of
 * `namespace` are searched, the bodies of classes and functions are jumped over.
 *   {"items":[{"kind","name","start","commentStart","end","namespaces":[{"name","start","open","close"}]}],
 *    "directives":[{"name","start","end"}], "conditional":bool}
 * kind: class, actor, record, interface, enum, unit, extension (`class extends X {}`, name ""). start: the first token of the declaration - its attributes
 * `[Keep]`, `flag`, `prefixed` too; commentStart: where the comment lines directly above it begin (no empty line between; start when there are none); end:
 * after the closing `}` (a unit without a body: after its symbol). namespaces: the blocks around it, the outermost first - `start` the `namespace` keyword,
 * `open` the `{`, `close` the `}`, offsets in UTF-16 units. directives: the lines `#import`, `#include`, `#using`, `#define`, `#undef` outside of every
 * brace (start of the line, end before the line break). conditional: the file has `#if`, `#ifdef`, `#ifndef`, `#elif`, `#else` or `#endif` lines (what
 * the walk cannot tell is in or out). */
typedef struct SvDeclNs { int start, open, close, closeTok; const char* name; } SvDeclNs;
static bool svDeclWord(SvIndex* x, int i, const char* w) { return i < x->ntok && SVTY(x, i) == TT_Identifier && strcmp(SVT(x, i)->lexeme, w) == 0; }
static int svTokenEnd(SvIndex* x, int i) { return svTokenOffset(x, i) + SVT(x, i)->length; }
/* the declaration that starts at token j (after its attributes): its kind, the token of its name (-1: none) and its last token; false: none */
static bool svDeclHead(SvIndex* x, int j, bool top, const char** kind, int* nameTok, int* endTok) {
    int k, open;
    *nameTok = -1;
    if (j >= x->ntok) return false;
    if (SVTY(x, j) == TT_Class && j + 1 < x->ntok && SVTY(x, j + 1) == TT_Extends) { *kind = "extension"; k = j + 1; }
    else if (SVTY(x, j) == TT_Class || SVTY(x, j) == TT_Actor || SVTY(x, j) == TT_Interface || SVTY(x, j) == TT_Enum
             || (svDeclWord(x, j, "record") && j + 2 < x->ntok && SVTY(x, j + 1) == TT_Identifier && (SVTY(x, j + 2) == TT_LBrace || SVTY(x, j + 2) == TT_Colon || SVTY(x, j + 2) == TT_Lt))) {
        *kind = SVTY(x, j) == TT_Class ? "class" : SVTY(x, j) == TT_Actor ? "actor" : SVTY(x, j) == TT_Interface ? "interface" : SVTY(x, j) == TT_Enum ? "enum" : "record";
        if (j + 1 >= x->ntok || SVTY(x, j + 1) != TT_Identifier) return false;
        *nameTok = j + 1;
        k = j + 1;
    } else if (svDeclWord(x, j, "flag") && j + 2 < x->ntok && SVTY(x, j + 1) == TT_Enum && SVTY(x, j + 2) == TT_Identifier) {
        *kind = "enum"; *nameTok = j + 2; k = j + 2;
    } else if (top && (svDeclWord(x, j, "unit") || ((svDeclWord(x, j, "prefixed") || svDeclWord(x, j, "unprefixed")) && svDeclWord(x, j + 1, "unit")))) {
        int u = svDeclWord(x, j, "unit") ? j : j + 1;
        if (!(u + 3 < x->ntok && SVTY(x, u + 1) == TT_Identifier && SVTY(x, u + 2) == TT_Colon && SVT(x, u + 3)->lexeme && isalpha((unsigned char)SVT(x, u + 3)->lexeme[0]))) return false;
        *kind = "unit"; *nameTok = u + 1;
        if (u + 4 < x->ntok && SVTY(x, u + 4) == TT_LBrace) { *endTok = svMatchBrace(x, u + 4); return true; }
        *endTok = u + 3;
        return true;
    } else return false;
    for (open = k; open < x->ntok && SVTY(x, open) != TT_LBrace && SVTY(x, open) != TT_Eof; open++) { }
    if (open >= x->ntok || SVTY(x, open) != TT_LBrace) return false;
    *endTok = svMatchBrace(x, open);
    return SVTY(x, *endTok) == TT_RBrace;
}
/* where the comment lines directly above the token `first` start (no empty line between them and the declaration; `first`'s offset when there are none) */
static int svCommentStart(SvIndex* x, int first) {
    int g0 = first > 0 ? svTokenEnd(x, first - 1) : 0, g1 = svTokenOffset(x, first), k = g0, run = -1, a;
    while (k < g1 && x->src[k] != '\n') k++;
    if (k >= g1) return g1;
    a = k + 1;
    while (a < g1) {
        int e = a;
        bool blank = true;
        while (e < g1 && x->src[e] != '\n') { if (!fcIsWhiteSpace(x->src[e])) blank = false; e++; }
        if (blank) { if (e < g1) run = -1; } else if (run < 0) run = a;   /* (the last piece is the indentation of the declaration itself) */
        a = e + 1;
    }
    return run >= 0 ? run : g1;
}
static void svDeclarations(SvIndex* x, FcBuf* b) {
    SvDeclNs stack[32];
    int sp = 0, i = 0, n = 0, d = 0, depth = 0, k;
    bool conditional = false;
    FcBuf dirs = {0};
    fcBufStr(&dirs, "");
    fcBufStr(b, "{\"items\":[");
    while (i < x->ntok && SVTY(x, i) != TT_Eof) {
        int first = i, j, endTok, nameTok;
        const char* kind;
        while (sp > 0 && stack[sp - 1].closeTok < i) sp--;
        if (SVTY(x, i) == TT_Hash && i + 1 < x->ntok && (i == 0 || SVT(x, i)->newlineBefore || SVT(x, i)->line != SVT(x, i - 1)->line)) {
            const char* w = SVT(x, i + 1)->lexeme ? SVT(x, i + 1)->lexeme : "";
            if (SVTY(x, i + 1) == TT_If || SVTY(x, i + 1) == TT_Else || !strcmp(w, "ifdef") || !strcmp(w, "ifndef") || !strcmp(w, "elif") || !strcmp(w, "endif")) conditional = true;
            else if (depth == 0 && sp == 0 && (!strcmp(w, "import") || !strcmp(w, "include") || !strcmp(w, "using") || !strcmp(w, "define") || !strcmp(w, "undef"))) {
                int a = svTokenOffset(x, i), e = a;
                while (a > 0 && x->src[a - 1] != '\n') a--;
                while (e < x->srcLen && x->src[e] != '\n' && x->src[e] != '\r') e++;
                if (d++) fcBufChar(&dirs, ',');
                fcBufStr(&dirs, "{\"name\":"); svJsonEsc(&dirs, w); fcBufFmt(&dirs, ",\"start\":%d,\"end\":%d}", a, e);
            }
            i++;
            continue;
        }
        if (SVTY(x, i) == TT_Namespace) {
            int m = i + 1;
            const char* name;
            if (m < x->ntok && SVTY(x, m) == TT_Identifier) {
                name = SVT(x, m)->lexeme;
                m++;
                while (m + 1 < x->ntok && SVTY(x, m) == TT_Dot && SVTY(x, m + 1) == TT_Identifier) { name = fcFmt(x->c, "%s.%s", name, SVT(x, m + 1)->lexeme); m += 2; }
                if (m < x->ntok && SVTY(x, m) == TT_LBrace && sp < 32) {
                    int close = svMatchBrace(x, m);
                    stack[sp].start = svTokenOffset(x, i); stack[sp].open = svTokenOffset(x, m); stack[sp].close = svTokenOffset(x, close); stack[sp].closeTok = close; stack[sp].name = name;
                    sp++;
                    i = m + 1;
                    continue;
                }
            }
            i++;
            continue;
        }
        j = i;
        if (SVTY(x, j) == TT_LBracket && j + 1 < x->ntok && SVTY(x, j + 1) == TT_Identifier) {
            while (j < x->ntok && SVTY(x, j) == TT_LBracket) {
                int close = j, bd = 0;
                for (; close < x->ntok; close++) {
                    if (SVTY(x, close) == TT_LBracket) bd++;
                    else if (SVTY(x, close) == TT_RBracket && --bd == 0) break;
                }
                j = close + 1;
            }
        } else if (svDeclWord(x, i, "prefixed") || svDeclWord(x, i, "unprefixed") || svDeclWord(x, i, "flag")) j = i;
        if (svDeclHead(x, j, depth == 0 && sp == 0, &kind, &nameTok, &endTok)) {
            if (n++) fcBufChar(b, ',');
            fcBufStr(b, "{\"kind\":\""); fcBufStr(b, kind); fcBufStr(b, "\",\"name\":");
            svJsonEsc(b, nameTok >= 0 ? SVT(x, nameTok)->lexeme : "");
            fcBufFmt(b, ",\"start\":%d,\"commentStart\":%d,\"end\":%d,\"namespaces\":[", svTokenOffset(x, first), svCommentStart(x, first), svTokenEnd(x, endTok));
            for (k = 0; k < sp; k++) {
                if (k) fcBufChar(b, ',');
                fcBufStr(b, "{\"name\":"); svJsonEsc(b, stack[k].name);
                fcBufFmt(b, ",\"start\":%d,\"open\":%d,\"close\":%d}", stack[k].start, stack[k].open, stack[k].close);
            }
            fcBufStr(b, "]}");
            i = endTok + 1;
            continue;
        }
        if (SVTY(x, i) == TT_LBrace) { i = svMatchBrace(x, i) + 1; continue; }
        if (j > i) { i = j; continue; }   /* (attributes of something that is not a declaration of a type: past them) */
        i++;
    }
    (void)depth;
    fcBufStr(b, "],\"directives\":[");
    fcBufStr(b, dirs.p ? dirs.p : "");
    fcBufFmt(b, "],\"conditional\":%s}", conditional ? "true" : "false");
    fcBufFree(&dirs);
}

/* "inactive": the lines that #if/#elif/#else leave out (the #define/#undef of the file above them count), as runs [{"start","end"}] (lines from 1;
 * the directives themselves are not part of a run) - a code editor greys them. The symbols: those of a VM run on this machine (fcSymbolsForHost), or of
 * `target` (a native target, as a build for it: its symbols, `native`, the word, the widths - pjLink), or exactly `symbols`; `defines` (the project's)
 * on top. An #if the preprocessor cannot read ends the answer there (the runs before it). A `target` that is not known is `params`. */
static bool svInactiveSymbols(FcCtx* t, FcJson* params, FcList* symbols) {
    FcJson* list = params ? fcJsonGet(params, "symbols") : NULL;
    FcJson* defines = params ? fcJsonGet(params, "defines") : NULL;
    const char* target = params ? svJStr(params, "target") : NULL;
    int i;
    if ((list && list->kind != FJ_ARR && list->kind != FJ_NULL) || (defines && defines->kind != FJ_ARR && defines->kind != FJ_NULL)
        || (params && fcJsonGet(params, "target") && fcJsonGet(params, "target")->kind != FJ_NULL && !target)) return false;
    if (list && list->kind == FJ_ARR) {
        for (i = 0; i < list->items->count; i++) {
            FcJson* v = (FcJson*)list->items->items[i];
            if (v->kind != FJ_STR) return false;
            if (v->s[0]) fcSymbolsAdd(t, symbols, v->s);
        }
    } else if (target) {
        const FgTarget* g = fgTargetNamed(target);
        if (!g) return false;
        for (i = 0; i < g->symbolCount; i++) fcSymbolsAdd(t, symbols, g->symbols[i]);
        fcSymbolsAdd(t, symbols, "native");
        if (g->floatWidth == 32) fcSymbolsAdd(t, symbols, "float32");
        if (g->intWidth == 32) fcSymbolsAdd(t, symbols, "int32");
        if (g->intWidth == 16) fcSymbolsAdd(t, symbols, "int16");
        fcSymbolsAdd(t, symbols, fcFmt(t, "word%d", g->wordWidth));
    } else fcSymbolsForHost(t, symbols);
    if (defines && defines->kind == FJ_ARR)
        for (i = 0; i < defines->items->count; i++) {
            FcJson* v = (FcJson*)defines->items->items[i];
            if (v->kind != FJ_STR) return false;
            if (v->s[0]) fcSymbolsAdd(t, symbols, v->s);
        }
    return true;
}
static void svInactiveEmit(FcBuf* b, int* n, int from, int to) {
    if (to < from) return;
    if ((*n)++) fcBufChar(b, ',');
    fcBufFmt(b, "{\"start\":%d,\"end\":%d}", from, to);
}
static bool svInactive(SvIndex* x, FcJson* params, FcBuf* b) {
    FcCtx t;
    FcCondState cond = {0};
    int line, n = 0, runStart = 0;
    fcCtxInit(&t);
    if (!svInactiveSymbols(&t, params, t.symbols)) { fcCtxFree(&t); return false; }
    fcBufChar(b, '[');
    FC_TRY(&t) {
        for (line = 1; line <= x->nLines; line++) {
            int s = x->lineStarts[line - 1], e = line < x->nLines ? x->lineStarts[line] : x->srcLen;
            FcSlice text, arg;
            const char* name = NULL;
            bool hasArg = false, directive = false, active;
            while (e > s && (x->src[e - 1] == '\n' || x->src[e - 1] == '\r')) e--;
            text.p = x->src + s;
            text.n = e - s;
            if (fcDirectiveLine(&t, text, &name, &arg, &hasArg) && !fcAsciiIEq(name, "error")) directive = fcCondTryHandle(&t, &cond, name, arg, line, t.symbols);
            active = fcCondActive(&cond);
            if (!directive && !active && !runStart) runStart = line;
            if ((directive || active) && runStart) { svInactiveEmit(b, &n, runStart, line - 1); runStart = 0; }
        }
        if (runStart) svInactiveEmit(b, &n, runStart, x->nLines);
    } FC_CATCH(&t) {
    } FC_END_TRY;
    fcBufChar(b, ']');
    free(cond.frames);
    fcCtxFree(&t);
    return true;
}

/* "hierarchy" of references (scope project) and rename: overrides and implementations belong to it - true unless the request says false */
static bool svHierarchy(FcJson* params) {
    FcJson* v = params ? fcJsonGet(params, "hierarchy") : NULL;
    return !(v && v->kind == FJ_BOOL && !v->b);
}

static void svNavRequest(SvServer* S, SvDoc* d, const char* method, int offset, FcJson* params, FcBuf* b) {
    SvIndex* x = svDocIndex(S, d);
    FcCtx* t = S->lang.tmp;
    if (strcmp(method, "hover") == 0) {
        SvResolved* r = svResolveSymbol(x, offset);
        if (!r || r->include) fcBufStr(b, "null"); else svSymbolJson(S, d, r, b);
    } else if (strcmp(method, "definition") == 0) {
        SvResolved* r = svResolveSymbol(x, offset);
        if (!r || r->line <= 0) fcBufStr(b, "null");
        else { fcBufChar(b, '{'); svTargetJson(S, d, r, b); fcBufChar(b, '}'); }
    } else if (strcmp(method, "signature") == 0) {
        int required = 0, paren = svFindOpenCall(x, offset, &required);
        SvResolved* r = paren >= 0 ? svResolveCall(x, paren, required) : NULL;
        if (!r) fcBufStr(b, "null");
        else {
            int i;
            fcBufFmt(b, "{\"paren\":%d,\"active\":%d,\"symbol\":", paren, required > 0 ? required - 1 : 0);
            svSymbolJson(S, d, r, b);
            fcBufStr(b, ",\"parameters\":[");
            if (r->member) for (i = 0; i < r->member->paramNames->count; i++) { if (i) fcBufChar(b, ','); svJsonEsc(b, (const char*)r->member->paramNames->items[i]); }
            fcBufStr(b, "]}");
        }
    } else if (strcmp(method, "references") == 0) {
        const char* scope = params ? svJStr(params, "scope") : NULL;
        if (scope && strcmp(scope, "project") == 0) {
            int idStart;
            const char* name = svReadIdentifierAt(x, offset, &idStart);
            SvResolved* target = svResolveSymbol(x, offset);
            svWithFamily(x, target, svHierarchy(params));
            svProjectReferences(S, d, x, target, name, b, NULL);
        } else svReferences(S, d, x, offset, b);
    } else if (strcmp(method, "rename") == 0) svRename(S, d, x, offset, svJStr(params, "newName"), svHierarchy(params), b);
    else if (strcmp(method, "symbols") == 0) svSymbols(S, x, b);
    else if (strcmp(method, "folding") == 0) svFolding(x, b);
    else if (strcmp(method, "declarations") == 0) svDeclarations(x, b);
    else if (strcmp(method, "inactive") == 0) { if (!svInactive(x, params, b)) fcBufStr(b, "[]"); }
    else fcBufStr(b, "null");
    (void)t;
}

/* PreludeSourceOf / PreludeTitleOf */
static void svPreludeSourceResult(SvServer* S, const char* name, FcBuf* b) {
    FcU16 text = {0};
    bool ok;
    FcCtx* t = S->lang.tmp;
    if (!name) { fcBufStr(b, "null"); return; }
    ok = strcmp(name, "standard") == 0 ? fcReadText(S->preludePath, &text) : svPreludeSourceOfImport(&S->lang, name, &text);
    if (!ok) { fcBufStr(b, "null"); fcU16Free(&text); return; }
    fcBufStr(b, "{\"title\":");
    svJsonEsc(b, strcmp(name, "standard") == 0 ? "Standard library (prelude)" : fcFmt(t, "Prelude '%s'", fcStartsWith(name, "pkg:") ? name + 4 : name));
    fcBufStr(b, ",\"text\":");
    svJsonEsc(b, fc8FromU16(t, text.p, text.len));
    fcBufChar(b, '}');
    fcU16Free(&text);
}

#ifndef SV_HAVE_MARKUP
static void svMarkupCompletion(SvServer* S, SvDoc* d, int offset, FcBuf* b) { (void)S; (void)d; (void)offset; fcBufStr(b, "{\"replaceStart\":0,\"items\":[]}"); }
#endif
