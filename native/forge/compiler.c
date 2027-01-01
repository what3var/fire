/* native/forge/compiler.c - the bytecode compiler, part 1: the compiler object, the declared types, fcCompile,
 * the classes, the prologues of functions, the methods and constructors, the statements. Part 2 (compiler2.c): the expressions, the calls and the
 * anchor rule; compilertrees.c: expression trees.
 *
 * A FcComp exists per function body (every method, constructor, lambda and default value has its own); they share the
 * FcCompShared of the program (the references of the resolver, the natives, the errors, the RefParamTable, the enums, what the type checker left).
 * An error without a line is FC_ERR_NOTSUPPORTED on the context (CompileExpr
 * gives it the line of the expression), one with message and line FC_ERR_COMPILE; CompileStmt and the members of a class collect them. */

/* (one translation unit with the resolver and the type checker: the names they share get a prefix here) */
#define ResolveTypeRef cpResolveTypeRef
#define TypeText cpTypeText
#define AccessText cpAccessText
#define NoteReceiverTypeArgs cpNoteReceiverTypeArgs
#define TypeArgText cpTypeArgText
#define DeclaredTypeOf cpDeclaredTypeOf

/* ---- the errors ---- */
typedef struct FcCompError { const char* message; int line; int source; } FcCompError;

/* ---- RefParamTable ---- */
typedef struct FcRefParams {
    FcDict* methods;        /* "name\x01argc" -> bool* (FcBoolMask) */
    FcDict* constructors;   /* "class\x01argc" -> FcBoolMask* */
    FcDict* namedRefs;      /* "m|c \x01 name \x01 argc \x01 parameter": some method (constructor) declares this parameter `ref` - named arguments */
    FcDict* methodNames;
    FcDict* lambdaFieldNames;
    FcDict* fieldWidths;    /* name -> int */
    FcDict* fieldUnits;     /* name -> fc8 or NULL (present) */
    FcDict* typeParamNames;
    FcDict* interfaceNames;
    FcDict* enumNames;
    FcDict* classDecls;     /* name -> ClassDecl* */
} FcRefParams;
typedef struct FcBoolMask { int count; bool* items; bool overloaded; /* a class has two of them that differ (fcRpNoteOverloads): the types of the variables decide too */ bool unknown; /* the callee is not known when compiling: it compares the types itself (requireRefOf) */ } FcBoolMask;

typedef struct FcCompShared {
    FcCtx* c;
    FcResolveResult* rr;
    FcDict* refs;
    FcNatives* natives;
    FcList* errors;            /* FcCompError* */
    FcRefParams* refParams;
    FcDict* enumTypes;         /* name -> FcEnumType* (Compiler._enumTypes, shared by all compilers of a program) */
    FcDict* knownClassNames;   /* NULL until CompileClasses has them */
    bool classMeta;
    int globalSlotCount;
    bool hasMemberSource;      /* s_memberSource */
    int memberSource;
    FcDict* rawTreeLambdas;
    FcDict* rawTreeValues;
    FcDict* bitsOf;            /* the width the type checker found: Expr* -> int + 1 */
    bool noOverloadHints;
    bool anchorAtRunTime;
} FcCompShared;

typedef struct FcLoopCtx { int scopeDepthAtLoopBodyStart; int residents; /* what a `foreach` keeps on the stack during its body: the enumerator, or the collection, the count and the index */ FcList* breakPatches; FcList* continuePatches; } FcLoopCtx;
typedef enum { TRY_Try, TRY_Catch } FcTryPhase;
typedef struct FcTryCtx {
    FcTryStmt* stmt;
    FcTryPhase phase;
    int outerDepth, loopCount, residentsAtStart;
    FcList* finallyJumpPatches;
    FcList* stubKeys;          /* (isBreak, levels) sorted: SortedDictionary<(bool, int), List<int>> */
    FcList* stubPatches;       /* FcList* of int, parallel to stubKeys */
} FcTryCtx;

/* a store into a width checks the value (`b = x`); that of `+=`, `-=`, `*=`, `/=`, `^=`, `++`, `--` checks a whole number and rounds a float (beyond its range it is
 * infinity, as in every float operation); that of the bit operators (`|=`, `<<=`) and of `x$++` cuts */
enum { CS_Check, CS_Cut, CS_Sum };
typedef struct FcComp {
    FcCompShared* sh;
    FcCtx* c;
    FcChunk* chunk;
    int currentScopeDepth;
    bool isTopLevelCode;
    FcList* loopStack;         /* FcLoopCtx*, the top last */
    FcList* tryStack;          /* FcTryCtx* */
    FcList* residents;         /* int */
    FcRtClass* enclosingClass;
    int topLevelSourceIndex;
    FcList* methodTypeParams;  /* TypeParam*, NULL */
    FcList* lambdaTypeRefs;    /* fc8, NULL outside a lambda */
    const char* returnUnit;
    int returnKind;
    const FcTypeRef* returnType;  /* (ReturnValue) */
    const FcTypeRef* declaredReturn;   /* the type of the result of a method as it is written, NULL: none (ReturnValue) */
    const char* returnSpec;
    const char* returnWhat;
    FcTypeRef* returnArray;
    int returnArrayRank;
    int accessor;
    const FcMethodDecl* rawAdd;   /* the method with `[RawAdd]` whose body (or whose specialization) CompileMethodProto compiles next, NULL: none */
    int wideLiteral;
    const FcTypeRef* throwPlace;  /* a `throw` as a branch of an expression: the type of the whole */
    bool baseArgs;                /* the arguments of `base(...)` are compiled (CompileArgs) */
    struct SkipCtx* skip;         /* the statement that is compiled, as a `resume` leaves it (SkipBegin), NULL: none */
    FcDict* setterClaims;
    bool tooLong;        /* E_tooLong has said so */
    uint8_t cutStores;   /* CS_...: how the store that is compiled treats a width (TYPING 4.2.1) */
} FcComp;

#define CC_ (cm->c)
#define CH_ (cm->chunk)

static _Noreturn void fcCompNotSupported(FcComp* cm, const char* fmt, ...) {
    char buf[2048];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    fcThrow(cm->c, FC_ERR_NOTSUPPORTED, 0, 0, NULL, fcStr(cm->c, buf));
}
static _Noreturn void fcCompError(FcComp* cm, int line, const char* message) { fcThrow(cm->c, FC_ERR_COMPILE, line, 0, NULL, message); }
static void fcCompAddError(FcComp* cm, const char* message, int line, int source) {
    FcCompError* e = (FcCompError*)fcAlloc(CC_, sizeof *e);
    e->message = message; e->line = line; e->source = source;
    fcListAdd(CC_, cm->sh->errors, e);
}
/* the error that a catch of CompileStmt or of a member collects: a CompilerException as it is, any other with the line */
static void fcCompCollect(FcComp* cm, int line, int source) {
    const FcError* e = &cm->c->err;
    if (e->kind == FC_ERR_COMPILE) fcCompAddError(cm, e->message, e->line, source);
    else fcCompAddError(cm, e->message, line, source);
}
static bool fcCompCatchable(FcCtx* c) { return c->err.kind == FC_ERR_COMPILE || c->err.kind == FC_ERR_NOTSUPPORTED; }

/* ---- emitting (into the chunk of the function) ---- */
static void E_op(FcComp* cm, FcOp op) {
    fcChunkOp(CC_, CH_, op);
}
static void E_u8(FcComp* cm, int b) { fcChunkByte(CC_, CH_, b); }
/* the flags of ConvertWidth: 16 (checked, TYPING 4.2.1) needs the feature level CheckedWidths - an older VM would cut where it must throw */
static void E_widthFlags(FcComp* cm, int flags) { if (flags & 16) fcChunkUseFeature(CH_, FC_LEVEL_CheckedWidths); E_u8(cm, flags); }
/* the operation as `x += y`, `x++` compute it: what does not fit throws (feature level Overflows) */
static void E_checked(FcComp* cm, FcOp op) { E_op(cm, OP_ArithChecked); E_u8(cm, (int)op); }
static void E_tooLong(FcComp* cm);
/* (an operand has 16 bits: what does not fit is an error, never another constant or another address) */
static void E_u16(FcComp* cm, int v) { if (v > 0xFFFF) E_tooLong(cm); fcChunkU16(CC_, CH_, v); }
static int E_here(FcComp* cm) { return fcChunkHere(CH_); }
static void E_patch(FcComp* cm, int at, int v) { if (v > 0xFFFF) E_tooLong(cm); fcChunkPatchU16(CH_, at, v); }
static int E_const(FcComp* cm, FcConst* v) { return fcChunkAddConstant(CC_, CH_, v); }
static int E_str(FcComp* cm, const char* s) { return fcChunkAddConstant(CC_, CH_, fcMakeString(CC_, s)); }

static FcComp* fcCompNew(FcCompShared* sh, FcRtClass* enclosingClass) {
    FcComp* cm = (FcComp*)fcAlloc(sh->c, sizeof *cm);
    cm->sh = sh;
    cm->c = sh->c;
    cm->chunk = fcChunkNew(sh->c);
    cm->loopStack = fcListNew(sh->c);
    cm->tryStack = fcListNew(sh->c);
    cm->residents = fcListNew(sh->c);
    cm->enclosingClass = enclosingClass;
    cm->returnWhat = "";
    return cm;
}
/* `new Compiler(_refs, _natives, rc, ...) { _enumTypes = _enumTypes, _topLevelSourceIndex = _topLevelSourceIndex }` */
static FcComp* fcCompInner(FcComp* outer, FcRtClass* rc) {
    FcComp* inner = fcCompNew(outer->sh, rc);
    inner->topLevelSourceIndex = outer->topLevelSourceIndex;
    return inner;
}

static FcEnumType* EnumTypeNamed(FcComp* cm, const char* name) {
    void* t;
    if (fcDictTry(cm->sh->enumTypes, name, &t)) return (FcEnumType*)t;
    FC_DICT_EACH(cm->sh->enumTypes, e) {
        FcEnumType* et = (FcEnumType*)e->value;
        size_t n = strlen(et->name), m = strlen(name);
        if (streq0(et->name, name) || (n > m && et->name[n - m - 1] == '.' && strcmp(et->name + n - m, name) == 0)) return et;
    }
    return NULL;
}

/* CurrentSourceIndex */
static int CurrentSourceIndex(FcComp* cm) {
    if (cm->sh->hasMemberSource) return cm->sh->memberSource;
    if (cm->enclosingClass && cm->enclosingClass->decl) return cm->enclosingClass->decl->h.source;
    return cm->topLevelSourceIndex;
}

/* once per function: the line where it became too long */
static void E_tooLong(FcComp* cm) {
    if (cm->tooLong) return;
    cm->tooLong = true;
    fcCompAddError(cm, cm->isTopLevelCode ? "The code of the script outside of its classes is too long: a jump reaches at most 65535 bytes of its bytecode, and it can have at most 65536 constants (numbers, texts, names). Move parts of it into methods."
        : "This function is too long: a jump reaches at most 65535 bytes of its bytecode, and it can have at most 65536 constants (numbers, texts, names). Split it into several functions.",
        CH_->lineCount > 0 ? CH_->lines[CH_->lineCount - 1].line : 0, CurrentSourceIndex(cm));
}

/* ---- break/continue ---- */
static void EmitEnterScope(FcComp* cm) { E_op(cm, OP_EnterScope); cm->currentScopeDepth++; }
static void EmitExitScope(FcComp* cm) { E_op(cm, OP_ExitScope); cm->currentScopeDepth--; }

static FcLoopCtx* fcLoopNew(FcComp* cm, int residents) {
    FcLoopCtx* l = (FcLoopCtx*)fcAlloc(CC_, sizeof *l);
    l->scopeDepthAtLoopBodyStart = cm->currentScopeDepth;
    l->residents = residents;
    l->breakPatches = fcListNew(CC_);
    l->continuePatches = fcListNew(CC_);
    return l;
}
#define LOOP_AT(cm, k) ((FcLoopCtx*)(cm)->loopStack->items[(cm)->loopStack->count - 1 - (k)])   /* k = 0: the innermost */

/* TryCompileContext.StubPatches[(isBreak, levels)]: the list (sorted by the key: false before true, then the levels) */
static FcList* fcStubPatches(FcComp* cm, FcTryCtx* t, bool isBreak, int levels) {
    int i, key = (isBreak ? 1 << 20 : 0) + levels, at;
    FcList* l;
    for (i = 0; i < t->stubKeys->count; i++) if (FC_VALI(t->stubKeys->items[i]) == key) return (FcList*)t->stubPatches->items[i];
    for (at = 0; at < t->stubKeys->count && FC_VALI(t->stubKeys->items[at]) < key; at++) {}
    l = fcListNew(CC_);
    fcListInsert(CC_, t->stubKeys, at, FC_IVAL(key));
    fcListInsert(CC_, t->stubPatches, at, l);
    return l;
}

static void CompileBreakOrContinue(FcComp* cm, bool isBreak, int levels) {
    FcLoopCtx* target = LOOP_AT(cm, levels - 1);
    int targetLoopCount = cm->loopStack->count - levels + 1;
    int depth = cm->currentScopeDepth;
    int k, i;
    for (k = cm->tryStack->count - 1; k >= 0 && ((FcTryCtx*)cm->tryStack->items[k])->loopCount >= targetLoopCount; k--) {
        FcTryCtx* t = (FcTryCtx*)cm->tryStack->items[k];
        int innerTarget = t->phase == TRY_Catch ? t->outerDepth + 1 : t->outerDepth;
        for (; depth > innerTarget; depth--) E_op(cm, OP_ExitScope);
        if (t->phase == TRY_Try) E_op(cm, OP_UnregisterHandler);
        else {
            E_op(cm, OP_LoadLocal); E_u16(cm, 0); E_u16(cm, 0);
            E_op(cm, OP_ClearPendingResume);
            E_op(cm, OP_ExitScope);
            depth--;
            if (t->stmt->finallyBlock) E_op(cm, OP_UnregisterHandler);
        }
        if (t->stmt->finallyBlock) {
            int inside = cm->loopStack->count - t->loopCount;
            FcList* patches;
            for (i = 0; i < inside && i < levels; i++) for (k = 0; k < LOOP_AT(cm, i)->residents; k++) E_op(cm, OP_Pop);
            E_op(cm, OP_PushJump);
            patches = fcStubPatches(cm, t, isBreak, levels - inside);
            fcListAdd(CC_, patches, FC_IVAL(E_here(cm)));
            E_u16(cm, 0);
            E_op(cm, OP_Jump);
            fcListAdd(CC_, t->finallyJumpPatches, FC_IVAL(E_here(cm)));
            E_u16(cm, 0);
            return;
        }
    }
    for (; depth > target->scopeDepthAtLoopBodyStart; depth--) E_op(cm, OP_ExitScope);
    for (i = 0; i < levels - 1; i++) for (k = 0; k < LOOP_AT(cm, i)->residents; k++) E_op(cm, OP_Pop);
    E_op(cm, OP_Jump);
    fcListAdd(CC_, isBreak ? target->breakPatches : target->continuePatches, FC_IVAL(E_here(cm)));
    E_u16(cm, 0);
}

/* ---- RefParamTable ---- */
static const char* fcRpKey(FcCtx* c, const char* name, int argc) { return fcFmt(c, "%s\x01%d", name, argc); }
static void fcRpRegister(FcCtx* c, FcDict* map, FcDict* named, const char* kind, const char* key, FcList* parms) {
    int required = 0, argc, i;
    while (required < parms->count && ((FcLambdaParam*)parms->items[required])->defaultValue == NULL) required++;
    for (argc = required; argc <= parms->count; argc++) {
        const char* k = fcRpKey(c, key, argc);
        FcBoolMask* existing = (FcBoolMask*)fcDictGet(map, k);
        for (i = 0; i < parms->count; i++) if (((FcLambdaParam*)parms->items[i])->byRef) fcSetAdd(named, fcFmt(c, "%s\x01%s\x01%s", kind, k, ((FcLambdaParam*)parms->items[i])->name));
        if (existing) { for (i = 0; i < argc; i++) existing->items[i] = existing->items[i] || ((FcLambdaParam*)parms->items[i])->byRef; }
        else {
            FcBoolMask* m = (FcBoolMask*)fcAlloc(c, sizeof *m);
            m->count = argc;
            m->items = (bool*)fcAlloc(c, sizeof(bool) * (size_t)(argc + 1));
            for (i = 0; i < argc; i++) m->items[i] = ((FcLambdaParam*)parms->items[i])->byRef;
            fcDictPut(map, k, m);
        }
    }
}
/* Two methods (constructors) a call with as many arguments may choose between: other types, `ref` on one side only, another number of parameters */
static bool fcRpDiffer(FcCtx* c, FcList* a, FcList* b) {
    int i;
    if (a->count != b->count) return true;
    for (i = 0; i < a->count; i++) {
        const FcLambdaParam* x = (const FcLambdaParam*)a->items[i];
        const FcLambdaParam* y = (const FcLambdaParam*)b->items[i];
        if (x->byRef != y->byRef || (x->type == NULL) != (y->type == NULL) || x->arrayRanks->count != y->arrayRanks->count) return true;
        if (x->type != NULL && !streq0(fcTrString(c, x->type), fcTrString(c, y->type))) return true;
    }
    return false;
}
static void fcRpNotePair(FcCtx* c, FcDict* map, const char* key, FcList* a, FcList* b) {
    int argc, n = a->count > b->count ? a->count : b->count;
    if (!fcRpDiffer(c, a, b)) return;
    for (argc = 1; argc <= n; argc++) {
        FcBoolMask* m = (FcBoolMask*)fcDictGet(map, fcRpKey(c, key, argc));
        if (m) m->overloaded = true;
    }
}
static bool fcRpHasRef(const FcList* parms) { int i; for (i = 0; i < parms->count; i++) if (((const FcLambdaParam*)parms->items[i])->byRef) return true; return false; }
/* FcBoolMask.overloaded: the pairs of methods with a `ref` parameter in one class or a class and one it derives from (a base class by its simple name: a
 * pair too many costs a byte in the call, no more) */
static void fcRpNoteOverloads(FcCtx* c, FcRefParams* t, FcDict* classes) {
    FcDict* names = fcDictNew(c, FC_KEY_STR);
    int i, k, d;
    FC_DICT_EACH(classes, e) {
        FcClassDecl* cls = (FcClassDecl*)e->value;
        for (i = 0; i < cls->members->count; i++) {
            FcStmt* m = (FcStmt*)cls->members->items[i];
            if (m->kind == SK_MethodDecl && fcRpHasRef(((FcMethodDecl*)m)->params)) fcSetAdd(names, ((FcMethodDecl*)m)->name);
            if (m->kind == SK_ConstructorDecl && fcRpHasRef(((FcConstructorDecl*)m)->params))
                for (k = 0; k < cls->members->count; k++) {
                    FcStmt* o = (FcStmt*)cls->members->items[k];
                    if (o != m && o->kind == SK_ConstructorDecl) fcRpNotePair(c, t->constructors, cls->name, ((FcConstructorDecl*)m)->params, ((FcConstructorDecl*)o)->params);
                }
        }
    }
    if (fcDictCount(names) == 0) return;
    FC_DICT_EACH(classes, e) {
        FcClassDecl* cls = (FcClassDecl*)e->value;
        for (i = 0; i < cls->members->count; i++) {
            FcMethodDecl* m = (FcMethodDecl*)cls->members->items[i];
            FcClassDecl* up = cls;
            if (m->h.kind != SK_MethodDecl || !fcDictHas(names, m->name)) continue;
            for (d = 0; d < 32 && up != NULL; d++) {
                FcClassDecl* next = NULL;
                for (k = 0; k < up->members->count; k++) {
                    FcMethodDecl* o = (FcMethodDecl*)up->members->items[k];
                    if (o != m && o->h.kind == SK_MethodDecl && streq0(o->name, m->name) && (fcRpHasRef(m->params) || fcRpHasRef(o->params))) fcRpNotePair(c, t->methods, m->name, m->params, o->params);
                }
                for (k = 0; next == NULL && up->baseRefs != NULL && k < up->baseRefs->count; k++) {
                    const char* base = ((FcTypeRef*)up->baseRefs->items[k])->baseName;
                    const char* plain = strrchr(base, '.') ? strrchr(base, '.') + 1 : base;
                    FC_DICT_EACH(classes, b) {
                        FcClassDecl* cd = (FcClassDecl*)b->value;
                        const char* own = strrchr(cd->name, '.') ? strrchr(cd->name, '.') + 1 : cd->name;
                        if (cd != up && streq0(own, plain)) { next = cd; break; }
                    }
                }
                up = next;
            }
        }
    }
}
static FcRefParams* fcRefParamsBuild(FcCtx* c, FcDict* classes) {
    FcRefParams* t = (FcRefParams*)fcAlloc(c, sizeof *t);
    int i, k;
    t->methods = fcDictNew(c, FC_KEY_STR); t->constructors = fcDictNew(c, FC_KEY_STR); t->methodNames = fcDictNew(c, FC_KEY_STR);
    t->lambdaFieldNames = fcDictNew(c, FC_KEY_STR); t->fieldWidths = fcDictNew(c, FC_KEY_STR); t->fieldUnits = fcDictNew(c, FC_KEY_STR);
    t->typeParamNames = fcDictNew(c, FC_KEY_STR); t->interfaceNames = fcDictNew(c, FC_KEY_STR); t->enumNames = fcDictNew(c, FC_KEY_STR);
    t->classDecls = fcDictNew(c, FC_KEY_STR); t->namedRefs = fcDictNew(c, FC_KEY_STR);
    FC_DICT_EACH(classes, e) {
        FcClassDecl* cls = (FcClassDecl*)e->value;
        fcDictPut(t->classDecls, cls->name, cls);
        if (cls->typeParams) for (i = 0; i < cls->typeParams->count; i++) fcSetAdd(t->typeParamNames, ((FcTypeParam*)cls->typeParams->items[i])->name);
        for (i = 0; i < cls->members->count; i++) {
            FcStmt* m = (FcStmt*)cls->members->items[i];
            if (m->kind == SK_MethodDecl && ((FcMethodDecl*)m)->typeParams)
                for (k = 0; k < ((FcMethodDecl*)m)->typeParams->count; k++) fcSetAdd(t->typeParamNames, ((FcTypeParam*)((FcMethodDecl*)m)->typeParams->items[k])->name);
        }
    }
    FC_DICT_EACH(classes, e) {
        FcClassDecl* cls = (FcClassDecl*)e->value;
        for (i = 0; i < cls->members->count; i++) {
            FcStmt* member = (FcStmt*)cls->members->items[i];
            if (member->kind == SK_FieldDecl) {
                FcFieldDecl* wd = (FcFieldDecl*)member;
                int code = wd->arrayRanks->count == 0 ? (wd->type ? fcTrWidthCode(wd->type) : 0) : (wd->type ? fcTrArrayWidthCode(c, wd->type, wd->arrayRanks->count) : 0);
                const char* demand = wd->type ? (wd->arrayRanks->count == 0 ? fcUnitDemandOf(c, wd->type) : fcArrayUnitDemandOf(c, wd->type)) : NULL;
                void* known;
                if ((code & 0x10000) != 0 && fcDictTry(t->fieldUnits, wd->name, &known) && !streq0((const char*)known, demand)) code = -1;
                if ((code & 0x10000) != 0) fcDictPut(t->fieldUnits, wd->name, (void*)demand);
                else if (code != 0) {   /* (a number; NULL: not the same everywhere) */
                    if (demand == NULL) demand = "";
                    fcDictPut(t->fieldUnits, wd->name, (void*)(fcDictTry(t->fieldUnits, wd->name, &known) && !streq0((const char*)known, demand) ? NULL : demand));
                }
                if (fcDictTry(t->fieldWidths, wd->name, &known) && FC_VALI(known) != code) fcDictPut(t->fieldWidths, wd->name, FC_IVAL(-1));
                else fcDictPut(t->fieldWidths, wd->name, FC_IVAL(code));
            }
            if (member->kind == SK_MethodDecl) {
                FcMethodDecl* md = (FcMethodDecl*)member;
                fcRpRegister(c, t->methods, t->namedRefs, "m", md->name, md->params);
                fcSetAdd(t->methodNames, md->name);
            } else if (member->kind == SK_FieldDecl) {
                FcFieldDecl* fd = (FcFieldDecl*)member;
                if (fd->arrayRanks->count == 0 && (fd->type == NULL || fd->type->lambdaSignature != NULL || streq0(fd->type->baseName, "lambda") || streq0(fd->type->baseName, "any")))
                    fcSetAdd(t->lambdaFieldNames, fd->name);
            } else if (member->kind == SK_PropertyDecl) {
                FcPropertyDecl* pd = (FcPropertyDecl*)member;
                if (pd->type == NULL || pd->type->lambdaSignature != NULL || streq0(pd->type->baseName, "lambda") || streq0(pd->type->baseName, "any"))
                    fcSetAdd(t->lambdaFieldNames, pd->name);
            } else if (member->kind == SK_ConstructorDecl) fcRpRegister(c, t->constructors, t->namedRefs, "c", cls->name, ((FcConstructorDecl*)member)->params);
        }
    }
    /* (a property of the name of a field with a width, but of another type: `h.f = 300` may go to either - the store itself checks the field) */
    FC_DICT_EACH(classes, e) {
        FcClassDecl* cls = (FcClassDecl*)e->value;
        for (i = 0; i < cls->members->count; i++) {
            FcPropertyDecl* pd = (FcPropertyDecl*)cls->members->items[i];
            FcTypeRef type;
            void* known;
            int code = 0;
            if (pd->h.kind != SK_PropertyDecl || !fcDictTry(t->fieldWidths, pd->name, &known) || FC_VALI(known) <= 0) continue;
            if (pd->type != NULL) {
                type = *pd->type;
                type.arrayRank = 0;
                code = pd->type->arrayRank == 0 ? fcTrWidthCode(&type) : fcTrArrayWidthCode(c, &type, pd->type->arrayRank);
                if ((code & 0x10000) != 0 && !streq0((const char*)fcDictGet(t->fieldUnits, pd->name), fcArrayUnitDemandOf(c, &type))) code = 0;
            }
            if (FC_VALI(known) != code) fcDictPut(t->fieldWidths, pd->name, FC_IVAL(-1));
        }
    }
    fcRpNoteOverloads(c, t, classes);
    return t;
}
static FcBoolMask* fcRpAnyTrue(FcBoolMask* m) { int i; if (!m) return NULL; for (i = 0; i < m->count; i++) if (m->items[i]) return m; return NULL; }
static FcBoolMask* fcRpForMethod(FcComp* cm, const char* name, int argc) { return fcRpAnyTrue((FcBoolMask*)fcDictGet(cm->sh->refParams->methods, fcRpKey(CC_, name, argc))); }
static FcBoolMask* fcRpForConstructor(FcComp* cm, const char* cls, int argc) { return fcRpAnyTrue((FcBoolMask*)fcDictGet(cm->sh->refParams->constructors, fcRpKey(CC_, cls, argc))); }
static int fcRpFieldWidth(FcComp* cm, const char* name) { void* v; return fcDictTry(cm->sh->refParams->fieldWidths, name, &v) && FC_VALI(v) > 0 ? FC_VALI(v) : 0; }
static const char* fcRpFieldUnit(FcComp* cm, const char* name) { return (const char*)fcDictGet(cm->sh->refParams->fieldUnits, name); }
static bool fcRpIsLambdaField(FcComp* cm, const char* name) { return fcDictHas(cm->sh->refParams->lambdaFieldNames, name) && !fcDictHas(cm->sh->refParams->methodNames, name); }
/* fcRpIsStaticLambdaField: `Cls.name(args)` with a static field or property `name` of the class that can hold a lambda (`lambda`, a lambda type, `any`,
 * untyped) and no method `name` in it - the lambda in it is called (SPEC 4.2, as `obj.name(args)`) */
static bool fcRpIsStaticLambdaField(FcComp* cm, const char* className, const char* name) {
    FcClassDecl* cls = className ? (FcClassDecl*)fcDictGet(cm->sh->refParams->classDecls, className) : NULL;
    bool field = false;
    int i;
    if (cls == NULL) return false;
    for (i = 0; i < cls->members->count; i++) {
        FcStmt* m = (FcStmt*)cls->members->items[i];
        if (m->kind == SK_MethodDecl && streq0(((FcMethodDecl*)m)->name, name)) return false;
        if (m->kind == SK_FieldDecl && ((FcFieldDecl*)m)->isStatic && streq0(((FcFieldDecl*)m)->name, name)) {
            FcFieldDecl* fd = (FcFieldDecl*)m;
            field = fd->arrayRanks->count == 0 && (fd->type == NULL || fd->type->lambdaSignature != NULL || streq0(fd->type->baseName, "lambda") || streq0(fd->type->baseName, "any"));
        }
        if (m->kind == SK_PropertyDecl && ((FcPropertyDecl*)m)->isStatic && streq0(((FcPropertyDecl*)m)->name, name)) {
            FcPropertyDecl* pd = (FcPropertyDecl*)m;
            field = pd->type == NULL || pd->type->lambdaSignature != NULL || streq0(pd->type->baseName, "lambda") || streq0(pd->type->baseName, "any");
        }
    }
    return field;
}
static bool fcRpIsTypeParam(FcComp* cm, const char* name) { return fcDictHas(cm->sh->refParams->typeParamNames, name); }

/* Reflection: the program imports `reflection` */
static bool Reflection(FcComp* cm) { return fcDictHas(cm->sh->natives->index, "__refl_members"); }

/* ---- the declared types ---- */
static FcTypeRef* fcTrNew(FcCtx* c, const char* name) {
    FcTypeRef* t = (FcTypeRef*)fcAlloc(c, sizeof *t);
    t->baseName = name;
    t->bitWidth = FC_NULL_INT;
    return t;
}
static FcTypeRef* fcTrCopy(FcCtx* c, const FcTypeRef* t) { FcTypeRef* r = (FcTypeRef*)fcAlloc(c, sizeof *r); *r = *t; return r; }

static bool fcKnownClassOrInterface(void* self, const char* n) {
    FcComp* cm = (FcComp*)self;
    return fcDictHas(cm->sh->knownClassNames, n) || fcDictHas(cm->sh->refParams->interfaceNames, n);
}
static bool fcKnownClass(void* self, const char* n) { return fcDictHas(((FcComp*)self)->sh->knownClassNames, n); }
static bool fcKnownInterface(void* self, const char* n) { return fcDictHas(((FcComp*)self)->sh->refParams->interfaceNames, n); }
static FcKnown fcKnownOf(FcComp* cm, bool (*fn)(void*, const char*)) { FcKnown k; k.fn = fn; k.self = cm; return k; }

/* A type name resolved where it stands (the own namespace, the name as written, the #usings: TypeRef.ResolveBaseName) over the classes, the
 * interfaces and the enums at once - a relative name (`Side`, `IB` in `namespace Geo`) means the type its full name means, whatever kind it is */
static bool fcKnownEnumExact(void* self, const char* n) { return fcDictHas(((FcComp*)self)->sh->enumTypes, n); }
static bool fcKnownAnyType(void* self, const char* n) { return fcKnownEnumExact(self, n) || (((FcComp*)self)->sh->knownClassNames != NULL && fcKnownClassOrInterface(self, n)); }
static const char* ResolveAnyTypeName(FcComp* cm, const FcTypeRef* tr) {
    FcKnown known = fcKnownOf(cm, fcKnownAnyType);
    return tr->typeArgs && tr->typeArgs->count > 0 ? fcResolveNewTarget(CC_, tr, tr->typeArgs->count, known) : fcTrResolveBaseName(CC_, tr, known);
}
static int fcTypeParamIndex(FcList* tps, const char* name);
/* EnumOfTypeRef: the enum a declared type names (`Side`, `Geo.Side`, `global.Geo.Side`), NULL for every other type. A type parameter in scope - of the method
 * or of `owner`, the class the declaration stands in - hides an enum of its name (SPEC 5.8): `T items[]` of `List<T>` next to an `enum T` */
static FcEnumType* EnumOfTypeRefIn(FcComp* cm, const FcTypeRef* tr, const FcRtClass* owner) {
    FcEnumType* found;
    if (tr == NULL || tr->pointerDepth != 0 || tr->arrayRank != 0 || tr->lambdaSignature != NULL || (tr->typeArgs && tr->typeArgs->count > 0) || fcTrIsInferred(tr)) return NULL;
    found = (FcEnumType*)fcDictGet(cm->sh->enumTypes, ResolveAnyTypeName(cm, tr));
    if (found != NULL && (fcTypeParamIndex(cm->methodTypeParams, tr->baseName) >= 0 || (owner && owner->decl && fcTypeParamIndex(owner->decl->typeParams, tr->baseName) >= 0))) return NULL;
    return found;
}
static FcEnumType* EnumOfTypeRef(FcComp* cm, const FcTypeRef* tr) { return EnumOfTypeRefIn(cm, tr, cm->enclosingClass); }

static int fcTypeParamIndex(FcList* tps, const char* name) {
    int i;
    if (!tps) return -1;
    for (i = 0; i < tps->count; i++) if (streq0(((FcTypeParam*)tps->items[i])->name, name)) return i;
    return -1;
}

static const char* MapTypeRef(FcComp* cm, const char* text);
static const char* MapSpec(FcComp* cm, const char* spec);
static const char* LambdaTArgTextOf(FcComp* cm, const FcTypeRef* type, FcRtClass* owner);
static const char* TypeArgText(FcComp* cm, const FcTypeRef* tr, FcRtClass* owner, FcClassDecl* target, int index);
static const char* DeclaredTypeOfCore(FcComp* cm, const FcTypeRef* type, FcRtClass* owner);

/* DeclaredTypeOf */
static const char* DeclaredTypeOf(FcComp* cm, const FcTypeRef* type, FcRtClass* owner) {
    const char* text = MapSpec(cm, DeclaredTypeOfCore(cm, type, owner));
    FcEnumType* declaredEnum;
    if (text == NULL && (declaredEnum = EnumOfTypeRefIn(cm, type, owner)) != NULL) text = fcDtOfName(CC_, declaredEnum->name);
    if (type && type->nonNull && type->pointerDepth == 0 && type->arrayRank == 0 && type->lambdaSignature == NULL && fcDkOf(type, NULL) == 0) {
        if (text == NULL && streq0(type->baseName, "string")) text = fcDtOfName(CC_, "string");
        if (text != NULL) text = fcDtNonNullOf(CC_, text);
    }
    if (type && type->mayUndef && text != NULL && fcDtTypeParamIndex(CC_, text, NULL) >= 0) {   /* (`undefined T x`: undefined fits, whatever T is) */
        fcChunkUseFeature(CH_, FC_LEVEL_DefinedTypeArgs);
        text = fcDtMayUndefOf(CC_, text);
    }
    return text;
}

