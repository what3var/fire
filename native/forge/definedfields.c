/* native/forge/definedfields.c - the fields declared `defined` while their object is made (SPEC 8.10b; DECISIONS "Lücken der Typisierung", `defined` fields):
 *  - a value type (a number, bool, char, word, string, enum) has its first value from the very start (rr->earlyFields: the constructor stores it before
 *    the one of the base class runs) - only where something could look: the base classes or an initializer reach the object;
 *  - an object has none before its initializer or its constructor gave it one: a read or a `return` before that is the error TC069; where the checker does
 *    not see it (a method the constructor or a base class calls, `this` handed on), the read throws (rr->lateReads). A field nothing can reach before it is
 *    set is read without a check, everywhere (included by typechecker4.c). */

static bool dfIsObject(FcTC* t, const FcFieldDecl* fd) {
    const FcTypeRef* type = fd->type;
    const FcST* s;
    if (fd->isStatic || type == NULL || !type->nonNull || type->pointerDepth || type->arrayRank || type->lambdaSignature || fd->arrayRanks->count > 0) return false;
    s = Declared(t, type, 0, NULL);
    return s != NULL && s->kind == STK_Class;
}
static bool dfIsValue(FcTC* t, const FcFieldDecl* fd) {
    const FcTypeRef* type = fd->type;
    const FcST* s;
    if (fd->isStatic || type == NULL || !type->nonNull || type->pointerDepth || type->arrayRank || type->lambdaSignature || fd->arrayRanks->count > 0) return false;
    s = Declared(t, type, 0, NULL);
    return s != NULL && (stIsValueKind(s) || s->kind == STK_String || s->kind == STK_Word || s->kind == STK_Enum);
}
/* the name of a member of `this` an expression is (`this.n`, `n`), NULL else */
static const char* dfOwnMember(FcTC* t, const FcExpr* e) {
    if (e->kind == EK_MemberExpr && ((const FcMemberExpr*)e)->target->kind == EK_ThisExpr) return ((const FcMemberExpr*)e)->name;
    if (e->kind == EK_IdentifierExpr) {
        FcResolvedRef* r = (FcResolvedRef*)fcDictGet(t->refs, e);
        if (r != NULL && r->kind == RR_ImplicitThisMember) return ((const FcIdentifierExpr*)e)->name;
    }
    return NULL;
}
static bool dfPlainField(const FcClassDecl* decl, const char* name) {
    int i;
    for (i = 0; i < decl->members->count; i++) {
        const FcFieldDecl* fd = (const FcFieldDecl*)decl->members->items[i];
        if (fd->h.kind == SK_FieldDecl && streq0(fd->name, name)) return true;
    }
    return false;
}
/* Can other code get at the object here? `this` as a value, a method or a property of it, a lambda that has it - not a field of the class itself. */
static bool dfReaches(FcTC* t, const FcClassDecl* decl, FcNodeTag tag, void* root) {
    FcNodes n;
    int i, k, own = 0, all = 0;
    if (root == NULL) return false;
    n = AstNodes(t, tag, root);
    for (i = 0; i < n.nodes->count; i++) {
        const FcExpr* e = (const FcExpr*)n.nodes->items[i];
        const char* name;
        if (FC_VALI(n.tags->items[i]) != FN_EXPR) continue;
        if (e->kind == EK_BaseExpr) return true;
        if (e->kind == EK_ThisExpr) all++;
        if ((name = dfOwnMember(t, e)) != NULL) {
            if (e->kind == EK_MemberExpr) own++;
            if (!dfPlainField(decl, name)) return true;
        }
        if (e->kind == EK_LambdaExpr) {
            FcNodes in = AstNodes(t, FN_EXPR, (void*)e);
            for (k = 1; k < in.nodes->count; k++)
                if (FC_VALI(in.tags->items[k]) == FN_EXPR && (((const FcExpr*)in.nodes->items[k])->kind == EK_ThisExpr || dfOwnMember(t, (const FcExpr*)in.nodes->items[k]) != NULL)) return true;
        }
    }
    return all > own;
}
/* can a `defined Dog dog` be read before it has its object? */
static bool dfLate(FcTC* t, FcClassDecl* decl, FcFieldDecl* fd) {
    int i, k;
    if (!BaseConstructionSafe(t, decl, fd, true)) return true;
    for (i = 0; i < decl->members->count; i++) {
        FcFieldDecl* f = (FcFieldDecl*)decl->members->items[i];
        if (f == fd && fd->initializer != NULL) return dfReaches(t, decl, FN_EXPR, fd->initializer);
        if (f->h.kind == SK_FieldDecl && !f->isStatic && dfReaches(t, decl, FN_EXPR, f->initializer)) return true;
    }
    for (i = 0; i < decl->members->count; i++) {
        FcConstructorDecl* ctor = (FcConstructorDecl*)decl->members->items[i];
        if (ctor->h.kind != SK_ConstructorDecl) continue;
        for (k = 0; k < ctor->body->statements->count; k++) {
            FcStmt* s = (FcStmt*)ctor->body->statements->items[k];
            if (dfReaches(t, decl, FN_STMT, s)) return true;
            if ((s->kind == SK_ExprStmt && fcSetsField(((FcExprStmt*)s)->expression, fd->name)) || (s->kind == SK_IfStmt && fcSetsField(((FcIfStmt*)s)->condition, fd->name))) break;
        }
    }
    return false;
}

