/* native/forge/gen/cppgenerator4.c - the generator, part 4: StepCore (the code of one instruction) up to its switch - its helpers
 * (S, SR, T, E, Check, the arguments of a call, the scalar shadows, StoreVar, ...) as functions over the state of one step (FgSC), and
 * the fields as C types. The step files (cppgenerator4.c ... cppgenerator8.c) name the state of the step by macros: `d`, `f`, `st`,
 * `ins`, `sb`, `locals` are macros over `x` (`x->chunk`, `x->fn` are written out); they are undefined at the end of the last step file. */

typedef struct FgSC {
    FgGen* g;
    FgFunc* f;
    FcChunk* chunk;
    FgInstr* ins;
    FgFlow* st;
    FcBuf* sb;
    FcDict* locals;
    int d;
    const char* fn;
    int argsTravel;
} FgSC;

#define g (x->g)
#define f (x->f)
#define ins (x->ins)
#define st (x->st)
#define sb (x->sb)
#define locals (x->locals)
#define d (x->d)

/* ---- fields as C types ---- */
typedef struct FgCField { int slot, half, type; const FcRtClass* rc; int index; bool ok; } FgCField;
static FgCField CFieldOf(FgGen* gg, const FcRtClass* rc, const char* name, FgFunc* from) {
    FgCField r;
    int index, declared, type, kind;
    memset(&r, 0, sizeof r);
    if (!(!fgDebugBuild(gg) && (gg->program->intWidth == 32 || gg->program->intWidth == 64)) || (index = DirectFieldIndex(gg, rc, name, from)) < 0) return r;
    declared = fgFieldRequiredKind(rc, name);
    if (declared == 0 || !fgDkIsNonNull(declared)) return r;
    type = FieldTypeIn(gg, rc, name);
    kind = KindOfType(type);
    if (!(IsNarrowIntType(type) || kind == KindFloat || kind == KindBool || kind == KindWord)) return r;
    FieldPlace(gg, rc, index, &r.slot, &r.half);
    if (r.half >= 0 && kind == KindWord) return r;
    r.type = type; r.rc = rc; r.index = index; r.ok = true;
    return r;
}
/* The type of a static field that always holds a number of its declaration (never `undefined`): what is read from it is a C number, what fits it is stored without a guard.
 * TypeUnknown: any other, and one that something may write through an address (with modules: another module may, unless it is private). */
static int StaticNumberType(FgGen* gg, const FcRtClass* owner, const char* name) {
    const FcFieldInfo* info;
    int declared = owner ? fgFieldRequiredKind(owner, name) : 0, type, kind;
    if (declared == 0 || !fgDkIsNonNull(declared) || fgDebugBuild(gg) || !(gg->program->intWidth == 32 || gg->program->intWidth == 64)) return TypeUnknown;
    if (fgFieldAddressTaken(gg, name)) return TypeUnknown;
    if (gg->role != 0 && !IsOwnClass(gg, owner)) return TypeUnknown;
    if (gg->role == 1 && !((info = fgFindField(owner, name)) != NULL && info->access == ACC_Private)) return TypeUnknown;
    type = DeclaredValueType(gg, declared, fgFieldRequiredUnit(owner, name));
    kind = KindOfType(type);
    return IsNarrowIntType(type) || kind == KindFloat || kind == KindBool ? type : TypeUnknown;
}
static const char* CFieldRead(FgGen* gg, FgCField field, const char* obj) {
    const char* raw = RawRef(gg, field.rc, field.index, obj);
    const char* place;
    int kind = KindOfType(field.type);
    if (raw) return kind == KindBool ? fcFmt(gg->c, "FIRE_TRUTH(%s)", raw) : raw;
    place = fcFmt(gg->c, "objFields(%s)[%d]", obj, field.slot);
    if (field.half < 0) {
        if (kind == KindFloat) return fcFmt(gg->c, "%s.f", place);
        if (kind == KindWord) return fcFmt(gg->c, "(FireWord)%s.w", place);
        if (kind == KindBool) return fcFmt(gg->c, "FIRE_TRUTH(%s.i)", place);
        return fcFmt(gg->c, "(FireInt)%s.i", place);
    }
    if (kind == KindFloat) return fcFmt(gg->c, "(Real)nvGetF(&%s, %d)", place, field.half);
    if (kind == KindBool) return fcFmt(gg->c, "FIRE_TRUTH(nvGetI(&%s, %d))", place, field.half);
    return fcFmt(gg->c, "(FireInt)nvGetI(&%s, %d)", place, field.half);
}
static const char* CFieldWrite(FgGen* gg, FgCField field, const char* obj, const char* xv) {
    const char* raw = RawRef(gg, field.rc, field.index, obj);
    const char* place;
    int kind = KindOfType(field.type);
    if (raw) return kind == KindBool ? fcFmt(gg->c, "%s = (%s) ? 1 : 0;", raw, xv) : fcFmt(gg->c, "%s = %s;", raw, xv);
    place = fcFmt(gg->c, "objFields(%s)[%d]", obj, field.slot);
    if (field.half < 0) {
        if (kind == KindFloat) return fcFmt(gg->c, "%s.f = %s;", place, xv);
        if (kind == KindWord) return fcFmt(gg->c, "%s.w = %s;", place, xv);
        if (kind == KindBool) return fcFmt(gg->c, "%s.i = (%s) ? 1 : 0;", place, xv);
        return fcFmt(gg->c, "%s.i = %s;", place, xv);
    }
    if (kind == KindFloat) return fcFmt(gg->c, "nvPutF(&%s, %d, (float)(%s));", place, field.half, xv);
    if (kind == KindBool) return fcFmt(gg->c, "nvPutI(&%s, %d, (%s) ? 1 : 0);", place, field.half, xv);
    return fcFmt(gg->c, "nvPutI(&%s, %d, (int32_t)(%s));", place, field.half, xv);
}
/* A getter that only gives a field back (`Count { get { return this.count } }`) and whose C result is what the field holds: the field, read at the place - `ok` false: any
 * other getter. */
static FgCField GetterField(FgGen* gg, FgFunc* getter, int type) {
    FgCode code = fgDecodedOf(gg, getter->chunk);
    FgCField field;
    int i;
    memset(&field, 0, sizeof field);
    if (fgDebugBuild(gg) || code.n < 3 || code.p[0].op != OP_LoadThis || code.p[1].op != OP_GetField) return field;
    for (i = 2; i < code.n && code.p[i].op == OP_GuardTop; i++) {}
    if (i == code.n || code.p[i].op != OP_Return) return field;
    field = CFieldOf(gg, getter->chunk->ownerClass, fgConstStr(getter->chunk, code.p[1].a[0]), getter);
    if (field.ok && field.type != type) field.ok = false;
    return field;
}
/* The RawAdd at the start of a method (a specialization, a copy): the fields of the array and of the number of elements, NULL: it has none */
static const FgInstr* RawAddOf(FgGen* gg, FgFunc* fn, int* items, FgCField* count) {
    const FgInstr* add;
    const FcRtClass* rc = fn->chunk->ownerClass;
    FgCode code;
    int n;
    if (!rc || rc->isFrozen || !fgHasSelf(fn) || fgParamCount(fn) != 1) return NULL;
    code = fgDecodedOf(gg, fn->chunk);
    if (code.n == 0 || code.p[0].op != OP_RawAdd) return NULL;
    add = &code.p[0];
    *items = fgFieldIndexOf(gg, rc, fgConstStr(fn->chunk, add->a[0]));
    n = fgFieldIndexOf(gg, rc, fgConstStr(fn->chunk, add->a[1]));
    if (*items < 0 || n < 0) return NULL;
    memset(count, 0, sizeof *count);
    FieldPlace(gg, rc, n, &count->slot, &count->half);
    count->rc = rc; count->index = n; count->type = TypeOf(KindInt, 0) | NarrowBit; count->ok = true;
    return add;
}
/* Where the number of the elements lies, for the helpers of the runtime (rawAddPlace): a slot and its half; -2: the offset of a packed field */
static void RawCountPlace(FgGen* gg, const FcRtClass* rc, const FgCField* count, int* slot, int* half) {
    const FgRawLayout* l = RawLayoutOf(gg, LayoutClass(gg, rc, count->index));
    *slot = count->slot; *half = count->half;
    if (count->index < l->count && l->off[count->index] >= 0) { *slot = l->off[count->index]; *half = -2; }
}
/* The same step at the place of the call (docs/spec/NATIVE_BACKEND.md, `[RawAdd]`): `callee` - Add<int>, Add<float> or a copy for numbers - gets the plain number `arg`
 * (an int, a float; for a copy its Value). The condition that has stored it; NULL: the call is made as ever. `recv`: an object that is alive. */