static const FcU* ZeroUnitOf(FcComp* cm, const FcTypeRef* type) {
    const char* unit = fcTrRequiredUnit(type);
    return unit && !fcStartsWith(unit, "any") ? fcUParse(CC_, unit) : NULL;
}

/* DefinedZeroOf */
static FcConst* DefinedZeroOf(FcComp* cm, const FcTypeRef* type) {
    int kind;
    FcEnumType* enumType;
    if (!(type && type->nonNull && type->pointerDepth == 0 && type->arrayRank == 0 && type->lambdaSignature == NULL)) return NULL;
    if ((kind = fcDkOf(type, NULL)) != 0) return fcDkZeroOf(CC_, kind, ZeroUnitOf(cm, type));
    if (streq0(type->baseName, "string")) return fcMakeString(CC_, "");
    if ((enumType = EnumOfTypeRef(cm, type)) != NULL && enumType->names->count > 0)
        return fcMakeEnum(CC_, *(int64_t*)enumType->values->items[0], enumType);
    return NULL;
}
/* `undefined` in the unit of the type, as a store into a declaration of it leaves it */
static FcConst* UndefinedOf(FcComp* cm, const FcTypeRef* type) {
    FcConst* k = fcMakeUndefined(CC_);
    const FcU* unit = type != NULL && type->arrayRank == 0 && type->lambdaSignature == NULL && type->pointerDepth == 0 ? ZeroUnitOf(cm, type) : NULL;
    if (unit != NULL) k->unit = unit;
    return k;
}

/* ---- where a `resume` goes on (SPEC 7.5; bytecode.c FcResumeAt) ----
 * Behind a `throw`; an error of the runtime leaves its whole statement: SkipBegin ... SkipStop around what the statement evaluates, SkipTo where it is over.
 * Passive data: nothing of it runs unless an exception is resumed, and a program without a `resume` has none. */
static bool NamesMethodParam(FcComp* cm, const FcTypeRef* t);
static void EmitLoadConst(FcComp* cm, FcConst* v);
/* The value of a place of the type (NULL: any value fits), as the index of a constant: `undefined` where it may be that, else what `defined T x` holds without a first
 * value (SPEC 8.10b); `never`: the place never has `undefined`, whatever its type says (the native build may keep a C number there). -1: it needs a value and its
 * type has none - a class, an interface, a lambda, a type parameter (what it stands for is known in the call only). */
static int PlaceValue(FcComp* cm, const FcTypeRef* type, bool never) {
    bool needs = type != NULL && type->nonNull && type->arrayRank == 0 && type->pointerDepth == 0;
    if (type != NULL && (needs || never)) {
        FcTypeRef* sure = fcTrCopy(CC_, type);
        FcConst* zero;
        sure->nonNull = true;
        if (!NamesMethodParam(cm, type) && (zero = DefinedZeroOf(cm, sure)) != NULL) return E_const(cm, zero);
        if (needs) return -1;
    }
    return type != NULL && !NamesMethodParam(cm, type) && ZeroUnitOf(cm, type) != NULL && type->arrayRank == 0 && type->pointerDepth == 0 ? E_const(cm, UndefinedOf(cm, type)) : RP_Undef;
}
static void NotePlace(FcComp* cm, const FcTypeRef* type, bool never, int from, int to, int pops) {
    int value;
    if (!cm->sh->rr->resumeTypes) return;
    value = PlaceValue(cm, type, never);
    fcChunkResumePlace(CC_, CH_, from, to, value < 0 ? RP_Again : RP_Value, pops, value < 0 ? RP_None : value, 0);
}
/* The place of the expression, as the type checker knows it, as a constant (PlaceValue) */
static int ExprPlaceValue(FcComp* cm, const FcExpr* e) {
    const FcResumePlace* place = cm->sh->rr->resumeTypes ? (const FcResumePlace*)fcDictGet(cm->sh->rr->resumeTypes, e) : NULL;
    return PlaceValue(cm, place ? place->type : NULL, place && place->never);
}
/* A statement that an error leaves when it is resumed */
typedef struct SkipCtx {
    struct SkipCtx* outer;
    FcResumeAt* place;     /* NULL: none of its operations can throw */
    int from, depth;       /* (depth: the operands below it) */
    int value;             /* what it leaves on the stack: a constant, RP_Undef, RP_None - nothing; < 0: it needs a value and has none (RP_Again) */
    FcList* jumps;         /* the jumps to its end out of a part that has to be left first (SkipOut) */
} SkipCtx;
/* The operands of the loops and `finally` blocks around the running code: in its frame - a catch block runs in one of its own */
static int SkipDepth(FcComp* cm) {
    int from = 0, depth = 0, i;
    for (i = cm->tryStack->count - 1; i >= 0; i--) {
        const FcTryCtx* t = (const FcTryCtx*)cm->tryStack->items[i];
        if (t->phase == TRY_Catch) { from = t->residentsAtStart; break; }
    }
    for (i = from; i < cm->residents->count; i++) depth += FC_VALI(cm->residents->items[i]);
    return depth;
}
static SkipCtx* SkipBegin(FcComp* cm, int value, int more) {   /* (more: operands on the stack besides those) */
    SkipCtx* s;
    if (!cm->sh->rr->resumeTypes) return NULL;
    s = (SkipCtx*)fcAlloc(CC_, sizeof *s);
    memset(s, 0, sizeof *s);
    s->outer = cm->skip; s->from = CH_->len; s->depth = SkipDepth(cm) + more; s->value = value;
    cm->skip = s;
    return s;
}
/* (what follows does not belong to it any more) */
static void SkipStop(FcComp* cm, SkipCtx* s) {
    if (!s) return;
    cm->skip = s->outer;
    s->place = fcChunkResumePlace(CC_, CH_, s->from, CH_->len, s->value < 0 ? RP_Again : RP_Skip, s->value < 0 ? 1 : s->depth, s->value < 0 ? RP_None : s->value, 0);
}
/* (it is over here) */
static void SkipTo(FcComp* cm, SkipCtx* s) {
    int i, here;
    if (!s || (!s->place && !s->jumps)) return;
    here = E_here(cm);
    if (s->place) s->place->slot = here;
    for (i = 0; s->jumps && i < s->jumps->count; i++) E_patch(cm, FC_VALI(s->jumps->items[i]), here);
}
/* A part of the statement that is left with an operation of its own (a handler, a limit of time): SkipPart ... SkipPartStop around what it evaluates; then, where the
 * code does not come by, SkipOut `op` - it leaves the part and goes on behind the statement */
static SkipCtx* SkipPart(FcComp* cm) { return cm->skip && cm->skip->value >= 0 ? SkipBegin(cm, RP_None, cm->skip->depth - SkipDepth(cm)) : NULL; }
static void EmitSkipOut(FcComp* cm, SkipCtx* part, FcOp op) {
    SkipCtx* s = cm->skip;
    if (!part) return;
    SkipTo(cm, part);
    E_op(cm, op);
    if (s->value == RP_Undef) EmitLoadConst(cm, fcMakeUndefined(CC_));
    else if (s->value != RP_None) { E_op(cm, OP_LoadConst); E_u16(cm, s->value); }
    E_op(cm, OP_Jump);
    if (!s->jumps) s->jumps = fcListNew(CC_);
    fcListAdd(CC_, s->jumps, FC_IVAL(E_here(cm)));
    E_u16(cm, 0);
}
/* (code of the compiler's own in a statement: it goes on behind itself) */
static void SkipNothing(FcComp* cm, int from) { if (cm->skip) fcChunkResumePlace(CC_, CH_, from, CH_->len, RP_Value, 0, RP_None, 0); }
/* The checks of a parameter: FitsFrom before them; behind them FitsEnd (the value on the stack) or
 * FitsEndLocal (of the parameter `slot`). When one of them throws and is resumed, the parameter has the value of its type. */
static int FitsFrom(FcComp* cm) { return CH_->len; }
static void FitsEndLocal(FcComp* cm, int from, const FcTypeRef* type, int slot) {
    int value;
    if (!cm->sh->rr->resumeTypes || CH_->len == from) return;
    fcChunkResumeDrop(CH_, from);
    value = PlaceValue(cm, type, false);
    fcChunkResumePlace(CC_, CH_, from, CH_->len, value < 0 ? RP_Again : RP_Local, 0, value < 0 ? RP_None : value, slot);
}
static void FitsEnd(FcComp* cm, int from, const FcTypeRef* type) {
    if (!cm->sh->rr->resumeTypes || CH_->len == from) return;
    fcChunkResumeDrop(CH_, from);
    NotePlace(cm, type, false, from, CH_->len, 1);
}
/* The checks of the parameters of a setter, of `operator[](i, v)`, from `from` on: what does not fit is not stored, like into a field (SPEC 7.5) */
static void SetterChecksEnd(FcComp* cm, int from) {
    if (!cm->sh->rr->resumeTypes) return;
    fcChunkResumeDrop(CH_, from);
    fcChunkResumePlace(CC_, CH_, from, CH_->len, RP_Leave, 0, RP_None, 0);
}
/* the type of `type name[]...` */
static const FcTypeRef* RankedType(FcComp* cm, const FcTypeRef* type, int rank) {
    FcTypeRef* t;
    if (type == NULL || rank == 0) return type;
    t = fcTrCopy(CC_, type);
    t->arrayRank += rank;
    return t;
}

static void EmitWidthIfNeeded(FcComp* target, int widthCode, const char* unit);
/* the mode of a TypeArray (the bits above the rank, feature level 5): a parameter - a fresh argument is nobody else's; a parameter of a method proven
 * only to read the array - a defined array stays; an array literal typed by its values */
#define TA_Param (1 << 20)
#define TA_Keep (2 << 20)
#define TA_Literal (4 << 20)
static int ClassArrayCode(FcComp* cm, const FcTypeRef* type, int rank, FcRtClass* owner, const char** text);
/* the typing before a store into a field named `name` (the hint by the name; the store itself checks with the field's own declaration and makes
 * the copy of a defined array for a plain field, owned by the object - vmFieldStore, FieldArrayCheck): nothing is copied here */
static int FieldStoreWidth(FcComp* cm, const char* name) { int w = fcRpFieldWidth(cm, name); return (w & 0x10000) != 0 && ((w >> 8) & 0xFF) == 1 ? w | TA_Keep : w; }
static FcList* OverloadSigsOf(FcComp* cm, FcList* parms, FcRtClass* owner);
static const char* OverloadSigOf(FcComp* cm, FcLambdaParam* p, FcRtClass* owner);

static void EmitVariableTypingMode(FcComp* cm, int width, const char* unit, FcTypeRef* arrayElem, int arrayRank, int mode) {
    const char* text = NULL;
    int code;
    if (arrayElem != NULL && (code = ClassArrayCode(cm, arrayElem, arrayRank, cm->enclosingClass, &text)) != 0) EmitWidthIfNeeded(cm, arrayRank == 1 ? code | mode : code, text);
    else EmitWidthIfNeeded(cm, (width & 0x10000) != 0 && ((width >> 8) & 0xFF) == 1 ? width | mode : width,
        unit == NULL && arrayElem != NULL && arrayRank > 0 ? fcArrayUnitDemandOf(CC_, arrayElem) : unit);
}
static void EmitVariableTyping(FcComp* cm, int width, const char* unit, FcTypeRef* arrayElem, int arrayRank) { EmitVariableTypingMode(cm, width, unit, arrayElem, arrayRank, 0); }

/* Does a type name a type parameter (`List<T>`, `T[]`, `undefined lambda<T>`) - of the code around, or of another method or class? */
static bool TypeNamesParam(FcComp* cm, const FcTypeRef* tr, FcRtClass* owner) {
    int i;
    if (tr == NULL) return false;
    if (tr->lambdaSignature) {
        if (TypeNamesParam(cm, tr->lambdaSignature->returnType, owner)) return true;
        if (tr->lambdaSignature->paramTypes) for (i = 0; i < tr->lambdaSignature->paramTypes->count; i++) if (TypeNamesParam(cm, (const FcTypeRef*)tr->lambdaSignature->paramTypes->items[i], owner)) return true;
        return false;
    }
    if (fcTypeParamIndex(cm->methodTypeParams, tr->baseName) >= 0 || (owner && owner->decl && fcTypeParamIndex(owner->decl->typeParams, tr->baseName) >= 0)) return true;
    if (tr->typeArgs) for (i = 0; i < tr->typeArgs->count; i++) if (TypeNamesParam(cm, (const FcTypeRef*)tr->typeArgs->items[i], owner)) return true;
    return false;
}
/* The element of an array of a generic class with a type parameter in its type arguments, `List<T> ls[]`: the text of `List<int> ls[]` with the type
 * parameters as they are reached here (`$0@`, `$0@Box`); a type argument that is not known (`List<T[]> ls[]`) is empty - the run time puts in what `T`
 * stands for and checks nothing of what it does not know. NULL: no such type. */
static const char* ParamArrayText(FcComp* cm, const FcTypeRef* type, FcRtClass* owner, const char* name) {
    FcList* texts;
    bool names = false;
    int i;
    if (type->typeArgs == NULL) return NULL;
    for (i = 0; i < type->typeArgs->count && !names; i++) names = TypeNamesParam(cm, (const FcTypeRef*)type->typeArgs->items[i], owner);
    if (!names) return NULL;
    texts = fcListNew(CC_);
    for (i = 0; i < type->typeArgs->count; i++) {
        const FcTypeRef* arg = (const FcTypeRef*)type->typeArgs->items[i];
        const char* t = MapTypeRef(cm, TypeArgText(cm, arg, owner, NULL, i));
        if (!t[0] && !TypeNamesParam(cm, arg, owner)) t = "any";
        fcListAdd(CC_, texts, (void*)t);
    }
    fcChunkUseFeature(CH_, FC_LEVEL_ParamArrays);   /* (an older VM takes the text for a type of its own) */
    return fcDtWithTypeArgs(CC_, name, texts);
}
static int ClassArrayCode(FcComp* cm, const FcTypeRef* type, int rank, FcRtClass* owner, const char** text) {
    *text = NULL;
    if (rank <= 0 || rank >= 256 || !type || type->pointerDepth != 0 || type->arrayRank != 0 || fcTrIsInferred(type) || fcTrArrayWidthCode(CC_, type, rank) != 0) return 0;
    if (type->frozen && type->plainRanks > 0 && type->plainRanks < rank) {   /* (an array of frozen arrays, `T[]` with a `T` = `frozen int[]`: the key of the element arrays, each with the mark) */
        FcTypeRef* inner = fcTrCopy(CC_, type);
        const char* of = NULL;
        int code, k;
        inner->plainRanks = 0;
        if ((code = ClassArrayCode(cm, inner, 1, owner, &of)) == 0) { code = fcTrArrayWidthCode(CC_, inner, 1); of = fcArrayUnitDemandOf(CC_, inner); }
        if (code == 0 || (of != NULL && strchr(of, '$'))) return 0;
        of = fcFmt(CC_, "[%d]%s", code & 0xBF, of ? of : "");
        for (k = rank - type->plainRanks; k > 1; k--) of = fcFmt(CC_, "[%d]%s", AE_Class | AE_FrozenFlag, of);
        *text = of;
        fcChunkUseFeature(CH_, FC_LEVEL_FrozenArrays);
        return 0x10000 | (type->plainRanks << 8) | AE_Class;
    }
    if (rank > 1 && TypeNamesParam(cm, type, owner)) {
        /* (`T a[][]`, `List<T> l[][]`: an array of the type argument `T[]` - the head FC_ArraysOfParam and that type argument, vmArrTextResolved) */
        FcTypeRef* inner = fcTrCopy(CC_, type);
        const char* t;
        FcList* args = fcListNew(CC_);
        inner->nonNull = inner->mayUndef = false;
        inner->arrayRank = rank - 1;
        t = MapTypeRef(cm, TypeArgText(cm, inner, owner, NULL, 0));
        if (t[0] != '[' && t[0] != '~') return 0;
        fcListAdd(CC_, args, (void*)t);
        *text = fcDtWithTypeArgs(CC_, fcDtOfName(CC_, FC_ArraysOfParam), args);
        return 0x10000 | (1 << 8) | AE_Class | (type->frozen ? AE_FrozenFlag : 0);
    }
    if (type->lambdaSignature) {
        const FcLambdaSignature* sig = type->lambdaSignature;
        if (sig->isSelector) return 0;
        if (sig->isExpression) *text = DeclaredTypeOf(cm, fcTrNew(CC_, "LambdaExpression"), owner);
        else {   /* (with its types: an array of `int lambda<int>` is no array of `string lambda<string>` - the text of the type argument) */
            const char* t = MapTypeRef(cm, LambdaTArgTextOf(cm, type, owner));
            const char* lt = strchr(t, '<');
            if (lt == NULL) *text = fcDtOfLambdaTArg(CC_, t);
            else {   /* (`undefined lambda<T> l[]`: the type arguments for its places as those of `List<T> l[]`, vmArrTextResolved) */
                FcList* args = fcListNew(CC_);
                const char* s = lt + 1;
                const char* p;
                int depth = 0;
                for (p = s; *p; p++) {
                    if (*p == '<') depth++;
                    else if ((*p == ',' || *p == '>') && depth == 0) { fcListAdd(CC_, args, (void*)fcStrN(CC_, s, (size_t)(p - s))); s = p + 1; }
                    else if (*p == '>') depth--;
                }
                *text = fcDtWithTypeArgs(CC_, fcDtOfName(CC_, fcStrN(CC_, t, (size_t)(lt - t))), args);
            }
        }
    } else if (streq0(type->baseName, "string")) *text = fcDtOfName(CC_, "string");
    /* (`class cs[]`: an array of objects, arrays and buffers - it carries that, so the run time tells it from an array of `any`) */
    else if (streq0(type->baseName, "class") && type->unit == NULL && (type->typeArgs == NULL || type->typeArgs->count == 0)) *text = fcDtOfName(CC_, "class");
    else {
        FcEnumType* enumType;
        if ((enumType = EnumOfTypeRefIn(cm, type, owner)) != NULL)
            *text = fcFmt(CC_, "%s\x02%s", fcDtOfName(CC_, enumType->name), enumType->key);
        else if (!streq0(type->baseName, "any") && !streq0(type->baseName, "class") && !streq0(type->baseName, "var") && !streq0(type->baseName, "undefined")) {
            FcTypeRef* plain = fcTrCopy(CC_, type);
            const char* declared;
            plain->nonNull = false;
            plain->mayUndef = false;
            declared = DeclaredTypeOf(cm, plain, owner);
            /* (an array of a generic class carries the type arguments of its elements, `List<int> ls[]` - DECISIONS Nachtrag 22.12.2026 (2); with a type
             * parameter in them, `List<T> ls[]`, what `T` stands for where the code runs: ParamArrayText) */
            if (declared && fcDtTypeParamIndex(CC_, declared, NULL) < 0) {
                const char* args = strchr(declared, DT_TypeArgsMark);
                const char* ofParam = ParamArrayText(cm, plain, owner, fcDtWithoutTypeArgs(CC_, declared));
                if (ofParam != NULL) *text = ofParam;
                else *text = args ? declared : fcDtWithoutTypeArgs(CC_, declared);
            }
        }
    }
    /* (`any a[]`: the declaration takes an array without an element type and no other - an `int[]` is no `any[]`, as a `List<int>` is no `List<any>`;
     * of rank 1, the arrays inside an array of arrays are not looked at) */
    if (*text == NULL && rank == 1 && streq0(type->baseName, "any") && type->unit == NULL && type->lambdaSignature == NULL && (type->typeArgs == NULL || type->typeArgs->count == 0))
        return 0x10000 | (rank << 8) | AE_Untyped;
    if (*text == NULL) return 0;
    return 0x10000 | (rank << 8) | AE_Class | (type->nonNull ? AE_DefinedFlag : 0) | (type->frozen ? AE_FrozenFlag : 0);
}

typedef struct FcResolveCtx { FcComp* cm; const FcTypeRef* type; FcRtClass* owner; } FcResolveCtx;
static const char* fcResolveForTypeParam(void* self, const char* n) {
    FcResolveCtx* r = (FcResolveCtx*)self;
    FcTypeRef* t;
    if (fcTypeParamIndex(r->cm->methodTypeParams, n) >= 0 || (r->owner && r->owner->decl && fcTypeParamIndex(r->owner->decl->typeParams, n) >= 0)) return NULL;   /* (`where K is of T`) */
    t = fcTrCopy(r->cm->c, r->type);
    t->baseName = n; t->typeArgs = NULL; t->typeArgCount = 0;
    return fcTrResolveBaseName(r->cm->c, t, fcKnownOf(r->cm, fcKnownClassOrInterface));
}

static const char* DeclaredTypeOfCore(FcComp* cm, const FcTypeRef* type, FcRtClass* owner) {
    FcResolveCtx rctx;
    int m, k;
    const char* name;
    FcKnown known;
    if (!type || type->pointerDepth != 0 || type->arrayRank != 0 || type->lambdaSignature != NULL || fcTrIsInferred(type) || cm->sh->knownClassNames == NULL) return NULL;
    known = fcKnownOf(cm, fcKnownClassOrInterface);
    rctx.cm = cm; rctx.type = type; rctx.owner = owner;
    if ((m = fcTypeParamIndex(cm->methodTypeParams, type->baseName)) >= 0)
        return fcDtOfTypeParam(CC_, (FcTypeParam*)cm->methodTypeParams->items[m], m, "", fcResolveForTypeParam, &rctx);
    if (owner && owner->decl && (k = fcTypeParamIndex(owner->decl->typeParams, type->baseName)) >= 0)
        return fcDtOfTypeParam(CC_, (FcTypeParam*)owner->decl->typeParams->items[k], k, owner->name, fcResolveForTypeParam, &rctx);
    /* (a type parameter of some other class or method - T, A, K - is no type here: a class of that name is checked like any class) */
    if (EnumOfTypeRefIn(cm, type, owner) != NULL) return NULL;   /* (an enum where the name stands, before a class of that name elsewhere) */
    name = type->typeArgs && type->typeArgs->count > 0 ? fcResolveNewTarget(CC_, type, type->typeArgs->count, known) : fcTrResolveBaseName(CC_, type, known);
    if (!fcKnows(known, name)) return NULL;
    if (type->typeArgs && type->typeArgs->count > 0 && (fcDictHas(cm->sh->knownClassNames, name) || fcDictHas(cm->sh->refParams->interfaceNames, name))) {
        FcList* texts = fcListNew(CC_);
        bool any = false;
        int i;
        for (i = 0; i < type->typeArgs->count; i++) {
            const FcTypeRef* arg = (const FcTypeRef*)type->typeArgs->items[i];
            const char* t = MapTypeRef(cm, TypeArgText(cm, arg, owner, NULL, i));
            /* (`any` written as a type argument is one that is known: a `List<any>` takes only a `List<any>` - DECISIONS Nachtrag 22.12.2026 (4); "" is
             * one that is not known here and is not checked) */
            if (!t[0] && streq0(arg->baseName, "any") && arg->arrayRank == 0 && arg->pointerDepth == 0 && arg->lambdaSignature == NULL) {
                t = "any";
                fcChunkUseFeature(CH_, FC_LEVEL_FullTypeOverloads);   /* (an older VM does not know `any` as a type argument that is checked) */
            }
            if (t[0]) any = true;
            fcListAdd(CC_, texts, (void*)t);
        }
        if (any) return fcDtWithTypeArgs(CC_, fcDtOfName(CC_, name), texts);
    }
    return fcDtOfName(CC_, name);
}

static bool fcTpHasIsIn(FcTypeParam* tp) {
    int g, k;
    for (g = 0; g < tp->constraintGroups->count; g++) {
        FcTypeConstraintGroup* grp = (FcTypeConstraintGroup*)tp->constraintGroups->items[g];
        for (k = 0; k < grp->constraints->count; k++) if (((FcTypeConstraint*)grp->constraints->items[k])->kind == TCK_IsIn) return true;
    }
    return false;
}

/* The text of a type argument; `defined int` is "!int", `undefined T` "?$0@Box" (it takes the `!` off what T stands for), `defined int[]` - an array whose
 * elements are never undefined - "int![]" - feature level 10 */
static const char* DefinedArrayText(FcComp* cm, const char* arrayText) {   /* ("int[]": "int![]"; a buffer, an array of arrays, one of lambdas: as it is) */
    size_t n = strlen(arrayText);
    if (!fcIsDefinableArrayText(arrayText)) return arrayText;
    fcChunkUseFeature(CH_, FC_LEVEL_DefinedTypeArgs);
    return fcFmt(CC_, "%.*s![]", (int)(n - 2), arrayText);
}
static const char* BareTypeArgText(FcComp* cm, const FcTypeRef* tr, FcRtClass* owner, FcClassDecl* target, int index);
static const char* TypeArgText(FcComp* cm, const FcTypeRef* tr, FcRtClass* owner, FcClassDecl* target, int index) {
    const char* text = BareTypeArgText(cm, tr, owner, target, index);
    bool undef = tr->mayUndef && text[0] == '$';
    if (!text[0] || (!tr->nonNull && !undef)) return text;
    if (tr->arrayRank > 0 && text[0] != '[' && text[0] != '~') return DefinedArrayText(cm, text);
    fcChunkUseFeature(CH_, FC_LEVEL_DefinedTypeArgs);
    return fcFmt(CC_, "%c%s", undef ? '?' : '!', text);
}
static const char* BareTypeArgText(FcComp* cm, const FcTypeRef* tr, FcRtClass* owner, FcClassDecl* target, int index) {
    int m, k;
    const char* name;
    FcKnown known;
    if (tr->pointerDepth > 0 || fcTrIsInferred(tr) || cm->sh->knownClassNames == NULL) return "";
    /* (a type argument that is an array type or a lambda type is known at run time too - DECISIONS Nachtrag 22.12.2026 (2): the type argument of the
     * elements and "[]" per rank, `int[]`, `Dog[][]`, `List<int>[]` - a buffer `byte[]`/`word[]`; the numbers of an array with their width and
     * their unit since feature level 9, `int[8][]`, `float:m[]` -; a lambda type by the number of its parameters, `lambda/2`, what an array of lambdas
     * checks (D6). Not known: an array of `any`.) */
    if (tr->arrayRank > 0) {
        FcTypeRef* elem = fcTrCopy(CC_, tr);
        const char* e;
        FcBuf b = {0};
        int i, code;
        elem->arrayRank = 0;
        elem->nonNull = elem->mayUndef = false;
        elem->frozen = elem->plainRanks = 0;
        code = elem->lambdaSignature == NULL ? fcArrayElemOf(CC_, elem) : 0;
        if (elem->unit != NULL && code != AE_U8 && code != AE_Word) {   /* ("float:m[]": the unit as the arrays carry it, the demand of a TypeArray) */
            const char* demand = fcArrayUnitDemandOf(CC_, elem);
            elem->unit = NULL;
            e = TypeArgText(cm, elem, owner, NULL, 0);
            if (demand && (fcStartsWith(e, "int") || fcStartsWith(e, "float"))) {
                e = fcFmt(CC_, "%s:%s", e, demand[0] == '#' ? demand + 1 : demand);
                fcChunkUseFeature(CH_, FC_LEVEL_TypeArgArrays);
            }
        } else {
            e = code == AE_U8 ? "byte" : code == AE_Word ? "word" : TypeArgText(cm, elem, owner, NULL, 0);
            if (code != AE_U8 && code != AE_Word && (fcStartsWith(e, "int[") || fcStartsWith(e, "float["))) fcChunkUseFeature(CH_, FC_LEVEL_TypeArgArrays);
        }
        if (!e[0] || !strcmp(e, "any")) return "";
        if (strchr(e, '$')) {   /* (`T[]`, `List<T>[]`: "[" before the type of the elements, one per rank - the array type is made where `T` is known, feature level 12) */
            for (i = 0; i < tr->arrayRank; i++) fcBufStr(&b, tr->frozen && i >= tr->plainRanks ? "~[" : "[");
            if (tr->frozen) fcChunkUseFeature(CH_, FC_LEVEL_FrozenArrays);
            fcBufStr(&b, e);
            fcChunkUseFeature(CH_, FC_LEVEL_ParamArrays);
            return fcBufDone(CC_, &b);
        }
        fcBufStr(&b, e);
        for (i = 0; i < tr->arrayRank; i++) fcBufStr(&b, tr->frozen && i < tr->arrayRank - tr->plainRanks ? "~[]" : "[]");
        if (tr->frozen) fcChunkUseFeature(CH_, FC_LEVEL_FrozenArrays);
        fcChunkUseFeature(CH_, FC_LEVEL_FullTypeOverloads);   /* (an older VM does not know an array type as a type argument) */
        return fcBufDone(CC_, &b);
    }
    if (tr->lambdaSignature != NULL) {
        if (tr->lambdaSignature->isSelector || tr->lambdaSignature->isExpression) return "";
        fcChunkUseFeature(CH_, FC_LEVEL_FullTypeOverloads);
        return LambdaTArgTextOf(cm, tr, owner);   /* (with its types: a `List<int lambda<int>>` holds lambdas of that signature - DECISIONS Nachtrag 22.12.2026 (3)) */
    }
    if ((m = fcTypeParamIndex(cm->methodTypeParams, tr->baseName)) >= 0) return fcFmt(CC_, "$%d@", m);
    if (owner && owner->decl && (k = fcTypeParamIndex(owner->decl->typeParams, tr->baseName)) >= 0) return fcFmt(CC_, "$%d@%s", k, owner->name);
    if (streq0(tr->baseName, "int") || streq0(tr->baseName, "float")) {
        /* (a number with a width, `byte`, `int[8]`, `float[32]`: the text says it since feature level 7 - a `List<byte>` is no `List<int>` at run time
         * either, and what goes into a `T` of it fits the width. "byte", "int[16]", "float[32]", the unit behind: "int[16]:m") */
        const char* head = tr->baseName;
        bool wide = tr->bitWidth == 64 && CC_->wideElems && streq0(tr->baseName, "int");   /* (with a narrower `int`: AE_W64) */
        if (tr->bitWidth != FC_NULL_INT && (tr->bitWidth != 64 || wide)) {   /* (`int[64]`, `float[64]` are the plain kind, as the elements of an array: AE_I64) */
            head = streq0(tr->baseName, "int") && tr->isUnsigned && tr->bitWidth == 8 ? "byte" : fcFmt(CC_, "%s[%s%d]", tr->baseName, tr->isUnsigned ? "u" : "", tr->bitWidth);
            fcChunkUseFeature(CH_, wide ? FC_LEVEL_WideElements : FC_LEVEL_TypeArgWidths);
        }
        return tr->unit == NULL ? head : fcFmt(CC_, "%s:%s", head, tr->unit);
    }
    if (streq0(tr->baseName, "bool") || streq0(tr->baseName, "char") || streq0(tr->baseName, "string")) return tr->baseName;
    if (streq0(tr->baseName, "word")) { fcChunkUseFeature(CH_, FC_LEVEL_TypeArgArrays); return "word"; }   /* (a `List<word>` is no `List<any>`: since feature level 9) */
    if (streq0(tr->baseName, "any") || streq0(tr->baseName, "class")) return "";
    { FcEnumType* et = EnumOfTypeRefIn(cm, tr, owner); if (et) return et->name; }
    known = fcKnownOf(cm, fcKnownClassOrInterface);
    name = tr->typeArgs && tr->typeArgs->count > 0 ? fcResolveNewTarget(CC_, tr, tr->typeArgs->count, known) : fcTrResolveBaseName(CC_, tr, known);
    if (fcKnows(known, name)) {
        /* (a generic type as a type argument keeps its own type arguments - `List<List<int>>` is "List<int>", not "List" (DECISIONS Nachtrag 19.12.2026 (3)):
         * `Name<a,b>`, a type argument that is not known `any` - "List<any>" is the raw form as "List" is) */
        if (tr->typeArgs && tr->typeArgs->count > 0) {
            FcClassDecl* inner = (FcClassDecl*)fcDictGet(cm->sh->refParams->classDecls, name);
            FcBuf b = {0};
            bool any = false;
            int i;
            fcBufStr(&b, name);
            fcBufChar(&b, '<');
            for (i = 0; i < tr->typeArgs->count; i++) {
                const char* t = TypeArgText(cm, (const FcTypeRef*)tr->typeArgs->items[i], owner, inner, i);
                if (i) fcBufChar(&b, ',');
                if (t[0]) any = true;
                fcBufStr(&b, t[0] ? t : "any");
            }
            fcBufChar(&b, '>');
            (void)any;
            return fcBufDone(CC_, &b);
        }
        return name;
    }
    /* (a name some other class or method uses as a type parameter is not a unit; a class or an enum of that name is that type, above) */
    if (fcRpIsTypeParam(cm, tr->baseName)) return "";
    if (target && target->typeParams && index < target->typeParams->count && fcTpHasIsIn((FcTypeParam*)target->typeParams->items[index]))
        return fcFmt(CC_, "in:%s", tr->baseName);
    return "";
}

static const char* MapTypeRef(FcComp* cm, const char* text);
/* The text of a cast's type with type arguments (`x!List<int>`: "List<int>"; a type parameter of the code around as it is reached there) - NULL when it is
 * no class or interface with type arguments (the cast then names the class alone). */
