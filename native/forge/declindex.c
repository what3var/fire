/* native/forge/declindex.c - the declaration index (docs/ROADMAP_FXML.md, phase 2): the classes, enums and interfaces of a set of sources with their bases, attributes
 * (any name, constant arguments as text), members (fields, properties, methods, constructors with parameter lists and defaults, lambda signatures), enum values with
 * their aliases, the `#using` context, the inactive `#if` ranges - and the classes the roots of `.fxml` files stand for.
 *
 * Token based, no resolver and no type check (so a half-typed file still has its declarations, and the markup can be bound before anything is compiled): the real
 * lexer, brace matching, and the real parser only for the attributes (`[Name args]`, so their argument texts are the ones of FcAttributeDecl.argTexts). What it
 * does not do: the bodies of methods and properties are skipped; `class extends X { }` (an extension of a built-in type) is skipped; nested classes do not exist.
 *
 * One scan per file, cached by the hash of the path, the text and the symbols (FdxCache: what `forge serve` does for SvIndex, which stays as it is - the language
 * services keep their own index; this one is for the build and the markup). An FdxIndex puts the scanned files of a project and of the libraries it imports
 * together and resolves type names (`Brush` seen from `UI.Docking.Foo` is `UI.Brush`). `forge-c declindex <files>` dumps it. Included early (after dict.c)
 * so that the preprocessor, the workspace and serve can use it. */

#include <time.h>

typedef enum FdxKind { FDX_CLASS, FDX_INTERFACE, FDX_ENUM } FdxKind;
typedef enum FdxMemberKind { FDX_FIELD, FDX_PROPERTY, FDX_METHOD, FDX_CONSTRUCTOR } FdxMemberKind;
typedef enum FdxAccess { FDX_PUBLIC, FDX_PROTECTED, FDX_PRIVATE } FdxAccess;

typedef struct FdxAttr { const char* name; int line; FcList* args; /* const char*: the text of each argument, as FcAttributeDecl.argTexts */ } FdxAttr;
typedef struct FdxParam { const char* name; const char* type; /* NULL: none written */ const char* def; /* NULL: required */ } FdxParam;
/* the type `[R] lambda[ flavour]<A, B>`: ret NULL when none is written (a lambda without a result); args NULL for `lambda` without `<...>` */
typedef struct FdxLambda { const char* ret; const char* flavour; /* expression, field, ... or NULL */ FcList* args; /* const char*: type texts */ } FdxLambda;
/* a `unit` declaration (`prefixed unit Volt: V { coerce ... }`): `base` is the unit its `coerce` names (NULL: a dimension of its own; "unitless": it stands for a plain number) */
typedef struct FdxUnitDecl { const char* name; const char* symbol; const char* base; bool prefixed; } FdxUnitDecl;
typedef struct FdxMember {
    const char* name;
    FdxMemberKind kind;
    FdxAccess access;
    bool isStatic, isOverride, isDefined, isFrozen, isArray;
    const char* type;        /* as written (`UI.Brush`, `List<UI.TreeNode>`, `lambda`), NULL: none; the result type of a method */
    const char* unit;        /* the unit of an int or a float as written (`mm`, `m/s`, `any m`, `any`), NULL: none is said */
    FdxLambda* lambda;       /* NULL unless the member is lambda-typed */
    FcList* params;          /* FdxParam*: methods and constructors */
    FcList* attrs;           /* FdxAttr* */
    int line;
} FdxMember;
typedef struct FdxEnumValue { const char* name; int64_t value; bool written; const char* aliasOf; /* an earlier member with the same value, or NULL */ int line; } FdxEnumValue;

struct FdxFile;
typedef struct FdxClass {
    const char* name;        /* qualified */
    const char* simple;
    const char* ns;
    FdxKind kind;
    bool isFlag, isActor;
    FcList* bases;           /* const char*: as written, generic arguments included */
    FcList* usings;          /* const char*: the #using of the file (the namespaces names are looked up in, after the own) */
    FcList* attrs;           /* FdxAttr* */
    FcList* members;         /* FdxMember* */
    FcList* values;          /* FdxEnumValue* (enums) */
    const char* typeParams;  /* `T, U` or NULL */
    int line;
    /* made from the root of a .fxml (generated classes only) */
    bool generated;
    const char* fxml;        /* the path of the .fxml */
    const char* root;        /* the root tag as written (`Window`, `Stack`, `local:Toolbar`) */
    const char* rootClass;   /* its `Class` attribute: the class of the code-behind */
    FcList* uses;            /* const char*: the classes the markup puts inside (the prefixed tags, qualified: `local:Toolbar` is App.Toolbar) - the usage edges of the cycle check */
    bool baseGuessed;        /* the first base is `UI.<tag>` made from an unprefixed tag (the default element namespace) - Bind confirms it */
    struct FdxFile* file;
} FdxClass;

typedef struct FdxFile {
    const char* path;
    FcCtx* c;                /* its own arena: everything of the file hangs on it */
    uint64_t hash;
    int bytes, lines, tokens;
    bool isMarkup, lexFailed;
    FcList* classes;         /* FdxClass* in the order of the text */
    FcList* usings;          /* const char* */
    FcList* imports;         /* const char*: `#import "x"` */
    FcList* includes;        /* const char* */
    FcList* units;           /* FdxUnitDecl* */
    FcList* inactive;        /* intptr_t pairs: first line, last line (from 1) of the runs `#if` leaves out */
    bool conditional;        /* the file has #if/#else/#elif */
    bool topLevelCode;       /* the file has statements outside of classes, interfaces and enums: running it does something (the designer includes only files without) */
} FdxFile;

typedef struct FdxCache {
    FcCtx* c;                /* malloc'd, lives until fdxCacheFree */
    FcDict files;            /* key -> FdxFile* */
    int hits, misses;
} FdxCache;

typedef struct FdxIndex {
    FcCtx* c;
    FcDict classes;          /* qualified name -> FdxClass* (the first declaration wins) */
    FcList* order;           /* FdxClass* in the order the files were added */
    FcList* files;           /* FdxFile* */
    FcList* duplicates;      /* FdxClass*: a second declaration of a name */
    FcDict resolved;         /* "<class>\n<text>" -> const char* (the memory of resolutions) */
} FdxIndex;

/* ---- small helpers ---- */
static bool fdxWord(const FcToken* t) { return t->lexeme && t->lexeme[0] && (fcIsLetterOrDigit((uint16_t)(unsigned char)t->lexeme[0]) || t->lexeme[0] == '_' || (unsigned char)t->lexeme[0] >= 0x80); }
static bool fdxTypeKeyword(FcTokenType t) { return t == TT_KwBool || t == TT_KwInt || t == TT_KwFloat || t == TT_KwChar || t == TT_KwString || t == TT_KwByte || t == TT_KwWord; }

typedef struct FdxScan {
    FdxFile* f;
    FcCtx* c;
    FcToken* tok;
    int ntok;
    FcParser* P;
    FcList* nsNames;         /* const char*: the open namespaces (full names) */
    FcList* nsEnds;          /* intptr_t: the token of the closing brace */
    const char* typeUnit;    /* the unit of the type fdxReadType read last (`float:m/s Speed`), NULL: none */
    bool typeFrozen;         /* `frozen` stood in front of the type fdxReadType read last */
} FdxScan;

#define FDXT(s, i) (&(s)->tok[i])
#define FDXTY(s, i) ((s)->tok[i].type)

static int fdxMatchBrace(const FdxScan* s, int open) {
    int depth = 0, j;
    for (j = open; j < s->ntok; j++) {
        if (FDXTY(s, j) == TT_LBrace) depth++;
        else if (FDXTY(s, j) == TT_RBrace && --depth == 0) return j;
    }
    return s->ntok - 1;
}
static int fdxMatchForward(const FdxScan* s, int open, FcTokenType up, FcTokenType down) {
    int depth = 0, j;
    for (j = open; j < s->ntok; j++) {
        if (FDXTY(s, j) == up) depth++;
        else if (FDXTY(s, j) == down && --depth == 0) return j;
    }
    return -1;
}
/* after the `>` of a `<...>` that starts at lt (lt + 1 when it is no argument list) */
static int fdxSkipAngles(const FdxScan* s, int lt) {
    int depth = 0, j;
    for (j = lt; j < s->ntok; j++) {
        FcTokenType t = FDXTY(s, j);
        if (t == TT_Lt) depth++;
        else if (t == TT_Gt) { if (--depth == 0) return j + 1; }
        else if (t == TT_LBrace || t == TT_LParen || t == TT_Eof || t == TT_Semicolon) return lt + 1;
    }
    return lt + 1;
}

/* the text of tokens [from, to) the way a type or a default is written: words apart by a space, `,` followed by one, nothing around . < > [ ] */
static const char* fdxTypeText(FdxScan* s, int from, int to) {
    FcBuf b = {0};
    int k;
    fcBufStr(&b, "");
    for (k = from; k < to; k++) {
        const FcToken* t = FDXT(s, k);
        if (k > from && fdxWord(t) && fdxWord(FDXT(s, k - 1)) && t->type != TT_Dot) fcBufChar(&b, ' ');
        if (t->type == TT_Comma) { fcBufStr(&b, ", "); continue; }
        fcBufStr(&b, t->lexeme ? t->lexeme : "");
    }
    return fcBufDone(s->c, &b);
}
/* the text of an expression (a default value): the parser's own rendering, as the attribute arguments have */
static const char* fdxExprText(FdxScan* s, int from, int to) {
    const char* volatile text = NULL;
    FC_TRY(s->c) {
        text = TokensText(s->P, from, to);
    } FC_CATCH(s->c) {
        text = fdxTypeText(s, from, to);
    } FC_END_TRY;
    return text;
}

static FdxAttr* fdxAttrNew(FdxScan* s, const FcAttributeDecl* a) {
    FdxAttr* r = (FdxAttr*)fcAlloc(s->c, sizeof *r);
    int i;
    r->name = fcStr(s->c, a->name);
    r->line = a->line;
    r->args = fcListNew(s->c);
    for (i = 0; a->argTexts && i < a->argTexts->count; i++) fcListAdd(s->c, r->args, (void*)fcStr(s->c, (const char*)a->argTexts->items[i]));
    return r;
}

