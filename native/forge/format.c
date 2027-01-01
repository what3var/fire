/* native/forge/format.c - the formatter (docs/tools/formatter.md): `forge format`, the request `format` of serve. Fixed rules, no options. Only white space
 * changes: the text is cut into pieces (tokens, comments, directives, line continuations), every piece is written as it stands, what is between two pieces
 * is chosen anew. The line breaks stay where they are. Afterwards the result is checked against the source (fmtSame, fmtTrees): the same tokens, comments
 * and directives and the same syntax tree, otherwise nothing is changed. A pass is repeated until it changes nothing, so formatting twice is formatting once. */

typedef enum FtKind { FT_TOKEN, FT_LINE_COMMENT, FT_BLOCK_COMMENT, FT_CONTINUE /* `_` at the end of a line */, FT_DIRECTIVE } FtKind;
enum { FT_GENERIC = 1 /* the `<` or `>` of type arguments */, FT_TERNARY = 2 /* `?` and `:` of a choice */, FT_SUFFIX = 4 /* `x!`, `x$`, `x++` */,
       FT_UNARY = 8, FT_HEADER_END = 16 /* a statement without braces may follow on the next line */, FT_KEEP = 32 /* between `operator` and its `(` */,
       FT_LIST = 64 /* a `{` of values, not of statements */, FT_CATCH_TYPE = 128 /* the last name behind `catch` with a blank after it: `catch IOException (a + b)`, `catch IOException -x` */ };
typedef struct FtPiece {
    FtKind kind;
    FcTokenType type;
    const char* word;          /* the lexeme of a token */
    int start, end;            /* in the source */
    int src, srcEnd;           /* the columns it starts and ends at (from 0, a tab: to the next multiple of 4) */
    int line, endLine;
    int gap;                   /* the width of the white space before it on its line (first: 0) */
    int want;                  /* the one the rules want */
    int out;                   /* the column it goes to */
    int group;                 /* the aligned column it belongs to (-1: none) */
    int flags;
    bool first;                /* the first of its line */
} FtPiece;
typedef struct FtText { const uint16_t* s; int n; FtPiece* p; int count, cap; } FtText;

#define FT_INDENT 4
#define FT_MAX_BLANK 2      /* blank lines in a row */
#define FT_MAX_PASSES 12

static FtPiece* ftAdd(FcCtx* c, FtText* t, FtKind kind, int start, int end) {
    FtPiece* p;
    if (t->count == t->cap) {
        int cap = t->cap ? t->cap * 2 : 1024;
        FtPiece* items = (FtPiece*)fcAlloc(c, sizeof(FtPiece) * (size_t)cap);
        if (t->count) memcpy(items, t->p, sizeof(FtPiece) * (size_t)t->count);
        t->p = items; t->cap = cap;
    }
    p = &t->p[t->count++];
    memset(p, 0, sizeof *p);
    p->kind = kind; p->start = start; p->end = end; p->group = -1; p->type = TT__COUNT; p->word = "";
    return p;
}

/* ---- the lines of a source: which are directives ---- */
typedef struct FtLine { int start, end; /* without \r\n */ bool directive; const char* name; FcSlice argument; } FtLine;
typedef struct FtLines { FtLine* l; int count; } FtLines;
static FtLines ftLinesOf(FcCtx* c, const uint16_t* s, int n) {
    FtLines r;
    FcInlineCScan inlineC;
    int i, at = 0;
    memset(&inlineC, 0, sizeof inlineC);
    r.count = 1;
    for (i = 0; i < n; i++) if (s[i] == '\n') r.count++;
    r.l = (FtLine*)fcAlloc(c, sizeof(FtLine) * (size_t)r.count);
    for (i = 0; i < r.count; i++) {
        FtLine* l = &r.l[i];
        FcSlice line;
        bool hasArgument;
        l->start = at;
        while (at < n && s[at] != '\n') at++;
        l->end = at;
        while (l->end > l->start && s[l->end - 1] == '\r') l->end--;
        at++;
        line.p = s + l->start; line.n = l->end - l->start;
        l->directive = !fcInlineInBody(&inlineC) && fcDirectiveLine(c, line, &l->name, &l->argument, &hasArgument);   /* (as the preprocessor reads it) */
        if (!l->directive) fcInlineFeed(&inlineC, line);
    }
    return r;
}
static bool ftIsCond(const char* name, int* change) {   /* 1 a condition opens, 0 its next branch, -1 it ends */
    if (fcAsciiIEq(name, "if") || fcAsciiIEq(name, "ifdef") || fcAsciiIEq(name, "ifndef")) { *change = 1; return true; }
    if (fcAsciiIEq(name, "elif") || fcAsciiIEq(name, "else")) { *change = 0; return true; }
    if (fcAsciiIEq(name, "endif")) { *change = -1; return true; }
    return false;
}

/* ---- the pieces ---- */
static void ftScan(FcCtx* c, FtText* t) {
    FtLines lines = ftLinesOf(c, t->s, t->n);
    uint16_t* s = (uint16_t*)fcAlloc(c, sizeof(uint16_t) * (size_t)(t->n + 1));
    FcTokens tokens;
    int i, k, pos = 0, line = 0;
    if (t->n) memcpy(s, t->s, sizeof(uint16_t) * (size_t)t->n);
    for (i = 0; i < lines.count; i++) if (lines.l[i].directive) for (k = lines.l[i].start; k < lines.l[i].end; k++) s[k] = ' ';
    tokens = fcTokenize(c, s, t->n);
    for (i = 0; i < tokens.count; i++) {
        const FcToken* k2 = &tokens.items[i];
        int start = k2->type == TT_Eof ? t->n : lines.l[k2->line - 1].start + k2->column - 1;
        while (pos < start) {   /* what is between two tokens: blanks, comments, `_`, directives */
            while (line + 1 < lines.count && lines.l[line + 1].start <= pos) line++;
            if (pos == lines.l[line].start && lines.l[line].directive) {
                int end = lines.l[line].end, from = pos;
                while (end > from && fcIsWhiteSpace(t->s[end - 1])) end--;
                while (from < end && fcIsWhiteSpace(t->s[from])) from++;
                ftAdd(c, t, FT_DIRECTIVE, from, end)->word = lines.l[line].name;
                pos = lines.l[line].end;
            } else if (s[pos] == '/' && pos + 1 < t->n && s[pos + 1] == '/') {
                int from = pos, end = lines.l[line].end;
                pos = end;
                while (fcIsWhiteSpace(t->s[end - 1])) end--;
                ftAdd(c, t, FT_LINE_COMMENT, from, end);
            } else if (s[pos] == '/' && pos + 1 < t->n && s[pos + 1] == '*') {
                int from = pos;
                pos += 2;
                while (pos + 1 < t->n && !(s[pos] == '*' && s[pos + 1] == '/')) pos++;
                pos += 2;
                ftAdd(c, t, FT_BLOCK_COMMENT, from, pos);
            } else if (s[pos] == '_') { ftAdd(c, t, FT_CONTINUE, pos, pos + 1); pos++; }
            else pos++;
        }
        if (k2->type == TT_Eof) break;
        {
            FtPiece* p = ftAdd(c, t, FT_TOKEN, start, start + k2->length);
            p->type = k2->type; p->word = k2->lexeme;
        }
        pos = start + k2->length;
    }
    /* the places: line, column, gap */
    {
        int at = 0, col = 0, ln = 0, lastLine = -1, lastCol = 0;
        for (i = 0; i < t->count; i++) {
            FtPiece* p = &t->p[i];
#define FT_WALK(to) while (at < (to)) { if (t->s[at] == '\n') { ln++; col = 0; } else if (t->s[at] == '\t') col += 4 - col % 4; else if (t->s[at] != '\r') col++; at++; }
            FT_WALK(p->start)
            p->line = ln; p->src = col;
            p->first = ln != lastLine;
            p->gap = p->first ? 0 : col - lastCol;
            FT_WALK(p->end)
            p->endLine = ln; p->srcEnd = col;
            lastLine = ln; lastCol = col;
#undef FT_WALK
        }
    }
}