static const char* RawAddHere(FgGen* gg, FgFunc* callee, const char* recv, const char* arg) {
    const FcRtClass* rc = callee->chunk->ownerClass;
    FgCAbi* abi = CAbiOf(gg, callee);
    const FgInstr* add;
    FgCField count;
    int items, slot, half, kind, countSlot, countHalf;
    if (gg->program->optimize != 0 || fgDebugBuild(gg) || !abi || abi->paramType[0] == 0 || UnitOfType(abi->paramType[0]) != 0 || !(add = RawAddOf(gg, callee, &items, &count))) return NULL;
    if (RawRef(gg, rc, items, "o") || MayBeProbed(gg, rc, fgConstStr(callee->chunk, add->a[0])) || MayBeProbed(gg, rc, fgConstStr(callee->chunk, add->a[1]))) return NULL;
    FieldPlace(gg, rc, items, &slot, &half);
    kind = KindOfType(abi->paramType[0]);
    if (half >= 0 || !(callee->numberCopy ? kind == KindInt || kind == KindFloat || kind == KindBool : callee->proto && callee->proto->specOwner && (kind == KindInt || kind == KindFloat))) return NULL;
    RawCountPlace(gg, rc, &count, &countSlot, &countHalf);
    return fcFmt(gg->c, "%srawAdd%sTo(objAt(%s), %d, %d, %d, %s)", gg->usesThreads ? fcFmt(gg->c, "!(FIRE_DOM_THREAD && sharedValue(%s)) && ", recv) : "",
        callee->numberCopy ? "Plain" : kind == KindInt ? "Int" : "Real", recv, slot, countSlot, countHalf, arg);
}
/* The same for `[RawAdd]` of a class of another module, whose copies for numbers do not exist here: a plain number of the static type `type` in `arg`. `*test`: the
 * list has no type argument - a number fits as it is. */
static const char* RawAddThere(FgGen* gg, FgFunc* callee, const char* recv, const char* arg, int type, const char** test) {
    const FcRtClass* rc = callee->chunk->ownerClass;
    const FgInstr* add;
    FgCField count;
    FgCode code;
    const FgSpec* spec = NULL;
    int items, slot, half, countSlot, countHalf, kind = BaseKindOfType(type), i;
    if (!callee->external || gg->program->optimize != 0 || fgDebugBuild(gg) || IsNullable(type) || (type & TypeNone) != 0 || UnitOfType(type) != 0
        || !(kind == KindInt ? (type & (NarrowBit | CutBit)) != 0 : kind == KindFloat || kind == KindBool) || !(add = RawAddOf(gg, callee, &items, &count))) return NULL;
    code = fgDecodedOf(gg, callee->chunk);
    for (i = 0; i < code.n; i++) {
        if (code.p[i].op == OP_GuardLocal && code.p[i].a[0] == 0) return NULL;
        if (code.p[i].op != OP_GuardLocalType || code.p[i].a[0] != 0) continue;
        spec = fgParseSpec(gg->c, gg->specCache, gg->condCache, fgConstStr(callee->chunk, code.p[i].a[1]));
        if (spec->typeParamIndex < 0 || spec->altCount != 0 || spec->typeArgs || !spec->typeParamClass || !spec->typeParamClass[0] || spec->typeParamClass[0] == '$') return NULL;
    }
    if (RawRef(gg, rc, items, "o") || MayBeProbed(gg, rc, fgConstStr(callee->chunk, add->a[0])) || MayBeProbed(gg, rc, fgConstStr(callee->chunk, add->a[1]))) return NULL;
    FieldPlace(gg, rc, items, &slot, &half);
    if (half >= 0) return NULL;
    RawCountPlace(gg, rc, &count, &countSlot, &countHalf);
    *test = spec ? fcFmt(gg->c, "%s == NULL", TArgOfExpr(gg, spec->typeParamClass, spec->typeParamIndex, OwnerIn(gg, recv))) : "";
    return fcFmt(gg->c, "%srawAddPlainTo(objAt(%s), %d, %d, %d, %s)", gg->usesThreads ? fcFmt(gg->c, "!(FIRE_DOM_THREAD && sharedValue(%s)) && ", recv) : "", recv, slot, countSlot, countHalf, arg);
}
/* `[RawAdd]` (SPEC 8.5): a method that begins with the instruction RawAdd stores a value without an owner behind the last element at once - before its frame, its guards
 * and its copies for a type argument - and is over: rawAddTyped of the runtime says whether the value fits as it is. "" for every other function. */
static const char* RawAddEntry(FgGen* gg, FgFunc* fn) {
    const FgInstr* add;
    const FcRtClass* rc = fn->chunk->ownerClass;
    const char* itemsName;
    const char* countName;
    const char* value = "P0";
    const char* targ;
    const char* there;
    const char* put;
    const char* scalar = "P0";
    FgCField count;
    int items, kind;
    if (fn->hasCallTArgs || !(add = RawAddOf(gg, fn, &items, &count))) return "";
    itemsName = fgConstStr(fn->chunk, add->a[0]);
    countName = fgConstStr(fn->chunk, add->a[1]);
    if (fn->cabi && fn->cabi->paramType[0] != 0) {
        if (!ScalarVarOf(gg, fn, "P0")) scalar = "P0_c";
        value = ScalarValueOf(gg, KindOfType(fn->cabi->paramType[0]), UnitOfType(fn->cabi->paramType[0]), scalar);
    }
    targ = add->a[2] >= 0xFE ? "NULL" : TArgOfExpr(gg, rc->name, add->a[2], OwnerObj("o_"));
    /* (a thread at an object of the globals, a probed field: the method) */
    there = fcFmt(gg->c, "%s%s", gg->usesThreads ? " && !(FIRE_DOM_THREAD && sharedValue(self))" : "", MayBeProbed(gg, rc, itemsName) || MayBeProbed(gg, rc, countName) ? " && !(o_->h.flags & 2)" : "");
    /* (a copy for numbers is only called where the type parameter is `any`: xNumberCopy) */
    if (fn->numberCopy) targ = "NULL";
    kind = fn->cabi && fn->cabi->paramType[0] != 0 && UnitOfType(fn->cabi->paramType[0]) == 0 ? KindOfType(fn->cabi->paramType[0]) : KindUnknown;
    if (fn->proto && fn->proto->specOwner && (kind == KindInt || kind == KindFloat))   /* (`Add<int>`: the type argument is known - an array of it, a narrower one the slow way) */
        put = fcFmt(gg->c, "(%s(r_, (FireLen)n_, %s) || (r_->typed && rawAddTyped(r_, (FireLen)n_, v_, NULL)))", kind == KindInt ? "rawAddInt" : "rawAddReal", scalar);
    else if (kind == KindInt || kind == KindFloat || kind == KindBool)   /* (a number into a `List<any>`: in place) */
        put = fcFmt(gg->c, "(FIRE_LIKELY(!r_->typed) ? %s : rawAddTyped(r_, (FireLen)n_, v_, %s))", add->a[2] == 0xFE ? "false" : add->a[2] == 0xFF ? "rawAddPlain(r_, (FireLen)n_, v_)" : fcFmt(gg->c, fn->numberCopy ? "rawAddPlain(r_, (FireLen)n_, v_)" : "%s == NULL && rawAddPlain(r_, (FireLen)n_, v_)", targ), targ);
    else
        put = fcFmt(gg->c, "(r_->typed ? rawAddTyped(r_, (FireLen)n_, v_, %s) : %s)", targ, add->a[2] == 0xFE ? "false" : fcFmt(gg->c, "rawAddUntyped(r_, (FireLen)n_, v_, %s)", targ));
    return fcFmt(gg->c, "    if (%sself.kind == K_Class && leafAliveP(&self)) {\n        Obj* o_ = asObj(self);\n        Value v_ = %s, a_ = %s;\n        int64_t n_ = %s;\n"
        "        if (rawAddFree(a_, n_)%s) {\n            Arr* r_ = arrOf(a_);\n            if (%s) { %s %sreturn %s; }\n        }\n    }\n",
        fn->cabi && fn->cabi->paramType[0] != 0 ? "" : "rawAddOwnerless(P0.kind) && ", value, FieldRead(gg, rc, items, "o_"), CFieldRead(gg, count, "o_"), there, put, CFieldWrite(gg, count, "o_", "(FireInt)(n_ + 1)"), gg->usesTryDepth ? "g_argIn = NULL; " : "", UndefReturnOf(fn->cabi));
}
static bool CFieldTakes(int fieldType, int valueType) {
    switch (KindOfType(fieldType)) {
        case KindInt: return IsNarrowIntType(valueType) && UnitOfType(valueType) == UnitOfType(fieldType);
        case KindFloat: return (KindOfType(valueType) == KindFloat || IsNarrowIntType(valueType)) && UnitOfType(valueType) == UnitOfType(fieldType);
        case KindBool: return KindOfType(valueType) == KindBool;
        default: return KindOfType(valueType) == KindWord;
    }
}
static const FcRtClass* KnownObjClass(FgGen* gg, int type) {
    return BaseKindOfType(type) == KindObj && (type & (TypeNone | NullableBit)) == 0 && !InterfaceOfType(gg, type) ? ObjClass(gg, type) : NULL;
}
/* The width of the field `name` (the code of storeWidth) that the store `fi` still has to check, 0: none. The compiler knows the width of a field by its name alone: where
 * another class has a field of this name and another type, or the receiver is an `any`, nothing before the store has cut or checked the number. A ConvertWidth of the
 * width of this field right before the store has seen to it - when the value was already a number of the kind and the unit of the field, for the store converts the rest
 * only afterwards (an int to a float, a char to an int, 2m to 200cm). */
