/* native/forge/compiler2.c - the bytecode compiler, part 2: the expressions
 * (CompileExpr with the unit checks and guards the type checker left), lambdas, arguments, calls, assignments, `++`/`--`, unary and binary
 * operators and the anchor rule (EmitCoercedOperands, AnalyzeCoercion). */

#define FC_HANDOVER_NATIVE "__lambda_handover"

static FcExpr* TreeCall(FcComp* cm, FcLambdaExpr* lam);
static void CompileMethodRef(FcComp* cm, FcExpr* site, const FcMethodRef* ref);

static void NoteReceiverTypeArgs(FcComp* cm, FcExpr* at) {
    void* text;
    if (cm->sh->rr->receiverTypeArgs && fcDictTry(cm->sh->rr->receiverTypeArgs, at, &text)) fcChunkReceiverTypeArgs(CC_, CH_, CH_->len, (const char*)text);
}

static const char* ExactCallSignature(FcComp* cm, const char* name, int argc, FcMethodDecl* md);
static void EmitOverloadHint(FcComp* cm, FcExpr* call) {
    void* hint;
    /* (the types of a lambda chose the overload: the call names it exactly, like a method reference - the run time knows a lambda by the number of
     * its parameters only, SPEC 5.4.3) */
    if (call->kind == EK_CallExpr && ((FcCallExpr*)call)->argNames == NULL && cm->sh->rr->overloadExact && fcDictTry(cm->sh->rr->overloadExact, call, &hint)) {
        FcMethodDecl* md = (FcMethodDecl*)hint;
        E_op(cm, OP_OverloadHint);
        E_u16(cm, E_str(cm, ExactCallSignature(cm, md->name, ((FcCallExpr*)call)->args->count, md)));
        return;
    }
    /* (... and a constructor that lambda types tell apart: `new Box(f)` names it the same way - DECISIONS Nachtrag 22.12.2026 (6)) */
    if (call->kind == EK_NewExpr && ((FcNewExpr*)call)->argNames == NULL && cm->sh->rr->overloadExact && fcDictTry(cm->sh->rr->overloadExact, call, &hint)) {
        FcMethodDecl* md = (FcMethodDecl*)hint;
        E_op(cm, OP_OverloadHint);
        E_u16(cm, E_str(cm, ExactCallSignature(cm, "#new", ((FcNewExpr*)call)->args->count, md)));
        fcChunkUseFeature(CH_, FC_LEVEL_FullTypeOverloads);
        return;
    }
    if (cm->sh->rr->overloadHints == NULL || cm->sh->noOverloadHints || !fcDictTry(cm->sh->rr->overloadHints, call, &hint)) return;
    if (call->kind == EK_CallExpr && ((FcCallExpr*)call)->argNames != NULL) return;
    if (call->kind == EK_NewExpr && ((FcNewExpr*)call)->argNames != NULL) return;
    E_op(cm, OP_OverloadHint);
    E_u16(cm, E_str(cm, (const char*)hint));
}

static const char* ParamTypeText(FcComp* cm, const FcTypeRef* tr);
static void EmitLocalGuard(FcComp* cm, FcTypeRef* type, const char* what, bool aliveOnly, bool computed, bool unitless) {
    int kind = fcDkOfStore(type, NULL);
    const char* spec;
    if (type->arrayRank > 0) {   /* (GuardParamArray: a `T[]`) */
        if ((spec = ParamTypeText(cm, type)) != NULL) { E_op(cm, OP_CastTo); E_u16(cm, E_str(cm, spec)); }
        return;
    }
    if (aliveOnly) {   /* (the class is proven: only a destroyed object is checked - SPEC 2.5) */
        E_op(cm, OP_GuardTopType);
        E_u16(cm, E_str(cm, FC_ALIVE_SPEC));
        E_u16(cm, E_str(cm, what));
        return;
    }
    if (kind != 0) {
        E_op(cm, OP_GuardTop);
        E_u8(cm, (((kind & 0x7F) - 1) | (unitless ? DK_UnitlessBit : 0)) & 0xFF);
        E_u16(cm, E_str(cm, what));
    }
    if (kind != 0 && !fcDkIsString(kind)) return;
    if ((spec = DeclaredTypeOf(cm, type, cm->enclosingClass)) != NULL) {
        E_op(cm, OP_GuardTopType);
        if (computed) fcChunkUseFeature(CH_, FC_LEVEL_Conditions);   /* (an older VM does not know the mark) */
        E_u16(cm, E_str(cm, computed ? fcFmt(CC_, "%s%s", FC_COMPUTED_MARK, spec) : spec));
        E_u16(cm, E_str(cm, what));
    }
}

/* what the call of a lambda gives, declared as an array or a lambda: checked and typed as a method declared so does with what it returns */
static void EmitResultTyping(FcComp* cm, FcTypeRef* type) {
    const char* text = NULL;
    FcTypeRef* element;
    int code, mode = type->arrayRank == 1 ? TA_Param : 0;
    if (type->arrayRank == 0) { EmitCheckLambdaSignatureIfNeeded(cm, type); return; }
    element = fcTrCopy(CC_, type);
    element->arrayRank = 0;
    if ((code = ClassArrayCode(cm, element, type->arrayRank, cm->enclosingClass, &text)) != 0) EmitWidthIfNeeded(cm, code | mode, text);
    else EmitWidthIfNeeded(cm, fcTrArrayWidthCode(CC_, element, type->arrayRank) | mode, fcArrayUnitDemandOf(CC_, element));
}

/* the result of a native, declared `written` by its package (no number, no bool): GuardTopType with FC_NATIVE_MARK, by the text of the package */
static void EmitNativeGuard(FcComp* cm, FcTypeRef* type, const char* written, const char* what) {
    const char* spec;
    if (type->arrayRank > 0 || type->lambdaSignature != NULL) {
        const char* arg = TypeArgText(cm, type, cm->enclosingClass, NULL, 0);
        const char* end;
        if (type->arrayRank > 0 && !arg[0]) arg = "any[]";
        spec = type->arrayRank > 0 ? fcDtOfName(CC_, arg) : fcDtOfLambdaTArg(CC_, arg);
        if (type->arrayRank == 0 && arg[0] == '!') spec = fcDtOfLambdaTArg(CC_, arg + 1);
        if ((end = strchr(spec, DT_DisplayEnd[0])) != NULL) spec = fcFmt(CC_, "%s%s", written, end);
        if (type->nonNull) spec = fcDtNonNullOf(CC_, spec);
    } else if (streq0(type->baseName, "string") || streq0(type->baseName, "word") || streq0(type->baseName, "undefined")) {
        spec = fcDtOfName(CC_, type->baseName);
        if (type->nonNull) spec = fcDtNonNullOf(CC_, spec);
    } else if ((spec = DeclaredTypeOf(cm, type, cm->enclosingClass)) == NULL) return;
    E_op(cm, OP_GuardTopType);
    fcChunkUseFeature(CH_, FC_LEVEL_NativeResults);
    E_u16(cm, E_str(cm, fcFmt(CC_, "%s%s", FC_NATIVE_MARK, spec)));
    E_u16(cm, E_str(cm, what));
}

static void EmitCallTypeArgs(FcComp* cm, FcCallExpr* call) {
    FcList* texts;
    int i;
    bool any = false;
    EmitOverloadHint(cm, (FcExpr*)call);
    if (call->typeArgs && call->typeArgs->count > 0) {
        FcList* written = fcListNew(CC_);
        for (i = 0; i < call->typeArgs->count; i++) fcListAdd(CC_, written, (void*)TypeArgText(cm, (const FcTypeRef*)call->typeArgs->items[i], cm->enclosingClass, NULL, 0));
        E_op(cm, OP_SetTypeArgs);
        E_u16(cm, E_str(cm, MapTypeRefs(cm, written)));
        E_u8(cm, 3);
        return;
    }
    if (cm->sh->rr->methodTypeArgs == NULL || !(texts = (FcList*)fcDictGet(cm->sh->rr->methodTypeArgs, call))) return;
    for (i = 0; i < texts->count; i++) if (((const char*)texts->items[i])[0]) any = true;
    if (!any) return;
    E_op(cm, OP_SetTypeArgs);
    E_u16(cm, E_str(cm, MapTypeRefs(cm, texts)));
    E_u8(cm, 1);
}

static void EmitReturnGuard(FcComp* cm) {
    int fits;
    if (cm->returnSpec == NULL && cm->returnKind == 0) return;
    fits = FitsFrom(cm);
    if (cm->returnSpec != NULL) {
        E_op(cm, OP_GuardTopType);
        E_u16(cm, E_str(cm, cm->returnSpec));
        E_u16(cm, E_str(cm, cm->returnWhat));
        FitsEnd(cm, fits, cm->returnType);
        return;
    }
    E_op(cm, OP_GuardTop);
    E_u8(cm, (((cm->returnKind & 0x7F) - 1) | (cm->returnKind & DK_UnitlessBit)) & 0xFF);   /* (with "no unit": the checker or CheckUnit saw to it) */
    E_u16(cm, E_str(cm, cm->returnWhat));
    FitsEnd(cm, fits, cm->returnType);
}

static int StaticWideOfCode(int code) { return code == 64 || code == 32 ? code : 0; }
/* The width of the number `e` gives where it is wider than the program's `int`, else 0: a literal beside it, or stored into it, is not cut (SPEC 8.2.2). The type checker knows it for
 * every expression with a type; without one (`any`) what the declarations say. */
static int StaticWide(FcComp* cm, FcExpr* e) {
    void* noted;
    if (cm->sh->rr->intWidth >= 64) return 0;   /* (nothing is wider: an `int[32]`, an `int[64]` is computed as every int - a mark at the constants would only take the C numbers from the native backend) */
    if (cm->sh->rr->wideExprs && fcDictTry(cm->sh->rr->wideExprs, e, &noted)) return (int)(intptr_t)noted - 1;
    switch (e->kind) {
        case EK_IdentifierExpr: {
            FcResolvedRef* r = (FcResolvedRef*)fcDictGet(cm->sh->refs, e);
            if (!r) return 0;
            if (r->kind == RR_Local || r->kind == RR_Global) return StaticWideOfCode(r->width);
            if (r->kind == RR_ImplicitThisMember) return StaticWideOfCode(fcRpFieldWidth(cm, ((FcIdentifierExpr*)e)->name));
            return 0;
        }
        case EK_CatchExpr: return StaticWide(cm, ((FcCatchExpr*)e)->operand);
        case EK_MemberExpr: return StaticWideOfCode(fcRpFieldWidth(cm, ((FcMemberExpr*)e)->name));
        case EK_TypeCoerceExpr: {
            FcTypeCoerceExpr* c = (FcTypeCoerceExpr*)e;
            if ((c->width == 64 || c->width == 32) && !c->isUnsigned && c->targetTypeKeyword != TT_KwFloat) return c->width;
            return 0;
        }
        case EK_BinaryExpr: {
            FcBinaryExpr* b = (FcBinaryExpr*)e;
            int l, r;
            if (b->op == BOP_And || b->op == BOP_Or) return 0;
            l = StaticWide(cm, b->left); r = StaticWide(cm, b->right);
            return l > r ? l : r;
        }
        case EK_UnaryExpr: {
            FcUnaryExpr* u = (FcUnaryExpr*)e;
            return u->op == UOP_Negate || u->op == UOP_BitNot ? StaticWide(cm, u->operand) : 0;
        }
        case EK_AssignExpr: return StaticWide(cm, ((FcAssignExpr*)e)->target);
        default: return 0;
    }
}

/* the text of an array cast and an array `is of` (OpCode.CastTo/IsOfType with "[]"): the element's name as `is of` names it, a "[]" per rank - `x!int[8][]`
 * "int[8][]", `x!byte[]` "byte[]" (a byte buffer), `x!word[]` "word[]" (TYPING 4.2) */
static const char* ArrayTypeText(FcComp* cm, const FcTypeRef* t) {
    FcTypeRef* element = fcTrCopy(CC_, t);
    FcBuf name = {0};
    int k;
    element->arrayRank = 0;
    if (streq0(element->baseName, "int") && element->bitWidth == 8 && element->isUnsigned) fcBufStr(&name, "byte");
    else if ((streq0(element->baseName, "int") || streq0(element->baseName, "float")) && element->bitWidth != FC_NULL_INT && element->bitWidth > 0)
        fcBufFmt(&name, "%s[%d]", element->baseName, element->bitWidth);
    else fcBufStr(&name, ResolveTypeRef(cm, element));
    for (k = 0; k < t->arrayRank; k++) fcBufStr(&name, "[]");
    return fcBufDone(CC_, &name);
}
/* `x is of T`, `x!T`, `x!T[]` with a type parameter of the code around: where its type argument is found ("$0@Box", "$1@" of the call, a "[]" per rank); "=int"
 * where a class got the code from `class extends IFoo<T>` and the type stands for its `T`. NULL: another type. */
static const char* ParamTypeText(FcComp* cm, const FcTypeRef* tr) {
    FcTypeRef* elem;
    const char* t;
    FcBuf b = {0};
    int k;
    if (tr == NULL || tr->lambdaSignature != NULL || (tr->typeArgs != NULL && !tr->ofParam)) return NULL;
    elem = fcTrCopy(CC_, tr);
    elem->arrayRank = tr->ofParam ? tr->arrayRank - tr->paramRank : 0;
    t = TypeArgText(cm, elem, cm->enclosingClass, NULL, 0);
    if (t[0] == '!' || t[0] == '?') t++;
    if (t[0] != '$' && !tr->ofParam) return NULL;
    fcBufFmt(&b, "%s%s", t[0] == '$' ? "" : "=", MapTypeRef(cm, t));
    for (k = tr->ofParam ? tr->paramRank : tr->arrayRank; k > 0; k--) fcBufStr(&b, "[]");
    fcChunkUseFeature(CH_, FC_LEVEL_DefinedTypeArgs);   /* (an older VM takes the text for the name of a class) */
    return fcBufDone(CC_, &b);
}
static void CompileExprCore(FcComp* cm, FcExpr* expr);
static int TokenTypeToTag(FcComp* cm, int t);
static void EmitCoerceTypeStatic(FcComp* cm, int tag);
static FcMemberExpr* fcNewMember(FcCtx* c, int line, FcExpr* target, const char* name) { return FC_NEW(c, FcMemberExpr, .h = { EK_MemberExpr, line }, .target = target, .name = name); }
static FcLiteralExpr* fcNewLiteral(FcCtx* c, int line, FcValue v) { return FC_NEW(c, FcLiteralExpr, .h = { EK_LiteralExpr, line }, .value = v); }
static FcExpr* fcUndefinedLiteral(FcCtx* c, int line) { FcValue v; memset(&v, 0, sizeof v); v.kind = VK_Undefined; return (FcExpr*)fcNewLiteral(c, line, v); }

static void fcCompileTreeValue(FcComp* cm, FcExpr* expr) {
    FcCtx* c = CC_;
    FC_TRY(c) {
        CompileExpr(cm, (FcExpr*)fcNewMember(c, expr->line, expr, "Compiled"));
    } FC_CATCH(c) {
        fcDictRemove(cm->sh->rawTreeValues, expr);
        fcRethrow(c);
    } FC_END_TRY;
    fcDictRemove(cm->sh->rawTreeValues, expr);
}

/* the unit of the number `expr` gives (an assignment, `x++`: of what it is stored in): "" - none, NULL - not known here */
static const char* PlaceUnitOf(FcComp* cm, const FcExpr* expr) {
    const FcResumePlace* place = cm->sh->rr->resumeTypes ? (const FcResumePlace*)fcDictGet(cm->sh->rr->resumeTypes, expr) : NULL;
    if (place == NULL || place->type == NULL || place->type->arrayRank > 0) return NULL;
    return fcTrRequiredUnit(place->type) ? fcUnitDemandOf(CC_, place->type) : place->type->unit == NULL ? "" : NULL;
}
/* the ConvertWidth the type checker asked for (checkWidths: 1 + (bits | flags << 8)) */
static void EmitNotedWidth(FcComp* cm, void* noted, FcExpr* expr) {
    int code = (int)(intptr_t)noted - 1;
    E_op(cm, OP_ConvertWidth);
    E_u8(cm, code & 0xFF);
    E_widthFlags(cm, (code >> 8) & 0xFF);
    if (cm->sh->rr->resumeTypes) {
        void* demand;
        const char* unit = cm->sh->rr->unitChecks && fcDictTry(cm->sh->rr->unitChecks, expr, &demand) ? (const char*)demand
            : cm->sh->rr->localGuards && fcDictTry(cm->sh->rr->localGuards, expr, &demand) && ((const FcLocalGuard*)demand)->unitless ? "" : PlaceUnitOf(cm, expr);
        NoteResumedWidth(cm, code & 0xFF, (code >> 8) & 0xFF, unit);
    }
}
static void CompileExprIn(FcComp* cm, FcExpr* expr);
static const char* DemandedUnit(const char* demand);
/* does a unit check with this demand change the number (`int:cm`; not `: any m`, not `unitless`)? */
static bool ConvertsUnit(const char* demand) { const char* unit = DemandedUnit(demand); return unit != NULL && !fcStartsWith(unit, "any"); }
/* (a store inside the value of a compound assignment is a store of its own - cutStores holds for the store of the compound assignment only) */
static void CompileExpr(FcComp* cm, FcExpr* expr) {
    FcCtx* c = CC_;
    volatile uint8_t outerCut = cm->cutStores;
    cm->cutStores = CS_Check;
    FC_TRY(c) {
        CompileExprIn(cm, expr);
    } FC_CATCH(c) {
        cm->cutStores = outerCut;
        fcRethrow(c);
    } FC_END_TRY;
    cm->cutStores = outerCut;
    if (expr == cm->storeValue && cm->storeFrom < 0) cm->storeFrom = CH_->len;
    {   /* (an array for the typed array parameter of the overload the type checker chose - an argument, an operand of an operator: typed as the
         * parameter types it, before the run time chooses; an array without an element type fits no typed overload there, SPEC 5.4.3) */
        void* typed;
        if (cm->sh->rr->overloadArrayArgs && fcDictCount(cm->sh->rr->overloadArrayArgs) > 0 && fcDictTry(cm->sh->rr->overloadArrayArgs, expr, &typed)) {
            FcLambdaParam* p = (FcLambdaParam*)typed;
            const char* text = NULL;
            int rank = p->arrayRanks->count;
            int classCode = ClassArrayCode(cm, p->type, rank, cm->enclosingClass, &text);
            if ((classCode & 0x3F) == AE_Untyped) classCode = 0;   /* (an `any[]` parameter types nothing) */
            /* (TA_Keep: whether a defined array is copied is the business of the parameter it goes to) */
            if (classCode != 0) EmitWidthIfNeeded(cm, rank == 1 ? classCode | TA_Keep : classCode, text);
            else EmitWidthIfNeeded(cm, rank == 1 ? fcTrArrayWidthCode(CC_, p->type, rank) | TA_Keep : fcTrArrayWidthCode(CC_, p->type, rank), fcArrayUnitDemandOf(CC_, p->type));
        }
    }
}
/* The static type of the value the code before this address leaves on the stack, for the native generator (FcChunk.typeNotes, docs/spec/TYPED_CODEGEN.md).
 * Only the kinds of expressions named here: an assignment (`x = v`, `x++`) may leave no value once it stands as a statement (CompileDiscardedExpr), `trust x`
 * has what `x` has, `x ^ y` may give another number than its type says (`2 ^ -1`), what `try f()`, an `await` or a `throw` give is not looked at. */
