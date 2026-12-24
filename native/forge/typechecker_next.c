/* native/forge/typechecker_next.c - phase 0 of docs/spec/TYPING.md ("measure first"): a diagnostic that reports, as warnings TN01..TN07, every place
 * the NEW typing rules of TYPING.md would reject but today's checker accepts. It is a pure report: it changes nothing that compiles or runs.
 *
 * Off by default. FIRE_TYPES_NEXT=1 reports the places in the sources the checker reports for (the program's own); FIRE_TYPES_NEXT=all also those of the
 * prelude, the packages and the libraries of the project (to measure them). The codes are not listed in docs/tools/errors.md: they are a measurement
 * that goes when phases 2 and 3 of the plan make these places errors. Since phase 2 (one relation, TypeFits in typechecker1.c) TN01, TN02, TN06 and
 * TN07 are errors or warnings of the checker itself (TC001-TC003, TC038; 'any' into a byte buffer the warning that wants a cast as for every typed
 * array): TnReport drops them, only TN03 and TN04 (phase 3) are reported; TN05 the parser refuses first (E3178).
 *
 *   TN01  covariance of a type argument of a class or of an interface without declared variance (List<Dog> -> List<Animal>; TYPING 3.1)
 *   TN02  covariance of an array (Dog[] -> Animal[]; TYPING 3.4)
 *   TN03  a narrowing store of a single number without a cast: int -> byte/int[N] where the value is not proven to fit, a wider width into a narrower
 *         one, word <-> int, word -> byte/float (TYPING 4.2, 4.3, 4.5)
 *   TN04  a conversion inside a container: byte b[] = intArray, int[] -> IEnumerable<float>, an array into IEnumerable<string> (TYPING 4.1, 4.10)
 *   TN05  '!' written alone, with whitespace on both or on the wrong side: 'x ! int', 'x !int', 'x! int', 'copy ! x', and 'copy! x' (TYPING 4.2.1, 4.9)
 *   TN06  a lambda type whose parameter is narrower or whose result is wider than the target's (lambda<Dog> -> lambda<Animal>; TYPING 3.3)
 *   TN07  anything else the new relation rejects: a downcast inside IEnumerable<..>, 'class' into 'string' silently, 'any' into a byte buffer without a
 *         cast (TYPING 2) */

static int tnModeValue = -1;
/* 0 off, 1 the program's sources, 2 every source */
static int TnMode(void) {
    if (tnModeValue < 0) {
        const char* v = getenv("FIRE_TYPES_NEXT");
        tnModeValue = !v || !*v || strcmp(v, "0") == 0 ? 0 : strcmp(v, "all") == 0 ? 2 : 1;
    }
    return tnModeValue;
}
static bool TnOn(void) { return TnMode() != 0; }

/* ---- what the parser notes (TN05): kept until the type checker of the same context reports it ---- */
typedef struct TnNote { FcCtx* c; int source, line; const char* message; } TnNote;
static TnNote* tnParserNotes;
static int tnParserNoteCount, tnParserNoteCap;
static void TnParserNote(FcCtx* c, int source, int line, const char* message) {
    if (tnParserNoteCount == tnParserNoteCap) {
        int cap = tnParserNoteCap ? tnParserNoteCap * 2 : 32;
        TnNote* n = (TnNote*)realloc(tnParserNotes, sizeof(TnNote) * (size_t)cap);
        if (!n) return;
        tnParserNotes = n; tnParserNoteCap = cap;
    }
    tnParserNotes[tnParserNoteCount].c = c;
    tnParserNotes[tnParserNoteCount].source = source;
    tnParserNotes[tnParserNoteCount].line = line;
    tnParserNotes[tnParserNoteCount].message = message;
    tnParserNoteCount++;
}
/* The postfix '!' of a cast at `bang` (the operand ends with `before`, `after` follows it): the new rule wants it a suffix, without whitespace before it,
 * and the type right after it (TYPING 4.2.1). Called by the parser before it reads the cast. */