static int OpenWidth(FgGen* gg, FgFunc* ff, const FgInstr* fi, const FcRtClass* rc, const char* name, int valueType) {
    const FgInstr* p = ff->decoded.p;
    const char* demand;
    int code = fgFieldWidth(rc, name), kind = code & 0x400 ? KindWord : code & 0x100 ? KindFloat : KindInt, at = ff->indexOf[fi->addr] - 1;
    if (code == 0 || (kind == KindWord && valueType == TypeOf(KindWord, 0))) return 0;
    demand = fgFieldRequiredUnit(rc, name);
    if (fgISetHas(gg->c, ff->targets, p[at].addr)) return code;
    for (at--; at >= 0 && (p[at].op == OP_InitNext || p[at].op == OP_RotateUnderTop || p[at].op == OP_ClaimToScope); at--)
        if (fgISetHas(gg->c, ff->targets, p[at].addr)) return code;
    if (at < 0) return code;
    if (p[at].op == OP_LoadConst) {
        const FcConst* c = fgConst(ff->chunk, p[at].a[0]);
        if (c->kind == CK_Undefined) return 0;
        if (kind == KindInt && c->kind == CK_Int && demand == NULL) {
            int64_t end = (int64_t)1 << ((code & 0xFF) - 1);
            if (code & 0x200 ? c->i >= 0 && c->i < 2 * end : c->i >= -end && c->i < end) return 0;
        }
        return code;
    }
    if (p[at].op != OP_ConvertWidth || p[at].a[0] != (kind == KindWord ? 0 : code & 0xFF)
        || (p[at].a[1] & (1 | 2 | 8)) != (kind == KindWord ? 8 : (code & 0x100 ? 1 : 0) | (code & 0x200 ? 2 : 0))) return code;
    if (kind == KindWord || fi->op == OP_SetFieldOnThis || fi->op == OP_SetStaticFieldOnInit) return 0;   /* (it takes every kind; the initial value of a field: the type checker knew the field) */
    while (at > 0 && p[at - 1].op == OP_ConvertWidth && p[at - 1].a[0] == p[at].a[0] && (p[at - 1].a[1] & 15) == (p[at].a[1] & 15) && !fgISetHas(gg->c, ff->targets, p[at].addr)) at--;   /* (`x.f$++`: twice) */
    if (at > 0 && !fgISetHas(gg->c, ff->targets, p[at].addr)) {
        if (p[at - 1].op == OP_CheckUnit || p[at - 1].op == OP_StepAdd || p[at - 1].op == OP_StepSub) return 0;   /* (the type checker knew the field; `x.f++`: what the field held) */
        if (demand == NULL && p[at - 1].op == OP_LoadLocal && p[at - 1].a[0] == 0) {   /* (a parameter `byte value`: checked where the function begins) */
            const FgInstr* q = p;
            while (q < p + at - 1 && !(q->op == OP_GuardLocal && q->a[0] == p[at - 1].a[1])) q++;
            if (q < p + at - 1 && KindOfDeclared((q->a[1] + 1) & 0xFF) == kind) return 0;
        }
        if (demand == NULL && p[at - 1].op == OP_ConvertWidth && (p[at - 1].a[1] & 4) == 0 && (p[at - 1].a[1] & 1) == (kind == KindFloat ? 1 : 0)) return 0;   /* (`x!int[8]`, `x$int[8]`: a number of this kind) */
    }
    if (BaseKindOfType(valueType) != kind) return code;   /* (`undefined` has no width) */
    return demand && UnitOfType(valueType) != DemandedUnitId(gg, demand) ? code : 0;
}
static FgCField CFieldAccess(FgGen* gg, FgFunc* ff, FgFlow* fs, const FgInstr* fi) {
    FgCField none, field;
    const FcRtClass* rc;
    int dd = fs->depth;
    memset(&none, 0, sizeof none);
    if (!(!fgDebugBuild(gg) && (gg->program->intWidth == 32 || gg->program->intWidth == 64)) || fs->region) return none;
    if ((ff->kind == FK_Init || ff->kind == FK_Ctor) && fi->op != OP_GetField) return none;
#define FTY(k) ((k) < 0 || (k) >= 64 ? TypeUnknown : fs->types[(k)])
    switch (fi->op) {
        case OP_GetField:
            if (dd >= 1 && dd < 63 && (rc = KnownObjClass(gg, FTY(dd - 1))) != NULL) return CFieldOf(gg, rc, fgConstStr(ff->chunk, fi->a[0]), ff);
            break;
        case OP_SetField: case OP_SetFieldClaim:
            if (dd >= 2 && dd < 63 && (rc = KnownObjClass(gg, FTY(dd - 2))) != NULL) {
                field = CFieldOf(gg, rc, fgConstStr(ff->chunk, fi->a[0]), ff);
                if (field.ok && CFieldTakes(field.type, FTY(dd - 1))) return field;
            }
            break;
        case OP_SetFieldOnThis:
            if (dd >= 1 && dd < 63 && fgHasSelf(ff) && !IsExtensionMethod(gg, ff->proto) && ff->chunk->ownerClass) {
                field = CFieldOf(gg, ff->chunk->ownerClass, fgConstStr(ff->chunk, fi->a[0]), ff);
                if (field.ok && CFieldTakes(field.type, FTY(dd - 1))) return field;
            }
            break;
        default: break;
    }
#undef FTY
    return none;
}

