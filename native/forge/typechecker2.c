/* native/forge/typechecker2.c - second part: statements, classes, `override`, members, expressions (included by typechecker1.c). */

static void Check(FcTC* t, FcStmt* stmt);
static void CheckScoped(FcTC* t, FcStmt* stmt);
static void CheckRegion(FcTC* t, FcStmt* stmt);
static void CheckVarDecl(FcTC* t, FcVarDeclStmt* v);
static void CheckClass(FcTC* t, FcClassDecl* decl);
static void CheckMembers(FcTC* t, FcList* members, const char* ownerName);
static void CheckParametersTyped(FcTC* t, FcList* parameters, const char* owner, int line);
static void ReportNoReturnType(FcTC* t, const char* method, int line);
static const FcST* InferLambda(FcTC* t, FcLambdaExpr* lam, const FcST* expected);
static void CheckSwitchOverEnum(FcTC* t, const char* enumName, FcList* caseValues, int line);
static const FcST* Join(FcTC* t, FcList* types, FcExpr* site);
static const FcST* JoinBranches(FcTC* t, const FcST* a, const FcST* b, FcExpr* ea, FcExpr* eb, FcExpr* site);
static bool IsLocal(FcTC* t, const char* name);
static void CheckConstructorAccess(FcTC* t, const char* className, int argc, int line);
static void CheckBaseArgs(FcTC* t, FcList* baseArgs, int line);
static const char* BaseClassName(FcTC* t);
static void CheckFrozenDecl(FcTC* t, FcClassDecl* decl);
static void CheckOverrides(FcTC* t, FcClassDecl* decl);
static void CheckImplementations(FcTC* t, FcClassDecl* decl);
static FcList* TaTypeParams(FcTC* t, const char* name);
static void CheckWhere(FcTC* t, FcList* typeParams, FcList* refs, const char* of, const void* site, int line);
/* `class Kennel : Box<Dog>`, `interface IPets<T> : IBox<T>`: the type arguments of a base against its `where` conditions */
static void CheckBaseWhere(FcTC* t, FcList* baseRefs, int line) {
    int i;
    if (baseRefs)
        for (i = 0; i < baseRefs->count; i++) {
            const FcTypeRef* b = (const FcTypeRef*)baseRefs->items[i];
            if (b->typeArgs) CheckWhere(t, TaTypeParams(t, NameOf(t, b)), b->typeArgs, PlainName(t, b->baseName), b, line);
        }
}
static FcList* SetterClaimsAmbiguous(FcCtx* c, FcBlockStmt* body);
static void CheckThrown(FcTC* t, const FcST* thrown, int line);
static const FcST* CatchVariableType(FcTC* t, FcTypeRef* typeRef, int line);
static void CheckExceptionInterfaceImplementation(FcTC* t, FcClassDecl* decl);

/* ---- flow narrowing (SPEC 5.1 "is of narrows"): where `x is of T` succeeded - the 'then' of an 'if', the body of a 'while', the rest of an `&&`,
 * the 'else' of a negated test or the code after an 'if' that leaves when the test fails - the static type of the local variable or parameter `x`
 * is T, until a statement assigns it; the variable `y` of a pattern `x is of T y` is bound there (TC042 elsewhere). Not narrowed: fields, a global
 * variable a method or a lambda assigns, the code around inside a lambda or a method. ---- */
typedef struct FcAssignScan { FcTC* t; const char* name; FcDict* into; bool found; } FcAssignScan;
static const char* fcCalleeName(FcExpr* callee) {
    if (callee->kind == EK_IdentifierExpr) return ((FcIdentifierExpr*)callee)->name;
    if (callee->kind == EK_MemberExpr) return ((FcMemberExpr*)callee)->name;
    return NULL;
}
/* Which arguments a call may pass by `ref` to a lambda (bit i): the callee is a variable, a field, any value - and some lambda or lambda type of the program
 * with as many parameters has a `ref` one (its type may be known only later: this is asked before the code is checked) */
static unsigned MayPassRefs(FcTC* t, FcCallExpr* call) {
    int argc = call->args->count, i;
    const char* name = fcCalleeName(call->callee);
    unsigned refs = argc > 16 ? 0xFFFFFFFFu : TC_->lambdaRefs[argc];
    if (refs == 0) return 0;
    for (i = 0; i <= 16 && TC_->lambdaRefs[i] == 0; i++) { }
    if (i > 16) return 0;
    if (name == NULL) return refs;
    if (call->callee->kind == EK_IdentifierExpr) {
        const FcResolvedRef* r = (const FcResolvedRef*)fcDictGet(t->refs, call->callee);
        if (r != NULL && (r->kind == RR_Local || r->kind == RR_Global)) return refs;
    }
    if (t->fieldNames == NULL) {
        t->fieldNames = fcDictNew(TC_, FC_KEY_STR);
        FC_DICT_EACH(t->classes, e) {
            FcList* members = ((FcClassDecl*)e->value)->members;
            for (i = 0; i < members->count; i++) {
                FcStmt* m = (FcStmt*)members->items[i];
                if (m->kind == SK_FieldDecl) fcSetAdd(t->fieldNames, ((FcFieldDecl*)m)->name);
                else if (m->kind == SK_PropertyDecl) fcSetAdd(t->fieldNames, ((FcPropertyDecl*)m)->name);
            }
        }
    }
    return fcDictHas(t->fieldNames, name) ? refs : 0;
}
/* the names a node assigns: `x = ...` (not the binding of a pattern), `x++`, `x` passed to a method of that name with a 'ref' parameter */
static void fcAssignedNames(FcTC* t, FcExpr* e, void (*found)(FcAssignScan*, const char*), FcAssignScan* a) {
    const char* callee;
    int i;
    if (e->kind == EK_AssignExpr && ((FcAssignExpr*)e)->target->kind == EK_IdentifierExpr && !((FcAssignExpr*)e)->pattern) found(a, ((FcIdentifierExpr*)((FcAssignExpr*)e)->target)->name);
    else if (e->kind == EK_IncDecExpr && ((FcIncDecExpr*)e)->target->kind == EK_IdentifierExpr) found(a, ((FcIdentifierExpr*)((FcIncDecExpr*)e)->target)->name);
    else if (e->kind == EK_CallExpr && t->refMethods && (callee = fcCalleeName(((FcCallExpr*)e)->callee)) != NULL && fcDictHas(t->refMethods, callee)) {
        FcList* args = ((FcCallExpr*)e)->args;
        for (i = 0; i < args->count; i++) if (((FcExpr*)args->items[i])->kind == EK_IdentifierExpr) found(a, ((FcIdentifierExpr*)args->items[i])->name);
    } else if (e->kind == EK_CallExpr) {
        FcList* args = ((FcCallExpr*)e)->args;
        unsigned refs = args->count > 0 ? MayPassRefs(t, (FcCallExpr*)e) : 0;
        for (i = 0; refs != 0 && i < args->count && i < 32; i++)
            if (((refs >> i) & 1u) && ((FcExpr*)args->items[i])->kind == EK_IdentifierExpr) found(a, ((FcIdentifierExpr*)args->items[i])->name);
    }
}
static void fcFoundName(FcAssignScan* a, const char* name) { if (a->into) fcSetAdd(a->into, name); else if (streq0(name, a->name)) a->found = true; }
static void kAssignScan(void* self, FcNodeTag tag, void* node) {
    FcAssignScan* a = (FcAssignScan*)self;
    if (tag == FN_EXPR && !a->found) fcAssignedNames(a->t, (FcExpr*)node, fcFoundName, a);
}
/* A cast to a width that a lambda gives back (`x => x!int[16]`, `x => x$byte`): the type keeps the width there, so that a type parameter taken from the result
 * (`Select<R>(R lambda<T> fn)`) is `int[16]`. Anywhere else the value of a cast is a plain int with a known range (`var v = x!int[16]` is an int). */
static const FcST* CastWidthType(FcTC* t, const FcExpr* e, const FcST* type) {
    const FcTypeCoerceExpr* tc = (const FcTypeCoerceExpr*)e;
    FcTypeRef* ref;
    const FcST* narrow;
    if (e->kind != EK_TypeCoerceExpr || tc->targetClass != NULL || tc->width <= 0 || !stIsNumber(type) || type->raw || type->bits != 0
        || (tc->targetTypeKeyword != TT_KwInt && tc->targetTypeKeyword != TT_KwFloat)) return type;
    ref = fcTcTypeRef(t, tc->targetTypeKeyword == TT_KwInt ? "int" : "float", tc->width);
    ref->isUnsigned = tc->isUnsigned;
    narrow = Declared(t, ref, 0, NULL);
    if (narrow == NULL || narrow->kind != type->kind) return type;
    if (!narrow->raw) narrow = stWithUnit(TC_, narrow, type->unit, type->unitIsDimension);
    return stWithNull(TC_, narrow, type->nul);
}
static bool StmtAssigns(FcTC* t, FcStmt* s, const char* name) { FcAssignScan a; a.t = t; a.name = name; a.into = NULL; a.found = false; fcWalkStmt(s, kAssignScan, &a); return a.found; }
static bool ExprAssigns(FcTC* t, FcExpr* e, const char* name) { FcAssignScan a; a.t = t; a.name = name; a.into = NULL; a.found = false; fcWalkExpr(e, kAssignScan, &a); return a.found; }
/* (a declaration of `name` below a node: a variable, a foreach variable, a parameter of a lambda - it would hide a loop counter) */
static void kDeclScan(void* self, FcNodeTag tag, void* node) {
    FcAssignScan* a = (FcAssignScan*)self;
    int i;
    if (a->found) return;
    if (tag == FN_STMT && ((FcStmt*)node)->kind == SK_VarDeclStmt && streq0(((FcVarDeclStmt*)node)->name, a->name)) a->found = true;
    else if (tag == FN_STMT && ((FcStmt*)node)->kind == SK_ForeachStmt && streq0(((FcForeachStmt*)node)->varName, a->name)) a->found = true;
    else if (tag == FN_EXPR && ((FcExpr*)node)->kind == EK_LambdaExpr && ((FcLambdaExpr*)node)->params)
        for (i = 0; i < ((FcLambdaExpr*)node)->params->count; i++) if (streq0(((FcLambdaParam*)((FcLambdaExpr*)node)->params->items[i])->name, a->name)) a->found = true;
}
/* TYPING 4.2 (phase 3): the counter of `for (var i = 0; i < n; i++)` is 0 or more in the body (and below a bound that is a literal) - its start is
 * proven not negative, it only counts up by `++` or by a positive literal, the condition is `i < x` or `i <= x`, and the body neither assigns it nor
 * declares the name again. NULL: no such counter. */
static FcLoopRange* LoopCounterRange(FcTC* t, FcForStmt* f) {
    FcVarDeclStmt* d;
    FcBinaryExpr* cond;
    FcAssignScan a;
    double lo, hi, c, e;
    const char* name;
    if (!f->init || f->init->kind != SK_VarDeclStmt || !f->condition || f->condition->kind != EK_BinaryExpr || !f->increment || !f->body) return NULL;
    d = (FcVarDeclStmt*)f->init;
    name = d->name;
    if (!d->initializer || (d->arrayRanks && d->arrayRanks->count > 0) || !NumberRange(t, d->initializer, &lo, &hi, 0) || lo < 0) return NULL;
    if (d->type && !streq0(d->type->baseName, "int") && !streq0(d->type->baseName, "var")) return NULL;
    if (d->type && (d->type->arrayRank != 0 || (d->type->bitWidth != FC_NULL_INT && d->type->bitWidth != 0) || d->type->isUnsigned)) return NULL;   /* (a width would wrap) */
    {   /* (`var i = b` of a byte is a byte: it wraps at 255) */
        const FcST* it = (const FcST*)fcDictGet(&t->numberTypes, d->initializer);
        if (d->initializer->kind != EK_LiteralExpr && (it == NULL || it->kind != STK_Int || it->raw || it->bits)) return NULL;
    }
    cond = (FcBinaryExpr*)f->condition;
    if ((cond->op != BOP_Lt && cond->op != BOP_LtEq) || cond->left->kind != EK_IdentifierExpr || !streq0(((FcIdentifierExpr*)cond->left)->name, name)) return NULL;
    if (f->increment->kind == EK_IncDecExpr) {
        FcIncDecExpr* inc = (FcIncDecExpr*)f->increment;
        if (!inc->isIncrement || inc->target->kind != EK_IdentifierExpr || !streq0(((FcIdentifierExpr*)inc->target)->name, name)) return NULL;
    } else if (f->increment->kind == EK_AssignExpr) {   /* (`i = i + 2`, `i += 2`) */
        FcAssignExpr* as = (FcAssignExpr*)f->increment;
        FcBinaryExpr* add = (FcBinaryExpr*)as->value;
        if (as->target->kind != EK_IdentifierExpr || !streq0(((FcIdentifierExpr*)as->target)->name, name) || as->value->kind != EK_BinaryExpr || add->op != BOP_Add
            || add->left->kind != EK_IdentifierExpr || !streq0(((FcIdentifierExpr*)add->left)->name, name) || !NumberRange(t, add->right, &c, &e, 0) || c < 1) return NULL;
    } else return NULL;
    if (StmtAssigns(t, f->body, name)) return NULL;
    a.t = t; a.name = name; a.into = NULL; a.found = false;
    fcWalkStmt(f->body, kDeclScan, &a);
    if (a.found) return NULL;
    {
        FcLoopRange* r = FC_NEW(TC_, FcLoopRange, .name = name, .lo = lo, .hi = 9223372036854775807.0);
        double max = t->programIntWidth > 0 && t->programIntWidth < 64 ? ldexp(1.0, t->programIntWidth - 1) - 1 : 9223372036854775807.0;
        bool bounded = NumberRange(t, cond->right, &c, &e, 0);
        if (cond->op == BOP_LtEq && (!bounded || e >= max)) return NULL;   /* (`i <= max` would wrap) */
        r->hi = bounded ? (cond->op == BOP_Lt ? e - 1 : e) : max;
        if (r->hi < r->lo) r->hi = r->lo;
        return r;
    }
}
/* `for (int i = 0; i < n; i++)`: the step of the counter cannot leave the int - it only runs behind `i < n` of an int n (`i <= 100`; `i--` behind `i > n`, `i >= 0`)
 * and the body does not assign i -, so it needs no check of an overflow (safeSteps, SPEC 1.1) */
static void NoteSafeStep(FcTC* t, FcForStmt* f) {
    const FcIncDecExpr* inc = (const FcIncDecExpr*)f->increment;
    const FcVarDeclStmt* d = (const FcVarDeclStmt*)f->init;
    const FcST* v;
    FcExpr* e;
    const char* name;
    double max = ldexp(1.0, t->programIntWidth > 0 ? t->programIntWidth - 1 : 15) - 1, lo, hi;
    if (f->increment == NULL || f->increment->kind != EK_IncDecExpr || inc->target->kind != EK_IdentifierExpr || inc->cut || f->init == NULL || f->init->kind != SK_VarDeclStmt || f->condition == NULL) return;
    name = ((FcIdentifierExpr*)inc->target)->name;
    if (!streq0(d->name, name) || (v = Lookup(t, name)) == NULL || v->kind != STK_Int || v->raw || v->bits || v->wide || v->unitIsDimension) return;
    for (e = f->condition; e->kind == EK_BinaryExpr && ((FcBinaryExpr*)e)->op == BOP_And; e = ((FcBinaryExpr*)e)->left) { }
    if (e->kind == EK_BinaryExpr) {
        const FcBinaryExpr* b = (const FcBinaryExpr*)e;
        const FcST* n = (const FcST*)fcDictGet(&t->numberTypes, b->right);
        bool open = b->op == (inc->isIncrement ? BOP_Lt : BOP_Gt);
        if (!open && b->op != (inc->isIncrement ? BOP_LtEq : BOP_GtEq)) return;
        if (b->left->kind != EK_IdentifierExpr || !streq0(((FcIdentifierExpr*)b->left)->name, name)) return;
        if (!(NumberRange(t, b->right, &lo, &hi, 0) && lo > -max && hi < max && (n == NULL || n->unit == NULL || fcUIsUnitless(n->unit)))) {
            if (!open || n == NULL || n->kind != STK_Int || n->wide || (n->bits && n->bits > (t->programIntWidth > 0 ? t->programIntWidth : 16))) return;
            if (n->unit != v->unit && (n->unit == NULL || v->unit == NULL || !fcUEquals(n->unit, v->unit))) return;
        }
        if (ExprAssigns(t, f->condition, name) || StmtAssigns(t, f->body, name)) return;
        fcSetAdd(t->rr->safeSteps, f->increment);
    }
}
/* `for (int i = 0; i < a.length; i++)` where a length is wider than `int`: `i` ends before the array does */
#define TC_LoopCounterCode "TC072"
static void kLengthScan(void* self, FcNodeTag tag, void* node) {
    FcAssignScan* a = (FcAssignScan*)self;
    const FcMemberExpr* m = (const FcMemberExpr*)node;
    const FcST* type;
    if (a->found || tag != FN_EXPR || m->h.kind != EK_MemberExpr || (!streq0(m->name, "length") && !streq0(m->name, "Length") && !streq0(m->name, "Count"))) return;
    type = (const FcST*)fcDictGet(&a->t->numberTypes, node);
    if (type != NULL && type->kind == STK_Int && type->wide == a->t->c->arrayWide) a->found = true;
}
static void CheckLoopCounter(FcTC* t, FcForStmt* f) {
    const FcVarDeclStmt* d = (const FcVarDeclStmt*)f->init;
    const FcST *v, *n;
    FcExpr* e;
    if (!TC_->arrayWide || f->init == NULL || f->init->kind != SK_VarDeclStmt || f->condition == NULL) return;
    v = Lookup(t, d->name);
    if (v->kind != STK_Int || v->raw || v->bits || v->wide) return;
    for (e = f->condition; e->kind == EK_BinaryExpr && ((FcBinaryExpr*)e)->op == BOP_And; e = ((FcBinaryExpr*)e)->left) { }
    if (e->kind == EK_BinaryExpr) {
        const FcBinaryExpr* b = (const FcBinaryExpr*)e;
        FcAssignScan a;
        if ((b->op != BOP_Lt && b->op != BOP_LtEq && b->op != BOP_NotEq) || b->left->kind != EK_IdentifierExpr || !streq0(((FcIdentifierExpr*)b->left)->name, d->name)) return;
        n = (const FcST*)fcDictGet(&t->numberTypes, b->right);
        if (n == NULL || n->kind != STK_Int || n->wide <= t->programIntWidth) return;
        a.t = t; a.name = d->name; a.into = NULL; a.found = false;
        fcWalkExpr(b->right, kLengthScan, &a);
        if (a.found)
            Report(t, TC_LoopCounterCode, TF(t, "'%s' is an 'int' of %d bits and ends at %.0f, a length is an 'int[%d]' in this program - write 'int[%d] %s'", d->name, t->programIntWidth,
                ldexp(1.0, t->programIntWidth - 1) - 1, TC_->arrayWide, TC_->arrayWide, d->name), f->h.line);
    }
}
/* (the names assigned in the bodies of methods and lambdas - a global variable one of them assigns is never narrowed; a lambda assigns its own copy of
 * a local -, the methods with a 'ref' parameter) */
static void kRefScan(void* self, FcNodeTag tag, void* node) {
    FcTC* t = (FcTC*)self;
    int i;
    if (tag == FN_STMT && ((FcStmt*)node)->kind == SK_MethodDecl) {
        FcMethodDecl* m = (FcMethodDecl*)node;
        for (i = 0; i < m->params->count; i++) if (((FcLambdaParam*)m->params->items[i])->byRef) fcSetAdd(t->refMethods, m->name);
    }
}
/* (what another thread may assign at any time: the global variables in the body of a `fire`, in `catch threads` and `catch terminate`; a `with` variable, and
 * a `taking` one that `sync` writes back; and what a `ref` parameter stands for) */
static void FlowBodyScan(FcTC* t, FcNodeTag tag, void* node) {
    FcAssignScan a;
    int i, k;
    a.t = t; a.name = NULL; a.found = false;
    if (tag == FN_EXPR && ((FcExpr*)node)->kind == EK_LambdaExpr && ((FcLambdaExpr*)node)->params != NULL) {
        FcList* params = ((FcLambdaExpr*)node)->params;
        for (i = 0; i < params->count; i++) if (((FcLambdaParam*)params->items[i])->byRef) fcSetAdd(t->flowBlocked, ((FcLambdaParam*)params->items[i])->name);
    }
    if (tag != FN_STMT) return;
    if (((FcStmt*)node)->kind == SK_MethodDecl) {
        FcList* params = ((FcMethodDecl*)node)->params;
        for (i = 0; i < params->count; i++) if (((FcLambdaParam*)params->items[i])->byRef) fcSetAdd(t->flowBlocked, ((FcLambdaParam*)params->items[i])->name);
    }
    a.into = t->flowGlobals;
    if (((FcStmt*)node)->kind == SK_CatchThreadsDecl) fcWalkStmt((FcStmt*)((FcCatchThreadsDecl*)node)->body, kAssignScan, &a);
    if (((FcStmt*)node)->kind == SK_CatchTerminateDecl) fcWalkStmt((FcStmt*)((FcCatchTerminateDecl*)node)->body, kAssignScan, &a);
    if (((FcStmt*)node)->kind == SK_FireStmt) {
        FcFireStmt* f = (FcFireStmt*)node;
        fcWalkStmt((FcStmt*)f->body, kAssignScan, &a);
        for (k = 0; k < 2; k++) {
            FcList* list = k ? f->with : f->takingCaptures;
            for (i = 0; i < list->count; i++) {
                const char* name = k ? ((FcFireWith*)list->items[i])->varName : ((FcFireTakingCapture*)list->items[i])->varName;
                FcExpr* source = k ? ((FcFireWith*)list->items[i])->source : ((FcFireTakingCapture*)list->items[i])->source;
                if (!StmtAssigns(t, (FcStmt*)f->body, name)) continue;
                fcSetAdd(t->flowBlocked, name);
                if (source != NULL && source->kind == EK_IdentifierExpr) fcSetAdd(t->flowBlocked, ((FcIdentifierExpr*)source)->name);
            }
        }
    }
}
static void kBodyScan(void* self, FcNodeTag tag, void* node) {
    FcTC* t = (FcTC*)self;
    FcAssignScan a;
    FcBlockStmt* body = NULL;
    a.t = t; a.name = NULL; a.found = false;
    if (tag == FN_EXPR && ((FcExpr*)node)->kind == EK_LambdaExpr) {
        body = ((FcLambdaExpr*)node)->body;
    } else if (tag == FN_STMT) {
        FcStmt* s = (FcStmt*)node;
        if (s->kind == SK_MethodDecl) body = ((FcMethodDecl*)s)->body;
        else if (s->kind == SK_ConstructorDecl) body = ((FcConstructorDecl*)s)->body;
        else if (s->kind == SK_DestructorDecl) body = ((FcDestructorDecl*)s)->body;
    }
    if (body) { a.into = t->bodyAssigned; fcWalkStmt((FcStmt*)body, kAssignScan, &a); }
    FlowBodyScan(t, tag, node);
    if (tag == FN_EXPR && ((FcExpr*)node)->kind == EK_UnaryExpr && ((FcUnaryExpr*)node)->op == UOP_AddressOf && ((FcUnaryExpr*)node)->operand->kind == EK_IdentifierExpr)
        fcSetAdd(t->addressed, ((FcIdentifierExpr*)((FcUnaryExpr*)node)->operand)->name);
}
static void NarrowSets(FcTC* t) {
    int i;
    if (t->bodyAssigned) return;
    t->bodyAssigned = fcDictNew(TC_, FC_KEY_STR);
    t->refMethods = fcDictNew(TC_, FC_KEY_STR);
    t->addressed = fcDictNew(TC_, FC_KEY_STR);
    t->flowBlocked = fcDictNew(TC_, FC_KEY_STR);
    t->flowGlobals = fcDictNew(TC_, FC_KEY_STR);
    if (!t->program) return;
    for (i = 0; i < t->program->count; i++) fcWalkStmt((FcStmt*)t->program->items[i], kRefScan, t);
    /* (the preludes do not see the program's global variables) */
    for (i = 0; i < t->program->count; i++) if (((FcStmt*)t->program->items[i])->source >= t->firstUserSource) fcWalkStmt((FcStmt*)t->program->items[i], kBodyScan, t);
}
static FcDict* FindScope(FcTC* t, const char* name) {
    int i;
    for (i = t->scopes->count - 1; i >= 0; i--) if (fcDictHas((FcDict*)t->scopes->items[i], name)) return (FcDict*)t->scopes->items[i];
    return NULL;
}
/* the narrowing of `name` in force here (NULL: none) */
static FcTcNarrow* NarrowOf(FcTC* t, const char* name) {
    FcDict* scope;
    int k;
    if (!t->narrows || t->narrows->count == 0 || (scope = FindScope(t, name)) == NULL) return NULL;
    for (k = t->narrows->count - 1; k >= 0; k--) {
        FcTcNarrow* n = (FcTcNarrow*)t->narrows->items[k];
        if (!n->off && !n->flow && !n->undef && n->scope == scope && streq0(n->name, name)) return n;
    }
    return NULL;
}
/* ---- the unit of an inferred type comes from the value (SPEC 5.8, DECISIONS Nachtrag 25.12.2026 (5)): a `var` number and an `any` take a value of any unit,
 * the type of the variable says none. After `v = 3` the value in it has no unit, after `v = 5cm` it is in cm: kept from the assignment on - as a narrowing is,
 * and ended as one: by a statement that assigns the name somewhere inside, a loop, a call that takes it by `ref`. The declared type does not change. ---- */
/* the number the variable `name` holds here, with its unit (a word or a char: one without a unit), for an `any` also of which kind; NULL: not known */
static const FcST* FlowOf(FcTC* t, const char* name) {
    FcDict* scope;
    int k;
    if (!t->narrows || t->narrows->count == 0 || (scope = FindScope(t, name)) == NULL) return NULL;
    for (k = t->narrows->count - 1; k >= 0; k--) {
        FcTcNarrow* n = (FcTcNarrow*)t->narrows->items[k];
        if (n->flow && !n->off && n->scope == scope && streq0(n->name, name)) return n->type;
    }
    return NULL;
}
/* a variable whose type says no unit for the number in it: a `var`, an `any`, the variable of a pattern `is of int i` */
static bool FlowOpen(const FcST* declared) {
    return declared != NULL && ((stIsDynamic(declared) && declared->typeParam == NULL) || (stIsNumber(declared) && !declared->raw && declared->unit == NULL && !declared->anyUnit));
}
/* what is kept of a value given to such a variable; NULL: its unit is not known */
static const FcST* FlowValue(FcTC* t, const FcST* declared, const FcST* value) {
    FcST* r;
    const FcU* unit;
    /* (`List<int> lambda<any> m = x => l`: the lambda in it returns what the type says - the call has nothing to check, CallLambda) */
    if (declared != NULL && value != NULL && declared->kind == STK_Lambda && declared->lambdaShape && value->kind == STK_Lambda && value->resultProven) return value;
    if (!FlowOpen(declared) || value == NULL) return NULL;
    if (stIsNumber(value) && !value->raw) { unit = value->unit; if (unit == NULL && !value->anyUnit) return NULL; }
    else if (stIsNumber(value) || value->kind == STK_Word || value->kind == STK_Char) unit = FC_UNITLESS;
    else return NULL;
    r = stCopy(TC_, stIsNumber(declared) ? declared : value);
    r->unit = unit; r->unitIsDimension = stIsNumber(value) && value->unitIsDimension; r->anyUnit = stIsNumber(value) && value->anyUnit; r->pin = NULL; r->nul = NUL_Unknown;
    return r;
}
static FcTcNarrow* fcNarrowNew(FcTC* t, const char* name, FcDict* scope, const FcST* type);
static void FlowEnd(FcTC* t, const char* name, FcDict* scope) {
    int k;
    if (t->narrows)
        for (k = 0; k < t->narrows->count; k++) {
            FcTcNarrow* n = (FcTcNarrow*)t->narrows->items[k];
            if (n->flow && n->scope == scope && streq0(n->name, name)) n->off = true;
        }
}
static bool FlowKept(FcTC* t, const char* name, FcDict* scope) {
    int k;
    NarrowSets(t);
    if (fcDictHas(t->addressed, name) || fcDictHas(t->flowBlocked, name)) return false;
    if (scope == t->scopes->items[0] && (fcDictHas(t->bodyAssigned, name) || fcDictHas(t->flowGlobals, name))) return false;
    if (t->flowCatches) for (k = 0; k < t->flowCatches->count; k++) if (fcDictHas((FcDict*)t->flowCatches->items[k], name)) return false;
    return true;
}
/* `value` was given to the variable `name` */
static void FlowAssigned(FcTC* t, const char* name, const FcST* value) {
    FcDict* scope = FindScope(t, name);
    const FcST* type;
    FcTcNarrow* n;
    if (scope == NULL) return;
    FlowEnd(t, name, scope);
    if ((type = FlowValue(t, (const FcST*)fcDictGet(scope, name), value)) == NULL || !FlowKept(t, name, scope)) return;
    n = fcNarrowNew(t, name, scope, type);
    n->flow = true;
    if (!t->narrows) t->narrows = fcListNew(TC_);
    fcListAdd(TC_, t->narrows, n);
}
/* ---- a variable that certainly holds `undefined` (TC073: `trust` of it always fails): declared without a value or given `undefined`, or tested with
 * `x == undefined` - until any assignment to it, for the whole of a loop that has one. Kept in `narrows` as the units are, and not where something else may
 * assign it (FlowKept). ---- */
#define TC_TrustUndefinedCode "TC073"
static bool IsUndefinedLiteral(const FcExpr* e);
static bool KnownUndefined(FcTC* t, const FcExpr* e) {
    const char* name;
    FcDict* scope;
    int k;
    if (IsUndefinedLiteral(e)) return true;
    if (e->kind != EK_IdentifierExpr || !t->narrows || (scope = FindScope(t, name = ((const FcIdentifierExpr*)e)->name)) == NULL) return false;
    for (k = t->narrows->count - 1; k >= 0; k--) {
        FcTcNarrow* n = (FcTcNarrow*)t->narrows->items[k];
        if (n->undef && !n->off && n->scope == scope && streq0(n->name, name)) return true;
    }
    return false;
}
static FcTcNarrow* UndefinedNarrow(FcTC* t, const char* name) {
    FcDict* scope = FindScope(t, name);
    FcTcNarrow* n;
    if (scope == NULL || !FlowKept(t, name, scope) || Lookup(t, name)->nul == NUL_Defined) return NULL;
    n = fcNarrowNew(t, name, scope, ST_UNDEFINED);
    n->undef = true;
    return n;
}
/* after a statement: `T x`, `T x = undefined`, `x = undefined` (value: NULL for none) */
static void NoteUndefined(FcTC* t, const char* name, bool certain) {
    FcTcNarrow* n = certain ? UndefinedNarrow(t, name) : NULL;
    if (n == NULL) return;
    if (!t->narrows) t->narrows = fcListNew(TC_);
    fcListAdd(TC_, t->narrows, n);
}
/* does the statement assign `name` so that its unit may be another one after it (`v++` keeps it)? */
static void kFlowScan(void* self, FcNodeTag tag, void* node) {
    if (tag == FN_EXPR && ((FcExpr*)node)->kind == EK_IncDecExpr) return;
    kAssignScan(self, tag, node);
}
static bool FlowEnds(FcTC* t, FcStmt* s, FcExpr* e, const char* name) {
    FcAssignScan a;
    if (s != NULL && s->kind == SK_ExprStmt && ((FcExprStmt*)s)->expression->kind == EK_AssignExpr) {   /* (`v = v * 2`: the value is computed with the one before - FlowAssigned) */
        FcAssignExpr* as = (FcAssignExpr*)((FcExprStmt*)s)->expression;
        if (as->target->kind == EK_IdentifierExpr && !as->pattern && streq0(((FcIdentifierExpr*)as->target)->name, name)) { s = NULL; e = as->value; }
    }
    a.t = t; a.name = name; a.into = NULL; a.found = false;
    if (s != NULL) fcWalkStmt(s, kFlowScan, &a); else fcWalkExpr(e, kFlowScan, &a);
    return a.found;
}
/* the type of an operand of a cast: that of the number an `any` variable holds, where it is known */
static const FcST* FlowOperand(FcTC* t, FcExpr* e, const FcST* type) {
    const FcST* known = e->kind == EK_IdentifierExpr && stIsDynamic(type) && type->typeParam == NULL ? FlowOf(t, ((FcIdentifierExpr*)e)->name) : NULL;
    if (type->kind == STK_Lambda && type->resultProven && e->kind != EK_LambdaExpr) { FcST* r = stCopy(TC_, type); r->resultProven = false; return r; }
    return known != NULL ? stWithNull(TC_, known, type->nul) : type;
}
/* Lookup for reading a name: its narrowed type, TC042 for the variable of a pattern where it is not bound */
static const FcST* LookupRead(FcTC* t, const char* name, int line) {
    FcTcNarrow* n = NarrowOf(t, name);
    if (n == NULL || !n->unbound) {
        const FcST* type = n == NULL ? Lookup(t, name) : n->type;
        const FcST* known = stIsNumber(type) && FlowOpen(type) ? FlowOf(t, name) : NULL;
        return known == NULL ? type : known->anyUnit ? stWithAnyUnit(TC_, type) : stWithUnit(TC_, type, known->unit, known->unitIsDimension);
    }
    {
        ReportError(t, TC_PatternVarCode, TF(t, "'%s' is the variable of a pattern ('... is of %s %s'): it is bound only where the test succeeded - inside the 'if' or the 'while', or after an 'if' that leaves when a negated test fails",
            name, S_(t, Lookup(t, name)), name), line);
        return Lookup(t, name);
    }
}
static const FcST* NarrowedType(FcTC* t, const FcST* current, FcTypeRef* typeRef) {
    const FcST* target = Declared(t, typeRef, 0, NULL);
    if (target == NULL) return NULL;
    switch (target->kind) {
        /* (`is of List<int>`, `is of int[8][]`, `is of Dog[]`: the run time tests the type arguments and the element type as the cast does - TYPING 5.1) */
        case STK_Class: if (target->cls == NULL) return NULL; break;
        case STK_Array: if (!(stIsDynamic(current) || current->kind == STK_Object)) return NULL; break;
        case STK_Enum: case STK_Bool: case STK_Char: case STK_String: case STK_Word: break;
        case STK_Int: case STK_Float: if (!target->raw) target = stWithUnit(TC_, target, NULL, false); break;
        default: return NULL;
    }
    if (stIsDynamic(current)) { /* any, a type parameter, unknown: narrowed */ }
    else if (current->kind == STK_Object && (target->kind == STK_Class || target->kind == STK_Array)) { }
    else if (current->kind == STK_Class && target->kind == STK_Class && target->args != NULL && current->args == NULL && streq0(current->cls, target->cls)) { /* List -> List<int> */ }
    else if (current->kind == STK_Class && target->kind == STK_Class && current->args == NULL && !streq0(current->cls, target->cls)
             && IsProgramClassOrInterface(t, current->cls) && IsProgramClassOrInterface(t, target->cls) && DerivesFrom(t, target->cls, current->cls)) { }
    else return NULL;
    return stWithNull(TC_, target, NUL_Inferred);
}
static FcTcNarrow* fcNarrowNew(FcTC* t, const char* name, FcDict* scope, const FcST* type) {
    FcTcNarrow* n = (FcTcNarrow*)fcAlloc(TC_, sizeof *n);
    n->name = name; n->scope = scope; n->type = type;
    return n;
}
/* ---- the check for undefined (DECISIONS 23.12.2026: "if (n != undefined)" counts): where it says that a local variable or a parameter is not undefined,
 * the variable is defined - until something that is not certainly defined is assigned to it. ---- */
static bool IsUndefinedLiteral(const FcExpr* e) { return e->kind == EK_LiteralExpr && ((const FcLiteralExpr*)e)->value.kind == VK_Undefined; }
static FcTcNarrow* CheckedNarrow(FcTC* t, const char* name) {
    FcDict* scope = FindScope(t, name);
    FcTcNarrow* now;
    FcTcNarrow* n;
    const FcST* type;
    if (scope == NULL) return NULL;
    NarrowSets(t);
    if (fcDictHas(t->addressed, name) || (scope == t->scopes->items[0] && fcDictHas(t->bodyAssigned, name))) return NULL;
    now = NarrowOf(t, name);
    if (now && (now->unbound || now->checked)) { if (now->unbound) return NULL; type = now->type; }
    else type = now ? now->type : Lookup(t, name);
    if (type == NULL || type->nul == NUL_Defined || !(stIsValueKind(type) || HoldsUndefinedAsObject(type))) return NULL;
    type = stWithNull(TC_, type, NUL_Inferred);
    if (type->pin) { FcST* own = stCopy(TC_, type); own->pin = NULL; type = own; }
    n = fcNarrowNew(t, name, scope, type);
    n->checked = now == NULL || now->checked;   /* (on top of an `is of`: any assignment ends both) */
    return n;
}
/* Does the value stay defined when it is assigned to `name`, seen without its types: a literal, `name` itself, `trust x`, arithmetic of those, `x ?? 0` */
static bool SureOfItself(const FcExpr* e, const char* name) {
    switch (e->kind) {
        case EK_LiteralExpr: return ((const FcLiteralExpr*)e)->value.kind != VK_Undefined;
        case EK_IdentifierExpr: return streq0(((const FcIdentifierExpr*)e)->name, name);
        case EK_InterpolatedStringExpr: case EK_NewExpr: return true;
        case EK_UnaryExpr: {
            const FcUnaryExpr* u = (const FcUnaryExpr*)e;
            return u->op == UOP_Trust || ((u->op == UOP_Negate || u->op == UOP_LogicalNot || u->op == UOP_BitNot) && SureOfItself(u->operand, name));
        }
        case EK_BinaryExpr: {
            const FcBinaryExpr* b = (const FcBinaryExpr*)e;
            return SureOfItself(b->right, name) && (b->op == BOP_Coalesce || SureOfItself(b->left, name));
        }
        default: return false;
    }
}
/* what ends a check before the whole of a statement: a loop that assigns the name something it is not sure of (its start comes after that), the name
 * given to a `ref` parameter; loops: only inside one */