/* the attributes `[Name args]` that start at i (the real parser; a failure means no attributes): the list, and the token after them */
static FcList* fdxReadAttributes(FdxScan* s, int* i) {
    FcList* parsed;
    FcList* r;
    int k;
    s->P->pos = *i;
    parsed = fcTryAttributes(s->P, *i, s->P->cleanupCount);
    if (!parsed || parsed->count == 0) {
        /* not attributes: past the brackets */
        int close = fdxMatchForward(s, *i, TT_LBracket, TT_RBracket);
        *i = close < 0 ? *i + 1 : close + 1;
        return NULL;
    }
    r = fcListNew(s->c);
    for (k = 0; k < parsed->count; k++) fcListAdd(s->c, r, fdxAttrNew(s, (const FcAttributeDecl*)parsed->items[k]));
    *i = s->P->pos;
    return r;
}
static FcList* fdxJoinAttrs(FdxScan* s, FcList* a, FcList* b) {
    int k;
    if (!a) return b;
    if (!b) return a;
    for (k = 0; k < b->count; k++) fcListAdd(s->c, a, b->items[k]);
    return a;
}

/* The first token after the unit of a type (`:V`, `:m/s^2`, `:1/s`), from its colon; the colon itself when no name of a member can follow there. */
static int fdxSkipUnit(const FdxScan* s, int colon, int end) {
    int j = colon + 1;
    if (j + 2 < end && FDXTY(s, j) == TT_Identifier && !strcmp(FDXT(s, j)->lexeme, "any") && FDXTY(s, j + 1) == TT_Identifier && FDXTY(s, j + 2) == TT_Identifier
        && !FDXT(s, j + 2)->newlineBefore) j++;   /* (`float:any m Width`) */
    for (;;) {
        if (j >= end || FDXT(s, j)->newlineBefore) return colon;
        if (FDXTY(s, j) == TT_LParen) { int close = fdxMatchForward(s, j, TT_LParen, TT_RParen); if (close < 0) return colon; j = close + 1; }
        else if (fdxWord(FDXT(s, j))) j++;
        else return colon;
        if (j + 1 < end && FDXTY(s, j) == TT_Caret) { j++; if (FDXTY(s, j) == TT_Minus) j++; if (j < end) j++; }
        if (j < end && (FDXTY(s, j) == TT_Star || FDXTY(s, j) == TT_Slash)) { j++; continue; }
        return j < end ? j : colon;
    }
}
/* the tokens of a unit as text: `m/s^2`, `any m` */
static const char* fdxUnitText(FdxScan* s, int from, int to) {
    FcBuf b = {0};
    int i;
    fcBufStr(&b, "");
    for (i = from; i < to; i++) {
        FcTokenType t = FDXTY(s, i);
        if (t == TT_Slash) fcBufChar(&b, '/');
        else if (t == TT_Star) fcBufChar(&b, '*');
        else if (t == TT_Caret) fcBufChar(&b, '^');
        else if (t == TT_Minus) fcBufChar(&b, '-');
        else if (t == TT_LParen) fcBufChar(&b, '(');
        else if (t == TT_RParen) fcBufChar(&b, ')');
        else if (FDXT(s, i)->lexeme) {
            if (i > from && FDXTY(s, i - 1) == TT_Identifier && t == TT_Identifier) fcBufChar(&b, ' ');
            fcBufStr(&b, FDXT(s, i)->lexeme);
        }
    }
    return fcBufDone(s->c, &b);
}
/* the first token behind `from` that cannot be of a unit */
static int fdxUnitEnd(const FdxScan* s, int from, int end) {
    int i;
    for (i = from; i < end && !(i > from && FDXT(s, i)->newlineBefore); i++) {
        FcTokenType t = FDXTY(s, i);
        if (!(fdxWord(FDXT(s, i)) || t == TT_Star || t == TT_Slash || t == TT_Caret || t == TT_Minus || t == TT_LParen || t == TT_RParen)) break;
    }
    return i;
}
/* `[prefixed|unprefixed] unit Name : symbol [{ coerce [to|from] base => ... }]` at i (the word `unit`) */
static void fdxUnitDeclaration(FdxScan* s, int i) {
    FdxUnitDecl* u;
    int j, close;
    if (i + 3 >= s->ntok || !fdxWord(FDXT(s, i + 1)) || FDXTY(s, i + 2) != TT_Colon || !fdxWord(FDXT(s, i + 3))) return;
    u = (FdxUnitDecl*)fcAlloc(s->c, sizeof *u);
    u->name = FDXT(s, i + 1)->lexeme;
    u->symbol = FDXT(s, i + 3)->lexeme;
    u->prefixed = i > 0 && FDXTY(s, i - 1) == TT_Identifier && !strcmp(FDXT(s, i - 1)->lexeme, "prefixed");
    if (i + 4 < s->ntok && FDXTY(s, i + 4) == TT_LBrace) {
        close = fdxMatchBrace(s, i + 4);
        for (j = i + 5; j < close; j++) {
            if (FDXTY(s, j) != TT_Identifier || strcmp(FDXT(s, j)->lexeme, "coerce") != 0) continue;
            j++;
            if (j + 1 < close && FDXTY(s, j) == TT_Identifier && (!strcmp(FDXT(s, j)->lexeme, "to") || !strcmp(FDXT(s, j)->lexeme, "from")) && fdxWord(FDXT(s, j + 1))) j++;
            u->base = fdxUnitText(s, j, fdxUnitEnd(s, j, close));
            break;
        }
    }
    fcListAdd(s->c, s->f->units, u);
}
/* ---- types and lambdas ---- */
/* The type before a name at i (the declaration `[defined] T[<...>] [lambda...] [[]] Name`): the index of the name, or -1; the range of the type tokens */
static int fdxReadType(FdxScan* s, int i, int end, int* tFrom, int* tTo, bool* isDefined, bool* isArray) {
    int j = i;
    const char* head;
    *isDefined = false;
    *isArray = false;
    s->typeUnit = NULL;
    s->typeFrozen = j + 1 < end && FDXTY(s, j) == TT_Identifier && !strcmp(FDXT(s, j)->lexeme, "frozen") && (fdxTypeKeyword(FDXTY(s, j + 1)) || FDXTY(s, j + 1) == TT_Identifier) && !FDXT(s, j + 1)->newlineBefore;
    if (s->typeFrozen) j++;   /* (`frozen int Xs[]`; `frozen Dog {` has no name behind it: -1) */
    if (j + 1 < end && FDXTY(s, j) == TT_Identifier && !strcmp(FDXT(s, j)->lexeme, "defined") && (fdxTypeKeyword(FDXTY(s, j + 1)) || FDXTY(s, j + 1) == TT_Identifier) && !FDXT(s, j + 1)->newlineBefore) {
        *isDefined = true;
        j++;
    } else if (j + 2 < end && FDXTY(s, j) == TT_Undefined && !FDXT(s, j + 1)->newlineBefore && (fdxTypeKeyword(FDXTY(s, j + 1)) || (FDXTY(s, j + 1) == TT_Identifier && strcmp(FDXT(s, j + 1)->lexeme, "lambda") != 0))) {
        int at = fdxReadType(s, j + 1, end, tFrom, tTo, isDefined, isArray);   /* (`undefined T TryReceive()`: `undefined` in front of a type; `undefined Name(...)` is the method without a result) */
        if (at >= 0) return at;
        *isDefined = false;
        *isArray = false;
    }
    *tFrom = j;
    if (j >= end) return -1;
    if (fdxTypeKeyword(FDXTY(s, j))) {
        head = FDXT(s, j)->lexeme;
        j++;
        if (j + 2 < end && FDXTY(s, j) == TT_LBracket && FDXTY(s, j + 1) == TT_IntLiteral && FDXTY(s, j + 2) == TT_RBracket) j += 3;   /* int[4]: a fixed array */
        while (j < end && FDXTY(s, j) == TT_Star) j++;
    } else if (FDXTY(s, j) == TT_Undefined) {
        head = FDXT(s, j)->lexeme;
        j++;
    } else if (FDXTY(s, j) == TT_Identifier) {
        /* (`generic List`: an object of the generic class with whatever type arguments - the word before the name of a class, SPEC 5.8) */
        if (!strcmp(FDXT(s, j)->lexeme, "generic") && j + 1 < end && FDXTY(s, j + 1) == TT_Identifier && !FDXT(s, j + 1)->newlineBefore
            && FDXT(s, j + 1)->lexeme[0] >= 'A' && FDXT(s, j + 1)->lexeme[0] <= 'Z') j++;
        head = FDXT(s, j)->lexeme;
        j++;
        while (j + 1 < end && FDXTY(s, j) == TT_Dot && FDXTY(s, j + 1) == TT_Identifier) { j += 2; }
    } else return -1;
    if (j < end && FDXTY(s, j) == TT_Lt) {
        int after = fdxSkipAngles(s, j);
        if (after == j + 1) return -1;
        j = after;
    }
    {   /* (`int[] lambda<string> f`, `float:m lambda<int> f`: the array, the number with its unit that is the result of a lambda type) */
        int b = j;
        if (j + 1 < end && FDXTY(s, j) == TT_Colon && fdxTypeKeyword(FDXTY(s, *tFrom))) {
            for (b = j + 1; b < end && b < j + 16 && !FDXT(s, b)->newlineBefore && strcmp(FDXT(s, b)->lexeme ? FDXT(s, b)->lexeme : "", "lambda"); b++) {
                FcTokenType u = FDXTY(s, b);
                if (!(fdxWord(FDXT(s, b)) || u == TT_Star || u == TT_Slash || u == TT_Caret || u == TT_Minus)) break;
            }
        }
        while (b + 1 < end && FDXTY(s, b) == TT_LBracket && FDXTY(s, b + 1) == TT_RBracket) b += 2;
        if (b > j && b < end && FDXTY(s, b) == TT_Identifier && !strcmp(FDXT(s, b)->lexeme, "lambda") && !FDXT(s, b)->newlineBefore) j = b;
    }
    if (strcmp(head, "lambda") != 0 && j + 1 < end && FDXTY(s, j) == TT_Identifier && !strcmp(FDXT(s, j)->lexeme, "lambda") && !FDXT(s, j)->newlineBefore
        && (FDXTY(s, j + 1) == TT_Identifier || FDXTY(s, j + 1) == TT_Lt)) {
        head = "lambda";
        j++;
    }
    if (strcmp(head, "lambda") == 0) {
        if (j + 1 < end && FDXTY(s, j) == TT_Identifier && FDXTY(s, j + 1) == TT_Lt
            && (!strcmp(FDXT(s, j)->lexeme, "expression") || !strcmp(FDXT(s, j)->lexeme, "field") || !strcmp(FDXT(s, j)->lexeme, "property")
                || !strcmp(FDXT(s, j)->lexeme, "member") || !strcmp(FDXT(s, j)->lexeme, "method") || !strcmp(FDXT(s, j)->lexeme, "selector"))) j++;
        if (j < end && FDXTY(s, j) == TT_Lt) j = fdxSkipAngles(s, j);
        /* (`int lambda<int> lambda<string> f`: the result of a lambda type is a lambda type - `lambda` before its parameter types or a name) */
        while (j + 1 < end && FDXTY(s, j) == TT_Identifier && !strcmp(FDXT(s, j)->lexeme, "lambda") && !FDXT(s, j)->newlineBefore
                && (FDXTY(s, j + 1) == TT_Lt || (FDXTY(s, j + 1) == TT_Identifier && !FDXT(s, j + 1)->newlineBefore))) {
            j++;
            if (j < end && FDXTY(s, j) == TT_Lt) j = fdxSkipAngles(s, j);
        }
    }
    *tTo = j;
    if (j + 1 < end && FDXTY(s, j) == TT_Colon && j > *tFrom && fdxTypeKeyword(FDXTY(s, *tFrom))) {   /* (`float:m/s Speed`: the unit is not part of the text) */
        int past = fdxSkipUnit(s, j, end);
        if (past > j) s->typeUnit = fdxUnitText(s, j + 1, past);
        j = past;
    }
    while (j + 1 < end && FDXTY(s, j) == TT_LBracket && FDXTY(s, j + 1) == TT_RBracket) { *isArray = true; j += 2; }
    if (j < end && FDXTY(s, j) == TT_Identifier && !FDXT(s, j)->newlineBefore) return j;
    *isArray = false;
    return -1;
}