/* ---- what a token is ---- */
/* the words that are a name elsewhere and that an expression may follow: whether one is meant decides the blank the author wrote */
static bool ftContextWord(const FtPiece* p) {
    static const char* const words[] = { "of", "on", "is", "from", "under", "where", "trust", "await", "select", "when", "using", "delete", "inline", "not",
        "by", "orderby", "let", "join", "equals", "into", "group", "yield", "warn", "assert", "to", "out", "ref", "defined", "frozen", "generic", "coerce", "get", "set",
        "try", "sizeof", "typeof", "nameof", "spawn", "send", "ask", "every", "after", "until", "as", "changed", "changing", NULL };
    int i;
    if (!p || p->kind != FT_TOKEN || p->type != TT_Identifier) return false;
    if (p->flags & FT_CATCH_TYPE) return true;   /* (what follows is written as it stands: it may be the operand of the `catch`) */
    for (i = 0; words[i]; i++) if (strcmp(p->word, words[i]) == 0) return true;
    return false;
}
static bool ftTypeWord(FcTokenType t) { return t == TT_KwBool || t == TT_KwInt || t == TT_KwFloat || t == TT_KwChar || t == TT_KwString || t == TT_KwByte || t == TT_KwWord; }
static bool ftWordish(const FtPiece* p) {   /* a name, a keyword, a number */
    return p && p->kind == FT_TOKEN && (p->type <= TT_Or || p->type == TT_KwWord) && p->type != TT_StringLiteral && p->type != TT_InterpolatedStringLiteral
        && p->type != TT_CharLiteral && p->type != TT_InlineCode && strcmp(p->word, "&&") != 0 && strcmp(p->word, "||") != 0;
}
static bool ftLiteral(FcTokenType t) { return t >= TT_IntLiteral && t <= TT_CharLiteral; }
/* a value may end with it: `-` after it is the difference */
static bool ftOperandEnd(const FtPiece* p) {
    if (!p || p->kind != FT_TOKEN) return false;
    if (p->flags & FT_SUFFIX) return true;
    if (p->flags & FT_GENERIC) return p->type == TT_Gt;
    if (ftLiteral(p->type) || ftTypeWord(p->type)) return true;
    switch (p->type) {
        case TT_Identifier: case TT_RParen: case TT_RBracket: case TT_RBrace: case TT_This: case TT_Base: case TT_True: case TT_False: case TT_Undefined: return true;
        default: return false;
    }
}
static bool ftAssign(FcTokenType t) { return t == TT_Assign || (t >= TT_PlusAssign && t <= TT_UShrAssign) || t == TT_QuestionQuestionAssign; }
/* an operator with a value on each side, whatever stands before it */
static bool ftBinary(FcTokenType t) {
    return ftAssign(t) || t == TT_And || t == TT_Or || t == TT_Slash || t == TT_Percent || t == TT_Caret || t == TT_Pipe || t == TT_Eq || t == TT_NotEq
        || t == TT_LtEq || t == TT_GtEq || t == TT_Arrow || t == TT_QuestionQuestion;
}
static bool ftOpener(FcTokenType t) { return t == TT_LParen || t == TT_LBracket || t == TT_LBrace; }
static bool ftCloser(FcTokenType t) { return t == TT_RParen || t == TT_RBracket || t == TT_RBrace; }

/* the tokens in their order (`at[i]`: the piece); the flags that need a look ahead */
static void ftClassify(FcCtx* c, FtText* t) {
    int* at = (int*)fcAlloc(c, sizeof(int) * (size_t)(t->count + 1));
    int* open = (int*)fcAlloc(c, sizeof(int) * (size_t)(t->count + 1));
    int* comma = (int*)fcAlloc(c, sizeof(int) * (size_t)(t->count + 1));
    int n = 0, i, k, depth = 0;
#define TK(x) (&t->p[at[x]])
    for (i = 0; i < t->count; i++) if (t->p[i].kind == FT_TOKEN) at[n++] = i;
    for (i = 0; i < n; i++) {
        FtPiece* p = TK(i);
        FtPiece* before = i > 0 ? TK(i - 1) : NULL;
        if (p->flags & (FT_GENERIC | FT_KEEP)) continue;
        if (p->type == TT_Operator) {   /* `operator ==(`, `operator[](`: as written up to the parameters */
            for (k = i + 1; k < n && k < i + 12; k++) {
                if (TK(k)->type == TT_LParen && !(k == i + 1 && k + 1 < n && TK(k + 1)->type == TT_RParen && k + 2 < n && TK(k + 2)->type == TT_LParen)) break;
                TK(k)->flags |= FT_KEEP;
            }
            continue;
        }
        if (p->type == TT_Lt && before && !(p->first && p->gap) && (ftWordish(before) || before->type == TT_Bang || before->type == TT_Dollar)) {
            int level = 1;
            FtPiece* after = i + 1 < n ? TK(i + 1) : NULL;
            bool spaced = !p->first && p->gap > 0 && after && !after->first && after->gap > 0;
            if (before->type == TT_IntLiteral || before->type == TT_FloatLiteral) spaced = true;
            for (k = i + 1; !spaced && k < n && level > 0; k++) {
                const FtPiece* q = TK(k);
                FcTokenType y = q->type;
                if (y == TT_Lt) level++;
                else if (y == TT_Gt) level--;
                else if (!(y == TT_Identifier || y == TT_Dot || y == TT_Comma || y == TT_LBracket || y == TT_RBracket || y == TT_Question || ftTypeWord(y)
                    || y == TT_Undefined || y == TT_Class || y == TT_Slash || y == TT_Star || y == TT_Caret || y == TT_IntLiteral || y == TT_LParen || y == TT_RParen
                    || y == TT_In || y == TT_Colon || y == TT_Minus || y == TT_Enum || y == TT_Interface || y == TT_Actor || y == TT_This)) break;
            }
            if (!spaced && level == 0) {
                int end = k;
                for (k = i; k < end; k++) TK(k)->flags |= FT_GENERIC;
            }
        }
    }
    for (i = 0; i < n; i++) {
        FtPiece* p = TK(i);
        FtPiece* before = i > 0 ? TK(i - 1) : NULL;
        FtPiece* after = i + 1 < n ? TK(i + 1) : NULL;
        if (p->flags & (FT_GENERIC | FT_KEEP)) continue;
        if (p->type == TT_Catch) {
            int last = i + 1;
            while (last + 2 < n && TK(last)->type == TT_Identifier && TK(last + 1)->type == TT_Dot && TK(last + 2)->type == TT_Identifier) last += 2;
            if (last + 1 < n && TK(last)->type == TT_Identifier && !TK(last)->first && !TK(last + 1)->first && TK(last + 1)->gap > 0) TK(last)->flags |= FT_CATCH_TYPE;
        }
        if (p->type == TT_Star && before && before->type == TT_Dot) { p->flags |= FT_KEEP; continue; }   /* (`probe cfg.* changed`) */
        switch (p->type) {
            case TT_Bang: case TT_Dollar:
                if (before && !p->first && p->gap == 0 && (ftOperandEnd(before) || before->type == TT_Copy || before->type == TT_Flat)) p->flags |= FT_SUFFIX;
                else p->flags |= FT_UNARY;
                break;
            case TT_PlusPlus: case TT_MinusMinus:
                if (ftOperandEnd(before) && !p->first) p->flags |= FT_SUFFIX; else p->flags |= FT_UNARY;
                break;
            case TT_Plus: case TT_Minus: case TT_Star: case TT_Amp: case TT_Hash:
                if (before && before->type == TT_In && i > 1 && TK(i - 2)->type == TT_Colon) break;   /* (`3ft:in + x`: inch) */
                if (!ftOperandEnd(before)) p->flags |= FT_UNARY;
                else if (ftContextWord(before) && p->gap > 0 && after && !after->first && after->gap == 0) p->flags |= FT_UNARY;
                break;
            case TT_Tilde: p->flags |= FT_UNARY; break;
            case TT_Colon:   /* `a: + b`: the value in its own unit (a cast behind the value), not `name: -1` */
                if (p->flags & FT_TERNARY || p->first || p->gap > 0 || !after || after->first) break;
                if (ftBinary(after->type) || after->type == TT_Lt || after->type == TT_Gt || (after->type == TT_Bang && after->gap == 0)
                    || ((after->type == TT_Plus || after->type == TT_Minus || after->type == TT_Star || after->type == TT_Amp || after->type == TT_Hash) && after->gap > 0
                        && i + 2 < n && !TK(i + 2)->first && TK(i + 2)->gap > 0)) p->flags |= FT_SUFFIX;
                break;
            case TT_Question: {
                int level = 0, inner = 0;
                for (k = i + 1; k < n && k < i + 4000; k++) {
                    FcTokenType y = TK(k)->type;
                    if (ftOpener(y)) level++;
                    else if (ftCloser(y)) { if (--level < 0) break; }
                    else if (level > 0) continue;
                    else if (y == TT_Semicolon || y == TT_Comma) break;
                    else if (y == TT_Question) inner++;
                    else if (y == TT_Colon) { if (inner-- == 0) { p->flags |= FT_TERNARY; TK(k)->flags |= FT_TERNARY; break; } }
                }
                break;
            }
            default: break;
        }
    }
    /* a unit after `:` or `coerce`: `float v : m/s^2`, `coerce V/A => 1` (not the value of `name: a/b`) */
    for (i = 0; i + 1 < n; i++) {
        FtPiece* p = TK(i);
        int from, end;
        if (!(p->type == TT_Colon && !(p->flags & FT_TERNARY) && !(p->gap == 0 && TK(i + 1)->gap > 0)) && !(p->type == TT_Identifier && strcmp(p->word, "coerce") == 0)) continue;
        for (from = i + 1; from + 1 < n && TK(from)->type == TT_Identifier && TK(from + 1)->type == TT_Identifier && !TK(from + 1)->first; from++) { }   /* (`any`, `to`, `from`) */
        if (TK(from)->type != TT_Identifier) continue;
        for (end = from; end + 2 < n; end += 2) {
            const FtPiece* op = TK(end + 1);
            const FtPiece* q = TK(end + 2);
            if (!(op->type == TT_Slash || op->type == TT_Star || op->type == TT_Caret) || op->first || op->gap > 0 || q->first || q->gap > 0) break;
            if (op->type == TT_Caret && q->type == TT_Minus && end + 3 < n && TK(end + 3)->type == TT_IntLiteral) { end++; continue; }
            if (q->type != TT_Identifier && q->type != TT_IntLiteral && !ftWordish(q)) break;
        }
        if (end > from) for (k = from; k <= end; k++) TK(k)->flags = (TK(k)->flags & ~FT_UNARY) | FT_GENERIC;
    }
    /* a `{` of values: commas between its lines and nothing that ends a statement (an enum, an array, the fields of a `new`) */
    for (i = 0; i < n; i++) {
        FtPiece* p = TK(i);
        if (depth > 0 && TK(open[depth - 1])->type == TT_LBrace && open[depth - 1] != i - 1) {
            if (p->type == TT_Comma && comma[depth - 1] == 0) comma[depth - 1] = 1;
            if (p->type == TT_Semicolon || (p->first && p->type != TT_RBrace && TK(i - 1)->type != TT_Comma && !ftBinary(p->type) && !ftBinary(TK(i - 1)->type)
                && p->type != TT_Dot && p->type != TT_Plus)) comma[depth - 1] = -1;
        }
        if (ftOpener(p->type)) { open[depth] = i; comma[depth++] = 0; }
        else if (ftCloser(p->type)) {
            if (depth == 0) fcThrow(c, FC_ERR_PARSE, p->line + 1, 0, NULL, "the brackets do not match");
            depth--;
            if (p->type == TT_RBrace && comma[depth] == 1) TK(open[depth])->flags |= FT_LIST;
        }
    }
#undef TK
}