static void NoteType(FcComp* cm, FcExpr* expr) {
    const FcTypeNote* note = (const FcTypeNote*)fcDictGet(cm->sh->rr->typeNotes, expr);
    if (!note || !note->kind) return;
    switch (expr->kind) {
        case EK_IdentifierExpr: case EK_ThisExpr: case EK_LiteralExpr: case EK_InterpolatedStringExpr: case EK_MemberExpr: case EK_IndexExpr:
        case EK_NewExpr: case EK_ConditionalExpr: case EK_ConditionalAccessExpr: case EK_TypeCoerceExpr: case EK_IsOfExpr: case EK_IsInExpr: case EK_IsFromExpr: break;
        case EK_CallExpr: if (((FcCallExpr*)expr)->awaited) return; break;
        case EK_BinaryExpr: if (((FcBinaryExpr*)expr)->op == BOP_Power) return; break;
        case EK_UnaryExpr: {
            FcUnaryOp op = ((FcUnaryExpr*)expr)->op;
            if (op != UOP_Negate && op != UOP_LogicalNot && op != UOP_BitNot) return;
            break;
        }
        default: return;
    }
    fcChunkNoteType(CC_, CH_, note);
}
/* Did the last operation make the value an expression has just left on the stack? Not that of an expression in it: it has its place there. */
static bool GivesResumedValue(FcComp* cm, const FcExpr* expr) {
    switch (expr->kind) {
        case EK_IdentifierExpr: {
            const FcResolvedRef* r = (const FcResolvedRef*)fcDictGet(cm->sh->refs, expr);
            return r != NULL && (r->kind == RR_ImplicitThisMember || r->kind == RR_StaticMember);
        }
        case EK_ConditionalExpr: case EK_ThrowExpr: return false;   /* (its branch that threw: throwPlace) */
        case EK_CatchExpr: return false;   /* (it never resumes) */
        case EK_BinaryExpr: {
            FcBinaryOp op = ((const FcBinaryExpr*)expr)->op;
            return op != BOP_And && op != BOP_Or && op != BOP_Coalesce;
        }
        case EK_AssignExpr: case EK_IncDecExpr: return false;   /* (StoreEnd) */
        default: return true;
    }
}
/* Has the type a type parameter of a method? (what it stands for is known in the call only) */
static bool NamesMethodParam(FcComp* cm, const FcTypeRef* t) {
    int i;
    if (t == NULL || cm->methodTypeParams == NULL) return false;
    if (t->lambdaSignature != NULL) return true;   /* (not looked into) */
    for (i = 0; i < cm->methodTypeParams->count; i++) if (streq0(((const FcTypeParam*)cm->methodTypeParams->items[i])->name, t->baseName)) return true;
    for (i = 0; t->typeArgs != NULL && i < t->typeArgs->count; i++) if (NamesMethodParam(cm, (const FcTypeRef*)t->typeArgs->items[i])) return true;
    return false;
}
/* Is what `x.resume()` is called on no exception, as the type checker knows it? Then it is a method like every other. */
static bool NeverResumes(FcComp* cm, const FcExpr* target) {
    const FcResumeUse* use = cm->sh->rr->resumeUses ? (const FcResumeUse*)fcDictGet(cm->sh->rr->resumeUses, target) : NULL;
    return use != NULL && !use->maybe;
}
/* Has a class of the program a method `resume` of its own? */
static bool DeclaresResume(FcComp* cm) {
    int i;
    FC_DICT_EACH(cm->sh->refParams->classDecls, e) {
        const FcClassDecl* decl = (const FcClassDecl*)e->value;
        for (i = 0; i < decl->members->count; i++) {
            const FcStmt* m = (const FcStmt*)decl->members->items[i];
            if (m->kind == SK_MethodDecl && streq0(((const FcMethodDecl*)m)->name, "resume")) return true;
        }
    }
    return false;
}
/* How many operands the operation at `at` takes from the stack for its one value (-1 for `at`: a cast); -1: one that has no value */
static int ResumePops(const FcChunk* k, int at) {
    if (at < 0) return 1;
    switch (k->code[at]) {
        case OP_GetStaticField: case OP_Throw: return 0;   /* (the exception is taken before it is thrown) */
        case OP_GetField: case OP_CastTo: case OP_ToEnum: case OP_CoerceType: case OP_ConvertWidth: return 1;
        case OP_ArrayGet: case OP_IncDecIndex: return 2;
        /* (the arithmetic: the right operand is taken before it is done) */
        case OP_Add: case OP_Sub: case OP_Mul: case OP_Div: case OP_Mod: case OP_Power: case OP_PowerFloat: case OP_BitAnd: case OP_BitOr: case OP_BitXor:
        case OP_ShiftLeft: case OP_ShiftRight: case OP_ShiftRightLogical: case OP_Neg: case OP_BitNot: return 1;
        case OP_ArithChecked: return k->code[at + 1] == OP_CheckElementWidth ? 1 : 2;
        case OP_StepAdd: case OP_StepSub: return 1;
        case OP_Call: return k->code[at + 1] + 1;
        case OP_CallMethod: return k->code[at + 3] + 1;
        case OP_CallStaticMethod: return k->code[at + 5];
        default: return -1;
    }
}
/* the unit of a type with this demand (its 0 has it); NULL: none, or not known */
static const char* DemandedUnit(const char* demand) { return demand == NULL || !*demand || fcEndsWith(demand, "unitless") ? NULL : *demand == '#' ? demand + 1 : demand; }
/* Behind the unit check of a value whose kind is known (`int:mm x = seconds`): the place is a number in the unit asked for */
static void NoteResumedUnit(FcComp* cm, const FcExpr* expr, const char* demand, int from) {
    FcResolveResult* rr = cm->sh->rr;
    const FcResumePlace* place;
    FcTypeRef* type;
    if (rr->resumeTypes == NULL || CH_->len == from) return;
    place = (const FcResumePlace*)fcDictGet(rr->resumeTypes, expr);
    type = fcTrNew(CC_, demand[0] == '#' ? "float" : "int");
    type->unit = DemandedUnit(demand);
    type->nonNull = rr->resumeDefined && fcDictHas(rr->resumeDefined, expr);
    fcChunkResumeDrop(CH_, from);
    NotePlace(cm, type, place != NULL && (place->never || (place->type != NULL && place->type->nonNull)), from, CH_->len, 1);
}
/* The conversion to a width that was just written: the place is a number */
static void NoteResumedWidth(FcComp* cm, int bits, int flags, const char* unit) {
    FcTypeRef* type;
    (void)bits;
    if (cm->sh->rr->resumeTypes == NULL || (flags & 16) == 0) return;
    type = fcTrNew(CC_, flags & 8 ? "word" : flags & 1 ? "float" : "int");
    type->unit = DemandedUnit(unit);
    NotePlace(cm, type, true, CH_->lastOpStart, CH_->len, 1);
}
/* The width of a store into the field `name` (EmitWidthIfNeeded). A value whose unit nothing has checked (openFieldStores: `any o = a; o.w = 200mm`) is converted into the
 * unit of the field first: its width is that of the number in this unit (20 in an `int[8]:cm`). The fields of this name have different units: the store itself
 * checks both (vmFieldStore, OpenWidth). */
static void EmitFieldWidth(FcComp* cm, const char* name, const FcExpr* value, const char* place) {
    int width = FieldStoreWidth(cm, name);
    const char* unit = fcRpFieldUnit(cm, name);
    if (width == 0 || (width & 0x10000) != 0 || (unit != NULL && *unit == 0) || !cm->sh->rr->openFieldStores || !fcDictHas(cm->sh->rr->openFieldStores, value)) {
        EmitWidthIfNeeded(cm, width, place);
        return;
    }
    if (unit == NULL) return;
    EmitCheckUnitIfNeeded(cm, unit);
    EmitWidthIfNeeded(cm, width, unit);
    if ((width & 0x100) == 0) EmitCheckUnitIfNeeded(cm, unit);   /* (a word that became an int has none) */
}
static void NoteResumedFrom(FcComp* cm, const FcTypeRef* type, bool never, int from, bool cast) {
    int pops = ResumePops(CH_, cast ? -1 : from);
    if (pops >= 0) NotePlace(cm, type, never, from, CH_->len, pops);
}
/* The operations from `from` on convert `expr`, an operand (`x!int + 1`), a cast in several steps: one place */
static void NoteOperand(FcComp* cm, const FcExpr* expr, int from, int pops) {
    const FcResumePlace* place;
    if (!cm->sh->rr->resumeTypes || CH_->len == from) return;
    place = (const FcResumePlace*)fcDictGet(cm->sh->rr->resumeTypes, expr);
    NotePlace(cm, place != NULL ? place->type : NULL, place != NULL && place->never, from, CH_->len, pops);
}
static void NoteResumed(FcComp* cm, FcTypeRef* type) { NoteResumedFrom(cm, type, false, CH_->lastOpStart, false); }
/* Behind the operation that makes the array of `new int[n]`: a size that is refused - there is no array */
static void NoteResumedSize(FcComp* cm) {
    int at = CH_->lastOpStart;
    NotePlace(cm, NULL, false, at, CH_->len, CH_->code[at] == OP_NewJagged ? CH_->code[at + 1] : 1);
}

/* ---- an assignment that fails stores nothing (SPEC 7.5): the old value stays, the program goes on behind it ----
 * StoreBegin before the assignment; the value is compiled as `value`: what checks it (CompileExprIn), the operation of a compound one, and all that follows up to the
 * store are the assignment's own. StoreEnd gives each operation from `from` on its place; `depth`: the operands of the assignment on the stack at `from` (an operation of a
 * compound one: one more), `index`: what it leaves there. */
typedef struct StoreCtx { const FcExpr* value; int from, under; bool compound, sum; } StoreCtx;
static StoreCtx StoreBegin(FcComp* cm, const FcExpr* value) {
    StoreCtx outer;
    outer.value = cm->storeValue; outer.from = cm->storeFrom; outer.under = cm->storeUnder; outer.compound = cm->storeCompound; outer.sum = cm->storeSum;
    if (value != NULL && value->kind == EK_UnaryExpr && (((const FcUnaryExpr*)value)->op == UOP_Take || ((const FcUnaryExpr*)value)->op == UOP_TryTake)) value = ((const FcUnaryExpr*)value)->operand;
    cm->storeValue = value; cm->storeFrom = -1; cm->storeUnder = 0; cm->storeCompound = false; cm->storeSum = false;
    return outer;
}
/* (the value of the assignment is there: what follows is the assignment's - with the operation at `sum`, when that is the one of `x += y`) */
static void StoreFrom(FcComp* cm, bool compound) {
    int at = CH_->lastOpStart;
    if (cm->storeFrom >= 0) return;
    cm->storeFrom = CH_->len;
    if (!compound || at < 0 || at >= CH_->len) return;
    switch (CH_->code[at]) {
        case OP_ArithChecked: case OP_Add: case OP_Sub: case OP_Mul: case OP_Div: case OP_Mod: case OP_Power: case OP_PowerFloat: case OP_BitAnd: case OP_BitOr:
        case OP_BitXor: case OP_ShiftLeft: case OP_ShiftRight: case OP_ShiftRightLogical: cm->storeFrom = at; cm->storeSum = true; break;
        default: break;
    }
}
static const char* StoreOperands(int op) {
    static const char* const sizes[OP__COUNT] = {
#define FIRE_OP(name, number, operands, feature) [number] = operands,
#include "../tables/opcodes.def"
#undef FIRE_OP
    };
    return sizes[op];
}
static void StoreEnd(FcComp* cm, int from, int depth, int index) {
    int at = from, end = CH_->len;
    if (!cm->sh->rr->resumeTypes) return;
    fcChunkResumeDrop(CH_, from);
    while (at < end) {
        int op = CH_->code[at], next = at + 1, effect = 0, taken = 0;   /* (taken: what the VM takes from the stack before the operation can throw) */
        const char* s;
        for (s = StoreOperands(op); *s; s++) next += *s - '0';
        switch (op) {
            case OP_LoadConst: case OP_LoadThis: case OP_Dup: case OP_LoadLocal: case OP_LoadGlobal: effect = 1; break;
            case OP_Pop: effect = -1; break;
            case OP_ArithChecked: effect = CH_->code[at + 1] == OP_CheckElementWidth ? 0 : -1; break;
            case OP_Add: case OP_Sub: case OP_Mul: case OP_Div: case OP_Mod: case OP_Power: case OP_PowerFloat: case OP_BitAnd: case OP_BitOr: case OP_BitXor:
            case OP_ShiftLeft: case OP_ShiftRight: case OP_ShiftRightLogical: case OP_StepAdd: case OP_StepSub: case OP_PtrWrite: case OP_SetFieldOnThis: effect = -1; taken = 1; break;
            case OP_SetField: case OP_SetFieldClaim: case OP_SetFieldAccessor: effect = -1; taken = 2; break;
            case OP_SetStaticFieldOnInit: effect = -1; break;
            case OP_ArraySet: effect = -2; break;
            case OP_CallNative: effect = 1 - CH_->code[at + 3]; break;
            default: break;
        }
        fcChunkResumePlace(CC_, CH_, at, next, index < 0 ? RP_Again : RP_Past, depth - taken, index < 0 ? RP_None : index, end);
        depth += effect;
        at = next;
    }
}
/* ... of an assignment, of `x++`: `holders`: what stands under the value (the object; the array and the index), `whole`: the assignment as an expression */
static void StoreDone(FcComp* cm, StoreCtx outer, int holders, const FcExpr* whole) {
    int from = cm->storeFrom, depth = holders + cm->storeUnder + (cm->storeSum ? 2 : 1);
    cm->storeValue = outer.value; cm->storeFrom = outer.from; cm->storeUnder = outer.under; cm->storeCompound = outer.compound; cm->storeSum = outer.sum;
    if (cm->sh->rr->resumeTypes && from >= 0) {
        const FcResumePlace* place = whole != NULL && whole != cm->discarded ? (const FcResumePlace*)fcDictGet(cm->sh->rr->resumeTypes, whole) : NULL;
        StoreEnd(cm, from, depth, place != NULL ? PlaceValue(cm, place->type, place->never) : RP_Undef);
    }
}
static void CompileExprIn(FcComp* cm, FcExpr* expr) {
    FcCtx* c = CC_;
    FcResolveResult* rr = cm->sh->rr;
    volatile int outerWide = cm->wideLiteral;
    if (rr->treeToCompiled && fcDictCount(rr->treeToCompiled) > 0 && fcDictHas(rr->treeToCompiled, expr) && fcSetAdd(cm->sh->rawTreeValues, expr)) {
        fcCompileTreeValue(cm, expr);
        return;
    }
    switch (expr->kind) {
        case EK_LiteralExpr: case EK_CatchExpr: break;
        case EK_BinaryExpr:
            if (((FcBinaryExpr*)expr)->op != BOP_And && ((FcBinaryExpr*)expr)->op != BOP_Or) { int l = StaticWide(cm, ((FcBinaryExpr*)expr)->left), r = StaticWide(cm, ((FcBinaryExpr*)expr)->right), w = l > r ? l : r; cm->wideLiteral = outerWide > w ? outerWide : w; }
            else cm->wideLiteral = 0;
            break;
        case EK_UnaryExpr: if (((FcUnaryExpr*)expr)->op != UOP_Negate && ((FcUnaryExpr*)expr)->op != UOP_BitNot) cm->wideLiteral = 0; break;
        case EK_TypeCoerceExpr:
            if (((FcTypeCoerceExpr*)expr)->width > 0) { int w = StaticWide(cm, expr); cm->wideLiteral = outerWide > w ? outerWide : w; }
            else cm->wideLiteral = 0;
            break;
        case EK_AssignExpr: cm->wideLiteral = StaticWide(cm, ((FcAssignExpr*)expr)->target); break;
        case EK_ConditionalExpr: {   /* (its branches: CompileExprCore) */
            int w = rr->wideExprs ? StaticWide(cm, expr) : 0;
            cm->wideLiteral = rr->wideExprs == NULL ? 0 : outerWide > w ? outerWide : w;
            break;
        }
        case EK_ArrayLiteralExpr: cm->wideLiteral = rr->wideExprs ? StaticWide(cm, expr) : 0; break;   /* (`int[64] a[] = [3000000000]`: of the elements it is made for) */
        default: cm->wideLiteral = 0; break;
    }
    FC_TRY(c) {
        void* demand;
        void* guard;
        int from = CH_->len, made, fits;
        bool checks;
        if (rr->resumeTypes) {
            const FcTypeRef* outer = cm->throwPlace;
            const FcResumePlace* place = (const FcResumePlace*)fcDictGet(rr->resumeThrows, expr);
            if (place == NULL || place->type == NULL) place = (const FcResumePlace*)fcDictGet(rr->resumeTypes, expr);
            if (expr->kind != EK_ThrowExpr || outer == NULL) cm->throwPlace = !ThrowsAsBranch(expr) ? NULL : outer != NULL ? outer : place != NULL ? place->type : NULL;
            CompileExprCore(cm, expr);
            cm->throwPlace = outer;
        }
        else CompileExprCore(cm, expr);
        if (rr->resumeTypes && expr != cm->discarded && CH_->len > from) {
            const FcResumePlace* place = (const FcResumePlace*)fcDictGet(rr->resumeTypes, expr);
            const FcTypeRef* type = place != NULL ? place->type : NULL;
            bool never = place != NULL && place->never;
            if ((expr->kind == EK_TypeCoerceExpr || expr->kind == EK_UnitCoerceExpr) && cm->castFrom > from) NoteResumedFrom(cm, type, never, cm->castFrom, true);
            else if (GivesResumedValue(cm, expr)) NoteResumedFrom(cm, type, never, CH_->lastOpStart, false);
        }
        if (expr == cm->storeValue) StoreFrom(cm, expr->kind == EK_BinaryExpr && (((FcBinaryExpr*)expr)->op != BOP_And && ((FcBinaryExpr*)expr)->op != BOP_Or && ((FcBinaryExpr*)expr)->op != BOP_Coalesce) && cm->storeCompound);
        made = CH_->len;
        checks = rr->resumeTypes && ((rr->checkWidths && fcDictHas(rr->checkWidths, expr) && expr->kind != EK_IncDecExpr) || (rr->unitChecks && fcDictHas(rr->unitChecks, expr))
            || (rr->localGuards && fcDictHas(rr->localGuards, expr)));
        fits = FitsFrom(cm);
        if (rr->lateReads && fcDictTry(rr->lateReads, expr, &demand)) {   /* (a `defined` object field that may be read too early: definedfields.c) */
            fcChunkUseFeature(CH_, FC_LEVEL_NativeResults);   /* (the mark is as old) */
            E_op(cm, OP_GuardTopType);
            E_u16(cm, E_str(cm, FC_UNSET_SPEC));
            E_u16(cm, E_str(cm, (const char*)demand));
            if (rr->resumeTypes) {
                const FcResumePlace* place = (const FcResumePlace*)fcDictGet(rr->resumeTypes, expr);
                FitsEnd(cm, fits, place != NULL ? place->type : NULL);
                fits = FitsFrom(cm);
            }
        }
        if (rr->widenChars && fcDictHas(rr->widenChars, expr)) EmitCoerceTypeStatic(cm, TAG_Int);   /* (a char into an int: its code) */
        if (rr->wordLiterals && fcDictHas(rr->wordLiterals, expr)) { E_op(cm, OP_ConvertWidth); E_u8(cm, 0); E_u8(cm, 8); }   /* (`word h = 2^63`: the word of the bits) */
        if (rr->checkWidths && fcDictTry(rr->checkWidths, expr, &demand)) {   /* (a value of type any into an element of a width: it must fit) */
            /* (its width is that of the number in the unit of the element: `2m` into an `int[8]:cm` is 200; behind it once more - a word that became an int has no unit) */
            if (expr->kind != EK_IncDecExpr && rr->unitChecks && fcDictTry(rr->unitChecks, expr, &guard) && ConvertsUnit((const char*)guard)) EmitCheckUnitIfNeeded(cm, (const char*)guard);
            if (expr->kind != EK_IncDecExpr) EmitNotedWidth(cm, demand, expr);   /* (`x++`: before the store - EmitStep) */
        }
        if (rr->unitChecks && fcDictTry(rr->unitChecks, expr, &demand)) EmitCheckUnitIfNeeded(cm, (const char*)demand);
        if (rr->localGuards && fcDictTry(rr->localGuards, expr, &guard) && ((FcLocalGuard*)guard)->native != NULL) EmitNativeGuard(cm, ((FcLocalGuard*)guard)->type, ((FcLocalGuard*)guard)->native, ((FcLocalGuard*)guard)->what);
        else if (rr->localGuards && fcDictTry(rr->localGuards, expr, &guard) && ((FcLocalGuard*)guard)->whole) EmitResultTyping(cm, ((FcLocalGuard*)guard)->type);
        else if (rr->localGuards && fcDictTry(rr->localGuards, expr, &guard)) EmitLocalGuard(cm, ((FcLocalGuard*)guard)->type, ((FcLocalGuard*)guard)->what, ((FcLocalGuard*)guard)->aliveOnly, ((FcLocalGuard*)guard)->computed, ((FcLocalGuard*)guard)->unitless);
        if (checks && rr->localGuards && fcDictTry(rr->localGuards, expr, &guard)) FitsEnd(cm, fits, ((FcLocalGuard*)guard)->type);
        else if (checks && rr->unitChecks && fcDictTry(rr->unitChecks, expr, &demand)) NoteResumedUnit(cm, expr, (const char*)demand, fits);
        /* (a call through `undefined lambda<...>` whose result is used: what the lambda gave is discarded) */
        if (rr->discardedResults && fcDictHas(rr->discardedResults, expr)) { E_op(cm, OP_Pop); EmitLoadConst(cm, fcMakeUndefined(c)); }
        /* (not after a guard or a conversion: what comes out of it the generator knows from that) */
        if (rr->typeNotes && CH_->len == made && made > from) NoteType(cm, expr);
    } FC_CATCH(c) {
        cm->wideLiteral = outerWide;
        if (c->err.kind == FC_ERR_NOTSUPPORTED) fcThrow(c, FC_ERR_COMPILE, expr->line, 0, NULL, c->err.message);
        fcRethrow(c);
    } FC_END_TRY;
    cm->wideLiteral = outerWide;
}

static void CompileExprFor(FcComp* cm, FcExpr* value, int widthCode) {
    FcCtx* c = CC_;
    volatile int outer = cm->wideLiteral;
    cm->wideLiteral = widthCode == 64 || widthCode == 32 ? widthCode : 0;
    FC_TRY(c) {
        CompileExpr(cm, value);
    } FC_CATCH(c) {
        cm->wideLiteral = outer;
        fcRethrow(c);
    } FC_END_TRY;
    cm->wideLiteral = outer;
}

static void CompileIdentifierLoad(FcComp* cm, FcIdentifierExpr* id);
static void CompileUnary(FcComp* cm, FcUnaryExpr* u);
static void CompileBinary(FcComp* cm, FcBinaryExpr* b);
static void CompileWith(FcComp* cm, FcWithExpr* with);
static void CompileStandaloneCoercion(FcComp* cm, FcExpr* expr);
static void CompileIncDec(FcComp* cm, FcIncDecExpr* e);
static void CompileCall(FcComp* cm, FcCallExpr* call);
static void EmitArgNames(FcComp* cm, FcList* names);
static FcBoolMask* fcRpNamed(FcComp* cm, FcBoolMask* m, const char* kind, const char* name, int argc, FcList* argNames);
static bool fcProvenMember(FcComp* cm, FcExpr* e) { return cm->sh->rr->provenMembers && fcDictHas(cm->sh->rr->provenMembers, e); }

static const char* fcExprKindName(FcExprKind k) {
    static const char* const names[] = {
#define FC_EN(n) #n,
        FC_EXPR_KINDS(FC_EN)
#undef FC_EN
    };
    return names[k];
}

static bool IsMethodRefName(FcComp* cm, FcExpr* e);
/* May the evaluation throw at all? A constant, a local variable, `this`, a lambda that copies nothing: nothing to handle. */
static bool NeverThrows(FcComp* cm, FcExpr* e) {
    if (IsMethodRefName(cm, e)) return false;
    switch (e->kind) {
        case EK_LiteralExpr: case EK_ThisExpr: return true;
        case EK_LambdaExpr: return ((FcLambdaExpr*)e)->onTarget == NULL && ((FcLambdaExpr*)e)->captureModes == NULL;   /* (`taking x` copies an object) */
        case EK_IdentifierExpr: { const FcResolvedRef* r = (const FcResolvedRef*)fcDictGet(cm->sh->refs, e); return r != NULL && r->kind == RR_Local; }
        case EK_CatchExpr: return ((FcCatchExpr*)e)->typeRef == NULL || NeverThrows(cm, ((FcCatchExpr*)e)->operand);
        default: return false;
    }
}
/* `catch expr` (SPEC 7.7): a `try` around the operand whose handler gives undefined. The operand gets no scope of its own: what it makes are temporaries of
 * the statement, so its result goes the way every other new value goes. (`LoadConst` behind the `ExitScope` of the handler - where a `try` has a `Jump` -
 * is what the runs know the form by: they destroy the temporaries the operand had made when it threw - before the exception, and not at the end of the statement.) */