static const char* fcCastTypeText(FcComp* cm, const FcTypeRef* tr) {
    const char* t = MapTypeRef(cm, TypeArgText(cm, tr, cm->enclosingClass, NULL, 0));
    return t[0] && t[0] != '$' && strchr(t, '<') ? t : NULL;
}
static const char* MapTypeRef(FcComp* cm, const char* text) {
    int i;
    if (cm->lambdaTypeRefs != NULL && text[0] != '$' && strchr(text, '$') && (strchr(text, '<') || text[0] == '!' || text[0] == '?' || text[0] == '[' || text[0] == '~')) {
        /* (a nested text, `List<$0@Box>`: each type parameter in it as the lambda knows it) */
        FcBuf b = {0};
        const char* s = text;
        fcBufStr(&b, "");
        while (*s) {
            const char* e;
            if (*s != '$') { fcBufChar(&b, *s++); continue; }
            for (e = s + 1; *e && *e != ',' && *e != '>' && *e != '<' && *e != '|'; e++) {}
            fcBufStr(&b, MapTypeRef(cm, fcStrN(CC_, s, (size_t)(e - s))));
            s = e;
        }
        return fcBufDone(CC_, &b);
    }
    if (cm->lambdaTypeRefs == NULL || text[0] != '$' || text[1] == '=') return text;   /* ("$=int=1": an argument of the call, no type parameter - OpenUnitText) */
    for (i = 0; i < cm->lambdaTypeRefs->count; i++) if (streq0((const char*)cm->lambdaTypeRefs->items[i], text)) break;
    if (i == cm->lambdaTypeRefs->count) fcListAdd(CC_, cm->lambdaTypeRefs, (void*)text);
    return fcFmt(CC_, "$%d@", i);
}
/* a type argument text the checker found (a method's `T` from its arguments) that names a width - "byte", "int[16]", "float[32]:m": feature level 7 */
static bool TArgTextHasWidth(const char* t) {
    const char* s;
    for (s = t; *s; s++) {
        bool start = s == t || s[-1] == '<' || s[-1] == ',' || s[-1] == '!' || s[-1] == '=' || s[-1] == '[';
        if (!start) continue;
        if (!strncmp(s, "byte", 4) && (!s[4] || s[4] == ':' || s[4] == ',' || s[4] == '>' || s[4] == '=')) return true;
        if ((!strncmp(s, "int[", 4) && (s[4] == 'u' || (s[4] >= '0' && s[4] <= '9'))) || (!strncmp(s, "float[", 6) && s[6] >= '0' && s[6] <= '9')) return true;
    }
    return false;
}
static const char* MapTypeRefs(FcComp* cm, FcList* texts) {
    FcBuf b = {0};
    int i;
    fcBufStr(&b, "");
    for (i = 0; i < texts->count; i++) {
        const char* text = (const char*)texts->items[i];
        const char* at;
        while ((at = strchr(text, '\x01')) != NULL) {   /* (also inside another one: "Map<\x01" "0,[$=int=1/1:Map>") */
            const char* e = TypeArgText(cm, (const FcTypeRef*)cm->sh->rr->typeArgRefs->items[atoi(at + 1)], cm->enclosingClass, NULL, 0);
            text = fcFmt(CC_, "%.*s%s%s", (int)(at - text), text, e[0] || at == text ? e : "any", at + 1 + strspn(at + 1, "0123456789"));
        }
        if (i) fcBufChar(&b, '|');
        fcBufStr(&b, MapTypeRef(cm, text));
        if (strstr(text, "$=")) fcChunkUseFeature(CH_, FC_LEVEL_ValueUnits);
        if (strchr(text, '!')) fcChunkUseFeature(CH_, FC_LEVEL_DefinedTypeArgs);
        if (strchr(text, '~')) fcChunkUseFeature(CH_, FC_LEVEL_FrozenArrays);
        if (TArgTextHasWidth(text)) fcChunkUseFeature(CH_, strstr(text, "int[64]") != NULL ? FC_LEVEL_WideElements : FC_LEVEL_TypeArgWidths);
    }
    return fcBufDone(CC_, &b);
}
static const char* MapSpec(FcComp* cm, const char* spec) {
    const char* cls = NULL;
    int index;
    const char* mapped;
    const char* start;
    const char* end;
    if (spec == NULL || cm->lambdaTypeRefs == NULL || (index = fcDtTypeParamIndex(CC_, spec, &cls)) < 0) return spec;
    mapped = MapTypeRef(cm, fcFmt(CC_, "$%d@%s", index, cls));
    start = strchr(spec, '\x01');
    end = strchr(spec, '\x03');
    return fcFmt(CC_, "%.*s@%.*s@%s", (int)(start - spec + 1), spec, (int)strlen(mapped) - 2, mapped + 1, end);
}

static void EmitOverloadHint(FcComp* cm, FcExpr* call);
static const char* ResolveNewClassName(FcComp* cm, FcNewExpr* ne);

/* EmitTypeArgs */
static void EmitTypeArgs(FcComp* cm, FcNewExpr* ne) {
    FcClassDecl* target;
    FcList* texts;
    bool any = false;
    int i;
    EmitOverloadHint(cm, (FcExpr*)ne);
    if (!ne->classRef->typeArgs || ne->classRef->typeArgs->count == 0) return;
    target = (FcClassDecl*)fcDictGet(cm->sh->refParams->classDecls, ResolveNewClassName(cm, ne));
    texts = fcListNew(CC_);
    for (i = 0; i < ne->classRef->typeArgs->count; i++) {
        const char* t = MapTypeRef(cm, TypeArgText(cm, (const FcTypeRef*)ne->classRef->typeArgs->items[i], cm->enclosingClass, target, i));
        if (t[0]) any = true;
        fcListAdd(CC_, texts, (void*)t);
    }
    if (!any) return;
    {
        FcBuf b = {0};
        fcBufStr(&b, "");
        for (i = 0; i < texts->count; i++) { if (i) fcBufChar(&b, '|'); fcBufStr(&b, (const char*)texts->items[i]); }
        E_op(cm, OP_SetTypeArgs);
        E_u16(cm, E_str(cm, fcBufDone(CC_, &b)));
        E_u8(cm, 0);
    }
}

/* ResolveTypeRef: the full name of a type of `is of`, `as`, a catch - a class, an interface or an enum (ResolveAnyTypeName); a generic one by its class */
static const char* ResolveTypeRef(FcComp* cm, const FcTypeRef* tr) {
    if (tr->typeArgs && tr->typeArgs->count > 0) return cm->sh->knownClassNames == NULL ? tr->baseName : fcResolveNewTarget(CC_, tr, tr->typeArgs->count, fcKnownOf(cm, fcKnownClass));
    return fcTrResolveBaseName(CC_, tr, fcKnownOf(cm, fcKnownAnyType));
}
static const char* ResolveCatchType(FcComp* cm, const FcTypeRef* tr) {
    const char* name = ResolveTypeRef(cm, tr);
    const char* iface;
    if (cm->sh->knownClassNames == NULL || fcDictHas(cm->sh->knownClassNames, name) || (tr->typeArgs && tr->typeArgs->count > 0)) return name;
    iface = fcTrResolveBaseName(CC_, tr, fcKnownOf(cm, fcKnownInterface));
    return fcDictHas(cm->sh->refParams->interfaceNames, iface) ? iface : name;
}
static const char* ResolveNewClassName(FcComp* cm, FcNewExpr* ne) {
    if (cm->sh->knownClassNames != NULL) return fcResolveNewTarget(CC_, ne->classRef, ne->typeArgs ? ne->typeArgs->count : 0, fcKnownOf(cm, fcKnownClass));
    return ne->classRef->baseName;
}

/* ---- Compile ---- */
static void CompileStmt(FcComp* cm, FcStmt* stmt);
static void CompileExpr(FcComp* cm, FcExpr* expr);
static void EmitLocalGuard(FcComp* cm, FcTypeRef* type, const char* what, bool aliveOnly, bool computed, bool unitless);
static void EmitLoadConst(FcComp* cm, FcConst* v);
static FcDict* CompileClasses(FcComp* cm, FcList* program);
static FcList* StaticInitOrder(FcComp* cm, FcDict* classes, FcDict* deps);

typedef struct FcStaticInit { FcRtClass* cls; const char* field; FcProto* init; } FcStaticInit;

/* fcCompile; globalJobsDefault: `"globalJobs"` of fire.native.json (the default when the program says nothing), -1: none */
static const char* InterfaceRelationText(FcComp* cm, FcInterfaceDecl* id, const char* variance);
static FcCompiled* fcCompileJobs(FcCtx* c, FcList* program, FcResolveResult* rr, FcNatives* natives, bool classMeta, int globalJobsForced, int globalJobsDefault);
static FcCompiled* fcCompileWith(FcCtx* c, FcList* program, FcResolveResult* rr, FcNatives* natives, bool classMeta, int globalJobsDefault) {
    return fcCompileJobs(c, program, rr, natives, classMeta, -1, globalJobsDefault);
}
/* (globalJobsForced: the command line, then the project - `settings.globalJobs`; -1: the source decides) */
static FcCompiled* fcCompileJobs(FcCtx* c, FcList* program, FcResolveResult* rr, FcNatives* natives, bool classMeta, int globalJobsForced, int globalJobsDefault) {
    FcCompShared* sh = (FcCompShared*)fcAlloc(c, sizeof *sh);
    FcComp* compiler;
    FcDict* classes;
    FcCompiled* compiled;
    FcList* order;
    int i, k, globalJobs = -1;
    FcStmt* endWait = NULL;
    SkipCtx* skip;
    sh->c = c;
    sh->rr = rr;
    sh->refs = rr->references;
    sh->natives = natives;
    sh->errors = fcListNew(c);
    sh->refParams = fcRefParamsBuild(c, rr->classes);
    sh->enumTypes = fcDictNew(c, FC_KEY_STR);
    sh->classMeta = classMeta || fcLinkClassMeta;
    sh->globalSlotCount = rr->noShadowGlobals ? 0 : rr->globalSlotCount;
    sh->rawTreeLambdas = fcDictNew(c, FC_KEY_PTR);
    sh->rawTreeValues = fcDictNew(c, FC_KEY_PTR);
    sh->bitsOf = rr->bitsOf;
    sh->noOverloadHints = getenv("FIRE_NO_OVERLOAD_HINTS") && strcmp(getenv("FIRE_NO_OVERLOAD_HINTS"), "1") == 0;
    sh->anchorAtRunTime = getenv("FIRE_ANCHOR_AT_RUNTIME") && strcmp(getenv("FIRE_ANCHOR_AT_RUNTIME"), "1") == 0;
    compiler = fcCompNew(sh, NULL);
    compiler->isTopLevelCode = true;
    classes = CompileClasses(compiler, program);

    for (i = 0; i < program->count; i++) if (((FcStmt*)program->items[i])->kind == SK_GlobalJobsDirective) globalJobs = ((FcGlobalJobsDirective*)program->items[i])->mode;
    if (globalJobsForced >= 0) globalJobs = globalJobsForced;
    if (globalJobs < 0) globalJobs = globalJobsDefault >= 0 ? globalJobsDefault : GJM_Safepoints;
    if (globalJobs != GJM_Safepoints) { fcChunkOp(c, compiler->chunk, OP_SetAutoSync); fcChunkByte(c, compiler->chunk, globalJobs); }
    for (i = 0; i < program->count; i++) {
        FcStmt* s = (FcStmt*)program->items[i];
        if (s->kind != SK_TimeoutDirective) continue;
        skip = SkipBegin(compiler, RP_None, 0);
        CompileExpr(compiler, ((FcTimeoutDirective*)s)->value);
        fcChunkOp(c, compiler->chunk, OP_SetTimeout);
        SkipStop(compiler, skip); SkipTo(compiler, skip);
    }
    for (i = 0; i < program->count; i++) if (((FcStmt*)program->items[i])->kind == SK_EndWaitDirective) endWait = (FcStmt*)program->items[i];
    if (endWait) {
        skip = SkipBegin(compiler, RP_None, 0);
        CompileExpr(compiler, ((FcEndWaitDirective*)endWait)->value);
        fcChunkOp(c, compiler->chunk, OP_SetEndWait);
        SkipStop(compiler, skip); SkipTo(compiler, skip);
    }

    order = StaticInitOrder(compiler, classes, rr->staticInitDeps);
    for (i = 0; i < order->count; i++) {
        FcStaticInit* si = (FcStaticInit*)order->items[i];
        int protoIdx = fcChunkAddProto(c, compiler->chunk, si->init);
        skip = SkipBegin(compiler, RP_None, 0);   /* (a first value that does not fit: the field stays as it is) */
        EmitLoadConst(compiler, fcMakeUndefined(c));
        fcChunkOp(c, compiler->chunk, OP_CallProtoWithThis);
        E_u16(compiler, protoIdx);
        fcChunkByte(c, compiler->chunk, 0);
        EmitWidthIfNeeded(compiler, FieldStoreWidth(compiler, si->field), fcRpFieldUnit(compiler, si->field));
        fcChunkOp(c, compiler->chunk, OP_SetStaticFieldOnInit);
        E_u16(compiler, E_str(compiler, si->cls->name));
        E_u16(compiler, E_str(compiler, si->field));
        SkipStop(compiler, skip); SkipTo(compiler, skip);
    }

    for (i = 0; i < program->count; i++) {
        FcStmt* stmt = (FcStmt*)program->items[i];
        compiler->topLevelSourceIndex = stmt->source;
        CompileStmt(compiler, stmt);
    }
    fcChunkOp(c, compiler->chunk, OP_Halt);

    if (sh->errors->count > 0) {
        FcList* list = fcListNew(c);
        for (i = 0; i < sh->errors->count; i++) {
            FcCompError* e = (FcCompError*)sh->errors->items[i];
            FcError* x = (FcError*)fcAlloc(c, sizeof *x);
            x->kind = FC_ERR_COMPILE; x->message = e->message; x->line = e->line; x->source = e->source;
            fcListAdd(c, list, x);
        }
        c->err.kind = FC_ERR_COMPILE;
        c->err.line = ((FcCompError*)sh->errors->items[0])->line;
        c->err.column = 0;
        c->err.file = NULL;
        c->err.message = ((FcCompError*)sh->errors->items[0])->message;
        c->err.source = -1;
        c->err.list = list;
        fcRethrow(c);
    }

    compiled = (FcCompiled*)fcAlloc(c, sizeof *compiled);
    compiled->topLevel = compiler->chunk;
    compiled->classes = classes;
    compiled->externNames = fcListNew(c);
    compiled->externSigs = fcListNew(c);
    FC_DICT_EACH(rr->externs, e) {
        FcExternDecl* ed = (FcExternDecl*)e->value;
        FcExternSig* sig = (FcExternSig*)fcAlloc(c, sizeof *sig);
        sig->libName = ed->libName;
        sig->paramTypes = fcListNew(c);
        for (k = 0; k < ed->params->count; k++) {
            FcLambdaParam* p = (FcLambdaParam*)ed->params->items[k];
            FcTypeRef* t = p->type;
            if (ed->inlineC != NULL && p->type != NULL && p->arrayRanks->count > 0) { t = fcTrCopy(c, p->type); t->arrayRank = p->arrayRanks->count; }
            fcListAdd(c, sig->paramTypes, t);
        }
        sig->returnType = ed->returnType;
        sig->inlineC = ed->inlineC;
        if (ed->inlineC != NULL) { sig->paramNames = fcListNew(c); for (k = 0; k < ed->params->count; k++) fcListAdd(c, sig->paramNames, (void*)((FcLambdaParam*)ed->params->items[k])->name); }
        sig->inlineLine = fcLineOrigin(c, ed->h.source, ed->inlineLine, &sig->inlineSource, NULL);   /* (`#line` of its C: the line of its file) */
        sig->displayName = ed->displayName;
        fcListAdd(c, compiled->externNames, (void*)e->key);
        fcListAdd(c, compiled->externSigs, sig);
    }
    compiled->enums = fcListNew(c);
    FC_DICT_EACH(sh->enumTypes, e) fcListAdd(c, compiled->enums, e->value);
    compiled->resources = fcListNew(c);
    compiled->customUnits = fcListNew(c);
    for (i = 0; i < program->count; i++)
        if (((FcStmt*)program->items[i])->kind == SK_InterfaceDecl) {
            FcInterfaceDecl* id = (FcInterfaceDecl*)program->items[i];
            char text[64];
            bool declared = false;
            for (k = 0; id->typeParams && k < id->typeParams->count && k < (int)sizeof text - 1; k++) {
                int v = ((FcTypeParam*)id->typeParams->items[k])->variance;
                text[k] = v == 1 ? '+' : v == 2 ? '-' : '=';
                if (v) declared = true;
            }
            text[k] = 0;
            if (!declared && (!id->baseRefs || id->baseRefs->count == 0)) continue;
            if (compiled->variances == NULL) compiled->variances = fcListNew(c);
            fcListAdd(c, compiled->variances, (void*)id->name);
            fcListAdd(c, compiled->variances, (void*)InterfaceRelationText(compiler, id, text));
        }
    compiled->typesHold = rr->typeNotes != NULL;
    compiled->usesResume = rr->resumeTypes != NULL;
    return compiled;
}

/* StaticInitOrder */
static FcList* StaticInitOrder(FcComp* cm, FcDict* classes, FcDict* deps) {
    FcCtx* c = CC_;
    FcList* all = fcListNew(c);
    FcList* order = fcListNew(c);
    FcDict* position;
    int* waitingFor;
    FcList** dependents;
    bool* done;
    bool* ready;
    int i, k, n;
    FC_DICT_EACH(classes, e) {
        FcRtClass* rc = (FcRtClass*)e->value;
        for (i = 0; i < rc->staticFieldNames->count; i++) {
            FcStaticInit* si = (FcStaticInit*)fcAlloc(c, sizeof *si);
            si->cls = rc; si->field = (const char*)rc->staticFieldNames->items[i]; si->init = (FcProto*)rc->staticFieldInits->items[i];
            fcListAdd(c, all, si);
        }
    }
    if (!deps || fcDictCount(deps) == 0) return all;
    n = all->count;
    position = fcDictNew(c, FC_KEY_STR);
    for (i = 0; i < n; i++) { FcStaticInit* si = (FcStaticInit*)all->items[i]; fcDictAdd(position, fcFmt(c, "%s\x01%s", si->cls->name, si->field), FC_IVAL(i)); }
    waitingFor = (int*)fcAlloc(c, sizeof(int) * (size_t)(n + 1));
    dependents = (FcList**)fcAlloc(c, sizeof(FcList*) * (size_t)(n + 1));
    done = (bool*)fcAlloc(c, (size_t)(n + 1));
    ready = (bool*)fcAlloc(c, (size_t)(n + 1));
    memset(waitingFor, 0, sizeof(int) * (size_t)(n + 1));
    memset(dependents, 0, sizeof(FcList*) * (size_t)(n + 1));
    memset(done, 0, (size_t)(n + 1));
    memset(ready, 0, (size_t)(n + 1));
    for (i = 0; i < n; i++) {
        FcStaticInit* si = (FcStaticInit*)all->items[i];
        FcList* needs = (FcList*)fcDictGet(deps, fcFmt(c, "%s\x01%s", si->cls->name, si->field));
        FcDict* distinct;
        if (!needs) continue;
        distinct = fcDictNew(c, FC_KEY_STR);
        for (k = 0; k < needs->count; k++) {
            void* jv;
            int j;
            if (!fcSetAdd(distinct, needs->items[k])) continue;
            if (fcDictTry(position, needs->items[k], &jv) && (j = FC_VALI(jv)) != i) {
                waitingFor[i]++;
                if (!dependents[j]) dependents[j] = fcListNew(c);
                fcListAdd(c, dependents[j], FC_IVAL(i));
            }
        }
    }
    for (i = 0; i < n; i++) if (waitingFor[i] == 0) ready[i] = true;
    while (order->count < n) {
        int next = -1;
        for (i = 0; i < n; i++) if (ready[i]) { next = i; break; }
        if (next < 0) for (i = 0; i < n; i++) if (!done[i]) { next = i; break; }
        ready[next] = false;
        if (done[next]) continue;
        done[next] = true;
        fcListAdd(c, order, all->items[next]);
        if (dependents[next])
            for (k = 0; k < dependents[next]->count; k++) {
                int d = FC_VALI(dependents[next]->items[k]);
                if (--waitingFor[d] == 0 && !done[d]) ready[d] = true;
            }
    }
    FC_DICT_EACH(classes, e) {
        FcRtClass* rc = (FcRtClass*)e->value;
        if (rc->staticFieldNames->count < 2) continue;
        rc->staticFieldNames = fcListNew(c);
        rc->staticFieldInits = fcListNew(c);
        for (i = 0; i < order->count; i++) {
            FcStaticInit* si = (FcStaticInit*)order->items[i];
            if (si->cls != rc) continue;
            fcListAdd(c, rc->staticFieldNames, (void*)si->field);
            fcListAdd(c, rc->staticFieldInits, si->init);
        }
    }
    return order;
}

/* ---- classes ---- */
/* ConstantJson: the JSON text of an attribute argument the compiler knows, NULL for none */
static void fcJsonEsc(FcBuf* b, const char* s);
static const char* fcJsonDouble(FcCtx* c, double d);
static const char* ConstantJson(FcComp* cm, FcExpr* expr) {
    FcCtx* c = CC_;
    const FcBitPattern* pattern = cm->sh->rr->bitPatterns ? (const FcBitPattern*)fcDictGet(cm->sh->rr->bitPatterns, expr) : NULL;
    if (pattern != NULL) return fcFmt(c, "{\"i\":%" PRId64 "}", pattern->value);
    if (expr->kind == EK_LiteralExpr) {
        const FcValue* v = &((FcLiteralExpr*)expr)->value;
        bool unitless = v->unitv ? fcUIsUnitless(v->unitv) : v->unit == NULL;
        if (v->kind == VK_Int && unitless) return fcFmt(c, "{\"i\":%" PRId64 "}", v->i);
        if (v->kind == VK_Float && unitless) return fcFmt(c, "{\"f\":%s}", fcJsonDouble(c, v->f));
        if (v->kind == VK_String) { FcBuf b = {0}; fcBufStr(&b, "{\"s\":"); fcJsonEsc(&b, v->s); fcBufChar(&b, '}'); return fcBufDone(c, &b); }
        if (v->kind == VK_Bool) return v->b ? "{\"b\":true}" : "{\"b\":false}";
        return NULL;
    }
    if (expr->kind == EK_UnaryExpr && ((FcUnaryExpr*)expr)->op == UOP_Negate && ((FcUnaryExpr*)expr)->operand->kind == EK_LiteralExpr) {
        const FcValue* v = &((FcLiteralExpr*)((FcUnaryExpr*)expr)->operand)->value;
        bool unitless = v->unitv ? fcUIsUnitless(v->unitv) : v->unit == NULL;
        if (unitless && v->kind == VK_Int) return fcFmt(c, "{\"i\":%" PRId64 "}", -v->i);
        if (unitless && v->kind == VK_Float) return fcFmt(c, "{\"f\":%s}", fcJsonDouble(c, -v->f));
        return NULL;
    }
    if (expr->kind == EK_ArrayLiteralExpr) {
        FcList* el = ((FcArrayLiteralExpr*)expr)->elements;
        FcBuf b = {0};
        int i;
        fcBufStr(&b, "{\"a\":[");
        for (i = 0; i < el->count; i++) {
            const char* item = ConstantJson(cm, (FcExpr*)el->items[i]);
            if (!item) { fcBufFree(&b); return NULL; }
            if (i) fcBufChar(&b, ',');
            fcBufStr(&b, item);
        }
        fcBufStr(&b, "]}");
        return fcBufDone(c, &b);
    }
    if (expr->kind == EK_RangeExpr) {
        FcRangeExpr* range = (FcRangeExpr*)expr;
        const char* from = ConstantJson(cm, range->from);
        const char* to = ConstantJson(cm, range->to);
        int64_t a, b, nn;
        FcBuf o = {0};
        if (!from || !to || strncmp(from, "{\"i\":", 5) != 0 || strncmp(to, "{\"i\":", 5) != 0) return NULL;
        a = strtoll(from + 5, NULL, 10); b = strtoll(to + 5, NULL, 10);
        if ((b - a < 0 ? a - b : b - a) > 10000) return NULL;
        fcBufStr(&o, "{\"a\":[");
        for (nn = a; a <= b ? nn <= b : nn >= b; nn += a <= b ? 1 : -1) { if (nn != a) fcBufChar(&o, ','); fcBufFmt(&o, "{\"i\":%" PRId64 "}", nn); }
        fcBufStr(&o, "]}");
        return fcBufDone(c, &o);
    }
    return NULL;
}

/* TypeText */
static const char* TypeText(FcComp* cm, const FcTypeRef* type, int extraArrayRank) {
    FcBuf b = {0};
    int i;
    if (type == NULL || fcTrIsInferred(type)) return "";
    if (type->lambdaSignature && type->lambdaSignature->isSelector) {
        const FcLambdaSignature* sel = type->lambdaSignature;
        fcBufFmt(&b, "lambda %s<", sel->selectorKind);
        for (i = 0; sel->paramTypeNames && i < sel->paramTypeNames->count; i++) { if (i) fcBufStr(&b, ", "); fcBufStr(&b, (const char*)sel->paramTypeNames->items[i]); }
        fcBufChar(&b, '>');
    } else { fcBufStr(&b, ""); fcTrText(&b, type); }
    for (i = 0; i < type->arrayRank + extraArrayRank; i++) fcBufStr(&b, "[]");
    return fcBufDone(CC_, &b);
}
static const char* AccessText(int access) { return access == ACC_Private ? "private" : access == ACC_Protected ? "protected" : "public"; }

static const char* JsonTypeText(FcComp* cm, const FcTypeRef* type, int extraArrayRank, FcClassDecl* owner);
/* (a type argument, a field `T v`: `defined int` is "!int", `undefined T` "?$0" - as TypeArgText writes them) */
static const char* JsonTypeArgText(FcComp* cm, const FcTypeRef* type, FcClassDecl* owner) {
    const char* text = JsonTypeText(cm, type, 0, owner);
    if (type->frozen && type->arrayRank > 0 && text[0]) {   /* (each frozen rank has its mark: "int~[]") */
        FcBuf b = {0};
        int i;
        fcBufPut(&b, text, strlen(text) - 2 * (size_t)type->arrayRank);
        for (i = 0; i < type->arrayRank; i++) fcBufStr(&b, i < type->arrayRank - type->plainRanks ? "~[]" : "[]");
        fcChunkUseFeature(CH_, FC_LEVEL_FrozenArrays);
        text = fcBufDone(CC_, &b);
    }
    if (!text[0] || (!type->nonNull && !(type->mayUndef && text[0] == '$'))) return text;
    if (type->arrayRank > 0) return DefinedArrayText(cm, text);
    fcChunkUseFeature(CH_, FC_LEVEL_DefinedTypeArgs);
    return fcFmt(CC_, "%c%s", type->nonNull ? '!' : '?', text);
}
/* JsonTypeText */
static const char* JsonTypeText(FcComp* cm, const FcTypeRef* type, int extraArrayRank, FcClassDecl* owner) {
    FcCtx* c = CC_;
    FcBuf ab = {0};
    const char* arrays;
    const char* b;
    const char* name;
    FcEnumType* enumType;
    bool isClass, isInterface;
    int i, k;
    if (type == NULL || fcTrIsInferred(type) || type->lambdaSignature != NULL || type->pointerDepth > 0) return "";
    fcBufStr(&ab, "");
    for (i = 0; i < type->arrayRank + extraArrayRank; i++) fcBufStr(&ab, "[]");
    arrays = fcBufDone(c, &ab);
    b = streq0(type->baseName, "int") && type->bitWidth == 8 && type->isUnsigned ? "byte" : type->baseName;
    if (type->typeArgs == NULL && owner && owner->typeParams && (k = fcTypeParamIndex(owner->typeParams, b)) >= 0) return fcFmt(c, "$%d%s", k, arrays);
    {
        static const char* const plain[] = { "int", "float", "bool", "char", "string", "byte", "word", "class", "int8", "int16", "int32", "int64", "uint8", "uint16",
            "uint32", "uint64", "float32", "float64" };
        for (i = 0; i < (int)(sizeof plain / sizeof plain[0]); i++) if (streq0(b, plain[i])) {
            if (type->bitWidth > 0 && (streq0(b, "int") || streq0(b, "float"))) {   /* ("int[16]": the reader checks the width) */
                fcChunkUseFeature(CH_, FC_LEVEL_Overflows);
                b = fcFmt(c, "%s[%s%d]", b, type->isUnsigned ? "u" : "", type->bitWidth);
            }
            if (type->unit == NULL || streq0(type->unit, "unitless") || !(fcStartsWith(b, "int") || fcStartsWith(b, "float"))) return fcFmt(c, "%s%s", b, arrays);
            fcChunkUseFeature(CH_, FC_LEVEL_ValueUnits);   /* ("int:cm", "int:any", "float:any m[]": the reader checks the unit a text gives) */
            return fcFmt(c, "%s:%s%s", b, type->unit, arrays);
        }
    }
    if (streq0(b, "any")) return arrays[0] ? fcFmt(c, "any%s", arrays) : "";
    /* (over the classes, the interfaces and the enums at once, as the type checker finds the type: `Style` in namespace UI is UI.Style and `Left` a class of the
     * library, also when the program or an import has an enum App.Style, App.Left - else the interface of a module depended on the program; a name that is
     * no type where it stands: an enum of that name in any namespace) */
    if (type->typeArgs == NULL) {
        const char* known = ResolveAnyTypeName(cm, type);
        enumType = fcKnownAnyType(cm, known) ? (FcEnumType*)fcDictGet(cm->sh->enumTypes, known) : EnumTypeNamed(cm, known);
        if (enumType != NULL) return fcFmt(c, "%s%s", enumType->name, arrays);
    }
    if (cm->sh->knownClassNames == NULL) return "";
    name = ResolveTypeRef(cm, type);
    isClass = fcDictHas(cm->sh->knownClassNames, name);
    isInterface = !isClass && fcDictHas(cm->sh->refParams->interfaceNames, fcTrResolveBaseName(c, type, fcKnownOf(cm, fcKnownInterface)));
    if (!isClass && !isInterface) return arrays[0] ? fcFmt(c, "any%s", arrays) : "";
    if (isInterface) name = fcTrResolveBaseName(c, type, fcKnownOf(cm, fcKnownInterface));
    if (type->typeArgs && type->typeArgs->count > 0) {
        FcBuf nb = {0};
        fcBufStr(&nb, fcPlainName(c, name));
        fcBufChar(&nb, '<');
        for (i = 0; i < type->typeArgs->count; i++) { if (i) fcBufChar(&nb, ','); fcBufStr(&nb, JsonTypeArgText(cm, (const FcTypeRef*)type->typeArgs->items[i], owner)); }
        fcBufChar(&nb, '>');
        name = fcBufDone(c, &nb);
    }
    return fcFmt(c, "%s%s", name, arrays);
}

static FcAttributeMeta* FlagAttribute(FcComp* cm, FcAttributeDecl* a);
/* AttributeMetas */
static FcList* AttributeMetas(FcComp* cm, FcList* attributes) {
    FcList* r;
    int i, k;
    if (!attributes || attributes->count == 0) return NULL;
    r = fcListNew(CC_);
    for (i = 0; i < attributes->count; i++) {
        FcAttributeDecl* a = (FcAttributeDecl*)attributes->items[i];
        FcAttributeMeta* m = FlagAttribute(cm, a);
        if (!m) {
            FcBuf b = {0};
            m = (FcAttributeMeta*)fcAlloc(CC_, sizeof *m);
            m->name = a->name;
            m->argTexts = fcListCopy(CC_, a->argTexts);
            fcBufChar(&b, '[');
            for (k = 0; k < a->args->count; k++) {
                const char* j = ConstantJson(cm, (FcExpr*)a->args->items[k]);
                if (k) fcBufChar(&b, ',');
                fcBufStr(&b, j ? j : "null");
            }
            fcBufChar(&b, ']');
            m->argsJson = fcBufDone(CC_, &b);
        }
        fcListAdd(CC_, r, m);
    }
    return r;
}
static const char* DottedText(FcComp* cm, FcExpr* e) {
    if (e->kind == EK_IdentifierExpr) return ((FcIdentifierExpr*)e)->name;
    if (e->kind == EK_MemberExpr) {
        const char* left = DottedText(cm, ((FcMemberExpr*)e)->target);
        return left ? fcFmt(CC_, "%s.%s", left, ((FcMemberExpr*)e)->name) : NULL;
    }
    return NULL;
}
static bool fcEnumMatches(const FcEnumType* et, const char* name) {
    size_t n = strlen(et->name), m = strlen(name);
    return streq0(et->name, name) || (n > m && et->name[n - m - 1] == '.' && strcmp(et->name + n - m, name) == 0);
}
static FcAttributeMeta* FlagAttribute(FcComp* cm, FcAttributeDecl* a) {
    FcEnumType* type = EnumTypeNamed(cm, a->name);
    int64_t value = 0;
    int i, k;
    FcAttributeMeta* m;
    if (!type || !type->isFlags) return NULL;
    for (i = 0; i < a->args->count; i++) {
        FcExpr* arg = (FcExpr*)a->args->items[i];
        const char* flag = NULL;
        int found = -1;
        if (arg->kind == EK_IdentifierExpr) flag = ((FcIdentifierExpr*)arg)->name;
        else if (arg->kind == EK_MemberExpr) {
            FcMemberExpr* me = (FcMemberExpr*)arg;
            const char* dotted;
            if ((me->target->kind == EK_IdentifierExpr || me->target->kind == EK_MemberExpr) && fcEnumMatches(type, (dotted = DottedText(cm, me->target)) ? dotted : "")) flag = me->name;
        }
        for (k = 0; flag && k < type->names->count; k++) if (streq0((const char*)type->names->items[k], flag)) { found = k; break; }
        if (flag == NULL || found < 0)
            fcCompError(cm, a->line, fcFmt(CC_, "'%s' is not a flag of '%s' (attribute '[%s ...]')", (const char*)a->argTexts->items[i], type->name, a->name));
        value |= *(int64_t*)type->values->items[found];
    }
    m = (FcAttributeMeta*)fcAlloc(CC_, sizeof *m);
    m->name = type->name;
    m->argTexts = fcListCopy(CC_, a->argTexts);
    m->argsJson = fcFmt(CC_, "[{\"i\":%" PRId64 "}]", value);
    return m;
}

/* InterfaceClosure */
typedef struct FcIfaceKnown { FcDict* interfaces; } FcIfaceKnown;
static bool fcKnownIface(void* self, const char* n) { return fcDictHas(((FcIfaceKnown*)self)->interfaces, n); }
static FcList* CompilerInterfaceClosure(FcCtx* c, const char* name, FcDict* interfaces) {
    FcList* result = fcListNew(c);
    FcList* pending = fcListNew(c);
    FcIfaceKnown ik;
    FcKnown known;
    ik.interfaces = interfaces;
    known.fn = fcKnownIface; known.self = &ik;
    fcListAdd(c, pending, (void*)name);
    while (pending->count > 0) {
        const char* n = (const char*)pending->items[--pending->count];
        FcInterfaceDecl* id;
        int i;
        if (fcListHasStr(result, n)) continue;
        fcListAdd(c, result, (void*)n);
        if (!(id = (FcInterfaceDecl*)fcDictGet(interfaces, n))) continue;
        if (!id->baseRefs) continue;
        for (i = id->baseRefs->count - 1; i >= 0; i--) {
            FcTypeRef* b = (FcTypeRef*)id->baseRefs->items[i];
            fcListAdd(c, pending, (void*)(b->typeArgCount == 0 ? fcTrResolveBaseName(c, b, known) : fcResolveNewTarget(c, b, b->typeArgCount, known)));
        }
    }
    return result;
}

static void fcMetaAddParams(FcComp* cm, FcMemberMeta* m, FcList* parms) {
    int i;
    for (i = 0; i < parms->count; i++) {
        FcLambdaParam* p = (FcLambdaParam*)parms->items[i];
        fcListAdd(CC_, m->paramNames, (void*)p->name);
        fcListAdd(CC_, m->paramTypes, (void*)TypeText(cm, p->type, p->arrayRanks->count));
    }
}
static FcList* fcOrEmpty(FcComp* cm, FcList* l) { return l ? l : fcListNew(CC_); }