/* `[R] lambda[ flavour][<A, B>]` over [from, to): NULL when the range holds no lambda type */
static FdxLambda* fdxLambdaOf(FdxScan* s, int from, int to) {
    int k, at = -1, a, depth = 0, argFrom;
    FdxLambda* l;
    /* (the `lambda` of the type itself: the last one outside '<...>' - `List<int lambda<int>> lambda<string>`, `int lambda<int> lambda<string>`) */
    for (k = from; k < to; k++) {
        if (FDXTY(s, k) == TT_Lt) depth++;
        else if (FDXTY(s, k) == TT_Gt) depth--;
        else if (depth == 0 && FDXTY(s, k) == TT_Identifier && !strcmp(FDXT(s, k)->lexeme, "lambda")) at = k;
    }
    depth = 0;
    if (at < 0) return NULL;
    l = (FdxLambda*)fcAlloc(s->c, sizeof *l);
    if (at > from) l->ret = fdxTypeText(s, from, at);
    a = at + 1;
    if (a + 1 < to && FDXTY(s, a) == TT_Identifier && FDXTY(s, a + 1) == TT_Lt) { l->flavour = FDXT(s, a)->lexeme; a++; }
    if (a < to && FDXTY(s, a) == TT_Lt) {
        l->args = fcListNew(s->c);
        argFrom = a + 1;
        for (k = a; k < to; k++) {
            FcTokenType t = FDXTY(s, k);
            if (t == TT_Lt) { depth++; continue; }
            if (t == TT_Gt) {
                if (--depth == 0) { if (k > argFrom) fcListAdd(s->c, l->args, (void*)fdxTypeText(s, argFrom, k)); break; }
                continue;
            }
            if (t == TT_Comma && depth == 1) { fcListAdd(s->c, l->args, (void*)fdxTypeText(s, argFrom, k)); argFrom = k + 1; }
        }
    }
    return l;
}

/* a parameter list from the ( at paren: parameters with their types and default texts; *after is the token after the `)` */
static FcList* fdxReadParams(FdxScan* s, int paren, int* after) {
    FcList* r = fcListNew(s->c);
    int close = fdxMatchForward(s, paren, TT_LParen, TT_RParen), k, from, depth = 0, angles = 0;
    if (close < 0) { *after = paren + 1; return r; }
    from = paren + 1;
    for (k = paren + 1; k <= close; k++) {
        FcTokenType t = FDXTY(s, k);
        bool endOfParam = false;
        if (k == close) endOfParam = true;
        else if (t == TT_LParen || t == TT_LBracket || t == TT_LBrace) depth++;
        else if (t == TT_RParen || t == TT_RBracket || t == TT_RBrace) depth--;
        else if (t == TT_Lt && depth == 0) angles++;
        else if (t == TT_Gt && depth == 0 && angles > 0) angles--;
        else if (t == TT_Comma && depth == 0 && angles == 0) endOfParam = true;
        if (endOfParam && k > from) {
            int assign = -1, e = k, n, q;
            FdxParam* p;
            for (q = from; q < k; q++) {
                FcTokenType u = FDXTY(s, q);
                if (u == TT_LParen || u == TT_LBracket || u == TT_LBrace) { int m = u == TT_LParen ? fdxMatchForward(s, q, TT_LParen, TT_RParen) : u == TT_LBracket ? fdxMatchForward(s, q, TT_LBracket, TT_RBracket) : fdxMatchBrace(s, q); if (m > q && m < k) q = m; }
                else if (u == TT_Assign) { assign = q; break; }
            }
            if (assign >= 0) e = assign;
            for (q = from + 1; q < e; q++) if (FDXTY(s, q) == TT_Colon && FDXTY(s, q - 1) == TT_Identifier) { e = q; break; }   /* (`float x : m`: a unit behind the name) */
            for (n = e - 1; n >= from; n--) if (FDXTY(s, n) == TT_Identifier) break;
            if (n >= from) {
                p = (FdxParam*)fcAlloc(s->c, sizeof *p);
                p->name = FDXT(s, n)->lexeme;
                if (n > from) p->type = fdxTypeText(s, from, n);
                if (assign >= 0 && assign + 1 < k) p->def = fdxExprText(s, assign + 1, k);
                fcListAdd(s->c, r, p);
            }
        }
        if (endOfParam) from = k + 1;
    }
    *after = close + 1;
    return r;
}

/* the { of a method, constructor or operator after its parameters: tokens of the head (`: base(...)`, `on this`, `->`) up to the brace, -1 when there is none on the line */
static int fdxFindBodyBrace(const FdxScan* s, int after) {
    int j = after;
    while (j < s->ntok) {
        const FcToken* t = FDXT(s, j);
        if (t->type == TT_LBrace) return j;
        if (t->newlineBefore || t->type == TT_Eof) return -1;
        switch (t->type) {
            case TT_Colon: case TT_Arrow: case TT_On: case TT_Base: case TT_This: case TT_Identifier: case TT_Dot: j++; break;
            case TT_LParen: { int close = fdxMatchForward(s, j, TT_LParen, TT_RParen); if (close < 0) return -1; j = close + 1; break; }
            default: return -1;
        }
    }
    return -1;
}

/* the end of a field initializer: the first token on a new line, `;`, `}`, `)`, `]` or `,` at depth 0 */
static int fdxExpressionEnd(const FdxScan* s, int start, int limit) {
    int depth = 0, k;
    for (k = start; k < limit; k++) {
        const FcToken* t = FDXT(s, k);
        if (t->type == TT_Eof) return k;
        if (depth == 0 && k > start && (t->newlineBefore || t->type == TT_Semicolon || t->type == TT_RBrace || t->type == TT_RParen || t->type == TT_RBracket || t->type == TT_Comma)) return k;
        if (depth == 0 && t->type == TT_Lt) {   /* (`new Dictionary<string, List<int>>(...)`: the comma of type arguments does not end the value) */
            int after = fdxSkipAngles(s, k);
            if (after > k + 1 && after < limit && FDXTY(s, after) == TT_LParen) k = after;
            t = FDXT(s, k);
        }
        if (t->type == TT_LParen || t->type == TT_LBracket || t->type == TT_LBrace) depth++;
        else if (t->type == TT_RParen || t->type == TT_RBracket || t->type == TT_RBrace) depth--;
    }
    return limit;
}

static FdxMember* fdxMemberNew(FdxScan* s, FdxClass* k, const char* name, FdxMemberKind kind, int line, FdxAccess access, bool isStatic, FcList* attrs) {
    FdxMember* m = (FdxMember*)fcAlloc(s->c, sizeof *m);
    m->name = name; m->kind = kind; m->line = line; m->access = access; m->isStatic = isStatic; m->attrs = attrs;
    m->params = NULL;
    fcListAdd(s->c, k->members, m);
    return m;
}

static void fdxSetType(FdxScan* s, FdxMember* m, int tFrom, int tTo, bool isDefined, bool isArray) {
    m->isDefined = isDefined;
    m->isFrozen = s->typeFrozen && isArray;
    m->isArray = isArray;
    m->lambda = fdxLambdaOf(s, tFrom, tTo);
    m->type = m->lambda ? "lambda" : fdxTypeText(s, tFrom, tTo);
    m->unit = s->typeUnit;
}