typedef struct FcCheckedScan { FcTC* t; const char* name; int loops; bool found; } FcCheckedScan;
static void fcCheckedFound(FcAssignScan* a, const char* name) { if (streq0(name, a->name)) a->found = true; }
static void kCheckedScan(void* self, FcNodeTag tag, void* node) {
    FcCheckedScan* s = (FcCheckedScan*)self;
    FcExpr* e = (FcExpr*)node;
    if (s->found || tag != FN_EXPR) return;
    if (e->kind == EK_AssignExpr || e->kind == EK_IncDecExpr) {
        FcAssignExpr* a = (FcAssignExpr*)e;
        if (s->loops && e->kind == EK_AssignExpr && a->target->kind == EK_IdentifierExpr && streq0(((FcIdentifierExpr*)a->target)->name, s->name)
            && (a->pattern || !SureOfItself(a->value, s->name))) s->found = true;
        return;
    }
    { FcAssignScan a; a.t = s->t; a.name = s->name; a.into = NULL; a.found = false; fcAssignedNames(s->t, e, fcCheckedFound, &a); if (a.found) s->found = true; }
}
static bool StmtEndsCheck(FcTC* t, FcStmt* stmt, const char* name) {
    FcCheckedScan s;
    s.t = t; s.name = name; s.found = false;
    s.loops = stmt->kind == SK_WhileStmt || stmt->kind == SK_DoWhileStmt || stmt->kind == SK_ForStmt || stmt->kind == SK_ForeachStmt;
    fcWalkStmt(stmt, kCheckedScan, &s);
    return s.found;
}
/* an assignment to a local: a value that is not certainly defined ends the checks of it, one that is makes a variable that "may be undefined" defined */
static void CheckedAssign(FcTC* t, FcAssignExpr* a, const FcST* value) {
    const char* name = ((FcIdentifierExpr*)a->target)->name;
    FcDict* scope = FindScope(t, name);
    FcVarPin* on;
    FcTcNarrow* n;
    int k;
    if (scope == NULL) return;
    if (CertainlyDefined(value, a->value, &on)) {
        if (!t->sureAssigns) t->sureAssigns = fcDictNew(TC_, FC_KEY_PTR);
        fcSetAdd(t->sureAssigns, a);
        if (NarrowOf(t, name) == NULL && Lookup(t, name)->nul == NUL_MayBeUndefined && (n = CheckedNarrow(t, name)) != NULL) {
            if (!t->narrows) t->narrows = fcListNew(TC_);
            fcListAdd(TC_, t->narrows, n);
        }
        return;
    }
    if (t->sureAssigns) fcDictRemove(t->sureAssigns, a);
    if (t->narrows)
        for (k = 0; k < t->narrows->count; k++) {
            n = (FcTcNarrow*)t->narrows->items[k];
            if (n->checked && n->scope == scope && streq0(n->name, name)) n->off = true;
        }
}
/* `if (n == undefined) n = 0;`, `if (n == undefined) { ...; n = 0 }`: n is defined after it (facts: what holds where the condition is false) */
static void KeepReplaced(FcTC* t, FcStmt* then, FcList* facts, FcList* out) {
    int k;
    while (then->kind == SK_BlockStmt) {
        FcList* l = ((FcBlockStmt*)then)->statements;
        if (l->count == 0) return;
        then = (FcStmt*)l->items[l->count - 1];
    }
    if (then->kind != SK_ExprStmt || ((FcExprStmt*)then)->expression->kind != EK_AssignExpr || !t->sureAssigns) return;
    {
        FcAssignExpr* a = (FcAssignExpr*)((FcExprStmt*)then)->expression;
        if (a->target->kind != EK_IdentifierExpr || !fcDictHas(t->sureAssigns, a)) return;
        for (k = 0; k < facts->count; k++) {
            FcTcNarrow* n = (FcTcNarrow*)facts->items[k];
            if (n->checked && !n->off && streq0(n->name, ((FcIdentifierExpr*)a->target)->name) && FindScope(t, n->name) == n->scope) fcListAdd(TC_, out, n);
        }
    }
}
/* the narrowings a lambda takes along: the checks of locals - it has a copy of each from here on - it does not assign itself */
static FcList* LambdaNarrows(FcTC* t, FcLambdaExpr* lam) {
    FcList* kept = NULL;
    int k;
    if (!t->narrows || !lam->body) return NULL;
    for (k = 0; k < t->narrows->count; k++) {
        FcTcNarrow* n = (FcTcNarrow*)t->narrows->items[k];
        FcTcNarrow* own;
        if (n->off || (!n->checked && !n->flow) || n->scope == t->scopes->items[0] || StmtAssigns(t, (FcStmt*)lam->body, n->name)) continue;
        own = fcNarrowNew(t, n->name, n->scope, n->type);
        own->checked = n->checked; own->flow = n->flow;
        if (!kept) kept = fcListNew(TC_);
        fcListAdd(TC_, kept, own);
    }
    return kept;
}
/* the narrowings a condition gives where it is `whenTrue` (out: FcTcNarrow*) */
/* (`u is of int i`: i is the value of u, with its unit) */
static void PatternFlow(FcTC* t, FcIsOfExpr* iof, FcDict* scope, FcList* out) {
    const FcST* value = iof->operand->kind == EK_IdentifierExpr ? FlowOf(t, ((FcIdentifierExpr*)iof->operand)->name) : NULL;
    const FcST* type;
    FcTcNarrow* n;
    if (value == NULL) value = (const FcST*)fcDictGet(&t->numberTypes, iof->operand);
    if ((type = FlowValue(t, (const FcST*)fcDictGet(scope, iof->bindName), value)) == NULL || !stIsNumber(type) || !FlowKept(t, iof->bindName, scope)) return;
    n = fcNarrowNew(t, iof->bindName, scope, type);
    n->flow = true;
    fcListAdd(TC_, out, n);
}
static void CondFacts(FcTC* t, FcExpr* e, bool whenTrue, FcList* out) {
    switch (e->kind) {
        case EK_IsOfExpr: {
            FcIsOfExpr* iof = (FcIsOfExpr*)e;
            FcDict* scope;
            if (!whenTrue) return;
            NarrowSets(t);
            if (iof->operand->kind == EK_IdentifierExpr) {
                const char* name = ((FcIdentifierExpr*)iof->operand)->name;
                if ((scope = FindScope(t, name)) != NULL && !(scope == t->scopes->items[0] && fcDictHas(t->bodyAssigned, name))) {
                    FcTcNarrow* now = NarrowOf(t, name);
                    const FcST* type = NarrowedType(t, now && !now->unbound ? now->type : Lookup(t, name), iof->typeRef);
                    if (type) fcListAdd(TC_, out, fcNarrowNew(t, name, scope, type));
                }
            }
            if (iof->bindName && (scope = FindScope(t, iof->bindName)) != NULL) {
                FcTcNarrow* n = fcNarrowNew(t, iof->bindName, scope, stWithNull(TC_, Lookup(t, iof->bindName), NUL_Inferred));
                n->pattern = true;
                fcListAdd(TC_, out, n);
                PatternFlow(t, iof, scope, out);
            }
            return;
        }
        case EK_UnaryExpr: if (((FcUnaryExpr*)e)->op == UOP_LogicalNot) CondFacts(t, ((FcUnaryExpr*)e)->operand, !whenTrue, out); return;
        case EK_BinaryExpr: {
            FcBinaryExpr* b = (FcBinaryExpr*)e;
            int from = out->count, k;
            if (!b->caseTest && ((b->op == BOP_NotEq && whenTrue) || (b->op == BOP_Eq && !whenTrue))) {
                FcExpr* asked = IsUndefinedLiteral(b->right) ? b->left : IsUndefinedLiteral(b->left) ? b->right : NULL;
                FcTcNarrow* n = asked && asked->kind == EK_IdentifierExpr ? CheckedNarrow(t, ((FcIdentifierExpr*)asked)->name) : NULL;
                if (n) fcListAdd(TC_, out, n);
                return;
            }
            if (!b->caseTest && ((b->op == BOP_Eq && whenTrue) || (b->op == BOP_NotEq && !whenTrue))) {
                FcExpr* asked = IsUndefinedLiteral(b->right) ? b->left : IsUndefinedLiteral(b->left) ? b->right : NULL;
                FcTcNarrow* n = asked && asked->kind == EK_IdentifierExpr ? UndefinedNarrow(t, ((FcIdentifierExpr*)asked)->name) : NULL;
                if (n) fcListAdd(TC_, out, n);
                return;
            }
            if (!((b->op == BOP_And && whenTrue) || (b->op == BOP_Or && !whenTrue))) return;
            CondFacts(t, b->left, whenTrue, out);
            for (k = from; k < out->count; k++) {   /* (the right side assigns the name again: what the left proved is gone) */
                FcTcNarrow* n = (FcTcNarrow*)out->items[k];
                if (!n->pattern && ExprAssigns(t, b->right, n->name)) n->off = true;
            }
            CondFacts(t, b->right, whenTrue, out);
            return;
        }
        default: return;
    }
}
static int PushFacts(FcTC* t, FcList* facts) {
    int base;
    int i;
    if (!t->narrows) t->narrows = fcListNew(TC_);
    base = t->narrows->count;
    for (i = 0; i < facts->count; i++) fcListAdd(TC_, t->narrows, facts->items[i]);
    return base;
}
static void PopFacts(FcTC* t, int base) { if (t->narrows && t->narrows->count > base) t->narrows->count = base; }
static int NarrowMark(FcTC* t) { return t->narrows ? t->narrows->count : 0; }
/* a statement (or an expression) that assigns a narrowed name ends its narrowing - before it, for the whole of a loop */
static void KillStmt(FcTC* t, FcStmt* s) {
    int k;
    if (!t->narrows) return;
    for (k = 0; k < t->narrows->count; k++) {
        FcTcNarrow* n = (FcTcNarrow*)t->narrows->items[k];
        if (n->flow) { if (!n->off && FlowEnds(t, s, NULL, n->name)) n->off = true; }
        else if (!n->off && !n->unbound && !n->pattern && (n->checked ? StmtEndsCheck(t, s, n->name) : StmtAssigns(t, s, n->name))) n->off = true;
    }
}
static void KillExpr(FcTC* t, FcExpr* e) {
    int k;
    if (!t->narrows) return;
    for (k = 0; k < t->narrows->count; k++) {
        FcTcNarrow* n = (FcTcNarrow*)t->narrows->items[k];
        if (n->flow) { if (!n->off && FlowEnds(t, NULL, e, n->name)) n->off = true; }
        else if (!n->off && !n->unbound && !n->pattern && ExprAssigns(t, e, n->name)) n->off = true;
    }
}
/* a code without the narrowings around it (the body of a method or a lambda, a class): they may run at any other time */
static FcList* NarrowsAside(FcTC* t) { FcList* saved = t->narrows; t->narrows = NULL; return saved; }
static void NarrowsBack(FcTC* t, FcList* saved) { t->narrows = saved; }
/* the variable of a pattern (`x is of T y`) is not bound where it is declared */
static void DeclarePatternVar(FcTC* t, const char* name) {
    FcTcNarrow* n = fcNarrowNew(t, name, (FcDict*)t->scopes->items[t->scopes->count - 1], NULL);
    n->unbound = true;
    if (!t->narrows) t->narrows = fcListNew(TC_);
    fcListAdd(TC_, t->narrows, n);
}
/* an assignment of its own makes the variable of a pattern an ordinary one */
static void AssignedPatternVar(FcTC* t, const char* name) {
    FcTcNarrow* n = NarrowOf(t, name);
    if (n && n->unbound) n->off = true;
}

/* The loop variable of `foreach` over a `List<T>`, an `IEnumerable<T>` or another class whose elements have a type T that is not `any` behaves like
 * `T v = element` (SPEC 5.8, DECISIONS 19.12.2026 "Option (a)"): every element is checked as a value of unknown type going into a local declared T -
 * the same guard (LocalGuards, keyed by the statement), the same exception and message ("Variable 'v' is an int, not String."), `undefined` passes
 * as it does into `int v`; an assignment to the variable in the body is checked the same way (DeclareLocalType). Arrays and strings keep their own
 * rule (their elements are typed by the array), and so do elements whose type is an array or a lambda (no declaration of a local checks those). */
static FcTypeRef* ContextParamType(FcTC* t, const FcST* type);
static void NoteResumePlace(FcTC* t, void* at, FcExpr* expr, const FcST* type);   /* (expr: NULL for the element of a `foreach`) */
static void GuardForeachVariable(FcTC* t, FcForeachStmt* fe, const FcST* iterable, const FcST* element) {
    FcTypeRef* type;
    if (iterable->kind != STK_Class || element == NULL) return;
    if (element->kind == STK_Array || element->kind == STK_Lambda || element->kind == STK_Undefined || element->kind == STK_Object) return;
    if (element->kind == STK_Dynamic && element->typeParam == NULL) return;
    if ((type = ContextParamType(t, element)) == NULL || type->arrayRank != 0 || type->lambdaSignature != NULL) return;
    /* (`undefined` passes exactly when T can hold it, as into `T v`: a type argument is never `defined` - `int` takes undefined, and RemoveAt and
     * Add(undefined) leave it in a list; a `defined int GetCurrent()` of an enumerator of its own gives a T that does not, which is checked) */
    type->nonNull = element->nul == NUL_Defined && element->kind != STK_Dynamic && element->kind != STK_String;
    fcPutGuard(t, (FcExpr*)fe, type, TF(t, "Variable '%s'", fe->varName));
    if (element->kind == STK_String && element->nul == NUL_Defined && !type->nonNull) { type = (FcTypeRef*)fcNodeDup(TC_, type, sizeof *type); type->nonNull = true; }   /* (`x = a` in the loop over a List<defined string>) */
    DeclareLocalType(t, fe->varName, type, -1);
}

/* ---- `[RawList "count"]`: `foreach` reads the array of a collection itself (SPEC 8.5, DECISIONS Nachtrag 25.12.2026 (3)) ---- */
#define TC_RawListTwiceCode "TC064"
#define TC_RawListElementCode "TC065"
#define TC_RawListCountCode "TC066"
static FcAttributeDecl* fcRawListOf(const FcStmt* member) {
    FcList* attributes = member->kind == SK_FieldDecl ? ((const FcFieldDecl*)member)->attributes : NULL;
    int i;
    if (attributes) for (i = 0; i < attributes->count; i++) if (streq0(((FcAttributeDecl*)attributes->items[i])->name, "RawList")) return (FcAttributeDecl*)attributes->items[i];
    return NULL;
}
static const char* fcRawListCount(const FcAttributeDecl* raw) { return raw->args->count == 1 ? ((FcLiteralExpr*)raw->args->items[0])->value.s : NULL; }
/* The array `foreach` over a value of this static type reads: of the nearest class with `[RawList]` - unless a class before it has a `GetEnumerator` or an
 * `operator[]` of its own (what the object really is, the run time asks once more). Arrays: always. */
static void NoteForeachRaw(FcTC* t, FcForeachStmt* fe, const FcST* iterable) {
    FcForeachRaw found;
    FcForeachRaw* raw;
    memset(&found, 0, sizeof found);
    if (iterable->kind == STK_Class) {
        FcList* chain = iterable->cls != NULL && !fcDictHas(&t->interfaces, iterable->cls) ? Chain(t, iterable) : NULL;
        int i, k;
        for (i = 0; chain && i < chain->count && !found.cls; i++) {
            FcClassDecl* decl = (FcClassDecl*)((FcChainEntry*)chain->items[i])->decl;
            for (k = 0; k < decl->members->count && !found.cls; k++) {
                FcStmt* m = (FcStmt*)decl->members->items[k];
                FcAttributeDecl* a = fcRawListOf(m);
                if (a) { found.cls = decl->name; found.items = ((FcFieldDecl*)m)->name; found.count = fcRawListCount(a); }
            }
            if (found.cls) break;
            for (k = 0; k < decl->members->count; k++) {
                FcMethodDecl* m = (FcMethodDecl*)decl->members->items[k];
                if (m->h.kind == SK_MethodDecl && !m->isStatic && ((streq0(m->name, "GetEnumerator") && m->params->count == 0) || (streq0(m->name, "GetIndex") && m->params->count == 1))) return;
            }
        }
        if (!found.cls) return;
    }
    else if (iterable->kind != STK_Array) return;
    raw = (FcForeachRaw*)fcAlloc(TC_, sizeof *raw);
    *raw = found;
    fcDictPut(t->rr->foreachRaw, fe, raw);
}
static const char* RawListType(FcTC* t, const FcST* type) {   /* (a type parameter of the class by its name, not as what it could be) */
    int k = type->typeParam && type->typeParam[0] == '$' ? atoi(type->typeParam + 1) : -1;
    if (k < 0 || !t->cls->typeParams || k >= t->cls->typeParams->count) return ArgS_(t, type);
    return TF(t, type->da ? "defined %s" : "%s", ((FcTypeParam*)t->cls->typeParams->items[k])->name);
}
/* What the types say of the attribute: one array per class, whose elements are those of the `IEnumerable<T>` of the class, and a count that is a `defined int` */
static void CheckRawList(FcTC* t, FcClassDecl* decl) {
    const FcFieldDecl* first = NULL;
    int i, k;
    for (i = 0; i < decl->members->count; i++) {
        FcFieldDecl* field = (FcFieldDecl*)decl->members->items[i];
        FcAttributeDecl* raw = fcRawListOf((FcStmt*)field);
        const char* count;
        const FcST* own;
        const FcST* base;
        const FcST* wanted;
        if (!raw) continue;
        if (first) {
            ReportError(t, TC_RawListTwiceCode, TF(t, "[RawList] stands before '%s' and '%s' of '%s' - a class has one array 'foreach' reads", first->name, field->name, PlainName(t, decl->name)), raw->line);
            continue;
        }
        first = field;
        base = AsBase(t, ThisClass(t), "IEnumerable");
        if (!base) {
            ReportError(t, TC_RawListElementCode, TF(t, "[RawList] before '%s': '%s' is no IEnumerable<T> - 'foreach' reads the array in place of the enumerator, which 'any', linq and interfaces still need",
                field->name, PlainName(t, decl->name)), raw->line);
            continue;
        }
        /* (the element as a type argument: a `defined int data[]` gives the elements of an IEnumerable<int>, an `int data[]` not those of an IEnumerable<defined int>) */
        own = TypeArgOf(t, field->type, NULL);
        wanted = base->args && base->args->count == 1 ? (const FcST*)base->args->items[0] : NULL;
        if (wanted && own->da && !wanted->da) { FcST* n = stCopy(TC_, own); n->da = false; own = n; }
        if (wanted == NULL ? !(own->kind == STK_Dynamic && own->typeParam == NULL)
            : own->typeParam != NULL || wanted->typeParam != NULL ? !(own->typeParam && wanted->typeParam && streq0(own->typeParam, wanted->typeParam) && own->da == wanted->da)
            : !SameTypeArg(t, own, wanted, 0, NULL))
            ReportError(t, TC_RawListElementCode, TF(t, "[RawList] before '%s': its elements are '%s', those of the IEnumerable of '%s' are '%s' - both have to be the same type", field->name, RawListType(t, own),
                PlainName(t, decl->name), wanted ? RawListType(t, wanted) : "any"), raw->line);
        if ((count = fcRawListCount(raw)) != NULL) {
            const FcFieldDecl* number = NULL;
            for (k = 0; k < decl->members->count; k++) {
                const FcFieldDecl* m = (const FcFieldDecl*)decl->members->items[k];
                if (m->h.kind == SK_FieldDecl && streq0(m->name, count)) number = m;
            }
            if (!number)
                ReportError(t, TC_RawListCountCode, TF(t, "[RawList \"%s\"] before '%s': '%s' has no field '%s' - the number of elements is a field 'defined int' of the same class",
                    count, field->name, PlainName(t, decl->name), count), raw->line);
            else {
                const FcST* type = Declared(t, number->type, number->arrayRanks ? number->arrayRanks->count : 0, NULL);
                if (number->isStatic || type == NULL || type->kind != STK_Int || type->nul != NUL_Defined || (type->unit != NULL && type->unit != FC_UNITLESS) || stArgWidth(TC_, type) != stArgWidth(TC_, ST_INT))
                    ReportError(t, TC_RawListCountCode, TF(t, "[RawList \"%s\"] before '%s': '%s' is no 'defined int' of the object - the number of elements is a whole number without a unit that is never undefined",
                        count, field->name, count), raw->line);
            }
        }
    }
}

/* ---- `[RawAdd]`: the run time appends an element without an owner itself (SPEC 8.5, DECISIONS Nachtrag 25.12.2026 (7)) ---- */
#define TC_RawAddListCode "TC067"
#define TC_RawAddTypeCode "TC068"
static FcAttributeDecl* fcRawAddOf(const FcMethodDecl* m) {
    int i;
    if (m->attributes) for (i = 0; i < m->attributes->count; i++) if (streq0(((FcAttributeDecl*)m->attributes->items[i])->name, "RawAdd")) return (FcAttributeDecl*)m->attributes->items[i];
    return NULL;
}
/* The array field with `[RawList "count"]` of the class itself, NULL: none (one of a base class does not count) */
static FcFieldDecl* fcRawAddField(const FcClassDecl* decl) {
    int i;
    for (i = 0; i < decl->members->count; i++) {
        FcAttributeDecl* raw = fcRawListOf((const FcStmt*)decl->members->items[i]);
        if (raw) return fcRawListCount(raw) ? (FcFieldDecl*)decl->members->items[i] : NULL;
    }
    return NULL;
}
/* The method with the attribute that `m` is: itself, or - for a specialization `Add<int>` - its general method */
static const FcMethodDecl* fcRawAddMethod(const FcClassDecl* decl, const FcMethodDecl* m) {
    const char* lt = m->specialization ? strchr(m->name, '<') : NULL;
    int i;
    if (!lt) return fcRawAddOf(m) ? m : NULL;
    for (i = 0; i < decl->members->count; i++) {
        const FcMethodDecl* g = (const FcMethodDecl*)decl->members->items[i];
        if (g->h.kind == SK_MethodDecl && !g->specialization && !g->isStatic && g->params->count == m->params->count && strlen(g->name) == (size_t)(lt - m->name)
            && strncmp(g->name, m->name, (size_t)(lt - m->name)) == 0) return fcRawAddOf(g) ? g : NULL;
    }
    return NULL;
}
static void CheckRawAdd(FcTC* t, FcClassDecl* decl) {
    int i;
    for (i = 0; i < decl->members->count; i++) {
        const FcMethodDecl* m = (const FcMethodDecl*)decl->members->items[i];
        FcAttributeDecl* add = m->h.kind == SK_MethodDecl ? fcRawAddOf(m) : NULL;
        FcFieldDecl* field;
        FcLambdaParam* param;
        const FcST* own;
        const FcST* given;
        bool same;
        if (!add) continue;
        if (!(field = fcRawAddField(decl))) {
            ReportError(t, TC_RawAddListCode, TF(t, "[RawAdd] before '%s': '%s' has no array with [RawList \"count\"] - the run time stores the element there and counts the number up (the field of a base class does not count)",
                m->name, PlainName(t, decl->name)), add->line);
            continue;
        }
        if (m->returnType == NULL || fcTrIsInferred(m->returnType) || !streq0(m->returnType->baseName, "undefined") || m->returnType->arrayRank > 0)
            ReportError(t, TC_RawAddTypeCode, TF(t, "[RawAdd] before '%s': the method returns something - an element the run time appends itself gives 'undefined' ('public undefined %s(...)')", m->name, m->name), add->line);
        param = (FcLambdaParam*)m->params->items[0];
        own = TypeArgOf(t, field->type, NULL);
        given = param->arrayRanks->count > 0 ? NULL : TypeArgOf(t, param->type, NULL);
        same = given != NULL && (param->type == NULL || !param->type->mayUndef || (field->type && field->type->mayUndef))
            && (own->typeParam != NULL || given->typeParam != NULL ? own->typeParam && given->typeParam && streq0(own->typeParam, given->typeParam) && own->da == given->da : SameTypeArg(t, own, given, 0, NULL));
        if (!same)
            ReportError(t, TC_RawAddTypeCode, TF(t, "[RawAdd] before '%s': the parameter '%s' is '%s', the elements of '%s' are '%s' - both have to be the same type", m->name, param->name,
                given ? RawListType(t, given) : ArgS_(t, Declared(t, param->type, param->arrayRanks->count, NULL)), field->name, RawListType(t, own)), add->line);
    }
}

/* ---- declaration-site variance (TYPING 3.2): `interface I<out T>` - T only where a value comes out, `interface I<in T>` - only where one goes in ---- */
#define TC_VarianceCode "TC052"
#define TC_NoOwnerCode "TC060"
/* the variance of the k-th type parameter of the interface `name` (0 none, 1 out, 2 in); 0 for a class */
static int InterfaceVariance(FcTC* t, const char* name, int k) {
    FcInterfaceDecl* id = (FcInterfaceDecl*)fcDictGet(&t->interfaces, name);
    if (id == NULL || id->typeParams == NULL || k >= id->typeParams->count) return 0;
    return ((FcTypeParam*)id->typeParams->items[k])->variance;
}
/* polarity: 1 a value comes out, -1 one goes in, 0 both (invariant) */
static void CheckVariancePos(FcTC* t, FcInterfaceDecl* id, const char* name, int polarity, const char* where, int line) {
    int k, v;
    for (k = 0; k < id->typeParams->count; k++) {
        FcTypeParam* tp = (FcTypeParam*)id->typeParams->items[k];
        if (!streq0(tp->name, name) || (v = tp->variance) == 0) continue;
        if ((v == 1 && polarity == 1) || (v == 2 && polarity == -1)) return;
        ReportError(t, TC_VarianceCode, TF(t, "'%s %s' of interface '%s' stands %s: %s", v == 1 ? "out" : "in", name, id->name, where,
            v == 1 ? (polarity == 0 ? "an 'out' type parameter only gives values out - not where one is also written (declare it without 'out')"
                                    : "an 'out' type parameter only gives values out (a return value, a read-only property) - not where one goes in (declare it 'in' or without a variance)")
                   : (polarity == 0 ? "an 'in' type parameter only takes values in - not where one is also read (declare it without 'in')"
                                    : "an 'in' type parameter only takes values in (a parameter) - not where one comes out (declare it 'out' or without a variance)")), line);
        return;
    }
}
static void CheckVarianceRef(FcTC* t, FcInterfaceDecl* id, const FcTypeRef* tr, int polarity, const char* where, int line) {
    int k;
    if (tr == NULL) return;
    /* (an array is invariant, a class too: its type argument is read and written - TYPING 3.1, 3.4) */
    if (tr->arrayRank > 0 || tr->pointerDepth > 0) polarity = 0;
    if (tr->lambdaSignature) {
        /* (a lambda type is `<in P..., out R>`: its parameters turn the position around - TYPING 3.3) */
        const FcLambdaSignature* sig = tr->lambdaSignature;
        if (sig->paramTypes) for (k = 0; k < sig->paramTypes->count; k++) {
            const FcTypeRef* pt = (const FcTypeRef*)sig->paramTypes->items[k];
            CheckVarianceRef(t, id, pt, pt && pt->byRef ? 0 : -polarity, where, line);   /* (`ref`: read and written - invariant) */
        }
        if (sig->returnType) CheckVarianceRef(t, id, sig->returnType, polarity, where, line);
        else if (sig->returnTypeName) CheckVariancePos(t, id, sig->returnTypeName, polarity, where, line);
        return;
    }
    if (tr->typeArgs && tr->typeArgs->count > 0) {
        for (k = 0; k < tr->typeArgs->count; k++) {
            int v = InterfaceVariance(t, tr->baseName, k);
            CheckVarianceRef(t, id, (const FcTypeRef*)tr->typeArgs->items[k], v == 1 ? polarity : v == 2 ? -polarity : 0, where, line);
        }
        return;
    }
    if (tr->baseName) CheckVariancePos(t, id, tr->baseName, polarity, where, line);
}
static void CheckInterfaceVariance(FcTC* t, FcInterfaceDecl* id) {
    int k, j;
    bool any = false;
    if (id->typeParams == NULL) return;
    for (k = 0; k < id->typeParams->count; k++) if (((FcTypeParam*)id->typeParams->items[k])->variance) any = true;
    if (!any) return;
    for (k = 0; k < id->methods->count; k++) {
        FcInterfaceMethodSig* sig = (FcInterfaceMethodSig*)id->methods->items[k];
        CheckVarianceRef(t, id, sig->returnType, 1, TF(t, "in the return type of '%s'", sig->name), sig->line);
        for (j = 0; sig->params && j < sig->params->count; j++) {
            FcLambdaParam* prm = (FcLambdaParam*)sig->params->items[j];
            CheckVarianceRef(t, id, prm->type, prm->byRef || (prm->arrayRanks && prm->arrayRanks->count > 0) ? 0 : -1,
                TF(t, "in parameter '%s' of '%s'", prm->name, sig->name), sig->line);
        }
    }
    for (k = 0; id->properties && k < id->properties->count; k++) {
        FcInterfacePropertySig* ps = (FcInterfacePropertySig*)id->properties->items[k];
        CheckVarianceRef(t, id, ps->type, ps->hasGet && ps->hasSet ? 0 : ps->hasGet ? 1 : -1, TF(t, "in the type of property '%s'", ps->name), ps->line);
    }
    /* (a base interface gives out what it gives: `interface IList<out T> : IEnumerable<T>`) */
    for (k = 0; id->baseRefs && k < id->baseRefs->count; k++) {
        FcTypeRef* br = (FcTypeRef*)id->baseRefs->items[k];
        for (j = 0; br->typeArgs && j < br->typeArgs->count; j++) {
            int v = InterfaceVariance(t, br->baseName, j);
            CheckVarianceRef(t, id, (const FcTypeRef*)br->typeArgs->items[j], v == 1 ? 1 : v == 2 ? -1 : 0, TF(t, "in base interface '%s'", br->baseName), id->h.line);
        }
    }
}