/* the blanks between two pieces of a line (`a` before `b`): 0, 1, or -1: as written, but one at most */
static int ftBetween(const FtPiece* a, const FtPiece* b, bool nested, bool caseLabel, bool decl) {
    FcTokenType x = a->type, y = b->type;
    if (b->kind == FT_LINE_COMMENT) return b->gap > 0 ? b->gap : 1;   /* (the distance of a comment is the author's) */
    if (b->kind == FT_CONTINUE) return 1;
    if (a->kind != FT_TOKEN || b->kind != FT_TOKEN) return -1;
    if ((a->flags | b->flags) & FT_KEEP || x == TT_Operator) return -1;
    if (y == TT_InlineCode) return 1;
    if (x == TT_LParen || x == TT_LBracket) return 0;
    if (y == TT_RParen || y == TT_RBracket || y == TT_Comma || y == TT_Semicolon) return 0;
    if (x == TT_Comma || x == TT_Semicolon) return 1;
    if (a->flags & b->flags & FT_GENERIC) {
        if (x == TT_Lt || y == TT_Gt || y == TT_Lt || x == TT_Dot || y == TT_Dot || y == TT_LBracket) return 0;
        if (x == TT_Colon || y == TT_Colon) return -1;
        if (ftWordish(a) && ftWordish(b)) return 1;
        if (x == TT_Slash || x == TT_Star || x == TT_Caret || x == TT_Minus || y == TT_Slash || y == TT_Star || y == TT_Caret || y == TT_Minus) return 0;
        return -1;
    }
    if (b->flags & FT_GENERIC) return -1;                          /* (`List<`: touching it means the type arguments) */
    if (x == TT_LBrace || y == TT_RBrace) return 1;
    if (x == TT_Dot || y == TT_Dot || x == TT_QuestionDot || y == TT_QuestionDot || x == TT_QuestionQuestionDot || y == TT_QuestionQuestionDot) return 0;
    if (x == TT_DotDot || y == TT_DotDot) return -1;
    if (y == TT_LBrace) return a->flags & FT_SUFFIX ? -1 : 1;
    if (b->flags & FT_SUFFIX) return 0;
    if (a->flags & FT_UNARY) return 0;
    if (decl && (x == TT_Colon || y == TT_Colon) && !((a->flags | b->flags) & FT_GENERIC)) return 1;   /* (`class A : B`) */
    if (y == TT_Colon) return b->flags & FT_TERNARY ? 1 : caseLabel ? 0 : x == TT_RParen && !nested ? 1 : -1;   /* (`float:m`, `name:`, `A : B`) */
    if (x == TT_Colon && !(a->flags & FT_SUFFIX)) return a->flags & FT_TERNARY || caseLabel ? 1 : -1;
    if (y == TT_Question) return b->flags & FT_TERNARY ? 1 : -1;
    if (x == TT_Question) return a->flags & FT_TERNARY ? 1 : -1;
    if (ftBinary(x) || ftBinary(y)) return 1;
    if ((x == TT_Lt && y == TT_Lt) || (x == TT_Gt && y == TT_Gt && !(a->flags & FT_GENERIC))) return b->gap == 0 ? 0 : 1;   /* `<<`, `>>`, `>>>` */
    if (y == TT_Lt || y == TT_Gt || (x == TT_Lt || (x == TT_Gt && !(a->flags & FT_GENERIC)))) return 1;
    if ((y == TT_Plus || y == TT_Minus || y == TT_Star || y == TT_Amp || y == TT_Hash) && !(b->flags & FT_UNARY)) return 1;
    if (x == TT_Plus || x == TT_Minus || x == TT_Star || x == TT_Amp || x == TT_Hash) return 1;
    if (a->flags & FT_SUFFIX) return -1;
    if (y == TT_LParen && a->flags & FT_GENERIC) return 0;
    if (x == TT_RBrace) return y == TT_LParen || y == TT_LBracket ? -1 : 1;
    if (y == TT_LParen) {
        switch (x) {
            case TT_If: case TT_While: case TT_For: case TT_Foreach: case TT_Switch: case TT_Catch: case TT_Return: case TT_In: case TT_Throw: case TT_Extends:
            case TT_Case: case TT_Else: case TT_Do: case TT_Func: case TT_With: return 1;
            case TT_Identifier: return ftContextWord(a) ? -1 : 0;
            case TT_Construct: case TT_Destruct: case TT_Base: case TT_This: return 0;
            default: return -1;
        }
    }
    if (y == TT_LBracket) return -1;
    if (ftWordish(a) && (ftWordish(b) || ftLiteral(y) || (b->flags & FT_UNARY))) return 1;
    if ((x == TT_RParen || x == TT_RBracket || (a->flags & FT_GENERIC) || ftLiteral(x)) && (ftWordish(b) || ftLiteral(y))) return 1;
    return -1;
}

/* ---- the indentation: a stack of the open brackets ---- */
typedef struct FtFrame {
    FcTokenType type;          /* TT_LBrace, TT_LParen, TT_LBracket; the file itself: TT_LBrace */
    bool list, hangs;          /* values, not statements; the content starts on a line of its own */
    bool isSwitch, inCase, caseOpen, fresh, isDo, header, clause, decl /* the head of a class */;
    int indent, close;         /* of its lines; of the line that closes it */
    int openOut, openSrc;      /* the line it was opened in */
    int contentOut, contentSrc;  /* the first piece of its content (on the line of the bracket; -1: none) */
    int stmtOut, stmtSrc;      /* the first line of the statement (or value) that runs */
    int headerOut;             /* the line of the last `if`, `while`, ... */
    int ifs[24], nifs;         /* the lines of the `if`s an `else` may belong to */
} FtFrame;
typedef struct FtState { FtFrame* f; int depth, cap; int prev; /* the last token (-1: none) */ int lineOut, lineSrc, closedOut; bool closedDo, clause; /* the line is `: base(...)` or `where ...` of a declaration */ } FtState;
static void ftStateCopy(FcCtx* c, FtState* to, const FtState* from) {
    *to = *from;
    to->f = (FtFrame*)fcAlloc(c, sizeof(FtFrame) * (size_t)from->cap);
    memcpy(to->f, from->f, sizeof(FtFrame) * (size_t)from->depth);
}
static int ftKeepOffset(int src, int refSrc, int refOut, int least) { int o = refOut + src - refSrc; return o < refOut + least ? refOut + least : o; }
/* the line goes on with the statement before it */
static bool ftContinues(const FtPiece* a, const FtPiece* b, bool deeper) {
    if (a->flags & FT_GENERIC ? a->type == TT_Comma : (!(a->flags & (FT_SUFFIX | FT_KEEP)) && (ftBinary(a->type) || a->type == TT_Comma || a->type == TT_Dot || a->type == TT_QuestionDot
        || a->type == TT_Plus || a->type == TT_Minus || a->type == TT_Star || a->type == TT_Amp || a->type == TT_Hash || a->type == TT_Lt || a->type == TT_Gt
        || a->type == TT_New || a->type == TT_In || a->type == TT_Colon || (a->type == TT_Question && (a->flags & FT_TERNARY)) || a->type == TT_Bang || a->type == TT_Tilde))) return true;
    if (!(b->flags & FT_GENERIC) && (ftBinary(b->type) || b->type == TT_Dot || b->type == TT_QuestionDot || b->type == TT_QuestionQuestionDot || b->type == TT_Plus || b->type == TT_Gt
        || b->type == TT_Lt || b->type == TT_Colon || b->type == TT_Question || b->type == TT_Comma)) return true;
    return deeper && ((b->type == TT_Identifier && ftContextWord(b)) || b->type == TT_Extends || b->type == TT_On || b->type == TT_In || b->type == TT_Minus || b->type == TT_Star
        || b->type == TT_Amp || b->type == TT_Taking || b->type == TT_With);
}
static void ftPush(FcCtx* c, FtState* st, FcTokenType type) {
    FtFrame* f;
    if (st->depth == st->cap) {
        FtFrame* more = (FtFrame*)fcAlloc(c, sizeof(FtFrame) * (size_t)(st->cap * 2));
        memcpy(more, st->f, sizeof(FtFrame) * (size_t)st->depth);
        st->f = more; st->cap *= 2;
    }
    f = &st->f[st->depth++];
    memset(f, 0, sizeof *f);
    f->type = type;
    f->clause = st->clause;
    f->openOut = st->lineOut; f->openSrc = st->lineSrc;
    f->indent = st->lineOut + FT_INDENT; f->close = st->lineOut;
    f->stmtOut = f->indent; f->stmtSrc = 0;
    f->contentSrc = -1;
    f->fresh = true;
}