/* one member declaration at i (a type or a name); the token after it */
static int fdxMember(FdxScan* s, int i, int bodyEnd, FdxClass* k, bool isStatic, bool isOverride, FdxAccess access, FcList* attrs) {
    int start = i, tFrom = i, tTo = i, nameAt, after;
    bool isDefined = false, isArray = false;
    FdxMember* m;
    if (FDXTY(s, i) == TT_Readonly) i++;
    if (i >= bodyEnd) return bodyEnd;
    nameAt = fdxReadType(s, i, bodyEnd, &tFrom, &tTo, &isDefined, &isArray);
    if (nameAt >= 0) i = nameAt;
    else if (fdxTypeKeyword(FDXTY(s, i)) || FDXTY(s, i) == TT_Undefined) return start + 1;
    if (i >= bodyEnd || FDXTY(s, i) != TT_Identifier) return start + 1;
    {
        const char* name = FDXT(s, i)->lexeme;
        int nameIdx = i;
        bool hasType = nameAt >= 0;
        after = i + 1;
        if (after < bodyEnd && FDXTY(s, after) == TT_Lt) after = fdxSkipAngles(s, after);   /* a generic method */
        if (after < bodyEnd && FDXTY(s, after) == TT_LParen) {
            int afterParams, open, close;
            FcList* params = fdxReadParams(s, after, &afterParams);
            open = fdxFindBodyBrace(s, afterParams);
            close = open >= 0 && open < bodyEnd ? fdxMatchBrace(s, open) : -1;
            m = fdxMemberNew(s, k, name, FDX_METHOD, FDXT(s, nameIdx)->line, access, isStatic, attrs);
            m->isOverride = isOverride;
            m->params = params;
            if (hasType) fdxSetType(s, m, tFrom, tTo, isDefined, isArray);
            return close >= 0 ? close + 1 : (afterParams < bodyEnd ? afterParams : bodyEnd);
        }
        if (after < bodyEnd && FDXTY(s, after) == TT_Colon) {   /* a unit: `int Width : mm` */
            int u = after + 1;
            while (u < bodyEnd && !FDXT(s, u)->newlineBefore && FDXTY(s, u) != TT_LBrace && FDXTY(s, u) != TT_Assign && FDXTY(s, u) != TT_Semicolon && FDXTY(s, u) != TT_RBrace) u++;
            s->typeUnit = fdxUnitText(s, after + 1, fdxUnitEnd(s, after + 1, u));
            after = u;
        }
        if (after < bodyEnd && FDXTY(s, after) == TT_LBrace) {
            m = fdxMemberNew(s, k, name, FDX_PROPERTY, FDXT(s, nameIdx)->line, access, isStatic, attrs);
            m->isOverride = isOverride;
            if (hasType) fdxSetType(s, m, tFrom, tTo, isDefined, isArray);
            return fdxMatchBrace(s, after) + 1;
        }
        while (after < bodyEnd && FDXTY(s, after) == TT_LBracket && !FDXT(s, after)->newlineBefore) { int close = fdxMatchForward(s, after, TT_LBracket, TT_RBracket); isArray = true; after = close < 0 ? after + 1 : close + 1; }
        if (after < bodyEnd && FDXTY(s, after) == TT_Assign) {
            int e = fdxExpressionEnd(s, after + 1, bodyEnd);
            m = fdxMemberNew(s, k, name, FDX_FIELD, FDXT(s, nameIdx)->line, access, isStatic, attrs);
            if (hasType) fdxSetType(s, m, tFrom, tTo, isDefined, isArray);
            else if (after + 2 < bodyEnd && FDXTY(s, after + 1) == TT_New && FDXTY(s, after + 2) == TT_Identifier) { m->type = FDXT(s, after + 2)->lexeme; m->isArray = after + 3 < bodyEnd && FDXTY(s, after + 3) == TT_LBracket; }
            after = e;
        } else {
            m = fdxMemberNew(s, k, name, FDX_FIELD, FDXT(s, nameIdx)->line, access, isStatic, attrs);
            if (hasType) fdxSetType(s, m, tFrom, tTo, isDefined, isArray);
        }
        /* `int a, b = 2`: the others share the type and the attributes */
        while (after + 1 < bodyEnd && FDXTY(s, after) == TT_Comma && FDXTY(s, after + 1) == TT_Identifier) {
            int more = after + 1;
            FdxMember* n = fdxMemberNew(s, k, FDXT(s, more)->lexeme, FDX_FIELD, FDXT(s, more)->line, access, isStatic, attrs);
            n->type = m->type; n->lambda = m->lambda; n->isDefined = m->isDefined; n->isFrozen = m->isFrozen; n->isArray = m->isArray; n->unit = m->unit;
            after = more + 1;
            while (after < bodyEnd && FDXTY(s, after) == TT_LBracket && !FDXT(s, after)->newlineBefore) { int close = fdxMatchForward(s, after, TT_LBracket, TT_RBracket); after = close < 0 ? after + 1 : close + 1; }
            if (after < bodyEnd && FDXTY(s, after) == TT_Assign) after = fdxExpressionEnd(s, after + 1, bodyEnd);
        }
        return after;
    }
}

static int fdxSkipToBodyEnd(const FdxScan* s, int from, int bodyEnd) {
    int j = from;
    while (j < bodyEnd && FDXTY(s, j) != TT_LBrace) j++;
    if (j >= bodyEnd) return bodyEnd;
    return fdxMatchBrace(s, j) + 1;
}

static int fdxClassBody(FdxScan* s, int open, FdxClass* k) {
    int bodyEnd = fdxMatchBrace(s, open), i = open + 1;
    bool isStatic = false, isOverride = false;
    FdxAccess defaultAccess = k->kind == FDX_INTERFACE ? FDX_PUBLIC : FDX_PRIVATE;   /* (SPEC 5.1: a member without a modifier is private, a constructor public) */
    FdxAccess access = defaultAccess;
    bool explicitAccess = false;
    FcList* attrs = NULL;
    while (i < bodyEnd) {
        FcTokenType type = FDXTY(s, i);
        if (type == TT_Static) { isStatic = true; i++; continue; }
        if (type == TT_Override) { isOverride = true; i++; continue; }
        if (type == TT_Public) { access = FDX_PUBLIC; explicitAccess = true; i++; continue; }
        if (type == TT_Private) { access = FDX_PRIVATE; explicitAccess = true; i++; continue; }
        if (type == TT_Protected) { access = FDX_PROTECTED; explicitAccess = true; i++; continue; }
        if (type == TT_LBracket) {
            if (i + 1 < bodyEnd && FDXTY(s, i + 1) == TT_Identifier) attrs = fdxJoinAttrs(s, attrs, fdxReadAttributes(s, &i));
            else { int close = fdxMatchForward(s, i, TT_LBracket, TT_RBracket); i = close < 0 ? i + 1 : close + 1; }
            continue;
        }
        if (type == TT_Identifier && !strcmp(FDXT(s, i)->lexeme, "inline") && i + 1 < bodyEnd && FDXTY(s, i + 1) == TT_Identifier && !strcmp(FDXT(s, i + 1)->lexeme, "c") && !FDXT(s, i + 1)->newlineBefore) {
            isStatic = true;
            i += 2;
            continue;
        }
        if (type == TT_Construct) {
            if (i + 1 < bodyEnd && FDXTY(s, i + 1) == TT_LParen) {
                int afterParams;
                FcList* params = fdxReadParams(s, i + 1, &afterParams);
                FdxMember* m = fdxMemberNew(s, k, k->simple, FDX_CONSTRUCTOR, FDXT(s, i)->line, explicitAccess ? access : FDX_PUBLIC, false, attrs);
                m->params = params;
            }
            i = fdxSkipToBodyEnd(s, i, bodyEnd);
        } else if (type == TT_Destruct) {
            i = fdxSkipToBodyEnd(s, i, bodyEnd);
        } else if (type == TT_Operator) {
            i = fdxSkipToBodyEnd(s, i, bodyEnd);
        } else if (type == TT_Identifier || fdxTypeKeyword(type) || type == TT_Undefined || type == TT_Readonly) {
            i = fdxMember(s, i, bodyEnd, k, isStatic, isOverride, access, attrs);
        } else { i++; continue; }
        isStatic = false; isOverride = false; explicitAccess = false; access = defaultAccess; attrs = NULL;
    }
    return bodyEnd + 1;
}

static const char* fdxCurrentNs(const FdxScan* s) { return s->nsNames->count > 0 ? (const char*)s->nsNames->items[s->nsNames->count - 1] : ""; }
static const char* fdxQualify(FdxScan* s, const char* simple) { const char* ns = fdxCurrentNs(s); return ns[0] ? fcFmt(s->c, "%s.%s", ns, simple) : simple; }

static FdxClass* fdxClassNew(FdxScan* s, const char* simple, FdxKind kind, int line, FcList* attrs) {
    FdxClass* k = (FdxClass*)fcAlloc(s->c, sizeof *k);
    k->simple = simple;
    k->name = fdxQualify(s, simple);
    k->ns = fdxCurrentNs(s);
    k->kind = kind;
    k->line = line;
    k->attrs = attrs ? attrs : fcListNew(s->c);
    k->bases = fcListNew(s->c);
    k->members = fcListNew(s->c);
    k->values = fcListNew(s->c);
    k->usings = s->f->usings;
    k->file = s->f;
    fcListAdd(s->c, s->f->classes, k);
    return k;
}

static int fdxClass(FdxScan* s, int i, FdxKind kind, FcList* attrs) {
    FdxClass* k;
    bool isActor = FDXTY(s, i) == TT_Actor;
    i++;
    if (kind == FDX_CLASS && i < s->ntok && FDXTY(s, i) == TT_Extends) {   /* an extension of a built-in type: no class of the index */
        while (i < s->ntok && FDXTY(s, i) != TT_LBrace && FDXTY(s, i) != TT_Eof && !FDXT(s, i)->newlineBefore) i++;
        return i < s->ntok && FDXTY(s, i) == TT_LBrace ? fdxMatchBrace(s, i) + 1 : i;
    }
    if (i >= s->ntok || FDXTY(s, i) != TT_Identifier) return i;
    if (i + 1 < s->ntok && FDXTY(s, i + 1) == TT_LParen) return i;
    k = fdxClassNew(s, FDXT(s, i)->lexeme, kind, FDXT(s, i)->line, attrs);
    k->isActor = isActor;
    i++;
    if (i < s->ntok && FDXTY(s, i) == TT_Lt) {
        int after = fdxSkipAngles(s, i);
        if (after > i + 1) { k->typeParams = fdxTypeText(s, i + 1, after - 1); i = after; }
    }
    if (i < s->ntok && FDXTY(s, i) == TT_Colon) {
        int from;
        i++;
        from = i;
        while (i <= s->ntok) {
            FcTokenType t = i < s->ntok ? FDXTY(s, i) : TT_Eof;
            bool where = t == TT_Identifier && !strcmp(FDXT(s, i)->lexeme, "where");
            if (t == TT_Lt) { int after = fdxSkipAngles(s, i); i = after > i + 1 ? after : i + 1; continue; }
            if (t == TT_Comma || t == TT_LBrace || t == TT_Eof || where) {
                if (i > from) fcListAdd(s->c, k->bases, (void*)fdxTypeText(s, from, i));
                if (t == TT_Comma) { i++; from = i; continue; }
                break;
            }
            i++;
        }
    }
    while (i < s->ntok && FDXTY(s, i) != TT_LBrace && FDXTY(s, i) != TT_Eof) i++;
    if (i >= s->ntok || FDXTY(s, i) != TT_LBrace) return i;
    return fdxClassBody(s, i, k);
}

static int fdxEnum(FdxScan* s, int i, bool isFlag, FcList* attrs) {
    FdxClass* k;
    int bodyEnd;
    int64_t next = 0;
    i++;
    if (i >= s->ntok || FDXTY(s, i) != TT_Identifier) return i;
    k = fdxClassNew(s, FDXT(s, i)->lexeme, FDX_ENUM, FDXT(s, i)->line, attrs);
    k->isFlag = isFlag;
    i++;
    if (i >= s->ntok || FDXTY(s, i) != TT_LBrace) return i;
    bodyEnd = fdxMatchBrace(s, i);
    i++;
    while (i < bodyEnd) {
        if (FDXTY(s, i) == TT_Identifier) {
            FdxEnumValue* v = (FdxEnumValue*)fcAlloc(s->c, sizeof *v);
            int e, q;
            v->name = FDXT(s, i)->lexeme;
            v->line = FDXT(s, i)->line;
            v->value = next;
            i++;
            e = i;
            while (e < bodyEnd && FDXTY(s, e) != TT_Comma) e++;
            if (i < bodyEnd && FDXTY(s, i) == TT_Assign) {   /* the value is an int literal, a leading minus included (the resolver takes no other expression) */
                bool neg = i + 1 < e && FDXTY(s, i + 1) == TT_Minus;
                q = i + 1 + (neg ? 1 : 0);
                if (q < e && FDXTY(s, q) == TT_IntLiteral && q + 1 == e) { v->value = neg ? (int64_t)(0 - (uint64_t)FDXT(s, q)->intValue) : FDXT(s, q)->intValue; v->written = true; }
            }
            for (q = 0; q < k->values->count; q++) {
                const FdxEnumValue* o = (const FdxEnumValue*)k->values->items[q];
                if (o->value == v->value && !o->aliasOf) { v->aliasOf = o->name; break; }
            }
            next = v->value + 1;
            fcListAdd(s->c, k->values, v);
            i = e;
        } else i++;
    }
    return bodyEnd + 1;
}