/* the type a copy of `source` gets (`fire taking v`): that of the variable, not the unit its value has now */
static const FcST* VariableType(FcTC* t, FcExpr* source) {
    const FcST* type = Infer(t, source);
    return stIsNumber(type) && source->kind == EK_IdentifierExpr && FlowOf(t, ((FcIdentifierExpr*)source)->name) != NULL ? stWithUnit(TC_, type, NULL, false) : type;
}
static void Check(FcTC* t, FcStmt* stmt) {
    int i, k;
    switch (stmt->kind) {
        case SK_BlockStmt: {
            FcBlockStmt* block = (FcBlockStmt*)stmt;
            int mark = NarrowMark(t);
            Push(t);
            for (i = 0; i < block->statements->count; i++) {
                KillStmt(t, (FcStmt*)block->statements->items[i]);
                Check(t, (FcStmt*)block->statements->items[i]);
            }
            Pop(t);
            PopFacts(t, mark);
            break;
        }
        case SK_ExprStmt:
        {
            const FcAssignExpr* outer = t->flowAssign;
            const char* undefinedAfter;
            FcExpr* e = ((FcExprStmt*)stmt)->expression;
            MarkUnusedCalls(t, e);
            AnyUnitTaken(t, e, true);   /* (nothing takes the value) */
            {
                const FcAssignExpr* a = (const FcAssignExpr*)e;
                undefinedAfter = e->kind == EK_AssignExpr && a->target->kind == EK_IdentifierExpr && !a->pattern && KnownUndefined(t, a->value) ? ((FcIdentifierExpr*)a->target)->name : NULL;
            }
            t->flowAssign = e->kind == EK_AssignExpr && ((FcAssignExpr*)e)->target->kind == EK_IdentifierExpr && !((FcAssignExpr*)e)->pattern ? (FcAssignExpr*)e : NULL;
            Infer(t, e);
            t->flowAssign = outer;
            if (undefinedAfter) NoteUndefined(t, undefinedAfter, true);
            fcDictRemove(t->rr->discardedResults, ((FcExprStmt*)stmt)->expression);   /* (a statement: the result is not used) */
            break;
        }
        case SK_VarDeclStmt: {
            FcVarDeclStmt* v = (FcVarDeclStmt*)stmt;
            bool certain = !v->isPattern && !v->isGenerated && v->arrayRanks->count == 0 && (v->initializer == NULL || KnownUndefined(t, v->initializer));
            CheckVarDecl(t, v);
            NoteUndefined(t, v->name, certain);
            break;
        }
        case SK_IfStmt: {
            FcIfStmt* s = (FcIfStmt*)stmt;
            FcList* whenTrue = fcListNew(TC_);
            FcList* whenFalse = fcListNew(TC_);
            bool thenLeaves, elseLeaves;
            int mark;
            const FcST* condType = CheckCondition(t, s->condition);
            CondFacts(t, s->condition, true, whenTrue);
            CondFacts(t, s->condition, false, whenFalse);
            mark = PushFacts(t, whenTrue);
            CheckRegion(t, s->then);
            PopFacts(t, mark);
            if (s->otherwise) { mark = PushFacts(t, whenFalse); CheckRegion(t, s->otherwise); PopFacts(t, mark); }
            if (s->undefinedBranch) {
                /* (the condition undefined: nothing of it is known there) */
                if (condType->kind == STK_Bool && condType->nul == NUL_Defined)
                    Report(t, TC_UndefinedBranchCode, "The 'undefined' branch never runs: the condition is a 'defined bool', it is never undefined", s->undefinedBranch->line);
                CheckRegion(t, s->undefinedBranch);
            }
            /* (after an 'if' that leaves, what its test says the other way holds for the rest of the block; an undefined branch that goes on lets nothing hold) */
            thenLeaves = StmtLeaves(s->then) && (s->undefinedBranch == NULL || StmtLeaves(s->undefinedBranch));
            elseLeaves = s->otherwise != NULL && StmtLeaves(s->otherwise) && (s->undefinedBranch == NULL || StmtLeaves(s->undefinedBranch));
            if (thenLeaves && !elseLeaves) PushFacts(t, whenFalse);
            else if (elseLeaves && !thenLeaves) PushFacts(t, whenTrue);
            else if (s->otherwise == NULL && s->undefinedBranch == NULL) {
                FcList* kept = fcListNew(TC_);
                KeepReplaced(t, s->then, whenFalse, kept);
                PushFacts(t, kept);
            }
            break;
        }
        case SK_WhileStmt: {
            FcList* whenTrue = fcListNew(TC_);
            int mark;
            KillExpr(t, ((FcWhileStmt*)stmt)->condition);
            CheckCondition(t, ((FcWhileStmt*)stmt)->condition);
            CondFacts(t, ((FcWhileStmt*)stmt)->condition, true, whenTrue);
            mark = PushFacts(t, whenTrue);
            CheckRegion(t, ((FcWhileStmt*)stmt)->body);
            PopFacts(t, mark);
            break;
        }
        case SK_DoWhileStmt: CheckScoped(t, ((FcDoWhileStmt*)stmt)->body); CheckCondition(t, ((FcDoWhileStmt*)stmt)->condition); break;
        case SK_ForStmt: {
            FcForStmt* f = (FcForStmt*)stmt;
            FcLoopRange* counter;
            int outerMark = NarrowMark(t);
            Push(t);
            if (f->init) Check(t, f->init);
            /* (the start of the counter: only where neither the loop nor what it runs gives it another value) */
            if (f->condition) KillExpr(t, f->condition);
            if (f->increment) KillExpr(t, f->increment);
            if (t->narrows) for (i = 0; i < t->narrows->count; i++) { FcTcNarrow* n = (FcTcNarrow*)t->narrows->items[i]; if (!n->off && ((n->flow && FlowEnds(t, f->body, NULL, n->name)) || (n->undef && StmtAssigns(t, f->body, n->name)))) n->off = true; }
            if (f->condition) CheckCondition(t, f->condition);
            if (f->increment) Infer(t, f->increment);
            counter = LoopCounterRange(t, f);
            NoteSafeStep(t, f);
            CheckLoopCounter(t, f);
            if (counter) { if (!t->loopRanges) t->loopRanges = fcListNew(TC_); fcListAdd(TC_, t->loopRanges, counter); }
            {
                FcList* whenTrue = fcListNew(TC_);
                int mark;
                if (f->condition) CondFacts(t, f->condition, true, whenTrue);
                mark = PushFacts(t, whenTrue);
                CheckRegion(t, f->body);
                PopFacts(t, mark);
            }
            if (counter) t->loopRanges->count--;
            Pop(t);
            PopFacts(t, outerMark);
            break;
        }
        case SK_ForeachStmt: {
            FcForeachStmt* fe = (FcForeachStmt*)stmt;
            const FcST* iterable = Infer(t, fe->iterable);
            const FcST* element = iterable->kind == STK_Array ? ElementRead(t, iterable) : CollectionRead(t, iterable, ElementOf(t, iterable));
            Push(t);
            Declare(t, fe->varName, element);
            GuardForeachVariable(t, fe, iterable, element);
            if (element) NoteResumePlace(t, fe, NULL, element);
            NoteForeachRaw(t, fe, iterable);
            CheckScoped(t, fe->body);
            Pop(t);
            break;
        }
        case SK_ReturnStmt: {
            FcReturnStmt* r = (FcReturnStmt*)stmt;
            if (r->value) {
                const FcST* type;
                /* (`return f()` where the method gives nothing itself - `undefined M() { return this.N() }`, `x => f(x)` given to an `undefined lambda`,
                 * a lambda whose result no target names: nothing uses the value) */
                if (t->returnType == NULL || t->returnType->kind == STK_Undefined) MarkUnusedCalls(t, r->value);
                type = InferExpected(t, r->value, t->returnType);
                NoteReturn(t, r->value, type);
                if (t->collectedReturns) fcListAdd(TC_, t->collectedReturns, (void*)(t->returnType == NULL ? CastWidthType(t, r->value, type) : type));
                /* (DECISIONS Nachtrag 22.12.2026 (3), typing point 4: "einen wert sollte man nicht returnen können, wenn die methode undefined ist" -
                 * also where the value is a call that gives nothing; the `return` an expression lambda is written as is no return statement) */
                if (((t->returnType && t->returnType->kind == STK_Undefined) || (t->returnInLambda && t->lambdaUndefined)) && stmt != t->exprReturn) {
                    ReportError(t, TC_ReturnCode, TF(t, "'return' with a value in a %s: it gives no value - write the expression as a statement of its own and 'return' without a value",
                        t->returnInLambda ? "lambda that goes into an 'undefined lambda<...>'" : "method declared 'undefined'"), r->h.line);
                } else
                if (t->returnType) {
                    t->lambdaResult = t->returnInLambda ? t->returnType : NULL;
                    CheckAssignable(t, type, t->returnType, r->h.line, "the return value", TC_ReturnCode, r->value);
                    /* (`word F() { return 7 }`: the literal that fits is given back as the word it is declared as, like in `word x = 7`) */
                    if (t->returnType != NULL && t->returnType->kind == STK_Word && type != NULL && type->kind == STK_Int) fcDictPut(t->rr->wordLiterals, r->value, (void*)1);
                    else if (t->returnInLambda) fcDictRemove(t->rr->wordLiterals, r->value);   /* (looked at once more, for another type) */
                    t->lambdaResult = NULL;
                    NoteLambdaStore(t, r->value, type, t->returnType);
                    NoteDynamicWidthStore(t, t->returnType, 0, type, r->value);   /* (lax: a value of type any returned as a width is checked - the return converts nothing) */
                    if (t->returnTypeRef) GuardValue(t, r->value, type, t->returnType, t->returnTypeRef, t->returnWhat);
                    else if (t->returnInLambda && t->treeTypes == NULL && type->kind == STK_Class && t->returnType->kind == STK_Class && fcTypeArgsUnproven(t, type, t->returnType)) {   /* (`List<int> lambda<any> f = x => ListOf(x!int)`) */
                        FcTypeRef* ref = ContextParamType(t, t->returnType);
                        if (ref != NULL) fcPutGuard(t, r->value, ref, "The result of the lambda");
                    }
                }
            } else { NoteReturn(t, NULL, NULL); if (t->collectedReturns) fcListAdd(TC_, t->collectedReturns, (void*)ST_UNDEFINED); }
            break;
        }
        case SK_ThrowStmt: CheckThrown(t, Infer(t, ((FcThrowStmt*)stmt)->value), stmt->line); break;
        case SK_TryStmt: {
            FcTryStmt* ts = (FcTryStmt*)stmt;
            FcAssignScan assigned;
            assigned.t = t; assigned.name = NULL; assigned.into = fcDictNew(TC_, FC_KEY_STR); assigned.found = false;
            for (i = 0; i < ts->catches->count; i++) fcWalkStmt((FcStmt*)((FcCatchClause*)ts->catches->items[i])->body, kAssignScan, &assigned);
            if (!t->flowCatches) t->flowCatches = fcListNew(TC_);
            fcListAdd(TC_, t->flowCatches, assigned.into);
            Check(t, (FcStmt*)ts->tryBlock);
            t->flowCatches->count--;
            for (i = 0; i < ts->catches->count; i++) {
                FcCatchClause* cc = (FcCatchClause*)ts->catches->items[i];
                Push(t);
                /* (an untyped `catch (e)` is an Exception: only an Exception can be thrown, SPEC 7.2 - its members are checked as for `catch (Exception e)`) */
                Declare(t, cc->varName, CatchVariableType(t, cc->typeRef, cc->line > 0 ? cc->line : stmt->line));
                Check(t, (FcStmt*)cc->body);
                Pop(t);
            }
            if (ts->finallyBlock) Check(t, (FcStmt*)ts->finallyBlock);
            break;
        }
        case SK_UnsafeStmt: Check(t, (FcStmt*)((FcUnsafeStmt*)stmt)->body); break;
        case SK_FireStmt: {
            FcFireStmt* f = (FcFireStmt*)stmt;
            FcList* captured = fcListNew(TC_);
            FcDict* implicitCopies = NULL;
            FcList* withTypes = fcListNew(TC_);
            FcDict* outerCopies;
            int fireMark = NarrowMark(t);
            if (f->until) for (i = 0; i < f->until->count; i++) Infer(t, (FcExpr*)f->until->items[i]);
            for (i = 0; i < f->takingCaptures->count; i++) fcListAdd(TC_, captured, (void*)VariableType(t, ((FcFireTakingCapture*)f->takingCaptures->items[i])->source));
            for (i = 0; i < f->takingCaptures->count; i++) {
                FcFireTakingCapture* tc = (FcFireTakingCapture*)f->takingCaptures->items[i];
                if (!tc->isImplicit) continue;
                if (!implicitCopies) implicitCopies = fcDictNew(TC_, FC_KEY_STR);
                fcSetAdd(implicitCopies, tc->varName);
                Report(t, TC_ImplicitCaptureCode, TF(t, "The thread uses the local '%s' of the code around it: it gets a copy of it - a change does not reach the variable outside. Write 'taking %s' where it is used (a copy) or 'handover %s' (moved to the thread).",
                    tc->varName, tc->varName, tc->varName), f->h.line);
            }
            for (i = 0; i < f->with->count; i++) fcListAdd(TC_, withTypes, (void*)VariableType(t, ((FcFireWith*)f->with->items[i])->source));
            Push(t);
            for (i = 0; i < f->takingCaptures->count; i++) Declare(t, ((FcFireTakingCapture*)f->takingCaptures->items[i])->varName, (const FcST*)captured->items[i]);
            for (i = 0; i < f->with->count; i++) Declare(t, ((FcFireWith*)f->with->items[i])->varName, (const FcST*)withTypes->items[i]);
            outerCopies = t->implicitCopies;
            t->implicitCopies = implicitCopies;
            for (i = 0; i < f->body->statements->count; i++) { KillStmt(t, (FcStmt*)f->body->statements->items[i]); Check(t, (FcStmt*)f->body->statements->items[i]); }
            PopFacts(t, fireMark);
            t->implicitCopies = outerCopies;
            Pop(t);
            break;
        }
        case SK_ProcessStmt: Infer(t, ((FcProcessStmt*)stmt)->target); break;
        case SK_SilenceStmt: {
            const FcST* silenced = Infer(t, ((FcSilenceStmt*)stmt)->target);
            if (((FcSilenceStmt*)stmt)->member) NoteTwinUse(t, silenced, &((FcSilenceStmt*)stmt)->member);
            break;
        }
        case SK_DeleteStmt: Infer(t, ((FcDeleteStmt*)stmt)->target); break;
        case SK_TerminateStmt: if (((FcTerminateStmt*)stmt)->value) Infer(t, ((FcTerminateStmt*)stmt)->value); break;
        case SK_PostGlobalStmt: {
            FcPostGlobalStmt* pg = (FcPostGlobalStmt*)stmt;
            FcList* argTypes = fcListNew(TC_);
            for (i = 0; i < pg->args->count; i++) fcListAdd(TC_, argTypes, (void*)InferLoose(t, (FcExpr*)pg->args->items[i]));
            InferLambda(t, (FcLambdaExpr*)pg->lambda, stLambdaOf(TC_, argTypes->count, NULL, argTypes));
            break;
        }
        case SK_CatchThreadsDecl: {
            FcCatchThreadsDecl* ct = (FcCatchThreadsDecl*)stmt;
            Push(t);
            {   /* (as `catch (e)`: an untyped `catch threads (e)` is an Exception) */
                const FcST* type = CatchVariableType(t, ct->typeRef, stmt->line);
                if (ct->varName) Declare(t, ct->varName, type);
            }
            Check(t, (FcStmt*)ct->body);
            Pop(t);
            break;
        }
        case SK_CatchTerminateDecl: {
            FcCatchTerminateDecl* cte = (FcCatchTerminateDecl*)stmt;
            Push(t);
            if (cte->varName) Declare(t, cte->varName, ST_DYNAMIC);
            Check(t, (FcStmt*)cte->body);
            Pop(t);
            break;
        }
        case SK_InterfaceDecl: {
            FcInterfaceDecl* id = (FcInterfaceDecl*)stmt;
            for (k = 0; k < id->methods->count; k++) {
                FcInterfaceMethodSig* sig = (FcInterfaceMethodSig*)id->methods->items[k];
                int s;
                CheckParametersTyped(t, sig->params, sig->name, sig->line);
                for (s = 0; s < sig->params->count; s++) CheckDefaultValue(t, (FcLambdaParam*)sig->params->items[s]);
                if (sig->returnType == NULL || fcTrIsInferred(sig->returnType)) ReportNoReturnType(t, sig->name, sig->line);
            }
            CheckInterfaceVariance(t, id);
            if (id->baseRefs) {   /* (the type parameters of the interface as those of a class: the names of the place) */
                FcClassDecl* previousClass = t->cls;
                t->cls = FC_NEW(TC_, FcClassDecl, .h = id->h, .name = id->name, .members = fcListNew(TC_), .typeParams = id->typeParams);
                CheckBaseWhere(t, id->baseRefs, id->h.line);
                t->cls = previousClass;
            }
            break;
        }
        case SK_ClassExtensionDecl: {
            FcClassExtensionDecl* ext = (FcClassExtensionDecl*)stmt;
            const FcST* previousThis = t->thisType;
            t->thisType = streq0(ext->targetRef->baseName, "array") || streq0(ext->targetRef->baseName, "$array") ? stArrayOf(TC_, ST_DYNAMIC) : DeclaredOrDynamic(t, ext->targetRef, 0, NULL);
            CheckMembers(t, ext->members, ext->targetRef->baseName);
            t->thisType = previousThis;
            break;
        }
        case SK_NamespaceDecl: {
            FcNamespaceDecl* n = (FcNamespaceDecl*)stmt;
            for (i = 0; i < n->members->count; i++) Check(t, (FcStmt*)n->members->items[i]);
            break;
        }
        case SK_ClassDecl: CheckClass(t, (FcClassDecl*)stmt); break;
        default: break;
    }
}

static void CheckScoped(FcTC* t, FcStmt* stmt) { int mark = NarrowMark(t); Push(t); Check(t, stmt); Pop(t); PopFacts(t, mark); }
/* the 'then' or 'else' of an 'if', the body of a 'while': a statement that is no block ends the narrowings it assigns before it */
static void CheckRegion(FcTC* t, FcStmt* stmt) { if (stmt->kind != SK_BlockStmt) KillStmt(t, stmt); CheckScoped(t, stmt); }

static FcNull fcInitNull(bool noInit, FcNull initNull) {
    if (noInit) return NUL_MayBeUndefined;
    return initNull == NUL_Defined || initNull == NUL_Inferred ? NUL_Inferred : initNull;
}

/* The type of a `var` at its statement (FcVarPin, typechecker1.c): a value or an object that is certainly defined counts as defined until an assignment
 * says otherwise - for the whole scope then; one that is not is "may be undefined" from the start, whatever is assigned later. A `var` given an array: its
 * literals are defined arrays while nothing that may be undefined is stored through it. */
static bool CertainlyDefinedObject(const FcST* value);
static const FcST* PinVarType(FcTC* t, FcVarDeclStmt* v, const FcST* type, const FcST* init) {
    FcVarPin* pin;
    FcVarPin* on = NULL;
    FcST* r;
    if (type->kind == STK_Array) {
        FcLitArray* lit = v->initializer->kind == EK_ArrayLiteralExpr ? (FcLitArray*)fcDictGet(t->rr->literalArrays, v->initializer) : NULL;
        if (type->element == NULL) return type;
        if (lit != NULL) lit->ofVar = true;
        pin = PinNew(t, v->name, true);
        r = stCopy(TC_, type);
        r->pin = pin;
        if (lit != NULL && lit->element != NULL && lit->defined) {
            FcST* element = stCopy(TC_, type->element);
            element->nul = NUL_Inferred; element->pin = pin;
            r->element = element;
            fcListAdd(TC_, pin->lits, lit);
            lit->owner = pin;
        } else pin->flipped = true;   /* (as plain or as defined as what it was given: nothing to decide) */
        return r;
    }
    if (!(stIsValueKind(type) || HoldsUndefinedAsObject(type))) return type;
    pin = PinNew(t, v->name, false);
    r = stCopy(TC_, type);
    r->pin = pin;
    if (stIsValueKind(type) ? init->nul == NUL_MayBeUndefined || init->kind == STK_Undefined : !CertainlyDefinedObject(init)) {
        pin->flipped = true;
        if (stIsValueKind(type) || init->nul == NUL_MayBeUndefined) r->nul = NUL_MayBeUndefined;
        return r;
    }
    /* (a value of which nothing is known - `buffer.length`, the result of a native function: the variable is as unknown as it was) */
    if (stIsValueKind(type) && (!(init->nul == NUL_Defined || init->nul == NUL_Inferred) || (init->pin != NULL && init->pin->open))) { pin->open = true; r->nul = NUL_Unknown; }
    if (init->nul != NUL_Defined && (on = PinLive(init)) != NULL) fcListAdd(TC_, on->dependents, pin);
    return r;
}

/* (`readonly int n = 100000`: its type is an object of its own, by which KnownValue finds the number; another variable never takes that object over) */
static const FcST* NoteReadonly(FcTC* t, const FcVarDeclStmt* v, const FcST* type) {
    FcReadonlyValue* value;
    double lo, hi;
    if (type->kind != STK_Int) return type;
    if (!v->isReadonly || v->initializer == NULL || v->arrayRanks->count > 0) return fcDictHas(&t->readonlyTypes, type) ? stCopy(TC_, type) : type;
    if (!NumberRange(t, v->initializer, &lo, &hi, 0) || lo != hi) return type;
    value = (FcReadonlyValue*)fcAlloc(TC_, sizeof *value);
    value->name = v->name; value->value = lo;
    type = stCopy(TC_, type);
    fcDictPut(&t->readonlyTypes, type, value);
    return type;
}
static void CheckVarDecl(FcTC* t, FcVarDeclStmt* v) {
    const FcST* declared = Declared(t, v->type, v->arrayRanks->count, NULL);
    /* (`var x = c ? 1m : 2s`: x has the unit of its value, and there is none) */
    const FcST* init = !v->initializer ? ST_DYNAMIC : declared == NULL ? Infer(t, v->initializer) : InferExpected(t, v->initializer, declared);
    CheckRankSizes(t, v->arrayRanks, v->h.line);
    if (init->kind == STK_Enum && v->switchValues) CheckSwitchOverEnum(t, init->cls, v->switchValues, v->h.line);
    if (declared) {
        const FcST* target = declared;
        CheckRawUnit(t, v->type, v->name, v->h.line);
        if (v->initializer) {
            target = WithInitializerUnit(t, target, v->type, v->arrayRanks->count, init);
            t->firstValueOf = v->initializer;
            CheckAssignable(t, init, target, v->h.line, TF(t, "'%s'", v->name), TC_AssignCode, v->initializer);
            if (v->arrayRanks->count == 0) NoteLambdaInit(t, v->initializer, init, target);
            if (v->arrayRanks->count == 0 && v->type != NULL) GuardLocalValue(t, v->initializer, init, target, v->type, v->name);
        }
        if (stIsValueKind(target) && target->nul != NUL_Defined && v->arrayRanks->count == 0)
            target = stWithNull(TC_, target, fcInitNull(v->initializer == NULL, init->nul));
        else if (HoldsUndefinedAsObject(target) && target->nul != NUL_Defined && v->arrayRanks->count == 0)
            target = stWithNull(TC_, target, fcInitNull(v->initializer == NULL, init->nul));
        if (v->isPattern && stIsNumber(target) && !target->raw && v->type != NULL && (v->type->unit == NULL || streq0(v->type->unit, "any"))) {   /* (`5cm is of int i`: i is 5cm - PatternFlow) */
            FcST* open = stCopy(TC_, target);
            open->unit = NULL; open->unitIsDimension = false; open->anyUnit = false;
            target = open;
        }
        target = NoteReadonly(t, v, target);
        Declare(t, v->name, target);
        if (v->arrayRanks->count == 0 && v->type && v->type->arrayRank == 0 && v->type->pointerDepth == 0) DeclareLocalType(t, v->name, v->type, -1);
        if (v->arrayRanks->count == 0 && v->type && v->type->arrayRank == 0 && v->type->pointerDepth == 1) DeclarePointerType(t, v->name, v->type);
        if (v->arrayRanks->count == 0 && v->initializer && !v->isPattern && !v->isGenerated) FlowAssigned(t, v->name, FlowOperand(t, v->initializer, init));
        NoteDeclaration(t, v, target);
        if (v->isPattern) DeclarePatternVar(t, v->name);
    } else {
        const FcST* type = init->kind == STK_Undefined ? ST_DYNAMIC : init;
        bool pending = false;
        const char* mixed;
        if (stIsValueKind(type) && type->nul == NUL_Defined) type = stWithNull(TC_, type, NUL_Inferred);
        if (v->isGenerated) { }   /* `__switchN__` / `__withN__`: what the program wrote is checked where it uses the value, not as a variable */
        else if (v->initializer != NULL && t->nothingReported != NULL && fcDictHas(t->nothingReported, v->initializer)) { }   /* (`var r = f()` of a call that gives nothing: reported there) */
        else if (init->kind == STK_Undefined) pending = true;
        else if (stIsDynamic(init) && v->initializer != NULL) {
            if ((mixed = (const char*)fcDictGet(&t->mixedJoins, v->initializer)) != NULL)
                Report(t, TC_LateVarTypeCode, TF(t, "The values of '%s' have unrelated types (%s): it becomes 'any' - nothing about it is checked and it takes the wide values of the native backend; give it one type, or write 'any %s = ...' if that is meant", v->name, mixed, v->name), v->h.line);
            else if (init->declaredAny)
                Report(t, TC_LateVarTypeCode, TF(t, "'%s' becomes 'any' (its initializer is declared 'any'): nothing about it is checked and it takes the wide values of the native backend - write 'any %s = ...' if that is meant, or give it its type", v->name, v->name), v->h.line);
            else if (init->typeParam == NULL) ReportUntypedVar(t, v->name, v->h.line, "the type of its initializer is not known here");
        } else if (init->kind == STK_Array && init->element && stIsDynamic(init->element) && v->initializer && v->initializer->kind == EK_ArrayLiteralExpr && ((FcArrayLiteralExpr*)v->initializer)->elements->count == 0) {
            Report(t, TC_LateVarTypeCode, TF(t, "'%s' is an empty array literal: its elements have no type, it becomes an 'any[]' - every element is wide and checked at run time; declare the element type ('int %s[] = []'), or write 'any %s[] = []' if that is meant", v->name, v->name, v->name), v->h.line);
        } else if (init->kind == STK_Array && init->element && stIsDynamic(init->element) && v->initializer && (mixed = (const char*)fcDictGet(&t->mixedJoins, v->initializer)) != NULL) {
            Report(t, TC_LateVarTypeCode, TF(t, "The elements of '%s' have unrelated types (%s): it becomes an 'any[]' - every element is wide and checked at run time; give them one type, or write 'any %s[] = ...' if that is meant", v->name, mixed, v->name), v->h.line);
        }
        if (stIsNumber(type)) {
            if (v->type && v->type->unit && !streq0(v->type->unit, "any")) {
                const char* unitName = v->type->unit;
                const FcST* demanded = fcStartsWith(unitName, "any ") ? stWithUnit(TC_, type, fcUParse(TC_, unitName + 4), true) : stWithUnit(TC_, type, fcUParse(TC_, unitName), false);
                if (v->initializer) CheckUnitAssignable(t, init, demanded, v->h.line, TF(t, "'%s'", v->name), NULL);
                type = demanded;
            } else type = stWithUnit(TC_, type, NULL, false);
        }
        if (!v->isGenerated && !v->isPattern && !pending && v->arrayRanks->count == 0 && v->initializer != NULL) type = PinVarType(t, v, type, init);
        type = NoteReadonly(t, v, type);
        Declare(t, v->name, type);
        if (pending) {
            FcDict* scope = (FcDict*)t->scopes->items[t->scopes->count - 1];
            FcPendingVar* pv = (FcPendingVar*)fcAlloc(TC_, sizeof *pv);
            pv->scope = scope; pv->name = v->name; pv->line = v->h.line; pv->source = t->source;
            fcDictPut(&t->pendingVars, fcPendingKey(t, scope, v->name), pv);
        } else if (v->arrayRanks->count == 0) {
            FcTypeRef* guardType = GuardTypeOf(t, type);
            if (guardType) DeclareLocalType(t, v->name, guardType, -1);
        }
        if (!pending) NoteDeclaration(t, v, type);
        if (v->arrayRanks->count == 0 && v->initializer != NULL && !v->isPattern && !v->isGenerated) FlowAssigned(t, v->name, FlowOperand(t, v->initializer, init));
    }
}

static void TypePendingVar(FcTC* t, FcIdentifierExpr* id, const FcST* value) {
    int i;
    for (i = t->scopes->count - 1; i >= 0; i--) {
        FcDict* scope = (FcDict*)t->scopes->items[i];
        const char* key;
        FcPendingVar* declared;
        const FcST* type;
        if (!fcDictHas(scope, id->name)) continue;
        key = fcPendingKey(t, scope, id->name);
        if (!(declared = (FcPendingVar*)fcDictGet(&t->pendingVars, key))) return;
        fcDictRemove(&t->pendingVars, key);
        if (stIsDynamic(value) && value->declaredAny) {
            Report(t, TC_LateVarTypeCode, TF(t, "'%s' becomes 'any' by its first assignment (a value declared 'any'), not by its declaration (line %d): declare it 'any %s' if that is meant, or give it its type", id->name, declared->line, id->name), id->h.line);
            return;
        }
        if ((stIsDynamic(value) && value->typeParam == NULL) || value->kind == STK_Undefined) {
            ReportUntypedVar(t, id->name, id->h.line, TF(t, "'var %s = undefined' (line %d) says nothing about its type, and its first assignment is of a type not known here", id->name, declared->line));
            return;
        }
        type = stIsNumber(value) ? stWithUnit(TC_, value, NULL, false) : value;
        fcDictPut(scope, id->name, (void*)type);
        { FcTypeRef* guardType = GuardTypeOf(t, type); if (guardType) DeclareLocalType(t, id->name, guardType, i); }
        Report(t, TC_LateVarTypeCode, TF(t, "The type of '%s' (%s) comes from its first assignment, not from its declaration (line %d): declare it with the type ('%s %s')", id->name, S_(t, type), declared->line, S_(t, type), id->name), id->h.line);
        return;
    }
}

/* a member of `class extends X` in another file than the class (a node the compiler makes has the source 0 or that of the class) */
static bool IsForeignMember(const FcStmt* member, int source) { return member->source > 0 && member->source != source; }
static void CheckClass(FcTC* t, FcClassDecl* decl) {
    FcClassDecl* previousClass = t->cls;
    bool hasCtor = false;
    const char* baseClass;
    FcList* narrows = NarrowsAside(t);
    int i;
    t->cls = decl;
    for (i = 0; i < decl->members->count; i++) if (((FcStmt*)decl->members->items[i])->kind == SK_ConstructorDecl) hasCtor = true;
    if (!hasCtor && (baseClass = BaseClassName(t)) != NULL) CheckConstructorAccess(t, baseClass, 0, decl->h.line);
    CheckOverrides(t, decl);
    CheckBaseWhere(t, decl->baseRefs, decl->h.line);
    CheckImplementations(t, decl);
    CheckExceptionInterfaceImplementation(t, decl);
    CheckRawList(t, decl);
    CheckRawAdd(t, decl);
    if (decl->isFrozen) CheckFrozenDecl(t, decl);
    CheckMembers(t, decl->members, decl->name);
    t->cls = previousClass;
    NarrowsBack(t, narrows);
}

/* ---- `override` ---- */
static FcList* BaseClassesOf(FcTC* t, FcClassDecl* decl) {
    FcList* out = fcListNew(TC_);
    FcClassDecl* current = decl;
    int guard;
    for (guard = 0; guard < 64; guard++) {
        FcTypeRef* baseRef = fcFirstClassBase(t, current);
        FcClassDecl* next;
        if (baseRef == NULL || !(next = (FcClassDecl*)fcDictGet(t->classes, NameOf(t, baseRef))) || next == decl) break;
        fcListAdd(TC_, out, next);
        current = next;
    }
    return out;
}
static const char* OverloadDescriptor(FcTC* t, FcLambdaParam* p, FcClassDecl* owner, FcList* methodTypeParams) {
    FcTypeRef* ty = p->type;
    const char* name;
    if (p->byRef) {   /* (a type of its own: `M(ref int x)` beside the base class's `M(int x)` is another overload) */
        FcLambdaParam value = *p;
        const char* d;
        value.byRef = false;
        d = OverloadDescriptor(t, &value, owner, methodTypeParams);
        return !d[0] || d[0] == 'g' ? d : fcFmt(TC_, "&%s", d);
    }
    if (p->arrayRanks->count > 0 || (ty && ty->arrayRank > 0)) return "k:array";
    if (ty == NULL || fcTrIsInferred(ty) || ty->pointerDepth > 0) return "";
    if (ty->lambdaSignature && ty->lambdaSignature->isExpression) return "c:LambdaExpression";
    if (ty->lambdaSignature || streq0(ty->baseName, "lambda")) return "k:lambda";
    if (fcHasTypeParamNamed(methodTypeParams, ty->baseName) || fcHasTypeParamNamed(owner->typeParams, ty->baseName)) return "g";
    if (streq0(ty->baseName, "int")) return "k:int";
    if (streq0(ty->baseName, "float")) return "k:float";
    if (streq0(ty->baseName, "bool")) return "k:bool";
    if (streq0(ty->baseName, "char")) return "k:char";
    if (streq0(ty->baseName, "string")) return "k:string";
    if (streq0(ty->baseName, "class")) return "k:class";
    if (streq0(ty->baseName, "word")) return "k:word";
    if (streq0(ty->baseName, "any")) return "";
    {
        FcKnown kn;
        kn.fn = kTcKnownOrEnum; kn.self = t;
        name = ty->typeArgs && ty->typeArgs->count > 0 ? fcResolveNewTarget(TC_, ty, ty->typeArgs->count, kn) : fcTrResolveBaseName(TC_, ty, kn);
    }
    if (fcDictHas(&t->enumNames, name)) return fcFmt(TC_, "e:%s", name);   /* (an enum is a type of its own, also for overloading: SPEC 5.4.3) */
    if (fcDictHas(&t->interfaces, name)) return fcFmt(TC_, "i:%s", name);
    if (fcDictHas(t->classes, name)) return fcFmt(TC_, "c:%s", name);
    return "";
}
static bool RefWidthsDiffer(FcTC* t, const FcLambdaParam* a, const FcLambdaParam* b) {
    const FcST* x;
    const FcST* y;
    if (!a->byRef || !b->byRef) return false;
    x = Declared(t, a->type, a->arrayRanks->count, NULL);
    y = Declared(t, b->type, b->arrayRanks->count, NULL);
    return x != NULL && y != NULL && x->kind == y->kind && (x->kind == STK_Int || x->kind == STK_Float) && (x->raw != y->raw || (!x->raw && RefWidth(t, x) != RefWidth(t, y)));
}
static bool Replaces(FcTC* t, FcMethodDecl* m, FcClassDecl* owner, FcMethodDecl* baseMethod, FcClassDecl* baseOwner) {
    int i;
    if (baseMethod->isStatic || !streq0(baseMethod->name, m->name) || baseMethod->params->count != m->params->count) return false;
    for (i = 0; i < m->params->count; i++) {
        const char* a = OverloadDescriptor(t, (FcLambdaParam*)m->params->items[i], owner, m->typeParams);
        const char* b = OverloadDescriptor(t, (FcLambdaParam*)baseMethod->params->items[i], baseOwner, baseMethod->typeParams);
        if (!a[0] || a[0] == 'g' || !b[0] || b[0] == 'g') continue;
        /* (the same full type - SPEC 5.4.3: `M(float a[])` beside the base class's `M(int a[])` is another overload) */
        if (streq0(a, b)) {
            const char* sa = ParamSig(t, (FcLambdaParam*)m->params->items[i], m, true);
            const char* sb = ParamSig(t, (FcLambdaParam*)baseMethod->params->items[i], baseMethod, true);
            /* (a `ref` parameter of another width takes other variables: another method, for the run time too - RefWidthSig) */
            if (streq0(sa, sb) && !RefWidthsDiffer(t, (FcLambdaParam*)m->params->items[i], (FcLambdaParam*)baseMethod->params->items[i])) continue;
            if (strchr(sa, '$') || strchr(sb, '$')) continue;   /* (`List<T>` of the base class is replaced by `List<int>`, as before) */
        }
        return false;
    }
    return true;
}
static const char* OperatorText(FcTC* t, const char* name) {
    (void)t;
    if (streq0(name, "GetIndex") || streq0(name, "SetIndex")) return "[]";
    return fcStartsWith(name, "operator") ? name + 8 : name;
}
static const char* AccessText(FcAccess a) { return a == ACC_Private ? "private" : a == ACC_Protected ? "protected" : "public"; }
static void TypeTextB(FcTC* t, FcBuf* b, const FcTypeRef* ty) {
    int i;
    if (ty->frozen) fcBufStr(b, "frozen ");
    fcBufStr(b, ty->nonNull ? "defined " : ty->mayUndef ? "undefined " : "");
    if (ty->lambdaSignature && !ty->nonNull && !ty->mayUndef) { fcTrText(b, ty); return; }
    fcBufStr(b, ty->isUnsigned && ty->bitWidth == 8 && streq0(ty->baseName, "int") ? "byte" : PlainName(t, ty->baseName));
    if (ty->typeArgs && ty->typeArgs->count > 0) {
        fcBufChar(b, '<');
        for (i = 0; i < ty->typeArgs->count; i++) { if (i) fcBufStr(b, ", "); TypeTextB(t, b, (const FcTypeRef*)ty->typeArgs->items[i]); }
        fcBufChar(b, '>');
    }
    for (i = 0; i < ty->arrayRank; i++) fcBufStr(b, "[]");
}
static const char* TypeText(FcTC* t, const FcTypeRef* ty) { FcBuf b = {0}; TypeTextB(t, &b, ty); return fcBufDone(TC_, &b); }
static const char* ParamsText(FcTC* t, FcList* parameters) {
    FcBuf b = {0};
    int i, k;
    fcBufStr(&b, "");
    for (i = 0; i < parameters->count; i++) {
        FcLambdaParam* p = (FcLambdaParam*)parameters->items[i];
        if (i) fcBufStr(&b, ", ");
        if (p->byRef) fcBufStr(&b, "ref ");
        if (p->type && !fcTrIsInferred(p->type)) { TypeTextB(t, &b, p->type); fcBufChar(&b, ' '); }
        fcBufStr(&b, p->name);
        for (k = 0; k < p->arrayRanks->count; k++) fcBufStr(&b, "[]");
    }
    return fcBufDone(TC_, &b);
}
static bool InterfaceHasMethod(FcTC* t, FcClassDecl* decl, const char* name) {
    FcList* classes = fcListNew(TC_);
    FcList* bases = BaseClassesOf(t, decl);
    int i, k, j, q;
    fcListAdd(TC_, classes, decl);
    for (i = 0; i < bases->count; i++) fcListAdd(TC_, classes, bases->items[i]);
    for (i = 0; i < classes->count; i++) {
        FcClassDecl* c = (FcClassDecl*)classes->items[i];
        if (!c->baseRefs) continue;
        for (k = 0; k < c->baseRefs->count; k++) {
            const char* n = NameOf(t, (FcTypeRef*)c->baseRefs->items[k]);
            FcList* closure;
            if (!fcDictHas(&t->interfaces, n)) continue;
            closure = InterfaceClosure(t, n);
            for (j = 0; j < closure->count; j++) {
                FcInterfaceDecl* iface = (FcInterfaceDecl*)fcDictGet(&t->interfaces, closure->items[j]);
                if (!iface) continue;
                for (q = 0; q < iface->methods->count; q++) if (streq0(((FcInterfaceMethodSig*)iface->methods->items[q])->name, name)) return true;
            }
        }
    }
    return false;
}
/* A result that is never undefined - `defined int`, the `T` of a method - replaced by one that may be: who calls the method through the interface or the base
 * class takes it as defined, unchecked (as PropertyTypeConflict says it of a property) */
static bool ImplTypeFits(FcTC* t, const FcST* want, const FcST* have);
/* a result as written, its unit too */
static const char* ResultText(FcTC* t, const FcST* s) {
    if (s->paramName != NULL) return s->paramName;
    return stIsNumber(s) && s->anyUnit ? TF(t, "%s : any", S_(t, s)) : s->bits || s->raw ? NumberText(t, s) : S_(t, s);
}
static const char* ImplUnitHint(FcTC* t, const FcST* want, const FcST* have) {
    if (!stIsNumber(want) || want->kind != have->kind || !want->unit || !have->unit || fcUIsUnitless(want->unit) || !fcUCompatible(have->unit, want->unit)) return "";
    return TF(t, " - declare it '%s', its 'return' converts the value", ResultText(t, want));
}
static bool WhereOnce(FcTC* t, const void* site);
static bool OverridePropertyFits(FcTC* t, const FcPropertyDecl* base, const FcST* want, const FcST* have);
static const char* PropertyTypeText(FcTC* t, const FcTypeRef* type, const FcST* s) { return type != NULL && type->nonNull ? TF(t, "defined %s", S_(t, s)) : S_(t, s); }
static bool DefinedResultLost(const FcST* want, const FcST* have) {
    if (want == NULL || have == NULL || have->kind == STK_Undefined) return false;
    if (want->typeParam != NULL && want->nul != NUL_Defined) return want->nul != NUL_MayBeUndefined && have->typeParam != NULL && have->nul == NUL_MayBeUndefined;
    return want->nul == NUL_Defined && have->nul != NUL_Defined && (!stIsDynamic(have) || have->typeParam != NULL);
}
static FcDict* MapOfBase(FcTC* t, const FcClassDecl* base) {
    FcList* chain = Chain(t, ThisClass(t));
    int i;
    for (i = 0; i < chain->count; i++) if (((FcChainEntry*)chain->items[i])->decl == (const void*)base) return ((FcChainEntry*)chain->items[i])->map;
    return NULL;
}
/* a method that names no result type gives anything, as one that says `any`: it neither implements one of an interface that promises a type nor
 * replaces one of a base class that does (owner, 26.12.2026) */
static bool ResultNotSaid(const FcST* want, const FcMethodDecl* m) {
    return (m->returnType == NULL || fcTrIsInferred(m->returnType)) && want != NULL && want->kind != STK_Undefined && (!stIsDynamic(want) || want->typeParam != NULL);
}
/* Where one of the base classes was made from a markup file that is included (its handlers are methods of it): why there is nothing to override. "" otherwise. */
static const char* MarkupWithoutEvent(FcTC* t, const FcList* bases, const char* method) {
    const FcCtx* c = t->c;
    int b, s, i;
    for (b = 0; b < bases->count; b++) {
        const char* name = ((const FcClassDecl*)bases->items[b])->name;
        for (s = 0; s < c->lineSourceTotal; s++) {
            const FcList* made = c->lineSources && c->lineSources[s] ? c->lineSources[s]->markups : NULL;
            for (i = 0; made && i + 1 < made->count; i += 2)
                if (streq0((const char*)made->items[i], name)) return TF(t, " - the markup %s has no event that names '%s'", fmBaseNameOf((const char*)made->items[i + 1]), method);
        }
    }
    return "";
}
/* The type of a field a derived class declares once more: the same, with its unit, its width and `defined` - it is one place in the object, which the code of the
 * base class reads and writes, too */