static FcClassMeta* BuildClassMeta(FcComp* cm, FcClassDecl* cd) {
    FcClassMeta* meta = (FcClassMeta*)fcAlloc(CC_, sizeof *meta);
    int i;
    meta->members = fcListNew(CC_); meta->baseNames = fcListNew(CC_); meta->declaredInterfaces = fcListNew(CC_);
    meta->attributes = fcOrEmpty(cm, AttributeMetas(cm, cd->attributes));
    if (cd->baseRefs) for (i = 0; i < cd->baseRefs->count; i++) fcListAdd(CC_, meta->baseNames, (void*)((FcTypeRef*)cd->baseRefs->items[i])->baseName);
    for (i = 0; i < cd->members->count; i++) {
        FcStmt* member = (FcStmt*)cd->members->items[i];
        FcMemberMeta* m;
        switch (member->kind) {
            case SK_FieldDecl: {
                FcFieldDecl* f = (FcFieldDecl*)member;
                const char* unit = f->type ? fcTrRequiredUnit(f->type) : NULL;
                m = fcMemberMetaNew(CC_);
                m->name = f->name; m->kind = "field"; m->typeName = TypeText(cm, f->type, f->arrayRanks->count); m->access = AccessText(f->access);
                m->isStatic = f->isStatic; m->isReadonly = f->isReadonly; m->unit = unit ? unit : "";
                m->attributes = fcOrEmpty(cm, AttributeMetas(cm, f->attributes));
                fcListAdd(CC_, meta->members, m);
                break;
            }
            case SK_PropertyDecl: {
                FcPropertyDecl* pd = (FcPropertyDecl*)member;
                const char* unit = pd->type ? fcTrRequiredUnit(pd->type) : NULL;
                m = fcMemberMetaNew(CC_);
                m->name = pd->name; m->kind = "property"; m->typeName = TypeText(cm, pd->type, 0); m->access = AccessText(pd->access);
                m->isStatic = pd->isStatic; m->canRead = pd->getter != NULL; m->canWrite = pd->setter != NULL; m->unit = unit ? unit : "";
                m->attributes = fcOrEmpty(cm, AttributeMetas(cm, pd->attributes));
                fcListAdd(CC_, meta->members, m);
                break;
            }
            case SK_MethodDecl: {
                FcMethodDecl* md = (FcMethodDecl*)member;
                m = fcMemberMetaNew(CC_);
                m->name = md->name; m->kind = "method"; m->typeName = TypeText(cm, md->returnType, 0); m->access = AccessText(md->access); m->isStatic = md->isStatic;
                fcMetaAddParams(cm, m, md->params);
                m->attributes = fcOrEmpty(cm, AttributeMetas(cm, md->attributes));
                fcListAdd(CC_, meta->members, m);
                break;
            }
            case SK_ConstructorDecl: {
                FcConstructorDecl* ctor = (FcConstructorDecl*)member;
                m = fcMemberMetaNew(CC_);
                m->name = cd->name; m->kind = "constructor"; m->access = AccessText(ctor->access);
                fcMetaAddParams(cm, m, ctor->params);
                m->attributes = fcOrEmpty(cm, AttributeMetas(cm, ctor->attributes));
                fcListAdd(CC_, meta->members, m);
                break;
            }
            default: break;
        }
    }
    return meta;
}

static bool fcHasAttribute(FcList* attributes, const char* name) {
    int i;
    if (!attributes) return false;
    for (i = 0; i < attributes->count; i++) if (streq0(((FcAttributeDecl*)attributes->items[i])->name, name)) return true;
    return false;
}
static void MarkKeepAndSerializable(FcCtx* c, FcRtClass* rc, FcClassDecl* cd) {
    int i;
    rc->keep = fcHasAttribute(cd->attributes, "Keep") || fcHasAttribute(cd->attributes, "Remote") || fcHasAttribute(cd->attributes, "Page") || fcHasAttribute(cd->attributes, "Table")
        || fcHasAttribute(cd->attributes, "Driver") || fcHasAttribute(cd->attributes, "Migration");
    if (fcHasAttribute(cd->attributes, "NotSerializable")) rc->notSerializable = true;
    rc->noCopy = fcHasAttribute(cd->attributes, "NoCopy");
    for (i = 0; i < cd->members->count; i++) {
        FcStmt* member = (FcStmt*)cd->members->items[i];
        const char* name = NULL;
        FcList* attributes = NULL;
        if (member->kind == SK_FieldDecl) { name = ((FcFieldDecl*)member)->name; attributes = ((FcFieldDecl*)member)->attributes; }
        else if (member->kind == SK_PropertyDecl) { name = ((FcPropertyDecl*)member)->name; attributes = ((FcPropertyDecl*)member)->attributes; }
        else if (member->kind == SK_MethodDecl) { name = ((FcMethodDecl*)member)->name; attributes = ((FcMethodDecl*)member)->attributes; }
        if (name && (fcHasAttribute(attributes, "Keep") || fcHasAttribute(attributes, "Remote"))) {
            if (!rc->keptMembers) rc->keptMembers = fcListNew(c);
            fcListAdd(c, rc->keptMembers, (void*)name);
        }
    }
}

static FcEnumType* fcEnumTypeOf(FcCtx* c, FcDict* interned, FcEnumDecl* ed) {
    FcList* names = fcListNew(c);
    FcList* values = fcListNew(c);
    FcDict* seen = fcDictNew(c, FC_KEY_STR);
    int64_t next = 0;
    int i;
    const char* key;
    FcEnumType* t;
    for (i = 0; i < ed->members->count; i++) {
        FcEnumMember* m = (FcEnumMember*)ed->members->items[i];
        int64_t value = m->valueExpr && m->valueExpr->kind == EK_LiteralExpr && ((FcLiteralExpr*)m->valueExpr)->value.kind == VK_Int ? ((FcLiteralExpr*)m->valueExpr)->value.i : next;
        next = value + 1;
        if (fcSetAdd(seen, m->name)) {
            int64_t* boxed = (int64_t*)fcAlloc(c, sizeof *boxed);
            *boxed = value;
            fcListAdd(c, names, (void*)m->name);
            fcListAdd(c, values, boxed);
        }
    }
    key = fcEnumKeyOf(c, ed->name, ed->isFlags, names, values);
    if ((t = (FcEnumType*)fcDictGet(interned, key)) != NULL) return t;
    t = (FcEnumType*)fcAlloc(c, sizeof *t);
    t->name = ed->name; t->isFlags = ed->isFlags; t->names = names; t->values = values; t->key = key;
    fcDictPut(interned, key, t);
    return t;
}

static void CompileClassBody(FcComp* cm, FcRtClass* rc);

/* The type arguments a class gives its interfaces (`class List<T> : IEnumerable<T>`: "$0"; `class IntIter : IEnumerator<int>`: "int"; through the bases of an
 * interface, `IChannel<T> : IChannelEnd<T, T>`, substituted) - what the check of a declaration of a generic interface compares at run time (DECISIONS Nachtrag
 * 19.12.2026 (3)). The first way to an interface counts. */
static FcList* InterfaceArgTexts(FcComp* cm, const FcTypeRef* ref, FcRtClass* owner) {
    FcList* texts;
    int k;
    if (!ref->typeArgs || ref->typeArgs->count == 0) return NULL;
    texts = fcListNew(CC_);
    for (k = 0; k < ref->typeArgs->count; k++) {
        const char* text = TypeArgText(cm, (const FcTypeRef*)ref->typeArgs->items[k], owner, NULL, k);
        if (text[0] == '$' && strchr(text, '@')) text = fcStrN(CC_, text, (size_t)(strchr(text, '@') - text));
        fcListAdd(CC_, texts, (void*)text);
    }
    return texts;
}
static void VisitInterfaceTypeArgs(FcComp* cm, FcRtClass* rc, const char* name, FcList* texts, FcDict* interfaceDecls, FcList* done) {
    FcInterfaceDecl* id;
    int at, i;
    for (at = 0; at < rc->interfaces->count; at++) if (streq0((const char*)rc->interfaces->items[at], name)) break;
    if (at == rc->interfaces->count || fcListHasStr(done, name)) return;
    fcListAdd(CC_, done, (void*)name);
    rc->interfaceTypeArgs->items[at] = texts;
    if (!(id = (FcInterfaceDecl*)fcDictGet(interfaceDecls, name)) || !id->baseRefs) return;
    {
        /* (the type parameters of the interface as those of a class, for TypeArgText) */
        FcClassDecl* fakeDecl = (FcClassDecl*)fcAlloc(CC_, sizeof *fakeDecl);
        FcRtClass* fake = fcRtClassNew(CC_, name, fakeDecl);
        FcKnown known;
        fakeDecl->typeParams = id->typeParams;
        known = fcKnownOf(cm, fcKnownClassOrInterface);
        for (i = 0; i < id->baseRefs->count; i++) {
            FcTypeRef* b = (FcTypeRef*)id->baseRefs->items[i];
            const char* bn = b->typeArgCount == 0 ? fcTrResolveBaseName(CC_, b, known) : fcResolveNewTarget(CC_, b, b->typeArgCount, known);
            FcList* own = InterfaceArgTexts(cm, b, fake);
            FcList* given = NULL;
            int k;
            if (own) {
                given = fcListNew(CC_);
                for (k = 0; k < own->count; k++) fcListAdd(CC_, given, (void*)fcTypeTextSubst(CC_, (const char*)own->items[k], texts));
            }
            VisitInterfaceTypeArgs(cm, rc, bn, given, interfaceDecls, done);
        }
    }
}
/* The text of an interface in the table of the program file (flag 32, TYPING 3.2 and 2): one character per type parameter ('=' none, '+' `out T`, '-' `in T`),
 * then - when it extends interfaces - \x05 and the interfaces it extends with the type arguments it gives them ("IEnumerable<$0>"), separated by \x06: what
 * the run time follows when an interface goes where an interface it extends is declared (`interface IB : IA`: an IB is an IA). */
static const char* InterfaceRelationText(FcComp* cm, FcInterfaceDecl* id, const char* variance) {
    FcBuf b = {0};
    int i, k;
    fcBufStr(&b, variance);
    if (id->baseRefs && id->baseRefs->count > 0) {
        FcClassDecl* fakeDecl = (FcClassDecl*)fcAlloc(CC_, sizeof *fakeDecl);
        FcRtClass* fake = fcRtClassNew(CC_, id->name, fakeDecl);
        FcKnown known = fcKnownOf(cm, fcKnownClassOrInterface);
        fakeDecl->typeParams = id->typeParams;
        fcBufChar(&b, '\x05');
        for (i = 0; i < id->baseRefs->count; i++) {
            FcTypeRef* br = (FcTypeRef*)id->baseRefs->items[i];
            const char* bn = br->typeArgCount == 0 ? fcTrResolveBaseName(CC_, br, known) : fcResolveNewTarget(CC_, br, br->typeArgCount, known);
            FcList* own = InterfaceArgTexts(cm, br, fake);
            if (i) fcBufChar(&b, '\x06');
            fcBufStr(&b, bn);
            if (own) {
                fcBufChar(&b, '<');
                for (k = 0; k < own->count; k++) { if (k) fcBufChar(&b, ','); fcBufStr(&b, (const char*)own->items[k]); }
                fcBufChar(&b, '>');
            }
        }
    }
    return fcBufDone(CC_, &b);
}
static void ComputeInterfaceTypeArgs(FcComp* cm, FcRtClass* rc, FcDict* interfaceDecls) {
    FcList* baseRefs = rc->decl ? rc->decl->baseRefs : NULL;
    FcList* done;
    FcKnown known;
    bool anyArgs = false;
    int i;
    if (!baseRefs || rc->interfaces->count == 0) return;
    rc->interfaceTypeArgs = fcListNew(CC_);
    for (i = 0; i < rc->interfaces->count; i++) fcListAdd(CC_, rc->interfaceTypeArgs, NULL);
    done = fcListNew(CC_);
    known = fcKnownOf(cm, fcKnownClassOrInterface);
    for (i = 0; i < baseRefs->count; i++) {
        FcTypeRef* b = (FcTypeRef*)baseRefs->items[i];
        const char* bn = b->typeArgCount == 0 ? fcTrResolveBaseName(CC_, b, known) : fcResolveNewTarget(CC_, b, b->typeArgCount, known);
        if (!fcDictHas(interfaceDecls, bn)) continue;
        VisitInterfaceTypeArgs(cm, rc, bn, InterfaceArgTexts(cm, b, rc), interfaceDecls, done);
    }
    for (i = 0; i < rc->interfaceTypeArgs->count; i++) if (rc->interfaceTypeArgs->items[i]) anyArgs = true;
    if (!anyArgs) rc->interfaceTypeArgs = NULL;
}

static bool fcIsReflectionHelper(const char* n) {
    return streq0(n, "Reflect") || streq0(n, "Type") || streq0(n, "Member") || streq0(n, "Selector") || streq0(n, "Attribute");
}

typedef struct FcClassKnown { FcDict* classes; FcDict* interfaceNames; } FcClassKnown;
static bool fcKnownBase(void* self, const char* n) {
    FcClassKnown* k = (FcClassKnown*)self;
    return streq0(n, "Exception") || fcDictHas(k->classes, n) || fcDictHas(k->interfaceNames, n);
}

static FcDict* CompileClasses(FcComp* cm, FcList* program) {
    FcCtx* c = CC_;
    FcDict* classes = fcDictNew(c, FC_KEY_STR);
    FcDict* interfaceNames = fcDictNew(c, FC_KEY_STR);
    FcDict* interfaceDecls = fcDictNew(c, FC_KEY_STR);
    FcList* baseRefOfClass = fcListNew(c);
    FcList* baseRefOfRef = fcListNew(c);
    FcDict* interned = fcDictNew(c, FC_KEY_STR);
    FcClassKnown ck;
    FcKnown known;
    int i, k;
    for (i = 0; i < program->count; i++)
        if (((FcStmt*)program->items[i])->kind == SK_EnumDecl) {
            FcEnumDecl* ed = (FcEnumDecl*)program->items[i];
            fcDictPut(cm->sh->enumTypes, ed->name, fcEnumTypeOf(c, interned, ed));
        }
    for (i = 0; i < program->count; i++) {
        FcStmt* stmt = (FcStmt*)program->items[i];
        FcClassDecl* cd;
        FcRtClass* rc;
        if (stmt->kind != SK_ClassDecl || ((FcClassDecl*)stmt)->ofInterface) continue;
        cd = (FcClassDecl*)stmt;
        rc = fcRtClassNew(c, cd->name, cd);
        fcDictPut(classes, cd->name, rc);
        MarkKeepAndSerializable(c, rc, cd);
        if (Reflection(cm) || cm->sh->classMeta) {
            rc->meta = BuildClassMeta(cm, cd);
            rc->isReflectionHelper = fcIsReflectionHelper(cd->name);
        }
    }
    for (i = 0; i < program->count; i++)
        if (((FcStmt*)program->items[i])->kind == SK_InterfaceDecl) {
            FcInterfaceDecl* id = (FcInterfaceDecl*)program->items[i];
            fcSetAdd(interfaceNames, id->name);
            fcDictAdd(interfaceDecls, id->name, id);
            /* (a method of an interface is a method: `x.Command(...)` on a value of the interface is a call of the method, also where no class of the
             * program implements it - a plugin calls the program's objects through the interfaces of a library - and some class has a lambda field
             * of that name (the prelude's Command); CallMethod calls a lambda field as well, GetField + Call misses a method) */
            if (id->methods) for (k = 0; k < id->methods->count; k++) fcSetAdd(cm->sh->refParams->methodNames, ((FcInterfaceMethodSig*)id->methods->items[k])->name);
            /* (a property with a lambda type: the same - only a plugin may implement the interface) */
            if (id->properties) for (k = 0; k < id->properties->count; k++) {
                FcInterfacePropertySig* pd = (FcInterfacePropertySig*)id->properties->items[k];
                if (pd->type != NULL && (pd->type->lambdaSignature != NULL || streq0(pd->type->baseName, "lambda") || streq0(pd->type->baseName, "any"))) fcSetAdd(cm->sh->refParams->lambdaFieldNames, pd->name);
            }
        }
    FC_DICT_EACH(interfaceNames, e) fcSetAdd(cm->sh->refParams->interfaceNames, e->key);
    for (i = 0; i < program->count; i++) if (((FcStmt*)program->items[i])->kind == SK_EnumDecl) fcSetAdd(cm->sh->refParams->enumNames, ((FcEnumDecl*)program->items[i])->name);
    ck.classes = classes; ck.interfaceNames = interfaceNames;
    known.fn = fcKnownBase; known.self = &ck;
    FC_DICT_EACH(classes, e) {
        FcRtClass* rc = (FcRtClass*)e->value;
        FcList* baseRefs = rc->decl->baseRefs;
        if (!baseRefs) continue;
        for (k = 0; k < baseRefs->count; k++) {
            FcTypeRef* baseRef = (FcTypeRef*)baseRefs->items[k];
            const char* n = baseRef->typeArgCount == 0 ? fcTrResolveBaseName(c, baseRef, known) : fcResolveNewTarget(c, baseRef, baseRef->typeArgCount, known);
            if (fcDictHas(interfaceNames, n)) {
                FcList* closure = CompilerInterfaceClosure(c, n, interfaceDecls);
                int j;
                for (j = 0; j < closure->count; j++) if (!fcListHasStr(rc->interfaces, (const char*)closure->items[j])) fcListAdd(c, rc->interfaces, closure->items[j]);
                if (rc->meta && !fcListHasStr(rc->meta->declaredInterfaces, n)) fcListAdd(c, rc->meta->declaredInterfaces, (void*)n);
                continue;
            }
            if (!streq0(n, "Exception") && !fcDictHas(classes, n)) continue;
            if (streq0(n, "Exception") && !fcDictHas(classes, n)) continue;
            if (rc->base != NULL) continue;
            rc->base = (FcRtClass*)fcDictGet(classes, n);
            fcListAdd(c, baseRefOfClass, rc);
            fcListAdd(c, baseRefOfRef, baseRef);
        }
    }
    FC_DICT_EACH(classes, e) {
        FcRtClass* rc = (FcRtClass*)e->value;
        FcDict* set = fcDictNew(c, FC_KEY_PTR);
        bool isActor = false;
        FcRtClass* walk;
        for (walk = rc; walk != NULL; walk = walk->base) {
            if (walk->decl->isActor) { isActor = true; break; }
            if (fcDictHas(set, walk)) { fcCompAddError(cm, "Circular class inheritance!", rc->decl->h.line, rc->decl->h.source); break; }
            fcSetAdd(set, walk);
        }
        rc->isActor = isActor;
        rc->isFrozen = rc->decl->isFrozen;
    }
    FC_DICT_EACH(classes, e) {
        FcRtClass* rc = (FcRtClass*)e->value;
        bool baseIsFrozen;
        if (rc->base == NULL) continue;
        baseIsFrozen = rc->base->decl ? rc->base->decl->isFrozen : rc->base->isFrozen;
        if (rc->decl->isFrozen && !baseIsFrozen)
            fcCompAddError(cm, fcFmt(c, "The frozen class '%s' cannot derive from the class '%s': a frozen class derives only from a frozen class.", rc->name, rc->base->name), rc->decl->h.line, rc->decl->h.source);
        else if (!rc->decl->isFrozen && baseIsFrozen)
            fcCompAddError(cm, fcFmt(c, "The class '%s' cannot derive from the frozen class '%s': only a frozen class derives from a frozen class.", rc->name, rc->base->name), rc->decl->h.line, rc->decl->h.source);
    }
    cm->sh->knownClassNames = fcDictNew(c, FC_KEY_STR);
    FC_DICT_EACH(classes, e) fcSetAdd(cm->sh->knownClassNames, e->key);
    for (i = 0; i < baseRefOfClass->count; i++) {
        FcRtClass* rc = (FcRtClass*)baseRefOfClass->items[i];
        FcTypeRef* baseRef = (FcTypeRef*)baseRefOfRef->items[i];
        if (baseRef->typeArgs && baseRef->typeArgs->count > 0) {
            rc->baseTypeArgs = fcListNew(c);
            for (k = 0; k < baseRef->typeArgs->count; k++) {
                const char* text = TypeArgText(cm, (const FcTypeRef*)baseRef->typeArgs->items[k], rc, rc->base->decl, k);
                if (text[0] == '$') text = fcStrN(c, text, (size_t)(strchr(text, '@') - text));
                fcListAdd(c, rc->baseTypeArgs, (void*)text);
            }
        }
    }
    FC_DICT_EACH(classes, e) ComputeInterfaceTypeArgs(cm, (FcRtClass*)e->value, interfaceDecls);
    FC_DICT_EACH(classes, e) CompileClassBody(cm, (FcRtClass*)e->value);
    return classes;
}

/* ComputeThisReads / CollectThisReads */
typedef struct FcThisReads { FcComp* cm; FcList* reads; FcDict* seen; } FcThisReads;
static void fcThisReadsVisit(void* self, FcNodeTag tag, void* node) {
    FcThisReads* t = (FcThisReads*)self;
    FcExpr* e;
    FcResolvedRef* r;
    if (tag != FN_EXPR) return;
    e = (FcExpr*)node;
    if (e->kind == EK_MemberExpr && ((FcMemberExpr*)e)->target->kind == EK_ThisExpr) {
        if (fcSetAdd(t->seen, ((FcMemberExpr*)e)->name)) fcListAdd(t->cm->c, t->reads, (void*)((FcMemberExpr*)e)->name);
    } else if (e->kind == EK_IdentifierExpr && (r = (FcResolvedRef*)fcDictGet(t->cm->sh->refs, e)) != NULL && r->kind == RR_ImplicitThisMember) {
        if (fcSetAdd(t->seen, ((FcIdentifierExpr*)e)->name)) fcListAdd(t->cm->c, t->reads, (void*)((FcIdentifierExpr*)e)->name);
    }
}
static void fcThisReadsAdd(FcComp* cm, FcDict* result, const char* key, FcBlockStmt* body) {
    FcThisReads t;
    FcList* known = (FcList*)fcDictGet(result, key);
    int i;
    t.cm = cm; t.reads = fcListNew(CC_); t.seen = fcDictNew(CC_, FC_KEY_STR);
    if (known) for (i = 0; i < known->count; i++) if (fcSetAdd(t.seen, known->items[i])) fcListAdd(CC_, t.reads, known->items[i]);
    fcWalkStmt((FcStmt*)body, fcThisReadsVisit, &t);
    fcDictPut(result, key, t.reads);
}
static FcDict* ComputeThisReads(FcComp* cm, FcClassDecl* decl) {
    FcDict* result = fcDictNew(CC_, FC_KEY_STR);
    int i;
    for (i = 0; i < decl->members->count; i++) {
        FcStmt* member = (FcStmt*)decl->members->items[i];
        if (member->kind == SK_MethodDecl && !((FcMethodDecl*)member)->isStatic) fcThisReadsAdd(cm, result, ((FcMethodDecl*)member)->name, ((FcMethodDecl*)member)->body);
        else if (member->kind == SK_PropertyDecl && !((FcPropertyDecl*)member)->isStatic && ((FcPropertyDecl*)member)->getter)
            fcThisReadsAdd(cm, result, fcFmt(CC_, "get_%s", ((FcPropertyDecl*)member)->name), ((FcPropertyDecl*)member)->getter);
    }
    return result;
}

static FcProto* CompileFieldInitProto(FcComp* cm, FcRtClass* rc, FcTypeRef* type, FcExpr* initializer, bool isStatic, int line, FcList* arrayRanks, bool paramFirst);
static FcProto* CompileMethodProto(FcComp* cm, FcRtClass* rc, FcList* parms, FcBlockStmt* body, int access, bool isStatic, const char* returnUnit, FcList* typeParams,
    int accessor, FcTypeRef* returnType, const char* name, FcList* receiverWhere);
static FcProto* CompileConstructorProto(FcComp* cm, FcRtClass* rc, FcConstructorDecl* ctor, int access);
static void fcRelinkClassOwner(FcRtClass* rc);

static void fcRtAddMethod(FcCtx* c, FcRtClass* rc, const char* name, FcProto* proto) {
    FcList* overloads = (FcList*)fcDictGet(rc->methods, name);
    int i;
    if (!overloads) { overloads = fcListNew(c); fcDictPut(rc->methods, name, overloads); }
    for (i = 0; i < overloads->count; i++)
        if (fcSameSignature((FcProto*)overloads->items[i], proto))
            fcThrow(c, FC_ERR_NOTSUPPORTED, 0, 0, NULL, fcFmt(c, "Internal error: method '%s' with %d parameters was registered twice.", name, proto->paramCount));
    fcListAdd(c, overloads, proto);
}
static void fcRtAddConstructor(FcCtx* c, FcRtClass* rc, FcProto* proto) {
    int i;
    for (i = 0; i < rc->ctorArities->count; i++) if (FC_VALI(rc->ctorArities->items[i]) == proto->paramCount) break;
    if (i == rc->ctorArities->count) { fcListAdd(c, rc->ctorArities, FC_IVAL(proto->paramCount)); fcListAdd(c, rc->ctorProtos, proto); return; }
    {
        bool same = fcSameSignature((FcProto*)rc->ctorProtos->items[i], proto);
        int k;
        for (k = 0; !same && k < rc->extraConstructors->count; k++) same = fcSameSignature((FcProto*)rc->extraConstructors->items[k], proto);
        if (same) fcThrow(c, FC_ERR_NOTSUPPORTED, 0, 0, NULL, fcFmt(c, "Internal error: a constructor with %d parameters was registered twice.", proto->paramCount));
    }
    fcListAdd(c, rc->extraConstructors, proto);
}

/* one member of CompileClassBody (a restart point of its own) */
typedef struct FcPendingSpec { FcMethodDecl* decl; FcProto* proto; } FcPendingSpec;
static bool DeclaredInBase(const FcRtClass* rc, const char* field) {
    int i;
    for (rc = rc->base; rc; rc = rc->base)
        for (i = 0; rc->decl && i < rc->decl->members->count; i++) {
            const FcFieldDecl* fd = (const FcFieldDecl*)rc->decl->members->items[i];
            if (fd->h.kind == SK_FieldDecl && !fd->isStatic && streq0(fd->name, field)) return true;
        }
    return false;
}
static void fcCompileMember(FcComp* cm, FcRtClass* rc, FcStmt* member, FcList* ctorDecls, FcList* pendingSpecs) {
    FcCtx* c = CC_;
    switch (member->kind) {
        case SK_FieldDecl: {
            FcFieldDecl* declaredField = (FcFieldDecl*)member;
            FcFieldDecl* fd = declaredField;
            FcProto* fieldInit;
            FcFieldInfo* info;
            int arrayCode, classArray;
            const char* classArrayText = NULL;
            const char* unused = NULL;
            if (cm->sh->rr->derivedDefinedFields && fcDictHas(cm->sh->rr->derivedDefinedFields, declaredField) && !DeclaredInBase(rc, declaredField->name)) {
                fd = (FcFieldDecl*)fcNodeDup(c, declaredField, sizeof *declaredField);
                fd->type = fcTrCopy(c, declaredField->type);
                fd->type->nonNull = true;
            }
            fieldInit = CompileFieldInitProto(cm, rc, fd->type, fd->initializer, fd->isStatic, fd->h.line, fd->arrayRanks, fd->paramFirst);
            info = (FcFieldInfo*)fcAlloc(c, sizeof *info);
            info->access = fd->access;
            info->requiredUnit = fd->type ? fcUnitDemandOf(c, fd->type) : NULL;
            info->requiredKind = fd->arrayRanks->count == 0 ? fcDkOfStore(fd->type, fd->initializer) : 0;
            info->requiredType = fd->arrayRanks->count == 0 ? DeclaredTypeOf(cm, fd->type, rc) : NULL;
            if (info->requiredType == NULL && fd->arrayRanks->count == 0 && fd->type && fd->type->arrayRank == 0 && fd->type->pointerDepth == 0
                && fd->type->lambdaSignature && !fd->type->lambdaSignature->isExpression && !fd->type->lambdaSignature->isSelector) {
                /* (a lambda type: what comes through `any` is checked at the store, as the setter of a property checks it) */
                const char* arg = TypeArgText(cm, fd->type, rc, NULL, 0);
                if (arg[0] == '!') arg++;
                if (strchr(arg, '$')) arg = fcFmt(c, "lambda/%d", atoi(arg + 7));   /* (a type parameter in it: the number of its parameters) */
                if (fcStartsWith(arg, "lambda/")) { info->requiredType = fcDtOfLambdaTArg(c, arg); if (fd->type->nonNull) info->requiredType = fcDtNonNullOf(c, info->requiredType); }
            }
            arrayCode = fd->type ? fcTrArrayWidthCode(c, fd->type, fd->arrayRanks->count) : 0;
            if (arrayCode != 0 && (arrayCode & 0xFF) != AE_U8 && (arrayCode & 0xFF) != AE_Word) info->requiredArray = arrayCode & 0xFFFF;
            else if ((classArray = ClassArrayCode(cm, fd->type, fd->arrayRanks->count, rc, &unused)) != 0) info->requiredArray = classArray & 0xFFFF;
            else info->requiredArray = 0;
            info->requiredArrayType = ClassArrayCode(cm, fd->type, fd->arrayRanks->count, rc, &classArrayText) != 0 ? classArrayText : NULL;
            if (info->requiredArray != 0 && info->requiredArrayType == NULL && info->requiredUnit == NULL) info->requiredArrayType = fcArrayUnitDemandOf(c, fd->type);   /* (`int a[] : any`) */
            info->derivedDefined = fd != declaredField;
            if (!fd->isStatic && fd->arrayRanks->count == 1 && fd->type && fd->type->arrayRank == 0 && fd->type->pointerDepth == 0 && fd->type->typeArgs == NULL && fd->type->unit == NULL) {
                const char* arrayParam = BareTypeArgText(cm, fd->type, rc, NULL, 0);
                if (arrayParam[0] == '$' && !fcEndsWith(arrayParam, "@")) info->arrayOfParam = arrayParam;
            }
            info->isStatic = fd->isStatic;
            info->typeText = JsonTypeText(cm, fd->type, fd->arrayRanks->count, rc->decl);
            if (info->typeText[0] == '$' && fd->type->mayUndef && !fcEndsWith(info->typeText, "[]")) info->typeText = JsonTypeArgText(cm, fd->type, rc->decl);
            info->attributes = AttributeMetas(cm, fd->attributes);
            fcDictPut(rc->ownFieldInfo, fd->name, info);
            if (fd->isStatic) {
                fcListAdd(c, rc->staticFieldNames, (void*)fd->name);
                fcListAdd(c, rc->staticFieldInits, fieldInit);
                if (fd->isReadonly) { if (!rc->readonlyStatics) rc->readonlyStatics = fcDictNew(c, FC_KEY_STR); fcSetAdd(rc->readonlyStatics, fd->name); }
            } else { fcListAdd(c, rc->fieldNames, (void*)fd->name); fcListAdd(c, rc->fieldInits, fieldInit); }
            break;
        }
        case SK_MethodDecl: {
            FcMethodDecl* md = (FcMethodDecl*)member;
            FcProto* methodProto;
            FcPendingSpec* ps;
            cm->rawAdd = fcRawAddMethod(rc->decl, md);
            methodProto = CompileMethodProto(cm, rc, md->params, md->body, md->access, md->isStatic, md->returnType ? fcUnitDemandOf(c, md->returnType) : NULL, md->typeParams, 0,
                md->returnType, md->name, md->receiverWhere);
            fcRtAddMethod(c, rc, md->name, methodProto);
            if (md->specialization) { ps = (FcPendingSpec*)fcAlloc(c, sizeof *ps); ps->decl = md; ps->proto = methodProto; fcListAdd(c, pendingSpecs, ps); }
            break;
        }
        case SK_ConstructorDecl: fcListAdd(c, ctorDecls, member); break;
        case SK_DestructorDecl: rc->destructor = CompileMethodProto(cm, rc, fcListNew(c), ((FcDestructorDecl*)member)->body, ACC_Public, false, NULL, NULL, 0, NULL, NULL, NULL); break;
        case SK_PropertyDecl: {
            FcPropertyDecl* pd = (FcPropertyDecl*)member;
            if (pd->getter) {
                FcProto* getterProto = CompileMethodProto(cm, rc, fcListNew(c), pd->getter, pd->access, pd->isStatic, pd->type ? fcUnitDemandOf(c, pd->type) : NULL, NULL, 1, pd->type, pd->name, NULL);
                if (!pd->isStatic && !(pd->type && fcUnitDemandOf(c, pd->type)) && pd->getter->statements->count == 1) {
                    FcStmt* only = (FcStmt*)pd->getter->statements->items[0];
                    if (only->kind == SK_ReturnStmt && ((FcReturnStmt*)only)->value && ((FcReturnStmt*)only)->value->kind == EK_MemberExpr
                        && ((FcMemberExpr*)((FcReturnStmt*)only)->value)->target->kind == EK_ThisExpr)
                        getterProto->fieldGetterOf = ((FcMemberExpr*)((FcReturnStmt*)only)->value)->name;
                }
                fcRtAddMethod(c, rc, fcFmt(c, "get_%s", pd->name), getterProto);
            }
            if (pd->setter) {
                FcList* setterParams = fcListNew(c);
                FcLambdaParam* v = (FcLambdaParam*)fcAlloc(c, sizeof *v);
                v->name = "value"; v->type = pd->type; v->arrayRanks = fcListNew(c);
                fcListAdd(c, setterParams, v);
                fcRtAddMethod(c, rc, fcFmt(c, "set_%s", pd->name), CompileMethodProto(cm, rc, setterParams, pd->setter, pd->access, pd->isStatic, NULL, NULL, 2, NULL, NULL, NULL));
            }
            break;
        }
        default: break;
    }
}
/* (FcCtx.lastSourceOnly: the bodies of the other sources are not compiled) the member without its code */
static FcStmt* fcWithoutBody(FcComp* cm, FcRtClass* rc, FcStmt* member) {
    FcCtx* c = CC_;
    FcBlockStmt* none;
    /* (an error is collected under the source of the class or of the member: fcCompCollect, CurrentSourceIndex) */
    if (!c->lastSourceOnly || member->source >= c->lineSourceCount - 1 || rc->decl->h.source >= c->lineSourceCount - 1) return member;
    none = (FcBlockStmt*)fcAlloc(c, sizeof *none);
    none->h.kind = SK_BlockStmt; none->h.line = member->line; none->h.source = member->source;
    none->statements = fcListNew(c);
    switch (member->kind) {
        case SK_MethodDecl: if (((FcMethodDecl*)member)->body) { member = (FcStmt*)fcNodeDup(c, member, sizeof(FcMethodDecl)); ((FcMethodDecl*)member)->body = none; } break;
        case SK_ConstructorDecl: if (((FcConstructorDecl*)member)->body) { member = (FcStmt*)fcNodeDup(c, member, sizeof(FcConstructorDecl)); ((FcConstructorDecl*)member)->body = none; } break;
        case SK_DestructorDecl: if (((FcDestructorDecl*)member)->body) { member = (FcStmt*)fcNodeDup(c, member, sizeof(FcDestructorDecl)); ((FcDestructorDecl*)member)->body = none; } break;
        case SK_PropertyDecl:
            member = (FcStmt*)fcNodeDup(c, member, sizeof(FcPropertyDecl));
            if (((FcPropertyDecl*)member)->getter) ((FcPropertyDecl*)member)->getter = none;
            if (((FcPropertyDecl*)member)->setter) ((FcPropertyDecl*)member)->setter = none;
            break;
        default: break;
    }
    return member;
}
static void fcCompileMemberGuarded(FcComp* cm, FcRtClass* rc, FcStmt* member, FcList* ctorDecls, FcList* pendingSpecs) {
    FcCompShared* sh = cm->sh;
    bool outerHas = sh->hasMemberSource;
    int outerSource = sh->memberSource;
    sh->hasMemberSource = true;
    sh->memberSource = member->source;
    FC_TRY(cm->c) {
        fcCompileMember(cm, rc, fcWithoutBody(cm, rc, member), ctorDecls, pendingSpecs);
    } FC_CATCH(cm->c) {
        if (!fcCompCatchable(cm->c)) { sh->hasMemberSource = outerHas; sh->memberSource = outerSource; fcRethrow(cm->c); }
        fcCompCollect(cm, member->line, rc->decl->h.source);
    } FC_END_TRY;
    sh->hasMemberSource = outerHas;
    sh->memberSource = outerSource;
}
static void fcCompileCtorGuarded(FcComp* cm, FcRtClass* rc, FcConstructorDecl* ctor) {
    FcCompShared* sh = cm->sh;
    bool outerHas = sh->hasMemberSource;
    int outerSource = sh->memberSource;
    sh->hasMemberSource = true;
    sh->memberSource = ctor->h.source;
    FC_TRY(cm->c) {
        fcRtAddConstructor(cm->c, rc, CompileConstructorProto(cm, rc, ctor, ctor->access));
    } FC_CATCH(cm->c) {
        if (!fcCompCatchable(cm->c)) { sh->hasMemberSource = outerHas; sh->memberSource = outerSource; fcRethrow(cm->c); }
        fcCompCollect(cm, ctor->h.line, rc->decl->h.source);
    } FC_END_TRY;
    sh->hasMemberSource = outerHas;
    sh->memberSource = outerSource;
}