/* the column of the first token of a line; `*body`: where a comment before it goes (a `}` or `case` stands further out than the lines before it) */
static int ftLineIndent(FtText* t, FtState* st, int i, int src, const FtFrame* closed, int* body) {
    FtPiece* p = &t->p[i];
    FtPiece* prev = st->prev >= 0 ? &t->p[st->prev] : NULL;
    FtFrame* f = &st->f[st->depth - 1];
    int out;
    if (closed) {
        *body = closed->type == TT_LBrace && !closed->list ? closed->indent + (closed->inCase ? FT_INDENT : 0) : closed->indent;
        if (closed->type == TT_LBrace && !closed->list) return closed->close;
        return closed->hangs ? closed->close : ftKeepOffset(src, closed->openSrc, closed->openOut, 0);
    }
    if (f->type != TT_LBrace || f->list) {
        if (f->hangs || f->fresh) {
            if (!prev || f->fresh || prev->type == TT_Comma || prev->type == TT_Semicolon) out = f->indent;
            else { out = ftKeepOffset(src, f->stmtSrc, f->stmtOut, p->type == TT_LBrace || !ftContinues(prev, p, true) ? 0 : FT_INDENT); *body = out; return out; }
        }
        else if (src == f->contentSrc) out = f->contentOut;
        else out = ftKeepOffset(src, f->openSrc, f->openOut, p->type == TT_LBrace ? 0 : FT_INDENT);
        f->stmtOut = out; f->stmtSrc = src;
        *body = out;
        return out;
    }
    if (prev && !f->fresh && prev->flags & FT_HEADER_END) {   /* the body of an `if` without braces */
        out = f->headerOut + (p->type == TT_LBrace ? 0 : FT_INDENT);
        f->stmtOut = out; f->stmtSrc = src;
    }
    else if (!f->fresh && p->type == TT_Else && f->nifs > 0) { out = f->ifs[--f->nifs]; f->stmtOut = out; f->stmtSrc = src; }
    else if (prev && !f->fresh && prev->type == TT_RBrace && (p->type == TT_Else || p->type == TT_Catch || p->type == TT_Finally)) { out = st->closedOut; f->stmtOut = out; f->stmtSrc = src; }
    else if (prev && !f->fresh && p->type == TT_LBrace && !ftContinues(prev, p, false)) out = f->stmtOut;
    else if (prev && !f->fresh && ((i > 0 && t->p[i - 1].kind == FT_CONTINUE) || ftContinues(prev, p, src > f->stmtSrc))) out = ftKeepOffset(src, f->stmtSrc, f->stmtOut, FT_INDENT);
    else {
        bool label = f->isSwitch && (p->type == TT_Case || p->type == TT_Default);
        out = f->indent + (f->isSwitch && f->inCase && !label ? FT_INDENT : 0);
        f->nifs = 0;
        f->stmtOut = out; f->stmtSrc = src;
        *body = label && f->inCase ? f->indent + FT_INDENT : out;
        return out;
    }
    *body = out;
    return out;
}