static bool SameFieldType(FcTC* t, const FcST* a, const FcST* b) {
    if (a == NULL || b == NULL) return a == b;
    if (!stEq(a, b) || stArgWidth(TC_, a) != stArgWidth(TC_, b) || a->raw != b->raw || (a->nul == NUL_Defined) != (b->nul == NUL_Defined)) return false;
    return a->kind != STK_Array || (a->elemBits == b->elemBits && a->da == b->da && a->closedArray == b->closedArray && SameFieldType(t, a->element, b->element));
}
static const char* FieldTypeText(FcTC* t, const FcFieldDecl* f, const FcST* s) {
    const char* text = s->kind == STK_Array && s->elemBits && s->element && stIsNumber(s->element) ? TF(t, "%s[%d][]", S_(t, s->element), s->elemBits) : stArgTextOf(TC_, s);
    return f->type != NULL && f->type->nonNull ? TF(t, "defined %s", text) : text;
}
static void CheckFieldOfBase(FcTC* t, const FcList* bases, const FcClassDecl* decl, FcFieldDecl* f) {
    int b, k;
    for (b = 0; b < bases->count; b++) {
        FcClassDecl* bc = (FcClassDecl*)bases->items[b];
        for (k = 0; k < bc->members->count; k++) {
            FcFieldDecl* had = (FcFieldDecl*)bc->members->items[k];
            const FcST* want;
            const FcST* have;
            if (had->h.kind != SK_FieldDecl || had->isStatic || !streq0(had->name, f->name)) continue;
            if (fcDictHas(&t->twins, f) && had->access == ACC_Private) {
                Report(t, TC_TwinFieldCode, TF(t, "The private field '%s' of '%s' has the name of a private field of its base class '%s': these are two fields, which is easily confused - give it another name",
                    f->name, PlainName(t, decl->name), PlainName(t, bc->name)), f->h.line);
                return;
            }
            if (had->access != f->access && !(had->access == ACC_Protected && f->access == ACC_Public)) {   /* (one field: the code of the base class would be refused its own) */
                fcListAdd(TC_, t->diagnostics, fcDiagAt(TC_, t->source, f->h.line, TF(t, "The field '%s' of '%s' is %s, but its base class '%s' has a %s one of that name: give the field another name",
                    f->name, PlainName(t, decl->name), AccessText(f->access), PlainName(t, bc->name), AccessText(had->access)), FC_SEV_ERROR, TC_ImplementationCode, NULL, 0));
                return;
            }
            want = FieldType(t, had, MapOfBase(t, bc));
            have = FieldType(t, f, NULL);
            if (SameFieldType(t, want, have)) return;
            /* (in a package, too: the code of the program that is made of it would read a value of another type) */
            fcListAdd(TC_, t->diagnostics, fcDiagAt(TC_, t->source, f->h.line, TF(t, "The field '%s' of '%s' is the one of its base class '%s', but is '%s' where that one is '%s': it has the same type, or another name",
                f->name, PlainName(t, decl->name), PlainName(t, bc->name), FieldTypeText(t, f, have), FieldTypeText(t, had, want)), FC_SEV_ERROR, TC_ImplementationCode, NULL, 0));
            return;
        }
    }
}
static void CheckOverrides(FcTC* t, FcClassDecl* decl) {
    FcList* bases = BaseClassesOf(t, decl);
    const char* plain = PlainName(t, decl->name);
    int i, b, k;
    for (i = 0; i < decl->members->count; i++) {
        FcStmt* member = (FcStmt*)decl->members->items[i];
        if (member->kind == SK_FieldDecl && !((FcFieldDecl*)member)->isStatic && !fcStartsWith(((FcFieldDecl*)member)->name, "_Auto")) /* (the field of `T X { get; }`: the rule of the property) */
            CheckFieldOfBase(t, bases, decl, (FcFieldDecl*)member);
        else if (member->kind == SK_MethodDecl && !((FcMethodDecl*)member)->isStatic) {
            FcMethodDecl* m = (FcMethodDecl*)member;
            bool isOperator = fcStartsWith(m->name, "operator") || streq0(m->name, "GetIndex") || streq0(m->name, "SetIndex");
            const char* what = isOperator ? TF(t, "The operator '%s'", OperatorText(t, m->name)) : TF(t, "The method '%s'", m->name);
            FcClassDecl* replaced = NULL;
            FcMethodDecl* replacedMethod = NULL;
            bool fromInterface = false;   /* (a method the base class has from `class extends IFoo<T>`: a method of a class itself comes first, no 'override') */
            for (b = 0; b < bases->count && !replaced; b++) {
                FcClassDecl* bc = (FcClassDecl*)bases->items[b];
                for (k = 0; k < bc->members->count && !replaced; k++) {
                    FcStmt* bm = (FcStmt*)bc->members->items[k];
                    if (bm->kind == SK_MethodDecl && Replaces(t, m, decl, (FcMethodDecl*)bm, bc)) { replaced = bc; replacedMethod = (FcMethodDecl*)bm; fromInterface = replacedMethod->ofInterface; }
                }
            }
            if (replaced) {
                const FcST* want = Declared(t, replacedMethod->returnType, 0, MapOfBase(t, replaced));
                const FcST* have = Declared(t, m->returnType, 0, NULL);
                const char* from = fromInterface ? "interface's extension in" : "base class";
                bool fits = !ResultNotSaid(want, m) && ImplTypeFits(t, want, have);
                if (!fits || DefinedResultLost(want, have)) WhereOnce(t, m);   /* (said here, not again by CheckReplacedExtensions) */
                if (ResultNotSaid(want, m))
                    ReportError(t, TC_ImplementationCode, TF(t, "%s of '%s' replaces the one of its %s '%s', which gives '%s' - its own names no result type, so it may give anything: write the type",
                        what, plain, from, PlainName(t, replaced->name), ResultText(t, want)), m->h.line);
                else if (!fits)
                    ReportError(t, TC_ImplementationCode, TF(t, "%s of '%s' replaces the one of its %s '%s', which gives '%s' - its own gives '%s': the result is the type of the method it replaces, or a class derived from it%s",
                        what, plain, from, PlainName(t, replaced->name), ResultText(t, want), ResultText(t, have), ImplUnitHint(t, want, have)), m->h.line);
                else if (DefinedResultLost(want, have))
                    ReportError(t, TC_ImplementationCode, TF(t, "%s of '%s' replaces the one of its %s '%s', whose result is never undefined ('%s') - its own may be ('%s')", what, plain, from, PlainName(t, replaced->name),
                        TypeText(t, replacedMethod->returnType), TypeText(t, m->returnType)), m->h.line);
            }
            if (replaced && !m->isOverride && !fromInterface)
                Report(t, TC_MissingOverrideCode, TF(t, "%s of '%s' replaces the one of its base class '%s' - mark it 'override' (%soverride %s%s(%s))", what, plain, PlainName(t, replaced->name),
                    m->access == ACC_Public ? "" : TF(t, "%s ", AccessText(m->access)),
                    m->returnType && !fcTrIsInferred(m->returnType) ? TF(t, "%s ", TypeText(t, m->returnType)) : "",
                    isOperator ? TF(t, "operator%s", OperatorText(t, m->name)) : m->name, ParamsText(t, m->params)), m->h.line);
            else if (!replaced && m->isOverride) {
                bool sameName = false, inInterface;
                for (b = 0; b < bases->count && !sameName; b++) {
                    FcClassDecl* bc = (FcClassDecl*)bases->items[b];
                    for (k = 0; k < bc->members->count; k++) {
                        FcStmt* bm = (FcStmt*)bc->members->items[k];
                        if (bm->kind == SK_MethodDecl && !((FcMethodDecl*)bm)->isStatic && streq0(((FcMethodDecl*)bm)->name, m->name)) sameName = true;
                    }
                }
                inInterface = !sameName && InterfaceHasMethod(t, decl, m->name);
                ReportError(t, TC_NothingToOverrideCode, TF(t, "%s of '%s' is marked 'override', but no base class of '%s' has %s%s%s - nothing is overridden%s", what, plain, plain,
                    isOperator ? "this operator" : TF(t, "a method '%s'", m->name), sameName ? " with these parameters" : "",
                    inInterface ? " (a method of an interface is implemented without 'override')" : "",
                    isOperator || sameName || inInterface ? "" : MarkupWithoutEvent(t, bases, m->name)), m->h.line);
            }
        } else if (member->kind == SK_PropertyDecl && !((FcPropertyDecl*)member)->isStatic) {
            FcPropertyDecl* p = (FcPropertyDecl*)member;
            FcClassDecl* replaced = NULL;
            const FcPropertyDecl* replacedProperty = NULL;
            for (b = 0; b < bases->count && !replaced; b++) {
                FcClassDecl* bc = (FcClassDecl*)bases->items[b];
                for (k = 0; k < bc->members->count && !replaced; k++) {
                    FcStmt* bp = (FcStmt*)bc->members->items[k];
                    if (bp->kind == SK_PropertyDecl && !((FcPropertyDecl*)bp)->isStatic && streq0(((FcPropertyDecl*)bp)->name, p->name)) { replaced = bc; replacedProperty = (const FcPropertyDecl*)bp; }
                }
            }
            if (replaced) {   /* (E4066 of a property an interface declares) */
                const FcST* want = Declared(t, replacedProperty->type, 0, MapOfBase(t, replaced));
                const FcST* have = Declared(t, p->type, 0, NULL);
                if (!OverridePropertyFits(t, replacedProperty, want, have))
                    ReportError(t, TC_ImplementationCode, TF(t, "The property '%s' of '%s' replaces the one of its base class '%s', but is '%s' where that one is '%s': an override has the same type%s", p->name, plain, PlainName(t, replaced->name),
                        PropertyTypeText(t, p->type, have), PropertyTypeText(t, replacedProperty->type, want), replacedProperty->setter == NULL ? " - or, as the base class's property only has 'get', a class derived from it" : ""), p->h.line);
            }
            if (replaced && !p->isOverride)
                Report(t, TC_MissingOverrideCode, TF(t, "The property '%s' of '%s' replaces the one of its base class '%s' - mark it 'override' (override %s%s { ... })", p->name, plain, PlainName(t, replaced->name),
                    p->type && !fcTrIsInferred(p->type) ? TF(t, "%s ", TypeText(t, p->type)) : "", p->name), p->h.line);
            else if (!replaced && p->isOverride)
                ReportError(t, TC_NothingToOverrideCode, TF(t, "The property '%s' of '%s' is marked 'override', but no base class of '%s' has a property '%s' - nothing is overridden", p->name, plain, plain, p->name), p->h.line);
        }
    }
}

/* ---- the methods of an implemented interface (TC041, SPEC 8.5) ---- */
/* A parameter of a class's method takes what the interface's parameter takes: the same type - a class, an interface or an enum by its fully qualified
 * name, a number by its kind (int, float, word; not by its unit), an array by its element - or every value ('any', no type, a type parameter). An
 * interface's parameter of 'any' (or without a type) is only taken by one of 'any'; one of a type parameter of the interface that is not given, or of a
 * type the checker does not know, takes anything. */
static bool ImplParamFits(FcTC* t, const FcST* want, bool wantAny, const FcST* have) {
    if (have == NULL || stIsDynamic(have)) return true;
    if (want == NULL || wantAny) return false;
    if (stIsDynamic(want)) return !want->declaredAny;
    if (want->kind == STK_Array || have->kind == STK_Array) return want->kind == have->kind && ImplParamFits(t, want->element, false, have->element) && TypeFits(t, want, have);
    if (want->kind != have->kind) return false;
    if (want->kind == STK_Enum) return streq0(want->cls, have->cls);
    /* (contravariant: a class or an interface the interface's derives from, implements or extends takes every value the interface lets through -
     * `Take(Shape s)` implements `Take(Circle c)`; a class that only shares a base with it does not) */
    if (want->kind == STK_Class)
        return (streq0(want->cls, have->cls) || (IsProgramClassOrInterface(t, want->cls) && IsProgramClassOrInterface(t, have->cls) && DerivesFrom(t, want->cls, have->cls)))
            && TypeFits(t, want, have);
    if (want->kind == STK_Lambda) return TypeFits(t, want, have);
    return true;
}
/* The parameter of an implementation, `ref` and `lambda expression<...>` included. A `ref` parameter is read and written: both have the same type, as a
 * variable passed to it must (TC002) - nothing narrower, nothing wider. An expression tree goes only where one is taken (or anything). */
static bool ImplParamIsAny(FcLambdaParam* p);
static bool ImplIsTree(const FcLambdaParam* p) { return p->type && p->type->lambdaSignature && p->type->lambdaSignature->isExpression; }
static bool ImplParameterFits(FcTC* t, FcLambdaParam* want, FcDict* wantMap, FcLambdaParam* have, FcDict* haveMap) {
    const FcST* w;
    const FcST* h;
    if ((want->byRef != 0) != (have->byRef != 0)) return false;
    if (ImplIsTree(want) || ImplIsTree(have)) return ImplIsTree(want) == ImplIsTree(have) || ImplParamIsAny(have);
    w = Declared(t, want->type, want->arrayRanks->count, wantMap);
    h = Declared(t, have->type, have->arrayRanks->count, haveMap);
    if (!ImplParamFits(t, w, ImplParamIsAny(want), h) || RefWidthsDiffer(t, want, have)) return false;
    return !want->byRef || w == NULL || h == NULL || stIsDynamic(w) || stIsDynamic(h) || ImplParamFits(t, h, false, w);
}
/* The result of the class's method goes where the interface's goes: anything for an interface's 'undefined' or 'any'; a class or an interface that is,
 * derives from or implements the interface's, with type arguments that fit; a value or a string of the same type. Not all that can
 * be assigned: nothing converts the result on its way through the interface (an int is no string and no float there, a char no int). */
static bool DefinedResultLost(const FcST* want, const FcST* have);
/* the unit of a result: who calls the method takes the declared one, nothing converts on the way (the `return` of the method does) */
static bool ImplUnitFits(const FcST* want, const FcST* have) {
    bool none;
    if (!stIsNumber(want) || !stIsNumber(have) || want->raw || want->anyUnit || want->unit == NULL) return true;
    if (have->anyUnit) return false;
    if (have->unit == NULL) return true;
    if (want->unitIsDimension) return fcUCompatible(have->unit, want->unit);
    none = fcUIsUnitless(want->unit);
    return !have->unitIsDimension && (none || fcUIsUnitless(have->unit) ? none == fcUIsUnitless(have->unit) : fcUEquals(have->unit, want->unit));
}
static bool ImplTypeFits(FcTC* t, const FcST* want, const FcST* have) {   /* (whether the result may be undefined aside) */
    /* (`any` - or a type parameter that is another type than the wanted one - gives everything: DECISIONS "Lücken der Typisierung", 3) */
    if (want != NULL && have != NULL && want->kind != STK_Undefined && (!stIsDynamic(want) || want->typeParam != NULL)
        && (have->declaredAny || ((have->typeParam != NULL || want->typeParam != NULL) && have->kind != STK_Undefined && (!stIsDynamic(have) || have->typeParam != NULL)
            && !streq0(have->typeParam, want->typeParam)))) return false;
    if (want == NULL || stIsDynamic(want) || want->kind == STK_Undefined || have == NULL || stIsDynamic(have)) return true;
    if (!ImplUnitFits(want, have)) return false;
    if (have->kind == want->kind && stIsNumber(want) && (want->raw || want->bits)) {   /* (a width: what the method gives certainly fits, TYPING 4.2) */
        double lo, hi, wlo, whi;
        if (want->kind == STK_Float ? (have->bits ? have->bits : t->programFloatWidth) > want->bits
            : NumberTypeRange(t, have, &lo, &hi) && NumberTypeRange(t, want, &wlo, &whi) && (lo < wlo || hi > whi)) return false;
    }
    if (have->kind == STK_Undefined) return false;
    if (stIsValueKind(want) || stIsValueKind(have) || want->kind == STK_String || have->kind == STK_String)
        if (want->kind != have->kind && !(have->kind == STK_String && want->kind == STK_Class)) return false;
    if (want->kind == STK_Class && have->kind == STK_Class && IsProgramClassOrInterface(t, want->cls) && IsProgramClassOrInterface(t, have->cls)
        && !DerivesFrom(t, have->cls, want->cls)) return false;
    {
        bool fits;
        t->paramsStrict = true;
        fits = TypeFits(t, have, want);
        t->paramsStrict = false;
        return fits;
    }
}
static bool ImplResultFits(FcTC* t, const FcST* want, const FcST* have) { return !DefinedResultLost(want, have) && ImplTypeFits(t, want, have); }
/* The type of a property that replaces one of a base class: the rule of a property an interface declares (E4066, resolver.c PropertyTypeConflict). A value type is
 * the same, with its unit (not its width); a class or an interface may be a derived one where the base class's has `get`, a more general one where it has `set`. */
static bool PropertyGoes(FcTC* t, const FcST* from, const FcST* to) {
    if (to == NULL || stIsDynamic(to)) return true;
    if (from == NULL || stIsDynamic(from)) return from == NULL || from->typeParam != NULL;
    if (DefinedResultLost(to, from)) return false;
    if (from->kind != to->kind) return stIsValueKind(from) || stIsValueKind(to) ? false : TypeFits(t, from, to);
    if (stIsNumber(from)) return from->unit == NULL || to->unit == NULL ? from->unit == to->unit : fcUEquals(from->unit, to->unit);
    return ImplResultFits(t, to, from);
}
static bool OverridePropertyFits(FcTC* t, const FcPropertyDecl* base, const FcST* want, const FcST* have) {
    if (have != NULL && stIsDynamic(have) && have->declaredAny && want != NULL && !stIsDynamic(want)) return base->getter == NULL;
    return (base->getter == NULL || PropertyGoes(t, have, want)) && (base->setter == NULL || PropertyGoes(t, want, have));
}
static const char* ImplSignatureText(FcTC* t, const char* name, FcList* params, FcTypeRef* returnType) {
    const char* unit = returnType && returnType->unit ? TF(t, ":%s", returnType->unit) : "";
    return TF(t, "%s%s(%s)", returnType && !fcTrIsInferred(returnType) ? TF(t, "%s%s ", TypeText(t, returnType), unit) : "", name, ParamsText(t, params));
}
/* the interface's method with the types of its interface given (`Put(int value)` of `IBox<int>`) */
static const char* ImplWantedText(FcTC* t, FcInterfaceMethodSig* sig, FcDict* map) {
    FcBuf b = {0};
    const FcST* ret = sig->returnType && !fcTrIsInferred(sig->returnType) ? Declared(t, sig->returnType, 0, map) : NULL;
    int i;
    if (ret) { if (ret->nul == NUL_Defined) fcBufStr(&b, "defined "); fcBufStr(&b, ResultText(t, ret)); fcBufChar(&b, ' '); }
    fcBufStr(&b, sig->name);
    fcBufChar(&b, '(');
    for (i = 0; i < sig->params->count; i++) {
        FcLambdaParam* p = (FcLambdaParam*)sig->params->items[i];
        if (i) fcBufStr(&b, ", ");
        if (p->byRef) fcBufStr(&b, "ref ");
        if (p->type && !fcTrIsInferred(p->type)) { fcBufStr(&b, p->byRef ? TypeText(t, p->type) : S_(t, Declared(t, p->type, p->arrayRanks->count, map))); fcBufChar(&b, ' '); }
        fcBufStr(&b, p->name);
    }
    fcBufChar(&b, ')');
    return fcBufDone(TC_, &b);
}
static bool ImplParamIsAny(FcLambdaParam* p) {
    return p->type == NULL || fcTrIsInferred(p->type) || (streq0(p->type->baseName, "any") && p->arrayRanks->count == 0 && p->type->arrayRank == 0);
}
/* The properties of an implemented interface, by the rule of an overridden one. The resolver says E4066 where the written names already tell; here are the
 * types it does not know: the T of `IBox<int>`, the signature of a lambda, the element of an array, the type arguments through an interface. */
static void CheckImplementedProperties(FcTC* t, FcClassDecl* decl, FcList* chain, const FcInterfaceDecl* iface, const FcChainEntry* ie) {
    int i, j, q;
    if (iface->properties == NULL) return;
    for (i = 0; i < iface->properties->count; i++) {
        const FcInterfacePropertySig* sig = (const FcInterfacePropertySig*)iface->properties->items[i];
        const FcPropertyDecl* own = NULL;
        const FcST* want;
        const FcST* have = NULL;
        for (j = 0; j < chain->count && own == NULL; j++) {
            const FcChainEntry* ce = (const FcChainEntry*)chain->items[j];
            const FcClassDecl* owner = (const FcClassDecl*)ce->decl;
            for (q = 0; q < owner->members->count && own == NULL; q++) {
                const FcPropertyDecl* p = (const FcPropertyDecl*)owner->members->items[q];
                if (p->h.kind != SK_PropertyDecl || p->isStatic || !streq0(p->name, sig->name)) continue;
                own = p;
                have = Declared(t, p->type, 0, ce->map);
            }
        }
        if (own == NULL || own->type == NULL || fcTrIsInferred(own->type) || sig->type == NULL || fcTrIsInferred(sig->type)) continue;
        want = Declared(t, sig->type, 0, ie->map);
        if (have != NULL && stIsDynamic(have) && have->declaredAny && want != NULL && !stIsDynamic(want) ? !sig->hasGet
            : (!sig->hasGet || PropertyGoes(t, have, want)) && (!sig->hasSet || PropertyGoes(t, want, have))) continue;
        ReportError(t, TC_ImplementationCode, TF(t, "The property '%s' of '%s' is '%s', but the interface '%s' declares it as '%s': an implementation has the same type%s", sig->name, PlainName(t, decl->name),
            PropertyTypeText(t, own->type, have), S_(t, stClassOf(TC_, iface->name, ie->args)), PropertyTypeText(t, sig->type, want),
            sig->hasSet ? "" : " - or, as the interface's only has 'get', a class derived from it"), fcListHasPtr(decl->members, own) ? own->h.line : decl->h.line);
    }
}
static void CheckImplementations(FcTC* t, FcClassDecl* decl) {
    FcList* chain;
    FcList* done;
    int b, i, k, j, q;
    if (!decl->baseRefs || decl->name[0] == '$') return;
    chain = Chain(t, ThisClass(t));
    done = fcListNew(TC_);
    for (b = 0; b < decl->baseRefs->count; b++) {
        FcTypeRef* baseRef = (FcTypeRef*)decl->baseRefs->items[b];
        const FcST* ifaceType;
        FcList* ifaces;
        if (!IsInterface(t, NameOf(t, baseRef))) continue;
        ifaceType = Declared(t, baseRef, 0, NULL);
        if (ifaceType == NULL || ifaceType->kind != STK_Class) continue;
        ifaces = InterfaceChain(t, ifaceType);
        for (i = 0; i < ifaces->count; i++) {
            FcChainEntry* ie = (FcChainEntry*)ifaces->items[i];
            FcInterfaceDecl* iface = (FcInterfaceDecl*)ie->decl;
            if (fcListHasStr(done, iface->name)) continue;
            fcListAdd(TC_, done, (void*)iface->name);
            CheckImplementedProperties(t, decl, chain, iface, ie);
            for (k = 0; k < iface->methods->count; k++) {
                FcInterfaceMethodSig* sig = (FcInterfaceMethodSig*)iface->methods->items[k];
                FcList* candidates = fcListNew(TC_);
                bool paramsFit = false, fits = false, lost = false;   /* (lost: only the promise of a defined result is broken) */
                for (j = 0; j < chain->count && !fits; j++) {
                    FcChainEntry* ce = (FcChainEntry*)chain->items[j];
                    FcClassDecl* owner = (FcClassDecl*)ce->decl;
                    for (q = 0; q < owner->members->count && !fits; q++) {
                        FcStmt* member = (FcStmt*)owner->members->items[q];
                        FcMethodDecl* m;
                        int p;
                        bool all = true;
                        if (member->kind != SK_MethodDecl) continue;
                        m = (FcMethodDecl*)member;
                        if (m->isStatic || !streq0(m->name, sig->name) || m->params->count != sig->params->count) continue;
                        fcListAdd(TC_, candidates, m);
                        for (p = 0; p < sig->params->count && all; p++) {
                            FcLambdaParam* want = (FcLambdaParam*)sig->params->items[p];
                            FcLambdaParam* have = (FcLambdaParam*)m->params->items[p];
                            all = ImplParameterFits(t, want, ie->map, have, ce->map);
                        }
                        if (!all) continue;
                        paramsFit = true;
                        fits = !ResultNotSaid(Declared(t, sig->returnType, 0, ie->map), m) && ImplResultFits(t, Declared(t, sig->returnType, 0, ie->map), Declared(t, m->returnType, 0, ce->map));
                        lost = !fits && !ResultNotSaid(Declared(t, sig->returnType, 0, ie->map), m) && ImplTypeFits(t, Declared(t, sig->returnType, 0, ie->map), Declared(t, m->returnType, 0, ce->map));
                    }
                }
                if (fits || candidates->count == 0) continue;
                {
                    FcBuf have = {0};
                    const char* wanted = ImplWantedText(t, sig, ie->map);
                    int c;
                    for (c = 0; c < candidates->count; c++) {
                        FcMethodDecl* m = (FcMethodDecl*)candidates->items[c];
                        if (c) fcBufStr(&have, ", ");
                        fcBufStr(&have, ImplSignatureText(t, m->name, m->params, m->returnType));
                    }
                    if (lost)
                        ReportError(t, TC_ImplementationCode, TF(t, "Class '%s' implements interface '%s', whose '%s' is never undefined ('%s') - the result of its own method '%s' may be (it has %s): declare it '%s', or the interface's 'undefined %s'",
                            PlainName(t, decl->name), iface->name, sig->name, TypeText(t, sig->returnType), sig->name, fcBufDone(TC_, &have), sig->returnType->nonNull ? TypeText(t, sig->returnType) : fcPlainName(TC_, sig->returnType->baseName), sig->returnType->nonNull ? sig->returnType->baseName : TypeText(t, sig->returnType)), decl->h.line);
                    else if (paramsFit)
                        ReportError(t, TC_ImplementationCode, TF(t, "Class '%s' implements interface '%s', but its method '%s' does not return what the interface's '%s' returns (it has %s): the result of an implementation is the interface's type, or a class derived from it",
                            PlainName(t, decl->name), S_(t, stClassOf(TC_, iface->name, ie->args)), sig->name, wanted, fcBufDone(TC_, &have)), decl->h.line);
                    else
                        ReportError(t, TC_ImplementationCode, TF(t, "Class '%s' implements interface '%s', but none of its methods '%s' takes the parameters of the interface's '%s' (it has %s) - add '%s'; overloads for more specific types may stay",
                            PlainName(t, decl->name), S_(t, stClassOf(TC_, iface->name, ie->args)), sig->name, wanted, fcBufDone(TC_, &have), wanted), decl->h.line);
                }
            }
        }
    }
}

static void ReportNoReturnType(FcTC* t, const char* method, int line) {
    Report(t, TC_NoReturnTypeCode, TF(t, "Method '%s' has no return type and is assumed to return 'any'. Please add one (use 'undefined' if it returns nothing).", method), line);
}

/* The default value of a parameter is checked as an initializer is (DECISIONS "Lücken der Typisierung", 8: `byte a = 300` never fits) */
static void CheckDefaultValue(FcTC* t, FcLambdaParam* p) {
    const FcST* declared;
    const FcST* given;
    if (p->defaultValue == NULL || p->byRef || (declared = Declared(t, p->type, p->arrayRanks->count, NULL)) == NULL) return;
    given = InferExpected(t, p->defaultValue, declared);
    declared = WithInitializerUnit(t, declared, p->type, p->arrayRanks->count, LiteralType(t, p->defaultValue));
    t->firstValueOf = p->defaultValue;
    CheckAssignable(t, given, declared, p->defaultValue->line, TF(t, "the parameter '%s'", p->name), TC_AssignCode, p->defaultValue);
    if (p->arrayRanks->count == 0) NoteLambdaInit(t, p->defaultValue, given, declared);
}
static void CheckBody(FcTC* t, FcList* parameters, FcBlockStmt* body, const FcST* returnType, FcTypeRef* returnTypeRef, const char* what);

/* The body of a member as CheckMembers checks it (FcCtx.lastSourceOnly): an empty one when the member is of a source that reports nothing. What another
 * source needs of a body - the methods its calls call (callTargets: does it give a new object, does it keep the argument?) - NeedBody checks when it is asked
 * for; one that names a global variable is always checked. */
typedef struct FcNamesGlobal { FcTC* t; bool found; } FcNamesGlobal;
static void kNamesGlobal(void* self, FcNodeTag tag, void* node) {
    FcNamesGlobal* g = (FcNamesGlobal*)self;
    if (!g->found && tag == FN_EXPR && ((FcExpr*)node)->kind == EK_IdentifierExpr && fcDictHas(g->t->globalNames, ((FcIdentifierExpr*)node)->name)) g->found = true;
}
static void SkipBodies(FcTC* t, FcList* program) {
    int i;
    t->unchecked = fcDictNew(TC_, FC_KEY_PTR);
    t->globalNames = fcDictNew(TC_, FC_KEY_STR);
    for (i = 0; i < program->count; i++)
        if (((FcStmt*)program->items[i])->kind == SK_VarDeclStmt) fcSetAdd(t->globalNames, ((FcVarDeclStmt*)program->items[i])->name);
}
static FcBlockStmt* OtherBody(FcTC* t, FcStmt* member, FcBlockStmt* body) {
    FcBlockStmt* none;
    FcSkipped* s;
    if (t->unchecked == NULL || t->source >= t->reportFrom || t->cls == NULL || body == NULL || body->statements->count == 0) return body;
    if (fcDictCount(t->globalNames) > 0) {
        FcNamesGlobal g;
        g.t = t; g.found = false;
        fcWalkStmt((FcStmt*)body, kNamesGlobal, &g);
        if (g.found) return body;
    }
    s = (FcSkipped*)fcAlloc(TC_, sizeof *s);
    s->cls = t->cls; s->member = member; s->source = t->source;
    fcDictPut(t->unchecked, body, s);
    none = (FcBlockStmt*)fcNodeDup(TC_, body, sizeof *body);
    none->statements = fcListNew(TC_);
    return none;
}
/* (after the check of the program) `body` is looked into: checked now when it was left out */
static void NeedBody(FcTC* t, FcBlockStmt* body) {
    FcSkipped* s;
    FcDict* unchecked = t->unchecked;
    FcClassDecl* cls = t->cls;
    int source = t->source;
    FcList* one;
    if (unchecked == NULL || body == NULL || (s = (FcSkipped*)fcDictGet(unchecked, body)) == NULL) return;
    fcDictRemove(unchecked, body);
    t->unchecked = NULL;
    t->cls = s->cls; t->source = s->source;
    one = fcListNew(TC_);
    fcListAdd(TC_, one, s->member);
    CheckMembers(t, one, s->cls->name);
    t->unchecked = unchecked;
    t->cls = cls; t->source = source;
}

static void CheckMembers(FcTC* t, FcList* members, const char* ownerName) {
    int i, k, source = t->source;
    (void)ownerName;
    for (i = 0; i < members->count; i++) {
        FcStmt* member = (FcStmt*)members->items[i];
        t->source = source;
        if (IsForeignMember(member, source)) t->source = member->source;   /* (`class extends List<T>`: checked as the file that says it is) */
        if (member->kind == SK_MethodDecl && ((FcMethodDecl*)member)->ofInterface) t->source = 0;   /* (checked where it is written, in `$IFoo`) */
        switch (member->kind) {
            case SK_FieldDecl: {
                FcFieldDecl* f = (FcFieldDecl*)member;
                const FcST* declaredField;
                const FcST* init;
                CheckRawUnit(t, f->type, f->name, f->h.line);
                CheckRankSizes(t, f->arrayRanks, f->h.line);
                if (f->initializer == NULL) break;
                declaredField = Declared(t, f->type, f->arrayRanks->count, NULL);
                init = InferExpected(t, f->initializer, declaredField);
                if (declaredField) declaredField = WithInitializerUnit(t, declaredField, f->type, f->arrayRanks->count, LiteralType(t, f->initializer));
                t->firstValueOf = f->initializer;
                if (declaredField) CheckAssignable(t, init, declaredField, f->h.line, TF(t, "field '%s'", f->name), TC_AssignCode, f->initializer);
                if (declaredField && f->arrayRanks->count == 0) NoteLambdaInit(t, f->initializer, init, declaredField);
                break;
            }
            case SK_MethodDecl: {
                FcMethodDecl* m = (FcMethodDecl*)member;
                bool untyped = m->returnType == NULL || fcTrIsInferred(m->returnType);
                bool isOperator = fcStartsWith(m->name, "operator") || streq0(m->name, "GetIndex") || streq0(m->name, "SetIndex");
                FcList* previousCollected = t->collectedReturns;
                FcList* previousTypeParams = t->bodyTypeParams;
                FcList* previousReceiverWhere = t->bodyReceiverWhere;
                CheckParametersTyped(t, m->params, m->name, m->h.line);
                CheckRefInActor(t, m);
                if (untyped && !isOperator) ReportNoReturnType(t, m->name, m->h.line);
                t->collectedReturns = NULL;
                t->bodyTypeParams = m->typeParams;
                t->bodyReceiverWhere = m->receiverWhere;
                {
                    FcList* outerNotes = t->retNotes;
                    FcDict* outerParams = t->plainParams;
                    FcStmt* last;
                    FcBlockStmt* body = OtherBody(t, member, m->body);
                    t->retNotes = fcListNew(TC_);
                    t->plainParams = PlainParams(t, m->params, body);
                    t->computedRef = !untyped && FindAttribute(m->attributes, "__Sum") ? m->returnType : NULL;
                    t->bodySpecialized = m->specialization != NULL;
                    t->averageRef = !untyped && FindAttribute(m->attributes, "__Average") ? m->returnType : NULL;
                    CheckBody(t, m->params, body, untyped ? NULL : Declared(t, m->returnType, 0, NULL), untyped ? NULL : m->returnType, TF(t, "Return value of '%s'", m->name));
                    t->computedRef = t->averageRef = NULL;
                    t->bodySpecialized = false;
                    last = m->body->statements->count > 0 ? (FcStmt*)m->body->statements->items[m->body->statements->count - 1] : NULL;
                    fcDictPut(&t->returns, m, fcReturnsNew(t, t->retNotes, last && ((last->kind == SK_ReturnStmt && ((FcReturnStmt*)last)->value) || last->kind == SK_ThrowStmt)));
                    t->retNotes = outerNotes;
                    t->plainParams = outerParams;
                }
                t->bodyTypeParams = previousTypeParams;
                t->bodyReceiverWhere = previousReceiverWhere;
                t->collectedReturns = previousCollected;
                break;
            }
            case SK_ConstructorDecl: {
                FcConstructorDecl* c = (FcConstructorDecl*)member;
                const char* baseOfCtor;
                bool wasCtor;
                CheckParametersTyped(t, c->params, "construct", c->h.line);
                if ((baseOfCtor = BaseClassName(t)) != NULL) CheckConstructorAccess(t, baseOfCtor, c->baseArgs ? c->baseArgs->count : 0, c->h.line);
                wasCtor = t->inConstructor;
                t->inConstructor = true;
                {
                    FcDict* ctorOuterParams = t->plainParams;
                    FcBlockStmt* body = OtherBody(t, member, c->body);
                    t->plainParams = PlainParams(t, c->params, body);
                    t->baseArgs = c->baseArgs; t->baseArgsLine = c->h.line;
                    CheckBody(t, c->params, body, NULL, NULL, "");
                    t->plainParams = ctorOuterParams;
                }
                t->inConstructor = wasCtor;
                break;
            }
            case SK_DestructorDecl: CheckBody(t, fcListNew(TC_), OtherBody(t, member, ((FcDestructorDecl*)member)->body), NULL, NULL, ""); break;
            case SK_PropertyDecl: {
                FcPropertyDecl* p = (FcPropertyDecl*)member;
                if (p->getter) CheckBody(t, fcListNew(TC_), OtherBody(t, member, p->getter), Declared(t, p->type, 0, NULL), p->type, TF(t, "Property '%s'", p->name));
                if (p->setter) {
                    FcList* ps = fcListNew(TC_);
                    FcLambdaParam* value = (FcLambdaParam*)fcAlloc(TC_, sizeof *value);
                    value->name = "value"; value->type = p->type; value->arrayRanks = fcListNew(TC_);
                    fcListAdd(TC_, ps, value);
                    CheckBody(t, ps, OtherBody(t, member, p->setter), NULL, NULL, "");
                    if (!p->isStatic) {
                        FcList* lines = SetterClaimsAmbiguous(TC_, p->setter);
                        for (k = 0; k < lines->count; k++)
                            Report(t, TC_SetterClaimCode, TF(t, "The setter of '%s' passes a new value to this call only on some paths: where another path assigns 'value' to a field or property, the call does not take it - on the paths without that assignment a new value dies with the setter", p->name), FC_VALI(lines->items[k]));
                    }
                }
                break;
            }
            default: break;
        }
    }
    t->source = source;
}