static void CompileCatchExpr(FcComp* cm, FcCatchExpr* ce) {
    FcCtx* c = CC_;
    FcHandler* tmpl;
    int skipAt, endAt;
    if (NeverThrows(cm, ce->operand)) { CompileExpr(cm, ce->operand); return; }
    tmpl = (FcHandler*)fcAlloc(c, sizeof *tmpl);
    tmpl->catchTypes = fcListNew(c); tmpl->catchAddrs = fcListNew(c); tmpl->finallyAddr = -1;
    skipAt = fcChunkAddHandler(c, CH_, tmpl);
    E_op(cm, OP_RegisterHandler);
    E_u16(cm, skipAt);
    CompileExpr(cm, ce->operand);
    E_op(cm, OP_UnregisterHandler);
    E_op(cm, OP_Jump);
    skipAt = E_here(cm);
    E_u16(cm, 0);
    fcListAdd(c, tmpl->catchTypes, (void*)(ce->typeRef == NULL ? NULL : ResolveCatchType(cm, ce->typeRef)));
    fcListAdd(c, tmpl->catchAddrs, FC_IVAL(E_here(cm)));
    E_op(cm, OP_LoadLocal); E_u16(cm, 0); E_u16(cm, 0);
    E_op(cm, OP_ClearPendingResume);
    E_op(cm, OP_ExitScope);
    EmitLoadConst(cm, fcMakeUndefined(c));
    E_op(cm, OP_Jump);
    endAt = E_here(cm);
    E_u16(cm, 0);
    E_patch(cm, skipAt, E_here(cm));
    E_patch(cm, endAt, E_here(cm));
}

/* `0xFFFFFFFF$int`: a constant, the literal cut to the program's `int` (with 64 bits the literal itself: what is written for every width costs nothing there) */
static bool EmitCutLiteral(FcComp* cm, const FcTypeCoerceExpr* tc) {
    int bits = cm->sh->rr->intWidth;
    bool negated = tc->operand->kind == EK_UnaryExpr && ((FcUnaryExpr*)tc->operand)->op == UOP_Negate;
    const FcExpr* x = negated ? ((FcUnaryExpr*)tc->operand)->operand : tc->operand;
    FcConst* v;
    if (tc->targetTypeKeyword == TT_KwInt && tc->width == 64 && !tc->isUnsigned && !negated && x->kind == EK_LiteralExpr && ((const FcLiteralExpr*)x)->value.kind == VK_Int
        && ((const FcLiteralExpr*)x)->value.i >= 0) {   /* (`256!int[64]`: a number that makes what it is computed with wide) */
        v = fcConstOfValue(CC_, &((const FcLiteralExpr*)x)->value);
        if (v->unit != NULL && !fcUIsUnitless(v->unit)) return false;
        EmitLoadConst(cm, fcConstWithWide(CC_, v, bits < 64 ? 64 : 0));
        return true;
    }
    if (tc->targetTypeKeyword != TT_KwInt || tc->width > 0 || x->kind != EK_LiteralExpr || ((const FcLiteralExpr*)x)->value.kind != VK_Int) return false;
    v = fcConstOfValue(CC_, &((const FcLiteralExpr*)x)->value);
    if (negated && bits >= 64) { CompileExpr(cm, tc->operand); return true; }
    if (negated) v->i = (int64_t)(0 - (uint64_t)v->i);
    v->i = bits == 16 ? (int64_t)(int16_t)v->i : bits == 32 ? (int64_t)(int32_t)v->i : v->i;
    EmitLoadConst(cm, v);
    return true;
}
/* ---- an array literal with many values: the array is made first and filled part by part (ArrayLiteralPart), a run of constants in a function of its
 * own - the operands of the opcodes are 16 bits wide (a constant, a count, the address of a jump behind the literal), the stack of the VM is finite and a C
 * compiler takes its time for one long function. Up to ARRAY_LITERAL_WHOLE values the literal is one instruction (MakeArrayLiteral). ---- */
enum { ARRAY_LITERAL_WHOLE = 4096, ARRAY_LITERAL_PART = 1024 };
static bool IsConstantElement(const FcExpr* e) {
    if (e->kind == EK_UnaryExpr && ((const FcUnaryExpr*)e)->op == UOP_Negate) e = ((const FcUnaryExpr*)e)->operand;
    return e->kind == EK_LiteralExpr;
}
static void EmitArrayLiteralPart(FcComp* cm, int at, int count) {
    E_op(cm, OP_ArrayLiteralPart);
    E_u16(cm, at & 0xFFFF);
    E_u16(cm, (int)((uint32_t)at >> 16));
    E_u16(cm, count);
}
static void CompileLongArrayLiteral(FcComp* cm, FcArrayLiteralExpr* al) {
    FcList* elements = al->elements;
    int at = 0, n, i;
    EmitLoadConst(cm, fcConstWithWide(CC_, fcMakeInt(CC_, elements->count), cm->sh->rr->intWidth < 64 ? 64 : 0));
    E_op(cm, OP_NewArray);
    while (at < elements->count) {
        bool constants = IsConstantElement((FcExpr*)elements->items[at]);
        for (n = 1; n < ARRAY_LITERAL_PART && at + n < elements->count && IsConstantElement((FcExpr*)elements->items[at + n]) == constants; n++) { }
        if (!constants) {
            for (i = 0; i < n; i++) CompileExpr(cm, (FcExpr*)elements->items[at + i]);
            EmitArrayLiteralPart(cm, at, n);
        } else {   /* (the array is the `this` of the function, which gives it back) */
            FcComp* inner = fcCompInner(cm, cm->enclosingClass);
            int proto;
            inner->wideLiteral = cm->wideLiteral;
            fcChunkMarkLine(CC_, inner->chunk, CurrentSourceIndex(cm), al->h.line);
            E_op(inner, OP_LoadThis);
            for (i = 0; i < n; i++) CompileExpr(inner, (FcExpr*)elements->items[at + i]);
            EmitArrayLiteralPart(inner, at, n);
            E_op(inner, OP_Return);
            proto = fcChunkAddProto(CC_, CH_, fcProtoNew(CC_, inner->chunk, 0, ACC_Private, NULL, false));
            E_op(cm, OP_CallProtoWithThis);
            E_u16(cm, proto);
            E_u8(cm, 0);
        }
        at += n;
    }
}
/* `int.Bits == 16`: known here - 1, 0; -1: another condition. Only the branch it is gets compiled (`? :`, `if`). */
static int BitsCondition(FcComp* cm, const FcExpr* e) {
    const FcBinaryExpr* b = (const FcBinaryExpr*)e;
    if (e->kind != EK_BinaryExpr || b->op != BOP_Eq || b->left->kind != EK_TypeBitsExpr || b->right->kind != EK_LiteralExpr
        || ((const FcLiteralExpr*)b->right)->value.kind != VK_Int || !cm->sh->bitsOf || !fcDictHas(cm->sh->bitsOf, b->left)) return -1;
    return FC_VALI(fcDictGet(cm->sh->bitsOf, b->left)) - 1 == ((const FcLiteralExpr*)b->right)->value.i;
}
/* the number a literal is in the width it goes to (the type checker: TakesPattern); NULL: the one written */
static const FcBitPattern* PatternOf(FcComp* cm, const FcExpr* e) { return cm->sh->rr->bitPatterns ? (const FcBitPattern*)fcDictGet(cm->sh->rr->bitPatterns, e) : NULL; }
static void CompileExprCore(FcComp* cm, FcExpr* expr) {
    FcCtx* c = CC_;
    int i;
    const FcBitPattern* pattern = (expr->kind == EK_LiteralExpr || expr->kind == EK_UnaryExpr) ? PatternOf(cm, expr) : NULL;
    if (pattern != NULL) {
        FcConst* v = fcMakeInt(c, pattern->value);
        EmitLoadConst(cm, pattern->wide != 0 ? fcConstWithWide(c, v, pattern->wide) : v);
        return;
    }
    switch (expr->kind) {
        case EK_LiteralExpr: {
            FcLiteralExpr* lit = (FcLiteralExpr*)expr;
            FcConst* v = fcConstOfValue(c, &lit->value);
            if (v->kind == CK_Int && v->en == NULL) {
                int wide = fcLiteralIsWide(cm->sh->rr->intWidth, &lit->value, false) ? 64 : cm->wideLiteral;   /* (never cut on its own: SPEC 8.2.2) */
                if (wide != 0) v = fcConstWithWide(c, v, wide);
            }
            EmitLoadConst(cm, v);
            break;
        }
        case EK_TypeBitsExpr: {
            void* bits;
            FcTypeBitsExpr* tb = (FcTypeBitsExpr*)expr;
            EmitLoadConst(cm, fcMakeInt(c, cm->sh->bitsOf && fcDictTry(cm->sh->bitsOf, expr, &bits) ? FC_VALI(bits) - 1 : (tb->width != FC_NULL_INT ? tb->width : 64)));
            break;
        }
        case EK_IdentifierExpr: {
            void* methodRef;   /* (a bare method name: a method reference - SPEC 4.2.2) */
            if (cm->sh->rr->methodRefs && fcDictTry(cm->sh->rr->methodRefs, expr, &methodRef)) { CompileMethodRef(cm, expr, (const FcMethodRef*)methodRef); break; }
            CompileIdentifierLoad(cm, (FcIdentifierExpr*)expr);
            break;
        }
        case EK_UnaryExpr: CompileUnary(cm, (FcUnaryExpr*)expr); break;
        case EK_BinaryExpr: CompileBinary(cm, (FcBinaryExpr*)expr); break;
        case EK_RebindExpr:
            CompileExpr(cm, ((FcRebindExpr*)expr)->lambda);
            CompileExpr(cm, ((FcRebindExpr*)expr)->target);
            E_op(cm, OP_RebindLambda);
            break;
        case EK_WithExpr: CompileWith(cm, (FcWithExpr*)expr); break;
        case EK_ConditionalAccessExpr: {
            FcConditionalAccessExpr* access = (FcConditionalAccessExpr*)expr;
            int skipAt, doneAt;
            CompileExpr(cm, access->target);
            E_op(cm, OP_Dup);
            if (access->checkMember && !fcProvenMember(cm, expr)) {
                E_op(cm, OP_HasMember);
                E_u16(cm, E_str(cm, access->member));
            } else {
                E_op(cm, OP_IsOfType);
                E_u16(cm, E_str(cm, "undefined"));
                E_op(cm, OP_LogicalNot);
            }
            skipAt = EmitJumpIfFalse(cm);
            CompileExpr(cm, access->inner);
            E_op(cm, OP_Jump);
            doneAt = E_here(cm);
            E_u16(cm, 0);
            E_patch(cm, skipAt, E_here(cm));
            E_op(cm, OP_Pop);
            CompileExpr(cm, fcUndefinedLiteral(c, access->h.line));
            E_patch(cm, doneAt, E_here(cm));
            break;
        }
        case EK_ConditionalTargetExpr: break;
        case EK_CatchExpr: CompileCatchExpr(cm, (FcCatchExpr*)expr); break;
        case EK_ConditionalExpr: {
            FcConditionalExpr* ce = (FcConditionalExpr*)expr;
            int elseJumpAt, endJumpAt, undefJumpAt = -1, undefEndAt = -1;
            FcBinaryOp cop = ce->condition->kind == EK_BinaryExpr ? ((FcBinaryExpr*)ce->condition)->op : BOP__NONE;
            int wide = cm->wideLiteral;   /* (of the branches, not of the condition) */
            int known = BitsCondition(cm, ce->condition);
            if (known >= 0) { CompileExpr(cm, known ? ce->then : ce->otherwise); break; }
            cm->wideLiteral = 0;
            CompileExpr(cm, ce->condition);
            cm->wideLiteral = wide;
            if (!(cop == BOP_Lt || cop == BOP_LtEq || cop == BOP_Gt || cop == BOP_GtEq || ce->condition->kind == EK_LiteralExpr)) {
                /* (a condition undefined: the result is undefined, neither side is evaluated - DECISIONS Nachtrag 14.12.2026 (5)) */
                E_op(cm, OP_Dup);
                E_op(cm, OP_IsOfType);
                E_u16(cm, E_str(cm, "undefined"));
                E_op(cm, OP_JumpIfFalse);
                undefJumpAt = E_here(cm);
                E_u16(cm, 0);
                E_op(cm, OP_Jump);
                undefEndAt = E_here(cm);
                E_u16(cm, 0);
                E_patch(cm, undefJumpAt, E_here(cm));
            }
            elseJumpAt = EmitJumpIfFalse(cm);
            CompileExpr(cm, ce->then);
            E_op(cm, OP_Jump);
            endJumpAt = E_here(cm);
            E_u16(cm, 0);
            E_patch(cm, elseJumpAt, E_here(cm));
            CompileExpr(cm, ce->otherwise);
            E_patch(cm, endJumpAt, E_here(cm));
            if (undefEndAt >= 0) E_patch(cm, undefEndAt, E_here(cm));
            break;
        }
        case EK_UnitCoerceExpr: {
            FcUnitCoerceExpr* uc = (FcUnitCoerceExpr*)expr;
            if (uc->relabel && uc->targetUnitName != NULL) {
                CompileExpr(cm, uc->operand);
                cm->castFrom = CH_->len;
                E_op(cm, OP_RelabelUnit);
                E_u16(cm, fcChunkAddUnit(c, CH_, fcUParse(c, uc->targetUnitName)));
            } else CompileStandaloneCoercion(cm, expr);
            break;
        }
        case EK_TypeCoerceExpr: {
            FcTypeCoerceExpr* tc = (FcTypeCoerceExpr*)expr;
            FcEnumType* enumType;
            const char* paramText;
            if (tc->cut && tc->targetClass == NULL && tc->targetTypeKeyword >= 0) {
                /* `x$int`, `x$int[8]`, `x$byte`, `x$word`, `x$char`, `x$float` (docs/spec/TYPING.md 4.2.1; `x$` the type checker made explicit): a float that goes to
                 * a whole number drops its fraction first (__MathCall 16), then the conversion of `!` - which cuts an int to the width */
                void* mathIdx;
                if (EmitCutLiteral(cm, tc)) break;
                if (tc->targetTypeKeyword != TT_KwFloat) {
                    if (!fcDictTry(cm->sh->natives->index, "__MathCall", &mathIdx)) fcCompNotSupported(cm, "No native function named '%s' is registered.", "__MathCall");
                    fcChunkUseFeature(CH_, fcNativeLevel("__MathCall", 16));
                    EmitLoadConst(cm, fcMakeInt(c, 16));
                    if (tc->operand == cm->storeValue) cm->storeUnder = 1;
                    CompileExpr(cm, tc->operand);
                    E_op(cm, OP_CallNative);
                    E_u16(cm, FC_VALI(mathIdx) - 1);
                    E_u8(cm, 2);
                    NoteOperand(cm, expr, CH_->lastOpStart, 2);
                } else CompileExpr(cm, tc->operand);
                cm->castFrom = CH_->len;
                if (tc->targetTypeKeyword == TT_KwWord) { E_op(cm, OP_ConvertWidth); E_u8(cm, 0); E_u8(cm, 8); }
                else if (tc->width > 0) {
                    E_op(cm, OP_ConvertWidth);
                    E_u8(cm, tc->width & 0xFF);
                    E_u8(cm, (tc->targetTypeKeyword == TT_KwFloat ? 1 : 0) | (tc->isUnsigned ? 2 : 0));
                } else EmitCoerceTypeStatic(cm, TokenTypeToTag(cm, tc->targetTypeKeyword));
                break;
            }
            if ((paramText = ParamTypeText(cm, tc->targetClass)) != NULL) {
                CompileExpr(cm, tc->operand);
                cm->castFrom = CH_->len;
                E_op(cm, OP_CastTo);
                E_u16(cm, E_str(cm, paramText));
            } else if (tc->targetClass != NULL && tc->targetClass->arrayRank > 0) {
                /* `x!int[]`, `x!Circle[][]` (SPEC 6): CastTo of the element's name (as `is of` names it) with a "[]" per rank - the run time checks that the
                 * value is such an array (its element type the same or one below; an untyped one: each element is one) and converts nothing */
                CompileExpr(cm, tc->operand);
                cm->castFrom = CH_->len;
                E_op(cm, OP_CastTo);
                E_u16(cm, E_str(cm, ArrayTypeText(cm, tc->targetClass)));
            } else if (tc->targetClass != NULL && ((enumType = EnumOfTypeRef(cm, tc->targetClass)) != NULL
                    || (!fcKnownAnyType(cm, ResolveTypeRef(cm, tc->targetClass)) && (enumType = EnumTypeNamed(cm, tc->targetClass->baseName)) != NULL))) {
                CompileExpr(cm, tc->operand);
                cm->castFrom = CH_->len;
                E_op(cm, OP_ToEnum);
                E_u16(cm, E_const(cm, fcMakeEnum(c, 0, enumType)));
            } else if (tc->targetClass != NULL) {
                /* (`x!List<int>`: the text with its type arguments, "List<int>", `x!List<T>` "List<$0@Box>" - the run time checks them too; DECISIONS Nachtrag
                 * 19.12.2026 (3)) */
                const char* text = tc->targetClass->typeArgs && tc->targetClass->typeArgs->count > 0 ? fcCastTypeText(cm, tc->targetClass) : NULL;
                CompileExpr(cm, tc->operand);
                cm->castFrom = CH_->len;
                E_op(cm, OP_CastTo);
                E_u16(cm, E_str(cm, text ? text : ResolveTypeRef(cm, tc->targetClass)));
                /* (`x!lambda<int, T>`: the number and the types of its parameters, as a declaration checks them - DECISIONS Nachtrag 21.12.2026 (5); `x!lambda`:
                 * those of the declaration it goes to - (6)) */
                {
                    void* fromTarget;
                    if (cm->sh->rr->lambdaCasts && fcDictTry(cm->sh->rr->lambdaCasts, tc, &fromTarget)) EmitCheckLambdaSignatureIfNeeded(cm, (const FcTypeRef*)fromTarget);
                    else if (tc->targetClass->lambdaSignature && !tc->targetClass->lambdaSignature->isSelector && !tc->targetClass->lambdaSignature->isExpression)
                        EmitCheckLambdaSignatureIfNeeded(cm, tc->targetClass);
                }
            } else if (tc->targetTypeKeyword == TT_KwWord) {
                /* (`x!word`, `x!int[8]`, `x!byte`, `x!float[32]`: flag 16 - the value must fit, else the ArgumentException; TYPING 4.2.1) */
                bool bits64 = tc->operand->kind == EK_LiteralExpr && ((FcLiteralExpr*)tc->operand)->value.kind == VK_Int && ((FcLiteralExpr*)tc->operand)->value.i < 0;
                CompileExpr(cm, tc->operand);
                cm->castFrom = CH_->len;
                E_op(cm, OP_ConvertWidth);
                E_u8(cm, 0);
                E_widthFlags(cm, bits64 ? 8 : 8 | 16);   /* (`18446744073709551615!word`: a literal from 2^63 on is its 64 bits - the word they are) */
            } else if (tc->width > 0) {
                if (EmitCutLiteral(cm, tc)) break;
                CompileExpr(cm, tc->operand);
                cm->castFrom = CH_->len;
                E_op(cm, OP_ConvertWidth);
                E_u8(cm, tc->width & 0xFF);
                E_widthFlags(cm, (tc->targetTypeKeyword == TT_KwFloat ? 1 : 0) | (tc->isUnsigned ? 2 : 0) | 16);
            } else CompileStandaloneCoercion(cm, expr);
            break;
        }
        case EK_AssignExpr: {
            FcAssignExpr* a = (FcAssignExpr*)expr;
            CompileAssign(cm, a);
            if (a->value->kind == EK_UnaryExpr && ((FcUnaryExpr*)a->value)->op == UOP_TryTake) { E_op(cm, OP_Pop); E_op(cm, OP_TookResult); }
            break;
        }
        case EK_IncDecExpr: CompileIncDec(cm, (FcIncDecExpr*)expr); break;
        case EK_ThisExpr: E_op(cm, OP_LoadThis); break;
        case EK_BaseExpr: fcCompNotSupported(cm, "'base' is only valid as 'base.Method(...)', not as a standalone value.");
        case EK_RangeExpr:
            CompileExpr(cm, ((FcRangeExpr*)expr)->from);
            CompileExpr(cm, ((FcRangeExpr*)expr)->to);
            E_op(cm, OP_CallStaticMethod);
            E_u16(cm, E_str(cm, "__Range"));
            E_u16(cm, E_str(cm, "Of"));
            E_u8(cm, 2);
            break;
        case EK_IsInExpr:
            CompileExpr(cm, ((FcIsInExpr*)expr)->operand);
            E_op(cm, OP_IsInUnit);
            E_u16(cm, fcChunkAddUnit(c, CH_, fcUParse(c, ((FcIsInExpr*)expr)->unitName)));
            break;
        case EK_IsOfExpr: {
            FcIsOfExpr* iof = (FcIsOfExpr*)expr;
            const char* paramText;
            if (iof->operand->kind == EK_IdentifierExpr && !fcDictHas(cm->sh->refs, iof->operand)) {
                const char* tpIsOfText = TypeArgText(cm, iof->stands ? iof->stands : fcTrNew(c, ((FcIdentifierExpr*)iof->operand)->name), cm->enclosingClass, NULL, 0);
                if (tpIsOfText[0] == '$' || iof->stands) {
                    E_op(cm, OP_TypeParamIsOf);
                    E_u16(cm, E_str(cm, tpIsOfText));
                    E_u16(cm, E_str(cm, ResolveTypeRef(cm, iof->typeRef)));
                    break;
                }
            }
            CompileExpr(cm, iof->operand);
            if ((paramText = ParamTypeText(cm, iof->typeRef)) != NULL) {
                E_op(cm, OP_IsOfType);
                E_u16(cm, E_str(cm, paramText));
                break;
            }
            if (iof->typeRef->lambdaSignature && !iof->typeRef->lambdaSignature->isSelector && !iof->typeRef->lambdaSignature->isExpression) {
                E_op(cm, OP_IsOfType);
                E_u16(cm, E_str(cm, LambdaIsOfText(cm, iof->typeRef)));
                break;
            }
            E_op(cm, OP_IsOfType);
            /* (`x is of int[8][]`, `x is of Dog[]`: the text of the array cast; `x is of List<int>`: with the type arguments, as the cast checks them - TYPING 5.1) */
            E_u16(cm, E_str(cm, iof->typeRef->arrayRank > 0 ? ArrayTypeText(cm, iof->typeRef)
                : iof->typeRef->typeArgs && iof->typeRef->typeArgs->count > 0 ? fcCastTypeText(cm, iof->typeRef) : ResolveTypeRef(cm, iof->typeRef)));
            break;
        }
        case EK_IsFromExpr: {
            FcIsFromExpr* ifr = (FcIsFromExpr*)expr;
            CompileExpr(cm, ifr->operand);
            CompileExpr(cm, ifr->ownerExpr);
            E_op(cm, OP_IsFrom);
            if (streq0(ifr->place, "temporary")) fcChunkUseFeature(CH_, FC_LEVEL_OwnerTests);   /* (the mode 5: an older VM would read it as `is from`) */
            E_u8(cm, streq0(ifr->place, "alive") ? 4 : streq0(ifr->place, "temporary") ? 5 : streq0(ifr->place, "local") ? 2 : streq0(ifr->place, "global") ? 3 : ifr->transitive ? 1 : 0);
            break;
        }
        case EK_NewExpr: {
            FcNewExpr* ne = (FcNewExpr*)expr;
            uint64_t newCopyMask = CompileArgs(cm, ne->args, true, fcRpNamed(cm, fcRpForConstructor(cm, ResolveNewClassName(cm, ne), ne->args->count), "c", ResolveNewClassName(cm, ne), ne->args->count, ne->argNames));
            EmitTypeArgs(cm, ne);
            EmitCopyArgsPrefix(cm, newCopyMask);
            EmitArgNames(cm, ne->argNames);
            E_op(cm, OP_NewObject);
            E_u16(cm, E_str(cm, ResolveNewClassName(cm, ne)));
            E_u8(cm, ne->args->count);
            break;
        }
        case EK_NewArrayExpr: {
            FcNewArrayExpr* na = (FcNewArrayExpr*)expr;
            const char* newText = NULL;
            int newCode, numKind;
            FcTypeRef* et = na->elementType;
            CompileArrayAlloc(cm, na->sizeExprs, 0, false);
            NoteResumedSize(cm);
            if (na->sizeExprs->count == 1 && et && et->arrayRank == 0 && et->pointerDepth == 0 && et->typeArgs == NULL) {
                const char* paramText = TypeArgText(cm, et, cm->enclosingClass, NULL, 0);
                if (paramText[0] == '$') {
                    E_op(cm, OP_TypeArrayOfParam);
                    E_u16(cm, E_str(cm, paramText));
                    break;
                }
            }
            /* (`new class[n]`, `new any[n]`: an array without an element type, as before - the store for every value the packages use; the declaration
             * it goes to types it, `class cs[] = new class[2]`) */
            if (!streq0(et->baseName, "class") && !streq0(et->baseName, "any") && (newCode = ClassArrayCode(cm, et, na->sizeExprs->count, cm->enclosingClass, &newText)) != 0) EmitWidthIfNeeded(cm, newCode, newText);
            else if (na->sizeExprs->count > 0 && na->sizeExprs->count < 256 && et && et->arrayRank == 0 && et->pointerDepth == 0 && (numKind = fcArrayNumKindOf(CC_, et)) != 0) {
                E_op(cm, OP_TypeArray);
                E_u8(cm, numKind & 0xFF);
                E_u8(cm, na->sizeExprs->count);
                E_u16(cm, 0xFFFF);
            }
            break;
        }
        case EK_NewBufferExpr: {
            FcNewBufferExpr* nb = (FcNewBufferExpr*)expr;
            CompileExpr(cm, nb->sizeExpr);
            E_op(cm, nb->words ? OP_NewArray : OP_MakeBuffer);
            NoteResumedSize(cm);
            if (nb->words) EmitWidthIfNeeded(cm, 0x10000 | (1 << 8) | AE_Word, NULL);
            break;
        }
        case EK_ArrayLiteralExpr: {
            FcArrayLiteralExpr* al = (FcArrayLiteralExpr*)expr;
            uint32_t partMask = 0;
            if (al->elements->count > ARRAY_LITERAL_WHOLE) CompileLongArrayLiteral(cm, al);
            else for (i = 0; i < al->elements->count; i++) CompileExpr(cm, (FcExpr*)al->elements->items[i]);
            if (al->elements->count <= 32)
                for (i = 0; i < al->elements->count; i++) {
                    FcExprKind k = ((FcExpr*)al->elements->items[i])->kind;
                    if (k == EK_ArrayLiteralExpr || k == EK_NewArrayExpr || k == EK_NewBufferExpr) partMask |= 1u << i;
                }
            if (al->elements->count > ARRAY_LITERAL_WHOLE) { }
            else if (partMask == 0) { E_op(cm, OP_MakeArrayLiteral); E_u16(cm, al->elements->count); }
            else {
                E_op(cm, OP_MakeArrayLiteralParts);
                E_u16(cm, al->elements->count);
                E_u16(cm, (int)(partMask & 0xFFFF));
                E_u16(cm, (int)(partMask >> 16));
            }
            {   /* (a literal without a typed target is an array of its elements' type, a defined one when every element is defined -
                 * docs/spec/DEFINED_LITERALS.md; with a typed target the declaration types it, as before) */
                FcLitArray* lit = cm->sh->rr->literalArrays ? (FcLitArray*)fcDictGet(cm->sh->rr->literalArrays, expr) : NULL;
                if (lit != NULL && lit->element != NULL && lit->ofVar) {
                    FcTypeRef* et = fcTrCopy(c, lit->element);
                    const char* text = NULL;
                    int code;
                    et->nonNull = lit->defined;
                    if ((code = ClassArrayCode(cm, et, 1, cm->enclosingClass, &text)) != 0 && (code & 0x3F) != AE_Untyped) EmitWidthIfNeeded(cm, code | TA_Literal, text);
                    else if (code == 0 && (code = fcTrArrayWidthCode(CC_, et, 1)) != 0 && (code & 0x3F) != AE_U8 && (code & 0x3F) != AE_Word)
                        EmitWidthIfNeeded(cm, code | TA_Literal, fcArrayUnitDemandOf(c, et));
                }
            }
            break;
        }
        case EK_InterpolatedStringExpr: {
            FcInterpolatedStringExpr* ise = (FcInterpolatedStringExpr*)expr;
            EmitLoadConst(cm, fcMakeString(c, ""));
            for (i = 0; i < ise->parts->count; i++) {
                FcInterpolationPart* part = (FcInterpolationPart*)ise->parts->items[i];
                if (!part->isExpression) EmitLoadConst(cm, fcMakeString(c, part->text));
                else {
                    CompileExpr(cm, part->expression);
                    if (part->format != NULL) { E_op(cm, OP_FormatValue); E_u16(cm, E_str(cm, part->format)); }
                }
                E_op(cm, OP_Add);
            }
            break;
        }
        case EK_MemberExpr: {
            FcMemberExpr* me = (FcMemberExpr*)expr;
            FcResolvedRef* memberRef = (FcResolvedRef*)fcDictGet(cm->sh->refs, expr);
            void* bits;
            void* methodRef;
            if (cm->sh->rr->methodRefs && fcDictTry(cm->sh->rr->methodRefs, expr, &methodRef)) { CompileMethodRef(cm, expr, (const FcMethodRef*)methodRef); break; }
            if (streq0(me->name, "Bits") && cm->sh->bitsOf && fcDictTry(cm->sh->bitsOf, expr, &bits)) {
                CompileExpr(cm, me->target);
                E_op(cm, OP_Pop);
                EmitLoadConst(cm, fcMakeInt(c, FC_VALI(bits) - 1));
                break;
            }
            if (memberRef && memberRef->kind == RR_EnumMember) {
                FcEnumType* et = memberRef->enumType ? (FcEnumType*)fcDictGet(cm->sh->enumTypes, memberRef->enumType) : NULL;
                EmitLoadConst(cm, et ? fcMakeEnum(c, memberRef->value, et) : fcMakeInt(c, memberRef->value));
                break;
            }
            if (memberRef && memberRef->kind == RR_StaticMember) {
                E_op(cm, OP_GetStaticField);
                E_u16(cm, E_str(cm, memberRef->className));
                E_u16(cm, E_str(cm, me->name));
                break;
            }
            CompileExpr(cm, me->target);
            E_op(cm, OP_GetField);
            E_u16(cm, E_str(cm, me->name));
            break;
        }
        case EK_IndexExpr:
            CompileExpr(cm, ((FcIndexExpr*)expr)->target);
            CompileExpr(cm, ((FcIndexExpr*)expr)->index);
            NoteReceiverTypeArgs(cm, expr);
            E_op(cm, OP_ArrayGet);
            break;
        case EK_ThrowExpr:
            {
                const FcTypeRef* place = cm->throwPlace;
                cm->throwPlace = NULL;
                CompileExpr(cm, ((FcThrowExpr*)expr)->value);
                E_op(cm, OP_Throw);
                NoteResumed(cm, (FcTypeRef*)place);
            }
            break;
        case EK_LambdaExpr: {
            FcLambdaExpr* lam = (FcLambdaExpr*)expr;
            if (cm->sh->rr->treeLambdas && fcDictHas(cm->sh->rr->treeLambdas, lam) && fcSetAdd(cm->sh->rawTreeLambdas, lam)) {
                FC_TRY(c) {
                    CompileExpr(cm, TreeCall(cm, lam));
                } FC_CATCH(c) {
                    fcDictRemove(cm->sh->rawTreeLambdas, lam);
                    fcRethrow(c);
                } FC_END_TRY;
                fcDictRemove(cm->sh->rawTreeLambdas, lam);
                break;
            }
            CompileLambda(cm, lam);
            break;
        }
        case EK_ProbeExpr: {
            FcProbeExpr* probe = (FcProbeExpr*)expr;
            CompileExpr(cm, probe->target);
            CompileExpr(cm, probe->handler);
            E_op(cm, OP_Probe);
            E_u16(cm, probe->member ? E_str(cm, probe->member) : 0);
            E_u8(cm, (probe->isChanging ? 1 : 0) | (probe->member == NULL ? 2 : 0));
            break;
        }
        case EK_SyncGlobalsExpr: E_op(cm, OP_SyncGlobals); break;
        case EK_SyncExpr: {
            FcSyncExpr* se = (FcSyncExpr*)expr;
            CompileExpr(cm, se->target);
            E_op(cm, OP_Sync);
            E_u8(cm, (se->isTry ? 1 : 0) | (se->isFlat ? 2 : 0));
            break;
        }
        case EK_TryProcessExpr: CompileExpr(cm, ((FcTryProcessExpr*)expr)->target); E_op(cm, OP_TryProcess); break;
        case EK_TryCallExpr: {
            FcTryCallExpr* tce = (FcTryCallExpr*)expr;
            FcCallExpr* innerCall = (FcCallExpr*)tce->call;
            FcMemberExpr* takeMember = (FcMemberExpr*)innerCall->callee;
            FcCallExpr* call = FC_NEW(c, FcCallExpr, .h = { EK_CallExpr, innerCall->h.line },
                .callee = (FcExpr*)fcNewMember(c, takeMember->h.line, takeMember->target, fcFmt(c, "try%s", takeMember->name)), .args = innerCall->args);
            CompileCall(cm, call);
            break;
        }
        case EK_UntilExpr: {
            FcUntilExpr* until = (FcUntilExpr*)expr;
            for (i = 0; i < until->limits->count; i++) CompileExpr(cm, (FcExpr*)until->limits->items[i]);
            E_op(cm, OP_CancelPush);
            E_u8(cm, until->limits->count);
            CompileExpr(cm, until->inner);
            E_op(cm, OP_CancelPop);
            break;
        }
        case EK_AwaitOnExpr: {
            FcAwaitOnExpr* awaitOn = (FcAwaitOnExpr*)expr;
            for (i = 0; i < awaitOn->args->count; i++) CompileExpr(cm, (FcExpr*)awaitOn->args->items[i]);
            CompileLambda(cm, (FcLambdaExpr*)awaitOn->lambda);
            E_op(cm, OP_PostGlobal);
            E_u8(cm, (awaitOn->args->count | 0x80 | 0x40) & 0xFF);
            E_u8(cm, 0);
            break;
        }
        case EK_CallExpr: {
            FcCallExpr* call = (FcCallExpr*)expr;
            if (call->dedicated) {
                FcCallExpr* copy = (FcCallExpr*)fcNodeDup(c, call, sizeof *call);
                copy->dedicated = false;
                E_op(cm, OP_Dedicate);
                CompileCall(cm, copy);
                E_op(cm, OP_Undedicate);
            } else CompileCall(cm, call);
            break;
        }
        default: fcCompNotSupported(cm, "Expression type %s is not supported.", fcExprKindName(expr->kind));
    }
}