static bool fdxIsModifier(const FcToken* t) { return t->type == TT_Public || t->type == TT_Private || t->type == TT_Protected || t->type == TT_Static; }

static void fdxScanTokens(FdxScan* s) {
    int i = 0;
    FcList* pending = NULL;
    while (i < s->ntok && FDXTY(s, i) != TT_Eof) {
        FcTokenType t = FDXTY(s, i);
        while (s->nsEnds->count > 0 && (int)(intptr_t)s->nsEnds->items[s->nsEnds->count - 1] < i) { s->nsEnds->count--; s->nsNames->count--; }
        if (t == TT_Namespace) {
            int m = i + 1;
            if (m < s->ntok && FDXTY(s, m) == TT_Identifier) {
                const char* name = FDXT(s, m)->lexeme;
                m++;
                while (m + 1 < s->ntok && FDXTY(s, m) == TT_Dot && FDXTY(s, m + 1) == TT_Identifier) { name = fcFmt(s->c, "%s.%s", name, FDXT(s, m + 1)->lexeme); m += 2; }
                if (m < s->ntok && FDXTY(s, m) == TT_LBrace) {
                    fcListAdd(s->c, s->nsNames, (void*)fdxQualify(s, name));
                    fcListAdd(s->c, s->nsEnds, (void*)(intptr_t)fdxMatchBrace(s, m));
                    i = m + 1;
                    pending = NULL;
                    continue;
                }
            }
            i++;
            continue;
        }
        if (t == TT_LBracket && i + 1 < s->ntok && FDXTY(s, i + 1) == TT_Identifier) { pending = fdxJoinAttrs(s, pending, fdxReadAttributes(s, &i)); continue; }
        if (t == TT_Class || t == TT_Actor) { i = fdxClass(s, i, FDX_CLASS, pending); pending = NULL; continue; }
        if (t == TT_Interface) { i = fdxClass(s, i, FDX_INTERFACE, pending); pending = NULL; continue; }
        if (t == TT_Enum) { i = fdxEnum(s, i, false, pending); pending = NULL; continue; }
        if (t == TT_Identifier && !strcmp(FDXT(s, i)->lexeme, "flag") && i + 1 < s->ntok && FDXTY(s, i + 1) == TT_Enum) { i = fdxEnum(s, i + 1, true, pending); pending = NULL; continue; }
        if (t == TT_Identifier && !strcmp(FDXT(s, i)->lexeme, "unit")) fdxUnitDeclaration(s, i);
        if (!fdxIsModifier(FDXT(s, i))) pending = NULL;
        if (!fdxIsModifier(FDXT(s, i)) && t != TT_Semicolon && t != TT_RBrace) s->f->topLevelCode = true;
        i++;
    }
}

/* ---- the files ---- */
static uint64_t fdxHash(const char* path, const uint16_t* text, int len, const char* symbolsKey) {
    uint64_t h = 1469598103934665603ULL;
    const char* p;
    int i;
    for (p = path; *p; p++) { h ^= (unsigned char)*p; h *= 1099511628211ULL; }
    h ^= 0xFF; h *= 1099511628211ULL;
    for (i = 0; i < len; i++) { h ^= text[i]; h *= 1099511628211ULL; }
    h ^= 0xFE; h *= 1099511628211ULL;
    for (p = symbolsKey ? symbolsKey : ""; *p; p++) { h ^= (unsigned char)*p; h *= 1099511628211ULL; }
    return h;
}

static FdxFile* fdxFileNew(const char* path, uint64_t hash, int bytes) {
    FcCtx* c = (FcCtx*)malloc(sizeof *c);
    FdxFile* f;
    if (!c) fbOutOfMemory();
    fcCtxInit(c);
    f = (FdxFile*)fcAlloc(c, sizeof *f);
    f->c = c;
    f->path = fcStr(c, path);
    f->hash = hash;
    f->bytes = bytes;
    f->classes = fcListNew(c);
    f->usings = fcListNew(c);
    f->imports = fcListNew(c);
    f->includes = fcListNew(c);
    f->units = fcListNew(c);
    f->inactive = fcListNew(c);
    return f;
}
static void fdxFileFree(FdxFile* f) { FcCtx* c = f->c; fcCtxFree(c); free(c); }

static bool fdxIsMarkupPath(const char* path) { return fcEndsWith(path, ".fxml"); }

/* the pass over the lines: `#using`, `#import`, `#include`, the runs the conditional directives leave out (as `inactive` of serve: the #define/#undef of the file count);
 * the work copy has them blanked (and every directive line), so the tokens are those of the active text and the offsets, lines and columns are the file's */
static void fdxLines(FdxFile* f, const uint16_t* src, int len, uint16_t* work, const FcList* defines) {
    FcCtx t;
    FcCondState cond = {0};
    int line = 1, s0 = 0, runStart = 0, i;
    volatile bool broken = false;
    fcCtxInit(&t);
    fcSymbolsForHost(&t, t.symbols);
    for (i = 0; defines && i < defines->count; i++) fcSymbolsAdd(&t, t.symbols, (const char*)defines->items[i]);
    memcpy(work, src, sizeof(uint16_t) * (size_t)len);
    work[len] = 0;
    while (s0 <= len) {
        int e = s0, te;
        FcSlice text, arg;
        const char* name = NULL;
        bool hasArg = false, directive = false, blank = false, active;
        volatile bool handled = false;
        while (e < len && src[e] != '\n') e++;
        te = e;
        while (te > s0 && src[te - 1] == '\r') te--;
        text.p = src + s0; text.n = te - s0;
        if (fcDirectiveLine(&t, text, &name, &arg, &hasArg)) {
            if (!broken) {
                FC_TRY(&t) {
                    if (!fcAsciiIEq(name, "error")) handled = fcCondTryHandle(&t, &cond, name, arg, line, t.symbols);
                    if (handled && (fcAsciiIEq(name, "if") || fcAsciiIEq(name, "ifdef") || fcAsciiIEq(name, "ifndef") || fcAsciiIEq(name, "elif") || fcAsciiIEq(name, "else"))) f->conditional = true;
                } FC_CATCH(&t) {
                    broken = true;   /* an #if that cannot be read: the rest counts as active (serve's `inactive` ends its answer there) */
                } FC_END_TRY;
            }
            blank = true;   /* every directive line is blanked: the tokens are those of the code */
            directive = handled;
            if (!broken && !handled && fcCondActive(&cond) && hasArg) {
                FcSlice a = fcSliceTrim(arg);
                if (fcAsciiIEq(name, "using")) { const char* u = fcSliceText(f->c, a); if (!fcListHasStr(f->usings, u)) fcListAdd(f->c, f->usings, (void*)u); }
                else if (fcAsciiIEq(name, "import") || fcAsciiIEq(name, "include")) {
                    if (a.n >= 2 && a.p[0] == '"' && a.p[a.n - 1] == '"') { FcSlice inner; inner.p = a.p + 1; inner.n = a.n - 2; fcListAdd(f->c, fcAsciiIEq(name, "import") ? f->imports : f->includes, (void*)fcSliceText(f->c, inner)); }
                }
            }
        }
        if (blank) {
            for (i = s0; i < te; i++) work[i] = ' ';
        }
        active = broken || fcCondActive(&cond);
        if (!active && !directive) {
            for (i = s0; i < te; i++) work[i] = ' ';
            if (!runStart) runStart = line;
        }
        if ((directive || active) && runStart) { fcListAdd(f->c, f->inactive, (void*)(intptr_t)runStart); fcListAdd(f->c, f->inactive, (void*)(intptr_t)(line - 1)); runStart = 0; }
        if (e >= len) break;
        s0 = e + 1;
        line++;
    }
    if (runStart) { fcListAdd(f->c, f->inactive, (void*)(intptr_t)runStart); fcListAdd(f->c, f->inactive, (void*)(intptr_t)line); }
    f->lines = line;
    free(cond.frames);
    fcCtxFree(&t);
}

/* ---- the root of a .fxml: the class it stands for (the body is Parse's, phase 1; here the start tag of the root only) ---- */
typedef struct FdxXmlAttr { const char* name; const char* value; } FdxXmlAttr;

static bool fdxXmlNameChar(uint16_t ch) { return ch > ' ' && ch != '=' && ch != '>' && ch != '/' && ch != '"' && ch != '\'' && ch != '<'; }

/* the root start tag at or after `at`: its name and attributes; false when there is none */
static bool fdxXmlRoot(FdxFile* f, const uint16_t* s, int n, const char** tag, FcList* attrs) {
    int i = 0;
    while (i < n) {
        if (s[i] != '<') { i++; continue; }
        if (i + 3 < n && s[i + 1] == '!' && s[i + 2] == '-' && s[i + 3] == '-') {
            i += 4;
            while (i + 2 < n && !(s[i] == '-' && s[i + 1] == '-' && s[i + 2] == '>')) i++;
            i += 3;
            continue;
        }
        if (i + 1 < n && (s[i + 1] == '?' || s[i + 1] == '!')) { while (i < n && s[i] != '>') i++; i++; continue; }
        break;
    }
    if (i >= n || s[i] != '<') return false;
    {
        int a = ++i;
        while (i < n && fdxXmlNameChar(s[i])) i++;
        if (i == a) return false;
        *tag = fc8FromU16(f->c, s + a, i - a);
    }
    while (i < n) {
        int a, e;
        while (i < n && fcIsWhiteSpace(s[i])) i++;
        if (i >= n || s[i] == '>' || (s[i] == '/' && i + 1 < n && s[i + 1] == '>')) break;
        a = i;
        while (i < n && fdxXmlNameChar(s[i])) i++;
        if (i == a) { i++; continue; }
        e = i;
        while (i < n && fcIsWhiteSpace(s[i])) i++;
        if (i < n && s[i] == '=') {
            FdxXmlAttr* at = (FdxXmlAttr*)fcAlloc(f->c, sizeof *at);
            int q, v;
            i++;
            while (i < n && fcIsWhiteSpace(s[i])) i++;
            at->name = fc8FromU16(f->c, s + a, e - a);
            if (i < n && (s[i] == '"' || s[i] == '\'')) {
                q = s[i++];
                v = i;
                while (i < n && s[i] != q) i++;
                at->value = fc8FromU16(f->c, s + v, i - v);
                if (i < n) i++;
            } else {
                v = i;
                while (i < n && !fcIsWhiteSpace(s[i]) && s[i] != '>' && s[i] != '/') i++;
                at->value = fc8FromU16(f->c, s + v, i - v);
            }
            fcListAdd(f->c, attrs, at);
        }
    }
    return true;
}
static const char* fdxXmlGet(const FcList* attrs, const char* name) {
    int i;
    for (i = 0; i < attrs->count; i++) { const FdxXmlAttr* a = (const FdxXmlAttr*)attrs->items[i]; if (fcAsciiIEq(a->name, name)) return a->value; }
    return NULL;
}
static bool fdxIsIdentifier(const char* s) {
    if (!s || !*s || !(isalpha((unsigned char)*s) || *s == '_')) return false;
    for (; *s; s++) if (!(isalnum((unsigned char)*s) || *s == '_')) return false;
    return true;
}