static void TnParserBang(FcCtx* c, int source, const FcToken* before, const FcToken* bang, const FcToken* after) {
    bool spaceBefore, spaceAfter, typeAfter;
    if (!TnOn() || before == NULL || bang == NULL || after == NULL) return;
    spaceBefore = before->line == bang->line && bang->column > before->column + before->length;
    typeAfter = after->line == bang->line && !after->newlineBefore && (after->type == TT_Identifier || IsTypeKeyword(after->type));
    spaceAfter = typeAfter && after->column > bang->column + bang->length;
    if (!spaceBefore && !spaceAfter) return;
    TnParserNote(c, source, bang->line, spaceBefore && spaceAfter ? "'!' stands alone between whitespace ('x ! T'): '!' must be a prefix or a suffix - write 'x!T' (TYPING 4.2.1)"
        : spaceBefore ? (typeAfter ? "a cast written 'x !T': '!' with whitespace before it is read as a prefix - write 'x!T' (TYPING 4.2.1)"
                                   : "a cast written 'x !' (the type from the target): '!' alone after whitespace - write 'x!' (TYPING 4.2.1)")
        : "a cast written 'x! T': whitespace between '!' and its type - write 'x!T' (TYPING 4.2.1)");
}
/* `copy`/`flat` followed by '!': 'copy ! x' is an error under the new rule, 'copy! x' becomes the typed copy (today the copy of the negated x) */
static void TnParserCopyBang(FcCtx* c, int source, const FcToken* copyTok, const FcToken* bang, const FcToken* after) {
    bool spaceBefore, spaceAfter;
    if (!TnOn() || bang == NULL || after == NULL || bang->line != copyTok->line) return;
    spaceBefore = bang->column > copyTok->column + copyTok->length;
    spaceAfter = after->line == bang->line && after->column > bang->column + bang->length;
    if (spaceBefore && spaceAfter)
        TnParserNote(c, source, bang->line, fcFmt(c, "'%s ! x': '!' stands alone - write '%s !x' for the copy of the negated value, '%s! x' for the typed copy (TYPING 4.9)", copyTok->lexeme, copyTok->lexeme, copyTok->lexeme));
    else if (!spaceBefore && spaceAfter)
        TnParserNote(c, source, bang->line, fcFmt(c, "'%s! x' is today the copy of the negated value; under the new rule it is the typed copy - write '%s !x' (TYPING 4.9)", copyTok->lexeme, copyTok->lexeme));
}

/* ---- reporting ---- */
/* the file of a source, named only in the mode `all` (a measurement over the prelude and the packages: the place needs its file): "[module] name",
 * "[-] name" for a source of the program itself, "prelude.fire" for the prelude */
static const char* TnFileOf(FcCtx* c, int source) {
    if (TnMode() < 2) return NULL;
    if (source == 0) return "prelude.fire";
    if (!c->lineSources || source < 0 || source >= c->lineSourceTotal || !c->lineSources[source])
        return source == 0 ? "prelude.fire" : fcFmt(c, "(source %d)", source);   /* (source 0: the prelude, which has no file of its own here) */
    return fcFmt(c, "[%s] %s", c->lineSources[source]->module ? c->lineSources[source]->module : "-", c->lineSources[source]->name ? c->lineSources[source]->name : "?");
}
static FcTC* tnLastChecker;
static int tnLastSource = -1, tnLastLine = -1;
static const char* tnLastCode;
static void TnReport(FcTC* t, const char* code, const char* message, int line) {
    if (TnMode() < 2 && t->source < t->reportFrom) return;
    /* (phase 2 made TN01, TN02, TN06 and TN07 errors of the relation - TypeFits, CheckDynamicAssignable: what is left are the places of phase 3) */
    /* (phase 3 made TN03 and TN04 errors too - NumberWhy, ValueFits inside a container - or deliberate: a compound assignment cuts) */
    if (!streq0(code, "TN05")) return;
    /* (one finding per place: a lambda literal is seen as the lambda and again as the value of its target) */
    if (tnLastChecker == t && tnLastSource == t->source && tnLastLine == line && streq0(tnLastCode, code)) return;
    tnLastChecker = t; tnLastSource = t->source; tnLastLine = line; tnLastCode = code;
    fcListAdd(TC_, t->diagnostics, fcDiagAt(TC_, t->source, line, message, FC_SEV_WARNING, code, TnFileOf(TC_, t->source), 0));
}
/* the notes of the parser for this context, once its program is checked */
static void TnFlushParserNotes(FcTC* t) {
    int i, k = 0;
    if (!TnOn()) return;
    for (i = 0; i < tnParserNoteCount; i++) {
        TnNote* n = &tnParserNotes[i];
        if (n->c != TC_) { tnParserNotes[k++] = *n; continue; }
        if (TnMode() >= 2 || n->source >= t->reportFrom)
            fcListAdd(TC_, t->diagnostics, fcDiagAt(TC_, n->source, n->line, n->message, FC_SEV_WARNING, "TN05", TnFileOf(TC_, n->source), 0));
    }
    tnParserNoteCount = k;
}

