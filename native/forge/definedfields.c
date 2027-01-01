/* native/forge/definedfields.c - the first values of the fields declared `defined` that are numbers, bools, chars, words, strings and enums (SPEC 8.10b): they are
 * there from the very start (rr->earlyFields: the constructor stores them before the one of the base class runs) - only where something could look: the base
 * classes or an initializer reach the object. (A `defined` object gets its value before the base class, too: SettleDefinedObjects in resolver.c.
 * Included by typechecker4.c.) */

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

/* (FcCtx.lastSourceOnly) nothing of the class lies in the source that is reported: earlyFields is for the code alone */
static bool dfOther(FcTC* t, FcClassDecl* decl) {
    int i;
    if (!TC_->lastSourceOnly || decl->h.source >= t->reportFrom) return false;
    for (i = 0; i < decl->members->count; i++) if (((FcStmt*)decl->members->items[i])->source >= t->reportFrom) return false;
    return true;
}
static void CheckDefinedFields(FcTC* t, FcList* program) {
    FcClassDecl* outer = t->cls;
    (void)program;
    FC_DICT_EACH(t->classes, e) {
        FcClassDecl* decl = (FcClassDecl*)e->value;
        if (dfOther(t, decl)) continue;
        t->cls = decl;
        dfEarlyFields(t, decl);
    }
    t->cls = outer;
}