/* TrySelectorPath */
static FcList* TrySelectorPath(FcCtx* c, FcLambdaExpr* lambda) {
    FcStmt* only;
    FcExpr* value;
    FcList* path;
    FcList* reversed;
    int i;
    if (lambda->params->count != 1 || lambda->body->statements->count != 1) return NULL;
    only = (FcStmt*)lambda->body->statements->items[0];
    if (only->kind != SK_ReturnStmt || !((FcReturnStmt*)only)->value) return NULL;
    value = ((FcReturnStmt*)only)->value;
    path = fcListNew(c);
    while (value->kind == EK_MemberExpr) { fcListAdd(c, path, (void*)((FcMemberExpr*)value)->name); value = ((FcMemberExpr*)value)->target; }
    if (path->count == 0 || value->kind != EK_IdentifierExpr || !streq0(((FcIdentifierExpr*)value)->name, ((FcLambdaParam*)lambda->params->items[0])->name)) return NULL;
    reversed = fcListNew(c);
    for (i = path->count - 1; i >= 0; i--) fcListAdd(c, reversed, path->items[i]);
    return reversed;
}

static bool fcIsHandoverCall(FcExpr* e) {
    return e && e->kind == EK_CallExpr && ((FcCallExpr*)e)->callee->kind == EK_IdentifierExpr && streq0(((FcIdentifierExpr*)((FcCallExpr*)e)->callee)->name, FC_HANDOVER_NATIVE);
}

static void CompileLambda(FcComp* cm, FcLambdaExpr* lambda) {
    FcCtx* c = CC_;
    FcComp* inner = fcCompInner(cm, cm->enclosingClass);
    FcResolvedRef* captureRef = (FcResolvedRef*)fcDictGet(cm->sh->refs, lambda);
    FcProto* proto;
    FcList* captures = NULL;
    FcList* sigParams = lambda->params;
    bool hasOnTarget;
    int i, protoIdx;
    inner->chunk->ownerClass = cm->enclosingClass;
    inner->topLevelSourceIndex = CurrentSourceIndex(cm);
    inner->methodTypeParams = cm->methodTypeParams;
    if ((cm->methodTypeParams && cm->methodTypeParams->count > 0) || (cm->enclosingClass && cm->enclosingClass->decl && cm->enclosingClass->decl->typeParams
        && cm->enclosingClass->decl->typeParams->count > 0) || cm->lambdaTypeRefs != NULL) {
        inner->lambdaTypeRefs = fcListNew(c);
        E_op(inner, OP_TakeCallTypeArgs);
    }
    for (i = 0; i < lambda->params->count; i++) fcChunkMarkLocalName(c, inner->chunk, 0, i, ((FcLambdaParam*)lambda->params->items[i])->name);
    if (captureRef && captureRef->kind == RR_LambdaCaptures)
        for (i = 0; i < captureRef->variables->count; i++) fcChunkMarkLocalName(c, inner->chunk, 0, lambda->params->count + i, ((FcIdentifierExpr*)captureRef->variables->items[i])->name);
    {   /* an untyped parameter typed by the target of the lambda (`int lambda<string> g = s => ...`) gets the entry of `(string s)` */
        FcDict* contextTypes = cm->sh->rr->contextParamTypes;
        FcList* typedParams = lambda->params;
        if (contextTypes && fcDictCount(contextTypes) > 0) {
            for (i = 0; i < lambda->params->count; i++) {
                FcLambdaParam* p = (FcLambdaParam*)lambda->params->items[i];
                FcTypeRef* contextType;
                if (p->type != NULL || (contextType = (FcTypeRef*)fcDictGet(contextTypes, p)) == NULL) continue;
                if (typedParams == lambda->params) { int k; typedParams = fcListNew(c); for (k = 0; k < lambda->params->count; k++) fcListAdd(c, typedParams, lambda->params->items[k]); }
                {
                    FcLambdaParam* typed = (FcLambdaParam*)fcAlloc(c, sizeof *typed);
                    *typed = *p;
                    typed->type = contextType;
                    /* an array (`lambda<int[]>`) is the parameter `(int a[])`: the ranks after the name */
                    if (contextType->arrayRank > 0) {
                        int k;
                        FcTypeRef* element = fcTrCopy(c, contextType);
                        element->arrayRank = 0;
                        typed->type = element;
                        typed->arrayRanks = fcListNew(c);
                        for (k = 0; k < contextType->arrayRank; k++) fcListAdd(c, typed->arrayRanks, NULL);
                    }
                    typedParams->items[i] = typed;
                }
            }
        }
        EmitLambdaParamChecks(cm, inner, typedParams, (FcStmt*)lambda->body, false);
        EmitRefParamChecks(inner, typedParams);
        sigParams = typedParams;
    }
    for (i = 0; i < lambda->body->statements->count; i++) CompileStmt(inner, (FcStmt*)lambda->body->statements->items[i]);
    EmitLoadConst(inner, fcMakeUndefined(c));
    E_op(inner, OP_Return);
    proto = fcProtoNew(c, inner->chunk, lambda->params->count, ACC_Public, CompileParamDefaults(cm, cm->enclosingClass, lambda->params), false);
    proto->paramTypes = LambdaTypesOf(inner, proto, sigParams, cm->enclosingClass);   /* (what a lambda declaration it goes into checks: CheckLambdaTypes - TYPING phase 4) */
    LambdaFullSignature(inner, proto, sigParams, cm->sh->rr->lambdaResults ? (FcTypeRef*)fcDictGet(cm->sh->rr->lambdaResults, lambda) : NULL, cm->enclosingClass);
    proto->paramNames = fcListNew(c);
    for (i = 0; i < lambda->params->count; i++) fcListAdd(c, proto->paramNames, (void*)((FcLambdaParam*)lambda->params->items[i])->name);
    if (Reflection(cm)) proto->selectorPath = TrySelectorPath(c, lambda);
    if (captureRef && captureRef->kind == RR_LambdaCaptures && captureRef->loads) {
        FcList* names = fcListNew(c);
        FcDict* readOnly;
        for (i = 0; i < captureRef->variables->count; i++) fcListAdd(c, names, (void*)((FcIdentifierExpr*)captureRef->variables->items[i])->name);
        readOnly = fcAstNamesReadOnly(c, lambda, names);
        for (i = 0; i < captureRef->loads->count && i < 64; i++) {
            FcExpr* load = (FcExpr*)captureRef->loads->items[i];
            if (fcIsHandoverCall(load)) proto->captureMovedMask |= (uint64_t)1 << i;
            else if (load && load->kind == EK_UnaryExpr && ((FcUnaryExpr*)load)->op == UOP_DeepCopy && !((FcUnaryExpr*)load)->typedCopy && !fcDictHas(readOnly, ((FcIdentifierExpr*)captureRef->variables->items[i])->name))
                proto->captureCopyMask |= (uint64_t)1 << i;
        }
    }
    protoIdx = fcChunkAddProto(c, CH_, proto);
    if (captureRef && captureRef->kind == RR_LambdaCaptures) captures = captureRef->variables;
    if (captures) {
        if (captures->count > 255) fcCompNotSupported(cm, "A lambda can capture at most 255 outer variables.");
        for (i = 0; i < captures->count; i++) {
            FcExpr* load = captureRef->loads ? (FcExpr*)captureRef->loads->items[i] : NULL;
            CompileExpr(cm, load ? load : (FcExpr*)captures->items[i]);
        }
    }
    hasOnTarget = lambda->onTarget != NULL;
    if (hasOnTarget) CompileExpr(cm, lambda->onTarget);
    if (inner->lambdaTypeRefs && inner->lambdaTypeRefs->count > 0) {
        E_op(cm, OP_SetTypeArgs);
        E_u16(cm, E_str(cm, MapTypeRefs(cm, inner->lambdaTypeRefs)));
        E_u8(cm, 2);
    }
    if (captures) {
        E_op(cm, OP_MakeLambdaCapturing);
        E_u16(cm, protoIdx);
        E_u8(cm, hasOnTarget ? 1 : 0);
        E_u8(cm, captures->count);
        if (captureRef->loads)
            for (i = 0; i < captures->count; i++)
                if (fcIsHandoverCall((FcExpr*)captureRef->loads->items[i])) {
                    FcAssignExpr* clear = FC_NEW(c, FcAssignExpr, .h = { EK_AssignExpr, lambda->h.line }, .target = (FcExpr*)captures->items[i],
                        .value = fcUndefinedLiteral(c, lambda->h.line));
                    CompileExpr(cm, (FcExpr*)clear);
                    E_op(cm, OP_Pop);
                }
    } else {
        E_op(cm, OP_MakeLambda);
        E_u16(cm, protoIdx);
        E_u8(cm, hasOnTarget ? 1 : 0);
    }
}

/* The signature a method reference calls exactly (SPEC 4.2.2): the OverloadHint "\x02name\x1f argc\x1f params\x1f type params\x1f type..." with the
 * overload descriptors of the chosen method (as its proto has them: "k:int", "c:Geo.Point", ""; a type parameter of the method or its class is "g:").
 * The VM and the native code call the overload of the object's class with that signature - the one the type checker chose or its override - instead
 * of choosing by the values. */
static const char* MethodRefSignature(FcComp* cm, const FcMethodRef* ref, int argc) {
    FcBuf b = {0};
    FcList* savedTypeParams = cm->methodTypeParams;
    FcMethodDecl* md = ref->method;
    int i;
    cm->methodTypeParams = NULL;
    fcBufFmt(&b, "\x02%s\x1f%d\x1f%d\x1f%d", ref->name, argc, md->params->count, md->typeParams ? md->typeParams->count : 0);
    for (i = 0; i < md->params->count; i++) {
        FcLambdaParam* p = (FcLambdaParam*)md->params->items[i];
        bool typeParam = p->type != NULL && p->type->typeArgs == NULL && p->arrayRanks->count == 0 && p->type->arrayRank == 0
            && (fcTypeParamIndex(md->typeParams, p->type->baseName) >= 0 || fcTypeParamIndex(ref->classTypeParams, p->type->baseName) >= 0);
        fcBufFmt(&b, "\x1f%s", typeParam ? (p->byRef ? "&g:" : "g:") : fcOverloadJoined(CC_, OverloadTypeOf(cm, p, NULL), fcSigKeyOnly(CC_, OverloadSigOf(cm, p, NULL))));
    }
    cm->methodTypeParams = savedTypeParams;
    return fcBufDone(CC_, &b);
}