/* ---- the local functions of StepCore ---- */
static void xE(FgSC* x, const char* text) {
    if (!sb) return;
    if (g->lineDir && !g->lineFresh) fcBufFmt(sb, "%s\n", g->lineDir);
    g->lineFresh = false;
    fcBufFmt(sb, "    %s\n", text);
}
static void xEmitFn(FgEmit* e, const char* text) { xE((FgSC*)e->buf, text); }
static FgEmit xEmitter(FgSC* x) { FgEmit e; e.fn = xEmitFn; e.buf = (FcBuf*)x; e.indent = NULL; e.cold = false; return e; }
#define E(...) xE(x, fcFmt(FG_TMP, __VA_ARGS__))   /* (xE copies the line) */
#define ES(text) xE(x, (text))
static const char* xS(FgSC* x, int k) {
    FgEmit e = xEmitter(x);
    if (k >= 0 && k < 64 && st->alias[k]) MaterializeAlias(g, st, k, &e);
    if (k >= 0 && k < 64 && ((st->scalar >> k) & 1)) Materialize(g, f, st, k, &e);
    return SlotName(g, st->region, k);
}
static const char* xSR(FgSC* x, int k) { return k >= 0 && k < 64 && st->alias[k] ? st->alias[k] : xS(x, k); }
static const char* xT(FgSC* x, int k) { if (k >= 0 && k < 64) st->alias[k] = NULL; return xS(x, k); }
static const char* xVR(FgSC* x, int k) { return k >= 0 && k < 64 && st->alias[k] ? st->alias[k] : SlotName(g, st->region, k); }
#define S(k) xS(x, (k))
#define SR(k) xSR(x, (k))
#define T(k) xT(x, (k))
#define VR(k) xVR(x, (k))
/* The value of an assignment (`obj.f = v` leaves what the field holds then): nothing when a Pop comes right after it (a statement), an alias stays one, else a copy */
static bool xValueDropped(FgSC* x) {
    int at = f->indexOf[ins->addr];
    return at > 0 && at < f->decoded.n && f->decoded.p[at].op == OP_Pop && !fgISetHas(g->c, f->targets, f->decoded.p[at].addr);
}
static void xAssignValue(FgSC* x, int target, int source) {
    const char* from;
    if (xValueDropped(x)) { if (target < 64) st->alias[target] = NULL; return; }
    if (source < 64 && target < 64 && st->alias[source]) { st->alias[target] = st->alias[source]; return; }
    from = SR(source);
    E("%s = %s;", T(target), from);
}
static void xCheck(FgSC* x) { if (!g->usesExceptions || !sb) return; ES(StubTest(g, StubLabel(g, f, st, locals, "b", NULL))); }
static void xCheckNative(FgSC* x) { if (!g->usesExceptions || !sb) return; E("if (FIRE_UNLIKELY(g_unwind.active)) { fire_cbRethrow(); %s }", StubGoto(g, StubLabel(g, f, st, locals, "b", NULL))); }
#define Check() xCheck(x)
#define CheckNative() xCheckNative(x)
static void xForgetArray(FgSC* x, const char* v) {
    int i, n = 0;
    const char** kept;
    if (!fgFlowHasArray(st, v)) return;
    kept = (const char**)fgFlowAlloc(g, sizeof(char*) * (size_t)(st->arrayCount + 1));
    for (i = 0; i < st->arrayCount; i++) if (!streq0(st->arrays[i], v)) kept[n++] = st->arrays[i];
    st->arrays = kept; st->arrayCount = n;
}
static const char* xCheckIn(FgSC* x) { return g->usesExceptions && sb ? fcFmt(g->c, " %s", StubTest(g, StubLabel(g, f, st, locals, "b", NULL))) : ""; }
static const char* xCheckExit(FgSC* x) { return g->usesExceptions && sb ? StubLabel(g, f, st, locals, "b", NULL) : NULL; }
/* (fix: what a program with a `resume` does where the statement was resumed; the code goes on behind the instruction) */
static const char* xThrowerFix(FgSC* x, const char* stmt, const char* fix) { return g->usesExceptions && sb ? fcFmt(g->c, "{ %s goto %s; }", stmt, StubLabel(g, f, st, locals, NULL, fix)) : stmt; }
static const char* xThrower(FgSC* x, const char* stmt) { return xThrowerFix(x, stmt, NULL); }
/* A safe point for the reserve (fgOomPolls): the pending OutOfMemoryException is thrown here. After a `resume` the code goes on: what it knows
 * of the typed arrays (Flow.Arrays) is read again - the catch block may have changed them. */
static void xOomPoll(FgSC* x) {
    int k;
    if (!sb || !fgOomPolls(g)) return;
    if (st->arrayCount == 0) { E("if (FIRE_UNLIKELY(FIRE_OOM_DUE()) && fire_oomPoll()) %s", StubGoto(g, StubLabel(g, f, st, locals, "b", NULL))); return; }
    E("if (FIRE_UNLIKELY(FIRE_OOM_DUE())) { if (fire_oomPoll()) %s", StubGoto(g, StubLabel(g, f, st, locals, "b", NULL)));
    for (k = 0; k < st->arrayCount; k++) ES(ArrayCheckText(g, st->arrays[k], fgKnownArrayElem(g, f, st->arrays[k])));
    ES("}");
}
static void xCheckIf(FgSC* x, const char* failed) { if (!g->usesExceptions || !sb) return; E("if (FIRE_UNLIKELY(%s) && FIRE_UNLIKELY(g_unwind.active)) %s", failed, StubGoto(g, StubLabel(g, f, st, locals, "b", NULL))); }
/* peek: the test of `&&` (`||`) - an undefined jumps neither way (its right side runs, AndRight); a condition (JumpIfFalse): undefined is not true */
static void xJumpOnCondition(FgSC* x, const char* value, bool jumpIfTrue, bool peek, int target) {
    const char* exit;
    const char* test = jumpIfTrue ? "truthy" : peek ? "!truthyOrUndef" : "!truthy";
    if (!g->usesExceptions || !sb) { E("if (%s(%s)) goto L%d;", test, value, target); return; }
    exit = StubTest(g, StubLabel(g, f, st, locals, "b", NULL));
    if (jumpIfTrue) E("if (truthy(%s)) { goto L%d; } %s", value, target, exit);
    else E("if (%s(%s)) { %s goto L%d; }", test, value, exit, target);
}
static void xNeed(FgSC* x, int n) { if (d < n) FG_NOTSUP("stack underflow at %d in %s", ins->addr, x->fn); }
#define Need(n) xNeed(x, (n))
static FgStep xNext(FgSC* x) { FgStep r; memset(&r, 0, sizeof r); st->depth = d; r.fallsThrough = true; return r; }
#define Next() xNext(x)
static const char* xStr(FgSC* x, int constIdx) { return fgConstStr(x->chunk, constIdx); }
#define Str(k) xStr(x, (k))
/* What is created or handed back at this point belongs to the statement temporaries of the innermost scope (SPEC 2.1); a slot claims it. */
static const char* xOwnerList(FgSC* x) {
    int home;
    if (st->scopeCount - 1 < 64) st->tempsDirty |= 1ULL << (st->scopeCount - 1);
    home = st->scopes[st->scopeCount - 1].id;
    fgISetAdd(g->c, f->needsList, home);
    fgISetAdd(g->c, f->needsList, TempOf(home));
    return ListName(g, TempOf(home));
}
#define OwnerList() xOwnerList(x)
/* The list for a dispatcher of a program of modules, which always takes one: only the default values of a method of another module put something into it, when the result
 * is a number or nothing. Then it is the one of the function - in a loop the scope of the round would exist for nothing else. */
static const char* xDispatchList(FgSC* x, int resultType) {
    int home = st->scopes[0].id;
    if (!Modular || st->scopeCount < 2 || resultType == TypeNone || !IsPlainType(resultType)) return OwnerList();
    st->tempsDirty |= 1;
    fgISetAdd(g->c, f->needsList, home);
    fgISetAdd(g->c, f->needsList, TempOf(home));
    return ListName(g, TempOf(home));
}
/* `slot = variable` of a global or a static field in code a fire thread may run (fire_rt.h FIRE_DOM_LOAD). Before the read a thread may have to wait for the
 * section of another one, and meanwhile others write into its originals: the strings borrowed from them are held first, the arrays known in locals and a proven
 * `this` are looked at again after it. All of that only when it waits; the main program pays one test. */
static void xLoadShared(FgSC* x, const char* slot, const char* variable) {
    FcBuf b = {0};
    int k;
    fcBufStr(&b, "");
    for (k = 0; k < 64 && k < d; k++) {
        if (((st->borrowed >> k) & 1ULL) == 0 || st->alias[k] || ((st->scalar >> k) & 1ULL) != 0 || ((st->refs >> k) & 1ULL) == 0 || BaseKindOfType(st->types[k]) == KindObj || BaseKindOfType(st->types[k]) == KindArr || BaseKindOfType(st->types[k]) == KindBuf) continue;
        fcBufFmt(&b, "holdTemp(%s, &%s); ", SlotName(g, st->region, k), OwnerList());
    }
    fcBufStr(&b, "sectReadWait(); ");
    for (k = 0; k < st->arrayCount; k++) fcBufFmt(&b, "%s ", ArrayCheckText(g, st->arrays[k], fgKnownArrayElem(g, f, st->arrays[k])));
    if (g->usesExceptions && sb) {
        fcBufFmt(&b, "%s ", StubTest(g, StubLabel(g, f, st, locals, "b", NULL)));
        if (st->selfAlive) fcBufFmt(&b, "if (!leafAlive(self)) { destroyedError(self); goto %s; } ", StubLabel(g, f, st, locals, NULL, NULL));
    }
    E("if (FIRE_DOM_THREAD) { if (FIRE_DOM_WAITS) { %s} FIRE_DOM_LOAD(%s, %s); } else %s = %s;", fcBufDone(g->c, &b), slot, variable, slot, variable);
}
static const char* xScopeList(FgSC* x) { fgISetAdd(g->c, f->needsList, st->scopes[st->scopeCount - 1].id); return ListName(g, st->scopes[st->scopeCount - 1].id); }
#define ScopeList() xScopeList(x)
static void xAccessCheck(FgSC* x, const FcRtClass* declaring, int access, const char* message) {
    if (!CheckAccess || AccessAllowed(f->chunk->ownerClass, declaring, access)) return;
    E("accessDenied(%s);", CString(g, message));
    Check();
}
static void xRequireSelf(FgSC* x) { if (!fgHasSelf(f) && f->kind != FK_Lambda) FG_NOTSUP("'this' outside of an instance member (%s at %d)", x->fn, ins->addr); }
/* the arguments `lists, count, this, own argument list` of the ownership test of `try take x`, `try delete x` (`decl`: the declaration of the lists in front) */
static const char* xOwnedByCallArgs(FgSC* x, const char** decl) {
    FcList* lists;
    int i;
    if (!g->usesTryDepth) { g->usesTryDepth = true; g->version++; }
    f->usesTryTake = true;
    for (i = 0; i < st->scopeCount; i++) { fgISetAdd(g->c, f->needsList, st->scopes[i].id); fgISetAdd(g->c, f->needsList, TempOf(st->scopes[i].id)); }
    lists = CallLists(g, f, st);
    *decl = lists->count == 0 ? "" : CArray(g, "OwnList*", "TL_", lists);
    return fcFmt(g->c, "%s, %d, %s, MYARGS", lists->count == 0 ? "NULL" : "TL_", lists->count, fgCallerInstance(f));
}
/* `try take x` (SPEC 2.2) */
static const char* xTryTakeStmt(FgSC* x, const char* value, const char* take) {
    const char* decl;
    const char* args = xOwnedByCallArgs(x, &decl);
    if (!fcDictHas(f->scalars, "took_")) fcDictPut(f->scalars, "took_", (void*)"bool");
    return fcFmt(g->c, "{ %stook_ = tryTakeOwned(%s, %s); if (took_) %s }", decl, value, args, take);
}