static void ftIndent(FcCtx* c, FtText* t) {
    FtState st, *saved = NULL, *done = NULL;
    bool* hasDone = NULL;
    int nsaved = 0, cap = 0, i, k, wide = 0, comments = -1 /* the first of the comments that wait for the line after them */;
    memset(&st, 0, sizeof st);
    st.cap = 32; st.prev = -1;
    st.f = (FtFrame*)fcAlloc(c, sizeof(FtFrame) * 32);
    ftPush(c, &st, TT_LBrace);
    st.f[0].indent = st.f[0].close = st.f[0].stmtOut = 0;
    for (i = 0; i < t->count; i++) {
        FtPiece* p = &t->p[i];
        FtPiece* before = i > 0 ? &t->p[i - 1] : NULL;
        if (p->first) {   /* (values in groups, `[1, 2,   3, 4,   5, 6]`: more than one comma of the line with a wider blank) */
            wide = 0;
            for (k = i + 1; k < t->count && t->p[k].line == p->line; k++) if (t->p[k].gap >= 2 && t->p[k - 1].type == TT_Comma && t->p[k].kind == FT_TOKEN) wide++;
        }
        if (p->kind == FT_DIRECTIVE) {
            int change;
            p->out = p->src;
            if (ftIsCond(p->word, &change)) {
                if (change == 1) {
                    if (nsaved == cap) {
                        int more = cap ? cap * 2 : 8;
                        FtState* s2 = (FtState*)fcAlloc(c, sizeof(FtState) * (size_t)more);
                        FtState* d2 = (FtState*)fcAlloc(c, sizeof(FtState) * (size_t)more);
                        bool* h2 = (bool*)fcAlloc(c, sizeof(bool) * (size_t)more);
                        if (nsaved) { memcpy(s2, saved, sizeof(FtState) * (size_t)nsaved); memcpy(d2, done, sizeof(FtState) * (size_t)nsaved); memcpy(h2, hasDone, sizeof(bool) * (size_t)nsaved); }
                        saved = s2; done = d2; hasDone = h2; cap = more;
                    }
                    hasDone[nsaved] = false;
                    ftStateCopy(c, &saved[nsaved++], &st);
                } else if (nsaved > 0 && change == 0) {   /* every branch starts from the state before the `#if`; the text goes on with the one of the first branch */
                    if (!hasDone[nsaved - 1]) { ftStateCopy(c, &done[nsaved - 1], &st); hasDone[nsaved - 1] = true; }
                    ftStateCopy(c, &st, &saved[nsaved - 1]);
                } else if (nsaved > 0) {
                    nsaved--;
                    if (hasDone[nsaved]) st = done[nsaved];
                }
            }
            continue;
        }
        if (p->kind != FT_TOKEN) {
            if (p->first) { if (comments < 0) comments = i; p->want = 0; }
            else {
                p->want = ftBetween(before, p, true, false, false);
                if (p->want < 0) p->want = p->gap > 0;
                p->out = before->out + before->srcEnd - before->src + p->want;
            }
            continue;
        }
        {
            FtFrame closed;
            bool isCloser = ftCloser(p->type), lineStart = p->first;
            int src = p->src, firstOfLine = i;
            FtFrame* f;
            if (isCloser) {
                if (st.depth < 2) fcThrow(c, FC_ERR_PARSE, p->line + 1, 0, NULL, "the brackets do not match");
                closed = st.f[--st.depth];
            }
            /* (a block comment may stand before the first token of the line) */
            for (k = i - 1; !lineStart && k >= 0 && t->p[k].kind == FT_BLOCK_COMMENT && t->p[k].endLine == p->line; k--) if (t->p[k].first && t->p[k].line == p->line) { lineStart = true; firstOfLine = k; src = t->p[k].src; }
            if (lineStart) {
                int body = 0, out = ftLineIndent(t, &st, i, src, isCloser ? &closed : NULL, &body);
                if (comments >= 0) for (k = comments; k < firstOfLine; k++) {
                    FtPiece* q = &t->p[k];
                    if (q->kind == FT_DIRECTIVE || !q->first) continue;
                    if (t->p[k + 1].kind == FT_DIRECTIVE && t->p[k + 1].src == q->src && q->src < body) { q->out = q->src; continue; }
                    q->out = body;
                    if (body != out && q->src <= src && !isCloser) q->out = out;   /* (before a `case`: as the author has it) */
                    if (q->endLine > q->line) continue;
                }
                t->p[firstOfLine].out = out;
                st.lineOut = out; st.lineSrc = src;
                st.clause = p->type == TT_Colon || p->type == TT_Extends || (p->type == TT_Identifier && strcmp(p->word, "where") == 0);
                if (firstOfLine != i) for (k = firstOfLine + 1; k <= i; k++) {
                    t->p[k].want = t->p[k].gap > 0;
                    t->p[k].out = t->p[k - 1].out + t->p[k - 1].srcEnd - t->p[k - 1].src + t->p[k].want;
                }
            }
            comments = -1;
            f = isCloser ? &closed : &st.f[st.depth - 1];
            if (!lineStart) {
                p->want = ftBetween(before, p, f->type != TT_LBrace || f->list, f->caseOpen || (before->type == TT_Colon && f->isSwitch && f->fresh), f->decl);
                if (p->want < 0) p->want = p->gap > 0;
                if (wide > 1 && before->type == TT_Comma && p->gap >= 2) p->want = p->gap;
                if (before->endLine > before->line && before->kind == FT_BLOCK_COMMENT) p->out = before->srcEnd + before->out - before->src + p->want;
                else p->out = before->out + before->srcEnd - before->src + p->want;
                if (before->endLine > before->line) { st.lineOut = f->stmtOut; }
            }
            f = &st.f[st.depth - 1];
            if (!isCloser && f->contentSrc < 0 && f->fresh) {
                f->hangs = p->first && f->type != TT_Eof;
                f->contentSrc = p->src; f->contentOut = p->out;
            }
            if (!isCloser && f->type == TT_LBrace && !f->list && !lineStart && (f->fresh || (before->type == TT_RBrace && p->type != TT_Else))) { f->stmtOut = st.lineOut; f->stmtSrc = st.lineSrc; }
            if (f->type == TT_LBrace && !f->list) {
                bool starts = f->fresh || p->first || before->type == TT_RBrace;
                if (starts || p->type == TT_LBrace) f->decl = false;
                if (p->type == TT_Class || p->type == TT_Interface || p->type == TT_Enum || p->type == TT_Actor || (starts && p->type == TT_Identifier && strcmp(p->word, "frozen") == 0)) f->decl = true;
                f->fresh = false;
                if (f->isSwitch && (p->type == TT_Case || p->type == TT_Default) && (starts || p->first)) f->inCase = f->caseOpen = true;
                else if (p->type == TT_Colon && f->caseOpen && !(p->flags & FT_TERNARY)) { f->caseOpen = false; f->fresh = true; }
                else if (p->type == TT_Semicolon) f->fresh = true;
                else if (p->type == TT_If) {
                    if (f->nifs < (int)(sizeof f->ifs / sizeof f->ifs[0])) f->ifs[f->nifs++] = st.lineOut;
                    f->headerOut = st.lineOut;
                }
                else if (p->type == TT_Else) { f->headerOut = st.lineOut; p->flags |= FT_HEADER_END; if (!lineStart && f->nifs > 0) f->nifs--; }
                else if (p->type == TT_Do) { f->headerOut = st.lineOut; p->flags |= FT_HEADER_END; }
                else if (p->type == TT_For || p->type == TT_Foreach || p->type == TT_While) f->headerOut = st.lineOut;
            } else if (!isCloser) f->fresh = false;
            if (ftOpener(p->type)) {
                FtPiece* prev = st.prev >= 0 ? &t->p[st.prev] : NULL;
                bool statement = f->type == TT_LBrace && !f->list;
                bool afterDo = prev && prev->type == TT_While && st.closedDo;
                if (st.clause && statement && p->type == TT_LBrace) { st.lineOut = f->stmtOut; st.lineSrc = f->stmtSrc; }
                ftPush(c, &st, p->type);
                f = &st.f[st.depth - 1];
                f->list = p->type == TT_LBrace && (p->flags & FT_LIST);
                if (p->type == TT_LParen && prev && statement)
                    f->header = (prev->type == TT_If || prev->type == TT_For || prev->type == TT_Foreach || prev->type == TT_While) && !afterDo;
                if (p->type == TT_LParen && prev && prev->type == TT_Switch) f->isSwitch = true;
                if (p->type == TT_LBrace && prev) {
                    f->isDo = prev->type == TT_Do;
                    f->isSwitch = prev->type == TT_RParen && st.closedOut == -2;
                }
            }
            if (isCloser) {
                if (st.lineOut != closed.openOut && !p->first) { st.lineOut = closed.openOut; st.lineSrc = closed.openSrc; st.clause = closed.clause; }   /* (what follows the bracket belongs to the line that opened it) */
                if (closed.header) p->flags |= FT_HEADER_END;
                st.closedOut = closed.type == TT_LParen && closed.isSwitch ? -2 : closed.close;   /* (-2: the value of a `switch`, its `{` follows) */
            }
            if (p->type != TT_While) st.closedDo = isCloser && closed.isDo;
            st.prev = i;
        }
    }
    /* the comments at the end of the file */
    if (comments >= 0) for (k = comments; k < t->count; k++) if (t->p[k].first && t->p[k].kind != FT_DIRECTIVE) t->p[k].out = st.f[st.depth - 1].indent;
}

/* ---- aligned columns: pieces of consecutive lines that start (numbers: end) at the same column with more than one blank before one of them stay aligned ---- */
typedef struct FtGroup { int key, parent; bool right; int extra; int* members; int count, cap; } FtGroup;
static int ftGroupOf(FtGroup* g, int i) { while (g[i].parent != i) i = g[i].parent; return i; }
static int ftGroupKeyCmp(const void* a, const void* b) { const FtGroup* x = *(FtGroup* const*)a; const FtGroup* y = *(FtGroup* const*)b; return x->key != y->key ? (x->key < y->key ? -1 : 1) : x->parent - y->parent; }
static void ftAlign(FcCtx* c, FtText* t) {
    int* firstOf;   /* the first piece of each line */
    int lines = t->count ? t->p[t->count - 1].endLine + 1 : 0, i, k, n = 0, cap = 64, total = 0;
    FtGroup* g = (FtGroup*)fcAlloc(c, sizeof(FtGroup) * 64);
    FtGroup** order;
    bool* fixed;
    firstOf = (int*)fcAlloc(c, sizeof(int) * (size_t)(lines + 1));
    for (i = 0; i <= lines; i++) firstOf[i] = -1;
    for (i = t->count - 1; i >= 0; i--) firstOf[t->p[i].line] = i;
    for (i = 0; i + 1 < lines; i++) {
        int a = firstOf[i], b = firstOf[i + 1], pass;
        if (a < 0 || b < 0) continue;
        for (pass = 0; pass < 2; pass++) {   /* the starts, then the ends of numbers */
            int x = a, y = b;
            while (x < t->count && y < t->count && t->p[x].line == i && t->p[y].line == i + 1) {
                FtPiece* p = &t->p[x];
                FtPiece* q = &t->p[y];
                int px = pass ? p->srcEnd : p->src, qx = pass ? q->srcEnd : q->src;
                if (px < qx) { x++; continue; }
                if (px > qx) { y++; continue; }
                x++; y++;
                if (p->first || p->kind == FT_DIRECTIVE || q->kind == FT_DIRECTIVE || p->line != p->endLine) continue;
                if ((p->kind == FT_TOKEN) != (q->kind == FT_TOKEN)) continue;
                if (q->first && q->kind == FT_TOKEN) continue;
                if (!(p->gap >= 2 || (!q->first && q->gap >= 2) || (pass && ((p->gap > 0 && ftOpener(t->p[x - 2].type)) || (q->gap > 0 && ftOpener(t->p[y - 2].type)))))) continue;   /* (`[ 1, 20]`) */
                if (pass && (p->src == q->src || q->first || p->group >= 0 || q->group >= 0
                    || !(p->type == TT_IntLiteral || p->type == TT_FloatLiteral) || !(q->type == TT_IntLiteral || q->type == TT_FloatLiteral))) continue;
                if (p->group < 0) {
                    if (n == cap) { FtGroup* more = (FtGroup*)fcAlloc(c, sizeof(FtGroup) * (size_t)(cap * 2)); memcpy(more, g, sizeof(FtGroup) * (size_t)n); g = more; cap *= 2; }
                    memset(&g[n], 0, sizeof g[n]);
                    g[n].parent = n; g[n].right = pass == 1; g[n].key = p->src;
                    p->group = n++;
                }
                if (q->group < 0) q->group = p->group;
            }
        }
    }
    if (n == 0) return;
    for (i = 0; i < t->count; i++) if (t->p[i].group >= 0) { FtGroup* x = &g[ftGroupOf(g, t->p[i].group)]; x->cap++; total++; if (t->p[i].src > x->key) x->key = t->p[i].src; }
    {
        int* all = (int*)fcAlloc(c, sizeof(int) * (size_t)total);
        int at = 0;
        for (i = 0; i < n; i++) { g[i].members = all + at; at += g[i].cap; }
    }
    for (i = 0; i < t->count; i++) if (t->p[i].group >= 0) { FtGroup* x = &g[t->p[i].group]; x->members[x->count++] = i; }
    order = (FtGroup**)fcAlloc(c, sizeof(FtGroup*) * (size_t)n);
    for (i = 0; i < n; i++) order[i] = &g[i];
    qsort(order, (size_t)n, sizeof(FtGroup*), ftGroupKeyCmp);
    fixed = (bool*)fcAlloc(c, sizeof(bool) * (size_t)t->count);
    for (i = 0; i < t->count; i++) fixed[i] = t->p[i].first;
#define FT_WIDTH(q) ((q)->srcEnd - (q)->src)
#define FT_SETTLE(m) { int s_ = (m), q_; while (!fixed[s_]) s_--; for (q_ = s_ + 1; q_ <= (m); q_++) { t->p[q_].out = t->p[q_ - 1].out + FT_WIDTH(&t->p[q_ - 1]) + t->p[q_].want; fixed[q_] = true; } }
    for (i = 0; i < n; i++) {
        FtGroup* x = order[i];
        int extra = -1, target = 0;
        for (k = 0; k < x->count; k++) {
            FtPiece* p = &t->p[x->members[k]];
            int more, want;
            if (p->first) continue;
            want = p->kind == FT_TOKEN ? p->want : 1;
            p->want = want;
            more = p->gap - want;
            if (more < 0) more = 0;
            if (extra < 0 || more < extra) extra = more;
        }
        if (extra < 0) extra = 0;
        for (k = 0; k < x->count; k++) {
            int m = x->members[k], end;
            if (t->p[m].first) continue;
            FT_SETTLE(m)
            end = t->p[m].out + extra + (x->right ? FT_WIDTH(&t->p[m]) : 0);
            if (end > target) target = end;
        }
        for (k = 0; k < x->count; k++) t->p[x->members[k]].out = target - (x->right ? FT_WIDTH(&t->p[x->members[k]]) : 0);
    }
    for (i = 0; i < t->count; i++) if (!fixed[i]) FT_SETTLE(i)
#undef FT_SETTLE
#undef FT_WIDTH
}