static const char* ExactCallSignature(FcComp* cm, const char* name, int argc, FcMethodDecl* md) {
    FcBuf b = {0};
    FcList* savedTypeParams = cm->methodTypeParams;
    int i;
    cm->methodTypeParams = NULL;
    fcBufFmt(&b, "\x02%s\x1f%d\x1f%d\x1f%d", name, argc, md->params->count, md->typeParams ? md->typeParams->count : 0);
    for (i = 0; i < md->params->count; i++) {
        FcLambdaParam* p = (FcLambdaParam*)md->params->items[i];
        const char* kind = OverloadTypeOf(cm, p, NULL);
        bool typeParam;
        if (*kind == '&') kind++;
        typeParam = p->type != NULL && p->type->typeArgs == NULL && p->arrayRanks->count == 0 && p->type->arrayRank == 0 && p->type->lambdaSignature == NULL
            && (fcTypeParamIndex(md->typeParams, p->type->baseName) >= 0 || (fcRpIsTypeParam(cm, p->type->baseName) && *kind != 'c' && *kind != 'i' && *kind != 'e' && *kind != 'k'));
        fcBufFmt(&b, "\x1f%s", typeParam ? (p->byRef ? "&g:" : "g:") : fcOverloadJoined(CC_, OverloadTypeOf(cm, p, NULL), fcSigKeyOnly(CC_, OverloadSigOf(cm, p, NULL))));
    }
    cm->methodTypeParams = savedTypeParams;
    return fcBufDone(CC_, &b);
}

/* A method reference (SPEC 4.2.2, the type checker chose it: FcMethodRef): the lambda `(params) => target.name(params)` bound with `on` to the target
 * (an instance method - a destroyed target is the DestroyedException of its calls, as for every lambda with `on`; through `base` the base class's
 * method, not virtual), or `(params) => Class.name(params)` (a static one - also through an object: the object is evaluated, not bound); its parameters
 * are typed by the target type like those of a lambda written there. The call carries the exact signature of the chosen overload (MethodRefSignature)
 * and, for a generic method, its type arguments. The object is checked where the reference is made: `undefined` is the exception its call would be
 * (`MethodTarget`). `MethodRef` gives the lambda what two references compare by. */
static void CompileMethodRef(FcComp* cm, FcExpr* site, const FcMethodRef* ref) {
    FcCtx* c = CC_;
    FcComp* inner = fcCompInner(cm, cm->enclosingClass);
    FcResolvedRef* memberRef = (FcResolvedRef*)fcDictGet(cm->sh->refs, site);
    FcList* params = fcListNew(c);
    FcProto* proto;
    bool hasOn = !ref->isStatic;
    int i, n = ref->paramTypes->count, protoIdx;
    uint64_t addresses = 0;
    inner->chunk->ownerClass = cm->enclosingClass;
    inner->topLevelSourceIndex = CurrentSourceIndex(cm);
    inner->methodTypeParams = cm->methodTypeParams;
    if ((cm->methodTypeParams && cm->methodTypeParams->count > 0) || (cm->enclosingClass && cm->enclosingClass->decl && cm->enclosingClass->decl->typeParams
        && cm->enclosingClass->decl->typeParams->count > 0) || cm->lambdaTypeRefs != NULL) {
        inner->lambdaTypeRefs = fcListNew(c);   /* (as for a lambda written here: the type arguments of the generic code it is made in) */
        E_op(inner, OP_TakeCallTypeArgs);
    }
    if (site->line > 0) fcChunkMarkLine(c, inner->chunk, CurrentSourceIndex(inner), site->line);
    for (i = 0; i < n; i++) {
        FcLambdaParam* p = (FcLambdaParam*)fcAlloc(c, sizeof *p);
        FcTypeRef* type = (FcTypeRef*)ref->paramTypes->items[i];
        memset(p, 0, sizeof *p);
        p->name = fcFmt(c, "arg%d", i);
        p->arrayRanks = fcListNew(c);
        if (type != NULL && type->arrayRank > 0) {   /* (an array, `lambda<int[]>`: the ranks after the name, as for `(int a[])`) */
            int k;
            FcTypeRef* element = fcTrCopy(c, type);
            element->arrayRank = 0;
            for (k = 0; k < type->arrayRank; k++) fcListAdd(c, p->arrayRanks, NULL);
            type = element;
        }
        p->type = type;
        p->byRef = i < 32 && ((ref->refs >> i) & 1u) != 0;
        fcListAdd(c, params, p);
        fcChunkMarkLocalName(c, inner->chunk, 0, i, p->name);
    }
    EmitLambdaParamChecks(cm, inner, params, NULL, true);
    if (!ref->isStatic && !ref->isBase) E_op(inner, OP_LoadThis);
    for (i = 0; i < n; i++) { E_op(inner, OP_LoadLocal); E_u16(inner, 0); E_u16(inner, i); if (i < 16 && ((ref->refs >> i) & 1u)) addresses |= (uint64_t)3 << (4 * i); }
    EmitCopyArgsPrefix(inner, addresses);   /* (a `ref` parameter is handed on: the address) */
    if (!ref->builtin) {
        E_op(inner, OP_OverloadHint);   /* (binding: exactly this overload - not FIRE_NO_OVERLOAD_HINTS) */
        E_u16(inner, E_str(inner, MethodRefSignature(cm, ref, n)));
    }
    if (ref->typeArgTexts) {
        bool any = false;
        for (i = 0; i < ref->typeArgTexts->count; i++) if (((const char*)ref->typeArgTexts->items[i])[0]) any = true;
        if (any) {
            E_op(inner, OP_SetTypeArgs);
            E_u16(inner, E_str(inner, MapTypeRefs(inner, ref->typeArgTexts)));
            E_u8(inner, 1);
        }
    }
    if (ref->isStatic) {
        E_op(inner, OP_CallStaticMethod);
        E_u16(inner, E_str(inner, memberRef && memberRef->kind == RR_StaticMember && memberRef->className ? memberRef->className : ref->className));
        E_u16(inner, E_str(inner, ref->name));
    } else if (ref->isBase) {
        if (cm->enclosingClass == NULL || cm->enclosingClass->base == NULL) fcCompNotSupported(cm, "'base.%s' outside of a class with a base class.", ref->name);
        E_op(inner, OP_CallBaseMethod);
        E_u16(inner, E_str(inner, cm->enclosingClass->base->name));
        E_u16(inner, E_str(inner, ref->name));
    } else {
        E_op(inner, OP_CallMethod);
        E_u16(inner, E_str(inner, ref->name));
    }
    E_u8(inner, n);
    E_op(inner, OP_Return);
    proto = fcProtoNew(c, inner->chunk, n, ACC_Public, NULL, false);
    proto->paramTypes = LambdaTypesOf(inner, proto, params, cm->enclosingClass);   /* (CheckLambdaTypes - TYPING phase 4) */
    {   /* (what the method gives: its declared type - nothing where it names a type parameter) */
        FcTypeRef* result = ref->method && !(ref->method->typeParams && ref->method->typeParams->count > 0) && !(ref->classTypeParams && ref->classTypeParams->count > 0)
            ? ref->method->returnType : NULL;
        LambdaFullSignature(inner, proto, params, result, cm->enclosingClass);
    }
    proto->paramNames = fcListNew(c);
    for (i = 0; i < n; i++) fcListAdd(c, proto->paramNames, (void*)((FcLambdaParam*)params->items[i])->name);
    protoIdx = fcChunkAddProto(c, CH_, proto);
    if (ref->isBase || (!ref->isStatic && ref->target == NULL)) E_op(cm, OP_LoadThis);
    else if (ref->target != NULL && (!ref->isStatic || ref->throughObject)) {
        CompileExpr(cm, ref->target);
        E_op(cm, OP_MethodTarget);   /* (`undefined.M` is the exception of `undefined.M(...)`, where the reference is made) */
        E_u16(cm, E_str(cm, ref->name));
        E_u8(cm, n);
        if (ref->isStatic) E_op(cm, OP_Pop);   /* (a static method through an object: the object is not bound) */
    }
    if (inner->lambdaTypeRefs && inner->lambdaTypeRefs->count > 0) {
        E_op(cm, OP_SetTypeArgs);
        E_u16(cm, E_str(cm, MapTypeRefs(cm, inner->lambdaTypeRefs)));
        E_u8(cm, 2);
    }
    E_op(cm, OP_MakeLambda);
    E_u16(cm, protoIdx);
    E_u8(cm, hasOn ? 1 : 0);
    E_op(cm, OP_MethodRef);
    E_u16(cm, E_str(cm, ref->origin));
}

static bool IsAddressable(FcComp* cm, FcExpr* arg);
static void CompileRefArgument(FcComp* cm, FcExpr* arg, int index);
static void EmitTakeToScope(FcComp* cm, int depth, bool tryTake);
static bool IsSetterClaim(FcComp* cm, void* node) { return cm->setterClaims && fcDictHas(cm->setterClaims, node); }

/* `obj.name(x)` reads the member and calls the lambda in it (CallMethod finds a field, but no property): the type checker knows it for a lambda - a method of that
 * name in another class does not matter then -, or no class has a method of that name and one has such a field or property */
static bool CallsLambdaMember(FcComp* cm, FcCallExpr* call, const char* name) {
    return (cm->sh->rr->lambdaCallRefs && fcDictHas(cm->sh->rr->lambdaCallRefs, call)) || fcRpIsLambdaField(cm, name);
}
/* Which arguments of a call of a lambda are passed by `ref`: those the lambda type says where it is known (rr->lambdaCallRefs), else - a lambda that is `any` -
 * those that some lambda or lambda type of the program with as many parameters declares `ref` (a lambda that does not gets the value), as a call of a method
 * asks the methods of its name (SPEC 5.4.2). `method`: `obj.name(x)`, a method of that name or a field that holds a lambda. */
static FcBoolMask* fcRpCopy(FcComp* cm, const FcBoolMask* m, int argc) {
    FcBoolMask* r = (FcBoolMask*)fcAlloc(CC_, sizeof *r);
    int i;
    r->overloaded = m != NULL && m->overloaded;
    r->unknown = m != NULL && m->unknown;
    r->count = argc;
    r->items = (bool*)fcAlloc(CC_, sizeof(bool) * (size_t)(argc + 1));
    for (i = 0; i < argc; i++) r->items[i] = m != NULL && i < m->count && m->items[i];
    return r;
}
/* named arguments: a parameter of this name is `ref`, not one of this place (kind: "m" a method, "c" a constructor) */
static FcBoolMask* fcRpNamed(FcComp* cm, FcBoolMask* m, const char* kind, const char* name, int argc, FcList* argNames) {
    FcBoolMask* r;
    int i;
    if (m == NULL || argNames == NULL) return m;
    r = fcRpCopy(cm, m, argc);
    for (i = 0; i < argc && i < argNames->count; i++)
        if (argNames->items[i]) r->items[i] = fcDictHas(cm->sh->refParams->namedRefs, fcFmt(CC_, "%s\x01%s\x01%d\x01%s", kind, name, argc, (const char*)argNames->items[i]));
    return r;
}
static FcBoolMask* fcRpForCall(FcComp* cm, const char* name, FcCallExpr* call) {
    return fcRpNamed(cm, fcRpForMethod(cm, name, call->args->count), "m", name, call->args->count, call->argNames);
}
static FcBoolMask* LambdaRefs(FcComp* cm, FcCallExpr* call, const char* method) {
    int argc = call->args->count, i;
    FcBoolMask* m = method ? fcRpForCall(cm, method, call) : NULL;
    void* known;
    unsigned refs = 0;
    bool typed = false, unknown = cm->sh->rr->refUnknownCalls && fcDictHas(cm->sh->rr->refUnknownCalls, call);
    FcBoolMask* r;
    if (argc == 0 || argc > 32) return m;
    if (cm->sh->rr->lambdaCallRefs && fcDictTry(cm->sh->rr->lambdaCallRefs, call, &known)) { refs = (unsigned)(FC_VALI(known) - 1); typed = true; }
    else if (argc <= 16 && call->argNames == NULL && (method == NULL || fcDictHas(cm->sh->refParams->lambdaFieldNames, method))) refs = CC_->lambdaRefs[argc];
    if (refs == 0 && (m == NULL || !unknown)) return m;
    r = fcRpCopy(cm, m, argc);
    r->unknown = unknown && !typed;
    for (i = 0; i < argc; i++) if (((refs >> i) & 1u) != 0) r->items[i] = true;
    return r;
}
/* An address for a call whose overloads differ in `ref` parameters: it carries the type its variable is declared with (OverloadHint "\x03<descriptor>"), the
 * run time takes only an overload with exactly that type (SPEC 5.4.3). Without one - an `any` variable, a type parameter, a lambda - the value decides. */
static void EmitRefType(FcComp* cm, FcExpr* arg) {
    FcTypeRef* type = cm->sh->rr->refArgTypes ? (FcTypeRef*)fcDictGet(cm->sh->rr->refArgTypes, arg) : NULL;
    FcLambdaParam p;
    const char* kind;
    const char* sig;
    fcChunkUseFeature(CH_, FC_LEVEL_RefOverloads);
    if (type == NULL) return;
    memset(&p, 0, sizeof p);
    p.type = type;
    p.arrayRanks = fcListNew(CC_);
    kind = OverloadTypeOf(cm, &p, cm->enclosingClass);
    if (!*kind || kind[0] == 'g') return;
    sig = streq0(kind, "k:int") || streq0(kind, "k:float") ? RefWidthSig(cm, type) : fcSigKeyOnly(CC_, OverloadSigOf(cm, &p, cm->enclosingClass));   /* (a number: its width - its unit the value has) */
    E_op(cm, OP_OverloadHint);
    E_u16(cm, E_str(cm, fcFmt(CC_, "\x03%s", fcOverloadJoined(CC_, kind, sig))));
}
static uint64_t CompileArgs(FcComp* cm, FcList* args, bool scopeCreating, FcBoolMask* refs) {
    uint64_t mask = 0;
    int i;
    for (i = 0; i < args->count; i++) {
        FcExpr* arg = (FcExpr*)args->items[i];
        if (refs && i < refs->count && refs->items[i] && IsAddressable(cm, arg)) {
            if (i >= 16) fcCompNotSupported(cm, "A 'ref' argument is only possible for the first 16 arguments of a call.");
            CompileRefArgument(cm, arg, i);
            if (refs->overloaded || refs->unknown) EmitRefType(cm, arg);
            mask |= (uint64_t)3 << (4 * i);
        } else if (arg->kind == EK_UnaryExpr && ((FcUnaryExpr*)arg)->op == UOP_TryTake) {
            CompileExpr(cm, ((FcUnaryExpr*)arg)->operand);
            if (scopeCreating && i < 16) mask |= (uint64_t)8 << (4 * i);
            else { E_op(cm, OP_TryTakeToScope); E_u16(cm, 0); }
        } else if (arg->kind == EK_UnaryExpr && ((FcUnaryExpr*)arg)->op == UOP_Take) {
            CompileExpr(cm, ((FcUnaryExpr*)arg)->operand);
            if (scopeCreating && i < 16) { E_op(cm, OP_TakeCheck); mask |= (uint64_t)5 << (4 * i); }
            else EmitTakeToScope(cm, 0, false);
        } else if (scopeCreating && arg->kind == EK_UnaryExpr && (((FcUnaryExpr*)arg)->op == UOP_FlatCopy || ((FcUnaryExpr*)arg)->op == UOP_DeepCopy) && !((FcUnaryExpr*)arg)->typedCopy) {
            if (i >= 16) fcCompNotSupported(cm, "`flat`/`copy` as an argument is only possible for the first 16 arguments of a call.");
            mask |= (uint64_t)(((FcUnaryExpr*)arg)->op == UOP_DeepCopy ? 2 : 1) << (4 * i);
            CompileExpr(cm, ((FcUnaryExpr*)arg)->operand);
        } else {
            CompileExpr(cm, arg);
            EmitLambdaStoreCheck(cm, arg);   /* (an argument of a parameter typed by a type parameter bound to a lambda type - DECISIONS Nachtrag 21.12.2026 (6)) */

            if (scopeCreating && i < 16) {
                if (IsSetterClaim(cm, arg)) mask |= (uint64_t)6 << (4 * i);
                else if (arg->kind == EK_NewExpr) mask |= (uint64_t)7 << (4 * i);
                else if (MayBeUnclaimed(cm, arg)) mask |= (uint64_t)4 << (4 * i);
            }
        }
    }
    return mask;
}

static bool IsAddressable(FcComp* cm, FcExpr* arg) {
    FcResolvedRef* r = (FcResolvedRef*)fcDictGet(cm->sh->refs, arg);
    if (arg->kind == EK_IdentifierExpr) return r && (r->kind == RR_Local || r->kind == RR_Global || r->kind == RR_ImplicitThisMember);
    if (arg->kind == EK_MemberExpr) return !(r && (r->kind == RR_StaticMember || r->kind == RR_EnumMember));
    return arg->kind == EK_IndexExpr;
}

static void EmitAddressOfLocal(FcComp* cm, const FcResolvedRef* local);
static void CompileRefArgument(FcComp* cm, FcExpr* arg, int index) {
    FcResolvedRef* r = (FcResolvedRef*)fcDictGet(cm->sh->refs, arg);
    switch (arg->kind) {
        case EK_IdentifierExpr:
            if (r && r->kind == RR_Local) { EmitAddressOfLocal(cm, r); return; }
            if (r && r->kind == RR_Global) { E_op(cm, OP_AddressOfGlobal); E_u16(cm, r->slot); return; }
            if (r && r->kind == RR_ImplicitThisMember) { E_op(cm, OP_LoadThis); E_op(cm, OP_AddressOfField); E_u16(cm, E_str(cm, ((FcIdentifierExpr*)arg)->name)); return; }
            fcCompNotSupported(cm, "Argument %d is passed to a 'ref' parameter, so it has to be a variable, a field or an array element ('%s' is none of these).", index + 1,
                ((FcIdentifierExpr*)arg)->name);
        case EK_MemberExpr:
            if (!(r && (r->kind == RR_StaticMember || r->kind == RR_EnumMember))) {
                CompileExpr(cm, ((FcMemberExpr*)arg)->target);
                E_op(cm, OP_AddressOfField);
                E_u16(cm, E_str(cm, ((FcMemberExpr*)arg)->name));
                return;
            }
            break;
        case EK_IndexExpr:
            CompileExpr(cm, ((FcIndexExpr*)arg)->target);
            CompileExpr(cm, ((FcIndexExpr*)arg)->index);
            E_op(cm, OP_AddressOfIndex);
            return;
        default: break;
    }
    fcCompNotSupported(cm, "Argument %d is passed to a 'ref' parameter, so it has to be a variable, a field or an array element - an expression has no address.", index + 1);
}

static void EmitTakeToScope(FcComp* cm, int depth, bool tryTake) {
    E_op(cm, tryTake ? OP_TryTakeToScope : OP_TakeToScope);
    E_u16(cm, depth);
}

/* A bare method name used as a value: a method reference (SPEC 4.2.2) - a new lambda, not the value of a variable */
static bool IsMethodRefName(FcComp* cm, FcExpr* e) { return e->kind == EK_IdentifierExpr && cm->sh->rr->methodRefs && fcDictHas(cm->sh->rr->methodRefs, e); }
static bool MayBeUnclaimed(FcComp* cm, FcExpr* e) {
    if (IsMethodRefName(cm, e)) return true;
    switch (e->kind) {
        case EK_LiteralExpr: case EK_IdentifierExpr: case EK_ThisExpr: case EK_BaseExpr: case EK_SelfClassExpr: case EK_AssignExpr: case EK_IncDecExpr:
        case EK_InterpolatedStringExpr: case EK_IsOfExpr: case EK_IsInExpr: case EK_IsFromExpr: case EK_TryProcessExpr:
            return false;
        case EK_UnaryExpr: {
            FcUnaryExpr* u = (FcUnaryExpr*)e;
            if (u->op == UOP_Take || u->op == UOP_TryTake || u->op == UOP_TryDelete) return false;
            if (u->op == UOP_Trust) return MayBeUnclaimed(cm, u->operand);
            return true;
        }
        case EK_CatchExpr: return MayBeUnclaimed(cm, ((FcCatchExpr*)e)->operand);
        case EK_ConditionalExpr: return MayBeUnclaimed(cm, ((FcConditionalExpr*)e)->then) || MayBeUnclaimed(cm, ((FcConditionalExpr*)e)->otherwise);
        default: return true;
    }
}

static bool MayLeaveTemps(FcComp* cm, FcExpr* e) {
    if (!e) return false;
    if (IsMethodRefName(cm, e)) return true;
    switch (e->kind) {
        case EK_LiteralExpr: case EK_IdentifierExpr: case EK_ThisExpr: case EK_BaseExpr: case EK_SelfClassExpr: return false;
        case EK_AssignExpr: {
            FcAssignExpr* a = (FcAssignExpr*)e;
            return (a->target->kind != EK_IdentifierExpr && MayLeaveTemps(cm, a->target)) || MayLeaveTemps(cm, a->value);
        }
        case EK_IncDecExpr: return ((FcIncDecExpr*)e)->target->kind != EK_IdentifierExpr;
        case EK_UnaryExpr: {
            FcUnaryExpr* u = (FcUnaryExpr*)e;
            if (u->op == UOP_Take || u->op == UOP_TryTake || u->op == UOP_TryDelete || u->op == UOP_Trust) return MayLeaveTemps(cm, u->operand);
            return true;
        }
        default: return true;
    }
}

static void EmitReleaseTemps(FcComp* cm, FcExpr* e) { if (MayLeaveTemps(cm, e)) E_op(cm, OP_ReleaseTemps); }

static void EmitClaimToScope(FcComp* cm, int depth, bool unclaimed, bool hoist) {
    int flags = (unclaimed ? 1 : 0) | (hoist ? 2 : 0);
    if (flags == 0) return;
    E_op(cm, OP_ClaimToScope);
    E_u16(cm, depth);
    E_u8(cm, flags);
}