static void CheckParametersTyped(FcTC* t, FcList* parameters, const char* owner, int line) {
    int i;
    for (i = 0; i < parameters->count; i++) CheckRawUnit(t, ((FcLambdaParam*)parameters->items[i])->type, ((FcLambdaParam*)parameters->items[i])->name, line);
    for (i = 0; i < parameters->count; i++) {
        FcLambdaParam* p = (FcLambdaParam*)parameters->items[i];
        if (p->type == NULL || fcTrIsInferred(p->type))
            Report(t, TC_UntypedCode, TF(t, "Parameter '%s' of '%s' has no type and is assumed to be 'any'. Please add a type (use 'any' if every type is allowed).", p->name, owner), line);
    }
}

static void CheckBody(FcTC* t, FcList* parameters, FcBlockStmt* body, const FcST* returnType, FcTypeRef* returnTypeRef, const char* what) {
    const FcST* previousReturn = t->returnType;
    FcTypeRef* previousRef = t->returnTypeRef;
    const char* previousWhat = t->returnWhat;
    FcList* narrows = NarrowsAside(t);
    int i;
    const FcStmt* previousExprReturn = t->exprReturn;
    bool previousInLambda = t->returnInLambda;
    bool previousLambdaUndefined = t->lambdaUndefined;
    t->exprReturn = NULL; t->returnInLambda = false; t->lambdaUndefined = false;
    t->returnType = returnType;
    t->returnTypeRef = returnTypeRef; t->returnWhat = what;
    for (i = 0; i < parameters->count; i++) CheckDefaultValue(t, (FcLambdaParam*)parameters->items[i]);
    Push(t);
    for (i = 0; i < parameters->count; i++) {
        FcLambdaParam* p = (FcLambdaParam*)parameters->items[i];
        const FcST* declaredParam = DeclaredOrDynamic(t, p->type, p->arrayRanks->count, NULL);
        if (p->defaultValue != NULL && !p->byRef && declaredParam->kind == STK_String) {
            FcExpr* d = p->defaultValue;
            const FcST* given = d->kind == EK_LiteralExpr && ((FcLiteralExpr*)d)->value.kind == VK_Bool ? ST_BOOL
                : d->kind == EK_LiteralExpr && ((FcLiteralExpr*)d)->value.kind == VK_Char ? ST_CHAR : LiteralType(t, d);
            const char* kind = NumberTextKind(t, given);
            if (kind)   /* TC037: every call without this argument passes it as text */
                Report(t, TC_NumberTextCode, TF(t, "A %s is the default value of parameter '%s', which is a 'string': it is passed as text - write a string (\"...\") if the text is meant", kind, p->name), d->line);
        }
        if (p->defaultValue != NULL && stIsNumber(declaredParam) && !declaredParam->raw && p->arrayRanks->count == 0 && p->type && p->type->unit == NULL) {
            const FcST* lt = LiteralType(t, p->defaultValue);
            if (!(stIsNumber(lt) && lt->unit && fcUIsUnitless(lt->unit))) declaredParam = stWithUnit(TC_, declaredParam, NULL, false);
        }
        Declare(t, p->name, MayBeUndefined(t, declaredParam));
        DeclareParam(t, p, p->type);
        if (p->type && p->type->arrayRank == 0 && p->type->pointerDepth == 1 && p->arrayRanks->count == 0) DeclarePointerType(t, p->name, p->type);
    }
    if (t->baseArgs) { FcList* baseArgs = t->baseArgs; t->baseArgs = NULL; CheckBaseArgs(t, baseArgs, t->baseArgsLine); NoteRefArgs(t, "#new", baseArgs); }
    for (i = 0; i < body->statements->count; i++) { KillStmt(t, (FcStmt*)body->statements->items[i]); Check(t, (FcStmt*)body->statements->items[i]); }
    Pop(t);
    t->returnType = previousReturn;
    t->exprReturn = previousExprReturn; t->returnInLambda = previousInLambda; t->lambdaUndefined = previousLambdaUndefined;
    t->returnTypeRef = previousRef; t->returnWhat = previousWhat;
    NarrowsBack(t, narrows);
}

/* ---- expressions ---- */
static void MarkFloatTarget(FcExpr* e) {
    switch (e->kind) {
        case EK_BinaryExpr: {
            FcBinaryExpr* b = (FcBinaryExpr*)e;
            if (b->op == BOP_Power) b->floatPower = true;
            else if (b->op == BOP_Add || b->op == BOP_Sub || b->op == BOP_Mul || b->op == BOP_Div || b->op == BOP_Mod) { MarkFloatTarget(b->left); MarkFloatTarget(b->right); }
            break;
        }
        case EK_UnaryExpr: if (((FcUnaryExpr*)e)->op == UOP_Negate) MarkFloatTarget(((FcUnaryExpr*)e)->operand); break;
        case EK_CatchExpr: MarkFloatTarget(((FcCatchExpr*)e)->operand); break;
        case EK_ConditionalExpr: MarkFloatTarget(((FcConditionalExpr*)e)->then); MarkFloatTarget(((FcConditionalExpr*)e)->otherwise); break;
        default: break;
    }
}

static bool HasUntypedParam(const FcLambdaExpr* lam) {
    int i;
    for (i = 0; lam->params != NULL && i < lam->params->count; i++) if (((const FcLambdaParam*)lam->params->items[i])->type == NULL) return true;
    return false;
}
/* the lambda type of the elements a literal goes to (`int lambda<int> a[] = [x => 1]`, an `IEnumerable<int lambda<int>>`), at any depth an array of them; NULL: another target */
static const FcST* LambdaElementOf(const FcST* target) {
    const FcST* element = target == NULL ? NULL : target->kind == STK_Array ? target->element
        : target->kind == STK_Class && target->args && target->args->count == 1 && (streq0(target->cls, "IEnumerable") || streq0(target->cls, "IReadOnlyList")) ? (const FcST*)target->args->items[0] : NULL;
    const FcST* leaf = element;
    while (leaf != NULL && leaf->kind == STK_Array) leaf = leaf->element;
    return leaf != NULL && leaf->kind == STK_Lambda ? element : NULL;
}
static const FcST* InferExpected(FcTC* t, FcExpr* expr, const FcST* expected) {
    FcExpr* asking = expr;
    AnyUnitTaken(t, expr, TakesAnyUnit(expected));
    if (expected && expected->kind == STK_Float) MarkFloatTarget(expr);
    if (expr->kind == EK_LambdaExpr) { t->lambdaToTarget = true; return InferLambda(t, (FcLambdaExpr*)expr, expected); }
    if (expr->kind == EK_ArrayLiteralExpr) { t->literalFor = expr; t->literalElement = LambdaElementOf(expected); }
    if (expr->kind == EK_MemberExpr || expr->kind == EK_IdentifierExpr) { t->methodRefFor = expr; t->methodRefTarget = expected; }
    if (expr->kind == EK_CatchExpr) { t->catchFor = expr; t->catchTarget = expected; }
    while (asking->kind == EK_UnaryExpr && ((FcUnaryExpr*)asking)->op == UOP_Negate) asking = ((FcUnaryExpr*)asking)->operand;
    if (expected && (asking->kind == EK_UnitCoerceExpr || asking->kind == EK_TypeCoerceExpr || (asking->kind == EK_UnaryExpr && ((FcUnaryExpr*)asking)->typedCopy))) {
        FcExpr* previousExpr = t->declaredFor;
        const FcST* previousTarget = t->declaredTarget;
        const FcST* r;
        t->declaredFor = asking; t->declaredTarget = expected;
        r = Infer(t, expr);
        t->declaredFor = previousExpr; t->declaredTarget = previousTarget;
        return r;
    }
    return Infer(t, expr);
}

/* ---- conversions from the context ---- */
static const FcST* UnitResult(FcTC* t, const FcST* operand, const FcU* target, bool relabel) {
    const FcU* from;
    if (!stIsNumber(operand)) return ST_DYNAMIC;
    if (relabel || operand->kind == STK_Float) return stWithUnit(TC_, operand, target, false);
    from = operand->unit;
    if (from && !operand->unitIsDimension && (fcUEquals(from, target) || (fcUCompatible(from, target) && !(fcUIsUnitless(target) && !fcUIsUnitless(from))))) return stWithUnit(TC_, operand, target, false);
    return ST_NUMBER;
}
/* TC053: `:` into a unit of another dimension - allowed (a cast: the number in the base unit gets the target unit, SPEC 3.1), but a warning (DECISIONS
 * Nachtrag 21.12.2026 (4)). Not for `::` (relabels), a value without a unit (`7:s` attaches one), the target `unitless` (calculates the dimension out) or a
 * value whose unit is not known here (`any`: the run time converts) */
static void CheckCrossDimension(FcTC* t, const FcST* operand, const FcU* target, const char* form, const char* relabelForm, int line) {
    const FcU* from = stIsNumber(operand) ? operand->unit : NULL;
    if (from == NULL || target == NULL || fcUIsUnitless(from) || fcUIsUnitless(target) || fcUCompatible(from, target)) return;
    Report(t, TC_CrossDimensionCode, TF(t, "%s converts a value in '%s' into '%s', another dimension: ':' takes the number in the base unit and gives it the unit '%s' ('5kg:cm' is '5000cm') - to give the number the unit as it is, relabel it: %s",
        form, UnitText(t, from), UnitText(t, target), UnitText(t, target), relabelForm), line);
}
static const FcST* ExplicitUnitResult(FcTC* t, const FcST* operand, const char* targetName, bool relabel, int line) {
    const FcU* target;
    const FcU* from;
    if (!stIsNumber(operand)) return ST_DYNAMIC;
    target = fcUParse(TC_, targetName);
    from = operand->unit;
    if (!relabel) CheckCrossDimension(t, operand, target, TF(t, "':%s'", targetName), TF(t, "'::%s'", targetName), line);
    if (!relabel && operand->kind == STK_Int && from && !fcUEquals(from, target) && fcUCompatible(from, target) && fcUIsLinear(from) && fcUIsLinear(target) && fcUConversionFactorTo(from, target) < 1)
        Report(t, TC_UnitLossCode, TF(t, "A whole number in '%s' converted into '%s' may lose its fraction (convert a float: 'x!float:%s')", UnitText(t, from), UnitText(t, target), targetName), line);
    if (!relabel && operand->kind == STK_Int && (operand->unit == NULL || operand->unitIsDimension) && !fcUIsUnitless(target)) return stWithUnit(TC_, operand, target, false);
    return UnitResult(t, operand, target, relabel);
}
static const FcST* ExplicitTypeResult(FcTC* t, const FcST* operand, int keyword, bool isUnsigned) {
    /* (the number of a char, a bool or an enum has no unit) */
    const FcU* operandUnit = stIsNumber(operand) ? operand->unit : operand->kind == STK_Char || operand->kind == STK_Bool || operand->kind == STK_Enum ? FC_UNITLESS : NULL;
    bool dimension = stIsNumber(operand) && operand->unitIsDimension;
    if (stIsNumber(operand) && operand->anyUnit && !isUnsigned && (keyword == TT_KwInt || keyword == TT_KwFloat)) return stWithAnyUnit(TC_, keyword == TT_KwInt ? ST_INT : ST_FLOAT);
    switch (keyword) {
        case TT_KwWord: return ST_WORD;
        case TT_KwInt: return isUnsigned ? stWithUnit(TC_, ST_INT, FC_UNITLESS, false) : stWithUnit(TC_, ST_INT, operandUnit, dimension);
        case TT_KwFloat: return stWithUnit(TC_, ST_FLOAT, operandUnit, dimension);
        case TT_KwBool: return ST_BOOL;
        case TT_KwChar: return ST_CHAR;
        case TT_KwString: return ST_STRING;
        default: return ST_DYNAMIC;
    }
}
static void NoConversion(FcTC* t, const FcST* operand, const char* to, int line) {
    ReportError(t, TC_ImpossibleCastCode, TF(t, "A value of type '%s' is never converted to '%s' by '!': the conversion always fails at run time%s", S_(t, operand), to,
        streq0(to, "string") ? " - the text of a value is '\"\" + x' or 'x.ToString()'" : ""), line);
}
/* `x!int` of a value that may be undefined is undefined too (it stays undefined into every value type): the result is never undefined only where
 * the operand is not - a value that is defined, a literal (not `undefined`) */
static const FcST* CoercedNull(FcTC* t, FcExpr* operandExpr, FcNull operandNull, const FcST* result) {
    if (!stIsValueKind(result) && result->kind != STK_String) return result;
    if (operandExpr->kind == EK_LiteralExpr && ((FcLiteralExpr*)operandExpr)->value.kind != VK_Undefined) return stWithNull(TC_, result, NUL_Defined);
    if (operandNull == NUL_Defined || operandNull == NUL_Inferred || operandNull == NUL_MayBeUndefined) return stWithNull(TC_, result, operandNull);
    return result;
}
static const FcST* InferCoercionOperand(FcTC* t, const FcCoercionInfo* info, int line, FcNull* innerNull) {
    const FcST* type = Infer(t, info->inner);
    *innerNull = type->nul;
    if (info->explicitType >= 0) type = ExplicitTypeResult(t, type, info->explicitType, false);
    if (info->explicitUnit) type = ExplicitUnitResult(t, type, info->explicitUnit, false, line);
    return type;
}
/* AutoTypeResult: the type, the plan (FixedCoercion) and whether the compiler can emit it without looking at the anchor */
static const FcST* AutoTypeResult(FcTC* t, const FcST* operand, const FcST* target, bool declared, int line, bool* known, FcFixedCoercion* plan) {
    const FcU* unit = stIsNumber(operand) ? operand->unit : (operand->kind == STK_Enum || operand->kind == STK_Char || operand->kind == STK_Word) ? FC_UNITLESS : NULL;
    bool dimensionOnly = stIsNumber(operand) && operand->unitIsDimension;
    bool neverNumber = operand->kind == STK_Bool || operand->kind == STK_String || operand->kind == STK_Class || operand->kind == STK_Object || operand->kind == STK_Array || operand->kind == STK_Lambda;
#define IMPOSSIBLE(to) Report(t, TC_ImpossibleCastCode, TF(t, "A value of type '%s' is never converted to '%s' by '!': the conversion always fails at run time", S_(t, operand), to), line)
    *known = true;
    plan->type = -1; plan->toWord = false; plan->unit = NULL; plan->unitv = NULL;
    switch (target->kind) {
        case STK_Float:
            if (neverNumber && operand->nul == NUL_Defined) IMPOSSIBLE("float");
            plan->type = TAG_Float;
            return stWithUnit(TC_, ST_FLOAT, unit, dimensionOnly);
        case STK_Enum:
            if (declared) break;
            /* FALLTHROUGH */
        case STK_Int: {
            FcST* result;
            if (neverNumber && operand->nul == NUL_Defined) IMPOSSIBLE("int");
            result = stCopy(TC_, ST_INT);
            result->wide = operand->kind == STK_Int ? operand->wide : 0;
            *known = declared || operand->kind == STK_Float || operand->kind == STK_Char || operand->kind == STK_Enum || operand->kind == STK_Word || operand->kind == STK_Undefined
                || (operand->kind == STK_Int && operand->wide == 0) || neverNumber;
            plan->type = TAG_Int;
            return stWithUnit(TC_, result, unit, dimensionOnly);
        }
        case STK_Word: plan->toWord = true; return ST_WORD;
        case STK_Char:
            if (neverNumber && operand->nul == NUL_Defined) IMPOSSIBLE("char");
            plan->type = TAG_Char;
            return ST_CHAR;
        case STK_Bool:
            if (declared) break;
            if (!stIsDynamic(operand) && operand->kind != STK_Bool) NoConversion(t, operand, "bool", line);
            plan->type = TAG_Bool;
            return ST_BOOL;
        case STK_String:
            if (declared) break;
            if (!stIsDynamic(operand) && operand->kind != STK_String) NoConversion(t, operand, "string", line);
            plan->type = TAG_String;
            return ST_STRING;
        default: break;
    }
#undef IMPOSSIBLE
    *known = false;
    return declared ? operand : ST_DYNAMIC;
}
static const FcST* AutoCoercionResult(FcTC* t, FcExpr* expr, const FcCoercionInfo* info, const FcST* operand, const FcST* target, bool declared, bool fix) {
    const FcST* type = operand;
    FcFixedCoercion plan;
    bool known = target != NULL && fix;
    plan.type = -1; plan.toWord = false; plan.unit = NULL; plan.unitv = NULL;
    if (ciTypeIsAuto(info) && target != NULL) {
        bool typeKnown;
        FcFixedCoercion typePlan;
        type = AutoTypeResult(t, type, target, declared, expr->line, &typeKnown, &typePlan);
        if (declared && !typeKnown) { typePlan.type = -1; typePlan.toWord = false; typePlan.unit = NULL; typePlan.unitv = NULL; }
        else known = known && typeKnown;
        plan = typePlan;
    }
    if (ciUnitIsAuto(info)) {
        const FcU* unit;
        if (target == NULL) unit = FC_UNITLESS;
        else if (stIsNumber(target)) unit = target->unit != NULL && !target->unitIsDimension ? target->unit : declared ? FC_UNITLESS : NULL;
        else unit = declared || target->kind == STK_Enum || target->kind == STK_Bool || target->kind == STK_Char || target->kind == STK_String || target->kind == STK_Word ? FC_UNITLESS : NULL;
        if (unit == NULL) {
            known = false;
            type = type->kind == STK_Float || (info->relabelAuto && stIsNumber(type)) ? stWithUnit(TC_, type, NULL, false) : ST_DYNAMIC;
        } else {
            const FcU* from = type->unit;
            if (!info->relabelAuto) CheckCrossDimension(t, type, unit, declared ? "':' to the unit of the declaration" : "':' to the unit of the other operand", TF(t, "'x::%s'", UnitText(t, unit)), expr->line);
            if (!info->relabelAuto && type->kind == STK_Int && from && !type->unitIsDimension && !fcUEquals(from, unit) && fcUCompatible(from, unit)
                && fcUIsLinear(from) && fcUIsLinear(unit) && !fcUIsUnitless(unit) && fcUConversionFactorTo(from, unit) < 1)
                Report(t, TC_UnitLossCode, TF(t, "A whole number in '%s' converted into '%s' may lose its fraction (convert it as a float: 'x:!' next to a float, or 'x!float:')", UnitText(t, from), UnitText(t, unit)), expr->line);
            type = UnitResult(t, type, unit, info->relabelAuto);
            plan.unitv = unit;
        }
    }
    /* FixCoercion */
    if (known) { FcFixedCoercion* p = (FcFixedCoercion*)fcAlloc(TC_, sizeof *p); *p = plan; fcDictPut(t->rr->fixedCoercions, expr, p); }
    else fcDictRemove(t->rr->fixedCoercions, expr);
    return type;
}
static const FcST* InferAutoCoercion(FcTC* t, FcExpr* expr, const FcCoercionInfo* info) {
    FcNull innerNull;
    const FcST* operand = InferCoercionOperand(t, info, expr->line, &innerNull);
    if (expr == t->declaredFor && t->declaredTarget) {
        const FcST* target = t->declaredTarget;
        bool typeContext = ciTypeIsAuto(info) && (target->kind == STK_Int || target->kind == STK_Float || target->kind == STK_Char || target->kind == STK_Word);
        bool unitContext = ciUnitIsAuto(info) && stIsNumber(target) && target->unit != NULL && !target->unitIsDimension;
        if (typeContext || unitContext) return CoercedNull(t, info->inner, innerNull, AutoCoercionResult(t, expr, info, operand, target, true, true));
    }
    return CoercedNull(t, info->inner, innerNull, AutoCoercionResult(t, expr, info, operand, NULL, false, false));
}

static const FcST* InferCore(FcTC* t, FcExpr* expr);
static const FcST* CatchVariableType(FcTC* t, FcTypeRef* typeRef, int line);
/* `catch expr` (SPEC 7.7): the type of expr, or undefined. What the operand proves or assigns holds behind it only as behind a `try` block: it may have thrown
 * before. */
static const FcST* InferCatch(FcTC* t, FcCatchExpr* ce) {
    const FcST* expected = t->catchFor == (FcExpr*)ce ? t->catchTarget : NULL;
    const FcST* type;
    int mark = NarrowMark(t), k;
    t->catchFor = NULL;
    if (ce->typeRef != NULL) CatchVariableType(t, ce->typeRef, ce->h.line);
    type = expected != NULL ? InferExpected(t, ce->operand, expected) : Infer(t, ce->operand);
    PopFacts(t, mark);
    if (t->narrows)   /* (the unit of a variable that the operand gives another number: the one or the other) */
        for (k = 0; k < t->narrows->count; k++) {
            FcTcNarrow* n = (FcTcNarrow*)t->narrows->items[k];
            if (n->flow && !n->off && FlowEnds(t, NULL, ce->operand, n->name)) n->off = true;
        }
    if (type->kind == STK_Lambda && type->resultProven) { FcST* r = stCopy(TC_, type); r->resultProven = false; type = r; }
    return stWithNull(TC_, type, NUL_MayBeUndefined);
}
/* the width of a type for `int.Bits` / `x.Bits` */
static int BitsOfType(FcTC* t, const char* baseName, int width) {
    if (streq0(baseName, "int")) return width != FC_NULL_INT ? width : t->programIntWidth;
    if (streq0(baseName, "float")) return width != FC_NULL_INT ? width : t->programFloatWidth;
    if (streq0(baseName, "byte")) return 8;
    if (streq0(baseName, "char")) return 16;
    if (streq0(baseName, "bool")) return 1;
    return t->programWordWidth;
}
static const FcST* InferWithNull(FcTC* t, FcExpr* expr);
static void fcNoteExprType(FcTC* t, FcExpr* expr, const FcST* type);
static void NoteWide(FcTC* t, FcExpr* expr, const FcST* type);
/* (a value whose inference reported an error - an unknown member, a wrong call - is not reported once more for having no type: CheckDynamicAssignable) */
static bool ErrorSince(FcTC* t, int from) {
    for (int i = from; i < t->diagnostics->count; i++) if (((FcDiagnostic*)t->diagnostics->items[i])->severity == FC_SEV_ERROR) return true;
    return false;
}
static const FcST* stSilent(FcTC* t, const FcST* type) { FcST* r; if (type->silent) return type; r = stCopy(TC_, type); r->silent = true; return r; }
/* The calls whose result nothing uses: the expression of a statement - and through `a ? f() : g()`, `ok && f()`, `x?.F()`, `try f()` the calls that are
 * its value. */
static void MarkUnusedCalls(FcTC* t, FcExpr* e) {
    if (e == NULL) return;
    if (t->unusedCalls == NULL) t->unusedCalls = fcDictNew(TC_, FC_KEY_PTR);
    fcSetAdd(t->unusedCalls, e);
    if (e->kind == EK_ConditionalExpr) { MarkUnusedCalls(t, ((FcConditionalExpr*)e)->then); MarkUnusedCalls(t, ((FcConditionalExpr*)e)->otherwise); }
    else if (e->kind == EK_BinaryExpr && (((FcBinaryExpr*)e)->op == BOP_And || ((FcBinaryExpr*)e)->op == BOP_Or)) MarkUnusedCalls(t, ((FcBinaryExpr*)e)->right);
    else if (e->kind == EK_ConditionalAccessExpr) MarkUnusedCalls(t, ((FcConditionalAccessExpr*)e)->inner);
    else if (e->kind == EK_TryCallExpr) MarkUnusedCalls(t, ((FcTryCallExpr*)e)->call);
    else if (e->kind == EK_CatchExpr) MarkUnusedCalls(t, ((FcCatchExpr*)e)->operand);
}
/* A call that gives nothing - a method declared `undefined`, a lambda of a type `undefined lambda<...>` - where a value stands (an argument, an operand,
 * an initializer, a condition, an interpolation, `return f()` of a method with a result): the value there is `undefined` (DECISIONS Nachtrag
 * 22.12.2026 (3): "Ja, da sollten wir warnen. Der wert ist dann undefined."). TC019 as `var r = f()`: a warning in lax mode, an error in strict mode. */
static void ReportNothingUsed(FcTC* t, FcExpr* expr, const FcST* result) {
    FcCallExpr* c = (FcCallExpr*)expr;
    const char* name;
    bool lambda;
    if (expr->kind != EK_CallExpr || t->treeTypes != NULL || (c->awaited && c->callee->kind == EK_MemberExpr)) return;
    lambda = t->rr->discardedResults != NULL && fcDictHas(t->rr->discardedResults, expr);
    if (!lambda && result->kind != STK_Undefined) return;
    if (t->unusedCalls != NULL && fcDictHas(t->unusedCalls, expr)) return;
    if (t->nothingReported == NULL) t->nothingReported = fcDictNew(TC_, FC_KEY_PTR);
    if (fcDictHas(t->nothingReported, expr)) return;
    fcSetAdd(t->nothingReported, expr);
    name = fcCalleeName(c->callee);
    if (name == NULL) name = "the call";
    Report(t, TC_UntypedVarCode, lambda
        ? TF(t, "'%s(...)' gives nothing - '%s' is an 'undefined lambda': the value here is 'undefined'. Call it as a statement, or give the lambda type the result it gives ('int lambda<...>')", name, name)
        : TF(t, "'%s(...)' gives nothing - '%s' is declared 'undefined': the value here is 'undefined'. Call it as a statement, or give '%s' the type of its result", name, name, name),
        t->interpolationLine > 0 ? t->interpolationLine : expr->line);
}
static const FcST* Infer(FcTC* t, FcExpr* expr) {
    int before = t->diagnostics->count;
    const FcST* result = InferWithNull(t, expr);
    if (expr->kind == EK_CallExpr) ReportNothingUsed(t, expr, result);
    if (result->kind == STK_Dynamic && !result->silent && ErrorSince(t, before)) result = stSilent(t, result);
    fcNoteExprType(t, expr, result);
    if (stIsValueKind(result) || result->kind == STK_String || result->kind == STK_Undefined) fcDictPut(&t->numberTypes, expr, (void*)result);   /* (NumberRange, LiteralValuesFit) */
    return result;
}
static const FcST* InferWithNull(FcTC* t, FcExpr* expr) {
    const FcST* type = InferCore(t, expr);
    if (t->treeTypes) fcDictPut(t->treeTypes, expr, (void*)S_(t, type));
    switch (expr->kind) {
        case EK_LiteralExpr:
            if (((FcLiteralExpr*)expr)->value.kind == VK_Undefined) return stWithNull(TC_, type, NUL_MayBeUndefined);
            return stIsValueKind(type) ? stWithNull(TC_, type, NUL_Defined) : type;
        case EK_UnaryExpr: {
            FcUnaryOp op = ((FcUnaryExpr*)expr)->op;
            if (op == UOP_Trust && type->kind != STK_Undefined) return stWithNull(TC_, type, NUL_Defined);
            if (op == UOP_LogicalNot && type->kind == STK_Bool) return type;   /* (as defined as its operand: LogicNull) */
            if ((op == UOP_Negate || op == UOP_LogicalNot || op == UOP_BitNot || op == UOP_Trust) && stIsValueKind(type)) return stWithNull(TC_, type, NUL_Defined);
            return type;
        }
        case EK_BinaryExpr: {
            /* (`&&`, `||`, `==`, `!=` built in: as defined as InferBinary says - LogicNull, EqualityIsDefined; a case of a switch never is undefined) */
            FcBinaryOp bop = ((FcBinaryExpr*)expr)->op;
            if (type->kind == STK_Bool && (bop == BOP_And || bop == BOP_Or || ((bop == BOP_Eq || bop == BOP_NotEq) && !((FcBinaryExpr*)expr)->caseTest))) return type;
            return stIsValueKind(type) ? stWithNull(TC_, type, NUL_Defined) : type;
        }
        case EK_IncDecExpr: case EK_IsOfExpr: case EK_IsInExpr: case EK_IsFromExpr:
            return stIsValueKind(type) ? stWithNull(TC_, type, NUL_Defined) : type;
        default: return type;
    }
}

static const FcST* InferUnary(FcTC* t, FcUnaryExpr* u);
#define TC_TypedCopyCode "TC050"
#define TC_CutCode "TC051"
static const FcST* InferCutFromTarget(FcTC* t, FcTypeCoerceExpr* tc);
static void NoteVarWidth(FcTC* t, FcExpr* variable, const FcST* type, const FcST* value, FcExpr* key, bool cut);
static bool LambdaCastFromTarget(const FcTypeRef* tr);
static const FcST* InferLambdaCast(FcTC* t, FcTypeCoerceExpr* tc, const FcST* operand);
static const FcST* InferBinary(FcTC* t, FcBinaryExpr* b);
static const FcST* InferAssign(FcTC* t, FcAssignExpr* a);
static const FcST* InferMember(FcTC* t, FcMemberExpr* m, FcMemberUse use);
static const FcST* InferIndex(FcTC* t, FcIndexExpr* ix);
static const FcST* IndexKeyType(FcTC* t, const FcST* target, FcExpr* index, const char* accessor, int argc);
static const FcST* InferCall(FcTC* t, FcCallExpr* c);
static const FcST* InferNew(FcTC* t, FcNewExpr* n);
static const FcST* InferMap(FcTC* t, FcUnaryExpr* u, const FcST* operand);
static const FcST* InferConditionalAccess(FcTC* t, FcConditionalAccessExpr* access);
static const FcST* InferWith(FcTC* t, FcWithExpr* with);
static void CheckImplicitThisAccess(FcTC* t, FcIdentifierExpr* id, FcMemberUse use);
static const FcST* InferNameMethodRef(FcTC* t, FcIdentifierExpr* id);
static void CheckCast(FcTC* t, const FcST* operand, const FcST* target, int line);
static void CheckSizeKind(FcTC* t, const FcST* size, const char* what, int line);

/* ---- An array literal without a typed target is an array of its elements' type, a defined one when every element is a defined value
 * (docs/spec/DEFINED_LITERALS.md section 2; with a typed target the target decides - LiteralTakesTarget) ---- */
/* the element type the run time types the literal with; NULL: none (it stays an array without an element type, as before) - a mixed literal, `any`, a
 * lambda, an array, a word; numbers whose unit is not known here or differs (a typed array converts or refuses them), a width wider than the program's */
static FcTypeRef* LiteralElementRef(FcTC* t, const FcST* joined, FcList* types) {
    FcST* e;
    const FcU* unit = NULL;
    int i;
    if (joined == NULL || joined->typeParam != NULL) return NULL;
    switch (joined->kind) {
        case STK_Int: case STK_Float:
            for (i = 0; i < types->count; i++) {
                const FcST* x = (const FcST*)types->items[i];
                if (x->kind == STK_Undefined) continue;
                if (!stIsNumber(x) || x->unit == NULL || x->unitIsDimension || x->wide != 0 || x->anyUnit) return NULL;
                if (unit == NULL) unit = x->unit;
                else if (!fcUEquals(unit, x->unit)) return NULL;
            }
            if (unit == NULL) return NULL;
            e = stCopy(TC_, joined);
            e->raw = false; e->bits = 0; e->wide = 0; e->unit = unit; e->unitIsDimension = false; e->anyUnit = false; e->nul = NUL_Unknown; e->pin = NULL;
            return ContextParamType(t, e);
        case STK_Bool: case STK_Char: case STK_String: case STK_Enum:
            e = stCopy(TC_, joined); e->nul = NUL_Unknown; e->pin = NULL;
            return ContextParamType(t, e);
        case STK_Class:
            if (joined->cls == NULL || streq0(joined->cls, "LambdaExpression")) return NULL;
            e = stCopy(TC_, joined); e->nul = NUL_Unknown; e->pin = NULL;
            return ContextParamType(t, e);
        default: return NULL;
    }
}
static bool LeafIsFloat(const FcST* s) { while (s->kind == STK_Array && s->element) s = s->element; return s->kind == STK_Float; }
/* The finest unit of the numbers of a literal, nested literals included: the unit `+` gives their sum (`Math.Sum`, `Sum()`). false: a number without a unit or
 * of another dimension among them, one whose unit is known only at run time, an element that is no number - every element keeps its unit, as before */
static bool LiteralUnitOf(FcTC* t, FcArrayLiteralExpr* al, FcList* types, const FcU** unit, bool* differ) {
    int i;
    for (i = 0; i < types->count; i++) {
        const FcST* x = (const FcST*)types->items[i];
        FcExpr* e = (FcExpr*)al->elements->items[i];
        if (x->kind == STK_Undefined) continue;
        if (e->kind == EK_ArrayLiteralExpr) {
            const FcLitArray* in = (const FcLitArray*)fcDictGet(t->rr->literalArrays, e);
            if (in == NULL || in->types == NULL || !LiteralUnitOf(t, (FcArrayLiteralExpr*)e, in->types, unit, differ)) return false;
            continue;
        }
        if (!stIsNumber(x) || x->raw || x->unit == NULL || x->unitIsDimension || x->anyUnit || fcUIsUnitless(x->unit)) return false;
        if (*unit == NULL) *unit = x->unit;
        else if (!fcUEquals(*unit, x->unit)) {
            if (!fcUCompatible(*unit, x->unit)) return false;
            *unit = fcUFiner(*unit, x->unit);
            *differ = true;
        }
    }
    return true;
}
static const FcST* LiteralArrayType(FcTC* t, FcArrayLiteralExpr* al, FcList* types, const FcST* joined);
/* the elements of a literal in the finest unit: their types */
static FcList* LiteralTypesIn(FcTC* t, FcArrayLiteralExpr* al, FcList* types, const FcU* unit) {
    FcList* r = fcListNew(TC_);
    int i;
    for (i = 0; i < types->count; i++) {
        const FcST* x = (const FcST*)types->items[i];
        FcExpr* e = (FcExpr*)al->elements->items[i];
        if (e->kind == EK_ArrayLiteralExpr) {
            FcArrayLiteralExpr* inner = (FcArrayLiteralExpr*)e;
            FcLitArray* in = (FcLitArray*)fcDictGet(t->rr->literalArrays, e);
            FcList* own = LiteralTypesIn(t, inner, in->types, unit);
            const FcST* j = Join(t, own, e);
            if (in->unit == NULL) fcListAdd(TC_, t->unitLits, e);
            in->unit = unit; in->floats = LeafIsFloat(j);
            if (in->own != NULL) { FcTypeRef* ref = LiteralElementRef(t, j, own); if (in->element != NULL) in->element = ref; in->own = ref; }
            x = LiteralArrayType(t, inner, own, stIsNumber(j) ? stWithUnit(TC_, j, unit, false) : j);
        } else if (stIsNumber(x)) x = stWithUnit(TC_, x, unit, false);
        fcListAdd(TC_, r, (void*)x);
    }
    return r;
}
/* the end of the check: a literal no target took over is made in the finest unit - each element is converted like a value for a declaration in that unit
 * (rr->unitChecks: an OverflowException where a whole number does not fit). A constant is reported here: one that does not fit, one that loses its fraction. */
static void LiteralUnitsFinish(FcTC* t) {
    double max = t->programIntWidth > 0 && t->programIntWidth < 64 ? ldexp(1.0, t->programIntWidth - 1) - 1 : 9.2e18;   /* (fire_rt.h adaptToUnit) */
    int i, k, previous = t->source;
    for (i = 0; i < t->unitLits->count; i++) {
        FcArrayLiteralExpr* al = (FcArrayLiteralExpr*)t->unitLits->items[i];
        const FcLitArray* lit = (const FcLitArray*)fcDictGet(t->rr->literalArrays, al);
        const char* demand;
        if (lit == NULL || !lit->convert || lit->unit == NULL || (demand = DemandTextOf(t, lit->unit)) == NULL) continue;
        t->source = lit->source;
        for (k = 0; k < lit->types->count; k++) {   /* (a whole number beside a float is converted as a float: `[1.5m, 50cm]` is a float array) */
            const FcST* x = (const FcST*)lit->types->items[k];
            FcExpr* e = (FcExpr*)al->elements->items[k];
            double lo, hi;
            if (e->kind == EK_ArrayLiteralExpr || !stIsNumber(x) || fcUEquals(x->unit, lit->unit)) continue;
            fcDictPut(t->rr->unitChecks, e, (void*)(lit->floats ? TF(t, "#%s", demand) : demand));
            if (x->kind != STK_Int || lit->floats || !fcUIsLinear(x->unit) || !fcUIsLinear(lit->unit) || (e->kind != EK_LiteralExpr && e->kind != EK_UnaryExpr) || !NumberRange(t, e, &lo, &hi, 0) || lo != hi) continue;
            if (fabs(lo * fcUConversionFactorTo(x->unit, lit->unit)) > max)
                ReportError(t, TC_AssignCode, TF(t, "Element %d of the array literal does not fit an 'int' in '%s', the finest unit of the elements (it is in '%s'): write floats, or a type with a unit ('int:%s a[] = [...]')",
                    k + 1, UnitText(t, lit->unit), UnitText(t, x->unit), UnitText(t, x->unit)), lit->line);
            else if (UnitLoss(t, x, lit->unit, e) == 1) ReportUnitLoss(t, x->unit, lit->unit, k + 1, lit->line);
        }
    }
    t->source = previous;
}
/* a literal of numbers the run time gives no element type only because a unit is not known here (`[u!int]`): as a type argument it is the array type with the unit
 * of its first element (SPEC 5.8) */