/* ---- the text ---- */
static void ftSpaces(FcU16* o, int n) { while (n-- > 0) fcU16Unit(o, ' '); }
/* the line breaks between two pieces, each as it is in the source (\n or \r\n); with `trim` at most FT_MAX_BLANK blank lines */
static void ftBreaks(FcU16* o, const uint16_t* s, int from, int to, bool trim, bool fileStart) {
    int i, n = 0;
    for (i = from; i < to; i++) if (s[i] == '\n') {
        if (trim && n >= FT_MAX_BLANK + (fileStart ? 0 : 1)) break;
        if (i > 0 && s[i - 1] == '\r') fcU16Unit(o, '\r');
        fcU16Unit(o, '\n');
        n++;
    }
}
static void ftWrite(const FtText* t, FcU16* o, bool trim) {
    int i, k, at = 0;
    for (i = 0; i < t->count; i++) {
        const FtPiece* p = &t->p[i];
        if (p->first) {
            ftBreaks(o, t->s, at, p->start, trim, i == 0);
            if (p->kind == FT_DIRECTIVE) {
                for (k = p->start; k > at && t->s[k - 1] != '\n'; k--) { }
                fcU16Put(o, t->s + k, p->start - k);
            } else ftSpaces(o, p->out);
        } else ftSpaces(o, p->out - (t->p[i - 1].out + t->p[i - 1].srcEnd - t->p[i - 1].src));
        if (p->kind == FT_BLOCK_COMMENT && p->endLine > p->line) {   /* its lines move with it */
            int from = p->start;
            while (from < p->end) {
                int end = from, last, width = 0;
                while (end < p->end && t->s[end] != '\n') end++;
                last = end;
                if (end < p->end) while (last > from && fcIsWhiteSpace(t->s[last - 1])) last--;
                if (from != p->start) {
                    while (from < last && (t->s[from] == ' ' || t->s[from] == '\t')) { width += t->s[from] == '\t' ? 4 - width % 4 : 1; from++; }
                    if (from < last) ftSpaces(o, width + p->out - p->src);
                }
                fcU16Put(o, t->s + from, last - from);
                if (end < p->end) { if (end > 0 && t->s[end - 1] == '\r') fcU16Unit(o, '\r'); fcU16Unit(o, '\n'); }
                from = end + 1;
            }
        } else fcU16Put(o, t->s + p->start, p->end - p->start);
        at = p->end;
    }
    ftBreaks(o, t->s, at, t->n, false, false);
}

/* ---- the check: the same tokens, comments and directives, the same syntax tree ---- */
static bool ftSameText(const uint16_t* a, int an, const uint16_t* b, int bn, bool loose) {   /* loose: without the blanks at both ends of each line */
    int i = 0, k = 0;
    if (!loose) return an == bn && memcmp(a, b, sizeof(uint16_t) * (size_t)an) == 0;
    for (;;) {
        int ie = i, ke = k, il, kl;
        while (ie < an && a[ie] != '\n') ie++;
        while (ke < bn && b[ke] != '\n') ke++;
        il = ie; kl = ke;
        while (i < il && fcIsWhiteSpace(a[i])) i++;
        while (il > i && fcIsWhiteSpace(a[il - 1])) il--;
        while (k < kl && fcIsWhiteSpace(b[k])) k++;
        while (kl > k && fcIsWhiteSpace(b[kl - 1])) kl--;
        if (il - i != kl - k || memcmp(a + i, b + k, sizeof(uint16_t) * (size_t)(il - i)) != 0) return false;
        if (ie >= an || ke >= bn) return ie >= an && ke >= bn;
        i = ie + 1; k = ke + 1;
    }
}
static bool ftSame(const FtText* a, const FtText* b) {
    int i;
    if (a->count != b->count) return false;
    for (i = 0; i < a->count; i++) {
        const FtPiece* p = &a->p[i];
        const FtPiece* q = &b->p[i];
        if (p->kind != q->kind || p->type != q->type || p->first != q->first) return false;
        if (!ftSameText(a->s + p->start, p->end - p->start, b->s + q->start, q->end - q->start, p->kind == FT_BLOCK_COMMENT)) return false;
    }
    return true;
}
/* the syntax tree of a source as text, with the first (`last`: the last) branch of every `#if`; NULL: it has an error (`*why`, `*line`) */
static char* ftTree(const uint16_t* s, int n, bool last, char** why, int* line) {
    FcCtx ctx;
    char* volatile r = NULL;
    fcCtxInit(&ctx);
    FC_TRY(&ctx) {
        FtLines lines = ftLinesOf(&ctx, s, n);
        uint16_t* own = (uint16_t*)fcAlloc(&ctx, sizeof(uint16_t) * (size_t)(n + 1));
        bool* off = (bool*)fcAlloc(&ctx, sizeof(bool) * (size_t)(lines.count + 1));
        int depth = 0, i, k, change, dead = 0 /* the depth from which on nothing counts */;
        FcProcessed* p = (FcProcessed*)fcAlloc(&ctx, sizeof *p);
        FcList* program;
        FcBuf tree = {0};
        if (n) memcpy(own, s, sizeof(uint16_t) * (size_t)n);
        memset(p, 0, sizeof *p);
        p->usings = fcListNew(&ctx);
        p->importNamespaces = fcListNew(&ctx);
        p->name = "";
        for (i = 0; i < lines.count; i++) {
            FtLine* l = &lines.l[i];
            bool blank = dead > 0;
            if (l->directive) {
                if (ftIsCond(l->name, &change)) {
                    blank = true;
                    if (change == 1) {
                        depth++;
                        if (!dead && last) {   /* (the last branch: dead until the next `#elif`/`#else` of this depth, unless there is none) */
                            int d = 1;
                            for (k = i + 1; k < lines.count && d > 0; k++) {
                                int ch;
                                if (!lines.l[k].directive || !ftIsCond(lines.l[k].name, &ch)) continue;
                                d += ch;
                                if (ch == 0 && d == 1) { dead = depth; break; }
                            }
                        }
                    }
                    else if (change == 0) {
                        if (dead == depth) dead = last ? 0 : dead;
                        else if (!dead && !last) dead = depth;
                        if (last && !dead) {
                            int d = 1;
                            for (k = i + 1; k < lines.count && d > 0; k++) {
                                int ch;
                                if (!lines.l[k].directive || !ftIsCond(lines.l[k].name, &ch)) continue;
                                d += ch;
                                if (ch == 0 && d == 1) { dead = depth; break; }
                            }
                        }
                    }
                    else { if (dead == depth) dead = 0; depth--; }
                } else if (!blank && fcAsciiIEq(l->name, "using")) { fcListAdd(&ctx, p->usings, (void*)fcSliceText(&ctx, fcSliceTrim(l->argument))); blank = true; }
                else if (fcAsciiIEq(l->name, "define") || fcAsciiIEq(l->name, "undef") || fcAsciiIEq(l->name, "error") || fcAsciiIEq(l->name, "nowarn")) blank = true;
                else for (k = 0; k < (int)(sizeof fcDirectives / sizeof fcDirectives[0]); k++) if (fcAsciiIEq(l->name, fcDirectives[k].name)) blank = true;
            }
            off[i] = blank;
        }
        for (i = 0; i < lines.count; i++) if (off[i]) for (k = lines.l[i].start; k < lines.l[i].end; k++) own[k] = ' ';
        p->source = own; p->length = n;
        ctx.collecting = ctx.oneFile = true;
        program = fcParseMultiple(&ctx, &p, 1);
        fcBufStr(&tree, "");
        fcDumpProgram(&ctx, &tree, program);
        r = tree.p;
    } FC_CATCH(&ctx) {
        if (why) { *why = ctx.err.message ? (char*)malloc(strlen(ctx.err.message) + 1) : NULL; if (*why) strcpy(*why, ctx.err.message); *line = ctx.err.line; }
    } FC_END_TRY;
    fcCtxFree(&ctx);
    return r;
}