static void CompileClassBody(FcComp* cm, FcRtClass* rc) {
    FcCtx* c = CC_;
    FcList* ctorDecls = fcListNew(c);
    FcList* pendingSpecs = fcListNew(c);
    int i, k;
    rc->thisReads = ComputeThisReads(cm, rc->decl);
    for (i = 0; i < rc->decl->members->count; i++) fcCompileMemberGuarded(cm, rc, (FcStmt*)rc->decl->members->items[i], ctorDecls, pendingSpecs);

    for (i = 0; i < pendingSpecs->count; i++) {
        FcPendingSpec* ps = (FcPendingSpec*)pendingSpecs->items[i];
        FcMethodDecl* md = ps->decl;
        FcProto* specProto = ps->proto;
        FcList* specTypes = md->specialization;
        const char* generic = fcStrN(c, md->name, (size_t)(strchr(md->name, '<') - md->name));
        FcList* candidates = (FcList*)fcDictGet(rc->methods, generic);
        FcProto* target = NULL;
        const char* problem = NULL;
        FcList* classParams = rc->decl->typeParams;
        if (candidates)
            for (k = 0; k < candidates->count; k++) { FcProto* p = (FcProto*)candidates->items[k]; if (!p->isStatic && p->paramCount == md->params->count) { target = p; break; } }
        if (!classParams || classParams->count == 0 || classParams->count != specTypes->count)
            problem = fcFmt(c, "'%s' names %d type(s), but class '%s' has %d type parameter(s) - a specialization fixes all of them", md->name, specTypes->count, rc->decl->name,
                rc->decl->typeParams ? rc->decl->typeParams->count : 0);
        else if (!target) problem = fcFmt(c, "'%s' specializes nothing: class '%s' has no method '%s' with %d parameter(s)", md->name, rc->decl->name, generic, md->params->count);
        if (problem) { fcCompAddError(cm, problem, md->h.line, rc->decl->h.source); continue; }
        specProto->specOwner = rc->name;
        specProto->specArgs = fcListNew(c);
        for (k = 0; k < specTypes->count; k++) fcListAdd(c, specProto->specArgs, (void*)((FcTypeRef*)specTypes->items[k])->baseName);
        for (k = 0; k < md->params->count && k < 64; k++)
            if (((FcLambdaParam*)md->params->items[k])->type && ((FcLambdaParam*)md->params->items[k])->type->nonNull) specProto->specDefinedMask |= (int64_t)1 << k;
        specProto->specParamKindCount = md->params->count;
        specProto->specParamKinds = (uint8_t*)fcAlloc(c, (size_t)(md->params->count + 1));
        for (k = 0; k < md->params->count; k++) {
            FcLambdaParam* p = (FcLambdaParam*)md->params->items[k];
            specProto->specParamKinds[k] = (uint8_t)(p->byRef || p->arrayRanks->count > 0 ? 0 : fcDkOf(p->type, p->defaultValue));
        }
        {
            /* Append, then OrderBy the number of `any` among the type arguments (a stable sort) */
            FcList* all = target->specializations ? fcListCopy(c, target->specializations) : fcListNew(c);
            FcList* sorted = fcListNew(c);
            int pass, maxAny = 0;
            fcListAdd(c, all, specProto);
            for (k = 0; k < all->count; k++) {
                FcProto* p = (FcProto*)all->items[k];
                int n = 0, j;
                if (p->specArgs) for (j = 0; j < p->specArgs->count; j++) if (streq0((const char*)p->specArgs->items[j], "any")) n++;
                if (n > maxAny) maxAny = n;
            }
            for (pass = 0; pass <= maxAny; pass++)
                for (k = 0; k < all->count; k++) {
                    FcProto* p = (FcProto*)all->items[k];
                    int n = 0, j;
                    if (p->specArgs) for (j = 0; j < p->specArgs->count; j++) if (streq0((const char*)p->specArgs->items[j], "any")) n++;
                    if (n == pass) fcListAdd(c, sorted, p);
                }
            target->specializations = sorted;
        }
    }

    if (ctorDecls->count == 0) fcRtAddConstructor(c, rc, CompileConstructorProto(cm, rc, NULL, ACC_Public));
    else for (i = 0; i < ctorDecls->count; i++) fcCompileCtorGuarded(cm, rc, (FcConstructorDecl*)ctorDecls->items[i]);
    fcRelinkClassOwner(rc);
}

/* The code inside the members of a class - its lambdas, `fire` bodies, the defaults of parameters, specializations - is code of that class: the
 * class that owns a chunk decides what it may use (SPEC 5.1.1). The VM links the owner the same way when it loads a program (vm_load.c
 * vmRelinkOwner); the native backend reads ownerClass. A chunk that already has an owner keeps it. */
static void fcRelinkOwner(FcProto* p, FcRtClass* rc, int depth) {
    int i;
    if (!p || depth > 64) return;
    if (!p->chunk->ownerClass) p->chunk->ownerClass = rc;
    for (i = 0; i < p->chunk->functions->count; i++) fcRelinkOwner((FcProto*)p->chunk->functions->items[i], rc, depth + 1);
    if (p->paramDefaults) for (i = 0; i < p->paramDefaults->count; i++) fcRelinkOwner((FcProto*)p->paramDefaults->items[i], rc, depth + 1);
    if (p->specializations) for (i = 0; i < p->specializations->count; i++) fcRelinkOwner((FcProto*)p->specializations->items[i], rc, depth + 1);
}
static void fcRelinkClassOwner(FcRtClass* rc) {
    int i;
    for (i = 0; rc->fieldInits && i < rc->fieldInits->count; i++) fcRelinkOwner((FcProto*)rc->fieldInits->items[i], rc, 0);
    for (i = 0; rc->staticFieldInits && i < rc->staticFieldInits->count; i++) fcRelinkOwner((FcProto*)rc->staticFieldInits->items[i], rc, 0);
    if (rc->methods) FC_DICT_EACH(rc->methods, e) {
        FcList* l = (FcList*)e->value;
        for (i = 0; l && i < l->count; i++) fcRelinkOwner((FcProto*)l->items[i], rc, 0);
    }
    for (i = 0; rc->ctorProtos && i < rc->ctorProtos->count; i++) fcRelinkOwner((FcProto*)rc->ctorProtos->items[i], rc, 0);
    for (i = 0; rc->extraConstructors && i < rc->extraConstructors->count; i++) fcRelinkOwner((FcProto*)rc->extraConstructors->items[i], rc, 0);
    fcRelinkOwner(rc->destructor, rc, 0);
}

/* CompileParamDefaults */
static FcList* CompileParamDefaults(FcComp* cm, FcRtClass* rc, FcList* parms) {
    FcList* defaults = fcListNew(CC_);
    int i;
    for (i = 0; i < parms->count; i++) {
        FcLambdaParam* p = (FcLambdaParam*)parms->items[i];
        FcComp* inner;
        SkipCtx* skip;
        if (p->defaultValue == NULL) { fcListAdd(CC_, defaults, NULL); continue; }
        inner = fcCompInner(cm, rc);
        inner->chunk->ownerClass = rc;   /* (a default is code of its class: it may use the private members, natively as in the VM) */
        skip = SkipBegin(inner, cm->sh->rr->resumeTypes ? PlaceValue(inner, RankedType(inner, p->type, p->arrayRanks->count), cm->sh->rr->derivedDefined && fcDictHas(cm->sh->rr->derivedDefined, p)) : 0, 0);
        CompileExpr(inner, p->defaultValue);
        SkipStop(inner, skip); SkipTo(inner, skip);
        fcChunkOp(CC_, inner->chunk, OP_Return);
        fcListAdd(CC_, defaults, fcProtoNew(CC_, inner->chunk, 0, ACC_Private, NULL, false));
    }
    return defaults;
}

static bool TryGetConstantInitializer(FcProto* proto, FcConst** constant) {
    FcChunk* k = proto->chunk;
    int idx;
    if (k->len != 4 || k->code[0] != OP_LoadConst || k->code[3] != OP_Return) return false;
    idx = k->code[1] | (k->code[2] << 8);
    if (idx >= k->constants->count) return false;
    *constant = (FcConst*)k->constants->items[idx];
    return true;
}

static bool MayBeUnclaimed(FcComp* cm, FcExpr* e);
static bool MayLeaveTemps(FcComp* cm, FcExpr* e);
static bool NeverThrows(FcComp* cm, FcExpr* e);
static void CompileExprFor(FcComp* cm, FcExpr* value, int widthCode);
static void EmitClaimToScope(FcComp* cm, int depth, bool unclaimed, bool hoist);
static void EmitCheckLambdaSignatureIfNeeded(FcComp* cm, const FcTypeRef* type);
static void EmitLambdaStoreCheck(FcComp* cm, FcExpr* value);
/* the type checker proved the initializer of a lambda declaration fits it: no run-time check (DECISIONS Nachtrag 21.12.2026 (5)) */
static bool LambdaProvenInit(FcComp* cm, FcExpr* initializer) { return cm->sh->rr->provenLambdas && fcDictHas(cm->sh->rr->provenLambdas, initializer); }
static void CompileArrayAlloc(FcComp* cm, FcList* ranks, int rankIndex, bool byteBuffer);
static bool IsByteBuffer(const FcCtx* c, const FcTypeRef* type, int rank) { return ((type ? fcTrArrayWidthCode(c, type, rank) : 0) & 0x100FF) == (0x10000 | AE_U8); }
static bool IsWordBuffer(const FcCtx* c, const FcTypeRef* type, int rank) { return ((type ? fcTrArrayWidthCode(c, type, rank) : 0) & 0x100FF) == (0x10000 | AE_Word); }

/* What a `T x` without a value starts with (OpCode.FirstValue): undefined - and with a `defined` type argument its first value, 0, "" (an object has none: the
 * run time throws); it knows the type argument. Not a `T`: undefined. owned: the value belongs to `this`. */
static void EmitFirstValue(FcComp* cm, const FcTypeRef* type, bool owned) {
    const char* text = type && !type->mayUndef && !type->nonNull && type->arrayRank == 0 && type->pointerDepth == 0 ? BareTypeArgText(cm, type, cm->enclosingClass, NULL, 0) : "";
    if (text[0] != '$') { EmitLoadConst(cm, fcMakeUndefined(CC_)); return; }
    if (owned) E_op(cm, OP_LoadThis);
    E_op(cm, OP_FirstValue);
    E_u16(cm, E_str(cm, MapTypeRef(cm, text)));
    if (owned) E_op(cm, OP_ClaimToObject);
}
static FcProto* CompileFieldInitProto(FcComp* cm, FcRtClass* rc, FcTypeRef* type, FcExpr* initializer, bool isStatic, int line, FcList* arrayRanks, bool paramFirst) {
    FcComp* inner = fcCompInner(cm, rc);
    FcConst* fieldZero;
    SkipCtx* skip;
    int value = cm->sh->rr->resumeTypes ? PlaceValue(inner, RankedType(inner, type, arrayRanks ? arrayRanks->count : 0), false) : 0;
    inner->chunk->ownerClass = rc;
    if (initializer != NULL) {
        if (line > 0) fcChunkMarkLine(CC_, inner->chunk, CurrentSourceIndex(inner), line);
        if (!isStatic && MayBeUnclaimed(cm, initializer)) {
            E_op(inner, OP_LoadThis);
            skip = SkipBegin(inner, value, 1);
            CompileExpr(inner, initializer);
            SkipStop(inner, skip); SkipTo(inner, skip);
            E_op(inner, OP_ClaimToObject);
        } else {
            skip = SkipBegin(inner, value, 0);
            CompileExprFor(inner, initializer, arrayRanks && arrayRanks->count > 0 ? 0 : (type ? fcTrWidthCode(type) : 0));
            SkipStop(inner, skip); SkipTo(inner, skip);
            if (isStatic) EmitClaimToScope(inner, 0xFFFF, MayBeUnclaimed(cm, initializer), false);
        }
        if (!(arrayRanks && arrayRanks->count > 0) && !LambdaProvenInit(cm, initializer)) EmitCheckLambdaSignatureIfNeeded(inner, type);
    } else if (arrayRanks && arrayRanks->count > 0 && arrayRanks->items[0] != NULL) {
        if (line > 0) fcChunkMarkLine(CC_, inner->chunk, CurrentSourceIndex(inner), line);
        if (!isStatic) E_op(inner, OP_LoadThis);
        skip = SkipBegin(inner, value, isStatic ? 0 : 1);
        CompileArrayAlloc(inner, arrayRanks, 0, IsByteBuffer(CC_, type, arrayRanks->count));
        if (IsWordBuffer(CC_, type, arrayRanks->count)) EmitWidthIfNeeded(inner, fcTrArrayWidthCode(CC_, type, arrayRanks->count), NULL);
        SkipStop(inner, skip); SkipTo(inner, skip);
        if (!isStatic) E_op(inner, OP_ClaimToObject);
        else EmitClaimToScope(inner, 0xFFFF, true, false);
    } else if (!(arrayRanks && arrayRanks->count > 0) && (fieldZero = DefinedZeroOf(inner, type)) != NULL) EmitLoadConst(inner, fieldZero);
    else if (paramFirst) EmitFirstValue(inner, type, !isStatic);
    else EmitLoadConst(inner, fcMakeUndefined(CC_));
    E_op(inner, OP_Return);
    return fcProtoNew(CC_, inner->chunk, 0, ACC_Private, NULL, false);
}

static uint32_t RefMaskOf(FcComp* cm, FcList* parms) {
    uint32_t mask = 0;
    int i;
    for (i = 0; i < parms->count; i++)
        if (((FcLambdaParam*)parms->items[i])->byRef) {
            if (i >= 16) fcCompNotSupported(cm, "Only the first 16 parameters of a method can be 'ref'.");
            mask |= 1u << i;
        }
    return mask;
}

static void EmitCheckUnitIfNeeded(FcComp* target, const char* unit);
static void EmitStoreVariable(FcComp* cm, const FcResolvedRef* local);

/* A `ref` parameter with a type: what the variable of the caller holds is checked as a value given to the parameter without `ref` would be (it is of the
 * same type, TC002, or `any`: `any s = "Ann"; F(s)`). What is converted (an int for a `ref float`, the text of a value for a `ref string`) is written back - the variable
 * holds then what the parameter declares, as an array is typed in place. */
static void EmitRefParamCheck(FcComp* inner, FcLambdaParam* p, int i) {
    FcCtx* c = inner->sh->c;
    FcResolvedRef local;
    int kind, code;
    const char* cls;
    if (p->type == NULL || p->type->lambdaSignature != NULL) return;
    if (p->arrayRanks->count > 0) {
        const char* classText = NULL;
        int classCode;
        if (fcUnitDemandOf(c, p->type) != NULL) return;
        classCode = ClassArrayCode(inner, p->type, p->arrayRanks->count, inner->enclosingClass, &classText);
        code = fcTrArrayWidthCode(c, p->type, p->arrayRanks->count);
        if (code == 0 && classCode == 0) return;
        E_op(inner, OP_LoadLocal); E_u16(inner, 0); E_u16(inner, i);
        E_op(inner, OP_PtrRead);
        EmitWidthIfNeeded(inner, (classCode != 0 ? classCode : code) | (p->arrayRanks->count == 1 ? TA_Param | TA_Keep : 0), classCode != 0 ? classText : fcArrayUnitDemandOf(c, p->type));
        E_op(inner, OP_Pop);
        return;
    }
    code = fcTrWidthCode(p->type);
    kind = fcDkOfStore(p->type, NULL);
    if (code != 0 || kind != 0) {
        E_op(inner, OP_LoadLocal); E_u16(inner, 0); E_u16(inner, i);
        E_op(inner, OP_PtrRead);
        if (fcUnitDemandOf(c, p->type) == NULL) EmitWidthIfNeeded(inner, code, NULL);   /* (a declared unit, and the width in it: EmitLambdaParamChecks; without one the variable keeps its own) */
        if (kind != 0) {
            E_op(inner, OP_GuardTop);
            E_u8(inner, ((kind & 0x7F) - 1) & 0xFF);
            E_u16(inner, E_str(inner, fcFmt(c, "Parameter '%s'", p->name)));
        }
        memset(&local, 0, sizeof local);
        local.kind = RR_Local; local.slot = i; local.byRef = true;
        EmitStoreVariable(inner, &local);
        E_op(inner, OP_Pop);
        return;
    }
    cls = DeclaredTypeOf(inner, p->type, inner->enclosingClass);
    if (cls == NULL) return;
    E_op(inner, OP_LoadLocal); E_u16(inner, 0); E_u16(inner, i);
    E_op(inner, OP_PtrRead);
    E_op(inner, OP_GuardTopType);
    E_u16(inner, E_str(inner, cls));
    E_u16(inner, E_str(inner, fcFmt(c, "Parameter '%s'", p->name)));
    E_op(inner, OP_Pop);
}

static void EmitRefParamChecks(FcComp* inner, FcList* parms) {
    int i;
    for (i = 0; i < parms->count; i++) if (((FcLambdaParam*)parms->items[i])->byRef) EmitRefParamCheck(inner, (FcLambdaParam*)parms->items[i], i);
}

/* body: the body the parameters belong to (fcArrayParamUse: an array parameter it only reads keeps a defined array, another one gets a copy); NULL: not
 * known - a copy; keepAll: a wrapper that only passes its arguments on (a method reference) */
static void EmitLambdaParamChecks(FcComp* cm, FcComp* inner, FcList* parms, FcStmt* body, bool keepAll) {
    FcCtx* c = CC_;
    int i, fits;
    (void)cm;
    for (i = 0; i < parms->count; i++) {
        FcLambdaParam* p = (FcLambdaParam*)parms->items[i];
        int code;
        if (!p->byRef && p->arrayRanks->count == 0 && p->type && (code = fcTrWidthCode(p->type)) != 0 && fcUnitDemandOf(c, p->type) == NULL) {
            E_op(inner, OP_LoadLocal); E_u16(inner, 0); E_u16(inner, i);
            fits = FitsFrom(inner);
            EmitWidthIfNeeded(inner, code, NULL);
            FitsEnd(inner, fits, p->type);
            E_op(inner, OP_StoreLocal); E_u16(inner, 0); E_u16(inner, i);
            E_op(inner, OP_Pop);
        }
    }
    for (i = 0; i < parms->count; i++) {
        FcLambdaParam* p = (FcLambdaParam*)parms->items[i];
        int arrayCode, paramClassArray;
        const char* paramClassText = NULL;
        bool copies = false;
        if (p->byRef || p->arrayRanks->count == 0 || (p->type && fcUnitDemandOf(c, p->type) != NULL)) continue;
        arrayCode = p->type ? fcTrArrayWidthCode(c, p->type, p->arrayRanks->count) : 0;
        paramClassArray = ClassArrayCode(inner, p->type, p->arrayRanks->count, inner->enclosingClass, &paramClassText);
        if (arrayCode != 0 || paramClassArray != 0) {
            E_op(inner, OP_LoadLocal); E_u16(inner, 0); E_u16(inner, i);
            fits = FitsFrom(inner);
            {
                int mode = p->arrayRanks->count == 1 ? TA_Param | (keepAll || fcArrayParamUse(body, p->name) == 0 ? TA_Keep : 0) : 0;
                if (paramClassArray != 0) EmitWidthIfNeeded(inner, paramClassArray | mode, paramClassText);
                else EmitWidthIfNeeded(inner, arrayCode | mode, fcArrayUnitDemandOf(c, p->type));
                copies = mode != 0 && (mode & TA_Keep) == 0;
            }
            FitsEnd(inner, fits, RankedType(inner, p->type, p->arrayRanks->count));
            E_op(inner, OP_StoreLocal); E_u16(inner, 0); E_u16(inner, i);
            if (copies) { E_op(inner, OP_ClaimToScope); E_u16(inner, 0); E_u8(inner, 1); }   /* (the copy of a defined array belongs to the call) */
            E_op(inner, OP_Pop);
        } else if (p->arrayRanks->count == 1 && p->type && p->type->arrayRank == 0 && p->type->pointerDepth == 0 && p->type->typeArgs == NULL && p->type->unit == NULL && !p->type->nonNull) {
            /* (`T v[]`: the array is one of the type argument - an `int v[]` types and checks its array too; `f.Total<float>(["Ann"])` through `any`) */
            const char* paramText = TypeArgText(inner, p->type, inner->enclosingClass, NULL, 0);
            if (paramText[0] == '$') {
                E_op(inner, OP_LoadLocal); E_u16(inner, 0); E_u16(inner, i);
                E_op(inner, OP_TypeArrayOfParam);
                E_u16(inner, E_str(inner, paramText));
                E_op(inner, OP_Pop);
            }
        }
    }
    for (i = 0; i < parms->count; i++) {
        FcLambdaParam* p = (FcLambdaParam*)parms->items[i];
        if (!p->byRef) continue;
        E_op(inner, OP_RequireRefParam);
        E_u16(inner, i);
        E_u16(inner, E_str(inner, p->name));
    }
    for (i = 0; i < parms->count; i++) {
        FcLambdaParam* p = (FcLambdaParam*)parms->items[i];
        const FcLambdaSignature* sig = p->arrayRanks->count == 0 && p->type ? p->type->lambdaSignature : NULL;
        if (!sig) continue;
        if (sig->isExpression) {
            E_op(inner, OP_LoadLocal); E_u16(inner, 0); E_u16(inner, i);
            EmitLoadConst(inner, fcMakeString(c, p->name));
            E_op(inner, OP_CallStaticMethod);
            E_u16(inner, E_str(inner, "Expression"));
            E_u16(inner, E_str(inner, "__Require"));
            E_u8(inner, 2);
            E_op(inner, OP_Pop);
            continue;
        }
        if (sig->isSelector) {
            E_op(inner, OP_LoadLocal); E_u16(inner, 0); E_u16(inner, i);
            EmitLoadConst(inner, fcMakeString(c, sig->selectorKind));
            E_op(inner, OP_CallStaticMethod);
            E_u16(inner, E_str(inner, "Reflect"));
            E_u16(inner, E_str(inner, "SelectorOf"));
            E_u8(inner, 2);
            EmitClaimToScope(inner, 0, true, false);
            E_op(inner, OP_StoreLocal); E_u16(inner, 0); E_u16(inner, i);
            E_op(inner, OP_Pop);
            continue;
        }
        E_op(inner, OP_LoadLocal); E_u16(inner, 0); E_u16(inner, i);
        if (p->byRef) E_op(inner, OP_PtrRead);
        fits = FitsFrom(inner);
        EmitCheckLambdaSignatureIfNeeded(inner, p->type);   /* (the count and the types of its parameters) */
        if (!p->byRef) FitsEndLocal(inner, fits, p->type, i);
        E_op(inner, OP_Pop);
    }
    for (i = 0; i < parms->count; i++) {
        FcLambdaParam* p = (FcLambdaParam*)parms->items[i];
        const char* unit = p->type ? fcUnitDemandOf(c, p->type) : NULL;
        FcResolvedRef local;
        if (unit == NULL) continue;
        E_op(inner, OP_LoadLocal); E_u16(inner, 0); E_u16(inner, i);
        if (p->byRef) E_op(inner, OP_PtrRead);
        fits = FitsFrom(inner);
        EmitCheckUnitIfNeeded(inner, unit);
        if (p->arrayRanks->count == 0 && fcTrWidthCode(p->type) != 0) {   /* (what the value is in the declared unit: `2m` is 200 in an `int[8]:cm`) */
            EmitWidthIfNeeded(inner, fcTrWidthCode(p->type), NULL);
            if ((fcTrWidthCode(p->type) & 0x100) == 0) EmitCheckUnitIfNeeded(inner, unit);   /* (a word that became an int has none) */
        }
        FitsEnd(inner, fits, RankedType(inner, p->type, p->arrayRanks->count));
        memset(&local, 0, sizeof local);
        local.kind = RR_Local; local.depth = 0; local.slot = i; local.byRef = p->byRef;
        EmitStoreVariable(inner, &local);
        E_op(inner, OP_Pop);
    }
    for (i = 0; i < parms->count; i++) {
        FcLambdaParam* p = (FcLambdaParam*)parms->items[i];
        FcTypeRef* declared = p->type;
        int kind;
        const char* unit;
        bool derived;
        if (cm->sh->rr->derivedDefined && fcDictHas(cm->sh->rr->derivedDefined, p)) { declared = fcTrCopy(c, p->type); declared->nonNull = true; }
        if (p->byRef || p->arrayRanks->count > 0 || (kind = fcDkOfStore(declared, p->defaultValue)) == 0) continue;
        if (fcDkIsString(kind) && cm->sh->rr->derivedStrings && fcDictHas(cm->sh->rr->derivedStrings, p)) continue;
        unit = p->type ? fcUnitDemandOf(c, p->type) : NULL;
        if (!unit && fcDkIsUnitless(kind)) unit = "unitless";
        fits = FitsFrom(inner);
        E_op(inner, OP_GuardLocal);
        E_u16(inner, i);
        E_u8(inner, (((kind & 0x7F) - 1) | (kind & DK_UnitlessBit)) & 0xFF);
        derived = declared != p->type && p->type && !p->type->nonNull;
        E_u16(inner, E_str(inner, derived ? fcFmt(c, "Parameter '%s' (derived as never undefined: every call in the program gives a value)", p->name) : fcFmt(c, "Parameter '%s'", p->name)));
        E_u16(inner, unit == NULL ? 0xFFFF : E_str(inner, unit));
        FitsEndLocal(inner, fits, declared, i);
    }
    for (i = 0; i < parms->count; i++) {
        FcLambdaParam* p = (FcLambdaParam*)parms->items[i];
        const char* cls;
        if (p->byRef || p->arrayRanks->count > 0 || (cls = DeclaredTypeOf(inner, p->type, inner->enclosingClass)) == NULL) continue;
        fits = FitsFrom(inner);
        E_op(inner, OP_GuardLocalType);
        E_u16(inner, i);
        E_u16(inner, E_str(inner, cls));
        E_u16(inner, E_str(inner, fcFmt(c, "Parameter '%s'", p->name)));
        FitsEndLocal(inner, fits, p->type, i);
    }
}

static void EmitWidthIfNeeded(FcComp* target, int widthCode, const char* unit) {
    int flags;
    if (widthCode == 0) return;
    if ((widthCode & 0x10000) != 0) {
        int rank = (widthCode >> 8) & 0xFF, mode = (widthCode >> 20) & 0x7;
        E_op(target, OP_TypeArray);
        if ((widthCode & 0x3F) == AE_W64) fcChunkUseFeature(target->chunk, FC_LEVEL_WideElements);
        if (widthCode & AE_FrozenFlag) fcChunkUseFeature(target->chunk, FC_LEVEL_FrozenArrays);
        if (rank > 1 || (widthCode & 0x3F) == AE_Untyped) fcChunkUseFeature(target->chunk, FC_LEVEL_FullTypeOverloads);   /* (an array of arrays carries the type of its elements) */
        /* (a defined array and a plain declaration: a copy, nothing in place - an older VM would convert the array of the caller; the mode of the
         * site in the bits above the rank: TA_Param, TA_Keep, TA_Literal - docs/spec/DEFINED_LITERALS.md, BYTECODE.md level 5) */
        if (rank == 1 && (widthCode & 0x3F) != AE_U8 && (widthCode & 0x3F) != AE_Word && (widthCode & 0x3F) != AE_Untyped) fcChunkUseFeature(target->chunk, FC_LEVEL_DefinedArrays);
        else mode = 0;
        E_u8(target, widthCode & 0xFF);
        E_u8(target, rank | (mode << 4));
        E_u16(target, unit == NULL ? 0xFFFF : E_str(target, unit));
        return;
    }
    /* (flag 16: the value must fit the width - a value the type checker could not prove, one from `any`, the result of `+=`; without it the value is cut: cutStores) */
    E_op(target, OP_ConvertWidth);
    flags = widthCode == FC_WORD_WIDTH_CODE ? 8 | 4 | (target->cutStores == CS_Cut ? 0 : 16)
        : ((widthCode & 0x100) != 0 ? 1 : 0) | ((widthCode & 0x200) != 0 ? 2 : 0) | 4 | (target->cutStores == CS_Cut || (target->cutStores == CS_Sum && (widthCode & 0x100) != 0) ? 0 : 16);
    E_u8(target, widthCode == FC_WORD_WIDTH_CODE ? 0 : widthCode & 0xFF);
    E_widthFlags(target, flags);
}
static void EmitCheckUnitIfNeeded(FcComp* target, const char* unit) {
    if (unit == NULL) return;
    E_op(target, OP_CheckUnit);
    E_u16(target, E_str(target, unit));
}

static void CompileFireStmt(FcComp* cm, FcFireStmt* fs) {
    FcCtx* c = CC_;
    FcComp* inner = fcCompNew(cm->sh, NULL);
    int slot = cm->sh->globalSlotCount, i, handovers = 0, protoIdx;
    FcProto* proto;
    inner->topLevelSourceIndex = CurrentSourceIndex(cm);
    for (i = 0; i < fs->takingCaptures->count; i++) fcChunkMarkLocalName(c, inner->chunk, 0, slot++, ((FcFireTakingCapture*)fs->takingCaptures->items[i])->varName);
    for (i = 0; i < fs->with->count; i++) fcChunkMarkLocalName(c, inner->chunk, 0, slot++, ((FcFireWith*)fs->with->items[i])->varName);
    for (i = 0; i < fs->body->statements->count; i++) CompileStmt(inner, (FcStmt*)fs->body->statements->items[i]);
    E_op(inner, OP_Halt);
    proto = fcProtoNew(c, inner->chunk, slot, ACC_Private, NULL, false);
    protoIdx = fcChunkAddProto(c, CH_, proto);
    for (i = 0; i < fs->takingCaptures->count; i++) CompileExpr(cm, ((FcFireTakingCapture*)fs->takingCaptures->items[i])->source);
    for (i = 0; i < fs->with->count; i++) CompileExpr(cm, ((FcFireWith*)fs->with->items[i])->source);
    if (fs->with->count > 63) fcCompAddError(cm, "'with' names at most 63 values.", fs->h.line, CurrentSourceIndex(cm));
    if (fs->until && fs->until->count > 0) {
        for (i = 0; i < fs->until->count; i++) CompileExpr(cm, (FcExpr*)fs->until->items[i]);
        E_op(cm, OP_CancelPush);
        E_u8(cm, (fs->until->count | 0x80) & 0xFF);
    }
    E_op(cm, OP_Fire);
    E_u16(cm, protoIdx);
    E_u16(cm, cm->sh->globalSlotCount);
    E_u8(cm, fs->takingCaptures->count & 0xFF);
    E_u8(cm, ((fs->with->count > 0 ? 1 : 0) | (fs->dedicated ? 2 : 0) | ((fs->with->count < 63 ? fs->with->count : 63) << 2)) & 0xFF);
    for (i = 0; i < fs->takingCaptures->count; i++) if (((FcFireTakingCapture*)fs->takingCaptures->items[i])->handover) handovers++;
    E_u8(cm, handovers & 0xFF);
}

static void CompileCatchThreadsDecl(FcComp* cm, FcCatchThreadsDecl* decl) {
    FcCtx* c = CC_;
    FcComp* inner = fcCompNew(cm->sh, NULL);
    int i, protoIdx;
    bool hasType = decl->typeRef != NULL;
    inner->topLevelSourceIndex = CurrentSourceIndex(cm);
    if (decl->varName) fcChunkMarkLocalName(c, inner->chunk, 0, 0, decl->varName);
    for (i = 0; i < decl->body->statements->count; i++) CompileStmt(inner, (FcStmt*)decl->body->statements->items[i]);
    EmitLoadConst(inner, fcMakeUndefined(c));
    E_op(inner, OP_Return);
    protoIdx = fcChunkAddProto(c, CH_, fcProtoNew(c, inner->chunk, decl->varName ? 1 : 0, ACC_Public, NULL, false));
    E_op(cm, OP_RegisterThreadsCatch);
    E_u16(cm, protoIdx);
    E_u8(cm, hasType ? 1 : 0);
    if (hasType) E_u16(cm, E_str(cm, ResolveCatchType(cm, decl->typeRef)));   /* (a class, or an interface derived from IException: as a catch) */
}