/* the static types of the stack slots */
static bool xR(FgSC* x, int k) { return k >= 64 || ((st->refs >> k) & 1ULL) != 0; }
static void xSetR(FgSC* x, int k, bool value) {
    if (k >= 64) return;
    st->borrowed &= ~(1ULL << k);
    if (value) st->refs |= 1ULL << k; else st->refs &= ~(1ULL << k);
}
static int xTy(FgSC* x, int k) { return k < 0 || k >= 64 ? TypeUnknown : st->types[k]; }
#define R(k) xR(x, (k))
#define SetR(k, v) xSetR(x, (k), (v))
#define Ty(k) xTy(x, (k))
#define K(k) KindOfType(Ty(k))
#define U(k) UnitOfType(Ty(k))
#define BK(k) BaseKindOfType(Ty(k))
static bool xObjSlot(FgSC* x, int k) { return BaseKindOfType(Ty(k)) == KindObj && (Ty(k) & TypeNone) == 0 && !InterfaceOfType(g, Ty(k)); }
#define ObjSlot(k) xObjSlot(x, (k))
static void xSetT(FgSC* x, int k, int type) { if (k >= 0 && k < 64) st->types[k] = type; }
#define SetT(k, t) xSetT(x, (k), (t))
static bool IsNum(int kind) { return kind == KindInt || kind == KindFloat; }
/* the element of the typed array in slot k (KindArr, maybe undefined), 0: none known */
static int xArrSlot(FgSC* x, int k) { return BK(k) == KindArr && (Ty(k) & TypeNone) == 0 ? U(k) : 0; }
#define ArrSlot(k) xArrSlot(x, (k))
static bool xSlotScalars(FgSC* x) { return ScalarsOn && !st->region && d < 63; }
#define SlotScalars() xSlotScalars(x)
static bool xIsScalar(FgSC* x, int k) { return k >= 0 && k < 64 && ((st->scalar >> k) & 1) != 0; }
#define IsScalar(k) xIsScalar(x, (k))
#define NarrowInt(k) IsNarrowIntType(Ty(k))
static const char* xSN(FgSC* x, int k) { return IsScalar(k) ? ScalarName(g, f, st, k) : fcFmt(g->c, "(FireInt)%s.i", VR(k)); }
static const char* xSB(FgSC* x, int k) { return IsScalar(k) ? ScalarName(g, f, st, k) : fcFmt(g->c, "FIRE_TRUTH(%s.i)", VR(k)); }
#define SN(k) xSN(x, (k))
#define SB(k) xSB(x, (k))
static bool xWordOperand(FgSC* x, int k) { return K(k) == KindWord || (NarrowInt(k) && U(k) == 0); }
#define WordOperand(k) xWordOperand(x, (k))
static const char* xSW(FgSC* x, int k) {
    if (K(k) == KindWord) return IsScalar(k) ? ScalarName(g, f, st, k) : fcFmt(g->c, "%s.w", VR(k));
    return fcFmt(g->c, "(FireWord)(uint64_t)(int64_t)%s", SN(k));
}
#define SW(k) xSW(x, (k))
#define RealOperand(k) (K(k) == KindFloat || K(k) == KindInt)
/* a unit that is a plain number as a factor (`dB`: `coerce to unitless`): `3dB * 1` is 1.41..., the general function calculates it */
static bool xUnitIsFactor(FgSC* x, int unit) { return unit > 0 && unit < g->units->count && ((const FcU*)g->units->items[unit])->u.unitlessConverter != NULL; }
/* the unit of `a op b` the typed arithmetic gives (-1: the units do not fit) */
static int xArithUnit(FgSC* x, const char* op, int ua, int ub) {
    if ((streq0(op, "*") || streq0(op, "/")) && (xUnitIsFactor(x, ua) || xUnitIsFactor(x, ub))) return -1;
    if (streq0(op, "+") || streq0(op, "-") || streq0(op, "%")) return ua == ub ? ua : -1;
    if (streq0(op, "*")) return ua == 0 ? ub : ub == 0 ? ua : -1;
    if (streq0(op, "/")) return ub == 0 ? ua : -1;
    return -1;
}
#define ArithUnit(op, ua, ub) xArithUnit(x, (op), (ua), (ub))
static const char* xSF(FgSC* x, int k) {
    if (K(k) == KindFloat) return IsScalar(k) ? ScalarName(g, f, st, k) : fcFmt(g->c, "%s.f", VR(k));
    return NarrowInt(k) ? fcFmt(g->c, "(Real)%s", SN(k)) : fcFmt(g->c, "(Real)%s.i", VR(k));
}
#define SF(k) xSF(x, (k))
static const char* xScalarValue(FgSC* x, const char* v, int k) {
    const char* t = ScalarVarCType(g, f, v);
    return streq0(t, "FireWord") ? SW(k) : streq0(t, "Real") ? SF(k) : SN(k);
}
/* slot k takes `expr` into its shadow: its Value is stale from here (a slot beyond the 64 the flow knows has no shadow: its Value is made at once) */
static void xSetScalar(FgSC* x, int k, int type, const char* expr) {
    const char* shadow;
    SetT(k, type); SetR(k, false); g->kindsKept = true;
    if (k >= 64) { E("%s = %s;", SlotName(g, st->region, k), ScalarValueOf(g, BaseKindOfType(type), UnitOfType(type), expr)); return; }
    if (k >= 0) st->alias[k] = NULL;
    shadow = ScalarName(g, f, st, k);
    E("%s = %s;", shadow, expr);
    st->scalar |= 1ULL << k;
}
#define SetScalar(k, t, e) xSetScalar(x, (k), (t), (e))
/* the top value went through a check against a type parameter (ClassGuard, fireCastToTArg): `T` may have made another kind of it - an int is a float for `T` = float, any
 * value its text for `T` = string -, so what was known of it before says nothing now */
static void xAfterTypeParam(FgSC* x) {
    SetR(d - 1, true);
    if (Ty(d - 1) != TypeNone) SetT(d - 1, TypeUnknown);
}
/* The store into a field of a known class, also where its value is used (`r = (o.s = 3)` is the text "3" for a `string s`, as in the VM): the slot takes the value the
 * field took, so it must be the slot itself, no other variable */