/* ---- .fxml: the indentation of the elements (2 blanks a level) and of attributes on lines of their own ---- */
#define FT_MARKUP_INDENT 2
static bool ftMarkupPass(const uint16_t* s, int n, FcU16* o, bool trim) {
    int at = 0, depth = 0;
    while (at < n) {
        /* what is between two tags: text stays, white space with a line break becomes the line break and the indentation */
        int from = at, end = at, i, breaks = 0;
        bool blank = true;
        while (end < n && s[end] != '<') { if (!fcxIsSpace(s[end])) blank = false; if (s[end] == '\n') breaks++; end++; }
        if (end >= n) {   /* the end of the file */
            if (blank) ftBreaks(o, s, from, end, false, false); else fcU16Put(o, s + from, end - from);
            return true;
        }
        if (!blank) fcU16Put(o, s + from, end - from);
        else if (breaks == 0 && from > 0) fcU16Put(o, s + from, end - from);
        else {
            bool closes = end + 1 < n && s[end + 1] == '/';
            ftBreaks(o, s, from, end, trim, from == 0);
            ftSpaces(o, FT_MARKUP_INDENT * (closes ? depth - 1 : depth));
        }
        at = end;
        if (at + 3 < n && s[at + 1] == '!' && s[at + 2] == '-') {   /* a comment: as it is */
            i = at + 4;
            while (i + 2 < n && !(s[i] == '-' && s[i + 1] == '-' && s[i + 2] == '>')) i++;
            i = i + 3 < n ? i + 3 : n;
            fcU16Put(o, s + at, i - at);
            at = i;
        } else if (at + 1 < n && (s[at + 1] == '!' || s[at + 1] == '?')) {   /* CDATA, a processing instruction, a DOCTYPE */
            bool cdata = s[at + 1] == '!' && at + 2 < n && s[at + 2] == '[';
            i = at + 2;
            while (i < n && !(s[i] == '>' && (!cdata || (s[i - 1] == ']' && s[i - 2] == ']')))) i++;
            i = i < n ? i + 1 : n;
            fcU16Put(o, s + at, i - at);
            at = i;
        } else {
            bool closes = at + 1 < n && s[at + 1] == '/', self = false;
            int column = 0, firstAttr = -1, k;
            uint16_t quote = 0;
            for (k = o->len; k > 0 && o->p[k - 1] != '\n'; k--) column++;
            i = at;
            while (i < n) {
                uint16_t u = s[i];
                if (quote) { if (u == quote) quote = 0; fcU16Unit(o, u); if (u == '\n') column = 0; else column++; i++; continue; }
                if (u == '"' || u == '\'') quote = u;
                if (u == '>') { self = i > at && s[i - 1] == '/'; fcU16Unit(o, u); i++; break; }
                if (fcxIsSpace(u)) {
                    int e = i;
                    bool br = false;
                    while (e < n && fcxIsSpace(s[e])) { if (s[e] == '\n') br = true; e++; }
                    if (br) {
                        bool ends = e < n && (s[e] == '>' || s[e] == '/');
                        column = ends ? FT_MARKUP_INDENT * depth : firstAttr >= 0 ? firstAttr : FT_MARKUP_INDENT * (depth + 2);
                        ftBreaks(o, s, i, e, true, false);
                        ftSpaces(o, column);
                    } else {
                        if (firstAttr < 0 && e < n && s[e] != '>' && s[e] != '/') firstAttr = column + (e - i);
                        fcU16Put(o, s + i, e - i);
                        column += e - i;
                    }
                    if (br && firstAttr < 0) firstAttr = column;
                    i = e;
                    continue;
                }
                fcU16Unit(o, u); column++; i++;
            }
            if (closes) { if (--depth < 0) return false; }
            else if (!self) depth++;
            at = i;
        }
    }
    return true;
}

/* ---- the formatter ---- */
typedef struct FtResult { bool ok, changed; const char* why; int line; /* of the error, 0: none */ const uint16_t* text; int n; } FtResult;
static bool ftIsMarkup(const char* path) { size_t n = strlen(path); return n > 5 && fcAsciiIEq(path + n - 5, ".fxml"); }
static bool ftIsFire(const char* path) { size_t n = strlen(path); return n > 5 && fcAsciiIEq(path + n - 5, ".fire"); }
static const uint16_t* ftKeep(FcCtx* c, FcU16* u) {
    uint16_t* r = (uint16_t*)fcAlloc(c, sizeof(uint16_t) * (size_t)(u->len + 1));
    if (u->len) memcpy(r, u->p, sizeof(uint16_t) * (size_t)u->len);
    fcU16Free(u);
    return r;
}
/* one pass over a source of fire; `scanned`: the pieces of `s` */
static void ftPass(FcCtx* c, const uint16_t* s, int n, bool trim, const uint16_t** out, int* outN) {
    FtText t;
    FcU16 o = {0};
    memset(&t, 0, sizeof t);
    t.s = s; t.n = n;
    ftScan(c, &t);
    ftClassify(c, &t);
    ftIndent(c, &t);
    ftAlign(c, &t);
    ftWrite(&t, &o, trim);
    *outN = o.len;
    *out = ftKeep(c, &o);
}
static bool ftEqual(const uint16_t* a, int an, const uint16_t* b, int bn) { return an == bn && (an == 0 || memcmp(a, b, sizeof(uint16_t) * (size_t)an) == 0); }
static void ftFail(FcCtx* c, FtResult* r, const char* why, int line, const uint16_t* s, int n) {
    r->ok = r->changed = false; r->why = fcStr(c, why); r->line = line; r->text = s; r->n = n;
}
/* two texts of markup that differ in white space only: does the second still parse, with the same number of attributes (`Docked Visible` did not become one name) */
static int ftAttributes(const FmpDoc* d) {
    int i, sum = 0;
    for (i = 0; i < d->elements->count; i++) sum += ((const FmpNode*)d->elements->items[i])->attrs->count;
    return sum;
}
static bool ftSameMarkup(FcCtx* c, const uint16_t* s, int n, const uint16_t* at, int atN) {
    const FmpDoc* after = fmpParse(c, at, atN);
    return after->problems->count == 0 && ftAttributes(after) == ftAttributes(fmpParse(c, s, n));
}
/* The text `s` formatted, in the arena of `c`. A text with a syntax error, or one the check finds changed in more than its white space, comes back as it is
 * with `ok` false and the reason. */
static FtResult ftFormat(FcCtx* c, const uint16_t* s, int n, bool markup) {
    FtResult r;
    const uint16_t* at = s;
    int atN = n, i, k;
    const uint16_t* next;
    int nextN;
    memset(&r, 0, sizeof r);
    if (n > 0 && s[0] == 0xFEFF) {   /* (a mark of the byte order stays) */
        uint16_t* own;
        r = ftFormat(c, s + 1, n - 1, markup);
        own = (uint16_t*)fcAlloc(c, sizeof(uint16_t) * (size_t)(r.n + 2));
        own[0] = 0xFEFF;
        if (r.n) memcpy(own + 1, r.text, sizeof(uint16_t) * (size_t)r.n);
        r.text = own; r.n++;
        return r;
    }
    if (markup) {
        FmpDoc* d;
        c->oneFile = true;
        d = fmpParse(c, s, n);
        if (d->problems->count > 0) {
            const FmpProblem* p = (const FmpProblem*)d->problems->items[0];
            ftFail(c, &r, p->message, p->line, s, n);
            return r;
        }
        for (i = 0; i < FT_MAX_PASSES; i++) {
            FcU16 o = {0};
            bool good = ftMarkupPass(at, atN, &o, true);
            nextN = o.len;
            next = ftKeep(c, &o);
            if (!good) { ftFail(c, &r, "the tags do not match", 0, s, n); return r; }
            if (ftEqual(at, atN, next, nextN)) break;
            at = next; atN = nextN;
        }
        /* only white space may differ */
        for (i = k = 0;; i++, k++) {
            while (i < n && fcxIsSpace(s[i])) i++;
            while (k < atN && fcxIsSpace(at[k])) k++;
            if (i >= n || k >= atN) break;
            if (s[i] != at[k]) break;
        }
        if (i < n || k < atN || !ftSameMarkup(c, s, n, at, atN)) { ftFail(c, &r, "the formatter would have changed more than white space (please report it)", 0, s, n); return r; }
    } else {
        FtText before, after;
        char* why = NULL;
        int line = 0, variant;
        char* trees[2] = { NULL, NULL };
        bool good = true;
        trees[0] = ftTree(s, n, false, &why, &line);
        trees[1] = ftTree(s, n, true, NULL, NULL);
        if (!trees[0] && !trees[1]) { ftFail(c, &r, why ? why : "a syntax error", line, s, n); free(why); return r; }
        free(why);
        memset(&before, 0, sizeof before);
        memset(&after, 0, sizeof after);
        FC_TRY(c) {
            for (i = 0; i < FT_MAX_PASSES; i++) {
                ftPass(c, at, atN, false, &next, &nextN);
                if (ftEqual(at, atN, next, nextN)) break;
                at = next; atN = nextN;
            }
            before.s = s; before.n = n;
            after.s = at; after.n = atN;
            ftScan(c, &before);
            ftScan(c, &after);
            good = ftSame(&before, &after);
        } FC_CATCH(c) {
            ftFail(c, &r, c->err.message ? c->err.message : "a syntax error", c->err.line, s, n);
            free(trees[0]); free(trees[1]);
            return r;
        } FC_END_TRY;
        for (variant = 0; variant < 2; variant++) if (trees[variant]) {
            char* own = ftTree(at, atN, variant == 1, NULL, NULL);
            if (!own || strcmp(own, trees[variant]) != 0) good = false;
            free(own); free(trees[variant]);
        }
        if (!good) { ftFail(c, &r, "the formatter would have changed more than white space (please report it)", 0, s, n); return r; }
        ftPass(c, at, atN, true, &next, &nextN);
        at = next; atN = nextN;
    }
    r.ok = true;
    r.text = at; r.n = atN;
    r.changed = !ftEqual(s, n, at, atN);
    return r;
}