static void fdxScanMarkup(FdxFile* f, const uint16_t* text, int len) {
    const char* tag = NULL;
    FcList* attrs = fcListNew(f->c);
    const char *cls, *base, *ns, *local, *colon;
    FdxClass* k;
    int i;
    f->isMarkup = true;
    f->lines = 1;
    for (i = 0; i < len; i++) if (text[i] == '\n') f->lines++;
    if (!fdxXmlRoot(f, text, len, &tag, attrs)) return;
    cls = fdxXmlGet(attrs, "Class");
    base = fdxXmlGet(attrs, "Base");
    ns = fdxXmlGet(attrs, "namespace");
    if (!fdxIsIdentifier(cls)) {
        /* no usable Class: the name of the file (the generator reports the missing attribute; the index still has the class) */
        const char* slash = strrchr(f->path, '/'), *file = slash ? slash + 1 : f->path, *dot = strchr(file, '.');
        cls = fcStrN(f->c, file, dot ? (size_t)(dot - file) : strlen(file));
    }
    if (!fdxIsIdentifier(base)) base = fcFmt(f->c, "%sBase", cls);
    k = (FdxClass*)fcAlloc(f->c, sizeof *k);
    k->simple = base;
    k->ns = ns && *ns ? ns : "";
    k->name = k->ns[0] ? fcFmt(f->c, "%s.%s", k->ns, base) : base;
    k->kind = FDX_CLASS;
    k->line = 1;
    k->attrs = fcListNew(f->c);
    k->bases = fcListNew(f->c);
    k->members = fcListNew(f->c);
    k->values = fcListNew(f->c);
    k->usings = f->usings;
    k->generated = true;
    k->fxml = f->path;
    k->root = tag;
    k->rootClass = cls;
    k->file = f;
    colon = strchr(tag, ':');
    local = colon ? colon + 1 : tag;
    if (!colon && (fcAsciiIEq(tag, "Window") || fcAsciiIEq(tag, "View"))) {
        /* the reserved roots: the library classes with their boilerplate (packages/ui/94_markup.fire) */
        fcListAdd(f->c, k->bases, (void*)(fcAsciiIEq(tag, "Window") ? "UI.Markup.Window" : "UI.Markup.View"));
    } else if (colon) {
        const char* prefix = fcStrN(f->c, tag, (size_t)(colon - tag)), *bound = NULL;
        int a;
        if (!strcmp(prefix, "local")) bound = ns && *ns ? ns : NULL;
        for (a = 0; !bound && a < attrs->count; a++) {
            const FdxXmlAttr* x = (const FdxXmlAttr*)attrs->items[a];
            if (!strncmp(x->name, "namespace:", 10) && !strcmp(x->name + 10, prefix)) bound = x->value;
        }
        fcListAdd(f->c, k->bases, (void*)(bound ? fcFmt(f->c, "%s.%s", bound, local) : tag));
    } else {
        fcListAdd(f->c, k->bases, (void*)fcFmt(f->c, "UI.%s", local));   /* the default element namespace */
        k->baseGuessed = true;
    }
    /* the classes the markup uses: every `<prefix:Name` of the text, the prefix as the root binds it (`local` is the namespace of the markup) */
    k->uses = fcListNew(f->c);
    for (i = 0; i + 2 < len; i++) {
        int a, e, c0;
        if (text[i] == '<' && i + 3 < len && text[i + 1] == '!' && text[i + 2] == '-' && text[i + 3] == '-') {
            i += 4;
            while (i + 2 < len && !(text[i] == '-' && text[i + 1] == '-' && text[i + 2] == '>')) i++;
            i += 2;
            continue;
        }
        if (text[i] != '<' || !(isalpha((int)text[i + 1]) && text[i + 1] < 128)) continue;
        a = i + 1;
        e = a;
        c0 = -1;
        while (e < len && fdxXmlNameChar(text[e])) { if (text[e] == ':' && c0 < 0) c0 = e; e++; }
        if (c0 > a && e > c0 + 1) {
            const char* prefix = fc8FromU16(f->c, text + a, c0 - a);
            const char* name = fc8FromU16(f->c, text + c0 + 1, e - c0 - 1);
            const char* bound = NULL;
            int at;
            bool seen = false;
            if (!strcmp(prefix, "local")) bound = ns && *ns ? ns : NULL;
            for (at = 0; !bound && at < attrs->count; at++) {
                const FdxXmlAttr* x = (const FdxXmlAttr*)attrs->items[at];
                if (!strncmp(x->name, "namespace:", 10) && !strcmp(x->name + 10, prefix)) bound = x->value;
            }
            if (strcmp(prefix, "local") != 0 && !bound) continue;
            {
                const char* q = bound ? fcFmt(f->c, "%s.%s", bound, name) : name;
                for (at = 0; at < k->uses->count; at++) if (!strcmp((const char*)k->uses->items[at], q)) seen = true;
                if (!seen) fcListAdd(f->c, k->uses, (void*)q);
            }
        }
        i = e > i ? e - 1 : i;
    }
    if (!(!colon && (fcAsciiIEq(tag, "Window") || fcAsciiIEq(tag, "View")))) {
        /* the class of an element root carries [Markup] (the generator writes it): the class of the code-behind derives from it and has its own [Markup] */
        FdxAttr* mk = (FdxAttr*)fcAlloc(f->c, sizeof *mk);
        mk->name = "Markup";
        mk->line = 1;
        mk->args = fcListNew(f->c);
        fcListAdd(f->c, k->attrs, mk);
    }
    fcListAdd(f->c, f->classes, k);
}

static FdxCache* fdxCacheNew(void) {
    FdxCache* ca = (FdxCache*)calloc(1, sizeof *ca);
    if (!ca) fbOutOfMemory();
    ca->c = (FcCtx*)malloc(sizeof *ca->c);
    if (!ca->c) fbOutOfMemory();
    fcCtxInit(ca->c);
    fcDictInit(ca->c, &ca->files, FC_KEY_STR);
    return ca;
}
static void fdxCacheFree(FdxCache* ca) {
    if (!ca) return;
    FC_DICT_EACH(&ca->files, e) fdxFileFree((FdxFile*)e->value);
    fcCtxFree(ca->c);
    free(ca->c);
    free(ca);
}

/* The scan of one file (a .fxml: its root), from the cache when the path, the text and the symbols are the same. `defines`: the symbols on top of those of the host */
static FdxFile* fdxScanFile(FdxCache* ca, const char* path, const uint16_t* text, int len, const FcList* defines) {
    char symbolsKey[512];
    uint64_t h;
    const char* key;
    FdxFile* f;
    int i;
    FcTokens ts;
    uint16_t* work;
    FdxScan s;
    volatile bool ok = false;
    symbolsKey[0] = 0;
    for (i = 0; defines && i < defines->count && strlen(symbolsKey) < 400; i++) { strcat(symbolsKey, (const char*)defines->items[i]); strcat(symbolsKey, ","); }
    h = fdxHash(path, text, len, symbolsKey);
    if (ca) {
        void* known;
        key = fcFmt(ca->c, "%016llx", (unsigned long long)h);
        if (fcDictTry(&ca->files, key, &known)) { ca->hits++; return (FdxFile*)known; }
        ca->misses++;
    }
    f = fdxFileNew(path, h, len);
    if (fdxIsMarkupPath(path)) fdxScanMarkup(f, text, len);
    else {
        work = (uint16_t*)malloc(sizeof(uint16_t) * (size_t)(len + 1));
        if (!work) fbOutOfMemory();
        fdxLines(f, text, len, work, defines);
        FC_TRY(f->c) {
            ts = fcTokenize(f->c, work, len);
            ok = true;
        } FC_CATCH(f->c) {
            ok = false;
        } FC_END_TRY;
        if (!ok) f->lexFailed = true;
        else {
            memset(&s, 0, sizeof s);
            s.f = f; s.c = f->c; s.tok = ts.items; s.ntok = ts.count;
            s.P = fcParserNew(f->c, ts);
            s.nsNames = fcListNew(f->c);
            s.nsEnds = fcListNew(f->c);
            f->tokens = ts.count;
            FC_TRY(f->c) {
                fdxScanTokens(&s);
            } FC_CATCH(f->c) {
                f->lexFailed = true;   /* (only an internal limit: whatever was found stays) */
            } FC_END_TRY;
        }
        free(work);
    }
    if (ca) fcDictPut(&ca->files, fcStr(ca->c, key), f);
    return f;
}

/* What the markup reads of a scanned file, as one number (serve.c svJobGenerate: the script of a .fxml is made again only when a declaration changed, not
 * after every key in a body): everything of the scan but the lines and sizes. The style key of a class is read out of the file by its line (markupderive.c
 * fmdStyleKey): a file with one counts with its text. */