/* ---- the reads ---- */
typedef struct DfField { FcClassDecl* decl; FcFieldDecl* fd; int late; } DfField;   /* late: -1 not known yet */
/* the fields of objects declared `defined`, by name (there are few: nothing is looked for in a program without one) */
static FcDict* dfFields(FcTC* t) {
    if (t->definedObjects == NULL) {
        t->definedObjects = fcDictNew(TC_, FC_KEY_STR);
        FC_DICT_EACH(t->classes, e) {
            FcClassDecl* decl = (FcClassDecl*)e->value;
            FcClassDecl* outer = t->cls;
            int i;
            t->cls = decl;
            for (i = 0; i < decl->members->count; i++) {
                FcFieldDecl* fd = (FcFieldDecl*)decl->members->items[i];
                if (fd->h.kind == SK_FieldDecl && dfIsObject(t, fd)) {
                    FcList* l = (FcList*)fcDictGet(t->definedObjects, fd->name);
                    DfField* f = (DfField*)fcAlloc(TC_, sizeof *f);
                    if (l == NULL) { l = fcListNew(TC_); fcDictPut(t->definedObjects, fd->name, l); }
                    f->decl = decl; f->fd = fd; f->late = -1;
                    fcListAdd(TC_, l, f);
                }
            }
            t->cls = outer;
        }
    }
    return t->definedObjects;
}
/* `expr` reads the field `name` of an object of the class `cls` (NULL: not known, `any`) */
static void NoteDefinedRead(FcTC* t, FcExpr* expr, const char* cls, const char* name) {
    FcList* l = (FcList*)fcDictGet(dfFields(t), name);
    int i;
    if (l == NULL || cls == NULL) return;
    for (i = 0; i < l->count; i++) {
        DfField* f = (DfField*)l->items[i];
        if (!streq0(cls, f->decl->name) && !DerivesFrom(t, cls, f->decl->name)) continue;
        if (f->late < 0) f->late = dfLate(t, f->decl, f->fd) ? 1 : 0;
        if (f->late) fcDictPut(t->rr->lateReads, expr, (void*)TF(t, "The field '%s' of '%s' is read before it has its object: it is 'defined %s', and the constructor (or its initializer) has not run that far",
            f->fd->name, PlainName(t, f->decl->name), fcTrString(TC_, f->fd->type)));
        return;
    }
}

/* ---- the first values of value types ---- */
static void dfEarlyFields(FcTC* t, FcClassDecl* decl) {
    bool reached = false, base = false, known = false;
    int i;
    for (i = 0; i < decl->members->count; i++) {
        FcFieldDecl* fd = (FcFieldDecl*)decl->members->items[i];
        if (fd->h.kind != SK_FieldDecl || fd->isStatic) continue;
        if (!reached && dfReaches(t, decl, FN_EXPR, fd->initializer)) reached = true;
        if (dfIsValue(t, fd)) {
            if (!reached && !known) { known = true; base = !BaseConstructionSafe(t, decl, NULL, true); }
            if (reached || base) fcSetAdd(t->rr->earlyFields, fd);
        }
    }
}