static void EmitSetFieldClaim(FcComp* cm, const char* name, bool setterValue) {
    E_op(cm, OP_SetFieldClaim);
    E_u16(cm, E_str(cm, name));
    E_u8(cm, setterValue ? 2 : 0);
}

static void EmitCopyArgsPrefix(FcComp* cm, uint64_t mask) {
    int part;
    if (mask == 0) return;
    E_op(cm, OP_CopyArgs);
    for (part = 0; part < 4; part++) E_u16(cm, (int)((mask >> (16 * part)) & 0xFFFF));
}

static void EmitArgNames(FcComp* cm, FcList* names) {
    FcBuf b = {0};
    int i, n = 0;
    if (names == NULL) return;
    fcBufStr(&b, "");
    for (i = 0; i < names->count; i++) if (names->items[i]) { if (n++) fcBufChar(&b, '|'); fcBufStr(&b, (const char*)names->items[i]); }
    if (n == 0) { fcBufFree(&b); return; }
    E_op(cm, OP_ArgNames);
    E_u16(cm, E_str(cm, fcBufDone(CC_, &b)));
}

static void RejectArgNames(FcComp* cm, FcCallExpr* call, const char* what) {
    if (call->argNames != NULL) fcCompError(cm, call->h.line, fcFmt(CC_, "Named arguments are not possible for %s.", what));
}

static void CompileCall(FcComp* cm, FcCallExpr* call) {
    int i;
    if (call->callee->kind == EK_IdentifierExpr) {
        FcIdentifierExpr* calleeId = (FcIdentifierExpr*)call->callee;
        FcResolvedRef* resolved = (FcResolvedRef*)fcDictGet(cm->sh->refs, calleeId);
        if (resolved) {
            if (resolved->kind == RR_Native) {
                void* idx;
                RejectArgNames(cm, call, "a native function");
                for (i = 0; i < call->args->count; i++) CompileExpr(cm, (FcExpr*)call->args->items[i]);
                if (!fcDictTry(cm->sh->natives->index, resolved->name, &idx)) fcCompNotSupported(cm, "No native function named '%s' is registered.", resolved->name);
                {   /* (a native or a method id of a runtime call newer than level 1: its feature level, native/tables/features.def) */
                    FcExpr* first = call->args->count > 0 ? (FcExpr*)call->args->items[0] : NULL;
                    int64_t id = first && first->kind == EK_LiteralExpr && ((FcLiteralExpr*)first)->value.kind == VK_Int ? ((FcLiteralExpr*)first)->value.i : -1;
                    fcChunkUseFeature(CH_, fcNativeLevel(resolved->name, id));
                }
                E_op(cm, OP_CallNative);
                E_u16(cm, FC_VALI(idx) - 1);
                E_u8(cm, call->args->count);
                return;
            }
            if (resolved->kind == RR_Extern) {
                RejectArgNames(cm, call, "an extern function");
                for (i = 0; i < call->args->count; i++) CompileExpr(cm, (FcExpr*)call->args->items[i]);
                E_op(cm, OP_CallExtern);
                E_u16(cm, E_str(cm, resolved->name));
                E_u8(cm, call->args->count);
                return;
            }
            if (resolved->kind == RR_StaticMember && fcRpIsStaticLambdaField(cm, resolved->className, calleeId->name)) {
                /* (`Loader(a, b)` in the class of a static field `Loader` that holds a lambda: the lambda in it is called, SPEC 4.2) */
                CompileExpr(cm, (FcExpr*)calleeId);
                EmitCopyArgsPrefix(cm, CompileArgs(cm, call->args, true, LambdaRefs(cm, call, NULL)));
                RejectArgNames(cm, call, "a lambda");
                E_op(cm, OP_Call);
                E_u8(cm, call->args->count);
                return;
            }
            if (resolved->kind == RR_StaticMember) {
                uint64_t callCopyMask = CompileArgs(cm, call->args, true, fcRpForCall(cm, calleeId->name, call));
                EmitCallTypeArgs(cm, call);
                EmitCopyArgsPrefix(cm, callCopyMask);
                EmitArgNames(cm, call->argNames);
                E_op(cm, OP_CallStaticMethod);
                E_u16(cm, E_str(cm, resolved->className));
                E_u16(cm, E_str(cm, calleeId->name));
                E_u8(cm, call->args->count);
                return;
            }
            if (resolved->kind == RR_ImplicitThisMember && CallsLambdaMember(cm, call, calleeId->name)) {
                CompileExpr(cm, (FcExpr*)calleeId);
                EmitCopyArgsPrefix(cm, CompileArgs(cm, call->args, true, LambdaRefs(cm, call, NULL)));
                RejectArgNames(cm, call, "a lambda");
                E_op(cm, OP_Call);
                E_u8(cm, call->args->count);
                return;
            }
            if (resolved->kind == RR_ImplicitThisMember) {
                uint64_t callCopyMask;
                E_op(cm, OP_LoadThis);
                callCopyMask = CompileArgs(cm, call->args, true, LambdaRefs(cm, call, calleeId->name));
                EmitCallTypeArgs(cm, call);
                if (call->awaited) E_op(cm, OP_AwaitReply);
                EmitCopyArgsPrefix(cm, callCopyMask);
                EmitArgNames(cm, call->argNames);
                E_op(cm, OP_CallMethod);
                E_u16(cm, E_str(cm, calleeId->name));
                E_u8(cm, call->args->count);
                return;
            }
        }
    }
    if (call->callee->kind == EK_MemberExpr) {
        FcMemberExpr* me = (FcMemberExpr*)call->callee;
        FcResolvedRef* calleeMemberRef;
        uint64_t callCopyMask;
        calleeMemberRef = (FcResolvedRef*)fcDictGet(cm->sh->refs, me);
        if (streq0(me->name, "resume") && call->args->count == 0 && me->target->kind != EK_BaseExpr && (calleeMemberRef == NULL || calleeMemberRef->kind != RR_StaticMember)
            && !NeverResumes(cm, me->target)) {
            int own = -1, done;
            CompileExpr(cm, me->target);
            if (DeclaresResume(cm)) {   /* (a class of the program has a method of this name: the value decides) */
                E_op(cm, OP_Dup);
                E_op(cm, OP_IsOfType);
                E_u16(cm, E_str(cm, "Exception"));
                E_op(cm, OP_JumpIfFalse);
                own = E_here(cm);
                E_u16(cm, 0);
            }
            E_op(cm, OP_Resume);
            fcChunkUseFeature(CH_, FC_LEVEL_Resumes);
            if (own < 0) return;
            E_op(cm, OP_Jump);
            done = E_here(cm);
            E_u16(cm, 0);
            E_patch(cm, own, E_here(cm));
            E_op(cm, OP_CallMethod);
            E_u16(cm, E_str(cm, me->name));
            E_u8(cm, 0);
            E_patch(cm, done, E_here(cm));
            return;
        }
        if (calleeMemberRef && calleeMemberRef->kind == RR_StaticMember && fcRpIsStaticLambdaField(cm, calleeMemberRef->className, me->name)) {
            /* `I18n.Loader(a, b)`: a static field (or property) that holds a lambda - the lambda in it is called, as for `obj.cb(x)` (SPEC 4.2) */
            CompileExpr(cm, (FcExpr*)me);
            EmitCopyArgsPrefix(cm, CompileArgs(cm, call->args, true, LambdaRefs(cm, call, NULL)));
            RejectArgNames(cm, call, "a lambda");
            E_op(cm, OP_Call);
            E_u8(cm, call->args->count);
            return;
        }
        if (calleeMemberRef && calleeMemberRef->kind == RR_StaticMember) {
            uint64_t memberCopyMask = CompileArgs(cm, call->args, true, fcRpForCall(cm, me->name, call));
            EmitCallTypeArgs(cm, call);
            EmitCopyArgsPrefix(cm, memberCopyMask);
            EmitArgNames(cm, call->argNames);
            E_op(cm, OP_CallStaticMethod);
            E_u16(cm, E_str(cm, calleeMemberRef->className));
            E_u16(cm, E_str(cm, me->name));
            E_u8(cm, call->args->count);
            return;
        }
        if (me->target->kind == EK_BaseExpr) {
            uint64_t staticCopyMask;
            if (cm->enclosingClass == NULL || cm->enclosingClass->base == NULL)
                fcCompNotSupported(cm, "'base.Method(...)' outside of a class with a base class - the resolver should have caught this.");
            staticCopyMask = CompileArgs(cm, call->args, true, fcRpForCall(cm, me->name, call));
            EmitCallTypeArgs(cm, call);
            EmitCopyArgsPrefix(cm, staticCopyMask);
            EmitArgNames(cm, call->argNames);
            E_op(cm, OP_CallBaseMethod);
            E_u16(cm, E_str(cm, cm->enclosingClass->base->name));
            E_u16(cm, E_str(cm, me->name));
            E_u8(cm, call->args->count);
            return;
        }
        if (CallsLambdaMember(cm, call, me->name)) {
            CompileExpr(cm, (FcExpr*)me);
            EmitCopyArgsPrefix(cm, CompileArgs(cm, call->args, true, LambdaRefs(cm, call, NULL)));
            RejectArgNames(cm, call, "a lambda");
            E_op(cm, OP_Call);
            E_u8(cm, call->args->count);
            return;
        }
        CompileExpr(cm, me->target);
        {   /* (a method of `class extends T[]` on an array of a known element type: the receiver is typed like a parameter `T this[]`) */
            FcTypeRef* elem = cm->sh->rr->arrayReceivers ? (FcTypeRef*)fcDictGet(cm->sh->rr->arrayReceivers, call) : NULL;
            if (elem != NULL) {
                int rank = elem->arrayRank;
                elem = fcTrCopy(CC_, elem);
                elem->arrayRank = 0;
                if (elem->unit != NULL && streq0(elem->unit, "=")) {   /* ("$=int=1/ *", "[$=int=1/ * / *" (without spaces): `T` by the unit the values have, docs/spec/BYTECODE.md) */
                    FcBuf b = {0};
                    int k;
                    for (k = 1; k < rank; k++) fcBufChar(&b, '[');
                    fcBufFmt(&b, "$=%s", elem->baseName);
                    if (elem->bitWidth != FC_NULL_INT && (elem->bitWidth != 64 || (CC_->wideElems && streq0(elem->baseName, "int")))) fcBufFmt(&b, "[%d]", elem->bitWidth);
                    fcBufStr(&b, "=1");
                    for (k = 0; k < rank; k++) fcBufStr(&b, "/*");
                    E_op(cm, OP_TypeArrayOfParam);
                    E_u16(cm, E_str(cm, fcBufDone(CC_, &b)));
                    fcChunkUseFeature(CH_, elem->bitWidth == 64 && CC_->wideElems ? FC_LEVEL_WideElements : FC_LEVEL_ValueUnits);
                } else
                EmitVariableTypingMode(cm, fcTrArrayWidthCode(CC_, elem, rank), fcArrayUnitDemandOf(CC_, elem), elem, rank, TA_Keep);   /* (the receiver is the array itself, never a copy) */
            }
        }
        callCopyMask = CompileArgs(cm, call->args, true, LambdaRefs(cm, call, me->name));
        EmitCallTypeArgs(cm, call);
        if (call->awaited) E_op(cm, OP_AwaitReply);
        EmitCopyArgsPrefix(cm, callCopyMask);
        EmitArgNames(cm, call->argNames);
        NoteReceiverTypeArgs(cm, (FcExpr*)call);
        E_op(cm, OP_CallMethod);
        E_u16(cm, E_str(cm, me->name));
        E_u8(cm, call->args->count);
        return;
    }
    CompileExpr(cm, call->callee);
    EmitCopyArgsPrefix(cm, CompileArgs(cm, call->args, true, LambdaRefs(cm, call, NULL)));
    RejectArgNames(cm, call, "a lambda");
    E_op(cm, OP_Call);
    E_u8(cm, call->args->count);
}

/* ---- the anchor rule: CoercionInfo / AnalyzeCoercion ---- */
typedef struct FcCpCoercion { FcExpr* inner; bool wantsUnit; const char* explicitUnit; bool wantsType; int explicitType; bool relabelAuto; } FcCpCoercion;   /* explicitType: -1 none */
static bool CI_UnitIsAuto(const FcCpCoercion* i) { return i->wantsUnit && i->explicitUnit == NULL; }
static bool CI_TypeIsAuto(const FcCpCoercion* i) { return i->wantsType && i->explicitType < 0; }
static bool CI_RequestsAnyAuto(const FcCpCoercion* i) { return CI_UnitIsAuto(i) || CI_TypeIsAuto(i); }

static FcCpCoercion CompilerAnalyzeCoercion(FcExpr* expr) {
    FcCpCoercion r;
    FcExpr* current = expr;
    memset(&r, 0, sizeof r);
    r.explicitType = -1;
    for (;;) {
        if (current->kind == EK_UnitCoerceExpr && (!((FcUnitCoerceExpr*)current)->relabel || ((FcUnitCoerceExpr*)current)->targetUnitName == NULL)) {
            FcUnitCoerceExpr* uc = (FcUnitCoerceExpr*)current;
            r.wantsUnit = true;
            r.explicitUnit = uc->targetUnitName;
            if (uc->relabel) r.relabelAuto = true;
            current = uc->operand;
        } else if (current->kind == EK_TypeCoerceExpr && ((FcTypeCoerceExpr*)current)->targetClass == NULL && ((FcTypeCoerceExpr*)current)->width == 0
            && ((FcTypeCoerceExpr*)current)->targetTypeKeyword != TT_KwWord && !((FcTypeCoerceExpr*)current)->cut) {
            FcTypeCoerceExpr* tc = (FcTypeCoerceExpr*)current;
            r.wantsType = true;
            r.explicitType = tc->targetTypeKeyword;
            current = tc->operand;
        } else break;
    }
    r.inner = current;
    return r;
}

static int TokenTypeToTag(FcComp* cm, int t) {
    if (t == TT_KwBool) return TAG_Bool;
    if (t == TT_KwInt) return TAG_Int;
    if (t == TT_KwFloat) return TAG_Float;
    if (t == TT_KwChar) return TAG_Char;
    if (t == TT_KwString) return TAG_String;
    fcCompNotSupported(cm, "Coercion target %s is not supported.", fcTokenTypeName((FcTokenType)t));
}

static void EmitCoerceUnitStatic(FcComp* cm, const FcU* unit) { E_op(cm, OP_CoerceUnit); E_u16(cm, fcChunkAddUnit(CC_, CH_, unit)); }
static void EmitCoerceTypeStatic(FcComp* cm, int tag) {
    if (tag & 0x40) fcChunkUseFeature(CH_, FC_LEVEL_CheckedWidths);   /* (checked: an older VM does not know the bit) */
    E_op(cm, OP_CoerceType);
    E_u8(cm, tag);
}
/* the tag of `x!int`, `x!char`: 0x40 - checked, a value that does not fit is the ArgumentException (TYPING 4.2.1; `$` emits the plain tag, which cuts) */
static int CheckedTag(int tag) { return tag == TAG_Int || tag == TAG_Char ? tag | 0x40 : tag; }
static void EmitUnitStatic(FcComp* cm, const FcU* unit, bool relabel) {
    if (!relabel) { EmitCoerceUnitStatic(cm, unit); return; }
    E_op(cm, OP_RelabelUnit);
    E_u16(cm, fcChunkAddUnit(CC_, CH_, unit));
}

static bool EmitFixedCoercion(FcComp* cm, FcExpr* outer, const FcCpCoercion* info) {
    FcFixedCoercion* plan;
    if (cm->sh->rr->fixedCoercions == NULL || !(plan = (FcFixedCoercion*)fcDictGet(cm->sh->rr->fixedCoercions, outer))) return false;
    if (CI_UnitIsAuto(info) && plan->unitv == NULL) return false;
    if (CI_TypeIsAuto(info)) {
        if (plan->toWord) { E_op(cm, OP_ConvertWidth); E_u8(cm, 0); E_widthFlags(cm, 8 | 16); }
        else if (plan->type >= 0) EmitCoerceTypeStatic(cm, CheckedTag(plan->type));
    }
    if (CI_UnitIsAuto(info)) EmitUnitStatic(cm, plan->unitv, info->relabelAuto);
    return true;
}

static void CompileStandaloneCoercion(FcComp* cm, FcExpr* expr) {
    FcCpCoercion info = CompilerAnalyzeCoercion(expr);
    CompileExpr(cm, info.inner);
    cm->castFrom = CH_->len;
    if (info.explicitType >= 0) EmitCoerceTypeStatic(cm, CheckedTag(TokenTypeToTag(cm, info.explicitType)));
    if (info.explicitUnit != NULL) EmitCoerceUnitStatic(cm, fcUParse(CC_, info.explicitUnit));
    if (CI_RequestsAnyAuto(&info) && EmitFixedCoercion(cm, expr, &info)) return;
    if (info.explicitUnit == NULL && CI_UnitIsAuto(&info)) EmitUnitStatic(cm, FC_UNITLESS, info.relabelAuto);
}

static void EmitLoadVariable(FcComp* cm, const FcResolvedRef* local) {
    E_op(cm, OP_LoadLocal);
    E_u16(cm, local->depth);
    E_u16(cm, local->slot);
    if (local->byRef) E_op(cm, OP_PtrRead);
}
static void EmitStoreVariable(FcComp* cm, const FcResolvedRef* local) {
    if (!local->byRef) {
        E_op(cm, OP_StoreLocal);
        E_u16(cm, local->depth);
        E_u16(cm, local->slot);
        return;
    }
    E_op(cm, OP_LoadLocal);
    E_u16(cm, local->depth);
    E_u16(cm, local->slot);
    E_op(cm, OP_Swap);
    E_op(cm, OP_PtrWrite);
}
static void EmitAddressOfLocal(FcComp* cm, const FcResolvedRef* local) {
    E_op(cm, local->byRef ? OP_LoadLocal : OP_AddressOfLocal);
    E_u16(cm, local->depth);
    E_u16(cm, local->slot);
}

static void CompileIdentifierLoad(FcComp* cm, FcIdentifierExpr* id) {
    FcResolvedRef* r = (FcResolvedRef*)fcDictGet(cm->sh->refs, id);
    if (!r) fcThrow(CC_, FC_ERR_INTERNAL, id->h.line, 0, NULL, fcFmt(CC_, "The variable '%s' has no place in the program (an error of the compiler).", id->name));
    switch (r->kind) {
        case RR_Local: EmitLoadVariable(cm, r); break;
        case RR_Global: E_op(cm, OP_LoadGlobal); E_u16(cm, r->slot); break;
        case RR_Native:
            fcCompNotSupported(cm, "'%s' is a native function and can only be called directly (%s(...)), not used as a value.", r->name, r->name);
        case RR_Extern:
            fcCompNotSupported(cm, "'%s' is a function declared extern and can only be called directly, not used as a value.", r->name);
        case RR_StaticMember:
            E_op(cm, OP_GetStaticField);
            E_u16(cm, E_str(cm, r->className));
            E_u16(cm, E_str(cm, id->name));
            break;
        case RR_ImplicitThisMember:
            E_op(cm, OP_LoadThis);
            E_op(cm, OP_GetField);
            E_u16(cm, E_str(cm, id->name));
            break;
        default: break;
    }
}

/* a store into a lambda declaration of a value the type checker did not prove to fit it: checked as a declaration is (lambdaStores - DECISIONS Nachtrag 21.12.2026 (5)) */
static void EmitLambdaStoreCheck(FcComp* cm, FcExpr* value) {
    void* type;
    const char* text;
    int fits = FitsFrom(cm);
    if (!cm->sh->rr->lambdaStores || !fcDictTry(cm->sh->rr->lambdaStores, value, &type)) return;
    /* (an element of an array: the array checks the number of parameters with its own message - only the types here) */
    if (cm->sh->rr->lambdaElementStores && fcDictHas(cm->sh->rr->lambdaElementStores, value)) {
        if ((text = LambdaTypesText(cm, (const FcTypeRef*)type)) != NULL) { E_op(cm, OP_CheckLambdaTypes); E_u16(cm, E_str(cm, text)); }
    }
    else EmitCheckLambdaSignatureIfNeeded(cm, (const FcTypeRef*)type);
    FitsEnd(cm, fits, (const FcTypeRef*)type);
}
static void CompileWith(FcComp* cm, FcWithExpr* with) {
    FcCtx* c = CC_;
    int i;
    FcUnaryExpr* copy = FC_NEW(c, FcUnaryExpr, .h = { EK_UnaryExpr, with->h.line }, .op = with->copy == UOP__NONE ? UOP_DeepCopy : with->copy, .operand = with->source);
    CompileExpr(cm, (FcExpr*)copy);
    if (with->copy == UOP__NONE) { E_op(cm, OP_RecordCheck); E_u8(cm, 1); }
    for (i = 0; i < with->sets->count; i++) {
        FcWithSet* set = (FcWithSet*)with->sets->items[i];
        bool claim = false;
        StoreCtx store = StoreBegin(cm, set->value);
        E_op(cm, OP_Dup);
        if (set->value->kind == EK_UnaryExpr && (((FcUnaryExpr*)set->value)->op == UOP_Take || ((FcUnaryExpr*)set->value)->op == UOP_TryTake)) {
            FcUnaryExpr* takeValue = (FcUnaryExpr*)set->value;
            CompileExpr(cm, takeValue->operand);
            E_op(cm, takeValue->op == UOP_TryTake ? OP_TryTakeToObject : OP_TakeToObject);
        } else {
            CompileExpr(cm, set->value);
            EmitLambdaStoreCheck(cm, set->value);
            claim = MayBeUnclaimed(cm, set->value);
        }
        EmitFieldWidth(cm, set->name, set->value, fcRpFieldUnit(cm, set->name));
        E_op(cm, OP_InitNext);
        if (claim) EmitSetFieldClaim(cm, set->name, false);
        else { E_op(cm, OP_SetField); E_u16(cm, E_str(cm, set->name)); }
        StoreDone(cm, store, 1, NULL);
        E_op(cm, OP_Pop);
    }
    E_op(cm, OP_RecordCheck);
    E_u8(cm, 0);
}

static void CompileMemberStore(FcComp* cm, FcAssignExpr* a, const char* name);
static void CompileTakeAssign(FcComp* cm, FcIdentifierExpr* id, FcUnaryExpr* take);
static void EmitSetFieldAccessor(FcComp* cm, const char* name);