static bool LiteralUnitOpen(const FcST* joined, const FcList* types) {
    const FcU* unit = NULL;
    int i;
    if (joined == NULL || !stIsNumber(joined) || joined->raw) return false;
    for (i = 0; i < types->count; i++) {
        const FcST* x = (const FcST*)types->items[i];
        if (x->kind == STK_Undefined) continue;
        if (!stIsNumber(x) || x->raw || x->wide != 0) return false;
        if (x->unit == NULL || x->unitIsDimension) continue;
        if (unit != NULL && !fcUEquals(unit, x->unit)) return false;
        unit = x->unit;
    }
    return true;
}
static const FcST* LiteralArrayType(FcTC* t, FcArrayLiteralExpr* al, FcList* types, const FcST* joined) {
    FcLitArray* lit = (FcLitArray*)fcDictGet(t->rr->literalArrays, al);
    FcST* element;
    FcST* r;
    int i;
    if (lit == NULL) {
        FcTypeRef* ref = al->elements->count > 0 ? LiteralElementRef(t, joined, types) : NULL;
        lit = (FcLitArray*)fcAlloc(TC_, sizeof *lit);
        memset(lit, 0, sizeof *lit);
        lit->own = ref; lit->element = ref; lit->defined = ref != NULL;
        lit->types = types; lit->convert = true; lit->line = al->h.line; lit->source = t->source;
        for (i = 0; i < al->elements->count && lit->defined; i++) {
            FcVarPin* on;
            if (!CertainlyDefined((const FcST*)types->items[i], (FcExpr*)al->elements->items[i], &on)) lit->defined = false;
            else if (on != NULL) {   /* (as defined as the `var` it reads) */
                FcPinSite* site = (FcPinSite*)fcAlloc(TC_, sizeof *site);
                memset(site, 0, sizeof *site);
                site->kind = PIN_Lit; site->whenFlipped = true; site->ptr = lit;
                fcListAdd(TC_, on->sites, site);
            }
        }
        fcDictPut(t->rr->literalArrays, al, lit);
    }
    if (lit->own == NULL || RelOpen(joined)) { r = (FcST*)stArrayOf(TC_, joined); r->literal = LiteralUnitOpen(joined, types) ? 3 : 2; return r; }
    element = stCopy(TC_, joined);
    element->nul = lit->defined ? NUL_Defined : NUL_Unknown;
    element->pin = NULL;
    r = (FcST*)stArrayOf(TC_, element);
    r->literal = 1;
    return r;
}

static const FcST* InferCore(FcTC* t, FcExpr* expr) {
    int i;
    switch (expr->kind) {
        case EK_TypeBitsExpr:
            fcDictPut(t->rr->bitsOf, expr, FC_IVAL(BitsOfType(t, ((FcTypeBitsExpr*)expr)->baseName, ((FcTypeBitsExpr*)expr)->width) + 1));
            return stWithNull(TC_, stWithUnit(TC_, ST_INT, FC_UNITLESS, false), NUL_Defined);
        case EK_LiteralExpr: {
            FcValue* v = &((FcLiteralExpr*)expr)->value;
            switch (v->kind) {
                case VK_Bool: return ST_BOOL;
                case VK_Int: BigLiteral(t, (FcLiteralExpr*)expr); return LiteralIntType(t, v, false);
                case VK_Float: return stWithUnit(TC_, ST_FLOAT, fcLiteralUnit(t, v), false);
                case VK_Char: return ST_CHAR;
                case VK_String: { int n = fc8Units(v->s); TooLong(t, expr, n, "A text", "characters", expr->line); if (n > 0 && n < 128) fcSetAdd(&t->stringLiterals, v->s); return ST_STRING; }
                case VK_Undefined: return ST_UNDEFINED;
            }
            return ST_DYNAMIC;
        }
        case EK_IdentifierExpr: {
            const FcST* reference = InferNameMethodRef(t, (FcIdentifierExpr*)expr);   /* (a bare method name: a method reference - SPEC 4.2.2) */
            if (reference != NULL) return reference;
            fcSetAdd(&t->unseenNames, ((FcIdentifierExpr*)expr)->name);
            CheckImplicitThisAccess(t, (FcIdentifierExpr*)expr, MU_Read);
            return LookupRead(t, ((FcIdentifierExpr*)expr)->name, expr->line);
        }
        case EK_ThisExpr: return t->thisType ? t->thisType : (t->cls ? ThisClass(t) : ST_DYNAMIC);
        case EK_InterpolatedStringExpr: {
            FcList* parts = ((FcInterpolatedStringExpr*)expr)->parts;
            int outer = t->interpolationLine;
            t->interpolationLine = expr->line;   /* (the expressions in the text count their lines from 1) */
            for (i = 0; i < parts->count; i++) if (((FcInterpolationPart*)parts->items[i])->isExpression) InferLoose(t, ((FcInterpolationPart*)parts->items[i])->expression);
            t->interpolationLine = outer;
            return ST_STRING;
        }
        case EK_UnaryExpr: return InferUnary(t, (FcUnaryExpr*)expr);
        case EK_BinaryExpr: return InferBinary(t, (FcBinaryExpr*)expr);
        case EK_RebindExpr: Infer(t, ((FcRebindExpr*)expr)->target); return Infer(t, ((FcRebindExpr*)expr)->lambda);
        case EK_ConditionalExpr: {
            FcConditionalExpr* ce = (FcConditionalExpr*)expr;
            const FcST* thenType;
            const FcST* elseType;
            const FcST* joined;
            const FcST* cond;
            FcNull n;
            cond = CheckCondition(t, ce->condition);
            {
                FcList* facts = fcListNew(TC_);
                int mark;
                CondFacts(t, ce->condition, true, facts);
                mark = PushFacts(t, facts);
                KillExpr(t, ce->then);
                thenType = Infer(t, ce->then);
                PopFacts(t, mark);
                facts = fcListNew(TC_);
                CondFacts(t, ce->condition, false, facts);
                mark = PushFacts(t, facts);
                KillExpr(t, ce->otherwise);
                elseType = Infer(t, ce->otherwise);
                PopFacts(t, mark);
            }
            joined = JoinBranches(t, thenType, elseType, ce->then, ce->otherwise, expr);
            /* (a condition that is undefined: the result is undefined, SPEC 5.10.1 - into a `defined` target that is an error, CheckAssignableAt) */
            if (cond->nul == NUL_MayBeUndefined || cond->kind == STK_Undefined) fcSetAdd(&t->undefinedConds, expr); else fcDictRemove(&t->undefinedConds, expr);
            if (thenType->nul == NUL_MayBeUndefined || elseType->nul == NUL_MayBeUndefined || cond->nul == NUL_MayBeUndefined || cond->kind == STK_Undefined) n = NUL_MayBeUndefined;
            else if (cond->nul == NUL_Unknown || thenType->nul == NUL_Unknown || elseType->nul == NUL_Unknown) n = NUL_Unknown;
            else if (thenType->nul == NUL_Inferred || elseType->nul == NUL_Inferred) n = NUL_Inferred;
            else n = NUL_Defined;
            return stWithNull(TC_, joined, n);
        }
        case EK_AssignExpr: return InferAssign(t, (FcAssignExpr*)expr);
        case EK_MemberExpr: return InferMember(t, (FcMemberExpr*)expr, MU_Read);
        case EK_IndexExpr: return InferIndex(t, (FcIndexExpr*)expr);
        case EK_CallExpr: return InferCall(t, (FcCallExpr*)expr);
        case EK_NewExpr: return InferNew(t, (FcNewExpr*)expr);
        case EK_IncDecExpr: {
            FcIncDecExpr* inc = (FcIncDecExpr*)expr;
            const FcST* stepped;
            if (inc->target->kind == EK_IdentifierExpr) CheckImplicitThisAccess(t, (FcIdentifierExpr*)inc->target, MU_Write);
            stepped = inc->target->kind == EK_MemberExpr ? InferMember(t, (FcMemberExpr*)inc->target, MU_Write) : Infer(t, inc->target);
            if (inc->target->kind == EK_MemberExpr) NoteResumePlace(t, inc->target, inc->target, stepped);
            if (inc->target->kind == EK_IndexExpr) FrozenStore(t, (const FcST*)fcDictGet(&t->exprTypes, ((FcIndexExpr*)inc->target)->target), inc->h.line);
            if (inc->cut) inc->cutTo = stepped->kind == STK_Char ? 6 : stepped->kind == STK_Word ? 5 : stepped->kind != STK_Int ? 0 : stepped->raw ? 1 : stepped->bits == 8 ? 2 : stepped->bits == 16 ? 3 : stepped->bits == 32 ? 4 : 0;
            if (inc->cut && stepped->kind == STK_Enum) ReportError(t, TC_CutCode, TF(t, "Only a number, a word or a char can be cut: '%s' of the enum '%s' is the next entry", inc->isIncrement ? "x++" : "x--", S_(t, stepped)), expr->line);
            NoteVarWidth(t, inc->target, stepped, NULL, expr, inc->cut);
            return stepped;
        }
        case EK_LambdaExpr: return InferLambda(t, (FcLambdaExpr*)expr, NULL);
        case EK_UntilExpr: {
            FcUntilExpr* u = (FcUntilExpr*)expr;
            const FcST* awaited;
            for (i = 0; i < u->limits->count; i++) Infer(t, (FcExpr*)u->limits->items[i]);
            t->inUntil++;
            awaited = Infer(t, u->inner);
            t->inUntil--;
            return awaited;
        }
        case EK_AwaitOnExpr: {
            FcAwaitOnExpr* a = (FcAwaitOnExpr*)expr;
            FcList* types = fcListNew(TC_);
            const FcST* r;
            for (i = 0; i < a->args->count; i++) fcListAdd(TC_, types, (void*)InferLoose(t, (FcExpr*)a->args->items[i]));
            r = InferLambda(t, (FcLambdaExpr*)a->lambda, stLambdaOf(TC_, types->count, NULL, types));
            return r->kind == STK_Lambda && r->ret ? r->ret : ST_DYNAMIC;
        }
        case EK_IsOfExpr: Infer(t, ((FcIsOfExpr*)expr)->operand); return ST_BOOL;
        case EK_IsInExpr: Infer(t, ((FcIsInExpr*)expr)->operand); return ST_BOOL;
        case EK_RangeExpr: {
            FcRangeExpr* range = (FcRangeExpr*)expr;
            const FcST* from = Infer(t, range->from);
            const FcST* to = Infer(t, range->to);
            if (!stIsDynamic(from) && from->kind != STK_Int) Report(t, TC_AssignCode, TF(t, "A range goes from a whole number to a whole number, not '%s'", S_(t, from)), range->from->line);
            if (!stIsDynamic(to) && to->kind != STK_Int) Report(t, TC_AssignCode, TF(t, "A range goes from a whole number to a whole number, not '%s'", S_(t, to)), range->to->line);
            return stArrayOf(TC_, stWithUnit(TC_, ST_INT, from->kind == STK_Int ? from->unit : NULL, false));
        }
        case EK_IsFromExpr: {
            FcIsFromExpr* ifr = (FcIsFromExpr*)expr;
            const FcST* ot = Infer(t, ifr->operand);
            Infer(t, ifr->ownerExpr);
            /* `x is temporary`, `x is local`, `x is global` of a value that has no owner (a number, a bool, a char, a text, an enum value): an error where the
             * type is known - behind `any` the test is false at run time (DECISIONS, Nachtrag 22.12.2026 (4), point 2) */
            if (ifr->bare && ot && (stIsValueKind(ot) || ot->kind == STK_String || ot->kind == STK_Enum))
                ReportError(t, TC_NoOwnerCode, TF(t, "'is %s' asks who owns a value, but a value of type '%s' has no owner (only objects, arrays, buffers and lambdas have one) - the test would always be false", ifr->place, S_(t, ot)), expr->line);
            return ST_BOOL;
        }
        case EK_UnitCoerceExpr: case EK_TypeCoerceExpr: {
            FcCoercionInfo info;
            if (expr->kind == EK_TypeCoerceExpr && ((FcTypeCoerceExpr*)expr)->cut && ((FcTypeCoerceExpr*)expr)->targetTypeKeyword < 0) return InferCutFromTarget(t, (FcTypeCoerceExpr*)expr);
            info = fcAnalyzeCoercion(expr);
            if (ciRequestsAnyAuto(&info)) return InferAutoCoercion(t, expr, &info);
            if (expr->kind == EK_UnitCoerceExpr) {
                FcUnitCoerceExpr* uc = (FcUnitCoerceExpr*)expr;
                const FcST* operand = InferLoose(t, uc->operand);   /* (a cast: each value is converted) */
                if (uc->targetUnitName && !uc->relabel && stIsDynamic(operand)) CheckCrossDimension(t, FlowOperand(t, uc->operand, operand), fcUParse(TC_, uc->targetUnitName), TF(t, "':%s'", uc->targetUnitName), TF(t, "'::%s'", uc->targetUnitName), uc->h.line);
                return uc->targetUnitName ? ExplicitUnitResult(t, operand, uc->targetUnitName, uc->relabel, uc->h.line) : operand;
            } else {
                FcTypeCoerceExpr* tc = (FcTypeCoerceExpr*)expr;
                const FcST* operand = Infer(t, tc->operand);
                if (tc->targetTypeKeyword == TT_KwWord || (tc->targetTypeKeyword == TT_KwInt && tc->cut)) BigLiteralFits(t, tc->operand, false);
                if (tc->targetClass == NULL && (tc->targetTypeKeyword == TT_KwInt || tc->targetTypeKeyword == TT_KwFloat)) operand = FlowOperand(t, tc->operand, operand);
                if (tc->targetClass && LambdaCastFromTarget(tc->targetClass)) return InferLambdaCast(t, tc, operand);
                if (tc->targetClass) {
                    const FcST* castTarget = stOpenArray(TC_, DeclaredOrDynamic(t, tc->targetClass, 0, NULL));
                    CheckCast(t, operand, castTarget, tc->h.line);
                    return castTarget;
                }
                if (tc->targetTypeKeyword == TT_KwString && !stIsDynamic(operand) && operand->kind != STK_String) NoConversion(t, operand, "string", tc->h.line);
                if (tc->targetTypeKeyword == TT_KwBool && !stIsDynamic(operand) && operand->kind != STK_Bool) NoConversion(t, operand, "bool", tc->h.line);
                if (tc->targetTypeKeyword < 0) return operand;
                operand = CoercedNull(t, tc->operand, operand->nul, ExplicitTypeResult(t, operand, tc->targetTypeKeyword, tc->isUnsigned));
                if (operand->kind == STK_Int && !tc->isUnsigned && !tc->cut && tc->targetTypeKeyword == TT_KwInt) TakesPattern(t, tc->operand, tc->width > 0 ? tc->width : t->programIntWidth > 0 ? t->programIntWidth : 64, true);   /* (`0xFF202020!int[32]`) */
                if (operand->kind == STK_Int && !operand->raw && !tc->isUnsigned && t->programIntWidth > 0 && tc->width > t->programIntWidth && (tc->width == 32 || tc->width == 64)) {
                    FcST* wide = stCopy(TC_, operand);   /* (`x!int[64]` where the program's `int` is narrower: the number keeps that width, SPEC 8.2.2) */
                    wide->wide = tc->width;
                    return wide;
                }
                return operand;
            }
        }
        case EK_ArrayLiteralExpr: {
            FcList* els = ((FcArrayLiteralExpr*)expr)->elements;
            FcList* types = fcListNew(TC_);
            const FcST* wanted = t->literalFor == expr ? t->literalElement : NULL;
            t->literalFor = NULL; t->literalElement = NULL;
            TooLong(t, expr, els->count, "An array", "elements", expr->line);
            if (wanted != NULL) {   /* (lambdas take their parameters from the declaration, as one that goes to it alone; what does not fit is reported as before) */
                bool fits = els->count > 0;
                for (i = 0; i < els->count; i++) {
                    FcExpr* el = (FcExpr*)els->items[i];
                    const FcST* element = el->kind == EK_LambdaExpr && !HasUntypedParam((FcLambdaExpr*)el) ? InferLoose(t, el) : InferExpected(t, el, wanted);
                    if (element->kind != STK_Undefined && (element->kind != wanted->kind || !TypeFits(t, element, wanted))) fits = false;
                    fcListAdd(TC_, types, (void*)element);
                }
                return LiteralArrayType(t, (FcArrayLiteralExpr*)expr, types, fits ? wanted : Join(t, types, expr));
            }
            for (i = 0; i < els->count; i++) fcListAdd(TC_, types, (void*)InferLoose(t, (FcExpr*)els->items[i]));
            {
                const FcU* unit = NULL;
                bool differ = false;
                if (LiteralUnitOf(t, (FcArrayLiteralExpr*)expr, types, &unit, &differ) && differ) {
                    FcList* same = LiteralTypesIn(t, (FcArrayLiteralExpr*)expr, types, unit);
                    const FcST* joined = Join(t, same, expr);
                    const FcST* r = LiteralArrayType(t, (FcArrayLiteralExpr*)expr, same, stIsNumber(joined) ? stWithUnit(TC_, joined, unit, false) : joined);
                    FcLitArray* lit = (FcLitArray*)fcDictGet(t->rr->literalArrays, expr);
                    if (lit->unit == NULL) { fcListAdd(TC_, t->unitLits, expr); lit->types = types; }
                    lit->unit = unit; lit->floats = LeafIsFloat(joined);
                    return r;
                }
            }
            return LiteralArrayType(t, (FcArrayLiteralExpr*)expr, types, Join(t, types, expr));
        }
        case EK_NewArrayExpr: {
            FcNewArrayExpr* na = (FcNewArrayExpr*)expr;
            const FcST* element;
            for (i = 0; i < na->sizeExprs->count; i++) if (na->sizeExprs->items[i]) CheckSizeKind(t, Infer(t, (FcExpr*)na->sizeExprs->items[i]), "an array", na->h.line);
            CheckRankSizes(t, na->sizeExprs, na->h.line);
            element = DeclaredOrDynamic(t, na->elementType, 0, NULL);
            if (stIsNumber(element) && (na->elementType == NULL || na->elementType->unit == NULL)) element = stWithUnit(TC_, element, NULL, false);
            for (i = 0; i < na->sizeExprs->count; i++) {
                element = stArrayOf(TC_, element);
                if (i == 0 && ClosedElementKind(((FcST*)element)->element)) { FcST* r = stCopy(TC_, element); r->closedArray = true; element = r; }   /* (typed for good: CheckArrayKeepsType) */
            }
            return element;
        }
        case EK_NewBufferExpr: {
            FcNewBufferExpr* nb = (FcNewBufferExpr*)expr;
            FcST* byteT;
            CheckSizeKind(t, Infer(t, nb->sizeExpr), nb->words ? "an array" : "a byte buffer", nb->h.line);
            CheckKnownSize(t, nb->sizeExpr, nb->h.line);
            if (nb->words) return stArrayOf(TC_, ST_WORD);
            byteT = stCopy(TC_, ST_INT); byteT->unit = FC_UNITLESS; byteT->raw = true;
            return stArrayOf(TC_, byteT);
        }
        case EK_ThrowExpr: CheckThrown(t, Infer(t, ((FcThrowExpr*)expr)->value), expr->line); return stSilent(t, ST_DYNAMIC);
        case EK_SyncExpr: Infer(t, ((FcSyncExpr*)expr)->target); return ST_BOOL;
        case EK_SyncGlobalsExpr: return ST_INT;
        case EK_ProbeExpr: {
            FcList* ps = fcListNew(TC_);
            fcListAdd(TC_, ps, (void*)ST_DYNAMIC); fcListAdd(TC_, ps, (void*)ST_DYNAMIC);
            const FcST* probed = Infer(t, ((FcProbeExpr*)expr)->target);
            if (((FcProbeExpr*)expr)->member) NoteTwinUse(t, probed, &((FcProbeExpr*)expr)->member);
            {   /* (the values of the member: not known here, the handler's typed parameters check them when it is called - no declared `any`) */
                bool previous = t->anyArgsLoose;
                t->anyArgsLoose = true;
                InferExpected(t, ((FcProbeExpr*)expr)->handler, stLambdaOf(TC_, 2, NULL, ps));
                t->anyArgsLoose = previous;
            }
            return ST_DYNAMIC;
        }
        case EK_TryProcessExpr: Infer(t, ((FcTryProcessExpr*)expr)->target); return ST_DYNAMIC;
        case EK_TryCallExpr: {   /* (`try x.TakeTo(o)`: whether the owner changed - like `try take x`) */
            Infer(t, ((FcTryCallExpr*)expr)->call);
            return stWithNull(TC_, ST_BOOL, NUL_Defined);
        }
        case EK_CatchExpr: return InferCatch(t, (FcCatchExpr*)expr);
        case EK_ConditionalAccessExpr: return InferConditionalAccess(t, (FcConditionalAccessExpr*)expr);
        case EK_WithExpr: return InferWith(t, (FcWithExpr*)expr);
        case EK_ConditionalTargetExpr: { void* v; return fcDictTry(&t->placeholderTypes, expr, &v) ? (const FcST*)v : ST_DYNAMIC; }
        default: return ST_DYNAMIC;
    }
}

static bool NeverKind(const FcST* ty, bool pointer) {
    switch (ty->kind) {
        case STK_String: case STK_Float: case STK_Bool: case STK_Char: case STK_Class: case STK_Object: case STK_Array: case STK_Lambda: return true;
        case STK_Int: case STK_Word: case STK_Enum: return pointer;
        default: return false;
    }
}

/* ---- the cutting cast `x$` and the typed copy `copy!T x` (docs/spec/TYPING.md 4.2.1, 4.9) ---- */
/* `x$` takes its type from the declaration it goes to - a number, a width, a word or a char: the node becomes `x$T` (the compiler sees the type) */
/* `x!lambda` and `x!lambda<int>` (DECISIONS Nachtrag 21.12.2026 (6), the owner: "Pflicht machen", and on `x!lambda<int>`: "genauso"): a lambda cast without a
 * return type takes it from the declaration it goes to - `x!lambda` the whole type, `x!lambda<int>` the return type; with no lambda declaration there
 * (`var v = raw!lambda`, an `any` parameter) it is TC055: the whole type is written `x!(int lambda<string>)` */
static bool LambdaCastFromTarget(const FcTypeRef* tr) {
    if (!streq0(tr->baseName, "lambda") || tr->arrayRank > 0) return false;
    if (tr->lambdaSignature == NULL) return true;
    return !tr->lambdaSignature->isSelector && !tr->lambdaSignature->isExpression && tr->lambdaSignature->returnTypeName == NULL;
}
static const FcST* InferLambdaCast(FcTC* t, FcTypeCoerceExpr* tc, const FcST* operand) {
    const FcST* target = (FcExpr*)tc == t->declaredFor ? t->declaredTarget : NULL;
    const FcST* castTarget;
    const FcTypeRef* ref;
    if (target == NULL || target->kind != STK_Lambda || !target->lambdaShape || target->selector) {
        const char* written = tc->targetClass->lambdaSignature ? fcTrString(TC_, tc->targetClass) : "lambda";
        const char* x = tc->operand->kind == EK_IdentifierExpr ? ((FcIdentifierExpr*)tc->operand)->name : "x";
        const char* whole = tc->targetClass->lambdaSignature ? written : "lambda<…>";
        ReportError(t, TC_LambdaCastTargetCode, TF(t, "'%s!%s' takes the return type%s from the lambda declaration it goes to - here there is none: write the whole type ('%s!(any %s)', '%s!(undefined %s)')",
            x, written, tc->targetClass->lambdaSignature ? "" : " and the parameters", x, whole, x, whole), tc->h.line);
        return tc->targetClass->lambdaSignature ? DeclaredOrDynamic(t, tc->targetClass, 0, NULL) : &fcSTLambda;
    }
    if (tc->targetClass->lambdaSignature == NULL) { castTarget = target; ref = LambdaRefOf(t, target); }
    else {
        FcST* r = stCopy(TC_, DeclaredOrDynamic(t, tc->targetClass, 0, NULL));
        r->ret = target->ret;
        castTarget = r;
        ref = tc->targetClass;
    }
    CheckCast(t, operand, castTarget, tc->h.line);
    if (ref) fcDictPut(t->rr->lambdaCasts, tc, (void*)ref);
    return castTarget;
}
static const FcST* InferCutFromTarget(FcTC* t, FcTypeCoerceExpr* tc) {
    const FcST* operand = Infer(t, tc->operand);
    const FcST* target = (FcExpr*)tc == t->declaredFor ? t->declaredTarget : NULL;
    if (target == NULL || !(target->kind == STK_Int || target->kind == STK_Float || target->kind == STK_Char || target->kind == STK_Word)) {
        ReportError(t, TC_CutCode, TF(t, "'x$' takes its type from the declaration it goes to - a number, a bit width, a word or a char%s: write the type ('x$int', 'x$byte')",
            target ? TF(t, ", not '%s'", S_(t, target)) : ""), tc->h.line);
        return ST_DYNAMIC;
    }
    if (target->kind == STK_Word || target->kind == STK_Int) BigLiteralFits(t, tc->operand, false);
    if (target->kind == STK_Word) tc->targetTypeKeyword = TT_KwWord;
    else if (target->kind == STK_Char) tc->targetTypeKeyword = TT_KwChar;
    else if (target->kind == STK_Int && target->raw) { tc->targetTypeKeyword = TT_KwInt; tc->width = 8; tc->isUnsigned = true; }
    else { tc->targetTypeKeyword = target->kind == STK_Int ? TT_KwInt : TT_KwFloat; tc->width = target->bits > 0 ? target->bits : 0; }
    return CoercedNull(t, tc->operand, operand->nul, ExplicitTypeResult(t, operand, tc->targetTypeKeyword, tc->isUnsigned));
}
/* A variable without a declared width that holds a number of one - `var d = b` of a byte, the parameter of a lambda, a foreach variable: its type keeps the width
 * (TYPING 4.2.1), so what is stored later is converted like a store into a declaration of the width. `key`: the value stored, or the `x++`. */
static void NoteVarWidth(FcTC* t, FcExpr* variable, const FcST* type, const FcST* value, FcExpr* key, bool cut) {
    const FcResolvedRef* r;
    int bits = 0, flags = 4;
    if (variable->kind == EK_UnaryExpr && ((FcUnaryExpr*)variable)->op == UOP_Dereference && ((FcUnaryExpr*)variable)->operand->kind == EK_IdentifierExpr) {   /* (`byte* p`: `*p += 1`) */
        FcTypeRef* to = PointerType(t, ((FcIdentifierExpr*)((FcUnaryExpr*)variable)->operand)->name);
        if (to == NULL || to->pointerDepth != 1 || to->unit != NULL) return;
        to = (FcTypeRef*)fcNodeDup(TC_, to, sizeof *to);
        to->pointerDepth = 0;
        type = Declared(t, to, 0, NULL);
        if (type == NULL) return;
    } else if (variable->kind == EK_MemberExpr && cut && value == NULL) {   /* (`p.Prop$++`: the setter would check) */
        if (type == NULL) return;
    } else {
        if (variable->kind != EK_IdentifierExpr || type == NULL || (r = (const FcResolvedRef*)fcDictGet(t->rr->references, variable)) == NULL || r->width != 0) return;
        if (r->kind != RR_Local && r->kind != RR_Global) return;
    }
    if (type->kind == STK_Word) flags |= 8;
    else if (type->kind == STK_Int && type->raw) { bits = 8; flags |= 2; }
    else if ((type->kind == STK_Int || type->kind == STK_Float) && type->bits) bits = type->bits;
    else return;
    if (value != NULL && value->kind == type->kind && value->raw == type->raw && value->bits == type->bits && !IsDynamicValue(value)) return;
    if (type->kind == STK_Float) flags |= 1;
    else if (!cut) flags |= 16;
    fcDictPut(t->rr->checkWidths, key, (void*)(intptr_t)(1 + (bits | flags << 8)));
}
/* `a[i] += x`: the sum must fit the width of the elements - known here: converted before the store; an array whose type is not known here: at run time */
static void NoteSumElement(FcTC* t, FcAssignExpr* a, const FcST* array, const FcST* indexed, const FcST* value) {
    const FcST* e = array != NULL ? array->element : NULL;
    int bits = 0, flags = 16 | 4;
    if (value->kind == STK_Float || value->kind == STK_String) return;   /* (rounded by the store) */
    if (e == NULL || e->kind == STK_Dynamic) {
        if (indexed != NULL && (indexed->kind == STK_Array || indexed->kind == STK_Dynamic || indexed->kind == STK_Object)) fcSetAdd(t->rr->dynamicElementStores, a);
        return;
    }
    if (e->kind == STK_Word) flags |= 8;
    else if (e->kind != STK_Int) return;
    else if (e->raw) { bits = 8; flags |= 2; }
    else {
        bits = e->bits ? e->bits : array->closedArray ? array->elemBits : -1;
        if (bits == 0) return;
        if (bits < 0 || e->unitIsDimension || (e->unit != NULL && !fcUIsUnitless(e->unit))) { fcSetAdd(t->rr->dynamicElementStores, a); return; }
    }
    fcDictPut(t->rr->checkWidths, a->value, (void*)(intptr_t)(1 + (bits | flags << 8)));
}
/* `x!`, `x$`: a cast that takes its type from where the value goes */
static bool IsTargetCast(const FcExpr* e) { return e->kind == EK_TypeCoerceExpr && ((const FcTypeCoerceExpr*)e)->targetClass == NULL && ((const FcTypeCoerceExpr*)e)->targetTypeKeyword < 0; }
static FcTypeRef* TypeRefOfST(FcTC* t, const FcST* s);
/* the type a typed copy makes, as a TypeRef (`copy! x` takes it from the target: FcUnaryExpr.copyType for the compiler); NULL - none can be written */
static FcTypeRef* TypeRefOfST(FcTC* t, const FcST* s) {
    FcTypeRef* r = (FcTypeRef*)fcAlloc(TC_, sizeof *r);
    int rank = 0, i;
    r->bitWidth = FC_NULL_INT;
    if (s->kind == STK_Array && s->frozen) { r->nonNull = s->element && s->element->nul == NUL_Defined; }
    while (s->kind == STK_Array && s->element) {
        if (s->closedArray && s->elemBits) r->bitWidth = s->elemBits;
        if (s->frozen) r->frozen = -1; else r->plainRanks++;
        rank++;
        s = s->element;
    }
    if (!r->frozen) r->plainRanks = 0;
    r->arrayRank = rank;
    switch (s->kind) {
        case STK_Int:
            r->baseName = "int";
            if (s->raw) { r->bitWidth = 8; r->isUnsigned = true; }
            else if (s->bits > 0) r->bitWidth = s->bits;
            return r;
        case STK_Float: r->baseName = "float"; if (s->bits > 0) r->bitWidth = s->bits; return r;
        case STK_Bool: r->baseName = "bool"; return r;
        case STK_Char: r->baseName = "char"; return r;
        case STK_String: r->baseName = "string"; return r;
        case STK_Word: r->baseName = "word"; return r;
        case STK_Enum: r->baseName = s->cls; return r;
        case STK_Class:
            if (s->cls == NULL) return NULL;
            r->baseName = s->cls;
            if (s->args && s->args->count > 0) {
                r->typeArgs = fcListNew(TC_);
                for (i = 0; i < s->args->count; i++) {
                    FcTypeRef* a = TypeRefOfST(t, (const FcST*)s->args->items[i]);
                    if (a == NULL) return NULL;
                    a->nonNull = ((const FcST*)s->args->items[i])->da;
                    fcListAdd(TC_, r->typeArgs, a);
                }
                r->typeArgCount = r->typeArgs->count;
            }
            return r;
        case STK_Dynamic: if (s->declaredAny) { r->baseName = "any"; return r; } return NULL;
        default: return NULL;
    }
}
static bool IsCopyContainer(const FcST* s) {
    return s->kind == STK_Array || (s->kind == STK_Class && s->args && s->args->count > 0 && (streq0(s->cls, "List") || streq0(s->cls, "Dictionary")));
}
/* what a typed copy can make: a List, a Dictionary or an array, of elements that are numbers, words, chars, bools, strings, enums, objects or such containers
 * again; `copy$T` cuts numbers only (a class has nothing to cut). NULL: fine, otherwise the reason */
static const char* CopyTargetProblem(FcTC* t, const FcST* s, bool cut, bool top) {
    int i;
    if (top && !IsCopyContainer(s)) return TF(t, "a typed copy makes a List, a Dictionary or an array (with its type arguments), not '%s'", S_(t, s));
    if (s->kind == STK_Array) return CopyTargetProblem(t, s->element, cut, false);
    if (IsCopyContainer(s)) {
        for (i = 0; i < s->args->count; i++) { const char* p = CopyTargetProblem(t, (const FcST*)s->args->items[i], cut, false); if (p) return p; }
        return NULL;
    }
    if (s->kind == STK_Lambda) return "a lambda is no element of a typed copy";
    if (cut && !(s->kind == STK_Int || s->kind == STK_Float || s->kind == STK_Char || s->kind == STK_Word))
        return TF(t, "'$' cuts numbers - '%s' has nothing to cut (the typed copy that checks is 'copy!')", S_(t, s));
    return NULL;
}
/* the value a typed copy copies: the same kind of container (or a value whose type is not known - the run time checks it) */
/* an element that is an object of a class which is none of the target's: no element of the copy (the run time would refuse the first one); NULL: none */
static const FcST* CopyForeignElement(FcTC* t, const FcST* source, const FcST* target, const FcST** want) {
    const FcST* e = NULL;
    const FcST* w = NULL;
    int i;
    if (target->kind == STK_Class && source->kind == STK_Class && streq0(target->cls, "Dictionary")) {
        if (source->args == NULL || target->args == NULL || source->args->count != 2 || target->args->count != 2 || !streq0(source->cls, target->cls)) return NULL;
        for (i = 0; i < 2 && e == NULL; i++) {
            const FcST* a = (const FcST*)source->args->items[i];
            const FcST* b = (const FcST*)target->args->items[i];
            if (IsCopyContainer(b)) { const FcST* in = CopyForeignElement(t, a, b, want); if (in != NULL) return in; }
            else if (a->kind == STK_Class && b->kind == STK_Class) { e = a; w = b; if (DerivesFrom(t, e->cls, w->cls) || DerivesFrom(t, w->cls, e->cls) || IsInterface(t, e->cls) || IsInterface(t, w->cls)) e = NULL; }
        }
        if (e != NULL) *want = w;
        return e;
    }
    e = source->kind == STK_Array ? source->element : source->kind == STK_Class && source->args != NULL && source->args->count == 1 ? (const FcST*)source->args->items[0] : NULL;
    w = target->kind == STK_Array ? target->element : target->args != NULL && target->args->count == 1 ? (const FcST*)target->args->items[0] : NULL;
    if (e == NULL || w == NULL) return NULL;
    if (IsCopyContainer(w)) return IsCopyContainer(e) ? CopyForeignElement(t, e, w, want) : NULL;
    if (e->kind != STK_Class || w->kind != STK_Class || e->cls == NULL || w->cls == NULL || e->typeParam != NULL || w->typeParam != NULL) return NULL;
    if (DerivesFrom(t, e->cls, w->cls) || DerivesFrom(t, w->cls, e->cls) || IsInterface(t, e->cls) || IsInterface(t, w->cls)) return NULL;
    *want = w;
    return e;
}
static bool CopySourceFits(FcTC* t, const FcST* source, const FcST* target) {
    if (stIsDynamic(source) || source->kind == STK_Object || source->kind == STK_Undefined) return true;
    if (target->kind == STK_Array && source->kind == STK_Class && source->cls != NULL) return streq0(source->cls, "List") || DerivesFrom(t, source->cls, "List");
    if (target->kind == STK_Array) return source->kind == STK_Array;
    if (source->kind != STK_Class || source->cls == NULL) return false;
    return streq0(source->cls, target->cls) || DerivesFrom(t, source->cls, target->cls);
}
static const FcST* InferTypedCopy(FcTC* t, FcUnaryExpr* u, const FcST* operand) {
    const FcST* target;
    const char* problem;
    const char* name = u->op == UOP_FlatCopy ? "flat" : "copy";
    const char* sign = u->copyCut ? "$" : "!";
    if (u->copyType) target = DeclaredOrDynamic(t, u->copyType, 0, NULL);
    else if ((FcExpr*)u == t->declaredFor && t->declaredTarget) {
        target = t->declaredTarget;
        u->copyType = TypeRefOfST(t, target);
        if (u->copyType == NULL) {
            ReportError(t, TC_TypedCopyCode, TF(t, "'%s%s x' cannot make a '%s' - %s", name, sign, S_(t, target), "a typed copy makes a List, a Dictionary or an array"), u->h.line);
            return ST_DYNAMIC;
        }
    } else {
        ReportError(t, TC_TypedCopyCode, TF(t, "'%s%s x' takes its type from the variable, field, parameter or return value it goes to - here there is none: write the type ('%s%sList<int> x')",
            name, sign, name, sign), u->h.line);
        return ST_DYNAMIC;
    }
    if (stIsDynamic(target)) {
        ReportError(t, TC_TypedCopyCode, TF(t, "'%s%s' needs a known type - a typed copy makes a List, a Dictionary or an array", name, sign), u->h.line);
        return ST_DYNAMIC;
    }
    if ((problem = CopyTargetProblem(t, target, u->copyCut, true)) != NULL) { ReportError(t, TC_TypedCopyCode, TF(t, "'%s%s%s': %s", name, sign, S_(t, target), problem), u->h.line); return target; }
    if (u->op == UOP_FlatCopy && target->kind == STK_Array && target->frozen && target->element->kind == STK_Array) {
        ReportError(t, TC_TypedCopyCode, TF(t, "'flat' keeps the arrays inside an array, which can still change - a '%s' is made by 'copy!'", S_(t, target)), u->h.line);
        return target;
    }
    if (!CopySourceFits(t, operand, target))
        ReportError(t, TC_TypedCopyCode, TF(t, "A typed copy to '%s' copies %s, not a value of type '%s'", S_(t, target),
            target->kind == STK_Array ? "an array, a buffer or a List" : streq0(target->cls, "List") ? "a List" : "a Dictionary", S_(t, operand)), u->h.line);
    else {
        const FcST* want = NULL;
        const FcST* element = CopyForeignElement(t, operand, target, &want);
        if (element != NULL)
            ReportError(t, TC_TypedCopyCode, TF(t, "A typed copy to '%s' copies its elements, and a '%s' is no '%s' - a new '%s' from the fields of each makes 'map!%s x'", S_(t, target),
                S_(t, element), S_(t, want), S_(t, want), S_(t, target)), u->h.line);
    }
    return target;
}