/* The changes from `s` to the formatted text, each a run of white space ({"offset","removed","text"}, the offsets in `s`, in their order), those between
 * `from` and `to`: both texts have the same characters but for white space. */
static void ftEdits(FcBuf* b, const uint16_t* s, int n, const FtResult* r, int from, int to, void (*text)(FcBuf*, const uint16_t*, int)) {
    int i = 0, k = 0;
    bool first = true;
    while (i < n || k < r->n) {
        int is = i, ks = k, head = 0, tail = 0;
        while (i < n && fcIsWhiteSpace(s[i])) i++;
        while (k < r->n && fcIsWhiteSpace(r->text[k])) k++;
        if (!ftEqual(s + is, i - is, r->text + ks, k - ks)) {
            int a = i - is, z = k - ks;
            while (head < a && head < z && s[is + head] == r->text[ks + head]) head++;
            while (tail < a - head && tail < z - head && s[i - 1 - tail] == r->text[k - 1 - tail]) tail++;
            if (is + head >= from && i - tail <= to) {
                fcBufFmt(b, "%s{\"offset\":%d,\"removed\":%d,\"text\":", first ? "" : ",", is + head, a - head - tail);
                text(b, r->text + ks + head, z - head - tail);
                fcBufChar(b, '}');
                first = false;
            }
        }
        while (i < n && k < r->n && !fcIsWhiteSpace(s[i]) && !fcIsWhiteSpace(r->text[k])) { i++; k++; }
        if (i == is && k == ks) break;   /* (cannot happen: the texts differ in white space alone) */
    }
}

/* ---- `forge format <file.fire|file.fxml|project.fireproj|solution.firesln>... [--check]` ---- */
static void ftProjectFiles(FcCtx* c, const char* file, FcList* into) {
    PjWorkspace* ws;
    int i, k, w;
    const char* full = fcFullPath(c, ".", file);
    pjPlanNoGenerate = true;   /* (the names of the files are enough: no generator runs) */
    ws = pjWorkspaceOpen(c, file);
    pjPlanNoGenerate = false;
    for (i = 0; i < ws->members->count; i++) {
        const PjLoaded* p = (const PjLoaded*)ws->members->items[i];
        if (ws->solution ? !p->inSolution : !streq0(fcFullPath(c, ".", p->project->filePath), full)) continue;
        for (w = 0; w < 2; w++) {
            const FcList* files = w ? p->testFiles : p->files;
            for (k = 0; files && k < files->count; k++) {
                const char* f = (const char*)files->items[k];
                if ((ftIsFire(f) || ftIsMarkup(f)) && !fcListHasStr(into, f)) fcListAdd(c, into, (void*)f);
            }
        }
    }
}
/* one file: 0 as it should be, 1 changed (or, with `check`, would be), 2 left as it is */
static int ftFormatFile(const char* path, bool check) {
    FcCtx ctx;
    FcU16 text = {0};
    size_t n = 0;
    uint8_t* bytes = fbReadFile(path, &n);
    int result = 0;
    if (!bytes) { fprintf(stderr, "%s: not formatted: the file cannot be read\n", path); return 2; }
    fcCtxInit(&ctx);
    fcDecodeText(bytes, n, &text);
    {
        bool bom = n >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB && bytes[2] == 0xBF;
        FcBuf same = {0};
        fcBufStr(&same, "");
        if (bom) fcBufPut(&same, "\xEF\xBB\xBF", 3);
        fcOut8(&same, fc8FromU16(&ctx, text.p, text.len));
        if (same.len != n || memcmp(same.p, bytes, n) != 0) { fprintf(stderr, "%s: not formatted: the file is not UTF-8\n", path); result = 2; }
        else {
            FtResult r = ftFormat(&ctx, text.p, text.len, ftIsMarkup(path));
            if (!r.ok) {
                FcBuf m = {0};
                fcBufStr(&m, path);
                if (r.line > 0) fcBufFmt(&m, "(%d)", r.line);
                fcBufStr(&m, ": not formatted: ");
                fcOut8(&m, r.why);
                fprintf(stderr, "%s\n", m.p);
                fcBufFree(&m);
                result = 2;
            } else if (r.changed) {
                result = 1;
                if (!check) {
                    FILE* f;
                    FcBuf o = {0};
                    fcBufStr(&o, "");
                    if (bom) fcBufPut(&o, "\xEF\xBB\xBF", 3);
                    fcOut8(&o, fc8FromU16(&ctx, r.text, r.n));
                    f = fopen(path, "wb");
                    if (!f) { fprintf(stderr, "%s: not formatted: the file cannot be written\n", path); result = 2; }
                    else {
                        bool good = fwrite(o.p, 1, o.len, f) == o.len;
                        if (fclose(f) != 0) good = false;
                        if (!good) { fprintf(stderr, "%s: the file cannot be written\n", path); result = 2; }
                    }
                    fcBufFree(&o);
                }
                if (result == 1) printf("%s %s\n", check ? "would format" : "formatted", path);
            }
        }
        fcBufFree(&same);
    }
    fcU16Free(&text);
    free(bytes);
    fcCtxFree(&ctx);
    return result;
}
/* exit code: 0 done, 1 a file was left as it is (with --check also: a file is not formatted), 2 a wrong command line */
static int ftFormatMain(int argc, char** argv) {
    FcCtx ctx;
    FcCtx* c = &ctx;
    FcList* files;
    bool check = false;
    int i, changed = 0, failed = 0;
    volatile int result = 0;
    fcCtxInit(c);
    files = fcListNew(c);
    for (i = 2; i < argc && result == 0; i++) {
        const char* a = argv[i];
        if (streq0(a, "--check")) check = true;
        else if (a[0] == '-') { fprintf(stderr, "Unknown option '%s'.\n", a); result = 2; }
        else if (ftIsFire(a) || ftIsMarkup(a)) { if (!fcListHasStr(files, a)) fcListAdd(c, files, (void*)fcStr(c, a)); }
        else if (pjIsProjectFile(a)) {
            FC_TRY(c) { ftProjectFiles(c, a, files); }
            FC_CATCH(c) {
                if (c->err.kind != FC_ERR_PROJECT && c->err.kind != FC_ERR_PACKAGE) fcRethrow(c);
                fprintf(stderr, "%s\n", c->err.message);
                result = 2;
            } FC_END_TRY;
        }
        else { fprintf(stderr, "%s: format takes .fire and .fxml files, projects (.fireproj) and solutions (.firesln).\n", a); result = 2; }
    }
    if (result == 0 && files->count == 0) {
        if (argc < 3 || (argc == 3 && check)) { fprintf(stderr, "Usage: forge format <file.fire|file.fxml|project.fireproj|solution.firesln>... [--check]\n"); result = 2; }
    }
    if (result == 0) {
        for (i = 0; i < files->count; i++) { int r = ftFormatFile((const char*)files->items[i], check); if (r == 1) changed++; else if (r == 2) failed++; }
        printf("%d file%s, %d %s%s\n", files->count, files->count == 1 ? "" : "s", changed, check ? "not formatted" : "formatted", failed ? fcFmt(c, ", %d left as %s", failed, failed == 1 ? "it is" : "they are") : "");
        if (failed || (check && changed)) result = 1;
    }
    fcCtxFree(c);
    return result;
}