/* ---- the relation ---- */
static bool TnOpen(const FcST* x) { return x == NULL || stIsDynamic(x) || x->typeParam != NULL || x->kind == STK_Undefined; }
static bool TnSameName(FcTC* t, const char* a, const char* b) { return streq0(a, b) || (a && b && streq0(PlainName(t, a), PlainName(t, b))); }
static bool TnIsOutInterface(FcTC* t, const char* cls) {
    const char* n = cls ? PlainName(t, cls) : NULL;
    return streq0(n, "IEnumerable") || streq0(n, "IEnumerator") || streq0(n, "IReadOnlyList");
}
typedef struct TnFinding { const char* code; const char* why; } TnFinding;
static TnFinding TnNone(void) { TnFinding f; f.code = NULL; f.why = NULL; return f; }
static TnFinding TnFound(const char* code, const char* why) { TnFinding f; f.code = code; f.why = why; return f; }

/* the range of int values a type holds: false when it is no integer */
static bool TnIntRange(FcTC* t, const FcST* x, double* lo, double* hi) {
    int bits;
    if (x->kind == STK_Int) {
        if (x->raw) { *lo = 0; *hi = 255; return true; }
        bits = x->bits ? x->bits : x->wide ? x->wide : t->programIntWidth;
        *lo = -ldexp(1.0, bits - 1); *hi = ldexp(1.0, bits - 1) - 1;
        return true;
    }
    if (x->kind == STK_Word) { *lo = 0; *hi = ldexp(1.0, t->programWordWidth) - 1; return true; }
    if (x->kind == STK_Char) { *lo = 0; *hi = 0x10FFFF; return true; }
    return false;
}
/* the values an expression certainly has, where a literal (or a mask) says so */
static bool TnConstRange(FcExpr* e, double* lo, double* hi) {
    double a, b, c, d;
    if (e == NULL) return false;
    switch (e->kind) {
        case EK_LiteralExpr: {
            const FcValue* v = &((FcLiteralExpr*)e)->value;
            if (v->kind == VK_Int || v->kind == VK_Char) { *lo = *hi = (double)v->i; return true; }
            if (v->kind == VK_Float) { *lo = *hi = v->f; return true; }
            return false;
        }
        case EK_UnaryExpr: {
            FcUnaryExpr* u = (FcUnaryExpr*)e;
            if (u->op == UOP_Negate && TnConstRange(u->operand, &a, &b)) { *lo = -b; *hi = -a; return true; }
            return false;
        }
        case EK_BinaryExpr: {
            FcBinaryExpr* bx = (FcBinaryExpr*)e;
            if (bx->op == BOP_BitAnd) {
                if (TnConstRange(bx->right, &a, &b) && a == b && a >= 0) { *lo = 0; *hi = a; return true; }
                if (TnConstRange(bx->left, &a, &b) && a == b && a >= 0) { *lo = 0; *hi = a; return true; }
                return false;
            }
            if ((bx->op == BOP_BitOr || bx->op == BOP_BitXor) && TnConstRange(bx->left, &a, &b) && TnConstRange(bx->right, &c, &d) && a >= 0 && c >= 0 && !(a == b && c == d)) {
                double m = b > d ? b : d, p = 1;
                while (p <= m) p *= 2;
                *lo = 0; *hi = p - 1;
                return true;
            }
            if (bx->op == BOP_Mod && TnConstRange(bx->right, &a, &b) && a == b && a != 0) { *hi = fabs(a) - 1; *lo = -*hi; return true; }
            if ((bx->op == BOP_Add || bx->op == BOP_Sub || bx->op == BOP_Mul || bx->op == BOP_BitOr) && TnConstRange(bx->left, &a, &b) && TnConstRange(bx->right, &c, &d) && a == b && c == d) {
                *lo = *hi = bx->op == BOP_Add ? a + c : bx->op == BOP_Sub ? a - c : bx->op == BOP_Mul ? a * c : (double)((int64_t)a | (int64_t)c);
                return true;
            }
            return false;
        }
        case EK_TypeCoerceExpr: {   /* (a cast to a width: 'x!byte', 'x!int[8]' - the value fits it) */
            FcTypeCoerceExpr* tc = (FcTypeCoerceExpr*)e;
            if (tc->targetTypeKeyword != TT_KwInt || tc->width <= 0 || tc->width > 64) return false;
            if (tc->isUnsigned) { *lo = 0; *hi = ldexp(1.0, tc->width) - 1; }
            else { *lo = -ldexp(1.0, tc->width - 1); *hi = ldexp(1.0, tc->width - 1) - 1; }
            return true;
        }
        case EK_ConditionalExpr: {
            FcConditionalExpr* ce = (FcConditionalExpr*)e;
            if (TnConstRange(ce->then, &a, &b) && TnConstRange(ce->otherwise, &c, &d)) { *lo = a < c ? a : c; *hi = b > d ? b : d; return true; }
            return false;
        }
        default: return false;
    }
}
static const char* TnNumText(FcTC* t, const FcST* x) {
    if (x->kind == STK_Int && x->raw) return "byte";
    if ((x->kind == STK_Int || x->kind == STK_Float) && x->bits) return TF(t, "%s[%d]", x->kind == STK_Int ? "int" : "float", x->bits);
    if (x->kind == STK_Int && x->wide) return TF(t, "int[%d]", x->wide);
    return fcSKindLower[x->kind];
}
/* a single number into a number (TYPING 4.2, 4.3, 4.5): NULL when the new rule takes it implicitly */
static const char* TnNarrowing(FcTC* t, const FcST* v, const FcST* w, FcExpr* e) {
    double vlo, vhi, wlo, whi, clo, chi;
    bool known = TnConstRange(e, &clo, &chi);
    if (w->kind == STK_Word && v->kind == STK_Int) {
        if (known && clo >= 0 && TnIntRange(t, w, &wlo, &whi) && chi <= whi) return NULL;
        return TF(t, "'%s' into 'word' without a cast: word <-> int only by '!' or '$'", TnNumText(t, v));
    }
    if (v->kind == STK_Word && w->kind == STK_Int) return TF(t, "'word' into '%s' without a cast", TnNumText(t, w));
    if (v->kind == STK_Word && w->kind == STK_Float) return TF(t, "'word' into '%s' without a cast", TnNumText(t, w));
    if (v->kind == STK_Int && w->kind == STK_Char) {
        if (known && clo >= 0 && chi <= 0x10FFFF) return NULL;
        return TF(t, "'%s' into 'char' without a cast", TnNumText(t, v));
    }
    if ((v->kind == STK_Int || v->kind == STK_Char) && w->kind == STK_Int) {
        if (!TnIntRange(t, v, &vlo, &vhi) || !TnIntRange(t, w, &wlo, &whi)) return NULL;
        if (vlo >= wlo && vhi <= whi) return NULL;
        if (known && clo >= wlo && chi <= whi) return NULL;
        return TF(t, "'%s' into '%s' without a cast, the value is not proven to fit ('x!%s' checks, 'x$%s' cuts)", TnNumText(t, v), TnNumText(t, w), TnNumText(t, w), TnNumText(t, w));
    }
    if (v->kind == STK_Float && w->kind == STK_Float && w->bits) {
        int vb = v->bits ? v->bits : t->programFloatWidth;
        if (vb <= w->bits || known) return NULL;
        return TF(t, "'%s' into '%s' without a cast", TnNumText(t, v), TnNumText(t, w));
    }
    return NULL;
}
/* the same type for an invariant place (a type argument, an element of an array); code: what a class that derives is (TN01, TN02) */
static TnFinding TnRelation(FcTC* t, const FcST* v, const FcST* w, bool inside, FcExpr* e);
static TnFinding TnInvariant(FcTC* t, const FcST* a, const FcST* b, const char* code) {
    int i;
    if (TnOpen(a) || TnOpen(b)) return TnNone();
    if (a->kind == STK_Class && b->kind == STK_Class) {
        if (TnSameName(t, a->cls, b->cls)) {
            if (a->args && b->args)
                for (i = 0; i < a->args->count && i < b->args->count; i++) {
                    TnFinding f = TnInvariant(t, (const FcST*)a->args->items[i], (const FcST*)b->args->items[i], "TN01");
                    if (f.code) return f;
                }
            return TnNone();
        }
        if (IsProgramClassOrInterface(t, a->cls) && IsProgramClassOrInterface(t, b->cls) && DerivesFrom(t, a->cls, b->cls))
            return TnFound(code, TF(t, "'%s' is no '%s' here - type arguments and arrays are invariant", S_(t, a), S_(t, b)));
        return TnNone();
    }
    if (a->kind == STK_Array && b->kind == STK_Array) return TnInvariant(t, a->element, b->element, "TN02");
    if (a->kind == STK_Lambda && b->kind == STK_Lambda) {
        TnFinding f = TnRelation(t, a, b, true, NULL);
        if (f.code) return f;
        return TnNone();
    }
    if (stIsValueKind(a) || stIsValueKind(b) || a->kind == STK_String || b->kind == STK_String) {
        if (a->kind != b->kind || a->raw != b->raw || (a->bits && b->bits && a->bits != b->bits))
            return TnFound("TN04", TF(t, "'%s' is no '%s' inside a container - no conversion there", S_(t, a), S_(t, b)));
    }
    return TnNone();
}
/* the elements of two arrays */
static TnFinding TnArrays(FcTC* t, const FcST* v, const FcST* w, FcExpr* e) {
    const FcST* ve = v->element;
    const FcST* we = w->element;
    if (TnOpen(ve) || TnOpen(we)) return TnNone();
    if (e != NULL && e->kind == EK_ArrayLiteralExpr) return TnNone();   /* (a literal takes the type of its target) */
    if (ve->kind == STK_Class && we->kind == STK_Class) return TnInvariant(t, ve, we, "TN02");
    if (ve->kind == STK_Array && we->kind == STK_Array) return TnArrays(t, ve, we, NULL);
    if (stIsValueKind(ve) || stIsValueKind(we) || ve->kind == STK_String || we->kind == STK_String) {
        if (ve->kind != we->kind || ve->raw != we->raw)
            return TnFound("TN04", TF(t, "an array of '%s' goes where an array of '%s' is declared: a conversion inside a container (write 'copy!%s')", S_(t, ve), S_(t, we), S_(t, w)));
        if (v->closedArray && w->closedArray && v->elemBits != w->elemBits)
            return TnFound("TN04", TF(t, "an array of '%s' goes where an array of another width is declared", S_(t, ve)));
    }
    if (ve->kind == STK_Lambda && we->kind == STK_Lambda) return TnRelation(t, ve, we, true, NULL);
    return TnNone();
}
/* v <= w by TYPING section 2; inside: the place is inside a container or a lambda type (no conversion) */
static TnFinding TnRelation(FcTC* t, const FcST* v, const FcST* w, bool inside, FcExpr* e) {
    int i;
    if (v == NULL || w == NULL) return TnNone();
    if (w->kind == STK_String) {
        if (v->kind == STK_Object && !inside) return TnFound("TN07", "a value of type 'class' goes into a 'string' silently (it is checked like 'any': a cast or a test)");
        if (TnOpen(v) || v->kind == STK_String) return TnNone();
        if (inside) return TnFound("TN04", TF(t, "'%s' is no 'string' inside a container or a lambda type - no conversion to text there", S_(t, v)));
        return TnNone();
    }
    if (IsDynamicValue(v) && w->kind == STK_Array && w->element && w->element->kind == STK_Int && w->element->raw && !inside)
        return TnFound("TN07", "a value whose type is not known ('any') goes into a byte buffer without a cast (write 'x!byte[]')");
    if (TnOpen(v) || TnOpen(w)) return TnNone();
    if (w->kind == STK_Object) {
        if (v->kind == STK_String || v->kind == STK_Lambda) return TnFound("TN07", TF(t, "'%s' into 'class' - 'class' takes objects, arrays and buffers only", S_(t, v)));
        return TnNone();
    }
    if (v->kind == STK_Array && w->kind == STK_Array) return TnArrays(t, v, w, e);
    if (v->kind == STK_Array && w->kind == STK_Class && TnIsOutInterface(t, w->cls)) {
        if (!w->args || w->args->count != 1) return TnNone();
        if (e != NULL && e->kind == EK_ArrayLiteralExpr) return TnNone();
        return TnRelation(t, v->element, (const FcST*)w->args->items[0], true, NULL);
    }
    if (v->kind == STK_Class && w->kind == STK_Class) {
        const FcST* view;
        bool out = TnIsOutInterface(t, w->cls);
        if (!TnSameName(t, v->cls, w->cls)) {
            if (!IsProgramClassOrInterface(t, v->cls) || !IsProgramClassOrInterface(t, w->cls)) return TnNone();
            if (!DerivesFrom(t, v->cls, w->cls)) {
                if (inside && DerivesFrom(t, w->cls, v->cls))
                    return TnFound("TN07", TF(t, "'%s' is no '%s' - a downcast inside a container or a lambda type", S_(t, v), S_(t, w)));
                return TnNone();
            }
        }
        if (!w->args) return TnNone();
        view = TnSameName(t, v->cls, w->cls) ? v : AsBase(t, v, w->cls);
        if (view == NULL || view->args == NULL) return TnNone();
        for (i = 0; i < view->args->count && i < w->args->count; i++) {
            const FcST* a = (const FcST*)view->args->items[i];
            const FcST* b = (const FcST*)w->args->items[i];
            TnFinding f;
            if (TnOpen(a) || TnOpen(b)) continue;
            f = out ? TnRelation(t, a, b, true, NULL) : TnInvariant(t, a, b, "TN01");
            if (f.code) {
                if (streq0(f.code, "TN01") && !out)
                    f.why = TF(t, "its type argument '%s' is no '%s' - the type arguments of '%s' are invariant (a reader takes an IEnumerable or IReadOnlyList)",
                        S_(t, a), S_(t, b), PlainName(t, w->cls));
                return f;
            }
        }
        return TnNone();
    }
    if (v->kind == STK_Lambda && w->kind == STK_Lambda) {
        if (v->params && w->params && v->params->count == w->params->count)
            for (i = 0; i < v->params->count; i++) {
                const FcST* vp = (const FcST*)v->params->items[i];
                const FcST* wp = (const FcST*)w->params->items[i];
                TnFinding f = i < 32 && ((v->refs >> i) & 1u) ? TnNone() : TnRelation(t, wp, vp, true, NULL);
                if (f.code) return TnFound("TN06", TF(t, "parameter %d is '%s', the target's '%s' - a lambda takes at least what its target is called with", i + 1, S_(t, vp), S_(t, wp)));
            }
        if (v->ret && w->ret && w->ret->kind != STK_Undefined) {
            TnFinding f = TnRelation(t, v->ret, w->ret, true, NULL);
            if (f.code) return TnFound("TN06", TF(t, "the lambda gives '%s', the target '%s' - a lambda gives at most what its target gives", S_(t, v->ret), S_(t, w->ret)));
        }
        return TnNone();
    }
    if (inside) {
        if ((stIsValueKind(v) || stIsValueKind(w)) && (v->kind != w->kind || v->raw != w->raw || (v->bits && w->bits && v->bits != w->bits)))
            return TnFound("TN04", TF(t, "'%s' is no '%s' inside a container or a lambda type - no conversion there", S_(t, v), S_(t, w)));
        return TnNone();
    }
    if (stIsValueKind(v) && stIsValueKind(w)) {
        const char* why = TnNarrowing(t, v, w, e);
        if (why) return TnFound("TN03", why);
    }
    return TnNone();
}