/* What a pointer to a declaration of this type carries for the check of a write through it (fire_rt.h ptrWriteChecked): the kind + 1 (bits 0-2: int, float, bool,
 * char, string, word), its width (bits 3-5: 8, 16, 32, 64 as 1-4), unsigned (bit 6), without a unit (bit 7), `defined` (bit 8); 0: any value goes in. */
static int PointedCode(const FcST* s) {
    int width = s->bits == 8 ? 1 : s->bits == 16 ? 2 : s->bits == 32 ? 3 : s->bits == 64 ? 4 : 0;
    int unitless = s->unit != NULL && fcUIsUnitless(s->unit) && !s->unitIsDimension ? 0x80 : 0;
    switch (s->kind) {
        case STK_Int: return s->raw ? 1 | (1 << 3) | 0x40 | 0x80 : 1 | (width << 3) | unitless;
        case STK_Float: return 2 | (width << 3) | unitless;
        case STK_Bool: return 3;
        case STK_Char: return 4;
        case STK_String: return 5;
        case STK_Word: return 6;
        default: return 0;
    }
}
static const FcST* LogicNull(FcTC* t, const FcST* a, const FcST* b);
static const FcST* InferUnary(FcTC* t, FcUnaryExpr* u) {
    const FcST* operand;
    FcExpr* negatedBefore = t->negatedEquality;
    FcWithExpr* mapWith = t->mapWith;
    t->mapWith = NULL;
    if (u->op == UOP_LogicalNot && u->operand->kind == EK_BinaryExpr && ((FcBinaryExpr*)u->operand)->op == BOP_Eq) t->negatedEquality = u->operand;
    operand = Infer(t, u->operand);
    if (u->op == UOP_Negate) BigLiteralFits(t, u->operand, true);   /* (`-9223372036854775808`) */
    t->negatedEquality = negatedBefore;
    if (u->op == UOP_AddressOf && operand->pin != NULL) PinFlip(t, operand->pin);   /* (what is written through the pointer is not seen here) */
    if (u->op == UOP_AddressOf) {
        int code = PointedCode(u->operand->kind == EK_IdentifierExpr ? Lookup(t, ((FcIdentifierExpr*)u->operand)->name) : operand);
        if (code && u->operand->kind == EK_IdentifierExpr && Lookup(t, ((FcIdentifierExpr*)u->operand)->name)->nul == NUL_Defined) code |= 0x100;
        if (code) fcDictPut(t->rr->pointedTypes, u, FC_IVAL(code));
        else if (u->operand->kind == EK_IdentifierExpr) {
            FcTypeRef* declared = LocalType(t, ((FcIdentifierExpr*)u->operand)->name);
            const FcST* type = Lookup(t, ((FcIdentifierExpr*)u->operand)->name);
            if (declared == NULL && type->kind == STK_Lambda && (declared = StTypeRef(t, type, 0)) != NULL) declared->nonNull = type->nul == NUL_Defined;
            if (declared != NULL) fcDictPut(t->rr->pointedRefs, u, declared);
        }
    }
    if (u->op == UOP_Dereference && NeverKind(operand, true))
        ReportError(t, TC_KindCode, TF(t, "'*' needs a pointer, not a value of type '%s': the dereference always fails at run time", S_(t, operand)), u->h.line);
    if (u->op == UOP_LogicalNot) CheckBoolValue(t, operand, u->operand, "!", u->h.line);
    switch (u->op) {
        /* (a char is its code: -c and ~c are ints) */
        case UOP_Negate:
            if (u->operand->kind == EK_LiteralExpr && ((FcLiteralExpr*)u->operand)->value.kind == VK_Int && operand->kind == STK_Int && operand->wide) return LiteralIntType(t, &((FcLiteralExpr*)u->operand)->value, true);
            return operand->kind == STK_Int || operand->kind == STK_Float ? operand : operand->kind == STK_Word ? ST_WORD : operand->kind == STK_Char ? stWithUnit(TC_, ST_INT, FC_UNITLESS, false) : ST_DYNAMIC;
        /* (`!undefined` is undefined: the result is as defined as the operand - DECISIONS Nachtrag 14.12.2026 (5)) */
        case UOP_LogicalNot: return LogicNull(t, operand, operand);
        case UOP_BitNot:
            /* ~ of a flag enum is a value of that enum (as at run time); of a plain enum an int */
            if (operand->kind == STK_Enum && FC_VALI(fcDictGet(&t->enumNames, operand->cls))) return stWithNull(TC_, operand, NUL_Defined);
            if (operand->kind == STK_Int) {   /* (`~` keeps the unit - and a width beyond the program's `int`, SPEC 8.2.2) */
                const FcST* r = stWithUnit(TC_, ST_INT, operand->unit, operand->unitIsDimension);
                if (!operand->raw && (operand->wide || operand->bits)) { FcST* w = stCopy(TC_, r); w->wide = operand->wide; w->bits = operand->bits; r = w; }
                return r;
            }
            if (operand->kind == STK_Char || operand->kind == STK_Bool || operand->kind == STK_Enum) return stWithUnit(TC_, ST_INT, FC_UNITLESS, false);
            return operand->kind == STK_Word ? ST_WORD : ST_INT;
        case UOP_Map: t->mapWith = mapWith; return InferMap(t, u, operand);
        case UOP_FlatCopy: case UOP_DeepCopy: if (u->typedCopy) return InferTypedCopy(t, u, operand); return operand;
        case UOP_Trust:
            if (KnownUndefined(t, u->operand))
                ReportOnce(t, TC_TrustUndefinedCode, u->operand->kind == EK_IdentifierExpr
                    ? TF(t, "'trust %s': '%s' is undefined here - it was given no value, or a test says so: 'trust' of it always throws", ((FcIdentifierExpr*)u->operand)->name, ((FcIdentifierExpr*)u->operand)->name)
                    : "'trust undefined' always throws", t->interpolationLine > 0 ? t->interpolationLine : u->h.line, true);
            return operand;
        case UOP_Take: case UOP_TryTake: return operand;
        case UOP_TryDelete: return stWithNull(TC_, ST_BOOL, NUL_Defined);
        default: return ST_DYNAMIC;
    }
}

static const FcST* InferBinaryType(FcTC* t, FcBinaryExpr* b, const FcST* left, const FcST* right);
static const FcU* BinaryUnit(FcTC* t, FcBinaryExpr* b, const FcST* left, const FcST* right);
static void InferOperands(FcTC* t, FcBinaryExpr* b, const FcST** left, const FcST** right) {
    FcCoercionInfo leftInfo, rightInfo;
    FcNull ignoredNull;
    if (b->op == BOP_And || b->op == BOP_Or) {
        /* (the right side of `&&` where the left one is true, of `||` where it is false: what it proves narrows there) */
        FcList* facts = fcListNew(TC_);
        int mark;
        *left = Infer(t, b->left);
        CondFacts(t, b->left, b->op == BOP_And, facts);
        mark = PushFacts(t, facts);
        KillExpr(t, b->right);
        *right = Infer(t, b->right);
        PopFacts(t, mark);
        return;
    }
    if (b->op == BOP_Coalesce) { *left = Infer(t, b->left); *right = Infer(t, b->right); return; }
    leftInfo = fcAnalyzeCoercion(b->left);
    rightInfo = fcAnalyzeCoercion(b->right);
    if (!ciRequestsAnyAuto(&leftInfo) && !ciRequestsAnyAuto(&rightInfo)) { *left = Infer(t, b->left); *right = Infer(t, b->right); return; }
    if (ciRequestsAnyAuto(&leftInfo) && ciRequestsAnyAuto(&rightInfo)) {
        const FcST* bothLeft = InferCoercionOperand(t, &leftInfo, b->left->line, &ignoredNull);
        const FcST* bothRight = InferCoercionOperand(t, &rightInfo, b->right->line, &ignoredNull);
        *left = AutoCoercionResult(t, b->left, &leftInfo, bothLeft, NULL, false, false);
        *right = AutoCoercionResult(t, b->right, &rightInfo, bothRight, NULL, false, false);
        return;
    }
    if (ciRequestsAnyAuto(&rightInfo)) {
        const FcST* anchor = Infer(t, b->left);
        const FcST* operand = InferCoercionOperand(t, &rightInfo, b->right->line, &ignoredNull);
        *left = anchor;
        *right = AutoCoercionResult(t, b->right, &rightInfo, operand, anchor, false, (b->op != BOP_Eq && b->op != BOP_NotEq) || anchor->nul == NUL_Defined);
    } else {
        const FcST* operand = InferCoercionOperand(t, &leftInfo, b->left->line, &ignoredNull);
        const FcST* anchor = Infer(t, b->right);
        *left = AutoCoercionResult(t, b->left, &leftInfo, operand, anchor, false, (b->op != BOP_Eq && b->op != BOP_NotEq) || anchor->nul == NUL_Defined);
        *right = anchor;
    }
}
/* the symbol of an operator a class may declare (ParseOperatorSymbol), NULL: none */
static const char* OverloadableSymbol(FcBinaryOp op) {
    switch (op) {
        case BOP_Add: return "+"; case BOP_Sub: return "-"; case BOP_Mul: return "*"; case BOP_Div: return "/"; case BOP_Mod: return "%";
        case BOP_Power: return "^"; case BOP_BitAnd: return "&"; case BOP_BitOr: return "|"; case BOP_BitXor: return "#";
        case BOP_ShiftLeft: return "<<"; case BOP_ShiftRight: return ">>"; case BOP_ShiftRightLogical: return ">>>";
        case BOP_Eq: return "=="; case BOP_NotEq: return "!="; case BOP_Lt: return "<"; case BOP_LtEq: return "<="; case BOP_Gt: return ">"; case BOP_GtEq: return ">=";
        default: return NULL;
    }
}
static void CheckOperatorText(FcTC* t, const FcST* receiver, const char* name, int argc, const FcST* index, int line);
static const FcST* InferClassOperator(FcTC* t, FcBinaryOp op, const char* symbol, const FcST* left, const FcST* right, FcExpr* rightExpr, int line);

/* ---- the built-in operators between built-in types (SPEC 1.1; DECISIONS Nachtrag 14.12.2026 (4)) ----
 * Where the types of both operands are known, an operand the built-in operator never takes is TC002, in lax mode too: arithmetic (`+ - * / % ^`), the
 * order (`< <= > >=`) and the bit operators (`& | # << >> >>>`) take numbers - int, float (not for the bit operators), word, an enum value and a char,
 * which is its code (an int); `+` with a string on either side joins texts; `<` and the others compare two strings too. A string anywhere else, a bool
 * (TC_BOOL_IS_NUMBER), an array or a lambda is the error. `==`/`!=`, `&&`/`||`, `??`, `any`, an object (the operators of a class), a type parameter and
 * `undefined` are not judged here. */
/* The switch of the decision the owner still confirms (bool in arithmetic): false - a bool is a number only with a cast ('b!int': true is 1, false 0), as
 * `int x = true` is an error; true - a bool is its number in arithmetic, the order and the bit operators. The run time says the same with FIRE_BOOL_NUMBER
 * (native/runtime/fire_rt.h). */
#define TC_BOOL_IS_NUMBER false
static void ReportOperator(FcTC* t, const char* text, int line);
typedef enum FcOperandClass { OPC_Skip, OPC_Number, OPC_Float, OPC_Bool, OPC_String, OPC_Thing } FcOperandClass;
static FcOperandClass OperandClass(const FcST* s) {
    if (s->typeParam != NULL) return OPC_Skip;
    switch (s->kind) {
        case STK_Int: case STK_Word: case STK_Char: case STK_Enum: return OPC_Number;
        case STK_Float: return OPC_Float;
        case STK_Bool: return TC_BOOL_IS_NUMBER ? OPC_Number : OPC_Bool;
        case STK_String: return OPC_String;
        case STK_Array: case STK_Lambda: return OPC_Thing;
        default: return OPC_Skip;   /* (any, an object, undefined) */
    }
}
/* the text of an operand for a hint: its name or its literal, otherwise 'x' */
static const char* OperandText(FcExpr* e) {
    if (e->kind == EK_IdentifierExpr) return ((FcIdentifierExpr*)e)->name;
    if (e->kind == EK_LiteralExpr && ((FcLiteralExpr*)e)->value.kind == VK_Bool) return ((FcLiteralExpr*)e)->value.b ? "true" : "false";
    return "x";
}
static void CheckBuiltinOperands(FcTC* t, FcBinaryExpr* b, const FcST* left, const FcST* right) {
    FcBinaryOp op = b->op;
    const char* symbol = OverloadableSymbol(op);
    FcOperandClass l, r;
    bool bits, order;
    const char* pair;
    if (symbol == NULL || op == BOP_Eq || op == BOP_NotEq) return;
    l = OperandClass(left); r = OperandClass(right);
    if (l == OPC_Skip || r == OPC_Skip) return;
    if (op == BOP_Add && (l == OPC_String || r == OPC_String)) return;   /* (joins the texts) */
    order = fcIsComparison(op);
    bits = op == BOP_BitAnd || op == BOP_BitOr || op == BOP_BitXor || op == BOP_ShiftLeft || op == BOP_ShiftRight || op == BOP_ShiftRightLogical;
    if (order && l == OPC_String && r == OPC_String) return;
    if ((l == OPC_Number || (l == OPC_Float && !bits)) && (r == OPC_Number || (r == OPC_Float && !bits))) return;
    pair = TF(t, "'%s' %s '%s'", S_(t, left), symbol, S_(t, right));
    if (l == OPC_String || r == OPC_String)
        ReportOperator(t, order ? TF(t, "The built-in operator '%s' compares a string only with a string (%s)", symbol, pair)
            : TF(t, "The built-in operator '%s' takes no string (%s) - only '+' joins texts", symbol, pair), b->h.line);
    else if (l == OPC_Bool || r == OPC_Bool) {
        if ((op == BOP_BitAnd || op == BOP_BitOr || op == BOP_BitXor) && l == OPC_Bool && r == OPC_Bool)
            ReportOperator(t, TF(t, "The built-in operator '%s' takes no bool (%s) - write %s", symbol, pair,
                op == BOP_BitAnd ? "'&&' for the logical and" : op == BOP_BitOr ? "'||' for the logical or" : "'!=' for the exclusive or of two bools"), b->h.line);
        else
            ReportOperator(t, TF(t, "The built-in operator '%s' takes no bool (%s) - write '%s!int' for its number (true is 1, false 0)", symbol, pair,
                OperandText(l == OPC_Bool ? b->left : b->right)), b->h.line);
    }
    else if (l == OPC_Thing || r == OPC_Thing)
        ReportOperator(t, TF(t, "The built-in operator '%s' takes no %s (%s)", symbol, (l == OPC_Thing ? left : right)->kind == STK_Array ? "array" : "lambda", pair), b->h.line);
    else ReportOperator(t, TF(t, "The built-in operator '%s' takes no float (%s) - it takes int, word and char ('x!int' rounds a float)", symbol, pair), b->h.line);
}
/* ---- `==`/`!=` of two kinds that are never equal (SPEC 5.4.3; DECISIONS Nachtrag 14.12.2026 (5)) ----
 * A number (int, float, word, char, an enum value), a bool, a string, an array and a lambda are five kinds: two values of two of them are never equal,
 * and the run time makes `undefined` of their `==` and `!=` (fire_rt.h fire_neverEqual) - TC043, a warning in lax and strict mode. The result is then a
 * 'bool' that may be undefined. The case of a switch (caseTest) never matches there instead (no undefined): the same warning in its words. `any`,
 * `undefined`, an object (its class decides), a type parameter: not judged. 0: none of the five. */
/* The result of `!`, `&&`, `||`: a 'defined bool' where the operands are; one that may be undefined where one may be (undefined goes through: three-valued);
 * otherwise a bool as a plain bool is - it may be undefined, nothing more is known (DECISIONS Nachtrag 14.12.2026 (5)) */
static const FcST* LogicNull(FcTC* t, const FcST* a, const FcST* b) {
    if (a->nul == NUL_MayBeUndefined || b->nul == NUL_MayBeUndefined) return stWithNull(TC_, ST_BOOL, NUL_MayBeUndefined);
    if (a->nul == NUL_Defined && b->nul == NUL_Defined && a->kind == STK_Bool && b->kind == STK_Bool) return stWithNull(TC_, ST_BOOL, NUL_Defined);
    return ST_BOOL;
}
static int EqualityKind(const FcST* s);
static bool SubtypeDeclares(FcTC* t, const char* cls, const char* name);
static bool FullyKnown(FcTC* t, const FcST* receiver);
/* `a == b` is never undefined: both of the same kind (or undefined), or one an object or undefined - a kind that is never "never equal" */
static bool EqualityIsDefined(const FcST* a, const FcST* b) {
    int l = EqualityKind(a), r = EqualityKind(b);
    if (l != 0 && l == r) return true;
    return (a->typeParam == NULL && (a->kind == STK_Class || a->kind == STK_Undefined)) || (b->typeParam == NULL && (b->kind == STK_Class || b->kind == STK_Undefined));
}
static int EqualityKind(const FcST* s) {
    if (s->typeParam != NULL) return 0;
    switch (s->kind) {
        case STK_Int: case STK_Word: case STK_Char: case STK_Enum: case STK_Float: return 1;
        case STK_Bool: return TC_BOOL_IS_NUMBER ? 1 : 2;
        case STK_String: return 3;
        case STK_Array: return 4;
        case STK_Lambda: return 5;
        default: return 0;
    }
}
static const char* EqualityKindText(int k) { return k == 1 ? "a number" : k == 2 ? "a bool" : k == 3 ? "a string" : k == 4 ? "an array" : "a lambda"; }
static bool CheckNeverEqual(FcTC* t, FcBinaryExpr* b, const FcST* left, const FcST* right) {
    int l = EqualityKind(left), r = EqualityKind(right), lo, hi;
    const char* hint = "";
    if (l == 0 || r == 0 || l == r) return false;
    lo = l < r ? l : r; hi = l < r ? r : l;
    if (lo == 1 && hi == 3)
        hint = (left->kind == STK_Char || right->kind == STK_Char) ? " - a char is its code: compare it with a char ('a'), or its text ('c.ToString()') with the string"
            : " - compare the text ('\"\" + n == s') or the numbers";
    else if (lo == 1 && hi == 2) hint = TF(t, " - '%s!int' is its number (true is 1, false 0)", OperandText(l == 2 ? b->left : b->right));
    if (b->caseTest)
        Report(t, TC_NeverEqualCode, TF(t, "The case never matches: the switch is over '%s', the case is '%s' - %s and %s are never equal",
            S_(t, left), S_(t, right), EqualityKindText(l), EqualityKindText(r)), b->h.line);
    else
        Report(t, TC_NeverEqualCode, TF(t, "'%s' %s '%s' is undefined at run time, not %s: %s and %s are never equal%s", S_(t, left), b->op == BOP_Eq ? "==" : "!=",
            S_(t, right), b->op == BOP_Eq ? "false" : "true", EqualityKindText(l), EqualityKindText(r), hint), b->h.line);
    return true;
}
/* The body of an `operator==(any o)` that takes nothing but objects of a class: `return (o is of T) && ...` or `if (!(o is of T)) { return false } ...` */
static bool TakesOnlyObjects(FcTC* t, const FcMethodDecl* m) {
    const FcLambdaParam* p = (const FcLambdaParam*)m->params->items[0];
    const FcStmt* first;
    const FcExpr* e;
    bool negated = false;
    if (m->body == NULL || m->body->statements->count == 0) return false;
    first = (const FcStmt*)m->body->statements->items[0];
    if (first->kind == SK_ReturnStmt) {
        e = ((const FcReturnStmt*)first)->value;
        while (e != NULL && e->kind == EK_BinaryExpr && ((const FcBinaryExpr*)e)->op == BOP_And) e = ((const FcBinaryExpr*)e)->left;
    }
    else if (first->kind == SK_IfStmt) {
        const FcStmt* then = ((const FcIfStmt*)first)->then;
        const FcExpr* no;
        e = ((const FcIfStmt*)first)->condition;
        if (then->kind == SK_BlockStmt && ((const FcBlockStmt*)then)->statements->count == 1) then = (const FcStmt*)((const FcBlockStmt*)then)->statements->items[0];
        if (then->kind != SK_ReturnStmt || (no = ((const FcReturnStmt*)then)->value) == NULL || no->kind != EK_LiteralExpr || ((const FcLiteralExpr*)no)->value.kind != VK_Bool
            || ((const FcLiteralExpr*)no)->value.b || e->kind != EK_UnaryExpr || ((const FcUnaryExpr*)e)->op != UOP_LogicalNot) return false;
        e = ((const FcUnaryExpr*)e)->operand;
        negated = true;
    }
    else return false;
    if (e == NULL || e->kind != EK_IsOfExpr || (!negated && e == ((const FcReturnStmt*)first)->value)) return false;
    {
        const FcIsOfExpr* is = (const FcIsOfExpr*)e;
        const FcST* of = Declared(t, is->typeRef, 0, NULL);
        return is->operand->kind == EK_IdentifierExpr && streq0(((const FcIdentifierExpr*)is->operand)->name, p->name) && of != NULL && of->kind == STK_Class && of->typeParam == NULL;
    }
}
/* `==`/`!=` of an object and a number, a bool or a string that is false (true for `!=`) whatever the values are - `DateTime.Now - x == 1s`: the plain value on
 * the left (its built-in operator looks at no object), or an object whose class has no `operator==`, or one that takes only objects. TC043 too, in its own words */
static void CheckObjectNeverEqual(FcTC* t, FcBinaryExpr* b, const FcST* left, const FcST* right) {
    bool onRight = right->kind == STK_Class && right->cls != NULL && right->typeParam == NULL, onLeft = left->kind == STK_Class && left->cls != NULL && left->typeParam == NULL;
    int k = EqualityKind(onRight ? left : right);
    const char* hint = "";
    if (b->caseTest || onRight == onLeft || k == 0 || k > 3) return;
    if (onLeft) {
        FcList* found;
        if (IsInterface(t, left->cls) || !FullyKnown(t, left) || SubtypeDeclares(t, left->cls, "operator==")) return;
        found = FindMethods(t, left, "operator==", 1);
        if (found->count > 1 || (found->count == 1 && !TakesOnlyObjects(t, ((FcCand*)found->items[0])->method))) return;
    }
    else if (!IsInterface(t, right->cls) && FullyKnown(t, right) && FindMethods(t, right, "operator==", 1)->count > 0) hint = " - the operator of the left operand decides: write the object on the left";
    Report(t, TC_NeverEqualCode, TF(t, "'%s' %s '%s' is always %s: an object and %s are never equal%s", S_(t, left), b->op == BOP_Eq ? "==" : "!=", S_(t, right),
        b->op == BOP_Eq ? "false" : "true", EqualityKindText(k), hint), b->h.line);
}
/* `!=` that MAY meet two kinds that are never equal (DECISIONS Nachtrag 14.12.2026 (5) E; owner: "Da sollten wir allerdings warnen, wenn so eine
 * Situation moeglich ist", narrowed to `!=`): one side a value whose type is not known (`any`, wherever it comes from), the other of one of the five
 * kinds - TC043 too, in its own words; `!(a == b)` the same. Not `==`: an undefined there goes into the `else` like the false that is expected; an
 * undefined `!=` goes into the `else` too, where true was expected. Not judged: `undefined` on a side (the test), an object (its class decides), `any`
 * on both sides, the case of a switch (EqCase takes no undefined). */
static void CheckMayNeverEqual(FcTC* t, FcBinaryExpr* b, const FcST* left, const FcST* right) {
    bool dynLeft = IsDynamicValue(left), dynRight = IsDynamicValue(right);
    const FcST* known;
    FcExpr* dynExpr;
    int k;
    const char* name;
    const char* hint;
    bool negated = b->op == BOP_Eq && t->negatedEquality == (FcExpr*)b;
    if (b->caseTest || dynLeft == dynRight || (b->op != BOP_NotEq && !negated)) return;
    known = dynLeft ? right : left;
    dynExpr = dynLeft ? b->left : b->right;
    if ((k = EqualityKind(known)) == 0) return;
    name = OperandText(dynExpr);
    if (k == 2) hint = TF(t, " - 'if (%s == true)' is the safe test (its 'else' takes false, undefined and every other kind)", name);
    else hint = TF(t, " - cast it first ('%s!%s') where it certainly is one, or test it ('%s is of %s')", name, CastText(t, known), name, CastText(t, known));
    Report(t, TC_NeverEqualCode, TF(t, "%s'%s' %s '%s'%s may be undefined at run time, not true: when '%s' is not %s (%s and a value of another kind are never equal)%s",
        negated ? "!(" : "", S_(t, left), negated ? "==" : "!=", S_(t, right), negated ? ")" : "", name, EqualityKindText(k), EqualityKindText(k), hint), b->h.line);
}
/* An operand of `&&`/`||` (SPEC 5.4.3): a type the checker knows that is no bool is TC002, in lax mode too (the run time takes only a bool there); a
 * value whose type is not known (`any`) is what a single method says of an `any` argument - lax a warning, strict an error (TC001). */
static void CheckLogicalOperandOf(FcTC* t, FcBinaryExpr* b, const FcST* operand, FcExpr* expr, const FcST* other, bool leftSide) {
    const char* op = b->op == BOP_And ? "&&" : "||";
    const char* name = OperandText(expr);
    const char* hint;
    const char* pair;
    if (operand->kind == STK_Bool || operand->typeParam != NULL) return;
    if (operand->kind == STK_Dynamic) {
        if (IsDynamicValue(operand)) CheckDynamicAssignable(t, operand, ST_BOOL, expr->line, TF(t, "an operand of '%s'", op), TC_AssignCode, expr);
        return;
    }
    switch (operand->kind) {
        case STK_Int: case STK_Float: case STK_Word: case STK_Char: case STK_Enum: hint = TF(t, " - write '%s != 0'", name); break;
        case STK_String: hint = TF(t, " - write '%s != \"\"'", name); break;
        case STK_Undefined: hint = ""; break;
        default: hint = TF(t, " - write '%s != undefined'", name); break;
    }
    pair = leftSide ? TF(t, "'%s' %s '%s'", S_(t, operand), op, S_(t, other)) : TF(t, "'%s' %s '%s'", S_(t, other), op, S_(t, operand));
    ReportOperator(t, TF(t, "The built-in operator '%s' takes only bools (%s)%s", op, pair, hint), b->h.line);
}
static const FcST* IndexOperator(FcTC* t, const FcST* target, const char* name, int argc, const FcST* index, const FcST* value, FcExpr* indexExpr, int line);
/* a char as the number it is in arithmetic (its code: an int without a unit) */
static const FcST* CharAsNumber(FcTC* t, const FcST* s) { return s->kind == STK_Char || (TC_BOOL_IS_NUMBER && s->kind == STK_Bool) ? stWithUnit(TC_, ST_INT, FC_UNITLESS, false) : s; }
static bool fcIsBitOp(FcBinaryOp op);
static bool fcIsShift(FcBinaryOp op);
static int JoinWidth(const FcST* x, int program);
/* The width of an operand of a bit operation: 0 - its type is no int whose width is known */
static int BitsOfOperand(FcTC* t, const FcExpr* e, const FcST* s, int program) {
    while (e->kind == EK_CatchExpr) e = ((const FcCatchExpr*)e)->operand;
    if (e->kind == EK_IndexExpr && s->kind == STK_Int && !s->raw && !s->bits && !s->wide && FC_VALI(fcDictGet(&t->elementWidths, e)) != 0) return (int)FC_VALI(fcDictGet(&t->elementWidths, e));   /* (`a[i]` of an `int[8] a[]`) */
    if (e->kind == EK_TypeCoerceExpr && s->kind == STK_Int && !s->raw && !s->bits && !s->wide) {   /* (`x$int[32] >>> 24`: what the cast left; elsewhere its value is an int, SPEC 5.1) */
        const FcTypeCoerceExpr* tc = (const FcTypeCoerceExpr*)e;
        if (tc->targetTypeKeyword == TT_KwInt && !tc->isUnsigned && tc->width > 0 && tc->width < program) return tc->width;
    }
    if (s->kind == STK_Char || s->kind == STK_Enum || (s->kind == STK_Int && s->raw)) return program;   /* (a char, a byte: a number that is not negative) */
    return s->kind == STK_Int ? JoinWidth(s, program) : 0;
}
/* a value of the type `int[32]` that is computed as an int of the program: it may have left the width */
static bool MayLeaveWidth(const FcExpr* e) {
    while (e->kind == EK_CatchExpr) e = ((const FcCatchExpr*)e)->operand;
    if (e->kind == EK_UnaryExpr) return ((const FcUnaryExpr*)e)->op == UOP_Negate;
    if (e->kind == EK_ConditionalExpr) return MayLeaveWidth(((const FcConditionalExpr*)e)->then) || MayLeaveWidth(((const FcConditionalExpr*)e)->otherwise);
    if (e->kind != EK_BinaryExpr) return false;
    switch (((const FcBinaryExpr*)e)->op) {
        case BOP_Add: case BOP_Sub: case BOP_Mul: case BOP_Div: case BOP_Mod: case BOP_Power: return true;
        case BOP_Coalesce: return MayLeaveWidth(((const FcBinaryExpr*)e)->left) || MayLeaveWidth(((const FcBinaryExpr*)e)->right);
        default: return false;
    }
}
static bool WholeMask(const FcExpr* e, int bits) {
    return e->kind == EK_LiteralExpr && bits < 64 && ((const FcLiteralExpr*)e)->value.kind == VK_Int && !((const FcLiteralExpr*)e)->value.decimal
        && (uint64_t)((const FcLiteralExpr*)e)->value.i == ((uint64_t)1 << bits) - 1;
}
static bool PlainNumber(const FcST* s) { return s->unit != NULL && !s->unitIsDimension && fcUIsUnitless(s->unit); }
static void NoteBitWidths(FcTC* t, const FcBinaryExpr* b, const FcBitWidths* n) {
    FcBitWidths* kept = (FcBitWidths*)fcAlloc(TC_, sizeof *kept);
    *kept = *n;
    fcDictPut(t->rr->bitWidths, b, kept);
}
/* `& | # << >> >>>` work on the raw bits in the width of their operands (owner, 27.12.2026; SPEC 1.1a): a literal takes the width of the number beside it, of two
 * numbers the narrower one gets zeros above its bits, and the result has the wider width. `==` and `!=` with a pattern compare in the width too. What the
 * program's int does anyway (both of its width) stays as it is. The type of the result; NULL: as before. */