static void CompileAssignCore(FcComp* cm, FcAssignExpr* a);
/* the value an assignment stores, before its cast (`x! = y`, `x$ += y`) */
static const FcExpr* StoredValue(const FcAssignExpr* a) { return a->cast && a->value->kind == EK_TypeCoerceExpr ? ((const FcTypeCoerceExpr*)a->value)->operand : a->value; }
static void CompileAssign(FcComp* cm, FcAssignExpr* a) {
    uint8_t outer = cm->cutStores;
    bool takes = a->value->kind == EK_UnaryExpr && (((FcUnaryExpr*)a->value)->op == UOP_Take || ((FcUnaryExpr*)a->value)->op == UOP_TryTake);
    StoreCtx store = StoreBegin(cm, StoredValue(a));
    int holders = 0;
    const FcResolvedRef* ref = (const FcResolvedRef*)fcDictGet(cm->sh->refs, a->target);
    if (a->target->kind == EK_IndexExpr) holders = 2;
    else if (a->target->kind == EK_IdentifierExpr) holders = ref != NULL && ref->kind == RR_ImplicitThisMember && !takes && (MayBeUnclaimed(cm, a->value) || IsSetterClaim(cm, a)) ? 1 : 0;
    else if (a->target->kind != EK_MemberExpr || ref == NULL || ref->kind != RR_StaticMember) holders = 1;
    cm->storeCompound = fcCompoundOf(a) != NULL;
    FcBinaryExpr* sum = a->cast ? NULL : fcCompoundOf(a);   /* (`x$ += y`, `x! += y`: the cast has seen to the width) */
    cm->cutStores = sum == NULL ? CS_Check : sum->checked || sum->op == BOP_Mod ? CS_Sum : CS_Cut;
    CompileAssignCore(cm, a);
    cm->cutStores = outer;
    StoreDone(cm, store, holders, (const FcExpr*)a);
}
static void CompileAssignCore(FcComp* cm, FcAssignExpr* a) {
    int fits;
    FcResolvedRef* r;
    FcIdentifierExpr* id;
    if (a->target->kind == EK_MemberExpr) {
        FcMemberExpr* me = (FcMemberExpr*)a->target;
        FcResolvedRef* staticTargetRef = (FcResolvedRef*)fcDictGet(cm->sh->refs, me);
        if (staticTargetRef && staticTargetRef->kind == RR_StaticMember) {
            /* (`C.f = take x`: x goes to the program, as the field - not to the scope of the running call, CompileAssign) */
            if (a->value->kind == EK_UnaryExpr && (((FcUnaryExpr*)a->value)->op == UOP_Take || ((FcUnaryExpr*)a->value)->op == UOP_TryTake)) {
                CompileExpr(cm, ((FcUnaryExpr*)a->value)->operand);
                EmitTakeToScope(cm, 0xFFFF, ((FcUnaryExpr*)a->value)->op == UOP_TryTake);
            } else {
                CompileExpr(cm, a->value);
                EmitLambdaStoreCheck(cm, a->value);
                EmitClaimToScope(cm, 0xFFFF, MayBeUnclaimed(cm, a->value), false);
            }
            EmitWidthIfNeeded(cm, FieldStoreWidth(cm, me->name), fcRpFieldUnit(cm, me->name));
            E_op(cm, OP_SetStaticField);
            E_u16(cm, E_str(cm, staticTargetRef->className));
            E_u16(cm, E_str(cm, me->name));
            return;
        }
        CompileExpr(cm, me->target);
        CompileMemberStore(cm, a, me->name);
        return;
    }
    if (a->target->kind == EK_UnaryExpr && ((FcUnaryExpr*)a->target)->op == UOP_Dereference) {
        CompileExpr(cm, ((FcUnaryExpr*)a->target)->operand);
        CompileExpr(cm, a->value);
        EmitLambdaStoreCheck(cm, a->value);
        E_op(cm, OP_PtrWrite);
        return;
    }
    if (a->target->kind == EK_IndexExpr) {
        FcIndexExpr* ix = (FcIndexExpr*)a->target;
        CompileExpr(cm, ix->target);
        CompileExpr(cm, ix->index);
        if (a->value->kind == EK_UnaryExpr && (((FcUnaryExpr*)a->value)->op == UOP_Take || ((FcUnaryExpr*)a->value)->op == UOP_TryTake)) {
            FcUnaryExpr* takeElement = (FcUnaryExpr*)a->value;
            CompileExpr(cm, takeElement->operand);
            E_op(cm, takeElement->op == UOP_TryTake ? OP_TryTakeToArray : OP_TakeToArray);
        } else {
            CompileExpr(cm, a->value);
            EmitLambdaStoreCheck(cm, a->value);
            if (MayBeUnclaimed(cm, a->value)) E_op(cm, OP_ClaimToArray);
        }
        NoteReceiverTypeArgs(cm, (FcExpr*)ix);
        /* (through an array whose type is not known here: a number must fit the element's width - TYPING 8 phase 4; `a[i] += x`: a whole number) */
        if (cm->cutStores != CS_Cut && cm->sh->rr->dynamicElementStores && fcDictHas(cm->sh->rr->dynamicElementStores, a)) {
            if (cm->cutStores == CS_Sum) E_checked(cm, OP_CheckElementWidth); else E_op(cm, OP_CheckElementWidth);
        }
        E_op(cm, OP_ArraySet);
        return;
    }
    if (a->target->kind != EK_IdentifierExpr) fcCompNotSupported(cm, "Invalid assignment target for the bytecode compiler.");
    id = (FcIdentifierExpr*)a->target;
    if (a->value->kind == EK_UnaryExpr && (((FcUnaryExpr*)a->value)->op == UOP_Take || ((FcUnaryExpr*)a->value)->op == UOP_TryTake)) {
        CompileTakeAssign(cm, id, (FcUnaryExpr*)a->value);
        return;
    }
    r = (FcResolvedRef*)fcDictGet(cm->sh->refs, id);
    if (!r) fcThrow(CC_, FC_ERR_INTERNAL, id->h.line, 0, NULL, fcFmt(CC_, "The variable '%s' has no place in the program (an error of the compiler).", id->name));
    if (r->kind == RR_ImplicitThisMember && (MayBeUnclaimed(cm, a->value) || IsSetterClaim(cm, a))) {
        E_op(cm, OP_LoadThis);
        CompileExpr(cm, a->value);
        EmitLambdaStoreCheck(cm, a->value);
        EmitWidthIfNeeded(cm, FieldStoreWidth(cm, id->name), fcRpFieldUnit(cm, id->name));
        EmitSetFieldClaim(cm, id->name, IsSetterClaim(cm, a));
        return;
    }
    CompileExpr(cm, a->value);
    EmitLambdaStoreCheck(cm, a->value);
    fits = FitsFrom(cm);
    switch (r->kind) {
        case RR_Local:
            EmitCheckUnitIfNeeded(cm, r->requiredUnit);
            EmitVariableTyping(cm, r->width, r->requiredUnit, r->arrayElem, r->arrayRank);
            if (r->arrayElem != NULL) FitsEnd(cm, fits, RankedType(cm, r->arrayElem, r->arrayRank));
            if (!r->byRef) EmitClaimToScope(cm, r->depth, MayBeUnclaimed(cm, a->value) || r->arrayRank == 1, r->depth > 0);   /* (rank 1: the copy of a defined array for a plain declaration) */
            EmitStoreVariable(cm, r);
            break;
        case RR_Global:
            EmitCheckUnitIfNeeded(cm, r->requiredUnit);
            EmitVariableTyping(cm, r->width, r->requiredUnit, r->arrayElem, r->arrayRank);
            if (r->arrayElem != NULL) FitsEnd(cm, fits, RankedType(cm, r->arrayElem, r->arrayRank));
            EmitClaimToScope(cm, 0xFFFF, MayBeUnclaimed(cm, a->value) || r->arrayRank == 1, cm->currentScopeDepth > 0 && cm->isTopLevelCode);
            E_op(cm, OP_StoreGlobal);
            E_u16(cm, r->slot);
            break;
        case RR_Native: fcCompNotSupported(cm, "Cannot assign to '%s' - it is a native function.", r->name);
        case RR_Extern: fcCompNotSupported(cm, "Cannot assign to '%s' - it is a function declared extern.", r->name);
        case RR_StaticMember:
            EmitClaimToScope(cm, 0xFFFF, MayBeUnclaimed(cm, a->value), false);   /* (a static field belongs to the program, as `C.f = ...`) */
            EmitWidthIfNeeded(cm, FieldStoreWidth(cm, id->name), fcRpFieldUnit(cm, id->name));
            E_op(cm, OP_SetStaticField);
            E_u16(cm, E_str(cm, r->className));
            E_u16(cm, E_str(cm, id->name));
            break;
        case RR_ImplicitThisMember:
            E_op(cm, OP_LoadThis);
            E_op(cm, OP_Swap);
            EmitWidthIfNeeded(cm, FieldStoreWidth(cm, id->name), fcRpFieldUnit(cm, id->name));
            if (cm->accessor != 0) { EmitSetFieldAccessor(cm, id->name); break; }
            E_op(cm, OP_SetField);
            E_u16(cm, E_str(cm, id->name));
            break;
        default: break;
    }
}

static void CompileMemberStore(FcComp* cm, FcAssignExpr* a, const char* name) {
    if (a->value->kind == EK_UnaryExpr && (((FcUnaryExpr*)a->value)->op == UOP_Take || ((FcUnaryExpr*)a->value)->op == UOP_TryTake)) {
        FcUnaryExpr* takeValue = (FcUnaryExpr*)a->value;
        CompileExpr(cm, takeValue->operand);
        E_op(cm, takeValue->op == UOP_TryTake ? OP_TryTakeToObject : OP_TakeToObject);
    } else {
        bool setterValue;
        CompileExpr(cm, a->value);
        EmitLambdaStoreCheck(cm, a->value);
        setterValue = IsSetterClaim(cm, a);
        if (setterValue || MayBeUnclaimed(cm, a->value)) {
            EmitFieldWidth(cm, name, a->value, fcRpFieldUnit(cm, name));
            EmitSetFieldClaim(cm, name, setterValue);
            return;
        }
        if (cm->accessor != 0) {
            EmitFieldWidth(cm, name, a->value, (FieldStoreWidth(cm, name) & 0x10000) == 0 ? fcRpFieldUnit(cm, name) : NULL);
            EmitSetFieldAccessor(cm, name);
            return;
        }
    }
    EmitFieldWidth(cm, name, a->value, fcRpFieldUnit(cm, name));
    E_op(cm, OP_SetField);
    E_u16(cm, E_str(cm, name));
}

static void fcReplaceGetStatic(FcComp* cm, const char* staticClass, const char* name) {
    E_op(cm, OP_GetStaticField);
    E_u16(cm, E_str(cm, staticClass));
    E_u16(cm, E_str(cm, name));
}
static void fcReplaceGetField(FcComp* cm, const char* name) { E_op(cm, OP_GetField); E_u16(cm, E_str(cm, name)); }

static void CompileReplace(FcComp* cm, FcAssignExpr* a) {
    const char* staticClass = NULL;
    const char* name;
    FcResolvedRef* r;
    StoreCtx store;
    if ((a->target->kind == EK_MemberExpr || a->target->kind == EK_IdentifierExpr) && (r = (FcResolvedRef*)fcDictGet(cm->sh->refs, a->target)) != NULL && r->kind == RR_StaticMember)
        staticClass = r->className;
    if (a->target->kind == EK_MemberExpr) name = ((FcMemberExpr*)a->target)->name;
    else if (a->target->kind == EK_IdentifierExpr) name = ((FcIdentifierExpr*)a->target)->name;
    else fcCompNotSupported(cm, "'replace' assigns a field.");
    if (staticClass != NULL) {
        fcReplaceGetStatic(cm, staticClass, name);
        CompileAssign(cm, a);
        E_op(cm, OP_Pop);
        fcReplaceGetStatic(cm, staticClass, name);
        E_op(cm, OP_ReplaceOld);
        E_u8(cm, 1);
        return;
    }
    if (a->target->kind == EK_MemberExpr) CompileExpr(cm, ((FcMemberExpr*)a->target)->target);
    else E_op(cm, OP_LoadThis);
    E_op(cm, OP_Dup);
    fcReplaceGetField(cm, name);
    E_op(cm, OP_Swap);
    E_op(cm, OP_Dup);
    store = StoreBegin(cm, StoredValue(a));
    CompileMemberStore(cm, a, name);
    StoreDone(cm, store, 1, NULL);
    E_op(cm, OP_Pop);
    E_op(cm, OP_Dup);
    fcReplaceGetField(cm, name);
    E_op(cm, OP_ReplaceOld);
    E_u8(cm, 0);
}

static void EmitSetFieldAccessor(FcComp* cm, const char* name) {
    E_op(cm, OP_SetFieldAccessor);
    E_u16(cm, E_str(cm, name));
    E_u8(cm, cm->accessor == 1 ? 1 : 0);
}

static void CompileTakeAssign(FcComp* cm, FcIdentifierExpr* id, FcUnaryExpr* take) {
    FcResolvedRef* r;
    CompileExpr(cm, take->operand);
    r = (FcResolvedRef*)fcDictGet(cm->sh->refs, id);
    switch (r ? r->kind : RR_Native) {
        case RR_Local:
            EmitCheckUnitIfNeeded(cm, r->requiredUnit);
            EmitVariableTyping(cm, r->width, r->requiredUnit, r->arrayElem, r->arrayRank);
            EmitTakeToScope(cm, r->byRef ? 0 : r->depth, take->op == UOP_TryTake);
            EmitStoreVariable(cm, r);
            break;
        case RR_Global:
            EmitCheckUnitIfNeeded(cm, r->requiredUnit);
            EmitVariableTyping(cm, r->width, r->requiredUnit, r->arrayElem, r->arrayRank);
            EmitTakeToScope(cm, 0xFFFF, take->op == UOP_TryTake);
            E_op(cm, OP_StoreGlobal);
            E_u16(cm, r->slot);
            break;
        case RR_StaticMember:
            EmitTakeToScope(cm, 0xFFFF, take->op == UOP_TryTake);
            EmitWidthIfNeeded(cm, FieldStoreWidth(cm, id->name), fcRpFieldUnit(cm, id->name));
            E_op(cm, OP_SetStaticField);
            E_u16(cm, E_str(cm, r->className));
            E_u16(cm, E_str(cm, id->name));
            break;
        case RR_ImplicitThisMember:
            E_op(cm, OP_LoadThis);
            E_op(cm, OP_Swap);
            E_op(cm, take->op == UOP_TryTake ? OP_TryTakeToObject : OP_TakeToObject);
            EmitWidthIfNeeded(cm, FieldStoreWidth(cm, id->name), fcRpFieldUnit(cm, id->name));
            E_op(cm, OP_SetField);
            E_u16(cm, E_str(cm, id->name));
            break;
        default:
            fcCompNotSupported(cm, "'%s' needs a holder: '%s' is not a variable or a field.", take->op == UOP_TryTake ? "try take" : "take", id->name);
    }
}

static void CompileIncDecCore(FcComp* cm, FcIncDecExpr* e);
static void CompileIncDec(FcComp* cm, FcIncDecExpr* e) {
    uint8_t outer = cm->cutStores;
    const FcResolvedRef* ref = (const FcResolvedRef*)fcDictGet(cm->sh->refs, e->target);
    bool holder = e->target->kind == EK_IdentifierExpr ? ref != NULL && ref->kind == RR_ImplicitThisMember : e->target->kind != EK_MemberExpr || ref == NULL || ref->kind != RR_StaticMember;
    StoreCtx store = StoreBegin(cm, NULL);
    cm->cutStores = e->cut ? CS_Cut : CS_Sum;
    CompileIncDecCore(cm, e);
    cm->cutStores = outer;
    StoreDone(cm, store, (holder ? 1 : 0) + (e->isPrefix ? 0 : 1), (const FcExpr*)e);
}
/* the step of `x++`: checked (a number that does not fit, the end of an enum: OverflowException), `x$++` cut; a proven loop counter needs no check (safeSteps).
 * Behind it the width of a `var` that has one by its initializer (checkWidths: the type checker). */
static void EmitStep(FcComp* cm, FcIncDecExpr* e) {
    FcOp op = e->isIncrement ? OP_StepAdd : OP_StepSub;
    void* width;
    cm->storeFrom = CH_->len;
    cm->storeSum = true;
    if (e->cut || (cm->sh->rr->safeSteps && fcDictHas(cm->sh->rr->safeSteps, e))) E_op(cm, op); else E_checked(cm, op);
    if (e->cutTo == 6) EmitCoerceTypeStatic(cm, TAG_Char);
    if (cm->sh->rr->checkWidths && fcDictTry(cm->sh->rr->checkWidths, e, &width)) EmitNotedWidth(cm, width, (FcExpr*)e);
}
/* (`x.f++`: the field that was read is a value of its own, as in `x.f`; `a[i]++` has one value, whatever of it threw - nothing is stored then) */
static void EmitStepReadFits(FcComp* cm, FcExpr* target) {
    const FcResumePlace* place = cm->sh->rr->resumeTypes ? (const FcResumePlace*)fcDictGet(cm->sh->rr->resumeTypes, target) : NULL;
    if (cm->sh->rr->resumeTypes) NoteResumedFrom(cm, place != NULL ? place->type : NULL, place != NULL && place->never, CH_->lastOpStart, false);
}
static void CompileIncDecCore(FcComp* cm, FcIncDecExpr* e) {
    FcCtx* c = CC_;
    FcIdentifierExpr* id;
    FcResolvedRef* refKind;
    if (e->target->kind == EK_IndexExpr) {
        CompileExpr(cm, ((FcIndexExpr*)e->target)->target);
        CompileExpr(cm, ((FcIndexExpr*)e->target)->index);
        E_op(cm, OP_IncDecIndex);
        if (!e->cut || e->cutTo) fcChunkUseFeature(CH_, FC_LEVEL_Overflows);
        E_u8(cm, (e->isIncrement ? 1 : 0) | (e->cut ? e->cutTo << 2 : 2));
        E_u8(cm, e->isPrefix ? 1 : 0);
        EmitStepReadFits(cm, e->target);
        return;
    }
    if (e->target->kind == EK_MemberExpr) {
        FcMemberExpr* me = (FcMemberExpr*)e->target;
        FcResolvedRef* stm = (FcResolvedRef*)fcDictGet(cm->sh->refs, me);
        if (stm && stm->kind == RR_StaticMember) {
            int classNameConstIdx = E_str(cm, stm->className);
            int fieldNameConstIdx = E_str(cm, me->name);
            E_op(cm, OP_GetStaticField); E_u16(cm, classNameConstIdx); E_u16(cm, fieldNameConstIdx);
            if (!e->isPrefix) E_op(cm, OP_Dup);
            EmitLoadConst(cm, fcMakeInt(c, 1));
            EmitStep(cm, e);
            EmitWidthIfNeeded(cm, FieldStoreWidth(cm, me->name), fcRpFieldUnit(cm, me->name));
            E_op(cm, OP_SetStaticField); E_u16(cm, classNameConstIdx); E_u16(cm, fieldNameConstIdx);
            if (!e->isPrefix) E_op(cm, OP_Pop);
            return;
        }
        CompileExpr(cm, me->target);
        E_op(cm, OP_Dup);
        E_op(cm, OP_GetField); E_u16(cm, E_str(cm, me->name));
        EmitStepReadFits(cm, e->target);
        if (!e->isPrefix) E_op(cm, OP_Dup);
        EmitLoadConst(cm, fcMakeInt(c, 1));
        EmitStep(cm, e);
        if (!e->isPrefix) E_op(cm, OP_RotateUnderTop);
        EmitWidthIfNeeded(cm, FieldStoreWidth(cm, me->name), fcRpFieldUnit(cm, me->name));
        E_op(cm, OP_SetField); E_u16(cm, E_str(cm, me->name));
        if (!e->isPrefix) E_op(cm, OP_Pop);
        return;
    }
    if (e->target->kind == EK_UnaryExpr && ((FcUnaryExpr*)e->target)->op == UOP_Dereference) {
        CompileExpr(cm, ((FcUnaryExpr*)e->target)->operand);
        E_op(cm, OP_Dup);
        E_op(cm, OP_PtrRead);
        if (!e->isPrefix) E_op(cm, OP_Dup);
        EmitLoadConst(cm, fcMakeInt(c, 1));
        EmitStep(cm, e);
        if (!e->isPrefix) E_op(cm, OP_RotateUnderTop);
        E_op(cm, OP_PtrWrite);
        if (!e->isPrefix) E_op(cm, OP_Pop);
        return;
    }
    if (e->target->kind != EK_IdentifierExpr) fcCompNotSupported(cm, "Invalid target for '++'/'--' in the bytecode compiler.");
    id = (FcIdentifierExpr*)e->target;
    refKind = (FcResolvedRef*)fcDictGet(cm->sh->refs, id);
    if (!refKind) fcThrow(c, FC_ERR_INTERNAL, id->h.line, 0, NULL, fcFmt(c, "The variable '%s' has no place in the program (an error of the compiler).", id->name));
    if (refKind->kind == RR_StaticMember) {
        int classNameConstIdx = E_str(cm, refKind->className);
        int fieldNameConstIdx = E_str(cm, id->name);
        E_op(cm, OP_GetStaticField); E_u16(cm, classNameConstIdx); E_u16(cm, fieldNameConstIdx);
        if (!e->isPrefix) E_op(cm, OP_Dup);
        EmitLoadConst(cm, fcMakeInt(c, 1));
        EmitStep(cm, e);
        EmitWidthIfNeeded(cm, FieldStoreWidth(cm, id->name), fcRpFieldUnit(cm, id->name));
        E_op(cm, OP_SetStaticField); E_u16(cm, classNameConstIdx); E_u16(cm, fieldNameConstIdx);
        if (!e->isPrefix) E_op(cm, OP_Pop);
        return;
    }
    if (refKind->kind == RR_ImplicitThisMember) {
        E_op(cm, OP_LoadThis);
        E_op(cm, OP_Dup);
        E_op(cm, OP_GetField); E_u16(cm, E_str(cm, id->name));
        EmitStepReadFits(cm, e->target);
        if (!e->isPrefix) E_op(cm, OP_Dup);
        EmitLoadConst(cm, fcMakeInt(c, 1));
        EmitStep(cm, e);
        if (!e->isPrefix) E_op(cm, OP_RotateUnderTop);
        EmitWidthIfNeeded(cm, FieldStoreWidth(cm, id->name), fcRpFieldUnit(cm, id->name));
        E_op(cm, OP_SetField); E_u16(cm, E_str(cm, id->name));
        if (!e->isPrefix) E_op(cm, OP_Pop);
        return;
    }
    /* EmitLoad */
    if (refKind->kind == RR_Local) EmitLoadVariable(cm, refKind);
    else if (refKind->kind == RR_Global) { E_op(cm, OP_LoadGlobal); E_u16(cm, refKind->slot); }
    else fcCompNotSupported(cm, "'++'/'--' on '%s' is not possible.", id->name);
    if (!e->isPrefix) E_op(cm, OP_Dup);
    EmitLoadConst(cm, fcMakeInt(c, 1));
    EmitStep(cm, e);
    /* EmitStore */
    if (refKind->kind == RR_Local) {
        EmitCheckUnitIfNeeded(cm, refKind->requiredUnit);
        EmitVariableTyping(cm, refKind->width, refKind->requiredUnit, refKind->arrayElem, refKind->arrayRank);
        EmitStoreVariable(cm, refKind);
    } else {
        EmitCheckUnitIfNeeded(cm, refKind->requiredUnit);
        EmitVariableTyping(cm, refKind->width, refKind->requiredUnit, refKind->arrayElem, refKind->arrayRank);
        E_op(cm, OP_StoreGlobal);
        E_u16(cm, refKind->slot);
    }
    if (!e->isPrefix) E_op(cm, OP_Pop);
}