static void CompileCatchTerminateDecl(FcComp* cm, FcCatchTerminateDecl* decl) {
    FcCtx* c = CC_;
    FcComp* inner = fcCompNew(cm->sh, NULL);
    int i, protoIdx;
    inner->topLevelSourceIndex = CurrentSourceIndex(cm);
    if (decl->varName) fcChunkMarkLocalName(c, inner->chunk, 0, 0, decl->varName);
    for (i = 0; i < decl->body->statements->count; i++) CompileStmt(inner, (FcStmt*)decl->body->statements->items[i]);
    EmitLoadConst(inner, fcMakeUndefined(c));
    E_op(inner, OP_Return);
    protoIdx = fcChunkAddProto(c, CH_, fcProtoNew(c, inner->chunk, decl->varName ? 1 : 0, ACC_Public, NULL, false));
    E_op(cm, OP_RegisterTerminateCatch);
    E_u16(cm, protoIdx);
}

static void EmitReturnGuard(FcComp* cm);
static FcList* OverloadTypesOf(FcComp* cm, FcList* parms, FcRtClass* owner);
static bool fcReadingMethodsOf(FcCtx* c, FcList* parms, FcBlockStmt* body);

/* ---- the conditions of the type parameters at run time (CheckWhere, feature level 8; SPEC 5.8) ----
 * The text: method \x01 type parameter \x01 its conditions as written \x01 `$k@` / `$k@Class` \x01 the conditions \x01 the places its type shows in.
 * Conditions: alternatives `|` of `&`, each a letter and its text - W<number>, I<unit>, C, L, A, T<type argument text> (`T$0@` another type parameter,
 * behind \x02 a place its type shows in). Places, by `;`: V<slot> a value (none where its guard asks all of it), E<slot>,<rank> an array, G<slot>,<k>,<class> an object of a generic type;
 * small letters (level 9): of a `ref` parameter - what it refers to; no guard asks its value, so the place is always there. Level 10: D<steps>\x03<E or G place> deeper in a type
 * argument (`List<List<T>>`, WhereDeepPlaces), L<slot>,<k or -1>,<kinds> the k-th parameter (-1: the result) of a lambda type (WhereLambdaKinds; `|` `&` as the conditions). */
static const char* WhereCondText(FcComp* inner, const FcTypeConstraint* tc, FcList* parms);
static const char* OverloadTypeOf(FcComp* cm, FcLambdaParam* p, FcRtClass* owner);
static const char* LambdaSigOfParam(FcComp* cm, const FcLambdaParam* p, FcRtClass* owner, int place);
/* What a condition says of the parameter (or the result) of a lambda type that is `T` itself, `R lambda<T> f`: the kinds a lambda may have there, as CheckLambdaTypes writes them, behind
 * \x07 the full type; "" everything. The `T` of the call is not known, so it is asked whether there is one: the parameter P of the lambda takes the values of a `T` (P is
 * `T` or wider) and what the lambda gives is one (`T` or narrower). */
static const char* WhereLambdaKinds(FcComp* inner, const FcTypeConstraint* tc, bool result, bool byRef) {
    FcLambdaParam p;
    const FcTypeRef* ref = tc->type;
    const char* d;
    const char* more = "";
    if (tc->kind == TCK_IsIn) return "k:int,k:float";
    if (ref->pointerDepth > 0 || ref->anyArgs) return "";
    memset(&p, 0, sizeof p);
    p.type = (FcTypeRef*)ref;
    p.arrayRanks = fcListNew(inner->c);
    if (ref->arrayRank == 0 && streq0(ref->baseName, "class")) return "k:class,k:array,c:,i:";
    if (ref->lambdaSignature || (ref->arrayRank == 0 && streq0(ref->baseName, "lambda"))) return "k:lambda";
    d = OverloadTypeOf(inner, &p, inner->enclosingClass);
    if (byRef) more = streq0(d, "k:array") || d[0] == 'k' || d[0] == 'c' || d[0] == 'i' || d[0] == 'e' ? "" : NULL;   /* (`ref T`: T is the lambda's type itself) */
    else if (d[0] == 'c' || d[0] == 'i' || streq0(d, "k:array")) more = ",k:class";
    else if (streq0(d, "k:int")) more = result ? ",k:char" : ",k:float,k:word";
    else if (streq0(d, "k:float")) more = result ? ",k:int,k:word" : "";
    else if (streq0(d, "k:word")) more = result ? ",k:int" : ",k:float";
    else if (streq0(d, "k:char")) more = result ? "" : ",k:int";
    else if (streq0(d, "k:string")) { if (result) return ""; }   /* (a `string lambda<>` takes one that gives anything: the text of it) */
    else if (d[0] != 'k' && d[0] != 'e') return "";
    if (more == NULL) return "";
    if (d[0] == 'c' || streq0(d, "k:array")) {
        const char* sig = LambdaSigOfParam(inner, &p, inner->enclosingClass, SIG_Plain);
        if (strchr(sig, '<') || (strchr(sig, '[') && !strstr(sig, "any[") && !strstr(sig, "class["))) return fcFmt(inner->c, "%s%s\x07%s", d, more, sig);
    }
    return fcFmt(inner->c, "%s%s", d, more);
}
static const char* WhereLambdaTests(FcComp* inner, const FcTypeParam* tp, bool result, bool byRef) {
    FcBuf b = {0};
    int g, k;
    fcBufStr(&b, "");
    for (g = 0; g < tp->constraintGroups->count; g++) {
        FcList* l = ((FcTypeConstraintGroup*)tp->constraintGroups->items[g])->constraints;
        if (g) fcBufChar(&b, '|');
        for (k = 0; k < l->count; k++) { if (k) fcBufChar(&b, '&'); fcBufStr(&b, WhereLambdaKinds(inner, (const FcTypeConstraint*)l->items[k], result, byRef)); }
    }
    return fcBufDone(inner->c, &b);
}
/* The ways to `name` inside the type argument `a`: per place the steps from the type of the parameter to it, `[` the elements of an array, `k@Class` the k-th type argument as `Class`,
 * each with a `/` in front; behind them \x03 and `at`, the place of the first type argument */
static void WhereDeepPlaces(FcComp* inner, const FcTypeRef* a, int rank, const char* name, const char* path, const char* at, FcBuf* b, bool one) {
    FcCtx* c = inner->c;
    int k;
    if (a->pointerDepth > 0 || a->lambdaSignature || (one && b->len)) return;
    for (k = 0; k < rank; k++) path = fcFmt(c, "%s/[", path);
    if (streq0(a->baseName, name)) {
        if (*path) { fcChunkUseFeature(inner->chunk, FC_LEVEL_DefinedTypeArgs); fcBufFmt(b, "%sD%s\x03%s", b->len ? ";" : "", path, at); }
        else fcBufFmt(b, "%s%s", b->len ? ";" : "", at);
        return;
    }
    for (k = 0; a->typeArgs && k < a->typeArgs->count; k++) {
        const FcTypeRef* in = (const FcTypeRef*)a->typeArgs->items[k];
        const char* cls = fcResolveNewTarget(c, a, a->typeArgs->count, fcKnownOf(inner, fcKnownClassOrInterface));
        WhereDeepPlaces(inner, in, in->arrayRank, name, fcFmt(c, "%s/%d@%s", path, k, cls), at, b, one);
    }
}
/* `asks`: the type parameter with its conditions (NULL: `typesOnly`, one place that gives the type argument itself, for `is of K`) */
static const char* WherePlaces(FcComp* inner, const char* tpName, FcList* parms, const FcTypeParam* asks, bool guarded) {
    FcCtx* c = inner->c;
    FcBuf b = {0};
    bool typesOnly = asks == NULL;
    int i, k;
    fcBufStr(&b, "");
    for (i = 0; i < parms->count; i++) {
        const FcLambdaParam* p = (const FcLambdaParam*)parms->items[i];
        const FcTypeRef* type = p->type;
        int rank;
        const char* sep = b.len ? ";" : "";
        if (type == NULL || type->pointerDepth > 0 || (typesOnly && b.len)) continue;
        rank = p->arrayRanks->count + type->arrayRank;
        if (type->lambdaSignature != NULL) {
            const FcLambdaSignature* ls = type->lambdaSignature;
            if (typesOnly || rank > 0 || ls->isSelector || ls->isExpression) continue;
            for (k = 0; k <= (ls->paramTypes ? ls->paramTypes->count : 0); k++) {
                bool result = k == (ls->paramTypes ? ls->paramTypes->count : 0);
                const FcTypeRef* r = result ? ls->returnType : (const FcTypeRef*)ls->paramTypes->items[k];
                if (result && r == NULL) { if (!streq0(ls->returnTypeName, tpName)) continue; }
                else if (r == NULL || r->lambdaSignature || r->arrayRank > 0 || r->pointerDepth > 0 || !streq0(r->baseName, tpName)) continue;
                fcChunkUseFeature(inner->chunk, FC_LEVEL_DefinedTypeArgs);
                fcBufFmt(&b, "%s%c%d,%d,%s", b.len ? ";" : "", p->byRef ? 'l' : 'L', i, result ? -1 : k, WhereLambdaTests(inner, asks, result, !result && r != NULL && r->byRef));
            }
            continue;
        }
        if (streq0(type->baseName, tpName)) {
            if (rank > 0) { if (typesOnly && rank > 1) continue; fcBufFmt(&b, "%s%c%d,%d", sep, p->byRef ? 'e' : 'E', i, rank); }
            else if (!typesOnly && (!guarded || p->byRef)) fcBufFmt(&b, "%s%c%d", sep, p->byRef ? 'v' : 'V', i);
            else continue;
            if (p->byRef) fcChunkUseFeature(inner->chunk, FC_LEVEL_TypeArgArrays);
        } else if (rank > 0) {   /* (`List<T> a[]`: by the element type the array carries) */
            WhereDeepPlaces(inner, type, rank - 1, tpName, "", fcFmt(c, "%c%d,1", p->byRef ? 'e' : 'E', i), &b, typesOnly);
        } else if (type->typeArgs)
            for (k = 0; k < type->typeArgs->count; k++) {
                const FcTypeRef* a = (const FcTypeRef*)type->typeArgs->items[k];
                if (p->byRef && streq0(a->baseName, tpName)) fcChunkUseFeature(inner->chunk, FC_LEVEL_TypeArgArrays);
                WhereDeepPlaces(inner, a, a->arrayRank, tpName, "", fcFmt(c, "%c%d,%d,%s", p->byRef ? 'g' : 'G', i, k, fcResolveNewTarget(c, type, type->typeArgs->count, fcKnownOf(inner, fcKnownClassOrInterface))), &b, typesOnly);
            }
    }
    return fcBufDone(c, &b);
}
static const char* WhereCondText(FcComp* inner, const FcTypeConstraint* tc, FcList* parms) {
    FcCtx* c = inner->c;
    const FcTypeRef* ref = tc->type;
    const char* t;
    if (tc->kind == TCK_IsIn) return fcFmt(c, "I%s", tc->name);
    if (ref->pointerDepth > 0) return "Tany";
    if (ref->arrayRank == 0) {
        if (streq0(ref->baseName, "class")) return "C";
        if (streq0(ref->baseName, "word")) return "Tword";
        if (ref->lambdaSignature ? ref->lambdaSignature->paramTypeNames->count == 0 && ref->lambdaSignature->returnTypeName == NULL : streq0(ref->baseName, "lambda")) return "L";
    }
    t = TypeArgText(inner, ref, inner->enclosingClass, NULL, 0);
    if (!t[0] || t[0] == '[') return ref->arrayRank > 0 ? "A" : "Tany";
    if (ref->arrayRank == 0 && ref->lambdaSignature == NULL && ref->unit == NULL && (streq0(ref->baseName, "int") || streq0(ref->baseName, "float"))) return fcFmt(c, "W%s", t);
    if (t[0] == '$') return fcFmt(c, "T%s\x02%s", t, t[strlen(t) - 1] == '@' ? WherePlaces(inner, ref->baseName, parms, NULL, false) : "");
    return fcFmt(c, "T%s", t);
}
/* Conditions the guard of a parameter `T x` asks of its value already (fcDtOfTypeParam): a name, `is in`, int, float, byte */
static bool WhereGuarded(const char* conds) {
    const char* s;
    for (s = conds; *s; s++)
        if (*s == '<' || *s == '$' || *s == '[' || *s == ':' || (*s == 'A' && (s == conds || s[-1] == '|' || s[-1] == '&')) || (*s == '/' && s - conds >= 6 && !strncmp(s - 6, "lambda", 6))) return false;
    return true;
}
static void EmitWhereChecks(FcComp* inner, FcList* tps, FcList* parms, const char* name, bool ofReceiver) {
    FcCtx* c = inner->c;
    int i, g, k;
    for (i = 0; tps && i < tps->count; i++) {
        const FcTypeParam* tp = (const FcTypeParam*)tps->items[i];
        FcBuf says = {0}, conds = {0};
        const char* token;
        const char* asked;
        if (tp->constraintGroups->count == 0) continue;
        for (g = 0; g < tp->constraintGroups->count; g++) {
            FcList* l = ((FcTypeConstraintGroup*)tp->constraintGroups->items[g])->constraints;
            if (g) { fcBufStr(&says, ", "); fcBufChar(&conds, '|'); }
            for (k = 0; k < l->count; k++) {
                const FcTypeConstraint* tc = (const FcTypeConstraint*)l->items[k];
                if (k) { fcBufStr(&says, " : "); fcBufChar(&conds, '&'); }
                if (tc->kind == TCK_IsIn) fcBufFmt(&says, "is in \"%s\"", tc->name);
                else { fcBufStr(&says, "is of "); WhereRefText(&says, tc->type); }
                fcBufStr(&conds, WhereCondText(inner, tc, parms));
            }
        }
        token = TypeArgText(inner, tp->stands ? tp->stands : fcTrNew(c, tp->name), inner->enclosingClass, NULL, 0);
        if (token[0] != '$') {
            if (tp->stands == NULL || token[0] == 0) continue;
            fcChunkUseFeature(inner->chunk, FC_LEVEL_TypeArgArrays);   /* (an older VM reads a `$k@Class` there) */
        }
        asked = fcBufDone(c, &conds);
        E_op(inner, OP_CheckWhere);
        E_u16(inner, E_str(inner, fcFmt(c, "%s\x01%s\x01%s\x01%s\x01%s\x01%s", name, tp->name, fcBufDone(c, &says), token, asked,
            ofReceiver ? "" : WherePlaces(inner, tp->name, parms, tp, WhereGuarded(asked)))));
    }
}
/* the last statement leaves the method: what stands behind it is not reached */
static bool EndsHere(const FcBlockStmt* body) {
    const FcStmt* last = body->statements->count > 0 ? (const FcStmt*)body->statements->items[body->statements->count - 1] : NULL;
    return last != NULL && (last->kind == SK_ReturnStmt || last->kind == SK_ThrowStmt);
}
/* The end of a method: `undefined` - and where only a statement that a `resume` left comes there, what a `return` that failed gives. Gives the address behind it. */
static bool AlwaysLeaves(const FcStmt* s) {
    int i;
    switch (s->kind) {
        case SK_ReturnStmt: case SK_ThrowStmt: return true;
        case SK_BlockStmt: { const FcList* l = ((const FcBlockStmt*)s)->statements; return l->count > 0 && AlwaysLeaves((const FcStmt*)l->items[l->count - 1]); }
        case SK_IfStmt: {
            const FcIfStmt* f = (const FcIfStmt*)s;
            return f->otherwise && AlwaysLeaves(f->then) && AlwaysLeaves(f->otherwise) && (!f->undefinedBranch || AlwaysLeaves(f->undefinedBranch));
        }
        case SK_TryStmt: {
            const FcTryStmt* t = (const FcTryStmt*)s;
            for (i = 0; i < t->catches->count; i++) if (!AlwaysLeaves((const FcStmt*)((const FcCatchClause*)t->catches->items[i])->body)) return false;
            return AlwaysLeaves((const FcStmt*)t->tryBlock);
        }
        default: return false;
    }
}
static int EmitResultLeft(FcComp* cm, const FcBlockStmt* body, bool derived) {
    int value = cm->sh->rr->resumeTypes && cm->returnType && (derived || AlwaysLeaves((const FcStmt*)body)) ? PlaceValue(cm, cm->returnType, true) : RP_Undef;
    if (value < 0 || value == RP_Undef) EmitLoadConst(cm, fcMakeUndefined(CC_));
    else { E_op(cm, OP_LoadConst); E_u16(cm, value); }
    return FitsFrom(cm);
}
/* `[RawAdd]` (SPEC 8.5): the first instruction of the method says where the array and the number of elements are - RawAdd items, count, k. The call reads it before
 * the method begins (a value without an owner that fits goes behind the last element, and the call is over); the instruction itself does nothing.
 * k: the type parameter of the class the parameter is, RAWADD_ANY: it is `any`, RAWADD_TYPED: another type (then the array says what fits, else the method runs) */
#define RAWADD_ANY 0xFF
#define RAWADD_TYPED 0xFE
static void EmitRawAdd(FcComp* cm, const FcRtClass* rc, const FcMethodDecl* add) {
    const FcFieldDecl* items = rc->decl->isFrozen ? NULL : fcRawAddField(rc->decl);
    const FcLambdaParam* param = (const FcLambdaParam*)add->params->items[0];
    const FcTypeRef* type = param->type;
    int k = RAWADD_TYPED;
    if (!items || param->defaultValue) return;   /* (a call without the argument has to find the default value first) */
    if (type && type->arrayRank == 0 && type->pointerDepth == 0 && !type->lambdaSignature && !type->nonNull && !fcTrIsInferred(type)) {
        int at = fcTypeParamIndex(rc->decl->typeParams, type->baseName);
        if (at >= 0) { if (at < RAWADD_TYPED && fcTypeParamIndex(add->typeParams, type->baseName) < 0) k = at; }
        else if (streq0(type->baseName, "any") && !type->unit) k = RAWADD_ANY;
    }
    E_op(cm, OP_RawAdd);
    E_u16(cm, E_str(cm, items->name));
    E_u16(cm, E_str(cm, fcRawListCount(fcRawListOf((const FcStmt*)items))));
    E_u8(cm, k);
}
static FcProto* CompileMethodProto(FcComp* cm, FcRtClass* rc, FcList* parms, FcBlockStmt* body, int access, bool isStatic, const char* returnUnit, FcList* typeParams,
    int accessor, FcTypeRef* returnType, const char* name, FcList* receiverWhere) {
    const FcMethodDecl* rawAdd = cm->rawAdd;
    FcCtx* c = CC_;
    FcComp* inner = fcCompInner(cm, rc);
    FcProto* proto;
    int i, returnKind, checks, guards;
    bool derived = false;
    const char* returnSpec;
    cm->rawAdd = NULL;
    inner->accessor = isStatic ? 0 : accessor;
    if (accessor == 2 && !isStatic) inner->setterClaims = SetterClaimsSites(c, body);
    inner->methodTypeParams = typeParams;
    inner->chunk->ownerClass = rc;
    inner->returnUnit = returnUnit;
    inner->declaredReturn = returnType && !fcTrIsInferred(returnType) ? returnType : NULL;
    if (returnType && returnType->arrayRank > 0 && returnType->pointerDepth == 0 && !fcTrIsInferred(returnType)) {
        inner->returnArray = fcTrCopy(c, returnType);
        inner->returnArray->arrayRank = 0;
        inner->returnArrayRank = returnType->arrayRank;
    }
    if (returnType && !returnType->nonNull && cm->sh->rr->derivedReturns && fcDictHas(cm->sh->rr->derivedReturns, body)) { returnType = fcTrCopy(c, returnType); returnType->nonNull = true; derived = true; }
    if (returnType && returnType->nonNull && (returnKind = fcDkOf(returnType, NULL)) != 0) { inner->returnKind = returnKind; inner->returnType = returnType; inner->returnWhat = fcFmt(c, "The return value of '%s'", name); }
    else if (returnType && returnType->nonNull && (returnSpec = DeclaredTypeOf(inner, returnType, inner->enclosingClass)) != NULL && fcDtIsNonNull(returnSpec)) {
        inner->returnSpec = returnSpec; inner->returnType = returnType;
        inner->returnWhat = fcFmt(c, "The return value of '%s'", name);
    }
    for (i = 0; i < parms->count; i++) fcChunkMarkLocalName(c, inner->chunk, 0, i, ((FcLambdaParam*)parms->items[i])->name);
    if (rawAdd) EmitRawAdd(inner, rc, rawAdd);
    if (typeParams && typeParams->count > 0) E_op(inner, OP_TakeCallTypeArgs);
    checks = inner->chunk->len;
    EmitLambdaParamChecks(cm, inner, parms, (FcStmt*)body, false);
    if (accessor == 2 || (name && parms->count == 2 && streq0(name, "SetIndex"))) SetterChecksEnd(inner, checks);
    EmitWhereChecks(inner, typeParams, parms, name, false);
    EmitWhereChecks(inner, receiverWhere, parms, name, true);
    EmitRefParamChecks(inner, parms);
    for (i = 0; i < body->statements->count; i++) CompileStmt(inner, (FcStmt*)body->statements->items[i]);
    guards = EmitResultLeft(inner, body, derived);
    EmitReturnGuard(inner);
    if (inner->returnType) FitsEnd(inner, guards, inner->returnType);
    if (inner->returnSpec == NULL && returnType && !returnType->mayUndef && !EndsHere(body) && (returnSpec = DeclaredTypeOf(inner, returnType, inner->enclosingClass)) != NULL && fcDtTypeParamIndex(c, returnSpec, NULL) >= 0) {
        /* (a method with the result `T` that ends without a `return`: undefined - an exception when T is a `defined int`) */
        E_op(inner, OP_GuardTopType);
        E_u16(inner, E_str(inner, returnSpec));
        E_u16(inner, E_str(inner, fcFmt(c, "The return value of '%s'", name)));
    }
    E_op(inner, OP_Return);
    proto = fcProtoNew(c, inner->chunk, parms->count, access, CompileParamDefaults(cm, rc, parms), isStatic);
    proto->refMask = RefMaskOf(cm, parms);
    proto->paramTypes = OverloadTypesOf(inner, parms, rc);
    proto->paramSigs = OverloadSigsOf(inner, parms, rc);
    proto->typeParamCount = typeParams ? typeParams->count : 0;
    proto->paramNames = fcListNew(c);
    for (i = 0; i < parms->count; i++) fcListAdd(c, proto->paramNames, (void*)((FcLambdaParam*)parms->items[i])->name);
    proto->readsOnly = rc != NULL && !isStatic && accessor != 2 && fcReadingMethodsOf(c, parms, body);
    return proto;
}

static const char* OverloadTypeOf(FcComp* cm, FcLambdaParam* p, FcRtClass* owner);
static FcList* OverloadTypesOf(FcComp* cm, FcList* parms, FcRtClass* owner) {
    FcList* r = fcListNew(CC_);
    int i;
    for (i = 0; i < parms->count; i++) fcListAdd(CC_, r, (void*)OverloadTypeOf(cm, (FcLambdaParam*)parms->items[i], owner));
    return r;
}
static const char* OverloadTypeOf(FcComp* cm, FcLambdaParam* p, FcRtClass* owner) {
    FcTypeRef* t = p->type;
    bool methodParam, classParam;
    const char* name;
    FcKnown known;
    if (p->byRef) {   /* (`&` and the descriptor of its type: ovRefKind of the run time) */
        FcLambdaParam value = *p;
        value.byRef = false;
        return fcFmt(CC_, "&%s", OverloadTypeOf(cm, &value, owner));
    }
    if (p->arrayRanks->count > 0 || (t && t->arrayRank > 0)) return "k:array";
    if (t == NULL || fcTrIsInferred(t) || t->pointerDepth > 0) return "";
    if (t->lambdaSignature && t->lambdaSignature->isExpression) return "c:LambdaExpression";
    if (t->lambdaSignature != NULL || streq0(t->baseName, "lambda")) return "k:lambda";
    methodParam = fcTypeParamIndex(cm->methodTypeParams, t->baseName) >= 0;
    classParam = owner && owner->decl && fcTypeParamIndex(owner->decl->typeParams, t->baseName) >= 0;
    if (methodParam || classParam) { const char* core = DeclaredTypeOfCore(cm, t, owner); return fcFmt(CC_, "g:%s", core ? core : ""); }
    if (streq0(t->baseName, "int")) return "k:int";
    if (streq0(t->baseName, "float")) return "k:float";
    if (streq0(t->baseName, "bool")) return "k:bool";
    if (streq0(t->baseName, "char")) return "k:char";
    if (streq0(t->baseName, "string")) return "k:string";
    if (streq0(t->baseName, "class")) return "k:class";
    if (streq0(t->baseName, "word")) return "k:word";
    if (streq0(t->baseName, "any")) return "";
    { FcEnumType* et = EnumOfTypeRefIn(cm, t, owner); if (et != NULL) return fcFmt(CC_, "e:%s", et->name); }   /* (an enum is a type of its own, also for overloading: SPEC 5.4.3) */
    if (cm->sh->knownClassNames == NULL) return "";
    known = fcKnownOf(cm, fcKnownClassOrInterface);
    name = t->typeArgs && t->typeArgs->count > 0 ? fcResolveNewTarget(CC_, t, t->typeArgs->count, known) : fcTrResolveBaseName(CC_, t, known);
    if (fcDictHas(cm->sh->refParams->interfaceNames, name)) return fcFmt(CC_, "i:%s", name);
    if (fcDictHas(cm->sh->knownClassNames, name)) return fcFmt(CC_, "c:%s", name);
    return fcRpIsTypeParam(cm, t->baseName) ? "g:" : "";
}

/* ---- the full type of a parameter behind its kind (SPEC 5.4.3, docs/spec/ARRAY_OVERLOADS.md): "<signature>" - what two overloads are told apart by,
 * the same text for a method and the one that replaces it (fcSigOfParam: no owner in it, a type parameter is `$`) -, then after \x08 the test the run
 * time ranks a value with (vmScoreFull, OverloadScoreExpr):
 *   A<type>     an array of exactly this element type, as `x is of <type>` says it of a typed array (`Aint[]`, `Abyte[]`, `AGeo.Dog[][]`)
 *   G           an array of a type parameter (`T a[]`): every array, behind each typed one
 *   N           `generic X`: an object of X with whatever type arguments, behind each `X<...>`
 *   D<spec>     an object whose type arguments fit (the DeclaredType of the parameter); P<spec>: with a type parameter in them, behind each `X<...>`
 *   L<n>        a lambda type: a lambda of n parameters
 *   U<demand>   a number with a declared unit (the text of CheckUnit)
 * "" (no signature): a parameter whose kind says all. An array of `any`, of `class`, of lambdas or of numbers with a unit has a signature and no test:
 * it takes every array (the first without an element type exactly). */
typedef struct FcSigSelfC { FcComp* cm; FcRtClass* owner; } FcSigSelfC;
static const char* fcSigResolveC(void* self, const FcTypeRef* t) {
    FcComp* cm = ((FcSigSelfC*)self)->cm;
    FcEnumType* et = EnumOfTypeRefIn(cm, t, ((FcSigSelfC*)self)->owner);
    FcKnown known;
    if (et) return et->name;
    if (cm->sh->knownClassNames == NULL) return t->baseName;
    known = fcKnownOf(cm, fcKnownClassOrInterface);
    return t->typeArgs && t->typeArgs->count > 0 ? fcResolveNewTarget(CC_, t, t->typeArgs->count, known) : fcTrResolveBaseName(CC_, t, known);
}
static bool fcSigTypeParamC(void* self, const FcTypeRef* t) {
    FcSigSelfC* x = (FcSigSelfC*)self;
    FcComp* cm = x->cm;
    FcKnown known;
    if (fcTypeParamIndex(cm->methodTypeParams, t->baseName) >= 0) return true;
    if (x->owner && x->owner->decl && fcTypeParamIndex(x->owner->decl->typeParams, t->baseName) >= 0) return true;
    if (EnumOfTypeRefIn(cm, t, x->owner) != NULL || cm->sh->knownClassNames == NULL) return false;
    known = fcKnownOf(cm, fcKnownClassOrInterface);
    return !fcKnows(known, fcTrResolveBaseName(CC_, t, known));
}
static const char* LambdaTypesTextOf(FcComp* cm, const FcTypeRef* type, bool always, FcList* places);
/* The width of a number variable that goes to a `ref` parameter: "int[8]", "byte", "float[32]"; "": the program's (or no number). Both sides say it - the
 * parameter in its signature, the address in the type of its variable (EmitRefType) -, and the run time compares them (ovRefKind). */
static const char* RefWidthSig(FcComp* cm, const FcTypeRef* t) {
    bool isInt = streq0(t->baseName, "int");
    int program = isInt ? cm->sh->rr->intWidth : cm->sh->rr->floatWidth;
    if (streq0(t->baseName, "byte") || (isInt && t->isUnsigned && t->bitWidth == 8)) return "byte";
    if (!(isInt || streq0(t->baseName, "float")) || t->bitWidth == FC_NULL_INT || t->bitWidth == 0 || t->bitWidth == (program ? program : 64)) return "";
    return fcFmt(CC_, "%s[%s%d]", t->baseName, t->isUnsigned ? "u" : "", t->bitWidth);
}
static const char* OverloadSigOf(FcComp* cm, FcLambdaParam* p, FcRtClass* owner) {
    FcSigSelfC self;
    FcSigCtx x;
    const FcTypeRef* t = p->type;
    const char* key;
    const char* op = NULL;
    int rank;
    if (p->byRef) {
        FcLambdaParam value = *p;
        const char* sig;
        const char* width;
        value.byRef = false;
        sig = OverloadSigOf(cm, &value, owner);
        if (t == NULL || fcTrIsInferred(t) || t->pointerDepth > 0 || t->lambdaSignature != NULL || p->arrayRanks->count + t->arrayRank > 0 || !*(width = RefWidthSig(cm, t))) return sig;
        fcChunkUseFeature(CH_, FC_LEVEL_FullTypeOverloads);
        return fcFmt(CC_, "%s%s", width, *sig ? sig + strcspn(sig, ":\x08") : "");
    }
    if (!fcSigIsFull(p)) return "";
    self.cm = cm; self.owner = owner;
    x.c = CC_; x.resolve = fcSigResolveC; x.isTypeParam = fcSigTypeParamC; x.self = &self;
    key = fcSigOfParam(&x, p, true);
    rank = p->arrayRanks->count + t->arrayRank;
    if (rank > 0) {
        size_t n = strlen(key) - 2 * (size_t)rank;
        /* (`any a[]`: X, an array without an element type and no other - DECISIONS Nachtrag 22.12.2026 (2), rule 1; of rank above 1 every array, no test.
         * An array of numbers of `: any` unit: no test either - every array) */
        if (strchr(key, '$')) op = "G";
        else if (n == 3 && !strncmp(key, "any", 3)) op = rank == 1 ? "X" : NULL;
        else if (!(t->unit && (streq0(t->baseName, "int") || streq0(t->baseName, "float")))) op = fcFmt(CC_, "A%s", key);
        else if (!fcStartsWith(t->unit, "any")) {
            op = fcFmt(CC_, "A%s", key);
            if (rank > 1) {   /* (the arrays above the innermost ones carry "float:m[]": the unit as they have it) */
                const char* demand = fcUnitDemandOf(CC_, t);
                const char* colon = strchr(key, ':');
                FcBuf b = {0};
                fcBufFmt(&b, "A%.*s:%s", (int)(colon - key), key, demand[0] == '#' ? demand + 1 : demand);
                for (n = 0; n < (size_t)rank; n++) fcBufStr(&b, "[]");
                op = fcBufDone(CC_, &b);
                fcChunkUseFeature(CH_, FC_LEVEL_TypeArgArrays);
            }
        }
    } else if (t->lambdaSignature) {
        /* (behind the number of parameters `|` and the text of CheckLambdaTypes: a lambda that carries its signature is ranked by it) */
        if (!t->lambdaSignature->isSelector) {
            FcRtClass* at = cm->enclosingClass;
            const char* text;
            cm->enclosingClass = owner;
            text = LambdaTypesTextOf(cm, t, true, NULL);
            cm->enclosingClass = at;
            op = fcFmt(CC_, "L%d%s%s", t->lambdaSignature->paramTypeNames ? t->lambdaSignature->paramTypeNames->count : 0, text && *text ? "|" : "", text ? text : "");
        }
    } else if (t->anyArgs) op = "N";
    else if (t->typeArgs && t->typeArgs->count > 0) {
        const char* spec = DeclaredTypeOfCore(cm, t, owner);
        if (spec) op = fcFmt(CC_, "%c%s", fcSigMentionsTypeParam(&x, t, 0) ? 'P' : 'D', spec);
    } else if (t->unit) {
        const char* demand = fcUnitDemandOf(CC_, t);
        if (demand) op = fcFmt(CC_, "U%s", demand);
    }
    fcChunkUseFeature(CH_, FC_LEVEL_FullTypeOverloads);   /* (an older VM reads the descriptor as one text: it would not know the kind) */
    return op ? fcFmt(CC_, "%s\x08%s", key, op) : key;
}
static FcList* OverloadSigsOf(FcComp* cm, FcList* parms, FcRtClass* owner) {
    FcList* r = NULL;
    int i, k;
    for (i = 0; i < parms->count; i++) {
        const char* sig = OverloadSigOf(cm, (FcLambdaParam*)parms->items[i], owner);
        if (!*sig && !r) continue;
        if (!r) { r = fcListNew(CC_); for (k = 0; k < i; k++) fcListAdd(CC_, r, (void*)""); }
        fcListAdd(CC_, r, (void*)sig);
    }
    return r;
}

/* ---- the full signature a lambda value carries (Lam.psigs; DECISIONS Nachtrag 22.12.2026 (3), typing point 1) ----
 * The full type of one parameter or of the result as the run time compares it (fcSigText, `rt`; a single number without its unit - a value's unit is
 * checked where it is used); "": the lambda does not say it. */