static const char* xDirectSetField(FgSC* x, const char* field, const char* obj, bool objAlive) {
    const char* direct;
    const char* required;
    const FcRtClass* rc;
    int width, kind;
    if (!ObjSlot(d - 2)) return NULL;
    rc = ObjClass(g, Ty(d - 2));
    required = fgFieldRequiredType(rc, field);
    width = OpenWidth(g, f, ins, rc, field, Ty(d - 1));
    kind = fgFieldRequiredKind(rc, field);   /* (a check that may make another value of it: 97 of a char for an `int`, a float of an int, 1cm of 10mm, a copy of a defined array) */
    g->setGives = !xValueDropped(x) && (width != 0 || (kind != 0 ? !NumberFits(g, fgFieldRequiredUnit(rc, field), kind, Ty(d - 1)) : fgFieldRequiredUnit(rc, field) != NULL) || fgFieldRequiredArray(rc, field) != 0 || fgFieldArrayUnit(rc, field) != NULL || (required && FG_SPEC(required)->typeParamIndex >= 0));
    direct = DirectSetField(g, rc, field, obj, g->setGives ? S(d - 1) : SR(d - 1), Ty(d - 1), width, f, IsNullable(Ty(d - 2)), objAlive);
    if (g->setGives && direct) xAfterTypeParam(x);
    g->setGives = false;
    return direct;
}
/* a constant into the slot d */
static void xPushConstant(FgSC* x, const FcConst* c) {
    if (SlotScalars() && c->kind == CK_Float) { SetScalar(d, TypeOfConstant(g, c), fcFmt(g->c, "(Real)%s", DoubleLiteral(g, fgConstF(c), g->program->floatWidth == 32))); return; }
    if (SlotScalars() && c->kind == CK_Word) { SetScalar(d, TypeOf(KindWord, 0), fcFmt(g->c, "(FireWord)%" PRIu64 "ULL", c->w)); return; }
    if (SlotScalars() && IsNarrowIntType(TypeOfConstant(g, c))) {
        int64_t v = c->i;
        SetScalar(d, TypeOfConstant(g, c), v == INT64_MIN ? "(FireInt)(-9223372036854775807LL - 1)" : fcFmt(g->c, "(FireInt)%" PRId64 "LL", v));
        return;
    }
    E("%s = %s;", S(d), Constant(g, c));
    SetR(d, c->kind == CK_String);
    SetT(d, TypeOfConstant(g, c)); g->kindsKept = true;
}
#define ScalarVar(v) ScalarVarOf(g, f, (v))
static const char* xNum(FgSC* x, int k) { return BK(k) == KindFloat ? fcFmt(g->c, "%s.f", S(k)) : fcFmt(g->c, "(Real)%s.i", S(k)); }
static const char* xDbl(FgSC* x, int k) { return BK(k) == KindFloat ? fcFmt(g->c, "(double)%s.f", S(k)) : fcFmt(g->c, "(double)%s.i", S(k)); }
#define Num(k) xNum(x, (k))
#define Dbl(k) xDbl(x, (k))
/* A parameter in the prologue before its GuardLocal still holds what the caller passed. */
static bool xRawParam(FgSC* x, const char* variable) {
    int rawIndex;
    void* guardAt;
    if (variable[0] != 'P') return false;
    rawIndex = atoi(variable + 1);
    if (f->cabi && rawIndex < f->cabi->paramCount && f->cabi->paramType[rawIndex] != 0) return false;
    return fgIMapTry(f->guardAddr, rawIndex, &guardAt) && ins->addr < FC_VALI(guardAt);
}
/* What a load of a variable certainly gives. */
static int xLoadType(FgSC* x, const char* variable) {
    int type;
    if (variable[0] == 'G' && f->kind != FK_Main) return TypeUnknown;
    return fgVarTypeTry(g, VarKey(g, f, variable), &type) ? type : TypeUnknown;
}
/* Two different static units that convert by a factor: the C++ expression of the factor from `from` to `to`; NULL otherwise. */
static const char* xLinearFactor(FgSC* x, int from, int to) {
    const char* key = fcFmt(g->c, "%d,%d", from, to);
    const FcU* a = UnitById(g, from);
    const FcU* b = UnitById(g, to);
    if (from == 0 || to == 0 || !fcUIsLinear(a) || !fcUIsLinear(b) || !fcUCompatible(a, b)) return NULL;
    if (!fcDictHas(g->unitFactorCaches, key)) { fgNewEntry(g, FGT_UnitFactors, key); fcSetAdd(g->unitFactorCaches, key); }
    return fcFmt(g->c, "unitFactorCached(&%skUF_%d_%d, %s, %s)", Px, from, to, UnitC(g, from), UnitC(g, to));
}
/* After a call: whatever came back belongs to the innermost scope now - unless it is certainly a number or a bool. */
static void xAdoptResult(FgSC* x, int slot, int type) {
    if (g->knownCallResult != -1 && IsPlainType(g->knownCallResult)) type = g->knownCallResult;
    if (IsPlainType(type)) { SetR(slot, false); SetT(slot, type); g->kindsKept = true; return; }
    E("adopt(%s, &%s);", S(slot), OwnerList()); SetR(slot, true);
    SetT(slot, type); g->kindsKept = true;
}
#define AdoptResult(slot, type) xAdoptResult(x, (slot), (type))
static const char* xDefaultsList(FgSC* x, const FcProto* proto, int argc) { return argc < proto->paramCount ? fcFmt(g->c, "&%s", OwnerList()) : ""; }
/* Stores into a variable: count what it now holds, let go of what it held. */
static void xStoreVar(FgSC* x, const char* variable, int slot) {
    const char* stored;
    const char* key;
    const char* sec;
    const char* secEnd;
    const char* share;
    bool valueRef, varRef;
    FgEmit e = xEmitter(x);
    if (ScalarVar(variable)) { E("%s = %s;", variable, xScalarValue(x, variable, slot)); return; }
    stored = SR(slot);
    if (streq0(stored, variable)) return;
    xForgetArray(x, variable);
    MaterializeAliases(g, st, &e, variable);
    key = VarKey(g, f, variable);
    valueRef = R(slot);
    if (valueRef) MarkVarRef(g, key);
    varRef = VarRef(g, key);
    sec = SectionFor(g, variable);
    secEnd = SectionEnd(g, variable);
    share = *sec ? "FIRE_DOM_SHARE(n); " : "";
    if (*sec && !IsPlainType(Ty(slot))) {
        const char* move = fcFmt(g->c, "Value n = %s; if (FIRE_LIKELY(!g_isThread || toMainGlobals(&n, NULL, \"%s\"))) ", stored, fcStartsWith(variable, "SF") ? "A static field" : "A global variable");
        if (valueRef) E("{ %s%s{ Value o = %s; %s = n; %sretain(n); release(o); } %s}", sec, move, variable, variable, share, secEnd);
        else if (varRef) E("{ %s%s{ Value o = %s; %s = n; release(o); } %s}", sec, move, variable, variable, secEnd);
        else E("{ %s%s%s = n; %s}", sec, move, variable, secEnd);
        Check();
        return;
    }
    if (valueRef) E("{ %sValue n = %s; Value o = %s; %s = n; %sretain(n); release(o); %s}", sec, stored, variable, variable, share, secEnd);
    else if (varRef) E("{ %sValue o = %s; %s = %s; release(o); %s}", sec, variable, variable, stored, secEnd);
    else if (*sec) E("{ %s%s = %s; %s}", sec, variable, stored, secEnd);
    else E("%s = %s;", variable, stored);
}
#define StoreVar(v, k) xStoreVar(x, (v), (k))
/* The lambda literal (its function, as number + 1) that slot k holds: certain by its type, else a guess; 0: none known */
static int xLamOf(FgSC* x, int k) {
    if (k < 0 || k >= 64) return 0;
    if (BK(k) == KindLam && (Ty(k) & TypeNone) == 0) return U(k);
    return st->lam[k];
}
static void xNoteLam(FgSC* x, const char* key, int k) {
    int lam = xLamOf(x, k);
    void* old;
    if (lam == 0 || Wrapped) return;
    if (!fcDictTry(g->lamGuesses, key, &old)) fcDictPut(g->lamGuesses, fcStr(g->c, key), FC_IVAL(lam));
    else if (FC_VALI(old) != lam && FC_VALI(old) != -1) *fcDictRef(g->lamGuesses, key) = FC_IVAL(-1);
    else return;
    g->version++;
}
static int xLamGuess(FgSC* x, const char* key) { void* v; return fcDictTry(g->lamGuesses, key, &v) && FC_VALI(v) > 0 && FC_VALI(v) <= 0xFFFF ? FC_VALI(v) : 0; }
static void xNoteLamArgs(FgSC* x, FgFunc* target, int first, int argc) {
    int i;
    for (i = 0; i < argc; i++) if (xLamOf(x, first + i)) xNoteLam(x, VarKey(g, target, fcFmt(FG_TMP, "P%d", i)), first + i);
}
/* The variables of a scope let go of their values when the scope is left. */
static void xReleaseScopeVariables(FgSC* x, int scopeId, bool reset) {
    FcList* vars = ScopeVariables(g, f, scopeId, locals);
    int i;
    for (i = 0; i < vars->count; i++) {
        const char* v = (const char*)vars->items[i];
        if (VarRef(g, VarKey(g, f, v))) E(reset ? "release(%s); %s = Undef();" : "release(%s);", v, v);
    }
}