/* ---- the typed copy: `copy!T x`, `flat!T x`, `copy$T x` (TYPING 4.9) - a converter per level of T (prelude `__CopyTo`), then `__CopyTo.Run` ---- */
static const char* CopyShown(FcCtx* c, const FcTypeRef* t) {
    FcBuf b = {0};
    int i;
    if (streq0(t->baseName, "int") && t->bitWidth == 8 && t->isUnsigned) fcBufStr(&b, "byte");
    else {
        fcBufStr(&b, t->baseName ? t->baseName : "any");
        if (t->typeArgs && t->typeArgs->count > 0) {
            fcBufChar(&b, '<');
            for (i = 0; i < t->typeArgs->count; i++) { if (i) fcBufStr(&b, ", "); fcBufStr(&b, CopyShown(c, (const FcTypeRef*)t->typeArgs->items[i])); }
            fcBufChar(&b, '>');
        }
        if (t->bitWidth != FC_NULL_INT && t->bitWidth > 0 && (streq0(t->baseName, "int") || streq0(t->baseName, "float"))) fcBufFmt(&b, "[%d]", t->bitWidth);
    }
    for (i = 0; i < t->arrayRank; i++) fcBufStr(&b, "[]");
    return fcBufDone(c, &b);
}
static FcExpr* CopyLit(FcCtx* c, int line, FcValueKind kind, int64_t n, const char* s) {
    FcValue v;
    memset(&v, 0, sizeof v);
    v.kind = kind;
    if (kind == VK_Int) v.i = n; else if (kind == VK_Bool) v.b = n != 0; else if (kind == VK_String) v.s = s;
    return (FcExpr*)fcNewLiteral(c, line, v);
}
static FcExpr* CopyNew(FcCtx* c, int line, const char* cls, FcList* typeArgs, FcList* args) {
    FcTypeRef* ref = fcTrNew(c, cls);
    if (typeArgs) { ref->typeArgs = typeArgs; ref->typeArgCount = typeArgs->count; }
    return (FcExpr*)FC_NEW(c, FcNewExpr, .h = { EK_NewExpr, line }, .classRef = ref, .args = args);
}
static FcExpr* CopyConverter(FcComp* cm, const FcTypeRef* t, int mode, bool top, int line) {
    FcCtx* c = CC_;
    FcList* args = fcListNew(c);
    FcList* targs = fcListNew(c);
    const char* b = t->baseName;
    bool container = t->arrayRank > 0 || ((streq0(b, "List") || streq0(b, "Dictionary")) && t->typeArgs && t->typeArgs->count > 0);
    fcListAdd(c, args, CopyLit(c, line, VK_String, 0, CopyShown(c, t)));
    fcListAdd(c, args, CopyLit(c, line, VK_Int, mode, NULL));
    if (container && !top && (mode & 1) == 0) {
        /* (a flat copy converts its own level: a container in it stays the one it is - checked, not copied) */
        fcListAdd(c, args, CopyLit(c, line, VK_Bool, 0, NULL));
        fcListAdd(c, targs, (void*)t);
        return CopyNew(c, line, "__CopyCheck", targs, args);
    }
    if (t->arrayRank > 0) {
        FcTypeRef* elem = (FcTypeRef*)fcAlloc(c, sizeof *elem);
        int code = 0;
        if (t->arrayRank == 1 && t->nonNull) args->items[1] = CopyLit(c, line, VK_Int, mode | 4, NULL);   /* (`defined int[]`: an undefined element throws) */
        *elem = *t;
        elem->arrayRank = t->arrayRank - 1;
        fcListAdd(c, args, CopyConverter(cm, elem, mode, false, line));
        if (elem->arrayRank == 0 && elem->pointerDepth == 0) {
            if (streq0(b, "word")) code = 9;
            else if (streq0(b, "int") && elem->isUnsigned && elem->bitWidth == 8) code = 8;
            else if (streq0(b, "int") && elem->bitWidth != FC_NULL_INT) code = elem->bitWidth == 8 ? 1 : elem->bitWidth == 16 ? 2 : elem->bitWidth == 32 ? 3 : elem->bitWidth == 64 ? 4 : 0;
            else if (streq0(b, "float") && elem->bitWidth != FC_NULL_INT) code = elem->bitWidth == 32 ? 5 : elem->bitWidth == 16 ? 6 : elem->bitWidth == 8 ? 7 : 0;
        }
        if (code) { fcListAdd(c, args, CopyLit(c, line, VK_Int, code, NULL)); return CopyNew(c, line, "__CopyArrayOf", NULL, args); }
        fcListAdd(c, targs, elem);
        return CopyNew(c, line, "__CopyArray", targs, args);
    }
    if (container && streq0(b, "List")) {
        fcListAdd(c, args, CopyConverter(cm, (const FcTypeRef*)t->typeArgs->items[0], mode, false, line));
        return CopyNew(c, line, "__CopyList", t->typeArgs, args);
    }
    if (container) {
        fcListAdd(c, args, CopyConverter(cm, (const FcTypeRef*)t->typeArgs->items[0], mode, false, line));
        fcListAdd(c, args, t->typeArgs->count > 1 ? CopyConverter(cm, (const FcTypeRef*)t->typeArgs->items[1], mode, false, line) : fcUndefinedLiteral(c, line));
        return CopyNew(c, line, "__CopyDict", t->typeArgs, args);
    }
    if (t->pointerDepth == 0 && t->lambdaSignature == NULL && (streq0(b, "int") || streq0(b, "float") || streq0(b, "char") || streq0(b, "word"))) {
        int kind = streq0(b, "int") ? 1 : streq0(b, "float") ? 2 : streq0(b, "char") ? 3 : 4;
        fcListAdd(c, args, CopyLit(c, line, VK_Int, kind, NULL));
        fcListAdd(c, args, CopyLit(c, line, VK_Int, t->bitWidth == FC_NULL_INT || t->bitWidth < 0 ? 0 : t->bitWidth, NULL));
        fcListAdd(c, args, CopyLit(c, line, VK_Bool, t->isUnsigned, NULL));
        return CopyNew(c, line, "__CopyNum", NULL, args);
    }
    if (b == NULL || streq0(b, "any")) return fcUndefinedLiteral(c, line);
    fcListAdd(c, args, CopyLit(c, line, VK_Bool, streq0(b, "string"), NULL));
    fcListAdd(c, targs, (void*)t);
    return CopyNew(c, line, "__CopyCheck", targs, args);
}
static void CompileTypedCopy(FcComp* cm, FcUnaryExpr* u) {
    bool deep = u->op == UOP_DeepCopy;
    FcList* conv = fcListNew(CC_);
    if (u->copyType == NULL) fcCompNotSupported(cm, "'%s%s x' takes its type from where it goes to - the type checker found none.", deep ? "copy" : "flat", u->copyCut ? "$" : "!");
    fcListAdd(CC_, conv, CopyConverter(cm, u->copyType, (deep ? 1 : 0) | (u->copyCut ? 2 : 0), true, u->h.line));
    /* (deep: the copy of the value belongs to the call - the new container takes its elements over, the rest dies with it; flat: the value itself) */
    CompileExpr(cm, u->operand);
    CompileExpr(cm, (FcExpr*)conv->items[0]);
    EmitCopyArgsPrefix(cm, ((uint64_t)(deep ? 2 : MayBeUnclaimed(cm, u->operand) ? 4 : 0)) | ((uint64_t)7 << 4));
    E_op(cm, OP_CallStaticMethod);
    E_u16(cm, E_str(cm, "__CopyTo"));
    E_u16(cm, E_str(cm, "Run"));
    E_u8(cm, 2);
}

static void CompileAddressOf(FcComp* cm, FcExpr* operand);
static void CompileUnary(FcComp* cm, FcUnaryExpr* u) {
    if (u->op == UOP_AddressOf) {
        void* code;
        CompileAddressOf(cm, u->operand);
        if (cm->sh->rr->pointedTypes && fcDictTry(cm->sh->rr->pointedTypes, u, &code)) {   /* (the pointer knows what the variable is declared as: a write through it is checked) */
            fcChunkUseFeature(CH_, FC_LEVEL_NativeResults);   /* (the mark is as old) */
            E_op(cm, OP_GuardTopType);
            E_u16(cm, E_str(cm, fcFmt(CC_, "%s%d", FC_POINTED_SPEC, FC_VALI(code))));
            E_u16(cm, E_str(cm, ""));
        }
        return;
    }
    if (u->op == UOP_Trust) {
        const FcTypeNote* note = cm->sh->rr->typeNotes ? (const FcTypeNote*)fcDictGet(cm->sh->rr->typeNotes, u->operand) : NULL;
        if (!note || !note->kind || !strchr("IFBW", note->kind)) cm->sh->rr->trustsLeaf = true;
        CompileExpr(cm, u->operand); E_op(cm, OP_Trust);
        return;
    }
    if (u->op == UOP_Take || u->op == UOP_TryTake) { CompileExpr(cm, u->operand); EmitTakeToScope(cm, 0, u->op == UOP_TryTake); return; }
    if (u->op == UOP_TryDelete) { CompileExpr(cm, u->operand); E_op(cm, OP_TryDelete); return; }
    if ((u->op == UOP_FlatCopy || u->op == UOP_DeepCopy) && u->typedCopy) { CompileTypedCopy(cm, u); return; }
    if (u->op == UOP_FlatCopy || u->op == UOP_DeepCopy) {
        CompileExpr(cm, u->operand);
        E_op(cm, OP_CopyValue);
        E_u8(cm, u->op == UOP_DeepCopy ? 1 : 0);
        return;
    }
    if (u->op == UOP_Negate && u->operand->kind == EK_LiteralExpr && fcLiteralIsWide(cm->sh->rr->intWidth, &((FcLiteralExpr*)u->operand)->value, false)
        && !fcLiteralIsWide(cm->sh->rr->intWidth, &((FcLiteralExpr*)u->operand)->value, true)) {   /* (`-32768` with 16 bits: the number fits, the literal in it does not) */
        FcConst* v = fcConstWithWide(CC_, fcConstOfValue(CC_, &((FcLiteralExpr*)u->operand)->value), cm->wideLiteral);
        v->i = -v->i;
        EmitLoadConst(cm, v);
        return;
    }
    CompileExpr(cm, u->operand);
    switch (u->op) {
        case UOP_Negate: E_op(cm, OP_Neg); break;
        case UOP_LogicalNot: E_op(cm, OP_LogicalNot); break;
        case UOP_BitNot: E_op(cm, OP_BitNot); break;
        case UOP_Dereference: E_op(cm, OP_PtrRead); break;
        default: fcCompNotSupported(cm, "UnaryOp %d", (int)u->op);
    }
}

static void CompileAddressOf(FcComp* cm, FcExpr* operand) {
    if (operand->kind == EK_IdentifierExpr) {
        FcResolvedRef* r = (FcResolvedRef*)fcDictGet(cm->sh->refs, operand);
        if (r && r->kind == RR_Local) { EmitAddressOfLocal(cm, r); return; }
        if (r && r->kind == RR_Global) { E_op(cm, OP_AddressOfGlobal); E_u16(cm, r->slot); return; }
        fcCompNotSupported(cm, "'&' can only be applied to local/global variables or object fields.");
    }
    if (operand->kind == EK_MemberExpr) {
        CompileExpr(cm, ((FcMemberExpr*)operand)->target);
        E_op(cm, OP_AddressOfField);
        E_u16(cm, E_str(cm, ((FcMemberExpr*)operand)->name));
        return;
    }
    fcCompNotSupported(cm, "'&' can only be applied to variables or object fields (not a valid address target).");
}

static void EmitCoercedOperands(FcComp* cm, const FcBinaryExpr* b, FcExpr* leftExpr, FcExpr* rightExpr);
/* `a && b`: [a] -> a false: the result (b is not evaluated); a true or undefined: [a, b] -> AndRight - b, or for a undefined three-valued (`undefined && false`
   is false, `undefined && true` undefined); `||` the same way round - DECISIONS Nachtrag 14.12.2026 (5) */
static void CompileLogicalAnd(FcComp* cm, FcBinaryExpr* b) {
    int endJumpAt;
    CompileExpr(cm, b->left);
    E_op(cm, OP_JumpIfFalsePeek);
    endJumpAt = E_here(cm);
    E_u16(cm, 0);
    CompileExpr(cm, b->right);
    E_op(cm, OP_AndRight);
    E_patch(cm, endJumpAt, E_here(cm));
}
static void CompileLogicalOr(FcComp* cm, FcBinaryExpr* b) {
    int endJumpAt;
    CompileExpr(cm, b->left);
    E_op(cm, OP_JumpIfTruePeek);
    endJumpAt = E_here(cm);
    E_u16(cm, 0);
    CompileExpr(cm, b->right);
    E_op(cm, OP_OrRight);
    E_patch(cm, endJumpAt, E_here(cm));
}
/* `a ?? b`: [a] -> [a, a] -> is it undefined? Then a goes and b is evaluated; otherwise a is the result (b is not evaluated). */
static void CompileCoalesce(FcComp* cm, FcBinaryExpr* b) {
    int doneAt;
    CompileExpr(cm, b->left);
    E_op(cm, OP_Dup);
    E_op(cm, OP_IsOfType);
    E_u16(cm, E_str(cm, "undefined"));
    doneAt = EmitJumpIfFalse(cm);
    E_op(cm, OP_Pop);
    CompileExpr(cm, b->right);
    E_patch(cm, doneAt, E_here(cm));
}
/* The number on the stack by its raw bits (`raw` of them, zeros above), or cut to `cut` bits - bit operations on numbers narrower than the program's int (SPEC
 * 1.1a). Only a number is changed: what is none throws in the operation. A conversion to an unsigned width drops the unit - where there may be one, two shifts
 * move the bits up and down again. */
static void EmitBits(FcComp* cm, int raw, int cut, bool unit) {
    if (raw != 0 && unit) {
        int up = cm->sh->rr->intWidth - raw;
        EmitLoadConst(cm, fcMakeInt(CC_, up)); E_op(cm, OP_ShiftLeft);
        EmitLoadConst(cm, fcMakeInt(CC_, up)); E_op(cm, OP_ShiftRightLogical);
    }
    else if (raw != 0 || cut != 0) { E_op(cm, OP_ConvertWidth); E_u8(cm, raw != 0 ? raw : cut); E_u8(cm, raw != 0 ? 2 | 4 : 4); }
}
static void CompileBinary(FcComp* cm, FcBinaryExpr* b) {
    FcOp op;
    if (b->op == BOP_And) { CompileLogicalAnd(cm, b); return; }
    if (b->op == BOP_Or) { CompileLogicalOr(cm, b); return; }
    if (b->op == BOP_Coalesce) { CompileCoalesce(cm, b); return; }
    EmitCoercedOperands(cm, b, b->left, b->right);
    switch (b->op) {
        case BOP_Add: op = OP_Add; break;
        case BOP_Sub: op = OP_Sub; break;
        case BOP_Mul: op = OP_Mul; break;
        case BOP_Div: op = OP_Div; break;
        case BOP_Mod: op = OP_Mod; break;
        case BOP_Power: op = b->floatPower ? OP_PowerFloat : OP_Power; break;
        case BOP_BitAnd: op = OP_BitAnd; break;
        case BOP_BitOr: op = OP_BitOr; break;
        case BOP_BitXor: op = OP_BitXor; break;
        case BOP_ShiftLeft: op = OP_ShiftLeft; break;
        case BOP_ShiftRight: op = OP_ShiftRight; break;
        case BOP_ShiftRightLogical: op = OP_ShiftRightLogical; break;
        case BOP_Eq: op = b->caseTest ? OP_EqCase : OP_Eq; break;
        case BOP_NotEq: if (b->caseTest) { E_op(cm, OP_EqCase); op = OP_LogicalNot; } else op = OP_NotEq; break;
        case BOP_Lt: op = OP_Lt; break;
        case BOP_LtEq: op = OP_LtEq; break;
        case BOP_Gt: op = OP_Gt; break;
        case BOP_GtEq: op = OP_GtEq; break;
        default: fcCompNotSupported(cm, "BinaryOp %d", (int)b->op);
    }
    if (b->checked && op != OP_PowerFloat) E_checked(cm, op); else E_op(cm, op);
    if (cm->sh->rr->bitWidths) { const FcBitWidths* bw = (const FcBitWidths*)fcDictGet(cm->sh->rr->bitWidths, b); if (bw != NULL) EmitBits(cm, 0, bw->cut, false); }
}

static void EmitCoercedOperands(FcComp* cm, const FcBinaryExpr* b, FcExpr* leftExpr, FcExpr* rightExpr) {
    FcCpCoercion left = CompilerAnalyzeCoercion(leftExpr);
    FcCpCoercion right = CompilerAnalyzeCoercion(rightExpr);
    bool leftFixed, rightFixed, leftAuto, rightAuto;
    int from;
    const FcBitWidths* bw = cm->sh->rr->bitWidths ? (const FcBitWidths*)fcDictGet(cm->sh->rr->bitWidths, b) : NULL;
    CompileExpr(cm, left.inner);
    from = CH_->len;
    if (left.explicitType >= 0) EmitCoerceTypeStatic(cm, CheckedTag(TokenTypeToTag(cm, left.explicitType)));
    if (left.explicitUnit != NULL) EmitCoerceUnitStatic(cm, fcUParse(CC_, left.explicitUnit));
    leftFixed = !cm->sh->anchorAtRunTime && CI_RequestsAnyAuto(&left) && !CI_RequestsAnyAuto(&right) && EmitFixedCoercion(cm, leftExpr, &left);
    NoteOperand(cm, leftExpr, from, 1);
    if (bw) EmitBits(cm, bw->rawLeft, bw->cutLeft, bw->unitLeft);
    CompileExpr(cm, right.inner);
    from = CH_->len;
    if (right.explicitType >= 0) EmitCoerceTypeStatic(cm, CheckedTag(TokenTypeToTag(cm, right.explicitType)));
    if (right.explicitUnit != NULL) EmitCoerceUnitStatic(cm, fcUParse(CC_, right.explicitUnit));
    rightFixed = !cm->sh->anchorAtRunTime && CI_RequestsAnyAuto(&right) && !CI_RequestsAnyAuto(&left) && EmitFixedCoercion(cm, rightExpr, &right);
    NoteOperand(cm, rightExpr, from, 1);
    if (bw) EmitBits(cm, bw->rawRight, bw->cutRight, bw->unitRight);
    if (leftFixed || rightFixed) return;
    leftAuto = CI_RequestsAnyAuto(&left);
    rightAuto = CI_RequestsAnyAuto(&right);
    if (leftAuto != rightAuto) {   /* (the operand is taken from the stack before it is converted) */
        const FcCpCoercion* open = leftAuto ? &left : &right;
        if (leftAuto) E_op(cm, OP_Swap);
        from = CH_->len;
        if (CI_TypeIsAuto(open)) E_op(cm, OP_CoerceTypeDynamic);
        if (CI_UnitIsAuto(open)) E_op(cm, open->relabelAuto ? OP_RelabelUnitDynamic : OP_CoerceUnitDynamic);
        NoteOperand(cm, leftAuto ? leftExpr : rightExpr, from, 0);
        if (leftAuto) E_op(cm, OP_Swap);
    } else if (leftAuto) {
        if (CI_UnitIsAuto(&left)) {
            E_op(cm, OP_Swap);
            EmitUnitStatic(cm, FC_UNITLESS, left.relabelAuto);
            NoteOperand(cm, leftExpr, CH_->lastOpStart, 1);
            E_op(cm, OP_Swap);
        }
        if (CI_UnitIsAuto(&right)) { EmitUnitStatic(cm, FC_UNITLESS, right.relabelAuto); NoteOperand(cm, rightExpr, CH_->lastOpStart, 1); }
    }
}

static void EmitLoadConst(FcComp* cm, FcConst* v) {
    E_op(cm, OP_LoadConst);
    E_u16(cm, E_const(cm, v));
}

/* the JSON of an attribute argument (System.Text.Json with its default encoder) */
static void fcJsonEsc(FcBuf* b, const char* s) {
    const unsigned char* p = (const unsigned char*)s;
    fcBufChar(b, '"');
    while (*p) {
        uint16_t u = fc8Next(&p);
        switch (u) {
            case '\b': fcBufStr(b, "\\b"); break;
            case '\t': fcBufStr(b, "\\t"); break;
            case '\n': fcBufStr(b, "\\n"); break;
            case '\f': fcBufStr(b, "\\f"); break;
            case '\r': fcBufStr(b, "\\r"); break;
            case '\\': fcBufStr(b, "\\\\"); break;
            default:
                if (u < 0x20 || u > 0x7E || u == '"' || u == '&' || u == '\'' || u == '+' || u == '<' || u == '>' || u == '`') fcBufFmt(b, "\\u%04X", u);
                else fcBufChar(b, (char)u);
        }
    }
    fcBufChar(b, '"');
}
static const char* fcJsonDouble(FcCtx* c, double d) { return fcDoubleR(c, d); }
