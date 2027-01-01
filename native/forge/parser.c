/* native/forge/parser.c - the parser: tokens -> the syntax tree (ast.h). A syntax error is thrown on the context (FC_ERR_PARSE). What the parser
 * has changed for a while (a flag, a scope) and must put back is an entry of a
 * cleanup stack on the parser: run when an error is caught inside the parser - only
 * AttributesBeforeClass catches one -, popped without running on the normal path, which puts things back itself. */

typedef enum FcCleanupKind { CL_IN_DO_BODY, CL_SUPPRESS_COLON, CL_CAPTURE_USES, CL_UNTIL_SINGLE, CL_CLASS_NAME, CL_EXTENSION_NAME, CL_MEMBER_WARNINGS } FcCleanupKind;
typedef struct FcCleanup { FcCleanupKind kind; int i; bool b; const void* p; } FcCleanup;

/* The names a body uses and does not declare itself at that place: the scopes are followed as ResolveStmt opens them, a name counts as its own from
 * the end of its declaration to the end of the block around it. What is free in a lambda or a thread inside is free here too, unless it is declared
 * around that place. */
typedef struct FcFreeNames {
    FcCtx* c;
    FcList* names;                  /* fc8: the free names in the order of their first free use */
    FcDict* words;                  /* free name -> FC_VALI: 1 used, 2 `taking`, 4 `handover` (what stands at its free uses) */
    FcDict* own;                    /* FcIdentifierExpr* that mean a name of the body (NULL: not wanted) */
    FcList* declared;               /* fc8, the innermost last; NULL begins a scope */
} FcFreeNames;
static void fcFreeInit(FcFreeNames* k, FcCtx* c, bool own);
static void fcFreeDeclareParams(FcFreeNames* k, FcList* parms);
static void fcFreeBody(FcFreeNames* k, FcBlockStmt* body);

typedef struct FcMemberWarning { int id; const char* text; int line; } FcMemberWarning;

typedef struct FcParser {
    FcCtx* ctx;
    FcToken* tokens;
    int count;
    int pos;
    const char* currentExternLib;
    FcList* usingNamespaces;
    const char* currentNamespace;
    const char* implicitNamespace;
    int namespaceDepth;
    const char* currentClassName;
    bool currentClassIsGeneric;
    int sourceIndex;
    const char* fileName;
    FcList* memberWarnings;      /* FcMemberWarning*, NULL outside of a member */
    const char* extensionClassName;
    FcList* ownerTypeParams;     /* the names of the type parameters of the class or the extension (`class extends T[]`: `T`) being parsed; NULL: none */
    FcList* withVarStack;        /* innermost last */
    int withCounter;
    int switchCounter;
    int bracketDepth;
    int suppressColonPostfixAtDepth;   /* FC_NULL_INT: none */
    FcList* enumDecls;
    FcList* hoistedInlineC;
    FcList* captureUses;         /* FcList* of FcCapture*, innermost last */
    FcList* clauseUntil;
    bool untilSingle;
    bool suppressShortLambda;
    bool inDoBody;
    int begun;                   /* (recover) the first token of the innermost statement or member being parsed */
    bool endNoted;               /* (recover) the end of the program inside a block is noted */
    FcList* braceArrayTokens;    /* token positions (intptr_t) */
    FcCleanup* cleanups;
    int cleanupCount, cleanupCap;
    /* patterns `x is of T y` (SPEC 6): those parsed (FcPattern*), whether a condition of an if/while is being parsed, the first token of the statement
     * a block parses now, and the declarations to put before it (a negated pattern whose 'if' leaves) */
    FcList* patterns;
    int patternCond;
    const FcToken* stmtListStart;
    FcList* pendingStmts;
    int patternTemps;
    bool recover;                /* an error ends the statement or the member it is in, not the program (FcCtx.recovered; the parser of a source, not that of a format string) */
    int mapSource;               /* the source for the keys of `map!T x`: sourceIndex, also in a format string */
} FcParser;
typedef struct FcPattern { FcIsOfExpr* e; const FcToken* tok; bool done; } FcPattern;

/* ---- the cleanup stack (the `finally` blocks) ---- */
static void pPushCleanup(FcParser* p, FcCleanupKind kind, int i, bool b, const void* ptr) {
    if (p->cleanupCount == p->cleanupCap) {
        int cap = p->cleanupCap ? p->cleanupCap * 2 : 16;
        FcCleanup* n = (FcCleanup*)fcAlloc(p->ctx, sizeof(FcCleanup) * (size_t)cap);
        if (p->cleanupCount) memcpy(n, p->cleanups, sizeof(FcCleanup) * (size_t)p->cleanupCount);
        p->cleanups = n;
        p->cleanupCap = cap;
    }
    p->cleanups[p->cleanupCount].kind = kind;
    p->cleanups[p->cleanupCount].i = i;
    p->cleanups[p->cleanupCount].b = b;
    p->cleanups[p->cleanupCount].p = ptr;
    p->cleanupCount++;
}
static void pRunCleanupsTo(FcParser* p, int depth) {
    while (p->cleanupCount > depth) {
        FcCleanup cl = p->cleanups[--p->cleanupCount];
        switch (cl.kind) {
            case CL_IN_DO_BODY: p->inDoBody = cl.b; break;
            case CL_SUPPRESS_COLON: p->suppressColonPostfixAtDepth = cl.i; break;
            case CL_CAPTURE_USES: p->captureUses->count--; break;
            case CL_UNTIL_SINGLE: p->untilSingle = cl.b; break;
            case CL_CLASS_NAME: p->currentClassName = (const char*)cl.p; p->currentClassIsGeneric = cl.b; p->ownerTypeParams = NULL; break;
            case CL_EXTENSION_NAME: p->extensionClassName = (const char*)cl.p; p->ownerTypeParams = NULL; break;
            case CL_MEMBER_WARNINGS: p->memberWarnings = (FcList*)cl.p; break;
        }
    }
}
static void pPopCleanup(FcParser* p) { p->cleanupCount--; }

/* ---- lists and nodes ---- */
#define C_ (p->ctx)
static FcList* L(FcParser* p) { return fcListNew(p->ctx); }
static void LA(FcParser* p, FcList* l, const void* item) { fcListAdd(p->ctx, l, (void*)item); }
static const char* S(FcParser* p, const char* fmt, ...) {
    FcBuf b = {0};
    va_list ap;
    char small[512];
    int n;
    va_start(ap, fmt);
    n = vsnprintf(small, sizeof small, fmt, ap);
    va_end(ap);
    if (n >= 0 && (size_t)n < sizeof small) return fcStr(p->ctx, small);
    {
        char* big = (char*)fcAlloc(p->ctx, (size_t)n + 1);
        va_start(ap, fmt);
        vsnprintf(big, (size_t)n + 1, fmt, ap);
        va_end(ap);
        (void)b;
        return big;
    }
}
static bool streq(const char* a, const char* b) { return a == b || (a && b && strcmp(a, b) == 0); }

static FcTypeRef* newTypeRef(FcParser* p, const char* baseName, int bitWidth, int pointerDepth) {
    FcTypeRef* t = (FcTypeRef*)fcAlloc(p->ctx, sizeof *t);
    t->baseName = baseName; t->bitWidth = bitWidth; t->pointerDepth = pointerDepth;
    return t;
}
static FcTypeRef* copyTypeRef(FcParser* p, const FcTypeRef* t) { return (FcTypeRef*)fcNodeDup(p->ctx, t, sizeof *t); }
static FcLambdaParam* newParam(FcParser* p, const char* name, FcTypeRef* type, FcList* ranks, FcExpr* def, bool byRef) {
    FcLambdaParam* lp = (FcLambdaParam*)fcAlloc(p->ctx, sizeof *lp);
    lp->name = name; lp->type = type; lp->arrayRanks = ranks; lp->defaultValue = def; lp->byRef = byRef;
    return lp;
}

static FcExpr* mkIdent(FcParser* p, int line, const char* name) { return (FcExpr*)FC_NEW(C_, FcIdentifierExpr, .h = {EK_IdentifierExpr, line}, .name = name); }
static FcExpr* mkMember(FcParser* p, int line, FcExpr* target, const char* name) { return (FcExpr*)FC_NEW(C_, FcMemberExpr, .h = {EK_MemberExpr, line}, .target = target, .name = name); }
static FcExpr* mkCall(FcParser* p, int line, FcExpr* callee, FcList* args, FcList* typeArgs, FcList* argNames) {
    return (FcExpr*)FC_NEW(C_, FcCallExpr, .h = {EK_CallExpr, line}, .callee = callee, .args = args, .typeArgs = typeArgs, .argNames = argNames);
}
static FcExpr* mkBinary(FcParser* p, int line, FcBinaryOp op, FcExpr* l, FcExpr* r) { return (FcExpr*)FC_NEW(C_, FcBinaryExpr, .h = {EK_BinaryExpr, line}, .op = op, .left = l, .right = r); }
static FcExpr* mkUnary(FcParser* p, int line, FcUnaryOp op, FcExpr* e) { return (FcExpr*)FC_NEW(C_, FcUnaryExpr, .h = {EK_UnaryExpr, line}, .op = op, .operand = e); }
static FcExpr* mkAssign(FcParser* p, int line, FcExpr* target, FcExpr* value) { return (FcExpr*)FC_NEW(C_, FcAssignExpr, .h = {EK_AssignExpr, line}, .target = target, .value = value); }
static FcExpr* mkCatch(FcParser* p, int line, FcTypeRef* type, FcExpr* operand) { return (FcExpr*)FC_NEW(C_, FcCatchExpr, .h = {EK_CatchExpr, line}, .typeRef = type, .operand = operand); }
static FcExpr* mkUndefined(FcParser* p, int line) {
    FcValue v; memset(&v, 0, sizeof v); v.kind = VK_Undefined;
    return (FcExpr*)FC_NEW(C_, FcLiteralExpr, .h = {EK_LiteralExpr, line}, .value = v);
}
static FcExpr* mkLambda(FcParser* p, int line, FcList* params, FcExpr* onTarget, FcBlockStmt* body, bool autoCapture) {
    return (FcExpr*)FC_NEW(C_, FcLambdaExpr, .h = {EK_LambdaExpr, line}, .params = params, .onTarget = onTarget, .body = body, .autoCapture = autoCapture);
}
static FcBlockStmt* mkBlock(FcParser* p, int line, FcList* statements) { return FC_NEW(C_, FcBlockStmt, .h = {SK_BlockStmt, p->sourceIndex, line}, .statements = statements); }
static FcStmt* mkExprStmt(FcParser* p, int line, FcExpr* e) { return (FcStmt*)FC_NEW(C_, FcExprStmt, .h = {SK_ExprStmt, p->sourceIndex, line}, .expression = e); }
static FcStmt* mkReturn(FcParser* p, int line, FcExpr* e) { return (FcStmt*)FC_NEW(C_, FcReturnStmt, .h = {SK_ReturnStmt, p->sourceIndex, line}, .value = e); }
static FcStmt* mkVarDecl(FcParser* p, int line, const char* name, FcTypeRef* type, FcList* ranks, FcExpr* init, bool isReadonly) {
    return (FcStmt*)FC_NEW(C_, FcVarDeclStmt, .h = {SK_VarDeclStmt, p->sourceIndex, line}, .name = name, .type = type, .arrayRanks = ranks, .initializer = init,
        .isReadonly = isReadonly);
}
static FcList* L1(FcParser* p, const void* item) { FcList* l = L(p); LA(p, l, item); return l; }

/* ---- low-level token handling ---- */
static FcToken* Peek(FcParser* p) { return &p->tokens[p->pos]; }
static FcToken* Previous(FcParser* p) { return &p->tokens[p->pos - 1]; }
static bool Check(FcParser* p, FcTokenType type) { return Peek(p)->type == type; }
static FcToken* PeekAt(FcParser* p, int offset) {
    int idx = p->pos + offset;
    return idx < p->count ? &p->tokens[idx] : &p->tokens[p->count - 1];
}
static FcToken* Advance(FcParser* p) {
    FcToken* t = &p->tokens[p->pos];
    if (t->type != TT_Eof) p->pos++;
    if (t->type == TT_LParen || t->type == TT_LBracket) p->bracketDepth++;
    else if (t->type == TT_RParen || t->type == TT_RBracket) p->bracketDepth = p->bracketDepth - 1 > 0 ? p->bracketDepth - 1 : 0;
    return t;
}
static bool Match(FcParser* p, FcTokenType type) {
    if (!Check(p, type)) return false;
    Advance(p);
    return true;
}

static const char* KeywordHint(FcParser* p, const char* message, const FcToken* at) {
    if (at->type != TT_Identifier && fcIsKeyword(at->lexeme) && fcStartsWith(message, "Expected") && (strstr(message, "name") || strstr(message, "identifier")))
        return S(p, " ('%s'%s", at->lexeme, FC_KEYWORD_HINT_TAIL);
    return "";
}
_Noreturn static void Error(FcParser* p, const char* message, const FcToken* at) {
    fcThrow(p->ctx, FC_ERR_PARSE, at->line, at->column, NULL, S(p, "%s%s", message, KeywordHint(p, message, at)));
}
_Noreturn static void ParseError(FcParser* p, const char* message, int line, int column) { fcThrow(p->ctx, FC_ERR_PARSE, line, column, NULL, message); }

/* A contextual word (`is`, `of`, `from`, `under`, `where`, ...): an identifier with that text, read as a word only where it means something. */
static bool CheckWord(FcParser* p, const char* word, int offset) { FcToken* t = PeekAt(p, offset); return t->type == TT_Identifier && streq(t->lexeme, word); }
static bool MatchWord(FcParser* p, const char* word) { if (!CheckWord(p, word, 0)) return false; Advance(p); return true; }
/* `is in`, `is of`, `is from`, `is under`, `is alive` at `offset`: the operator, not a variable `is` */
static bool IsOperatorAt(FcParser* p, int offset) {
    return CheckWord(p, "is", offset) && (PeekAt(p, offset + 1)->type == TT_In || CheckWord(p, "of", offset + 1) || CheckWord(p, "from", offset + 1) || CheckWord(p, "under", offset + 1)
        || CheckWord(p, "alive", offset + 1));
}

static FcToken* Expect(FcParser* p, FcTokenType type, const char* message) {
    if (Check(p, type)) return Advance(p);
    Error(p, message, Peek(p));
}

/* (`on` continues too: the binding of a lambda may stand on the next line - `var h = func () => { ... }` / `    on dog`, SPEC 0) */
static bool ContinuesAtLineStart(FcParser* p, FcTokenType type) {
    return type == TT_On || (type == TT_Dot && p->withVarStack->count == 0) || type == TT_QuestionDot || type == TT_QuestionQuestionDot
        || type == TT_And || type == TT_Or || type == TT_Plus || type == TT_Minus || type == TT_Slash || type == TT_Percent || type == TT_Caret || type == TT_Pipe
        || type == TT_Eq || type == TT_NotEq || type == TT_Lt || type == TT_LtEq || type == TT_Gt || type == TT_GtEq || type == TT_Question || type == TT_QuestionQuestion;
}
static bool LineContinues(FcParser* p) { return p->bracketDepth > 0 || !Peek(p)->newlineBefore || ContinuesAtLineStart(p, Peek(p)->type); }

static void ExpectStatementTerminator(FcParser* p) {
    if (Match(p, TT_Semicolon)) return;
    if (p->inDoBody && Check(p, TT_While)) return;
    if (Peek(p)->newlineBefore) return;
    if (Check(p, TT_RBrace) || Check(p, TT_Eof)) return;
    Error(p, "Expected ';' or a line break between statements", Peek(p));
}

static bool IsTypeKeyword(FcTokenType t) {
    return t == TT_KwBool || t == TT_KwInt || t == TT_KwFloat || t == TT_KwChar || t == TT_KwString || t == TT_KwByte || t == TT_KwWord || t == TT_Class || t == TT_Undefined;
}
/* `word` is contextual (lexer.c): the type where a type stands, a name elsewhere */
static bool IsWordTypeAt(FcParser* p, int offset) { return CheckWord(p, "word", offset); }
static bool IsTypeKeywordAt(FcParser* p, int offset) { return IsTypeKeyword(PeekAt(p, offset)->type) || IsWordTypeAt(p, offset); }
/* `!` and `$` are a prefix or a suffix, never alone (docs/spec/TYPING.md 4.2.1): whether two tokens touch - the same line, no space between them */
static bool TokensTouch(const FcToken* a, const FcToken* b) { return a->line == b->line && a->column + a->length == b->column; }
/* a type may start at `offset` (after a cast operator: `x!int`, `x$byte`, `x!Dog`, `copy!List<int> l`) */
static bool CastTargetAt(FcParser* p, int offset) { return IsTypeKeywordAt(p, offset) || PeekAt(p, offset)->type == TT_Identifier; }
/* the syntax error of a `!` or a `$` that stands alone (`x ! int`, `x !int`, `x $ byte`, `copy ! x`) */
_Noreturn static void AloneError(FcParser* p, const FcToken* op, const char* write) {
    Error(p, S(p, "'%s' never stands alone - write '%s' (a cast follows the value directly: 'x%sint'%s)", op->lexeme, write, op->lexeme,
        op->type == TT_Bang ? ", a not precedes its operand: '!x'" : ""), op);
}

/* ---- forward declarations ---- */
static FcStmt* ParseStatement(FcParser* p);
static FcExpr* ParseMap(FcParser* p);
static void ParseMapClasses(FcCtx* c, FcList* into, int source, const char* fileName);
static FcBlockStmt* ParseBlock(FcParser* p);
static FcExpr* ParseExpression(FcParser* p);
static FcExpr* ParseConditional(FcParser* p);
static FcExpr* ParseUnary(FcParser* p);
static FcExpr* ParsePostfix(FcParser* p);
static FcExpr* ParsePostfixRest(FcParser* p, FcExpr* expr);
static FcExpr* ParsePrimary(FcParser* p);
static FcExpr* ParseShift(FcParser* p);
static FcTypeRef* ParseTypeRef(FcParser* p, bool allowArray);
static bool GenericAhead(FcParser* p, int offset);
static bool DefinedAhead(FcParser* p, int offset);
static FcList* ParseParamList(FcParser* p, bool allowRef);
static FcList* ParseArgList(FcParser* p, FcList** names, bool allowNames);
static FcList* ParseArrayRanks(FcParser* p);
static FcList* ParseClassMember(FcParser* p);
static FcList* ParseProgram(FcParser* p);
static FcExpr* ParseLambdaTail(FcParser* p, int line, FcList* parms, FcExpr* onTarget);
static FcExpr* ParseAwait(FcParser* p);
static FcExpr* ParseProbe(FcParser* p);
static bool IsUnitDeclStart(FcParser* p);
static FcStmt* ParseUnitDecl(FcParser* p);
static bool NextLooksLikeTypeThenName(FcParser* p);
static bool RefTypeAhead(FcParser* p, int offset);
static int TypeArgListEnd(FcParser* p, int offset);
static const char* TypeArgName(const FcTypeRef* arg);
static bool WordAt(FcParser* p, int offset, const char* word);
static FcList* ParseTypeArgRefs(FcParser* p);
static const char* ParseTypeAnnotationName(FcParser* p);
static const char* ParseDottedName(FcParser* p, const char* what);
static bool IsCustomUnitWordAt(FcParser* p, int offset);
static FcStmt* ParseClassDecl(FcParser* p);
static FcStmt* ParseActorDecl(FcParser* p);
static FcStmt* ParseFrozenDecl(FcParser* p);
static bool IsFrozenStart(FcParser* p);
static bool IsTypeWordStart(FcParser* p, const char* word);
static FcList* ParseOptionalTypeParamNames(FcParser* p);
static FcList* ParseTypeParamNamesVariance(FcParser* p, FcList* variances);
static FcList* ParseWhereClauses(FcParser* p, FcList* typeParamNames, int declLine);
static FcList* ParseAttributes(FcParser* p);
static bool IsProbeOperandNext(FcParser* p);
static bool IsParenLambda(FcParser* p);
static bool IsAwaitStart(FcParser* p);

static FcParser* fcParserNew(FcCtx* c, FcTokens tokens) {
    FcParser* p = (FcParser*)fcAlloc(c, sizeof *p);
    p->ctx = c;
    p->tokens = tokens.items;
    p->count = tokens.count;
    p->usingNamespaces = fcListNew(c);
    p->withVarStack = fcListNew(c);
    p->suppressColonPostfixAtDepth = FC_NULL_INT;
    p->enumDecls = fcListNew(c);
    p->hoistedInlineC = fcListNew(c);
    p->captureUses = fcListNew(c);
    p->braceArrayTokens = fcListNew(c);
    p->patterns = fcListNew(c);
    p->pendingStmts = fcListNew(c);
    return p;
}

/* ---- namespaces of the program ---- */
static void FindNamespaces(FcCtx* c, FcTokens* tokens, FbMap* into) {
    int* openDepth;
    const char** openName;
    int open = 0, depth = 0, i, namespaces = 0;
    for (i = 0; i < tokens->count; i++) if (tokens->items[i].type == TT_Namespace) namespaces++;   /* (at most one open namespace per keyword) */
    openDepth = (int*)fcAlloc(c, sizeof(int) * (size_t)(namespaces + 1));
    openName = (const char**)fcAlloc(c, sizeof(char*) * (size_t)(namespaces + 1));
    for (i = 0; i < tokens->count; i++) {
        FcToken* t = &tokens->items[i];
        FcList* parts;
        int j, k;
        const char* prefix;
        const char* full;
        if (t->type == TT_LBrace) { depth++; continue; }
        if (t->type == TT_RBrace) {
            depth--;
            while (open > 0 && openDepth[open - 1] > depth) open--;
            continue;
        }
        if (t->type != TT_Namespace) continue;
        parts = fcListNew(c);
        j = i + 1;
        while (j < tokens->count && tokens->items[j].type == TT_Identifier) {
            fcListAdd(c, parts, (void*)tokens->items[j].lexeme);
            if (j + 1 < tokens->count && tokens->items[j + 1].type == TT_Dot) j += 2; else { j++; break; }
        }
        if (parts->count == 0 || j >= tokens->count || tokens->items[j].type != TT_LBrace) continue;
        prefix = open > 0 ? fcFmt(c, "%s.", openName[open - 1]) : "";
        full = "";
        for (k = 0; k < parts->count; k++) {
            full = full[0] == 0 ? (const char*)parts->items[k] : fcFmt(c, "%s.%s", full, (const char*)parts->items[k]);
            fbMapPut(into, fcFmt(c, "%s%s", prefix, full), (void*)1);
        }
        openDepth[open] = depth + 1;
        openName[open] = fcFmt(c, "%s%s", prefix, full);
        open++;
        i = j - 1;
    }
}

static const char* fcParentNamespace(FcParser* p, const char* ns) {
    const char* dot = strrchr(ns, '.');
    return dot ? fcStrN(p->ctx, ns, (size_t)(dot - ns)) : NULL;
}

static bool IsNamespaceName(FcParser* p, const char* name) {
    FbMap* known = &p->ctx->declaredNamespaces;
    const char* ns;
    int i;
    if (known->count == 0) return false;
    if (fbMapHas(known, name)) return true;
    for (ns = p->currentNamespace; ns && ns[0]; ns = fcParentNamespace(p, ns))
        if (fbMapHas(known, S(p, "%s.%s", ns, name))) return true;
    for (i = 0; i < p->usingNamespaces->count; i++)
        if (fbMapHas(known, S(p, "%s.%s", (const char*)p->usingNamespaces->items[i], name))) return true;
    return false;
}

/* ---- the exceptions of the program (SPEC 7.7) ----
 * `catch IOException (a + b)`, `catch IOException -x`: a type and an expression, or a call and a subtraction? What the name is decides - and is known before
 * the first source is parsed from the heads of the classes and interfaces: a name whose bases lead to `Exception` or `IException`. */
typedef struct FcTypeHead { const char* name; const char* space; FcList* bases; FcList* usings; } FcTypeHead;

/* Does a source hold a `catch` with a name behind it (also in the text of an interpolated string)? Only such a program needs the names. */
static bool HasCatchOfName(const FcTokens* tokens) {
    int i, k;
    for (i = 0; i + 1 < tokens->count; i++) {
        const FcToken* t = &tokens->items[i];
        if (t->type == TT_Catch && t[1].type == TT_Identifier) return true;
        if (t->type == TT_InterpolatedStringLiteral && t->segments)
            for (k = 0; k < t->segments->count; k++) {
                const FcSegment* seg = (const FcSegment*)t->segments->items[k];
                if (seg->isExpression && seg->text && strstr(seg->text, "catch")) return true;
            }
    }
    return false;
}

/* The heads `class Name<T> : Base, Other` (interface, frozen, actor) of a source. */
static void FindTypeHeads(FcCtx* c, const FcTokens* tokens, FcList* usings, FcList* into) {
    const FcToken* t = tokens->items;
    FcList* spaces = fcListNew(c);   /* the open namespaces, */
    FcList* depths = fcListNew(c);   /* the depth of the braces in each */
    int n = tokens->count, depth = 0, i, j, angle;
    for (i = 0; i + 1 < n; i++) {
        const char* outer = spaces->count > 0 ? (const char*)spaces->items[spaces->count - 1] : NULL;
        FcTypeHead* h;
        if (t[i].type == TT_LBrace) { depth++; continue; }
        if (t[i].type == TT_RBrace) {
            depth--;
            while (depths->count > 0 && (int)(intptr_t)depths->items[depths->count - 1] > depth) { depths->count--; spaces->count--; }
            continue;
        }
        if (t[i + 1].type != TT_Identifier) continue;
        if (t[i].type == TT_Namespace) {
            const char* name = t[i + 1].lexeme;
            for (j = i + 2; j + 1 < n && t[j].type == TT_Dot && t[j + 1].type == TT_Identifier; j += 2) name = fcFmt(c, "%s.%s", name, t[j + 1].lexeme);
            if (j >= n || t[j].type != TT_LBrace) continue;
            fcListAdd(c, spaces, (void*)(outer ? fcFmt(c, "%s.%s", outer, name) : name));
            fcListAdd(c, depths, (void*)(intptr_t)(depth + 1));
            i = j - 1;
            continue;
        }
        if (!(t[i].type == TT_Class || t[i].type == TT_Interface || t[i].type == TT_Actor || (t[i].type == TT_Identifier && streq(t[i].lexeme, "frozen")))) continue;
        j = i + 2;
        if (j < n && t[j].type == TT_Lt) for (angle = 0; j < n; j++) { if (t[j].type == TT_Lt) angle++; else if (t[j].type == TT_Gt && --angle == 0) { j++; break; } }
        if (j >= n || t[j].type != TT_Colon) continue;
        h = (FcTypeHead*)fcAlloc(c, sizeof *h);
        h->name = outer ? fcFmt(c, "%s.%s", outer, t[i + 1].lexeme) : t[i + 1].lexeme;
        h->space = outer;
        h->usings = usings;
        h->bases = fcListNew(c);
        do {
            const char* base;
            if (++j >= n || t[j].type != TT_Identifier) break;
            base = t[j].lexeme;
            for (j++; j + 1 < n && t[j].type == TT_Dot && t[j + 1].type == TT_Identifier; j += 2) base = fcFmt(c, "%s.%s", base, t[j + 1].lexeme);
            fcListAdd(c, h->bases, (void*)base);
            if (j < n && t[j].type == TT_Lt) for (angle = 0; j < n; j++) { if (t[j].type == TT_Lt) angle++; else if (t[j].type == TT_Gt && --angle == 0) { j++; break; } }
        } while (j < n && t[j].type == TT_Comma);
        fcListAdd(c, into, h);
    }
}

/* `name`, written in the namespace `space` of a source with these imports, in the set of the exceptions */
static bool InExceptions(FcCtx* c, const char* name, const char* space, const FcList* usings) {
    FbMap* known = &c->exceptionNames;
    int i;
    while (space && space[0]) {
        const char* dot = strrchr(space, '.');
        if (fbMapHas(known, fcFmt(c, "%s.%s", space, name))) return true;
        space = dot ? fcStrN(c, space, (size_t)(dot - space)) : NULL;
    }
    if (fbMapHas(known, name)) return true;
    for (i = 0; usings && i < usings->count; i++) if (fbMapHas(known, fcFmt(c, "%s.%s", (const char*)usings->items[i], name))) return true;
    return false;
}

static bool IsExceptionName(FcParser* p, const char* name) { return p->ctx->exceptionNames.count > 0 && InExceptions(p->ctx, name, p->currentNamespace, p->usingNamespaces); }

static void FindExceptionNames(FcCtx* c, FcProcessed** sources, const FcTokens* lists, int count) {
    FcList* heads;
    bool more = true;
    int i, k;
    fbMapFree(&c->exceptionNames);
    for (i = 0; i < count; i++) if (HasCatchOfName(&lists[i])) break;
    if (i == count) return;
    heads = fcListNew(c);
    for (i = 0; i < count; i++) FindTypeHeads(c, &lists[i], sources[i]->usings, heads);
    fbMapPut(&c->exceptionNames, "Exception", (void*)1);
    fbMapPut(&c->exceptionNames, "IException", (void*)1);
    while (more) {
        more = false;
        for (i = 0; i < heads->count; i++) {
            FcTypeHead* h = (FcTypeHead*)heads->items[i];
            if (fbMapHas(&c->exceptionNames, h->name)) continue;
            for (k = 0; k < h->bases->count; k++)
                if (InExceptions(c, (const char*)h->bases->items[k], h->space, h->usings)) { fbMapPut(&c->exceptionNames, h->name, (void*)1); more = true; break; }
        }
    }
}

static FcParser* ForSource(FcCtx* c, FcTokens tokens, FcProcessed* src, int sourceIndex) {
    FcParser* p = fcParserNew(c, tokens);
    p->usingNamespaces = src->usings;
    p->sourceIndex = p->mapSource = sourceIndex;
    p->fileName = src->name;
    if (src->qualify != NULL) {
        const char* ns;
        p->currentNamespace = p->implicitNamespace = src->qualify;
        for (ns = src->qualify; ns && ns[0]; ns = strchr(ns, '.') ? fcStrN(c, ns, (size_t)(strrchr(ns, '.') - ns)) : NULL)
            fbMapPut(&c->declaredNamespaces, ns, (void*)1);
    }
    /* the namespaces the imports of a source bring (for the resolver) */
    if (!c->sourceImportNamespaces) c->sourceImportNamespaces = fcListNew(c);
    while (c->sourceImportNamespaces->count <= sourceIndex) fcListAdd(c, c->sourceImportNamespaces, NULL);
    c->sourceImportNamespaces->items[sourceIndex] = src->importNamespaces && src->importNamespaces->count > 0 ? src->importNamespaces : NULL;
    return p;
}

/* CurrentNamespaces: the current namespace first, then the `#using`s */
static FcList* CurrentNamespaces(FcParser* p) {
    FcList* l;
    int i;
    if (!p->currentNamespace) return p->usingNamespaces;
    l = L(p);
    l->own = true;
    LA(p, l, p->currentNamespace);
    for (i = 0; i < p->usingNamespaces->count; i++) LA(p, l, p->usingNamespaces->items[i]);
    return l;
}
static const char* QualifyDeclName(FcParser* p, const char* simpleName) {
    return p->currentNamespace == NULL ? simpleName : S(p, "%s.%s", p->currentNamespace, simpleName);
}

/* ---- units of the program ---- */
typedef struct FcUnitDeclAt { FcUnitDeclStmt* decl; const char* file; } FcUnitDeclAt;

static bool fcAllUnits(const char* s, bool (*pred)(uint16_t)) {
    const unsigned char* q = (const unsigned char*)s;
    while (*q) if (!pred(fc8Next(&q))) return false;
    return true;
}
static bool fcIsLetterOrDigitOrUnderscore(uint16_t c) { return fcIsLetterOrDigit(c) || c == '_'; }

static bool IsWord(const FcToken* t) {
    const char* rest;
    uint16_t first;
    if (t->type == TT_IntLiteral || t->type == TT_FloatLiteral || t->type == TT_StringLiteral || t->type == TT_Eof || !t->lexeme[0]) return false;
    first = fc8First(t->lexeme, &rest);
    return (fcIsLetter(first) || first == '_') && fcAllUnits(t->lexeme, fcIsLetterOrDigitOrUnderscore);
}

static bool IsCustomUnitWordAt(FcParser* p, int offset) {
    FcToken* t = PeekAt(p, offset);
    return t->type != TT_Identifier && IsWord(t) && fcIsCustomUnitWord(p->ctx, t->lexeme);
}

static FcList* FindUnitDecls(FcCtx* c, FcTokens tokens, int sourceIndex) {
    FcList* found = fcListNew(c);
    int depth = 0, i;
    for (i = 0; i < tokens.count; i++) {
        FcToken* t = &tokens.items[i];
        if (t->type == TT_LBrace) depth++;
        else if (t->type == TT_RBrace) depth--;
        else if (depth == 0 && t->type == TT_Identifier && (streq(t->lexeme, "unit") || streq(t->lexeme, "prefixed") || streq(t->lexeme, "unprefixed"))
                 && (i == 0 || t->newlineBefore || tokens.items[i - 1].type == TT_Semicolon || tokens.items[i - 1].type == TT_RBrace)) {
            FcParser* parser = fcParserNew(c, tokens);
            parser->pos = i;
            parser->sourceIndex = sourceIndex;
            if (!IsUnitDeclStart(parser)) continue;
            fcListAdd(c, found, ParseUnitDecl(parser));
            i = parser->pos - 1;
        }
    }
    return found;
}

_Noreturn static void UnitFail(FcCtx* c, FcUnitDeclStmt* d, const char* file, const char* message, int line) {
    fcThrow(c, FC_ERR_PARSE, line == FC_NULL_INT ? d->h.line : line, 0, file, message);
}

static bool MentionsValue(FcExpr* e) {
    switch (e->kind) {
        case EK_IdentifierExpr: return streq(((FcIdentifierExpr*)e)->name, "value");
        case EK_BinaryExpr: return MentionsValue(((FcBinaryExpr*)e)->left) || MentionsValue(((FcBinaryExpr*)e)->right);
        case EK_UnaryExpr: return MentionsValue(((FcUnaryExpr*)e)->operand);
        default: return false;
    }
}

/* the value of a conversion of units, computed now; false: it cannot be */
static bool EvalConversion(FcExpr* e, double value, double* out) {
    double a, b;
    switch (e->kind) {
        case EK_LiteralExpr: {
            FcValue* v = &((FcLiteralExpr*)e)->value;
            if (v->kind == VK_Int && !v->unit) { *out = (double)v->i; return true; }
            if (v->kind == VK_Float && !v->unit) { *out = v->f; return true; }
            return false;
        }
        case EK_IdentifierExpr: if (streq(((FcIdentifierExpr*)e)->name, "value")) { *out = value; return true; } return false;
        case EK_MemberExpr: {
            FcMemberExpr* m = (FcMemberExpr*)e;
            if (m->target->kind == EK_IdentifierExpr && streq(((FcIdentifierExpr*)m->target)->name, "Math")) {
                if (streq(m->name, "PI")) { *out = 3.14159265358979323846; return true; }
                if (streq(m->name, "E")) { *out = 2.7182818284590452354; return true; }
            }
            return false;
        }
        case EK_UnaryExpr: {
            FcUnaryExpr* u = (FcUnaryExpr*)e;
            if (u->op != UOP_Negate || !EvalConversion(u->operand, value, &a)) return false;
            *out = -a;
            return true;
        }
        case EK_BinaryExpr: {
            FcBinaryExpr* x = (FcBinaryExpr*)e;
            if (x->op != BOP_Add && x->op != BOP_Sub && x->op != BOP_Mul && x->op != BOP_Div && x->op != BOP_Power) return false;
            if (!EvalConversion(x->left, value, &a) || !EvalConversion(x->right, value, &b)) return false;
            switch (x->op) {
                case BOP_Add: *out = a + b; break;
                case BOP_Sub: *out = a - b; break;
                case BOP_Mul: *out = a * b; break;
                case BOP_Div: *out = a / b; break;
                default: *out = pow(a, b); break;
            }
            return true;
        }
        default: return false;
    }
}

static bool AffineOf(FcExpr* conversion, double* A, double* B) {
    double at0, at2, at10, atFar, a, b, size;
    if (!MentionsValue(conversion)) {
        if (!EvalConversion(conversion, 0, &at0)) return false;
        *A = at0; *B = 0;
        return true;
    }
    if (!EvalConversion(conversion, 0, &at0) || !EvalConversion(conversion, 2, &at2) || !EvalConversion(conversion, 10, &at10) || !EvalConversion(conversion, 1024, &atFar))
        return false;
    a = fcNiceFactor((atFar - at0) / 1024);
    b = at0 == 0 ? 0 : fcNiceFactor(at0);
    size = fmax(1.0, fmax(fabs(a), fabs(b)));
    if (isnan(a) || isinf(a) || isnan(b) || isinf(b)) return false;
    if (fabs(at2 - (2 * a + b)) > 1e-9 * size || fabs(at10 - (10 * a + b)) > 1e-9 * size * 10) return false;
    *A = a; *B = b;
    return true;
}

static const char* UnitConverterClassName(FcCtx* c, const char* symbol) { return fcFmt(c, "__unit_%s", symbol); }

static FcCustomUnit* fcCustomUnitNew(FcCtx* c, FcUnitDeclStmt* d, bool prefixed) {
    FcCustomUnit* u = (FcCustomUnit*)fcAlloc(c, sizeof *u);
    u->name = d->name;
    u->symbol = d->symbol;
    u->prefixed = prefixed;
    fcUnitSetUnitless(&u->unit);
    return u;
}

static FcCustomUnit* DefineUnit(FcCtx* c, FcUnitDeclStmt* d, const char* file) {
    FcList* cs = d->coerces;
    int i;
    bool anyUnitless = false, anyNotUnitless = false, haveDims = false, haveFunctions = false;
    double scale = 0, offset = 0;
    FcUnitCoerce* to = NULL;
    FcUnitCoerce* from = NULL;
    FcUnit dims;
    FcCustomUnit* u;
    if (cs->count == 0) {
        u = fcCustomUnitNew(c, d, d->prefixed);
        fcUnitAddDim(&u->unit, d->symbol, 1);
        return u;
    }
    for (i = 0; i < cs->count; i++) {
        FcUnit t;
        fcUnitParse(c, ((FcUnitCoerce*)cs->items[i])->targetUnit, &t);
        if (fcUnitIsUnitless(&t)) anyUnitless = true; else anyNotUnitless = true;
    }
    if (anyUnitless) {
        FcUnitCoerce* toPlain = NULL;
        FcUnitCoerce* fromPlain = NULL;
        if (anyNotUnitless) UnitFail(c, d, file, "A unit that converts into a plain number ('coerce to unitless') converts into nothing else", d->h.line);
        for (i = 0; i < cs->count; i++) {
            FcUnitCoerce* cc = (FcUnitCoerce*)cs->items[i];
            if (cc->direction == COE_To && !toPlain) toPlain = cc;
            if (cc->direction == COE_From && !fromPlain) fromPlain = cc;
        }
        if (!toPlain || !fromPlain || cs->count != 2)
            UnitFail(c, d, file, "A unit that becomes a plain number needs exactly 'coerce to unitless => ...' and 'coerce from unitless => ...'", ((FcUnitCoerce*)cs->items[0])->line);
        if (d->prefixed) UnitFail(c, d, file, fcFmt(c, "A unit that becomes a plain number takes no prefixes - declare '%s' without 'prefixed'", d->symbol), d->h.line);
        u = fcCustomUnitNew(c, d, false);
        fcUnitAddDim(&u->unit, d->symbol, 1);
        u->unit.unitlessConverter = UnitConverterClassName(c, d->symbol);
        return u;
    }
    fcUnitSetUnitless(&dims);
    for (i = 0; i < cs->count; i++) {
        FcUnitCoerce* cc = (FcUnitCoerce*)cs->items[i];
        FcUnit target;
        double a, b, s1, o1, thisScale, thisOffset;
        fcUnitParse(c, cc->targetUnit, &target);
        if (fcUnitIsUnitless(&target)) UnitFail(c, d, file, fcFmt(c, "'coerce' needs a unit to convert from or to, not '%s'", cc->targetUnit), cc->line);
        if (fcUnitDim(&target, d->symbol) >= 0) UnitFail(c, d, file, fcFmt(c, "The unit '%s' cannot be converted into itself", d->symbol), cc->line);
        if (target.converter)
            UnitFail(c, d, file, fcFmt(c, "'%s' is converted by functions - convert '%s' into its reference unit instead", cc->targetUnit, d->symbol), cc->line);
        if (cc->direction == COE_To) to = cc;
        if (cc->direction == COE_From) from = cc;
        if (!AffineOf(cc->conversion, &a, &b)) {
            if (cc->direction == COE_Factor)
                UnitFail(c, d, file, fcFmt(c, "'coerce %s => ...' is a factor and an offset computed while compiling (numbers, 'value', + - * / ^, Math.PI, Math.E) - any other conversion is written 'coerce to %s => ...' and 'coerce from %s => ...'",
                    cc->targetUnit, cc->targetUnit, cc->targetUnit), cc->line);
            haveFunctions = true;
            continue;
        }
        if (a == 0) UnitFail(c, d, file, fcFmt(c, "The conversion of '%s' gives the same value for every value", d->symbol), cc->line);
        s1 = cc->direction == COE_From ? 1.0 / a : a;
        o1 = cc->direction == COE_From ? -b / a : b;
        thisScale = fcNiceFactor(s1 * target.scale);
        thisOffset = o1 * target.scale + target.offset;
        thisOffset = thisOffset == 0 ? 0 : fcNiceFactor(thisOffset);
        if (!haveDims) { dims = target; haveDims = true; scale = thisScale; offset = thisOffset; continue; }
        if (!fcUnitCompatible(&target, &dims)) UnitFail(c, d, file, fcFmt(c, "The conversions of '%s' name units of different dimensions", d->symbol), cc->line);
        if (fabs(thisScale - scale) > 1e-9 * scale || fabs(thisOffset - offset) > 1e-9 * fmax(1.0, fabs(offset)))
            UnitFail(c, d, file, fcFmt(c, "The conversions of '%s' do not agree (1%s is %s%s by the first one, %s%s by this one)", d->symbol, d->symbol,
                fcG10(c, (scale + offset - target.offset) / target.scale), cc->targetUnit, fcG10(c, s1 + o1), cc->targetUnit), cc->line);
    }
    if (haveFunctions) {
        FcUnit reference, other;
        if (!to || !from) {
            FcUnitCoerce* any = to ? to : from;
            UnitFail(c, d, file, fcFmt(c, "A conversion that is not a factor and an offset needs both directions: 'coerce to %s => ...' and 'coerce from %s => ...'",
                any->targetUnit, any->targetUnit), any->line);
        }
        if (cs->count != 2) UnitFail(c, d, file, "A unit with conversion functions has exactly one 'coerce to' and one 'coerce from'", ((FcUnitCoerce*)cs->items[2])->line);
        fcUnitParse(c, to->targetUnit, &reference);
        fcUnitParse(c, from->targetUnit, &other);
        if (!fcUnitEquals(&reference, &other))
            UnitFail(c, d, file, fcFmt(c, "'coerce to' and 'coerce from' of '%s' must name the same unit ('%s', '%s')", d->symbol, to->targetUnit, from->targetUnit), from->line);
        if (d->prefixed) UnitFail(c, d, file, fcFmt(c, "A unit with conversion functions takes no prefixes - declare '%s' without 'prefixed'", d->symbol), d->h.line);
        u = fcCustomUnitNew(c, d, false);
        u->unit = reference;
        u->unit.converter = UnitConverterClassName(c, d->symbol);
        u->unit.unitlessConverter = NULL;
        return u;
    }
    if (d->prefixed && offset != 0) UnitFail(c, d, file, fcFmt(c, "A unit with an offset takes no prefixes - declare '%s' without 'prefixed'", d->symbol), d->h.line);
    u = fcCustomUnitNew(c, d, d->prefixed);
    u->unit = dims;
    u->unit.scale = scale;
    u->unit.offset = offset;
    u->unit.converter = NULL;
    u->unit.unitlessConverter = NULL;
    return u;
}

/* a factor of a unit text (`in`, `kV`) that is a declared unit, by its declaration (the words: an ordered map in the arena of the context) */
static FcUnitDeclStmt* DeclaredFactor(FbMap* words, const char* factor) {
    FcUnitDeclStmt* exact = (FcUnitDeclStmt*)fbMapGet(words, factor);
    const char* rest;
    FcUnitDeclStmt* prefixed;
    if (exact) return exact;
    if (fc8Units(factor) < 2) return NULL;
    fc8First(factor, &rest);
    prefixed = (FcUnitDeclStmt*)fbMapGet(words, rest);
    if (prefixed && prefixed->prefixed && streq(prefixed->symbol, rest) && fcBuiltInMeaning(factor) == NULL) return prefixed;
    return NULL;
}

static bool UnitNeedsDefined(FcCtx* c, FbMap* words, FcUnitDeclStmt* d, FcList* defined) {
    int i, k;
    for (i = 0; i < d->coerces->count; i++) {
        const char* s = ((FcUnitCoerce*)d->coerces->items[i])->targetUnit;
        for (;;) {
            const char* e = s;
            FcUnitDeclStmt* need;
            while (*e && *e != '/' && *e != '*' && *e != '^') e++;
            need = DeclaredFactor(words, fcStrN(c, s, (size_t)(e - s)));
            if (need) {
                bool found = false;
                for (k = 0; k < defined->count; k++) if (streq(((FcCustomUnit*)defined->items[k])->symbol, need->symbol)) found = true;
                if (!found) return false;
            }
            if (!*e) break;
            s = e + 1;
        }
    }
    return true;
}

/* the map of the words of the units lives as long as the context (its memory is freed with it: kept on the context's list of maps) */
static void DefineUnits(FcCtx* c, FcList* decls) {
    FbMap* words;
    FcList* defined;
    FcList* pending;
    int i;
    fcUseCustomUnits(c, NULL);
    if (decls->count == 0) return;
    words = &c->unitWords;
    fbMapFree(words);
    for (i = 0; i < decls->count; i++) {
        FcUnitDeclAt* at = (FcUnitDeclAt*)decls->items[i];
        FcUnitDeclStmt* d = at->decl;
        const char* list[2];
        int n = 0, k;
        list[n++] = d->symbol;
        if (!streq(d->name, d->symbol)) list[n++] = d->name;
        for (k = 0; k < n; k++) {
            const char* word = list[k];
            FcUnitDeclStmt* other;
            if (fcBuiltInMeaning(word)) UnitFail(c, d, at->file, fcFmt(c, "'%s' is already a unit of fire - choose another name or symbol for '%s'", word, d->name), FC_NULL_INT);
            if ((other = (FcUnitDeclStmt*)fbMapGet(words, word)) != NULL)
                UnitFail(c, d, at->file, fcFmt(c, "The unit '%s' is declared twice (first in line %d)", word, other->h.line), FC_NULL_INT);
            fbMapPut(words, word, d);
        }
    }
    defined = fcListNew(c);
    pending = fcListCopy(c, decls);
    while (pending->count > 0) {
        int ready = -1;
        FcUnitDeclAt* r;
        for (i = 0; i < pending->count && ready < 0; i++)
            if (UnitNeedsDefined(c, words, ((FcUnitDeclAt*)pending->items[i])->decl, defined)) ready = i;
        if (ready < 0) {
            FcUnitDeclAt* first = (FcUnitDeclAt*)pending->items[0];
            FcBuf names = {0};
            fcBufStr(&names, "");
            for (i = 0; i < pending->count; i++) { if (i) fcBufStr(&names, ", "); fcBufStr(&names, ((FcUnitDeclAt*)pending->items[i])->decl->symbol); }
            UnitFail(c, first->decl, first->file, fcFmt(c, "The unit '%s' is defined by units that are defined by it (%s) - one of them needs a 'coerce' to a unit outside of the circle, or none",
                first->decl->symbol, fcBufDone(c, &names)), FC_NULL_INT);
        }
        r = (FcUnitDeclAt*)pending->items[ready];
        fcListRemoveAt(pending, ready);
        fcListAdd(c, defined, DefineUnit(c, r->decl, r->file));
        fcUseCustomUnits(c, defined);
    }
}

static FcList* UnitConverterClasses(FcCtx* c, FcList* decls) {
    FcList* result = fcListNew(c);
    int i, k;
    for (i = 0; i < decls->count; i++) {
        FcUnitDeclStmt* d = ((FcUnitDeclAt*)decls->items[i])->decl;
        FcCustomUnit* own = NULL;
        const char* className;
        FcUnitCoerce* cTo = NULL;
        FcUnitCoerce* cFrom = NULL;
        FcList* members;
        for (k = 0; k < c->customUnits->count && !own; k++) if (streq(((FcCustomUnit*)c->customUnits->items[k])->symbol, d->symbol)) own = (FcCustomUnit*)c->customUnits->items[k];
        if (!own) continue;
        className = own->unit.converter ? own->unit.converter : own->unit.unitlessConverter;
        if (!className) continue;
        for (k = 0; k < d->coerces->count; k++) {
            FcUnitCoerce* cc = (FcUnitCoerce*)d->coerces->items[k];
            if (cc->direction == COE_To && !cTo) cTo = cc;
            if (cc->direction == COE_From && !cFrom) cFrom = cc;
        }
        members = fcListNew(c);
        for (k = 0; k < 2; k++) {
            FcUnitCoerce* cc = k == 0 ? cTo : cFrom;
            FcTypeRef* floatType = (FcTypeRef*)fcAlloc(c, sizeof(FcTypeRef));
            FcLambdaParam* lp = (FcLambdaParam*)fcAlloc(c, sizeof(FcLambdaParam));
            FcList* params = fcListNew(c);
            FcList* body = fcListNew(c);
            floatType->baseName = "float"; floatType->bitWidth = FC_NULL_INT;
            lp->name = "value"; lp->type = floatType; lp->arrayRanks = fcListNew(c);
            fcListAdd(c, params, lp);
            fcListAdd(c, body, FC_NEW(c, FcReturnStmt, .h = {SK_ReturnStmt, d->h.source, cc->line}, .value = cc->conversion));
            fcListAdd(c, members, FC_NEW(c, FcMethodDecl, .h = {SK_MethodDecl, d->h.source, cc->line}, .returnType = floatType, .name = k == 0 ? "To" : "From",
                .params = params, .body = FC_NEW(c, FcBlockStmt, .h = {SK_BlockStmt, d->h.source, cc->line}, .statements = body), .isStatic = true));
        }
        fcListAdd(c, result, FC_NEW(c, FcClassDecl, .h = {SK_ClassDecl, d->h.source, d->h.line}, .name = className, .members = members));
    }
    return result;
}

/* ---- after parsing: the program of all sources ---- */
static const char* const ReplaceablePreludeClasses[] = { "Exception", "Library", "LibraryException" };

static FcList* LetOwnExceptionReplacePrelude(FcCtx* c, FcList* program, int sourceCount) {
    int i, k;
    bool prelude = false;
    FcList* own;
    FcList* result;
    if (sourceCount < 2) return program;
    for (i = 0; i < program->count; i++) {
        FcStmt* s = (FcStmt*)program->items[i];
        if (s->kind == SK_ClassDecl && s->source == 0 && streq(((FcClassDecl*)s)->name, "IndexOutOfBoundsException")) prelude = true;
    }
    if (!prelude) return program;
    own = fcListNew(c);
    for (k = 0; k < 3; k++)
        for (i = 0; i < program->count; i++) {
            FcStmt* s = (FcStmt*)program->items[i];
            if (s->kind == SK_ClassDecl && s->source > 0 && streq(((FcClassDecl*)s)->name, ReplaceablePreludeClasses[k])) { fcListAdd(c, own, (void*)ReplaceablePreludeClasses[k]); break; }
        }
    if (own->count == 0) return program;
    result = fcListNew(c);
    for (i = 0; i < program->count; i++) {
        FcStmt* s = (FcStmt*)program->items[i];
        if (s->kind == SK_ClassDecl && s->source == 0 && fcListHasStr(own, ((FcClassDecl*)s)->name)) continue;
        fcListAdd(c, result, s);
    }
    return result;
}

static bool fcNameIn(FcList* names, const char* name) { return fcListHasStr(names, name); }

static FcList* DisambiguateGenericClasses(FcCtx* c, FcList* program) {
    FcList* nonGenericNames = fcListNew(c);
    FcList* nonGenericInterfaces = fcListNew(c);
    FcList* result;
    int i;
    for (i = 0; i < program->count; i++) {
        FcStmt* s = (FcStmt*)program->items[i];
        if (s->kind == SK_ClassDecl && (!((FcClassDecl*)s)->typeParams || ((FcClassDecl*)s)->typeParams->count == 0)) fcListAdd(c, nonGenericNames, (void*)((FcClassDecl*)s)->name);
        if (s->kind == SK_InterfaceDecl && (!((FcInterfaceDecl*)s)->typeParams || ((FcInterfaceDecl*)s)->typeParams->count == 0)) fcListAdd(c, nonGenericInterfaces, (void*)((FcInterfaceDecl*)s)->name);
    }
    if (nonGenericNames->count == 0 && nonGenericInterfaces->count == 0) return program;
    result = fcListNew(c);
    for (i = 0; i < program->count; i++) {
        FcStmt* s = (FcStmt*)program->items[i];
        if (s->kind == SK_ClassDecl && ((FcClassDecl*)s)->typeParams && ((FcClassDecl*)s)->typeParams->count > 0 && fcNameIn(nonGenericNames, ((FcClassDecl*)s)->name)) {
            FcClassDecl* g = (FcClassDecl*)fcNodeDup(c, s, sizeof(FcClassDecl));
            g->name = fcFmt(c, "%s`%d", g->name, g->typeParams->count);
            fcListAdd(c, result, g);
        } else if (s->kind == SK_InterfaceDecl && ((FcInterfaceDecl*)s)->typeParams && ((FcInterfaceDecl*)s)->typeParams->count > 0
                   && fcNameIn(nonGenericInterfaces, ((FcInterfaceDecl*)s)->name)) {
            FcInterfaceDecl* g = (FcInterfaceDecl*)fcNodeDup(c, s, sizeof(FcInterfaceDecl));
            g->name = fcFmt(c, "%s`%d", g->name, g->typeParams->count);
            fcListAdd(c, result, g);
        } else fcListAdd(c, result, s);
    }
    return result;
}

static bool IsExtendable(const char* t) {
    return streq(t, "string") || streq(t, "char") || streq(t, "int") || streq(t, "float") || streq(t, "bool") || streq(t, "array");
}

/* TypeRef.ResolveBaseName against a set of names */
static const char* ResolveBaseName(FcCtx* c, const FcTypeRef* t, FcList* known) {
    int i;
    if (fcStartsWith(t->baseName, "global.")) return t->baseName + 7;
    if (t->namespaces && t->namespaces->own && !strchr(t->baseName, '.')) {
        const char* own = fcFmt(c, "%s.%s", (const char*)t->namespaces->items[0], t->baseName);
        if (fcNameIn(known, own)) return own;
    }
    if (fcNameIn(known, t->baseName)) return t->baseName;
    if (t->namespaces)
        for (i = 0; i < t->namespaces->count; i++) {
            const char* candidate = fcFmt(c, "%s.%s", (const char*)t->namespaces->items[i], t->baseName);
            if (fcNameIn(known, candidate)) return candidate;
        }
    return t->baseName;
}

/* `class extends List<E>` of `class List<T>`, `class extends E[]` beside `class extends T[]`: the block's names for the type parameters become the
 * class's in every type of its members (resolver.c) */
static void fcRenameTypeParams(FcCtx* c, FcList* members, FcList* from, FcList* to);
static FcList* ExtTypeParamNames(FcCtx* c, FcList* typeParams) {
    FcList* names = fcListNew(c);
    int i;
    if (typeParams) for (i = 0; i < typeParams->count; i++) fcListAdd(c, names, (void*)((FcTypeParam*)typeParams->items[i])->name);
    return names;
}
/* the class a `class extends Name<...>` means: with type parameters the generic one beside a non-generic class of the name (`Box`1`) */
static const char* ExtensionTarget(FcCtx* c, FcClassExtensionDecl* e, FcList* knownNames) {
    const char* plain = ResolveBaseName(c, e->targetRef, knownNames);
    if (e->typeParams) {
        FcTypeRef mangled = *e->targetRef;
        const char* name;
        mangled.baseName = fcFmt(c, "%s`%d", e->targetRef->baseName, e->typeParams->count);
        name = ResolveBaseName(c, &mangled, knownNames);
        if (fcNameIn(knownNames, name)) return name;
    }
    return plain;
}
/* a class, an interface or an enum the file `source` declares under the name `name` (its last part; a generic class `Box`1`) */
static bool fcFileDeclaresType(FcList* program, int source, const char* name) {
    int m;
    size_t n = strlen(name);
    for (m = 0; m < program->count; m++) {
        FcStmt* s = (FcStmt*)program->items[m];
        const char* known = s->kind == SK_ClassDecl ? ((FcClassDecl*)s)->name : s->kind == SK_InterfaceDecl ? ((FcInterfaceDecl*)s)->name
            : s->kind == SK_EnumDecl ? ((FcEnumDecl*)s)->name : NULL;
        const char* last;
        if (!known || s->source != source) continue;
        last = strrchr(known, '.') ? strrchr(known, '.') + 1 : known;
        if (strncmp(last, name, n) == 0 && (last[n] == 0 || last[n] == '`')) return true;
    }
    return false;
}
#define FC_EXT_TYPE_ARG_TEXT "'class extends %s<%s>': '%s' is a type - the names in '<...>' are the type parameters of '%s' as the block calls them, not type arguments (an extension for one type argument is not supported): write 'class extends %s<T>', it extends every %s"
/* ---- `class extends IFoo<T>` (docs/spec/SPEC.md 5.5.1): the methods go to every class that implements the interface, `T` replaced by what the class gives it;
 * a method of the class or of a base class with the name that takes that number of arguments wins. `IEnumerable<T>` and `IReadOnlyList<T>` are what an array
 * and a string are too (`$array`, `$string`). ---- */
typedef struct FcIfaceExt { FcInterfaceDecl* decl; FcList* blocks; /* FcClassExtensionDecl* */ } FcIfaceExt;
typedef struct FcIfaceView { const char* name; FcList* args; /* FcTypeRef* */ } FcIfaceView;
typedef struct FcIfaceMerge { FcCtx* c; FcList* names; FcDict* classes; FcDict* interfaces; FcList* exts; FcDict* done; } FcIfaceMerge;
static FcList* ExtensionMembersAgain(FcCtx* c, const FcClassExtensionDecl* e);
static void fcSubstTypeParams(FcCtx* c, FcList* members, FcList* from, FcList* types);
static FcTypeRef* fcTypeRefClone(FcCtx* c, const FcTypeRef* t);
static const char* IfaceBaseName(FcIfaceMerge* m, const FcTypeRef* t) {
    if (t->typeArgs && t->typeArgs->count > 0) {
        FcTypeRef mangled = *t;
        const char* name;
        mangled.baseName = fcFmt(m->c, "%s`%d", t->baseName, t->typeArgs->count);
        name = ResolveBaseName(m->c, &mangled, m->names);
        if (fcNameIn(m->names, name)) return name;
    }
    return ResolveBaseName(m->c, t, m->names);
}
static FcTypeRef* IfaceSubst(FcCtx* c, const FcTypeRef* t, FcList* typeParams, FcList* args) {
    FcTypeRef* r = fcTypeRefClone(c, t);
    if (typeParams && args) {   /* (a field declaration around the type: what the walk of the members replaces) */
        FcList* one = fcListNew(c);
        FcList* names = ExtTypeParamNames(c, typeParams);
        if (names->count > args->count) names->count = args->count;
        fcListAdd(c, one, FC_NEW(c, FcFieldDecl, .h = {SK_FieldDecl, 0, 0}, .type = r, .name = "", .arrayRanks = fcListNew(c)));
        fcSubstTypeParams(c, one, names, args);
    }
    return r;
}
/* the interfaces a list of bases names, with their bases: the nearest first, each once */
static FcList* IfaceViews(FcIfaceMerge* m, FcList* baseRefs) {
    FcList* views = fcListNew(m->c);
    int at, i, k;
    for (at = -1; at < views->count; at++) {
        FcIfaceView* v = at < 0 ? NULL : (FcIfaceView*)views->items[at];
        FcInterfaceDecl* id = v ? (FcInterfaceDecl*)fcDictGet(m->interfaces, v->name) : NULL;
        FcList* refs = v ? id->baseRefs : baseRefs;
        if (!refs) continue;
        for (i = 0; i < refs->count; i++) {
            const FcTypeRef* ref = (const FcTypeRef*)refs->items[i];
            const char* name = IfaceBaseName(m, ref);
            FcIfaceView* next;
            bool have = false;
            if (!fcDictHas(m->interfaces, name) || fcDictHas(m->classes, name)) continue;
            for (k = 0; k < views->count; k++) if (streq(((FcIfaceView*)views->items[k])->name, name)) have = true;
            if (have) continue;
            next = (FcIfaceView*)fcAlloc(m->c, sizeof *next);
            next->name = name;
            next->args = fcListNew(m->c);
            if (ref->typeArgs) for (k = 0; k < ref->typeArgs->count; k++) fcListAdd(m->c, next->args, v ? IfaceSubst(m->c, (const FcTypeRef*)ref->typeArgs->items[k], id->typeParams, v->args) : fcTypeRefClone(m->c, (const FcTypeRef*)ref->typeArgs->items[k]));
            fcListAdd(m->c, views, next);
        }
    }
    return views;
}
static void ParamRange(const FcList* params, int* least, int* most) {
    int i;
    *most = params->count;
    for (*least = 0, i = 0; i < params->count; i++) if (((FcLambdaParam*)params->items[i])->defaultValue == NULL) (*least)++;
}
static bool SameCall(const char* aName, const FcList* a, const char* bName, const FcList* b) {
    int al, am, bl, bm;
    if (!streq(aName, bName)) return false;
    ParamRange(a, &al, &am); ParamRange(b, &bl, &bm);
    return al <= bm && bl <= am;
}
static FcClassDecl* IfaceBaseClass(FcIfaceMerge* m, const FcClassDecl* cd) {
    int i;
    if (cd->baseRefs)
        for (i = 0; i < cd->baseRefs->count; i++) {
            FcClassDecl* b = (FcClassDecl*)fcDictGet(m->classes, IfaceBaseName(m, (const FcTypeRef*)cd->baseRefs->items[i]));
            if (b) return b;
        }
    return NULL;
}
/* the methods of the extension `x` for `cd`, whose view of the interface has the type arguments `args` */
static void IfaceAdd(FcIfaceMerge* m, FcClassDecl* cd, const FcIfaceExt* x, FcList* args) {
    FcCtx* c = m->c;
    FcList* members = fcListCopy(c, cd->members);
    int i, k, j, d;
    for (i = 0; i < x->blocks->count; i++) {
        const FcClassExtensionDecl* e = (const FcClassExtensionDecl*)x->blocks->items[i];
        FcList* again = ExtensionMembersAgain(c, e);
        if (e->typeParams && args) fcSubstTypeParams(c, again, e->typeParams, args);
        for (k = 0; k < again->count; k++) {
            FcMethodDecl* md = (FcMethodDecl*)again->items[k];
            const FcClassDecl* own = cd;
            bool hidden = false;
            for (d = 0; own && !hidden && d < 64; d++, own = IfaceBaseClass(m, own))
                for (j = 0; j < own->members->count && !hidden; j++) {
                    const FcStmt* s = (const FcStmt*)own->members->items[j];
                    if (s->kind == SK_MethodDecl && SameCall(((const FcMethodDecl*)s)->name, ((const FcMethodDecl*)s)->params, md->name, md->params)) hidden = true;
                }
            if (hidden) continue;
            md->ofInterface = true;
            fcListAdd(c, members, md);
        }
    }
    cd->members = members;
}
static void IfaceMergeClass(FcIfaceMerge* m, FcClassDecl* cd, int depth) {
    FcClassDecl* base;
    FcList* views;
    int i, k;
    if (depth > 64 || !fcSetAdd(m->done, cd->name)) return;
    if ((base = IfaceBaseClass(m, cd)) != NULL) IfaceMergeClass(m, base, depth + 1);
    if (!cd->baseRefs) return;
    views = IfaceViews(m, cd->baseRefs);
    for (i = 0; i < views->count; i++) {
        const FcIfaceView* v = (const FcIfaceView*)views->items[i];
        for (k = 0; k < m->exts->count; k++) if (streq(((FcIfaceExt*)m->exts->items[k])->decl->name, v->name)) IfaceAdd(m, cd, (FcIfaceExt*)m->exts->items[k], v->args);
    }
}
static FcTypeRef* IfaceNamed(FcCtx* c, const char* name) { return FC_NEW(c, FcTypeRef, .baseName = name, .bitWidth = FC_NULL_INT); }
static void IfaceValidate(FcCtx* c, const FcIfaceExt* x, FcList* views, FcDict* interfaces) {
    int i, k, j, q;
    for (i = 0; i < x->blocks->count; i++) {
        const FcClassExtensionDecl* e = (const FcClassExtensionDecl*)x->blocks->items[i];
        for (k = 0; k < e->members->count; k++) {
            const FcStmt* s = (const FcStmt*)e->members->items[k];
            const char* name = s->kind == SK_MethodDecl ? ((const FcMethodDecl*)s)->name : NULL;
            const char* what = name == NULL ? "an extension of an interface may only contain methods" : ((const FcMethodDecl*)s)->isStatic ? fcFmt(c, "static method '%s' is not allowed - an extension of an interface consists of instance methods only", name)
                : fcStartsWith(name, "operator") || streq(name, "GetIndex") || streq(name, "SetIndex") ? "an extension of an interface cannot overload operators" : ((const FcMethodDecl*)s)->isOverride
                ? fcFmt(c, "'%s' cannot be 'override' - a method of an extension of an interface replaces nothing, a method of the class itself comes first", name) : NULL;
            for (j = -1; !what && j < views->count; j++) {
                const FcInterfaceDecl* id = j < 0 ? x->decl : (const FcInterfaceDecl*)fcDictGet(interfaces, ((const FcIfaceView*)views->items[j])->name);
                for (q = 0; id && !what && q < id->methods->count; q++) {
                    const FcInterfaceMethodSig* sig = (const FcInterfaceMethodSig*)id->methods->items[q];
                    if (SameCall(sig->name, sig->params, name, ((const FcMethodDecl*)s)->params)) what = fcFmt(c, "the interface '%s' declares '%s' with this number of arguments itself", id->name, name);
                }
            }
            if (what) { c->err.source = s->source; fcThrow(c, FC_ERR_PARSE, s->line, 1, NULL, fcFmt(c, "'class extends %s': %s.", e->targetRef->baseName, what)); }
        }
    }
}
static FcList* MergeInterfaceExtensions(FcCtx* c, FcList* program, FcList* exts, FcList* names) {
    FcIfaceMerge m;
    FcList* result = fcListNew(c);
    int i, k;
    m.c = c; m.names = names; m.exts = exts; m.done = fcDictNew(c, FC_KEY_STR);
    m.classes = fcDictNew(c, FC_KEY_STR); m.interfaces = fcDictNew(c, FC_KEY_STR);
    for (i = 0; i < program->count; i++) {
        FcStmt* s = (FcStmt*)program->items[i];
        if (s->kind == SK_ClassDecl) { s = (FcStmt*)fcNodeDup(c, s, sizeof(FcClassDecl)); fcDictPut(m.classes, ((FcClassDecl*)s)->name, s); }
        else if (s->kind == SK_InterfaceDecl) fcDictPut(m.interfaces, ((FcInterfaceDecl*)s)->name, s);
        fcListAdd(c, result, s);
    }
    for (k = 0; k < exts->count; k++) {
        FcIfaceExt* x = (FcIfaceExt*)exts->items[k];
        FcList* own = fcListNew(c);
        fcListAdd(c, own, IfaceNamed(c, x->decl->name));
        IfaceValidate(c, x, IfaceViews(&m, own), m.interfaces);
    }
    for (i = 0; i < result->count; i++) if (((FcStmt*)result->items[i])->kind == SK_ClassDecl) IfaceMergeClass(&m, (FcClassDecl*)result->items[i], 0);
    /* what a value of the kind is a view of: the more derived one first */
    for (i = 0; i < 2; i++) {
        const char* kind = i == 0 ? "$array" : "$string";
        FcClassDecl* cd = NULL;
        FcList* args = fcListNew(c);
        int v;
        for (v = 0; v < 2; v++)
            for (k = 0; k < exts->count; k++) {
                FcIfaceExt* x = (FcIfaceExt*)exts->items[k];
                if (!streq(x->decl->name, v == 0 ? "IReadOnlyList" : "IEnumerable")) continue;
                if (!cd && (cd = (FcClassDecl*)fcDictGet(m.classes, kind)) == NULL) {
                    FcList* typeParams = NULL;
                    if (i == 0) {
                        FcTypeParam* tp = (FcTypeParam*)fcAlloc(c, sizeof *tp);
                        tp->name = "T"; tp->constraintGroups = fcListNew(c);
                        typeParams = fcListNew(c);
                        fcListAdd(c, typeParams, tp);
                    }
                    cd = FC_NEW(c, FcClassDecl, .h = ((FcStmt*)x->blocks->items[0])[0], .name = kind, .members = fcListNew(c), .typeParams = typeParams);
                    cd->h.kind = SK_ClassDecl;
                    fcListAdd(c, result, cd);
                }
                if (args->count == 0) fcListAdd(c, args, IfaceNamed(c, i == 0 ? ((FcTypeParam*)cd->typeParams->items[0])->name : "char"));
                IfaceAdd(&m, cd, x, args);
            }
    }
    for (k = 0; k < exts->count; k++) {
        const FcIfaceExt* x = (const FcIfaceExt*)exts->items[k];
        const FcStmt* first = (const FcStmt*)x->blocks->items[0];
        FcList* members = fcListNew(c);
        for (i = 0; i < x->blocks->count; i++) {
            const FcClassExtensionDecl* e = (const FcClassExtensionDecl*)x->blocks->items[i];
            int q;
            if (e->typeParams) fcRenameTypeParams(c, e->members, e->typeParams, ExtTypeParamNames(c, x->decl->typeParams));
            for (q = 0; q < e->members->count; q++) fcListAdd(c, members, e->members->items[q]);
        }
        fcListAdd(c, result, FC_NEW(c, FcClassDecl, .h = {SK_ClassDecl, first->source, first->line}, .name = fcFmt(c, "$%s", x->decl->name), .members = members, .typeParams = x->decl->typeParams,
            .ofInterface = true));
    }
    return result;
}

/* how an extension names the type parameters of what it extends (`typeParams` of `cd` or `id`; type arguments are required, DECISIONS Nachtrag 21.12.2026 (6)
 * point 5): as many as there are, and none of them a type of the file */
static void CheckExtTypeParams(FcCtx* c, FcList* program, const FcClassExtensionDecl* e, const char* name, FcList* typeParams, const char* kind) {
    int have = typeParams ? typeParams->count : 0, written = e->typeParams ? e->typeParams->count : 0, m;
    const char* plain = strchr(name, '`') ? fcStrN(c, name, (size_t)(strchr(name, '`') - name)) : name;
    if (have > 0 && written == 0) {
        FcBuf b = {0};
        int q;
        for (q = 0; q < have; q++) { if (q) fcBufStr(&b, ", "); fcBufStr(&b, ((FcTypeParam*)typeParams->items[q])->name); }
        fcThrow(c, FC_ERR_PARSE, e->h.line, 1, NULL, fcFmt(c, "'class extends %s': '%s' is a generic %s - the extension names its type parameters: 'class extends %s<%s>'",
            e->targetRef->baseName, plain, kind, e->targetRef->baseName, fcBufDone(c, &b)));
    }
    if (have == 0 && written > 0)
        fcThrow(c, FC_ERR_PARSE, e->h.line, 1, NULL, fcFmt(c, "'class extends %s<...>': '%s' is not generic, so the extension names no type parameters", e->targetRef->baseName, plain));
    if (have != written)
        fcThrow(c, FC_ERR_PARSE, e->h.line, 1, NULL, fcFmt(c, "'class extends %s<...>': '%s' has %d type parameter(s), the extension names %d", e->targetRef->baseName, plain, have, written));
    /* (no concrete type arguments: `class extends List<Dog>` of a class, an interface or an enum of the same file names no type
     * parameter - as `class extends Dog[]` above; a name of another file may be one, a program with a class `T` beside linq's) */
    for (m = 0; m < written; m++)
        if (fcFileDeclaresType(program, e->h.source, (const char*)e->typeParams->items[m]))
            fcThrow(c, FC_ERR_PARSE, e->h.line, 1, NULL, fcFmt(c, FC_EXT_TYPE_ARG_TEXT, e->targetRef->baseName, (const char*)e->typeParams->items[m],
                (const char*)e->typeParams->items[m], plain, e->targetRef->baseName, plain));
}
static FcList* MergeClassExtensions(FcCtx* c, FcList* program) {
    FcList* extensions = fcListNew(c);
    FcList* baseTypeNames = fcListNew(c);
    FcList* baseTypeLists = fcListNew(c);
    FcList* rest = fcListNew(c);
    FcList* result;
    FcList* knownNames = fcListNew(c);
    FcList* extendedNames = fcListNew(c);
    FcList* interfaceExts = fcListNew(c);
    int i, k, m;
    for (i = 0; i < program->count; i++) {
        FcStmt* s = (FcStmt*)program->items[i];
        if (s->kind == SK_ClassExtensionDecl && IsExtendable(((FcClassExtensionDecl*)s)->targetRef->baseName)) {
            const char* name = ((FcClassExtensionDecl*)s)->targetRef->baseName;
            int at = -1;
            for (k = 0; k < baseTypeNames->count; k++) if (streq((const char*)baseTypeNames->items[k], name)) at = k;
            if (at < 0) { fcListAdd(c, baseTypeNames, (void*)name); fcListAdd(c, baseTypeLists, fcListNew(c)); at = baseTypeNames->count - 1; }
            fcListAdd(c, (FcList*)baseTypeLists->items[at], s);
        } else if (s->kind == SK_ClassExtensionDecl) fcListAdd(c, extensions, s);
        else fcListAdd(c, rest, s);
    }
    for (k = 0; k < baseTypeNames->count; k++) {
        FcList* list = (FcList*)baseTypeLists->items[k];
        FcClassExtensionDecl* first = (FcClassExtensionDecl*)list->items[0];
        FcList* members = fcListNew(c);
        FcList* typeParams = NULL;
        if (first->elementParam) {   /* (`class extends T[]`: the class of the array methods has the element type as its type parameter) */
            FcTypeParam* tp = (FcTypeParam*)fcAlloc(c, sizeof *tp);
            tp->name = first->elementParam; tp->constraintGroups = fcListNew(c); tp->variance = 0;
            typeParams = fcListNew(c);
            fcListAdd(c, typeParams, tp);
        }
        for (i = 0; i < list->count; i++) {
            FcClassExtensionDecl* e = (FcClassExtensionDecl*)list->items[i];
            FcList* ms = e->members;
            /* (no concrete element types, ARRAY_EXTENSIONS 7.2: `class extends Dog[]` of a class, an interface or an enum declared in the same file is
             * no type parameter) */
            for (m = 0; e->elementParam && m < program->count; m++) {
                FcStmt* s = (FcStmt*)program->items[m];
                const char* known = s->kind == SK_ClassDecl ? ((FcClassDecl*)s)->name : s->kind == SK_InterfaceDecl ? ((FcInterfaceDecl*)s)->name
                    : s->kind == SK_EnumDecl ? ((FcEnumDecl*)s)->name : NULL;
                const char* last;
                size_t n = strlen(e->elementParam);
                /* (of the same file: a type parameter may be named like a class of another file - a program with a class `T` beside linq's `T[]`) */
                if (!known || s->source != e->h.source) continue;
                last = strrchr(known, '.') ? strrchr(known, '.') + 1 : known;
                if (strncmp(last, e->elementParam, n) == 0 && (last[n] == 0 || last[n] == '`'))
                    fcThrow(c, FC_ERR_PARSE, e->h.line, 1, NULL, fcFmt(c, "'class extends %s[]': '%s' is a type of this file - an extension of arrays names a type parameter for the element type, not a type: write 'class extends T[]' (it extends every array, 'T' is the element type)",
                        e->elementParam, e->elementParam));
            }
            if (first->elementParam && e->elementParam && !streq(e->elementParam, first->elementParam)) {
                FcList* from = fcListNew(c);
                FcList* to = fcListNew(c);
                fcListAdd(c, from, (void*)e->elementParam); fcListAdd(c, to, (void*)first->elementParam);
                fcRenameTypeParams(c, ms, from, to);
            }
            for (m = 0; m < ms->count; m++) fcListAdd(c, members, ms->items[m]);
        }
        fcListAdd(c, rest, FC_NEW(c, FcClassDecl, .h = {SK_ClassDecl, first->h.source, first->h.line}, .name = fcFmt(c, "$%s", (const char*)baseTypeNames->items[k]), .members = members,
            .typeParams = typeParams));
    }
    if (extensions->count == 0) return rest;
    for (i = 0; i < rest->count; i++) if (((FcStmt*)rest->items[i])->kind == SK_ClassDecl) fcListAdd(c, knownNames, (void*)((FcClassDecl*)rest->items[i])->name);
    for (i = 0; i < rest->count; i++) if (((FcStmt*)rest->items[i])->kind == SK_InterfaceDecl) fcListAdd(c, knownNames, (void*)((FcInterfaceDecl*)rest->items[i])->name);
    result = fcListNew(c);
    for (i = 0; i < rest->count; i++) {
        FcStmt* s = (FcStmt*)rest->items[i];
        if (s->kind == SK_ClassDecl) {
            FcClassDecl* cd = (FcClassDecl*)s;
            FcList* extra = fcListNew(c);
            for (k = 0; k < extensions->count; k++) {
                FcClassExtensionDecl* e = (FcClassExtensionDecl*)extensions->items[k];
                if (streq(ExtensionTarget(c, e, knownNames), cd->name)) {
                    int have = cd->typeParams ? cd->typeParams->count : 0;
                    CheckExtTypeParams(c, program, e, cd->name, cd->typeParams, "class");
                    if (have > 0) {
                        FcList* from = e->typeParams;   /* (names) */
                        FcList* to = ExtTypeParamNames(c, cd->typeParams);
                        bool same = true;
                        int q;
                        for (q = 0; q < have; q++) if (!streq((const char*)from->items[q], (const char*)to->items[q])) same = false;
                        if (!same) fcRenameTypeParams(c, e->members, from, to);
                    }
                    for (m = 0; m < e->members->count; m++) fcListAdd(c, extra, e->members->items[m]);
                }
            }
            if (extra->count > 0) {
                FcList* members = fcListCopy(c, cd->members);
                for (m = 0; m < extra->count; m++) fcListAdd(c, members, extra->items[m]);
                cd = (FcClassDecl*)fcNodeDup(c, cd, sizeof *cd);
                cd->members = members;
                fcListAdd(c, extendedNames, (void*)cd->name);
            }
            fcListAdd(c, result, cd);
            continue;
        }
        if (s->kind == SK_InterfaceDecl) {
            FcInterfaceDecl* id = (FcInterfaceDecl*)s;
            FcIfaceExt* x = NULL;
            for (k = 0; k < extensions->count; k++) {
                FcClassExtensionDecl* e = (FcClassExtensionDecl*)extensions->items[k];
                if (fcNameIn(extendedNames, id->name) || !streq(ExtensionTarget(c, e, knownNames), id->name)) continue;
                CheckExtTypeParams(c, program, e, id->name, id->typeParams, "interface");
                if (!x) { x = (FcIfaceExt*)fcAlloc(c, sizeof *x); x->decl = id; x->blocks = fcListNew(c); fcListAdd(c, interfaceExts, x); }
                fcListAdd(c, x->blocks, e);
            }
            if (x) fcListAdd(c, extendedNames, (void*)id->name);
        }
        fcListAdd(c, result, s);
    }
    for (k = 0; k < extensions->count; k++) {
        FcClassExtensionDecl* e = (FcClassExtensionDecl*)extensions->items[k];
        if (!c->oneFile && !fcNameIn(extendedNames, ExtensionTarget(c, e, knownNames)))
            fcThrow(c, FC_ERR_PARSE, e->h.line, 1, NULL, fcFmt(c, "'class extends %s' - class '%s' is not known in the same program (extensions cannot create a new class).",
                e->targetRef->baseName, e->targetRef->baseName));
    }
    return interfaceExts->count > 0 ? MergeInterfaceExtensions(c, result, interfaceExts, knownNames) : result;
}

static void FlattenInto(FcCtx* c, FcList* program, FcList* result) {
    int i;
    for (i = 0; i < program->count; i++) {
        FcStmt* s = (FcStmt*)program->items[i];
        if (s->kind == SK_NamespaceDecl) FlattenInto(c, ((FcNamespaceDecl*)s)->members, result);
        else fcListAdd(c, result, s);
    }
}
static FcList* FlattenNamespaceWrappers(FcCtx* c, FcList* program) { FcList* r = fcListNew(c); FlattenInto(c, program, r); return r; }

/* ParseMultiple: a ParseException of a source without a file of its own gets the name of the source */
typedef struct FcMultiState { FcProcessed** sources; int count; FcTokens* tokenLists; FcList* unitDecls; FcList* combined; FcList* parsed; } FcMultiState;

/* (FcCtx.recovered) the tokens of a source with an error in a token - a string still open - : the rest of its line is left out, then the whole line */
static FcTokens LexRecovering(FcCtx* c, FcMultiState* m, int i) {
    FcProcessed* src = m->sources[i];
    uint16_t* text = (uint16_t*)fcAlloc(c, ((size_t)src->length + 1) * sizeof *text);
    FcTokens volatile tokens;
    volatile bool done = false;
    volatile int round, lastLine = 0;
    if (src->length) memcpy(text, src->source, (size_t)src->length * sizeof *text);
    memset((void*)&tokens, 0, sizeof tokens);
    for (round = 0; round < 100 && !done; round++) {
        FC_TRY(c) {
            *(FcTokens*)&tokens = fcTokenizeHeap(c, text, src->length);
            done = true;
        } FC_CATCH(c) {
            int line = 1, at = 0, k;
            FcError e = c->err;
            if (e.kind != FC_ERR_LEX || round == 99) fcRethrow(c);
            while (at < src->length && line < e.line) if (text[at++] == '\n') line++;
            k = at;
            if (e.line != lastLine) {
                FcRecovered* r = (FcRecovered*)fcAlloc(c, sizeof *r);
                r->error = e; r->error.source = r->source = i;
                r->names = fcListNew(c); r->memberFrom = r->memberTo = 0;
                fcListAdd(c, c->recovered, r);
                if (e.column > 1) k += e.column - 1;
                while (k > at && (k >= src->length || (k < src->length && text[k] == '\n'))) k--;
            }
            lastLine = e.line;
            for (; k < src->length && text[k] != '\n'; k++) text[k] = ' ';
        } FC_END_TRY;
    }
    return *(FcTokens*)&tokens;
}
static void fcMultiLex(FcCtx* c, FcMultiState* m, int i) {
    FC_TRY(c) {
        FcList* decls;
        int k;
        m->tokenLists[i] = c->recovered && i > 0 ? LexRecovering(c, m, i) : fcTokenizeHeap(c, m->sources[i]->source, m->sources[i]->length);   /* (freed when the source is parsed) */
        decls = FindUnitDecls(c, m->tokenLists[i], i);
        for (k = 0; k < decls->count; k++) {
            FcUnitDeclAt* at = (FcUnitDeclAt*)fcAlloc(c, sizeof *at);
            at->decl = (FcUnitDeclStmt*)decls->items[k];
            at->file = m->sources[i]->name;
            fcListAdd(c, m->unitDecls, at);
        }
        FindNamespaces(c, &m->tokenLists[i], &c->declaredNamespaces);
    } FC_CATCH(c) {
        if (c->err.kind == FC_ERR_PARSE && m->sources[i]->name && !c->err.file) c->err.file = m->sources[i]->name;
        if ((c->err.kind == FC_ERR_PARSE || c->err.kind == FC_ERR_LEX) && c->err.source < 0) c->err.source = i;   /* (its line: fcLineOrigin) */
        fcRethrow(c);
    } FC_END_TRY;
}
/* (FcCtx.splitDots) has the source such a `.`? */
static bool SplitsDots(FcCtx* c, int source) {
    int k;
    if (c->splitDots) for (k = 0; k < c->openDots->count; k++) if (((FcOpenDot*)c->openDots->items[k])->source == source) return true;
    return false;
}
/* Does the source parse as it stands? (FcCtx.recovered: only one that does not is read going on behind its errors.) What the attempt noted on the way is taken back. */
static bool ParsesAsItStands(FcCtx* c, FcMultiState* m, int i) {
    volatile bool ok = true;
    int diags = c->diags ? c->diags->count : 0, declared = c->declared ? c->declared->count : 0;
    FC_TRY(c) {
        m->parsed = ParseProgram(ForSource(c, m->tokenLists[i], m->sources[i], i));
    } FC_CATCH(c) {
        if (c->err.kind != FC_ERR_PARSE) fcRethrow(c);
        ok = false;
    } FC_END_TRY;
    if (ok && !SplitsDots(c, i)) return true;
    if (c->diags) c->diags->count = diags;
    if (c->declared) c->declared->count = declared;
    return false;
}
static void fcMultiParse(FcCtx* c, FcMultiState* m, int i) {
    FC_TRY(c) {
        FcList* stmts;
        int k;
        if (c->recovered != NULL && i > 0 && ParsesAsItStands(c, m, i)) stmts = m->parsed;
        else {
            FcParser* p = ForSource(c, m->tokenLists[i], m->sources[i], i);
            p->recover = c->recovered != NULL && i > 0;
            stmts = ParseProgram(p);
        }
        for (k = 0; k < stmts->count; k++) if (((FcStmt*)stmts->items[k])->kind != SK_UnitDeclStmt) fcListAdd(c, m->combined, stmts->items[k]);
        ParseMapClasses(c, m->combined, i, m->sources[i]->name);
    } FC_CATCH(c) {
        if (c->err.kind == FC_ERR_PARSE && m->sources[i]->name && !c->err.file) c->err.file = m->sources[i]->name;
        if ((c->err.kind == FC_ERR_PARSE || c->err.kind == FC_ERR_LEX) && c->err.source < 0) c->err.source = i;
        fcRethrow(c);
    } FC_END_TRY;
}

/* the line maps of the sources for what reports a line (fcLineOrigin): the files included into each as sources after the program's */
static void fcRegisterLineMaps(FcCtx* c, FcProcessed** sources, int count) {
    int i, k;
    c->lineSources = sources;
    c->lineSourceTotal = c->lineSourceCount = count;
    c->lineIncluded = fcListNew(c);
    for (i = 0; i < count; i++) {
        FcLineMap* lm = sources[i] ? sources[i]->lines : NULL;
        if (!lm) continue;
        lm->firstIncluded = c->lineIncluded->count;
        for (k = 0; k < lm->files->count; k++) { ((FcIncludedFile*)lm->files->items[k])->includer = i; fcListAdd(c, c->lineIncluded, lm->files->items[k]); }
    }
}

/* `int[wide]` of the prelude: what counts the elements of any array - an `int[64]` in a program with a narrower `int`, which can have arrays longer than its
 * `int` counts (`#arraywidth`, SPEC 8.2.3), else the plain `int` (the bytecode of a program with 64 bits stays as it is). The columns stay. */
static void WideInts(FcCtx* c, FcProcessed* prelude) {
    static const char from[] = "int[wide]";
    const char* to = c->wideElems ? "int[64]  " : "int      ";
    uint16_t* text = NULL;
    int i, k;
    for (i = 0; i + 9 <= prelude->length; i++) {
        for (k = 0; k < 9 && prelude->source[i + k] == (uint16_t)from[k]; k++) { }
        if (k < 9) continue;
        if (text == NULL) {
            text = (uint16_t*)fcAlloc(c, ((size_t)prelude->length + 1) * sizeof *text);
            memcpy(text, prelude->source, (size_t)prelude->length * sizeof *text);
        }
        for (k = 0; k < 9; k++) text[i + k] = (uint16_t)to[k];
    }
    if (text != NULL) prelude->source = text;
}
FcList* fcParseMultiple(FcCtx* c, FcProcessed** sources, int count) {
    FcMultiState m;
    FcList* converters;
    bool argumentException = false;
    int i;
    if (count > 1) WideInts(c, sources[0]);
    fcRegisterLineMaps(c, sources, count);
    fcNoWarnReport(c);
    m.sources = sources;
    m.count = count;
    m.tokenLists = (FcTokens*)fcAlloc(c, sizeof(FcTokens) * (size_t)count);
    m.unitDecls = fcListNew(c);
    m.combined = fcListNew(c);
    fbMapFree(&c->declaredNamespaces);
    c->sourceImportNamespaces = NULL;
    for (i = 0; i < count; i++) fcMultiLex(c, &m, i);
    DefineUnits(c, m.unitDecls);
    FindExceptionNames(c, sources, m.tokenLists, count);
    /* (the tokens of a source are dropped once it is parsed: the AST keeps their texts, not them) */
    for (i = 0; i < count; i++) { fcMultiParse(c, &m, i); free(m.tokenLists[i].items); m.tokenLists[i].items = NULL; m.tokenLists[i].count = m.tokenLists[i].cap = 0; }
    converters = UnitConverterClasses(c, m.unitDecls);
    for (i = 0; i < converters->count; i++) fcListAdd(c, m.combined, converters->items[i]);
    for (i = 0; i < m.combined->count; i++) {
        FcStmt* s = (FcStmt*)m.combined->items[i];
        if (s->kind == SK_ClassDecl && streq(((FcClassDecl*)s)->name, "ArgumentException")) argumentException = true;
    }
    if (!argumentException) {
        FcList* kept = fcListNew(c);
        for (i = 0; i < m.combined->count; i++) {
            FcStmt* s = (FcStmt*)m.combined->items[i];
            if (s->kind == SK_ClassDecl && fcStartsWith(((FcClassDecl*)s)->name, "__enum_")) continue;
            fcListAdd(c, kept, s);
        }
        m.combined = kept;
    }
    return MergeClassExtensions(c, DisambiguateGenericClasses(c, LetOwnExceptionReplacePrelude(c, FlattenNamespaceWrappers(c, m.combined), count)));
}

/* ---- the program of one source ---- */
static FcList* EnumHelperClass(FcParser* p, FcEnumDecl* ed);

static bool TryParseWarn(FcParser* p);
static FcStmt* ParseGlobalHandlerDecl(FcParser* p);
/* `( ... ) {` from here? */
static bool BlockAfterParens(FcParser* p, int offset) {
    int depth = 0;
    if (PeekAt(p, offset)->type != TT_LParen) return false;
    for (;; offset++) {
        FcTokenType t = PeekAt(p, offset)->type;
        if (t == TT_Eof) return false;
        if (t == TT_LParen) depth++;
        else if (t == TT_RParen && --depth == 0) return PeekAt(p, offset + 1)->type == TT_LBrace;
    }
}
/* `catch (e) { ... }`: the handler of a block (SPEC 7.3, 7.4). Any other `catch` stands in front of an expression (SPEC 7.7): the `{` behind the closing
 * parenthesis decides, also on the next line. */
static bool CatchBlockAhead(FcParser* p) { return Check(p, TT_Catch) && BlockAfterParens(p, 1); }
static bool NextLooksLikeGlobalHandler(FcParser* p) {
    return PeekAt(p, 1)->type == TT_Terminate || (PeekAt(p, 1)->type == TT_Identifier && streq(PeekAt(p, 1)->lexeme, "threads") && BlockAfterParens(p, 2));
}

/* the column of the first token of the line of the token `at` */
static int LineStartColumn(FcParser* p, int at) { while (at > 0 && !p->tokens[at].newlineBefore) at--; return p->tokens[at].column; }
/* ---- going on after an error (the editor: FcCtx.recovered) ----
 * `forge serve` reads a text while it is typed: what is wrong in one statement must not hide what is wrong in the others. Only a source that did not parse
 * is read this way, once more (ParsesAsItStands); a build stops at the first error. What is left out is a whole statement or a whole member; where a `}` is missing, the
 * columns say it - a member, a class or a `}` that stands further left than the block began. */
static FcRecovered* RecoverNote(FcParser* p, const FcError* e, int from, int to) {
    FcCtx* c = p->ctx;
    FcRecovered* r = (FcRecovered*)fcAlloc(c, sizeof *r);
    int k;
    r->error = *e;
    r->error.source = p->sourceIndex;
    if (p->fileName && !r->error.file) r->error.file = p->fileName;
    r->source = p->sourceIndex;
    r->names = fcListNew(c);
    r->memberFrom = r->memberTo = 0;
    for (k = from; k < to; k++) {   /* (what was declared there: the program goes without it) */
        const FcToken* t = &p->tokens[k];
        const FcToken* b = k > from ? &p->tokens[k - 1] : NULL;
        if (t->type != TT_Identifier) continue;
        if (b == NULL || t->newlineBefore) { if (p->tokens[k + 1].type == TT_Assign || (p->tokens[k + 1].type == TT_LParen && p->bracketDepth == 0)) fcListAdd(c, r->names, (void*)t->lexeme); continue; }
        if (b->type == TT_Identifier || IsTypeKeyword(b->type) || b->type == TT_Gt || b->type == TT_RBracket || b->type == TT_Var || b->type == TT_Comma || b->type == TT_LParen || b->type == TT_Interface || b->type == TT_Enum || b->type == TT_Func || b->type == TT_Actor)
            fcListAdd(c, r->names, (void*)t->lexeme);
    }
    fcListAdd(c, c->recovered, r);
    return r;
}
static bool StartsMember(FcTokenType t) {
    return t == TT_Public || t == TT_Private || t == TT_Protected || t == TT_Static || t == TT_Override || t == TT_Class || t == TT_Interface || t == TT_Enum || t == TT_Namespace || t == TT_Construct
        || t == TT_Destruct || t == TT_Actor;
}
/* The end of the program inside a block, or a token that lies outside of it by its column: the `}` of the block that began at the token `open` is missing. It is
 * noted (once for the end of the program) and the block ends here. */
static bool BraceMissing(FcParser* p, int open, int begun, const char* message) {
    const FcToken* t = Peek(p);
    FcError e;
    int column;
    if (!p->recover) return false;
    if (t->type != TT_Eof) {
        if (!t->newlineBefore) return false;
        column = LineStartColumn(p, open);   /* (the `{` may stand on a continuation line, further right than the statement) */
        if (begun < open && LineStartColumn(p, begun) < column) column = LineStartColumn(p, begun);
        if (t->column > column || (t->column == column && (t->type == TT_RBrace || !StartsMember(t->type)))) return false;
        if (t->type != TT_RBrace && !StartsMember(t->type)) return false;
    }
    memset(&e, 0, sizeof e);
    e.kind = FC_ERR_PARSE; e.message = message; e.line = p->tokens[open].line; e.column = p->tokens[open].column;
    if (t->type != TT_Eof || !p->endNoted) RecoverNote(p, &e, open, open);
    if (t->type == TT_Eof) p->endNoted = true;
    return true;
}
/* past what began at `start` and went wrong at `at`: to the next line that is no continuation (not further right than the first), a `;` or the `}` around it */
static void RecoverSkip(FcParser* p, int start, int at) {
    int k, level = 0, column = LineStartColumn(p, start);
    for (k = start; k < p->count - 1; k++) {
        const FcToken* t = &p->tokens[k];
        if (k > start && level == 0) {
            if (t->type == TT_RBrace) break;
            if (k >= at && t->newlineBefore && (t->column <= column || StartsMember(t->type))) break;
        }
        if (level > 0 && k > at && t->newlineBefore && t->column <= column && (t->column < column || StartsMember(t->type)) && t->type != TT_RBrace) break;   /* (a `}` is missing in it) */
        if (t->type == TT_LBrace) level++;
        else if (t->type == TT_RBrace && level > 0) level--;
        else if (t->type == TT_Semicolon && level == 0 && k >= at) { k++; break; }
    }
    p->pos = k;
}
/* What is missing at the end of a line is found at the first token of the next one (`int y = 3 +`, `var x = `): it is said where it is missing. */
static void RecoverPlace(FcParser* p, FcError* e, int start, int at) {
    const FcToken* t = &p->tokens[at];
    const FcToken* before = at > start ? &p->tokens[at - 1] : NULL;
    if (before == NULL || (!t->newlineBefore && t->type != TT_Eof) || before->line >= t->line || e->line != t->line || e->column != t->column) return;
    e->line = before->line; e->column = before->column + before->length;
    {   /* (the hint about a keyword speaks of the token of the next line) */
        const char* hint = KeywordHint(p, e->message, t);
        size_t n = strlen(hint), all = strlen(e->message);
        if (n > 0 && n < all && streq(e->message + all - n, hint)) e->message = fcStrN(p->ctx, e->message, all - n);
    }
    if (fcStartsWith(e->message, "Unexpected token '"))
        e->message = t->type == TT_Eof ? "Something is missing at the end of the line" : S(p, "Something is missing at the end of the line: the next one begins with '%s'", t->lexeme);
}
/* ParseStatement (or `member`: ParseClassMember), going on after an error; NULL: there was one and nothing is left */
static void* ParseRecovering(FcParser* p, void* (*parse)(FcParser*)) {
    FcCtx* c = p->ctx;
    FcParser* saved;
    void* volatile result = NULL;
    int lists[5];
    if (!p->recover) return parse(p);
    saved = (FcParser*)fcAlloc(c, sizeof *saved);
    *saved = *p;
    p->begun = p->pos;
    lists[0] = p->withVarStack->count; lists[1] = p->captureUses->count; lists[2] = p->pendingStmts->count; lists[3] = p->patterns->count; lists[4] = p->usingNamespaces->count;
    FC_TRY(c) {
        result = parse(p);
        p->begun = saved->begun;
    } FC_CATCH(c) {
        FcError e = c->err;
        int at = p->pos, patternTemps = p->patternTemps, withCounter = p->withCounter, switchCounter = p->switchCounter;
        bool endNoted = p->endNoted;
        if (e.kind != FC_ERR_PARSE) fcRethrow(c);
        pRunCleanupsTo(p, saved->cleanupCount);
        *p = *saved;
        p->endNoted = endNoted; p->patternTemps = patternTemps; p->withCounter = withCounter; p->switchCounter = switchCounter;
        p->withVarStack->count = lists[0]; p->captureUses->count = lists[1]; p->pendingStmts->count = lists[2]; p->patterns->count = lists[3]; p->usingNamespaces->count = lists[4];
        RecoverSkip(p, saved->pos, at);
        if (p->pos == saved->pos && !Check(p, TT_Eof)) Advance(p);
        p->bracketDepth = saved->bracketDepth;
        RecoverPlace(p, &e, saved->pos, at);
        RecoverNote(p, &e, saved->pos, p->pos);
        result = NULL;
    } FC_END_TRY;
    return result;
}
static void* StatementToParse(FcParser* p) { return ParseStatement(p); }
static void* MemberToParse(FcParser* p) { return ParseClassMember(p); }
/* ParseClassMember with its errors noted, and where the member lies noted with them */
static FcList* ParseMemberRecovering(FcParser* p) {
    int before, line, i;
    FcList* m;
    if (!p->recover) return ParseClassMember(p);
    before = p->ctx->recovered->count; line = Peek(p)->line;
    m = (FcList*)ParseRecovering(p, MemberToParse);
    for (i = before; i < p->ctx->recovered->count; i++) {
        FcRecovered* r = (FcRecovered*)p->ctx->recovered->items[i];
        if (r->memberFrom == 0) { r->memberFrom = line; r->memberTo = p->pos > 0 ? Previous(p)->line : line; }
    }
    return m ? m : L(p);
}
/* the `}` of a body whose `{` is the token `open` */
static void ExpectClosing(FcParser* p, int open, int begun, const char* message) { if (BraceMissing(p, open, begun, message)) return; Expect(p, TT_RBrace, message); }

static FcList* ParseProgram(FcParser* p) {
    FcList* statements = L(p);
    FcStmt* one;
    int i, k;
    while (!Check(p, TT_Eof)) {
        if (Match(p, TT_Semicolon)) continue;
        if (TryParseWarn(p)) continue;
        if (Check(p, TT_Catch) && NextLooksLikeGlobalHandler(p)) LA(p, statements, ParseGlobalHandlerDecl(p));
        else if (IsUnitDeclStart(p)) LA(p, statements, ParseUnitDecl(p));
        else if ((one = (FcStmt*)ParseRecovering(p, StatementToParse)) != NULL) LA(p, statements, one);
    }
    for (i = 0; i < p->enumDecls->count; i++) {
        FcList* helper = EnumHelperClass(p, (FcEnumDecl*)p->enumDecls->items[i]);
        for (k = 0; k < helper->count; k++) LA(p, statements, helper->items[k]);
    }
    for (i = 0; i < p->hoistedInlineC->count; i++) LA(p, statements, p->hoistedInlineC->items[i]);
    return statements;
}

static const char* EnumHelperClassName(FcParser* p, const char* enumName) {
    char* n = (char*)S(p, "__enum_%s", enumName);
    char* q;
    for (q = n; *q; q++) if (*q == '.') *q = '_';
    return n;
}

static FcList* EnumHelperClass(FcParser* p, FcEnumDecl* ed) {
    FcBuf name = {0}, parse = {0}, defined = {0}, values = {0}, source = {0};
    int64_t* seen = (int64_t*)fcAlloc(p->ctx, sizeof(int64_t) * (size_t)(ed->members->count + 1));
    int seenCount = 0, i, k;
    int64_t next = 0;
    FcParser* parser;
    fcBufStr(&name, ""); fcBufStr(&parse, ""); fcBufStr(&defined, ""); fcBufStr(&values, "");
    for (i = 0; i < ed->members->count; i++) {
        FcEnumMember* m = (FcEnumMember*)ed->members->items[i];
        int64_t value = m->valueExpr && m->valueExpr->kind == EK_LiteralExpr && ((FcLiteralExpr*)m->valueExpr)->value.kind == VK_Int ? ((FcLiteralExpr*)m->valueExpr)->value.i : next;
        bool isNew = true;
        next = (int64_t)((uint64_t)value + 1);
        for (k = 0; k < seenCount; k++) if (seen[k] == value) isNew = false;
        if (isNew) {
            seen[seenCount++] = value;
            fcBufFmt(&name, "if (v == %" PRId64 ") { return \"%s\" } ", value, m->name);
            fcBufFmt(&defined, "if (v == %" PRId64 ") { return true } ", value);
            fcBufFmt(&values, "%s%s.%s", values.len ? ", " : "", ed->name, m->name);
        }
        fcBufFmt(&parse, "if (s == \"%s\") { return %s.%s } ", m->name, ed->name, m->name);
    }
    fcBufFmt(&source, "class %s {\n", EnumHelperClassName(p, ed->name));
    fcBufFmt(&source, "    public static string Name(any v) { %sreturn \"\" + (v!int) }\n", name.p);
    fcBufFmt(&source, "    public static %s Parse(string s) { %sthrow new ArgumentException(\"'\" + s + \"' is not a member of '%s'.\") }\n", ed->name, parse.p, ed->name);
    fcBufFmt(&source, "    public static bool IsDefined(any v) { %sreturn false }\n", defined.p);
    fcBufFmt(&source, "    public static %s[] Values() { return [%s] }\n", ed->name, values.p);
    fcBufStr(&source, "}");
    fcBufFree(&name); fcBufFree(&parse); fcBufFree(&defined); fcBufFree(&values);
    parser = fcParserNew(p->ctx, fcTokenizeFc8(p->ctx, fcBufDone(p->ctx, &source)));
    parser->sourceIndex = p->sourceIndex;
    parser->fileName = p->fileName;
    return ParseProgram(parser);
}

/* ---- own units: `prefixed unit Volt: V`, `unit Inch: in { coerce m => 0.0254 }` ---- */
static bool IsUnitDeclStart(FcParser* p) {
    int i = 0;
    FcToken* u;
    if (Check(p, TT_Identifier) && (streq(Peek(p)->lexeme, "prefixed") || streq(Peek(p)->lexeme, "unprefixed"))) i = 1;
    u = PeekAt(p, i);
    return u->type == TT_Identifier && streq(u->lexeme, "unit") && IsWord(PeekAt(p, i + 1)) && PeekAt(p, i + 2)->type == TT_Colon
        && (i == 0 || PeekAt(p, 1)->line == Peek(p)->line);
}

static const char* UnitPowers(FcParser* p, const char* unit, const FcToken* at);
static const char* ParseCombinedUnitTail(FcParser* p);

static FcStmt* ParseUnitDecl(FcParser* p) {
    int line = Peek(p)->line;
    bool prefixed = false;
    FcToken* nameTok;
    FcToken* symbolTok;
    FcList* coerces = L(p);
    if (streq(Peek(p)->lexeme, "prefixed") || streq(Peek(p)->lexeme, "unprefixed")) prefixed = streq(Advance(p)->lexeme, "prefixed");
    Advance(p);
    nameTok = Advance(p);
    Expect(p, TT_Colon, "Expected ':' and the symbol of the unit after its name");
    symbolTok = Peek(p);
    if (!IsWord(symbolTok) || !fcAllUnits(symbolTok->lexeme, fcIsLetter) || symbolTok->line != nameTok->line)
        Error(p, "Expected the symbol of the unit after ':' - letters only ('in', 'V', 'Pa'), it stands directly after a number (5in)", symbolTok);
    Advance(p);
    if (Check(p, TT_LBrace)) {
        Advance(p);
        while (!Check(p, TT_RBrace)) {
            int coerceLine;
            FcCoerceDirection direction = COE_Factor;
            const char* target;
            FcUnitCoerce* uc;
            if (Match(p, TT_Semicolon)) continue;
            if (!(Check(p, TT_Identifier) && streq(Peek(p)->lexeme, "coerce")))
                Error(p, "Expected 'coerce' in the body of a unit ('coerce m => 0.0254', 'coerce to m => value * 0.0254', 'coerce from m => value / 0.0254')", Peek(p));
            coerceLine = Advance(p)->line;
            if (MatchWord(p, "from")) direction = COE_From;
            else if (Check(p, TT_Identifier) && streq(Peek(p)->lexeme, "to") && PeekAt(p, 1)->type != TT_Arrow) { Advance(p); direction = COE_To; }
            if (!IsWord(Peek(p))) Error(p, "Expected the unit to convert from or to after 'coerce'", Peek(p));
            {
                const char* first = Advance(p)->lexeme;
                const char* tail = ParseCombinedUnitTail(p);
                target = UnitPowers(p, S(p, "%s%s", first, tail), Previous(p));
            }
            Expect(p, TT_Arrow, "Expected '=>' after the unit of 'coerce'");
            uc = (FcUnitCoerce*)fcAlloc(p->ctx, sizeof *uc);
            uc->line = coerceLine; uc->direction = direction; uc->targetUnit = target;
            uc->conversion = ParseExpression(p);
            LA(p, coerces, uc);
        }
        Expect(p, TT_RBrace, "Expected '}' after the conversions of the unit");
    }
    Match(p, TT_Semicolon);
    return (FcStmt*)FC_NEW(C_, FcUnitDeclStmt, .h = {SK_UnitDeclStmt, p->sourceIndex, line}, .name = nameTok->lexeme, .symbol = symbolTok->lexeme, .prefixed = prefixed,
        .coerces = coerces);
}

/* ---- statements ---- */
static const char* PlainName(FcParser* p, const char* name) {
    const char* tick = strchr(name, '`');
    return tick ? fcStrN(p->ctx, name, (size_t)(tick - name)) : name;
}

static bool TryParseWarn(FcParser* p) {
    FcToken* keyword;
    FcToken* id;
    FcToken* text;
    int64_t number;
    const char* warning;
    const char* className;
    if (!(Check(p, TT_Identifier) && streq(Peek(p)->lexeme, "warn") && PeekAt(p, 1)->type == TT_IntLiteral && PeekAt(p, 2)->type == TT_Colon)) return false;
    keyword = Advance(p);
    id = Advance(p);
    Advance(p);
    text = Expect(p, TT_StringLiteral, "Expected the text of the warning (a string) after 'warn <id>:'");
    ExpectStatementTerminator(p);
    number = id->literal == FC_LIT_INT ? id->intValue : 0;
    if (number < 0 || number > 99999) Error(p, "The id of a warning ('warn <id>: \"text\"') is a whole number from 0 to 99999", id);
    warning = text->stringValue ? text->stringValue : text->lexeme;
    className = p->currentClassName ? p->currentClassName : p->extensionClassName;
    if (p->memberWarnings) {
        FcMemberWarning* w = (FcMemberWarning*)fcAlloc(p->ctx, sizeof *w);
        w->id = (int)number; w->text = warning; w->line = keyword->line;
        LA(p, p->memberWarnings, w);
    } else if (className) {
        FcDeclaredWarning* dw = (FcDeclaredWarning*)fcAlloc(p->ctx, sizeof *dw);
        dw->cls = PlainName(p, className); dw->target = FC_WARN_CLASS; dw->id = (int)number; dw->text = warning; dw->line = keyword->line; dw->file = p->fileName;
        fcDeclare(p->ctx, dw);
    } else fcWarnAt(p->ctx, (int)number, warning, p->sourceIndex, keyword->line, p->fileName);
    return true;
}

static FcStmt* ParseSilence(FcParser* p);
static FcStmt* ParseDelete(FcParser* p);
static FcStmt* ParseReplace(FcParser* p);
static FcStmt* ParseVarDecl(FcParser* p);
static FcStmt* ParseReadonlyDecl(FcParser* p);
static FcStmt* ParseEnumDecl(FcParser* p, bool isFlags);
static FcStmt* AttributesBeforeClass(FcParser* p);
static FcStmt* ParseNamespaceDecl(FcParser* p);
static FcStmt* ParseInterfaceDecl(FcParser* p);
static FcStmt* ParseInlineCDecl(FcParser* p);
static FcStmt* ParseBareTypedDecl(FcParser* p, bool isReadonly, bool consumeTerminator);
static FcStmt* ParseIf(FcParser* p);
static FcStmt* ParseWhile(FcParser* p);
static FcStmt* ParseDoWhile(FcParser* p);
static FcStmt* ParseFor(FcParser* p);
static FcStmt* ParseForeach(FcParser* p);
static FcStmt* ParseReturn(FcParser* p);
static FcStmt* ParseThrowStmt(FcParser* p);
static FcStmt* ParseTry(FcParser* p);
static FcStmt* ParseCatchStmt(FcParser* p);
static void NoLoneComparison(FcParser* p, FcExpr* expr, FcToken* at);
static bool TokensTouch(const FcToken* a, const FcToken* b);
static bool GenericAhead(FcParser* p, int offset);
static FcExpr* ParseOr(FcParser* p);
static FcExpr* ParseAssignmentRest(FcParser* p, FcExpr* left);
static FcExpr* ParseCoalesceRest(FcParser* p, FcExpr* left);
static FcExpr* ParseConditionalRest(FcParser* p, FcExpr* condition);
static FcBinaryOp CompoundOperator(FcTokenType t);
static FcStmt* ParseDirective(FcParser* p);
static FcStmt* ParseExternDecl(FcParser* p);
static FcStmt* ParseUnsafeStmt(FcParser* p);
static FcStmt* ParseWithStmt(FcParser* p);
static FcStmt* ParseSwitchStmt(FcParser* p);
static FcStmt* ParseFireStmt(FcParser* p);
static FcStmt* ParseSyncGlobalBlock(FcParser* p);
static FcStmt* ParseTerminateStmt(FcParser* p);
static FcStmt* ParseProcessStmt(FcParser* p);
static int ParseLoopLevels(FcParser* p, const char* keyword);
static FcStmt* ParseImplicitCatchTail(FcParser* p);

/* `delete` is a word only in front of a name (`this`, `*p`) on the same line (SPEC 2.5) - also in `try delete x` */
static bool IsDeleteAt(FcParser* p, int offset) {
    FcTokenType next = PeekAt(p, offset + 1)->type;
    return PeekAt(p, offset)->type == TT_Identifier && streq(PeekAt(p, offset)->lexeme, "delete") && !PeekAt(p, offset + 1)->newlineBefore
        && (next == TT_Identifier || next == TT_This || next == TT_Star);
}

static FcStmt* ParseStatement(FcParser* p) {
    FcExpr* expr;
    FcToken* startTok;
    if (TryParseWarn(p)) return (FcStmt*)mkBlock(p, Previous(p)->line, L(p));
    if (Check(p, TT_Identifier) && streq(Peek(p)->lexeme, "silence") && IsProbeOperandNext(p)) return ParseSilence(p);
    if (Check(p, TT_Identifier) && streq(Peek(p)->lexeme, "probe") && IsProbeOperandNext(p)) {
        int probeLine = Peek(p)->line;
        FcExpr* probe = ParseProbe(p);
        ExpectStatementTerminator(p);
        return mkExprStmt(p, probeLine, probe);
    }
    if (IsDeleteAt(p, 0)) return ParseDelete(p);
    if (IsUnitDeclStart(p)) Error(p, "A unit is declared at the top level of a file, not inside a block, a class or a namespace", Peek(p));
    if (Check(p, TT_Replace)) return ParseReplace(p);
    if (Check(p, TT_Var)) return ParseVarDecl(p);
    if (Check(p, TT_Readonly)) return ParseReadonlyDecl(p);
    if (Check(p, TT_Enum)) return ParseEnumDecl(p, false);
    if (Check(p, TT_Identifier) && streq(Peek(p)->lexeme, "flag") && PeekAt(p, 1)->type == TT_Enum) { Advance(p); return ParseEnumDecl(p, true); }
    if (Check(p, TT_Class)) return ParseClassDecl(p);
    if (Check(p, TT_LBracket) && PeekAt(p, 1)->type == TT_Identifier) {
        FcStmt* classAttributes = AttributesBeforeClass(p);
        if (classAttributes) return classAttributes;
    }
    if (Check(p, TT_Namespace)) return ParseNamespaceDecl(p);
    if (Check(p, TT_Actor)) return ParseActorDecl(p);
    if (IsFrozenStart(p)) return ParseFrozenDecl(p);
    if (IsTypeWordStart(p, "record")) Error(p, fcFmt(p->ctx, "'record' is called 'frozen': write 'frozen %s { ... }'", PeekAt(p, 1)->lexeme), Peek(p));
    if (Check(p, TT_Interface)) return ParseInterfaceDecl(p);
    if (Check(p, TT_Identifier) && streq(Peek(p)->lexeme, "inline") && PeekAt(p, 1)->type == TT_Identifier && streq(PeekAt(p, 1)->lexeme, "c")
        && !PeekAt(p, 1)->newlineBefore && PeekAt(p, 2)->type != TT_Assign)
        return ParseInlineCDecl(p);
    if (IsAwaitStart(p)) {
        FcExpr* awaitExpr = ParseExpression(p);
        ExpectStatementTerminator(p);
        return mkExprStmt(p, awaitExpr->line, awaitExpr);
    }
    if (NextLooksLikeTypeThenName(p)) return ParseBareTypedDecl(p, false, true);
    if (Check(p, TT_If)) return ParseIf(p);
    if (Check(p, TT_While)) return ParseWhile(p);
    if (Check(p, TT_Do)) return ParseDoWhile(p);
    if (Check(p, TT_For)) return ParseFor(p);
    if (Check(p, TT_Foreach)) return ParseForeach(p);
    if (Check(p, TT_Return)) return ParseReturn(p);
    if (Check(p, TT_Throw)) return ParseThrowStmt(p);
    if (Check(p, TT_Try) && PeekAt(p, 1)->type == TT_LBrace) return ParseTry(p);
    if (Check(p, TT_Catch)) return ParseCatchStmt(p);
    if (Check(p, TT_Hash)) return ParseDirective(p);
    if (Check(p, TT_Extern)) return ParseExternDecl(p);
    if (Check(p, TT_Unsafe)) return ParseUnsafeStmt(p);
    if (Check(p, TT_With)) return ParseWithStmt(p);
    if (Check(p, TT_Switch)) return ParseSwitchStmt(p);
    if (Check(p, TT_Fire)) return ParseFireStmt(p);
    if (Check(p, TT_Sync) && PeekAt(p, 1)->type == TT_Identifier && streq(PeekAt(p, 1)->lexeme, "global") && PeekAt(p, 2)->type == TT_LBrace)
        return ParseSyncGlobalBlock(p);
    if (Check(p, TT_Break)) {
        int breakLine = Advance(p)->line;
        int levels = ParseLoopLevels(p, "break");
        ExpectStatementTerminator(p);
        return (FcStmt*)FC_NEW(C_, FcBreakStmt, .h = {SK_BreakStmt, p->sourceIndex, breakLine}, .levels = levels);
    }
    if (Check(p, TT_Continue)) {
        int continueLine = Advance(p)->line;
        int levels = ParseLoopLevels(p, "continue");
        ExpectStatementTerminator(p);
        return (FcStmt*)FC_NEW(C_, FcContinueStmt, .h = {SK_ContinueStmt, p->sourceIndex, continueLine}, .levels = levels);
    }
    if (Check(p, TT_Leave)) {
        int leaveLine = Advance(p)->line;
        ExpectStatementTerminator(p);
        return (FcStmt*)FC_NEW(C_, FcLeaveStmt, .h = {SK_LeaveStmt, p->sourceIndex, leaveLine});
    }
    if (Check(p, TT_Terminate)) return ParseTerminateStmt(p);
    if (Check(p, TT_Process)) return ParseProcessStmt(p);
    if (Check(p, TT_LBrace)) return (FcStmt*)ParseBlock(p);
    startTok = Peek(p);
    expr = ParseExpression(p);
    NoLoneComparison(p, expr, startTok);
    ExpectStatementTerminator(p);
    return mkExprStmt(p, expr->line, expr);
}

static void NoLoneComparison(FcParser* p, FcExpr* expr, FcToken* at) {
    if (expr->kind == EK_BinaryExpr && fcIsComparison(((FcBinaryExpr*)expr)->op)) {   /* (`b != 1` where `b! = 1` is meant, `a == b` for `a = b`: DECISIONS "Lücken der Typisierung" 6) */
        const char* name = ((FcBinaryExpr*)expr)->left->kind == EK_IdentifierExpr ? ((FcIdentifierExpr*)((FcBinaryExpr*)expr)->left)->name : "x";
        Error(p, S(p, "A comparison alone does nothing: '%s = ...' assigns, '%s! = ...' assigns with a checked cast ('!' touches its value, a space before the '=')", name, name), at);
    }
}

/* ---- `catch` in front of an expression (SPEC 7.7) ---- */
static bool AssignmentAhead(FcParser* p) {
    return LineContinues(p) && (Check(p, TT_Assign) || Check(p, TT_QuestionQuestionAssign) || CompoundOperator(Peek(p)->type) != BOP__NONE);
}

/* What stands behind `catch Name`, by the token at `offset`: 1 - an expression starts there, which no operator can be: Name is the type; -1 - Name belongs to
 * the expression; 0 - both can be meant (`Name (a + b)`, `Name [1][0]`, `Name -x`): what Name is decides. */
static int CatchTypeAhead(FcParser* p, int offset) {
    FcToken* t = PeekAt(p, offset);
    if (t->newlineBefore && p->bracketDepth == 0) return -1;
    switch (t->type) {
        case TT_Identifier: return IsOperatorAt(p, offset) || streq(t->lexeme, "until") ? -1 : 1;
        case TT_IntLiteral: case TT_FloatLiteral: case TT_StringLiteral: case TT_InterpolatedStringLiteral: case TT_CharLiteral: case TT_New: case TT_This: case TT_Base:
        case TT_True: case TT_False: case TT_Undefined: case TT_Func: case TT_Copy: case TT_Flat: case TT_Take: case TT_Try: case TT_Catch: case TT_Throw: case TT_Sync:
        case TT_Tilde: case TT_KwInt: case TT_KwFloat: case TT_KwBool: case TT_KwChar: case TT_KwString: case TT_KwByte: return 1;
        case TT_Bang: return !TokensTouch(PeekAt(p, offset - 1), t) && TokensTouch(t, PeekAt(p, offset + 1)) ? 1 : 0;   /* (`x !y` is no expression) */
        case TT_LBracket: {   /* (an index has one value: `Name [a, b]` and `Name []` are arrays) */
            int depth = 0, i;
            for (i = offset; PeekAt(p, i)->type != TT_Eof; i++) {
                FcTokenType x = PeekAt(p, i)->type;
                if (x == TT_LBracket || x == TT_LParen || x == TT_LBrace) depth++;
                else if ((x == TT_RBracket || x == TT_RParen || x == TT_RBrace) && --depth == 0) return i == offset + 1 ? 1 : 0;
                else if (x == TT_Comma && depth == 1) return 1;
            }
            return 0;
        }
        case TT_LParen: case TT_Minus: case TT_Star: case TT_Amp: case TT_PlusPlus: case TT_MinusMinus: case TT_Dot: return 0;
        default: return -1;
    }
}

/* `catch` and the type behind it (NULL: none). An error where no expression can follow. */
static FcTypeRef* ParseCatchHead(FcParser* p) {
    FcToken* tok = Advance(p);
    FcToken* next = Peek(p);
    FcTypeRef* type = NULL;
    if (next->type == TT_Terminate || (next->type == TT_Identifier && streq(next->lexeme, "threads") && BlockAfterParens(p, 1)))
        Error(p, S(p, "'catch %s(...) { ... }' stands at the top level of a file, not inside a block, a class or a namespace", next->lexeme), tok);
    if (BlockAfterParens(p, 0))
        Error(p, "'catch (e) { ... }' handles a block and has none here: it stands behind 'try { ... }' or inside a block whose rest it handles ('catch' in front of an expression has no block)", tok);
    if (next->type == TT_LBrace || next->type == TT_RBrace || next->type == TT_Eof || next->type == TT_Semicolon || next->type == TT_RParen || next->type == TT_RBracket
        || next->type == TT_Comma || (next->newlineBefore && p->bracketDepth == 0))
        Error(p, "Expected an expression after 'catch' on its line ('catch F()', 'catch IOException F()'); a block is handled with 'try { ... } catch (e) { ... }'", tok);
    if (next->type == TT_Var || (IsTypeKeyword(next->type) && PeekAt(p, 1)->type == TT_Identifier))
        Error(p, "A declaration cannot stand behind 'catch': write 'var x = catch F()'", tok);
    if (next->type == TT_Identifier && !IsAwaitStart(p) && !IsDeleteAt(p, 0)) {
        const char* name = next->lexeme;
        int n = 1, ahead;
        /* (inside `with x { ... }` a name ends before ` .Read()`, the member of x) */
        while (PeekAt(p, n)->type == TT_Dot && PeekAt(p, n + 1)->type == TT_Identifier
               && !(p->withVarStack->count > 0 && !TokensTouch(PeekAt(p, n - 1), PeekAt(p, n)) && IsExceptionName(p, name))) {
            name = S(p, "%s.%s", name, PeekAt(p, n + 1)->lexeme);
            n += 2;
        }
        ahead = CatchTypeAhead(p, n);
        if (ahead == 1 && n == 1 && (streq(name, "trust") || streq(name, "generic") || (streq(name, "probe") && IsProbeOperandNext(p)))) ahead = -1;
        if (ahead > 0 || (ahead == 0 && IsExceptionName(p, name))) {
            type = newTypeRef(p, name, FC_NULL_INT, 0);
            type->namespaces = CurrentNamespaces(p);
            while (n-- > 0) Advance(p);
        }
    }
    return type;
}

/* `catch expr`, `catch Type expr`: binds weaker than every operator but `??`, `? :` and the assignments - `catch a + b * c ?? 0` is `(catch (a + b * c)) ?? 0` */
static FcExpr* ParseCatchExpr(FcParser* p) {
    int line = Peek(p)->line;
    FcTypeRef* type = ParseCatchHead(p);
    return mkCatch(p, line, type, ParseOr(p));
}

/* `catch` as a statement: an assignment and `delete` belong to what is tried (`catch x = F()`: x keeps its value when F throws). It is a `try` with a handler
 * that does nothing. With a `??` or a `? :` behind the operand it is an ordinary expression. */
static FcStmt* ParseCatchStmt(FcParser* p) {
    FcList* types = L(p);   /* (`catch A catch B F()`: from the outside to the inside) */
    int line = Peek(p)->line, i;
    FcStmt* tried;
    while (Check(p, TT_Catch)) LA(p, types, ParseCatchHead(p));
    if (IsDeleteAt(p, 0)) tried = ParseDelete(p);
    else {
        FcToken* operandTok = Peek(p);
        FcExpr* operand = ParseOr(p);
        if (AssignmentAhead(p)) operand = ParseAssignmentRest(p, operand);
        else if (LineContinues(p) && (Check(p, TT_QuestionQuestion) || Check(p, TT_Question))) {
            for (i = types->count - 1; i >= 0; i--) operand = mkCatch(p, line, (FcTypeRef*)types->items[i], operand);
            operand = ParseConditionalRest(p, ParseCoalesceRest(p, operand));
            ExpectStatementTerminator(p);
            return mkExprStmt(p, line, operand);
        }
        NoLoneComparison(p, operand, operandTok);
        ExpectStatementTerminator(p);
        tried = mkExprStmt(p, operand->line, operand);
    }
    for (i = types->count - 1; i >= 0; i--) {
        FcCatchClause* cc = (FcCatchClause*)fcAlloc(p->ctx, sizeof *cc);
        cc->source = p->sourceIndex; cc->line = line; cc->typeRef = (FcTypeRef*)types->items[i]; cc->varName = "__caught";
        cc->body = mkBlock(p, line, L(p));
        tried = (FcStmt*)FC_NEW(C_, FcTryStmt, .h = {SK_TryStmt, p->sourceIndex, line}, .tryBlock = mkBlock(p, line, L1(p, tried)), .catches = L1(p, cc));
    }
    return tried;
}

static FcBlockStmt* ParseBlock(FcParser* p) {
    int line = Peek(p)->line, open = p->pos, begun = p->begun;
    FcList* statements = L(p);
    Expect(p, TT_LBrace, "Expected '{'");
    while (!Check(p, TT_RBrace) && !Check(p, TT_Eof)) {
        if (Match(p, TT_Semicolon)) continue;
        if (BraceMissing(p, open, begun, "Expected '}' at the end of the block")) return mkBlock(p, line, statements);
        if (CatchBlockAhead(p)) { LA(p, statements, ParseImplicitCatchTail(p)); break; }
        if (TryParseWarn(p)) continue;
        p->stmtListStart = Peek(p);
        {
            FcStmt* s = (FcStmt*)ParseRecovering(p, StatementToParse);
            int k;
            for (k = 0; k < p->pendingStmts->count; k++) LA(p, statements, p->pendingStmts->items[k]);
            p->pendingStmts->count = 0;
            if (s) LA(p, statements, s);
        }
    }
    ExpectClosing(p, open, begun, "Expected '}' at the end of the block");
    return mkBlock(p, line, statements);
}

static FcCatchClause* ParseCatchClause(FcParser* p);

static FcStmt* ParseImplicitCatchTail(FcParser* p) {
    int line = Peek(p)->line;
    FcList* catches = L(p);
    FcBlockStmt* finallyBlock = NULL;
    FcList* restStatements = L(p);
    while (CatchBlockAhead(p)) LA(p, catches, ParseCatchClause(p));
    if (Match(p, TT_Finally)) finallyBlock = ParseBlock(p);
    while (!Check(p, TT_RBrace) && !Check(p, TT_Eof)) {
        if (Match(p, TT_Semicolon)) continue;
        if (CatchBlockAhead(p)) { LA(p, restStatements, ParseImplicitCatchTail(p)); break; }
        if (TryParseWarn(p)) continue;
        LA(p, restStatements, ParseStatement(p));
    }
    return (FcStmt*)FC_NEW(C_, FcTryStmt, .h = {SK_TryStmt, p->sourceIndex, line}, .tryBlock = mkBlock(p, line, restStatements), .catches = catches, .finallyBlock = finallyBlock);
}

static FcCatchClause* ParseCatchClause(FcParser* p) {
    int line = Peek(p)->line;
    FcTypeRef* typeRef = NULL;
    const char* varName;
    FcCatchClause* cc;
    Expect(p, TT_Catch, "Expected 'catch'");
    if (!Check(p, TT_LParen)) Error(p, "Expected '(' after 'catch' (the handler of the 'try' block: 'catch (e) { ... }')", Peek(p));
    Advance(p);
    if (NextLooksLikeTypeThenName(p)) {
        typeRef = newTypeRef(p, ParseDottedName(p, "type name in catch(...)"), FC_NULL_INT, 0);
        typeRef->namespaces = CurrentNamespaces(p);
    }
    varName = Expect(p, TT_Identifier, "Expected an identifier in catch(...)")->lexeme;
    Expect(p, TT_RParen, "Expected ')' after the catch parameters");
    cc = (FcCatchClause*)fcAlloc(p->ctx, sizeof *cc);
    cc->source = p->sourceIndex; cc->line = line; cc->typeRef = typeRef; cc->varName = varName;
    cc->body = ParseBlock(p);
    return cc;
}

static FcStmt* ParseTry(FcParser* p) {
    int line = Peek(p)->line;
    FcBlockStmt* tryBlock;
    FcList* catches = L(p);
    FcBlockStmt* finallyBlock = NULL;
    Expect(p, TT_Try, "Expected 'try'");
    tryBlock = ParseBlock(p);
    /* (behind the block of a `try` without a handler yet every `catch` is one: the errors of ParseCatchClause) */
    while (CatchBlockAhead(p) || (catches->count == 0 && Check(p, TT_Catch))) LA(p, catches, ParseCatchClause(p));
    if (Match(p, TT_Finally)) finallyBlock = ParseBlock(p);
    if (catches->count == 0 && !finallyBlock) Error(p, "'try' needs at least one 'catch' block or 'finally'", Peek(p));
    return (FcStmt*)FC_NEW(C_, FcTryStmt, .h = {SK_TryStmt, p->sourceIndex, line}, .tryBlock = tryBlock, .catches = catches, .finallyBlock = finallyBlock);
}

static FcVarDeclStmt* ParseVarDeclCore(FcParser* p, bool isReadonly);

static FcStmt* ParseVarDecl(FcParser* p) {
    FcStmt* decl = (FcStmt*)ParseVarDeclCore(p, false);
    ExpectStatementTerminator(p);
    return decl;
}

static FcStmt* ParseReadonlyDecl(FcParser* p) {
    Expect(p, TT_Readonly, "Expected 'readonly'");
    if (Check(p, TT_Var)) {
        FcStmt* decl = (FcStmt*)ParseVarDeclCore(p, true);
        ExpectStatementTerminator(p);
        return decl;
    }
    if (NextLooksLikeTypeThenName(p)) return ParseBareTypedDecl(p, true, true);
    Error(p, "Expected 'var' or a type declaration after 'readonly'", Peek(p));
}

static const char* ParseUnitName(FcParser* p);

static FcVarDeclStmt* ParseVarDeclCore(FcParser* p, bool isReadonly) {
    int line = Peek(p)->line;
    const char* name;
    FcList* arrayRanks;
    FcTypeRef* type = NULL;
    FcExpr* initializer = NULL;
    Expect(p, TT_Var, "Expected 'var'");
    name = Expect(p, TT_Identifier, "Expected a variable name")->lexeme;
    arrayRanks = ParseArrayRanks(p);
    if (Match(p, TT_Colon)) {
        type = newTypeRef(p, "var", FC_NULL_INT, 0);
        type->unit = ParseUnitName(p);
    }
    if (Match(p, TT_Assign)) initializer = ParseExpression(p);
    return (FcVarDeclStmt*)mkVarDecl(p, line, name, type, arrayRanks, initializer, isReadonly);
}

static const char* ParseUnitName(FcParser* p) {
    const char* name = IsCustomUnitWordAt(p, 0) ? Advance(p)->lexeme : Expect(p, TT_Identifier, "Expected a unit name after ':'")->lexeme;
    if (streq(name, "any") && (Check(p, TT_Identifier) || IsCustomUnitWordAt(p, 0)) && Peek(p)->line == Previous(p)->line) {
        const char* next = Advance(p)->lexeme;
        const char* tail = ParseCombinedUnitTail(p);
        name = S(p, "%s %s%s", name, next, tail);
    } else name = S(p, "%s%s", name, ParseCombinedUnitTail(p));
    return UnitPowers(p, name, Previous(p));
}

static const char* UnitPowers(FcParser* p, const char* unit, const FcToken* at) {
    const unsigned char* q = (const unsigned char*)unit;
    uint16_t prev;
    if (!*q) return fcCaretExponents(p->ctx, unit);
    prev = fc8Next(&q);
    while (*q) {
        uint16_t u = fc8Next(&q);
        if (u == '0' && fcIsUnitLetter(prev)) Error(p, S(p, "The power of a unit written as digits must be 1 or more ('%s')", unit), at);
        prev = u;
    }
    return fcCaretExponents(p->ctx, unit);
}

static const char* ParseCombinedUnitTail(FcParser* p) {
    FcBuf sb = {0};
    fcBufStr(&sb, "");
    for (;;) {
        if (LineContinues(p) && Check(p, TT_Caret) && PeekAt(p, 1)->type == TT_IntLiteral) {
            Advance(p);
            fcBufFmt(&sb, "^%" PRId64, Advance(p)->intValue);
            continue;
        }
        if (LineContinues(p) && (Check(p, TT_Slash) || Check(p, TT_Star)) && (PeekAt(p, 1)->type == TT_Identifier || IsCustomUnitWordAt(p, 1)) && !PeekAt(p, 1)->newlineBefore) {
            fcBufStr(&sb, Advance(p)->lexeme);
            fcBufStr(&sb, Advance(p)->lexeme);
            continue;
        }
        return fcBufDone(p->ctx, &sb);
    }
}

static int CombinedUnitLengthAt(FcParser* p, int offset);

static bool WordAt(FcParser* p, int offset, const char* word);
static bool UnitNameAt(FcParser* p, int offset) {
    /* (`int:m operator+(int i)` as `int:m Sum(int i)`) */
    return PeekAt(p, offset)->type == TT_Identifier || PeekAt(p, offset)->type == TT_Operator || (PeekAt(p, offset)->type == TT_LBracket && PeekAt(p, offset + 1)->type == TT_RBracket);
}

static const char* ParseUnitAtType(FcParser* p) {
    if (!Check(p, TT_Colon) || (PeekAt(p, 1)->type != TT_Identifier && !IsCustomUnitWordAt(p, 1))) return NULL;
    if (streq(PeekAt(p, 1)->lexeme, "is") && (PeekAt(p, 2)->type == TT_In || streq(PeekAt(p, 2)->lexeme, "of"))) return NULL;   /* (`where T is of float : is of Dog`) */
    /* (`float:any lambda f`: the result of a lambda type - no dimension has that name) */
    if (streq(PeekAt(p, 1)->lexeme, "any") && (PeekAt(p, 2)->type == TT_Identifier || IsCustomUnitWordAt(p, 2)) && !WordAt(p, 2, "lambda")) {
        int anyLength = CombinedUnitLengthAt(p, 2);
        if (UnitNameAt(p, 2 + anyLength)) {
            const char* first;
            Advance(p); Advance(p);
            first = Advance(p)->lexeme;
            {
                const char* tail = ParseCombinedUnitTail(p);
                return UnitPowers(p, S(p, "any %s%s", first, tail), Previous(p));
            }
        }
    }
    if (!UnitNameAt(p, 1 + CombinedUnitLengthAt(p, 1))) return NULL;
    Advance(p);
    {
        const char* first = Advance(p)->lexeme;
        const char* tail = ParseCombinedUnitTail(p);
        return UnitPowers(p, S(p, "%s%s", first, tail), Previous(p));
    }
}

static int CombinedUnitLengthAt(FcParser* p, int offset) {
    int i = offset + 1;
    for (;;) {
        FcToken* token = PeekAt(p, i);
        if (token->newlineBefore && p->bracketDepth == 0) return i - offset;
        if (token->type == TT_Caret && PeekAt(p, i + 1)->type == TT_IntLiteral && !PeekAt(p, i + 1)->newlineBefore) { i += 2; continue; }
        if ((token->type == TT_Slash || token->type == TT_Star) && (PeekAt(p, i + 1)->type == TT_Identifier || IsCustomUnitWordAt(p, i + 1)) && !PeekAt(p, i + 1)->newlineBefore) {
            i += 2;
            continue;
        }
        return i - offset;
    }
}

static FcStmt* ParseBareTypedDecl(FcParser* p, bool isReadonly, bool consumeTerminator) {
    int line = Peek(p)->line;
    FcTypeRef* type = ParseTypeRef(p, false);
    const char* name = Expect(p, TT_Identifier, "Expected an identifier")->lexeme;
    FcList* arrayRanks = ParseArrayRanks(p);
    FcExpr* initializer = NULL;
    if (Match(p, TT_Colon)) {
        type = copyTypeRef(p, type);
        type->unit = ParseUnitName(p);
    }
    if (Match(p, TT_Assign)) initializer = ParseExpression(p);
    if (consumeTerminator) ExpectStatementTerminator(p);
    return mkVarDecl(p, line, name, type, arrayRanks, initializer, isReadonly);
}

static const char* ParseTypeAnnotationName(FcParser* p) {
    const char* name;
    if (IsTypeKeyword(Peek(p)->type)) return Advance(p)->lexeme;
    name = Expect(p, TT_Identifier, "Expected a type name")->lexeme;
    while (Check(p, TT_Dot) && PeekAt(p, 1)->type == TT_Identifier) {
        Advance(p);
        name = S(p, "%s.%s", name, Advance(p)->lexeme);
    }
    return name;
}

/* DottedNameLength: the tokens of `Name` or `Geo.Deep.Name` from here (an identifier and `.identifier`s) - `new Geo.Side[n]` is an array as `new Side[n]` is */
static int DottedNameLength(FcParser* p) {
    int n = 1;
    while (PeekAt(p, n)->type == TT_Dot && PeekAt(p, n + 1)->type == TT_Identifier) n += 2;
    return n;
}

static bool DefinedAhead(FcParser* p, int offset);
static bool UndefinedAhead(FcParser* p, int offset);
static bool FrozenAhead(FcParser* p, int offset);
static FcTypeRef* ParseFrozenTypeRef(FcParser* p, bool allowArray);
static FcTypeRef* ParseTypeRefCore(FcParser* p, bool allowArray);
/* `generic List` (DECISIONS Nachtrag 21.12.2026 (7), the owner: "x is generic List", then "Überall erlauben"): the word `generic` before the name of a
 * generic class on its line - an object of that class with whatever type arguments. `generic` is no keyword: a name `generic` (a variable, a call
 * `generic(1)`, `generic.M()`) stays what it was, only `generic Name` is the type. */
static bool GenericAhead(FcParser* p, int offset) {
    FcToken* g = PeekAt(p, offset);
    FcToken* n = PeekAt(p, offset + 1);
    return g->type == TT_Identifier && streq(g->lexeme, "generic") && n->type == TT_Identifier && !n->newlineBefore && !streq(n->lexeme, "lambda")
        && !streq(n->lexeme, "is") && !streq(n->lexeme, "generic");
}

static FcTypeRef* ParseTypeRef(FcParser* p, bool allowArray) {
    FcToken* definedTok;
    FcTypeRef* type;
    if (FrozenAhead(p, 0)) return ParseFrozenTypeRef(p, allowArray);
    if (WordAt(p, 0, "defined") && FrozenAhead(p, 1)) Error(p, "'frozen' comes first: 'frozen defined int xs[]' - a frozen array whose elements are never undefined", Peek(p));
    if (UndefinedAhead(p, 0)) {   /* (`undefined T x`: said explicitly that the value may be undefined) */
        definedTok = Advance(p);
        if (WordAt(p, 0, "defined") || Check(p, TT_Undefined))
            Error(p, S(p, "'undefined %s' says two things: 'defined T' is never undefined, 'undefined T' may be - write one of them", Peek(p)->lexeme), definedTok);
        type = copyTypeRef(p, ParseTypeRefCore(p, allowArray));
        type->mayUndef = true;
        return type;
    }
    if (!DefinedAhead(p, 0)) return ParseTypeRefCore(p, allowArray);
    definedTok = Advance(p);
    if (Check(p, TT_Undefined)) Error(p, "'defined undefined' says two things: 'defined T' is never undefined, 'undefined T' may be - write one of them", definedTok);
    type = ParseTypeRefCore(p, allowArray);
    if (type->pointerDepth > 0) Error(p, S(p, "'defined' marks a value that never holds undefined - a pointer is written '%s*' without it", type->baseName), definedTok);
    type = copyTypeRef(p, type);
    type->nonNull = true;
    return type;
}

/* `frozen int xs[]`, `frozen int[] Load()` (docs/spec/FROZEN_ARRAYS.md): the array of the type behind the word never changes. The brackets stand behind the type or behind the
 * name; behind `frozen int[] lambda<string>` the array is the result of the lambda. */
static FcTypeRef* ParseFrozenTypeRef(FcParser* p, bool allowArray) {
    FcToken* word = Advance(p);
    FcTypeRef* type;
    if (FrozenAhead(p, 0)) Error(p, "'frozen' stands once in front of an array type", Peek(p));
    type = copyTypeRef(p, ParseTypeRef(p, allowArray));
    if (type->pointerDepth > 0) Error(p, S(p, "'frozen' stands in front of an array type - '%s*' is a pointer", type->baseName), word);
    if (type->lambdaSignature != NULL && type->arrayRank == 0 && type->lambdaSignature->returnType != NULL && type->lambdaSignature->returnType->arrayRank > 0) {
        FcLambdaSignature* sig = (FcLambdaSignature*)fcNodeDup(p->ctx, type->lambdaSignature, sizeof *sig);
        sig->returnType = copyTypeRef(p, sig->returnType);
        sig->returnType->frozen = word->line;
        type->lambdaSignature = sig;
        return type;
    }
    if (type->arrayRank == 0) {
        if (!(Check(p, TT_Identifier) && PeekAt(p, 1)->type == TT_LBracket))
            Error(p, S(p, "'frozen' stands in front of an array type: 'frozen %s xs[] = [...]' - a variable that is set once is 'readonly', a class whose objects never change is 'frozen Name { ... }'",
                type->baseName), word);
        if (PeekAt(p, 2)->type != TT_RBracket)
            Error(p, S(p, "A frozen array gets its elements when it is made, not its length: 'frozen %s %s[] = [...]', or fill an array without 'frozen' and copy it ('copy!frozen %s[] x')",
                type->baseName, Peek(p)->lexeme, type->baseName), PeekAt(p, 1));
    }
    if (streq(type->baseName, "any"))
        Error(p, "A frozen array has an element type: 'any' elements could be anything, also what changes ('frozen int xs[]', 'frozen string names[]')", word);
    type->frozen = word->line;
    return type;
}
static bool WordAt(FcParser* p, int offset, const char* word) { return PeekAt(p, offset)->type == TT_Identifier && streq(PeekAt(p, offset)->lexeme, word); }
/* The end of the type `Name`, `Geo.Name<...>`, `generic List`, `int[16] : m`, with its `[]`, that starts at `at` (-1: none) */
static int TypeRefEnd(FcParser* p, int at) {
    FcTokenType t = PeekAt(p, at)->type;
    if (GenericAhead(p, at)) at++;
    if (t == TT_KwInt || t == TT_KwFloat) {
        at++;
        if (PeekAt(p, at)->type == TT_LBracket && PeekAt(p, at + 1)->type == TT_IntLiteral && PeekAt(p, at + 2)->type == TT_RBracket) at += 3;
        if (PeekAt(p, at)->type == TT_Colon) at += 1 + CombinedUnitLengthAt(p, at + 1);
    } else if (IsTypeKeyword(t) && t != TT_Undefined && t != TT_Class) at++;
    else if (PeekAt(p, at)->type == TT_Identifier) {
        at++;
        while (PeekAt(p, at)->type == TT_Dot && PeekAt(p, at + 1)->type == TT_Identifier) at += 2;
        if (PeekAt(p, at)->type == TT_Lt && (at = TypeArgListEnd(p, at)) < 0) return -1;
    } else return -1;
    while (PeekAt(p, at)->type == TT_LBracket && PeekAt(p, at + 1)->type == TT_RBracket) at += 2;
    return at;
}
/* `undefined T x`, `undefined T Try()`, `undefined T operator[](int i)`: the word `undefined` in front of a type on its line, a name after the type.
 * `undefined Name(...)` stays the method without a result, `undefined lambda<...> f` the lambda without one. */
static bool UndefinedAhead(FcParser* p, int offset) {
    FcToken* n = PeekAt(p, offset + 1);
    int end;
    if (PeekAt(p, offset)->type != TT_Undefined || n->newlineBefore) return false;
    if (n->type == TT_Undefined || (IsTypeKeyword(n->type) && n->type != TT_Class)) return true;
    if (n->type != TT_Identifier || streq(n->lexeme, "lambda")) return false;
    if (streq(n->lexeme, "defined") && (IsTypeKeyword(PeekAt(p, offset + 2)->type) || PeekAt(p, offset + 2)->type == TT_Identifier)) return true;
    end = TypeRefEnd(p, offset + 1);
    if (end < 0) return false;
    n = PeekAt(p, end);
    return !n->newlineBefore && ((n->type == TT_Identifier && !IsOperatorAt(p, end)) || n->type == TT_Operator);
}
/* `frozen` in front of a type: with the brackets of an array behind it or a name (`frozen Dog {` is the declaration of a class, `frozen is of X` a variable) */
static bool FrozenAhead(FcParser* p, int offset) {
    FcToken* n = PeekAt(p, offset + 1);
    int end = offset + 1;
    if (!WordAt(p, offset, "frozen") || n->newlineBefore || IsOperatorAt(p, offset + 1)) return false;
    if (WordAt(p, end, "defined") && !PeekAt(p, end + 1)->newlineBefore && (PeekAt(p, end + 1)->type == TT_Identifier || IsTypeKeyword(PeekAt(p, end + 1)->type))) return true;
    if (WordAt(p, end, "frozen") && FrozenAhead(p, end)) return true;
    if (n->type == TT_Class || n->type == TT_Undefined) return false;
    end = TypeRefEnd(p, end);
    if (end < 0) return false;
    if (PeekAt(p, end - 1)->type == TT_RBracket && PeekAt(p, end - 2)->type == TT_LBracket) return true;
    n = PeekAt(p, end);
    return !n->newlineBefore && ((n->type == TT_Identifier && !IsOperatorAt(p, end)) || n->type == TT_Operator || (n->type == TT_Star && IsTypeKeyword(PeekAt(p, offset + 1)->type)));
}
/* `List<defined int>`, `Box<undefined T>`: one of the two words in front of a type argument */
static bool ArgWordAhead(FcParser* p, int offset) {
    FcToken* n = PeekAt(p, offset + 1);
    if (!WordAt(p, offset, "defined") && PeekAt(p, offset)->type != TT_Undefined) return false;
    return (n->type == TT_Identifier && !streq(n->lexeme, "lambda")) || (IsTypeKeyword(n->type) && n->type != TT_Class);
}

static bool DefinedAhead(FcParser* p, int offset) {
    FcTokenType t;
    int at;
    if (!WordAt(p, offset, "defined")) return false;
    t = PeekAt(p, offset + 1)->type;
    if (t == TT_Undefined && UndefinedAhead(p, offset + 1)) return true;   /* (the error `defined undefined T x`) */
    if (t == TT_KwInt || t == TT_KwFloat || t == TT_KwBool || t == TT_KwWord || t == TT_KwChar || t == TT_KwByte) return true;
    at = offset + 1;
    if (GenericAhead(p, at)) at++;   /* (`defined generic List l`) */
    if (PeekAt(p, at)->type == TT_KwString) at++;
    else if (PeekAt(p, at)->type == TT_Identifier) {
        at++;
        while (PeekAt(p, at)->type == TT_Dot && PeekAt(p, at + 1)->type == TT_Identifier) at += 2;
    } else return false;
    if (PeekAt(p, at)->type == TT_Lt) return true;
    /* (`defined Dog[] Kennel()`, `defined Dog[][] Kennels()`: a defined array as what a method, a property or an operator gives) */
    while (PeekAt(p, at)->type == TT_LBracket && PeekAt(p, at + 1)->type == TT_RBracket) at += 2;
    return PeekAt(p, at)->type == TT_Identifier || PeekAt(p, at)->type == TT_Operator;
}

static FcLambdaSignature* ParseLambdaSignature(FcParser* p, const char* returnTypeName);
static int ParseArrayTypeSuffix(FcParser* p, bool allowArray);
static const char* ParseUnitName(FcParser* p);
static FcTypeRef* UnitOfInnerType(FcParser* p, FcTypeRef* type);
static bool NextIsEmptyBrackets(FcParser* p) { return Check(p, TT_LBracket) && PeekAt(p, 1)->type == TT_RBracket; }
/* `x!int[]`, `x!Circle[][]` (SPEC 6): the empty brackets after the type of a cast on its line - the rank of an array cast (0: none) */
static int CastArrayRank(FcParser* p) {
    int rank = 0;
    while (Check(p, TT_LBracket) && !Peek(p)->newlineBefore && PeekAt(p, 1)->type == TT_RBracket) { Advance(p); Advance(p); rank++; }
    return rank;
}
static bool CanBeNonNull(const char* b) { return streq(b, "int") || streq(b, "float") || streq(b, "bool") || streq(b, "word") || streq(b, "char"); }

/* `[]`... and then `lambda` on the line: the array type that is the result of a lambda type (`int[] lambda<string>`) */
static bool BracketsThenLambda(FcParser* p) {
    int i = 0;
    while (PeekAt(p, i)->type == TT_LBracket && PeekAt(p, i + 1)->type == TT_RBracket) i += 2;
    return i > 0 && PeekAt(p, i)->type == TT_Identifier && streq(PeekAt(p, i)->lexeme, "lambda") && !PeekAt(p, i)->newlineBefore;
}
/* A lambda type whose result is a whole type (DECISIONS Nachtrag 22.12.2026 (5): "Ja, bitte."): `List<int> lambda<int>`, `Dictionary<string, int>
 * lambda`, `int[] lambda<string>` - the type read so far (with type arguments or an array) and then `lambda` on its line. The result of a lambda type
 * can be a lambda type again (`int lambda<int> lambda<string>`: a lambda that takes a string and gives an `int lambda<int>`): there the word `lambda`
 * is the type only before its parameter types, another `lambda` or a name - `int lambda<int> lambda = f` declares the variable `lambda` as before.
 * A number as the result can have a unit (DECISIONS Nachtrag 25.12.2026 (10)): `float:m lambda<int>`, `int:any lambda f`. `float:m lambda = 3m`,
 * `float:m lambda[] = [1m]`, `(float:m lambda, int x)` and the method `float:m lambda<T>(T x)` keep the name `lambda`: LambdaAfterUnit. */
static bool LambdaAfterUnit(FcParser* p) {
    int i = 1, end;
    if (PeekAt(p, 1)->newlineBefore) return false;
    if (PeekAt(p, 1)->type == TT_Lt) return !((end = TypeArgListEnd(p, 1)) > 0 && PeekAt(p, end)->type == TT_LParen);
    while (PeekAt(p, i)->type == TT_LBracket && PeekAt(p, i + 1)->type == TT_RBracket) i += 2;
    return !PeekAt(p, i)->newlineBefore && ((PeekAt(p, i)->type == TT_Identifier && !IsOperatorAt(p, i)) || PeekAt(p, i)->type == TT_Operator);
}
/* (`int[32] lambda<int>`: a variable `lambda` of that type stays one) */
static void RefuseLambdaOfWidth(FcParser* p, const FcTypeRef* t, bool isType) {
    FcToken* k = Peek(p);
    if (isType && k->type == TT_Identifier && streq(k->lexeme, "lambda") && !k->newlineBefore)
        Error(p, S(p, "The result of a lambda type has no width: write '%s%s%s%s lambda' without '[%d]' and give the width where the result is stored ('%s[%d] x = f()')", t->baseName, t->unit ? ":" : "", t->unit ? t->unit : "",
            t->arrayRank > 0 ? "[]" : "", t->bitWidth, t->baseName, t->bitWidth), k);
}
/* `noName`: no name can follow the type (a type argument, a parameter of a lambda type, a cast) - a `lambda` there is always the type */
static FcTypeRef* LambdaOfResultAt(FcParser* p, FcTypeRef* result, FcList* namespaces, bool allowArray, bool noName) {
    for (;;) {
        FcToken* k = Peek(p);
        FcToken* after = PeekAt(p, 1);
        FcTypeRef* t;
        const char* name;
        if (!(k->type == TT_Identifier && streq(k->lexeme, "lambda") && !k->newlineBefore)) return result;
        if (result->lambdaSignature != NULL && result->arrayRank == 0 && !(!after->newlineBefore && (after->type == TT_Lt || after->type == TT_Identifier))) return result;
        if (result->unit != NULL && result->arrayRank == 0 && !noName && !LambdaAfterUnit(p)) return result;
        if (result->lambdaSignature == NULL && result->typeArgs == NULL && result->arrayRank == 0 && result->unit == NULL) return result;
        Advance(p);
        name = result->lambdaSignature ? "lambda" : streq(result->baseName, "int") && result->bitWidth == 8 && result->isUnsigned ? "byte" : result->baseName;
        t = newTypeRef(p, "lambda", FC_NULL_INT, 0);
        t->lambdaSignature = ParseLambdaSignature(p, name);
        t->lambdaSignature->returnType = result;
        t->namespaces = namespaces;
        t->arrayRank = ParseArrayTypeSuffix(p, allowArray || BracketsThenLambda(p));
        result = t;
    }
}
static FcTypeRef* LambdaOfResult(FcParser* p, FcTypeRef* result, FcList* namespaces, bool allowArray) { return LambdaOfResultAt(p, result, namespaces, allowArray, false); }
static FcTypeRef* ParseTypeRefCore(FcParser* p, bool allowArray) {
    FcToken* genericTok = GenericAhead(p, 0) ? Advance(p) : NULL;
    const char* baseName = ParseTypeAnnotationName(p);
    FcList* namespaces = CurrentNamespaces(p);
    FcTypeRef* t;
    int width = FC_NULL_INT, pointerDepth = 0;
    FcList* typeArgs = NULL;
    const char* unit;
    if (!streq(baseName, "lambda") && Check(p, TT_Identifier) && streq(Peek(p)->lexeme, "lambda")) {
        Advance(p);
        t = newTypeRef(p, "lambda", FC_NULL_INT, 0);
        t->lambdaSignature = ParseLambdaSignature(p, baseName);
        t->lambdaSignature->returnAnyArgs = genericTok != NULL;
        t->namespaces = namespaces;
        t->arrayRank = ParseArrayTypeSuffix(p, allowArray || BracketsThenLambda(p));   /* (`List<int lambda<int>[]>`) */
        return LambdaOfResult(p, t, namespaces, allowArray);
    }
    if (genericTok != NULL) {
        /* `generic List`: the class alone - `generic List<int>` says two things, an array of them is written with the brackets after the name */
        if (Check(p, TT_Lt) && TypeArgListEnd(p, 0) > 0)
            Error(p, S(p, "'generic %s' is a %s with whatever type arguments - it names none: write 'generic %s', or the type with its arguments without 'generic'", baseName, baseName, baseName), Peek(p));
        t = newTypeRef(p, baseName, FC_NULL_INT, 0);
        t->namespaces = namespaces;
        t->arrayRank = ParseArrayTypeSuffix(p, allowArray);
        t->anyArgs = true;
        return t;
    }
    if (streq(baseName, "lambda")) {
        if (Check(p, TT_Identifier) && (streq(Peek(p)->lexeme, "field") || streq(Peek(p)->lexeme, "property") || streq(Peek(p)->lexeme, "member")
                || streq(Peek(p)->lexeme, "method") || streq(Peek(p)->lexeme, "selector")) && PeekAt(p, 1)->type == TT_Lt) {
            const char* selectorKind = Advance(p)->lexeme;
            FcList* targetTypes = L(p);
            FcLambdaSignature* sig;
            Advance(p);
            if (!Check(p, TT_Gt)) LA(p, targetTypes, ParseTypeAnnotationName(p));
            Expect(p, TT_Gt, S(p, "Expected '>' after the type of 'lambda %s<...>'", selectorKind));
            sig = (FcLambdaSignature*)fcAlloc(p->ctx, sizeof *sig);
            sig->paramTypeNames = targetTypes; sig->isSelector = true; sig->selectorKind = selectorKind; sig->namespaces = namespaces;
            t = newTypeRef(p, "lambda", FC_NULL_INT, 0);
            t->lambdaSignature = sig;
            t->namespaces = namespaces;
            return t;
        }
        t = newTypeRef(p, "lambda", FC_NULL_INT, 0);
        t->lambdaSignature = ParseLambdaSignature(p, NULL);
        t->namespaces = namespaces;
        t->arrayRank = ParseArrayTypeSuffix(p, allowArray);
        return t;
    }
    if (streq(baseName, "word")) {
        int wordPointerDepth = 0;
        if (Check(p, TT_LBracket) && !NextIsEmptyBrackets(p))
            Error(p, "'word' has the width of the target's machine word - no '[...]' may follow (use int[16], int[32] or int for a fixed width)", Peek(p));
        while (Match(p, TT_Star)) wordPointerDepth++;
        t = newTypeRef(p, "word", FC_NULL_INT, wordPointerDepth);
        t->namespaces = namespaces;
        t->arrayRank = ParseArrayTypeSuffix(p, allowArray || BracketsThenLambda(p));
        return wordPointerDepth == 0 ? LambdaOfResult(p, t, namespaces, allowArray) : t;
    }
    if (streq(baseName, "byte")) {
        int bytePointerDepth = 0;
        if (Check(p, TT_LBracket) && !NextIsEmptyBrackets(p)) Error(p, "'byte' already has a fixed width of 8 bits - no additional '[...]' may follow", Peek(p));
        while (Match(p, TT_Star)) bytePointerDepth++;
        t = newTypeRef(p, "int", 8, bytePointerDepth);
        t->namespaces = namespaces;
        t->arrayRank = ParseArrayTypeSuffix(p, allowArray || BracketsThenLambda(p));
        t->isUnsigned = true;
        return bytePointerDepth == 0 ? LambdaOfResult(p, t, namespaces, allowArray) : t;
    }
    if (Check(p, TT_LBracket) && !NextIsEmptyBrackets(p)) {
        FcToken* widthTok;
        Advance(p);
        widthTok = Expect(p, TT_IntLiteral, "Expected a bit width (8/16/32/64)");
        width = (int)widthTok->intValue;
        Expect(p, TT_RBracket, "Expected ']' after the bit width");
    }
    if (width == FC_NULL_INT && !IsTypeKeyword(Previous(p)->type) && Check(p, TT_Lt) && TypeArgListEnd(p, 0) > 0) typeArgs = ParseTypeArgRefs(p);
    if (Check(p, TT_Bang) && PeekAt(p, 1)->type == TT_Identifier && CanBeNonNull(baseName))
        Error(p, S(p, "A value that is never undefined is declared 'defined %s', not '%s!'", baseName, baseName), Peek(p));
    unit = streq(baseName, "int") || streq(baseName, "float") ? ParseUnitAtType(p) : NULL;
    while (Match(p, TT_Star)) pointerDepth++;
    t = newTypeRef(p, baseName, width, pointerDepth);
    t->unit = unit;
    t->namespaces = namespaces;
    t->arrayRank = ParseArrayTypeSuffix(p, allowArray || BracketsThenLambda(p));
    t->typeArgCount = typeArgs ? typeArgs->count : 0;
    t->typeArgs = typeArgs;
    if (width != FC_NULL_INT && pointerDepth == 0) RefuseLambdaOfWidth(p, t, LambdaAfterUnit(p));
    return pointerDepth == 0 && width == FC_NULL_INT ? LambdaOfResult(p, t, namespaces, allowArray) : t;
}

/* The unit behind a number inside `<...>`: a type argument (`List<float:km/h>`) or a parameter of a lambda type (`undefined lambda<float:m>`) - no name
 * follows it there, so ParseUnitAtType leaves it alone; then the brackets of an array of such numbers (`List<float:m[]>`) */
static FcTypeRef* UnitOfInnerType(FcParser* p, FcTypeRef* type) {
    const char* unit;
    if (!(streq(type->baseName, "int") || streq(type->baseName, "float")) || type->lambdaSignature != NULL) return type;
    if (type->bitWidth != FC_NULL_INT && type->pointerDepth == 0 && !type->isUnsigned) RefuseLambdaOfWidth(p, type, true);
    if (type->arrayRank > 0) return type;
    if (!type->unit && Check(p, TT_Colon) && (PeekAt(p, 1)->type == TT_Identifier || IsCustomUnitWordAt(p, 1))) {
        Advance(p);
        unit = ParseUnitName(p);   /* (a combined one too) */
    } else if (!type->unit) return type;
    else unit = type->unit;
    if (streq(unit, "any") && (Check(p, TT_Identifier) || IsCustomUnitWordAt(p, 0)) && !WordAt(p, 0, "lambda")) unit = S(p, "any %s", Advance(p)->lexeme);
    type = copyTypeRef(p, type);
    type->unit = unit;
    type->arrayRank = ParseArrayTypeSuffix(p, true);
    if (type->bitWidth != FC_NULL_INT && type->pointerDepth == 0) RefuseLambdaOfWidth(p, type, true);
    return type->bitWidth == FC_NULL_INT && type->pointerDepth == 0 ? LambdaOfResultAt(p, type, type->namespaces, true, true) : type;   /* (`List<float:m lambda<int>>`) */
}
static FcList* ParseTypeArgRefs(FcParser* p) {
    FcList* args = L(p);
    bool lambda = streq(Previous(p)->lexeme, "lambda");   /* (`x!lambda<ref int>`: CastLambdaSignature) */
    Expect(p, TT_Lt, "Expected '<'");
    if (lambda && Match(p, TT_Gt)) return args;   /* (`x is of lambda<>`) */
    do {
        FcTypeRef* arg;
        FcToken* refWord = RefTypeAhead(p, 0) ? Advance(p) : NULL;
        if (refWord != NULL && !lambda) Error(p, "'ref' stands only in front of a parameter: of a method, a lambda or a lambda type ('undefined lambda<ref int>')", refWord);
        if (ArgWordAhead(p, 0)) {   /* (`List<defined int>`, `List<undefined T>`) */
            FcToken* word = Advance(p);
            if (ArgWordAhead(p, 0)) Error(p, S(p, "'%s %s' says two things: 'defined T' is never undefined, 'undefined T' may be - write one of them", word->lexeme, Peek(p)->lexeme), word);
            arg = copyTypeRef(p, ParseTypeRefCore(p, true));
            if (word->type == TT_Undefined) arg->mayUndef = true;
            else {   /* (`defined int[]`: an array whose elements are never undefined, as the return type of a method - of rank 1) */
                if (arg->arrayRank > 1)
                    Error(p, S(p, "'defined %s%s' cannot be a type argument: 'defined' says that the elements of an array are never undefined, and only an array of rank 1 carries that - write 'defined %s[]', or a list 'List<defined %s[]>' of them",
                        TypeArgName(arg), arg->arrayRank == 2 ? "[][]" : "[][][]", TypeArgName(arg), TypeArgName(arg)), word);
                arg->nonNull = true;
            }
        } else arg = ParseTypeRef(p, true);
        arg = UnitOfInnerType(p, arg);
        if (refWord != NULL) { arg = copyTypeRef(p, arg); arg->byRef = true; }
        LA(p, args, arg);
    } while (Match(p, TT_Comma));
    Expect(p, TT_Gt, "Expected '>' after the type arguments");
    return args;
}

static const char* TypeArgName(const FcTypeRef* arg) { return streq(arg->baseName, "int") && arg->bitWidth == 8 ? "byte" : arg->baseName; }

/* `ref` in front of a parameter type of a lambda type: `lambda<ref int, ref List<int>>` (`lambda<ref>` is a class of that name) */
static bool RefTypeAhead(FcParser* p, int offset) {
    FcToken* n = PeekAt(p, offset + 1);
    return WordAt(p, offset, "ref") && (n->type == TT_Identifier || n->type == TT_Undefined || IsTypeKeyword(n->type));
}
static const char* SigTypeName(FcParser* p, const FcTypeRef* type) {
    const char* name = type->lambdaSignature ? "lambda" : streq(type->baseName, "int") && type->bitWidth == 8 && type->isUnsigned ? "byte" : type->baseName;
    int k;
    if (!type->lambdaSignature && !(type->bitWidth == 8 && type->isUnsigned) && type->bitWidth != FC_NULL_INT) name = S(p, "%s[%d]", name, type->bitWidth);
    for (k = 0; k < type->arrayRank; k++) name = S(p, "%s[]", name);
    if (type->frozen && type->arrayRank > 0) name = S(p, "frozen %s", name);
    return type->byRef ? S(p, "ref %s", name) : name;
}
static int TypeArgListEnd(FcParser* p, int offset) {
    int depth = 0, i;
    bool expectName = true;
    if (PeekAt(p, offset)->type != TT_Lt) return -1;
    for (i = offset; i < offset + 256; i++) {
        FcToken* token = PeekAt(p, i);
        switch (token->type) {
            case TT_Lt:
                if (i > offset && expectName) return -1;
                depth++;
                expectName = true;
                break;
            case TT_Gt:
                /* (`List<int lambda<>>`, `x is of lambda<>`: a lambda type without parameters) */
                if (expectName && !(PeekAt(p, i - 1)->type == TT_Lt && PeekAt(p, i - 2)->type == TT_Identifier && streq(PeekAt(p, i - 2)->lexeme, "lambda"))) return -1;
                expectName = false;
                if (--depth == 0) return i + 1;
                break;
            case TT_Comma:
                if (expectName) return -1;
                expectName = true;
                break;
            case TT_Dot:
                if (expectName || PeekAt(p, i + 1)->type != TT_Identifier) return -1;
                expectName = true;
                break;
            case TT_LBracket:
                /* (a width, `List<int[16]>`, `Box<float[32]>`: the number in the brackets right behind `int` or `float`) */
                if (!expectName && PeekAt(p, i + 1)->type == TT_IntLiteral && PeekAt(p, i + 2)->type == TT_RBracket
                    && (PeekAt(p, i - 1)->type == TT_KwInt || PeekAt(p, i - 1)->type == TT_KwFloat)) { i += 2; break; }
                if (expectName || PeekAt(p, i + 1)->type != TT_RBracket) return -1;
                i++;
                break;
            case TT_Colon:
                if (expectName || !(streq(PeekAt(p, i - 1)->lexeme, "int") || streq(PeekAt(p, i - 1)->lexeme, "float")
                        || (PeekAt(p, i - 1)->type == TT_RBracket && i - offset >= 4 && PeekAt(p, i - 2)->type == TT_IntLiteral))
                    || (PeekAt(p, i + 1)->type != TT_Identifier && !IsCustomUnitWordAt(p, i + 1))) return -1;
                i++;
                if (streq(PeekAt(p, i)->lexeme, "any") && (PeekAt(p, i + 1)->type == TT_Identifier || IsCustomUnitWordAt(p, i + 1))) i++;
                /* (a combined unit, ParseCombinedUnitTail: `List<float:km/h>`, `List<float:m/s^2>`) */
                while ((PeekAt(p, i + 1)->type == TT_Caret && PeekAt(p, i + 2)->type == TT_IntLiteral)
                    || ((PeekAt(p, i + 1)->type == TT_Slash || PeekAt(p, i + 1)->type == TT_Star) && (PeekAt(p, i + 2)->type == TT_Identifier || IsCustomUnitWordAt(p, i + 2)))) i += 2;
                break;
            default:
                if (token->type == TT_Identifier && !expectName && streq(token->lexeme, "lambda")) break;
                if (expectName && (GenericAhead(p, i) || ArgWordAhead(p, i) || FrozenAhead(p, i) || (RefTypeAhead(p, i) && PeekAt(p, i - 1)->type != TT_Dot))) break;   /* (`List<generic List>`, `List<defined int>`) */
                if (!(token->type == TT_Identifier || IsTypeKeyword(token->type)) || !expectName) return -1;
                expectName = false;
                break;
        }
    }
    return -1;
}

static int ParseArrayTypeSuffix(FcParser* p, bool allowArray) {
    int rank = 0;
    while (NextIsEmptyBrackets(p)) {
        if (!allowArray)
            Error(p, "For variables, fields and parameters an array is written with the brackets after the name ('int values[]'); 'int[]' as a type only exists as the return type of a method or property", Peek(p));
        Advance(p);
        Advance(p);
        rank++;
    }
    return rank;
}

static void SkipOptionalNestedTypeArgs(FcParser* p);

static void NoteLambdaRef(FcParser* p, int index, int count) { if (count <= 16) p->ctx->lambdaRefs[count] |= 1u << index; }
static void NoteSigRefs(FcParser* p, FcList* types) { int i; for (i = 0; i < types->count; i++) if (((FcTypeRef*)types->items[i])->byRef) NoteLambdaRef(p, i, types->count); }
static FcList* ParseLambdaParams(FcParser* p) {
    FcList* parms = ParseParamList(p, true);
    int i;
    for (i = 0; i < parms->count; i++) if (((FcLambdaParam*)parms->items[i])->byRef) NoteLambdaRef(p, i, parms->count);
    return parms;
}
static FcLambdaSignature* ParseLambdaSignature(FcParser* p, const char* returnTypeName) {
    FcList* paramTypes = L(p);
    FcList* paramRefs = L(p);
    bool expression = Check(p, TT_Identifier) && streq(Peek(p)->lexeme, "expression") && PeekAt(p, 1)->type == TT_Lt;
    FcLambdaSignature* sig;
    if (expression) Advance(p);
    if (Match(p, TT_Lt)) {
        if (!Check(p, TT_Gt)) {
            do {
                /* the whole type (an array, a width, type arguments, a lambda type with its own signature), and its name as before ('lambda',
                 * 'byte', 'List' of `List<int>`) - 'defined' stays no part of a signature */
                FcToken* refWord = RefTypeAhead(p, 0) ? Advance(p) : NULL;
                FcTypeRef* type = UnitOfInnerType(p, FrozenAhead(p, 0) ? ParseTypeRef(p, true) : ParseTypeRefCore(p, true));
                if (refWord != NULL) {
                    if (expression) Error(p, "An expression tree has no 'ref' parameter: it is data that is translated, no function that is called with a variable", refWord);
                    type = copyTypeRef(p, type);
                    type->byRef = true;
                }
                LA(p, paramTypes, SigTypeName(p, type));
                LA(p, paramRefs, type);
            } while (Match(p, TT_Comma));
        }
        Expect(p, TT_Gt, "Expected '>' after the lambda parameter types");
    }
    sig = (FcLambdaSignature*)fcAlloc(p->ctx, sizeof *sig);
    sig->returnTypeName = returnTypeName; sig->paramTypeNames = paramTypes; sig->selectorKind = "member"; sig->isExpression = expression;
    sig->paramTypes = paramRefs; sig->namespaces = CurrentNamespaces(p);
    NoteSigRefs(p, paramRefs);
    return sig;
}

/* `(int lambda<string>)` after `!` or `is of` (DECISIONS Nachtrag 21.12.2026 (6)): a '(' on the line, a return type and then `lambda` before the ')' that
 * closes it - `x!(a)` and `x is of (...)` of every other kind stay what they were */
static bool ParenLambdaTypeAhead(FcParser* p) {
    int i, depth = 0;
    FcToken* first;
    if (!Check(p, TT_LParen) || Peek(p)->newlineBefore) return false;
    first = PeekAt(p, 1);
    if (!(first->type == TT_Identifier || first->type == TT_Undefined || IsTypeKeyword(first->type)) || (first->type == TT_Identifier && streq(first->lexeme, "lambda"))) return false;
    for (i = 2; i < 48; i++) {
        FcToken* k = PeekAt(p, i);
        if (k->type == TT_Eof || k->newlineBefore || k->type == TT_RParen || k->type == TT_LParen || k->type == TT_Arrow) return false;
        if (k->type == TT_Lt) depth++;
        else if (k->type == TT_Gt) depth--;
        else if (depth == 0 && k->type == TT_Identifier && streq(k->lexeme, "lambda")) return true;
    }
    return false;
}
static FcTypeRef* ParseParenLambdaType(FcParser* p) {
    FcTypeRef* t;
    Advance(p);
    t = UnitOfInnerType(p, ParseTypeRefCore(p, true));
    if (t->lambdaSignature != NULL && t->arrayRank > 0)
        Error(p, "A cast or a test names no array of lambdas: declare a variable for it, with the brackets after the name ('int lambda<string> fs[] = x')", Previous(p));
    Expect(p, TT_RParen, "Expected ')' after the lambda type of the cast ('x!(int lambda<string>)')");
    return t;
}

/* `x!lambda<int, Dog>`, `x is of lambda<int> f` (TYPING phase 4, DECISIONS Nachtrag 21.12.2026 (5)): the type arguments read after `lambda` are the parameter
 * types of a lambda type - the cast and the test keep the whole signature (no return type: there is no form for one here) */
static void CastLambdaSignature(FcParser* p, FcTypeRef* t) {
    FcLambdaSignature* sig;
    FcList* names = L(p);
    int i;
    if (!streq(t->baseName, "lambda") || t->typeArgs == NULL || t->arrayRank > 0) return;
    for (i = 0; i < t->typeArgs->count; i++) {
        LA(p, names, SigTypeName(p, (FcTypeRef*)t->typeArgs->items[i]));
    }
    sig = (FcLambdaSignature*)fcAlloc(p->ctx, sizeof *sig);
    sig->paramTypeNames = names; sig->paramTypes = t->typeArgs; sig->selectorKind = "member"; sig->namespaces = CurrentNamespaces(p);
    NoteSigRefs(p, t->typeArgs);
    t->lambdaSignature = sig;
    t->typeArgs = NULL;
    t->typeArgCount = 0;
}

static FcList* ParseArrayRanks(FcParser* p) {
    FcList* ranks = L(p);
    while (Check(p, TT_LBracket) && LineContinues(p)) {
        FcExpr* size;
        Advance(p);
        size = Check(p, TT_RBracket) ? NULL : ParseExpression(p);
        Expect(p, TT_RBracket, "Expected ']'");
        LA(p, ranks, size);
    }
    return ranks;
}

static bool NextLooksLikeTypeThenName(FcParser* p) {
    int offset = 1;
    if ((Check(p, TT_KwInt) || Check(p, TT_KwFloat)) && PeekAt(p, 1)->type == TT_Dot) return false;   /* (`int.Parse(text)`) */
    if (IsTypeKeyword(Peek(p)->type) || DefinedAhead(p, 0) || UndefinedAhead(p, 0) || FrozenAhead(p, 0)) return true;
    if (Check(p, TT_Identifier) && streq(Peek(p)->lexeme, "lambda")) return true;
    if (GenericAhead(p, 0)) {   /* (`generic List xs`, `generic List lambda<int> f`: a name after the class - `generic x` alone is no declaration) */
        offset = 2;
        while (PeekAt(p, offset)->type == TT_Dot && PeekAt(p, offset + 1)->type == TT_Identifier) offset += 2;
        if (PeekAt(p, offset)->type == TT_Lt) return true;   /* (`generic List<int> xs`: the type says that it is one or the other) */
        while (PeekAt(p, offset)->type == TT_LBracket && PeekAt(p, offset + 1)->type == TT_RBracket) offset += 2;
        return PeekAt(p, offset)->type == TT_Identifier && !PeekAt(p, offset)->newlineBefore && !IsOperatorAt(p, offset);
    }
    if (IsWordTypeAt(p, 0) && PeekAt(p, 1)->type == TT_Star) {
        /* `word* p` (`word** p`) declares a pointer; a variable `word` times something is no statement */
        while (PeekAt(p, offset)->type == TT_Star) offset++;
        return PeekAt(p, offset)->type == TT_Identifier;
    }
    if (IsWordTypeAt(p, 0) && PeekAt(p, 1)->type == TT_LBracket && PeekAt(p, 2)->type == TT_IntLiteral && PeekAt(p, 3)->type == TT_RBracket
        && PeekAt(p, 4)->type == TT_Identifier && !PeekAt(p, 4)->newlineBefore)
        return true;   /* (`word[16] w`: a declaration - the type says that 'word' takes no width) */
    if (!Check(p, TT_Identifier)) return false;
    while (PeekAt(p, offset)->type == TT_Dot && PeekAt(p, offset + 1)->type == TT_Identifier) offset += 2;
    if (PeekAt(p, offset)->type == TT_Lt) {
        int end = TypeArgListEnd(p, offset);
        if (end < 0) return false;
        offset = end;
    }
    while (PeekAt(p, offset)->type == TT_LBracket && PeekAt(p, offset + 1)->type == TT_RBracket) offset += 2;
    /* (`x is of Dog` is the test, not a variable `is` of the type x) */
    return PeekAt(p, offset)->type == TT_Identifier && !IsOperatorAt(p, offset);
}

/* A type and then `operator` (`T operator+(T other)`): every type a method can give, with its width, its unit, its brackets, `defined`, `undefined` */
static bool TypeThenOperatorAhead(FcParser* p) {
    int words = WordAt(p, 0, "frozen") ? (WordAt(p, 1, "defined") ? 2 : 1) : WordAt(p, 0, "defined") || Check(p, TT_Undefined) ? 1 : 0;
    int offset = words ? TypeRefEnd(p, words) : -1;
    if (offset < 0) offset = TypeRefEnd(p, 0);
    if (offset < 0) {
        if (!IsTypeKeyword(Peek(p)->type)) return false;   /* (`undefined`, `class`) */
        offset = 1;
        while (PeekAt(p, offset)->type == TT_LBracket && PeekAt(p, offset + 1)->type == TT_RBracket) offset += 2;
    }
    if (WordAt(p, offset - 1, "any") && PeekAt(p, offset - 2)->type == TT_Colon && UnitNameAt(p, offset) && !WordAt(p, offset, "lambda")) {   /* (`float:any m operator+`) */
        offset += CombinedUnitLengthAt(p, offset);
        while (PeekAt(p, offset)->type == TT_LBracket && PeekAt(p, offset + 1)->type == TT_RBracket) offset += 2;
    }
    while (WordAt(p, offset, "lambda")) {   /* (`float:m lambda<int> operator[](int i)`) */
        offset++;
        if (PeekAt(p, offset)->type == TT_Lt && (offset = TypeArgListEnd(p, offset)) < 0) return false;
        while (PeekAt(p, offset)->type == TT_LBracket && PeekAt(p, offset + 1)->type == TT_RBracket) offset += 2;
    }
    return PeekAt(p, offset)->type == TT_Operator;
}

/* ---- patterns `x is of T y` in the condition of an if or a while (SPEC 6) ---- */
/* PatternSlots: the patterns the condition binds when it is `whenTrue` - the test itself, the operands of `&&` (true), of `||` (false), under `!` the
 * other way round (their slots, so that each can be replaced) */
static void PatternSlots(FcCtx* c, FcExpr** slot, bool whenTrue, FcList* out) {
    FcExpr* e = *slot;
    switch (e->kind) {
        case EK_IsOfExpr: if (whenTrue && ((FcIsOfExpr*)e)->bindName) fcListAdd(c, out, slot); return;
        case EK_UnaryExpr: if (((FcUnaryExpr*)e)->op == UOP_LogicalNot) PatternSlots(c, &((FcUnaryExpr*)e)->operand, !whenTrue, out); return;
        case EK_BinaryExpr: {
            FcBinaryExpr* b = (FcBinaryExpr*)e;
            if ((b->op == BOP_And && whenTrue) || (b->op == BOP_Or && !whenTrue)) { PatternSlots(c, &b->left, whenTrue, out); PatternSlots(c, &b->right, whenTrue, out); }
            return;
        }
        default: return;
    }
}
/* a statement after which the code does not go on (return, throw, break, continue, terminate, a block or an if/else that ends so) */
static bool StmtLeaves(FcStmt* s) {
    if (s == NULL) return false;
    switch (s->kind) {
        case SK_ReturnStmt: case SK_ThrowStmt: case SK_BreakStmt: case SK_ContinueStmt: case SK_TerminateStmt: return true;
        case SK_BlockStmt: { FcList* l = ((FcBlockStmt*)s)->statements; return l->count > 0 && StmtLeaves((FcStmt*)l->items[l->count - 1]); }
        case SK_IfStmt: return ((FcIfStmt*)s)->otherwise != NULL && StmtLeaves(((FcIfStmt*)s)->then) && StmtLeaves(((FcIfStmt*)s)->otherwise)
            && (((FcIfStmt*)s)->undefinedBranch == NULL || StmtLeaves(((FcIfStmt*)s)->undefinedBranch));
        default: return false;
    }
}
static int PatternCastKeyword(const char* typeName) {
    if (streq(typeName, "int")) return TT_KwInt;
    if (streq(typeName, "float")) return TT_KwFloat;
    if (streq(typeName, "bool")) return TT_KwBool;
    if (streq(typeName, "char")) return TT_KwChar;
    if (streq(typeName, "string")) return TT_KwString;
    if (streq(typeName, "word")) return TT_KwWord;
    if (streq(typeName, "byte")) return TT_KwByte;
    return -1;
}
/* The patterns of a condition (p->patterns): every one binds where the condition decides it (true, or false under '!'); each becomes
 * `x is of T && ((y = x!T) is alive)` - with a hidden `any` variable for an operand that is not a name (`(tmp = e) is of T && ((y = tmp!T) is alive)`),
 * so that the operand is evaluated once - and its variable is declared into decls. Returns whether one binds where the condition is false. */
static bool DesugarPatterns(FcParser* p, FcExpr** cond, bool loop, FcList* decls) {
    FcList* trueSlots = fcListNew(p->ctx);
    FcList* falseSlots = fcListNew(p->ctx);
    bool anyFalse = false;
    int i, k;
    PatternSlots(p->ctx, cond, true, trueSlots);
    PatternSlots(p->ctx, cond, false, falseSlots);
    for (i = 0; i < p->patterns->count; i++) {
        FcPattern* pat = (FcPattern*)p->patterns->items[i];
        bool found = false, onFalse = false;
        if (pat->done) continue;
        pat->done = true;
        for (k = 0; k < trueSlots->count && !found; k++) if (*(FcExpr**)trueSlots->items[k] == (FcExpr*)pat->e) found = true;
        for (k = 0; k < falseSlots->count && !found; k++) if (*(FcExpr**)falseSlots->items[k] == (FcExpr*)pat->e) found = onFalse = true;
        if (!found)
            Error(p, S(p, "The pattern variable '%s' is bound only by a test that decides the condition: alone, joined with '&&', or negated with '!' (then the 'if' binds it in 'else', or after the 'if' when it leaves)", pat->e->bindName), pat->tok);
        if (onFalse && loop)
            Error(p, S(p, "In a 'while' a pattern binds its variable '%s' in the loop body: it cannot be negated", pat->e->bindName), pat->tok);
        if (onFalse) anyFalse = true;
    }
    for (i = 0; i < trueSlots->count + falseSlots->count; i++) {
        FcExpr** slot = (FcExpr**)(i < trueSlots->count ? trueSlots->items[i] : falseSlots->items[i - trueSlots->count]);
        FcIsOfExpr* iof = (FcIsOfExpr*)*slot;
        int line = iof->h.line;
        FcExpr* source;
        FcExpr* cast;
        FcTypeRef* declType = (FcTypeRef*)fcAlloc(p->ctx, sizeof *declType);
        int kw = PatternCastKeyword(iof->typeRef->baseName);
        FcAssignExpr* bind;
        FcVarDeclStmt* d;
        FcList* declRanks = L(p);
        *declType = *iof->typeRef;
        if ((streq(declType->baseName, "int") || streq(declType->baseName, "float")) && declType->arrayRank == 0) declType->unit = "any";   /* (the test says nothing about the unit) */
        if (declType->arrayRank > 0) {
            /* (`x is of int[] a`: the variable is `int a[]` - the brackets after the name) */
            for (k = 0; k < declType->arrayRank; k++) LA(p, declRanks, NULL);
            declType->arrayRank = 0;
            kw = -1;
        }
        if (iof->operand->kind == EK_IdentifierExpr) source = (FcExpr*)FC_NEW(C_, FcIdentifierExpr, .h = {EK_IdentifierExpr, line}, .name = ((FcIdentifierExpr*)iof->operand)->name);
        else {
            const char* tmp = S(p, "__is_%s_%d", iof->bindName, ++p->patternTemps);
            FcAssignExpr* keep = (FcAssignExpr*)mkAssign(p, line, (FcExpr*)FC_NEW(C_, FcIdentifierExpr, .h = {EK_IdentifierExpr, line}, .name = tmp), iof->operand);
            keep->parenthesized = true;
            keep->pattern = true;
            iof->operand = (FcExpr*)keep;
            LA(p, decls, mkVarDecl(p, line, tmp, newTypeRef(p, "any", FC_NULL_INT, 0), L(p), NULL, false));
            source = (FcExpr*)FC_NEW(C_, FcIdentifierExpr, .h = {EK_IdentifierExpr, line}, .name = tmp);
        }
        if (kw == TT_KwByte) cast = (FcExpr*)FC_NEW(C_, FcTypeCoerceExpr, .h = {EK_TypeCoerceExpr, line}, .operand = source, .targetTypeKeyword = TT_KwInt, .width = 8, .isUnsigned = true);
        else if (kw >= 0) cast = (FcExpr*)FC_NEW(C_, FcTypeCoerceExpr, .h = {EK_TypeCoerceExpr, line}, .operand = source, .targetTypeKeyword = kw);
        else cast = (FcExpr*)FC_NEW(C_, FcTypeCoerceExpr, .h = {EK_TypeCoerceExpr, line}, .operand = source, .targetTypeKeyword = -1, .targetClass = iof->typeRef);
        bind = (FcAssignExpr*)mkAssign(p, line, (FcExpr*)FC_NEW(C_, FcIdentifierExpr, .h = {EK_IdentifierExpr, line}, .name = iof->bindName), cast);
        bind->parenthesized = true;
        bind->pattern = true;
        d = (FcVarDeclStmt*)mkVarDecl(p, line, iof->bindName, declType, declRanks, NULL, false);
        d->isPattern = true;
        LA(p, decls, d);
        *slot = mkBinary(p, line, BOP_And, (FcExpr*)iof,
            (FcExpr*)FC_NEW(C_, FcIsFromExpr, .h = {EK_IsFromExpr, line}, .operand = (FcExpr*)bind, .ownerExpr = mkUndefined(p, line), .place = "alive"));
    }
    return anyFalse;
}
/* the patterns parsed from `mark` to `markEnd` (the condition of this statement) desugared, see DesugarPatterns */
static bool DesugarPatternsOf(FcParser* p, FcExpr** cond, int mark, int markEnd, bool loop, FcList* decls) {
    FcList* patterns = p->patterns;
    bool anyFalse;
    int k;
    p->patterns = fcListNew(p->ctx);
    for (k = mark; k < markEnd; k++) LA(p, p->patterns, patterns->items[k]);
    anyFalse = DesugarPatterns(p, cond, loop, decls);
    p->patterns = patterns;
    return anyFalse;
}

static FcStmt* ParseIf(FcParser* p) {
    int line = Peek(p)->line;
    FcExpr* cond;
    FcStmt* thenBranch;
    FcStmt* elseBranch = NULL;
    FcStmt* undefinedBranch = NULL;
    FcStmt* ifStmt;
    bool inList = p->stmtListStart == Peek(p);
    int mark = p->patterns->count, markEnd, savedCond = p->patternCond;
    Expect(p, TT_If, "Expected 'if'");
    Expect(p, TT_LParen, "Expected '(' after 'if'");
    p->patternCond = 1;
    cond = ParseExpression(p);
    p->patternCond = savedCond;
    markEnd = p->patterns->count;
    Expect(p, TT_RParen, "Expected ')' after the if condition");
    thenBranch = ParseStatement(p);
    /* `undefined { }` (the condition undefined) and `else`, in either order, each at most once; after an `else if` it is the inner if's (the nearest) */
    for (;;) {
        if (Check(p, TT_Undefined) && PeekAt(p, 1)->type == TT_LBrace) {
            FcToken* at = Advance(p);
            if (undefinedBranch) Error(p, "An 'if' has at most one 'undefined' branch", at);
            undefinedBranch = ParseStatement(p);
        } else if (!elseBranch && Match(p, TT_Else)) {
            elseBranch = ParseStatement(p);
        } else break;
    }
    ifStmt = (FcStmt*)FC_NEW(C_, FcIfStmt, .h = {SK_IfStmt, p->sourceIndex, line}, .condition = cond, .then = thenBranch, .otherwise = elseBranch, .undefinedBranch = undefinedBranch);
    if (markEnd > mark) {
        /* (the variables of patterns: declared in a block around the 'if' - or, when a negated one binds after an 'if' that leaves, before it in its block) */
        FcList* decls = L(p);
        int k;
        bool anyFalse = DesugarPatternsOf(p, &((FcIfStmt*)ifStmt)->condition, mark, markEnd, false, decls);
        if (anyFalse && inList && elseBranch == NULL && undefinedBranch == NULL && StmtLeaves(thenBranch)) {
            for (k = 0; k < decls->count; k++) LA(p, p->pendingStmts, decls->items[k]);
            return ifStmt;
        }
        LA(p, decls, ifStmt);
        return (FcStmt*)mkBlock(p, line, decls);
    }
    return ifStmt;
}

static int ParseLoopLevels(FcParser* p, const char* keyword) {
    FcToken* tok;
    int64_t n;
    if (!(LineContinues(p) && Check(p, TT_IntLiteral))) return 1;
    tok = Advance(p);
    n = tok->intValue;
    if (n < 1 || n > 64 || (tok->unitSuffix && tok->unitSuffix[0])) Error(p, S(p, "The number after '%s' counts the loops to leave: 1, 2, 3, ...", keyword), tok);
    return (int)n;
}

static FcStmt* ParseDoWhile(FcParser* p) {
    int line = Peek(p)->line;
    bool savedDoBody;
    FcStmt* body;
    FcExpr* cond;
    Expect(p, TT_Do, "Expected 'do'");
    savedDoBody = p->inDoBody;
    p->inDoBody = true;
    pPushCleanup(p, CL_IN_DO_BODY, 0, savedDoBody, NULL);
    body = ParseStatement(p);
    pPopCleanup(p);
    p->inDoBody = savedDoBody;
    Expect(p, TT_While, "Expected 'while' after the body of 'do'");
    Expect(p, TT_LParen, "Expected '(' after 'while'");
    cond = ParseExpression(p);
    Expect(p, TT_RParen, "Expected ')' after the while condition");
    ExpectStatementTerminator(p);
    return (FcStmt*)FC_NEW(C_, FcDoWhileStmt, .h = {SK_DoWhileStmt, p->sourceIndex, line}, .body = body, .condition = cond);
}

static FcStmt* ParseWhile(FcParser* p) {
    int line = Peek(p)->line;
    FcExpr* cond;
    FcStmt* whileStmt;
    int mark = p->patterns->count, markEnd, savedCond = p->patternCond;
    Expect(p, TT_While, "Expected 'while'");
    Expect(p, TT_LParen, "Expected '(' after 'while'");
    p->patternCond = 1;
    cond = ParseExpression(p);
    p->patternCond = savedCond;
    markEnd = p->patterns->count;
    Expect(p, TT_RParen, "Expected ')' after the while condition");
    whileStmt = (FcStmt*)FC_NEW(C_, FcWhileStmt, .h = {SK_WhileStmt, p->sourceIndex, line}, .condition = cond, .body = ParseStatement(p));
    if (markEnd > mark) {
        FcList* decls = L(p);
        DesugarPatternsOf(p, &((FcWhileStmt*)whileStmt)->condition, mark, markEnd, true, decls);
        LA(p, decls, whileStmt);
        return (FcStmt*)mkBlock(p, line, decls);
    }
    return whileStmt;
}

static FcStmt* ParseFor(FcParser* p) {
    int line = Peek(p)->line;
    FcStmt* init = NULL;
    FcExpr* cond = NULL;
    FcExpr* incr = NULL;
    Expect(p, TT_For, "Expected 'for'");
    Expect(p, TT_LParen, "Expected '(' after 'for'");
    if (!Check(p, TT_Semicolon)) {
        if (Check(p, TT_Var)) init = (FcStmt*)ParseVarDeclCore(p, false);
        else if (NextLooksLikeTypeThenName(p)) init = ParseBareTypedDecl(p, false, false);
        else { int l = Peek(p)->line; init = mkExprStmt(p, l, ParseExpression(p)); }
    }
    Expect(p, TT_Semicolon, "Expected ';' after the for initializer");
    if (!Check(p, TT_Semicolon)) cond = ParseExpression(p);
    Expect(p, TT_Semicolon, "Expected ';' after the for condition");
    if (!Check(p, TT_RParen)) incr = ParseExpression(p);
    Expect(p, TT_RParen, "Expected ')' after the for clauses");
    return (FcStmt*)FC_NEW(C_, FcForStmt, .h = {SK_ForStmt, p->sourceIndex, line}, .init = init, .condition = cond, .increment = incr, .body = ParseStatement(p));
}

static FcStmt* ParseForeach(FcParser* p) {
    int line = Peek(p)->line;
    const char* varName;
    FcExpr* iterable;
    Expect(p, TT_Foreach, "Expected 'foreach'");
    Expect(p, TT_LParen, "Expected '(' after 'foreach'");
    Match(p, TT_Var);
    varName = Expect(p, TT_Identifier, "Expected a variable name")->lexeme;
    Expect(p, TT_In, "Expected 'in' in foreach");
    iterable = ParseExpression(p);
    Expect(p, TT_RParen, "Expected ')' after the foreach clauses");
    return (FcStmt*)FC_NEW(C_, FcForeachStmt, .h = {SK_ForeachStmt, p->sourceIndex, line}, .varName = varName, .iterable = iterable, .body = ParseStatement(p));
}

static FcStmt* ParseReturn(FcParser* p) {
    int line = Peek(p)->line;
    FcExpr* value = NULL;
    Expect(p, TT_Return, "Expected 'return'");
    if (!Check(p, TT_Semicolon) && !Check(p, TT_RBrace) && !Check(p, TT_Eof)) value = ParseExpression(p);
    ExpectStatementTerminator(p);
    return mkReturn(p, line, value);
}

static FcStmt* ParseReplace(FcParser* p) {
    FcToken* keyword = Advance(p);
    FcExpr* expr = ParseExpression(p);
    FcAssignExpr* assign;
    if (expr->kind != EK_AssignExpr || fcCompoundOf((FcAssignExpr*)expr) != NULL)
        Error(p, "'replace' needs an assignment with '=': replace this.field = value", keyword);
    assign = (FcAssignExpr*)expr;
    if (assign->target->kind != EK_MemberExpr && assign->target->kind != EK_IdentifierExpr)
        Error(p, "'replace' assigns a field (replace this.field = value, replace Class.field = value) - not an element or a pointer", keyword);
    ExpectStatementTerminator(p);
    assign = (FcAssignExpr*)fcNodeDup(p->ctx, assign, sizeof *assign);
    assign->replace = true;
    assign->parenthesized = false;   /* (a copy: the statement has no parentheses) */
    return mkExprStmt(p, keyword->line, (FcExpr*)assign);
}

static FcStmt* ParseDelete(FcParser* p) {
    int line = Peek(p)->line;
    FcExpr* target;
    Advance(p);
    target = ParseExpression(p);
    ExpectStatementTerminator(p);
    return (FcStmt*)FC_NEW(C_, FcDeleteStmt, .h = {SK_DeleteStmt, p->sourceIndex, line}, .target = target);
}

static FcStmt* ParseThrowStmt(FcParser* p) {
    int line = Peek(p)->line;
    FcExpr* value;
    Expect(p, TT_Throw, "Expected 'throw'");
    value = ParseExpression(p);
    ExpectStatementTerminator(p);
    return (FcStmt*)FC_NEW(C_, FcThrowStmt, .h = {SK_ThrowStmt, p->sourceIndex, line}, .value = value);
}

static FcStmt* ParseExternDecl(FcParser* p) {
    int line = Peek(p)->line;
    FcTypeRef* returnType = NULL;
    const char* name;
    FcList* parms;
    Expect(p, TT_Extern, "Expected 'extern'");
    if (NextLooksLikeTypeThenName(p)) returnType = ParseTypeRef(p, false);
    name = Expect(p, TT_Identifier, "Expected a function name after 'extern'")->lexeme;
    parms = ParseParamList(p, false);
    ExpectStatementTerminator(p);
    return (FcStmt*)FC_NEW(C_, FcExternDecl, .h = {SK_ExternDecl, p->sourceIndex, line}, .returnType = returnType, .name = name, .params = parms, .libName = p->currentExternLib);
}

static FcStmt* ParseInlineCDecl(FcParser* p) {
    int line = Peek(p)->line;
    FcTypeRef* returnType = NULL;
    const char* name;
    FcList* parms;
    FcToken* body;
    Advance(p);
    Advance(p);
    if (NextLooksLikeTypeThenName(p)) returnType = ParseTypeRef(p, false);
    name = Expect(p, TT_Identifier, "Expected a function name after 'inline c'")->lexeme;
    parms = ParseParamList(p, false);
    body = Expect(p, TT_InlineCode, "Expected the C body '{ ... }' of the 'inline c' function");
    return (FcStmt*)FC_NEW(C_, FcExternDecl, .h = {SK_ExternDecl, p->sourceIndex, line}, .returnType = returnType, .name = name, .params = parms,
        .inlineC = body->stringValue, .inlineLine = body->line);
}

static FcStmt* ParseInlineCMethod(FcParser* p, FcAccess access) {
    int line = Peek(p)->line;
    FcExternDecl* decl;
    FcExternDecl* hoisted;
    const char* cName;
    FcList* args = L(p);
    FcExpr* call;
    bool none;
    FcStmt* bodyStmt;
    int i;
    char* q;
    if (!p->currentClassName) Error(p, "An 'inline c' method belongs to a class", Peek(p));
    decl = (FcExternDecl*)ParseInlineCDecl(p);
    cName = S(p, "%s_%s", p->currentClassName, decl->name);   /* (the dots of the class name become '_') */
    for (q = (char*)cName; *q; q++) if (*q == '.') *q = '_';
    hoisted = (FcExternDecl*)fcNodeDup(p->ctx, decl, sizeof *decl);
    hoisted->name = cName;
    hoisted->displayName = S(p, "%s.%s", p->currentClassName, decl->name);
    LA(p, p->hoistedInlineC, hoisted);
    for (i = 0; i < decl->params->count; i++) LA(p, args, mkIdent(p, line, ((FcLambdaParam*)decl->params->items[i])->name));
    call = mkCall(p, line, mkIdent(p, line, cName), args, NULL, NULL);
    none = !decl->returnType || (streq(decl->returnType->baseName, "undefined") && decl->returnType->pointerDepth == 0);
    bodyStmt = none ? mkExprStmt(p, line, call) : mkReturn(p, line, call);
    return (FcStmt*)FC_NEW(C_, FcMethodDecl, .h = {SK_MethodDecl, p->sourceIndex, line}, .returnType = decl->returnType, .name = decl->name, .params = decl->params,
        .body = mkBlock(p, line, L1(p, bodyStmt)), .access = access, .isStatic = true);
}

static FcStmt* ParseDirective(FcParser* p) {
    int line = Peek(p)->line;
    Expect(p, TT_Hash, "Expected '#'");
    if (Match(p, TT_Extern)) {
        FcToken* libTok = Expect(p, TT_StringLiteral, "Expected a library name (string) after '#extern'");
        p->currentExternLib = libTok->stringValue;
        ExpectStatementTerminator(p);
        return (FcStmt*)FC_NEW(C_, FcNoOpStmt, .h = {SK_NoOpStmt, p->sourceIndex, line});
    }
    if (Check(p, TT_Identifier) && streq(Peek(p)->lexeme, "noshadow")) {
        Advance(p);
        ExpectStatementTerminator(p);
        return (FcStmt*)FC_NEW(C_, FcNoShadowDirective, .h = {SK_NoShadowDirective, p->sourceIndex, line});
    }
    if (Check(p, TT_Identifier) && (streq(Peek(p)->lexeme, "lax") || streq(Peek(p)->lexeme, "strict"))) {
        bool strict = streq(Advance(p)->lexeme, "strict");
        ExpectStatementTerminator(p);
        return (FcStmt*)FC_NEW(C_, FcTypeCheckDirective, .h = {SK_TypeCheckDirective, p->sourceIndex, line}, .strict = strict);
    }
    if (Check(p, TT_Identifier) && streq(Peek(p)->lexeme, "nosync")) {
        Advance(p);
        ExpectStatementTerminator(p);
        return (FcStmt*)FC_NEW(C_, FcGlobalJobsDirective, .h = {SK_GlobalJobsDirective, p->sourceIndex, line}, .mode = GJM_Sync);
    }
    if (Check(p, TT_Identifier) && streq(Peek(p)->lexeme, "globaljobs")) {
        FcGlobalJobsMode mode;
        const char* w;
        char low[32];
        size_t k;
        Advance(p);
        /* GlobalJobsModes.Parse: the word trimmed, in lower case */
        w = Peek(p)->lexeme;
        for (k = 0; w[k] && k < sizeof low - 1; k++) low[k] = (char)(w[k] >= 'A' && w[k] <= 'Z' ? w[k] - 'A' + 'a' : w[k]);
        low[k] = 0;
        if (streq(low, "safepoints")) mode = GJM_Safepoints;
        else if (streq(low, "sleep")) mode = GJM_Sleep;
        else if (streq(low, "sync")) mode = GJM_Sync;
        else Error(p, "'#globaljobs' expects safepoints, sleep or sync", Peek(p));
        Advance(p);
        ExpectStatementTerminator(p);
        return (FcStmt*)FC_NEW(C_, FcGlobalJobsDirective, .h = {SK_GlobalJobsDirective, p->sourceIndex, line}, .mode = mode);
    }
    if (Check(p, TT_Identifier) && streq(Peek(p)->lexeme, "stacktrace")) {
        FcStackTraceMode mode = STM_Lines;
        const char* w;
        char low[32];
        size_t k;
        Advance(p);
        /* StackTraceModes.Parse: the word trimmed, in lower case */
        w = Peek(p)->lexeme;
        for (k = 0; w[k] && k < sizeof low - 1; k++) low[k] = (char)(w[k] >= 'A' && w[k] <= 'Z' ? w[k] - 'A' + 'a' : w[k]);
        low[k] = 0;
        if (streq(low, "off")) mode = STM_Off;
        else if (streq(low, "calls")) mode = STM_Calls;
        else if (streq(low, "lines")) mode = STM_Lines;
        else Error(p, "'#stacktrace' expects off, calls or lines", Peek(p));
        Advance(p);
        ExpectStatementTerminator(p);
        return (FcStmt*)FC_NEW(C_, FcStackTraceDirective, .h = {SK_StackTraceDirective, p->sourceIndex, line}, .mode = mode);
    }
    if (Check(p, TT_Identifier) && streq(Peek(p)->lexeme, "endwait")) {
        FcExpr* limit;
        Advance(p);
        limit = ParseExpression(p);
        ExpectStatementTerminator(p);
        return (FcStmt*)FC_NEW(C_, FcEndWaitDirective, .h = {SK_EndWaitDirective, p->sourceIndex, line}, .value = limit);
    }
    if (Check(p, TT_Identifier) && streq(Peek(p)->lexeme, "timeout")) {
        FcExpr* value;
        Advance(p);
        value = ParseExpression(p);
        ExpectStatementTerminator(p);
        return (FcStmt*)FC_NEW(C_, FcTimeoutDirective, .h = {SK_TimeoutDirective, p->sourceIndex, line}, .value = value);
    }
    Error(p, S(p, "Unknown preprocessor directive '#%s' (known: '#extern \"libName\"', '#noshadow', '#nosync', '#globaljobs safepoints|sleep|sync', '#stacktrace off|calls|lines', '#timeout value', '#endwait value', '#lax', '#strict')",
        Peek(p)->lexeme), Peek(p));
}

static FcStmt* ParseUnsafeStmt(FcParser* p) {
    int line = Peek(p)->line;
    Expect(p, TT_Unsafe, "Expected 'unsafe'");
    return (FcStmt*)FC_NEW(C_, FcUnsafeStmt, .h = {SK_UnsafeStmt, p->sourceIndex, line}, .body = ParseBlock(p));
}

static FcStmt* ParseWithStmt(FcParser* p) {
    int line = Peek(p)->line;
    FcExpr* target;
    const char* tempName;
    FcList* statements;
    Expect(p, TT_With, "Expected 'with'");
    target = ParseExpression(p);
    tempName = S(p, "__with%d__", p->withCounter);
    p->withCounter++;
    LA(p, p->withVarStack, tempName);
    Expect(p, TT_LBrace, "Expected '{' after the with expression");
    statements = L1(p, mkVarDecl(p, line, tempName, NULL, L(p), target, false));
    ((FcVarDeclStmt*)statements->items[0])->isGenerated = true;
    while (!Check(p, TT_RBrace) && !Check(p, TT_Eof)) {
        if (Match(p, TT_Semicolon)) continue;
        if (CatchBlockAhead(p)) { LA(p, statements, ParseImplicitCatchTail(p)); break; }
        if (TryParseWarn(p)) continue;
        LA(p, statements, ParseStatement(p));
    }
    Expect(p, TT_RBrace, "Expected '}' at the end of the with block");
    p->withVarStack->count--;
    return (FcStmt*)mkBlock(p, line, statements);
}

static FcExpr* ParseSwitchCaseValue(FcParser* p) {
    int saved = p->suppressColonPostfixAtDepth;
    FcExpr* e;
    p->suppressColonPostfixAtDepth = p->bracketDepth;
    pPushCleanup(p, CL_SUPPRESS_COLON, saved, false, NULL);
    e = ParseExpression(p);
    pPopCleanup(p);
    p->suppressColonPostfixAtDepth = saved;
    return e;
}

static FcList* ParseSwitchCaseBody(FcParser* p) {
    FcList* body = L(p);
    while (!Check(p, TT_RBrace) && !Check(p, TT_Case) && !Check(p, TT_Eof)) {
        if (Match(p, TT_Semicolon)) continue;
        if (Check(p, TT_Break) && !(PeekAt(p, 1)->type == TT_IntLiteral && !PeekAt(p, 1)->newlineBefore)) {
            Advance(p);
            ExpectStatementTerminator(p);
            break;
        }
        if (TryParseWarn(p)) continue;
        LA(p, body, ParseStatement(p));
    }
    return body;
}

static FcStmt* ParseSwitchStmt(FcParser* p) {
    int line = Peek(p)->line, i;
    FcExpr* subject;
    const char* tempName;
    FcList* caseConditions = L(p);
    FcList* caseBodies = L(p);
    FcList* defaultBody = NULL;
    FcList* equalValues = L(p);
    FcStmt* chain;
    FcVarDeclStmt* subjectDecl;
    FcList* outerStatements;
    Expect(p, TT_Switch, "Expected 'switch'");
    Expect(p, TT_LParen, "Expected '(' after 'switch'");
    subject = ParseExpression(p);
    Expect(p, TT_RParen, "Expected ')' after the switch expression");
    Expect(p, TT_LBrace, "Expected '{' after the switch head");
    tempName = S(p, "__switch%d__", p->switchCounter);
    p->switchCounter++;
    while (!Check(p, TT_RBrace) && !Check(p, TT_Eof)) {
        FcExpr* condition = NULL;
        Expect(p, TT_Case, "Expected 'case' in the switch body");
        if (Match(p, TT_Default)) {
            if (defaultBody) Error(p, "Multiple 'case default' in one switch are not allowed", Previous(p));
            Expect(p, TT_Colon, "Expected ':' after 'case default'");
            defaultBody = ParseSwitchCaseBody(p);
            continue;
        }
        do {
            FcBinaryOp op = BOP_Eq;
            FcExpr* valueExpr;
            FcExpr* test;
            if (Check(p, TT_Lt) || Check(p, TT_LtEq) || Check(p, TT_Gt) || Check(p, TT_GtEq) || Check(p, TT_Eq) || Check(p, TT_NotEq)) {
                FcToken* opTok = Advance(p);
                switch (opTok->type) {
                    case TT_Lt: op = BOP_Lt; break;
                    case TT_LtEq: op = BOP_LtEq; break;
                    case TT_Gt: op = BOP_Gt; break;
                    case TT_GtEq: op = BOP_GtEq; break;
                    case TT_Eq: op = BOP_Eq; break;
                    default: op = BOP_NotEq; break;
                }
            }
            valueExpr = ParseSwitchCaseValue(p);
            if (op == BOP_Eq) LA(p, equalValues, valueExpr);
            test = mkBinary(p, line, op, mkIdent(p, line, tempName), valueExpr);
            ((FcBinaryExpr*)test)->caseTest = op == BOP_Eq || op == BOP_NotEq;
            condition = condition == NULL ? test : mkBinary(p, line, BOP_Or, condition, test);
        } while (Match(p, TT_Comma));
        Expect(p, TT_Colon, "Expected ':' after the case condition");
        LA(p, caseConditions, condition);
        LA(p, caseBodies, ParseSwitchCaseBody(p));
    }
    Expect(p, TT_RBrace, "Expected '}' at the end of the switch");
    chain = defaultBody ? (FcStmt*)mkBlock(p, line, defaultBody) : NULL;
    for (i = caseConditions->count - 1; i >= 0; i--)
        chain = (FcStmt*)FC_NEW(C_, FcIfStmt, .h = {SK_IfStmt, p->sourceIndex, line}, .condition = (FcExpr*)caseConditions->items[i],
            .then = (FcStmt*)mkBlock(p, line, (FcList*)caseBodies->items[i]), .otherwise = chain);
    subjectDecl = (FcVarDeclStmt*)mkVarDecl(p, line, tempName, NULL, L(p), subject, false);
    subjectDecl->isGenerated = true;
    if (!defaultBody) subjectDecl->switchValues = equalValues;
    outerStatements = L1(p, subjectDecl);
    if (chain) LA(p, outerStatements, chain);
    return (FcStmt*)mkBlock(p, line, outerStatements);
}

/* ---- multithreading ---- */
static FcFireTakingCapture* newCapture(FcParser* p, const char* name, FcExpr* source, bool handover) {
    FcFireTakingCapture* c = (FcFireTakingCapture*)fcAlloc(p->ctx, sizeof *c);
    c->varName = name; c->source = source; c->handover = handover;
    if (source->kind == EK_IdentifierExpr) ((FcIdentifierExpr*)source)->captureWord = handover ? 2 : 1;
    return c;
}

/* the dictionary of a body being parsed: name -> handover, in the order of insertion */
static FcCapture* CaptureFind(FcList* uses, const char* name) {
    int i;
    for (i = 0; i < uses->count; i++) if (streq(((FcCapture*)uses->items[i])->name, name)) return (FcCapture*)uses->items[i];
    return NULL;
}
static void CaptureSet(FcParser* p, FcList* uses, const char* name, bool handover) {
    FcCapture* c = CaptureFind(uses, name);
    if (c) { c->handover = handover; return; }
    c = (FcCapture*)fcAlloc(p->ctx, sizeof *c);
    c->name = name; c->handover = handover;
    LA(p, uses, c);
}

static void NoteCaptureUse(FcParser* p, const char* name, bool handover, const FcToken* at) {
    FcList* uses = (FcList*)p->captureUses->items[p->captureUses->count - 1];
    FcCapture* before = CaptureFind(uses, name);
    if (before && before->handover != handover)
        Error(p, S(p, "'%s' is written with 'taking' and with 'handover' in the same block - one way only (a copy or moved)", name), at);
    CaptureSet(p, uses, name, handover);
    CaptureFind(uses, name)->direct = true;
}

/* The words of a body that was read: of the names it does not declare itself (what a word in a lambda inside says about a variable of this body
 * concerns that lambda only), and those written directly at a variable of its own (`own`), which is an error. */
static FcList* PopCaptureUses(FcParser* p, FcBlockStmt* body, FcList* parameters) {
    FcList* uses = (FcList*)p->captureUses->items[p->captureUses->count - 1];
    FcList* result = L(p);
    FcFreeNames free;
    int i;
    p->captureUses->count--;
    if (uses->count == 0) return result;
    fcFreeInit(&free, p->ctx, false);
    fcFreeDeclareParams(&free, parameters);
    fcFreeBody(&free, body);
    for (i = 0; i < uses->count; i++) {
        FcCapture* c = (FcCapture*)uses->items[i];
        int words = FC_VALI(fcDictGet(free.words, c->name));
        if (words == 0 ? !c->direct : (words & 6) == 0) continue;
        if (words == 0) c->own = true;
        else c->handover = (words & 2) == 0;
        LA(p, result, c);
        if (words != 0 && p->captureUses->count > 0) {
            FcList* outer = (FcList*)p->captureUses->items[p->captureUses->count - 1];
            if (!CaptureFind(outer, c->name)) CaptureSet(p, outer, c->name, c->handover);
        }
    }
    return result;
}

static bool IsUntilClause(FcParser* p) {
    FcTokenType t = PeekAt(p, 1)->type;
    return Check(p, TT_Identifier) && streq(Peek(p)->lexeme, "until") && !Peek(p)->newlineBefore
        && (t == TT_Identifier || t == TT_This || t == TT_IntLiteral || t == TT_FloatLiteral || t == TT_New || t == TT_LParen);
}

static FcList* ParseUntilLimits(FcParser* p) {
    FcToken* untilTok = Advance(p);
    FcList* limits = L(p);
    do {
        FcExpr* limit = ParseConditional(p);
        LA(p, limits, mkCall(p, untilTok->line, mkMember(p, untilTok->line, mkIdent(p, untilTok->line, "__Cancel"), "Limit"), L1(p, limit), NULL, NULL));
    } while (!p->untilSingle && Match(p, TT_Comma));
    return limits;
}

static bool IsOnClause(FcParser* p) {
    return Check(p, TT_On) && (PeekAt(p, 1)->type == TT_Identifier || PeekAt(p, 1)->type == TT_This);
}

static void ParseFireTakingWithClauses(FcParser* p, FcList** takingOut, FcList** withOut);

static FcExpr* ParseOnBlockWith(FcParser* p, const char* what, FcList** argsOut, int* withCount) {
    FcToken* onTok = Advance(p);
    FcExpr* target = ParseUnary(p);
    const char* name;
    FcList* captures;
    FcList* onWith;
    FcBlockStmt* body;
    FcList* parameters;
    FcList* args;
    int i, k;
    if (target->kind == EK_IdentifierExpr) name = ((FcIdentifierExpr*)target)->name;
    else if (target->kind == EK_MemberExpr) name = ((FcMemberExpr*)target)->name;
    else if (target->kind == EK_ThisExpr) Error(p, S(p, "'%s on this' - name the object ('%s on window')", what, what), onTok);
    else Error(p, S(p, "'%s on' expects the object a block runs on ('%s on window { ... }')", what, what), onTok);
    ParseFireTakingWithClauses(p, &captures, &onWith);
    if (onWith->count > 0 && !streq(what, "fire")) Error(p, S(p, "'with' does not exist for '%s on'", what), Peek(p));
    if (p->clauseUntil) Error(p, S(p, "'until' does not exist for '%s on' (the block runs in the main program)", what), Peek(p));
    for (i = 0; i < captures->count; i++) if (((FcFireTakingCapture*)captures->items[i])->handover)
        Error(p, S(p, "'handover' does not exist for '%s on' (the block gets copies: use 'taking')", what), Peek(p));
    body = ParseBlock(p);
    parameters = L1(p, newParam(p, name, NULL, L(p), NULL, false));
    for (i = 0; i < captures->count; i++) {
        FcFireTakingCapture* c = (FcFireTakingCapture*)captures->items[i];
        if (!streq(c->varName, name)) LA(p, parameters, newParam(p, c->varName, NULL, L(p), NULL, false));
    }
    args = L1(p, target);
    for (i = 0; i < captures->count; i++) {
        FcFireTakingCapture* c = (FcFireTakingCapture*)captures->items[i];
        if (!streq(c->varName, name)) LA(p, args, c->source);
    }
    for (i = 0; i < onWith->count; i++) {
        FcFireWith* w = (FcFireWith*)onWith->items[i];
        bool twice = streq(w->varName, name);
        for (k = 0; k < captures->count; k++) if (streq(((FcFireTakingCapture*)captures->items[k])->varName, w->varName)) twice = true;
        if (twice) Error(p, S(p, "'%s' is named twice in this '%s on'", w->varName, what), Peek(p));
        LA(p, parameters, newParam(p, w->varName, NULL, L(p), NULL, false));
        LA(p, args, w->source);
    }
    *argsOut = args;
    *withCount = onWith->count;
    return mkLambda(p, onTok->line, parameters, NULL, body, false);
}

static FcStmt* ParseFireOn(FcParser* p, int line) {
    FcList* args;
    int withCount;
    FcExpr* lambda = ParseOnBlockWith(p, "fire", &args, &withCount);
    return (FcStmt*)FC_NEW(C_, FcPostGlobalStmt, .h = {SK_PostGlobalStmt, p->sourceIndex, line}, .lambda = lambda, .args = args, .onTarget = true, .withCount = withCount);
}

static FcStmt* ParseFireGlobal(FcParser* p, int line) {
    FcList* captures;
    FcList* globalWith;
    FcBlockStmt* body;
    FcList* parameters = L(p);
    FcList* args = L(p);
    int i;
    Advance(p);
    ParseFireTakingWithClauses(p, &captures, &globalWith);
    if (globalWith->count > 0) Error(p, "'with' does not exist for 'fire global'", Peek(p));
    if (p->clauseUntil) Error(p, "'until' does not exist for 'fire global' (a job of the main program)", Peek(p));
    for (i = 0; i < captures->count; i++) if (((FcFireTakingCapture*)captures->items[i])->handover)
        Error(p, "'handover' does not exist for 'fire global' (a job gets copies: use 'taking')", Peek(p));
    body = ParseBlock(p);
    for (i = 0; i < captures->count; i++) {
        FcFireTakingCapture* c = (FcFireTakingCapture*)captures->items[i];
        LA(p, parameters, newParam(p, c->varName, NULL, L(p), NULL, false));
        LA(p, args, c->source);
    }
    return (FcStmt*)FC_NEW(C_, FcPostGlobalStmt, .h = {SK_PostGlobalStmt, p->sourceIndex, line}, .lambda = mkLambda(p, line, parameters, NULL, body, false), .args = args);
}

static void ParseFireTakingWithClauses(FcParser* p, FcList** takingOut, FcList** withOut) {
    FcList* takingCaptures = L(p);
    FcList* withVars = L(p);
    FcList* ordered = L(p);
    int i, k;
    p->clauseUntil = NULL;
    while (Check(p, TT_Taking) || Check(p, TT_Handover) || Check(p, TT_With) || IsUntilClause(p)) {
        if (IsUntilClause(p)) {
            if (p->clauseUntil) Error(p, "'until' twice", Peek(p));
            p->clauseUntil = ParseUntilLimits(p);
            continue;
        }
        if (Check(p, TT_Handover)) {
            FcToken* nameTok;
            Advance(p);
            nameTok = Expect(p, TT_Identifier, "Expected an identifier after 'handover'");
            LA(p, takingCaptures, newCapture(p, nameTok->lexeme, mkIdent(p, nameTok->line, nameTok->lexeme), true));
        } else if (Check(p, TT_Taking)) {
            FcToken* nameTok;
            Advance(p);
            nameTok = Expect(p, TT_Identifier, "Expected an identifier after 'taking'");
            LA(p, takingCaptures, newCapture(p, nameTok->lexeme, mkIdent(p, nameTok->line, nameTok->lexeme), false));
        } else {
            Advance(p);
            do {
                FcToken* nameTok = Expect(p, TT_Identifier, "Expected an identifier after 'with'");
                FcFireWith* w;
                for (k = 0; k < withVars->count; k++)
                    if (streq(((FcFireWith*)withVars->items[k])->varName, nameTok->lexeme)) Error(p, S(p, "'%s' is named twice after 'with'", nameTok->lexeme), nameTok);
                w = (FcFireWith*)fcAlloc(p->ctx, sizeof *w);
                w->varName = nameTok->lexeme;
                w->source = mkIdent(p, nameTok->line, nameTok->lexeme);
                LA(p, withVars, w);
            } while (Match(p, TT_Comma));
        }
    }
    for (i = 0; i < takingCaptures->count; i++) if (!((FcFireTakingCapture*)takingCaptures->items[i])->handover) LA(p, ordered, takingCaptures->items[i]);
    for (i = 0; i < takingCaptures->count; i++) if (((FcFireTakingCapture*)takingCaptures->items[i])->handover) LA(p, ordered, takingCaptures->items[i]);
    *takingOut = ordered;
    *withOut = withVars;
}

static FcStmt* WithHandoverReset(FcParser* p, FcFireStmt* fire) {
    FcList* statements;
    bool any = false;
    int i;
    for (i = 0; i < fire->takingCaptures->count; i++) {
        FcFireTakingCapture* c = (FcFireTakingCapture*)fire->takingCaptures->items[i];
        if (c->handover && c->source->kind == EK_IdentifierExpr) any = true;
    }
    if (!any) return (FcStmt*)fire;
    statements = L1(p, fire);
    for (i = 0; i < fire->takingCaptures->count; i++) {
        FcFireTakingCapture* c = (FcFireTakingCapture*)fire->takingCaptures->items[i];
        if (c->handover && c->source->kind == EK_IdentifierExpr)
            LA(p, statements, mkExprStmt(p, fire->h.line, mkAssign(p, fire->h.line, mkIdent(p, fire->h.line, c->varName), mkUndefined(p, fire->h.line))));
    }
    return (FcStmt*)mkBlock(p, fire->h.line, statements);
}

static FcStmt* ParseFireCallForm(FcParser* p, int line, bool dedicated);

static FcStmt* ParseFireStmt(FcParser* p) {
    int line = Peek(p)->line, i, k;
    bool dedicated;
    FcList* takingCaptures;
    FcList* withVars;
    FcList* until;
    FcBlockStmt* body;
    FcList* uses;
    Expect(p, TT_Fire, "Expected 'fire'");
    {
        FcTokenType t1 = PeekAt(p, 1)->type;
        dedicated = Check(p, TT_Identifier) && streq(Peek(p)->lexeme, "dedicated")
            && (t1 == TT_LBrace || t1 == TT_Taking || t1 == TT_Handover || t1 == TT_With || (t1 == TT_Identifier && PeekAt(p, 2)->type == TT_LParen));
    }
    if (dedicated) Advance(p);
    if (Check(p, TT_Identifier) && PeekAt(p, 1)->type == TT_LParen) return ParseFireCallForm(p, line, dedicated);
    if (!dedicated && IsOnClause(p)) return ParseFireOn(p, line);
    if (Check(p, TT_Identifier) && streq(Peek(p)->lexeme, "global")
        && (PeekAt(p, 1)->type == TT_LBrace || PeekAt(p, 1)->type == TT_Taking || PeekAt(p, 1)->type == TT_Handover))
        return ParseFireGlobal(p, line);
    ParseFireTakingWithClauses(p, &takingCaptures, &withVars);
    until = p->clauseUntil;
    LA(p, p->captureUses, L(p));
    pPushCleanup(p, CL_CAPTURE_USES, 0, false, NULL);
    body = ParseBlock(p);
    pPopCleanup(p);
    uses = PopCaptureUses(p, body, NULL);
    for (i = 0; i < uses->count; i++) {
        FcCapture* u = (FcCapture*)uses->items[i];
        int named = -1, firstMoved = -1;
        bool inWith = false;
        FcFireTakingCapture* capture;
        if (u->own) Error(p, S(p, "'%s %s' in a thread names a variable of the code around it - this '%s' is declared in the block", u->handover ? "handover" : "taking", u->name, u->name), Peek(p));
        for (k = 0; k < takingCaptures->count && named < 0; k++) if (streq(((FcFireTakingCapture*)takingCaptures->items[k])->varName, u->name)) named = k;
        if (named >= 0) {
            bool h = ((FcFireTakingCapture*)takingCaptures->items[named])->handover;
            if (h != u->handover)
                Error(p, S(p, "'%s' is captured with '%s' and written with '%s' in the block", u->name, h ? "handover" : "taking", u->handover ? "handover" : "taking"), Peek(p));
            continue;
        }
        for (k = 0; k < withVars->count; k++) if (streq(((FcFireWith*)withVars->items[k])->varName, u->name)) inWith = true;
        if (inWith) continue;
        capture = newCapture(p, u->name, mkIdent(p, line, u->name), u->handover);
        if (u->handover) LA(p, takingCaptures, capture);
        else {
            for (k = 0; k < takingCaptures->count && firstMoved < 0; k++) if (((FcFireTakingCapture*)takingCaptures->items[k])->handover) firstMoved = k;
            if (firstMoved < 0) LA(p, takingCaptures, capture); else fcListInsert(p->ctx, takingCaptures, firstMoved, capture);
        }
    }
    return WithHandoverReset(p, FC_NEW(C_, FcFireStmt, .h = {SK_FireStmt, p->sourceIndex, line}, .takingCaptures = takingCaptures, .with = withVars, .body = body,
        .dedicated = dedicated, .until = until));
}

static FcStmt* ParseSyncGlobalBlock(FcParser* p) {
    int line = Peek(p)->line;
    FcBlockStmt* body;
    FcBlockStmt* exitBlock;
    FcList* statements;
    Expect(p, TT_Sync, "Expected 'sync'");
    Advance(p);
    body = ParseBlock(p);
    exitBlock = mkBlock(p, line, L1(p, FC_NEW(C_, FcSectionExitStmt, .h = {SK_SectionExitStmt, p->sourceIndex, line})));
    statements = L1(p, FC_NEW(C_, FcSectionEnterStmt, .h = {SK_SectionEnterStmt, p->sourceIndex, line}));
    LA(p, statements, FC_NEW(C_, FcTryStmt, .h = {SK_TryStmt, p->sourceIndex, line}, .tryBlock = body, .catches = L(p), .finallyBlock = exitBlock, .isSyncSection = true));
    return (FcStmt*)mkBlock(p, line, statements);
}

static FcStmt* ParseFireCallForm(FcParser* p, int line, bool dedicated) {
    const char* methodName = Advance(p)->lexeme;
    FcList* callArgs = L(p);
    FcList* explicitTaking;
    FcList* withVars;
    FcList* callUntil;
    FcList* allCaptures;
    FcList* argRefs = L(p);
    FcList* handedOver = L(p);
    FcExpr* callExpr;
    FcBlockStmt* body;
    int i;
    Expect(p, TT_LParen, S(p, "Expected '(' after '%s'", methodName));
    if (!Check(p, TT_RParen)) {
        do { LA(p, callArgs, ParseExpression(p)); } while (Match(p, TT_Comma));
    }
    Expect(p, TT_RParen, S(p, "Expected ')' after 'fire %s(...)'", methodName));
    ParseFireTakingWithClauses(p, &explicitTaking, &withVars);
    callUntil = p->clauseUntil;
    ExpectStatementTerminator(p);
    allCaptures = L1(p, newCapture(p, "__fire_this__", (FcExpr*)FC_NEW(C_, FcThisExpr, .h = {EK_ThisExpr, line}), false));
    for (i = 0; i < callArgs->count; i++) {
        const char* argCaptureName = S(p, "__fire_arg%d__", i);
        FcExpr* a = (FcExpr*)callArgs->items[i];
        if (a->kind == EK_NewExpr) LA(p, handedOver, newCapture(p, argCaptureName, a, true));
        else LA(p, allCaptures, newCapture(p, argCaptureName, a, false));
        LA(p, argRefs, mkIdent(p, line, argCaptureName));
    }
    for (i = 0; i < explicitTaking->count; i++) if (!((FcFireTakingCapture*)explicitTaking->items[i])->handover) LA(p, allCaptures, explicitTaking->items[i]);
    for (i = 0; i < handedOver->count; i++) LA(p, allCaptures, handedOver->items[i]);
    for (i = 0; i < explicitTaking->count; i++) if (((FcFireTakingCapture*)explicitTaking->items[i])->handover) LA(p, allCaptures, explicitTaking->items[i]);
    callExpr = mkCall(p, line, mkMember(p, line, mkIdent(p, line, "__fire_this__"), methodName), argRefs, NULL, NULL);
    body = mkBlock(p, line, L1(p, mkExprStmt(p, line, callExpr)));
    return WithHandoverReset(p, FC_NEW(C_, FcFireStmt, .h = {SK_FireStmt, p->sourceIndex, line}, .takingCaptures = allCaptures, .with = withVars, .body = body,
        .dedicated = dedicated, .until = callUntil));
}

static bool IsAwaitStart(FcParser* p) {
    FcTokenType t = PeekAt(p, 1)->type;
    return Check(p, TT_Identifier) && streq(Peek(p)->lexeme, "await") && !PeekAt(p, 1)->newlineBefore
        && (t == TT_Identifier || t == TT_This || t == TT_LBracket || t == TT_Taking || t == TT_Handover || t == TT_LBrace || t == TT_New || t == TT_On);
}

static FcExpr* ParseAwaitAll(FcParser* p, FcToken* awaitTok);
static FcExpr* ParseAwaited(FcParser* p, FcToken* awaitTok);

static FcExpr* ParseAwait(FcParser* p) {
    FcToken* awaitTok = Advance(p);
    if (Check(p, TT_LBracket)) return ParseAwaitAll(p, awaitTok);
    return ParseAwaited(p, awaitTok);
}

static FcExpr* ParseAwaitAll(FcParser* p, FcToken* awaitTok) {
    int line = awaitTok->line;
    FcList* lambdas = L(p);
    FcExpr* all;
    Expect(p, TT_LBracket, "Expected '['");
    if (!Check(p, TT_RBracket)) {
        do {
            bool savedSingle;
            FcExpr* call;
            int at;
            FcExpr* res;
            FcExpr* fails;
            FcBlockStmt* tryBlock;
            FcBlockStmt* catchBody;
            FcCatchClause* cc;
            FcTypeRef* exceptionType;
            FcBlockStmt* body;
            FcList* parameters;
            FcLambdaExpr* lambda;
            if (Check(p, TT_RBracket)) break;
            savedSingle = p->untilSingle;
            p->untilSingle = true;
            pPushCleanup(p, CL_UNTIL_SINGLE, 0, savedSingle, NULL);
            call = ParseAwaited(p, Peek(p));
            pPopCleanup(p);
            p->untilSingle = savedSingle;
            at = call->line;
            res = (FcExpr*)FC_NEW(C_, FcIndexExpr, .h = {EK_IndexExpr, at}, .target = mkIdent(p, at, "__res"), .index = mkIdent(p, at, "__i"));
            fails = (FcExpr*)FC_NEW(C_, FcIndexExpr, .h = {EK_IndexExpr, at}, .target = mkIdent(p, at, "__fails"), .index = mkIdent(p, at, "__i"));
            tryBlock = mkBlock(p, at, L1(p, mkExprStmt(p, at, mkAssign(p, at, res, call))));
            catchBody = mkBlock(p, at, L1(p, mkExprStmt(p, at, mkAssign(p, at, fails, mkUnary(p, at, UOP_Take, mkIdent(p, at, "__e"))))));   /* (the exception belongs to its handler: `take` hands it to the array, which keeps it for `throw fails[i]`) */
            exceptionType = newTypeRef(p, "Exception", FC_NULL_INT, 0);
            cc = (FcCatchClause*)fcAlloc(p->ctx, sizeof *cc);
            cc->source = p->sourceIndex; cc->line = at; cc->typeRef = exceptionType; cc->varName = "__e"; cc->body = catchBody;
            body = mkBlock(p, at, L1(p, FC_NEW(C_, FcTryStmt, .h = {SK_TryStmt, p->sourceIndex, at}, .tryBlock = tryBlock, .catches = L1(p, cc))));
            parameters = L1(p, newParam(p, "__res", newTypeRef(p, "any", FC_NULL_INT, 0), L(p), NULL, false));
            LA(p, parameters, newParam(p, "__fails", newTypeRef(p, "any", FC_NULL_INT, 0), L(p), NULL, false));
            LA(p, parameters, newParam(p, "__i", newTypeRef(p, "int", FC_NULL_INT, 0), L(p), NULL, false));
            lambda = (FcLambdaExpr*)mkLambda(p, at, parameters, NULL, body, true);
            lambda->lendCaptures = true;
            LA(p, lambdas, lambda);
        } while (Match(p, TT_Comma));
    }
    Expect(p, TT_RBracket, "Expected ']' after the calls of 'await [ ... ]'");
    all = mkCall(p, line, mkMember(p, line, mkIdent(p, line, "__Await"), "All"), L1(p, FC_NEW(C_, FcArrayLiteralExpr, .h = {EK_ArrayLiteralExpr, line}, .elements = lambdas)), NULL, NULL);
    if (IsUntilClause(p)) {
        FcList* limits = ParseUntilLimits(p);
        return (FcExpr*)FC_NEW(C_, FcUntilExpr, .h = {EK_UntilExpr, line}, .inner = all, .limits = limits);
    }
    return all;
}

static FcExpr* ParseAwaitedPlain(FcParser* p, FcToken* awaitTok);

static FcExpr* ParseAwaited(FcParser* p, FcToken* awaitTok) {
    FcTokenType t1 = PeekAt(p, 1)->type;
    if (Check(p, TT_Identifier) && streq(Peek(p)->lexeme, "dedicated")
        && (t1 == TT_Identifier || t1 == TT_This || t1 == TT_Taking || t1 == TT_Handover || t1 == TT_LBrace || t1 == TT_New)) {
        FcExpr* e;
        Advance(p);
        e = ParseAwaitedPlain(p, awaitTok);
        if (e->kind == EK_CallExpr) {
            FcCallExpr* dc = (FcCallExpr*)fcNodeDup(p->ctx, e, sizeof(FcCallExpr));
            dc->dedicated = true;
            return (FcExpr*)dc;
        }
        if (e->kind == EK_UntilExpr && ((FcUntilExpr*)e)->inner->kind == EK_CallExpr) {
            FcUntilExpr* du = (FcUntilExpr*)fcNodeDup(p->ctx, e, sizeof(FcUntilExpr));
            FcCallExpr* uc = (FcCallExpr*)fcNodeDup(p->ctx, du->inner, sizeof(FcCallExpr));
            uc->dedicated = true;
            du->inner = (FcExpr*)uc;
            return (FcExpr*)du;
        }
        Error(p, "'await dedicated' expects a call or a block", Peek(p));
    }
    return ParseAwaitedPlain(p, awaitTok);
}

static FcExpr* ApplyAwaitModes(FcParser* p, FcCallExpr* call, FcList* modeNames, FcList* modeOps, int line, FcToken* awaitTok);

static FcExpr* ParseAwaitedPlain(FcParser* p, FcToken* awaitTok) {
    int line = awaitTok->line, i;
    FcExpr* awaited;
    FcList* modeNames = L(p);
    FcList* modeOps = L(p);
    FcList* callUntilLimits = NULL;
    if (IsOnClause(p)) {
        FcList* onArgs;
        int withCount;
        FcExpr* onLambda = ParseOnBlockWith(p, "await", &onArgs, &withCount);
        return (FcExpr*)FC_NEW(C_, FcAwaitOnExpr, .h = {EK_AwaitOnExpr, line}, .lambda = onLambda, .args = onArgs);
    }
    if (Check(p, TT_Taking) || Check(p, TT_Handover) || Check(p, TT_LBrace)) {
        FcList* captures;
        FcList* awaitWith;
        FcList* blockUntil;
        FcBlockStmt* body;
        FcList* parameters = L(p);
        FcList* args = L(p);
        FcExpr* block;
        ParseFireTakingWithClauses(p, &captures, &awaitWith);
        if (awaitWith->count > 0) Error(p, "'with' does not exist for 'await' (an actor's method is awaited by calling it: 'await actor.Method()')", Peek(p));
        blockUntil = p->clauseUntil;
        body = ParseBlock(p);
        for (i = 0; i < captures->count; i++) {
            FcFireTakingCapture* c = (FcFireTakingCapture*)captures->items[i];
            LA(p, parameters, newParam(p, c->varName, newTypeRef(p, "any", FC_NULL_INT, 0), L(p), NULL, false));
            LA(p, args, mkUnary(p, line, c->handover ? UOP_Take : UOP_DeepCopy, c->source));
        }
        block = mkCall(p, line, mkLambda(p, line, parameters, NULL, body, false), args, NULL, NULL);
        return blockUntil ? (FcExpr*)FC_NEW(C_, FcUntilExpr, .h = {EK_UntilExpr, line}, .inner = block, .limits = blockUntil) : block;
    }
    awaited = ParseUnary(p);
    if (awaited->kind != EK_CallExpr)
        ParseError(p, "'await' expects a call ('await Count(list)') or a block ('await taking x { return ... }')", awaitTok->line, awaitTok->column);
    while (Check(p, TT_Taking) || Check(p, TT_Handover) || IsUntilClause(p)) {
        bool handover;
        FcToken* nameTok;
        int at = -1;
        if (IsUntilClause(p)) {
            if (callUntilLimits) Error(p, "'until' twice", Peek(p));
            callUntilLimits = ParseUntilLimits(p);
            continue;
        }
        handover = Advance(p)->type == TT_Handover;
        nameTok = Expect(p, TT_Identifier, handover ? "Expected an identifier after 'handover'" : "Expected an identifier after 'taking'");
        for (i = 0; i < modeNames->count; i++) if (streq((const char*)modeNames->items[i], nameTok->lexeme)) at = i;
        if (at < 0) { LA(p, modeNames, nameTok->lexeme); LA(p, modeOps, (void*)(intptr_t)(handover ? UOP_Take : UOP_DeepCopy)); }
        else modeOps->items[at] = (void*)(intptr_t)(handover ? UOP_Take : UOP_DeepCopy);
    }
    if (callUntilLimits) {
        FcExpr* limited = ApplyAwaitModes(p, (FcCallExpr*)awaited, modeNames, modeOps, line, awaitTok);
        return (FcExpr*)FC_NEW(C_, FcUntilExpr, .h = {EK_UntilExpr, line}, .inner = limited, .limits = callUntilLimits);
    }
    return ApplyAwaitModes(p, (FcCallExpr*)awaited, modeNames, modeOps, line, awaitTok);
}

static FcExpr* AwaitApply(FcParser* p, FcExpr* e, FcList* modeNames, FcList* modeOps, FcList* used) {
    int i;
    if (e->kind != EK_IdentifierExpr) return e;
    for (i = 0; i < modeNames->count; i++)
        if (streq((const char*)modeNames->items[i], ((FcIdentifierExpr*)e)->name)) {
            if (fcListHasStr(used, ((FcIdentifierExpr*)e)->name)) return e;
            LA(p, used, ((FcIdentifierExpr*)e)->name);
            return mkUnary(p, e->line, (FcUnaryOp)(intptr_t)modeOps->items[i], e);
        }
    return e;
}

static FcExpr* ApplyAwaitModes(FcParser* p, FcCallExpr* call, FcList* modeNames, FcList* modeOps, int line, FcToken* awaitTok) {
    FcList* used;
    FcExpr* callee;
    FcCallExpr* result;
    FcList* args;
    int i;
    if (call->callee->kind == EK_MemberExpr || call->callee->kind == EK_IdentifierExpr) {   /* (`await Load(x)` in an actor: a message to itself, as `await this.Load(x)`) */
        call = (FcCallExpr*)fcNodeDup(p->ctx, call, sizeof *call);
        call->awaited = true;
    }
    if (modeNames->count == 0) return (FcExpr*)call;
    used = L(p);
    callee = call->callee;
    if (callee->kind == EK_MemberExpr) {
        FcMemberExpr* m = (FcMemberExpr*)fcNodeDup(p->ctx, callee, sizeof(FcMemberExpr));
        m->target = AwaitApply(p, m->target, modeNames, modeOps, used);
        callee = (FcExpr*)m;
    }
    args = L(p);
    for (i = 0; i < call->args->count; i++) LA(p, args, AwaitApply(p, (FcExpr*)call->args->items[i], modeNames, modeOps, used));
    result = (FcCallExpr*)fcNodeDup(p->ctx, call, sizeof *call);
    result->callee = callee;
    result->args = args;
    for (i = 0; i < modeNames->count; i++)
        if (!fcListHasStr(used, (const char*)modeNames->items[i]))
            ParseError(p, S(p, "'%s' is not an argument of the awaited call", (const char*)modeNames->items[i]), line, awaitTok->column);
    return (FcExpr*)result;
}

static FcStmt* ParseTerminateStmt(FcParser* p) {
    int line = Peek(p)->line;
    FcExpr* value = NULL;
    Expect(p, TT_Terminate, "Expected 'terminate'");
    Expect(p, TT_LParen, "Expected '(' after 'terminate'");
    if (!Check(p, TT_RParen)) value = ParseExpression(p);
    Expect(p, TT_RParen, "Expected ')' after the terminate argument");
    ExpectStatementTerminator(p);
    return (FcStmt*)FC_NEW(C_, FcTerminateStmt, .h = {SK_TerminateStmt, p->sourceIndex, line}, .value = value);
}

static FcStmt* ParseProcessStmt(FcParser* p) {
    int line = Peek(p)->line;
    FcExpr* target;
    Expect(p, TT_Process, "Expected 'process'");
    target = ParsePostfix(p);
    ExpectStatementTerminator(p);
    return (FcStmt*)FC_NEW(C_, FcProcessStmt, .h = {SK_ProcessStmt, p->sourceIndex, line}, .target = target);
}

static FcStmt* ParseGlobalHandlerDecl(FcParser* p) {
    int line = Peek(p)->line;
    FcTypeRef* typeRef = NULL;
    const char* varName = NULL;
    Expect(p, TT_Catch, "Expected 'catch'");
    if (Match(p, TT_Terminate)) {
        const char* paramName = NULL;
        Expect(p, TT_LParen, "Expected '(' after 'catch terminate'");
        if (!Check(p, TT_RParen)) paramName = Expect(p, TT_Identifier, "Expected a parameter name in 'catch terminate(...)'")->lexeme;
        Expect(p, TT_RParen, "Expected ')' after 'catch terminate(...)'");
        return (FcStmt*)FC_NEW(C_, FcCatchTerminateDecl, .h = {SK_CatchTerminateDecl, p->sourceIndex, line}, .varName = paramName, .body = ParseBlock(p));
    }
    Expect(p, TT_Identifier, "Expected 'threads' or 'terminate' after 'catch'");
    Expect(p, TT_LParen, "Expected '(' after 'catch threads'");
    if (!Check(p, TT_RParen)) {
        /* (the type as in `catch (T e)`: a name, also qualified - `Net.TimeoutException e` (no type arguments, as there); without a type, `catch threads(e)`
         * is untyped and catches every exception - `e` is an Exception, SPEC 7.3) */
        const char* typeName = ParseDottedName(p, "a type name in 'catch threads(...)'");
        if (Check(p, TT_RParen) && strchr(typeName, '.') == NULL) varName = typeName;
        else {
            typeRef = newTypeRef(p, typeName, FC_NULL_INT, 0);
            typeRef->namespaces = CurrentNamespaces(p);
            varName = Expect(p, TT_Identifier, "Expected a parameter name in 'catch threads(...)'")->lexeme;
        }
    }
    Expect(p, TT_RParen, "Expected ')' after 'catch threads(...)'");
    return (FcStmt*)FC_NEW(C_, FcCatchThreadsDecl, .h = {SK_CatchThreadsDecl, p->sourceIndex, line}, .typeRef = typeRef, .varName = varName, .body = ParseBlock(p));
}

/* ---- classes ---- */
static FcStmt* ParseClassOrActorDecl(FcParser* p, bool isActor, bool isFrozen);
static FcStmt* ParseClassDecl(FcParser* p) { return ParseClassOrActorDecl(p, false, false); }
static FcStmt* ParseActorDecl(FcParser* p) { return ParseClassOrActorDecl(p, true, false); }
static FcStmt* ParseFrozenDecl(FcParser* p) { return ParseClassOrActorDecl(p, false, true); }
/* `frozen Name {`, `frozen Name : Base {`, `frozen Name<T> ... {` (`record`: the word until 1.1.2027) */
static bool IsTypeWordStart(FcParser* p, const char* word) {
    FcTokenType t2 = PeekAt(p, 2)->type;
    return Check(p, TT_Identifier) && streq(Peek(p)->lexeme, word) && PeekAt(p, 1)->type == TT_Identifier && (t2 == TT_LBrace || t2 == TT_Colon || t2 == TT_Lt);
}
static bool IsFrozenStart(FcParser* p) { return IsTypeWordStart(p, "frozen") && !FrozenAhead(p, 0); }

static FcStmt* ParseClassExtensionDecl(FcParser* p, int line);

/* the base list of a class or an interface: `: Name<Args>, Other` */
static FcTypeRef* BaseRef(FcParser* p, const char* baseName, const char* name, FcList* namespaces, FcList* baseTypeArgs) {
    FcTypeRef* t = newTypeRef(p, baseName, FC_NULL_INT, 0);
    t->namespaces = streq(baseName, name) && namespaces->own ? fcListCopy(p->ctx, namespaces) : namespaces;
    t->typeArgCount = baseTypeArgs ? baseTypeArgs->count : 0;
    t->typeArgs = baseTypeArgs;
    return t;
}

/* a specialization `Add<int>(...)` without a modifier has the access of its generic method `Add` (when the class has one) */
static void SpecializationAccess(FcList* members) {
    int i, k;
    for (i = 0; i < members->count; i++) {
        FcMethodDecl* sp = (FcMethodDecl*)members->items[i];
        const char* lt;
        if (sp->h.kind != SK_MethodDecl || !sp->specialization || sp->accessExplicit || (lt = strchr(sp->name, '<')) == NULL) continue;
        for (k = 0; k < members->count; k++) {
            FcMethodDecl* g = (FcMethodDecl*)members->items[k];
            if (g->h.kind == SK_MethodDecl && !g->specialization && strlen(g->name) == (size_t)(lt - sp->name) && strncmp(g->name, sp->name, (size_t)(lt - sp->name)) == 0) {
                sp->access = g->access;
                break;
            }
        }
    }
}

static FcStmt* ParseClassOrActorDecl(FcParser* p, bool isActor, bool isFrozen) {
    int open, begun = p->begun;
    bool unclosed = false;
    int line = Peek(p)->line;
    const char* name;
    FcList* typeParamNames;
    FcList* namespaces;
    FcList* baseRefs = L(p);
    FcList* typeParams;
    FcList* members = L(p);
    const char* savedClassName;
    bool savedClassIsGeneric;
    if (isActor) Expect(p, TT_Actor, "Expected 'actor'");
    else if (isFrozen) Advance(p);
    else Expect(p, TT_Class, "Expected 'class'");
    if (!isFrozen && Check(p, TT_Extends)) return ParseClassExtensionDecl(p, line);
    name = Expect(p, TT_Identifier, "Expected a class name")->lexeme;
    typeParamNames = ParseOptionalTypeParamNames(p);
    namespaces = CurrentNamespaces(p);
    if (Match(p, TT_Colon)) {
        do {
            const char* baseName = ParseDottedName(p, "base class/interface names");
            FcList* baseTypeArgs = Check(p, TT_Lt) ? ParseTypeArgRefs(p) : NULL;
            LA(p, baseRefs, BaseRef(p, baseName, name, namespaces, baseTypeArgs));
        } while (Match(p, TT_Comma));
    }
    typeParams = ParseWhereClauses(p, typeParamNames, line);
    Expect(p, TT_LBrace, "Expected '{' after the class head");
    open = p->pos - 1;
    savedClassName = p->currentClassName;
    savedClassIsGeneric = p->currentClassIsGeneric;
    p->currentClassName = QualifyDeclName(p, name);
    p->currentClassIsGeneric = typeParamNames->count > 0;
    p->ownerTypeParams = typeParamNames;
    pPushCleanup(p, CL_CLASS_NAME, 0, savedClassIsGeneric, savedClassName);
    while (!Check(p, TT_RBrace) && !Check(p, TT_Eof)) {
        FcList* m;
        int i;
        if (TryParseWarn(p)) continue;
        if (BraceMissing(p, open, begun, "Expected '}' at the end of the class")) { unclosed = true; break; }
        m = ParseMemberRecovering(p);
        for (i = 0; i < m->count; i++) LA(p, members, m->items[i]);
    }
    pPopCleanup(p);
    p->currentClassName = savedClassName;
    p->currentClassIsGeneric = savedClassIsGeneric;
    p->ownerTypeParams = NULL;
    if (!unclosed) ExpectClosing(p, open, begun, "Expected '}' at the end of the class");
    SpecializationAccess(members);
    return (FcStmt*)FC_NEW(C_, FcClassDecl, .h = {SK_ClassDecl, p->sourceIndex, line}, .name = QualifyDeclName(p, name), .baseRefs = baseRefs, .members = members,
        .typeParams = typeParams, .isActor = isActor, .isFrozen = isFrozen);
}

static void SkipOptionalNestedTypeArgs(FcParser* p) {
    if (!Match(p, TT_Lt)) return;
    do {
        ParseTypeAnnotationName(p);
        SkipOptionalNestedTypeArgs(p);
    } while (Match(p, TT_Comma));
    Expect(p, TT_Gt, "Expected '>' after the nested type argument list");
}

static FcList* ParseOptionalTypeParamNames(FcParser* p) { return ParseTypeParamNamesVariance(p, NULL); }
/* variances (an interface, TYPING 3.2): per name 0, 1 (`out T`) or 2 (`in T`) as a pointer-sized number; NULL - a class or a method, which declares none */
static FcList* ParseTypeParamNamesVariance(FcParser* p, FcList* variances) {
    FcList* names = L(p);
    if (!Match(p, TT_Lt)) return names;
    do {
        int variance = 0;
        if ((CheckWord(p, "out", 0) || Check(p, TT_In)) && PeekAt(p, 1)->type == TT_Identifier) {
            FcToken* v = Advance(p);
            if (!variances)
                Error(p, S(p, "Only the type parameter of an interface declares a variance ('interface I<%s T>') - a class or a method reads and writes its '%s'",
                    v->lexeme, Peek(p)->lexeme), v);
            variance = v->type == TT_In ? 2 : 1;
        }
        if (variances) LA(p, variances, (void*)(intptr_t)variance);
        LA(p, names, ParseTypeAnnotationName(p));
        SkipOptionalNestedTypeArgs(p);
    } while (Match(p, TT_Comma));
    Expect(p, TT_Gt, "Expected '>' after the type parameter list");
    return names;
}

static FcTypeConstraint* ParseOneTypeConstraint(FcParser* p) {
    FcTypeConstraint* tc = (FcTypeConstraint*)fcAlloc(p->ctx, sizeof *tc);
    if (!MatchWord(p, "is")) Error(p, "Expected 'is' in a where condition", Peek(p));
    if (MatchWord(p, "of")) {
        FcToken* first = Peek(p);
        if (DefinedAhead(p, 0))
            Error(p, S(p, "'is of defined %s' is no condition of a type parameter - 'defined' belongs to variables, parameters, fields, properties and return types", PeekAt(p, 1)->lexeme), first);
        tc->kind = TCK_IsOf;
        tc->type = ParseTypeRef(p, true);
        tc->name = tc->type->isUnsigned && streq(tc->type->baseName, "int") && streq(first->lexeme, "byte") ? "byte" : tc->type->baseName;
        tc->namespaces = CurrentNamespaces(p);
        return tc;
    }
    if (Match(p, TT_In)) {
        FcToken* tok = Expect(p, TT_StringLiteral, "Expected a unit name (as a string) after 'is in'");
        tc->kind = TCK_IsIn; tc->name = tok->stringValue;
        return tc;
    }
    Error(p, "Expected 'of' or 'in' after 'is' in a where condition", Peek(p));
}

static FcList* ParseWhereClauses(FcParser* p, FcList* typeParamNames, int declLine) {
    FcList* names = L(p);
    FcList* groupsByName = L(p);
    FcList* result = L(p);
    int i, k;
    (void)declLine;
    while (MatchWord(p, "where")) {
        const char* tpName = Expect(p, TT_Identifier, "Expected a type parameter name after 'where'")->lexeme;
        FcList* groups = L(p);
        if (!fcListHasStr(typeParamNames, tpName)) {
            FcBuf declared = {0};
            fcBufStr(&declared, "");
            if (typeParamNames->count == 0) fcBufStr(&declared, "none");
            for (i = 0; i < typeParamNames->count; i++) { if (i) fcBufStr(&declared, ", "); fcBufStr(&declared, (const char*)typeParamNames->items[i]); }
            Error(p, S(p, "'where %s' does not refer to a declared type parameter (declared: %s)", tpName, fcBufDone(p->ctx, &declared)), Previous(p));
        }
        if (fcListHasStr(names, tpName)) Error(p, S(p, "Multiple 'where %s' clauses for the same type parameter", tpName), Previous(p));
        do {
            FcList* constraintsInGroup = L(p);
            FcTypeConstraintGroup* g = (FcTypeConstraintGroup*)fcAlloc(p->ctx, sizeof *g);
            do { LA(p, constraintsInGroup, ParseOneTypeConstraint(p)); } while (Match(p, TT_Colon));
            g->constraints = constraintsInGroup;
            LA(p, groups, g);
        } while (Match(p, TT_Comma));
        LA(p, names, tpName);
        LA(p, groupsByName, groups);
    }
    for (i = 0; i < typeParamNames->count; i++) {
        FcTypeParam* tp = (FcTypeParam*)fcAlloc(p->ctx, sizeof *tp);
        tp->name = (const char*)typeParamNames->items[i];
        tp->constraintGroups = L(p);
        for (k = 0; k < names->count; k++) if (streq((const char*)names->items[k], tp->name)) tp->constraintGroups = (FcList*)groupsByName->items[k];
        LA(p, result, tp);
    }
    return result;
}

static void ValidateBaseTypeExtensionMember(FcParser* p, const char* typeName, FcStmt* member) {
    const char* prefix = S(p, "'class extends %s': ", typeName);
    switch (member->kind) {
        case SK_MethodDecl: {
            FcMethodDecl* m = (FcMethodDecl*)member;
            if (m->isStatic)
                ParseError(p, S(p, "%sstatic method '%s' is not allowed - extensions of base types consist of instance methods only.", prefix, m->name), m->h.line, 1);
            if (fcStartsWith(m->name, "operator") || streq(m->name, "GetIndex") || streq(m->name, "SetIndex"))
                ParseError(p, S(p, "%sOperators cannot be overloaded for base types.", prefix), m->h.line, 1);
            return;
        }
        case SK_FieldDecl:
            ParseError(p, S(p, "%sfield '%s' is not allowed - extensions of base types may only contain methods.", prefix, ((FcFieldDecl*)member)->name), member->line, 1);
        case SK_PropertyDecl:
            ParseError(p, S(p, "%sproperty '%s' is not allowed - extensions of base types may only contain methods.", prefix, ((FcPropertyDecl*)member)->name), member->line, 1);
        case SK_ConstructorDecl:
            ParseError(p, S(p, "%sa constructor is not allowed - extensions of base types may only contain methods.", prefix), member->line, 1);
        case SK_DestructorDecl:
            ParseError(p, S(p, "%sa destructor is not allowed - extensions of base types may only contain methods.", prefix), member->line, 1);
        default:
            ParseError(p, S(p, "%sonly methods are allowed.", prefix), member->line, 1);
    }
}

static void ParseExtensionMembers(FcParser* p, FcList* members) {
    int i;
    while (!Check(p, TT_RBrace) && !Check(p, TT_Eof)) {
        FcList* m;
        if (TryParseWarn(p)) continue;
        m = ParseMemberRecovering(p);
        for (i = 0; i < m->count; i++) LA(p, members, m->items[i]);
    }
}
/* the members of the block once more, as nodes of their own (FcClassExtensionDecl.again) */
static FcList* ExtensionMembersAgain(FcCtx* c, const FcClassExtensionDecl* e) {
    FcList* members = fcListNew(c);
    FcParser* p = (FcParser*)fcNodeDup(c, e->again, sizeof *p);
    p->cleanups = NULL; p->cleanupCount = p->cleanupCap = 0;
    p->withVarStack = fcListNew(c); p->enumDecls = fcListNew(c); p->hoistedInlineC = fcListNew(c); p->captureUses = fcListNew(c); p->braceArrayTokens = fcListNew(c);
    p->patterns = fcListNew(c); p->pendingStmts = fcListNew(c);
    ParseExtensionMembers(p, members);
    return members;
}

static FcStmt* ParseClassExtensionDecl(FcParser* p, int line) {
    bool isBaseType;
    const char* targetName;
    FcTypeRef* targetRef;
    FcList* members = L(p);
    FcList* extTypeParams = NULL;
    const char* elementParam = NULL;
    const char* savedExtension;
    FcParser* again = NULL;
    int i, first = 0;
    Expect(p, TT_Extends, "Expected 'extends'");
    isBaseType = IsTypeKeywordAt(p, 0) && Peek(p)->type != TT_Class && Peek(p)->type != TT_Undefined;
    targetName = isBaseType ? Advance(p)->lexeme : Expect(p, TT_Identifier, "Expected the name of the class to extend")->lexeme;
    while (!isBaseType && Check(p, TT_Dot) && PeekAt(p, 1)->type == TT_Identifier) {
        Advance(p);
        targetName = S(p, "%s.%s", targetName, Advance(p)->lexeme);
    }
    if (Check(p, TT_LBracket) && PeekAt(p, 1)->type == TT_RBracket) {
        /* `class extends T[]` (ARRAY_EXTENSIONS, DECISIONS Nachtrag 21.12.2026 (5)): every array and buffer, `T` its element type - a type parameter
         * the block declares, no concrete element type */
        if (isBaseType || strchr(targetName, '.'))
            Error(p, S(p, "'class extends %s[]': an extension of arrays names a type parameter for the element type, not a type - write 'class extends T[]' (it extends every array, 'T' is the element type)", targetName), Previous(p));
        Advance(p); Advance(p);
        if (Check(p, TT_LBracket))
            Error(p, S(p, "'class extends %s[][]': an extension of arrays is written 'class extends %s[]' - it extends every array, also an array of arrays ('%s' is 'int[]' for an 'int[][]')", targetName, targetName, targetName), Peek(p));
        elementParam = targetName;
        targetName = "array";
    } else if (!isBaseType && streq(targetName, "array"))
        Error(p, "'class extends array' is written 'class extends T[]': it extends every array, and 'T' names the element type inside the block ('bool lambda<T> pred', 'T First()')", Previous(p));
    else if (!isBaseType && Check(p, TT_Lt)) {   /* (`class extends List<T>`: how the block names the class's type parameters) */
        int q = 1;
        /* (`class extends List<int>`, `<string>`, `<My.Dog>`, `<List<int>>`: a type where a name of a type parameter stands) */
        for (; PeekAt(p, q)->type != TT_Gt && PeekAt(p, q)->type != TT_Eof && PeekAt(p, q)->type != TT_LBrace && q < 64; q++) {
            FcToken* k = PeekAt(p, q);
            if (IsTypeKeyword(k->type) || (k->type == TT_Identifier && (streq(k->lexeme, "any") || streq(k->lexeme, "lambda") || streq(k->lexeme, "byte") || streq(k->lexeme, "word"))) || k->type == TT_Dot || k->type == TT_Lt || k->type == TT_LBracket)
                Error(p, S(p, FC_EXT_TYPE_ARG_TEXT, targetName, k->type == TT_Dot || k->type == TT_Lt || k->type == TT_LBracket ? PeekAt(p, q - 1)->lexeme : k->lexeme,
                    k->type == TT_Dot || k->type == TT_Lt || k->type == TT_LBracket ? PeekAt(p, q - 1)->lexeme : k->lexeme, targetName, targetName, targetName), k);
        }
        extTypeParams = ParseOptionalTypeParamNames(p);
    }
    if (isBaseType && !IsExtendable(targetName))
        Error(p, streq(targetName, "byte") ? "'byte' cannot be extended - a byte is an int at run time, extend 'int'" : S(p, "'%s' cannot be extended", targetName), Previous(p));
    targetRef = newTypeRef(p, targetName, FC_NULL_INT, 0);
    targetRef->namespaces = CurrentNamespaces(p);
    Expect(p, TT_LBrace, S(p, "Expected '{' after 'class extends %s'", elementParam ? S(p, "%s[]", elementParam) : targetName));
    savedExtension = p->extensionClassName;
    p->extensionClassName = targetName;
    p->ownerTypeParams = elementParam ? L1(p, (void*)elementParam) : extTypeParams;
    pPushCleanup(p, CL_EXTENSION_NAME, 0, false, savedExtension);
    if (!isBaseType && elementParam == NULL) {   /* (it may be an interface's: MergeInterfaceExtensions reads the block again) */
        again = (FcParser*)fcNodeDup(C_, p, sizeof *p);
        first = p->pos;
    }
    ParseExtensionMembers(p, members);
    if (again) {
        int n = p->pos - first;
        again->tokens = (FcToken*)fcAlloc(C_, sizeof(FcToken) * (size_t)(n + 2));
        memcpy(again->tokens, p->tokens + first, sizeof(FcToken) * (size_t)(n + 1));   /* (with the '}') */
        again->tokens[n + 1] = again->tokens[n];
        again->tokens[n + 1].type = TT_Eof;
        again->count = n + 2; again->pos = 0;
    }
    pPopCleanup(p);
    p->extensionClassName = savedExtension;
    p->ownerTypeParams = NULL;
    Expect(p, TT_RBrace, "Expected '}' at the end of the extension");
    if (isBaseType || IsExtendable(targetName))
        for (i = 0; i < members->count; i++) ValidateBaseTypeExtensionMember(p, elementParam ? S(p, "%s[]", elementParam) : targetName, (FcStmt*)members->items[i]);
    return (FcStmt*)FC_NEW(C_, FcClassExtensionDecl, .h = {SK_ClassExtensionDecl, p->sourceIndex, line}, .targetRef = targetRef, .members = members,
        .typeParams = extTypeParams && extTypeParams->count > 0 ? extTypeParams : NULL, .elementParam = elementParam, .again = again);
}

static FcStmt* ParseNamespaceDecl(FcParser* p) {
    int line = Peek(p)->line;
    const char* name;
    const char* savedNamespace;
    FcList* members = L(p);
    FcStmt* one;
    int open, begun = p->begun;
    Expect(p, TT_Namespace, "Expected 'namespace'");
    name = ParseDottedName(p, "Namespace-Namen");
    Expect(p, TT_LBrace, "Expected '{' after the namespace name");
    open = p->pos - 1;
    savedNamespace = p->currentNamespace;
    p->currentNamespace = p->currentNamespace == NULL || (p->namespaceDepth == 0 && p->implicitNamespace != NULL) ? name : S(p, "%s.%s", p->currentNamespace, name);
    p->namespaceDepth++;
    while (!Check(p, TT_RBrace) && !Check(p, TT_Eof)) {
        if (TryParseWarn(p)) continue;
        if ((one = (FcStmt*)ParseRecovering(p, StatementToParse)) != NULL) LA(p, members, one);
    }
    ExpectClosing(p, open, begun, "Expected '}' at the end of the namespace");
    p->namespaceDepth--;
    p->currentNamespace = savedNamespace;
    return (FcStmt*)FC_NEW(C_, FcNamespaceDecl, .h = {SK_NamespaceDecl, p->sourceIndex, line}, .name = name, .members = members);
}

static const char* ParseDottedName(FcParser* p, const char* what) {
    const char* name = Expect(p, TT_Identifier, S(p, "Expected %s", what))->lexeme;
    while (Match(p, TT_Dot)) name = S(p, "%s.%s", name, Expect(p, TT_Identifier, S(p, "Expected %s after '.'", what))->lexeme);
    return name;
}

static FcInterfacePropertySig* ParseInterfacePropertyBody(FcParser* p, int line, FcTypeRef* type, const char* name) {
    bool hasGet = false, hasSet = false;
    FcInterfacePropertySig* sig;
    Expect(p, TT_LBrace, "Expected '{' after the property name");
    while (!Check(p, TT_RBrace) && !Check(p, TT_Eof)) {
        FcToken* accessor = Peek(p);
        bool isGet;
        if (accessor->type != TT_Identifier || !(streq(accessor->lexeme, "get") || streq(accessor->lexeme, "set")))
            Error(p, "Expected 'get' or 'set' in the property body", accessor);
        Advance(p);
        isGet = streq(accessor->lexeme, "get");
        if (isGet ? hasGet : hasSet) Error(p, S(p, "'%s' is already defined for property '%s'", accessor->lexeme, name), accessor);
        if (Check(p, TT_LBrace))
            Error(p, S(p, "A property of an interface has no body: write '%s;' (the class that implements it has the code)", accessor->lexeme), Peek(p));
        if (isGet) hasGet = true; else hasSet = true;
        ExpectStatementTerminator(p);
    }
    Expect(p, TT_RBrace, "Expected '}' at the end of the property");
    if (!hasGet && !hasSet) Error(p, S(p, "Property '%s' needs at least 'get' or 'set'", name), Peek(p));
    if (!type) Error(p, S(p, "Property '%s' of an interface needs a type (use 'any' if every type is allowed)", name), Peek(p));
    sig = (FcInterfacePropertySig*)fcAlloc(p->ctx, sizeof *sig);
    sig->line = line; sig->type = type; sig->name = name; sig->hasGet = hasGet; sig->hasSet = hasSet;
    return sig;
}

static const char* ParseUnitName(FcParser* p);

static FcStmt* ParseInterfaceDecl(FcParser* p) {
    int line = Peek(p)->line;
    const char* name;
    FcList* typeParamNames;
    FcList* baseRefs = NULL;
    FcList* typeParams;
    FcList* methods = L(p);
    FcList* properties = L(p);
    FcList* variances = L(p);
    Expect(p, TT_Interface, "Expected 'interface'");
    name = Expect(p, TT_Identifier, "Expected an interface name")->lexeme;
    typeParamNames = ParseTypeParamNamesVariance(p, variances);
    if (Match(p, TT_Colon)) {
        FcList* namespaces = CurrentNamespaces(p);
        baseRefs = L(p);
        do {
            const char* baseName = ParseDottedName(p, "interface names");
            FcList* baseTypeArgs = Check(p, TT_Lt) ? ParseTypeArgRefs(p) : NULL;
            LA(p, baseRefs, BaseRef(p, baseName, name, namespaces, baseTypeArgs));
        } while (Match(p, TT_Comma));
    }
    typeParams = typeParamNames->count > 0 ? ParseWhereClauses(p, typeParamNames, line) : NULL;
    if (typeParams) { int v; for (v = 0; v < typeParams->count && v < variances->count; v++) ((FcTypeParam*)typeParams->items[v])->variance = (int)(intptr_t)variances->items[v]; }
    Expect(p, TT_LBrace, "Expected '{' after the interface head");
    while (!Check(p, TT_RBrace) && !Check(p, TT_Eof)) {
        int mLine = Peek(p)->line;
        FcTypeRef* returnType = NULL;
        const char* methodName;
        FcList* parms;
        FcInterfaceMethodSig* sig;
        if (TypeThenOperatorAhead(p) || Check(p, TT_Operator)) {
            /* `T operator[](int index)` (TYPING 3.2, IReadOnlyList): the indexer of an interface - its read (1 parameter: GetIndex) or its write (2: SetIndex),
             * no body; the other operators are no member of an interface */
            FcToken* op;
            if (!Check(p, TT_Operator)) returnType = ParseTypeRef(p, true);
            op = Advance(p);
            if (!(Check(p, TT_LBracket) && PeekAt(p, 1)->type == TT_RBracket)) Error(p, "An interface declares only the indexer 'operator[]' - the other operators belong to a class", op);
            Advance(p); Advance(p);
            parms = ParseParamList(p, true);
            if (parms->count != 1 && parms->count != 2) Error(p, "'operator[]' needs either 1 parameter (read access: index) or 2 parameters (write access: index, value)", Peek(p));
            ExpectStatementTerminator(p);
            sig = (FcInterfaceMethodSig*)fcAlloc(p->ctx, sizeof *sig);
            sig->line = mLine; sig->returnType = returnType; sig->name = parms->count == 1 ? "GetIndex" : "SetIndex"; sig->params = parms;
            LA(p, methods, sig);
            continue;
        }
        if (NextLooksLikeTypeThenName(p)) returnType = ParseTypeRef(p, true);
        methodName = Expect(p, TT_Identifier, "Expected a method name")->lexeme;
        if (returnType && Check(p, TT_Colon) && PeekAt(p, 1)->type == TT_Identifier
            && (PeekAt(p, 1 + CombinedUnitLengthAt(p, 1))->type == TT_LBrace
                || (streq(PeekAt(p, 1)->lexeme, "any") && PeekAt(p, 2)->type == TT_Identifier && PeekAt(p, 2 + CombinedUnitLengthAt(p, 2))->type == TT_LBrace))) {
            Advance(p);
            returnType = copyTypeRef(p, returnType);
            returnType->unit = ParseUnitName(p);
        }
        if (Check(p, TT_LBrace)) { LA(p, properties, ParseInterfacePropertyBody(p, mLine, returnType, methodName)); continue; }
        parms = ParseParamList(p, true);
        ExpectStatementTerminator(p);
        sig = (FcInterfaceMethodSig*)fcAlloc(p->ctx, sizeof *sig);
        sig->line = mLine; sig->returnType = returnType; sig->name = methodName; sig->params = parms;
        LA(p, methods, sig);
    }
    Expect(p, TT_RBrace, "Expected '}' at the end of the interface");
    return (FcStmt*)FC_NEW(C_, FcInterfaceDecl, .h = {SK_InterfaceDecl, p->sourceIndex, line}, .name = QualifyDeclName(p, name), .methods = methods, .typeParams = typeParams,
        .baseRefs = baseRefs, .properties = properties->count > 0 ? properties : NULL);
}

static FcStmt* ParseEnumDecl(FcParser* p, bool isFlags) {
    int line = Peek(p)->line;
    const char* name;
    FcList* members = L(p);
    FcEnumDecl* decl;
    Expect(p, TT_Enum, "Expected 'enum'");
    name = Expect(p, TT_Identifier, "Expected an enum name")->lexeme;
    Expect(p, TT_LBrace, "Expected '{' after the enum name");
    if (!Check(p, TT_RBrace)) {
        do {
            const char* memberName = Expect(p, TT_Identifier, "Expected an enum member name")->lexeme;
            FcExpr* valueExpr = NULL;
            FcEnumMember* m;
            if (Match(p, TT_Assign)) {
                valueExpr = ParseExpression(p);
                if (valueExpr->kind == EK_UnaryExpr && ((FcUnaryExpr*)valueExpr)->op == UOP_Negate && ((FcUnaryExpr*)valueExpr)->operand->kind == EK_LiteralExpr
                    && ((FcLiteralExpr*)((FcUnaryExpr*)valueExpr)->operand)->value.kind == VK_Int) {
                    FcLiteralExpr* negated = (FcLiteralExpr*)((FcUnaryExpr*)valueExpr)->operand;
                    FcValue v;
                    memset(&v, 0, sizeof v);
                    v.kind = VK_Int;
                    v.i = (int64_t)(0 - (uint64_t)negated->value.i);
                    if (negated->value.decimal && negated->value.i < 0 && negated->value.i != INT64_MIN) { v.i = negated->value.i; v.decimal = true; }   /* (below -2^63: TC070 names it) */
                    valueExpr = (FcExpr*)FC_NEW(C_, FcLiteralExpr, .h = {EK_LiteralExpr, negated->h.line}, .value = v);
                }
            }
            m = (FcEnumMember*)fcAlloc(p->ctx, sizeof *m);
            m->name = memberName; m->valueExpr = valueExpr;
            LA(p, members, m);
        } while (Match(p, TT_Comma));
    }
    Expect(p, TT_RBrace, "Expected '}' after the enum members");
    decl = FC_NEW(C_, FcEnumDecl, .h = {SK_EnumDecl, p->sourceIndex, line}, .name = QualifyDeclName(p, name), .members = members, .isFlags = isFlags);
    LA(p, p->enumDecls, decl);
    return (FcStmt*)decl;
}

static FcList* ParsePropertyBody(FcParser* p, int line, FcTypeRef* type, const char* name, FcAccess access, bool isStatic) {
    FcBlockStmt* getter = NULL;
    FcBlockStmt* setter = NULL;
    bool getterIsAuto = false, setterIsAuto = false;
    FcExpr* initializer = NULL;
    FcList* result = L(p);
    Expect(p, TT_LBrace, "Expected '{' after the property name");
    while (!Check(p, TT_RBrace) && !Check(p, TT_Eof)) {
        if (Check(p, TT_Identifier) && streq(Peek(p)->lexeme, "get")) {
            if (getter || getterIsAuto) Error(p, S(p, "'get' is already defined for property '%s'", name), Peek(p));
            Advance(p);
            if (Check(p, TT_LBrace)) getter = ParseBlock(p);
            else { ExpectStatementTerminator(p); getterIsAuto = true; }
        } else if (Check(p, TT_Identifier) && streq(Peek(p)->lexeme, "set")) {
            if (setter || setterIsAuto) Error(p, S(p, "'set' is already defined for property '%s'", name), Peek(p));
            Advance(p);
            if (Check(p, TT_LBrace)) setter = ParseBlock(p);
            else { ExpectStatementTerminator(p); setterIsAuto = true; }
        } else Error(p, "Expected 'get' or 'set' in the property body", Peek(p));
    }
    Expect(p, TT_RBrace, "Expected '}' at the end of the property");
    if (!getter && !getterIsAuto && !setter && !setterIsAuto) Error(p, S(p, "Property '%s' needs at least 'get' or 'set'", name), Peek(p));
    if (Check(p, TT_Assign)) {
        if (!getterIsAuto && !setterIsAuto)
            Error(p, S(p, "Only an auto-property ('get;' or 'set;') can have an initial value - '%s' has no backing field", name), Peek(p));
        Advance(p);
        initializer = ParseExpression(p);
        ExpectStatementTerminator(p);
    }
    if (getterIsAuto || setterIsAuto) {
        const char* backingName = S(p, "_Auto%s", name);
        FcExpr* backingTarget;
        LA(p, result, FC_NEW(C_, FcFieldDecl, .h = {SK_FieldDecl, p->sourceIndex, line}, .type = type, .arrayRanks = L(p), .name = backingName, .initializer = initializer,
            .access = ACC_Private, .isStatic = isStatic));
        backingTarget = !isStatic ? (FcExpr*)FC_NEW(C_, FcThisExpr, .h = {EK_ThisExpr, line})
            : p->currentClassIsGeneric ? (FcExpr*)FC_NEW(C_, FcSelfClassExpr, .h = {EK_SelfClassExpr, line})
            : mkIdent(p, line, p->currentClassName ? p->currentClassName : name);
        if (getterIsAuto) getter = mkBlock(p, line, L1(p, mkReturn(p, line, mkMember(p, line, backingTarget, backingName))));
        if (setterIsAuto) setter = mkBlock(p, line, L1(p, mkExprStmt(p, line, mkAssign(p, line, mkMember(p, line, backingTarget, backingName), mkIdent(p, line, "value")))));
    }
    LA(p, result, FC_NEW(C_, FcPropertyDecl, .h = {SK_PropertyDecl, p->sourceIndex, line}, .type = type, .name = name, .getter = getter, .setter = setter, .access = access,
        .isStatic = isStatic));
    return result;
}

/* the access modifier of a member; none: private (SPEC 5.1 "Access" - a constructor without one is public, ParseClassMemberAfterAttributes) */
static FcAccess ParseOptionalAccessModifier(FcParser* p) {
    if (Match(p, TT_Public)) return ACC_Public;
    if (Match(p, TT_Private)) return ACC_Private;
    if (Match(p, TT_Protected)) return ACC_Protected;
    return ACC_Private;
}

static FcList* ParseClassMemberCore(FcParser* p);

static int CountRequired(FcList* params) {
    int n = 0, i;
    for (i = 0; i < params->count; i++) if (!((FcLambdaParam*)params->items[i])->defaultValue) n++;
    return n;
}

static FcList* ParseClassMember(FcParser* p) {
    FcList* outer = p->memberWarnings;
    FcList* mine = L(p);
    FcList* result;
    const char* className;
    int i, k;
    p->memberWarnings = mine;
    pPushCleanup(p, CL_MEMBER_WARNINGS, 0, false, outer);
    result = ParseClassMemberCore(p);
    pPopCleanup(p);
    p->memberWarnings = outer;
    if (mine->count == 0) return result;
    className = p->currentClassName ? p->currentClassName : p->extensionClassName;
    for (i = 0; i < mine->count; i++) {
        FcMemberWarning* w = (FcMemberWarning*)mine->items[i];
        const char* plain;
        if (!className) { fcWarnAt(p->ctx, w->id, w->text, p->sourceIndex, w->line, p->fileName); continue; }
        plain = PlainName(p, className);
        for (k = 0; k < result->count; k++) {
            FcStmt* member = (FcStmt*)result->items[k];
            FcDeclaredWarning* dw = (FcDeclaredWarning*)fcAlloc(p->ctx, sizeof *dw);
            dw->cls = plain; dw->id = w->id; dw->text = w->text; dw->line = w->line; dw->file = p->fileName;
            switch (member->kind) {
                case SK_MethodDecl: {
                    FcMethodDecl* m = (FcMethodDecl*)member;
                    dw->target = FC_WARN_METHOD; dw->name = m->name; dw->minArity = CountRequired(m->params); dw->maxArity = m->params->count; dw->isStatic = m->isStatic;
                    break;
                }
                case SK_ConstructorDecl: {
                    FcConstructorDecl* cd = (FcConstructorDecl*)member;
                    dw->target = FC_WARN_CONSTRUCTOR; dw->minArity = CountRequired(cd->params); dw->maxArity = cd->params->count;
                    break;
                }
                case SK_PropertyDecl: dw->target = FC_WARN_MEMBER; dw->name = ((FcPropertyDecl*)member)->name; dw->isStatic = ((FcPropertyDecl*)member)->isStatic; break;
                case SK_FieldDecl: dw->target = FC_WARN_MEMBER; dw->name = ((FcFieldDecl*)member)->name; dw->isStatic = ((FcFieldDecl*)member)->isStatic; break;
                default: dw->target = FC_WARN_CLASS; break;
            }
            fcDeclare(p->ctx, dw);
        }
    }
    return result;
}

enum { DA_Class, DA_Method, DA_Constructor, DA_Field, DA_Property };   /* ([RuntimeOnly], [DesignOnly], [DesignAllow]: where an attribute stands) */
static void CheckDesignAttributes(FcParser* p, FcList* attributes, int where, const FcTypeRef* returnType);
static void CheckRawListAttribute(FcParser* p, FcList* attributes, int where, const FcFieldDecl* field);
static void CheckRawAddAttribute(FcParser* p, FcList* attributes, const FcMethodDecl* method);

/* An error while the attributes are read means they are no attributes (the position goes back; what the
 * code in between would restore at its end is restored here) */
static FcList* fcTryAttributes(FcParser* p, int start, int depth) {
    FcList* volatile attributes = NULL;
    FC_TRY(p->ctx) {
        attributes = ParseAttributes(p);
    } FC_CATCH(p->ctx) {
        if (p->ctx->err.kind != FC_ERR_PARSE) fcRethrow(p->ctx);
        pRunCleanupsTo(p, depth);
        p->pos = start;
        attributes = NULL;
    } FC_END_TRY;
    return attributes;
}

static FcStmt* AttributesBeforeClass(FcParser* p) {
    int start = p->pos;
    FcList* attributes = fcTryAttributes(p, start, p->cleanupCount);
    FcClassDecl* decl;
    if (!attributes) return NULL;
    if (attributes->count == 0 || !(Check(p, TT_Class) || Check(p, TT_Actor) || IsFrozenStart(p))) { p->pos = start; return NULL; }
    decl = (FcClassDecl*)(Check(p, TT_Class) ? ParseClassDecl(p) : IsFrozenStart(p) ? ParseFrozenDecl(p) : ParseActorDecl(p));
    decl = (FcClassDecl*)fcNodeDup(p->ctx, decl, sizeof *decl);
    CheckDesignAttributes(p, attributes, DA_Class, NULL); CheckRawListAttribute(p, attributes, DA_Class, NULL); CheckRawAddAttribute(p, attributes, NULL);
    decl->attributes = attributes;
    return (FcStmt*)decl;
}

static FcExpr* ParseBraceArray(FcParser* p);
static const char* TokensText(FcParser* p, int first, int end);

/* ---- [RuntimeOnly], [DesignOnly], [DesignAllow ...] (docs/spec/SANDBOX.md, docs/ui/markup.md "Code at design time and at run time") ----
 * Three attributes the compiler itself reads. Where they may stand is checked here (E3168 - E3171); `[RuntimeOnly]` on a method or a constructor and `[DesignOnly]` on a method
 * are lowered into a first statement of the body that tests the design flag of the `ui` package: `if (UI.Design.Active) { return }` / `if (!UI.Design.Active) { return }`
 * (a method with a result returns undefined, or 0, 0.0, false, "" where its type is `defined`). The attributes stay in the lists the reflection tables are built from. */
static const char* const kDesignCapabilities[] = { "file-read", "file-write", "network", "database", "process", "shell", "library", "thread", "sleep", "console", "clipboard", "window", "device", "audio", "ai", NULL };

static FcAttributeDecl* FindAttribute(FcList* attributes, const char* name) {
    int i;
    if (!attributes) return NULL;
    for (i = 0; i < attributes->count; i++) if (streq(((FcAttributeDecl*)attributes->items[i])->name, name)) return (FcAttributeDecl*)attributes->items[i];
    return NULL;
}

/* `[RawList "count"] private T items[]` (SPEC 8.5, DECISIONS Nachtrag 25.12.2026 (3)): the array `foreach` reads itself. Where it stands and what it is
 * given is checked here (E3199 - E3202); what the types say of it - one per class, the element type, the field of the count - by the type checker (TC064 - TC066). */
static void CheckRawListAttribute(FcParser* p, FcList* attributes, int where, const FcFieldDecl* field) {
    FcAttributeDecl* raw = FindAttribute(attributes, "RawList");
    int i;
    if (!raw) return;
    for (i = 0; i < attributes->count; i++) {
        FcAttributeDecl* other = (FcAttributeDecl*)attributes->items[i];
        if (other != raw && streq(other->name, "RawList")) ParseError(p, "[RawList] stands twice before the same field", other->line, other->column);
    }
    if (where != DA_Field)
        ParseError(p, "[RawList] stands before a field, the array that holds the elements - not before a class, a constructor, a method or a property", raw->line, raw->column);
    if (field->isStatic || !field->arrayRanks || field->arrayRanks->count != 1 || field->type->pointerDepth > 0)
        ParseError(p, S(p, "[RawList] stands before an array of the object with one dimension ('private T items[]') - '%s' is none", field->name), raw->line, raw->column);
    if (raw->args->count > 1 || (raw->args->count == 1 && (((FcExpr*)raw->args->items[0])->kind != EK_LiteralExpr || ((FcLiteralExpr*)raw->args->items[0])->value.kind != VK_String)))
        ParseError(p, "[RawList] takes the name of the field with the number of elements as a text ([RawList \"count\"]) - or nothing: then all elements of the array count", raw->line, raw->column);
}

/* `[RawAdd] public undefined Add(T value)` (SPEC 8.5, DECISIONS Nachtrag 25.12.2026 (7)): the run time puts an element without an owner behind the last one itself.
 * Where it stands and what it is given is checked here (E3203 - E3207); the `[RawList "count"]` of its class and the types by the type checker (TC067, TC068).
 * method: NULL before anything else. */
static void CheckRawAddAttribute(FcParser* p, FcList* attributes, const FcMethodDecl* method) {
    FcAttributeDecl* add = FindAttribute(attributes, "RawAdd");
    int i;
    if (!add) return;
    if (!method || method->isStatic || method->specialization || strncmp(method->name, "operator", 8) == 0 || streq(method->name, "GetIndex") || streq(method->name, "SetIndex"))
        ParseError(p, "[RawAdd] stands before a method of the object ('public undefined Add(T value)') - not before a class, a constructor, a field, a property, an operator, a static method or a specialization ('Add<int>': the attribute of 'Add' counts for it)", add->line, add->column);
    for (i = 0; i < attributes->count; i++) {
        FcAttributeDecl* other = (FcAttributeDecl*)attributes->items[i];
        if (other != add && streq(other->name, "RawAdd")) ParseError(p, "[RawAdd] stands twice before the same method", other->line, other->column);
    }
    if (add->args->count > 0)
        ParseError(p, "[RawAdd] takes nothing behind its name - the array and the number of elements are those of [RawList \"count\"]", add->line, add->column);
    if (method->params->count != 1)
        ParseError(p, S(p, "[RawAdd] stands before a method with one parameter, the new element - '%s' has %s", method->name, method->params->count == 0 ? "none" : S(p, "%d", method->params->count)), add->line, add->column);
    if (((FcLambdaParam*)method->params->items[0])->byRef)
        ParseError(p, S(p, "[RawAdd] before '%s': the parameter '%s' is a reference - the new element is a value", method->name, ((FcLambdaParam*)method->params->items[0])->name), add->line, add->column);
}

static void CheckDesignAttributes(FcParser* p, FcList* attributes, int where, const FcTypeRef* returnType) {
    FcAttributeDecl* runtimeOnly = FindAttribute(attributes, "RuntimeOnly");
    FcAttributeDecl* designOnly = FindAttribute(attributes, "DesignOnly");
    FcAttributeDecl* designAllow = FindAttribute(attributes, "DesignAllow");
    int i, k;
    if (runtimeOnly && runtimeOnly->args->count > 0) ParseError(p, "[RuntimeOnly] takes no arguments", runtimeOnly->line, runtimeOnly->column);
    if (designOnly && designOnly->args->count > 0) ParseError(p, "[DesignOnly] takes no arguments", designOnly->line, designOnly->column);
    if (runtimeOnly && where != DA_Class && where != DA_Method && where != DA_Constructor)
        ParseError(p, "[RuntimeOnly] stands before a class, a method or a constructor - not before a field or a property", runtimeOnly->line, runtimeOnly->column);
    if (designOnly && where != DA_Method)
        ParseError(p, "[DesignOnly] stands before a method - not before a class, a constructor, a field or a property", designOnly->line, designOnly->column);
    if (runtimeOnly && designOnly)
        ParseError(p, "[RuntimeOnly] and [DesignOnly] exclude each other - a member is not executed in the designer, or only there", designOnly->line, designOnly->column);
    if (designOnly && returnType && !(streq(returnType->baseName, "undefined") && returnType->pointerDepth == 0))
        ParseError(p, "A [DesignOnly] method returns nothing (undefined): at run time it does nothing, so it has no result to give", designOnly->line, designOnly->column);
    if (designAllow && where != DA_Class)
        ParseError(p, "[DesignAllow ...] stands before a class - it names the capabilities its code needs in the designer", designAllow->line, designAllow->column);
    if (designAllow) {
        if (designAllow->args->count == 0) ParseError(p, "[DesignAllow ...] names at least one capability category (\"device\", \"audio\", ...)", designAllow->line, designAllow->column);
        for (i = 0; i < designAllow->args->count; i++) {
            FcExpr* e = (FcExpr*)designAllow->args->items[i];
            bool known = false;
            if (e->kind != EK_LiteralExpr || ((FcLiteralExpr*)e)->value.kind != VK_String)
                ParseError(p, "[DesignAllow ...] takes the names of capability categories as text (\"device\", \"audio\", ...)", designAllow->line, designAllow->column);
            for (k = 0; kDesignCapabilities[k]; k++) if (streq(kDesignCapabilities[k], ((FcLiteralExpr*)e)->value.s)) known = true;
            if (!known)
                ParseError(p, S(p, "'%s' is no capability category of the sandbox (file-read, file-write, network, database, process, shell, library, thread, sleep, console, clipboard, window, device, audio, ai)",
                    ((FcLiteralExpr*)e)->value.s), designAllow->line, designAllow->column);
        }
    }
}

/* the value `return` gives in a lowered guard: nothing for undefined, else undefined - or the zero of a `defined` type */
static FcExpr* DesignGuardResult(FcParser* p, int line, const FcTypeRef* returnType) {
    FcValue v;
    const char* b;
    if (!returnType || (streq(returnType->baseName, "undefined") && returnType->pointerDepth == 0)) return NULL;
    memset(&v, 0, sizeof v);
    b = returnType->baseName;
    if (returnType->nonNull && returnType->pointerDepth == 0 && returnType->arrayRank == 0) {
        if (streq(b, "int") || streq(b, "byte") || streq(b, "word") || streq(b, "long")) { v.kind = VK_Int; return (FcExpr*)FC_NEW(C_, FcLiteralExpr, .h = {EK_LiteralExpr, line}, .value = v); }
        if (streq(b, "float")) { v.kind = VK_Float; return (FcExpr*)FC_NEW(C_, FcLiteralExpr, .h = {EK_LiteralExpr, line}, .value = v); }
        if (streq(b, "bool")) { v.kind = VK_Bool; return (FcExpr*)FC_NEW(C_, FcLiteralExpr, .h = {EK_LiteralExpr, line}, .value = v); }
        if (streq(b, "string")) { v.kind = VK_String; v.s = ""; return (FcExpr*)FC_NEW(C_, FcLiteralExpr, .h = {EK_LiteralExpr, line}, .value = v); }
    }
    return mkUndefined(p, line);
}

/* `if (UI.Design.Active) { return <result> }` (negate: `if (!UI.Design.Active) ...`) as the first statement of a body */
static FcBlockStmt* DesignGuard(FcParser* p, FcBlockStmt* body, int line, bool negate, const FcTypeRef* returnType) {
    FcExpr* active = mkMember(p, line, mkMember(p, line, mkIdent(p, line, "UI"), "Design"), "Active");
    FcBlockStmt* then = mkBlock(p, line, L1(p, mkReturn(p, line, DesignGuardResult(p, line, returnType))));
    FcStmt* guard = (FcStmt*)FC_NEW(C_, FcIfStmt, .h = {SK_IfStmt, p->sourceIndex, line}, .condition = negate ? mkUnary(p, line, UOP_LogicalNot, active) : active, .then = (FcStmt*)then);
    FcList* statements = L(p);
    int i;
    FcBlockStmt* copy;
    if (!body) return body;
    LA(p, statements, guard);
    for (i = 0; i < body->statements->count; i++) LA(p, statements, body->statements->items[i]);
    copy = (FcBlockStmt*)fcNodeDup(p->ctx, body, sizeof *body);
    copy->statements = statements;
    return copy;
}

static FcList* ParseAttributes(FcParser* p) {
    FcList* attributes = L(p);
    while (Check(p, TT_LBracket) && PeekAt(p, 1)->type == TT_Identifier) {
        FcToken* open = Advance(p);
        int line = open->line;
        const char* name = Advance(p)->lexeme;
        FcList* args = L(p);
        FcList* texts = L(p);
        FcAttributeDecl* a;
        if (!Check(p, TT_RBracket)) {
            do {
                int first = p->pos;
                LA(p, args, Check(p, TT_LBrace) ? ParseBraceArray(p) : ParseExpression(p));
                LA(p, texts, TokensText(p, first, p->pos));
            } while (Match(p, TT_Comma));
        }
        Expect(p, TT_RBracket, S(p, "Expected ']' after the attribute '%s'", name));
        a = (FcAttributeDecl*)fcAlloc(p->ctx, sizeof *a);
        a->line = line; a->column = open->column; a->name = name; a->args = args; a->argTexts = texts;
        LA(p, attributes, a);
    }
    return attributes;
}

static bool BraceArrayToken(FcParser* p, int at) {
    int i;
    for (i = 0; i < p->braceArrayTokens->count; i++) if ((intptr_t)p->braceArrayTokens->items[i] == at) return true;
    return false;
}

static FcExpr* ParseBraceArray(FcParser* p) {
    int line;
    FcList* elements = L(p);
    LA(p, p->braceArrayTokens, (void*)(intptr_t)p->pos);
    line = Advance(p)->line;
    if (!Check(p, TT_RBrace))
        do { LA(p, elements, Check(p, TT_LBrace) ? ParseBraceArray(p) : ParseExpression(p)); } while (Match(p, TT_Comma));
    LA(p, p->braceArrayTokens, (void*)(intptr_t)p->pos);
    Expect(p, TT_RBrace, "Expected '}' after the array of an attribute argument");
    return (FcExpr*)FC_NEW(C_, FcArrayLiteralExpr, .h = {EK_ArrayLiteralExpr, line}, .elements = elements);
}

static FcTokenType TokenKind(FcParser* p, int at) {
    FcTokenType t = p->tokens[at].type;
    if (t == TT_LBrace && BraceArrayToken(p, at)) return TT_LBracket;
    if (t == TT_RBrace && BraceArrayToken(p, at)) return TT_RBracket;
    return t;
}

static void EscapeInto(FcBuf* sb, const char* text, char quote) {
    const unsigned char* q = (const unsigned char*)text;
    while (*q) {
        uint16_t u = fc8Next(&q);
        if (u == '\\') fcBufStr(sb, "\\\\");
        else if (u == '\n') fcBufStr(sb, "\\n");
        else if (u == '\t') fcBufStr(sb, "\\t");
        else if (u == '\r') fcBufStr(sb, "\\r");
        else if (u == (uint16_t)quote) { fcBufChar(sb, '\\'); fcBufChar(sb, quote); }
        else fcBufUnit(sb, u);
    }
}

/* The '>' that closes the type arguments opened by the '<' at `at` (-1: a comparison): a name before it, only names, types, ',', '.', '[]' and nested
 * type arguments inside, and after it what follows a type - `new List<any>()`, `Dictionary<string, List<int>>`, `x!List<int>` */
static int TypeArgsTextEnd(FcParser* p, int first, int at, int end) {
    int depth = 0, i;
    FcTokenType after;
    if (at <= first || p->tokens[at].type != TT_Lt || p->tokens[at - 1].type != TT_Identifier) return -1;
    for (i = at; i < end; i++) {
        FcTokenType k = p->tokens[i].type;
        if (k == TT_Lt) depth++;
        else if (k == TT_Gt) { if (--depth == 0) break; }
        else if (!(k == TT_Identifier || IsTypeKeyword(k) || k == TT_Comma || k == TT_Dot || k == TT_LBracket || k == TT_RBracket)) return -1;
    }
    if (i >= end || i == at + 1) return -1;
    if (i + 1 >= end) return i;
    after = p->tokens[i + 1].type;
    return after == TT_LParen || after == TT_RParen || after == TT_Comma || after == TT_RBracket || after == TT_LBracket || after == TT_Dot || after == TT_Gt ? i : -1;
}
static const char* TokensText(FcParser* p, int first, int end) {
    FcBuf sb = {0};
    int i, genericEnd = -1;
    fcBufStr(&sb, "");
    for (i = first; i < end; i++) {
        FcToken* t = &p->tokens[i];
        /* (type arguments are written as a type is, without spaces: `new List<any>()`, `Dictionary<string, int>`) */
        int closes = t->type == TT_Lt && i > genericEnd ? TypeArgsTextEnd(p, first, i, end) : -1;
        bool inGeneric = i <= genericEnd;
        if (closes > genericEnd) genericEnd = closes;
        if (sb.len > 0 && (closes >= 0 || (inGeneric && p->tokens[i - 1].type != TT_Comma))) { }
        else if (sb.len > 0 && i - 1 == genericEnd && i - 1 >= first && p->tokens[i - 1].type == TT_Gt && (t->type == TT_LParen || t->type == TT_LBracket)) { }
        else if (sb.len > 0) {
            FcTokenType type = TokenKind(p, i), before = TokenKind(p, i - 1);
            bool callOrIndex = (type == TT_LParen || type == TT_LBracket) && (before == TT_Identifier || before == TT_RParen || before == TT_RBracket);
            bool minusSign = before == TT_Minus && (i - 1 == first || TokenKind(p, i - 2) == TT_Comma || TokenKind(p, i - 2) == TT_LParen
                || TokenKind(p, i - 2) == TT_LBracket || TokenKind(p, i - 2) == TT_Assign);
            if (!callOrIndex && type != TT_Comma && type != TT_RParen && type != TT_RBracket && type != TT_Dot && type != TT_Semicolon
                && before != TT_LParen && before != TT_LBracket && before != TT_Dot && before != TT_Bang && !minusSign)
                fcBufChar(&sb, ' ');
        }
        switch (t->type) {
            case TT_StringLiteral: fcBufChar(&sb, '"'); EscapeInto(&sb, t->lexeme, '"'); fcBufChar(&sb, '"'); break;
            case TT_CharLiteral: fcBufChar(&sb, '\''); EscapeInto(&sb, t->lexeme, '\''); fcBufChar(&sb, '\''); break;
            case TT_InterpolatedStringLiteral: fcBufFree(&sb); Error(p, "An attribute cannot take an interpolated string", t);
            case TT_LBrace: if (BraceArrayToken(p, i)) { fcBufChar(&sb, '['); break; } fcBufStr(&sb, t->lexeme); break;
            case TT_RBrace: if (BraceArrayToken(p, i)) { fcBufChar(&sb, ']'); break; } fcBufStr(&sb, t->lexeme); break;
            default: fcBufStr(&sb, t->lexeme); break;
        }
    }
    return fcBufDone(p->ctx, &sb);
}

static FcList* ParseClassMemberAfterAttributes(FcParser* p, int line);

static FcList* ParseClassMemberCore(FcParser* p) {
    FcList* attributes = ParseAttributes(p);
    int line = Peek(p)->line, i;
    FcList* result = ParseClassMemberAfterAttributes(p, line);
    FcList* withAttributes;
    bool allMembers = true, anyNotField = false, autoProperty;
    if (attributes->count == 0) return result;
    for (i = 0; i < result->count; i++) {
        FcStmtKind k = ((FcStmt*)result->items[i])->kind;
        if (k != SK_MethodDecl && k != SK_FieldDecl && k != SK_PropertyDecl && k != SK_ConstructorDecl) allMembers = false;
        if (k != SK_FieldDecl) anyNotField = true;
    }
    /* (an auto-property comes with its hidden field: the attributes are the property's) */
    autoProperty = result->count == 2 && ((FcStmt*)result->items[0])->kind == SK_FieldDecl && ((FcStmt*)result->items[1])->kind == SK_PropertyDecl;
    if (result->count == 0 || !allMembers || (result->count > 1 && anyNotField && !autoProperty))
        Error(p, "Attributes ('[Name ...]') can only stand before a method, a constructor, a field or a property", &p->tokens[p->pos - 1 > 0 ? p->pos - 1 : 0]);
    withAttributes = L(p);
    for (i = 0; i < result->count; i++) {
        FcStmt* m = (FcStmt*)result->items[i];
        if (autoProperty && i == 0) { LA(p, withAttributes, m); continue; }
        switch (m->kind) {
            case SK_MethodDecl: {
                FcMethodDecl* x = (FcMethodDecl*)fcNodeDup(p->ctx, m, sizeof *x);
                CheckDesignAttributes(p, attributes, DA_Method, x->returnType); CheckRawListAttribute(p, attributes, DA_Method, NULL); CheckRawAddAttribute(p, attributes, x);
                x->attributes = attributes;
                if (FindAttribute(attributes, "RuntimeOnly")) x->body = DesignGuard(p, x->body, FindAttribute(attributes, "RuntimeOnly")->line, false, x->returnType);
                else if (FindAttribute(attributes, "DesignOnly")) x->body = DesignGuard(p, x->body, FindAttribute(attributes, "DesignOnly")->line, true, x->returnType);
                m = (FcStmt*)x;
                break;
            }
            case SK_ConstructorDecl: {
                FcConstructorDecl* x = (FcConstructorDecl*)fcNodeDup(p->ctx, m, sizeof *x);
                CheckDesignAttributes(p, attributes, DA_Constructor, NULL); CheckRawListAttribute(p, attributes, DA_Constructor, NULL); CheckRawAddAttribute(p, attributes, NULL);
                x->attributes = attributes;
                if (FindAttribute(attributes, "RuntimeOnly")) x->body = DesignGuard(p, x->body, FindAttribute(attributes, "RuntimeOnly")->line, false, NULL);
                m = (FcStmt*)x;
                break;
            }
            case SK_FieldDecl: { FcFieldDecl* x = (FcFieldDecl*)fcNodeDup(p->ctx, m, sizeof *x); CheckDesignAttributes(p, attributes, DA_Field, NULL); CheckRawListAttribute(p, attributes, DA_Field, x); CheckRawAddAttribute(p, attributes, NULL); x->attributes = attributes; m = (FcStmt*)x; break; }
            case SK_PropertyDecl: { FcPropertyDecl* x = (FcPropertyDecl*)fcNodeDup(p->ctx, m, sizeof *x); CheckDesignAttributes(p, attributes, DA_Property, NULL); CheckRawListAttribute(p, attributes, DA_Property, NULL); CheckRawAddAttribute(p, attributes, NULL); x->attributes = attributes; m = (FcStmt*)x; break; }
            default: break;
        }
        LA(p, withAttributes, m);
    }
    return withAttributes;
}

static FcStmt* WithOverride(FcParser* p, FcStmt* member, bool isOverride) {
    FcMethodDecl* m;
    if (!isOverride || member->kind != SK_MethodDecl) return member;
    m = (FcMethodDecl*)fcNodeDup(p->ctx, member, sizeof *m);
    m->isOverride = true;
    return (FcStmt*)m;
}

static FcStmt* ParseConstructor(FcParser* p, FcAccess access);
static FcStmt* ParseDestructor(FcParser* p);
static FcStmt* ParseOperatorMember(FcParser* p, int line, FcTypeRef* returnType);
static FcList* TryParseSpecialization(FcParser* p, bool isStatic);
static const char* SpecializedName(FcParser* p, const char* name, FcList* specTypes);

static FcList* ParseClassMemberWithAccess(FcParser* p, int line, bool* explicitAccess);

/* a member and whether its access was written (accessExplicit of its declarations; the backing field of an auto-property is private as written) */

static FcList* ParseClassMemberAfterAttributes(FcParser* p, int line) {
    bool explicitAccess = false;
    FcList* result = ParseClassMemberWithAccess(p, line, &explicitAccess);
    int i;
    for (i = 0; i < result->count; i++) {
        FcStmt* m = (FcStmt*)result->items[i];
        switch (m->kind) {
            case SK_MethodDecl: ((FcMethodDecl*)m)->accessExplicit = explicitAccess; break;
            case SK_PropertyDecl: ((FcPropertyDecl*)m)->accessExplicit = explicitAccess; break;
            case SK_ConstructorDecl: ((FcConstructorDecl*)m)->accessExplicit = explicitAccess; break;
            case SK_FieldDecl: ((FcFieldDecl*)m)->accessExplicit = explicitAccess || fcStartsWith(((FcFieldDecl*)m)->name, "_Auto"); break;
            default: break;
        }
    }
    return result;
}

static FcList* ParseClassMemberWithAccess(FcParser* p, int line, bool* explicitAccess) {
    FcAccess access;
    FcToken* overrideToken;
    bool isOverride, isStatic, isReadonly;
    FcTypeRef* type = NULL;
    const char* name;
    FcList* specTypes;
    FcList* methodTypeParamNames;
    FcList* arrayRanks;
    FcExpr* initializer = NULL;
    if (Check(p, TT_Override) && (PeekAt(p, 1)->type == TT_Public || PeekAt(p, 1)->type == TT_Private || PeekAt(p, 1)->type == TT_Protected))
        Error(p, S(p, "The access modifier comes first: '%s override ...'", PeekAt(p, 1)->lexeme), Peek(p));
    *explicitAccess = Check(p, TT_Public) || Check(p, TT_Private) || Check(p, TT_Protected);
    access = ParseOptionalAccessModifier(p);
    overrideToken = Check(p, TT_Override) ? Advance(p) : NULL;
    isOverride = overrideToken != NULL;
    if (Check(p, TT_Construct)) {
        if (isOverride) Error(p, "A constructor is not inherited - it cannot be 'override'", overrideToken);
        return L1(p, ParseConstructor(p, *explicitAccess ? access : ACC_Public));
    }
    if (Check(p, TT_Destruct)) {
        if (isOverride) Error(p, "A destructor does not replace the one of the base class (both run) - it cannot be 'override'", overrideToken);
        return L1(p, ParseDestructor(p));
    }
    /* (an operator is public: its access is not written - `public` before it is allowed and changes nothing) */
    if (Check(p, TT_Operator)) { *explicitAccess = true; return L1(p, WithOverride(p, ParseOperatorMember(p, line, NULL), isOverride)); }
    if (TypeThenOperatorAhead(p)) {
        FcTypeRef* operatorType = ParseTypeRef(p, true);
        *explicitAccess = true;
        return L1(p, WithOverride(p, ParseOperatorMember(p, line, operatorType), isOverride));
    }
    isStatic = Match(p, TT_Static);
    if (Check(p, TT_Identifier) && streq(Peek(p)->lexeme, "inline") && PeekAt(p, 1)->type == TT_Identifier && streq(PeekAt(p, 1)->lexeme, "c") && !PeekAt(p, 1)->newlineBefore
        && PeekAt(p, 2)->type != TT_Assign) {
        if (isOverride) Error(p, "An 'inline c' method is static - it cannot be 'override'", overrideToken);
        return L1(p, ParseInlineCMethod(p, access));
    }
    if (isOverride && isStatic) Error(p, "A static member belongs to its class and is not inherited - it cannot be 'override'", overrideToken);
    if (!isOverride && Check(p, TT_Override))
        Error(p, "'static' and 'override' do not go together: a static member belongs to its class and is not inherited", Peek(p));
    isReadonly = Match(p, TT_Readonly);
    if (isOverride && isReadonly) Error(p, "A field cannot be 'override' - only methods, properties and operators replace inherited ones", overrideToken);
    if (Check(p, TT_Var)) {
        Advance(p);
        type = newTypeRef(p, "var", FC_NULL_INT, 0);
        type->namespaces = CurrentNamespaces(p);
    } else if (NextLooksLikeTypeThenName(p)) type = ParseTypeRef(p, true);
    name = Expect(p, TT_Identifier, "Expected a field or method name")->lexeme;
    if ((specTypes = TryParseSpecialization(p, isStatic)) != NULL) {
        FcList* specParms;
        FcBlockStmt* specBody;
        if (isReadonly) Error(p, "'readonly' is only valid for fields, not for methods", Peek(p));
        if (!Check(p, TT_LParen)) Error(p, "A specialization '<...>' must be followed by a parameter list '(...)'", Peek(p));
        specParms = ParseParamList(p, true);
        specBody = ParseBlock(p);
        return L1(p, FC_NEW(C_, FcMethodDecl, .h = {SK_MethodDecl, p->sourceIndex, line}, .returnType = type, .name = SpecializedName(p, name, specTypes), .params = specParms,
            .body = specBody, .access = access, .isOverride = isOverride, .specialization = specTypes));
    }
    methodTypeParamNames = Check(p, TT_Lt) ? ParseOptionalTypeParamNames(p) : L(p);
    if (Check(p, TT_LParen)) {
        FcList* parms;
        FcList* methodTypeParams;
        FcList* receiverWhere = NULL;
        FcBlockStmt* body;
        if (isReadonly) Error(p, "'readonly' is only valid for fields, not for methods", Peek(p));
        parms = ParseParamList(p, true);
        if (p->ownerTypeParams && !isStatic) {
            /* (a method may ask something of the type parameters of its class - `public T Sum() where T is of float` -, the ones its own do not hide) */
            FcList* names = fcListCopy(p->ctx, methodTypeParamNames);
            FcList* all;
            int q;
            for (q = 0; q < p->ownerTypeParams->count; q++) if (!fcListHasStr(methodTypeParamNames, (const char*)p->ownerTypeParams->items[q])) LA(p, names, p->ownerTypeParams->items[q]);
            all = ParseWhereClauses(p, names, line);
            methodTypeParams = L(p);
            for (q = 0; q < all->count; q++) {
                if (q < methodTypeParamNames->count) { LA(p, methodTypeParams, all->items[q]); continue; }
                if (((FcTypeParam*)all->items[q])->constraintGroups->count == 0) continue;
                if (receiverWhere == NULL) receiverWhere = L(p);
                LA(p, receiverWhere, all->items[q]);
            }
        } else methodTypeParams = ParseWhereClauses(p, methodTypeParamNames, line);
        body = ParseBlock(p);
        return L1(p, FC_NEW(C_, FcMethodDecl, .h = {SK_MethodDecl, p->sourceIndex, line}, .returnType = type, .name = name, .params = parms, .body = body,
            .typeParams = methodTypeParamNames->count > 0 ? methodTypeParams : NULL, .access = access, .isStatic = isStatic, .isOverride = isOverride, .receiverWhere = receiverWhere));
    }
    if (methodTypeParamNames->count > 0) Error(p, "A generic type parameter head '<...>' must be followed by a parameter list '(...)'", Peek(p));
    if (type && Check(p, TT_Colon) && PeekAt(p, 1)->type == TT_Identifier
        && (PeekAt(p, 1 + CombinedUnitLengthAt(p, 1))->type == TT_LBrace
            || (streq(PeekAt(p, 1)->lexeme, "any") && PeekAt(p, 2)->type == TT_Identifier && PeekAt(p, 2 + CombinedUnitLengthAt(p, 2))->type == TT_LBrace))) {
        Advance(p);
        type = copyTypeRef(p, type);
        type->unit = ParseUnitName(p);
    }
    if (Check(p, TT_LBrace)) {
        FcList* property;
        int i;
        if (isReadonly) Error(p, "'readonly' is not valid for properties - a property without 'set' is already read-only", Peek(p));
        property = ParsePropertyBody(p, line, type, name, access, isStatic);
        if (isOverride)
            for (i = 0; i < property->count; i++)
                if (((FcStmt*)property->items[i])->kind == SK_PropertyDecl) {
                    FcPropertyDecl* pd = (FcPropertyDecl*)fcNodeDup(p->ctx, property->items[i], sizeof(FcPropertyDecl));
                    pd->isOverride = true;
                    property->items[i] = pd;
                }
        return property;
    }
    if (isOverride) Error(p, "A field cannot be 'override' - only methods, properties and operators replace inherited ones", overrideToken);
    if (type && type->arrayRank > 0)
        Error(p, "An array field is written with the brackets after the name ('int values[]'); 'int[]' as a type only exists as the return type of a method or property", Previous(p));
    arrayRanks = ParseArrayRanks(p);
    if (Match(p, TT_Colon)) {
        const char* unitName = ParseUnitName(p);
        if (type) { type = copyTypeRef(p, type); type->unit = unitName; }
        else { type = newTypeRef(p, "var", FC_NULL_INT, 0); type->namespaces = CurrentNamespaces(p); type->unit = unitName; }
    }
    if (Match(p, TT_Assign)) initializer = ParseExpression(p);
    ExpectStatementTerminator(p);
    return L1(p, FC_NEW(C_, FcFieldDecl, .h = {SK_FieldDecl, p->sourceIndex, line}, .type = type, .arrayRanks = arrayRanks, .name = name, .initializer = initializer,
        .isReadonly = isReadonly, .access = access, .isStatic = isStatic));
}

static FcList* TryParseSpecialization(FcParser* p, bool isStatic) {
    bool anyFirst = PeekAt(p, 1)->type == TT_Identifier && streq(PeekAt(p, 1)->lexeme, "any") && (PeekAt(p, 2)->type == TT_Comma || PeekAt(p, 2)->type == TT_Gt);
    FcToken* ltToken;
    FcList* specTypes = L(p);
    bool allAny = true;
    int i;
    if (!Check(p, TT_Lt) || (!anyFirst && (!IsTypeKeywordAt(p, 1) || PeekAt(p, 1)->type == TT_Class || PeekAt(p, 1)->type == TT_Undefined))) return NULL;
    ltToken = Advance(p);
    do {
        FcTypeRef* specType = ParseTypeRef(p, false);
        const char* b = specType->baseName;
        if (specType->bitWidth != FC_NULL_INT || specType->unit || specType->nonNull
            || !(streq(b, "int") || streq(b, "float") || streq(b, "bool") || streq(b, "char") || streq(b, "string") || streq(b, "byte") || streq(b, "word") || streq(b, "any")))
            Error(p, "A specialization names plain types (int, float, bool, char, string, byte, word) or 'any' - no width, unit or 'defined'", ltToken);
        LA(p, specTypes, specType);
    } while (Match(p, TT_Comma));
    Expect(p, TT_Gt, "Expected '>' after the types of a specialization");
    for (i = 0; i < specTypes->count; i++) if (!streq(((FcTypeRef*)specTypes->items[i])->baseName, "any")) allAny = false;
    if (allAny) Error(p, "A specialization fixes at least one type argument ('any' leaves one open)", ltToken);
    if (isStatic) Error(p, "A specialization is chosen by the type arguments of the object - a static method has none", ltToken);
    return specTypes;
}

static const char* SpecializedName(FcParser* p, const char* name, FcList* specTypes) {
    FcBuf b = {0};
    int i;
    fcBufStr(&b, name);
    fcBufChar(&b, '<');
    for (i = 0; i < specTypes->count; i++) { if (i) fcBufChar(&b, ','); fcBufStr(&b, ((FcTypeRef*)specTypes->items[i])->baseName); }
    fcBufChar(&b, '>');
    return fcBufDone(p->ctx, &b);
}

static const char* ParseOperatorSymbol(FcParser* p);

static FcStmt* ParseOperatorMember(FcParser* p, int line, FcTypeRef* returnType) {
    const char* symbol;
    FcList* specTypes;
    FcList* parms;
    const char* internalName;
    FcBlockStmt* body;
    Expect(p, TT_Operator, "Expected 'operator'");
    symbol = ParseOperatorSymbol(p);
    specTypes = TryParseSpecialization(p, false);
    parms = ParseParamList(p, false);
    if (streq(symbol, "[]")) {
        if (parms->count == 1) internalName = "GetIndex";
        else if (parms->count == 2) internalName = "SetIndex";
        else Error(p, "'operator[]' needs either 1 parameter (read access: index) or 2 parameters (write access: index, value)", Peek(p));
    } else internalName = S(p, "operator%s", symbol);
    if (!streq(symbol, "[]") && parms->count != 1)
        Error(p, S(p, "'operator%s' needs exactly 1 parameter (the right operand - 'this' is the left one)", symbol), Peek(p));
    body = ParseBlock(p);
    if (specTypes)
        return (FcStmt*)FC_NEW(C_, FcMethodDecl, .h = {SK_MethodDecl, p->sourceIndex, line}, .returnType = returnType, .name = SpecializedName(p, internalName, specTypes),
            .params = parms, .body = body, .specialization = specTypes);
    return (FcStmt*)FC_NEW(C_, FcMethodDecl, .h = {SK_MethodDecl, p->sourceIndex, line}, .returnType = returnType, .name = internalName, .params = parms, .body = body);
}

static const char* ParseOperatorSymbol(FcParser* p) {
    if (Match(p, TT_LBracket)) { Expect(p, TT_RBracket, "Expected ']' after 'operator['"); return "[]"; }
    if (Check(p, TT_Lt) && PeekAt(p, 1)->type == TT_Lt) { Advance(p); Advance(p); return "<<"; }
    if (Check(p, TT_Gt) && PeekAt(p, 1)->type == TT_Gt && PeekAt(p, 2)->type == TT_Gt) { Advance(p); Advance(p); Advance(p); return ">>>"; }
    if (Check(p, TT_Gt) && PeekAt(p, 1)->type == TT_Gt) { Advance(p); Advance(p); return ">>"; }
    if (Match(p, TT_Plus)) return "+";
    if (Match(p, TT_Minus)) return "-";
    if (Match(p, TT_Star)) return "*";
    if (Match(p, TT_Slash)) return "/";
    if (Match(p, TT_Percent)) return "%";
    if (Match(p, TT_Caret)) return "^";
    if (Match(p, TT_Amp)) return "&";
    if (Match(p, TT_Pipe)) return "|";
    if (Match(p, TT_Hash)) return "#";
    if (Match(p, TT_Eq)) return "==";
    if (Match(p, TT_NotEq)) return "!=";
    if (Match(p, TT_LtEq)) return "<=";
    if (Match(p, TT_GtEq)) return ">=";
    if (Match(p, TT_Lt)) return "<";
    if (Match(p, TT_Gt)) return ">";
    Error(p, "Expected an overloadable operator after 'operator' ('[]', '+', '-', '*', '/', '%', '^', '&', '|', '#', '<<', '>>', '==', '!=', '<', '<=', '>', '>=')", Peek(p));
}

static FcStmt* ParseConstructor(FcParser* p, FcAccess access) {
    int line = Peek(p)->line;
    FcList* parms;
    FcList* baseArgs = NULL;
    Expect(p, TT_Construct, "Expected 'construct'");
    parms = ParseParamList(p, true);
    if (Match(p, TT_Colon)) {
        Expect(p, TT_Base, "Expected 'base' after ':' in the constructor");
        baseArgs = ParseArgList(p, NULL, false);
    }
    return (FcStmt*)FC_NEW(C_, FcConstructorDecl, .h = {SK_ConstructorDecl, p->sourceIndex, line}, .params = parms, .baseArgs = baseArgs, .body = ParseBlock(p), .access = access);
}

static FcStmt* ParseDestructor(FcParser* p) {
    int line = Peek(p)->line;
    Expect(p, TT_Destruct, "Expected 'destruct'");
    Expect(p, TT_LParen, "Expected '(' after 'destruct'");
    Expect(p, TT_RParen, "'destruct' takes no parameters");
    return (FcStmt*)FC_NEW(C_, FcDestructorDecl, .h = {SK_DestructorDecl, p->sourceIndex, line}, .body = ParseBlock(p));
}

static FcLambdaParam* ParseOneParam(FcParser* p, bool allowRef) {
    bool byRef = false;
    FcTypeRef* type = NULL;
    const char* pname;
    FcList* arrayRanks;
    FcExpr* defaultValue = NULL;
    if (Check(p, TT_Identifier) && streq(Peek(p)->lexeme, "ref")) {
        FcTokenType t = PeekAt(p, 1)->type;
        if (!(t == TT_Comma || t == TT_RParen || t == TT_Assign || t == TT_Colon || t == TT_LBracket)) {
            if (!allowRef) Error(p, "'ref' parameters are only possible in methods, constructors and lambdas", Peek(p));
            Advance(p);
            byRef = true;
        }
    }
    if (Check(p, TT_Var)) {
        Advance(p);
        type = newTypeRef(p, "var", FC_NULL_INT, 0);
        type->namespaces = CurrentNamespaces(p);
    } else if (NextLooksLikeTypeThenName(p)) type = ParseTypeRef(p, false);
    pname = Expect(p, TT_Identifier, "Expected a parameter name")->lexeme;
    arrayRanks = ParseArrayRanks(p);
    if (Match(p, TT_Colon)) {
        const char* unitName = ParseUnitName(p);
        if (type) { type = copyTypeRef(p, type); type->unit = unitName; }
        else { type = newTypeRef(p, "var", FC_NULL_INT, 0); type->namespaces = CurrentNamespaces(p); type->unit = unitName; }
    }
    if (Match(p, TT_Assign)) {
        if (byRef) Error(p, "A 'ref' parameter cannot have a default value", Previous(p));
        defaultValue = ParseExpression(p);
    }
    return newParam(p, pname, type, arrayRanks, defaultValue, byRef);
}

static FcList* ParseParamList(FcParser* p, bool allowRef) {
    FcList* parms = L(p);
    Expect(p, TT_LParen, "Expected '('");
    if (!Check(p, TT_RParen)) {
        do { LA(p, parms, ParseOneParam(p, allowRef)); } while (Match(p, TT_Comma));
    }
    Expect(p, TT_RParen, "Expected ')' after the parameter list");
    return parms;
}

static bool NoExpressionStart(FcTokenType t) {
    return t == TT_Plus || t == TT_Star || t == TT_Slash || t == TT_Percent || t == TT_Caret || t == TT_Pipe || t == TT_Hash
        || t == TT_And || t == TT_Or || t == TT_Eq || t == TT_NotEq || t == TT_Lt || t == TT_LtEq || t == TT_Gt || t == TT_GtEq
        || t == TT_Assign || t == TT_Question || t == TT_Dot || t == TT_DotDot || t == TT_Arrow || t == TT_Is
        || t == TT_RBracket || t == TT_RBrace || t == TT_Semicolon;
}

static bool IsNamedArgumentStart(FcParser* p) {
    FcToken* colon;
    FcToken* after;
    bool adjacent;
    if (!Check(p, TT_Identifier) || PeekAt(p, 1)->type != TT_Colon || PeekAt(p, 1)->line != Peek(p)->line) return false;
    colon = PeekAt(p, 1);
    after = PeekAt(p, 2);
    if (after->type == TT_Colon || after->type == TT_RParen || after->type == TT_Comma || after->type == TT_Eof) return false;
    if (NoExpressionStart(after->type) || IsOperatorAt(p, 2)) return false;
    if (after->type == TT_Bang) {
        FcToken* negated = PeekAt(p, 3);
        if (negated->type == TT_RParen || negated->type == TT_Comma || negated->type == TT_Eof || negated->type == TT_Colon || negated->type == TT_Minus
            || NoExpressionStart(negated->type) || IsOperatorAt(p, 3) || IsTypeKeywordAt(p, 3)) return false;
    }
    adjacent = after->line == colon->line && after->column == colon->column + 1 && !after->newlineBefore;
    return !(adjacent && (after->type == TT_Identifier || IsCustomUnitWordAt(p, 2)));
}

static FcList* ParseArgList(FcParser* p, FcList** namesOut, bool allowNames) {
    FcList* args = L(p);
    FcList* names = NULL;
    int i;
    Expect(p, TT_LParen, "Expected '('");
    if (!Check(p, TT_RParen)) {
        do {
            if (IsNamedArgumentStart(p)) {
                FcToken* nameTok = Advance(p);
                if (!allowNames) Error(p, "Named arguments are not possible here", nameTok);
                Advance(p);
                if (!names) { names = L(p); for (i = 0; i < args->count; i++) LA(p, names, NULL); }
                for (i = 0; i < names->count; i++)
                    if (names->items[i] && streq((const char*)names->items[i], nameTok->lexeme)) Error(p, S(p, "The argument '%s' is named twice", nameTok->lexeme), nameTok);
                LA(p, names, nameTok->lexeme);
                LA(p, args, ParseExpression(p));
                continue;
            }
            if (names) Error(p, "A positional argument cannot follow a named one", Peek(p));
            LA(p, args, ParseExpression(p));
        } while (Match(p, TT_Comma));
    }
    Expect(p, TT_RParen, "Expected ')' after the argument list");
    if (namesOut) *namesOut = names;
    return args;
}

/* ---- expressions (precedence from low to high) ---- */
static FcExpr* ParseAssignment(FcParser* p);
static FcExpr* ParseExpression(FcParser* p) { return ParseAssignment(p); }

static FcBinaryOp CompoundOperator(FcTokenType t) {
    switch (t) {
        case TT_PlusAssign: return BOP_Add;
        case TT_MinusAssign: return BOP_Sub;
        case TT_StarAssign: return BOP_Mul;
        case TT_SlashAssign: return BOP_Div;
        case TT_PercentAssign: return BOP_Mod;
        case TT_CaretAssign: return BOP_Power;
        case TT_AmpAssign: return BOP_BitAnd;
        case TT_PipeAssign: return BOP_BitOr;
        case TT_HashAssign: return BOP_BitXor;
        case TT_ShlAssign: return BOP_ShiftLeft;
        case TT_ShrAssign: return BOP_ShiftRight;
        case TT_UShrAssign: return BOP_ShiftRightLogical;
        default: return BOP__NONE;
    }
}

static bool IsPlainTarget(FcExpr* e) {
    switch (e->kind) {
        case EK_IdentifierExpr: case EK_ThisExpr: case EK_BaseExpr: case EK_LiteralExpr: return true;
        case EK_MemberExpr: return IsPlainTarget(((FcMemberExpr*)e)->target);
        case EK_IndexExpr: return IsPlainTarget(((FcIndexExpr*)e)->target) && IsPlainTarget(((FcIndexExpr*)e)->index);
        case EK_BinaryExpr: return IsPlainTarget(((FcBinaryExpr*)e)->left) && IsPlainTarget(((FcBinaryExpr*)e)->right);
        case EK_UnaryExpr: return IsPlainTarget(((FcUnaryExpr*)e)->operand);
        default: return false;
    }
}

static bool IsAssignTarget(FcExpr* e) {
    return e->kind == EK_IdentifierExpr || e->kind == EK_MemberExpr || e->kind == EK_IndexExpr || (e->kind == EK_UnaryExpr && ((FcUnaryExpr*)e)->op == UOP_Dereference);
}

/* `x! = y`, `x$ += y` (docs/spec/TYPING.md 4.2.1 "A cast on the left"): the cast to the type of the target, applied to what goes into it - `x = y!`, `x = (x + y)$` */
static FcExpr* CastLeft(FcParser* p, FcExpr** left, char* cast) {
    FcTypeCoerceExpr* tc = (FcTypeCoerceExpr*)*left;
    *cast = 0;
    if ((*left)->kind != EK_TypeCoerceExpr || tc->targetClass != NULL || tc->targetTypeKeyword >= 0 || tc->width != 0 || !IsAssignTarget(tc->operand)) return NULL;
    if (!(Check(p, TT_Assign) || CompoundOperator(Peek(p)->type) != BOP__NONE)) return NULL;
    *cast = tc->cut ? '$' : '!';
    *left = tc->operand;
    return (FcExpr*)tc;
}
static FcExpr* CastValue(FcParser* p, FcExpr* value, int line, char cast) {
    if (cast == 0) return value;
    return (FcExpr*)FC_NEW(C_, FcTypeCoerceExpr, .h = {EK_TypeCoerceExpr, line}, .operand = value, .targetTypeKeyword = -1, .cut = cast == '$');
}
static FcExpr* CastAssign(FcExpr* assign, char cast) { ((FcAssignExpr*)assign)->cast = cast; return assign; }

static FcExpr* ParseAssignment(FcParser* p) { return ParseAssignmentRest(p, ParseConditional(p)); }
static FcExpr* ParseAssignmentRest(FcParser* p, FcExpr* left) {
    FcBinaryOp op;
    char cast = 0;
    if (LineContinues(p)) CastLeft(p, &left, &cast);
    if (LineContinues(p) && Check(p, TT_Assign)) {
        int line;
        FcExpr* value;
        Advance(p);
        line = Previous(p)->line;
        value = ParseAssignment(p);
        if (IsAssignTarget(left)) return CastAssign(mkAssign(p, line, left, CastValue(p, value, line, cast)), cast);
        Error(p, "Invalid assignment target", Previous(p));
    }
    if (LineContinues(p) && Check(p, TT_QuestionQuestionAssign)) {
        /* `a ?\?= b` is `a ?? (a = b)`: a is evaluated twice (only when it is undefined), so it must not have effects of its own */
        FcToken* opTok = Advance(p);
        FcExpr* value = ParseAssignment(p);
        if (!IsAssignTarget(left)) Error(p, "Invalid assignment target", opTok);
        if (!IsPlainTarget(left))
            Error(p, S(p, "The target of '%s' must not contain a call, '++', '--' or an assignment (write the assignment out)", opTok->lexeme), opTok);
        return mkBinary(p, opTok->line, BOP_Coalesce, left, mkAssign(p, opTok->line, left, value));
    }
    if (LineContinues(p) && (op = CompoundOperator(Peek(p)->type)) != BOP__NONE) {
        FcToken* opTok = Advance(p);
        FcExpr* value = ParseAssignment(p);
        if (!IsAssignTarget(left)) Error(p, "Invalid assignment target", opTok);
        if (!IsPlainTarget(left))
            Error(p, S(p, "The target of '%s' must not contain a call, '++', '--' or an assignment (write the assignment out)", opTok->lexeme), opTok);
        value = mkBinary(p, opTok->line, op, left, value);
        ((FcBinaryExpr*)value)->checked = cast != '$' && (op == BOP_Add || op == BOP_Sub || op == BOP_Mul || op == BOP_Div || op == BOP_Power);
        return CastAssign(mkAssign(p, opTok->line, left, CastValue(p, value, opTok->line, cast)), cast);
    }
    return left;
}

static FcExpr* ParseOr(FcParser* p);

/* `a ?? b` (null-coalescing, as in C#): below `||`, above `?:`, right-associative (`a ?? b ?? c` is `a ?? (b ?? c)`) */
static FcExpr* ParseCoalesce(FcParser* p) { return ParseCoalesceRest(p, ParseOr(p)); }
static FcExpr* ParseCoalesceRest(FcParser* p, FcExpr* left) {
    int line;
    FcExpr* right;
    if (!(LineContinues(p) && Check(p, TT_QuestionQuestion))) return left;
    line = Advance(p)->line;
    right = ParseCoalesce(p);
    return mkBinary(p, line, BOP_Coalesce, left, right);
}

static FcExpr* ParseConditional(FcParser* p) { return ParseConditionalRest(p, ParseCoalesce(p)); }
static FcExpr* ParseConditionalRest(FcParser* p, FcExpr* condition) {
    int line, savedSuppress;
    FcExpr* then;
    FcExpr* otherwise;
    if (!(LineContinues(p) && Check(p, TT_Question))) return condition;
    line = Advance(p)->line;
    savedSuppress = p->suppressColonPostfixAtDepth;
    p->suppressColonPostfixAtDepth = p->bracketDepth;
    pPushCleanup(p, CL_SUPPRESS_COLON, savedSuppress, false, NULL);
    then = ParseConditional(p);
    pPopCleanup(p);
    p->suppressColonPostfixAtDepth = savedSuppress;
    Expect(p, TT_Colon, "Expected ':' in 'condition ? a : b'");
    otherwise = ParseConditional(p);
    return (FcExpr*)FC_NEW(C_, FcConditionalExpr, .h = {EK_ConditionalExpr, line}, .condition = condition, .then = then, .otherwise = otherwise);
}

static FcExpr* ParseAnd(FcParser* p);
static FcExpr* ParseBitwiseOr(FcParser* p);
static FcExpr* ParseBitwiseXor(FcParser* p);
static FcExpr* ParseBitwiseAnd(FcParser* p);
static FcExpr* ParseEquality(FcParser* p);
static FcExpr* ParseRelationalOrIs(FcParser* p);
static FcExpr* ParseRange(FcParser* p);
static FcExpr* ParseAdditive(FcParser* p);
static FcExpr* ParseMultiplicative(FcParser* p);
static FcExpr* ParsePower(FcParser* p);

static FcExpr* ParseOr(FcParser* p) {
    FcExpr* left = ParseAnd(p);
    while (LineContinues(p) && Check(p, TT_Or)) { int line = Advance(p)->line; FcExpr* r = ParseAnd(p); left = mkBinary(p, line, BOP_Or, left, r); }
    return left;
}
static FcExpr* ParseAnd(FcParser* p) {
    FcExpr* left = ParseBitwiseOr(p);
    while (LineContinues(p) && Check(p, TT_And)) { int line = Advance(p)->line; FcExpr* r = ParseBitwiseOr(p); left = mkBinary(p, line, BOP_And, left, r); }
    return left;
}
static FcExpr* ParseBitwiseOr(FcParser* p) {
    FcExpr* left = ParseBitwiseXor(p);
    while (LineContinues(p) && Check(p, TT_Pipe)) { int line = Advance(p)->line; FcExpr* r = ParseBitwiseXor(p); left = mkBinary(p, line, BOP_BitOr, left, r); }
    return left;
}
static FcExpr* ParseBitwiseXor(FcParser* p) {
    FcExpr* left = ParseBitwiseAnd(p);
    while (LineContinues(p) && Check(p, TT_Hash)) { int line = Advance(p)->line; FcExpr* r = ParseBitwiseAnd(p); left = mkBinary(p, line, BOP_BitXor, left, r); }
    return left;
}
static FcExpr* ParseBitwiseAnd(FcParser* p) {
    FcExpr* left = ParseEquality(p);
    while (LineContinues(p) && Check(p, TT_Amp)) { int line = Advance(p)->line; FcExpr* r = ParseEquality(p); left = mkBinary(p, line, BOP_BitAnd, left, r); }
    return left;
}
static FcExpr* ParseEquality(FcParser* p) {
    FcExpr* left = ParseRelationalOrIs(p);
    while (LineContinues(p) && (Check(p, TT_Eq) || Check(p, TT_NotEq))) {
        FcToken* opTok = Advance(p);
        FcBinaryOp op = opTok->type == TT_Eq ? BOP_Eq : BOP_NotEq;
        FcExpr* r = ParseRelationalOrIs(p);
        left = mkBinary(p, opTok->line, op, left, r);
    }
    return left;
}
static FcExpr* ParseRange(FcParser* p) {
    FcExpr* left = ParseShift(p);
    if (LineContinues(p) && Check(p, TT_DotDot)) {
        int line = Advance(p)->line;
        FcExpr* to = ParseShift(p);
        left = (FcExpr*)FC_NEW(C_, FcRangeExpr, .h = {EK_RangeExpr, line}, .from = left, .to = to);
    }
    return left;
}

static FcExpr* ParseRelationalOrIs(FcParser* p) {
    FcExpr* left = ParseRange(p);
    while (LineContinues(p)) {
        if (Check(p, TT_Lt) || Check(p, TT_LtEq) || Check(p, TT_Gt) || Check(p, TT_GtEq)) {
            FcToken* opTok = Advance(p);
            FcBinaryOp op = opTok->type == TT_Lt ? BOP_Lt : opTok->type == TT_LtEq ? BOP_LtEq : opTok->type == TT_Gt ? BOP_Gt : BOP_GtEq;
            FcExpr* r = ParseRange(p);
            left = mkBinary(p, opTok->line, op, left, r);
        } else if (CheckWord(p, "is", 0)) {
            int line = Advance(p)->line;
            if (Match(p, TT_In)) {
                const char* unitName = IsCustomUnitWordAt(p, 0) ? Advance(p)->lexeme : Expect(p, TT_Identifier, "Expected a unit name after 'is in'")->lexeme;
                left = (FcExpr*)FC_NEW(C_, FcIsInExpr, .h = {EK_IsInExpr, line}, .operand = left, .unitName = unitName);
            } else if (GenericAhead(p, 0)) {
                /* `x is generic List`, `if (x is generic List l)` (DECISIONS Nachtrag 21.12.2026 (7)): an object of the generic class, whatever its type
                 * arguments - the test `is of List<int>` without them */
                FcTypeRef* t;
                const char* typeName;
                Advance(p);
                typeName = ParseTypeAnnotationName(p);
                if (Check(p, TT_Lt) && TokensTouch(Previous(p), Peek(p)) && TypeArgListEnd(p, 0) > 0)
                    Error(p, S(p, "'is generic %s' tests for a %s with whatever type arguments - it names none: write 'is generic %s' or 'is of %s<...>'", typeName, typeName, typeName, typeName), Peek(p));
                t = newTypeRef(p, typeName, FC_NULL_INT, 0);
                t->namespaces = CurrentNamespaces(p);
                t->anyArgs = true;
                left = (FcExpr*)FC_NEW(C_, FcIsOfExpr, .h = {EK_IsOfExpr, line}, .operand = left, .typeRef = t);
                if (Check(p, TT_Identifier) && !Peek(p)->newlineBefore && !CheckWord(p, "is", 0) && !IsUntilClause(p)) {
                    const FcToken* nameTok = Advance(p);
                    FcPattern* pat = (FcPattern*)fcAlloc(p->ctx, sizeof *pat);
                    if (p->patternCond == 0)
                        Error(p, S(p, "The pattern '... is generic %s %s' declares '%s': it stands only in the condition of an 'if' or a 'while'", typeName, nameTok->lexeme, nameTok->lexeme), nameTok);
                    ((FcIsOfExpr*)left)->bindName = nameTok->lexeme;
                    pat->e = (FcIsOfExpr*)left; pat->tok = nameTok;
                    LA(p, p->patterns, pat);
                }
            } else if (MatchWord(p, "of")) {
                const char* typeName;
                FcTypeRef* t;
                if (ParenLambdaTypeAhead(p)) {
                    /* `x is of (int lambda<string>) l` (DECISIONS Nachtrag 21.12.2026 (6)): the test of the cast `x!(int lambda<string>)` - its whole type */
                    t = ParseParenLambdaType(p);
                    left = (FcExpr*)FC_NEW(C_, FcIsOfExpr, .h = {EK_IsOfExpr, line}, .operand = left, .typeRef = t);
                    if (Check(p, TT_Identifier) && !Peek(p)->newlineBefore && !CheckWord(p, "is", 0) && !IsUntilClause(p)) {
                        const FcToken* nameTok = Advance(p);
                        FcPattern* pat = (FcPattern*)fcAlloc(p->ctx, sizeof *pat);
                        if (p->patternCond == 0)
                            Error(p, S(p, "The pattern '... is of (...) %s' declares '%s': it stands only in the condition of an 'if' or a 'while'", nameTok->lexeme, nameTok->lexeme), nameTok);
                        ((FcIsOfExpr*)left)->bindName = nameTok->lexeme;
                        pat->e = (FcIsOfExpr*)left; pat->tok = nameTok;
                        LA(p, p->patterns, pat);
                    }
                    continue;
                }
                if (FrozenAhead(p, 0)) {   /* (`x is of frozen int[] a`) */
                    t = ParseFrozenTypeRef(p, true);
                    typeName = S(p, "frozen %s[]", t->baseName);
                    goto haveType;
                }
                typeName = ParseTypeAnnotationName(p);
                t = newTypeRef(p, typeName, FC_NULL_INT, 0);
                t->namespaces = CurrentNamespaces(p);
                /* `is of List<int> l`, `is of IEnumerable<string>`, `is of int[] a`, `is of int[8][] a`, `is of Dog[] d` (TYPING 5, the owner's Q7): the test of
                 * the cast - the type arguments right behind the name (no space, closed on the line), the array brackets right behind the type */
                if (Check(p, TT_Lt) && TokensTouch(Previous(p), Peek(p)) && TypeArgListEnd(p, 0) > 0) {
                    t->typeArgs = ParseTypeArgRefs(p);
                    t->typeArgCount = t->typeArgs->count;
                    typeName = S(p, "%s<...>", typeName);
                }
                if ((streq(t->baseName, "int") || streq(t->baseName, "float")) && t->typeArgs == NULL && Check(p, TT_LBracket) && TokensTouch(Previous(p), Peek(p))
                    && PeekAt(p, 1)->type == TT_IntLiteral && PeekAt(p, 2)->type == TT_RBracket) {
                    FcToken* widthTok;
                    Advance(p);
                    widthTok = Advance(p);
                    Advance(p);
                    if (!(widthTok->intValue == 8 || widthTok->intValue == 16 || widthTok->intValue == 32 || widthTok->intValue == 64))
                        Error(p, S(p, "A bit width after 'is of %s' is 8, 16, 32 or 64", t->baseName), widthTok);
                    t->bitWidth = (int)widthTok->intValue;
                    if (!(Check(p, TT_LBracket) && TokensTouch(Previous(p), Peek(p)) && PeekAt(p, 1)->type == TT_RBracket))
                        Error(p, S(p, "'is of %s[%d]' tests an array of that width: write 'is of %s[%d][]' (a single number is tested with 'is of %s')", t->baseName, t->bitWidth,
                            t->baseName, t->bitWidth, t->baseName), Peek(p));
                }
                if (Check(p, TT_LBracket) && TokensTouch(Previous(p), Peek(p)) && PeekAt(p, 1)->type == TT_RBracket) {
                    if (t->typeArgs) Error(p, "An array test names the element's class without type arguments ('is of List[]')", Peek(p));
                    if (streq(t->baseName, "byte")) { t->baseName = "int"; t->bitWidth = 8; t->isUnsigned = true; }
                    t->arrayRank = CastArrayRank(p);
                    typeName = S(p, "%s[]", typeName);
                }
            haveType:
                CastLambdaSignature(p, t);
                left = (FcExpr*)FC_NEW(C_, FcIsOfExpr, .h = {EK_IsOfExpr, line}, .operand = left, .typeRef = t);
                /* the pattern `x is of T y`: a name on the line of the type binds the value where the test succeeds */
                if (Check(p, TT_Identifier) && !Peek(p)->newlineBefore && !CheckWord(p, "is", 0) && !IsUntilClause(p)) {
                    const FcToken* nameTok = Advance(p);
                    FcPattern* pat = (FcPattern*)fcAlloc(p->ctx, sizeof *pat);
                    if (p->patternCond == 0)
                        Error(p, S(p, "The pattern '... is of %s %s' declares '%s': it stands only in the condition of an 'if' or a 'while'", typeName, nameTok->lexeme, nameTok->lexeme), nameTok);
                    if (streq(typeName, "any") || streq(typeName, "class") || streq(typeName, "undefined") || streq(typeName, "lambda"))
                        Error(p, S(p, "A pattern binds a class, an interface, an enum or a value type, not '%s' (test it with 'is of %s' alone)", typeName, typeName), nameTok);
                    ((FcIsOfExpr*)left)->bindName = nameTok->lexeme;
                    pat->e = (FcIsOfExpr*)left; pat->tok = nameTok;
                    LA(p, p->patterns, pat);
                }
            } else if (MatchWord(p, "from")) {
                FcTokenType t1 = PeekAt(p, 1)->type;
                if (Check(p, TT_Identifier) && (streq(Peek(p)->lexeme, "local") || streq(Peek(p)->lexeme, "global")) && !(t1 == TT_Dot || t1 == TT_LParen || t1 == TT_LBracket)) {
                    const char* place = Advance(p)->lexeme;
                    left = (FcExpr*)FC_NEW(C_, FcIsFromExpr, .h = {EK_IsFromExpr, line}, .operand = left, .ownerExpr = mkUndefined(p, line), .place = place);
                } else {
                    FcExpr* owner = ParseShift(p);
                    left = (FcExpr*)FC_NEW(C_, FcIsFromExpr, .h = {EK_IsFromExpr, line}, .operand = left, .ownerExpr = owner);
                }
            } else if (MatchWord(p, "under")) {
                FcExpr* owner = ParseShift(p);
                left = (FcExpr*)FC_NEW(C_, FcIsFromExpr, .h = {EK_IsFromExpr, line}, .operand = left, .ownerExpr = owner, .transitive = true);
            } else if (MatchWord(p, "alive")) {
                /* (`x is alive`, SPEC 6: an IsFromExpr with the place "alive" - no owner, the walkers see the operand; bytecode IsFrom 4) */
                left = (FcExpr*)FC_NEW(C_, FcIsFromExpr, .h = {EK_IsFromExpr, line}, .operand = left, .ownerExpr = mkUndefined(p, line), .place = "alive");
            } else if (CheckWord(p, "temporary", 0) || CheckWord(p, "local", 0) || CheckWord(p, "global", 0)) {
                /* (`x is temporary`, `x is local`, `x is global`, SPEC 6: words only after `is`. local and global ask what `is from local`/`is from global` ask;
                 * temporary is bytecode IsFrom 5. `bare`: the checker refuses a value that has no owner) */
                const char* place = Advance(p)->lexeme;
                left = (FcExpr*)FC_NEW(C_, FcIsFromExpr, .h = {EK_IsFromExpr, line}, .operand = left, .ownerExpr = mkUndefined(p, line), .place = place, .bare = true);
            } else Error(p, "Expected 'in', 'of', 'from', 'under', 'alive', 'temporary', 'local' or 'global' after 'is'", Peek(p));
        } else break;
    }
    return left;
}

static FcExpr* ParseShift(FcParser* p) {
    FcExpr* left = ParseAdditive(p);
    while (LineContinues(p)) {
        if (Check(p, TT_Lt) && PeekAt(p, 1)->type == TT_Lt) {
            int line = Peek(p)->line;
            FcExpr* r;
            Advance(p); Advance(p);
            r = ParseAdditive(p);
            left = mkBinary(p, line, BOP_ShiftLeft, left, r);
        } else if (Check(p, TT_Gt) && PeekAt(p, 1)->type == TT_Gt && PeekAt(p, 2)->type == TT_Gt) {
            int line = Peek(p)->line;
            FcExpr* r;
            Advance(p); Advance(p); Advance(p);
            r = ParseAdditive(p);
            left = mkBinary(p, line, BOP_ShiftRightLogical, left, r);
        } else if (Check(p, TT_Gt) && PeekAt(p, 1)->type == TT_Gt) {
            int line = Peek(p)->line;
            FcExpr* r;
            Advance(p); Advance(p);
            r = ParseAdditive(p);
            left = mkBinary(p, line, BOP_ShiftRight, left, r);
        } else break;
    }
    return left;
}

static FcExpr* ParseAdditive(FcParser* p) {
    FcExpr* left = ParseMultiplicative(p);
    while (LineContinues(p) && (Check(p, TT_Plus) || Check(p, TT_Minus))) {
        FcToken* opTok = Advance(p);
        FcBinaryOp op = opTok->type == TT_Plus ? BOP_Add : BOP_Sub;
        FcExpr* r = ParseMultiplicative(p);
        left = mkBinary(p, opTok->line, op, left, r);
    }
    return left;
}

static FcExpr* ParseMultiplicative(FcParser* p) {
    FcExpr* left = ParseUnary(p);
    while (LineContinues(p) && (Check(p, TT_Star) || Check(p, TT_Slash) || Check(p, TT_Percent))) {
        FcToken* opTok = Advance(p);
        FcBinaryOp op = opTok->type == TT_Star ? BOP_Mul : opTok->type == TT_Slash ? BOP_Div : BOP_Mod;
        FcExpr* r = ParseUnary(p);
        left = mkBinary(p, opTok->line, op, left, r);
    }
    return left;
}

static FcExpr* ParsePower(FcParser* p) {
    FcExpr* left = ParsePostfix(p);
    if (LineContinues(p) && Check(p, TT_Caret)) {
        int line = Advance(p)->line;
        FcExpr* right = ParseUnary(p);
        return mkBinary(p, line, BOP_Power, left, right);
    }
    return left;
}

static FcExpr* ParseUnary(FcParser* p) {
    if (Check(p, TT_Catch)) return ParseCatchExpr(p);
    if (Check(p, TT_PlusPlus) || Check(p, TT_MinusMinus)) {
        FcToken* opTok = Advance(p);
        bool isIncrement = opTok->type == TT_PlusPlus;
        FcExpr* target = ParsePostfix(p);
        return (FcExpr*)FC_NEW(C_, FcIncDecExpr, .h = {EK_IncDecExpr, opTok->line}, .target = target, .isIncrement = isIncrement, .isPrefix = true);
    }
    if ((Check(p, TT_Taking) || Check(p, TT_Handover)) && p->captureUses->count > 0 && PeekAt(p, 1)->type == TT_Identifier) {
        FcToken* modeTok = Advance(p);
        FcToken* nameTok = Advance(p);
        FcExpr* used = mkIdent(p, nameTok->line, nameTok->lexeme);
        NoteCaptureUse(p, nameTok->lexeme, modeTok->type == TT_Handover, modeTok);
        ((FcIdentifierExpr*)used)->captureWord = modeTok->type == TT_Handover ? 2 : 1;
        return used;
    }
    if (Check(p, TT_Flat) || Check(p, TT_Copy)) {
        FcToken* copyTok = Advance(p);
        FcUnaryOp copyOp = copyTok->type == TT_Flat ? UOP_FlatCopy : UOP_DeepCopy;
        FcExpr* copied;
        if ((Check(p, TT_Bang) || Check(p, TT_Dollar)) && !Peek(p)->newlineBefore) {
            /* the typed copy (docs/spec/TYPING.md 4.9): `copy!List<byte> x`, `copy! x` (the type from the target), `copy$byte[] x` (cutting); `copy !x` is the
             * copy of the negation, `copy ! x` an error - `!` and `$` are a prefix or a suffix, never alone */
            FcToken* op = Peek(p);
            bool before = TokensTouch(copyTok, op), after = TokensTouch(op, PeekAt(p, 1));
            if (!(op->type == TT_Bang && !before && after)) {
                FcTypeRef* type = NULL;
                FcUnaryExpr* u;
                if (!before) AloneError(p, op, S(p, "%s%s%s x' (a typed copy) or '%s !x", copyTok->lexeme, op->lexeme, IsTypeKeywordAt(p, 1) ? PeekAt(p, 1)->lexeme : "T", copyTok->lexeme));
                Advance(p);
                if (after) {
                    if (!CastTargetAt(p, 0)) Error(p, S(p, "Expected the type of the copy after '%s%s' ('%s%sList<int> x') or a space before the value ('%s%s x')", copyTok->lexeme, op->lexeme,
                        copyTok->lexeme, op->lexeme, copyTok->lexeme, op->lexeme), Peek(p));
                    type = ParseTypeRef(p, true);
                } else if (IsTypeKeywordAt(p, 0) && !IsTypeKeywordAt(p, 1) && CastTargetAt(p, 1) && !Peek(p)->newlineBefore)
                    AloneError(p, op, S(p, "%s%s%s x", copyTok->lexeme, op->lexeme, Peek(p)->lexeme));
                if ((Peek(p)->newlineBefore && p->bracketDepth == 0) || Check(p, TT_RParen) || Check(p, TT_Comma) || Check(p, TT_RBracket) || Check(p, TT_Semicolon)
                    || Check(p, TT_RBrace) || Check(p, TT_Eof))
                    Error(p, S(p, "Expected the value to copy after '%s%s%s' (a typed copy: '%s%sList<int> x'; the copy of a negation is '%s !x')", copyTok->lexeme, op->lexeme,
                        type ? type->baseName : "", copyTok->lexeme, op->lexeme, copyTok->lexeme), Peek(p));
                copied = ParseUnary(p);
                u = (FcUnaryExpr*)mkUnary(p, copyTok->line, copyOp, copied);
                u->typedCopy = true;
                u->copyCut = op->type == TT_Dollar;
                u->copyType = type;
                return (FcExpr*)u;
            }
        }
        copied = ParseUnary(p);
        if (copied->kind == EK_WithExpr && ((FcWithExpr*)copied)->copy == UOP__NONE) {
            FcWithExpr* w = (FcWithExpr*)fcNodeDup(p->ctx, copied, sizeof(FcWithExpr));
            w->h.line = copyTok->line;
            w->copy = copyOp;
            return (FcExpr*)w;
        }
        return mkUnary(p, copyTok->line, copyOp, copied);
    }
    if (Check(p, TT_Identifier) && streq(Peek(p)->lexeme, "map") && PeekAt(p, 1)->type == TT_Bang && TokensTouch(Peek(p), PeekAt(p, 1))) {
        FcExpr* mapped = ParseMap(p);
        if (mapped != NULL) return mapped;
    }
    if (Check(p, TT_Identifier) && streq(Peek(p)->lexeme, "trust") && !PeekAt(p, 1)->newlineBefore) {
        FcTokenType t = PeekAt(p, 1)->type;
        if (t == TT_Identifier || t == TT_This || t == TT_IntLiteral || t == TT_FloatLiteral || t == TT_True || t == TT_False || t == TT_CharLiteral) {
            FcToken* trustTok = Advance(p);
            FcExpr* e = ParseUnary(p);
            return mkUnary(p, trustTok->line, UOP_Trust, e);
        }
    }
    if (IsAwaitStart(p)) return ParseAwait(p);
    if (Check(p, TT_Try) && PeekAt(p, 1)->type == TT_Take) {
        FcToken* tryTok = Advance(p);
        FcExpr* e;
        Advance(p);
        e = ParseUnary(p);
        return mkUnary(p, tryTok->line, UOP_TryTake, e);
    }
    if (Check(p, TT_Try) && IsDeleteAt(p, 1)) {   /* (`try delete x`: a bool - SPEC 2.5) */
        FcToken* tryTok = Advance(p);
        FcExpr* e;
        Advance(p);
        e = ParseUnary(p);
        return mkUnary(p, tryTok->line, UOP_TryDelete, e);
    }
    if (Check(p, TT_Take)) {
        FcToken* takeTok = Advance(p);
        FcExpr* e = ParseUnary(p);
        return mkUnary(p, takeTok->line, UOP_Take, e);
    }
    if (Check(p, TT_Minus) || Check(p, TT_Bang) || Check(p, TT_Tilde) || Check(p, TT_Star) || Check(p, TT_Amp)) {
        FcToken* opTok = Advance(p);
        FcUnaryOp op = opTok->type == TT_Minus ? UOP_Negate : opTok->type == TT_Bang ? UOP_LogicalNot : opTok->type == TT_Tilde ? UOP_BitNot
            : opTok->type == TT_Star ? UOP_Dereference : UOP_AddressOf;
        FcExpr* e = ParseUnary(p);
        return mkUnary(p, opTok->line, op, e);
    }
    return ParsePower(p);
}

static FcExpr* ParsePostfix(FcParser* p) {
    FcExpr* expr = ParsePostfixRest(p, ParsePrimary(p));
    while (Check(p, TT_With) && PeekAt(p, 1)->type == TT_LBrace) {
        int line = Advance(p)->line;
        FcList* sets = L(p);
        Advance(p);
        while (!Check(p, TT_RBrace) && !Check(p, TT_Eof)) {
            FcToken* dot = Expect(p, TT_Dot, "Expected '.name = value' in 'with { ... }'");
            const char* name = Expect(p, TT_Identifier, "Expected the name of a field after '.' in 'with { ... }'")->lexeme;
            FcWithSet* s;
            Expect(p, TT_Assign, "Expected '=' after the name of the field in 'with { ... }'");
            s = (FcWithSet*)fcAlloc(p->ctx, sizeof *s);
            s->line = dot->line; s->name = name;
            s->value = ParseExpression(p);
            LA(p, sets, s);
            if (!Match(p, TT_Comma) && !Check(p, TT_RBrace) && !Peek(p)->newlineBefore) Error(p, "Expected ',' or '}' in 'with { ... }'", Peek(p));
        }
        Expect(p, TT_RBrace, "Expected '}' at the end of 'with { ... }'");
        expr = (FcExpr*)FC_NEW(C_, FcWithExpr, .h = {EK_WithExpr, line}, .source = expr, .copy = UOP__NONE, .sets = sets);
    }
    return expr;
}

/* The name behind a `.` at the end of a line stands on the next one, not further right than the statement: to the language it is the member, in an editor `p.` is
 * more likely still being typed. Read strictly the place is noted (FcCtx.openDots); going on behind errors the name belongs to the next line. */
static void OpenDot(FcParser* p, const char* message) {
    const FcToken* name = Peek(p);
    FcCtx* c = p->ctx;
    if (c->recovered == NULL || p->sourceIndex <= 0 || name->type != TT_Identifier || !name->newlineBefore) return;
    if (p->recover) { if (name->column <= LineStartColumn(p, p->begun)) Error(p, message, name); return; }
    if (c->openDots != NULL && name->column <= LineStartColumn(p, p->pos - 1)) {
        FcOpenDot* d = (FcOpenDot*)fcAlloc(c, sizeof *d);
        d->source = p->sourceIndex; d->line = Previous(p)->line; d->nameLine = name->line;
        fcListAdd(c, c->openDots, d);
    }
}
static FcExpr* ParsePostfixRest(FcParser* p, FcExpr* expr) {
    while (LineContinues(p)) {
        int typeArgsEnd;
        if (Check(p, TT_QuestionDot) || Check(p, TT_QuestionQuestionDot)) {
            FcToken* qTok = Advance(p);
            const char* missing = S(p, "Expected a name after '%s'", qTok->lexeme);
            const char* member = (OpenDot(p, missing), Expect(p, TT_Identifier, missing)->lexeme);
            FcExpr* placeholder = (FcExpr*)FC_NEW(C_, FcConditionalTargetExpr, .h = {EK_ConditionalTargetExpr, qTok->line});
            FcExpr* inner = ParsePostfixRest(p, mkMember(p, qTok->line, placeholder, member));
            if (inner->kind == EK_IncDecExpr) Error(p, S(p, "'%s' cannot be used with '++'/'--' (write an if)", qTok->lexeme), qTok);
            return (FcExpr*)FC_NEW(C_, FcConditionalAccessExpr, .h = {EK_ConditionalAccessExpr, qTok->line}, .target = expr, .inner = inner, .placeholder = placeholder,
                .checkMember = qTok->type == TT_QuestionQuestionDot, .member = member);
        }
        if (Check(p, TT_Dot)) {
            int line = Advance(p)->line;
            const char* name = (OpenDot(p, "Expected a name after '.'"), Expect(p, TT_Identifier, "Expected a name after '.'")->lexeme);
            expr = mkMember(p, line, expr, name);
        } else if (Check(p, TT_LParen)) {
            int line = Peek(p)->line;
            FcList* argNames;
            FcList* args = ParseArgList(p, &argNames, true);
            expr = mkCall(p, line, expr, args, NULL, argNames);
        } else if (Check(p, TT_Lt) && (expr->kind == EK_IdentifierExpr || expr->kind == EK_MemberExpr) && (typeArgsEnd = TypeArgListEnd(p, 0)) > 0
                   && PeekAt(p, typeArgsEnd)->type == TT_LParen && PeekAt(p, typeArgsEnd)->line == Peek(p)->line) {
            int line = Peek(p)->line;
            FcList* typeArgs = ParseTypeArgRefs(p);
            FcList* argNames;
            FcList* args = ParseArgList(p, &argNames, true);
            expr = mkCall(p, line, expr, args, typeArgs, argNames);
        } else if (Check(p, TT_LBracket)) {
            int line = Advance(p)->line;
            FcExpr* index = ParseExpression(p);
            Expect(p, TT_RBracket, "Expected ']' after the index");
            expr = (FcExpr*)FC_NEW(C_, FcIndexExpr, .h = {EK_IndexExpr, line}, .target = expr, .index = index);
        } else if (Check(p, TT_Colon) && PeekAt(p, 1)->type == TT_Colon && PeekAt(p, 1)->line == Peek(p)->line && p->suppressColonPostfixAtDepth != p->bracketDepth) {
            int line = Advance(p)->line;
            const char* relabelUnit;
            Advance(p);
            relabelUnit = LineContinues(p) && (Check(p, TT_Identifier) || IsCustomUnitWordAt(p, 0)) ? Advance(p)->lexeme : NULL;
            expr = (FcExpr*)FC_NEW(C_, FcUnitCoerceExpr, .h = {EK_UnitCoerceExpr, line}, .operand = expr, .targetUnitName = relabelUnit, .relabel = true);
        } else if (Check(p, TT_Colon) && p->suppressColonPostfixAtDepth != p->bracketDepth) {
            int line = Advance(p)->line;
            const char* unitName = LineContinues(p) && (Check(p, TT_Identifier) || IsCustomUnitWordAt(p, 0)) ? Advance(p)->lexeme : NULL;
            expr = (FcExpr*)FC_NEW(C_, FcUnitCoerceExpr, .h = {EK_UnitCoerceExpr, line}, .operand = expr, .targetUnitName = unitName);
        } else if (Check(p, TT_On)) {
            int line = Advance(p)->line;
            FcExpr* target = ParsePostfix(p);
            expr = (FcExpr*)FC_NEW(C_, FcRebindExpr, .h = {EK_RebindExpr, line}, .lambda = expr, .target = target);
        } else if (Check(p, TT_Dollar)) {
            /* `x$byte`, `x$int[8]`, `x$word`, `x$char`, `x$int`, `x$float`, `x$` (the type from the target): the cast that cuts (docs/spec/TYPING.md 4.2.1) -
             * an int to its low bits, a float drops its fraction; only to a number, a width, a word or a char */
            FcToken* op = Peek(p);
            int line;
            if (!TokensTouch(Previous(p), op)) AloneError(p, op, CastTargetAt(p, 1) ? S(p, "x$%s", PeekAt(p, 1)->lexeme) : "x$");
            line = Advance(p)->line;
            if (LineContinues(p) && !TokensTouch(op, Peek(p)) && IsTypeKeywordAt(p, 0) && !Peek(p)->newlineBefore) AloneError(p, op, S(p, "x$%s", Peek(p)->lexeme));
            if (LineContinues(p) && TokensTouch(op, Peek(p)) && CastTargetAt(p, 0)) {
                FcToken* target = Peek(p);
                if (IsWordTypeAt(p, 0)) {
                    Advance(p);
                    if (Check(p, TT_LBracket) && TokensTouch(Previous(p), Peek(p)))
                        Error(p, "'$' cuts a single number - a whole array is cut by a typed copy ('copy$word[] x')", Peek(p));
                    expr = (FcExpr*)FC_NEW(C_, FcTypeCoerceExpr, .h = {EK_TypeCoerceExpr, line}, .operand = expr, .targetTypeKeyword = TT_KwWord, .cut = true);
                    continue;
                }
                if (!(target->type == TT_KwInt || target->type == TT_KwFloat || target->type == TT_KwChar || target->type == TT_KwByte))
                    Error(p, S(p, "'$' cuts a number: its target is int, a bit width (int[8], byte), word, char or float - not '%s' (a class or a text has nothing to cut; 'x!%s' is the cast that checks)",
                        target->lexeme, target->lexeme), target);
                Advance(p);
                if (Check(p, TT_LBracket) && TokensTouch(Previous(p), Peek(p)) && PeekAt(p, 1)->type == TT_RBracket)
                    Error(p, "'$' cuts a single number - a whole array is cut by a typed copy ('copy$int[8][] x')", Peek(p));
                if (target->type == TT_KwByte) {
                    if (Check(p, TT_LBracket) && TokensTouch(Previous(p), Peek(p))) Error(p, "'$' cuts a single number - a whole array is cut by a typed copy ('copy$byte[] x')", Peek(p));
                    expr = (FcExpr*)FC_NEW(C_, FcTypeCoerceExpr, .h = {EK_TypeCoerceExpr, line}, .operand = expr, .targetTypeKeyword = TT_KwInt, .width = 8, .isUnsigned = true, .cut = true);
                    continue;
                }
                if ((target->type == TT_KwInt || target->type == TT_KwFloat) && Check(p, TT_LBracket) && PeekAt(p, 1)->type == TT_IntLiteral && PeekAt(p, 2)->type == TT_RBracket) {
                    FcToken* widthTok;
                    int64_t w;
                    Advance(p);
                    widthTok = Advance(p);
                    Advance(p);
                    w = widthTok->intValue;
                    if (!(w == 8 || w == 16 || w == 32 || w == 64))
                        Error(p, target->type == TT_KwInt ? "A bit width after '$int' is 8, 16, 32 or 64" : "A bit width after '$float' is 8, 16, 32 or 64", widthTok);
                    if (Check(p, TT_LBracket) && TokensTouch(Previous(p), Peek(p)) && PeekAt(p, 1)->type == TT_RBracket)
                        Error(p, "'$' cuts a single number - a whole array is cut by a typed copy ('copy$int[8][] x')", Peek(p));
                    expr = (FcExpr*)FC_NEW(C_, FcTypeCoerceExpr, .h = {EK_TypeCoerceExpr, line}, .operand = expr, .targetTypeKeyword = (int)target->type, .width = (int)w, .cut = true);
                    continue;
                }
                expr = (FcExpr*)FC_NEW(C_, FcTypeCoerceExpr, .h = {EK_TypeCoerceExpr, line}, .operand = expr, .targetTypeKeyword = (int)target->type, .cut = true);
                continue;
            }
            expr = (FcExpr*)FC_NEW(C_, FcTypeCoerceExpr, .h = {EK_TypeCoerceExpr, line}, .operand = expr, .targetTypeKeyword = -1, .cut = true);
        } else if (Check(p, TT_Bang)) {
            FcToken* op = Peek(p);
            int line;
            int typeKw = -1;
            /* (`!` is a suffix - the cast `x!int`, `x!` - or a prefix `!x`, never alone: `x ! int`, `x !int`, `x! int` are errors; TYPING 4.2.1) */
            if (!TokensTouch(Previous(p), op)) AloneError(p, op, CastTargetAt(p, 1) && PeekAt(p, 1)->line == op->line ? S(p, "x!%s", PeekAt(p, 1)->lexeme) : "x!");
            line = Advance(p)->line;
            if (LineContinues(p) && !Peek(p)->newlineBefore && !TokensTouch(op, Peek(p)) && IsTypeKeywordAt(p, 0)) AloneError(p, op, S(p, "x!%s", Peek(p)->lexeme));
            if (LineContinues(p) && IsWordTypeAt(p, 0)) {
                Advance(p);
                if (Check(p, TT_LBracket) && !Peek(p)->newlineBefore && PeekAt(p, 1)->type == TT_RBracket) {
                    /* `x!word[]` (TYPING 4.2): a buffer of machine words - checked, nothing converted */
                    FcTypeRef* t = newTypeRef(p, "word", FC_NULL_INT, 0);
                    t->namespaces = CurrentNamespaces(p);
                    t->arrayRank = CastArrayRank(p);
                    expr = (FcExpr*)FC_NEW(C_, FcTypeCoerceExpr, .h = {EK_TypeCoerceExpr, line}, .operand = expr, .targetTypeKeyword = -1, .targetClass = t);
                    continue;
                }
                expr = (FcExpr*)FC_NEW(C_, FcTypeCoerceExpr, .h = {EK_TypeCoerceExpr, line}, .operand = expr, .targetTypeKeyword = TT_KwWord);
                continue;
            }
            if (LineContinues(p) && TokensTouch(op, Peek(p)) && ParenLambdaTypeAhead(p)) {
                /* `x!(int lambda<string>)` (DECISIONS Nachtrag 21.12.2026 (6)): a lambda cast with its return type - the whole lambda type in parentheses */
                expr = (FcExpr*)FC_NEW(C_, FcTypeCoerceExpr, .h = {EK_TypeCoerceExpr, line}, .operand = expr, .targetTypeKeyword = -1, .targetClass = ParseParenLambdaType(p));
                continue;
            }
            if (LineContinues(p) && TokensTouch(op, Peek(p)) && FrozenAhead(p, 0)) {   /* (`x!frozen int[]`) */
                expr = (FcExpr*)FC_NEW(C_, FcTypeCoerceExpr, .h = {EK_TypeCoerceExpr, line}, .operand = expr, .targetTypeKeyword = -1, .targetClass = ParseFrozenTypeRef(p, true));
                continue;
            }
            if (LineContinues(p) && Check(p, TT_Identifier)) {
                /* `x!generic List` (DECISIONS Nachtrag 21.12.2026 (7)): the cast to the generic class, whatever its type arguments */
                bool anyArgs = TokensTouch(op, Peek(p)) && GenericAhead(p, 0) && Advance(p) != NULL;
                const char* className = Advance(p)->lexeme;
                FcTypeRef* t;
                while (Check(p, TT_Dot) && PeekAt(p, 1)->type == TT_Identifier && IsNamespaceName(p, className)) {
                    Advance(p);
                    className = S(p, "%s.%s", className, Advance(p)->lexeme);
                }
                t = newTypeRef(p, className, FC_NULL_INT, 0);
                t->namespaces = CurrentNamespaces(p);
                t->anyArgs = anyArgs;
                if (!anyArgs && Check(p, TT_Lt) && !Peek(p)->newlineBefore) {
                    /* `x!List<int>` (DECISIONS Nachtrag 19.12.2026 (3)): type arguments on the same line, a closed list, and after it on that line no name,
                     * literal or '(' - `a!b < c > (d)` stays a comparison */
                    int end = TypeArgListEnd(p, 0);
                    FcTokenType after = end > 0 && !PeekAt(p, end)->newlineBefore ? PeekAt(p, end)->type : TT_Eof;
                    if (end > 0 && after != TT_Identifier && after != TT_LParen && after != TT_IntLiteral && after != TT_FloatLiteral && after != TT_StringLiteral
                        && after != TT_CharLiteral && after != TT_InterpolatedStringLiteral && after != TT_True && after != TT_False && after != TT_Undefined
                        && after != TT_This && after != TT_New) {
                        t->typeArgs = ParseTypeArgRefs(p);
                        t->typeArgCount = t->typeArgs->count;
                        if (Check(p, TT_LBracket) && !Peek(p)->newlineBefore && PeekAt(p, 1)->type == TT_RBracket)
                            Error(p, "A cast to an array names the element's class without type arguments ('x!List[]')", Peek(p));
                    }
                }
                t->arrayRank = CastArrayRank(p);
                CastLambdaSignature(p, t);
                expr = (FcExpr*)FC_NEW(C_, FcTypeCoerceExpr, .h = {EK_TypeCoerceExpr, line}, .operand = expr, .targetTypeKeyword = -1, .targetClass = t);
                continue;
            }
            if (LineContinues(p) && IsTypeKeyword(Peek(p)->type)) typeKw = (int)Advance(p)->type;
            if (typeKw >= 0 && typeKw != TT_KwByte && Check(p, TT_LBracket) && !Peek(p)->newlineBefore && PeekAt(p, 1)->type == TT_RBracket) {
                /* `x!int[]`, `x!string[][]` (SPEC 6): an array cast - it checks the element type at run time and converts nothing */
                FcTypeRef* t;
                if (!(typeKw == TT_KwInt || typeKw == TT_KwFloat || typeKw == TT_KwBool || typeKw == TT_KwChar || typeKw == TT_KwString))
                    Error(p, S(p, "There is no cast to an array of '%s': an array cast names int, float, bool, char, string, a class, an interface or an enum ('x!int[]', 'x!Circle[]'), a width ('x!int[8][]') or a buffer ('x!byte[]', 'x!word[]')", Previous(p)->lexeme), Peek(p));
                t = newTypeRef(p, Previous(p)->lexeme, FC_NULL_INT, 0);
                t->namespaces = CurrentNamespaces(p);
                t->arrayRank = CastArrayRank(p);
                expr = (FcExpr*)FC_NEW(C_, FcTypeCoerceExpr, .h = {EK_TypeCoerceExpr, line}, .operand = expr, .targetTypeKeyword = -1, .targetClass = t);
                continue;
            }
            if (typeKw == TT_KwByte && Check(p, TT_LBracket) && !Peek(p)->newlineBefore && PeekAt(p, 1)->type == TT_RBracket) {
                /* `x!byte[]` (TYPING 4.2): a byte buffer - checked, nothing converted (`copy!byte[] x` converts) */
                FcTypeRef* t = newTypeRef(p, "int", 8, 0);
                t->isUnsigned = true;
                t->namespaces = CurrentNamespaces(p);
                t->arrayRank = CastArrayRank(p);
                expr = (FcExpr*)FC_NEW(C_, FcTypeCoerceExpr, .h = {EK_TypeCoerceExpr, line}, .operand = expr, .targetTypeKeyword = -1, .targetClass = t);
                continue;
            }
            if (typeKw == TT_KwByte) {
                expr = (FcExpr*)FC_NEW(C_, FcTypeCoerceExpr, .h = {EK_TypeCoerceExpr, line}, .operand = expr, .targetTypeKeyword = TT_KwInt, .width = 8, .isUnsigned = true);
                continue;
            }
            if (typeKw == TT_KwWord) {
                expr = (FcExpr*)FC_NEW(C_, FcTypeCoerceExpr, .h = {EK_TypeCoerceExpr, line}, .operand = expr, .targetTypeKeyword = TT_KwWord);
                continue;
            }
            if ((typeKw == TT_KwInt || typeKw == TT_KwFloat) && Check(p, TT_LBracket) && PeekAt(p, 1)->type == TT_IntLiteral && PeekAt(p, 2)->type == TT_RBracket) {
                FcToken* widthTok;
                int64_t w;
                Advance(p);
                widthTok = Advance(p);
                Advance(p);
                w = widthTok->intValue;
                if (!(w == 8 || w == 16 || w == 32 || w == 64))
                    Error(p, typeKw == TT_KwInt ? "A bit width after '!int' is 8, 16, 32 or 64" : "A bit width after '!float' is 8, 16, 32 or 64", widthTok);
                if (Check(p, TT_LBracket) && !Peek(p)->newlineBefore && PeekAt(p, 1)->type == TT_RBracket) {
                    /* `x!int[8][]`, `x!float[32][]` (TYPING 4.2): an array of that width - checked, nothing converted */
                    FcTypeRef* t = newTypeRef(p, typeKw == TT_KwInt ? "int" : "float", (int)w, 0);
                    t->namespaces = CurrentNamespaces(p);
                    t->arrayRank = CastArrayRank(p);
                    expr = (FcExpr*)FC_NEW(C_, FcTypeCoerceExpr, .h = {EK_TypeCoerceExpr, line}, .operand = expr, .targetTypeKeyword = -1, .targetClass = t);
                    continue;
                }
                expr = (FcExpr*)FC_NEW(C_, FcTypeCoerceExpr, .h = {EK_TypeCoerceExpr, line}, .operand = expr, .targetTypeKeyword = typeKw, .width = (int)w);
                continue;
            }
            expr = (FcExpr*)FC_NEW(C_, FcTypeCoerceExpr, .h = {EK_TypeCoerceExpr, line}, .operand = expr, .targetTypeKeyword = typeKw);
        } else break;
    }
    if (LineContinues(p) && (Check(p, TT_PlusPlus) || Check(p, TT_MinusMinus))) {
        FcToken* opTok = Advance(p);
        bool cut = false;
        if (expr->kind == EK_TypeCoerceExpr && ((FcTypeCoerceExpr*)expr)->targetClass == NULL && ((FcTypeCoerceExpr*)expr)->targetTypeKeyword < 0) {   /* (`x$++` cuts, `x!++` is `x++`) */
            cut = ((FcTypeCoerceExpr*)expr)->cut;
            expr = ((FcTypeCoerceExpr*)expr)->operand;
        }
        expr = (FcExpr*)FC_NEW(C_, FcIncDecExpr, .h = {EK_IncDecExpr, opTok->line}, .target = expr, .isIncrement = opTok->type == TT_PlusPlus, .isPrefix = false, .cut = cut);
    }
    return expr;
}

static FcExpr* ParseSyncExpr(FcParser* p) {
    int line = Peek(p)->line;
    bool isTry = Match(p, TT_Try), isFlat;
    FcExpr* target;
    Expect(p, TT_Sync, "Expected 'sync'");
    if (Check(p, TT_Identifier) && streq(Peek(p)->lexeme, "globals")) {
        if (isTry) Error(p, "'try sync globals' does not exist", Peek(p));
        Advance(p);
        return (FcExpr*)FC_NEW(C_, FcSyncGlobalsExpr, .h = {EK_SyncGlobalsExpr, line});
    }
    isFlat = Match(p, TT_Flat);
    target = ParsePostfix(p);
    return (FcExpr*)FC_NEW(C_, FcSyncExpr, .h = {EK_SyncExpr, line}, .isTry = isTry, .isFlat = isFlat, .target = target);
}

static FcExpr* ParseInterpolatedString(FcParser* p, FcToken* tok);
static FcExpr* ParseLambda(FcParser* p);

static FcValue LiteralValue(FcParser* p, FcToken* tok) {
    FcValue v;
    memset(&v, 0, sizeof v);
    switch (tok->type) {
        case TT_IntLiteral: v.kind = VK_Int; v.i = tok->intValue; v.decimal = !(tok->lexeme[0] == '0' && tok->lexeme[1] && strchr("xXbB", tok->lexeme[1])); v.unit = fcLiteralUnitText(p->ctx, tok->unitSuffix); v.unitv = fcUParse(p->ctx, tok->unitSuffix); break;
        case TT_FloatLiteral: v.kind = VK_Float; v.f = tok->floatValue; v.unit = fcLiteralUnitText(p->ctx, tok->unitSuffix); v.unitv = fcUParse(p->ctx, tok->unitSuffix); break;
        case TT_StringLiteral: v.kind = VK_String; v.s = tok->stringValue; break;
        case TT_CharLiteral: v.kind = VK_Char; v.s = tok->stringValue; break;
        case TT_True: v.kind = VK_Bool; v.b = true; break;
        case TT_False: v.kind = VK_Bool; v.b = false; break;
        default: v.kind = VK_Undefined; break;
    }
    return v;
}

/* `x.TakeTo(o)`, `x.TakeLocal()`, ...: the calls that `try` may stand in front of */
static bool IsTakeCall(const FcExpr* e) {
    const FcExpr* callee = e->kind == EK_CallExpr ? ((const FcCallExpr*)e)->callee : NULL;
    const char* name = callee && callee->kind == EK_MemberExpr ? ((const FcMemberExpr*)callee)->name : "";
    return streq(name, "TakeLocal") || streq(name, "TakeUpwards") || streq(name, "TakeGlobal") || streq(name, "TakeTo");
}

static FcExpr* ParsePrimary(FcParser* p) {
    bool noShortLambda = p->suppressShortLambda;
    FcToken* tok;
    p->suppressShortLambda = false;
    tok = Peek(p);
    if (tok->type == TT_KwInt || tok->type == TT_KwFloat || tok->type == TT_KwBool || tok->type == TT_KwChar || tok->type == TT_KwByte || tok->type == TT_KwWord
        || (IsWordTypeAt(p, 0) && PeekAt(p, 1)->type == TT_Dot && CheckWord(p, "Bits", 2))) {
        int dot = PeekAt(p, 1)->type == TT_Dot ? 1
            : PeekAt(p, 1)->type == TT_LBracket && PeekAt(p, 2)->type == TT_IntLiteral && PeekAt(p, 3)->type == TT_RBracket && PeekAt(p, 4)->type == TT_Dot ? 4 : 0;
        if (dot > 0 && PeekAt(p, dot + 1)->type == TT_Identifier && streq(PeekAt(p, dot + 1)->lexeme, "Bits")) {
            int width = FC_NULL_INT;
            Advance(p);
            if (dot == 4) {
                FcToken* widthToken;
                const char* q;
                Advance(p);
                widthToken = Advance(p);
                /* digits only (0, which is no width: a `_`, a prefix, a unit or a number that is too long) */
                width = 0;
                for (q = widthToken->lexeme; *q; q++) {
                    if (*q < '0' || *q > '9' || width > 1000) { width = 0; break; }
                    width = width * 10 + (*q - '0');
                }
                if (!(tok->type == TT_KwInt || tok->type == TT_KwFloat) || !(width == 8 || width == 16 || width == 32 || width == 64) || (tok->type == TT_KwFloat && width == 8))
                    Error(p, S(p, "'%s[%s]' is no type: a width in brackets is 8, 16, 32 or 64 for int and 16, 32 or 64 for float", tok->lexeme, widthToken->lexeme), widthToken);
                Advance(p);
            }
            Advance(p);
            Advance(p);
            return (FcExpr*)FC_NEW(C_, FcTypeBitsExpr, .h = {EK_TypeBitsExpr, tok->line}, .baseName = tok->lexeme, .width = width);
        }
        /* (`int.Parse(text)`, `float.TryParse(text)`: the static methods of the number types; `word` is a name anyway) */
        if (dot == 1 && (tok->type == TT_KwInt || tok->type == TT_KwFloat) && PeekAt(p, 2)->type == TT_Identifier) { Advance(p); return mkIdent(p, tok->line, tok->lexeme); }
    }
    switch (tok->type) {
        case TT_Sync: return ParseSyncExpr(p);
        case TT_Try: {
            FcExpr* innerCall;
            if (PeekAt(p, 1)->type == TT_Process) {
                FcExpr* procTarget;
                Advance(p); Advance(p);
                procTarget = ParsePostfix(p);
                return (FcExpr*)FC_NEW(C_, FcTryProcessExpr, .h = {EK_TryProcessExpr, tok->line}, .target = procTarget);
            }
            if (PeekAt(p, 1)->type == TT_Sync) return ParseSyncExpr(p);
            Advance(p);
            innerCall = ParsePostfix(p);
            if (innerCall->kind == EK_ConditionalAccessExpr && IsTakeCall(((FcConditionalAccessExpr*)innerCall)->inner)) {
                FcConditionalAccessExpr* ca = (FcConditionalAccessExpr*)fcNodeDup(p->ctx, innerCall, sizeof(FcConditionalAccessExpr));
                ca->inner = (FcExpr*)FC_NEW(C_, FcTryCallExpr, .h = {EK_TryCallExpr, tok->line}, .call = ca->inner);
                return (FcExpr*)ca;
            }
            if (!IsTakeCall(innerCall)) Error(p, "'try' in an expression stands before 'sync', 'process', 'take', 'delete' or a call of TakeTo, TakeLocal, TakeUpwards or TakeGlobal; an exception is caught with 'catch' ('catch F()' gives undefined when F throws) or 'try { ... } catch (e) { ... }'", tok);
            return (FcExpr*)FC_NEW(C_, FcTryCallExpr, .h = {EK_TryCallExpr, tok->line}, .call = innerCall);
        }
        case TT_Dot: {
            const char* memberName;
            if (p->withVarStack->count == 0) Error(p, "'.' at the start of an expression is only valid inside a 'with' block", tok);
            Advance(p);
            memberName = Expect(p, TT_Identifier, "Expected a name after '.'")->lexeme;
            return mkMember(p, tok->line, mkIdent(p, tok->line, (const char*)p->withVarStack->items[p->withVarStack->count - 1]), memberName);
        }
        case TT_IntLiteral: case TT_FloatLiteral: case TT_StringLiteral: case TT_CharLiteral: case TT_True: case TT_False: case TT_Undefined: {
            FcValue v;
            Advance(p);
            v = LiteralValue(p, tok);
            return (FcExpr*)FC_NEW(C_, FcLiteralExpr, .h = {EK_LiteralExpr, tok->line}, .value = v);
        }
        case TT_InterpolatedStringLiteral:
            Advance(p);
            return ParseInterpolatedString(p, tok);
        case TT_Identifier:
            if (streq(tok->lexeme, "probe") && IsProbeOperandNext(p)) return ParseProbe(p);
            if (!noShortLambda && PeekAt(p, 1)->type == TT_Arrow) {
                Advance(p);
                return ParseLambdaTail(p, tok->line, L1(p, newParam(p, tok->lexeme, NULL, L(p), NULL, false)), NULL);
            }
            Advance(p);
            return mkIdent(p, tok->line, tok->lexeme);
        case TT_This: Advance(p); return (FcExpr*)FC_NEW(C_, FcThisExpr, .h = {EK_ThisExpr, tok->line});
        case TT_Base: Advance(p); return (FcExpr*)FC_NEW(C_, FcBaseExpr, .h = {EK_BaseExpr, tok->line});
        case TT_LBracket: {
            FcList* elements = L(p);
            Advance(p);
            if (!Check(p, TT_RBracket)) {
                do { LA(p, elements, ParseExpression(p)); } while (Match(p, TT_Comma));
            }
            Expect(p, TT_RBracket, "Expected ']' after the array literal");
            return (FcExpr*)FC_NEW(C_, FcArrayLiteralExpr, .h = {EK_ArrayLiteralExpr, tok->line}, .elements = elements);
        }
        case TT_New: {
            const char* className;
            FcList* typeArgRefs;
            FcList* typeArgs;
            FcList* argNames;
            FcList* args;
            FcTypeRef* classRef;
            int i;
            Advance(p);
            if (IsTypeKeywordAt(p, 0) || (Check(p, TT_Identifier) && PeekAt(p, DottedNameLength(p))->type == TT_LBracket)) {
                const char* elementTypeName;
                FcTypeRef* elementType;
                FcList* sizeExprs;
                if (Check(p, TT_KwByte) || IsWordTypeAt(p, 0)) {
                    bool words = Advance(p)->type != TT_KwByte;
                    FcList* bufSizeExprs = ParseArrayRanks(p);
                    if (bufSizeExprs->count == 0) Error(p, "Expected '[' after 'byte' in 'new'", Peek(p));
                    if (bufSizeExprs->count > 1 || bufSizeExprs->items[0] == NULL)
                        Error(p, "'new byte[...]' expects exactly ONE size (no multidimensional byte buffer, no unspecified size)", Peek(p));
                    return (FcExpr*)FC_NEW(C_, FcNewBufferExpr, .h = {EK_NewBufferExpr, tok->line}, .sizeExpr = (FcExpr*)bufSizeExprs->items[0], .words = words);
                }
                elementTypeName = ParseTypeAnnotationName(p);
                elementType = newTypeRef(p, elementTypeName, FC_NULL_INT, 0);
                elementType->namespaces = CurrentNamespaces(p);
                sizeExprs = ParseArrayRanks(p);
                if (sizeExprs->count == 0) Error(p, "Expected '[' after the array element type in 'new'", Peek(p));
                return (FcExpr*)FC_NEW(C_, FcNewArrayExpr, .h = {EK_NewArrayExpr, tok->line}, .elementType = elementType, .sizeExprs = sizeExprs);
            }
            if (GenericAhead(p, 0))
                Error(p, S(p, "'new generic %s': an object is made with its type arguments ('new %s<int>()') - 'generic %s' is the type of a %s whatever its type arguments are",
                    PeekAt(p, 1)->lexeme, PeekAt(p, 1)->lexeme, PeekAt(p, 1)->lexeme, PeekAt(p, 1)->lexeme), Peek(p));
            className = ParseTypeAnnotationName(p);
            typeArgRefs = Check(p, TT_Lt) ? ParseTypeArgRefs(p) : NULL;
            typeArgs = L(p);
            if (typeArgRefs) for (i = 0; i < typeArgRefs->count; i++) LA(p, typeArgs, TypeArgName((FcTypeRef*)typeArgRefs->items[i]));
            args = ParseArgList(p, &argNames, true);
            classRef = newTypeRef(p, className, FC_NULL_INT, 0);
            classRef->namespaces = CurrentNamespaces(p);
            classRef->typeArgCount = typeArgs->count;
            classRef->typeArgs = typeArgRefs;
            return (FcExpr*)FC_NEW(C_, FcNewExpr, .h = {EK_NewExpr, tok->line}, .classRef = classRef, .args = args, .typeArgs = typeArgs, .argNames = argNames);
        }
        case TT_Throw: {
            FcExpr* value;
            Advance(p);
            value = ParseExpression(p);
            return (FcExpr*)FC_NEW(C_, FcThrowExpr, .h = {EK_ThrowExpr, tok->line}, .value = value);
        }
        case TT_Func: return ParseLambda(p);
        case TT_LParen: {
            FcExpr* inner;
            if (!noShortLambda && IsParenLambda(p)) {
                int lambdaLine = tok->line;
                FcList* parms = ParseLambdaParams(p);
                return ParseLambdaTail(p, lambdaLine, parms, NULL);
            }
            Advance(p);
            inner = ParseExpression(p);
            Expect(p, TT_RParen, "Expected ')' after the parenthesized expression");
            if (inner->kind == EK_AssignExpr) ((FcAssignExpr*)inner)->parenthesized = true;
            return inner;
        }
        default:
            Error(p, S(p, "Unexpected token '%s' (%s)", tok->lexeme, fcTokenTypeName(tok->type)), tok);
    }
}

/* ---- `map!T x`, `map! x`, `map!T x with { .f = v }` (mapping.c) ---- */
/* may the value of a `map!T` start here? (`map!T` alone is the cast of a variable `map`) */
static bool MapValueAhead(FcParser* p) {
    const FcToken* k = Peek(p);
    static const char* const infix[] = { "is", "as", "to", "on", "until", "with", "from", "in", "and", "or", "step", "relabel" };
    size_t i;
    if (k->newlineBefore && p->bracketDepth == 0) return false;
    if (k->type == TT_LParen) return !TokensTouch(PeekAt(p, -1), k);
    if (k->type == TT_This || k->type == TT_New || k->type == TT_Copy || k->type == TT_Flat) return true;
    if (k->type != TT_Identifier) return false;
    for (i = 0; i < sizeof infix / sizeof infix[0]; i++) if (streq(k->lexeme, infix[i])) return false;
    return true;
}
static FcExpr* ParseMap(FcParser* p) {
    int start = p->pos, line = Peek(p)->line, column = Peek(p)->column, i, k;
    FcTypeRef* type = NULL;
    FcExpr* value;
    FcWithExpr* with = NULL;
    FcUnaryExpr* u;
    FcMaps* maps = (FcMaps*)p->ctx->maps;
    FcMapSite* site;
    FcList* args;
    FcExpr* made;
    Advance(p);
    if (TokensTouch(Peek(p), PeekAt(p, 1))) {
        Advance(p);
        if (!CastTargetAt(p, 0)) { p->pos = start; return NULL; }
        type = ParseTypeRef(p, true);
    } else Advance(p);
    if (!MapValueAhead(p)) { p->pos = start; return NULL; }
    value = ParseUnary(p);
    if (value->kind == EK_WithExpr && ((FcWithExpr*)value)->copy == UOP__NONE) {
        with = (FcWithExpr*)fcNodeDup(p->ctx, value, sizeof(FcWithExpr));
        with->h.line = line;
        with->copy = UOP_Map;
        value = with->source;
    }
    u = (FcUnaryExpr*)mkUnary(p, line, UOP_Map, value);
    u->typedCopy = true;
    u->copyType = type;
    u->mapKey = S(p, "%d:%d:%d", p->mapSource, line, column);
    made = (FcExpr*)u;
    if (maps != NULL && maps->again && (site = (FcMapSite*)fcDictGet(maps->sites, u->mapKey)) != NULL) {
        if (site->copies) {
            if (with == NULL) return mkUnary(p, line, UOP_DeepCopy, value);
            with->source = value;
            with->copy = UOP_DeepCopy;
            return (FcExpr*)with;
        }
        args = L(p);
        LA(p, args, value);
        if (with != NULL) {
            FcList* rest = L(p);
            for (i = 0; i < site->toConstructor->count; i++)
                for (k = 0; k < with->sets->count; k++) if (streq(((FcWithSet*)with->sets->items[k])->name, (const char*)site->toConstructor->items[i])) { LA(p, args, ((FcWithSet*)with->sets->items[k])->value); break; }
            for (k = 0; k < with->sets->count; k++) {
                bool taken = false;
                for (i = 0; i < site->toConstructor->count; i++) if (streq(((FcWithSet*)with->sets->items[k])->name, (const char*)site->toConstructor->items[i])) taken = true;
                if (!taken) LA(p, rest, with->sets->items[k]);
            }
            with->sets = rest;
        }
        made = mkCall(p, line, mkMember(p, line, mkIdent(p, line, site->className), site->method), args, NULL, NULL);
    }
    if (with == NULL) return made;
    with->source = made;
    return (FcExpr*)with;
}
/* the class of the methods the `map!` of a source call (the second run of the front end) */
static void ParseMapClasses(FcCtx* c, FcList* into, int source, const char* fileName) {
    FcMaps* maps = (FcMaps*)c->maps;
    int i, k;
    if (maps == NULL || !maps->again) return;
    for (i = 0; i < maps->sources->count; i++) {
        FcMapSource* s = (FcMapSource*)maps->sources->items[i];
        FcTokens tokens;
        FcParser* parser;
        FcList* made;
        if (s->source != source) continue;
        tokens = fcTokenizeFc8(c, s->text);
        for (k = 0; k < tokens.count; k++) {
            int line = tokens.items[k].line - 1;
            if (line >= 0 && line < s->lines->count) tokens.items[k].line = (int)(intptr_t)s->lines->items[line];
        }
        parser = fcParserNew(c, tokens);
        parser->sourceIndex = source;
        parser->fileName = fileName;
        made = ParseProgram(parser);
        for (k = 0; k < made->count; k++) fcListAdd(c, into, made->items[k]);
    }
}

/* the expression of a `{...}` of a format string: lexed and parsed on its own; an error becomes one of the format string */
typedef struct FcInterpolationJob { FcParser* outer; FcToken* tok; FcSegment* seg; FcExpr* result; FcTokens innerTokens; } FcInterpolationJob;

/* the tokens of the expression get their places in the source: the string stands in one line, the expression starts at the column of its segment */
static void PlaceTokens(FcTokens* ts, int line, int columns) {
    int i, k;
    for (i = 0; i < ts->count; i++) {
        FcToken* t = &ts->items[i];
        t->line += line - 1; t->column += columns;
        if (t->type == TT_InterpolatedStringLiteral && t->segments)
            for (k = 0; k < t->segments->count; k++) ((FcSegment*)t->segments->items[k])->column += columns;
    }
}
static void fcParseInterpolationExpr(FcInterpolationJob* job) {
    FcParser* p = job->outer;
    FcCtx* c = p->ctx;
    const char* volatile message = NULL;
    FC_TRY(c) {
        job->innerTokens = fcTokenizeFc8(c, job->seg->text);
        PlaceTokens(&job->innerTokens, job->tok->line, job->seg->column - 1);
    } FC_CATCH(c) {
        if (c->err.kind != FC_ERR_LEX) fcRethrow(c);
        message = fcFmt(c, "Invalid expression in a format string: %s (%d:%d)", c->err.message, c->err.line + job->tok->line - 1, c->err.column + job->seg->column - 1);
    } FC_END_TRY;
    if (message) Error(p, message, job->tok);
    FC_TRY(c) {
        FcParser* innerParser = fcParserNew(c, job->innerTokens);
        innerParser->mapSource = p->mapSource;
        job->result = ParseExpression(innerParser);
        if (!Check(innerParser, TT_Eof))
            Error(innerParser, "Unexpected further tokens after the expression in a format string interpolation (is an operator missing, or is a ':' not enclosed in parentheses by mistake?)",
                Peek(innerParser));
    } FC_CATCH(c) {
        if (c->err.kind != FC_ERR_PARSE) fcRethrow(c);
        message = c->err.file ? fcFmt(c, "Invalid expression in a format string: %s: %s (%d:%d)", c->err.file, c->err.message, c->err.line, c->err.column)
            : fcFmt(c, "Invalid expression in a format string: %s (%d:%d)", c->err.message, c->err.line, c->err.column);
    } FC_END_TRY;
    if (message) Error(p, message, job->tok);
}

static FcExpr* ParseInterpolatedString(FcParser* p, FcToken* tok) {
    FcList* parts = L(p);
    int i;
    for (i = 0; i < tok->segments->count; i++) {
        FcSegment* seg = (FcSegment*)tok->segments->items[i];
        FcInterpolationPart* part = (FcInterpolationPart*)fcAlloc(p->ctx, sizeof *part);
        if (!seg->isExpression) {
            part->text = seg->text;
            LA(p, parts, part);
            continue;
        }
        {
            FcInterpolationJob job;
            job.outer = p; job.tok = tok; job.seg = seg; job.result = NULL;
            fcParseInterpolationExpr(&job);
            part->isExpression = true;
            part->expression = job.result;
            part->format = seg->format;
            LA(p, parts, part);
        }
    }
    return (FcExpr*)FC_NEW(C_, FcInterpolatedStringExpr, .h = {EK_InterpolatedStringExpr, tok->line}, .parts = parts);
}

static FcExpr* ParseLambda(FcParser* p) {
    int line = Peek(p)->line;
    FcList* parms;
    FcExpr* onTarget = NULL;
    Expect(p, TT_Func, "Expected 'func'");
    parms = ParseLambdaParams(p);
    if (Match(p, TT_On)) {
        p->suppressShortLambda = true;
        onTarget = ParsePostfix(p);
        p->suppressShortLambda = false;
    }
    return ParseLambdaTail(p, line, parms, onTarget);
}

static bool IsProbeOperandNext(FcParser* p) { return PeekAt(p, 1)->type == TT_Identifier || PeekAt(p, 1)->type == TT_This; }

static FcExpr* ParseProbePath(FcParser* p, const char** memberOut, bool* hasMember) {
    FcExpr* target = ParsePrimary(p);
    const char* member = NULL;
    if (!Check(p, TT_Dot)) { *memberOut = NULL; *hasMember = false; return target; }
    while (Check(p, TT_Dot)) {
        FcToken* nameTok;
        Advance(p);
        if (Check(p, TT_Star)) {
            FcToken* starTok = Advance(p);
            if (member) target = mkMember(p, starTok->line, target, member);
            member = NULL;
            break;
        }
        nameTok = Expect(p, TT_Identifier, "Expected a member name after '.'");
        if (member) target = mkMember(p, nameTok->line, target, member);
        member = nameTok->lexeme;
    }
    *memberOut = member;
    *hasMember = true;
    return target;
}

static FcList* ImplicitProbeParams(FcParser* p) {
    static const char* const names[] = { "sender", "name", "old", "value" };
    FcList* l = L(p);
    int i;
    for (i = 0; i < 4; i++) LA(p, l, newParam(p, names[i], NULL, L(p), NULL, false));
    return l;
}

static FcExpr* ParseProbe(FcParser* p) {
    int line = Peek(p)->line;
    const char* member;
    bool hasMember, changing;
    FcExpr* target;
    FcExpr* handler;
    Advance(p);
    target = ParseProbePath(p, &member, &hasMember);
    if (!hasMember) Error(p, "'probe' expects a member: 'probe object.member changed ...' (or 'object.*' for all)", Peek(p));
    if (!Check(p, TT_Identifier) || !(streq(Peek(p)->lexeme, "changed") || streq(Peek(p)->lexeme, "changing")))
        Error(p, "Expected 'changed' or 'changing' after the target of 'probe'", Peek(p));
    changing = streq(Advance(p)->lexeme, "changing");
    if (Check(p, TT_LBrace)) {
        FcBlockStmt* body = ParseBlock(p);
        handler = mkLambda(p, line, ImplicitProbeParams(p), NULL, body, true);
    } else if (Check(p, TT_Arrow)) handler = ParseLambdaTail(p, line, ImplicitProbeParams(p), NULL);
    else if (IsParenLambda(p)) { FcList* parms = ParseLambdaParams(p); handler = ParseLambdaTail(p, line, parms, NULL); }
    else handler = ParseExpression(p);
    return (FcExpr*)FC_NEW(C_, FcProbeExpr, .h = {EK_ProbeExpr, line}, .target = target, .member = member, .isChanging = changing, .handler = handler);
}

static FcStmt* ParseSilence(FcParser* p) {
    int line = Peek(p)->line;
    const char* member;
    bool hasMember;
    FcExpr* target;
    Advance(p);
    target = ParseProbePath(p, &member, &hasMember);
    ExpectStatementTerminator(p);
    return (FcStmt*)FC_NEW(C_, FcSilenceStmt, .h = {SK_SilenceStmt, p->sourceIndex, line}, .target = target, .member = member, .memberForm = hasMember);
}

static bool IsParenLambda(FcParser* p) {
    int depth = 0, i;
    for (i = 0;; i++) {
        FcToken* t = PeekAt(p, i);
        if (t->type == TT_Eof) return false;
        if (t->type == TT_LParen) depth++;
        else if (t->type == TT_RParen && --depth == 0) return PeekAt(p, i + 1)->type == TT_Arrow;
    }
}

static FcExpr* ParseLambdaTail(FcParser* p, int line, FcList* parms, FcExpr* onTarget) {
    FcBlockStmt* body;
    FcList* uses;
    bool expressionBody;
    FcLambdaExpr* lambda;
    int savedPatternCond = p->patternCond;
    Expect(p, TT_Arrow, "Expected '=>' in the lambda");
    LA(p, p->captureUses, L(p));
    pPushCleanup(p, CL_CAPTURE_USES, 0, false, NULL);
    expressionBody = !Check(p, TT_LBrace);
    p->patternCond = 0;   /* (a pattern in the body of a lambda belongs to a statement there) */
    if (Check(p, TT_LBrace)) body = ParseBlock(p);
    else {
        int exprLine = Peek(p)->line;
        FcExpr* value = ParseExpression(p);
        body = mkBlock(p, exprLine, L1(p, mkReturn(p, exprLine, value)));
    }
    p->patternCond = savedPatternCond;
    pPopCleanup(p);
    uses = PopCaptureUses(p, body, parms);
    lambda = (FcLambdaExpr*)mkLambda(p, line, parms, onTarget, body, true);
    lambda->captureModes = uses->count > 0 ? uses : NULL;
    lambda->expressionBody = expressionBody;
    return (FcExpr*)lambda;
}