static uint64_t fdxMix(uint64_t h, uint64_t v) { return (h ^ v) * 1099511628211ULL ^ (h >> 29); }
static uint64_t fdxMixText(uint64_t h, const char* s) {
    if (!s) return fdxMix(h, 0x1FF);
    for (; *s; s++) h = fdxMix(h, (uint8_t)*s);
    return fdxMix(h, 0x100);
}
static uint64_t fdxMixTexts(uint64_t h, const FcList* l) {
    int i;
    if (!l) return fdxMix(h, 0x1FE);
    for (i = 0; i < l->count; i++) h = fdxMixText(h, (const char*)l->items[i]);
    return fdxMix(h, (uint64_t)l->count);
}
static uint64_t fdxMixAttrs(uint64_t h, const FcList* l) {
    int i;
    for (i = 0; l && i < l->count; i++) { const FdxAttr* a = (const FdxAttr*)l->items[i]; h = fdxMixTexts(fdxMixText(h, a->name), a->args); }
    return fdxMix(h, (uint64_t)(l ? l->count : -1));
}
static uint64_t fdxDeclarations(const FdxFile* f) {
    uint64_t h = 1469598103934665603ULL;
    int i, k, q;
    h = fdxMixTexts(fdxMixTexts(fdxMixTexts(h, f->usings), f->imports), f->includes);
    h = fdxMix(h, (uint64_t)((f->isMarkup ? 1 : 0) | (f->lexFailed ? 2 : 0) | (f->conditional ? 4 : 0) | (f->topLevelCode ? 8 : 0)));
    for (i = 0; i < f->units->count; i++) {
        const FdxUnitDecl* u = (const FdxUnitDecl*)f->units->items[i];
        h = fdxMix(fdxMixText(fdxMixText(fdxMixText(h, u->name), u->symbol), u->base), u->prefixed ? 1 : 0);
    }
    for (i = 0; i < f->classes->count; i++) {
        const FdxClass* x = (const FdxClass*)f->classes->items[i];
        h = fdxMixText(fdxMixText(fdxMixText(h, x->name), x->simple), x->ns);
        h = fdxMix(h, (uint64_t)((int)x->kind * 16 + (x->isFlag ? 1 : 0) + (x->isActor ? 2 : 0) + (x->generated ? 4 : 0) + (x->baseGuessed ? 8 : 0)));
        h = fdxMixAttrs(fdxMixTexts(fdxMixTexts(fdxMixTexts(h, x->bases), x->usings), x->uses), x->attrs);
        h = fdxMixText(fdxMixText(fdxMixText(fdxMixText(h, x->typeParams), x->fxml), x->root), x->rootClass);
        for (k = 0; x->members && k < x->members->count; k++) {
            const FdxMember* m = (const FdxMember*)x->members->items[k];
            if (m->name && strcmp(m->name, "StyleKey") == 0) return f->hash;
            h = fdxMixText(fdxMixText(fdxMixText(h, m->name), m->type), m->unit);
            h = fdxMix(h, (uint64_t)((int)m->kind * 256 + (int)m->access * 16 + (m->isStatic ? 1 : 0) + (m->isOverride ? 2 : 0) + (m->isDefined ? 4 : 0) + (m->isArray ? 8 : 0) + (m->isFrozen ? 256 * 256 : 0)));
            if (m->lambda) h = fdxMixTexts(fdxMixText(fdxMixText(h, m->lambda->ret), m->lambda->flavour), m->lambda->args);
            for (q = 0; m->params && q < m->params->count; q++) {
                const FdxParam* p = (const FdxParam*)m->params->items[q];
                h = fdxMixText(fdxMixText(fdxMixText(h, p->name), p->type), p->def);
            }
            h = fdxMixAttrs(fdxMix(h, (uint64_t)(m->params ? m->params->count : -1)), m->attrs);
        }
        h = fdxMix(h, (uint64_t)(x->members ? x->members->count : -1));
        for (k = 0; x->values && k < x->values->count; k++) {
            const FdxEnumValue* v = (const FdxEnumValue*)x->values->items[k];
            h = fdxMix(fdxMixText(fdxMixText(h, v->name), v->aliasOf), (uint64_t)v->value * 2 + (v->written ? 1 : 0));
        }
        h = fdxMix(h, (uint64_t)(x->values ? x->values->count : -1));
    }
    return h;
}

/* ---- the index of a set of files ---- */
static FdxIndex* fdxIndexNew(FcCtx* c) {
    FdxIndex* x = (FdxIndex*)fcAlloc(c, sizeof *x);
    x->c = c;
    fcDictInit(c, &x->classes, FC_KEY_STR);
    fcDictInit(c, &x->resolved, FC_KEY_STR);
    x->order = fcListNew(c);
    x->files = fcListNew(c);
    x->duplicates = fcListNew(c);
    return x;
}
static void fdxIndexAdd(FdxIndex* x, FdxFile* f) {
    int i;
    fcListAdd(x->c, x->files, f);
    for (i = 0; i < f->classes->count; i++) {
        FdxClass* k = (FdxClass*)f->classes->items[i];
        if (fcDictHas(&x->classes, k->name)) { fcListAdd(x->c, x->duplicates, k); continue; }
        fcDictPut(&x->classes, k->name, k);
        fcListAdd(x->c, x->order, k);
    }
}
static FdxClass* fdxClassGet(const FdxIndex* x, const char* name) { return name ? (FdxClass*)fcDictGet((FcDict*)&x->classes, name) : NULL; }

/* the class a written name means seen from class `from` (NULL: no context): the own namespace and its parents, then the global names, then the #using of the file */
static FdxClass* fdxFind(FdxIndex* x, const FdxClass* from, const char* name) {
    FdxClass* k;
    int i;
    if (from) {
        const char* ns = from->ns;
        while (ns && *ns) {
            const char* dot;
            if ((k = fdxClassGet(x, fcFmt(x->c, "%s.%s", ns, name))) != NULL) return k;
            dot = strrchr(ns, '.');
            ns = dot ? fcStrN(x->c, ns, (size_t)(dot - ns)) : "";
        }
    }
    if ((k = fdxClassGet(x, name)) != NULL) return k;
    if (from)
        for (i = 0; i < from->usings->count; i++)
            if ((k = fdxClassGet(x, fcFmt(x->c, "%s.%s", (const char*)from->usings->items[i], name))) != NULL) return k;
    return NULL;
}

/* a type text with the class names it holds qualified (`List<Brush>` -> `List<UI.Brush>`; names the index does not know stay as written) */
static const char* fdxQualified(FdxIndex* x, const FdxClass* from, const char* text) {
    FcBuf b = {0};
    const char* p = text;
    const char* key;
    void* known;
    if (!text) return NULL;
    key = fcFmt(x->c, "%s\n%s", from ? from->name : "", text);
    if (fcDictTry(&x->resolved, key, &known)) return (const char*)known;
    fcBufStr(&b, "");
    while (*p) {
        if (isalpha((unsigned char)*p) || *p == '_') {
            const char* a = p;
            const char* word;
            const FdxClass* k;
            while (isalnum((unsigned char)*p) || *p == '_' || (*p == '.' && (isalpha((unsigned char)p[1]) || p[1] == '_'))) p++;
            word = fcStrN(x->c, a, (size_t)(p - a));
            k = fdxFind(x, from, word);
            fcBufStr(&b, k ? k->name : word);
        } else fcBufChar(&b, *p++);
    }
    {
        const char* r = fcBufDone(x->c, &b);
        fcDictPut(&x->resolved, key, (void*)r);
        return r;
    }
}

/* the base chain of a class, nearest first (the written names resolved; an unknown base ends the chain there: the name stays in `*unknown`) */
FC_LATER static FcList* fdxChain(FdxIndex* x, const FdxClass* k, const char** unknown) {
    FcList* r = fcListNew(x->c);
    int guard = 0;
    if (unknown) *unknown = NULL;
    while (k && guard++ < 64) {
        FdxClass* base = NULL;
        const char* written;
        int i;
        for (i = 0; i < k->bases->count && !base; i++) {
            const char* full = (const char*)k->bases->items[i];
            const char* lt = strchr(full, '<');
            written = lt ? fcStrN(x->c, full, (size_t)(lt - full)) : full;
            base = fdxFind(x, k, written);
            if (base && base->kind == FDX_INTERFACE) base = NULL;   /* interfaces are no base class */
            if (!base && i == 0 && unknown && !fdxFind(x, k, written)) *unknown = written;
        }
        if (!base) break;
        fcListAdd(x->c, r, base);
        k = base;
    }
    return r;
}

/* the cache of the process (the build, serve and the commands share the scans of the same text) */
FC_LATER static FdxCache* fdxGlobalCache(void) {
    static FdxCache* shared;
    if (!shared) shared = fdxCacheNew();
    return shared;
}
/* a file of the disk into the index (false: it cannot be read) */
FC_LATER static bool fdxIndexAddPath(FdxIndex* x, FdxCache* ca, const char* path, const FcList* defines) {
    FcU16 text = {0};
    if (!fcReadText(path, &text)) return false;
    fdxIndexAdd(x, fdxScanFile(ca, path, text.p, text.len, defines));
    fcU16Free(&text);
    return true;
}

/* ---- the dump ---- */
typedef struct FdxCounts { int classes, interfaces, enums, generated, fields, publicFields, lambdas, publicLambdas, properties, methods, ctors, attrs; int scanFields, scanLambdas; } FdxCounts;

static bool fdxCapital(const char* n) { return n[0] >= 'A' && n[0] <= 'Z'; }

static void fdxCount(const FdxIndex* x, FdxCounts* n) {
    int i, j;
    memset(n, 0, sizeof *n);
    for (i = 0; i < x->order->count; i++) {
        const FdxClass* k = (const FdxClass*)x->order->items[i];
        n->attrs += k->attrs->count;
        if (k->generated) n->generated++;
        if (k->kind == FDX_ENUM) { n->enums++; continue; }
        if (k->kind == FDX_INTERFACE) { n->interfaces++; continue; }
        n->classes++;
        for (j = 0; j < k->members->count; j++) {
            const FdxMember* m = (const FdxMember*)k->members->items[j];
            n->attrs += m->attrs ? m->attrs->count : 0;
            switch (m->kind) {
                case FDX_FIELD:
                    if (m->lambda) { n->lambdas++; if (m->access == FDX_PUBLIC && !m->isStatic && fdxCapital(m->name)) n->scanLambdas++; if (m->access == FDX_PUBLIC) n->publicLambdas++; }
                    else { n->fields++; if (m->access == FDX_PUBLIC) n->publicFields++; if (m->access == FDX_PUBLIC && !m->isStatic && fdxCapital(m->name)) n->scanFields++; }
                    break;
                case FDX_PROPERTY: n->properties++; break;
                case FDX_METHOD: n->methods++; break;
                case FDX_CONSTRUCTOR: n->ctors++; break;
            }
        }
    }
}

static void fdxDumpAttrs(FcBuf* b, const char* indent, const FcList* attrs, bool lines) {
    int i, j;
    for (i = 0; attrs && i < attrs->count; i++) {
        const FdxAttr* a = (const FdxAttr*)attrs->items[i];
        fcBufFmt(b, "%s@%s", indent, a->name);
        for (j = 0; j < a->args->count; j++) fcBufFmt(b, "%s%s", j ? ", " : " ", (const char*)a->args->items[j]);
        if (lines) fcBufFmt(b, "  :%d", a->line);
        fcBufChar(b, '\n');
    }
}
static void fdxDumpParams(FdxIndex* x, FcBuf* b, const FdxClass* k, const FcList* params) {
    int i;
    fcBufChar(b, '(');
    for (i = 0; params && i < params->count; i++) {
        const FdxParam* p = (const FdxParam*)params->items[i];
        if (i) fcBufStr(b, ", ");
        if (p->type) fcBufFmt(b, "%s ", fdxQualified(x, k, p->type));
        fcBufStr(b, p->name);
        if (p->def) fcBufFmt(b, " = %s", p->def);
    }
    fcBufChar(b, ')');
}
static const char* fdxAccessWord(FdxAccess a) { return a == FDX_PUBLIC ? "public" : a == FDX_PROTECTED ? "protected" : "private"; }