static const FcST* InferBitWidths(FcTC* t, FcBinaryExpr* b, const FcST* left, const FcST* right, const FcST* type) {
    int program = t->programIntWidth > 0 ? t->programIntWidth : 64, wl, wr, w;
    bool shift = fcIsShift(b->op), equality = b->op == BOP_Eq || b->op == BOP_NotEq, tookLeft = false, tookRight = false;
    FcBitWidths n;
    FcST* r;
    if (!shift && !equality && !fcIsBitOp(b->op)) return NULL;
    memset(&n, 0, sizeof n);
    fcDictRemove(t->rr->bitWidths, b);
    if (type->kind == STK_Word) {   /* (the int beside a word: its bits, zeros above them) */
        int word = t->programWordWidth > 0 ? t->programWordWidth : 64;
        bool wordLeft = left->kind == STK_Word;
        const FcST* s = wordLeft ? right : left;
        FcExpr* e = wordLeft ? b->right : b->left;
        int bits = s->kind == STK_Int ? BitsOfOperand(t, e, s, program) : 0;
        if (shift || s->kind != STK_Int) return NULL;
        if (program < word) TakesPattern(t, e, word, false);
        if (bits >= program || bits >= word || s->raw) return NULL;
        if (wordLeft) n.rawRight = (uint8_t)bits; else n.rawLeft = (uint8_t)bits;
        NoteBitWidths(t, b, &n);
        return NULL;
    }
    wl = BitsOfOperand(t, b->left, left, program); wr = BitsOfOperand(t, b->right, right, program);
    if (wl == 0 || wr == 0) return NULL;
    if (shift) {
        const FcExpr* count = b->right;
        bool constant = count->kind == EK_LiteralExpr && ((const FcLiteralExpr*)count)->value.kind == VK_Int;
        if (wl == program || left->raw) {
            if (type->kind != STK_Int || right->wide == 0) return NULL;   /* (the count says nothing about the width of the result) */
            return left->wide == 0 ? type : NULL;
        }
        if (wl < program) {
            n.unitLeft = !PlainNumber(left);
            if (b->op == BOP_ShiftRightLogical && !(constant && (((const FcLiteralExpr*)count)->value.i & 63) == 0)) {
                n.rawLeft = (uint8_t)wl;
                if (!constant) n.cut = (uint8_t)wl;
            } else if (MayLeaveWidth(b->left)) n.cutLeft = (uint8_t)wl;
            if (b->op == BOP_ShiftLeft) n.cut = (uint8_t)wl;
        }
        w = wl;
    } else {
        /* (a literal takes the width of the number beside it) */
        FcExpr* le = b->left;
        FcExpr* re = b->right;
        bool constLeft = le->kind == EK_LiteralExpr || le->kind == EK_UnaryExpr || le->kind == EK_ConditionalExpr;
        bool constRight = re->kind == EK_LiteralExpr || re->kind == EK_UnaryExpr || re->kind == EK_ConditionalExpr;
        /* (`s & 0xFFFF` of an `int[16] s`: the whole width as a mask has always given the number without a sign - as an int; its own pattern would change nothing) */
        if (b->op == BOP_BitAnd && (WholeMask(re, wl) || WholeMask(le, wr))) constLeft = constRight = false;
        if (constRight && left->kind == STK_Int && !left->raw && right->kind == STK_Int && (tookRight = TakesPattern(t, re, wl, false))) wr = wl;
        else if (constLeft && right->kind == STK_Int && !right->raw && left->kind == STK_Int && (tookLeft = TakesPattern(t, le, wr, false))) wl = wr;
        if (equality) return NULL;
        if (left->raw && !right->raw && wr > 8) wl = wr;   /* (a byte fits every wider int) */
        if (right->raw && !left->raw && wl > 8) wr = wl;
        w = wl > wr ? wl : wr;
        if (w == program && wl == wr && !tookLeft && !tookRight) return NULL;
        if (wl < w && wl < program) { n.rawLeft = (uint8_t)wl; n.unitLeft = !PlainNumber(left); }
        else if (w < program && !tookLeft && MayLeaveWidth(le)) { n.cutLeft = (uint8_t)w; n.unitLeft = false; }
        if (wr < w && wr < program) { n.rawRight = (uint8_t)wr; n.unitRight = !PlainNumber(right); }
        else if (w < program && !tookRight && MayLeaveWidth(re)) n.cutRight = (uint8_t)w;
    }
    if (n.rawLeft | n.rawRight | n.cutLeft | n.cutRight | n.cut) NoteBitWidths(t, b, &n);
    r = stCopy(TC_, type);
    r->bits = w == program ? 0 : w;
    r->wide = w == program ? 0 : w >= 32 ? w : 0;
    return r;
}
static const FcST* InferBinary(FcTC* t, FcBinaryExpr* b) {
    const FcST* left;
    const FcST* right;
    const FcST* type;
    const FcU* unit;
    const char* symbol;
    InferOperands(t, b, &left, &right);
    if (left->kind == STK_Word) BigLiteralFits(t, b->right, false);   /* (`h == 9223372036854775808`: the word of these bits) */
    if (right->kind == STK_Word) BigLiteralFits(t, b->left, false);
    if (b->op == BOP_Add && (left->kind == STK_String || right->kind == STK_String)) { AnyUnitTaken(t, b->left, true); AnyUnitTaken(t, b->right, true); }   /* (a text of the value) */
    if ((symbol = OverloadableSymbol(b->op)) != NULL) {
        const FcST* overloaded;
        if (left->kind == STK_Class && left->cls) CheckOperatorText(t, left, TF(t, "operator%s", symbol), 1, right, b->h.line);
        if (b->op == BOP_Eq || b->op == BOP_NotEq) CheckObjectNeverEqual(t, b, left, right);
        if ((overloaded = InferClassOperator(t, b->op, symbol, left, right, b->right, b->h.line)) != NULL) return overloaded;
        CheckBuiltinOperands(t, b, left, right);
        if ((b->op == BOP_Eq || b->op == BOP_NotEq) && CheckNeverEqual(t, b, left, right))
            return b->caseTest ? ST_BOOL : stWithNull(TC_, ST_BOOL, NUL_MayBeUndefined);
        if (b->op == BOP_Eq || b->op == BOP_NotEq) CheckMayNeverEqual(t, b, left, right);
    }
    if (b->op == BOP_Coalesce) {
        /* `a ?? b`: the common type of both; defined when a is or b is */
        return stWithNull(TC_, JoinBranches(t, left, right, b->left, b->right, (FcExpr*)b), left->nul == NUL_Defined ? NUL_Defined : right->nul);
    }
    if (b->op == BOP_And || b->op == BOP_Or) {
        CheckLogicalOperandOf(t, b, left, b->left, right, true);
        CheckLogicalOperandOf(t, b, right, b->right, left, false);
    }
    type = InferBinaryType(t, b, left, right);
    if (type->kind == STK_Int || type->kind == STK_Word || ((b->op == BOP_Eq || b->op == BOP_NotEq) && type->kind == STK_Bool)) {
        const FcST* bits = InferBitWidths(t, b, left, right, type);
        if (bits != NULL) return stWithUnit(TC_, bits, BinaryUnit(t, b, CharAsNumber(t, left), CharAsNumber(t, right)), false);
    }
    if (type->kind == STK_Int && (left->wide | right->wide) != 0) { FcST* r = stCopy(TC_, type); r->wide = left->wide > right->wide ? left->wide : right->wide; type = r; }
    unit = BinaryUnit(t, b, CharAsNumber(t, left), CharAsNumber(t, right));
    /* (an equality that cannot meet two kinds that are never equal is defined; one of a value whose kind is not known may be undefined, as a plain bool) */
    if ((b->op == BOP_And || b->op == BOP_Or) && type->kind == STK_Bool) return LogicNull(t, left, right);
    if ((b->op == BOP_Eq || b->op == BOP_NotEq) && !b->caseTest && type->kind == STK_Bool) return stWithNull(TC_, type, EqualityIsDefined(left, right) ? NUL_Defined : NUL_Unknown);
    return stIsNumber(type) ? stWithUnit(TC_, type, unit, false) : type;
}
static const char* BinOpText(FcBinaryOp op) {
    switch (op) {
        case BOP_Add: return "+"; case BOP_Sub: return "-"; case BOP_Mod: return "%"; case BOP_Eq: return "=="; case BOP_NotEq: return "!=";
        case BOP_Lt: return "<"; case BOP_LtEq: return "<="; case BOP_Gt: return ">"; case BOP_GtEq: return ">="; case BOP_BitAnd: return "&";
        case BOP_BitOr: return "|"; case BOP_BitXor: return "#";
        default: return fcBinaryOpNames[op];
    }
}
static const FcU* BinaryUnit(FcTC* t, FcBinaryExpr* b, const FcST* left, const FcST* right) {
    const FcU* l;
    const FcU* r;
    if (!stIsNumber(left) || !stIsNumber(right) || !left->unit || !right->unit || left->unitIsDimension || right->unitIsDimension) return NULL;
    l = left->unit; r = right->unit;
    switch (b->op) {
        case BOP_Add: case BOP_Sub: case BOP_Mod: case BOP_Eq: case BOP_NotEq: case BOP_Lt: case BOP_LtEq: case BOP_Gt: case BOP_GtEq:
        case BOP_BitAnd: case BOP_BitOr: case BOP_BitXor:
            if (!fcUCompatible(l, r)) {
                Report(t, TC_UnitCode, TF(t, "'%s' and '%s' cannot be combined with '%s' (another dimension)", UnitText(t, l), UnitText(t, r), BinOpText(b->op)), b->h.line);
                return NULL;
            }
            if (fcUEquals(l, r)) return l;
            return left->kind == STK_Int && right->kind == STK_Int ? fcUFiner(l, r) : l;
        case BOP_Mul: return fcUMultiply(TC_, l, r);
        case BOP_Div: return fcUDivide(TC_, l, r);
        case BOP_ShiftLeft: case BOP_ShiftRight: case BOP_ShiftRightLogical: return l;
        default: return NULL;
    }
}
static bool HasMethodNamed(FcTC* t, const FcST* receiver, const char* name);
static bool FullyKnown(FcTC* t, const FcST* receiver);
/* A comparison with an object is a 'bool' unless an operator of a class may decide it. Which operators exist is known up front - the checker reads every
 * source of the run (the prelude, the packages, the libraries, the program: ROADMAP 24) - so the question is asked of the classes that can be the object:
 *   - a class: itself and every class derived from it (an operator is inherited and overridden);
 *   - an interface: itself (it may declare the operator) and every class that implements it, directly or through another interface or a base class;
 *   - an `any` or `object` on the left (an object may be anywhere in it): every class of the run;
 *   - anything else on the left (a number, text, bool, array, lambda, `undefined`): none - only an object on the left runs an operator (SPEC 5.11).
 * Plain: no class of that set declares 'operator==' (for `==`; '!=' asks for 'operator!=' - they are two operators), so the comparison is a 'bool' ('undefined'
 * on the right is no exception: the class's operator is called with it). Not plain ('any' - the operator may return anything): the type of the left operand
 * is not fully known, or a class of the set declares the operator, or one of them has a base the checker does not know. The answer is cached by operator
 * and type. Limit: the run is all the checker knows - a class a library or a program adds later in another run (a plugin, a program that implements the
 * interface of a package with an 'operator==') is not in the set when the package is checked alone; the type decides diagnostics only, the run time
 * calls the operator that is there (the VM and the native code look at the object, not at this type). */
static bool InterfaceFullyKnown(FcTC* t, const FcST* receiver);
/* the classes of the run that have the operator, their own or an inherited one */
static FcList* OperatorClasses(FcTC* t, const char* name) {
    FcList* with = (FcList*)fcDictGet(&t->operatorClasses, name);
    if (with) return with;
    with = fcListNew(TC_);
    FC_DICT_EACH(t->classes, e) if (HasMethodNamed(t, stClassOf(TC_, (const char*)e->key, NULL), name)) fcListAdd(TC_, with, (void*)e->key);
    fcDictPut(&t->operatorClasses, name, with);
    return with;
}
static bool PlainComparison(FcTC* t, FcBinaryOp op, const FcST* left) {
    const char* name = TF(t, "operator%s", OverloadableSymbol(op));
    bool anyLeft = left->kind == STK_Dynamic || left->kind == STK_Object;
    bool isInterface = left->kind == STK_Class && IsInterface(t, left->cls);
    const char* key;
    void* cached;
    bool plain = true;
    if (left->kind != STK_Class && !anyLeft) return true;
    if (left->kind == STK_Class && (left->cls == NULL || !(isInterface ? InterfaceFullyKnown(t, left) : FullyKnown(t, left)))) return false;
    key = TF(t, "%s|%s", name, anyLeft ? "" : left->cls);
    if (fcDictTry(&t->plainOperators, key, &cached)) return cached != NULL;
    if (isInterface) {
        if (HasMethodNamed(t, left, name)) plain = false;
        FC_DICT_EACH(t->classes, e) {
            const FcST* candidate;
            if (!plain) break;
            if (!DerivesFrom(t, (const char*)e->key, left->cls)) continue;
            candidate = stClassOf(TC_, (const char*)e->key, NULL);
            if (HasMethodNamed(t, candidate, name) || !FullyKnown(t, candidate)) plain = false;
        }
    } else {   /* (few classes have the operator: only those are asked) */
        FcList* with = OperatorClasses(t, name);
        int i;
        for (i = 0; i < with->count && plain; i++) if (anyLeft || DerivesFrom(t, (const char*)with->items[i], left->cls)) plain = false;
    }
    fcDictPut(&t->plainOperators, key, plain ? FC_IVAL(1) : NULL);
    return plain;
}
static bool fcIsBitOp(FcBinaryOp op) { return op == BOP_BitAnd || op == BOP_BitOr || op == BOP_BitXor; }
static bool fcIsShift(FcBinaryOp op) { return op == BOP_ShiftLeft || op == BOP_ShiftRight || op == BOP_ShiftRightLogical; }
static const FcST* InferBinaryType(FcTC* t, FcBinaryExpr* b, const FcST* left, const FcST* right) {
    FcBinaryOp op = b->op;
    if (fcIsBitOp(op) && left->kind == STK_Enum && stEq(left, right) && FC_VALI(fcDictGet(&t->enumNames, left->cls))) return left;
    if (fcIsComparison(op) && (left->kind == STK_Enum || right->kind == STK_Enum)) return ST_BOOL;
    if (left->kind == STK_Enum) left = ST_INT;
    if (right->kind == STK_Enum) right = ST_INT;
    /* (a char in arithmetic and the bit operators is its code, an int: `'a' + 1` is 98, `c * 2` an int; the order compares it as one) */
    if (op != BOP_And && op != BOP_Or && op != BOP_Coalesce && !(op == BOP_Add && (left->kind == STK_String || right->kind == STK_String)) && !(left->kind == STK_Char && right->kind == STK_Char && fcIsComparison(op))) {
        if (left->kind == STK_Char || (TC_BOOL_IS_NUMBER && left->kind == STK_Bool)) left = ST_INT;
        if (right->kind == STK_Char || (TC_BOOL_IS_NUMBER && right->kind == STK_Bool)) right = ST_INT;
    }
    if ((left->kind == STK_Word || right->kind == STK_Word) && !(op == BOP_And || op == BOP_Or || fcIsComparison(op)) && left->kind != STK_String && right->kind != STK_String) {
        const FcST* other = left->kind == STK_Word ? right : left;
        if (other->kind == STK_Int || other->kind == STK_Word) return op == BOP_Power && b->floatPower ? ST_FLOAT : ST_WORD;
        if (other->kind == STK_Float && !(fcIsBitOp(op) || fcIsShift(op))) return ST_FLOAT;
        return ST_DYNAMIC;
    }
    switch (op) {
        case BOP_And: case BOP_Or: return ST_BOOL;
        case BOP_Eq: case BOP_NotEq: case BOP_Lt: case BOP_LtEq: case BOP_Gt: case BOP_GtEq:
            return left->kind == STK_Class || right->kind == STK_Class ? (PlainComparison(t, op, left) ? ST_BOOL : ST_DYNAMIC) : ST_BOOL;
        case BOP_BitAnd: case BOP_BitOr: case BOP_BitXor: case BOP_ShiftLeft: case BOP_ShiftRight: case BOP_ShiftRightLogical:
            return left->kind == STK_Int && right->kind == STK_Int ? ST_INT : ST_DYNAMIC;
        default: break;
    }
    if (op == BOP_Add && (left->kind == STK_String || right->kind == STK_String)) {
        if (left->kind == STK_String) return ST_STRING;
        /* (a value of no known type, an object: text, unless a class could take the text with its own `operator+`) */
        if (left->kind == STK_Class) return PlainComparison(t, op, left) ? ST_STRING : ST_DYNAMIC;
        if (stIsDynamic(left) || left->kind == STK_Object) {
            const char* name = TF(t, "operator%s", OverloadableSymbol(op));
            FC_DICT_EACH(t->classes, e) if (HasMethodNamed(t, stClassOf(TC_, (const char*)e->key, NULL), name)) return ST_DYNAMIC;
            return ST_STRING;
        }
        return ST_STRING;
    }
    if ((op == BOP_Add || op == BOP_Sub || op == BOP_Mul || op == BOP_Mod || op == BOP_Div || op == BOP_Power)
        && ((left->kind == STK_Float && right->eitherNumber) || (right->kind == STK_Float && left->eitherNumber))) return ST_FLOAT;
    /* (a value of a unit with `coerce to unitless` counts as its number there, and that is a float: `1V * 6dB`) */
    if ((op == BOP_Mul || op == BOP_Div) && stIsNumber(left) && stIsNumber(right)
        && ((left->unit != NULL && left->unit->u.unitlessConverter != NULL) || (right->unit != NULL && right->unit->u.unitlessConverter != NULL))) return ST_FLOAT;
    switch (op) {
        case BOP_Add: case BOP_Sub: case BOP_Mul: case BOP_Mod:
            if (left->kind == STK_Int && right->kind == STK_Int) return ST_INT;
            if (stIsNumber(left) && stIsNumber(right)) return ST_FLOAT;
            return ST_DYNAMIC;
        case BOP_Power:
            if (left->kind == STK_Int && right->kind == STK_Int && !b->floatPower) return ST_INT;
            return stIsNumber(left) && stIsNumber(right) ? ST_FLOAT : ST_DYNAMIC;
        case BOP_Div:
            if (left->kind == STK_Int && right->kind == STK_Int) return ST_INT;
            return (left->kind == STK_Float && stIsNumber(right)) || (right->kind == STK_Float && stIsNumber(left)) ? ST_FLOAT : ST_DYNAMIC;
        default: return ST_DYNAMIC;
    }
}

static void CheckTakeIntoCopy(FcTC* t, const char* name, int line) {
    if (t->implicitCopies && fcDictHas(t->implicitCopies, name))
        Report(t, TC_TakeIntoCopyCode, TF(t, "'take' gives the ownership to '%s', which is an implicit copy (TC023): what it takes dies with the copy, not with the variable outside. Write 'taking %s' or 'handover %s' if that is meant.", name, name, name), line);
}

static bool fcIsTakeExpr(FcExpr* e) { return e->kind == EK_UnaryExpr && (((FcUnaryExpr*)e)->op == UOP_Take || ((FcUnaryExpr*)e)->op == UOP_TryTake); }
static void CheckIndexKind(FcTC* t, const FcST* target, const FcST* index, int line);

/* TC037 for the first parameter of an operator (operator+, GetIndex, SetIndex: the index of operator[]): when every one of that name that takes argc
 * arguments takes a 'string' there */
static void CheckOperatorText(FcTC* t, const FcST* receiver, const char* name, int argc, const FcST* index, int line) {
    FcList* candidates;
    const char* first = NULL;
    int i;
    if (!NumberTextKind(t, index)) return;
    candidates = FindMethods(t, receiver, name, argc);
    for (i = 0; i < candidates->count; i++) {
        FcCand* cand = (FcCand*)candidates->items[i];
        FcLambdaParam* p0 = cand->method->params->count > 0 ? (FcLambdaParam*)cand->method->params->items[0] : NULL;
        const FcST* declared = p0 && !p0->byRef ? Declared(t, p0->type, p0->arrayRanks->count, cand->map) : NULL;
        if (declared == NULL || stIsDynamic(declared) || declared->kind != STK_String) return;
        if (!first) first = p0->name;
    }
    if (first) CheckNumberAsText(t, index, ST_STRING, TF(t, "parameter '%s' of 'operator%s' of '%s'", first, OperatorText(t, name), S_(t, receiver)), line);
}

/* an object, a string, an enum value that is certainly there: everything but `undefined` and what is known to be possibly undefined (a value of
 * these kinds is not tracked further - TC022 says only what is known) */
static bool CertainlyDefinedObject(const FcST* value) { return value->kind != STK_Undefined && value->nul != NUL_MayBeUndefined && !(value->pin != NULL && value->pin->flipped && !value->pin->array); }
/* An assignment to a pinned `var`, or to an element through one (`a[i] = x`): true - the variable keeps the type of its statement; a value that is not
 * certainly defined flips its pin (PinFlip: "may be undefined" for the whole scope). */
static bool PinAssign(FcTC* t, FcAssignExpr* a, const FcST* value, const FcST* indexedTarget) {
    FcVarPin* pin = NULL;
    FcVarPin* on = NULL;
    const FcST* held = NULL;
    bool certain;
    int i;
    if (a->target->kind == EK_IndexExpr) {
        if (indexedTarget == NULL || indexedTarget->kind != STK_Array || (pin = indexedTarget->pin) == NULL || !pin->array) return false;
        if (pin->flipped) return true;
        certain = CertainlyDefined(value, a->value, &on);
        if (!certain) PinFlip(t, pin);
        else if (on != NULL && on != pin) fcListAdd(TC_, on->dependents, pin);
        return true;
    }
    if (a->target->kind != EK_IdentifierExpr) return false;
    for (i = t->scopes->count - 1; i >= 0; i--) {
        void* cur;
        if (fcDictTry((FcDict*)t->scopes->items[i], ((FcIdentifierExpr*)a->target)->name, &cur)) { pin = cur ? ((const FcST*)cur)->pin : NULL; held = (const FcST*)cur; break; }
    }
    if (pin == NULL) return false;
    if (pin->array) {
        FcLitArray* lit = a->value->kind == EK_ArrayLiteralExpr ? (FcLitArray*)fcDictGet(t->rr->literalArrays, a->value) : NULL;
        if (lit != NULL && lit->own != NULL) {
            /* (a `var` has no declaration that types an array at run time: the literal is typed by its values, where they are of the variable's
             * element type - and as defined as the variable is) */
            const FcST* own = Infer(t, a->value);
            const FcST* cur = Lookup(t, pin->name);
            if (own->kind == STK_Array && own->element && cur->kind == STK_Array && cur->element && own->element->kind == cur->element->kind
                && (own->element->kind != STK_Class || streq0(own->element->cls, cur->element->cls))) {
                lit->element = lit->own; lit->ofVar = true;
                if (pin->flipped) lit->defined = false;
                else if (!lit->defined) PinFlip(t, pin);
                else { fcListAdd(TC_, pin->lits, lit); lit->owner = pin; }
            } else if (!pin->flipped) PinFlip(t, pin);
            return true;
        }
        if (pin->flipped) return true;
        if (value->kind == STK_Array && value->element != NULL && value->element->nul == NUL_Defined) return true;
        if (value->kind == STK_Array && (on = PinLive(value->element)) != NULL && on->array) { if (on != pin) fcListAdd(TC_, on->dependents, pin); return true; }
        PinFlip(t, pin);
        return true;
    }
    if (pin->flipped) return true;
    if (stIsValueKind(held)) {   /* (a value: whatever is not known to be defined may be undefined, as for a declared variable) */
        certain = value->nul == NUL_Defined || (value->nul == NUL_Inferred && (value->pin == NULL || !value->pin->flipped));
        on = PinLive(value);
        /* (nothing known of the value: the variable is as unknown, from its statement on - no report, and no defined value for others) */
        /* (a variable that began with a value of which nothing is known: as before, its state follows the assignments - undefined still flips it) */
        if (pin->open && value->kind != STK_Undefined && value->nul != NUL_MayBeUndefined && !(value->pin != NULL && value->pin->flipped)) {
            if (on != NULL && on != pin) fcListAdd(TC_, on->dependents, pin);
            return false;
        }
        if (value->nul != NUL_Defined && value->pin != NULL && value->pin->open) certain = false;
    } else { certain = CertainlyDefinedObject(value); on = PinLive(value); }
    if (!certain) PinFlip(t, pin);
    else if (on != NULL && on != pin && value->nul != NUL_Defined) fcListAdd(TC_, on->dependents, pin);
    return true;
}

/* `q => { q = x }`: the parameter has the type of its target, which the resolver did not know - its width and its array typing at the store */
static void TypeContextParamStore(FcTC* t, FcIdentifierExpr* id) {
    FcLambdaParam* p = ParamOf(t, id->name);
    FcTypeRef* type = p != NULL && p->type == NULL ? (FcTypeRef*)fcDictGet(t->rr->contextParamTypes, p) : NULL;
    FcResolvedRef* ref = type != NULL ? (FcResolvedRef*)fcDictGet(t->refs, id) : NULL;
    if (ref == NULL || ref->kind != RR_Local) return;
    if (type->arrayRank > 0) {
        ref->arrayRank = type->arrayRank;
        ref->arrayElem = fcTrCopy(TC_, type);
        ref->arrayElem->arrayRank = 0;
        ref->width = fcTrArrayWidthCode(TC_, ref->arrayElem, ref->arrayRank);
    } else ref->width = fcTrWidthCode(type);
}
/* A store into a field of an object whose class is not known here: nothing has checked the unit of the value (openFieldStores) */
static void NoteOpenFieldStore(FcTC* t, FcExpr* value, const FcST* target) {
    if (stIsDynamic(target) || target->kind == STK_Object) fcSetAdd(t->rr->openFieldStores, value); else fcDictRemove(t->rr->openFieldStores, value);
}
static const FcST* InferAssign(FcTC* t, FcAssignExpr* a) {
    const FcST* target;
    const FcST* value;
    const char* what;
    const char* parameter = NULL;   /* TC037: the value goes into a parameter (a property's setter, an indexer's) */
    const FcST* overloadedIndex = NULL;   /* the index of a write through `operator[]` of several overloads: they are chosen with the value */
    const FcST* indexed = NULL;
    const FcST* indexedArray = NULL;   /* (the target is an element of this array: its width, CheckWidthElementStore) */
    const FcST* indexedTarget = NULL;   /* (the static type of `a` in `a[i] = x`) */
    const FcST* asked;
    bool targetCast;   /* (`a[i] = x!`, `a[i]! += x`: the element must fit) */
    int i;
    if (a->target->kind == EK_IdentifierExpr && fcIsTakeExpr(a->value)) CheckTakeIntoCopy(t, ((FcIdentifierExpr*)a->target)->name, a->h.line);
    switch (a->target->kind) {
        case EK_IdentifierExpr: {
            const char* name = ((FcIdentifierExpr*)a->target)->name;
            bool scoped = false;
            CheckImplicitThisAccess(t, (FcIdentifierExpr*)a->target, MU_Write);
            target = Lookup(t, name);
            if (!a->pattern) AssignedPatternVar(t, name);
            for (i = 0; i < t->scopes->count && !scoped; i++) if (fcDictHas((FcDict*)t->scopes->items[i], name)) scoped = true;
            if (!scoped && t->cls != NULL && IsPropertyMember(t, ThisClass(t), name)) parameter = TF(t, "the setter of the property '%s'", name);
            break;
        }
        case EK_MemberExpr:
            target = InferMember(t, (FcMemberExpr*)a->target, MU_Write);
            if (IsPropertyMember(t, t->memberReceiver, ((FcMemberExpr*)a->target)->name)) parameter = TF(t, "the setter of the property '%s'", ((FcMemberExpr*)a->target)->name);
            break;
        case EK_IndexExpr: {
            FcIndexExpr* ix = (FcIndexExpr*)a->target;
            const FcST* tt = Infer(t, ix->target);
            const FcST* index = InferExpected(t, ix->index, IndexKeyType(t, tt, ix->index, "SetIndex", 2));
            FcMethodDecl* setter;
            FcDict* map;
            CheckIndexKind(t, tt, index, ix->h.line);
            NoteReceiverTypeArgs(t, (FcExpr*)ix, tt);
            indexedTarget = tt;
            if (tt->kind == STK_Array) { target = tt->element; indexedArray = tt; FrozenStore(t, tt, ix->h.line); }
            else if (tt->kind == STK_Class && (setter = FindMethod(t, tt, "SetIndex", 2, &map)) != NULL) {
                FcLambdaParam* p1 = (FcLambdaParam*)setter->params->items[1];
                target = DeclaredOrDynamic(t, p1->type, p1->arrayRanks->count, map);
                CheckOperatorText(t, tt, "SetIndex", 2, index, ix->h.line);
                IndexOperator(t, tt, "SetIndex", 2, index, NULL, ix->index, ix->h.line);
                if (!p1->byRef) parameter = TF(t, "parameter '%s' of 'operator[]' of '%s'", p1->name, S_(t, tt));
            } else {
                target = ST_DYNAMIC;
                if (tt->kind == STK_Class) { overloadedIndex = index; indexed = tt; }
            }
            break;
        }
        case EK_UnaryExpr: target = ((FcUnaryExpr*)a->target)->op == UOP_Dereference ? InferUnary(t, (FcUnaryExpr*)a->target) : ST_DYNAMIC; break;
        default: target = ST_DYNAMIC; break;
    }
    if (a->cast == '!' && a->value->kind == EK_TypeCoerceExpr && target->kind != STK_Int && target->kind != STK_Float && target->kind != STK_Char && target->kind != STK_Word) {
        /* (`d! = animal`: the cast to the type of d, `animal!Dog`; into `any` everything goes) */
        FcTypeCoerceExpr* cast = (FcTypeCoerceExpr*)a->value;
        FcTypeRef* to = stIsDynamic(target) || target->kind == STK_Object ? NULL : TypeRefOfST(t, target);
        if (to != NULL && to->arrayRank == 0 && streq0(to->baseName, "bool")) cast->targetTypeKeyword = TT_KwBool;
        else if (to != NULL && to->arrayRank == 0 && streq0(to->baseName, "string")) cast->targetTypeKeyword = TT_KwString;
        else if (to != NULL) cast->targetClass = to;
        else if (stIsDynamic(target) || target->kind == STK_Object) { a->value = cast->operand; a->cast = 0; }
    }
    asked = target;
    if (IsTargetCast(a->value) && indexedArray != NULL && indexedArray->closedArray && indexedArray->elemBits && stIsNumber(target) && !target->raw && !target->bits) {
        FcST* narrow = stCopy(TC_, target);   /* (`a[0] = x$`, `a[0]$ += x` of an `int[8] a[]`: the cast to the width) */
        narrow->bits = indexedArray->elemBits;
        asked = narrow;
    }
    NoteWide(t, a->target, target);
    targetCast = IsTargetCast(a->value) && !((FcTypeCoerceExpr*)a->value)->cut;
    value = InferExpected(t, a->value, asked);
    if (overloadedIndex != NULL) IndexOperator(t, indexed, "SetIndex", 2, overloadedIndex, value, ((FcIndexExpr*)a->target)->index, a->h.line);
    if (a->target->kind == EK_IdentifierExpr && fcDictCount(&t->pendingVars) > 0) TypePendingVar(t, (FcIdentifierExpr*)a->target, value);
    if (t->deriveDefined && (a->target->kind == EK_MemberExpr || (a->target->kind == EK_IdentifierExpr && IsFieldRef(t, (FcIdentifierExpr*)a->target))))
        NoteFieldWrite(t, a->target, a->target->kind == EK_MemberExpr ? ((FcMemberExpr*)a->target)->name : ((FcIdentifierExpr*)a->target)->name, a->value, value);
    what = a->target->kind == EK_IdentifierExpr ? TF(t, "'%s'", ((FcIdentifierExpr*)a->target)->name) : a->target->kind == EK_MemberExpr ? TF(t, "'%s'", ((FcMemberExpr*)a->target)->name)
        : a->target->kind == EK_IndexExpr ? "an element" : "the target";
    {   /* (`b += x`: the store converts to a width without a cast - it checks at run time that the sum fits; TYPING 4.2.1) */
        bool outerCut = t->cutStore;
        FcBinaryExpr* sum = a->cast ? NULL : fcCompoundOf(a);
        t->cutStore = sum != NULL;
        t->intoParam = a->target->kind == EK_IdentifierExpr && ParamOf(t, ((FcIdentifierExpr*)a->target)->name) != NULL;
        t->intoField = a->target->kind == EK_MemberExpr || (a->target->kind == EK_IdentifierExpr && IsFieldRef(t, (FcIdentifierExpr*)a->target));
        CheckAssignableAt(t, value, target, a->h.line, what, TC_AssignCode, a->value, parameter);
        t->intoParam = t->intoField = false;
        if (a->target->kind == EK_MemberExpr) NoteOpenFieldStore(t, a->value, target);
        NoteLambdaStore(t, a->value, value, target);
        if (indexedArray != NULL && fcDictHas(t->rr->lambdaStores, a->value)) fcSetAdd(t->rr->lambdaElementStores, a->value);
        if (indexedArray != NULL) { CheckWidthElementStore(t, indexedArray, value, a->value, a->h.line); NoteDynamicElementStore(t, indexedArray, value, a->value); }
        /* (an element store through an array whose type is not known here - `any a = buf; a[0] = 300`: the run time checks that a number fits the element's
         * width, like `!` - TYPING 8 phase 4) */
        else if (a->target->kind == EK_IndexExpr && !t->cutStore && (target == ST_DYNAMIC || stIsDynamic(target)) && overloadedIndex == NULL
            && (value->kind == STK_Int || value->kind == STK_Float || value->kind == STK_Word || value->kind == STK_Dynamic)) {
            if (indexedTarget != NULL && (indexedTarget->kind == STK_Dynamic || indexedTarget->kind == STK_Object)) fcSetAdd(t->rr->dynamicElementStores, a);
        }
        if ((targetCast || (sum != NULL && (sum->checked || sum->op == BOP_Mod))) && a->target->kind == EK_IndexExpr && overloadedIndex == NULL) NoteSumElement(t, a, indexedArray, indexedTarget, value);
        NoteVarWidth(t, a->target, target, value, a->value, sum != NULL && !sum->checked);
        t->cutStore = outerCut;
    }
    if (a->target->kind == EK_IdentifierExpr) {
        FcTypeRef* localType = LocalType(t, ((FcIdentifierExpr*)a->target)->name);
        if (localType) GuardLocalValue(t, a->value, value, target, localType, ((FcIdentifierExpr*)a->target)->name);
        TypeContextParamStore(t, (FcIdentifierExpr*)a->target);
    }
    if (a->target->kind == EK_IdentifierExpr) CheckedAssign(t, a, value);
    if (t->flowAssign == a) FlowAssigned(t, ((FcIdentifierExpr*)a->target)->name, FlowOperand(t, a->value, value));
    if (PinAssign(t, a, value, indexedTarget)) { /* a `var`: typed at its statement - nothing changes here but its pin */ }
    else if (a->target->kind == EK_IdentifierExpr && stIsValueKind(target) && target->nul != NUL_Defined)
        for (i = t->scopes->count - 1; i >= 0; i--) {
            void* cur;
            if (fcDictTry((FcDict*)t->scopes->items[i], ((FcIdentifierExpr*)a->target)->name, &cur)) {
                fcDictPut((FcDict*)t->scopes->items[i], ((FcIdentifierExpr*)a->target)->name,
                    (void*)stWithNull(TC_, (const FcST*)cur, value->nul == NUL_Defined || value->nul == NUL_Inferred ? NUL_Inferred : NUL_MayBeUndefined));
                break;
            }
        }
    else if (a->target->kind == EK_IdentifierExpr && HoldsUndefinedAsObject(target) && target->nul != NUL_Defined)
        for (i = t->scopes->count - 1; i >= 0; i--) {
            void* cur;
            if (fcDictTry((FcDict*)t->scopes->items[i], ((FcIdentifierExpr*)a->target)->name, &cur)) {
                fcDictPut((FcDict*)t->scopes->items[i], ((FcIdentifierExpr*)a->target)->name,
                    (void*)stWithNull(TC_, (const FcST*)cur, value->nul == NUL_Defined || value->nul == NUL_Inferred ? NUL_Inferred : value->nul));
                break;
            }
        }
    if (a->value->kind == EK_UnaryExpr && ((FcUnaryExpr*)a->value)->op == UOP_TryTake) return stWithNull(TC_, ST_BOOL, NUL_Defined);
    return stIsDynamic(target) ? value : target;
}

/* The type of the index of `operator[]` of a class, for a method reference as the index (`handlers[this.OnClick]`, SPEC 4.2.2: its target type); NULL else */
static const FcST* IndexKeyType(FcTC* t, const FcST* target, FcExpr* index, const char* accessor, int argc) {
    FcMethodDecl* m;
    FcDict* map;
    FcLambdaParam* p;
    if ((index->kind != EK_MemberExpr && index->kind != EK_IdentifierExpr) || target->kind != STK_Class || (m = FindMethod(t, target, accessor, argc, &map)) == NULL || m->params->count < 1) return NULL;
    p = (FcLambdaParam*)m->params->items[0];
    return p->byRef ? NULL : Declared(t, p->type, p->arrayRanks->count, map);
}
static void CheckIndexKind(FcTC* t, const FcST* target, const FcST* index, int line) {
    if ((target->kind == STK_Array || target->kind == STK_String) && NeverKind(index, false))
        ReportError(t, TC_KindCode, TF(t, "An index must be an int, not a value of type '%s': the access always fails at run time", S_(t, index)), line);
}
static void CheckSizeKind(FcTC* t, const FcST* size, const char* what, int line) {
    if (NeverKind(size, false))
        ReportError(t, TC_KindCode, TF(t, "The size of %s must be an int, not a value of type '%s': 'new' always fails at run time", what, S_(t, size)), line);
}
/* `e[i]` of an `IReadOnlyList<int> e`: it may be the view of an array without an element type, which takes other values later - the read checks its element, as
 * `foreach` does */
static const FcST* GuardViewRead(FcTC* t, FcExpr* read, const FcST* target, const FcST* element) {
    FcTypeRef* type;
    if (!streq0(target->cls, "IReadOnlyList") || element->kind == STK_Array || element->kind == STK_Lambda || element->kind == STK_Undefined || element->kind == STK_Object || element->kind == STK_Dynamic) return element;
    if ((type = ContextParamType(t, element)) == NULL || type->arrayRank != 0 || type->lambdaSignature != NULL) return element;
    type->nonNull = false;
    fcPutGuard(t, read, type, TF(t, "The element of '%s'", S_(t, target)));
    ((FcLocalGuard*)fcDictGet(t->rr->localGuards, read))->atRead = true;
    return element;
}
static const FcST* InferIndex(FcTC* t, FcIndexExpr* ix) {
    const FcST* target = Infer(t, ix->target);
    const FcST* index = InferExpected(t, ix->index, IndexKeyType(t, target, ix->index, "GetIndex", 1));
    FcMethodDecl* getter;
    FcDict* map;
    CheckIndexKind(t, target, index, ix->h.line);
    NoteReceiverTypeArgs(t, (FcExpr*)ix, target);
    if (target->kind == STK_Class) CheckOperatorText(t, target, "GetIndex", 1, index, ix->h.line);
    if (target->kind == STK_Array) {
        if (target->closedArray && target->elemBits) fcDictPut(&t->elementWidths, ix, FC_IVAL(target->elemBits)); else fcDictRemove(&t->elementWidths, ix);
        return ElementRead(t, target);
    }
    if (target->kind == STK_String) return ST_CHAR;
    if (target->kind == STK_Class) {
        const FcST* overloaded = IndexOperator(t, target, "GetIndex", 1, index, NULL, ix->index, ix->h.line);
        if ((getter = FindMethod(t, target, "GetIndex", 1, &map)) != NULL) {
            const FcST* type = getter->returnType ? DeclaredOrDynamic(t, getter->returnType, 0, map) : ST_DYNAMIC;
            return Checked(getter->h.source) ? MayBeUndefined(t, type) : GuardViewRead(t, (FcExpr*)ix, target, CollectionRead(t, target, type));   /* (an `operator[]` of the program: like the result of a method) */
        }
        if (overloaded) return CollectionRead(t, target, overloaded);
    }
    return ST_DYNAMIC;
}

/* CheckSwitchOverEnum: the members of the enum as fcEnumTypeOf has them */
static void CheckSwitchOverEnum(FcTC* t, const char* enumName, FcList* caseValues, int line) {
    FcEnumDecl* type = NULL;
    FcDict* covered = fcDictNew(TC_, FC_KEY_STR);
    FcDict* seenNames = fcDictNew(TC_, FC_KEY_STR);
    FcList* missing = fcListNew(TC_);
    FcBuf b = {0};
    int64_t next = 0;
    int i;
    for (i = 0; i < caseValues->count; i++) {
        FcResolvedRef* r = (FcResolvedRef*)fcDictGet(t->refs, caseValues->items[i]);
        if (r && r->kind == RR_EnumMember && r->enumType && streq0(r->enumType, enumName)) {
            type = (FcEnumDecl*)fcDictGet(&t->enumDecls, r->enumType);
            fcSetAdd(covered, fcFmt(TC_, "%" PRId64, r->value));
        } else return;
    }
    if (type == NULL) return;
    for (i = 0; i < type->members->count; i++) {
        FcEnumMember* m = (FcEnumMember*)type->members->items[i];
        int64_t value = m->valueExpr && m->valueExpr->kind == EK_LiteralExpr && ((FcLiteralExpr*)m->valueExpr)->value.kind == VK_Int ? ((FcLiteralExpr*)m->valueExpr)->value.i : next;
        next = value + 1;
        if (!fcSetAdd(seenNames, m->name)) continue;
        if (!fcDictHas(covered, fcFmt(TC_, "%" PRId64, value)) && !fcListHasStr(missing, m->name)) fcListAdd(TC_, missing, (void*)m->name);
    }
    if (missing->count == 0) return;
    for (i = 0; i < missing->count; i++) { if (i) fcBufStr(&b, ", "); fcBufStr(&b, (const char*)missing->items[i]); }
    Report(t, TC_SwitchMissingCode, TF(t, "The switch over '%s' has no case for %s (add the cases or a 'case default')", enumName, fcBufDone(TC_, &b)), line);
}

#include "typechecker3.c"