/* ---- TC069: a read or a `return` in the constructor before the field is set ---- */
typedef struct DfFlow { FcFieldDecl* fd; bool set, maybe, dead, said; } DfFlow;
static void dfJoin(DfFlow* into, const DfFlow* a, const DfFlow* b) {
    into->said = a->said || b->said;
    if (a->dead && b->dead) { into->dead = true; into->set = a->set; into->maybe = a->maybe || b->maybe; return; }
    into->dead = false;
    into->set = (a->dead || a->set) && (b->dead || b->set);
    into->maybe = (!a->dead && a->maybe) || (!b->dead && b->maybe);
}
static void dfNode(FcTC* t, DfFlow* f, FcNodeTag tag, void* node);
static void dfKids(FcTC* t, DfFlow* f, FcNodeTag tag, void* node) {
    FcList* kt = fcListNew(TC_);
    FcList* kn = fcListNew(TC_);
    int i;
    fcKids(t, tag, node, false, kt, kn);
    for (i = 0; i < kn->count; i++) dfNode(t, f, (FcNodeTag)FC_VALI(kt->items[i]), kn->items[i]);
}
static void dfBranch(FcTC* t, DfFlow* f, FcNodeTag tag, void* node) {   /* (what may run or not, once or often) */
    DfFlow in = *f;
    if (node == NULL) return;
    dfNode(t, &in, tag, node);
    f->said = in.said;
    f->maybe = f->maybe || in.maybe;
}
static void dfExpr(FcTC* t, DfFlow* f, FcExpr* e) {
    const char* own;
    switch (e->kind) {
        case EK_LambdaExpr: return;   /* (runs later: checked at run time) */
        case EK_AssignExpr: {
            FcAssignExpr* a = (FcAssignExpr*)e;
            dfNode(t, f, FN_EXPR, a->value);
            if ((own = dfOwnMember(t, a->target)) == NULL) dfKids(t, f, FN_EXPR, a->target);
            else if (streq0(own, f->fd->name)) f->set = f->maybe = true;
            return;
        }
        case EK_BinaryExpr: {
            FcBinaryExpr* b = (FcBinaryExpr*)e;
            dfNode(t, f, FN_EXPR, b->left);
            if (b->op == BOP_And || b->op == BOP_Or || b->op == BOP_Coalesce) dfBranch(t, f, FN_EXPR, b->right);
            else dfNode(t, f, FN_EXPR, b->right);
            return;
        }
        case EK_ConditionalExpr: {
            FcConditionalExpr* c = (FcConditionalExpr*)e;
            DfFlow a, b;
            dfNode(t, f, FN_EXPR, c->condition);
            a = b = *f;
            dfNode(t, &a, FN_EXPR, c->then);
            b.said = a.said;
            dfNode(t, &b, FN_EXPR, c->otherwise);
            dfJoin(f, &a, &b);
            return;
        }
        case EK_CatchExpr: dfBranch(t, f, FN_EXPR, ((FcCatchExpr*)e)->operand); return;   /* (it may have thrown before it set anything) */
        default: break;
    }
    if (!f->maybe && !f->dead && !f->said && (own = dfOwnMember(t, e)) != NULL && streq0(own, f->fd->name)) {
        f->said = true;
        ReportError(t, TC_EarlyFieldCode, TF(t, "'%s' is read before the constructor has set it: it is 'defined %s' and has no object yet - set it first (this.%s = ...)",
            f->fd->name, fcTrString(TC_, f->fd->type), f->fd->name), e->line);
    }
    dfKids(t, f, FN_EXPR, e);
}
static void dfNode(FcTC* t, DfFlow* f, FcNodeTag tag, void* node) {
    FcStmt* s = (FcStmt*)node;
    if (node == NULL) return;
    if (tag == FN_EXPR) { dfExpr(t, f, (FcExpr*)node); return; }
    if (tag != FN_STMT) return;
    switch (s->kind) {
        case SK_ReturnStmt:
            dfKids(t, f, tag, node);
            if (!f->set && !f->dead && !f->said) {
                f->said = true;
                ReportError(t, TC_EarlyFieldCode, TF(t, "The constructor returns before it has set '%s': it is 'defined %s' and would have no object for good - set it before the 'return', or give the field an initializer",
                    f->fd->name, fcTrString(TC_, f->fd->type)), s->line);
            }
            f->dead = true;
            return;
        case SK_ThrowStmt: case SK_TerminateStmt: dfKids(t, f, tag, node); f->dead = true; return;
        case SK_IfStmt: {
            FcIfStmt* i = (FcIfStmt*)s;
            DfFlow a, b;
            dfNode(t, f, FN_EXPR, i->condition);
            a = b = *f;
            dfNode(t, &a, FN_STMT, i->then);
            b.said = a.said;
            dfNode(t, &b, FN_STMT, i->otherwise);
            if (i->undefinedBranch != NULL) {
                DfFlow u = *f;
                u.said = b.said;
                dfNode(t, &u, FN_STMT, i->undefinedBranch);
                dfJoin(&b, &b, &u);
            }
            dfJoin(f, &a, &b);
            return;
        }
        case SK_WhileStmt: dfNode(t, f, FN_EXPR, ((FcWhileStmt*)s)->condition); dfBranch(t, f, FN_STMT, ((FcWhileStmt*)s)->body); return;
        case SK_DoWhileStmt: dfBranch(t, f, FN_STMT, ((FcDoWhileStmt*)s)->body); dfNode(t, f, FN_EXPR, ((FcDoWhileStmt*)s)->condition); return;
        case SK_ForStmt:
            dfNode(t, f, FN_STMT, ((FcForStmt*)s)->init);
            dfNode(t, f, FN_EXPR, ((FcForStmt*)s)->condition);
            dfBranch(t, f, FN_STMT, ((FcForStmt*)s)->body);
            dfBranch(t, f, FN_EXPR, ((FcForStmt*)s)->increment);
            return;
        case SK_ForeachStmt: dfNode(t, f, FN_EXPR, ((FcForeachStmt*)s)->iterable); dfBranch(t, f, FN_STMT, ((FcForeachStmt*)s)->body); return;
        case SK_TryStmt: {
            FcTryStmt* ts = (FcTryStmt*)s;
            DfFlow body = *f, all;
            int i;
            dfNode(t, &body, FN_STMT, ts->tryBlock);
            all = body;
            for (i = 0; i < ts->catches->count; i++) {
                DfFlow c = *f;
                c.maybe = f->maybe || body.maybe; c.said = all.said;
                dfNode(t, &c, FN_STMT, ((FcCatchClause*)ts->catches->items[i])->body);
                dfJoin(&all, &all, &c);
            }
            *f = all;
            dfNode(t, f, FN_STMT, ts->finallyBlock);
            return;
        }
        case SK_FireStmt: return;   /* (runs in parallel or later) */
        default: dfKids(t, f, tag, node); return;
    }
}
/* (FcCtx.lastSourceOnly) nothing of the class lies in the source that is reported: earlyFields is for the code alone */
static bool dfOther(FcTC* t, FcClassDecl* decl) {
    int i;
    if (!TC_->lastSourceOnly || decl->h.source >= t->reportFrom) return false;
    for (i = 0; i < decl->members->count; i++) if (((FcStmt*)decl->members->items[i])->source >= t->reportFrom) return false;
    return true;
}
static void CheckDefinedFields(FcTC* t, FcList* program) {
    FcClassDecl* outer = t->cls;
    int source = t->source;
    (void)program;
    FC_DICT_EACH(t->classes, e) {
        FcClassDecl* decl = (FcClassDecl*)e->value;
        int i, k;
        if (dfOther(t, decl)) continue;
        t->cls = decl;
        dfEarlyFields(t, decl);
        for (i = 0; i < decl->members->count; i++) {
            FcFieldDecl* fd = (FcFieldDecl*)decl->members->items[i];
            if (fd->h.kind != SK_FieldDecl || fd->initializer != NULL || !dfIsObject(t, fd)) continue;
            for (k = 0; k < decl->members->count; k++) {
                FcConstructorDecl* ctor = (FcConstructorDecl*)decl->members->items[k];
                DfFlow f;
                if (ctor->h.kind != SK_ConstructorDecl) continue;
                memset(&f, 0, sizeof f);
                f.fd = fd;
                t->source = ctor->h.source;
                dfNode(t, &f, FN_STMT, ctor->body);
            }
        }
    }
    t->cls = outer;
    t->source = source;
}