static const char* LambdaSigOfParam(FcComp* cm, const FcLambdaParam* p, FcRtClass* owner, int place) {
    FcSigSelfC self;
    FcSigCtx x;
    FcBuf b = {0};
    if (p->type == NULL || fcTrIsInferred(p->type) || p->type->pointerDepth > 0) return "";
    self.cm = cm; self.owner = owner;
    x.c = CC_; x.resolve = fcSigResolveC; x.isTypeParam = fcSigTypeParamC; x.self = &self;
    fcBufStr(&b, p->byRef || p->type->byRef ? "ref " : "");
    /* (as a type inside a lambda type is written: `(int lambda<int[]>)` - no width but that of a `ref` number, a number with its unit; a type parameter is `$`) */
    fcSigTextA(&x, &b, p->type, p->arrayRanks ? p->arrayRanks->count : 0, true, 1, place);
    if ((p->byRef || p->type->byRef) && p->type->lambdaSignature == NULL && (p->arrayRanks ? p->arrayRanks->count : 0) + p->type->arrayRank == 0) {   /* (a `ref` number with its width: lamRefPart, ovRefKind) */
        const char* text = fcBufDone(CC_, &b);
        const char* width = RefWidthSig(cm, p->type);
        return *width ? fcFmt(CC_, "ref %s%s", width, text + 4 + strcspn(text + 4, ":")) : text;
    }
    return fcBufDone(CC_, &b);
}
/* the descriptors of a lambda's parameters: those of an overload, a `ref` one with `&` in front ("&k:int"; "&": no type - lamRefPart of the run time) */
static FcList* LambdaTypesOf(FcComp* cm, FcProto* proto, FcList* parms, FcRtClass* owner) {
    FcList* types = OverloadTypesOf(cm, parms, owner);
    proto->refMask = RefMaskOf(cm, parms);
    if (proto->refMask != 0) fcChunkUseFeature(CH_, FC_LEVEL_DefinedTypeArgs);   /* (an older VM does not know a lambda's `ref` parameters) */
    return types;
}
/* The entries of a lambda's proto: paramTypes gets the descriptor of the result behind those of the parameters (`result`: what it gives, NULL: not known
 * before it is called; "k:undefined": it gives nothing), paramSigs the full types - one entry more than it has parameters says the VM and the generated
 * code that the lambda carries its full signature. */
static void LambdaFullSignature(FcComp* cm, FcProto* proto, FcList* parms, FcTypeRef* result, FcRtClass* owner) {
    int i;
    const char* d = "";
    const char* sig = "";
    proto->paramSigs = fcListNew(CC_);
    for (i = 0; i < parms->count; i++) fcListAdd(CC_, proto->paramSigs, (void*)LambdaSigOfParam(cm, (FcLambdaParam*)parms->items[i], owner, SIG_Result));
    /* (a lambda that gives nothing - it ends without a value, it throws: not known, as before) */
    if (result && streq0(result->baseName, "undefined") && result->arrayRank == 0) { d = ""; sig = ""; }
    else if (result && result->arrayRank == 0 && result->lambdaSignature == NULL) {
        FcLambdaParam p;
        memset(&p, 0, sizeof p);
        p.type = result;
        p.arrayRanks = fcListNew(CC_);
        d = OverloadTypeOf(cm, &p, owner);
        if (!*d || d[0] == 'g') d = "";
        else { sig = LambdaSigOfParam(cm, &p, owner, SIG_Result); if (strchr(sig, '$')) { d = ""; sig = ""; } }
    }
    fcListAdd(CC_, proto->paramTypes, (void*)d);
    fcListAdd(CC_, proto->paramSigs, (void*)sig);
    fcChunkUseFeature(CH_, FC_LEVEL_FullTypeOverloads);   /* (an older VM takes a lambda's types only with one entry per parameter) */
}

static uint64_t CompileArgs(FcComp* cm, FcList* args, bool scopeCreating, FcBoolMask* refs);
static void EmitCopyArgsPrefix(FcComp* cm, uint64_t mask);

/* Is the field one that never holds undefined, as it is declared or as the type checker found it? first: what `defined T x` holds without a first value, NULL: its type has none. */
static bool FieldNeverUndefined(FcComp* cm, const FcRtClass* rc, const char* name, const FcConst** first) {
    int i;
    *first = NULL;
    for (i = 0; rc->decl != NULL && i < rc->decl->members->count; i++) {
        FcFieldDecl* fd = (FcFieldDecl*)rc->decl->members->items[i];
        FcTypeRef* sure;
        if (fd->h.kind != SK_FieldDecl || fd->isStatic || !streq0(fd->name, name)) continue;
        if (fd->type == NULL || (fd->arrayRanks && fd->arrayRanks->count > 0) || fd->type->arrayRank > 0 || fd->type->pointerDepth > 0) return false;
        if (!fd->type->nonNull && !(cm->sh->rr->derivedDefinedFields && fcDictHas(cm->sh->rr->derivedDefinedFields, fd))) return false;
        sure = fcTrCopy(CC_, fd->type);
        sure->nonNull = true;
        *first = DefinedZeroOf(cm, sure);
        return fd->type->nonNull;
    }
    return false;
}
static void CompileDiscardedExpr(FcComp* cm, FcExpr* expr);
static void EmitReleaseTemps(FcComp* cm, FcExpr* e);
/* the first value of the field number `at`: a constant, what its initializer gives */
static void EmitFieldInit(FcComp* cm, FcComp* inner, FcRtClass* rc, int at, bool* touched) {
    SkipCtx* skip;
    const char* fieldName = (const char*)rc->fieldNames->items[at];
    FcProto* initProto = (FcProto*)rc->fieldInits->items[at];
    FcConst* constant;
    int protoIdx;
    if (TryGetConstantInitializer(initProto, &constant)) {
        if (!*touched && constant->kind == CK_Undefined) return;
        {   /* (a `defined` object: EmitLead gave it its value. An undefined is never stored in it) */
            const FcConst* first;
            if (constant->kind == CK_Undefined && FieldNeverUndefined(inner, rc, fieldName, &first) && first == NULL) return;
        }
        EmitLoadConst(inner, constant);
        EmitWidthIfNeeded(inner, FieldStoreWidth(cm, fieldName), fcRpFieldUnit(cm, fieldName));
        E_op(inner, OP_SetFieldOnThis);
        E_u16(inner, E_str(inner, fieldName));
        return;
    }
    protoIdx = fcChunkAddProto(CC_, inner->chunk, initProto);
    {   /* (a first value that does not fit and is resumed, SPEC 7.5: a field that is never undefined has the first value of its type - stored before; where there is none, it throws again) */
        const FcConst* first = NULL;
        bool needs = cm->sh->rr->resumeTypes && FieldNeverUndefined(inner, rc, fieldName, &first);
        if (first != NULL) {
            EmitLoadConst(inner, (FcConst*)first);
            EmitWidthIfNeeded(inner, FieldStoreWidth(cm, fieldName), fcRpFieldUnit(cm, fieldName));
            E_op(inner, OP_SetFieldOnThis);
            E_u16(inner, E_str(inner, fieldName));
        }
        skip = SkipBegin(inner, needs && first == NULL ? -1 : RP_None, 0);
    }
    E_op(inner, OP_LoadThis);
    E_op(inner, OP_CallProtoWithThis);
    E_u16(inner, protoIdx);
    E_u8(inner, 0);
    (void)E_here(inner);
    EmitWidthIfNeeded(inner, FieldStoreWidth(cm, fieldName), fcRpFieldUnit(cm, fieldName));
    E_op(inner, OP_SetFieldOnThis);
    E_u16(inner, E_str(inner, fieldName));
    SkipStop(inner, skip); SkipTo(inner, skip);
    *touched = true;
}
static FcFieldDecl* FieldDeclOf(const FcRtClass* rc, const char* name) {
    int i;
    for (i = 0; rc->decl != NULL && i < rc->decl->members->count; i++) {
        FcFieldDecl* fd = (FcFieldDecl*)rc->decl->members->items[i];
        if (fd->h.kind == SK_FieldDecl && !fd->isStatic && (streq0(fd->name, name) || (fcStartsWith(fd->name, "_Auto") && streq0(fd->name + 5, name)))) return fd;
    }
    return NULL;
}
/* What gives the `defined` objects of the class their values (SPEC 8.10b, SettleDefinedObjects): their initializers, the first statements of the constructor. It
 * runs before the constructor of the base class, behind its `operands` arguments; `led`: the fields the statements set. */
static int EmitLead(FcComp* cm, FcComp* inner, FcRtClass* rc, FcConstructorDecl* ctor, int operands, FcDict* led) {
    const FcResolveResult* rr = cm->sh->rr;
    int count = ctor && rr->leadStmts ? FC_VALI(fcDictGet(rr->leadStmts, ctor)) : 0, i;
    bool touched = true;
    if (operands > 0) fcListAdd(CC_, inner->residents, FC_IVAL(operands));
    for (i = 0; i < rc->fieldNames->count; i++) {
        const FcFieldDecl* fd = FieldDeclOf(rc, (const char*)rc->fieldNames->items[i]);
        if (fd != NULL && rr->leadInits && fcDictHas(rr->leadInits, fd)) EmitFieldInit(cm, inner, rc, i, &touched);
    }
    for (i = 0; i < count; i++) {
        FcExprStmt* st = (FcExprStmt*)ctor->body->statements->items[i];
        FcExpr* target = ((FcAssignExpr*)st->expression)->target;
        const char** name = target->kind == EK_MemberExpr ? &((FcMemberExpr*)target)->name : &((FcIdentifierExpr*)target)->name;
        const char* written = *name;
        const FcFieldDecl* fd = FieldDeclOf(rc, written);
        SkipCtx* skip;
        fcChunkMarkLine(CC_, inner->chunk, CurrentSourceIndex(inner), st->h.line);
        skip = SkipBegin(inner, -1, 0);   /* (there is no value to go on with: one that failed throws again) */
        if (fd) { *name = fd->name; fcSetAdd(led, fd->name); }   /* (an auto property: its field - a setter that overrides it has nothing to do with it yet) */
        CompileDiscardedExpr(inner, st->expression);
        *name = written;
        SkipStop(inner, skip); SkipTo(inner, skip);
        if (operands == 0) EmitReleaseTemps(inner, st->expression);   /* (else what the arguments made has to live on: it goes with the constructor) */
    }
    if (operands > 0) inner->residents->count--;
    return count;
}
static FcProto* CompileConstructorProto(FcComp* cm, FcRtClass* rc, FcConstructorDecl* ctor, int access) {
    FcCtx* c = CC_;
    FcComp* inner = fcCompInner(cm, rc);
    int headerLine = ctor ? ctor->h.line : (rc->decl ? rc->decl->h.line : 0);
    bool fieldsMayBeTouched;
    FcDict* led = fcDictNew(c, FC_KEY_STR);
    int i, lead = 0;
    FcProto* proto;
    SkipCtx* skip;
    inner->chunk->ownerClass = rc;
    if (headerLine > 0) fcChunkMarkLine(c, inner->chunk, CurrentSourceIndex(inner), headerLine);
    if (ctor) {
        for (i = 0; i < ctor->params->count; i++) fcChunkMarkLocalName(c, inner->chunk, 0, i, ((FcLambdaParam*)ctor->params->items[i])->name);
        EmitLambdaParamChecks(cm, inner, ctor->params, NULL, false);
        EmitRefParamChecks(inner, ctor->params);
    }
    if (rc->decl != NULL && cm->sh->rr->earlyFields) {   /* (what a base constructor or an initializer may look at: definedfields.c) */
        FcList* members = rc->decl->members;
        for (i = 0; i < members->count; i++) {
            FcFieldDecl* fd = (FcFieldDecl*)members->items[i];
            FcConst* first;
            if (fd->h.kind != SK_FieldDecl || !fcDictHas(cm->sh->rr->earlyFields, fd) || (first = DefinedZeroOf(inner, fd->type)) == NULL) continue;
            EmitLoadConst(inner, first);
            EmitWidthIfNeeded(inner, FieldStoreWidth(cm, fd->name), fcRpFieldUnit(cm, fd->name));
            E_op(inner, OP_SetFieldOnThis);
            E_u16(inner, E_str(inner, fd->name));
        }
    }
    if (rc->base != NULL) {
        FcList* baseArgs = ctor ? ctor->baseArgs : NULL;
        uint64_t baseCopyMask;
        inner->baseArgs = true;   /* (the base constructor always runs: an argument that failed is a value of its type) */
        baseCopyMask = baseArgs ? CompileArgs(inner, baseArgs, true, fcRpForConstructor(cm, rc->base->name, baseArgs->count)) : 0;
        inner->baseArgs = false;
        lead = EmitLead(cm, inner, rc, ctor, baseArgs ? baseArgs->count : 0, led);
        if (headerLine > 0) fcChunkMarkLine(c, inner->chunk, CurrentSourceIndex(inner), headerLine);
        skip = SkipBegin(inner, RP_None, 0);
        EmitCopyArgsPrefix(inner, baseCopyMask);
        E_op(inner, OP_ConstructBase);
        E_u16(inner, E_str(inner, rc->base->name));
        E_u8(inner, baseArgs ? baseArgs->count : 0);
        E_op(inner, OP_Pop);
        SkipStop(inner, skip); SkipTo(inner, skip);
    } else lead = EmitLead(cm, inner, rc, ctor, 0, led);
    fieldsMayBeTouched = rc->base != NULL;
    for (i = 0; i < rc->fieldNames->count; i++) {
        const FcFieldDecl* fd = FieldDeclOf(rc, (const char*)rc->fieldNames->items[i]);
        if (fd != NULL && ((cm->sh->rr->leadInits && fcDictHas(cm->sh->rr->leadInits, fd)) || (fd->initializer == NULL && fcDictHas(led, fd->name)))) continue;   /* (EmitLead) */
        EmitFieldInit(cm, inner, rc, i, &fieldsMayBeTouched);
    }
    if (ctor) for (i = lead; i < ctor->body->statements->count; i++) CompileStmt(inner, (FcStmt*)ctor->body->statements->items[i]);
    EmitLoadConst(inner, fcMakeUndefined(c));
    E_op(inner, OP_Return);
    proto = fcProtoNew(c, inner->chunk, ctor ? ctor->params->count : 0, access, ctor ? CompileParamDefaults(cm, rc, ctor->params) : fcListNew(c), false);
    proto->refMask = ctor ? RefMaskOf(cm, ctor->params) : 0;
    proto->paramTypes = ctor ? OverloadTypesOf(inner, ctor->params, rc) : NULL;
    proto->paramSigs = ctor ? OverloadSigsOf(inner, ctor->params, rc) : NULL;
    proto->paramNames = fcListNew(c);
    if (ctor) for (i = 0; i < ctor->params->count; i++) fcListAdd(c, proto->paramNames, (void*)((FcLambdaParam*)ctor->params->items[i])->name);
    return proto;
}

/* ---- statements ---- */
static void CompileStmtCore(FcComp* cm, FcStmt* stmt);
static void CompileStmt(FcComp* cm, FcStmt* stmt) {
    int scopeDepth = cm->currentScopeDepth;
    int loopCount = cm->loopStack->count;
    SkipCtx* skip = cm->skip;
    FC_TRY(cm->c) {
        CompileStmtCore(cm, stmt);
    } FC_CATCH(cm->c) {
        if (!fcCompCatchable(cm->c)) fcRethrow(cm->c);
        fcCompCollect(cm, stmt->line, CurrentSourceIndex(cm));
        cm->currentScopeDepth = scopeDepth;
        cm->skip = skip;
        while (cm->loopStack->count > loopCount) cm->loopStack->count--;
    } FC_END_TRY;
}

static void CompileBlockNewScope(FcComp* cm, FcBlockStmt* block);
static void CompileExprStmt(FcComp* cm, FcExpr* expr);
static void EmitReleaseTemps(FcComp* cm, FcExpr* e);
static void CompileIf(FcComp* cm, FcIfStmt* s);
static int BitsCondition(FcComp* cm, const FcExpr* e);
static void CompileWhile(FcComp* cm, FcWhileStmt* s);
static void CompileDoWhile(FcComp* cm, FcDoWhileStmt* s);
static void CompileFor(FcComp* cm, FcForStmt* s);
static void CompileForeach(FcComp* cm, FcForeachStmt* fs);
static void CompileTry(FcComp* cm, FcTryStmt* t);
static void CompileLambda(FcComp* cm, FcLambdaExpr* lambda);

/* What a `T x = v` has whose value failed: `undefined` - where it is `defined`, or the program counts on a value there, the first value of its type */
static int DeclaredValue(FcComp* cm, const FcVarDeclStmt* vd) {
    const FcResumePlace* place = cm->sh->rr->resumeTypes && vd->initializer ? (const FcResumePlace*)fcDictGet(cm->sh->rr->resumeTypes, vd->initializer) : NULL;
    bool declared = vd->type != NULL && !fcTrIsInferred(vd->type);
    int value;
    if (!cm->sh->rr->resumeTypes) return 0;
    value = PlaceValue(cm, declared ? RankedType(cm, vd->type, vd->arrayRanks->count) : place ? place->type : NULL, place && place->never);
    return value < 0 && !declared ? RP_Undef : value;
}
/* ... what a `return` gives whose value failed */
static int ReturnValue(FcComp* cm, const FcExpr* e) {
    const FcResumePlace* place = cm->sh->rr->resumeTypes ? (const FcResumePlace*)fcDictGet(cm->sh->rr->resumeTypes, e) : NULL;
    if (!cm->sh->rr->resumeTypes) return 0;
    if (cm->returnType != NULL) return PlaceValue(cm, cm->returnType, true);
    if (cm->declaredReturn != NULL) return PlaceValue(cm, cm->declaredReturn, place && place->never);
    return ExprPlaceValue(cm, e);
}
static void CompileStmtCore(FcComp* cm, FcStmt* stmt) {
    FcCtx* c = CC_;
    int i, k;
    SkipCtx* skip;
    fcChunkMarkLine(c, CH_, CurrentSourceIndex(cm), stmt->line);
    switch (stmt->kind) {
        case SK_BlockStmt: CompileBlockNewScope(cm, (FcBlockStmt*)stmt); break;
        case SK_ExprStmt:
            CompileExprStmt(cm, ((FcExprStmt*)stmt)->expression);
            break;
        case SK_NoOpStmt: case SK_TypeCheckDirective: case SK_GlobalJobsDirective: case SK_StackTraceDirective: case SK_TimeoutDirective: case SK_EndWaitDirective: case SK_NoShadowDirective: break;
        case SK_VarDeclStmt: {
            FcVarDeclStmt* vd = (FcVarDeclStmt*)stmt;
            bool autoArrayAlloc = vd->initializer == NULL && vd->arrayRanks->count > 0 && vd->arrayRanks->items[0] != NULL;
            FcConst* zero;
            const char* classArrayText = NULL;
            int classArrayCode;
            skip = vd->initializer != NULL || autoArrayAlloc ? SkipBegin(cm, DeclaredValue(cm, vd), 0) : NULL;
            if (vd->initializer != NULL) {
                CompileExprFor(cm, vd->initializer, vd->arrayRanks->count == 0 ? (vd->type ? fcTrWidthCode(vd->type) : 0) : 0);
                if (vd->arrayRanks->count == 0 && !LambdaProvenInit(cm, vd->initializer)) EmitCheckLambdaSignatureIfNeeded(cm, vd->type);
            } else if (autoArrayAlloc) CompileArrayAlloc(cm, vd->arrayRanks, 0, IsByteBuffer(CC_, vd->type, vd->arrayRanks->count));
            else if (vd->arrayRanks->count == 0 && (zero = DefinedZeroOf(cm, vd->type)) != NULL) EmitLoadConst(cm, zero);
            else if (vd->arrayRanks->count == 0) EmitFirstValue(cm, vd->type, false);
            else EmitLoadConst(cm, fcMakeUndefined(c));
            EmitCheckUnitIfNeeded(cm, vd->type ? fcUnitDemandOf(c, vd->type) : NULL);
            if ((classArrayCode = ClassArrayCode(cm, vd->type, vd->arrayRanks->count, cm->enclosingClass, &classArrayText)) != 0) EmitWidthIfNeeded(cm, classArrayCode, classArrayText);
            else {
                int widthCode = vd->arrayRanks->count == 0 ? (vd->type ? fcTrWidthCode(vd->type) : 0) : (vd->type ? fcTrArrayWidthCode(c, vd->type, vd->arrayRanks->count) : 0);
                /* `var a = new int[n]` has the type of its initializer, for good, at run time too: the array is typed as `int a[] = new int[n]` is (it is not an
                   open array that takes any value; an element of another type is the ArgumentException of a declared array) - SPEC 3.1, TYPES.md */
                if (widthCode == 0 && vd->initializer != NULL && vd->initializer->kind == EK_NewArrayExpr && vd->arrayRanks->count == 0 && (vd->type == NULL || fcTrIsInferred(vd->type))) {
                    FcNewArrayExpr* na = (FcNewArrayExpr*)vd->initializer;
                    if (na->elementType != NULL && na->elementType->arrayRank == 0 && na->sizeExprs->count > 0) widthCode = fcTrArrayWidthCode(c, na->elementType, na->sizeExprs->count);
                }
                EmitWidthIfNeeded(cm, widthCode, vd->type ? (vd->arrayRanks->count == 0 ? fcUnitDemandOf(c, vd->type) : fcArrayUnitDemandOf(c, vd->type)) : NULL);
            }
            SkipStop(cm, skip); SkipTo(cm, skip);
            /* (a declared array of rank 1: a defined array given to a plain declaration is a copy - it belongs to this scope, like a fresh value) */
            if (vd->initializer != NULL ? MayBeUnclaimed(cm, vd->initializer) || (vd->arrayRanks->count == 1 && vd->type != NULL && !fcTrIsInferred(vd->type)) : autoArrayAlloc) EmitClaimToScope(cm, 0, true, false);
            fcChunkMarkDeclaredName(c, CH_, E_here(cm), vd->name);
            E_op(cm, OP_DeclareLocal);
            if (vd->initializer != NULL) EmitReleaseTemps(cm, vd->initializer);
            break;
        }
        case SK_IfStmt: CompileIf(cm, (FcIfStmt*)stmt); break;
        case SK_WhileStmt: CompileWhile(cm, (FcWhileStmt*)stmt); break;
        case SK_DoWhileStmt: CompileDoWhile(cm, (FcDoWhileStmt*)stmt); break;
        case SK_ForStmt: CompileFor(cm, (FcForStmt*)stmt); break;
        case SK_ForeachStmt: CompileForeach(cm, (FcForeachStmt*)stmt); break;
        case SK_ReturnStmt: {
            FcReturnStmt* rs = (FcReturnStmt*)stmt;
            int keepResidents = 0, r, n;
            skip = rs->value != NULL ? SkipBegin(cm, ReturnValue(cm, rs->value), 0) : NULL;
            if (rs->value != NULL) {
                CompileExpr(cm, rs->value);
                EmitLambdaStoreCheck(cm, rs->value);   /* (a lambda from `any` returned as a lambda type: checked as objects are - DECISIONS Nachtrag 21.12.2026 (5)) */
                if (cm->returnUnit != NULL) EmitCheckUnitIfNeeded(cm, cm->returnUnit);
                if (cm->returnArray) {
                    const char* returnArrayText = NULL;
                    int returnArrayCode;
                    /* (TA_Param: an array of the returning call itself is nobody else's - it becomes what the return type says in place, without a copy) */
                    int returnMode = cm->returnArrayRank == 1 ? TA_Param : 0;
                    if ((returnArrayCode = ClassArrayCode(cm, cm->returnArray, cm->returnArrayRank, cm->enclosingClass, &returnArrayText)) != 0) EmitWidthIfNeeded(cm, returnArrayCode | returnMode, returnArrayText);
                    else EmitWidthIfNeeded(cm, fcTrArrayWidthCode(c, cm->returnArray, cm->returnArrayRank) | returnMode, fcArrayUnitDemandOf(c, cm->returnArray));
                }
            } else EmitLoadConst(cm, fcMakeUndefined(c));
            i = FitsFrom(cm);
            EmitReturnGuard(cm);
            if (!skip && cm->returnType) FitsEnd(cm, i, cm->returnType);
            SkipStop(cm, skip); SkipTo(cm, skip);
            for (k = cm->tryStack->count - 1; k >= 0; k--)
                if (((FcTryCtx*)cm->tryStack->items[k])->phase == TRY_Catch) {
                    E_op(cm, OP_LoadLocal);
                    E_u16(cm, cm->currentScopeDepth - (((FcTryCtx*)cm->tryStack->items[k])->outerDepth + 1));
                    E_u16(cm, 0);
                    E_op(cm, OP_ClearPendingResume);
                }
            for (k = cm->tryStack->count - 1; k >= 0; k--)
                if (((FcTryCtx*)cm->tryStack->items[k])->stmt->finallyBlock != NULL) { keepResidents = ((FcTryCtx*)cm->tryStack->items[k])->residentsAtStart; break; }
            for (r = cm->residents->count - 1; r >= keepResidents; r--)
                for (n = 0; n < FC_VALI(cm->residents->items[r]); n++) { E_op(cm, OP_Swap); E_op(cm, OP_Pop); }
            E_op(cm, OP_Return);
            break;
        }
        case SK_DeleteStmt:
            skip = SkipBegin(cm, RP_None, 0);
            CompileExpr(cm, ((FcDeleteStmt*)stmt)->target);
            E_op(cm, OP_Delete);
            SkipStop(cm, skip); SkipTo(cm, skip);
            EmitReleaseTemps(cm, ((FcDeleteStmt*)stmt)->target);
            break;
        case SK_ThrowStmt:
            skip = SkipBegin(cm, RP_None, 0);
            CompileExpr(cm, ((FcThrowStmt*)stmt)->value);
            E_op(cm, OP_Throw);
            E_op(cm, OP_Pop);
            SkipStop(cm, skip); SkipTo(cm, skip);
            if (cm->sh->rr->resumeTypes) EmitReleaseTemps(cm, ((FcThrowStmt*)stmt)->value);   /* (resumed: an exception nobody else has dies with the statement) */
            break;
        case SK_TryStmt: CompileTry(cm, (FcTryStmt*)stmt); break;
        case SK_BreakStmt: CompileBreakOrContinue(cm, true, ((FcBreakStmt*)stmt)->levels); break;
        case SK_ContinueStmt: CompileBreakOrContinue(cm, false, ((FcContinueStmt*)stmt)->levels); break;
        case SK_FireStmt: skip = SkipBegin(cm, RP_None, 0); CompileFireStmt(cm, (FcFireStmt*)stmt); SkipStop(cm, skip); SkipTo(cm, skip); break;
        case SK_LeaveStmt: E_op(cm, OP_Leave); break;
        case SK_SectionEnterStmt: E_op(cm, OP_SectionEnter); break;
        case SK_SectionExitStmt: E_op(cm, OP_SectionExit); break;
        case SK_SilenceStmt: {
            FcSilenceStmt* silence = (FcSilenceStmt*)stmt;
            skip = SkipBegin(cm, RP_None, 0);
            CompileExpr(cm, silence->target);
            if (silence->memberForm) {
                E_op(cm, OP_SilenceMember);
                E_u16(cm, silence->member ? E_str(cm, silence->member) : 0);
                E_u8(cm, silence->member == NULL ? 1 : 0);
            } else E_op(cm, OP_SilenceValue);
            SkipStop(cm, skip); SkipTo(cm, skip);
            break;
        }
        case SK_PostGlobalStmt: {
            FcPostGlobalStmt* pg = (FcPostGlobalStmt*)stmt;
            skip = SkipBegin(cm, RP_None, 0);
            for (i = 0; i < pg->args->count; i++) CompileExpr(cm, (FcExpr*)pg->args->items[i]);
            CompileLambda(cm, (FcLambdaExpr*)pg->lambda);
            E_op(cm, OP_PostGlobal);
            E_u8(cm, (pg->args->count | (pg->onTarget ? 0x80 : 0)) & 0xFF);
            E_u8(cm, pg->withCount & 0xFF);
            SkipStop(cm, skip); SkipTo(cm, skip);
            break;
        }
        case SK_TerminateStmt:
            skip = SkipBegin(cm, RP_None, 0);
            if (((FcTerminateStmt*)stmt)->value) CompileExpr(cm, ((FcTerminateStmt*)stmt)->value);
            else EmitLoadConst(cm, fcMakeUndefined(c));
            E_op(cm, OP_Terminate);
            SkipStop(cm, skip); SkipTo(cm, skip);
            break;
        case SK_CatchThreadsDecl: CompileCatchThreadsDecl(cm, (FcCatchThreadsDecl*)stmt); break;
        case SK_CatchTerminateDecl: CompileCatchTerminateDecl(cm, (FcCatchTerminateDecl*)stmt); break;
        case SK_ProcessStmt: skip = SkipBegin(cm, RP_None, 0); CompileExpr(cm, ((FcProcessStmt*)stmt)->target); E_op(cm, OP_Process); SkipStop(cm, skip); SkipTo(cm, skip); break;
        case SK_ClassDecl: case SK_InterfaceDecl: case SK_EnumDecl: case SK_ExternDecl: break;
        case SK_ClassExtensionDecl:
            fcCompNotSupported(cm, "Internal error: 'class extends %s' was not merged (the program must be produced by Parser.Parse()/ParseMultiple()).",
                ((FcClassExtensionDecl*)stmt)->targetRef->baseName);
        case SK_UnsafeStmt: CompileBlockNewScope(cm, ((FcUnsafeStmt*)stmt)->body); break;
        default: {
            static const char* const names[] = {
#define FC_SN(n) #n,
                FC_STMT_KINDS(FC_SN)
#undef FC_SN
            };
            fcCompNotSupported(cm, "Statement %s is not supported.", names[stmt->kind]);
        }
    }
}

static const char* MapTypeRef(FcComp* cm, const char* text);
/* The text of CheckLambdaTypes for a lambda type (NULL: nothing of it is checked): per parameter (`;`) the descriptors of the lambda parameter types
 * that take it (`,`) - TYPING phase 4; a parameter of a type parameter `t:<its text>` (`$k@Class`, `$k@`), resolved by the running code to its type
 * argument (DECISIONS Nachtrag 21.12.2026 (5)). Behind the descriptors `\x07<the full type>`, and after the parameters `\x08<what the lambda may
 * give>\x07<the full type of the result>` (lambdaSigFits; DECISIONS Nachtrag 22.12.2026 (3), typing point 1): nothing for `any`, `undefined` (the
 * result is discarded), `string` (it holds the text of what goes in, D14), `class`, a type parameter; a number with what widens into it.
 * `always`: the text also where nothing is checked (the choice of an overload ranks by the full types). `places`: a parameter or a result that names a type
 * parameter is a place in the text (`\x01p`, `\x01&` a `ref` one, `\x01r` the result), its type argument text goes into the list - "": not known here. */
static const char* LambdaPlace(FcComp* cm, FcList* places, const FcTypeRef* type, const char* kind) {
    const char* t = TypeArgText(cm, type, cm->enclosingClass, NULL, 0);
    fcListAdd(CC_, places, (void*)(strchr(t, '$') ? t : ""));
    return kind;
}
static const char* LambdaTypesTextOf(FcComp* cm, const FcTypeRef* type, bool always, FcList* places) {
    FcBuf b = {0};
    bool any = false;
    const FcLambdaSignature* ls;
    int i, n;
    if (!type || !type->lambdaSignature || type->lambdaSignature->isExpression || type->lambdaSignature->isSelector) return NULL;
    ls = type->lambdaSignature;
    n = ls->paramTypes ? ls->paramTypes->count : 0;
    fcBufStr(&b, "");
    for (i = 0; i < n; i++) {
        FcLambdaParam p;
        const char* d;
        const char* sig;
        memset(&p, 0, sizeof p);
        p.type = (FcTypeRef*)ls->paramTypes->items[i];
        p.arrayRanks = fcListNew(CC_);
        d = p.type ? OverloadTypeOf(cm, &p, cm->enclosingClass) : "";
        if (i) fcBufChar(&b, ';');
        if (places && p.type && strchr(LambdaSigOfParam(cm, &p, cm->enclosingClass, SIG_Result), '$')) {
            if (p.type->byRef) fcChunkUseFeature(CH_, FC_LEVEL_DefinedTypeArgs);
            fcBufStr(&b, LambdaPlace(cm, places, p.type, p.type->byRef ? "\x01&" : "\x01p"));
            continue;
        }
        if (p.type && p.type->byRef) {   /* (`ref`: the type itself, nothing that widens into it - the lambda reads and writes the variable) */
            any = true;
            fcBufChar(&b, '&');
            fcChunkUseFeature(CH_, FC_LEVEL_DefinedTypeArgs);
        }
        /* (a declared `any` passes every value: only a lambda parameter without a type, `any` or a type parameter takes it - DECISIONS Nachtrag 21.12.2026 (4)) */
        if (p.type && streq0(p.type->baseName, "any") && p.type->arrayRank == 0 && p.type->pointerDepth == 0 && p.type->lambdaSignature == NULL) { any = true; fcBufChar(&b, 'a'); }
        else if (d[0] == 'g') {
            /* (a type parameter: its type argument where the code runs - `Box<string>` passes strings, `Box<any>` every value) */
            const char* t = MapTypeRef(cm, TypeArgText(cm, p.type, cm->enclosingClass, NULL, 0));
            if (t[0] == '$') { any = true; fcBufFmt(&b, "t:%s", t); }
        } else if (d[0] == 'k' || d[0] == 'c' || d[0] == 'i' || d[0] == 'e') {
            any = true;
            fcBufStr(&b, d);
            if (p.type->byRef) { }
            /* (`class` takes an object of every class, an array and a buffer - TYPING 2) */
            else if (d[0] == 'c' || d[0] == 'i' || streq0(d, "k:array")) fcBufStr(&b, ",k:class");
            /* (and what it widens into, as the type checker lets it: an int into a float or a word, a char into an int, a word into a float - TYPING 4.2) */
            else if (streq0(d, "k:int")) fcBufStr(&b, ",k:float,k:word");
            else if (streq0(d, "k:char")) fcBufStr(&b, ",k:int");
            else if (streq0(d, "k:word")) fcBufStr(&b, ",k:float");
        }
        sig = p.type ? LambdaSigOfParam(cm, &p, cm->enclosingClass, SIG_Result) : "any";
        if (*sig) fcBufFmt(&b, "\x07%s", sig);
    }
    {   /* the result */
        FcLambdaParam p;
        FcTypeRef named;
        const char* d = "";
        const char* sig = "";
        memset(&p, 0, sizeof p);
        p.arrayRanks = fcListNew(CC_);
        if (ls->returnType) p.type = ls->returnType;
        else if (ls->returnTypeName) {
            memset(&named, 0, sizeof named);
            named.baseName = ls->returnTypeName; named.bitWidth = FC_NULL_INT; named.namespaces = ls->namespaces; named.anyArgs = ls->returnAnyArgs;
            p.type = &named;
        }
        if (p.type && !streq0(p.type->baseName, "undefined") && p.type->lambdaSignature == NULL) {
            d = OverloadTypeOf(cm, &p, cm->enclosingClass);
            if (!(d[0] == 'k' || d[0] == 'c' || d[0] == 'i' || d[0] == 'e') || streq0(d, "k:string") || streq0(d, "k:class") || streq0(d, "k:lambda") || streq0(d, "c:LambdaExpression")) d = "";
            sig = LambdaSigOfParam(cm, &p, cm->enclosingClass, SIG_Result);
        } else if (p.type && streq0(p.type->baseName, "undefined")) sig = "undefined";
        if (places && strchr(sig, '$')) { d = ""; sig = LambdaPlace(cm, places, p.type, "\x01r"); }
        if (*d || *sig) {
            fcBufChar(&b, '\x08');
            if (*d) {
                any = true;
                fcBufStr(&b, d);
                if (streq0(d, "k:int")) fcBufStr(&b, ",k:char");
                else if (streq0(d, "k:float")) fcBufStr(&b, ",k:int,k:word");
                else if (streq0(d, "k:word")) fcBufStr(&b, ",k:int");
            }
            if (*sig) fcBufFmt(&b, *sig == '\x01' ? "%s" : "\x07%s", sig);
            fcChunkUseFeature(CH_, FC_LEVEL_FullTypeOverloads);   /* (an older VM reads the text as parameters only) */
        }
    }
    if (!any && !always) { fcBufDone(CC_, &b); return NULL; }
    return fcBufDone(CC_, &b);
}
static const char* LambdaTypesText(FcComp* cm, const FcTypeRef* type) { return LambdaTypesTextOf(cm, type, false, NULL); }
/* The text of a lambda type as a type argument and as the element of an array (fcLambdaTArgText); with type parameters in it fcLambdaTArgTemplate - one whose type
 * argument is not known here: the number of its parameters. */