/* The prefix CopyArgs in front of the call: per argument 4 bits */
static int64_t xArgMask(FgSC* x) {
    int at = f->indexOf[ins->addr] - 1;
    if (at > 0 && f->decoded.p[at - 1].op == OP_ArgNames) at--;
    if (at == 0 || f->decoded.p[at - 1].op != OP_CopyArgs) return 0;
    return CopyMask(&f->decoded.p[at - 1]);
}
#define ArgMask() xArgMask(x)
/* `f(1, size: 2)`: the names of the last arguments (OpCode.ArgNames right in front of the call), NULL without. */
static FcList* xNamesBefore(FgSC* x) {
    int at = f->indexOf[ins->addr] - 1;
    return at > 0 && f->decoded.p[at - 1].op == OP_ArgNames ? fgSplit(g->c, Str(f->decoded.p[at - 1].a[0]), '|') : NULL;
}
static const char* xArgs(FgSC* x, int first, int count) {
    FcBuf b = {0};
    int i;
    fcBufStr(&b, "");
    for (i = first; i < first + count; i++) fcBufFmt(&b, ", %s", SR(i));
    return fcBufDone(g->c, &b);
}
#define Args(first, count) xArgs(x, (first), (count))
/* A call with named arguments of a callee that is known; false when the names do not fit the callee. */
/* named arguments: per parameter the argument it gets, -1: its default value; NULL: the names do not fit (NamedMismatch says how) */
static int* fgNameMap(FgGen* gg, const FcProto* proto, int argc, FcList* names) {
    int positional = argc - names->count, i, k, p;
    int* argOf;
    if (!proto->paramNames || positional > proto->paramCount) return NULL;
    argOf = (int*)fcAlloc(gg->c, sizeof(int) * (size_t)(proto->paramCount + 1));
    for (p = 0; p < proto->paramCount; p++) argOf[p] = -1;
    for (i = 0; i < positional; i++) argOf[i] = i;
    for (k = 0; k < names->count; k++) {
        int at = -1;
        for (p = 0; p < proto->paramNames->count; p++) if (streq0((const char*)proto->paramNames->items[p], (const char*)names->items[k])) { at = p; break; }
        if (at < 0 || argOf[at] >= 0) return NULL;
        argOf[at] = positional + k;
    }
    for (p = 0; p < proto->paramCount; p++) if (argOf[p] < 0 && (p >= proto->paramDefaults->count || !proto->paramDefaults->items[p])) return NULL;
    return argOf;
}
static bool xNamedCallArgs(FgSC* x, FcProto* proto, int first, int argc, FcList* names, int64_t mask, const char* self, const char** preOut, const char** argsOut) {
    int p;
    int* argOf = fgNameMap(g, proto, argc, names);
    FcBuf pre = {0};
    FcBuf args = {0};
    bool namedCalls = false;
    if (!argOf) return false;
    fcBufStr(&pre, ""); fcBufStr(&args, "");
    for (p = 0; p < proto->paramCount; p++) {
        int j = argOf[p];
        FcProto* defaultProto;
        const char* constant;
        if (j >= 0) {
            fcBufFmt(&args, ", %s", ((mask >> (4 * j)) & 15) == 3 && ((proto->refMask >> p) & 1) == 0 ? fcFmt(g->c, "ptrRead(%s)", S(first + j)) : S(first + j));
            continue;
        }
        defaultProto = p < proto->paramDefaults->count ? (FcProto*)proto->paramDefaults->items[p] : NULL;
        if (!defaultProto) return false;
        if ((constant = ConstantDefault(g, defaultProto)) != NULL) fcBufFmt(&pre, "Value dv%d = %s; ", p, constant);
        else { fcBufFmt(&pre, "Value dv%d = adoptV(%s(%s), &%s); ", p, GetFunc(g, defaultProto, FK_Init, 0)->name, self, OwnerList()); namedCalls = true; }
        fcBufFmt(&args, ", dv%d", p);
    }
    *preOut = KeepArgIn(g, fcBufDone(g->c, &pre), namedCalls);
    *argsOut = fcBufDone(g->c, &args);
    return true;
}
/* The ArgumentException of a call (as the VM's) when the names do not fit the callee. */
static const char* NamedMismatch(FgGen* gg, const FcProto* proto, int argc, FcList* names) {
    int positional = argc - names->count, i, k;
    bool* given;
    if (positional > proto->paramCount) return fcFmt(gg->c, "Wrong number of arguments: expected %d, got %d.", proto->paramCount, argc);
    given = (bool*)fcAlloc(gg->c, sizeof(bool) * (size_t)(proto->paramCount + 1));
    for (i = 0; i < positional; i++) given[i] = true;
    for (k = 0; k < names->count; k++) {
        const char* name = (const char*)names->items[k];
        int at = -1;
        if (proto->paramNames) for (i = 0; i < proto->paramNames->count; i++) if (streq0((const char*)proto->paramNames->items[i], name)) { at = i; break; }
        if (at < 0) return fcFmt(gg->c, "There is no parameter '%s'.", name);
        if (given[at]) return fcFmt(gg->c, "The parameter '%s' is given twice.", name);
        given[at] = true;
    }
    for (i = 0; i < proto->paramCount; i++)
        if (!given[i] && (i >= proto->paramDefaults->count || !proto->paramDefaults->items[i]))
            return fcFmt(gg->c, "The parameter '%s' has no value (and no default value).", proto->paramNames ? (const char*)proto->paramNames->items[i] : "");
    return "Named arguments do not fit.";
}
static void xNamedCallArgsOrFail(FgSC* x, FcProto* proto, int first, int argc, FcList* names, int64_t mask, const char* self, const char* what, const char** pre, const char** args) {
    if (!xNamedCallArgs(x, proto, first, argc, names, mask, self, pre, args)) FG_NOTSUP("the named arguments %s do not fit %s", fgJoin(g->c, names, ", "), what);
}
/* The arguments for a callee that is known: an address goes to a `ref` parameter, the others get the value. */
static const char* xCallArgs(FgSC* x, int first, int count, int64_t mask, uint32_t calleeRefs) {
    FcBuf b = {0};
    int i;
    fcBufStr(&b, "");
    for (i = 0; i < count; i++)
        fcBufFmt(&b, ", %s", ((mask >> (4 * i)) & 15) == 3 && ((calleeRefs >> i) & 1) == 0 ? fcFmt(g->c, "ptrRead(%s)", SR(first + i)) : SR(first + i));
    return fcBufDone(g->c, &b);
}
#define CallArgs(first, count, mask, refs) xCallArgs(x, (first), (count), (mask), (refs))
/* `f(g())` (SPEC 2.1): the result of `g` that is still the caller's belongs to the callee - it travels in the argument list of the call */
static void xArgsBefore(FgSC* x, int first, int argc, int64_t mask) {
    int i;
    x->argsTravel = 0;
    for (i = 0; i < (argc < 16 ? argc : 16); i++) {
        int bits = (int)((mask >> (4 * i)) & 15);
        if (bits == 1 || bits == 2 || bits == 5 || bits == 6 || bits == 7) x->argsTravel++;
        if (bits == 4 || bits == 7) {
            if (bits == 4 && (!R(first + i) || IsScalar(first + i) || K(first + i) == KindInt || K(first + i) == KindFloat || K(first + i) == KindBool || K(first + i) == KindWord)) continue;
            if (bits == 4) x->argsTravel++;
            f->needsArgList = true;
            E("reownArg(%s, &%s, &AL);", S(first + i), OwnerList());
        }
        else if (bits == 6) {
            f->needsArgList = true;
            if (IsSetterFunc(g, f)) E("claimArg(%s, MYAL, &%s, &AL);", S(first + i), OwnerList());
        }
        else if (bits == 8) {
            f->needsArgList = true;
            x->argsTravel++;
            ES(xTryTakeStmt(x, S(first + i), fcFmt(g->c, "takeArg(%s, &%s, &AL);", S(first + i), OwnerList())));
            Check();
        }
        else if (bits == 5) {
            f->needsArgList = true;
            E("if (takeAlive(%s)) takeArg(%s, &%s, &AL);", S(first + i), S(first + i), OwnerList());
            Check();
        }
        else if (bits == 1 || bits == 2) {
            f->needsArgList = true;
            E("%s = copyArg(%s, %s, &%s, &AL);", S(first + i), S(first + i), bits == 2 ? "true" : "false", OwnerList());
            Check();
        }
    }
    if ((g->usesTryDepth || g->usesThreads) && x->argsTravel > 0) ES("g_argIn = &AL;");
    else if (g->usesThreads) ES("g_argIn = NULL;");
}
#define ArgsBefore(first, argc, mask) xArgsBefore(x, (first), (argc), (mask))
/* An argument of a typed native in C: the C number of the slot when its type proves it, else the lenient conversion of its Value. */
static const char* xNativeArgOf(FgSC* x, int k, const char* cType) {
    if (IsScalar(k)) {
        int sk = K(k);
        const char* sh = sk == KindFloat ? SF(k) : sk == KindBool ? SB(k) : sk == KindWord ? SW(k) : SN(k);
        return streq0(cType, "bool") ? fcFmt(g->c, "FIRE_TRUTH(%s)", sh) : fcFmt(g->c, "(%s)%s", cType, sh);
    }
    if (streq0(cType, "Real")) {
        if (K(k) == KindFloat && IsScalar(k)) return SF(k);
        if (NarrowInt(k) && IsScalar(k)) return fcFmt(g->c, "(Real)%s", SN(k));
        if (BK(k) == KindFloat) return fcFmt(g->c, "%s.f", VR(k));
        if (BK(k) == KindInt) return fcFmt(g->c, "(Real)%s.i", VR(k));
        return fcFmt(g->c, "FIRE_NATR(%s)", VR(k));
    }
    if (streq0(cType, "bool")) {
        if (K(k) == KindBool) return SB(k);
        return fcFmt(g->c, "FIRE_TRUTH(%s.i)", VR(k));
    }
    if (NarrowInt(k) && IsScalar(k)) return fcFmt(g->c, "(%s)%s", cType, SN(k));
    if (BK(k) == KindInt || BK(k) == KindBool) return fcFmt(g->c, "(%s)%s.i", cType, VR(k));
    return fcFmt(g->c, "(%s)FIRE_NATI(%s)", cType, VR(k));
}
static bool xProvenCArgs(FgSC* x, const FgCAbi* abi, int first, int argc) {
    int i;
    for (i = 0; i < argc; i++) {
        int k = first + i, type = abi->paramType[i], unit;
        bool proven;
        if (type == 0) continue;
        unit = UnitOfType(type);
        switch (KindOfType(type)) {
            case KindInt: proven = NarrowInt(k) && U(k) == unit; break;
            case KindFloat: proven = (K(k) == KindFloat || NarrowInt(k)) && U(k) == unit; break;
            default: proven = K(k) == KindWord; break;
        }
        if (!proven || abi->paramDemand[i]) return false;
    }
    return true;
}
/* (behind the check of an argument at the call; one that was resumed: the parameter has the default of its type, SPEC 7.5) */
static void xCheckZero(FgSC* x, int k, int type, const FgCAbi* abi, const FcConst* zero) {
    const char* label;
    const char* number;
    if (!g->usesExceptions || !sb) return;
    if (abi->leaves) { ES(StubTest(g, StubLabel(g, f, st, locals, NULL, NULL))); return; }   /* (a setter: the assignment has failed) */
    number = ResumeOn ? StubNumber(g, zero) : "0";
    label = StubLabel(g, f, st, locals, "b", "");
    if (ResumeOn && g->stepStubs) ((FgStub*)g->stepStubs->items[g->stepStubs->count - 1])->post = IsScalar(k) ? fcFmt(g->c, "%s = %s;", ScalarName(g, f, st, k), number)
        : fcFmt(g->c, "%s = %s;", SlotName(g, st->region, k), ScalarValueOf(g, KindOfType(type), UnitOfType(type), number));
    ES(StubTest(g, label));
}
static FcList* xCAbiArgs(FgSC* x, const FgCAbi* abi, int first, int argc) {
    FcList* result = fcListNew(g->c);
    int i, pass;
    /* (three passes: CAbiWrapper) */
    for (pass = 0; pass < 3; pass++) for (i = 0; i < argc; i++) {
        int k = first + i, type = abi->paramType[i], kind, unit;
        bool proven;
        if (type == 0) { if (pass == 2) fcListAdd(g->c, result, (void*)S(k)); continue; }
        kind = KindOfType(type);
        unit = UnitOfType(type);
        switch (kind) {
            case KindInt: proven = NarrowInt(k) && U(k) == unit; break;
            case KindFloat: proven = (K(k) == KindFloat || NarrowInt(k)) && U(k) == unit; break;
            case KindBool: proven = K(k) == KindBool; break;
            default: proven = K(k) == KindWord; break;
        }
        if (!proven) {
            if (pass == 1 && abi->paramDemand[i]) {
                E("%s = %s;", S(k), AdaptUnitCall(g, S(k), abi->paramDemand[i]));
                xCheckZero(x, k, type, abi, abi->paramZero[i]);
            }
            if (pass == (abi->paramDemand[i] ? 1 : 0) && abi->paramWidth[i]) {
                E("%s = paramWidth(%s, %d);", S(k), S(k), abi->paramWidth[i]);
                if (abi->paramDemand[i] && kind == KindInt && ResumeOn) xCheckZero(x, k, type, abi, abi->paramZero[i]);
                if (abi->paramDemand[i] && kind == KindInt) E("%s = %s;", S(k), AdaptUnitCall(g, S(k), abi->paramDemand[i]));   /* (a word that became an int) */
                xCheckZero(x, k, type, abi, abi->paramZero[i]);
            }
            if (pass < 2) continue;
            SetScalar(k, type, CNumberOf(g, type, fcFmt(g->c, "(%s)", GuardKindCall(g, S(k), CDeclared(type), abi->paramWhat[i]))));
            xCheckZero(x, k, type, abi, abi->paramZero[i]);
        }
        if (pass == 2) fcListAdd(g->c, result, (void*)(kind == KindFloat ? SF(k) : kind == KindWord ? SW(k) : kind == KindBool ? SB(k) : SN(k)));
    }
    return result;
}
static void xArgsAfter(FgSC* x, int argc, int64_t mask, const char* result) {
    int i;
    if (x->argsTravel == 0) { x->argsTravel = -1; return; }
    x->argsTravel = -1;
    for (i = 0; i < (argc < 16 ? argc : 16); i++) {
        int bits = (int)((mask >> (4 * i)) & 15);
        if (bits == 1 || bits == 2 || bits == 4 || bits == 5 || bits == 6 || bits == 7 || bits == 8) { E("finishArgs(%s, &AL);", result); return; }
    }
}
#define ArgsAfter(argc, mask, result) xArgsAfter(x, (argc), (mask), (result))