/* the hook of CheckAssignableAt (and of the argument check of an extension method): a value the checker of today took */
static void TnAssign(FcTC* t, const FcST* value, const FcST* target, int line, const char* what, FcExpr* valueExpr) {
    TnFinding f;
    if (!TnOn()) return;
    f = TnRelation(t, value, target, false, valueExpr);
    if (f.code) TnReport(t, f.code, TF(t, "a value of type '%s' into %s of type '%s': %s", S_(t, value), what, S_(t, target), f.why), line);
}
/* a lambda literal with a declared parameter, called with the type of its context (the parameter type of the target) */
static void TnLambdaParameter(FcTC* t, const FcST* context, const FcST* declared, const char* what, int line) {
    TnFinding f;
    if (!TnOn() || context == NULL || declared == NULL) return;
    f = TnRelation(t, context, declared, true, NULL);
    if (f.code) TnReport(t, "TN06", TF(t, "%s is '%s', but it is called with '%s' - a lambda (a method used as one) takes at least what it is called with", what, S_(t, declared), S_(t, context)), line);
}
/* the result of a method used as a value (a method reference) against the result of its lambda type */
static void TnMethodRefResult(FcTC* t, const FcST* result, const FcST* expected, const char* text, int line) {
    TnFinding f;
    if (!TnOn() || result == NULL || expected == NULL || expected->kind == STK_Undefined) return;
    f = TnRelation(t, result, expected, true, NULL);
    if (f.code) TnReport(t, "TN06", TF(t, "'%s' gives '%s', its lambda type '%s' - a method used as a lambda gives at most what the lambda type gives", text, S_(t, result), S_(t, expected)), line);
}
/* an element of an array of a width (`int[8] a[]`, `float[32] f[]`): the element type alone does not carry the width */
static void TnElementStore(FcTC* t, const FcST* array, const FcST* value, FcExpr* valueExpr, int line) {
    const char* why;
    FcST* w;
    if (!TnOn() || array == NULL || array->kind != STK_Array || !array->closedArray || array->elemBits == 0 || array->element == NULL) return;
    if (!(array->element->kind == STK_Int || array->element->kind == STK_Float) || array->element->bits) return;
    if (TnOpen(value) || !stIsValueKind(value)) return;
    w = stCopy(TC_, array->element);
    w->bits = array->elemBits;
    if ((why = TnNarrowing(t, value, w, valueExpr)) != NULL)
        TnReport(t, "TN03", TF(t, "a value of type '%s' into an element of '%s[%d][]': %s", S_(t, value), w->kind == STK_Int ? "int" : "float", array->elemBits, why), line);
}