static const char* LambdaTArgTextOf(FcComp* cm, const FcTypeRef* type, FcRtClass* owner) {
    FcRtClass* at = cm->enclosingClass;
    FcList* places = fcListNew(CC_);
    int i, n = type->lambdaSignature->paramTypeNames ? type->lambdaSignature->paramTypeNames->count : 0;
    const char* types;
    cm->enclosingClass = owner;
    types = LambdaTypesTextOf(cm, type, true, places);
    cm->enclosingClass = at;
    if (places->count == 0) return fcLambdaTArgText(CC_, n, types);
    for (i = 0; i < places->count; i++) if (!*(const char*)places->items[i]) return fcLambdaTArgText(CC_, n, NULL);
    if (places->count > 16) return fcLambdaTArgText(CC_, n, NULL);
    fcChunkUseFeature(CH_, FC_LEVEL_ParamArrays);   /* (an older VM does not know the places) */
    return fcLambdaTArgTemplate(CC_, n, types, places);
}
static void EmitCheckLambdaSignatureIfNeeded(FcComp* cm, const FcTypeRef* type) {
    const char* text;
    if (!type || type->lambdaSignature == NULL) return;
    E_op(cm, OP_CheckLambdaSignature);
    E_u8(cm, type->lambdaSignature->paramTypeNames ? type->lambdaSignature->paramTypeNames->count : 0);
    if ((text = LambdaTypesText(cm, type)) != NULL) {
        E_op(cm, OP_CheckLambdaTypes);
        E_u16(cm, E_str(cm, text));
    }
}
/* `x is of lambda<int, T>` (TYPING phase 4): "lambda\x01<n>\x01<the text of CheckLambdaTypes>" - the test of the cast `x!lambda<int, T>` */
static const char* LambdaIsOfText(FcComp* cm, const FcTypeRef* type) {
    const char* text = LambdaTypesText(cm, type);
    fcChunkUseFeature(CH_, FC_LEVEL_CheckedElements);   /* (an older VM does not know the text: it would say false) */
    return fcFmt(CC_, "lambda\x01%d\x01%s", type->lambdaSignature->paramTypeNames ? type->lambdaSignature->paramTypeNames->count : 0, text ? text : "");
}

static void CompileBlockNewScope(FcComp* cm, FcBlockStmt* block) {
    const FcVarDeclStmt* subject = block->statements->count > 0 ? (const FcVarDeclStmt*)block->statements->items[0] : NULL;
    SkipCtx* skip = NULL;
    int i = 0;
    EmitEnterScope(cm);
    if (cm->sh->rr->resumeTypes && subject && subject->h.kind == SK_VarDeclStmt && subject->isGenerated && subject->initializer && subject->initializer->kind != EK_NewArrayExpr && !NeverThrows(cm, subject->initializer)) {
        /* (`switch (f()) { ... }`, `with (f()) { ... }`: without the value there is nothing to do) */
        fcChunkMarkLine(CC_, CH_, CurrentSourceIndex(cm), subject->h.line);
        skip = SkipBegin(cm, RP_None, 0);
        CompileExprFor(cm, subject->initializer, 0);
        SkipStop(cm, skip);
        if (MayBeUnclaimed(cm, subject->initializer)) EmitClaimToScope(cm, 0, true, false);
        fcChunkMarkDeclaredName(CC_, CH_, E_here(cm), subject->name);
        E_op(cm, OP_DeclareLocal);
        EmitReleaseTemps(cm, subject->initializer);
        i = 1;
    }
    for (; i < block->statements->count; i++) CompileStmt(cm, (FcStmt*)block->statements->items[i]);
    EmitExitScope(cm);
    if (skip && (skip->place || skip->jumps)) {   /* (the scope is left here: the variable is not in it) */
        int endAt;
        E_op(cm, OP_Jump);
        endAt = E_here(cm);
        E_u16(cm, 0);
        SkipTo(cm, skip);
        E_op(cm, OP_ExitScope);
        E_patch(cm, endAt, E_here(cm));
    }
}

static void CompileScopedBody(FcComp* cm, FcStmt* body) {
    int i;
    if (body->kind == SK_BlockStmt && ((FcBlockStmt*)body)->statements->count == 0) return;
    EmitEnterScope(cm);
    if (body->kind == SK_BlockStmt) for (i = 0; i < ((FcBlockStmt*)body)->statements->count; i++) CompileStmt(cm, (FcStmt*)((FcBlockStmt*)body)->statements->items[i]);
    else CompileStmt(cm, body);
    EmitExitScope(cm);
}

static int EmitJumpIfFalse(FcComp* cm) {
    static const FcOp pairs[6][2] = { { OP_Lt, OP_JumpIfNotLt }, { OP_LtEq, OP_JumpIfNotLtEq }, { OP_Gt, OP_JumpIfNotGt }, { OP_GtEq, OP_JumpIfNotGtEq },
        { OP_Eq, OP_JumpIfNotEq }, { OP_NotEq, OP_JumpIfNotNotEq } };
    int i, at;
    for (i = 0; i < 6; i++) {
        int fusedAt;
        if (!fcChunkEndsWithOp(CH_, pairs[i][0], 0)) continue;
        fcChunkReplaceLastOp(CH_, pairs[i][1]);
        fusedAt = E_here(cm);
        E_u16(cm, 0);
        return fusedAt;
    }
    E_op(cm, OP_JumpIfFalse);
    at = E_here(cm);
    E_u16(cm, 0);
    return at;
}

static bool TryCompileArithOnVariable(FcComp* cm, FcExpr* expr);
static void CompileReplace(FcComp* cm, FcAssignExpr* a);
static void CompileAssign(FcComp* cm, FcAssignExpr* a);

static void CompileDiscardedExpr(FcComp* cm, FcExpr* expr) {
    if (TryCompileArithOnVariable(cm, expr)) return;
    if (expr->kind == EK_AssignExpr && ((FcAssignExpr*)expr)->replace) { CompileReplace(cm, (FcAssignExpr*)expr); return; }
    if (expr->kind == EK_AssignExpr && ((FcAssignExpr*)expr)->value->kind == EK_UnaryExpr && ((FcUnaryExpr*)((FcAssignExpr*)expr)->value)->op == UOP_TryTake)
        CompileAssign(cm, (FcAssignExpr*)expr);
    else CompileExpr(cm, expr);
    if (fcChunkEndsWithOp(CH_, OP_StoreLocal, 4)) { fcChunkReplaceLastOp(CH_, OP_StoreLocalPop); return; }
    if (fcChunkEndsWithOp(CH_, OP_StoreGlobal, 2)) { fcChunkReplaceLastOp(CH_, OP_StoreGlobalPop); return; }
    E_op(cm, OP_Pop);
}
/* An expression as a statement */
static void CompileExprStmt(FcComp* cm, FcExpr* expr) {
    SkipCtx* skip = SkipBegin(cm, RP_None, 0);
    CompileDiscardedExpr(cm, expr);
    SkipStop(cm, skip); SkipTo(cm, skip);
    EmitReleaseTemps(cm, expr);
}

/* ResolvedRef.Equals (a frozen object: by value) */
static bool fcRefEquals(const FcResolvedRef* a, const FcResolvedRef* b) {
    if (a == b) return true;
    if (!a || !b || a->kind != b->kind) return false;
    switch (a->kind) {
        case RR_Local: return a->depth == b->depth && a->slot == b->slot && streq0(a->requiredUnit, b->requiredUnit) && a->byRef == b->byRef && a->width == b->width
            && a->arrayElem == b->arrayElem && a->arrayRank == b->arrayRank;
        case RR_Global: return a->slot == b->slot && streq0(a->requiredUnit, b->requiredUnit) && a->width == b->width && a->arrayElem == b->arrayElem && a->arrayRank == b->arrayRank;
        case RR_StaticMember: return streq0(a->className, b->className);
        case RR_ImplicitThisMember: return true;
        case RR_Native: case RR_Extern: return streq0(a->name, b->name);
        case RR_EnumMember: return a->value == b->value && streq0(a->enumType, b->enumType);
        default: return false;
    }
}

static bool TryCompileArithOnVariable(FcComp* cm, FcExpr* expr) {
    FcIdentifierExpr* target;
    FcConst* constant;
    bool subtract, isStep = false, checked = true;
    FcResolvedRef* reference;
    if (cm->sh->rr->checkWidths && fcDictHas(cm->sh->rr->checkWidths, expr->kind == EK_AssignExpr ? (void*)((FcAssignExpr*)expr)->value : (void*)expr)) return false;   /* (`d++` of a `var d = b`: the width of b) */
    if (expr->kind == EK_IncDecExpr && ((FcIncDecExpr*)expr)->target->kind == EK_IdentifierExpr) {
        target = (FcIdentifierExpr*)((FcIncDecExpr*)expr)->target;
        constant = fcMakeInt(CC_, 1);
        subtract = !((FcIncDecExpr*)expr)->isIncrement;
        isStep = true;
        if (((FcIncDecExpr*)expr)->cutTo == 6) return false;   /* (a char) */
        checked = !((FcIncDecExpr*)expr)->cut && !(cm->sh->rr->safeSteps && fcDictHas(cm->sh->rr->safeSteps, expr));
    } else if (expr->kind == EK_AssignExpr && ((FcAssignExpr*)expr)->target->kind == EK_IdentifierExpr && ((FcAssignExpr*)expr)->value->kind == EK_BinaryExpr) {
        FcAssignExpr* a = (FcAssignExpr*)expr;
        FcBinaryExpr* binary = (FcBinaryExpr*)a->value;
        FcResolvedRef* leftRef;
        FcResolvedRef* targetRef;
        if (!(binary->op == BOP_Add || binary->op == BOP_Sub) || binary->left->kind != EK_IdentifierExpr || binary->right->kind != EK_LiteralExpr) return false;
        if (!streq0(((FcIdentifierExpr*)binary->left)->name, ((FcIdentifierExpr*)a->target)->name)) return false;
        if (!(((FcLiteralExpr*)binary->right)->value.kind == VK_Int || ((FcLiteralExpr*)binary->right)->value.kind == VK_Float)) return false;
        if (cm->sh->rr->localGuards && fcDictHas(cm->sh->rr->localGuards, binary)) return false;
        if (cm->sh->rr->unitChecks && fcDictHas(cm->sh->rr->unitChecks, binary)) return false;
        leftRef = (FcResolvedRef*)fcDictGet(cm->sh->refs, binary->left);
        targetRef = (FcResolvedRef*)fcDictGet(cm->sh->refs, a->target);
        if (!leftRef || !targetRef || !fcRefEquals(leftRef, targetRef)) return false;
        target = (FcIdentifierExpr*)a->target;
        constant = fcConstOfValue(CC_, &((FcLiteralExpr*)binary->right)->value);
        subtract = binary->op == BOP_Sub;
        checked = binary->checked;
    } else return false;
    if (!(reference = (FcResolvedRef*)fcDictGet(cm->sh->refs, target))) return false;
    if (reference->kind == RR_Local && reference->requiredUnit == NULL && !reference->byRef && reference->width == 0) {
        E_op(cm, OP_ArithLocalConstPop);
        E_u16(cm, reference->depth);
        E_u16(cm, reference->slot);
        E_u16(cm, E_const(cm, constant));
        if (checked) fcChunkUseFeature(CH_, FC_LEVEL_Overflows);
        E_u8(cm, (subtract ? 1 : 0) | (isStep ? 2 : 0) | (checked ? 4 : 0));
        return true;
    }
    if (reference->kind == RR_Global && reference->requiredUnit == NULL && reference->width == 0) {
        E_op(cm, OP_ArithGlobalConstPop);
        E_u16(cm, reference->slot);
        E_u16(cm, E_const(cm, constant));
        if (checked) fcChunkUseFeature(CH_, FC_LEVEL_Overflows);
        E_u8(cm, (subtract ? 1 : 0) | (isStep ? 2 : 0) | (checked ? 4 : 0));
        return true;
    }
    return false;
}

/* The condition of an `if`, a loop, with what it made released behind it. When it fails and is resumed, the statement is over: `*left` ends there (SkipTo). `ends`: a
 * `false` leaves the statement as well - then the temporaries are released on the way that is there anyway; else `*made` is left with them */
static void CompileCondition(FcComp* cm, FcExpr* condition, bool ends, SkipCtx** left, SkipCtx** made) {
    bool temps = MayLeaveTemps(cm, condition);
    *left = *made = NULL;
    if (!temps) { *left = SkipBegin(cm, RP_None, 0); CompileExpr(cm, condition); return; }
    *made = SkipBegin(cm, ends && cm->sh->rr->resumeTypes ? E_const(cm, fcMakeBool(CC_, false)) : RP_None, 0);
    CompileExpr(cm, condition);
    SkipStop(cm, *made);
    if (ends) { SkipTo(cm, *made); *made = NULL; }
    EmitReleaseTemps(cm, condition);
    *left = SkipBegin(cm, RP_None, 0);
}
static void CompileIf(FcComp* cm, FcIfStmt* s) {
    int elseJumpAt, definedAt = -1, undefinedEndAt = -1, known = BitsCondition(cm, s->condition);
    SkipCtx* left;
    SkipCtx* made;
    SkipCtx* tested = NULL;
    if (known >= 0) {
        if (known) CompileScopedBody(cm, s->then); else if (s->otherwise) CompileScopedBody(cm, s->otherwise);
        return;
    }
    CompileCondition(cm, s->condition, s->otherwise == NULL, &left, &made);
    if (s->undefinedBranch) {
        /* `if (c) {} undefined {}`: [c] -> undefined: the undefined branch; otherwise the test as always (without one an undefined goes to `else`) */
        E_op(cm, OP_Dup);
        E_op(cm, OP_IsOfType);
        E_u16(cm, E_str(cm, "undefined"));
        E_op(cm, OP_JumpIfFalse);
        definedAt = E_here(cm);
        E_u16(cm, 0);
        SkipStop(cm, left);
        E_op(cm, OP_Pop);
        CompileScopedBody(cm, s->undefinedBranch);
        E_op(cm, OP_Jump);
        undefinedEndAt = E_here(cm);
        E_u16(cm, 0);
        E_patch(cm, definedAt, E_here(cm));
        tested = left;
        left = SkipBegin(cm, RP_None, 0);
    }
    elseJumpAt = EmitJumpIfFalse(cm);
    SkipStop(cm, left);
    CompileScopedBody(cm, s->then);
    if (s->otherwise) {
        int endJumpAt;
        E_op(cm, OP_Jump);
        endJumpAt = E_here(cm);
        E_u16(cm, 0);
        E_patch(cm, elseJumpAt, E_here(cm));
        CompileScopedBody(cm, s->otherwise);
        if (made && (made->place || made->jumps)) {   /* (neither branch runs) */
            int overAt;
            E_op(cm, OP_Jump);
            overAt = E_here(cm);
            E_u16(cm, 0);
            SkipTo(cm, made);
            E_op(cm, OP_ReleaseTemps);
            E_patch(cm, overAt, E_here(cm));
        }
        E_patch(cm, endJumpAt, E_here(cm));
    } else E_patch(cm, elseJumpAt, E_here(cm));
    if (undefinedEndAt >= 0) E_patch(cm, undefinedEndAt, E_here(cm));
    SkipTo(cm, tested);
    SkipTo(cm, left);
}

static void fcPatchAll(FcComp* cm, FcList* addrs, int target) { int i; for (i = 0; i < addrs->count; i++) E_patch(cm, FC_VALI(addrs->items[i]), target); }

static void CompileWhile(FcComp* cm, FcWhileStmt* s) {
    FcLoopCtx* ctx = fcLoopNew(cm, 0);
    int loopStart, endJumpAt, continueTarget, loopEnd;
    SkipCtx* left;
    SkipCtx* made;
    fcListAdd(CC_, cm->loopStack, ctx);
    loopStart = E_here(cm);
    CompileCondition(cm, s->condition, true, &left, &made);
    endJumpAt = EmitJumpIfFalse(cm);
    SkipStop(cm, left);
    CompileScopedBody(cm, s->body);
    fcChunkMarkLine(CC_, CH_, CurrentSourceIndex(cm), s->h.line);
    continueTarget = E_here(cm);
    fcPatchAll(cm, ctx->continuePatches, continueTarget);
    E_op(cm, OP_Jump);
    E_u16(cm, loopStart);
    loopEnd = E_here(cm);
    E_patch(cm, endJumpAt, loopEnd);
    fcPatchAll(cm, ctx->breakPatches, loopEnd);
    SkipTo(cm, left);
    cm->loopStack->count--;
}

static void CompileDoWhile(FcComp* cm, FcDoWhileStmt* s) {
    FcLoopCtx* ctx = fcLoopNew(cm, 0);
    int loopStart, endJumpAt, continueTarget, loopEnd;
    SkipCtx* left;
    SkipCtx* made;
    fcListAdd(CC_, cm->loopStack, ctx);
    loopStart = E_here(cm);
    CompileScopedBody(cm, s->body);
    fcChunkMarkLine(CC_, CH_, CurrentSourceIndex(cm), s->h.line);
    continueTarget = E_here(cm);
    fcPatchAll(cm, ctx->continuePatches, continueTarget);
    CompileCondition(cm, s->condition, true, &left, &made);
    endJumpAt = EmitJumpIfFalse(cm);
    SkipStop(cm, left);
    E_op(cm, OP_Jump);
    E_u16(cm, loopStart);
    loopEnd = E_here(cm);
    E_patch(cm, endJumpAt, loopEnd);
    fcPatchAll(cm, ctx->breakPatches, loopEnd);
    SkipTo(cm, left);
    cm->loopStack->count--;
}

static void CompileFor(FcComp* cm, FcForStmt* s) {
    FcLoopCtx* ctx;
    int loopStart, endJumpAt = -1, continueTarget, loopEnd;
    SkipCtx* left = NULL;
    SkipCtx* made;
    EmitEnterScope(cm);
    if (s->init) CompileStmt(cm, s->init);
    ctx = fcLoopNew(cm, 0);
    fcListAdd(CC_, cm->loopStack, ctx);
    loopStart = E_here(cm);
    if (s->condition) {
        CompileCondition(cm, s->condition, true, &left, &made);
        endJumpAt = EmitJumpIfFalse(cm);
        SkipStop(cm, left);
    }
    CompileScopedBody(cm, s->body);
    fcChunkMarkLine(CC_, CH_, CurrentSourceIndex(cm), s->h.line);
    continueTarget = E_here(cm);
    fcPatchAll(cm, ctx->continuePatches, continueTarget);
    if (s->increment) CompileExprStmt(cm, s->increment);
    E_op(cm, OP_Jump);
    E_u16(cm, loopStart);
    loopEnd = E_here(cm);
    if (endJumpAt >= 0) E_patch(cm, endJumpAt, loopEnd);
    fcPatchAll(cm, ctx->breakPatches, loopEnd);
    SkipTo(cm, left);
    cm->loopStack->count--;
    EmitExitScope(cm);
}

static void EmitCallMethodByName(FcComp* cm, const char* methodName, int argCount) {
    E_op(cm, OP_CallMethod);
    E_u16(cm, E_str(cm, methodName));
    E_u8(cm, argCount);
}

/* The check of an element of `foreach` over a List<T>/IEnumerable<T> (SPEC 5.8, "Type arguments in declarations"): a number kind as the type argument
 * says it - `int`/`float` without a unit take no unit (UnitMismatchException, as a parameter `int x` and `T w = x` in a `Box<int>`), `int : cm` converts
 * into cm, `int : any` keeps the unit; a string converts; a class, an interface, an enum or a type parameter of the place is GuardTopType with the
 * spec of a local declared with that type - except that a destroyed element passes (FC_PASS_DEAD_MARK): enumerating a container gives its dead
 * elements without an exception (SPEC 2.5), only a typed declaration of one in the body is the DestroyedException. */
static void EmitForeachGuard(FcComp* cm, FcLocalGuard* guard) {
    int kind = fcDkOfStore(guard->type, NULL);
    const char* unit;
    const char* spec;
    if (kind == 0) {   /* (a class, an interface, an enum, a type parameter: a destroyed element passes - enumerating gives it, SPEC 2.5 - the mark in front of the spec) */
        if ((spec = DeclaredTypeOf(cm, guard->type, cm->enclosingClass)) == NULL) return;
        E_op(cm, OP_GuardTopType);
        E_u16(cm, E_str(cm, fcFmt(CC_, "%s%s", FC_PASS_DEAD_MARK, spec)));
        E_u16(cm, E_str(cm, guard->what));
        return;
    }
    if (fcDkIsString(kind)) { EmitLocalGuard(cm, guard->type, guard->what, false, false, false); return; }
    unit = fcUnitDemandOf(CC_, guard->type);
    E_op(cm, OP_GuardTop);
    E_u8(cm, (((kind & 0x7F) - 1) | (unit == NULL ? (kind & DK_UnitlessBit) : 0)) & 0xFF);
    E_u16(cm, E_str(cm, guard->what));
    EmitCheckUnitIfNeeded(cm, unit);
}

/* `foreach`. Over an array or a class with `[RawList]` (rr->foreachRaw, SPEC 8.5) the loop counts an index: three values stay on the stack - the collection, the
 * number of elements and the next index. ForeachBegin decides at run time: an array, or an object that keeps the promise of the attribute, goes that way; everything
 * else (undefined, something destroyed, a subclass with an enumerator of its own) falls through to the enumerator, whose number is -1:
 *         <iterable>
 *         ForeachBegin class, items, count, loop      ; pushes the number and 0, jumps
 *         CallMethod GetEnumerator; -1; 0
 *   loop: ForeachNext enter, end                      ; the next index, or else the enumerator once more for its MoveNext
 *         CallMethod MoveNext; JumpIfFalse end
 *   enter: EnterScope
 *         ForeachItem have                            ; pushes the element, or else the enumerator once more for its GetCurrent
 *         CallMethod GetCurrent
 *   have: <the guard, the variable, the body>; ExitScope; Jump loop
 *   end:  Pop, Pop, Pop */
static void CompileForeach(FcComp* cm, FcForeachStmt* fs) {
    FcLoopCtx* ctx;
    FcForeachRaw* raw = cm->sh->rr->foreachRaw ? (FcForeachRaw*)fcDictGet(cm->sh->rr->foreachRaw, fs) : NULL;
    int loopStart, endJumpAt, endAt = -1, haveAt = -1, enterAt = -1, continueTarget, loopEnd, beginAt = -1, residents = raw ? 3 : 1, k;
    SkipCtx* begins;
    SkipCtx* next;
    begins = SkipBegin(cm, RP_None, 0);
    CompileExpr(cm, fs->iterable);
    if (raw) {
        E_op(cm, OP_ForeachBegin);
        E_u16(cm, raw->cls ? E_str(cm, raw->cls) : 0xFFFF);
        E_u16(cm, raw->cls ? E_str(cm, raw->items) : 0xFFFF);
        E_u16(cm, raw->count ? E_str(cm, raw->count) : 0xFFFF);
        beginAt = E_here(cm);
        E_u16(cm, 0);
    }
    EmitCallMethodByName(cm, "GetEnumerator", 0);
    SkipStop(cm, begins);
    if (raw) { EmitLoadConst(cm, fcMakeInt(CC_, -1)); EmitLoadConst(cm, fcMakeInt(CC_, 0)); }
    ctx = fcLoopNew(cm, residents);
    fcListAdd(CC_, cm->loopStack, ctx);
    fcListAdd(CC_, cm->residents, FC_IVAL(residents));
    loopStart = E_here(cm);
    next = SkipBegin(cm, RP_None, -residents);
    if (raw) {
        E_patch(cm, beginAt, loopStart);
        E_op(cm, OP_ForeachNext);
        enterAt = E_here(cm);
        E_u16(cm, 0);
        endAt = E_here(cm);
        E_u16(cm, 0);
    }
    else E_op(cm, OP_Dup);
    EmitCallMethodByName(cm, "MoveNext", 0);
    E_op(cm, OP_JumpIfFalse);
    endJumpAt = E_here(cm);
    E_u16(cm, 0);
    SkipStop(cm, next);
    if (raw) E_patch(cm, enterAt, E_here(cm));
    EmitEnterScope(cm);
    if (raw) {
        E_op(cm, OP_ForeachItem);
        haveAt = E_here(cm);
        E_u16(cm, 0);
    }
    else E_op(cm, OP_Dup);
    EmitCallMethodByName(cm, "GetCurrent", 0);
    if (raw) E_patch(cm, haveAt, E_here(cm));
    if (cm->sh->rr->resumeTypes) {   /* (an element whose read threw and was resumed: SPEC 7.5) */
        FcResumePlace* place = (FcResumePlace*)fcDictGet(cm->sh->rr->resumeTypes, fs);
        if (raw) NotePlace(cm, place != NULL ? place->type : NULL, false, haveAt - 1, haveAt + 2, RP_Foreach);
        NotePlace(cm, place != NULL ? place->type : NULL, false, CH_->lastOpStart, CH_->len, 1);
    }
    {   /* (the loop variable over a List<T>/IEnumerable<T>: checked like `T v = element` - the type checker's guard, keyed by the statement) */
        void* guard;
        if (cm->sh->rr->localGuards && fcDictTry(cm->sh->rr->localGuards, fs, &guard)) { int fits = FitsFrom(cm); EmitForeachGuard(cm, (FcLocalGuard*)guard); FitsEnd(cm, fits, ((FcLocalGuard*)guard)->type); }
    }
    EmitClaimToScope(cm, 0, true, false);
    fcChunkMarkDeclaredName(CC_, CH_, E_here(cm), fs->varName);
    E_op(cm, OP_DeclareLocal);
    CompileScopedBody(cm, fs->body);
    EmitExitScope(cm);
    continueTarget = E_here(cm);
    fcPatchAll(cm, ctx->continuePatches, continueTarget);
    E_op(cm, OP_Jump);
    E_u16(cm, loopStart);
    fcChunkMarkLine(CC_, CH_, CurrentSourceIndex(cm), fs->h.line);
    loopEnd = E_here(cm);
    E_patch(cm, endJumpAt, loopEnd);
    if (raw) E_patch(cm, endAt, loopEnd);
    fcPatchAll(cm, ctx->breakPatches, loopEnd);
    for (k = 0; k < residents; k++) E_op(cm, OP_Pop);
    SkipTo(cm, begins); SkipTo(cm, next);
    EmitReleaseTemps(cm, fs->iterable);
    cm->residents->count--;
    cm->loopStack->count--;
}

static void CompileArrayAlloc(FcComp* cm, FcList* ranks, int rankIndex, bool byteBuffer) {
    int sized = 0, i;
    if (byteBuffer && ranks->count == 1 && rankIndex == 0 && ranks->items[0] != NULL) {
        CompileExpr(cm, (FcExpr*)ranks->items[0]);
        E_op(cm, OP_MakeBuffer);
        return;
    }
    while (rankIndex + sized < ranks->count && ranks->items[rankIndex + sized] != NULL) sized++;
    for (i = 0; i < sized; i++) CompileExpr(cm, (FcExpr*)ranks->items[rankIndex + i]);
    if (sized == 1) { E_op(cm, OP_NewArray); return; }
    E_op(cm, OP_NewJagged);
    E_u8(cm, sized);
}

static void CompileTry(FcComp* cm, FcTryStmt* t) {
    FcCtx* c = CC_;
    bool hasFinally = t->finallyBlock != NULL;
    FcHandler* tmpl = (FcHandler*)fcAlloc(c, sizeof *tmpl);
    int templateIdx, i, k, finallyOrEndAddr;
    FcTryCtx* tryContext = (FcTryCtx*)fcAlloc(c, sizeof *tryContext);
    FcList* jumpsToFinallyOrEnd = fcListNew(c);
    tmpl->catchTypes = fcListNew(c); tmpl->catchAddrs = fcListNew(c); tmpl->finallyAddr = -1;
    templateIdx = fcChunkAddHandler(c, CH_, tmpl);
    E_op(cm, OP_RegisterHandler);
    E_u16(cm, templateIdx);
    tryContext->stmt = t; tryContext->phase = TRY_Try; tryContext->outerDepth = cm->currentScopeDepth; tryContext->loopCount = cm->loopStack->count;
    tryContext->residentsAtStart = cm->residents->count;
    tryContext->finallyJumpPatches = fcListNew(c); tryContext->stubKeys = fcListNew(c); tryContext->stubPatches = fcListNew(c);
    fcListAdd(c, cm->tryStack, tryContext);
    CompileBlockNewScope(cm, t->tryBlock);
    cm->tryStack->count--;
    E_op(cm, OP_UnregisterHandler);
    if (hasFinally) E_op(cm, OP_EnterFinallyNormal);
    E_op(cm, OP_Jump);
    fcListAdd(c, jumpsToFinallyOrEnd, FC_IVAL(E_here(cm)));
    E_u16(cm, 0);
    for (i = 0; i < t->catches->count; i++) {
        FcCatchClause* cc = (FcCatchClause*)t->catches->items[i];
        int catchAddr = E_here(cm);
        fcListAdd(c, tmpl->catchTypes, (void*)(cc->typeRef == NULL ? NULL : ResolveCatchType(cm, cc->typeRef)));
        fcListAdd(c, tmpl->catchAddrs, FC_IVAL(catchAddr));
        tryContext->phase = TRY_Catch;
        fcListAdd(c, cm->tryStack, tryContext);
        cm->currentScopeDepth++;
        for (k = 0; k < cc->body->statements->count; k++) CompileStmt(cm, (FcStmt*)cc->body->statements->items[k]);
        cm->currentScopeDepth--;
        cm->tryStack->count--;
        E_op(cm, OP_LoadLocal); E_u16(cm, 0); E_u16(cm, 0);
        E_op(cm, OP_ClearPendingResume);
        E_op(cm, OP_ExitScope);
        if (hasFinally) { E_op(cm, OP_UnregisterHandler); E_op(cm, OP_EnterFinallyNormal); }
        E_op(cm, OP_Jump);
        fcListAdd(c, jumpsToFinallyOrEnd, FC_IVAL(E_here(cm)));
        E_u16(cm, 0);
    }
    finallyOrEndAddr = E_here(cm);
    fcPatchAll(cm, jumpsToFinallyOrEnd, finallyOrEndAddr);
    if (!hasFinally) return;
    tmpl->finallyAddr = finallyOrEndAddr;
    fcPatchAll(cm, tryContext->finallyJumpPatches, finallyOrEndAddr);
    fcListAdd(c, cm->residents, FC_IVAL(2));
    {   /* (the exception that travels through the finally belongs to the scope of its block: a `return`/`throw` of the block drops it - it dies with that scope; at the normal end it goes on) */
        FcBlockStmt* fb = t->finallyBlock;
        EmitEnterScope(cm);
        E_op(cm, OP_FinallyHold); E_u8(cm, 0);
        for (i = 0; i < fb->statements->count; i++) CompileStmt(cm, (FcStmt*)fb->statements->items[i]);
        E_op(cm, OP_FinallyHold); E_u8(cm, 1);
        EmitExitScope(cm);
    }
    cm->residents->count--;
    E_op(cm, OP_EndFinally);
    if (tryContext->stubKeys->count > 0) {
        int skipStubs;
        E_op(cm, OP_Jump);
        skipStubs = E_here(cm);
        E_u16(cm, 0);
        for (i = 0; i < tryContext->stubKeys->count; i++) {
            int key = FC_VALI(tryContext->stubKeys->items[i]);
            fcPatchAll(cm, (FcList*)tryContext->stubPatches->items[i], E_here(cm));
            CompileBreakOrContinue(cm, (key >> 20) != 0, key & 0xFFFFF);
        }
        E_patch(cm, skipStubs, E_here(cm));
    }
}

/* ReadingMethods.Of */
static bool fcReadingMethodsOf(FcCtx* c, FcList* parms, FcBlockStmt* body) {
    FcList* tags;
    FcList* nodes;
    FcFreeNames locals;
    int i;
    fcAstWalkAll(c, (FcStmt*)body, &tags, &nodes);
    fcFreeInit(&locals, c, true);
    for (i = 0; i < parms->count; i++) if (!((FcLambdaParam*)parms->items[i])->byRef) fcFreeDeclare(&locals, ((FcLambdaParam*)parms->items[i])->name);
    fcFreeBody(&locals, body);
    for (i = 0; i < nodes->count; i++) {
        FcNodeTag tag = (FcNodeTag)FC_VALI(tags->items[i]);
        if (tag == FN_EXPR) {
            FcExpr* e = (FcExpr*)nodes->items[i];
            FcExpr* target = NULL;
            if (e->kind == EK_AssignExpr) target = ((FcAssignExpr*)e)->target;
            else if (e->kind == EK_IncDecExpr) target = ((FcIncDecExpr*)e)->target;
            if (target && !(target->kind == EK_IdentifierExpr && fcDictHas(locals.own, target))) return false;
            if (e->kind == EK_UnaryExpr) { FcUnaryOp op = ((FcUnaryExpr*)e)->op; if (op == UOP_Take || op == UOP_TryTake || op == UOP_TryDelete || op == UOP_AddressOf) return false; }
            if (e->kind == EK_ProbeExpr || e->kind == EK_SyncExpr || e->kind == EK_SyncGlobalsExpr || e->kind == EK_TryProcessExpr || e->kind == EK_AwaitOnExpr) return false;
        } else if (tag == FN_STMT) {
            FcStmtKind k = ((FcStmt*)nodes->items[i])->kind;
            if (k == SK_DeleteStmt || k == SK_SectionEnterStmt || k == SK_SectionExitStmt || k == SK_PostGlobalStmt || k == SK_FireStmt || k == SK_ProcessStmt || k == SK_LeaveStmt
                || k == SK_TerminateStmt || k == SK_UnsafeStmt) return false;
        }
    }
    return true;
}

static FcCompiled* fcCompile(FcCtx* c, FcList* program, FcResolveResult* rr, FcNatives* natives, bool classMeta) { return fcCompileWith(c, program, rr, natives, classMeta, -1); }