/* A typed array stored in a variable: its state into C helpers (Flow.Arrays) */
static void xKnowArray(FgSC* x, const char* v, int slot) {
    int code, elem;
    const char** arr;
    xForgetArray(x, v);
    if (g->program->optimize != 0 || DebugBuild || !AliasOn(g, f) || st->region || !(v[0] == 'P' || v[0] == 'B')) return;
    code = ArrSlot(slot);
    if (code == 0) return;
    elem = fgAeTypeOf(code);
    if (ArrElemKind(elem) == KindUnknown) return;
    fcDictPut(f->scalars, fcFmt(g->c, "%s_ok", v), (void*)"bool");
    fcDictPut(f->scalars, fcFmt(g->c, "%s_a", v), (void*)"Arr*");
    fcDictPut(f->scalars, fcFmt(g->c, "%s_len", v), (void*)"FireLen");
    fcDictPut(f->scalars, fcFmt(g->c, "%s_d", v), (void*)"void*");
    if (g->usesThreads) { fcDictPut(f->scalars, fcFmt(g->c, "%s_dom", v), (void*)"bool"); fcDictPut(f->scalars, fcFmt(g->c, "%s_seen", v), (void*)"uint32_t"); }
    fgSetKnownArrayElem(g, f, v, elem);
    ES(ArrayCheckText(g, v, elem));
    arr = (const char**)fgFlowAlloc(g, sizeof(char*) * (size_t)(st->arrayCount + 2));
    if (st->arrayCount) memcpy(arr, st->arrays, sizeof(char*) * (size_t)st->arrayCount);
    arr[st->arrayCount] = v;
    st->arrays = arr; st->arrayCount++;
}
/* the variable a slot is an alias of, when the state of its typed array (of this element) is known */
static const char* xKnownArray(FgSC* x, int k, int elem) {
    const char* av;
    return k >= 0 && k < 64 && (av = st->alias[k]) != NULL && fgFlowHasArray(st, av) && fgAeTypeOf(ArrSlot(k)) == elem ? av : NULL;
}