/* The text of the index: per class its header (name, bases, where it comes from), attributes, members; per enum its values with aliases. Line numbers only with `lines`;
 * the files by their name without the folder (so the dump of a checkout is the dump of another) */
static void fdxDump(FdxIndex* x, FcBuf* b, bool lines) {
    int i, j, a;
    for (i = 0; i < x->order->count; i++) {
        const FdxClass* k = (const FdxClass*)x->order->items[i];
        const char* slash = strrchr(k->file->path, '/');
        const char* file = slash ? slash + 1 : k->file->path;
        fdxDumpAttrs(b, "", k->attrs, lines);
        fcBufFmt(b, "%s %s", k->kind == FDX_ENUM ? (k->isFlag ? "flag enum" : "enum") : k->kind == FDX_INTERFACE ? "interface" : k->isActor ? "actor" : "class", k->name);
        if (k->typeParams) fcBufFmt(b, "<%s>", k->typeParams);
        for (a = 0; a < k->bases->count; a++) fcBufFmt(b, "%s%s", a ? ", " : " : ", fdxQualified(x, k, (const char*)k->bases->items[a]));
        fcBufFmt(b, "  [%s", file);
        if (lines) fcBufFmt(b, ":%d", k->line);
        fcBufChar(b, ']');
        if (k->generated) fcBufFmt(b, " generated from %s root=%s Class=%s%s", file, k->root, k->rootClass, k->baseGuessed ? " (base guessed)" : "");
        if (k->generated && k->uses && k->uses->count > 0) {
            int u;
            fcBufStr(b, "  uses");
            for (u = 0; u < k->uses->count; u++) fcBufFmt(b, "%s%s", u ? ", " : " ", (const char*)k->uses->items[u]);
        }
        fcBufChar(b, '\n');
        for (j = 0; j < k->values->count; j++) {
            const FdxEnumValue* v = (const FdxEnumValue*)k->values->items[j];
            fcBufFmt(b, "  %s = %lld", v->name, (long long)v->value);
            if (v->aliasOf) fcBufFmt(b, "  alias of %s", v->aliasOf);
            if (lines) fcBufFmt(b, "  :%d", v->line);
            fcBufChar(b, '\n');
        }
        for (j = 0; j < k->members->count; j++) {
            const FdxMember* m = (const FdxMember*)k->members->items[j];
            const char* kind = m->kind == FDX_CONSTRUCTOR ? "ctor" : m->kind == FDX_METHOD ? "method" : m->kind == FDX_PROPERTY ? "prop" : m->lambda ? "lambda" : "field";
            fdxDumpAttrs(b, "  ", m->attrs, lines);
            fcBufFmt(b, "  %s %s%s%s %s", kind, fdxAccessWord(m->access), m->isStatic ? " static" : "", m->isOverride ? " override" : "", m->name);
            if (m->kind == FDX_METHOD || m->kind == FDX_CONSTRUCTOR) fdxDumpParams(x, b, k, m->params);
            if (m->lambda) {
                int q;
                fcBufChar(b, '(');
                for (q = 0; m->lambda->args && q < m->lambda->args->count; q++) fcBufFmt(b, "%s%s", q ? ", " : "", fdxQualified(x, k, (const char*)m->lambda->args->items[q]));
                fcBufChar(b, ')');
                if (m->lambda->ret) fcBufFmt(b, " -> %s", fdxQualified(x, k, m->lambda->ret));
                if (m->lambda->flavour) fcBufFmt(b, " [%s]", m->lambda->flavour);
                if (!m->lambda->args) fcBufStr(b, " [no <>]");
            } else if (m->type) fcBufFmt(b, " : %s%s%s%s", m->isFrozen ? "frozen " : "", m->isDefined ? "defined " : "", fdxQualified(x, k, m->type), m->isArray ? "[]" : "");
            if (m->unit) fcBufFmt(b, " : %s", m->unit);
            if (lines) fcBufFmt(b, "  :%d", m->line);
            fcBufChar(b, '\n');
        }
    }
}

/* the lines of tests/ide/markup-schema-consistency/scan.awk ("C <class> <base>", "P|N <class> <field>", "E|Q <class> <lambda>": the public/private fields and lambdas with a capital
 * name that are not static) - the cross-check of the index against that independent scanner */
static void fdxDumpScan(const FdxIndex* x, FcBuf* b) {
    int i, j;
    for (i = 0; i < x->order->count; i++) {
        const FdxClass* k = (const FdxClass*)x->order->items[i];
        const char* base = "-";
        if (k->kind != FDX_CLASS || k->generated) continue;
        if (k->bases->count > 0) {
            const char* first = (const char*)k->bases->items[0];
            const char* lt = strchr(first, '<');
            size_t n = lt ? (size_t)(lt - first) : strlen(first), a = n;
            while (a > 0 && first[a - 1] != '.') a--;
            base = fcStrN(x->c, first + a, n - a);
        }
        fcBufFmt(b, "C %s %s\n", k->simple, base);
        for (j = 0; j < k->members->count; j++) {
            const FdxMember* m = (const FdxMember*)k->members->items[j];
            if (m->kind != FDX_FIELD || m->isStatic || !fdxCapital(m->name)) continue;
            fcBufFmt(b, "%c %s %s\n", m->lambda ? (m->access == FDX_PUBLIC ? 'E' : 'Q') : (m->access == FDX_PUBLIC ? 'P' : 'N'), k->simple, m->name);
        }
    }
}

/* what the line pass found per file: the #using, #import and #include lines, the runs `#if` leaves out */
static void fdxDumpFiles(const FdxIndex* x, FcBuf* b) {
    int i, j;
    for (i = 0; i < x->files->count; i++) {
        const FdxFile* f = (const FdxFile*)x->files->items[i];
        const char* slash = strrchr(f->path, '/');
        fcBufFmt(b, "file %s: %d classes%s%s\n", slash ? slash + 1 : f->path, f->classes->count, f->conditional ? ", conditional" : "", f->lexFailed ? ", not tokenized" : "");
        for (j = 0; j < f->usings->count; j++) fcBufFmt(b, "  #using %s\n", (const char*)f->usings->items[j]);
        for (j = 0; j < f->imports->count; j++) fcBufFmt(b, "  #import \"%s\"\n", (const char*)f->imports->items[j]);
        for (j = 0; j < f->includes->count; j++) fcBufFmt(b, "  #include \"%s\"\n", (const char*)f->includes->items[j]);
        for (j = 0; j + 1 < f->inactive->count; j += 2) fcBufFmt(b, "  inactive lines %d-%d\n", (int)(intptr_t)f->inactive->items[j], (int)(intptr_t)f->inactive->items[j + 1]);
    }
}

/* ---- `forge-c declindex [--lines] [--counts] [--files] [--scan] [--stats] [-D NAME] <files>` ---- */
static double fdxNow(void) {
#ifdef _WIN32
    LARGE_INTEGER freq, now;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&now);
    return (double)now.QuadPart * 1000.0 / (double)freq.QuadPart;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1e6;
#endif
}

FC_LATER static int fdxCommand(int argc, char** argv) {
    bool lines = false, counts = false, stats = false, files = false, scan = false;
    FcCtx ctx, *c = &ctx;
    FdxCache* cache = fdxCacheNew();
    FcList* defines;
    FcList* paths;
    FdxIndex* x;
    FcBuf out = {0};
    double t0, cold, warm = 0;
    long total = 0;
    int i, pass, failed = 0;
    fcCtxInit(c);
    defines = fcListNew(c);
    paths = fcListNew(c);
    for (i = 2; i < argc; i++) {
        if (!strcmp(argv[i], "--lines")) lines = true;
        else if (!strcmp(argv[i], "--counts")) counts = true;
        else if (!strcmp(argv[i], "--stats")) stats = true;
        else if (!strcmp(argv[i], "--files")) files = true;
        else if (!strcmp(argv[i], "--scan")) scan = true;
        else if (!strcmp(argv[i], "-D") && i + 1 < argc) fcListAdd(c, defines, argv[++i]);
        else fcListAdd(c, paths, argv[i]);
    }
    if (paths->count == 0) { fprintf(stderr, "usage: forge-c declindex [--lines] [--counts] [--stats] [-D NAME] <file.fire|file.fxml>...\n"); return 2; }
    fcBufStr(&out, "");
    x = NULL;
    for (pass = 0; pass < (stats ? 2 : 1); pass++) {
        FcCtx* ic = (FcCtx*)malloc(sizeof *ic);
        FdxIndex* xi;
        if (!ic) fbOutOfMemory();
        fcCtxInit(ic);
        xi = fdxIndexNew(ic);
        t0 = fdxNow();
        for (i = 0; i < paths->count; i++) {
            FcU16 text = {0};
            if (!fcReadText((const char*)paths->items[i], &text)) { if (pass == 0) { fprintf(stderr, "forge-c: cannot read %s\n", (const char*)paths->items[i]); failed = 1; } continue; }
            if (pass == 0) total += text.len;
            fdxIndexAdd(xi, fdxScanFile(cache, (const char*)paths->items[i], text.p, text.len, defines));
            fcU16Free(&text);
        }
        if (pass == 0) cold = fdxNow() - t0; else warm = fdxNow() - t0;
        if (pass == 0) x = xi; else { fcCtxFree(ic); free(ic); }
        (void)cold;
        if (pass == 0 && stats) fprintf(stderr, "declindex: %d files, %ld units, cold %.1f ms (%d scanned, %d cached)\n", paths->count, total, fdxNow() - t0, cache->misses, cache->hits);
        if (pass == 1) fprintf(stderr, "declindex: warm %.1f ms (%d cached)\n", warm, cache->hits);
    }
    if (counts) {
        FdxCounts n;
        fdxCount(x, &n);
        fcBufFmt(&out, "classes %d\ninterfaces %d\nenums %d\ngenerated %d\nfields %d\npublic-fields %d\nlambdas %d\npublic-lambdas %d\nproperties %d\nmethods %d\nctors %d\nattributes %d\nscan-fields %d\nscan-lambdas %d\n",
            n.classes, n.interfaces, n.enums, n.generated, n.fields, n.publicFields, n.lambdas, n.publicLambdas, n.properties, n.methods, n.ctors, n.attrs, n.scanFields, n.scanLambdas);
        fcBufFmt(&out, "duplicates %d\n", x->duplicates->count);
    } else if (scan) fdxDumpScan(x, &out);
    else if (files) fdxDumpFiles(x, &out);
    else fdxDump(x, &out, lines);
    fwrite(out.p, 1, out.len, stdout);
    fcBufFree(&out);
    fdxCacheFree(cache);
    return failed;
}
