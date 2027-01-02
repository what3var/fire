/* fire VM in C: the interpreter. It runs the bytecode of a loaded program (vm_load.c) on the runtime of the native backend: every operation is the
 * function the generated C calls for it (add, divide, opEq, concat, print, newObject, leave, claimToList, throwValue, resumeThrow, arrayGet, ...), the
 * frames, the scopes with their dynamic slots (BYTECODE 3) and the dispatch by name are the VM's own (vm_core.c). What each opcode does is
 * in docs/spec/BYTECODE.md; the generator (forge/gen/) says which function of the runtime does it.
 *
 * Exceptions: the runtime runs a catch block on top of the throw site (a callback, Handler.fn); here the callback runs the catch block in a nested run of
 * the interpreter on a pseudo frame of the function that owns the try. Leaving the catch (its scope ends, the jump behind the try), `return` in it and
 * `resume` set the runtime's unwinding state (exitJump, exitReturn, resumeThrow) - the interpreter then unwinds its frames to the frame of the target, like
 * the generated code returns through its functions. A `finally` runs on the operand stack (a payload and the kind of completion under it;
 * EndFinally goes on with it). A handler at the bottom of every script catches what nothing else catches: the script ends there, its process does not. */

#define U16(p) ((uint32_t)(p)[0] | ((uint32_t)(p)[1] << 8))
#define SYNC() do { fr->ip = ip; vm->sp = (uint32_t)(sp - st); } while (0)
#define RELOAD() do { fr = &vm->frames[vm->nframes - 1]; ip = fr->ip; sp = st + vm->sp; } while (0)
#define ENTER() do { fr++; ip = fr->ip; sp = st + vm->sp; } while (0)   /* (into the frame vmPushQuick made) */
#define CHECK() do { if (FIRE_UNLIKELY(g_unwind.active)) goto unwind; } while (0)
/* An operation throws: the frames unwind - or, resumed, its place knows what it gives (`unwind:`, vmResumedPlace). An operation without a place (a program file from
 * before the feature level Resumes): `undefined` in the place of its `n` operands; a check without one (`goto checked`): what it checked stays. */
#define RAISE(n, error) { Value r_ = (error); if (g_unwind.active) goto unwind; vmForgetCall(vm); sp -= (n); vm->sp = (uint32_t)(sp - st); PUSH(r_); adopt(r_, &fr->scope->temp); continue; }
#define PUSH(v) (*sp++ = (v))
#define POP() (*--sp)
#define KNAME(i) (fr->chunk->kname[(i)])
/* The dispatch. With GCC and Clang the end of a frequent instruction jumps at once to the next one through a table of labels (VM_OP makes the label, VM_HOT names them all, NEXT
 * jumps): the processor sees a jump of its own behind every instruction and predicts it by what usually follows there, and no range check is left. Every other instruction
 * goes through the `switch`, and so does everything with another compiler (or with FIRE_VM_SWITCH). NEXT is only for the end of an instruction, where `break` would be. */
#if (defined(__GNUC__) || defined(__clang__)) && !defined(__TINYC__) && !defined(FIRE_VM_SWITCH)
#define VM_LABELS 1
#define VM_OP(name) case OP_##name: L_##name:
#define VM_FU(name) case FU_##name: F_##name:
#define NEXT do { if (FIRE_UNLIKELY(g_vmLook.any)) goto next; op = *ip++; goto *labels[op]; } while (0)
#else
#define VM_OP(name) case OP_##name:
#define VM_FU(name) case FU_##name:
#define NEXT goto next
#endif
#define VM_HOT(X) X(LoadConst) X(Pop) X(Dup) X(LoadLocal) X(StoreLocal) X(StoreLocalPop) X(LoadGlobal) X(StoreGlobalPop) X(DeclareLocal) X(Add) X(Sub) X(Mul) X(Div) X(Mod) \
    X(Lt) X(LtEq) X(Gt) X(GtEq) X(Eq) X(NotEq) X(Jump) X(JumpIfFalse) X(EnterScope) X(ExitScope) X(ReleaseTemps) X(ClaimToScope) X(LoadThis) X(GetField) \
    X(Return) X(Call) X(CallMethod) X(CallStaticMethod) \
    X(ArrayGet) X(ArraySet) X(GuardLocal) X(GuardTop) X(SetField) X(SetFieldClaim) X(ArithLocalConstPop) X(ArithGlobalConstPop) X(ForeachNext) X(ForeachItem) \
    X(CheckUnit) X(IsOfType) X(BitAnd) X(BitOr) X(BitXor) X(ClaimToArray)
/* A plain number: the kind alone, no unit, no enum, no width of its own - the first eight bytes of the Value as one number (a big-endian machine: field by field). */
#if defined(__GNUC__) && !defined(__TINYC__) && defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__ && UINTPTR_MAX > 0xFFFFFFFFu
FIRE_ALWAYS_INLINE FIRE_FN bool vmPlain(const Value* v, uint8_t kind) { uint64_t h; memcpy(&h, v, sizeof h); return h == kind; }
#else
#define vmPlain(v, k) ((v)->kind == (k) && (v)->unit == 0 && ((v)->wide | (v)->reserved) == 0)
#endif
#define VM_INT(v) FIRE_LIKELY(vmPlain((v), K_Int))
#define VM_FLOAT(v) vmPlain((v), K_Float)
/* May the value have an owner at all (ownedOf): an object, an array, a buffer, a lambda? */
#define VM_OWNABLE(v) (((((1u << K_Class) | (1u << K_Array) | (1u << K_Buffer) | (1u << K_Lambda)) >> (v).kind) & 1u) != 0)
/* ... or a count (isRef): neither is a value that is just copied */
#define VM_COUNTED(v) (((((1u << K_Class) | (1u << K_Array) | (1u << K_Buffer) | (1u << K_Lambda) | (1u << K_String)) >> (v).kind) & 1u) != 0)
#define VM_INTS() (VM_INT(sp - 1) && VM_INT(sp - 2))
#define VM_FLOATS2() (VM_FLOAT(sp - 1) && VM_FLOAT(sp - 2))
#define PERF (prog->mode == 2)

enum { FIN_K_NORMAL = 0, FIN_K_THROW = 1, FIN_K_RETURN = 2, FIN_K_JUMP = 3, FIN_K_LEAVE = 4 };
/* A safe point (CppGenerator: a jump back is one with threads - pollLoop): the other threads get the GIL now and then, the main program serves its queue,
 * leave/terminate start here. `len`: the size of the jump instruction (its address is ip - len). */
#define VM_LOOP_POINT(to, len) do { if ((to) <= (uint32_t)(ip - (len) - fr->chunk->code)) { SYNC(); if (FIRE_UNLIKELY(pollLoop())) goto unwind; } } while (0)

static FIRE_NOINLINE void vmIcMake(VmChunk* c, VmProgram* p) {
    uint32_t* cls = (uint32_t*)vmAlloc(&p->arena, (c->ncode + 1) * sizeof(uint32_t));
    c->icPtr = (void**)vmAlloc(&p->arena, (c->ncode + 1) * sizeof(void*));
    memset(cls, 0xFF, (c->ncode + 1) * sizeof(uint32_t));
    c->icCls = cls;
}
FIRE_ALWAYS_INLINE FIRE_FN void* vmIc(VmChunk* c, const uint8_t* at, uint32_t cls, VmProgram* p, bool* hit) {
    uint32_t off = (uint32_t)(at - c->code);
    if (FIRE_UNLIKELY(!c->icCls)) vmIcMake(c, p);
    *hit = c->icCls[off] == cls;
    return c->icPtr[off];
}
#define VM_IC_FROZEN ((uintptr_t)2)   /* (on the pointer to a VmFieldInfo: a field of a frozen class - the place writes only an object that is being made) */
#define VM_IC_INDEXES 0x10000   /* a store into a field keeps the field's index (below it: an object has at most 65535 fields) or a pointer to its VmFieldInfo */
static void vmIcSet(VmChunk* c, const uint8_t* at, uint32_t cls, void* v) { uint32_t off = (uint32_t)(at - c->code); c->icCls[off] = cls; c->icPtr[off] = v; }

/* ---- `foreach` by an index (SPEC 8.5: arrays, classes with `[RawList]`) ----
 * Where the array and the count of an object of the class `c` are, when `foreach` may read them itself: the slot of the array << 16 | the slot of the count
 * (0xFFFF: all elements); -1: a class that is not `raw` or one of its subclasses, or a subclass with a GetEnumerator or an operator[] of its own. */
static intptr_t vmRawPlace(VmProgram* p, VmClass* c, const char* raw, const char* items, const char* count) {
    VmClass* k;
    uint32_t i, o;
    int32_t at, n;
    const char* enumerate = vmName(p, "GetEnumerator");
    const char* index = vmName(p, "GetIndex");
    for (k = c; k && k->name != raw; k = k->base)
        for (i = 0; i < k->nmethods; i++)
            if (k->methods[i].name == enumerate || k->methods[i].name == index)
                for (o = 0; o < k->methods[i].nov; o++)
                    if (!k->methods[i].ov[o]->isStatic && k->methods[i].ov[o]->nparams == (k->methods[i].name == index ? 1 : 0)) return -1;
    if (!k) return -1;
    at = vmFieldIndex(k, items);
    n = count ? vmFieldIndex(k, count) : 0xFFFF;
    return at < 0 || n < 0 || at >= 0xFFFF ? -1 : ((intptr_t)at << 16) | (intptr_t)n;
}

static FIRE_COLD Value vmMethodNotFound(VmClass* c, const char* name, int argc) {
    char text[400];
    char ar[200];
    VmClass* k;
    size_t at = 0;
    int seen[64], ns = 0, i, lo;
    bool exists = false;
    for (k = c; k; k = k->base) {
        uint32_t m, o;
        for (m = 0; m < k->nmethods; m++) if (k->methods[m].name == name) {
            exists = true;
            for (o = 0; o < k->methods[m].nov && ns < 64; o++) {
                int a = k->methods[m].ov[o]->nparams, j;
                bool dup = false;
                for (j = 0; j < ns; j++) if (seen[j] == a) dup = true;
                if (!dup) seen[ns++] = a;
            }
        }
    }
    if (!exists && argc > 0 && !strcmp(name, "resume")) for (k = c; k; k = k->base) if (!strcmp(k->name, "Exception")) return fireError("ArgumentException", FIRE_RESUME_ARGUMENT);
    if (!exists) { snprintf(text, sizeof text, "Method '%s' not found on '%s'.", name, c->name); return fireError("MissingMemberException", text); }
    ar[0] = 0;
    for (lo = -1;;) {   /* (ascending) */
        int next = 0x7FFFFFFF;
        for (i = 0; i < ns; i++) if (seen[i] > lo && seen[i] < next) next = seen[i];
        if (next == 0x7FFFFFFF) break;
        at += (size_t)snprintf(ar + at, sizeof ar - at, "%s%d", at ? ", " : "", next);
        lo = next;
        if (at >= sizeof ar) break;
    }
    snprintf(text, sizeof text, "Method '%s' on '%s' has no overload with %d argument(s) (available: %s argument(s)).", name, c->name, argc, ar);
    return fireError("ArgumentException", text);
}
static FIRE_COLD Value vmCtorNotFound(VmClass* c, int argc) {
    char text[400], ar[200];
    size_t at = 0;
    int lo = -1;
    ar[0] = 0;
    for (;;) {
        int next = 0x7FFFFFFF;
        uint32_t i;
        for (i = 0; i < c->nctors; i++) if (c->ctors[i].arity > lo && c->ctors[i].arity < next) next = c->ctors[i].arity;
        if (next == 0x7FFFFFFF) break;
        at += (size_t)snprintf(ar + at, sizeof ar - at, "%s%d", at ? ", " : "", next);
        lo = next;
        if (at >= sizeof ar) break;
    }
    snprintf(text, sizeof text, "Class '%s' has no constructor with %d argument(s) (available: %s argument(s)).", c->name, argc, ar);
    return fireError("ArgumentException", text);
}
static FIRE_COLD Value vmAccessDenied(const char* what, const char* name, VmClass* declaring, uint8_t access, const char* tail) {
    char text[400];
    snprintf(text, sizeof text, "%s '%s' of '%s' is %s and cannot be %s from here.", what, name, declaring->name, vmAccessName(access), tail);
    return accessDenied(text);
}

/* GuardLocal/GuardTop: a value going into a declaration int/float/bool/string (DeclaredKind) - the runtime's guardSlot does the conversion and the
 * exception. True when it threw. */
static const fire_char16 g_vmUnitlessD[] = {117, 110, 105, 116, 108, 101, 115, 115, 0};
static const Str g_vmUnitless = {{IMMORTAL, R_Str}, 8, g_vmUnitlessD};
static const uint8_t g_vmGuardKinds[] = { K_Bool, K_Int, K_Float, K_Char, K_String, K_Word };
/* ... does the value go in as it is? (vmGuard then does nothing) */
FIRE_ALWAYS_INLINE FIRE_FN bool vmGuardFits(const Value* v, uint32_t required) {
    uint32_t tag = (required & 0x1F);
    uint8_t kind;
    if (tag == 0 || tag > 6) return true;
    kind = g_vmGuardKinds[tag - 1];
    if (v->kind == K_Undefined) return !(required & 0x20);
    if (v->kind != kind) return false;
    if (kind == K_String) return true;
    /* (a plain `int` with `#intwidth 32`/`16` holds the program's int: one that keeps a wider width must fit; 0x40: it keeps its width) */
    return (!(required & 0x80) || v->unit == 0) && (kind != K_Int || (v->reserved == 0 && ((required & 0x40) || v->wide == 0)));
}
static bool vmGuard(Value* v, uint32_t required, const char* what, bool slot) {
    uint32_t tag = (required & 0x1F);
    uint8_t kind;
    if (vmGuardFits(v, required)) return false;
    kind = g_vmGuardKinds[tag - 1];
    if (kind == K_String) {
        {   /* (a slot holds a count of the text: the old value lets go of it) */
            Value old = *v;
            Value t = guardStr(*v);
            if (g_unwind.active) return true;   /* (ToString() threw: the slot keeps what it held - the text it may have made is the pool's) */
            *v = t;
            if (slot) { retain(t); release(old); }
            return false;
        }
    }
    return guardSlot(v, kind, (uint8_t)(((required & 0x80) ? 1 : 0) | ((required & 0x20) ? 2 : 0) | (kind == K_Int && !(required & 0x40) ? 4 : 0)),
        what ? what : "A value", &g_vmUnitless);
}

static bool vmIsEnumerableHead(const char* t);
/* `x is of T` for a name of a class, an interface, an enum */
static bool vmIsOfName(Vm* vm, Value v, const char* t) {
    if (!strcmp(t, "bool")) return v.kind == K_Bool;
    if (!strcmp(t, "int")) return v.kind == K_Int && v.reserved == 0;
    if (!strcmp(t, "float")) return v.kind == K_Float;
    if (!strcmp(t, "char")) return v.kind == K_Char;
    if (!strcmp(t, "word")) return v.kind == K_Word;
    if (!strcmp(t, "string")) return v.kind == K_String;
    if (!strcmp(t, "undefined")) return v.kind == K_Undefined;
    /* (`is of class` is true for an object, an array and a buffer, as a declaration `class` takes them: DECISIONS Nachtrag 21.12.2026; not a string,
     * not a lambda) */
    if (!strcmp(t, "class")) return v.kind == K_Class || v.kind == K_Array || v.kind == K_Buffer;
    if (!strcmp(t, "lambda")) return v.kind == K_Lambda;
    if (v.kind == K_Int && v.reserved) { const FireEnum* e = enumOf(v); return e && !strcmp(e->name, t); }
    /* (an array, a buffer, a string is an IEnumerable and an IReadOnlyList - TYPING 4.8: of its element type, `char` for a string; the type argument:
     * vmObjFitsTText) */
    if ((v.kind == K_Array || v.kind == K_Buffer || v.kind == K_String) && vmIsEnumerableHead(t)) return true;
    if (v.kind != K_Class) return false;
    if (!strcmp(t, "Exception")) return fire_isExceptionObj(asObj(v));
    {
        VmClass* c = vmClassOfValue(vm, v);
        char plain[160];
        const char* lt = strchr(t, '<');
        if (!c) return false;
        if (vmClassIs(c, t)) return true;
        if (lt) {   /* `List<int>`: the class by its name, or its plain name (the type arguments: vmObjFitsTText) */
            size_t n = (size_t)(lt - t);
            int commas = 1, depth = 0;
            const char* q;
            for (q = lt + 1; *q; q++) { if (*q == '<') depth++; else if (*q == '>') depth--; else if (*q == ',' && depth == 0) commas++; }
            if (n + 8 < sizeof plain) {
                memcpy(plain, t, n); plain[n] = 0;
                if (vmClassIs(c, vmName(vm->prog, plain))) return true;
                snprintf(plain + n, sizeof plain - n, "`%d", commas);
                if (vmClassIs(c, plain)) return true;
            }
        }
    }
    return false;
}

/* `x!int[]`, `x!Circle[][]` (OpCode.CastTo of a name with "[]", SPEC 6): arrCastFits of the runtime with the VM's `is of` for an element of a class,
 * an interface or an enum. False: the ArgumentException is set. */
#ifndef FIRE_TLS_STRUCT   /* (else a part of g_vmTls: vm.h) */
static FIRE_TLS const char* g_vmCastElem;
#endif
/* (CheckLambdaTypes: the class `a` is `b` or derives from it / implements it) */
static bool vmLamTypeIsOf(void* ctx, const char* a, const char* b) { return vmTypeTextIsOf((Vm*)ctx, a, b); }
/* (a `lambda<T>` parameter, `t:$k@Class` / `t:$k@`: the type argument of the running code - DECISIONS Nachtrag 21.12.2026 (5)) */
static const char* vmBareTArg(Vm* vm, const char* t);
typedef struct VmLamT { Vm* vm; Value self; TArgs ctargs; char buf[200]; } VmLamT;
static const char* vmWantedTypeArg(Vm* vm, const char* w, size_t n, Value self, TArgs ctargs, char* buf, size_t cap);
static const char* vmLamTRes(void* rctx, const char* token, size_t n, const char* const** isA) {
    VmLamT* r = (VmLamT*)rctx;
    const char* got;
    const char* at = (const char*)memchr(token, '@', n);
    (void)isA;
    got = vmWantedTypeArg(r->vm, token, n, r->self, r->ctargs, r->buf, sizeof r->buf);
    /* (an object of the raw form - `new Box()`, `new Box<any>()` - has no type argument: `any`; a call whose type arguments are not known is not checked) */
    if (got) return vmBareTArg(r->vm, got);   /* (a lambda type knows no `defined`) */
    /* (`$0@$array`, the element type of the array of `class extends T[]`: an array that carries none at run time - an `any a[]`, a literal no
     * declaration has typed - is not checked here; the lambda checks what it is called with) */
    if (at && (size_t)(token + n - at - 1) == 6 && memcmp(at + 1, "$array", 6) == 0) return NULL;
    return at && at + 1 < token + n ? "any" : NULL;
}
static bool vmCastElemIsOf(Value v) { return vmIsOfName(g_vmCur, v, g_vmCastElem); }
static bool vmArrayCast(Value v, const char* t) {
    char elem[200], plain[200];
    size_t n = strlen(t);
    int rank = 0;
    bool ok;
    const char* saved = g_vmCastElem;
    while (n >= 2 && t[n - 1] == ']' && t[n - 2] == '[') { n -= 2; rank++; }
    if (n >= sizeof elem) n = sizeof elem - 1;
    memcpy(elem, t, n);
    elem[n] = 0;
    vmPlainName(elem, plain, sizeof plain);
    g_vmCastElem = !strncmp(elem, "frozen ", 7) ? elem + 7 : elem;
    ok = arrCastFits(v, elem, plain, rank, vmCastElemIsOf, 1);
    if (!ok) arrCastFailed(v, elem, t, rank, vmCastElemIsOf);
    g_vmCastElem = saved;
    return ok;
}

/* an array for the overload parameter of the type `t` ("int[]", "Geo.Dog[][]" - the compiler's OverloadSigOf): ovArrayScore with the VM's `is of` */
static int vmOvArray(Vm* vm, Value v, const char* t) {
    char elem[200], plain[200];
    size_t n = strlen(t);
    int rank = 0, score;
    uint32_t unit = 0;
    const char* saved = g_vmCastElem;
    Vm* savedVm = g_vmCur;
    while (n >= 2 && t[n - 1] == ']' && t[n - 2] == '[') { n -= 2; rank++; }
    if (n >= sizeof elem) n = sizeof elem - 1;
    memcpy(elem, t, n);
    elem[n] = 0;
    {   /* (an array of numbers with a unit, "float:m[]": the unit apart) */
        char* colon = (!strncmp(elem, "frozen ", 7) || !strncmp(elem, "int", 3) || !strncmp(elem, "float", 5)) ? strchr(elem, ':') : NULL;
        vmPlainName(elem, plain, sizeof plain);
        if (colon) { *colon = 0; unit = vmUnitOfName(vm, colon + 1); }
        if (colon && strlen(t) - 2 < sizeof plain) { size_t pn = strlen(t) - 2; memcpy(plain, t, pn); plain[pn] = 0; }   /* (the type of its elements: "float:m[]") */
    }
    g_vmCastElem = !strncmp(elem, "frozen ", 7) ? elem + 7 : elem;
    g_vmCur = vm;
    score = ovArrayScoreU(v, elem, plain, rank, vmCastElemIsOf, unit);
    g_vmCastElem = saved;
    g_vmCur = savedVm;
    return score;
}

/* `x is of int[8][]`, `x is of Dog[]` (OpCode.IsOfType of a name with "[]"): the test of vmArrayCast, without the exception */
static bool vmArrayIsOf(Value v, const char* t) {
    char elem[200], plain[200];
    size_t n = strlen(t);
    int rank = 0;
    bool ok;
    const char* saved = g_vmCastElem;
    while (n >= 2 && t[n - 1] == ']' && t[n - 2] == '[') { n -= 2; rank++; }
    if (n >= sizeof elem) n = sizeof elem - 1;
    memcpy(elem, t, n);
    elem[n] = 0;
    vmPlainName(elem, plain, sizeof plain);
    g_vmCastElem = !strncmp(elem, "frozen ", 7) ? elem + 7 : elem;
    ok = arrCastFits(v, elem, plain, rank, vmCastElemIsOf, 1);
    g_vmCastElem = saved;
    return ok;
}

/* DeclaredType (a declaration with a class, an interface or a type parameter: GuardTopType/GuardLocalType, FieldInfo.RequiredType, an overload `g:...`):
 * the text for messages up to \x01, then `@k@Class` \x03 for the k-th type parameter of a class (`@k@` of the call), then the alternatives (`|`) of
 * conditions (`&`, `in:` before a unit); \x04 in front: `defined`; \x05 behind: the type arguments of a generic class (`Bag<int> b`, DECISIONS D10:
 * separated by \x06, `$k@Class` for a type parameter of the code around, "" for one that is not known). */
typedef struct VmSpec { const char* text; char display[160]; bool nonNull; bool mayUndef; int typeParam; char owner[160]; const char* alts; const char* targs; struct VmSpec* next;
    const char* okTArg; uint32_t okCls;   /* (a type parameter: the type argument and the class - or the kind of a plain value - that passed last) */
    uint32_t* ok; uint32_t nok; } VmSpec;   /* ok: a bit per class id whose objects fitted `alts` (vmSpecHas; nok: its words), made when the first one did */
/* the specs made so far, by the address of their text (an interned one) */
#define VM_SPEC_BUCKETS 256
static VmSpec* g_vmSpecs[VM_SPEC_BUCKETS];
static void vmArgMemoForget(void);
static void vmSpecsReset(void) { memset(g_vmSpecs, 0, sizeof g_vmSpecs); vmArgMemoForget(); vmMembersForget(); }
/* What an object is depends on its class alone: did an object of the class `cls` fit the alternatives of the spec? (Under the GIL, as the inline caches; a table
 * that grew stays in the arena, a class id is never given twice while a program runs.) */
static bool vmSpecHas(const VmSpec* sp, uint32_t cls) { return (cls >> 5) < sp->nok && ((sp->ok[cls >> 5] >> (cls & 31)) & 1u); }
static void vmSpecNote(Vm* vm, VmSpec* sp, uint32_t cls) {
    if ((cls >> 5) >= sp->nok) {
        uint32_t n = ((g_classDescCount > cls ? g_classDescCount : cls + 1) + 31) >> 5;
        uint32_t* ok = (uint32_t*)vmAlloc(&vm->prog->arena, n * sizeof(uint32_t));
        if (sp->nok) memcpy(ok, sp->ok, sp->nok * sizeof(uint32_t));
        sp->ok = ok;
        sp->nok = n;
    }
    sp->ok[cls >> 5] |= 1u << (cls & 31);
}
/* (a fire plugin came: what was found for a class is asked again) */
static void vmSpecsForget(void) {
    int i;
    VmSpec* sp;
    for (i = 0; i < VM_SPEC_BUCKETS; i++) for (sp = g_vmSpecs[i]; sp; sp = sp->next) { sp->okTArg = NULL; if (sp->nok) memset(sp->ok, 0, sp->nok * sizeof(uint32_t)); }
    vmArgMemoForget();
    vmMembersForget();
}
static VmSpec* vmSpec(Vm* vm, const char* text) {
    VmSpec* sp;
    const char* t = text;
    const char* end;
    size_t n;
    VmSpec** bucket = &g_vmSpecs[(((uintptr_t)text >> 3) ^ ((uintptr_t)text >> 11)) & (VM_SPEC_BUCKETS - 1)];
    for (sp = *bucket; sp; sp = sp->next) if (sp->text == text) return sp;
    sp = (VmSpec*)vmAlloc(&vm->prog->arena, sizeof(VmSpec));
    sp->text = text;
    sp->typeParam = -1;
    if (*t == '\x04') { sp->nonNull = true; t++; }
    if (*t == '\x0e') { sp->mayUndef = true; t++; }   /* (`undefined T x`) */
    end = strchr(t, '\x01');
    n = end ? (size_t)(end - t) : strlen(t);
    if (n >= sizeof sp->display) n = sizeof sp->display - 1;
    memcpy(sp->display, t, n);
    sp->display[n] = 0;
    t = end ? end + 1 : t + n;
    if (*t == '@') {
        const char* at = strchr(t + 1, '@');
        const char* pe = strchr(t, '\x03');
        sp->typeParam = atoi(t + 1);
        if (at && pe && at < pe) { size_t k = (size_t)(pe - at - 1); if (k >= sizeof sp->owner) k = sizeof sp->owner - 1; memcpy(sp->owner, at + 1, k); sp->owner[k] = 0; }
        t = pe ? pe + 1 : t + strlen(t);
    }
    {   /* (the alternatives, without the type arguments behind \x05) */
        const char* ta = strchr(t, '\x05');
        const char* ek = strchr(t, '\x02');   /* (an enum's key behind its name: ArrayOfTypeArg) */
        if (ek && (!ta || ek < ta)) ta = ek;
        sp->alts = ta ? vmIntern(vm->prog, t, (size_t)(ta - t)) : t;
        sp->targs = ta && *ta == '\x05' ? ta + 1 : NULL;
    }
    sp->next = *bucket;
    *bucket = sp;
    return sp;
}
/* does a value hold one condition (`name`, `in:unit`, `lambda/n`, `int:mm`) of `len` bytes */
static bool vmHoldsArrayText(Vm* vm, Value v, const char* name);
/* a type argument without its `defined` ("!int" -> "int"): what a value of it is (NULL stays NULL) */
static const char* vmPlainTArg(const char* t) { return t && t[0] == '!' ? t + 1 : t; }
/* ... also without the `defined` of the elements of an array ("int![]" -> "int[]") */
static const char* vmBareTArg(Vm* vm, const char* t) {
    size_t n;
    char buf[1024];
    t = vmPlainTArg(t);
    n = t ? strlen(t) : 0;
    if (!fireIsDefinedArrText(t, n) || n >= sizeof buf) return t;
    memcpy(buf, t, n - 3); memcpy(buf + n - 3, "[]", 2);   /* ("int~![]": "int~[]") */
    return vmIntern(vm->prog, buf, n - 1);
}
static bool vmHolds(Vm* vm, Value v, const char* c, size_t len) {
    char name[400];
    if (len && c[0] == '!') { if (v.kind == K_Undefined) return false; c++; len--; }
    if (len >= sizeof name) return true;
    memcpy(name, c, len);
    name[len] = 0;
    /* (a type argument that is an array type, "int[]", "Dog[][]" - DECISIONS Nachtrag 22.12.2026 (2)) */
    if (len > 2 && name[len - 1] == ']' && name[len - 2] == '[') return vmHoldsArrayText(vm, v, name);
    if (!strncmp(name, "in:", 3)) return (v.kind == K_Int || v.kind == K_Float) && unitCompatible(v.unit, vmUnitOfName(vm, name + 3));
    if (!strncmp(name, "lambda/", 7)) {   /* (a lambda type: the number of its parameters, and its types where the text carries them) */
        char types[400];
        const char* text = lamTArgDecode(name, types, sizeof types);
        return v.kind == K_Lambda && (int)lamOf(v)->nparams == atoi(name + 7) && (!text || lambdaTypesFit(v, text, vmLamTypeIsOf, vm, NULL, NULL));
    }
    {   /* (a number type argument: its kind and its width, "byte", "int[16]", "float:m" - the unit apart, vmUnitFitsTArg) */
        TNum num;
        if (targNumParse(name, len, &num)) return targNumHolds(v, &num);
    }
    if (!strcmp(name, "any") || !name[0]) return true;
    /* (a declaration `class` takes an object, an array and a buffer - TYPING 2; `is of class` the same: vmIsOfName) */
    return vmIsOfName(vm, v, name);
}
static bool vmHoldsAlts(Vm* vm, Value v, const char* alts) {
    const char* a = alts;
    if (!*a) return true;
    for (;;) {
        const char* bar = strchr(a, '|');
        const char* aend = bar ? bar : a + strlen(a);
        bool all = true;
        const char* c = a;
        while (c < aend && all) {
            const char* amp = (const char*)memchr(c, '&', (size_t)(aend - c));
            const char* cend = amp ? amp : aend;
            if (!vmHolds(vm, v, c, (size_t)(cend - c))) all = false;
            c = cend + 1;
        }
        if (all) return true;
        if (!bar) return false;
        a = bar + 1;
    }
}
/* ... of a spec: a class whose objects fitted once is asked no more (vmSpecHas) */
static bool vmFitsAlts(Vm* vm, Value v, VmSpec* sp) {
    if (v.kind != K_Class) return vmHoldsAlts(vm, v, sp->alts);
    if (vmSpecHas(sp, asObj(v)->cls)) return true;
    if (!vmHoldsAlts(vm, v, sp->alts)) return false;
    vmSpecNote(vm, sp, asObj(v)->cls);
    return true;
}
/* Does the value go through a declaration of the type `sp` as it is, decided without the text? Only for a type without a type parameter and without type
 * arguments: an object that lives and whose class fitted before, or `undefined` where it is allowed. (false: not known - vmGuardType decides) */
static bool vmSpecPasses(const VmSpec* sp, Value v) {
    if (v.kind == K_Undefined) return !sp->nonNull;
    return v.kind == K_Class && leafAlive(v) && vmSpecHas(sp, asObj(v)->cls);
}
/* ---- nested type texts (DECISIONS Nachtrag 19.12.2026 (3)): a type argument that is a generic type keeps its own type arguments, "List<int>",
 * "Dictionary<string,List<int>>" (`any` written where one is not known: "List<any>" is the raw form as "List" is); `$k`, `$k@Class`, `$k@` in them stand for
 * a type parameter of the code around (fcTypeTextSubst of the compiler, fireTArgCompose of the runtime: the same texts) ---- */
typedef struct VmTText { const char* head; size_t headLen; const char* arg[16]; size_t argLen[16]; int n; } VmTText;
/* "Name<a,b>" (len bytes) -> the head and the type arguments at the top level */
static void vmTTextSplit(const char* t, size_t len, VmTText* out) {
    const char* lt = (const char*)memchr(t, '<', len);
    const char* p;
    const char* start;
    int depth = 0;
    out->head = t; out->n = 0;
    out->headLen = lt ? (size_t)(lt - t) : len;
    if (!lt) return;
    for (p = start = lt + 1; p < t + len; p++) {
        if (*p == '<') depth++;
        else if (*p == '>') { if (depth == 0) break; depth--; }
        else if (*p == ',' && depth == 0) { if (out->n < 16) { out->arg[out->n] = start; out->argLen[out->n] = (size_t)(p - start); out->n++; } start = p + 1; }
    }
    if (out->n < 16) { out->arg[out->n] = start; out->argLen[out->n] = (size_t)(p - start); out->n++; }
}
/* a type parameter of the call inside a declared type argument, `List<List<T>> l`, where the call does not know its type argument: not checked, as in `List<T> l` (only in what a
 * declaration asks, vmSpecTArg; an object made with an unknown `T` is one of `any`) */
#define VM_TARG_OPEN "\x1f"
static bool g_vmOpenTArgs;   /* (vmSpecTArg: VM_TARG_OPEN for what the call does not know) */
static bool vmTTextIsOpen(const char* a, size_t n) { return n == 1 && a[0] == VM_TARG_OPEN[0]; }
static bool vmTTextIsAny(const char* a, size_t n) { return n == 0 || (n == 3 && !memcmp(a, "any", 3)); }
/* A lambda type with type parameters, `undefined lambda<T>` (feature level 12): "lambda/1/<its text with places>" and the type arguments for them in `<...>`
 * (BareTypeArgText). out + start .. end: with them known the text of the lambda type as the compiler writes it; one is `any` or not known: "lambda/1", its number of
 * parameters (or, where a declaration asks, what is not checked). */
static size_t vmLambdaFill(char* out, size_t start, size_t end, size_t cap) {
    Vm* vm = g_vmCur;
    VmTText x;
    LamPlace items[16];
    char head[500], tmpl[400], types[500];
    char* args;
    size_t pos;
    const char* s;
    int i;
    bool known = true;
    vmTTextSplit(out + start, end - start, &x);
    if (!vm || x.headLen >= sizeof head) return start;
    memcpy(head, out + start, x.headLen); head[x.headLen] = 0;
    args = (char*)malloc(end - start + 1);
    if (!args) outOfMemory();
    memcpy(args, out + start, end - start); args[end - start] = 0;
    for (i = 0; i < x.n; i++) {
        char* a = args + (x.arg[i] - (out + start));
        size_t n = x.argLen[i], hn;
        const char* name;
        VmTText of;
        uint32_t e;
        a[n] = 0;
        if (memchr(a, VM_TARG_OPEN[0], n) && g_vmOpenTArgs) { free(args); out[start] = VM_TARG_OPEN[0]; return start + 1; }
        if (vmTTextIsAny(a, n) || memchr(a, VM_TARG_OPEN[0], n)) { known = false; continue; }
        items[i].text = a; items[i].isA = NULL; items[i].kind = 'i';
        if (*a == '!') a++;
        vmTTextSplit(a, strlen(a), &of);
        hn = of.headLen;
        name = vmIntern(vm->prog, a, hn);
        if (vmClassNamed(vm->prog, name)) items[i].kind = 'c';
        else for (e = 0; e < g_enumCount; e++) if (!strcmp(g_enums[e].name, name)) { items[i].kind = 'e'; break; }
    }
    pos = start + (size_t)snprintf(out + start, cap - start, "lambda/%d", atoi(head + 7));
    if (known && lamTArgDecode(head, tmpl, sizeof tmpl) && lamTemplateFill(tmpl, items, (uint32_t)x.n, types, sizeof types) && pos + 1 + strlen(types) * 3 < cap) {
        out[pos++] = '/';
        for (s = types; *s; s++) {
            if ((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9')) out[pos++] = *s;
            else pos += (size_t)snprintf(out + pos, 4, "_%02X", (unsigned)(unsigned char)*s);
        }
    }
    free(args);
    return pos;
}
/* the text with `$k...` replaced by args[k] (NULL: `any`) into out (cap bytes); nested: `any` for one that is not known, "" at the top */
static size_t vmTTextSubstAt(const char* t, size_t len, const char* const* args, uint32_t nargs, bool nested, char* out, size_t pos, size_t cap) {
    size_t start;
    VmTText x;
    int i;
    if (len && (t[0] == '!' || t[0] == '?')) {
        /* (`defined T`: "!" before what T stands for, one "!" - nothing where it is not known; `undefined T`: that without its "!") */
        size_t at = pos, end = vmTTextSubstAt(t + 1, len - 1, args, nargs, nested, out, pos, cap);
        bool has = end > at && out[at] == '!';
        if (t[0] == '?') { if (has) { memmove(out + at, out + at + 1, end - at - 1); end--; } return end; }
        if (fireIsArrText(out + at, end - at)) {   /* (`defined T` of an `int[]`: the array whose elements are never undefined) */
            if (!fireCanDefineArrText(out + at, end - at) || end + 1 >= cap) return end;
            memcpy(out + end - 2, "![]", 3);
            return end + 1;
        }
        if (has || end == at || (end - at == 3 && !memcmp(out + at, "any", 3)) || out[at] == VM_TARG_OPEN[0] || end + 1 >= cap) return end;
        memmove(out + at + 1, out + at, end - at);
        out[at] = '!';
        return end + 1;
    }
    if (len && t[0] == '~') {   /* (`frozen Pair<T>[]`: the array type with the mark, fcTArgFrozen) */
        size_t at = pos, end = vmTTextSubstAt(t + 1, len - 1, args, nargs, nested, out, pos, cap), e;
        if (!fireIsArrText(out + at, end - at) || fireIsFrozenArrText(out + at, end - at) || end + 1 >= cap) return end;
        e = at + fireArrTextElem(out + at, end - at);
        memmove(out + e + 1, out + e, end - e);
        out[e] = '~';
        return end + 1;
    }
    if (len && t[0] == '[') {   /* (`T[]`: the array type of what T stands for, a plain one - fcTArgArray, fireTArgArray; an `any[]` is not told apart from any other array) */
        size_t end = vmTTextSubstAt(t + 1, len - 1, args, nargs, nested, out, pos, cap);
        if (end + 3 >= cap) return end;
        if (end == pos || (end - pos == 3 && !memcmp(out + pos, "any", 3)) || memchr(out + pos, VM_TARG_OPEN[0], end - pos)) {
            if (!g_vmOpenTArgs) return end;
            out[pos] = VM_TARG_OPEN[0];
            return pos + 1;
        }
        if (out[pos] == '!') { memmove(out + pos, out + pos + 1, end - pos - 1); end--; }
        if (fireIsDefinedArrText(out + pos, end - pos)) { memcpy(out + end - 3, "[]", 2); end--; }
        memcpy(out + end, "[]", 2);
        return end + 2;
    }
    if (len && t[0] == '$') {
        int k = atoi(t + 1);
        const char* a = k >= 0 && (uint32_t)k < nargs ? args[k] : NULL;
        if (!a || !a[0]) a = nested ? "any" : "";
        while (*a && pos + 1 < cap) out[pos++] = *a++;
        return pos;
    }
    vmTTextSplit(t, len, &x);
    start = pos;
    for (i = 0; i < (int)x.headLen && pos + 1 < cap; i++) out[pos++] = t[i];
    if (!x.n) return pos;
    if (pos + 1 < cap) out[pos++] = '<';
    for (i = 0; i < x.n; i++) {
        if (i && pos + 1 < cap) out[pos++] = ',';
        pos = vmTTextSubstAt(x.arg[i], x.argLen[i], args, nargs, true, out, pos, cap);
    }
    if (pos + 1 < cap) out[pos++] = '>';
    if (x.headLen > 7 && !memcmp(t, "lambda/", 7)) return vmLambdaFill(out, start, pos, cap);
    return pos;
}
/* the interned text of `t` (len bytes) with the type parameters replaced (NULL: `any`, the text "" at the top) */
static const char* vmTTextSubst(Vm* vm, const char* t, size_t len, const char* const* args, uint32_t nargs) {
    char buf[1024];
    size_t n;
    if (!memchr(t, '$', len)) return len ? vmIntern(vm->prog, t, len) : NULL;
    n = vmTTextSubstAt(t, len, args, nargs, false, buf, 0, sizeof buf);
    return n ? vmIntern(vm->prog, buf, n) : NULL;
}
/* the k-th text of a list separated by \x06 (baseTypeArgs are separate strings; the type arguments of an interface one string) */
static bool vmNthTArg(const char* list, int k, const char** at, size_t* len) {
    const char* s = list;
    int i;
    for (i = 0; i < k && s; i++) { s = strchr(s, '\x06'); if (s) s++; }
    if (!s) return false;
    { const char* e = strchr(s, '\x06'); *at = s; *len = e ? (size_t)(e - s) : strlen(s); }
    return true;
}
static bool vmNameIs(const char* name, const char* declaring) {
    char p[160];
    return name == declaring || !strcmp(name, declaring) || !strcmp(vmPlainName(name, p, sizeof p), declaring);
}
/* from a class and its type arguments (texts; an object's, or those of a type argument "List<int>"): the type argument (its text) that
 * the k-th type parameter of `declaring` - the class, a base class or an interface of its chain - stands for; NULL: `any` (the raw form, or not known).
 * reached: `declaring` is in the chain (a NULL then is the raw form). */
static const char* vmTypeArgFrom(Vm* vm, VmClass* c, const char* const* given, uint32_t ngiven, const char* declaring, int k, bool* reached) {
    const char* args[16];
    uint32_t n = 0, i;
    if (reached) *reached = false;
    for (n = 0; n < ngiven && n < 16; n++) args[n] = given[n];
    while (c) {
        const char* next[16];
        uint32_t m = 0;
        if (vmNameIs(c->name, declaring)) {
            if (reached) *reached = true;
            return (uint32_t)k < n && args[k] && args[k][0] ? args[k] : NULL;
        }
        for (i = 0; i < c->ninterfaces; i++)
            if (c->interfaces[i] && vmNameIs(c->interfaces[i], declaring)) {
                const char* at;
                size_t len;
                if (reached) *reached = true;
                if (!c->ifaceTArgs || !c->ifaceTArgs[i] || !vmNthTArg(c->ifaceTArgs[i], k, &at, &len)) return NULL;
                return vmTTextSubst(vm, at, len, args, n);
            }
        if (c->baseTypeArgs)
            for (i = 0; i < c->nbaseTypeArgs && i < 16; i++) {
                const char* t = c->baseTypeArgs[i];
                next[m++] = t && t[0] ? vmTTextSubst(vm, t, strlen(t), args, n) : NULL;
            }
        memcpy(args, next, m * sizeof(char*));
        n = m;
        c = c->base;
    }
    return NULL;
}
/* the type argument (its text) that the k-th type parameter of `declaring` stands for in this object (the type arguments of its
 * class, through the type arguments its class gives its base classes and its interfaces); NULL when it is not known (`any`). */
static const char* vmArrTArgOf(uint32_t ac);
static const char* vmTypeArgOfAt(Vm* vm, Value obj, const char* declaring, int k, bool* reached);
static const char* vmTypeArgOf(Vm* vm, Value obj, const char* declaring, int k) { return vmTypeArgOfAt(vm, obj, declaring, k, NULL); }
/* (reached: the object is of `declaring`, derives from it or implements it - a NULL then is the raw form, `any`) */
/* What the way through the base classes and interfaces gave (vmTypeArgFrom builds texts on it): kept for the last few questions. The answer depends on the class,
 * its type arguments and the question alone. (Under the GIL, as the inline caches.) */
#ifdef FIRE_VM_SMALL
#define VM_ARG_MEMOS 4
#else
#define VM_ARG_MEMOS 32
#endif
typedef struct VmArgMemo { const VmClass* c; const void* targs; const char* answer; char declaring[35]; uint8_t k; bool reached; } VmArgMemo;
static VmArgMemo g_vmArgMemo[VM_ARG_MEMOS];
static void vmArgMemoForget(void) { memset(g_vmArgMemo, 0, sizeof g_vmArgMemo); }
static const char* vmTypeArgOfAt(Vm* vm, Value obj, const char* declaring, int k, bool* reached) {
    VmClass* c = vmClassOfValue(vm, obj);
    const char* args[16];
    uint32_t n = 0;
    TArgs ta;
    if (reached) *reached = false;
    /* (`class extends T[]`, docs/spec/ARRAY_EXTENSIONS.md 4: the type parameter of the extension of arrays is the element type the array has for life -
     * of a buffer `byte` or `word`, of an `int[16] a[]` `int[16]`; an untyped array: not known, `any`.) */
    if ((obj.kind == K_Array || obj.kind == K_Buffer) && strcmp(declaring, "$array") == 0) {
        const char* name;
        if (reached) *reached = true;
        if (k != 0 || !leafAlive(obj)) return NULL;
        if (obj.kind == K_Buffer) return bufIsBytes(bufOf(obj)) ? "byte" : "word";
        if (!arrOf(obj)->typed) return NULL;
        /* (an array of a class, of arrays, of lambdas: the type argument its entry names - "Dog", "List<int>", "int[]", "lambda/1") */
        if (arrOf(obj)->typed->flags & TU_CLASS) return vmArrTArgOf(arrOf(obj)->typed->unit);
        if (arrOf(obj)->typed->flags & (TU_UNIT | TU_DIMONLY | TU_ANY)) {   /* (with the unit of its numbers: "float:m", "int:any") */
            char text[120];
            arrTypeText(text, sizeof text, arrOf(obj)->typed->elem, arrOf(obj)->typed->unit, arrOf(obj)->typed->flags);
            return vmName(vm->prog, text);
        }
        name = fireArrElemTypeArg(arrOf(obj)->typed);
        return name;
    }
    if (!c || !leafAlive(obj)) return NULL;
    ta = objTArgs(asObj(obj));
    /* (an object of the declaring class itself, as nearly always: its own type argument - without the way through its base classes) */
    if (c->name == declaring || !strcmp(c->name, declaring)) {
        const char* own = ta && (uint32_t)k < internedTArgsLen(ta) && k < 16 && ta[k] ? ta[k]->display : NULL;
        if (reached) *reached = true;
        return own && own[0] ? own : NULL;
    }
    {
        uint32_t len = ta ? internedTArgsLen(ta) : 0;
        VmArgMemo* m = &g_vmArgMemo[(((uintptr_t)c >> 4) ^ ((uintptr_t)ta >> 5) ^ (uint32_t)k ^ ((uint32_t)(uint8_t)declaring[0] << 1)) & (VM_ARG_MEMOS - 1)];
        size_t dn;
        bool at;
        const char* answer;
        if (m->c == c && m->targs == (const void*)ta && m->k == k && !strcmp(m->declaring, declaring)) { if (reached) *reached = m->reached; return m->answer; }
        for (n = 0; n < len && n < 16; n++) args[n] = ta[n] ? ta[n]->display : NULL;
        answer = vmTypeArgFrom(vm, c, args, n, declaring, k, &at);
        if (reached) *reached = at;
        dn = strlen(declaring);
        if (dn < sizeof m->declaring && k >= 0 && k < 256) { m->c = c; m->targs = (const void*)ta; m->answer = answer; memcpy(m->declaring, declaring, dn + 1); m->k = (uint8_t)k; m->reached = at; }
        return answer;
    }
}
/* The class of a type text's head ("List<int>": List), NULL for a number, a string, an enum, ... */
static VmClass* vmTTextClass(Vm* vm, const VmTText* x) {
    VmClass* c = vmClassNamed(vm->prog, vmIntern(vm->prog, x->head, x->headLen));
    if (!c && x->n > 0) {   /* (a generic class whose plain name is taken: `Box`1`) */
        char m[200];
        snprintf(m, sizeof m, "%.*s`%d", (int)(x->headLen < 180 ? x->headLen : 180), x->head, x->n);
        c = vmClassNamed(vm->prog, vmName(vm->prog, m));
    }
    return c;
}
/* ---- the unit of an inferred type argument comes from the value (feature level 13, SPEC 5.8): "int=1/0:List;2" (behind "$=") - the number, the places of the
 * arguments it may come from: from the top of the stack (1), then what is looked at of it - "/ *" (without the space) an element, "/0:List" a type argument ---- */
static bool vmHeadIs(const char* a, size_t an, const char* b, size_t bn);
static const char* vmIfaceArgFrom(Vm* vm, const char* iface, size_t len, const char* const* args, uint32_t n, const char* target, int k, bool* reached, int depth);
/* the unit in the text of a number ("" for none, "cm", "any", "any m"); NULL: no number */
static const char* vmUnitOfTText(const char* t) {
    const char* at;
    if (t && t[0] == '!') t++;
    if (!t || (strncmp(t, "int", 3) != 0 && strncmp(t, "float", 5) != 0 && strncmp(t, "byte", 4) != 0) || strchr(t, '<') || fireIsArrText(t, strlen(t))) return NULL;
    at = strchr(t, ':');
    return at ? at + 1 : "";
}
/* what one place says; NULL: nothing (undefined, an empty array, `any`) */
static const char* vmUnitOfPlace(Vm* vm, Value v, const char* s, size_t len, uint32_t* unit) {
    const char* end = s + len;
    const char* text = NULL;   /* (from the first type text on: its type, no value) */
    if (FIRE_IS_PTR_KIND(v.kind)) v = ptrRead(v);   /* (a `ref` argument) */
    while (s < end) {
        const char* next = (const char*)memchr(s + 1, '/', (size_t)(end - s - 1));
        size_t n;
        if (!next) next = end;
        n = (size_t)(next - s);
        if (s[1] == '*') {
            if (text) {
                size_t tn = strlen(text);
                if (!fireIsArrText(text, tn)) return NULL;
                text = vmIntern(vm->prog, text + (text[0] == '!'), fireArrTextElem(text, tn) - (text[0] == '!'));
            } else if (v.kind == K_Array && leafAlive(v) && !arrOf(v)->typed) {
                FireLen i;
                Value e = Undef();
                for (i = 0; i < arrOf(v)->length && e.kind == K_Undefined; i++) e = arrElemGet(arrOf(v), i);
                v = e;
            } else if (v.kind == K_Array || v.kind == K_Buffer) {
                if (!(text = vmTypeArgOf(vm, v, "$array", 0))) return NULL;
            } else return NULL;
        } else {
            char cls[200];
            int k = atoi(s + 1);
            const char* at = (const char*)memchr(s, ':', n);
            if (!at || (size_t)(next - at) > sizeof cls) return NULL;
            memcpy(cls, at + 1, (size_t)(next - at) - 1); cls[next - at - 1] = 0;
            if (!text) { if (!(text = vmTypeArgOf(vm, v, cls, k))) return NULL; }
            else {
                VmTText x;
                VmClass* c;
                const char* args[16];
                bool reached = false;
                char head[200];
                size_t tn;
                int i;
                if (text[0] == '!') text++;
                tn = strlen(text);
                vmTTextSplit(text, tn, &x);
                for (i = 0; i < x.n && i < 16; i++) args[i] = x.argLen[i] ? vmIntern(vm->prog, x.arg[i], x.argLen[i]) : NULL;
                snprintf(head, sizeof head, "%.*s", (int)(x.headLen < sizeof head ? x.headLen : sizeof head - 1), text);
                if (vmHeadIs(head, strlen(head), cls, strlen(cls))) text = k < x.n ? args[k] : NULL;
                else if ((c = vmTTextClass(vm, &x)) != NULL) text = vmTypeArgFrom(vm, c, args, (uint32_t)x.n, cls, k, &reached);
                else text = vmIfaceArgFrom(vm, head, strlen(head), args, (uint32_t)x.n, cls, k, &reached, 0);
                if (!text) return NULL;
            }
        }
        s = next;
    }
    if (text) return vmUnitOfTText(text);
    if (v.kind == K_Int || v.kind == K_Float) { *unit = v.unit; return unitSuffix(v.unit); }
    return v.kind == K_Char || v.kind == K_Bool || v.kind == K_Word ? "" : NULL;
}
static const char* vmTArgOfValues(Vm* vm, const Value* sp, const char* s, size_t len) {
    const char* end = s + len;
    const char* at = (const char*)memchr(s, '=', len);
    size_t kn = at ? (size_t)(at - s) : len;
    const char* unitText = NULL;
    uint32_t unit = 0;
    char buf[400];
    while (sp && at && at < end && !unitText) {   /* (at the '=' or a ';') */
        const char* e;
        const char* path;
        int depth = atoi(++at);
        e = (const char*)memchr(at, ';', (size_t)(end - at));
        if (!e) e = end;
        path = (const char*)memchr(at, '/', (size_t)(e - at));
        if (!path) path = e;
        if (depth > 0) unitText = vmUnitOfPlace(vm, sp[-depth], path, (size_t)(e - path), &unit);
        at = e;
    }
    if (!unitText || !unitText[0]) return vmIntern(vm->prog, s, kn);   /* (no value says one: a number without a unit) */
    if (unit) { unitText = vmIntern(vm->prog, unitText, strlen(unitText)); vmDemandOfUnit(vm, unitText, unit); }
    snprintf(buf, sizeof buf, "%.*s:%s", (int)kn, s, unitText);
    return vmName(vm->prog, buf);
}
static bool vmObjFitsTText(Vm* vm, Value v, const char* targ);
/* ---- TYPING 2/3 at run time (P3, P4): invariant type arguments, the variance an interface declares, the interfaces an interface extends; the table of the
 * program file (flag 32): per interface one character per type parameter ('=', '+' `out T`, '-' `in T`), then \x05 and the interfaces it extends with the
 * type arguments it gives them ("IEnumerable<$0>"), separated by \x06 (compiler.c InterfaceRelationText) ---- */
static bool vmHeadIs(const char* a, size_t an, const char* b, size_t bn) {
    const char* ta = (const char*)memchr(a, '`', an);
    const char* tb = (const char*)memchr(b, '`', bn);
    if (ta) an = (size_t)(ta - a);
    if (tb) bn = (size_t)(tb - b);
    return an == bn && !memcmp(a, b, an);
}
/* the text of the interface `name` (len bytes) in the table; NULL: none (no variance, extends nothing, or a class) */
static const char* vmIfaceText(Vm* vm, const char* name, size_t len) {
    VmProgram* p = vm->top ? vm->top->prog : vm->prog;
    uint32_t i;
    char plain[160];
    for (i = 0; i < p->nvariances; i++) {
        const char* n = p->varianceNames[i];
        if (vmHeadIs(n, strlen(n), name, len)) return p->varianceTexts[i];
        vmPlainName(n, plain, sizeof plain);
        { const char* dot = strrchr(plain, '.'); if (dot && vmHeadIs(dot + 1, strlen(dot + 1), name, len)) return p->varianceTexts[i]; }
    }
    return NULL;
}
/* the variance of the k-th type parameter of `head`: '+', '-' or '=' (a class, an interface without one) */
static char vmVarianceOf(Vm* vm, const char* head, size_t len, int k) {
    const char* t = vmIfaceText(vm, head, len);
    int i;
    if (!t) return '=';
    for (i = 0; i < k && t[i] && t[i] != '\x05'; i++) {}
    return t[i] == '+' || t[i] == '-' ? t[i] : '=';
}
/* the k-th type argument (a text, NULL: `any`) that the interface `iface` with the type arguments `args` gives the interface `target` it extends, over other
 * interfaces (the first way counts); reached: `target` is `iface` or one it extends */
static const char* vmIfaceArgFrom(Vm* vm, const char* iface, size_t len, const char* const* args, uint32_t n, const char* target, int k, bool* reached, int depth) {
    const char* t;
    const char* bases;
    if (vmHeadIs(iface, len, target, strlen(target))) { *reached = true; return (uint32_t)k < n && args[k] && args[k][0] ? args[k] : NULL; }
    if (depth > 16 || (t = vmIfaceText(vm, iface, len)) == NULL || (bases = strchr(t, '\x05')) == NULL) return NULL;
    for (bases++; *bases; ) {
        const char* e = strchr(bases, '\x06');
        size_t bl = e ? (size_t)(e - bases) : strlen(bases);
        const char* full = vmTTextSubst(vm, bases, bl, args, n);
        VmTText x;
        const char* bargs[16];
        const char* got;
        int j;
        if (full) {
            vmTTextSplit(full, strlen(full), &x);
            for (j = 0; j < x.n; j++) bargs[j] = x.argLen[j] && !vmTTextIsAny(x.arg[j], x.argLen[j]) ? vmIntern(vm->prog, x.arg[j], x.argLen[j]) : NULL;
            got = vmIfaceArgFrom(vm, x.head, x.headLen, bargs, (uint32_t)x.n, target, k, reached, depth + 1);
            if (*reached) return got;
        }
        if (!e) break;
        bases = e + 1;
    }
    return NULL;
}
/* Is the interface `name` `target` or one that extends it? */
static bool vmIfaceExtends(Vm* vm, const char* name, size_t len, const char* target) {
    bool reached = false;
    (void)vmIfaceArgFrom(vm, name, len, NULL, 0, target, 0, &reached, 0);
    return reached;
}
/* An invariant place (a type argument without a declared variance): the same type - `any` wanted takes every type, `any` had (the raw form) only `any`;
 * nested the same (TYPING 3.1) */
static bool vmTextSame(Vm* vm, const char* want, size_t wn, const char* has, size_t hn, int depth) {
    VmTText w, h;
    int k;
    if (vmTTextIsOpen(want, wn) || vmTTextIsOpen(has, hn)) return true;
    /* (`any` is a type argument of its own: a `List<any>` takes only a `List<any>` - DECISIONS Nachtrag 22.12.2026 (4); `generic List` names no type argument) */
    if (vmTTextIsAny(want, wn)) return vmTTextIsAny(has, hn);
    if (vmTTextIsAny(has, hn)) return false;
    if (wn == hn && !memcmp(want, has, wn)) return true;
    if (fireIsArrText(want, wn) || fireIsArrText(has, hn)) {   /* (`defined int[]` and `int[]` are two; the elements the same) */
        bool wd = fireIsDefinedArrText(want, wn), hd = fireIsDefinedArrText(has, hn);
        if (!fireIsArrText(want, wn) || !fireIsArrText(has, hn) || wd != hd || fireIsFrozenArrText(want, wn) != fireIsFrozenArrText(has, hn)) return false;
        return vmTextSame(vm, want, fireArrTextElem(want, wn), has, fireArrTextElem(has, hn), depth + 1);
    }
    if ((want[0] == '!') != (has[0] == '!')) return false;   /* (`defined int` and `int` are two type arguments) */
    if (want[0] == '!') { want++; wn--; has++; hn--; }
    vmTTextSplit(want, wn, &w);
    vmTTextSplit(has, hn, &h);
    if (!w.n || w.n != h.n || depth > 16 || !vmHeadIs(w.head, w.headLen, h.head, h.headLen)) return false;
    for (k = 0; k < w.n; k++) if (!vmTextSame(vm, w.arg[k], w.argLen[k], h.arg[k], h.argLen[k], depth + 1)) return false;
    return true;
}
/* the type argument `has` (NULL: `any`) at the k-th place of `head` where `want` is declared, by the variance `head` declares */
static bool vmTextFits(Vm* vm, const char* want, size_t wn, const char* has, size_t hn, int depth);
static bool vmIsEnumerableHead(const char* t);
static bool vmTArgFitsAt(Vm* vm, const char* head, size_t headLen, int k, const char* want, size_t wn, const char* has, int depth) {
    size_t hn = has ? strlen(has) : 0;
    char v = vmVarianceOf(vm, head, headLen, k);
    if (!has) has = "";
    if (v == '+') return vmTextFits(vm, want, wn, has, hn, depth);
    if (v == '-') return vmTextFits(vm, has, hn, want, wn, depth);   /* (`in T`: what is had takes what is wanted - an `ISink<int>` is no `ISink<any>`) */
    return vmTextSame(vm, want, wn, has, hn, depth);
}
/* Is the type argument `has` (a text, NULL/"" `any`) one where `want` is declared (TYPING 2): `any` wanted takes everything, `any`
 * had (the raw form) fits only `any`; the same, or a class or an interface that is of it (a `Dog` is an `Animal`, an `IB` an `IA` when `interface IB : IA`,
 * a `List<int>` an `IEnumerable<int>`) - its type arguments as that one compared by the variance it declares: invariant (`List<Dog>` is no `List<Animal>`),
 * `out T` up, `in T` down, nested (TYPING 3). An interface at the head is followed through the interfaces it extends; nothing passes unchecked. */
static bool vmTextFits(Vm* vm, const char* want, size_t wn, const char* has, size_t hn, int depth) {
    VmTText w, h;
    int k;
    VmClass* c;
    const char* hargs[16];
    char a[200], b[200];
    bool same;
    if (vmTTextIsAny(want, wn) || vmTTextIsOpen(want, wn) || vmTTextIsOpen(has, hn)) return true;
    if (vmTTextIsAny(has, hn)) return false;
    if (fireIsArrText(want, wn) && fireIsArrText(has, hn)) {   /* (a `defined int[]` is an `int[]`, not the other way; arrays are invariant) */
        bool wd = fireIsDefinedArrText(want, wn), hd = fireIsDefinedArrText(has, hn);
        bool frozen = fireIsFrozenArrText(want, wn);
        if (frozen != fireIsFrozenArrText(has, hn) || (wd && !hd)) return false;
        /* (nobody stores into a frozen array: a `frozen Circle[]` is a `frozen Shape[]`) */
        return (frozen ? vmTextFits : vmTextSame)(vm, want, fireArrTextElem(want, wn), has, fireArrTextElem(has, hn), depth + 1);
    }
    if (fireIsArrText(want, wn)) return false;
    if (want[0] == '!') { if (has[0] != '!') return false; want++; wn--; }   /* (a `defined int` is an int, not the other way) */
    if (has[0] == '!') { has++; hn--; }
    if (wn == hn && !memcmp(want, has, wn)) return true;
    vmTTextSplit(want, wn, &w);
    if (fireIsArrText(has, hn)) {   /* (an array type is an IEnumerable<T> and an IReadOnlyList<T> of its element type: a `List<Dog[]>` is an `IEnumerable<IEnumerable<Animal>>` - TYPING 3.4) */
        char e[300];
        bool hd = fireIsDefinedArrText(has, hn);
        size_t en = fireArrTextElem(has, hn);
        snprintf(a, sizeof a, "%.*s", (int)(w.headLen < 199 ? w.headLen : 199), want);
        if (w.n != 1 || !vmIsEnumerableHead(a) || en + 1 >= sizeof e) return false;
        snprintf(e, sizeof e, "%s%.*s", hd ? "!" : "", (int)en, has);
        return vmTextFits(vm, w.arg[0], w.argLen[0], e, strlen(e), depth + 1) || fireElemNumFits(w.arg[0], w.argLen[0], has, en);
    }
    vmTTextSplit(has, hn, &h);
    snprintf(a, sizeof a, "%.*s", (int)(h.headLen < 199 ? h.headLen : 199), has);
    snprintf(b, sizeof b, "%.*s", (int)(w.headLen < 199 ? w.headLen : 199), want);
    same = vmHeadIs(a, strlen(a), b, strlen(b));
    c = same ? NULL : vmTTextClass(vm, &h);
    if (!same && !(c ? vmTypeTextIsOf(vm, a, b) : vmIfaceExtends(vm, a, strlen(a), b))) return false;
    if (w.n == 0 || depth > 16) return true;
    for (k = 0; k < h.n; k++) hargs[k] = h.argLen[k] && !vmTTextIsAny(h.arg[k], h.argLen[k]) ? vmIntern(vm->prog, h.arg[k], h.argLen[k]) : NULL;
    for (k = 0; k < w.n; k++) {
        bool reached = false;
        const char* hk = same ? (k < h.n ? hargs[k] : NULL) : c ? vmTypeArgFrom(vm, c, hargs, (uint32_t)h.n, b, k, &reached)
            : vmIfaceArgFrom(vm, a, strlen(a), hargs, (uint32_t)h.n, b, k, &reached, 0);
        if (!vmTArgFitsAt(vm, b, strlen(b), k, w.arg[k], w.argLen[k], hk, depth + 1)) return false;
    }
    return true;
}
/* An array, a buffer or a string where an `IEnumerable<T>` is declared (TYPING 4.8; `want` the text of T): a string an enumeration of `char`, a buffer of
 * `byte` (`word`), an array of its element type - a typed one by that type (an array of a class: the class and, for a T with type arguments, each element),
 * one without an element type by each element (`undefined` passes). T is `out`: a `Dog[]` is an `IEnumerable<Animal>`. */
static bool vmEnumFits(Vm* vm, Value v, const char* want) {
    size_t wn = strlen(want);
    bool defined = want[0] == '!';   /* (`IEnumerable<defined int>`: a string and a buffer have no undefined elements, an array only a defined one) */
    if (defined) { want++; wn--; }
    if (vmTTextIsAny(want, wn)) return true;
    if (v.kind == K_String) return vmTextFits(vm, want, wn, "char", 4, 1);
    if (!leafAlive(v)) return true;
    /* (a type argument carries its width since feature level 7: a buffer is an enumeration of `byte` - and, read as the plain kind, of `int`, as before:
     * T is `out`, a narrow number read as an `int` loses nothing; fireEnumFitsTA the same) */
    if (v.kind == K_Buffer) { const char* e = bufIsBytes(bufOf(v)) ? "byte" : "word"; return vmTextFits(vm, want, wn, e, strlen(e), 1) || (bufIsBytes(bufOf(v)) && vmTextFits(vm, want, wn, "int", 3, 1)); }
    if (v.kind == K_Array) {
        Arr* arr = arrOf(v);
        FireLen i;
        if (defined && arr->typed && !(arr->typed->flags & TU_DEFINED)) return false;
        if (arr->typed && !(arr->typed->flags & TU_CLASS)) {
            uint8_t e = arr->typed->elem;
            const char* name = arrElemName(e);   /* ("int", "int[16]", "byte", "float[32]", "bool", "char") */
            const char* colon = (const char*)memchr(want, ':', wn);
            const char* kind = fireEnumPlainKind(name);
            return vmTextFits(vm, want, colon ? (size_t)(colon - want) : wn, name, strlen(name), 1) || (kind != name && !FIRE_ELEM_WIDER(e) && vmTextFits(vm, want, colon ? (size_t)(colon - want) : wn, kind, strlen(kind), 1));
        }
        if (arr->typed && g_arrClasses && arr->typed->unit) {
            const char* display = g_arrClasses[arr->typed->unit - 1].display;
            VmTText x;
            if (fireIsArrText(want, wn)) {   /* (an array of arrays: its element type names no `defined` - an `int[][]` is no enumeration of `defined int[]`) */
                const char* is = vmArrTArgOf(arr->typed->unit);
                return vmTextFits(vm, want, wn, is ? is : display, strlen(is ? is : display), 1);
            }
            vmTTextSplit(want, wn, &x);
            if (fireIsArrText(display, strlen(display))) { if (x.n != 1 || !vmIsEnumerableHead(vmIntern(vm->prog, x.head, x.headLen))) return false; }   /* (`Dog[][]` as an IEnumerable<IEnumerable<Animal>>: by its arrays) */
            else if (!vmTextFits(vm, x.head, x.headLen, display, strlen(display), 1)) return false;
            if (!x.n) return true;
        }
        for (i = 0; i < arr->length; i++) {
            Value e = arrElemGet(arr, i);
            if (e.kind == K_Undefined) { if (defined) return false; continue; }
            if (!vmHolds(vm, e, want, wn) || !vmObjFitsTText(vm, e, want)) return false;
        }
        return true;
    }
    return false;
}
/* IEnumerable or IReadOnlyList (fireIsEnumViewName): what an array, a buffer and a string are of */
static bool vmIsEnumerableHead(const char* t) { return fireIsEnumViewName(t); }
/* An object for a type argument that has type arguments of its own (`T` = "List<int>"): its type arguments fit them (its class is checked already). */
static bool vmObjFitsTText(Vm* vm, Value v, const char* targ) {
    VmTText w;
    int k;
    char head[200];
    targ = vmPlainTArg(targ);
    if (!strchr(targ, '<')) return true;
    { size_t tl = strlen(targ); if (tl > 2 && targ[tl - 1] == ']' && targ[tl - 2] == '[') return true; }   /* (an array type: vmHolds looked at it) */
    vmTTextSplit(targ, strlen(targ), &w);
    if ((v.kind == K_Array || v.kind == K_Buffer || v.kind == K_String) && vmIsEnumerableHead(targ) && w.n == 1) {   /* (TYPING 4.8) */
        char one[300];
        snprintf(one, sizeof one, "%.*s", (int)(w.argLen[0] < 299 ? w.argLen[0] : 299), w.arg[0]);
        return vmEnumFits(vm, v, one);
    }
    if (v.kind != K_Class || !leafAlive(v)) return true;
    snprintf(head, sizeof head, "%.*s", (int)(w.headLen < 199 ? w.headLen : 199), targ);
    for (k = 0; k < w.n; k++) {
        const char* has = vmTypeArgOfAt(vm, v, head, k, NULL);
        if (!vmTArgFitsAt(vm, head, strlen(head), k, w.arg[k], w.argLen[k], has, 0)) return false;
    }
    return true;
}
/* The display of a type text: "int : cm", "in cm", the plain name of a class, nested "Dictionary<string, List<int>>" */
static size_t vmTTextDisplayAt(const char* a, size_t len, char* out, size_t pos, size_t cap) {
    VmTText x;
    char one[200], shown[220];
    const char* colon;
    int i;
    TNum num;
    if (vmTTextIsOpen(a, len)) { a = "any"; len = 3; }
    if (len && a[0] == '!') {
        pos += (size_t)snprintf(out + pos, pos < cap ? cap - pos : 0, "defined ");
        if (pos >= cap) return cap - 1;
        a++; len--;
    }
    if (fireIsArrText(a, len) && memchr(a, '~', len)) {   /* ("int~[]": `frozen int[]`, "int~[][]": `(frozen int[])[]` - fgDisplayNested of the generator) */
        char in[400];
        bool frozen = fireIsFrozenArrText(a, len);
        size_t n = vmTTextDisplayAt(a, fireArrTextElem(a, len), in, 0, sizeof in);
        in[n < sizeof in ? n : sizeof in - 1] = 0;
        if (!frozen) pos += (size_t)snprintf(out + pos, pos < cap ? cap - pos : 0, fireIsFrozenShown(in) ? "(%s)[]" : "%s[]", in);
        else pos += (size_t)snprintf(out + pos, pos < cap ? cap - pos : 0, "%s%s%s[]", fireIsFrozenShown(in) ? "" : "frozen ", fireIsDefinedArrText(a, len) ? "defined " : "", in);
        return pos >= cap ? cap - 1 : pos;
    }
    if (fireIsArrText(a, len) && (fireIsDefinedArrText(a, len) || memchr(a, '<', len) || !strncmp(a, "lambda/", 7))) {   /* ("int![]": `defined int[]`; "List<int>[]"; "lambda/1/...[]") */
        bool defined = fireIsDefinedArrText(a, len);
        if (defined) { pos += (size_t)snprintf(out + pos, pos < cap ? cap - pos : 0, "defined "); if (pos >= cap) return cap - 1; }
        pos = vmTTextDisplayAt(a, len - (defined ? 3 : 2), out, pos, cap);
        pos += (size_t)snprintf(out + pos, pos < cap ? cap - pos : 0, "[]");
        return pos >= cap ? cap - 1 : pos;
    }
    vmTTextSplit(a, len, &x);
    if (x.n) {
        snprintf(one, sizeof one, "%.*s", (int)(x.headLen < 199 ? x.headLen : 199), a);
        vmPlainName(one, shown, sizeof shown);
        pos += (size_t)snprintf(out + pos, pos < cap ? cap - pos : 0, "%s<", shown);
        for (i = 0; i < x.n; i++) {
            if (i) pos += (size_t)snprintf(out + pos, pos < cap ? cap - pos : 0, ", ");
            if (pos >= cap) return cap - 1;
            pos = vmTTextDisplayAt(x.arg[i], x.argLen[i], out, pos, cap);
        }
        pos += (size_t)snprintf(out + pos, pos < cap ? cap - pos : 0, ">");
        return pos >= cap ? cap - 1 : pos;
    }
    if (len > 7 && !strncmp(a, "lambda/", 7)) {   /* (a lambda type: as a program writes it, where the text carries its types) */
        char enc[400], types[400], text[300];
        snprintf(enc, sizeof enc, "%.*s", (int)(len < 399 ? len : 399), a);
        if (lamTArgDecode(enc, types, sizeof types)) lamTypesDisplay(types, atoi(enc + 7), text, sizeof text);
        else snprintf(text, sizeof text, "lambda with %d parameter(s)", atoi(enc + 7));
        pos += (size_t)snprintf(out + pos, pos < cap ? cap - pos : 0, "%s", text);
        return pos >= cap ? cap - 1 : pos;
    }
    snprintf(one, sizeof one, "%.*s", (int)(len < 199 ? len : 199), a);
    colon = strchr(one, ':');
    if (!strncmp(one, "in:", 3)) snprintf(shown, sizeof shown, "in %s", one + 3);
    else if (colon && targNumParse(one, strlen(one), &num)) snprintf(shown, sizeof shown, "%.*s : %s", (int)(colon - one), one, colon + 1);
    else if (colon && (!strncmp(one, "int", 3) || !strncmp(one, "float", 5))) snprintf(shown, sizeof shown, "%s", one);   /* ("float:kg.m[]": the dot is the unit's) */
    else vmPlainName(one, shown, sizeof shown);
    pos += (size_t)snprintf(out + pos, pos < cap ? cap - pos : 0, "%s", shown);
    return pos >= cap ? cap - 1 : pos;
}
/* An object as the class or interface at the head of the type text `targ` ("List<int>"): that head with the type arguments the object has as it -
 * "List<any>" for a raw list (targObjDisplay of native: the same text). */
static void vmObjViewDisplay(Vm* vm, Value v, const char* targ, char* has, size_t cap) {
    VmTText x;
    char head[200];
    size_t hn;
    int k;
    targ = vmPlainTArg(targ);
    vmTTextSplit(targ, strlen(targ), &x);
    snprintf(head, sizeof head, "%.*s", (int)(x.headLen < 199 ? x.headLen : 199), targ);
    hn = vmTTextDisplayAt(head, strlen(head), has, 0, cap);
    hn += (size_t)snprintf(has + hn, hn < cap ? cap - hn : 0, "<");
    for (k = 0; k < x.n && hn < cap; k++) {
        const char* a = vmTypeArgOfAt(vm, v, head, k, NULL);
        if (k) hn += (size_t)snprintf(has + hn, hn < cap ? cap - hn : 0, ", ");
        if (hn >= cap) break;
        hn = a ? vmTTextDisplayAt(a, strlen(a), has, hn, cap) : hn + (size_t)snprintf(has + hn, cap - hn, "any");
    }
    if (hn < cap) snprintf(has + hn, cap - hn, ">");
    else has[cap - 1] = 0;
}
/* the type argument a declaration `Bag<int> b` asks for at place k (`$k@Class` of the code around resolved); NULL: not known. */
static const char* vmWantedTypeArg(Vm* vm, const char* w, size_t n, Value self, TArgs ctargs, char* buf, size_t cap) {
    const char* at;
    int k;
    if (n == 0) return NULL;
    if (n >= cap) n = cap - 1;
    memcpy(buf, w, n);
    buf[n] = 0;
    if (buf[0] != '$') {
        if (strchr(buf, '$')) {   /* (nested, `List<$0@Box>`: the type parameters in it resolved - DECISIONS Nachtrag 19.12.2026 (3)) */
            const char* args[16];
            const char* s;
            const char* r;
            uint32_t m = 0;
            /* (the tokens in order; each resolved like a whole one, then substituted by its place) */
            for (s = buf; *s && m < 16; s++) {
                if (*s != '$') continue;
                {
                    char one[160];
                    size_t tl = 0;
                    const char* got;
                    while (s[tl] && s[tl] != ',' && s[tl] != '>' && s[tl] != '<') tl++;
                    got = vmWantedTypeArg(vm, s, tl, self, ctargs, one, sizeof one);
                    args[m++] = got ? vmName(vm->prog, got) : g_vmOpenTArgs && tl > 0 && (s[tl - 1] == '@' || self.kind == K_Undefined) ? VM_TARG_OPEN : NULL;
                }
            }
            {   /* (renumber: the m-th token is `$m`) */
                char re[1024];
                size_t pos = 0;
                uint32_t i = 0;
                for (s = buf; *s && pos + 8 < sizeof re; ) {
                    if (*s != '$') { re[pos++] = *s++; continue; }
                    pos += (size_t)snprintf(re + pos, sizeof re - pos, "$%u", i++);
                    while (*s && *s != ',' && *s != '>' && *s != '<') s++;
                }
                re[pos] = 0;
                r = vmTTextSubst(vm, re, pos, args, m);
            }
            return r;   /* (interned: it can be longer than `buf`) */
        }
        return buf;
    }
    at = strchr(buf, '@');
    if (!at) return NULL;
    k = atoi(buf + 1);
    if (!at[1]) return vmTArgTextAt(ctargs, (uint32_t)k);
    return vmTypeArgOf(vm, self, at + 1, k);
}
/* The k-th type argument of the declaration's text (NULL: none or not known). */
static const char* vmSpecTArg(Vm* vm, const VmSpec* sp, int k, Value self, TArgs ctargs, char* buf, size_t cap) {
    const char* w = sp->targs;
    int i;
    for (i = 0; i < k && w; i++) { w = strchr(w, '\x06'); if (w) w++; }
    if (!w) return NULL;
    {
        const char* e = strchr(w, '\x06');
        const char* r;
        g_vmOpenTArgs = true;
        r = vmWantedTypeArg(vm, w, e ? (size_t)(e - w) : strlen(w), self, ctargs, buf, cap);
        g_vmOpenTArgs = false;
        return r;
    }
}
static int vmSpecTArgCount(const VmSpec* sp) { int n = 1; const char* w; if (!sp->targs) return 0; for (w = sp->targs; *w; w++) if (*w == '\x06') n++; return n; }
/* an object of the declared class has the type arguments the declaration names - or ones that are of them (a `List<Dog>` is a
 * `List<Animal>`: the list keeps checking what goes in). The raw form (`new List()`, `new List<any>()`: the type argument `any`) is no `List<int>`
 * (DECISIONS Nachtrag 19.12.2026, option 1); a declaration whose type argument is `any` or not known here takes every object, and so does a class reached only
 * through an interface (its type arguments are not known at run time). */
static bool vmTArgIsAny(const char* a) { return !a || !a[0] || !strcmp(a, "any"); }
static bool vmTypeArgsFit(Vm* vm, Value v, const VmSpec* sp, Value self, TArgs ctargs) {
    int k, n = vmSpecTArgCount(sp);
    if (strpbrk(sp->alts, "|&") || !strncmp(sp->alts, "in:", 3)) return true;
    if ((v.kind == K_Array || v.kind == K_Buffer || v.kind == K_String) && vmIsEnumerableHead(sp->alts) && n == 1) {   /* (an array, a buffer, a string as an IEnumerable<T>: TYPING 4.8) */
        char buf[160];
        const char* wanted = vmSpecTArg(vm, sp, 0, self, ctargs, buf, sizeof buf);
        return vmTArgIsAny(wanted) || vmEnumFits(vm, v, wanted);
    }
    if (v.kind != K_Class) return true;
    for (k = 0; k < n; k++) {
        char buf[160];
        bool reached = false;
        const char* wanted = vmSpecTArg(vm, sp, k, self, ctargs, buf, sizeof buf);
        const char* has;
        /* (a type argument that is not known here - a type parameter without one, an array of a type parameter - is not checked; `any` is one that is
         * known: only an object with `any` there fits, by the variance) */
        if (!wanted || !wanted[0]) continue;
        has = vmTypeArgOfAt(vm, v, sp->alts, k, &reached);
        if (!reached) continue;   /* (not of the declared type: the check of the class says so) */
        if (!vmTArgFitsAt(vm, sp->alts, strlen(sp->alts), k, wanted, strlen(wanted), has, 0)) return false;
    }
    return true;
}
/* A number type argument (`int`, `int:cm`, `int:any`, `float:any m`): does the value have the unit it demands as it is
 *? `any` takes every unit; `any m` never fits as it is (the caller converts, a mismatch of the dimension is the exception). */
static bool vmUnitFitsTArg(Vm* vm, Value v, const char* targ) {
    TNum num;
    const char* demand;
    if (!targNumParse(targ, strlen(targ), &num)) return true;
    demand = num.demand ? num.demand : "unitless";
    if (!strcmp(demand, "any")) return true;
    if (!strncmp(demand, "any ", 4)) return false;
    return v.unit == vmUnitOfName(vm, demand);
}
static bool vmFitsDeclaredAt(Vm* vm, Value* pv, const char* text, Value self, TArgs ctargs) {
    VmSpec* sp;
    Value v = *pv;
    if (!text) return true;
    sp = vmSpec(vm, text);
    if (v.kind == K_Undefined) {   /* (a `T` with a `defined` type argument is never undefined - an `undefined T` may be) */
        const char* targ;
        if (sp->nonNull) return false;
        if (sp->typeParam < 0 || sp->mayUndef) return true;
        targ = sp->owner[0] ? vmTypeArgOf(vm, self, sp->owner, sp->typeParam) : vmTArgTextAt(ctargs, (uint32_t)sp->typeParam);
        return !targ || targ[0] != '!';
    }
    if (v.kind == K_Class && !leafAlive(v)) return true;
    if (sp->typeParam >= 0) {
        const char* targ = NULL;
        if (sp->owner[0]) targ = vmTypeArgOf(vm, self, sp->owner, sp->typeParam);
        else targ = vmTArgTextAt(ctargs, (uint32_t)sp->typeParam);
        targ = vmPlainTArg(targ);
        if (targ) {
            /* (a value of the class that passed last under this type argument, a plain number under `int`/`float`, a text under `string`) */
            uint32_t key = v.kind == K_Class ? asObj(v)->cls : (vmPlain(&v, K_Int) || vmPlain(&v, K_Float) || v.kind == K_String) ? 0xFFFFFF00u + v.kind : 0xFFFFFFFFu;
            if (sp->okTArg == targ && sp->okCls == key && key != 0xFFFFFFFFu) return true;
            if (!(vmHolds(vm, v, targ, strlen(targ)) && vmUnitFitsTArg(vm, v, targ) && vmObjFitsTText(vm, v, targ))) return false;
            if (v.kind == K_Class ? !strchr(targ, '<') : key != 0xFFFFFFFFu && !strcmp(targ, v.kind == K_Int ? "int" : v.kind == K_Float ? "float" : "string")) { sp->okTArg = targ; sp->okCls = key; }
#ifdef FIRE_INT32
            else if (v.kind == K_Int && v.reserved == 0) targWiden(pv, targ);
#endif
            return true;
        }
        if (!sp->alts[0]) return true;
    }
    if (!vmFitsAlts(vm, v, sp)) return false;
    return !sp->targs || vmTypeArgsFit(vm, v, sp, self, ctargs);
}
static bool vmFitsDeclared(Vm* vm, Value v, const char* text, Value self, TArgs ctargs) { return vmFitsDeclaredAt(vm, &v, text, self, ctargs); }
/* the display of a type argument (`int : cm`, `in cm`, the plain name of a class) */
static void vmTArgDisplay(const char* a, char* out, size_t cap) {
    size_t n = vmTTextDisplayAt(a, strlen(a), out, 0, cap);
    out[n < cap ? n : cap - 1] = 0;
}
/* the error of `Bag<int> b` given an object of the class with other type arguments: "... is a Bag<int>, not Bag<string>." True: it said so. */
static bool vmTypeArgsFailed(Vm* vm, Value v, const char* text, Value self, TArgs ctargs, const char* what) {
    VmSpec* sp = vmSpec(vm, text);
    char w[200], h[200], text2[700];
    size_t wn = 0, hn = 0;
    int k, n;
    bool rawForm = true;
    if (!sp->targs || v.kind != K_Class || sp->typeParam >= 0 || !vmHoldsAlts(vm, v, sp->alts)) return false;
    n = vmSpecTArgCount(sp);
    w[0] = h[0] = 0;
    for (k = 0; k < n; k++) {
        char buf[160], d1[160], d2[160];
        const char* wanted = vmSpecTArg(vm, sp, k, self, ctargs, buf, sizeof buf);
        const char* has = vmTypeArgOf(vm, v, sp->alts, k);
        if (wanted) vmTArgDisplay(wanted, d1, sizeof d1); else snprintf(d1, sizeof d1, "any");
        if (has) vmTArgDisplay(has, d2, sizeof d2); else snprintf(d2, sizeof d2, "any");
        if (!vmTArgIsAny(has)) rawForm = false;
        wn += (size_t)snprintf(w + wn, wn < sizeof w ? sizeof w - wn : 0, "%s%s", k ? ", " : "", d1);
        hn += (size_t)snprintf(h + hn, hn < sizeof h ? sizeof h - hn : 0, "%s%s", k ? ", " : "", d2);
        if (wn >= sizeof w) wn = sizeof w - 1;
        if (hn >= sizeof h) hn = sizeof h - 1;
    }
    {   /* (an interface: the class of the object gives it its type arguments - it is named; the same text natively, guardTypeArgsFailed) */
        VmClass* c = vmClassOfValue(vm, v);
        VmClass* q;
        for (q = c; q && !vmNameIs(q->name, sp->alts); q = q->base) {}
        if (c && !q) {
            char pn[160];
            snprintf(text2, sizeof text2, "%s is %s %s<%s>, not %s<%s> (an object of class '%s').", what, fire_typeArticle(sp->display), sp->display, w, sp->display, h, vmPlainName(c->name, pn, sizeof pn));
            fireError("ArgumentException", text2);
            return true;
        }
    }
    if (rawForm)   /* (the raw form: what to write instead - the same text natively, guardTypeArgsFailed) */
        snprintf(text2, sizeof text2, "%s is %s %s<%s>, not %s<%s> (an object keeps the type arguments it was made with: write 'new %s<%s>()').", what, fire_typeArticle(sp->display), sp->display, w, sp->display, h,
            sp->display, w);
    else snprintf(text2, sizeof text2, "%s is %s %s<%s>, not %s<%s>.", what, fire_typeArticle(sp->display), sp->display, w, sp->display, h);
    fireError("ArgumentException", text2);
    return true;
}
/* the text of a declaration for its message ("... is a Dog, not Cat.", "... is a T (int), not String.") */
static const char* vmDeclaredDisplayFor(Vm* vm, const char* text, Value self, TArgs ctargs, char* buf, size_t cap) {
    VmSpec* sp;
    const char* targ = NULL;
    if (!text) return "?";
    sp = vmSpec(vm, text);
    if (sp->typeParam < 0) return sp->display;
    if (sp->owner[0]) targ = vmTypeArgOf(vm, self, sp->owner, sp->typeParam);
    else targ = vmTArgTextAt(ctargs, (uint32_t)sp->typeParam);
    if (!targ || !targ[0]) return sp->display;
    {
        char plain[200];
        vmTArgDisplay(targ, plain, sizeof plain);
        { const char* paren = strstr(sp->display, " ("); int dn = paren ? (int)(paren - sp->display) : (int)strlen(sp->display); snprintf(buf, cap, "%.*s (%s)", dn, sp->display, plain); }
    }
    return buf;
}

/* GuardLocalType/GuardTopType, a field declared with a class: the value fits, or - a number for a `T` that stands for a number
 * (`int`, `float : cm`) - is converted into it, or becomes its text for a `T` that stands for `string` (DECISIONS D14); otherwise
 * the ArgumentException. True when it threw. */
/* A destroyed object given to a declaration with a type (SPEC 2.5: the declaration is a type check, like `x is of Dog`): the DestroyedException - not for
 * `any`, a type parameter whose type argument is not known or `any`, and a field or a return value of a type parameter (what a generic container keeps
 * and hands out: an element that was destroyed after it went in comes out as it is). True: it threw. */
static bool vmGuardDead(Vm* vm, Value v, const char* text, Value self, TArgs ctargs, const char* what) {
    VmSpec* sp = vmSpec(vm, text);
    if (sp->typeParam >= 0) {
        const char* targ = NULL;
        if (what && (!strncmp(what, "Field ", 6) || !strncmp(what, "Return value", 12))) return false;
        if (sp->owner[0]) targ = vmTypeArgOf(vm, self, sp->owner, sp->typeParam);
        else targ = vmTArgTextAt(ctargs, (uint32_t)sp->typeParam);
        if (!targ || !strcmp(targ, "any")) return false;
    }
    else if (!sp->alts[0] || !strcmp(sp->alts, "any")) return false;
    destroyedError(v);
    return true;
}

/* The first value of a type argument that is no class: 0 (in its unit), false, "", the first value of an enum */
static bool vmFirstPlain(Vm* vm, const char* t, Value* v) {
    TNum num;
    uint32_t e;
    if (targNumParse(t, strlen(t), &num)) {
        uint32_t u = num.demand && strncmp(num.demand, "any", 3) && strcmp(num.demand, "unitless") ? vmUnitOfName(vm, num.demand) : 0;
        *v = num.isFloat ? Float(0, u) : num.bits == 64 ? IntW(0, u, 64) : Int(0, u);
        return true;
    }
    if (!strcmp(t, "bool")) { *v = Bool(false); return true; }
    if (!strcmp(t, "char")) { *v = Char(0); return true; }
    if (!strcmp(t, "word")) { *v = WordV(0); return true; }
    if (!strcmp(t, "string")) { *v = vmConstStrUtf8(vm->prog, ""); return true; }
    if (vmClassNamed(vm->prog, vmName(vm->prog, t))) return false;
    for (e = 0; e < g_enumCount; e++) if (!strcmp(g_enums[e].name, t) && g_enums[e].count > 0) { *v = EnumV(g_enums[e].members[0].value, (uint16_t)(e + 1)); return true; }
    return false;
}
/* `x!List<int>` (OpCode.CastTo with a type that has type arguments, `x!List<T>` with those of the code around - DECISIONS Nachtrag 19.12.2026 (3)): the
 * class, then the type arguments the object has as it, as a declaration `List<int> v` checks them (TypeArgsFit); false: the ArgumentException is set -
 * "Cannot convert a value of type 'List<any>' to 'List<int>'." (castFailed of native, castViewFailed: the same texts). */
static bool vmCastTypeArgs(Vm* vm, Value v, const char* t, Value self, TArgs ctargs) {
    char buf[400], want[400], has[400];
    const char* r = vmWantedTypeArg(vm, t, strlen(t), self, ctargs, buf, sizeof buf);
    if (!r) r = t;
    vmTTextDisplayAt(r, strlen(r), want, 0, sizeof want);
    if (!vmIsOfName(vm, v, r)) { castFailed(v, want); return false; }
    if (vmObjFitsTText(vm, v, r)) return true;
    if (v.kind == K_Array || v.kind == K_Buffer || v.kind == K_String) fireEnumViewText(v, want, has, sizeof has);   /* ("IEnumerable<string>": TYPING 4.8 - castTArgsFailed) */
    else vmObjViewDisplay(vm, v, r, has, sizeof has);
    castViewFailed(has, want);
    return false;
}
/* `x is of T`, `x!T`, `x!T[]` (IsOfType, CastTo with "$k@Class", "$k@", "=text" with "[]" per rank): fireIsOfTArg, fireCastToTArg of native. The type argument
 * without its `defined`; NULL: not known here, or `any` - it refuses nothing. */
static const char* vmParamType(Vm* vm, VmFrame* fr, const char* t, int* rank) {
    size_t n = strlen(t);
    const TArg* ta;
    const char* d;
    for (*rank = 0; n >= 2 && t[n - 1] == ']' && t[n - 2] == '[' && !(n > 2 && (t[n - 3] == '!' || t[n - 3] == '~')); n -= 2) ++*rank;   /* ("=int![]": the type argument `defined int[]`) */
    if (t[0] == '=') { t++; n--; ta = !n ? NULL : t[0] == '$' ? vmTArgOfToken(vm, fr, NULL, t, n) : memchr(t, '$', n) ? vmTArgOfNested(vm, fr, NULL, t, n) : vmTArgNamed(vm, vmIntern(vm->prog, t, n)); }
    else ta = vmTArgOfToken(vm, fr, NULL, t, n);
    d = ta && ta->display ? vmPlainTArg(ta->display) : NULL;
    return d && d[0] && strcmp(d, "any") ? d : NULL;
}
#ifndef FIRE_TLS_STRUCT   /* (else a part of g_vmTls: vm.h) */
static FIRE_TLS const char* g_vmParamElem;
#endif
static bool vmParamElemIsOf(Value v) { return vmHolds(g_vmCur, v, g_vmParamElem, strlen(g_vmParamElem)) && (!strchr(g_vmParamElem, '<') || vmObjFitsTText(g_vmCur, v, g_vmParamElem)); }
static bool vmParamArray(Value v, const char* targ, int rank, bool cast) {
    char elem[240], shown[240], name[300];
    const char* saved = g_vmParamElem;
    bool ok, defined = rank == 0 && fireIsDefinedArrText(targ, strlen(targ));   /* (`T` = `defined int[]`) */
    targ = vmBareTArg(g_vmCur, targ);
    if (strchr(targ, '~') && fireIsArrText(targ, strlen(targ)) ) {   /* (a frozen array, or one of them: as the type argument takes it - fireFrozenTArg) */
        char full[300];
        paramArrName(targ, rank, full, sizeof full);
        ok = vmHolds(g_vmCur, v, full, strlen(full));
        if (!cast) return ok && (!defined || arrHoldsDefined(v));
        vmTArgDisplay(full, name, sizeof name);
        if (!ok) castFailed(v, name);
        else if (defined && !arrHoldsDefined(v)) castNotDefined(name);
        return ok;
    }
    rank += paramElemName(targ, elem, sizeof elem);
    vmTArgDisplay(elem, shown, sizeof shown);
    g_vmParamElem = elem;
    ok = arrCastFits(v, shown, shown, rank, vmParamElemIsOf, 1);
    if (!ok && cast) {
        paramArrName(shown, rank, name, sizeof name);
        if ((v.kind != K_Array && v.kind != K_Buffer) || strchr(elem, '<')) castFailed(v, name);
        else arrCastFailed(v, shown, name, rank, vmParamElemIsOf);
    } else if (ok && defined && !arrHoldsDefined(v)) {
        ok = false;
        if (cast) { paramArrName(shown, rank, name, sizeof name); castNotDefined(name); }
    }
    g_vmParamElem = saved;
    return ok;
}
static bool vmIsArrayText(const char* t) { size_t n = strlen(t); return n > 2 && t[n - 1] == ']' && t[n - 2] == '['; }
static bool vmIsOfParam(Vm* vm, VmFrame* fr, Value v, const char* t) {
    int rank;
    const char* targ;
    if (v.kind == K_Undefined) return false;
    targ = vmParamType(vm, fr, t, &rank);
    if (!targ) return rank == 0 || v.kind == K_Array || v.kind == K_Buffer;
    if (rank || vmIsArrayText(targ)) return vmParamArray(v, targ, rank, false);
    return vmHolds(vm, v, targ, strlen(targ)) && vmUnitFitsTArg(vm, v, targ) && vmObjFitsTText(vm, v, targ);
}
static void vmCastToParam(Vm* vm, VmFrame* fr, Value* v, const char* t) {
    int rank;
    const char* targ;
    TNum num;
    char want[400], has[400];
    if (v->kind == K_Undefined) return;
    if ((targ = vmParamType(vm, fr, t, &rank)) == NULL) {
        if (rank && v->kind != K_Array && v->kind != K_Buffer) { paramArrName("any", rank, want, sizeof want); castFailed(*v, want); }
        return;
    }
    if (rank || vmIsArrayText(targ)) { vmParamArray(*v, targ, rank, true); return; }
    if ((v->kind == K_Float || v->kind == K_Int) && targNumParse(targ, strlen(targ), &num) && (num.isFloat || v->kind == K_Int)) {   /* (as vmGuardType converts it) */
        char demand[200];
        if (v->kind == K_Int && v->reserved) *v = Int(v->i, 0);   /* (an enum: its number, as `x!int`) */
        if (vmHolds(vm, *v, targ, strlen(targ)) && vmUnitFitsTArg(vm, *v, targ)) return;
        if (!(num.isUnsigned && !num.demand)) {
            snprintf(demand, sizeof demand, "%s%s", num.isFloat ? "#" : "", num.demand ? num.demand : "unitless");
            *v = vmAdaptUnit(vm, *v, vmName(vm->prog, demand));
        }
        if (num.bits && !g_unwind.active) *v = convertWidthChecked(*v, num.bits, num.isFloat, num.isUnsigned);
        return;
    }
    if (vmHolds(vm, *v, targ, strlen(targ))) {
        if (vmObjFitsTText(vm, *v, targ)) return;
        vmTArgDisplay(targ, want, sizeof want);
        if (v->kind == K_Array || v->kind == K_Buffer || v->kind == K_String) fireEnumViewText(*v, want, has, sizeof has);
        else vmObjViewDisplay(vm, *v, targ, has, sizeof has);
        castViewFailed(has, want);
        return;
    }
    if (!strcmp(targ, "string")) { *v = guardStr(*v); return; }
    vmTArgDisplay(targ, want, sizeof want);
    castFailed(*v, want);
}
/* What a sum of `T`s gives (GuardTopType with the mark \x05, FC_COMPUTED_MARK): fireComputedOf of native. */
static bool vmComputedOf(Vm* vm, Value* v, const char* text, Value self, TArgs ctargs) {
    VmSpec* sp = vmSpec(vm, text);
    const char* targ = NULL;
    TNum num;
    if (sp->typeParam < 0 || (v->kind != K_Int && v->kind != K_Float)) return false;
    if (sp->owner[0]) targ = vmTypeArgOf(vm, self, sp->owner, sp->typeParam);
    else targ = vmTArgTextAt(ctargs, (uint32_t)sp->typeParam);
    targ = vmPlainTArg(targ);
    if (!targ || !targ[0] || !targNumParse(targ, strlen(targ), &num)) return false;
    if (num.demand && v->unit == 0 && strncmp(num.demand, "any", 3) && (v->kind == K_Int ? v->i == 0 : v->f == 0)) v->unit = vmUnitOfName(vm, num.demand);
    return !num.isFloat && v->kind == K_Int && fireNarrowIntName(targ);
}
/* An argument made for the running call (`own` its list) for a `T` that is `defined int[]` (`l.Add(new int[3])`): nobody else holds it, it becomes one
 * (fitsTArgFresh of native) */
static bool vmFreshDefined(Vm* vm, Value v, const char* text, Value self, TArgs ctargs, const OwnList* own) {
    VmSpec* sp = vmSpec(vm, text);
    const char* targ;
    if (sp->typeParam < 0 || !leafAlive(v) || !arrOf(v)->typed || ownedOf(v)->owner != own) return false;
    targ = sp->owner[0] ? vmTypeArgOf(vm, self, sp->owner, sp->typeParam) : vmTArgTextAt(ctargs, (uint32_t)sp->typeParam);
    if (!targ || !fireIsDefinedArrText(targ, strlen(targ))) return false;
    targ = vmBareTArg(vm, targ);
    return vmHolds(vm, v, targ, strlen(targ)) && arrHoldsDefinedAt(v, own, false);
}
static bool vmGuardMisfit(Vm* vm, Value* v, const char* text, Value self, TArgs ctargs, const char* what, bool slot);
static bool vmGuardType(Vm* vm, Value* v, const char* text, Value self, TArgs ctargs, const char* what, bool slot) {
    if (!text) return false;
    if (v->kind == K_Class && !leafAlive(*v)) return vmGuardDead(vm, *v, text, self, ctargs, what);
    if (vmFitsDeclaredAt(vm, v, text, self, ctargs)) return false;
    return g_unwind.active || vmGuardMisfit(vm, v, text, self, ctargs, what, slot);   /* (the elements of an array literal in another dimension: thrown already) */
}
/* ... a value that does not fit as it is: converted, or the exception */
static bool vmGuardMisfit(Vm* vm, Value* v, const char* text, Value self, TArgs ctargs, const char* what, bool slot) {
    VmSpec* sp;
    const char* targ = NULL;
    char db[240];
    sp = vmSpec(vm, text);
    if (sp->typeParam >= 0) {
        if (sp->owner[0]) targ = vmTypeArgOf(vm, self, sp->owner, sp->typeParam);
        else targ = vmTArgTextAt(ctargs, (uint32_t)sp->typeParam);
        targ = vmPlainTArg(targ);
    }
    if (targ && (v->kind == K_Int || v->kind == K_Float)) {
        TNum num;
        bool isNum = targNumParse(targ, strlen(targ), &num);
        bool isFloat = isNum && num.isFloat;
        bool isInt = isNum && !num.isFloat;
        if (isFloat || (isInt && v->kind == K_Int)) {
            char demand[200];
            if (v->kind == K_Int) v->reserved = 0;   /* (a value of an enum becomes its number, as for a declared `int`) */
            /* (a byte is raw data without a unit: nothing is demanded of it) */
            if (!(num.isUnsigned && !num.demand)) {
                snprintf(demand, sizeof demand, "%s%s", isFloat ? "#" : "", num.demand ? num.demand : "unitless");
                *v = vmAdaptUnit(vm, *v, vmName(vm->prog, demand));
            }
            /* (the width of the type argument, feature level 7: a value that does not fit is the ArgumentException, a float is rounded to it) */
            if (num.bits && !g_unwind.active) *v = convertWidthChecked(*v, num.bits, num.isFloat, num.isUnsigned);
            return g_unwind.active;
        }
    }
    if (v->kind != K_String && v->kind != K_Undefined && (targ ? !strcmp(targ, "string") : (sp->typeParam < 0 && !strcmp(sp->alts, "string"))))
    {
        Value old = *v;
        *v = guardStr(*v);
        if (slot && !g_unwind.active) { retain(*v); release(old); }
        return g_unwind.active;
    }
    if ((v->kind == K_Array || v->kind == K_Buffer || v->kind == K_String) && (targ ? vmIsEnumerableHead(targ) && strchr(targ, '<') : sp->typeParam < 0 && sp->targs && vmIsEnumerableHead(sp->alts))) {
        /* (an array, a buffer, a string where an IEnumerable<T> is declared: "... is of type IEnumerable<int>, not IEnumerable<string> (an array)." - guardEnumFailed
         * of native, the same text) */
        if (targ) guardEnumFailed(*v, vmDeclaredDisplayFor(vm, text, self, ctargs, db, sizeof db), what ? what : "A value");
        else {
            char buf[400], wd[400];
            const char* w = vmSpecTArg(vm, sp, 0, self, ctargs, buf, sizeof buf);
            const char* parts[4];
            char* decl;
            if (w) vmTArgDisplay(w, wd, sizeof wd); else snprintf(wd, sizeof wd, "any");
            parts[0] = sp->display; parts[1] = "<"; parts[2] = wd; parts[3] = ">";
            decl = fireJoin(parts, 4);
            guardEnumFailed(*v, decl, what ? what : "A value");
            free(decl);
        }
        return true;
    }
    if (vmTypeArgsFailed(vm, *v, text, self, ctargs, what ? what : "A value")) return true;
    if (targ && strchr(targ, '<') && v->kind == K_Class && vmHolds(vm, *v, targ, strlen(targ))) {
        /* (`T` a type with type arguments, "List<int>", given an object of its class with other ones: those it has as that type - "not List<any>";
         * the same text natively, guardTArgFailed) */
        char has[400], text2[800];
        vmObjViewDisplay(vm, *v, targ, has, sizeof has);
        snprintf(text2, sizeof text2, "%s is %s %s, not %s.", what ? what : "A value", "of type", vmDeclaredDisplayFor(vm, text, self, ctargs, db, sizeof db), has);
        fireError("ArgumentException", text2);
        return true;
    }
    if (targ && fireIsDefinedArrText(targ, strlen(targ)) && guardElemsFailed(*v, vmDeclaredDisplayFor(vm, text, self, ctargs, db, sizeof db), what ? what : "A value")) return true;
    guardClassFailed(*v, vmDeclaredDisplayFor(vm, text, self, ctargs, db, sizeof db), what ? what : "A value");
    return true;
}

/* Arrays of a class, a string or an enum (ROADMAP 19): the runtime's g_arrClasses, whose `fits`/`zero` have no context - the VM
 * keeps a fixed pool of trampolines, one per DeclaredType text of the program (docs/spec/VM_C.md: callbacks without context). */
#define VM_ARRCLASSES 256
/* (an entry for arrays whose elements are arrays, `int[][]` - DECISIONS Nachtrag 22.12.2026 (2): its text is `[<ArrayElem code>]<text>`, the TypeArray
 * operands of the arrays that are its elements - "[4]" arrays of int, "[13]Dog..." arrays of Dog, "[13][4]" arrays of arrays of int; `of`: these, resolved) */
typedef struct VmArrOf { bool is; uint8_t elem, flags; uint32_t unit; Value unitText; } VmArrOf;
static ArrClass g_vmArrClasses[VM_ARRCLASSES];
static const char* g_vmArrTexts[VM_ARRCLASSES];
static const char** g_vmArrIsA[VM_ARRCLASSES];
static Value g_vmArrZero[VM_ARRCLASSES];
static VmArrOf g_vmArrOf[VM_ARRCLASSES];
static const char* g_vmArrTArg[VM_ARRCLASSES];   /* (an array of a generic class with type arguments: the type argument an element is, "List<int>") */
/* ---- CheckWhere (feature level 8; the text: compiler.c EmitWhereChecks, the test: fire_rt.h FireWhere) ---- */
typedef struct VmWhere {
    const char* text;                  /* the constant: the key of the table */
    char* parts[6];                    /* method, type parameter, conditions as written, token, conditions, places */
    int n, nplaces, k;
    bool own, ofArray, open;           /* `$k@` of the call; `$k@$array`; a condition names another type parameter */
    FireWhere* w;
    const char** raw;                  /* per condition with a type parameter in it: its text, else NULL */
    const char** places;
    const void* ok;                    /* what passed the last time: the type arguments of the call, the type argument */
    struct VmWhere* next;
} VmWhere;
static VmWhere* g_vmWheres[64];
static int vmWhereSplit(Vm* vm, char* s, char sep, char** out) {   /* (out NULL: counts) */
    int n = 1;
    if (out) out[0] = s;
    (void)vm;
    for (; *s; s++) if (*s == sep) { if (out) { *s = 0; out[n] = s + 1; } n++; }
    return n;
}
static VmWhere* vmWhereOf(Vm* vm, const char* text) {
    uint32_t h = (uint32_t)(((uintptr_t)text >> 3) ^ ((uintptr_t)text >> 9)) & 63;
    VmWhere* q;
    char* copy;
    size_t len = strlen(text);
    int i, a = 0;
    char* s;
    for (q = g_vmWheres[h]; q; q = q->next) if (q->text == text) return q;
    q = (VmWhere*)vmAlloc(&vm->prog->arena, sizeof *q);
    memset(q, 0, sizeof *q);
    q->text = text;
    copy = (char*)vmAlloc(&vm->prog->arena, len + 1);
    memcpy(copy, text, len + 1);
    if (vmWhereSplit(vm, copy, '\x01', NULL) != 6) return NULL;
    vmWhereSplit(vm, copy, '\x01', q->parts);
    q->k = atoi(q->parts[3] + 1);
    s = strchr(q->parts[3], '@');
    q->own = s && !s[1] && q->parts[3][0] == '$';
    q->ofArray = s && !strcmp(s + 1, "$array");
    if (*q->parts[5]) {
        q->nplaces = vmWhereSplit(vm, q->parts[5], ';', NULL);
        q->places = (const char**)vmAlloc(&vm->prog->arena, sizeof(char*) * (size_t)q->nplaces);
        vmWhereSplit(vm, q->parts[5], ';', (char**)q->places);
    }
    for (q->n = 1, s = q->parts[4]; *s; s++) if (*s == '|' || *s == '&') q->n++;
    q->w = (FireWhere*)vmAlloc(&vm->prog->arena, sizeof(FireWhere) * (size_t)q->n);
    q->raw = (const char**)vmAlloc(&vm->prog->arena, sizeof(char*) * (size_t)q->n);
    memset(q->w, 0, sizeof(FireWhere) * (size_t)q->n);
    for (i = 0, s = q->parts[4]; i < q->n; i++, s += a + 1) {
        FireWhere* w = &q->w[i];
        const char* t;
        a = (int)strcspn(s, "|&");
        w->last = s[a] != '&';
        w->form = s[0];
        q->raw[i] = NULL;
        t = a > 1 ? vmIntern(vm->prog, s + 1, (size_t)a - 1) : "";
        if (w->form == 'I') w->unit = vmUnitOfName(vm, t);
        else if (w->form == 'W') w->text = t;
        else if (w->form == 'T' && strchr(t, '$')) { q->raw[i] = t; q->open = true; }
        else if (w->form == 'T' && strcmp(t, "any")) w->want = t;
    }
    q->next = g_vmWheres[h];
    g_vmWheres[h] = q;
    return q;
}
static int vmWhereType(const void* want, const void* h) {
    const char* w = vmBareTArg(g_vmCur, (const char*)want);
    const char* t = vmBareTArg(g_vmCur, (const char*)h);
    if (vmTextFits(g_vmCur, w, strlen(w), t, strlen(t), 0)) return 1;
    return strchr(w, '<') && !strchr(t, '<') && !fireWhereIsArray(w) && !fireWhereIsArray(t) && vmTextFits(g_vmCur, w, strcspn(w, "<"), t, strlen(t), 0) ? -1 : 0;
}
static bool vmWhereValue(const void* want, Value v) {
    const char* t = vmBareTArg(g_vmCur, (const char*)want);
    return vmHolds(g_vmCur, v, t, strlen(t)) && vmUnitFitsTArg(g_vmCur, v, t) && vmObjFitsTText(g_vmCur, v, t);
}
static const void* vmWhereElem(Value a) { return vmTypeArgOf(g_vmCur, a, "$array", 0); }
static const char* vmWhereDisplay(const void* h, char* buf, size_t cap) { vmTArgDisplay((const char*)h, buf, cap); return buf; }
static bool vmWhereShown(const void* want, Value v, char* buf, size_t cap) {
    const char* t = (const char*)want;
    if (!strchr(t, '<') || fireWhereIsArray(t) || !vmHolds(g_vmCur, v, t, strlen(t))) return false;
    vmObjViewDisplay(g_vmCur, v, t, buf, cap);
    return true;
}
static const void* vmWhereStep(const void* h, const char* cls, int k) {
    Vm* vm = g_vmCur;
    const char* t = vmBareTArg(vm, (const char*)h);
    size_t n = strlen(t);
    VmTText x;
    VmClass* c;
    const char* args[16];
    bool reached = false;
    int j;
    if (cls == NULL) return fireIsArrText(t, n) ? vmIntern(vm->prog, t, fireArrTextElem(t, n)) : !strcmp(t, "string") ? "char" : NULL;
    if (fireIsArrText(t, n) || vmTTextIsAny(t, n)) return NULL;
    vmTTextSplit(t, n, &x);
    for (j = 0; j < x.n; j++) args[j] = x.argLen[j] && !vmTTextIsAny(x.arg[j], x.argLen[j]) ? vmIntern(vm->prog, x.arg[j], x.argLen[j]) : NULL;
    if (vmHeadIs(x.head, x.headLen, cls, strlen(cls))) return k < x.n ? args[k] : NULL;
    c = vmTTextClass(vm, &x);
    return c ? vmTypeArgFrom(vm, c, args, (uint32_t)x.n, cls, k, &reached) : vmIfaceArgFrom(vm, x.head, x.headLen, args, (uint32_t)x.n, cls, k, &reached, 0);
}
static const FireWhereOps g_vmWhereOps = { vmWhereType, vmWhereValue, vmWhereElem, vmWhereDisplay, vmWhereShown, vmWhereStep };
/* (deeper in a type argument, "D<steps>\x03<place>": the place of the first one) */
static const char* vmWhereInner(const char* place) { return place[0] == 'D' ? strchr(place, '\x03') + 1 : place; }
static Value vmWhereSlot(VmFrame* fr, const char* place) {   /* (a small letter: a `ref` parameter, what it refers to) */
    uint32_t s = (uint32_t)atoi(place + 1);
    return s >= fr->scope->hi ? Undef() : place[0] >= 'a' ? derefArg(fr->scope->slots[s]) : fr->scope->slots[s];
}
/* the type argument a place gives; NULL: none */
static const char* vmWherePlaceTArg(Vm* vm, const char* place, Value v) {
    const char* k;
    if (place[0] == 'D') return (const char*)fireWhereStep(&g_vmWhereOps, vmWherePlaceTArg(vm, vmWhereInner(place), v), place + 1);
    if ((place[0] & 0x5F) == 'E') return vmTypeArgOf(vm, v, "$array", 0);
    if (v.kind != K_Class || !leafAlive(v)) return NULL;
    k = strchr(place, ',') + 1;
    return vmTypeArgOf(vm, v, strchr(k, ',') + 1, atoi(k));
}
FIRE_NOINLINE static bool vmCheckWhere(Vm* vm, VmFrame* fr, const char* text) {
    VmWhere* q = vmWhereOf(vm, text);
    const char* h = NULL;
    const void* key;
    FireWhereAsk ask;
    bool keep = true;
    int i, r = -1;
    if (!q) return true;
    if (q->own) { h = vmTArgTextAt(fr->ctargs, (uint32_t)q->k); key = fr->ctargs; }
    else if (q->parts[3][0] != '$') {   /* (a method of `class extends IFoo<T>` in a class that gives a type of its own for T: `int`, `KeyValuePair<$0@Dictionary,...>`) */
        char one[400];
        const char* got = vmWantedTypeArg(vm, q->parts[3], strlen(q->parts[3]), fr->self, fr->ctargs, one, sizeof one);
        h = got ? vmName(vm->prog, got) : NULL; key = h;
    }
    else { h = vmTypeArgOf(vm, fr->self, strchr(q->parts[3], '@') + 1, q->k); key = h; }
    if (h && q->ok == key) return true;
    h = vmBareTArg(vm, h);   /* (a `defined int` is of int) */
    if (h && !strcmp(h, "any")) h = NULL;
    if (!h && q->own && !q->nplaces) return true;   /* (not known, and no place shows it but one whose guard has asked) */
    for (i = 0; i < q->n; i++) {
        const char* t = q->raw[i];
        char buf[400];
        const char* got;
        const char* place;
        size_t tl;
        if (!t) continue;
        place = strchr(t, '\x02');
        tl = place ? (size_t)(place - t) : strlen(t);
        if (t[0] == '$') {
            got = vmWantedTypeArg(vm, t, tl, fr->self, fr->ctargs, buf, sizeof buf);
            if (!q->own || t[tl - 1] != '@' || !got) keep = false;
            if (!got && place && place[1]) got = vmWherePlaceTArg(vm, place + 1, vmWhereSlot(fr, vmWhereInner(place + 1)));
        } else {   /* (`is of List<K>`: with a K that is not known here, any List) */
            const char* s;
            bool all = true;
            keep = false;
            for (s = t; (s = strchr(s, '$')) != NULL; ) {
                size_t n = strcspn(s, ",<>");
                char one[200];
                if (!vmWantedTypeArg(vm, s, n, fr->self, fr->ctargs, one, sizeof one)) all = false;
                s += n;
            }
            got = all ? vmWantedTypeArg(vm, t, tl, fr->self, fr->ctargs, buf, sizeof buf) : NULL;
            if (!got) got = vmIntern(vm->prog, t, strcspn(t, "<"));
        }
        q->w[i].want = got ? vmName(vm->prog, got) : NULL;
    }
    ask.ops = &g_vmWhereOps; ask.w = q->w; ask.n = q->n; ask.method = q->parts[0]; ask.param = q->parts[1]; ask.says = q->parts[2];
    if (h) { r = fireWhereKnown(&ask, h); if (r > 0 && keep) q->ok = key; }
    if (r >= 0) return r != 0;
    if (!q->own) {
        if (q->ofArray) return fireWhereArray(&ask, fr->self, 1, q->open ? NULL : &q->ok);
        return h != NULL || fireWhereKnown(&ask, NULL) != 0;
    }
    for (i = 0; i < q->nplaces; i++) {
        const char* p = q->places[i];
        Value v = vmWhereSlot(fr, vmWhereInner(p));
        const void** ok = q->open ? NULL : &q->ok;
        if (p[0] == 'D') { if (!fireWhereDeep(&ask, v, vmWherePlaceTArg(vm, vmWhereInner(p), v), p + 1, ok)) return false; continue; }
        if ((p[0] & 0x5F) == 'L') {
            const char* n = strchr(p, ',') + 1;
            if (!fireWhereLambda(&ask, v, atoi(n), strchr(n, ',') + 1, vmLamTypeIsOf, vm)) return false;
            continue;
        }
        if (!((p[0] & 0x5F) == 'V' ? fireWhereValue(&ask, v) : (p[0] & 0x5F) == 'E' ? fireWhereArray(&ask, v, atoi(strchr(p, ',') + 1), ok) : fireWhereObject(&ask, v, vmWherePlaceTArg(vm, p, v), ok))) return false;
    }
    return true;
}
static const char* vmArrTArgOf(uint32_t ac) { return ac && ac <= VM_ARRCLASSES ? g_vmArrTArg[ac - 1] : NULL; }
static uint32_t g_vmArrCount;
static bool vmArrFits(uint32_t k, Value v) {
    const VmArrOf* of = &g_vmArrOf[k];
    if (of->is) return of->elem == 11 || of->elem == 12 ? arrBufFits(v, of->elem == 12) : arrOfFits(v, of->elem, of->unit, of->flags, of->unitText);
    return vmFitsDeclared(g_vmCur, v, g_vmArrTexts[k], Undef(), NULL);
}
static Value vmArrZero(uint32_t k) { return g_vmArrZero[k]; }
#define VM_AC(k) static bool vmAcf##k(Value v) { return vmArrFits(0##k, v); } static Value vmAcz##k(void) { return vmArrZero(0##k); }   /* (0##k: the names are octal - vmAcf10 is entry 8) */
#define VM_AC8(k) VM_AC(k##0) VM_AC(k##1) VM_AC(k##2) VM_AC(k##3) VM_AC(k##4) VM_AC(k##5) VM_AC(k##6) VM_AC(k##7)
#define VM_AC64(k) VM_AC8(k##0) VM_AC8(k##1) VM_AC8(k##2) VM_AC8(k##3) VM_AC8(k##4) VM_AC8(k##5) VM_AC8(k##6) VM_AC8(k##7)
VM_AC(0) VM_AC(1) VM_AC(2) VM_AC(3) VM_AC(4) VM_AC(5) VM_AC(6) VM_AC(7) VM_AC8(1) VM_AC8(2) VM_AC8(3) VM_AC8(4) VM_AC8(5) VM_AC8(6) VM_AC8(7)
VM_AC64(1) VM_AC64(2) VM_AC64(3)
#define VM_ACR(k) { vmAcf##k, vmAcz##k }
#define VM_ACR8(k) VM_ACR(k##0), VM_ACR(k##1), VM_ACR(k##2), VM_ACR(k##3), VM_ACR(k##4), VM_ACR(k##5), VM_ACR(k##6), VM_ACR(k##7)
#define VM_ACR64(k) VM_ACR8(k##0), VM_ACR8(k##1), VM_ACR8(k##2), VM_ACR8(k##3), VM_ACR8(k##4), VM_ACR8(k##5), VM_ACR8(k##6), VM_ACR8(k##7)
static const struct { bool (*fits)(Value); Value (*zero)(void); } g_vmAcFns[VM_ARRCLASSES] = {
    VM_ACR(0), VM_ACR(1), VM_ACR(2), VM_ACR(3), VM_ACR(4), VM_ACR(5), VM_ACR(6), VM_ACR(7), VM_ACR8(1), VM_ACR8(2), VM_ACR8(3), VM_ACR8(4), VM_ACR8(5), VM_ACR8(6), VM_ACR8(7),
    VM_ACR64(1), VM_ACR64(2), VM_ACR64(3) };
static bool vmArrayParams(Vm* vm, uint32_t code, const char* t, uint8_t* elem, uint32_t* unit, uint8_t* fl, Value* unitText);
static const char* vmDtTextOfTArg(Vm* vm, const char* targ);
static bool vmArrOperandsOfTArg(Vm* vm, const char* targ, bool inner, uint32_t* code, const char** text);
/* the 1-based entry of a DeclaredType text in g_arrClasses (0: no room) */
static uint32_t vmArrClassOf(Vm* vm, const char* text) {
    uint32_t k;
    VmSpec* sp;
    for (k = 0; k < g_vmArrCount; k++) if (g_vmArrTexts[k] == text) return k + 1;
    if (g_vmArrCount >= VM_ARRCLASSES) return 0;
    if (text[0] == '[') {   /* (arrays of arrays: the type of the element arrays; they are entries before this one) */
        VmArrOf of;
        const char* close = strchr(text, ']');
        const char* rest = close && close[1] ? vmName(vm->prog, close + 1) : NULL;
        char inner[200], display[220];
        memset(&of, 0, sizeof of);
        of.is = true;
        if (!close || !vmArrayParams(vm, (uint32_t)atoi(text + 1), rest, &of.elem, &of.unit, &of.flags, &of.unitText)) return 0;
        if (g_vmArrCount >= VM_ARRCLASSES) return 0;
        if (of.elem == 11 || of.elem == 12) snprintf(inner, sizeof inner, "%s", of.elem == 11 ? "byte" : "word");
        else if (rest && (of.flags & (TU_UNIT | TU_DIMONLY | TU_ANY)) && !(of.flags & TU_CLASS)) snprintf(inner, sizeof inner, "%s:%s", arrElemName(of.elem), rest + (rest[0] == '#'));   /* (the unit as it was written: ArrClassDisplay) */
        else arrTypeText(inner, sizeof inner, of.elem, of.unit, of.flags);
        snprintf(display, sizeof display, "%s%s[]", (of.flags & TU_FROZEN) && strncmp(inner, "frozen ", 7) ? "frozen " : "", inner);
        k = g_vmArrCount++;
        g_vmArrTexts[k] = text;
        g_vmArrOf[k] = of;
        g_vmArrTArg[k] = NULL;
        {   /* (the type argument an element is: that of its elements and "[]" - as the compiler writes `int[8][]`, `float:m[]`, TypeArgText) */
            const char* in = of.elem == 11 ? "byte" : of.elem == 12 ? "word" : (of.flags & TU_CLASS) ? vmArrTArgOf(of.unit)
                : arrElemName(of.elem);
            const char* demand = rest && (of.flags & (TU_UNIT | TU_DIMONLY | TU_ANY)) ? rest + (rest[0] == '#') : NULL;   /* ("float:m[]") */
            char targ[300];
            if (in && strlen(in) + (demand ? strlen(demand) : 0) + 5 < sizeof targ) {
                snprintf(targ, sizeof targ, "%s%s%s%s[]", in, demand ? ":" : "", demand ? demand : "", of.flags & TU_FROZEN ? "~" : "");
                g_vmArrTArg[k] = vmName(vm->prog, targ);
            }
        }
        g_vmArrClasses[k].fits = g_vmAcFns[k].fits;
        g_vmArrClasses[k].zero = g_vmAcFns[k].zero;
        g_vmArrClasses[k].display = vmName(vm->prog, display);
        g_vmArrClasses[k].isA = NULL;
        g_vmArrZero[k] = Undef();
        g_arrClasses = g_vmArrClasses;
        return k + 1;
    }
    k = g_vmArrCount++;
    sp = vmSpec(vm, text);
    g_vmArrTexts[k] = text;
    memset(&g_vmArrOf[k], 0, sizeof g_vmArrOf[k]);
    g_vmArrTArg[k] = sp->typeParam < 0 && sp->alts[0] && !strpbrk(sp->alts, "|&") ? sp->alts : NULL;
    g_vmArrClasses[k].fits = g_vmAcFns[k].fits;
    g_vmArrClasses[k].zero = g_vmAcFns[k].zero;
    g_vmArrClasses[k].display = sp->display;
    if (sp->targs && sp->typeParam < 0 && !strchr(sp->targs, '$') && !strchr(sp->alts, '|')) {
        /* (an array of a generic class, `List<int> ls[]`: the element type with its type arguments - for the messages and as the `T` of `class extends T[]`) */
        char display[400], targ[400], one[160];
        size_t dn, tn;
        const char* a = sp->targs;
        dn = (size_t)snprintf(display, sizeof display, "%s<", sp->display);
        tn = (size_t)snprintf(targ, sizeof targ, "%s<", sp->alts);
        for (;;) {
            const char* e = strchr(a, '\x06');
            size_t n = e ? (size_t)(e - a) : strlen(a);
            if (n >= sizeof one) n = sizeof one - 1;
            memcpy(one, a, n); one[n] = 0;
            if (dn < sizeof display) { if (one[0]) dn = vmTTextDisplayAt(one, n, display, dn, sizeof display - 4); else dn += (size_t)snprintf(display + dn, sizeof display - dn, "any"); }
            if (tn < sizeof targ) tn += (size_t)snprintf(targ + tn, sizeof targ - tn, "%s", one[0] ? one : "any");
            if (!e) break;
            if (dn < sizeof display) dn += (size_t)snprintf(display + dn, sizeof display - dn, ", ");
            if (tn < sizeof targ) tn += (size_t)snprintf(targ + tn, sizeof targ - tn, ",");
            a = e + 1;
        }
        if (dn < sizeof display - 2 && tn < sizeof targ - 2) {
            display[dn] = '>'; display[dn + 1] = 0; targ[tn] = '>'; targ[tn + 1] = 0;
            g_vmArrClasses[k].display = vmName(vm->prog, display);
            g_vmArrTArg[k] = vmName(vm->prog, targ);
        }
    }
    g_vmArrZero[k] = Undef();
    if (!strcmp(sp->display, "string")) g_vmArrZero[k] = vmConstStrUtf8(vm->prog, "");
    else {
        uint32_t e;
        for (e = 0; e < vm->prog->nenums; e++)
            if (!strcmp(vm->prog->enums[e].name, sp->display) && vm->prog->enums[e].count) { g_vmArrZero[k] = EnumV(vm->prog->enums[e].members[0].value, (uint16_t)(e + 1)); break; }
    }
    {   /* (isA: the classes and interfaces of the chain - an array of a derived class goes where one of its base is declared) */
        VmClass* c = vmClassNamed(vm->prog, vmName(vm->prog, sp->alts));
        uint32_t n = 0, i;
        VmClass* q;
        for (q = c; q; q = q->base) n += 1 + q->ninterfaces;
        g_vmArrIsA[k] = (const char**)vmAlloc(&vm->prog->arena, (n + 2) * sizeof(char*));
        n = 0;
        for (q = c; q; q = q->base) { char pn[160]; g_vmArrIsA[k][n++] = vmName(vm->prog, vmPlainName(q->name, pn, sizeof pn)); for (i = 0; i < q->ninterfaces; i++) g_vmArrIsA[k][n++] = q->interfaces[i]; }
        g_vmArrIsA[k][n] = NULL;
        g_vmArrClasses[k].isA = c ? g_vmArrIsA[k] : NULL;
    }
    g_arrClasses = g_vmArrClasses;
    return k + 1;
}

/* OpCode.TypeArray on a value (also a field declared as a typed array - FieldInfo.RequiredArray): `code` the ArrayElem (the type in the low
 * 6 bits - 11 a byte buffer, 12 Word, 13 Class -, 0x40 defined), `t` the unit's text (13: the class's). The unwinding state is set
 * when it does not fit. */
/* the arguments of typeArray for the operands of TypeArray (false: an array of a class without room for its entry) */
static bool vmArrayParams(Vm* vm, uint32_t code, const char* t, uint8_t* elem, uint32_t* unit, uint8_t* fl, Value* unitText) {
    VmProgram* prog = vm->prog;
    *elem = (uint8_t)(code & 0x3F);
    *unit = 0; *fl = (uint8_t)(((code & 0x40) ? TU_DEFINED : 0) | ((code & 0x80) ? TU_FROZEN : 0)); *unitText = Undef();
    if (*elem == 11 || *elem == 12) return true;
    if (*elem == 13) {   /* an array of a class, a string or an enum: its entry of g_arrClasses */
        uint32_t ac = t ? vmArrClassOf(vm, t) : 0;
        if (!ac) return false;
        *unit = ac; *fl |= 16; *unitText = vmConstStrUtf8(prog, g_vmArrClasses[ac - 1].display);
        return true;
    }
    *unitText = vmConstStrUtf8(prog, "(no unit)");
    if (t) {
        VmDemand* d = vmDemand(vm, t);
        if (d->any) { *fl |= 4; *unitText = vmConstStrUtf8(prog, "any"); }
        else { *unit = d->unit; *unitText = d->display; *fl |= d->dimensionOnly ? 3 : 1; }
    }
    return true;
}
/* `List<T> ls[]` (feature level 12): is `t` the text of an array whose elements name a type parameter - `$` in its type arguments - or have a type argument
 * that is not known (an empty one)? */
static bool vmArrTextOfParam(const char* t) {
    const char* s = t && t[0] != '[' ? strchr(t, '\x05') : NULL;
    if (!s) return false;
    if (strchr(s, '$')) return true;
    for (; *s; s++) if ((*s == '\x05' || *s == '\x06') && (!s[1] || s[1] == '\x06')) return true;
    return false;
}
/* ... the text with what the type parameters stand for in the running code: that of `List<int> ls[]`; NULL: the array was looked at - a type argument is not
 * known here, or it does not fit (typeArrayOpen; typeArrayOfTArgAt of native) */
static const char* vmArrTextResolved(Vm* vm, Value v, const char* t, Value self, TArgs ctargs) {
    const VmSpec* sp = vmSpec(vm, t);
    char targ[600], one[400], display[400];
    size_t n = (size_t)snprintf(targ, sizeof targ, "%s<", sp->alts);
    int k, count = vmSpecTArgCount(sp);
    bool open = false;
    for (k = 0; k < count && n < sizeof targ; k++) {
        const char* w = sp->targs;
        const char* r;
        int i;
        size_t wn;
        for (i = 0; i < k; i++) w = strchr(w, '\x06') + 1;
        wn = strcspn(w, "\x06");
        r = vmSpecTArg(vm, sp, k, self, ctargs, one, sizeof one);
        if (!r) r = !wn || (w[0] == '$' && (w[wn - 1] == '@' || self.kind == K_Undefined)) ? VM_TARG_OPEN : "any";
        if (strchr(r, VM_TARG_OPEN[0])) open = true;
        if (sp->alts[0] == '.') {   /* (`T a[][]`: an array of the type argument `T[]`; T not known, `any`, a byte or a word: not looked at, typeArrayOfArraysAt) */
            uint32_t inner;
            const char* text;
            return !open && !fireIsBufferText(r) && vmArrOperandsOfTArg(vm, r, true, &inner, &text) && inner == 13 ? text : NULL;
        }
        if (open && !strncmp(sp->alts, "lambda/", 7)) { r = "any"; open = false; }
        n += (size_t)snprintf(targ + n, sizeof targ - n, "%s%s", k ? "," : "", r[0] ? r : "any");
    }
    if (n + 1 >= sizeof targ) return NULL;
    targ[n++] = '>'; targ[n] = 0;
    if (!strncmp(targ, "lambda/", 7)) {   /* (`undefined lambda<T> l[]`; not known: an array of lambdas with so many parameters) */
        n = vmLambdaFill(targ, 0, n, sizeof targ);
        targ[n] = 0;
        return vmDtTextOfTArg(vm, targ);
    }
    if (!open) return vmDtTextOfTArg(vm, targ);
    {
        const ArrTyped* typed = v.kind == K_Array && leafAlive(v) ? arrOf(v)->typed : NULL;
        const char* has = typed && (typed->flags & TU_CLASS) ? vmArrTArgOf(typed->unit) : NULL;
        uint32_t head = vmArrClassOf(vm, vmDtTextOfTArg(vm, sp->alts));
        vmTTextDisplayAt(targ, n, display, 0, sizeof display);
        if (head) typeArrayOpen(v, has && vmTextSame(vm, targ, n, has, strlen(has), 0), display, head);
    }
    return NULL;
}
/* `rank`: the rank in its low 4 bits; above them the mode of feature level 5 (docs/spec/DEFINED_LITERALS.md; typeArrayAt): 0x10 a parameter (`callOwn`: the
 * list of the running call - a fresh argument is nobody else's), 0x20 TA_KEEP, 0x40 TA_LITERAL */
static void vmTypeArrayCode(Vm* vm, Value* pv, uint32_t code, uint32_t rank, const char* t, OwnList* temp, const OwnList* callOwn, Value self, TArgs ctargs) {
    int mode = (int)((rank >> 4) & (TA_KEEP | TA_LITERAL));
    uint8_t elem, fl;
    uint32_t unit;
    Value unitText;
    rank &= 0xFu;
    if ((code & 0x3F) == 13 && vmArrTextOfParam(t) && !(t = vmArrTextResolved(vm, *pv, t, self, ctargs))) return;
    if (!vmArrayParams(vm, code, t, &elem, &unit, &fl, &unitText)) return;
    if (elem == 11) *pv = typeBuffer(*pv, (int)rank, temp);
    else if (elem == 12) *pv = typeWordBuffer(*pv, (int)rank, temp);
    else *pv = typeArrayAt(*pv, elem, (int)rank, unit, fl, unitText, mode, temp, callOwn);
    if (rank > 1 && rank < 16 && pv->kind == K_Array && !g_unwind.active) {
        /* (the arrays above the innermost ones carry their element type too: from the inside out, each an array of the arrays below it) */
        char code8[8];
        const char* parts[3];
        char* key;
        uint32_t level;
        snprintf(code8, sizeof code8, "%u", (unsigned)(code & 0xBF));
        parts[0] = "["; parts[1] = code8; parts[2] = "]";
        key = fireJoin(parts, 3);
        if (t) { char* inner = key; parts[0] = inner; parts[1] = t; key = fireJoin(parts, 2); free(inner); }
        for (level = rank - 1; level >= 1; level--) {
            uint32_t ac = vmArrClassOf(vm, vmName(vm->prog, key));
            char* inner = key;
            if (!ac) break;
            if (!typeArray(*pv, 13, (int)level, ac, (uint8_t)(TU_CLASS | (code & 0x80 ? TU_FROZEN : 0)), vmConstStrUtf8(vm->prog, g_vmArrClasses[ac - 1].display), 1) || g_unwind.active) break;
            parts[0] = code & 0x80 ? "[141]" : "[13]"; parts[1] = inner;
            key = fireJoin(parts, 2);
            free(inner);
        }
        free(key);
    }
}

/* the DeclaredType text of an array of the class type argument `targ` ("Dog", "List<int>", "lambda/1", an enum), as the compiler writes it for `Dog ds[]`
 * (ClassArrayCode): the same text, so the same entry of g_arrClasses */
static const char* vmDtTextOfTArg(Vm* vm, const char* targ) {
    char text[600], plain[200], head[200];
    const char* lt = strchr(targ, '<');
    size_t hn = lt ? (size_t)(lt - targ) : strlen(targ), n;
    if (!strncmp(targ, "lambda/", 7)) {   /* (the compiler's fcDtOfLambdaTArg) */
        char types[400], shown[300];
        if (lamTArgDecode(targ, types, sizeof types)) { lamTypesDisplay(types, atoi(targ + 7), shown, sizeof shown); snprintf(text, sizeof text, "%s\x01%s", shown, targ); }
        else snprintf(text, sizeof text, "lambda with %d parameter(s)\x01lambda/%d", atoi(targ + 7), atoi(targ + 7));
        return vmName(vm->prog, text);
    }
    if (hn >= sizeof head) return NULL;
    memcpy(head, targ, hn); head[hn] = 0;
    n = (size_t)snprintf(text, sizeof text, "%s\x01%s", vmPlainName(head, plain, sizeof plain), head);
    {   /* (an enum: its declaration behind the name, like `Color cs[]`) */
        uint32_t e, m;
        for (e = 0; e < vm->prog->nenums && !lt; e++)
            if (!strcmp(vm->prog->enums[e].name, targ)) {
                const FireEnum* en = &vm->prog->enums[e];
                n += (size_t)snprintf(text + n, sizeof text - n, "\x02%s%s{", (en->flags & 1) ? "flag " : "", en->name);
                for (m = 0; m < en->count && n < sizeof text; m++)
                    n += (size_t)snprintf(text + n, sizeof text - n, "%s%s=%lld", m ? "," : "", en->members[m].name, (long long)en->members[m].value);
                if (n < sizeof text) n += (size_t)snprintf(text + n, sizeof text - n, "}");
                break;
            }
    }
    if (lt) {   /* (its type arguments: "List<int>" is `List` with \x05int, "Dictionary<string,List<int>>" \x05string\x06List<int>) */
        const char* a = lt + 1;
        int depth = 0;
        if (n + 2 < sizeof text) text[n++] = '\x05';
        for (; *a && n + 2 < sizeof text; a++) {
            if (*a == '<') depth++;
            else if (*a == '>') { if (depth == 0) break; depth--; }
            else if (*a == ',' && depth == 0) { text[n++] = '\x06'; continue; }
            text[n++] = *a;
        }
        text[n < sizeof text ? n : sizeof text - 1] = 0;
    }
    if (n >= sizeof text) return NULL;
    return vmName(vm->prog, text);
}
/* The operands of TypeArray for an array of the type argument `targ` (false: none - a number with a unit, `in cm`, a type that is not known). `inner`:
 * as the element type of an array type ("byte[]", "word[]": buffers). */
static bool vmArrOperandsOfTArg(Vm* vm, const char* targ, bool inner, uint32_t* code, const char** text) {
    size_t n = targ ? strlen(targ) : 0;
    *text = NULL;
    if (!n || targ[0] == '$' || !strcmp(targ, "any") || !strncmp(targ, "in:", 3)) return false;
    {   /* (a number with a width, "int[16]": its arrays are of that width, as `int[16] a[]`; a `byte` that is no element of an array type: a `List<byte>`
         * keeps its bytes in an `int` array. With a unit: only as the element of an array type, "float:m[]") */
        TNum num;
        if (targNumParse(targ, n, &num) && !(inner && !strcmp(targ, "byte"))) {
            if (num.demand && !inner) return false;
            *code = num.isFloat ? (num.bits == 8 ? 5 : num.bits == 16 ? 6 : num.bits == 32 ? 7 : 8) : num.isUnsigned ? 4 : num.bits == 8 ? 1 : num.bits == 16 ? 2 : num.bits == 32 ? 3 : num.bits == 64 ? FIRE_E_INT64 : 4;
            if (num.demand) { char demand[200]; snprintf(demand, sizeof demand, "%s%s", num.isFloat ? "#" : "", num.demand); *text = vmName(vm->prog, demand); }
            return true;
        }
    }
    if (n > 2 && targ[n - 1] == ']' && targ[n - 2] == '[') {
        char in[300], key[400];
        uint32_t c1;
        const char* t1;
        bool frozen = fireIsFrozenArrText(targ, n);
        if (n - 2 >= sizeof in) return false;
        n = fireArrTextElem(targ, n);   /* (an array of `T` with `T` = `defined int[]`: a plain array of `int[]`) */
        memcpy(in, targ, n); in[n] = 0;
        if (!vmArrOperandsOfTArg(vm, in, true, &c1, &t1)) return false;
        if (frozen) c1 |= 0x80;
        snprintf(key, sizeof key, "[%u]%s", (unsigned)c1, t1 ? t1 : "");
        *code = 13; *text = vmName(vm->prog, key);
        return true;
    }
    if (!strcmp(targ, "bool")) { *code = 9; return true; }
    if (!strcmp(targ, "char")) { *code = 10; return true; }
    if (inner && !strcmp(targ, "byte")) { *code = 11; return true; }
    if (inner && !strcmp(targ, "word")) { *code = 12; return true; }
    if (!strncmp(targ, "int", 3) || !strncmp(targ, "float", 5) || !strcmp(targ, "word") || !strcmp(targ, "byte") || (strchr(targ, ':') && !strchr(targ, '<'))) return false;
    *code = 13;
    *text = vmDtTextOfTArg(vm, targ);
    return *text != NULL;
}
/* a value where a type argument that is an array type is declared ("int[]": `T item` with `T` = `int[]`): an array of that element type - one without an
 * element type becomes one when every element fits, as a declaration `int a[]` types it */
static bool vmHoldsArrayText(Vm* vm, Value v, const char* name) {
    char in[300];
    size_t n = strlen(name);
    uint32_t code, unit;
    const char* text;
    uint8_t elem, fl;
    Value unitText;
    bool defined, frozen;
    if (n < 3 || n - 2 >= sizeof in) return true;
    defined = fireIsDefinedArrText(name, n);
    frozen = fireIsFrozenArrText(name, n);
    n = fireArrTextElem(name, n);
    memcpy(in, name, n); in[n] = 0;
    if (!vmArrOperandsOfTArg(vm, in, true, &code, &text)) return v.kind == K_Array || v.kind == K_Buffer;
    if (code == 11 || code == 12) return arrBufFits(v, code == 12);
    if (!vmArrayParams(vm, code, text, &elem, &unit, &fl, &unitText)) return v.kind == K_Array;
    if (frozen) fl |= TU_FROZEN;
    return v.kind == K_Array && (!defined ? arrOfFits(v, elem, unit, fl, unitText)
        : (defined = leafAlive(v) && !arrOf(v)->typed, arrOfFits(v, elem, unit, fl, unitText)) && arrHoldsDefinedAt(v, NULL, defined));
}

/* `T items[]`, `new T[n]`: the array is typed by the type argument when that is int, float, bool or char,
 * a class, an interface, an enum, string (a generic class with its type arguments), an array type or a lambda type - not a
 * number with a unit, `in cm`, word. `text`: `$k@Class` or `$k@`. */
static void vmTypeArrayOfParam(Vm* vm, Value arr, const char* text, Value self, TArgs ctargs) {
    const char* targ = NULL;
    const char* t;
    uint32_t code;
    int k;
    const char* at;
    if (arr.kind != K_Array || !text || text[0] != '$') return;
    k = atoi(text + 1);
    at = strchr(text, '@');
    if (at && at[1]) targ = vmTypeArgOf(vm, self, at + 1, k);
    else targ = vmTArgTextAt(ctargs, (uint32_t)k);
    targ = vmPlainTArg(targ);   /* (an array of `T` is a plain one: a defined array is no type argument) */
    if (!targ || !vmArrOperandsOfTArg(vm, targ, false, &code, &t)) return;
    vmTypeArrayCode(vm, &arr, code, 1, t, NULL, NULL, Undef(), NULL);
}

/* ... a `T` with the unit of the first element (`[u!int].ToList()`: "$=int=1/ *", without the space; "[" in front: `T` is an array of it) */
static void vmTypeArrayOfValue(Vm* vm, VmFrame* fr, const Value* sp, const char* text) {
    const TArg* ta;
    const char* t;
    uint32_t code;
    Value arr = sp[-1];
    if (arr.kind != K_Array || !leafAlive(arr)) return;
    ta = text[0] == '[' ? vmTArgOfNested(vm, fr, sp, text, strlen(text)) : vmTArgOfToken(vm, fr, sp, text, strlen(text));
    if (!ta || !ta->display || !vmArrOperandsOfTArg(vm, vmPlainTArg(ta->display), true, &code, &t)) return;
    vmTypeArrayCode(vm, &arr, code, 1, t, NULL, NULL, Undef(), NULL);
}

static const char* vmFieldWhat(const VmFieldInfo* fi, const char* name, char* what, size_t cap) {
    if (fi->flags & 1) snprintf(what, cap, "Field '%s' (derived as never undefined: nothing in the program stores undefined in it)", name);
    else snprintf(what, cap, "Field '%s'", name);
    return what;
}
/* Does the value go into the field as it is - would vmFieldStore change nothing and throw nothing? The quick answer, for a store whose field is known (the inline
 * cache): the same tests, without a text; false: vmFieldStore decides. */
static FIRE_NOINLINE bool vmFieldFitsAt(Vm* vm, VmFieldInfo* fi, Value x);
FIRE_ALWAYS_INLINE FIRE_FN bool vmFieldFits(Vm* vm, VmFieldInfo* fi, Value x) {
    if (FIRE_UNLIKELY(!fi->plain)) {   /* (what does not depend on the number itself is asked once) */
        fi->plain = 1;
        if (!fi->width && vmFieldFitsAt(vm, fi, Int(1))) fi->plain |= 2;
        if (!fi->width && vmFieldFitsAt(vm, fi, Float(1))) fi->plain |= 4;
    }
    if ((fi->plain & 2) && vmPlain(&x, K_Int)) return true;
    if ((fi->plain & 4) && vmPlain(&x, K_Float)) return true;
    return vmFieldFitsAt(vm, fi, x);
}
static FIRE_NOINLINE bool vmFieldFitsAt(Vm* vm, VmFieldInfo* fi, Value x) {
    if (fi->requiredUnit) {
        VmDemand* d = fi->demand ? fi->demand : (fi->demand = vmDemand(vm, fi->requiredUnit));
        if (d->any ? d->toFloat && x.kind != K_Float : x.unit != d->unit || !(x.kind == K_Float || (x.kind == K_Int && !d->toFloat))) return false;
    }
    if (fi->requiredKind && !vmGuardFits(&x, fi->requiredKind)) return false;
    if (fi->width && x.kind != K_Undefined && !(fi->width & 0x400 ? x.kind == K_Word : x.kind == K_Int && !(fi->width & 0x100) && fire_intFitsWidth(x.i, fi->width & 0xFF, (fi->width & 0x200) != 0))) return false;
    if (fi->requiredType) {
        VmSpec* sp = fi->spec ? fi->spec : (fi->spec = vmSpec(vm, fi->requiredType));
        if (sp->typeParam >= 0 || sp->targs || !vmSpecPasses(sp, x)) return false;
    }
    return !fi->requiredArray && !(fi->arrayOfParam && x.kind == K_Array);
}
/* The checks of a store into a field (of an object, a static one, by Reflect.Set): its unit, kind, type, typed array; `byName` (Reflect.Set):
 * `byte data[]` / `word w[]` turn an array into the buffer a compiled store makes, which belongs to the object. False: the
 * exception is set. */
static bool vmFieldStore(Vm* vm, Value* x, const VmFieldInfo* fi, const char* name, Value obj, OwnList* temp, bool byName) {
    char what[300];
    if (!fi) return true;
    if (fi->requiredUnit) { *x = vmAdaptUnit(vm, *x, fi->requiredUnit); if (g_unwind.active) return false; }
    /* (the text for a message is made only for a value that does not fit) */
    if (fi->requiredKind && !vmGuardFits(x, fi->requiredKind) && vmGuard(x, fi->requiredKind, vmFieldWhat(fi, name, what, sizeof what), false)) return false;
    if (fi->width && x->kind != K_Undefined && !(fi->width & 0x400 ? x->kind == K_Word : x->kind == K_Int && !(fi->width & 0x100) && fire_intFitsWidth(x->i, fi->width & 0xFF, (fi->width & 0x200) != 0))) {
        *x = storeWidth(*x, fi->width);
        if (g_unwind.active) return false;
    }
    if (fi->requiredType) {
        if (x->kind == K_Class && !leafAlive(*x)) { if (vmGuardDead(vm, *x, fi->requiredType, obj, NULL, "Field ")) return false; }
        else if (!vmFitsDeclaredAt(vm, x, fi->requiredType, obj, NULL) && vmGuardMisfit(vm, x, fi->requiredType, obj, NULL, vmFieldWhat(fi, name, what, sizeof what), false)) return false;
    }
    if (fi->requiredArray) {
        Value before = *x;
        vmTypeArrayCode(vm, x, fi->requiredArray & 0xFF, fi->requiredArray >> 8, fi->requiredArrayType ? fi->requiredArrayType : fi->requiredUnit, temp, NULL, obj, NULL);
        if (g_unwind.active) return false;
        /* (the copy of a defined array for a plain field belongs to the object, of a static field to the program - docs/spec/DEFINED_LITERALS.md) */
        if (x->kind == K_Array && x->p != before.p && ownedOf(*x)) {
            if (obj.kind == K_Class && leafAlive(obj)) takeToObject(ownedOf(*x), asObj(obj));
            else if (temp) claimToList(*x, temp, g_globalOwn);
        }
    } else if (fi->arrayOfParam && x->kind == K_Array) {
        vmTypeArrayOfParam(vm, *x, fi->arrayOfParam, obj, NULL);
        if (g_unwind.active) return false;
    } else if (byName && fi->arrayOfParam && x->kind != K_Buffer && x->kind != K_Undefined) return fieldArrayFits(obj, x, 3, temp);
    else if (byName && !(fi->flags & 2) && fi->typeText && (!strcmp(fi->typeText, "byte[]") || !strcmp(fi->typeText, "uint8[]") || !strcmp(fi->typeText, "word[]"))) {
        bool words = fi->typeText[0] == 'w', wasArray = x->kind == K_Array;
        *x = words ? typeWordBuffer(*x, 1, temp) : typeBuffer(*x, 1, temp);
        if (g_unwind.active) return false;
        if (wasArray && x->kind == K_Buffer && obj.kind == K_Class && ownedOf(*x)) takeToObject(ownedOf(*x), asObj(obj));
    }
    return true;
}

/* `*p = x` for a pointer made with `&` (SPEC 8.3): to a field - the assignment to it, with its checks and its probes ... */
static bool vmReflWrite(Vm* vm, VmChunk* caller, Value obj, const char* name, Value value);
static void vmPtrPut(const FireFieldPtr* d, Value obj, Value x) { (void)vmReflWrite(g_vmCur, (VmChunk*)d->ctx, obj, d->name, x); }
/* ... to a variable: the check of its declaration - `=` and the type (as GuardLocalType), `[` and the code, the rank and the text of an array type (as TypeArray), or `T`: the
 * type argument `ctx` was made of the declaration when the address was taken (compiler2.c OpenPointedSpec) - and what the variable is declared as stands behind the \x11. */
typedef struct VmVarPtr { FireFieldPtr d; const char* spec; } VmVarPtr;
static bool vmPtrCheck(const FireFieldPtr* d, Value* x) {
    Vm* vm = g_vmCur;
    const char* spec = ((const VmVarPtr*)d)->spec;
    if (spec[1] == '=') return !vmGuardType(vm, x, spec + 2, Undef(), NULL, d->name, false);
    if (spec[1] == 'T') return !vmGuardType(vm, x, strchr(spec, '\x11') + 1, Undef(), (TArgs)d->ctx, d->name, false);
    {
        char* end;
        uint32_t code = (uint32_t)strtoul(spec + 2, &end, 10), rank = (uint32_t)strtoul(end + 1, &end, 10);
        vmTypeArrayCode(vm, x, code, rank, *end == ',' ? vmName(vm->prog, end + 1) : NULL, g_globalOwn, NULL, Undef(), NULL);
        return !g_unwind.active;
    }
}
static Value vmVarPtr(Vm* vm, Value p, const char* spec, TArgs ta, const char* what) {
    VmProgram* prog = vm->prog;
    VmVarPtr* d;
#ifdef FIRE_NO_GIL
    fire_mutex_lock(&g_registryM);
#endif
    for (d = (VmVarPtr*)prog->varPtrs; d && (d->spec != spec || d->d.ctx != (const void*)ta); d = (VmVarPtr*)d->d.next) { }
    if (!d) {
        d = (VmVarPtr*)fire_calloc(1, sizeof *d);
        if (!d) outOfMemory();
        d->d.name = what; d->d.check = vmPtrCheck; d->d.ctx = ta; d->d.next = (FireFieldPtr*)prog->varPtrs; d->spec = spec;
        prog->varPtrs = &d->d;
    }
#ifdef FIRE_NO_GIL
    fire_mutex_unlock(&g_registryM);
#endif
    return fieldPtrV(p, &d->d);
}

/* What goes through the address of a field declared `defined` is checked like an assignment to it (CppGenerator FieldPtrExpr): its descriptor, made on first use; NULL for any other */
static FireFieldPtr* vmFieldPtrOf(Vm* vm, VmFieldInfo* fi) {
    static const uint8_t kinds[] = { K_Bool, K_Int, K_Float, K_Char, K_String, K_Word };
    FireFieldPtr* d = fi ? (FireFieldPtr*)fi->fieldPtr : NULL;
    uint32_t tag = fi ? fi->requiredKind & 0x1F : 0;
    if (d || !fi || (fi->requiredKind & 0x20) == 0 || tag < 1 || tag > 6 || kinds[tag - 1] == K_String) return d;
    d = (FireFieldPtr*)vmAlloc(&vm->prog->arena, sizeof(FireFieldPtr));
    memset(d, 0, sizeof *d);
    d->name = fi->name;
    d->declared = kinds[tag - 1];
    d->unitless = (fi->requiredKind & 0x80) ? 1 : 0;
    d->text = vmConstStrUtf8(vm->prog, "unitless");
    if (fi->requiredUnit && strncmp(fi->requiredUnit, "any", 3) != 0) {
        VmDemand* dm = vmDemand(vm, fi->requiredUnit);
        if (!dm->any) { d->hasUnit = dm->unit != 0; d->unit = dm->unit; d->text = dm->display; }
    }
    fi->fieldPtr = d;
    return d;
}

/* The frame of the function whose code runs in `fr`: a catch block runs on a pseudo frame of the function that owns its `try` (also one inside another catch block). */
static VmFrame* vmCodeFrame(Vm* vm, VmFrame* fr) {
    while (fr->kind == FR_CATCH) fr = &vm->frames[fr->rec->frame];
    return fr;
}

/* `return r` that leaves a catch block (r has the count of its trip): the value leaves the catch's scopes, the owner of the try returns (exitReturn). */
static void vmCatchReturn(Vm* vm, VmFrame* fr, Value r) {
    OwnList* lists[64];
    int n = 0;
    VmScope* s;
    (void)vm;
    for (s = fr->scope; s && s != fr->rec->scope; s = s->parent) n = scLists(s, lists, n, 64);
    if (n) transferTree(r, lists, n);
    exitReturn(&fr->rec->h, r);
}

/* Does the running call's function scope own it (an argument it was handed - a setter's `value`)? */
static bool vmOwnedByCallScope(VmFrame* fr, Owned* o) {
    VmScope* b = fr->base;
    return o->owner && (o->owner == &b->own || o->owner == &b->temp || o->owner->home == &b->own);
}

/* The lists of the scopes of the running call (innermost first: temporaries, then the scope's own) - what `try take`, `is from local` look at. */
static int vmCallLists(Vm* vm, VmFrame* fr, OwnList** lists, int cap) {
    VmScope* s;
    VmScope* stop = fr->kind == FR_TOP ? NULL : vmStopOf(vm, fr);   /* (the top level: its global scope counts; a fire thread's is the scope of its body) */
    int n = 0;
    for (s = fr->scope; s && s != stop; s = s->parent) {
        n = scLists(s, lists, n, cap);
        if (fr->kind == FR_TOP && s == vm->global) break;
    }
    return n;
}

/* `obj.Prop = x` that calls a setter: does the call hand `x` over to it like `take x` (CopyArgs 5, else 0)? A value of the running accessor call
 * (SetFieldAccessor), a fresh value of the assignment (SetFieldClaim; at a claim site of a setter one the setter call still owns) - the same with or without
 * a probe on the object. */
static uint64_t vmSetterHand(Vm* vm, VmFrame* fr, uint8_t op, uint32_t flags, Value x) {
    Owned* o = ownedOf(x);
    if (!o || x.kind == K_String) return 0;
    if (op == OP_SetFieldAccessor) {
        OwnList* lists[128];
        int ln = vmCallLists(vm, fr, lists, 128);
        return accMine(x, lists, ln, NULL) ? 5 : 0;
    }
    if (op == OP_SetFieldClaim) return ((flags & 2) ? vmOwnedByCallScope(fr, o) : o->owner == &fr->scope->temp) ? 5 : 0;
    return 0;
}

/* The finally a return or a jump goes through: the innermost registered handler of this frame with a finally (it is unregistered). */
static VmHandlerRec* vmFinallyOf(Vm* vm) {
    while (g_handlers && g_handlers->fn == vmCatchFn) {
        VmHandlerRec* r = (VmHandlerRec*)g_handlers;
        if (r->frame != vm->nframes - 1) return NULL;
        if (r->t->finallyAddr >= 0) return r;
        popHandler();   /* (a try without a finally: the `return` leaves it) */
        free(r);
    }
    return NULL;
}
/* `return r` of the top frame (`counted`: r has the count of its trip already) in a try with a finally: the finally runs first, its EndFinally goes on with the return. What belongs
 * to the scopes in between goes along. False: no finally of this frame is left to run. */
static bool vmReturnFinally(Vm* vm, VmFrame* fr, Value r, bool counted) {
    OwnList* lists[64];
    int n = 0;
    VmScope* s;
    VmHandlerRec* fin = vmFinallyOf(vm);
    if (!fin) return false;
    if (!counted) retain(r);
    popHandler();
    for (s = fr->scope; s && s != fin->scope; s = s->parent) n = scLists(s, lists, n, 64);
    if (n) transferTree(r, lists, n);
    vmLeaveTo(vm, fr, fin->scope);
    vm->sp = fin->sp;
    vm->stack[vm->sp++] = r;
    vm->stack[vm->sp++] = Int(FIN_K_RETURN);
    fr->ip = fr->chunk->code + fin->t->finallyAddr;
    free(fin);
    return true;
}

/* The usual call - as many arguments as parameters, nothing special about it, nothing kept for it by the instructions before it, no argument that could change its owner:
 * the frame `fr` + 1, as vmPushCall makes it. False: nothing is done, vmPushCall decides. (`fr` is the top frame, vm->sp is right.) */
FIRE_ALWAYS_INLINE FIRE_FN bool vmPushQuick(Vm* vm, VmFrame* fr, VmProto* p, uint32_t argc, uint32_t drop, Value self, uint8_t kind) {
    VmScope* s;
    VmFrame* f = fr + 1;
    Value* a = vm->stack + vm->sp - argc;
    uint32_t i;
    if (!p->quick || (int32_t)argc != p->nparams || vm->nframes >= vm->frameLimit || vm->sp + argc >= vm->spLimit || FIRE_STACK_LOW()) return false;
    if (vm->pendingArgNames != NULL || vm->holdNext != NULL || (vm->ovError | (vm->pendingTArgsFor == 1)) != 0) return false;
    if (vm->copyMask != 0) {   /* (a number, a text: nothing to move, except for `ref`, `flat` and `copy`) */
        uint64_t m = vm->copyMask;
        for (i = 0; i < argc; i++, m >>= 4) if ((m & 15u) != 0 && ((m & 15u) < 4 || VM_OWNABLE(a[i]))) return false;
        vm->copyMask = 0;
    }
    s = scNew(vm, vm->global);
    if (FIRE_UNLIKELY(s->cap < argc + 4)) scReserve(s, argc + 4);
    for (i = 0; i < argc; i++) { retainQ(a[i]); s->slots[i] = a[i]; }
    s->n = s->hi = argc;
    vm->sp -= argc + drop;
    vm->nframes++;
    vm->pendingExplicit = 0;
    f->chunk = p->chunk;
    f->ip = p->chunk->code;
    f->scope = s;
    f->base = s;
    f->self = self;
    f->proto = p;
    f->ctargs = NULL;
    f->spBase = vm->sp;
    f->kind = kind;
    f->catchEnded = 0;
    f->retMode = RM_PUSH;
    f->nheld = 0;
    f->frzInit = NULL;
    f->rec = NULL;
    f->nfin = vm->nfin;
    f->accBase = g_acc.top;
    f->holdTo = NULL;
    if (FIRE_UNLIKELY(pollSignals())) f->ip = g_vmUnwindStub;   /* (the safe point at a function's entry) */
    return true;
}
/* May the frame `fr` end the quick way: a call or a constructor without a `try`, an accessor or a frozen object on the way, called from the bytecode of this run? */
FIRE_ALWAYS_INLINE FIRE_FN bool vmReturnsQuick(const Vm* vm, const VmFrame* fr, int32_t base) {
    const Handler* h = g_handlers;
    return (fr->kind == FR_CALL || fr->kind == FR_CTOR) && vm->nframes - 1 > base && fr->nheld == 0 && fr->frzInit == NULL && vm->dead == NULL && g_acc.top <= fr->accBase
        && !(h && h->fn == vmCatchFn && ((const VmHandlerRec*)h)->frame >= vm->nframes - 1);
}

/* What a place in the code found for a class (its inline cache): the method to call, and - when that method does nothing but read or write one field, or one element
 * of the array in a field - the field: then the interpreter does that itself and no call is made. One per method, class and type arguments. */
typedef struct VmDirect {
    VmClass* c;
    VmProto* proto;
    const void* targs;         /* (a method with specializations: the type arguments of the object) */
    int32_t field;             /* the index of the field, -1: the method has to run */
    uint8_t guard;             /* the DeclaredKind of the value that comes out or goes in, 0: any */
    VmFieldInfo* fi;           /* (a setter: what the field declares) */
    struct VmDirect* next;
} VmDirect;
enum { VD_CALL, VD_GET, VD_SET, VD_AT, VD_PUT };
#define VD_IS(o) ((uint32_t)(b - q->code) < q->ncode && vmPlainOp(*b) == (o))
#define VD_16(at) ((uint32_t)(b[at] | (b[(at) + 1] << 8)))
/* Is the code of `p` the one of a getter (VD_GET), a setter (VD_SET), `return this.f[i]` (VD_AT) or `this.f[i] = v` (VD_PUT)? The index of its field; `guard`: the kind
 * its value is checked for. A field its own class may not read, one of a frozen object that is written: no. */
static int32_t vmDirectField(VmClass* c, VmProto* p, int what, uint8_t* guard, VmFieldInfo** field) {
    const VmChunk* q = p->chunk;
    const uint8_t* b = q->code;
    const char* name;
    VmClass* declaring = NULL;
    VmFieldInfo* fi;
    int32_t at;
    bool index = what == VD_AT || what == VD_PUT;
    *guard = 0;
    if (p->isStatic || p->typeParamCount > 0 || p->nparams != (what == VD_GET ? 0 : what == VD_PUT ? 2 : 1)) return -1;
    if (index) {
        if (!VD_IS(OP_GuardLocal) || VD_16(1) != 0 || (b[3] & 0x5F) != 1) return -1;   /* (an int; its unit: none) */
        if (!(b[3] & 0x80)) return -1;
        b += 8;
    }
    if (what == VD_SET || what == VD_PUT) {
        if (VD_IS(OP_GuardLocal) && VD_16(1) == (what == VD_PUT ? 1u : 0u)) { *guard = (uint8_t)(((b[3] & 0x7F) + 1) | (b[3] & 0x80)); b += 8; }
        else if (what == VD_PUT) return -1;
    }
    if (!VD_IS(OP_LoadThis)) return -1;
    b++;
    if (what == VD_SET) {
        if (!VD_IS(OP_LoadLocal) || VD_16(1) != 0 || VD_16(3) != 0) return -1;
        b += 5;
        if (!VD_IS(OP_SetFieldClaim) && !VD_IS(OP_SetField)) return -1;
    } else if (!VD_IS(OP_GetField)) return -1;
    name = q->kname[VD_16(1)];
    b += VD_IS(OP_SetFieldClaim) ? 4 : 3;
    if (index) {
        if (!VD_IS(OP_LoadLocal) || VD_16(1) != 0 || VD_16(3) != 0) return -1;
        b += 5;
        if (what == VD_PUT) { if (!VD_IS(OP_LoadLocal) || VD_16(1) != 0 || VD_16(3) != 1) return -1; b += 5; }
        if (!VD_IS(what == VD_PUT ? OP_ArraySet : OP_ArrayGet)) return -1;
        b++;
    }
    if (what == VD_SET || what == VD_PUT) {
        if (!VD_IS(OP_Pop)) return -1;
        b++;
        if (VD_IS(OP_ReleaseTemps)) b++;
        if (!VD_IS(OP_LoadConst) || q->k[VD_16(1)].kind != K_Undefined) return -1;
        b += 3;
    } else {
        if (what == VD_AT && VD_IS(OP_CheckUnit)) {   /* (`unitless` in front of the check for a number without a unit) */
            const char* u = q->kname[VD_16(1)];
            if (!u || strcmp(u[0] == '#' ? u + 1 : u, "unitless") != 0) return -1;
            b += 3;
            if (!VD_IS(OP_GuardTop)) return -1;
        }
        if (VD_IS(OP_GuardTop)) { *guard = (uint8_t)(b[1] + 1); if (what == VD_AT) *guard |= 0x80; b += 4; }
    }
    if (!VD_IS(OP_Return)) return -1;
    at = vmFieldIndex(c, name);
    fi = at < 0 ? NULL : (VmFieldInfo*)vmFieldInfo(c, name, &declaring);
    if (at < 0 || (fi && fi->access && !vmAccessAllowed(p->chunk, declaring, fi->access)) || ((what == VD_SET || what == VD_PUT) && (c->flags & VC_FROZEN))) return -1;
    if (index && (!fi || !fi->arrayOfParam)) return -1;   /* (`T items[]`: the array itself holds values of the type argument only, the check of the result is done) */
    *field = fi;
    return at;
}
/* The entry for the method `p` found for an object `o` of the class `c`. */
static FIRE_NOINLINE VmDirect* vmDirectOf(Vm* vm, VmClass* c, VmProto* p, Value o, int what) {
    const void* targs = p->nspecs != 0 && o.kind == K_Class ? (const void*)objTArgs(asObj(o)) : NULL;
    VmDirect* d;
    uint32_t i;
    for (d = p->direct; d; d = d->next) if (d->c == c && d->targs == targs) return d;
    d = (VmDirect*)vmAlloc(&vm->prog->arena, sizeof(VmDirect));
    memset(d, 0, sizeof *d);
    d->c = c;
    d->proto = p;
    d->targs = targs;
    d->field = -1;
    if (what == VD_PUT && p->nspecs != 0) {   /* (`list[i] = v` of a List<int>: the method for the type argument, asked with an index and a number) */
        Value args[2];
        args[0] = Int(0); args[1] = Int(0);
        p = vmSpecializationFor(vm, d->proto, o, args, 2);
        if (p == d->proto) { args[1] = Float(0); p = vmSpecializationFor(vm, d->proto, o, args, 2); }
        if (p != d->proto) d->field = vmDirectField(c, p, what, &d->guard, &d->fi);
        if (d->field >= 0 && (d->guard & 0x1F) != (args[1].kind == K_Int ? 2 : 3)) d->field = -1;
    } else if (what != VD_CALL && !(what != VD_AT && p->nspecs != 0)) {
        d->field = vmDirectField(c, p, what, &d->guard, &d->fi);
        for (i = 0; i < p->nspecs && d->field >= 0; i++) {   /* (whichever runs, it reads the same element) */
            VmFieldInfo* fi = NULL;
            uint8_t guard;
            if (vmDirectField(c, p->specs[i], what, &guard, &fi) != d->field) d->field = -1;
            else if (guard) d->guard = 0x80;   /* (numbers without a unit are what every one of them gives as it is) */
        }
    }
    d->next = p->direct;
    p->direct = d;
    return d;
}
#undef VD_IS
#undef VD_16
/* The element `i` of the array in the field of `d`, when it is one every way gives as it is: false - the method has to run. */
FIRE_ALWAYS_INLINE FIRE_FN bool vmDirectAt(const VmDirect* d, Value o, Value i, Value* out) {
    Value a = objFields(asObj(o))[d->field];
    const Arr* arr;
    if (a.kind != K_Array || !VM_INT(&i) || !leafAlive(a)) return false;
    arr = arrOf(a);
    if ((uint64_t)i.i >= arr->length) return false;
    if (arr->typed) {
        const ArrTyped* t = arr->typed;
        if (!t->packed) *out = arrElemGet((Arr*)arr, (FireLen)i.i);
        else if (t->elem == E_I64 && ((const FireInt*)t->data)[i.i] != FIRE_INT_UNDEF && !(t->flags & (TU_UNIT | TU_DIMONLY | TU_ANY))) { *out = Int(((const FireInt*)t->data)[i.i]); return true; }
        else *out = arrPackedGet(arr, (FireLen)i.i);
    } else *out = arrElemGet((Arr*)arr, (FireLen)i.i);
    if (VM_INT(out) || VM_FLOAT(out)) return true;
    if (d->guard || out->kind == K_Undefined) return false;
    return !VM_OWNABLE(*out) || leafAlive(*out);
}

/* A lambda of the VM is called from the bytecode: its frame (the arguments, then the captures as the slots behind the parameters). */
static void vmLamEnter(Vm* vm, Lam* l) {
    VmProto* p = vmLamProto(l);
    uint32_t argc = vm->sp, ncaps = l->ncaps - 1, i;
    VmFrame* f;
    (void)argc;
    f = &vm->frames[vm->nframes - 1];
    f->ctargs = l->targs ? l->targs : f->ctargs;
    for (i = 0; i < ncaps; i++) {
        Value c = lamCaps(l)[i];
        if (((p->captureCopyMask >> i) & 1) && ownedOf(c)) {   /* (ownedOf: alive - leafAlive knows no lambdas) */
            c = copyValue(c, true, &f->base->own);
            if (g_unwind.active) return;
        }
        scDefine(f->base, c);
    }
}
static Value vmLamThunk(Value lam, const Value* args) {
    Vm* vm = g_vmCur;
    Lam* l = lamOf(lam);
    VmProto* p = vmLamProto(l);
    int i, argc = (int)l->nparams;
    int32_t base;
    if (!vmRoom(vm, argc)) return Undef();
    for (i = 0; i < argc; i++) vm->stack[vm->sp++] = args[i];
    vmPushCall(vm, p, argc, 0, l->on, FR_NESTED);
    vmLamEnter(vm, l);
    base = vm->nframes - 1;
    vm->ret = Undef();
    if (g_unwind.active) { vm->nframes--; return Undef(); }
    vmRun(vm, base);
    if (g_unwind.active) return Undef();
    return vm->ret;
}

/* A method of the program on an object or a value, called from C (an operator, GetIndex of a foreach over an object): its result (a count for the trip). */
static bool vmBinaryOperator(Vm* vm, int vop, int32_t base, Value* sp) {
    static const char* const vmOperatorNames[VOP_COUNT_] = { "operator+", "operator-", "operator*", "operator/", "operator%", "operator^", "operator&", "operator|", "operator#",
        "operator<<", "operator>>", "operator>>>", "operator==", "operator!=", "operator<", "operator<=", "operator>", "operator>=" };
    Value a = sp[-2];
    VmClass* c = vmClassOfValue(vm, a);
    VmProto* m;
    if (!c) return false;   /* (a destroyed one too) */
    if (FIRE_LIKELY((c->noOps >> vop) & 1u)) { vm->pendingExplicit = 0; vm->ovError = 0; return false; }   /* (as vmFindMethod leaves them) */
    if (!vm->prog->opNames[vop]) vm->prog->opNames[vop] = vmName(vm->prog, vmOperatorNames[vop]);
    m = vmFindMethod(vm, c, vm->prog->opNames[vop], 1, &sp[-1], a, NULL);
    /* (NULL: no method of that name and one parameter in the class and its bases, whatever stands on the right. Under the GIL, as the inline caches; a plugin's
     * `class extends` may bring the operator later: vmPlForget) */
    if (!m) { c->noOps |= 1u << vop; return false; }
    (void)base;
    vmPushCall(vm, m, 1, 1, a, FR_CALL);
    return true;
}

/* What was kept for the next call, when that call failed and was resumed: it is not for the one after it. */
static FIRE_COLD void vmForgetCall(Vm* vm) {
    vm->copyMask = 0;
    vm->pendingArgNames = NULL;
    vm->pendingTArgs = NULL; vm->pendingTArgsFor = 0; vm->pendingExplicit = 0;
    vm->pendingExact = NULL;
    vm->awaitNext = 0;
    vm->initNext = false;
}
#ifdef VM_FUSED
static const uint8_t vmTests[] = { 2, 5, 1, 3, 4, 6 };   /* ==, !=, <, <=, >, >=: 1 smaller, 2 equal, 4 greater */
#endif
/* `x.Take...()`: where TakeLocal, and what a mode takes along, go to - the block the call is in (the others do not look at it) */
#define OWN_HERE (ownId == OM_TakeLocal || (int)argc > baseArgs ? vmOwnAt(vm, fr, ip - 1, 0) : &fr->scope->own)
static void vmRun(Vm* vm, int32_t base) {
    Value* const st = vm->stack;
    VmFrame* fr;
    const uint8_t* ip;
    Value* sp;
    VmProgram* const prog = vm->prog;
    Value gives = Undef();  /* (a static field that failed: staticFailed) */
    uint32_t lamArgc = 0;   /* (OP_Call's number of arguments: callLambdaValue) */
    uint32_t op;
#ifdef VM_LABELS
#ifdef __clang__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Winitializer-overrides"
#else
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Woverride-init"
#endif
#define VM_LABEL(name) [OP_##name] = &&L_##name,
    #ifdef VM_FUSED
#define VM_FULABEL(name, first) [FU_##name] = &&F_##name,
#define VM_BLOCKLABELS [FU_BlockIn] = &&F_BlockIn, [FU_BlockOut0] = &&F_BlockOut0, [FU_BlockOut1] = &&F_BlockOut1, [FU_BlockOut2] = &&F_BlockOutN, [FU_BlockOut3] = &&F_BlockOutN, \
        [FU_BlockOut4] = &&F_BlockOutN, [FU_BlockOutN] = &&F_BlockOutN
#else
#define VM_FULABEL(name, first)
#define VM_BLOCKLABELS
#endif
    static const void* const labels[256] = { [0 ... 255] = &&dispatch, VM_HOT(VM_LABEL) VM_FUSES(VM_FULABEL) VM_BLOCKLABELS };
#undef VM_LABEL
#undef VM_FULABEL
#ifdef __clang__
#pragma clang diagnostic pop
#else
#pragma GCC diagnostic pop
#endif
#endif
    RELOAD();
    for (;;) {
    next:
        if (FIRE_UNLIKELY(g_vmLook.any)) {
            if (g_dbgArmed) { SYNC(); vmDbgStep(vm); RELOAD(); }   /* (the debugger, vm_debug.c) */
            /* (another thread is inside a section of the globals: a fire thread that reads them waits until it is over - vm_threads.c) */
            if (!g_curSection && vmSectReads(vm, ip, sp)) { SYNC(); sectReadWait(); CHECK(); }
            op = vmPlainOp(*ip++);
        }
        else op = *ip++;
    again:
#ifdef VM_LABELS
        goto *labels[op];
    dispatch:
#endif
        switch (op) {
#ifdef VM_FUSED
        /* ---- joined instructions (vm_fuse.c): the usual case, else - before anything is touched - the group as it was written (`plain`) ---- */
#define FU_LOCAL(v, p) { uint32_t d_ = U16(p), s_ = U16((p) + 2); const VmScope* c_ = fr->scope; while (d_-- && c_->parent) c_ = c_->parent; if (FIRE_UNLIKELY(s_ >= c_->hi)) goto plain; v = &c_->slots[s_]; }
#define FU_LL const Value* a; const Value* b; FU_LOCAL(a, ip) FU_LOCAL(b, ip + 5)
#define FU_LC const Value* a; const Value* b = &fr->chunk->k[U16(ip + 5)]; FU_LOCAL(a, ip)
#define FU_SL const Value* a = &sp[-1]; const Value* b; FU_LOCAL(b, ip)
#define FU_SC const Value* a = &sp[-1]; const Value* b = &fr->chunk->k[U16(ip)];
#define FU_ARITH(put, len, sign, isign) \
            if (VM_INT(a) && VM_INT(b)) { *(put) = Int(FIRE_INT_CUT((int64_t)((uint64_t)a->i isign (uint64_t)b->i))); } \
            else if (VM_FLOAT(a) && VM_FLOAT(b)) { *(put) = Float(a->f sign b->f); } \
            else goto plain; \
            ip += (len);
#define FU_ARITH4(name, sign) \
        VM_FU(name##LL) { FU_LL FU_ARITH(sp, 10, sign, sign) sp++; NEXT; } \
        VM_FU(name##LC) { FU_LC FU_ARITH(sp, 8, sign, sign) sp++; NEXT; } \
        VM_FU(name##SL) { FU_SL FU_ARITH(sp - 1, 5, sign, sign) NEXT; } \
        VM_FU(name##SC) { FU_SC FU_ARITH(sp - 1, 3, sign, sign) NEXT; }
        FU_ARITH4(Add, +)
        FU_ARITH4(Sub, -)
        FU_ARITH4(Mul, *)
        VM_FU(ModLC) { FU_LC if (!(VM_INT(a) && VM_INT(b) && b->i > 0)) goto plain; *sp++ = Int(a->i % b->i); ip += 8; NEXT; }
        VM_FU(ModSC) { FU_SC if (!(VM_INT(a) && VM_INT(b) && b->i > 0)) goto plain; sp[-1] = Int(a->i % b->i); ip += 3; NEXT; }
        /* (a comparison and the jump behind it: smaller, equal, greater is a bit each, and each operator the bits it is true for; a NaN has an order of its own) */
#define FU_TEST(cmp, len, drop) \
            const uint8_t* q = ip + (len); \
            uint32_t is; \
            if ((VM_INT(a) && VM_INT(b)) || (vmPlain(a, K_Char) && vmPlain(b, K_Char))) is = (uint32_t)((a->i > b->i) - (a->i < b->i) + 1); \
            else if (VM_FLOAT(a) && VM_FLOAT(b) && a->f == a->f && b->f == b->f) is = (uint32_t)((a->f > b->f) - (a->f < b->f) + 1); \
            else goto plain; \
            if (*q == OP_ReleaseTemps) { if (FIRE_UNLIKELY(fr->scope->temp.head != NULL)) goto plain; q++; } \
            sp -= (drop); \
            ip = ((cmp) >> is) & 1u ? q + 3 : fr->chunk->code + U16(q + 1); \
            NEXT;
#define FU_OF(op) vmTests[(op) - OP_Eq]
        VM_FU(TestLL) { FU_LL FU_TEST(FU_OF(ip[9]), 10, 0) }
        VM_FU(TestLC) { FU_LC FU_TEST(FU_OF(ip[7]), 8, 0) }
        VM_FU(TestLG) {
            const Value* a;
            const Value* b;
            uint32_t slot = U16(ip + 5);
            VmScope* g = vmGlobalsOf(vm, slot);
            if (slot >= g->hi) goto plain;
            b = &g->slots[slot];
            FU_LOCAL(a, ip)
            { FU_TEST(FU_OF(ip[7]), 8, 0) }
        }
        VM_FU(TestSL) { FU_SL FU_TEST(FU_OF(ip[4]), 5, 1) }
        VM_FU(TestSC) { FU_SC FU_TEST(FU_OF(ip[2]), 3, 1) }
        VM_FU(TestLt) VM_FU(TestLtEq) VM_FU(TestGt) VM_FU(TestGtEq) VM_FU(TestEq) VM_FU(TestNotEq) { const Value* a = &sp[-2]; const Value* b = &sp[-1]; FU_TEST(FU_OF(vmPlainOp(op)), 0, 2) }
        VM_FU(PushLL) { FU_LL sp[0] = *a; sp[1] = *b; sp += 2; ip += 9; NEXT; }
        VM_FU(ElemL) {
            FU_SL
            Arr* arr;
            Value e;
            if (a->kind != K_Array || !VM_INT(b) || !leafAlive(*a) || g_isThread) goto plain;
            arr = arrOf(*a);
            if (FIRE_UNLIKELY((uint64_t)b->i >= arr->length)) goto plain;
            e = arrElemGet(arr, (FireLen)b->i);
            if (FIRE_UNLIKELY(isRef(e))) holdTemp(e, &fr->scope->temp);
            sp[-1] = e;
            ip += 5;
            NEXT;
        }
#define FU_FIELD(o, at, len) \
            const VmChunk* ch = fr->chunk; \
            uint32_t off = (uint32_t)(ip + (at) - ch->code); \
            Value x; \
            if ((o)->kind != K_Class || !leafAlive(*(o)) || !ch->icCls || ch->icCls[off] != asObj(*(o))->cls || (uintptr_t)ch->icPtr[off] >= VM_IC_INDEXES) goto plain; \
            x = objFields(asObj(*(o)))[(intptr_t)ch->icPtr[off]]; \
            if (FIRE_UNLIKELY(isRef(x))) holdTemp(x, &fr->scope->temp); \
            *sp++ = x; \
            ip += (len); \
            NEXT;
        VM_FU(FieldThis) { const Value* o = &fr->self; FU_FIELD(o, 0, 3) }
        VM_FU(FieldL) { const Value* o; FU_LOCAL(o, ip) { FU_FIELD(o, 4, 7) } }
        VM_FU(StepThis) {   /* (ip + 1: GetField, ip + 5: LoadConst, ip + 9: which operation, ip + 11: SetField) */
            const VmChunk* ch = fr->chunk;
            uint32_t off = (uint32_t)(ip - ch->code), cls;
            const Value* o = &fr->self;
            const Value* k = &ch->k[U16(ip + 6)];
            VmFieldInfo* fi = NULL;
            uintptr_t put;
            int64_t n;
            Value* x;
            Value r;
            if (o->kind != K_Class || !leafAlive(*o) || !ch->icCls || (asObj(*o)->h.flags & 2) || g_isThread) goto plain;
            cls = asObj(*o)->cls;
            if (ch->icCls[off + 1] != cls || ch->icCls[off + 11] != cls || (uintptr_t)ch->icPtr[off + 1] >= VM_IC_INDEXES) goto plain;
            put = (uintptr_t)ch->icPtr[off + 11];
            if (put >= VM_IC_INDEXES) { if (put & 1) goto plain; fi = (VmFieldInfo*)put; put = fi->index - 1; }
            x = &objFields(asObj(*o))[(uintptr_t)ch->icPtr[off + 1]];
            if (put != (uintptr_t)ch->icPtr[off + 1] || !VM_INT(x) || !VM_INT(k)) goto plain;
            if (FIRE_UNLIKELY((ip[9] == OP_Sub || ip[9] == OP_StepSub) ? fire_sub64Over(x->i, k->i, &n) : fire_add64Over(x->i, k->i, &n)) || FIRE_INT_CUT(n) != n) goto plain;
            r = Int(n);
            if (fi && !vmFieldFits(vm, fi, r)) goto plain;
            vm->initNext = false;
            *x = r;
            ip += 16;
            NEXT;
        }
        /* (what is no object needs no owner: a variable's first value, a store) */
#define FU_DONE if (*ip == OP_ReleaseTemps && fr->scope->temp.head == NULL) ip++; NEXT;
        VM_FU(Declare) {
            VmScope* s = fr->scope;
            if (VM_OWNABLE(sp[-1]) || s->n != s->hi || s->n >= s->cap) goto plain;
            sp--;
            retainQ(*sp);
            s->slots[s->n] = *sp;
            s->hi = ++s->n;
            ip += 4;
            FU_DONE
        }
        VM_FU(StoreL) {
            const Value* x;
            if (VM_COUNTED(sp[-1])) goto plain;
            FU_LOCAL(x, ip + 4)
            if (isRef(*x)) goto plain;
            *(Value*)x = *--sp;
            ip += 8;
            FU_DONE
        }
        VM_FU(StoreG) {
            uint32_t slot = U16(ip + 4);
            VmScope* g = vm->global;
            if (VM_COUNTED(sp[-1]) || slot < vm->sharedCount || slot >= g->hi || isRef(g->slots[slot])) goto plain;
            g->slots[slot] = *--sp;
            ip += 6;
            FU_DONE
        }
        VM_FU(PopTemps) if (FIRE_UNLIKELY(fr->scope->temp.head != NULL)) goto plain; sp--; ip++; NEXT;
        VM_FU(LoopEnd) {   /* (`i++` or `i = i + 1` and the jump back: with its safe point) */
            const Value* x;
            const uint8_t* q = ip + 7;
            const Value* k = &fr->chunk->k[U16(ip + 4)];
            uint32_t to;
            int64_t n;
            bool over;
            FU_LOCAL(x, ip)
            if (!VM_INT(x) || fr->scope->temp.head != NULL || (fr->catchEnded & 1)) goto plain;
            over = (ip[6] & 1) ? fire_sub64Over(x->i, k->i, &n) : fire_add64Over(x->i, k->i, &n);
            if (FIRE_UNLIKELY((ip[6] & 4) && (over || FIRE_INT_CUT(n) != n))) goto plain;
            ((Value*)x)->i = FIRE_INT_CUT(n);
            if (*q == OP_ReleaseTemps) q++;
            to = U16(q + 1);
            ip = q + 3;
            VM_LOOP_POINT(to, 3);
            ip = fr->chunk->code + to;
            NEXT;
        }
        /* (a block without a scope of its own: vm_block.c) */
        VM_FU(BlockIn) if (FIRE_UNLIKELY(fr->scope->temp.head != NULL)) vmBlockAside(vm, fr, ip); NEXT;
#define FU_BLOCKOUT(s) if (FIRE_UNLIKELY((s)->temp.head != NULL) || FIRE_UNLIKELY((s)->blocks != NULL) || FIRE_UNLIKELY(g_pool.top > (s)->own.mark)) { SYNC(); vmBlockEnd(vm, fr, ip - 1); }
        VM_FU(BlockOut0) { VmScope* s = fr->scope; FU_BLOCKOUT(s) NEXT; }
        VM_FU(BlockOut1) { VmScope* s = fr->scope; FU_BLOCKOUT(s) s->hi = --s->n; releaseQ(s->slots[s->n]); NEXT; }
        case FU_BlockOut2: case FU_BlockOut3: case FU_BlockOut4: VM_FU(BlockOutN) {
            VmScope* s = fr->scope;
            uint32_t n = op == FU_BlockOutN ? vmBlockAt(fr->chunk, ip - 1)->n : op - FU_BlockOut0;
            FU_BLOCKOUT(s)
            do { --s->n; releaseQ(s->slots[s->n]); } while (--n);
            s->hi = s->n;
            NEXT;
        }
        plain:
            op = vmPlainOp(op);
            goto again;
#endif

        VM_OP(LoadConst) PUSH(fr->chunk->k[U16(ip)]); ip += 2; NEXT;
        VM_OP(Pop) sp--; NEXT;
        VM_OP(Dup) *sp = sp[-1]; sp++; NEXT;
        case OP_Swap: { Value t = sp[-1]; sp[-1] = sp[-2]; sp[-2] = t; break; }
        case OP_RotateUnderTop: { Value c = sp[-1], b = sp[-2], a = sp[-3]; sp[-3] = b; sp[-2] = a; sp[-1] = c; break; }
        VM_OP(LoadLocal) {
            VmScope* s = scAncestor(fr->scope, U16(ip));
            uint32_t slot = U16(ip + 2);
            ip += 4;
            if (FIRE_LIKELY(slot < s->hi)) *sp = s->slots[slot]; else *sp = Undef();
            sp++;
            NEXT;
        }
        VM_OP(StoreLocalPop) {   /* (a number over a number, the usual case: no counts) */
            VmScope* s = scAncestor(fr->scope, U16(ip));
            uint32_t slot = U16(ip + 2);
            if (FIRE_LIKELY(slot < s->hi) && !isRef(sp[-1]) && !isRef(s->slots[slot])) { ip += 4; sp--; s->slots[slot] = *sp; NEXT; }
            goto storeLocal;
        }
        VM_OP(StoreLocal) storeLocal: {
            VmScope* s = scAncestor(fr->scope, U16(ip));
            uint32_t slot = U16(ip + 2);
            Value v = sp[-1], old;
            Value* x;
            ip += 4;
            x = scSlot(s, slot);
            old = *x;
            retain(v);
            *x = v;
            if (FIRE_UNLIKELY(isRef(old))) { SYNC(); release(old); }
            if (op == OP_StoreLocalPop) sp--;
            break;
        }
        VM_OP(LoadGlobal) {
            uint32_t slot = U16(ip);
            VmScope* g = vmGlobalsOf(vm, slot);
            ip += 2;
            if (FIRE_LIKELY(slot < g->hi)) { *sp = g->slots[slot]; if (FIRE_UNLIKELY(isRef(*sp))) holdTemp(*sp, &fr->scope->temp); } else *sp = Undef();
            sp++;
            NEXT;
        }
        VM_OP(StoreGlobalPop) {
            uint32_t slot = U16(ip);
            VmScope* g = vm->global;
            if (FIRE_LIKELY(slot >= vm->sharedCount && slot < g->hi) && !isRef(sp[-1]) && !isRef(g->slots[slot])) { ip += 2; sp--; g->slots[slot] = *sp; NEXT; }
            goto storeGlobal;
        }
        case OP_StoreGlobal: storeGlobal: {
            uint32_t slot = U16(ip);
            Value v = sp[-1], old;
            Value* x;
            ip += 2;
            if (FIRE_UNLIKELY(slot < vm->sharedCount)) {   /* (a fire thread writes a global of the main program: a section, rule 10) */
                SYNC();
                if (!vmStoreShared(vm, vm->top->global, slot, v, "A global variable")) CHECK();
                if (op == OP_StoreGlobalPop) sp--;
                break;
            }
            x = scSlot(vm->global, slot);
            old = *x;
            retain(v);
            *x = v;
            if (FIRE_UNLIKELY(isRef(old))) { SYNC(); release(old); }
            if (op == OP_StoreGlobalPop) sp--;
            break;
        }
        VM_OP(DeclareLocal) {
            VmScope* s = fr->scope;
            sp--;
            if (FIRE_LIKELY(s->n == s->hi && s->n < s->cap)) { retainQ(*sp); s->slots[s->n] = *sp; s->hi = ++s->n; NEXT; }
            scDefine(s, *sp);
            NEXT;
        }

        /* ---- arithmetic: the fast path of the generated code inline, the rest in the runtime; an object on the left: its operator ---- */
        /* (two floats in the same unit: what add, sub, lt ... of the runtime give; NaN has an order of its own there, compareNumeric) */
#define VM_FLOATS(a, b) ((a).kind == K_Float && (b).kind == K_Float && (a).unit == (b).unit)
#define VM_FLOATS_ORDERED(x, y) (VM_FLOATS(x, y) && (x).f == (x).f && (y).f == (y).f)
#define VM_OPERATOR(vop) if (FIRE_UNLIKELY(sp[-2].kind == K_Class)) { SYNC(); if (vmBinaryOperator(vm, vop, base, sp)) { RELOAD(); break; } CHECK(); }
        VM_OP(Add) if (VM_INTS()) { sp--; sp[-1].i = FIRE_INT_CUT((int64_t)((uint64_t)sp[-1].i + (uint64_t)sp->i)); NEXT; }
            if (VM_FLOATS2()) { sp--; sp[-1].f = sp[-1].f + sp->f; NEXT; }
            /* fall through */
        case OP_StepAdd: {
            Value b, a;
            if (op == OP_StepAdd) sp[-1] = stepOf(sp[-2], sp[-1]);
            VM_OPERATOR(VOP_ADD)
            b = POP(); a = sp[-1];
            if (FIRE_LIKELY(a.kind == K_Int && b.kind == K_Int && a.unit == b.unit)) sp[-1] = IntOp((int64_t)((uint64_t)a.i + (uint64_t)b.i), a.unit, a, b);
            else if (VM_FLOATS(a, b)) sp[-1] = Float(a.f + b.f, a.unit);
            else { SYNC(); sp[-1] = addR(a, b, &fr->scope->temp); CHECK(); }
            break;
        }
        VM_OP(Sub) if (VM_INTS()) { sp--; sp[-1].i = FIRE_INT_CUT((int64_t)((uint64_t)sp[-1].i - (uint64_t)sp->i)); NEXT; }
            if (VM_FLOATS2()) { sp--; sp[-1].f = sp[-1].f - sp->f; NEXT; }
            /* fall through */
        case OP_StepSub: {
            Value b, a;
            if (op == OP_StepSub) sp[-1] = stepOf(sp[-2], sp[-1]);
            VM_OPERATOR(VOP_SUB)
            b = POP(); a = sp[-1];
            if (FIRE_LIKELY(a.kind == K_Int && b.kind == K_Int && a.unit == b.unit)) sp[-1] = IntOp((int64_t)((uint64_t)a.i - (uint64_t)b.i), a.unit, a, b);
            else if (VM_FLOATS(a, b)) sp[-1] = Float(a.f - b.f, a.unit);
            else { SYNC(); sp[-1] = sub(a, b); CHECK(); }
            break;
        }
        case OP_ArithChecked: {   /* (`x += y`, `x++`: the operation as the compound assignment does it - a whole number that does not fit throws; SPEC 1.1) */
            uint32_t k = *ip++;
            Value b, a;
            if (k == OP_CheckElementWidth) {   /* (an element of an array whose type is not known: whole numbers are checked, a float is rounded by the store) */
                if ((sp[-3].kind == K_Buffer || sp[-3].kind == K_Array) && sp[-1].kind != K_Float) { SYNC(); sp[-1] = checkElementWidth(sp[-3], sp[-1]); CHECK(); }
                break;
            }
            b = sp[-1]; a = sp[-2];
            if (FIRE_LIKELY(a.kind == K_Int && b.kind == K_Int && a.unit == b.unit && a.reserved == 0 && (k == OP_Add || k == OP_StepAdd || k == OP_Sub || k == OP_StepSub))) {
                int64_t r;
                bool add = k == OP_Add || k == OP_StepAdd;
                if (FIRE_LIKELY(!(add ? fire_add64Over(a.i, b.i, &r) : fire_sub64Over(a.i, b.i, &r)))) {
                    Value v = IntOp(r, a.unit, a, b);
                    if (FIRE_LIKELY(v.i == r)) { sp--; sp[-1] = v; break; }
                }
            }
            if (a.kind == K_Float && b.kind == K_Float && (k == OP_Add || k == OP_Sub) && (a.unit | b.unit | a.wide | b.wide | a.reserved | b.reserved) == 0) {
                sp--; sp[-1] = Float((Real)(k == OP_Add ? a.f + b.f : a.f - b.f), 0);
                break;
            }
            if (k == OP_StepAdd || k == OP_StepSub) {
                bool down = k == OP_StepSub;
                if (FIRE_UNLIKELY(a.kind == K_Class)) { VM_OPERATOR(down ? VOP_SUB : VOP_ADD) }
                SYNC(); sp--; sp[-1] = fire_step(a, down, &fr->scope->temp); CHECK();
                break;
            }
            VM_OPERATOR(k == OP_Add ? VOP_ADD : k == OP_Sub ? VOP_SUB : k == OP_Mul ? VOP_MUL : k == OP_Div ? VOP_DIV : VOP_POW)
            SYNC();
            sp--;
            sp[-1] = k == OP_Add ? fire_addC(a, b, &fr->scope->temp) : k == OP_Sub ? fire_subC(a, b) : k == OP_Mul ? fire_mulC(a, b) : k == OP_Div ? fire_divC(a, b) : fire_powC(a, b);
            CHECK();
            break;
        }
        VM_OP(Mul) {
            Value b, a;
            if (VM_INTS()) { sp--; sp[-1].i = FIRE_INT_CUT((int64_t)((uint64_t)sp[-1].i * (uint64_t)sp->i)); NEXT; }
            if (VM_FLOATS2()) { sp--; sp[-1].f = sp[-1].f * sp->f; NEXT; }
            VM_OPERATOR(VOP_MUL)
            b = POP(); a = sp[-1];
            if (FIRE_LIKELY(a.kind == K_Int && b.kind == K_Int && a.unit == 0 && b.unit == 0)) sp[-1] = IntOp((int64_t)((uint64_t)a.i * (uint64_t)b.i), 0, a, b);
            else if (VM_FLOATS(a, b) && a.unit == 0) sp[-1] = Float(a.f * b.f, 0);
            else { SYNC(); sp[-1] = mul(a, b); CHECK(); }
            break;
        }
        VM_OP(Div) { Value b, a; if (VM_FLOATS2()) { sp--; sp[-1].f = sp[-1].f / sp->f; NEXT; } VM_OPERATOR(VOP_DIV) b = POP(); a = sp[-1]; if (VM_FLOATS(a, b) && a.unit == 0) { sp[-1] = Float(a.f / b.f, 0); break; } SYNC(); sp[-1] = divide(a, b); CHECK(); break; }
        VM_OP(Mod) {
            Value b, a;
            if (VM_INTS() && sp[-1].i > 0) { sp--; sp[-1].i = sp[-1].i % sp->i; NEXT; }
            VM_OPERATOR(VOP_MOD)
            b = POP(); a = sp[-1];
            if (FIRE_LIKELY(a.kind == K_Int && b.kind == K_Int && a.unit == b.unit && b.i > 0)) sp[-1] = IntOp(a.i % b.i, a.unit, a, b);
            else { SYNC(); sp[-1] = modulo(a, b); CHECK(); }
            break;
        }
        case OP_Power: { Value b, a; VM_OPERATOR(VOP_POW) b = POP(); a = sp[-1]; SYNC(); sp[-1] = power(a, b); CHECK(); break; }
        case OP_PowerFloat: { Value b, a; VM_OPERATOR(VOP_POW) b = POP(); a = sp[-1]; SYNC(); sp[-1] = powerF(a, b); CHECK(); break; }
        VM_OP(BitAnd) if (VM_INTS()) { sp--; sp[-1].i &= sp->i; NEXT; } { Value b, a; VM_OPERATOR(VOP_AND) b = POP(); a = sp[-1]; SYNC(); sp[-1] = bitAnd(a, b); CHECK(); break; }
        VM_OP(BitOr) if (VM_INTS()) { sp--; sp[-1].i |= sp->i; NEXT; } { Value b, a; VM_OPERATOR(VOP_OR) b = POP(); a = sp[-1]; SYNC(); sp[-1] = bitOr(a, b); CHECK(); break; }
        VM_OP(BitXor) if (VM_INTS()) { sp--; sp[-1].i ^= sp->i; NEXT; } { Value b, a; VM_OPERATOR(VOP_XOR) b = POP(); a = sp[-1]; SYNC(); sp[-1] = bitXor(a, b); CHECK(); break; }
        case OP_ShiftLeft: { Value b, a; VM_OPERATOR(VOP_SHL) b = POP(); a = sp[-1]; SYNC(); sp[-1] = shl(a, b); CHECK(); break; }
        case OP_ShiftRight: { Value b, a; VM_OPERATOR(VOP_SHR) b = POP(); a = sp[-1]; SYNC(); sp[-1] = shr(a, b); CHECK(); break; }
        case OP_ShiftRightLogical: { Value b, a; VM_OPERATOR(VOP_USHR) b = POP(); a = sp[-1]; SYNC(); sp[-1] = ushr(a, b); CHECK(); break; }
        case OP_Neg: { SYNC(); sp[-1] = negate(sp[-1]); CHECK(); break; }
        case OP_BitNot: { SYNC(); sp[-1] = bitNot(sp[-1]); CHECK(); break; }
        case OP_LogicalNot: { Value v = sp[-1]; if (FIRE_LIKELY(v.kind == K_Bool)) sp[-1] = Bool(v.i == 0); else { SYNC(); sp[-1] = lnot(v); CHECK(); } break; }
        VM_OP(Eq) VM_OP(NotEq) {
            Value b, a;
            bool r;
            if (VM_INTS() || (sp[-1].kind == sp[-2].kind && (sp[-1].kind == K_Char || sp[-1].kind == K_Bool))) { sp--; r = (sp[-1].i == sp->i) == (op == OP_Eq); sp[-1] = Bool(r); NEXT; }
            VM_OPERATOR(op == OP_Eq ? VOP_EQ : VOP_NE)
            b = POP(); a = sp[-1];
            if (FIRE_UNLIKELY(a.kind != b.kind) && fire_neverEqual(a, b)) { sp[-1] = Undef(); break; }   /* (never equal: undefined - SPEC 5.4.3) */
            SYNC();
            r = opEq(a, b);
            CHECK();
            sp[-1] = Bool(op == OP_Eq ? r : !r);
            break;
        }
        case OP_AndRight: case OP_OrRight: {
            /* (the end of `a && b`, `a || b` once b ran: a is true - false for `||` - or undefined) */
            Value b = POP();
            if (FIRE_UNLIKELY(b.kind != K_Bool)) SYNC();
            sp[-1] = op == OP_AndRight ? fire_andRight(sp[-1], b) : fire_orRight(sp[-1], b);
            if (FIRE_UNLIKELY(b.kind != K_Bool)) CHECK();   /* (no bool: the exception of a condition) */
            break;
        }
        case OP_EqCase: {
            /* (a case of a switch: a value of another kind does not match) */
            Value b, a;
            VM_OPERATOR(VOP_EQ)
            b = POP(); a = sp[-1];
            SYNC();
            sp[-1] = Bool(opEq(a, b));
            CHECK();
            break;
        }
        VM_OP(Lt) if (VM_INTS()) { sp--; sp[-1] = Bool(sp[-1].i < sp->i); NEXT; } goto compare;
        VM_OP(LtEq) if (VM_INTS()) { sp--; sp[-1] = Bool(sp[-1].i <= sp->i); NEXT; } goto compare;
        VM_OP(Gt) if (VM_INTS()) { sp--; sp[-1] = Bool(sp[-1].i > sp->i); NEXT; } goto compare;
        VM_OP(GtEq) if (VM_INTS()) { sp--; sp[-1] = Bool(sp[-1].i >= sp->i); NEXT; }
        compare: {
            Value b, a;
            bool r;
            VM_OPERATOR(op == OP_Lt ? VOP_LT : op == OP_LtEq ? VOP_LE : op == OP_Gt ? VOP_GT : VOP_GE)
            b = POP(); a = sp[-1];
            if (FIRE_LIKELY(a.kind == K_Int && b.kind == K_Int && a.unit == b.unit))
                r = op == OP_Lt ? a.i < b.i : op == OP_LtEq ? a.i <= b.i : op == OP_Gt ? a.i > b.i : a.i >= b.i;
            else if (VM_FLOATS_ORDERED(a, b)) r = op == OP_Lt ? a.f < b.f : op == OP_LtEq ? a.f <= b.f : op == OP_Gt ? a.f > b.f : a.f >= b.f;
            else { SYNC(); r = op == OP_Lt ? lt(a, b) : op == OP_LtEq ? le(a, b) : op == OP_Gt ? gt(a, b) : ge(a, b); CHECK(); }
            sp[-1] = Bool(r);
            break;
        }
        case OP_JumpIfNotLt: case OP_JumpIfNotLtEq: case OP_JumpIfNotGt: case OP_JumpIfNotGtEq: case OP_JumpIfNotEq: case OP_JumpIfNotNotEq: {
            Value b = sp[-1], a = sp[-2];
            bool r;
            uint32_t to = U16(ip);
            if (FIRE_UNLIKELY(a.kind == K_Class)) {
                /* (an object on the left: its operator, then the jump - rewritten as the compare and JumpIfFalse) */
                static const uint8_t vops[] = { VOP_LT, VOP_LE, VOP_GT, VOP_GE, VOP_EQ, VOP_NE };
                SYNC();
                if (vmBinaryOperator(vm, vops[op - OP_JumpIfNotLt], base, sp)) {
                    /* the call returns here: the result is tested by a JumpIfFalse to the same place - emulated with a frame flag */
                    VmFrame* callee = &vm->frames[vm->nframes - 1];
                    VmFrame* caller = &vm->frames[vm->nframes - 2];
                    (void)callee;
                    caller->ip = ip + 2;
                    caller->catchEnded |= 2;   /* (bit 1: after the return a JumpIfFalse to `to` - opJump - tests the operator's result) */
                    caller->opJump = to;
                    RELOAD();
                    break;
                }
                CHECK();
            }
            sp -= 2;
            ip += 2;
            if (op == OP_JumpIfNotEq || op == OP_JumpIfNotNotEq) { SYNC(); r = op == OP_JumpIfNotEq ? opEqC(a, b) : opNeC(a, b); CHECK(); }
            else if (FIRE_LIKELY(a.kind == K_Int && b.kind == K_Int && a.unit == b.unit))
                r = op == OP_JumpIfNotLt ? a.i < b.i : op == OP_JumpIfNotLtEq ? a.i <= b.i : op == OP_JumpIfNotGt ? a.i > b.i : a.i >= b.i;
            else if (VM_FLOATS_ORDERED(a, b)) r = op == OP_JumpIfNotLt ? a.f < b.f : op == OP_JumpIfNotLtEq ? a.f <= b.f : op == OP_JumpIfNotGt ? a.f > b.f : a.f >= b.f;
            else { SYNC(); r = op == OP_JumpIfNotLt ? lt(a, b) : op == OP_JumpIfNotLtEq ? le(a, b) : op == OP_JumpIfNotGt ? gt(a, b) : ge(a, b); CHECK(); }
            if (!r) { VM_LOOP_POINT(to, 3); ip = fr->chunk->code + to; }
            break;
        }
        VM_OP(ArithLocalConstPop) VM_OP(ArithGlobalConstPop) {
            VmScope* s;
            uint32_t slot;
            Value k;
            uint32_t mode;
            Value* x;
            if (op == OP_ArithLocalConstPop) { s = scAncestor(fr->scope, U16(ip)); slot = U16(ip + 2); k = fr->chunk->k[U16(ip + 4)]; mode = ip[6]; ip += 7; }
            else { slot = U16(ip); s = vmGlobalsOf(vm, slot); k = fr->chunk->k[U16(ip + 2)]; mode = ip[4]; ip += 5; }
            x = scSlot(s, slot);
            if (mode & 4) {   /* (`x += 1`, `x++`: the variable keeps its value where the result does not fit) */
                Value r, old = *x;
                if (FIRE_LIKELY(old.kind == K_Int && k.kind == K_Int && old.unit == k.unit && old.reserved == 0)) {
                    int64_t n;
                    if (FIRE_LIKELY(!((mode & 1) ? fire_sub64Over(old.i, k.i, &n) : fire_add64Over(old.i, k.i, &n)))) {
                        r = IntOp(n, old.unit, old, k);
                        if (FIRE_LIKELY(r.i == n)) { *x = r; NEXT; }
                    }
                }
                SYNC();
                r = (mode & 2) ? fire_step(old, (mode & 1) != 0, &fr->scope->temp) : (mode & 1) ? fire_subC(old, k) : fire_addC(old, k, &fr->scope->temp);
                CHECK();
                retain(r);
                *x = r;
                release(old);
                break;
            }
            if (FIRE_LIKELY(x->kind == K_Int && k.kind == K_Int && x->unit == k.unit))
                *x = IntOp((int64_t)((mode & 1) ? (uint64_t)x->i - (uint64_t)k.i : (uint64_t)x->i + (uint64_t)k.i), x->unit, *x, k);
            else if (VM_FLOAT(x) && VM_FLOAT(&k)) x->f = (mode & 1) ? x->f - k.f : x->f + k.f;
            else {
                Value r, old = *x;
                SYNC();
                if (mode & 2) k = stepOf(*x, k);
                r = (mode & 1) ? sub(*x, k) : addR(*x, k, &fr->scope->temp);
                CHECK();
                retain(r);
                *x = r;
                release(old);
            }
            break;
        }
        case OP_CoerceUnit: { uint32_t u = fr->chunk->units[U16(ip)]; ip += 2; if (!((sp[-1].kind == K_Int || sp[-1].kind == K_Float) && sp[-1].unit == u)) { SYNC(); sp[-1] = coerceUnit(sp[-1], u); CHECK(); } break; }
        case OP_CoerceUnitDynamic: { Value c = POP(); SYNC(); { Value r_ = coerceUnit(c, unitOf(sp[-1])); PUSH(r_); } CHECK(); break; }
        case OP_RelabelUnit: { uint32_t u = fr->chunk->units[U16(ip)]; ip += 2; SYNC(); sp[-1] = relabelUnit(sp[-1], u); CHECK(); break; }
        case OP_RelabelUnitDynamic: { Value c = POP(); SYNC(); { Value r_ = relabelUnit(c, unitOf(sp[-1])); PUSH(r_); } CHECK(); break; }
        case OP_CoerceType: {
            static const uint8_t kinds[] = { K_Bool, K_Int, K_Float, K_Char, K_String, K_Word };
            uint32_t tag = *ip++;
            SYNC();
            if (tag & 0x40) {   /* (`x!int`, `x!char`: checked - a value that does not fit is the ArgumentException; TYPING 4.2.1) */
                tag &= 0x3F;
                sp[-1] = coerceTypeChecked(sp[-1], tag < 6 ? kinds[tag] : K_Undefined);
                CHECK();
                break;
            }
            sp[-1] = coerceType(sp[-1], tag < 6 ? kinds[tag] : K_Undefined);
            CHECK();
            if (tag == 1) sp[-1] = intCut(sp[-1]);   /* (`x$int`: the program's int - one that keeps a wider width is cut) */
            break;
        }
        case OP_CoerceTypeDynamic: { Value c = POP(); SYNC(); { Value r_ = coerceTypeToChecked(c, sp[-1].kind); PUSH(r_); } CHECK(); break; }
        case OP_ConvertWidth: {
            uint32_t bits = ip[0], flags = ip[1];
            Value v = sp[-1];
            ip += 2;
            SYNC();
            /* (flag 16: `!` and a store - the value must fit, else the ArgumentException; without it `$`, `+=`, `++`: cut - TYPING 4.2.1) */
            if (flags & 8) sp[-1] = (flags & 16) ? wordOfChecked(v, (flags & 4) != 0) : wordOf(v, (flags & 4) != 0);
            else if ((flags & 20) == 20) sp[-1] = implicitWidth(v, (int)bits, (flags & 1) != 0, (flags & 2) != 0);
            else if (flags & 4) { if ((flags & 1) ? v.kind == K_Float : (v.kind == K_Int || v.kind == K_Word)) sp[-1] = convertWidth(v, (int)bits, (flags & 1) != 0, (flags & 2) != 0); }
            else sp[-1] = (flags & 16) ? convertWidthChecked(v, (int)bits, (flags & 1) != 0, (flags & 2) != 0) : convertWidth(v, (int)bits, (flags & 1) != 0, (flags & 2) != 0);
            CHECK();
            break;
        }
        case OP_IsInUnit: { uint32_t u = fr->chunk->units[U16(ip)]; ip += 2; sp[-1] = Bool(unitCompatible(unitOf(sp[-1]), u)); break; }
        case OP_ToEnum: {
            Value k = fr->chunk->k[U16(ip)];
            ip += 2;
            SYNC();
            sp[-1] = toEnum(sp[-1], k.reserved);
            CHECK();
            break;
        }
        case OP_FormatValue: { Value spec = fr->chunk->k[U16(ip)]; ip += 2; SYNC(); sp[-1] = formatValue(sp[-1], spec, &fr->scope->temp); CHECK(); break; }

        /* ---- jumps ---- */
        VM_OP(Jump) {
            uint32_t to = U16(ip);
            ip += 2;
            VM_LOOP_POINT(to, 3);
            if (FIRE_UNLIKELY(fr->catchEnded & 1)) {   /* (the jump behind the try: the catch is left - what it pushed for a finally goes along) */
                VmHandlerRec* rec = fr->rec;
                uint32_t n = (uint32_t)(sp - st) - fr->spBase, i;
                rec->ncarry = n > 4 ? 4 : n;
                for (i = 0; i < rec->ncarry; i++) rec->carry[i] = st[fr->spBase + i];
                SYNC();
                exitJump(&rec->h, to);
                goto unwind;
            }
            ip = fr->chunk->code + to;
            NEXT;
        }
        VM_OP(JumpIfFalse)
            if (FIRE_LIKELY(sp[-1].kind == K_Bool)) {
                uint32_t to = U16(ip);
                sp--;
                ip += 2;
                if (sp->i == 0) { VM_LOOP_POINT(to, 3); ip = fr->chunk->code + to; }
                NEXT;
            }
            /* fall through */
        case OP_JumpIfFalsePeek: case OP_JumpIfTruePeek: {
            Value c = op == OP_JumpIfFalse ? POP() : sp[-1];
            uint32_t to = U16(ip);
            bool t;
            ip += 2;
            if (FIRE_LIKELY(c.kind == K_Bool)) t = c.i != 0;
            else if (c.kind == K_Undefined) t = op == OP_JumpIfFalsePeek;   /* (a condition undefined: no `then`, as false; `undefined && x`, `undefined || x` run x - AndRight, OrRight) */
            else { SYNC(); t = truthy(c); CHECK(); }
            if (t == (op == OP_JumpIfTruePeek)) { VM_LOOP_POINT(to, 3); ip = fr->chunk->code + to; }
            break;
        }

        /* ---- scopes and ownership ---- */
        VM_OP(EnterScope) fr->scope = scNew(vm, fr->scope); NEXT;
        VM_OP(ExitScope) {
            VmScope* s = fr->scope;
            if (FIRE_UNLIKELY(fr->catchEnded & 1)) { fr->rec->extraExits++; break; }   /* (break/continue out of a catch: the owner's scopes, left when it lands) */
            SYNC();
            if (fr->kind == FR_CATCH && s == fr->base) { fr->scope = fr->rec->scope; fr->rec->deferred = s; fr->catchEnded |= 1; break; }   /* (it dies at the landing, after the throw site) */
            if (s == vm->global || s == fr->base) break;
            fr->scope = s->parent;
            scLeave(vm, s);
            NEXT;
        }
        VM_OP(ReleaseTemps) {
            OwnList* t = &fr->scope->temp;
            if (FIRE_UNLIKELY(t->head != NULL)) { SYNC(); leave(t); }
            NEXT;
        }
        VM_OP(ClaimToScope) if (!VM_OWNABLE(sp[-1])) { ip += 3; NEXT; }
        if (VM_BLOCKS_OF(fr->chunk) && U16(ip) == 0) {   /* (`var x = list[i]`: it belongs to somebody else already) */
            Owned* o = ownedOf(sp[-1]);
            if (!o || scopeListOf(o) != &fr->scope->temp) { ip += 3; NEXT; }
        }
        {
            uint32_t depth = U16(ip), flags = ip[2];
            VmFrame* cf = vmCodeFrame(vm, fr);   /* (a catch block is code of the function that owns its try: its scopes and the top level are that function's) */
            VmScope* target = depth == 0xFFFF ? (cf->kind == FR_TOP ? vm->global : NULL) : scAncestor(fr->scope, depth);
            Value v = sp[-1];
            OwnList* to = target ? &target->own : g_globalOwn;
            ip += 3;
            if (ownedOf(v) && VM_BLOCKS_OF(fr->chunk)) { SYNC(); vmBlockClaim(vm, fr, ip - 1, depth, flags, v, cf->base, target); }
            else if (ownedOf(v)) {
                SYNC();
                if ((flags & 1) && depth == 0xFFFF) noteGlobalClaim(v, &fr->scope->temp);   /* (rule 10: a fire thread's store into a global moves it there) */
                if (flags & 1) claimToList(v, &fr->scope->temp, to);
                if ((flags & 2) && target) {
                    VmScope* s;
                    for (s = fr->scope; s && s != target; s = s->parent) {
                        hoistFrom(v, &s->own, to);
                        hoistFrom(v, &s->temp, to);
                        if (s == cf->base) break;
                    }
                }
            }
            break;
        }
        case OP_HoistValue: {
            /* `x = value` with a variable of an outer block: a value an inner block of the running call owns moves into the call's scope (the main
             * program: the global scope) - never out of the call */
            Owned* o = ownedOf(sp[-1]);
            if (o && o->owner) {
                VmFrame* cf = vmCodeFrame(vm, fr);
                VmScope* stop = vmStopOf(vm, cf);
                VmScope* target = cf->kind == FR_TOP ? vm->global : cf->base;
                VmScope* s;
                for (s = fr->scope; s && s != stop && s != target; s = s->parent)
                    if (o->owner == &s->own || o->owner == &s->temp) { ownUnlink(o); ownLink(&target->own, o); break; }
            }
            break;
        }
        case OP_ClaimToObject: { Value v = POP(), h = POP(); SYNC(); if (h.kind == K_Class && leafAlive(h)) claimToHolder(h, v, &fr->scope->temp); PUSH(v); break; }
        VM_OP(ClaimToArray) if (!VM_OWNABLE(sp[-1])) NEXT; { SYNC(); if (sp[-3].kind == K_Array && leafAlive(sp[-3])) claimToHolder(sp[-3], sp[-1], &fr->scope->temp); break; }
        case OP_TakeToScope: case OP_TryTakeToScope: {
            uint32_t depth = U16(ip);
            OwnList* list = depth == 0xFFFF ? g_globalOwn : vmOwnAt(vm, fr, ip - 1, depth);
            Value v = sp[-1];
            ip += 2;
            SYNC();
            if (op == OP_TryTakeToScope) {
                OwnList* lists[128];
                int n = vmCallLists(vm, fr, lists, 128);
                bool took = tryTakeOwned(v, lists, n, fr->self, NULL);
                if (took) takeToList(v, list);
                vm->ret = Bool(took);
            } else if (takeAlive(v)) takeToList(v, list);
            if (depth == 0xFFFF) noteGlobalTake(v);   /* (rule 10, see ClaimToScope) */
            CHECK();
            break;
        }
        case OP_TakeToObject: case OP_TryTakeToObject: case OP_TakeToArray: case OP_TryTakeToArray: {
            bool arr = op == OP_TakeToArray || op == OP_TryTakeToArray, tr = op == OP_TryTakeToObject || op == OP_TryTakeToArray;
            Value h = arr ? sp[-3] : sp[-2], v = sp[-1];
            SYNC();
            if (!arr && h.kind != K_Class) takeHolderError(h);
            else if (tr) {
                OwnList* lists[128];
                int n = vmCallLists(vm, fr, lists, 128);
                bool took = tryTakeOwned(v, lists, n, fr->self, NULL);
                if (took) takeToHolder(h, v);
                vm->ret = Bool(took);
            } else if (takeAlive(v)) takeToHolder(h, v);
            CHECK();
            break;
        }
        case OP_TakeCheck: SYNC(); takeAlive(sp[-1]); CHECK(); break;   /* (`f(take x)`: a dead x is the DestroyedException before the call) */
        case OP_TookResult: PUSH(vm->ret.kind == K_Bool ? vm->ret : Bool(false)); break;
        case OP_OwnValue: {
            OwnList* lists[128];
            int n = vmCallLists(vm, fr, lists, 128);
            Value v = POP();
            SYNC();
            sp[-1] = ownValueN(sp[-1], v, lists, n);
            CHECK();
            break;
        }
        case OP_Delete: { Value v = POP(); SYNC(); deleteValue(v); CHECK(); break; }
        case OP_TryDelete: {
            OwnList* lists[128];
            int n = vmCallLists(vm, fr, lists, 128);
            bool gone;
            Value v = POP();
            SYNC();
            gone = tryDeleteValue(v, lists, n, fr->self, NULL);
            CHECK();
            PUSH(Bool(gone));
            break;
        }
        case OP_ReplaceOld: {
            bool isStatic = *ip++ == 1;
            Value old = isStatic ? sp[-2] : sp[-3], nv = sp[-1];
            SYNC();
            if (!sameRef(old, nv) && ownedOf(old)) {
                bool owned = isStatic ? isFromGlobal(old) : (sp[-2].kind == K_Class && isFrom(old, sp[-2], false));
                if (owned) deleteValue(old);
            }
            CHECK();
            /* a statement: nothing stays ([old, (holder,) value] -> [] - what lies below belongs to others, as the iterator of a `foreach`) */
            sp -= isStatic ? 2 : 3;
            break;
        }
        case OP_CopyValue: {
            bool deep = (*ip++ & 1) != 0;
            SYNC();
            if (FIRE_UNLIKELY(sp[-1].kind == K_Class) && leafAlive(sp[-1]) && (asObj(sp[-1])->h.flags & 8)) {   /* (ObjectCloner.RequireCopyableRoot) */
                char text[300];
                snprintf(text, sizeof text, "An actor ('%s') cannot be copied - actor references are shared.", className(asObj(sp[-1])->cls));
                RAISE(1, fireError("ArgumentException", text));
            }
            sp[-1] = copyValue(sp[-1], deep, &fr->scope->temp);
            CHECK();
            break;
        }
        case OP_CopyValueOwned: {
            bool deep = (*ip++ & 1) != 0;
            Value v = POP();
            SYNC();
            sp[-1] = copyOwned(sp[-1], v, deep);
            CHECK();
            break;
        }
        case OP_IsFrom: {
            uint32_t mode = *ip++;
            Value owner = POP(), v = sp[-1];
            SYNC();
            if (mode == 4) sp[-1] = Bool(fireIsAlive(v));   /* `x is alive` */
            else if (mode == 2) { OwnList* lists[128]; int n = vmCallLists(vm, fr, lists, 128); sp[-1] = Bool(isFromLocal(v, lists, n, NULL)); }
            else if (mode == 3) sp[-1] = Bool(isFromGlobal(v));
            else if (mode == 5) sp[-1] = Bool(isTemporary(v));   /* `x is temporary` */
            else { bool r = isFrom(v, owner, mode != 0); CHECK(); sp[-1] = Bool(r); }
            break;
        }

        /* ---- natives ---- */
        case OP_CallNative: {
            uint32_t idx = U16(ip), argc = ip[2];
            Value r;
            ip += 3;
            SYNC();
            if (!vmCallNative(vm, fr, idx, argc, sp - argc, &r) && !vmThreadNative(vm, fr, idx, argc, sp - argc, &r))
                vmUnsupported("the native", vmNativeName(idx));
            sp -= argc;
            CHECK();
            PUSH(r);
            break;
        }

        case OP_CallExtern: {   /* (a function of a C library, vm_lib.c) */
            const char* name = KNAME(U16(ip));
            uint32_t argc = ip[2];
            Value r;
            ip += 3;
            SYNC();
            r = vmCallExtern(prog, name, (int)argc, sp - argc, &fr->scope->temp);
            sp -= argc;
            CHECK();
            PUSH(r);
            break;
        }

        /* ---- lambdas and calls ---- */
        case OP_MakeLambda: case OP_MakeLambdaCapturing: {
            VmProto* p = fr->chunk->fn[U16(ip)];
            bool hasOn = ip[2] != 0;
            uint32_t ncaps = op == OP_MakeLambdaCapturing ? ip[3] : 0, i;
            p->captures = (uint8_t)ncaps;
            Value on;
            Lam* l;
            ip += op == OP_MakeLambdaCapturing ? 4 : 3;
            SYNC();
            on = hasOn ? POP() : Undef();
            /* the proto rides as a hidden last capture (no field is added to the runtime's lambda) */
            l = allocLam((uint32_t)p->nparams, ncaps + 1, vmLamThunk, &fr->scope->temp);
            sp -= ncaps;
            for (i = 0; i < ncaps; i++) { lamCaps(l)[i] = sp[i]; retain(sp[i]); }
            lamCaps(l)[ncaps] = VM_PTRV(p);
            if (p->paramTypes && p->nparamTypes == (uint32_t)p->nparams) l->ptypes = p->paramTypes;   /* (CheckLambdaTypes - TYPING phase 4) */
            else if (p->paramTypes && p->nparamTypes == (uint32_t)p->nparams + 1 && p->paramSigs) { l->ptypes = p->paramTypes; l->psigs = p->paramSigs; }   /* (with its full signature) */
            l->refs = p->refMask;
            lamSetOn(l, on);
            if (vm->pendingTArgsFor == 2) { l->targs = vm->pendingTArgs; vm->pendingTArgs = NULL; vm->pendingTArgsFor = 0; }
            if (ncaps) lamOwnStore(l, &fr->scope->temp);
            PUSH(LamV(l));
            break;
        }
        case OP_MethodRef: {   /* (the lambda MakeLambda just made is a method reference: what it compares by - SPEC 4.2.2) */
            const char* origin = KNAME(U16(ip));
            ip += 2;
            if (sp[-1].kind == K_Lambda && origin) lamOf(sp[-1])->origin = origin;
            break;
        }
        case OP_MethodTarget: {   /* (the object of a method reference `obj.M`: `undefined` - or a destroyed object - is the exception its call `obj.M(...)` would be - SPEC 4.2.2) */
            const char* name = KNAME(U16(ip));
            uint32_t argc = ip[2];
            ip += 3;
            if (FIRE_UNLIKELY(!methodTargetOk(sp[-1]))) { SYNC(); RAISE(1, missingMethod(sp[-1], name, (int)argc)); }   /* (missingMethod: a destroyed one is the DestroyedException) */
            break;
        }
        case OP_RebindLambda: { Value on = POP(); SYNC(); sp[-1] = rebindLam(sp[-1], on, &fr->scope->temp); CHECK(); break; }
        case OP_CheckLambdaSignature: { uint32_t n = *ip++; SYNC(); checkLambda(sp[-1], (int)n); CHECK(); break; }
        case OP_CheckLambdaTypes: {
            const char* declared = KNAME(U16(ip));
            const uint8_t* at = ip;
            bool hit;
            ip += 2;
            /* (the lambda that passed here last - lamTypesSeen of the runtime; never one of a text with a type parameter) */
            {   void* seen = vmIc(fr->chunk, at, 0, prog, &hit);
                if (hit && lamTypesSeen(sp[-1], (const char* const*)seen)) break;
            }
            SYNC();
            if (strstr(declared, "t:$")) { VmLamT r; r.vm = vm; r.self = fr->self; r.ctargs = fr->ctargs; checkLambdaTypesT(sp[-1], declared, vmLamTRes, &r, vmLamTypeIsOf, vm); }
            else {
                checkLambdaTypes(sp[-1], declared, vmLamTypeIsOf, vm);
                CHECK();
                if (sp[-1].kind == K_Lambda) vmIcSet(fr->chunk, at, 0, (void*)lamOf(sp[-1])->ptypes);
            }
            CHECK();
            break;
        }
        VM_OP(Call) {
            uint32_t argc;
            Value callee;
            Lam* l;
            lamArgc = *ip++;
        callLambdaValue:   /* (also `obj.name(args)` of a field `name` that holds a lambda in a class without a method `name` - OP_CallMethod) */
            argc = lamArgc;
            callee = sp[-(int)argc - 1];
            SYNC();
            if (FIRE_UNLIKELY(callee.kind != K_Lambda)) {
                char text[200];
                snprintf(text, sizeof text, "Call of a value of type %s which is not a lambda.", kindName(callee));
                RAISE(argc + 1, fireError("ArgumentException", text));
            }
            l = lamOf(callee);
            if (FIRE_UNLIKELY(l->o.flags & 1)) RAISE(argc + 1, destroyedError(callee));
            if (l->fn == vmLamThunk && FIRE_LIKELY(l->home == 0 || (l->home == 1 && !g_isThread))) {   /* (a home elsewhere - its target in another thread, an actor: callLamU runs it there) */
                VmProto* lp = vmLamProto(l);
                if (FIRE_UNLIKELY((int)argc != lp->nparams) && ((int)argc > lp->nparams || !vmAllTrailingDefaults(lp, (int)argc))) {
                    char text[160];
                    snprintf(text, sizeof text, "Wrong number of arguments: expected %d%s, got %u.", lp->nparams, (int)argc < lp->nparams ? " (the missing parameters have no default value)" : "", argc);
                    RAISE(argc + 1, fireError("ArgumentException", text));
                }
                /* (bound with `on` to an object that is destroyed: the DestroyedException of the object, before the body runs - SPEC 4.2; natively callLamU) */
                if (FIRE_UNLIKELY(l->on.kind == K_Class && !leafAlive(l->on))) RAISE(argc + 1, destroyedError(l->on));
                if (l->ncaps == 1 && !l->targs && vmPushQuick(vm, fr, lp, argc, 1, l->on, FR_CALL)) { ENTER(); NEXT; }
                vmPushCall(vm, lp, (int)argc, 1, l->on, FR_CALL);
                vmLamEnter(vm, l);
                if (g_unwind.active) goto unwind;
            } else {
                uint32_t at = 0, i;   /* (addresses: a lambda without `ref` there gets the value - callLamRefs) */
                Value r;
                for (i = 0; i < argc && i < 16; i++) if (((vm->copyMask >> (4 * i)) & 15u) == 3) { at |= 1u << i; vm->copyMask &= ~((uint64_t)15 << (4 * i)); }
                r = callLamRefs(callee, (int)argc, sp - argc, at, &fr->scope->temp);
                vm->copyMask = 0;   /* (a lambda that ran elsewhere did not use it: it is not for the next call) */
                vm->sp -= argc + 1;
                CHECK();
                vm->stack[vm->sp++] = r;
                adopt(r, &fr->scope->temp);
            }
            RELOAD();
            break;
        }
        VM_OP(Return) {
            Value r = POP();
            if (FIRE_LIKELY(vmReturnsQuick(vm, fr, base)) && !VM_OWNABLE(r)) {   /* (vmReturn for the usual frame: a number or a text goes to the caller) */
                VmScope* s = fr->scope;
                VmScope* stop = fr->base->parent;
                fr->ip = ip;
                vm->sp = fr->spBase;
                vm->nfin = fr->nfin;
                retainQ(r);
                while (s != stop) { VmScope* up = s->parent; fr->scope = up; scLeave(vm, s); s = up; }
                sp = st + fr->spBase;
                if (fr->kind == FR_CTOR) { releaseQ(r); if (fr->retMode != RM_DROP) PUSH(fr->self); r = Undef(); }
                else if (FIRE_LIKELY(fr->retMode == RM_PUSH)) PUSH(r);
                else if (fr->retMode == RM_VALUE) PUSH(fr->after);
                vm->nframes--;
                fr--;
                ip = fr->ip;
                if (isRef(r)) adopt(r, &fr->scope->temp);
                if (FIRE_UNLIKELY(fr->catchEnded & 2)) goto afterReturn;
                NEXT;
            }
            {
            SYNC();
            if (FIRE_UNLIKELY(g_acc.top > fr->accBase)) {
                /* (a getter returns what its `this` took over in this call: it goes to the caller after all, before a finally) */
                VmScope* fb = fr->kind == FR_CATCH ? vm->frames[fr->rec->frame].base : fr->base;
                accReturn(r, fr->self, fr->accBase, &fb->own, false);
            }
            if (FIRE_UNLIKELY(g_handlers && g_handlers->fn == vmCatchFn) && vmReturnFinally(vm, fr, r, false)) { RELOAD(); break; }   /* (DoReturn) */
            if (FIRE_UNLIKELY(fr->kind == FR_CATCH)) {
                /* `return` in a catch: the owner returns - the value leaves the catch's scopes with a count for the trip (the landing hands it on) */
                OwnList* lists[64];
                int n = 0;
                VmScope* s;
                for (s = fr->scope; s && s != fr->rec->scope; s = s->parent) n = scLists(s, lists, n, 64);
                if (n) transferTree(r, lists, n);
                retain(r);
                exitReturn(&fr->rec->h, r);
                goto unwind;
            }
            if (FIRE_UNLIKELY(fr->frzInit != NULL)) { frozenCtorEnd(fr->self, asObj(fr->self)->cls); CHECK(); }
            if (!vmReturn(vm, r, base)) return;
            RELOAD();
            goto afterReturn;
            }
        }
        case OP_Halt: {
            SYNC();
            if (fr->kind == FR_TOP) { vm->nframes--; return; }
            if (!vmReturn(vm, Undef(), base)) return;   /* (fell off the end of a function) */
            RELOAD();
            goto afterReturn;
        }
        VM_OP(LoadThis)
            /* (a lambda bound to nothing - `f on undefined`: the error of the native backend, SPEC 4.2) */
            if (FIRE_UNLIKELY(fr->self.kind == K_Undefined) && fr->proto && !fr->proto->name) { SYNC(); RAISE(0, fireError("ArgumentException", "'this' is not bound at this point.")); }
            PUSH(fr->self); NEXT;
        case OP_CallProtoWithThis: {
            VmProto* p = fr->chunk->fn[U16(ip)];
            uint32_t argc = ip[2];
            ip += 3;
            SYNC();
            vmPushCall(vm, p, (int)argc, 1, sp[-(int)argc - 1], FR_CALL);
            RELOAD();
            break;
        }
        VM_OP(CallMethod) {
            {   /* (an object whose class was here last: its method is known) */
                uint32_t n = ip[2], cls;
                const Value* o = &sp[-(int)n - 1];
                VmChunk* ch = fr->chunk;
                uint32_t off = (uint32_t)(ip - 1 - ch->code);
                if (FIRE_LIKELY(o->kind == K_Class) && FIRE_LIKELY(ch->icCls != NULL) && leafAlive(*o) && ch->icCls[off] == (cls = asObj(*o)->cls) && !((asObj(*o)->h.flags & 8) || g_isThread || vm->awaitNext)) {
                    VmProto* q = (VmProto*)ch->icPtr[off];
                    (void)cls;
                    vm->pendingExact = NULL;
                    ip += 3;
                    SYNC();
                    if (q->aside == 1 && !vm->pendingArgNames && q->chunk->fused) q = vmSpecializationFor(vm, q, *o, sp - n, (int)n);
                    if (FIRE_LIKELY(vmPushQuick(vm, fr, q, n, 1, *o, FR_CALL))) { ENTER(); NEXT; }
                    vmPushCall(vm, q, (int)n, 1, *o, FR_CALL);
                    if (g_unwind.active) goto unwind;
                    RELOAD();
                    NEXT;
                }
            }
            {
            const uint8_t* at = ip - 1;
            const char* name = KNAME(U16(ip));
            uint32_t argc = ip[2];
            Value recv = sp[-(int)argc - 1];
            VmClass* c;
            VmClass* declaring = NULL;
            VmProto* m;
            bool hit;
            const char* exact = vm->pendingExact;   /* (a method reference: exactly this overload) */
            vm->pendingExact = NULL;
            ip += 3;
            SYNC();
            if (FIRE_UNLIKELY(recv.kind != K_Class)) {
                VmClass* ext = recv.kind < 16 ? prog->extClass[recv.kind] : NULL;
                /* a base-type extension (`class extends string`): like an object call, `this` is the value */
                if (ext && (m = vmFindMethodEx(vm, ext, name, (int)argc, sp - argc, recv, &declaring, exact)) != NULL) {
                    if (!PERF && !vmMethodAllowed(fr->chunk, declaring, m)) {
                        char text[300];
                        snprintf(text, sizeof text, "Method '%s' of the extension of '%s' is %s and cannot be called from here.", name, ext->name + 1, vmAccessName(vmProtoAccess(m)));
                        RAISE(argc + 1, accessDenied(text));
                    }
                    vmPushCall(vm, m, (int)argc, 1, recv, FR_CALL);
                    RELOAD();
                    break;
                }
                vm->copyMask = 0;   /* (a built-in method has no call scope: a CopyArgs before it - `e.HasFlag(Owns.Values)` - is not for the next call) */
                if (!strcmp(name, "GetEnumerator") && argc == 0 && (recv.kind == K_Array || recv.kind == K_Buffer || recv.kind == K_String)) {
                    VmClass* le = vmClassNamed(prog, vmName(prog, "ListEnumerator"));
                    VmProto* ctor = le ? vmFindCtor(vm, le, 2, NULL) : NULL;
                    bool ok;
                    Value count = lengthOf(recv, &ok), o;
                    CHECK();
                    if (ctor) {
                        o = newObject(le->id, le->nlayout, &fr->scope->temp);
                        sp[-1] = count;
                        PUSH(recv);
                        sp[-2] = recv; sp[-1] = count;
                        vm->sp = (uint32_t)(sp - st);
                        vmPushCall(vm, ctor, 2, 0, o, FR_CTOR);
                        RELOAD();
                        break;
                    }
                }
                {
                    Value r = Undef();
                    bool known = true;
                    Value* a = sp - argc;
                    OwnList* list = &fr->scope->temp;
                    int ownId = -1;
                    const char* nm = !strncmp(name, "try", 3) ? name + 3 : name;
                    if (FIRE_UNLIKELY(vm->pendingArgNames != NULL)) {   /* */
                        char text[300];
                        vm->pendingArgNames = NULL;
                        snprintf(text, sizeof text, "Named arguments are not possible for the built-in method '%s'.", name);
                        RAISE(argc + 1, fireError("ArgumentException", text));
                    }
                    if (!strcmp(nm, "TakeLocal")) ownId = OM_TakeLocal; else if (!strcmp(nm, "TakeUpwards")) ownId = OM_TakeUpwards;
                    else if (!strcmp(nm, "TakeGlobal")) ownId = OM_TakeGlobal; else if (!strcmp(nm, "TakeTo")) ownId = OM_TakeTo;
                    if (ownId >= 0 && (ownedOf(recv) || recv.kind == K_Array || recv.kind == K_Buffer)) {   /* (a destroyed one: the runtime says so) */
                        Value targetArg = ownId == OM_TakeTo ? (argc > 0 ? a[0] : Undef()) : Undef();
                        int baseArgs = ownId == OM_TakeTo ? 1 : 0;
                        if (name != nm) {
                            OwnList* lists[128];
                            int n = vmCallLists(vm, fr, lists, 128);
                            r = Bool(ownMethodTry(ownId, recv, targetArg, (int)argc > baseArgs ? a[baseArgs] : Undef(), OWN_HERE, lists, n, fr->self, NULL));
                        } else if ((int)argc == baseArgs) ownMethod(ownId, recv, targetArg, OWN_HERE);
                        else { OwnList* lists[128]; int n = vmCallLists(vm, fr, lists, 128); ownMethodT(ownId, recv, targetArg, a[baseArgs], OWN_HERE, lists, n); }
                    }
                    else if (!strcmp(name, "ToString") && argc == 0 && recv.kind != K_Undefined) r = recv.kind == K_Buffer ? bufToString(recv, list) : toStringValue(recv, list);
                    else if (!strcmp(name, "ToBytes") && argc == 0 && recv.kind == K_String) r = strToBytes(recv, list);
                    else if (!strcmp(name, "ToUnicode") && argc == 1 && recv.kind == K_String) r = strToUnicode(recv, a[0], list);
                    else if (!strcmp(name, "ToUnicode") && argc == 1 && recv.kind == K_Char) r = charToUnicode(recv, a[0], list);
                    else if (!strcmp(name, "ToUnicode") && argc <= 1 && recv.kind == K_Buffer) r = bufToUnicode(recv, argc ? a[0] : Int(2), list);
                    else if (!strcmp(name, "ToByte") && argc == 0 && recv.kind == K_Char) r = charToByte(recv);
                    else if (!strcmp(name, "ToChar") && argc == 0 && recv.kind == K_Int) r = byteToChar(recv);
                    else if (!strcmp(name, "HasFlag") && argc == 1 && recv.kind == K_Int) r = enumHasFlag(recv, a[0]);
                    else if (!strcmp(name, "ToUnicodeChar") && argc <= 1 && recv.kind == K_Buffer) r = bufToUnicodeChar(recv, argc ? a[0] : Int(2));
                    else if (!strcmp(name, "ToLittleEndian") && argc == 0 && recv.kind == K_Buffer) r = bufToEndian(recv, true, list);
                    else if (!strcmp(name, "ToBigEndian") && argc == 0 && recv.kind == K_Buffer) r = bufToEndian(recv, false, list);
                    else if (!strcmp(name, "Fill") && (argc == 1 || argc == 3) && recv.kind == K_Buffer) r = bufFill(recv, a[0], argc > 1 ? a[1] : Undef(), argc > 2 ? a[2] : Undef());
                    else if (!strcmp(name, "CopyTo") && (argc == 2 || argc == 4) && recv.kind == K_Buffer) r = bufCopyTo(recv, a[0], a[1], argc > 2 ? a[2] : Undef(), argc > 3 ? a[3] : Undef());
                    else if (!strcmp(name, "Slice") && (argc == 1 || argc == 2) && recv.kind == K_Buffer) r = bufSlice(recv, a[0], argc > 1 ? a[1] : Undef(), list);
                    else if (!strcmp(name, "IndexOf") && (argc == 1 || argc == 2) && recv.kind == K_Buffer) r = bufIndexOf(recv, a[0], argc > 1 ? a[1] : Undef());
                    else if (!strcmp(name, "Compare") && argc == 1 && recv.kind == K_Buffer) r = bufCompare(recv, a[0]);
                    else if (recv.kind == K_Buffer && (!strncmp(name, "Read", 4) || !strncmp(name, "Write", 5))) {
                        static const char* const kinds[] = { "Int8", "UInt8", "Int16", "UInt16", "Int32", "UInt32", "Int64", "Float16", "Float32", "Float64" };
                        bool rd = name[0] == 'R';
                        const char* k = name + (rd ? 4 : 5);
                        int ki;
                        known = false;
                        for (ki = 0; ki < 10; ki++) if (!strcmp(k, kinds[ki])) break;
                        if (ki < 10 && rd && (argc == 1 || argc == 2)) { r = bufRead(recv, ki, a[0], argc > 1 ? a[1] : Undef()); known = true; }
                        else if (ki < 10 && !rd && (argc == 2 || argc == 3)) { r = bufWrite(recv, ki, a[0], a[1], argc > 2 ? a[2] : Undef()); known = true; }
                    }
                    else known = false;
                    if (!known) RAISE(argc + 1, missingMethod(recv, name, (int)argc));
                    sp -= argc + 1;
                    CHECK();
                    PUSH(r);
                    break;
                }
            }
            if (FIRE_UNLIKELY(!leafAlive(recv))) {
                const char* nm = !strncmp(name, "try", 3) ? name + 3 : name;
                if (strcmp(nm, "TakeLocal") && strcmp(nm, "TakeUpwards") && strcmp(nm, "TakeGlobal") && strcmp(nm, "TakeTo")) RAISE(argc + 1, destroyedError(recv));
            }
            if (FIRE_UNLIKELY(!leafAlive(recv))) { c = NULL; m = NULL; hit = true; }   /* (a destroyed one's Take...: its memory may be gone - the runtime says so) */
            else {
                c = vmClassOf(vm, asObj(recv)->cls);
                if (!c) RAISE(argc + 1, missingMethod(recv, name, (int)argc));
                m = (VmProto*)vmIc(fr->chunk, at, asObj(recv)->cls, prog, &hit);
            }
            if (!hit) {
                VmCands* cs = vmCandidates(prog, c, name, (int)argc);
                m = vmFindMethodEx(vm, c, name, (int)argc, sp - argc, recv, &declaring, exact);
                if (m && !cs->runtimeChoice && !vm->pendingArgNames) {
                    if (!PERF && !vmMethodAllowed(fr->chunk, declaring, m)) RAISE(argc + 1, vmAccessDenied("Method", name, declaring, vmProtoAccess(m), "called"));
                    vmIcSet(fr->chunk, at, asObj(recv)->cls, m);
                } else if (m && !PERF && !vmMethodAllowed(fr->chunk, declaring, m)) RAISE(argc + 1, vmAccessDenied("Method", name, declaring, vmProtoAccess(m), "called"));
            }
            if (FIRE_UNLIKELY(!m)) {
                /* the built-in ownership methods of every object, ToString() of every object (DECISIONS D14) */
                const char* nm = !strncmp(name, "try", 3) ? name + 3 : name;
                int ownId;
                uint64_t addresses = vm->copyMask & (vm->copyMask >> 1) & ~(vm->copyMask >> 2) & ~(vm->copyMask >> 3) & UINT64_C(0x1111111111111111);   /* (each 3: an address) */
                vm->copyMask = 0;   /* (built-in: see above) */
                ownId = !strcmp(nm, "TakeLocal") ? OM_TakeLocal : !strcmp(nm, "TakeUpwards") ? OM_TakeUpwards : !strcmp(nm, "TakeGlobal") ? OM_TakeGlobal : !strcmp(nm, "TakeTo") ? OM_TakeTo : -1;
                Value* a = sp - argc;
                if (ownId >= 0) {
                    Value r = Undef();
                    Value targetArg = ownId == OM_TakeTo ? (argc > 0 ? a[0] : Undef()) : ownId == OM_TakeGlobal && argc == 2 ? a[1] : Undef();
                    int baseArgs = ownId == OM_TakeTo ? 1 : 0;
                    if (name != nm) {
                        OwnList* lists[128];
                        int n = vmCallLists(vm, fr, lists, 128);
                        r = Bool(ownMethodTry(ownId, recv, targetArg, (int)argc > baseArgs ? a[baseArgs] : Undef(), OWN_HERE, lists, n, fr->self, NULL));
                    } else if ((int)argc == baseArgs || (ownId == OM_TakeGlobal && argc == 1 && a[0].kind == K_Bool)) ownMethod(ownId, recv, argc == 1 && ownId == OM_TakeGlobal ? a[0] : targetArg, OWN_HERE);   /* (`x.TakeGlobal(true)`: the flag) */
                    else { OwnList* lists[128]; int n = vmCallLists(vm, fr, lists, 128); ownMethodT(ownId, recv, targetArg, a[baseArgs], OWN_HERE, lists, n); }
                    sp -= argc + 1;
                    CHECK();
                    PUSH(r);
                    break;
                }
                if (!strcmp(name, "ToString") && argc == 0) { Value r = toStringValue(recv, &fr->scope->temp); sp -= 1; CHECK(); PUSH(r); break; }
                if (c && !vm->pendingArgNames && !vmHasMethodNamed(c, name)) {   /* a field `name` that holds a lambda: the lambda is called (SPEC 4.2; the receiver's class unknown to the compiler) */
                    int32_t fidx = vmFieldIndex(c, name);
                    if (fidx >= 0 && objFields(asObj(recv))[fidx].kind == K_Lambda) {
                        VmClass* fdecl = NULL;
                        const VmFieldInfo* fi = vmFieldInfo(c, name, &fdecl);
                        if (!PERF && fi && fi->access && !vmAccessAllowed(fr->chunk, fdecl, fi->access)) RAISE(argc + 1, vmAccessDenied("Field", name, fdecl, fi->access, "accessed"));
                        sp[-(int)argc - 1] = objFields(asObj(recv))[fidx];
                        if (isRef(sp[-(int)argc - 1])) holdTemp(sp[-(int)argc - 1], &fr->scope->temp);
                        lamArgc = argc;
                        vm->copyMask = addresses * 3;
                        goto callLambdaValue;
                    }
                    if (fidx < 0) {   /* a property that gives one */
                        char acc[200];
                        VmProto* getter;
                        VmClass* gdecl = NULL;
                        snprintf(acc, sizeof acc, "get_%s", name);
                        getter = vmFindMethod(vm, c, vmName(prog, acc), 0, NULL, recv, &gdecl);
                        if (getter) {
                            Value f;
                            if (!PERF && !vmMethodAllowed(fr->chunk, gdecl, getter)) {
                                char text[400];
                                snprintf(text, sizeof text, "'%s' of '%s' is %s and cannot be accessed from here.", acc, gdecl->name, vmAccessName(vmProtoAccess(getter)));
                                RAISE(argc + 1, fireError("AccessDeniedException", text));
                            }
                            f = vmCallNested(vm, getter, 0, NULL, recv, FR_NESTED);
                            if (g_unwind.active) { sp -= argc + 1; goto unwind; }
                            adopt(f, &fr->scope->temp);
                            if (f.kind == K_Lambda) {
                                sp[-(int)argc - 1] = f;
                                lamArgc = argc;
                                vm->copyMask = addresses * 3;
                                goto callLambdaValue;
                            }
                        }
                    }
                }
                RAISE(argc + 1, vmMethodNotFound(c, name, (int)argc));
            }
            if (FIRE_UNLIKELY((asObj(recv)->h.flags & 8) || g_isThread || vm->awaitNext)) {
                int tc = vmThreadCall(vm, m, recv, argc, name);
                if (tc < 0) RAISE(argc + 1, Undef());
                if (tc > 0) { RELOAD(); break; }
            }
            vmPushCall(vm, m, (int)argc, 1, recv, FR_CALL);
            if (g_unwind.active) goto unwind;
            RELOAD();
            break;
            }
        }
        case OP_CallBaseMethod: {
            VmClass* c = vmClassNamed(prog, KNAME(U16(ip)));
            const char* name = KNAME(U16(ip + 2));
            uint32_t argc = ip[4];
            VmClass* declaring = NULL;
            VmProto* m;
            const char* exact = vm->pendingExact;   /* (a method reference `base.M`: exactly this overload) */
            vm->pendingExact = NULL;
            ip += 5;
            SYNC();
            if (!c) vmUnsupported("the class", KNAME(U16(ip - 5)));
            m = vmFindMethodEx(vm, c, name, (int)argc, sp - argc, fr->self, &declaring, exact);
            if (!m && !strcmp(name, "ToString") && argc == 0) { PUSH(toStringValue(fr->self, &fr->scope->temp)); CHECK(); break; }
            if (!m) RAISE(argc, vmMethodNotFound(c, name, (int)argc));
            if (!PERF && !vmMethodAllowed(fr->chunk, declaring, m)) RAISE(argc, vmAccessDenied("Method", name, declaring, vmProtoAccess(m), "called"));
            vmPushCall(vm, m, (int)argc, 0, fr->self, FR_CALL);
            if (g_unwind.active) goto unwind;
            RELOAD();
            break;
        }
        VM_OP(CallStaticMethod) {
            const uint8_t* at = ip - 1;
            VmChunk* ch = fr->chunk;
            uint32_t argc = ip[4];
            VmProto* m;
            bool hit;
            const char* exact = vm->pendingExact;   /* (a method reference: exactly this overload) */
            vm->pendingExact = NULL;
            ip += 5;
            SYNC();
            m = (VmProto*)vmIc(ch, at, 0, prog, &hit);
            if (!hit) {
                VmClass* c = vmClassNamed(prog, ch->kname[U16(at + 1)]);
                const char* name = ch->kname[U16(at + 3)];
                VmClass* declaring = NULL;
                if (!c) { char text[300]; snprintf(text, sizeof text, "Class '%s' not found.", ch->kname[U16(at + 1)]); RAISE(argc, fireError("MissingMemberException", text)); }
                m = vmFindMethodEx(vm, c, name, (int)argc, sp - argc, Undef(), &declaring, exact);
                if (!m) RAISE(argc, vmMethodNotFound(c, name, (int)argc));
                if (!PERF && !vmMethodAllowed(fr->chunk, declaring, m)) RAISE(argc, vmAccessDenied("Method", name, declaring, vmProtoAccess(m), "called"));
                if (!vmCandidates(prog, c, name, (int)argc)->runtimeChoice && !vm->pendingArgNames) vmIcSet(ch, at, 0, m);
            }
            if (FIRE_LIKELY(vmPushQuick(vm, fr, m, argc, 0, Undef(), FR_CALL))) { ENTER(); NEXT; }
            vmPushCall(vm, m, (int)argc, 0, Undef(), FR_CALL);
            if (g_unwind.active) goto unwind;
            RELOAD();
            break;
        }
        case OP_NewObject: case OP_NewObjectOwned: {
            const uint8_t* at = ip - 1;
            VmClass* c;
            uint32_t argc = ip[2];
            VmProto* ctor;
            Value o;
            OwnList* owner = &fr->scope->temp;
            bool hit;
            VmDirect* d = (VmDirect*)vmIc(fr->chunk, at, 0, prog, &hit);
            ip += 3;
            SYNC();
            if (FIRE_LIKELY(hit && !vm->pendingArgNames)) { c = d->c; ctor = d->proto; vm->pendingExact = NULL; vm->ovError = 0; goto newOwner; }
            c = vmClassNamed(prog, KNAME(U16(ip - 3)));
            if (!c) { char text[300]; snprintf(text, sizeof text, "Class '%s' not found.", KNAME(U16(ip - 3))); RAISE(argc + (op == OP_NewObjectOwned), fireError("MissingMemberException", text)); }
            {   /* (the constructor a lambda type chose: exactly that one) */
                const char* exact = vm->pendingExact;
                vm->pendingExact = NULL;
                ctor = vmFindCtorEx(vm, c, (int)argc, sp - argc, exact);
            }
            if (!ctor) RAISE(argc + (op == OP_NewObjectOwned), vmCtorNotFound(c, (int)argc));
            if (!PERF && !vmAccessAllowed(fr->chunk, c, vmProtoAccess(ctor))) {
                char text[300];
                snprintf(text, sizeof text, "Constructor of '%s' is %s and cannot be called from here.", c->name, vmAccessName(vmProtoAccess(ctor)));
                RAISE(argc + (op == OP_NewObjectOwned), accessDenied(text));
            }
            if (c->nxctors == 0 && !vm->pendingArgNames) vmIcSet(fr->chunk, at, 0, vmDirectOf(vm, c, ctor, Undef(), VD_CALL));
        newOwner:
            if (op == OP_NewObjectOwned) {
                Value h = sp[-(int)argc - 1];
                if (h.kind != K_Class) { notObjectAssign(h); RAISE(argc + 1, Undef()); }
                owner = objOwned(asObj(h));
            }
            o = newObject(c->id, c->nlayout, owner);   /* unclaimed: the statement temporaries (SPEC 2.1) */
            if (FIRE_UNLIKELY(c->flags & VC_ACTOR)) markActor(o);   /* (an actor: its calls are messages from now on) */
            if (vm->pendingTArgsFor == 0 && vm->pendingTArgs) {
                objSetTArgs(asObj(o), vm->pendingTArgs);
                vm->pendingTArgs = NULL;
            }
            if (!(c->flags & (VC_FROZEN | VC_ACTOR)) && vmPushQuick(vm, fr, ctor, argc, op == OP_NewObjectOwned ? 1 : 0, o, FR_CTOR)) { ENTER(); NEXT; }
            vmPushCall(vm, ctor, (int)argc, op == OP_NewObjectOwned ? 1 : 0, o, FR_CTOR);
            if (c->flags & VC_FROZEN) {
                FrzInit* ri = &vm->frames[vm->nframes - 1].frzNode;
                ri->o = asObj(o); ri->next = g_frzInit; g_frzInit = ri;
                vm->frames[vm->nframes - 1].frzInit = ri;
            }
            if (g_unwind.active) goto unwind;
            RELOAD();
            break;
        }
        case OP_ConstructBase: {
            const uint8_t* at = ip - 1;
            VmClass* c;
            uint32_t argc = ip[2];
            VmProto* ctor;
            bool hit;
            ip += 3;
            SYNC();
            ctor = (VmProto*)vmIc(fr->chunk, at, 0, prog, &hit);
            if (hit && !vm->pendingArgNames) { vm->ovError = 0; vmPushCall(vm, ctor, (int)argc, 0, fr->self, FR_BASECTOR); if (g_unwind.active) goto unwind; RELOAD(); break; }
            c = vmClassNamed(prog, KNAME(U16(ip - 3)));
            if (!c) vmUnsupported("the class", KNAME(U16(ip - 3)));
            ctor = vmFindCtor(vm, c, (int)argc, sp - argc);
            if (ctor && c->nxctors == 0 && !vm->pendingArgNames) vmIcSet(fr->chunk, at, 0, ctor);
            if (!ctor) RAISE(argc, vmCtorNotFound(c, (int)argc));
            vmPushCall(vm, ctor, (int)argc, 0, fr->self, FR_BASECTOR);
            if (g_unwind.active) goto unwind;
            RELOAD();
            break;
        }
        case OP_CopyArgs: {
            /* the way each argument of the next call goes in (4 bits each): kept for the call (vmPushCall) */
            vm->copyMask = (uint64_t)U16(ip) | ((uint64_t)U16(ip + 2) << 16) | ((uint64_t)U16(ip + 4) << 32) | ((uint64_t)U16(ip + 6) << 48);
            ip += 8;
            break;
        }
        case OP_OverloadHint: {   /* (the scoring of the VM finds the same overload: the hint only spares it - but that of a method reference binds, SPEC 4.2.2) */
            const char* hint = KNAME(U16(ip));
            ip += 2;
            if (hint && hint[0] == '\x02') vm->pendingExact = hint;
            else if (hint && hint[0] == '\x03') sp[-1].wide = ovRefType(hint + 1);   /* (the address on top: the declared type of its variable) */
            break;
        }
        case OP_ArgNames: vm->pendingArgNames = KNAME(U16(ip)); ip += 2; break;
        case OP_SetTypeArgs: {
            const char* text = KNAME(U16(ip));
            uint32_t forCall = ip[2];
            ip += 3;
            vm->pendingTArgs = vmTArgsOf(vm, fr, sp, text);
            { const char* q; vm->pendingTArgsN = 1; for (q = text; q && *q; q++) if (*q == '|') vm->pendingTArgsN++; }
            vm->pendingTArgsFor = (uint8_t)(forCall == 3 ? 1 : forCall);
            vm->pendingExplicit = forCall == 3;
            break;
        }
        case OP_TakeCallTypeArgs: break;   /* (the frame took them when the call began) */

        /* ---- fields ---- */
        VM_OP(GetField) {
            const uint8_t* at = ip - 1;
            const char* name = KNAME(U16(ip));
            Value v = sp[-1];
            VmClass* c;
            int32_t idx;
            bool hit;
            ip += 2;
            if (FIRE_UNLIKELY(v.kind != K_Class)) {
                bool ok;
                Value n;
                if (v.kind == K_Array && leafAlive(v)) {   /* (`a.length`, once this place was one) */
                    (void)vmIc(fr->chunk, at, 0xFFFFFFFEu, prog, &hit);
                    if (!hit && (!strcmp(name, "length") || !strcmp(name, "Length"))) { vmIcSet(fr->chunk, at, 0xFFFFFFFEu, NULL); hit = true; }
                    if (hit) { sp[-1] = LenV(arrOf(v)->length); NEXT; }
                }
                if (name[0] == 'L' || name[0] == 'l') {
                    if (!strcmp(name, "Length") || !strcmp(name, "length")) { SYNC(); n = lengthOf(v, &ok); CHECK(); if (ok) { sp[-1] = n; break; } }
                }
                if (name[0] == 'C' && !strcmp(name, "Count")) { SYNC(); n = lengthOf(v, &ok); CHECK(); if (ok) { sp[-1] = n; break; } }   /* (IReadOnlyList: DECISIONS Nachtrag 21.12.2026) */
                if (v.kind == K_Buffer && !strcmp(name, "littleEndian")) { sp[-1] = Bool(bufLittle(bufOf(v))); break; }
                SYNC(); RAISE(1, missingField(v, name));
            }
            if (FIRE_UNLIKELY(!leafAlive(v))) { SYNC(); RAISE(1, destroyedError(v)); }
            idx = (int32_t)(intptr_t)vmIc(fr->chunk, at, asObj(v)->cls, prog, &hit);
            if (FIRE_LIKELY(hit)) {
                Value x;
                if (FIRE_UNLIKELY((uintptr_t)fr->chunk->icPtr[at - fr->chunk->code] >= VM_IC_INDEXES)) {   /* (a property: its getter, or the field it reads) */
                    VmDirect* d = (VmDirect*)fr->chunk->icPtr[at - fr->chunk->code];
                    if (d->field < 0 || g_vmLook.any || (d->guard && !vmGuardFits(&objFields(asObj(v))[d->field], d->guard))) {
                        SYNC();
                        if (FIRE_LIKELY(vmPushQuick(vm, fr, d->proto, 0, 1, v, FR_CALL))) { ENTER(); NEXT; }
                        vmPushCall(vm, d->proto, 0, 1, v, FR_CALL);
                        if (g_unwind.active) goto unwind;
                        RELOAD();
                        NEXT;
                    }
                    idx = d->field;
                }
                x = objFields(asObj(v))[idx];
                if (FIRE_UNLIKELY(isRef(x))) holdTemp(x, &fr->scope->temp);
                sp[-1] = x;
                NEXT;
            }
            SYNC();
            c = vmClassOf(vm, asObj(v)->cls);
            idx = c ? vmFieldIndex(c, name) : -1;
            if (idx >= 0) {
                VmClass* declaring = NULL;
                const VmFieldInfo* fi = vmFieldInfo(c, name, &declaring);
                if (!PERF && fi && fi->access && !vmAccessAllowed(fr->chunk, declaring, fi->access)) RAISE(1, vmAccessDenied("Field", name, declaring, fi->access, "accessed"));
                vmIcSet(fr->chunk, at, asObj(v)->cls, (void*)(intptr_t)idx);
                sp[-1] = objFields(asObj(v))[idx];
                if (isRef(sp[-1])) holdTemp(sp[-1], &fr->scope->temp);
                break;
            }
            {   /* a property: its getter (`get_` + name) */
                char gname[200];
                VmClass* declaring = NULL;
                VmProto* g;
                snprintf(gname, sizeof gname, "get_%s", name);
                g = c ? vmFindMethod(vm, c, vmName(prog, gname), 0, NULL, v, &declaring) : NULL;
                if (!g) RAISE(1, missingField(v, name));
                if (!PERF && !vmMethodAllowed(fr->chunk, declaring, g)) {
                    char text[300];
                    snprintf(text, sizeof text, "'%s' of '%s' is %s and cannot be accessed from here.", gname, declaring->name, vmAccessName(vmProtoAccess(g)));
                    RAISE(1, accessDenied(text));
                }
                vmIcSet(fr->chunk, at, asObj(v)->cls, vmDirectOf(vm, c, g, v, VD_GET));
                vmPushCall(vm, g, 0, 1, v, FR_CALL);
                if (g_unwind.active) goto unwind;
                RELOAD();
            }
            break;
        }
        VM_OP(SetField) VM_OP(SetFieldClaim) {   /* (a number or a text into a field this place knows: a store; as a statement with what cleans up behind it) */
            const VmChunk* ch = fr->chunk;
            uint32_t off = (uint32_t)(ip - 1 - ch->code), n = op == OP_SetField ? 2 : 3;
            const Value o = sp[-2];
            Value x = sp[-1];
            if (o.kind == K_Class && !VM_OWNABLE(x) && ch->icCls && leafAlive(o) && ch->icCls[off] == asObj(o)->cls && !(asObj(o)->h.flags & 2) && !g_isThread && !((uintptr_t)ch->icPtr[off] & 1 && (uintptr_t)ch->icPtr[off] >= VM_IC_INDEXES)) {
                uintptr_t seen = (uintptr_t)ch->icPtr[off];
                VmFieldInfo* fi = seen >= VM_IC_INDEXES ? (VmFieldInfo*)(seen & ~VM_IC_FROZEN) : NULL;
                Value* to = &objFields(asObj(o))[fi ? fi->index - 1 : (uint32_t)seen];
                /* (a frozen object: here only the one the constructor of this frame is making - the rest goes the long way, which asks frzInit) */
                if (!isRef(*to) && (!fi || (!(seen & VM_IC_FROZEN) || (fr->frzInit && fr->frzInit->o == asObj(o))) ) && (!fi || vmFieldFits(vm, fi, x))) {
                    vm->initNext = false;
                    retainQ(x);
                    *to = x;
                    ip += n;
                    sp--;
                    if (*ip == OP_Pop && !g_vmLook.any) { ip++; sp--; NEXT; }
                    sp[-1] = x;
                    NEXT;
                }
            }
        }   /* fall through */
        case OP_SetFieldOnThis: case OP_SetFieldAccessor: {
            const uint8_t* at = ip - 1;
            const char* name = KNAME(U16(ip));
            uint32_t flags = (op == OP_SetFieldClaim || op == OP_SetFieldAccessor) ? ip[2] : 0;
            Value x = POP();
            Value v = op == OP_SetFieldOnThis ? fr->self : POP();
            VmClass* c;
            int32_t idx;
            Value old;
            VmProto* s;
            bool hit;
            ip += (op == OP_SetFieldClaim || op == OP_SetFieldAccessor) ? 3 : 2;
            SYNC();
            if (FIRE_UNLIKELY(v.kind != K_Class)) { notObjectAssign(v); goto setFailed; }
            if (FIRE_UNLIKELY(!leafAlive(v))) { destroyedError(v); goto setFailed; }
            if (FIRE_UNLIKELY(asObj(v)->h.flags & 2)) {   /* (an object with probes: they hear of it, vm_reflect.c) */
                VmClass* pc = vmClassOf(vm, asObj(v)->cls);
                if (!vmProbedSet(vm, fr->chunk, v, name, x, vmSetterHand(vm, fr, op, flags, x))) goto setFailed;
                if (pc && vmFieldIndex(pc, name) >= 0 && leafAlive(v)) goto setStored;   /* (a field: what the store owns goes as without probes) */
                if (op != OP_SetFieldOnThis) PUSH(x);
                break;
            }
            c = vmClassOf(vm, asObj(v)->cls);
            {   /* (kept for the class: the index of a field without checks, else what the field declares - its FieldInfo, with the index in it) */
                void* seen = vmIc(fr->chunk, at, asObj(v)->cls, prog, &hit);
                bool initNext = vm->initNext;
                idx = (int32_t)(intptr_t)seen;
                if (hit) vm->initNext = false;   /* (`with` on an object that is no frozen object) */
                if (hit && (uintptr_t)seen >= VM_IC_INDEXES && !((uintptr_t)seen & 1) && ((uintptr_t)seen & VM_IC_FROZEN)) {
                    seen = (void*)((uintptr_t)seen & ~VM_IC_FROZEN);
                    if (!initNext && !(fr->frzInit && fr->frzInit->o == asObj(v)) && !frzInit(asObj(v))) { frozenWriteError(asObj(v), name); goto setFailed; }
                }
                if (hit && (uintptr_t)seen >= VM_IC_INDEXES && ((uintptr_t)seen & 1)) {   /* (a property: its setter, or the field it writes) */
                    VmDirect* d = (VmDirect*)((uintptr_t)seen - 1);
                    if (d->field >= 0 && !g_vmLook.any && !g_isThread && !VM_OWNABLE(x) && (!d->guard || vmGuardFits(&x, d->guard)) && (!d->fi || vmFieldFits(vm, d->fi, x))) {
                        old = objFields(asObj(v))[d->field];
                        retainQ(x);
                        objFields(asObj(v))[d->field] = x;
                        release(old);
                        if (op != OP_SetFieldOnThis) PUSH(x);
                        break;
                    }
                    s = d->proto;
                    goto callSetter;
                }
                if (hit && (uintptr_t)seen >= VM_IC_INDEXES) {
                    VmFieldInfo* fi = (VmFieldInfo*)seen;
                    idx = (int32_t)fi->index - 1;
                    if (!vmFieldFits(vm, fi, x) && !vmFieldStore(vm, &x, fi, name, v, &fr->scope->temp, false)) goto setFailed;
                }
            }
            if (!hit) {
                idx = c ? vmFieldIndex(c, name) : -1;
                if (idx < 0) {
                    /* a property: its setter (`set_` + name); the assignment's value stays */
                    char sname[200];
                    VmClass* declaring = NULL;
                    snprintf(sname, sizeof sname, "set_%s", name);
                    s = c ? vmFindMethod(vm, c, vmName(prog, sname), 1, &x, v, &declaring) : NULL;
                    if (!s) {
                        char gname[200];
                        snprintf(gname, sizeof gname, "get_%s", name);
                        if (c && vmFindMethod(vm, c, vmName(prog, gname), 0, NULL, v, NULL)) noSetterError(v, name);
                        else missingFieldSet(v, name);
                        goto setFailed;
                    }
                    if (!PERF && !vmMethodAllowed(fr->chunk, declaring, s)) {
                        char text[300];
                        snprintf(text, sizeof text, "'%s' of '%s' is %s and cannot be accessed from here.", sname, declaring->name, vmAccessName(vmProtoAccess(s)));
                        accessDenied(text);
                        goto setFailed;
                    }
                    if (!vmCandidates(prog, c, vmName(prog, sname), 1)->runtimeChoice) vmIcSet(fr->chunk, at, asObj(v)->cls, (char*)vmDirectOf(vm, c, s, v, VD_SET) + 1);
                callSetter:
                    PUSH(x);
                    vm->sp = (uint32_t)(sp - st);
                    /* (a property assignment: a value of the running accessor call or an unclaimed one goes to the setter like `take x`) */
                    vm->copyMask = vmSetterHand(vm, fr, op, flags, x);
                    if (vmPushQuick(vm, fr, s, 1, 0, v, FR_CALL)) { ENTER(); fr->retMode = op == OP_SetFieldOnThis ? RM_DROP : RM_VALUE; fr->after = x; NEXT; }
                    vmPushCall(vm, s, 1, 0, v, FR_CALL);
                    if (g_unwind.active) goto unwind;
                    vm->frames[vm->nframes - 1].retMode = op == OP_SetFieldOnThis ? RM_DROP : RM_VALUE;
                    vm->frames[vm->nframes - 1].after = x;
                    RELOAD();
                    break;
                }
                {
                    VmClass* declaring = NULL;
                    VmFieldInfo* fi = (VmFieldInfo*)vmFieldInfo(c, name, &declaring);
                    bool checks = fi && (fi->requiredUnit || fi->requiredKind || fi->width || fi->requiredType || fi->requiredArray || fi->arrayOfParam);
                    if (!PERF && fi && fi->access && !vmAccessAllowed(fr->chunk, declaring, fi->access)) { vmAccessDenied("Field", name, declaring, fi->access, "accessed"); goto setFailed; }
                    if (!vmFieldStore(vm, &x, fi, name, v, &fr->scope->temp, false)) goto setFailed;
                    if ((c->flags & VC_FROZEN) && !frzInit(asObj(v)) && !vm->initNext) { frozenWriteError(asObj(v), name); goto setFailed; }
                    vm->initNext = false;
                    /* (not a field of a frozen object: whether it may be written depends on the object. A field has one index in its class and in all that derive
                     * from it: their layout begins with that of the base) */
                    /* (... so a field with a declared type keeps its VmFieldInfo with the mark VM_IC_FROZEN: who finds it asks whether the object is being made) */
                    if (c->flags & VC_FROZEN) {
                        if (checks) {
                            if (!fi->index) fi->index = (uint32_t)idx + 1;
                            if (fi->index == (uint32_t)idx + 1) vmIcSet(fr->chunk, at, asObj(v)->cls, (void*)((uintptr_t)fi | VM_IC_FROZEN));
                        }
                    }
                    else if (!checks) vmIcSet(fr->chunk, at, asObj(v)->cls, (void*)(intptr_t)idx);
                    else {
                        if (!fi->index) fi->index = (uint32_t)idx + 1;
                        if (fi->index == (uint32_t)idx + 1) vmIcSet(fr->chunk, at, asObj(v)->cls, fi);
                    }
                }
            }
            if (FIRE_UNLIKELY(g_isThread) && g_domainOn) {   /* (a change of an object of the shared domain is one section, rule 10) */
                char what[240];
                bool ss = sectionScopeEnterV(v);
                if (op == OP_SetFieldClaim && !(flags & 2)) noteHolderClaim(v, x, &fr->scope->temp);
                snprintf(what, sizeof what, "The field '%s' of an object of the globals", name);
                if (sharedValue(v) && !toMainHolder(v, &x, what)) { sectionScopeExit(ss); goto setFailed; }
                old = objFields(asObj(v))[idx];
                objFields(asObj(v))[idx] = x;
                retain(x);
                release(old);
                sectionScopeExit(ss);
            } else {
                old = objFields(asObj(v))[idx];
                objFields(asObj(v))[idx] = x;
                retain(x);
                release(old);
            }
        setStored:
            if (op == OP_SetFieldAccessor) {
                /* (a field of `this` in an accessor: `this` takes over what belongs to the call; a getter remembers it for its `return` - accKeep) */
                OwnList* lists[128];
                int ln = vmCallLists(vm, fr, lists, 128);
                accKeep(fr->self, v, x, lists, ln, NULL, (flags & 1) != 0);
            } else if (op == OP_SetFieldClaim && !(flags & 2)) claimToHolder(v, x, &fr->scope->temp);
            else if (op == OP_SetFieldClaim) {   /* (a claim site of a setter: the value it still owns goes to the object - claimKeep) */
                Owned* o = ownedOf(x);
                if (o && vmOwnedByCallScope(fr, o) && leafAlive(v) && o != &asObj(v)->h && !accRefused(&asObj(v)->h, o)) takeToObject(o, asObj(v));
            }
            if (FIRE_UNLIKELY(prog->mode == 0) && x.kind == K_Class) { if (VM_BLOCKS_OF(fr->chunk)) vmOwnAt(vm, fr, ip - 1, 0); vmDgNote(vm, x, v, name); }   /* (Debug: a reference that may outlive its object) */
            if (op != OP_SetFieldOnThis) PUSH(x);
            break;
        setFailed:
            CHECK();
            if (op != OP_SetFieldOnThis) PUSH(x);
            break;
        }
        case OP_HasMember: {
            const char* name = KNAME(U16(ip));
            Value v = sp[-1];
            bool has = false;
            ip += 2;
            if (v.kind == K_Class) {
                VmClass* c = vmClassOfValue(vm, v);
                char acc[200];
                if (c && leafAlive(v)) {
                    has = vmFieldIndex(c, name) >= 0 || vmHasMethodNamed(c, name) || !strcmp(name, "TakeTo") || !strcmp(name, "TakeLocal") || !strcmp(name, "TakeUpwards") || !strcmp(name, "TakeGlobal");
                    if (!has) { snprintf(acc, sizeof acc, "get_%s", name); has = vmHasMethodNamed(c, vmName(prog, acc)); }
                }
            } else has = fire_builtinHas(v, name);
            sp[-1] = Bool(has);
            break;
        }

        /* ---- statics ---- */
        case OP_GetStaticField: {   /* (a field found before: its value; the rest below) */
            VmChunk* ch = fr->chunk;
            uint32_t off = (uint32_t)(ip - 1 - ch->code);
            if (FIRE_LIKELY(ch->icCls != NULL && ch->icCls[off] == 0)) {
                Value x = *(Value*)ch->icPtr[off];
                ip += 4;
                if (isRef(x)) holdTemp(x, &fr->scope->temp);
                PUSH(x);
                NEXT;
            }
        }   /* fall through */
        case OP_SetStaticFieldOnInit: case OP_SetStaticField: {
            const uint8_t* at = ip - 1;
            VmClass* c = vmClassNamed(prog, KNAME(U16(ip)));
            const char* name = KNAME(U16(ip + 2));
            VmClass* cls = c;
            int32_t i;
            ip += 4;
            SYNC();
            if (!c) { char text[300]; snprintf(text, sizeof text, "Class '%s' not found.", KNAME(U16(ip - 4))); gives = fireError("MissingMemberException", text); goto staticFailed; }
            if ((i = vmStaticIndex(&c, name)) < 0) {
                /* a static property: `get_`/`set_` + name */
                char acc[200];
                VmProto* m;
                snprintf(acc, sizeof acc, "%s_%s", op == OP_GetStaticField ? "get" : "set", name);
                m = vmFindMethod(vm, cls, vmName(prog, acc), op == OP_GetStaticField ? 0 : 1, op == OP_GetStaticField ? NULL : sp - 1, Undef(), NULL);
                if (!m) {
                    char text[300];
                    snprintf(text, sizeof text, "'%s' has no static field '%s' (and no static 'get_%s' property).", cls->name, name, name);
                    gives = fireError("MissingMemberException", text);
                    goto staticFailed;
                }
                if (op == OP_GetStaticField) vmPushCall(vm, m, 0, 0, Undef(), FR_CALL);
                else {
                    Value x = sp[-1];
                    vmPushCall(vm, m, 1, 0, Undef(), FR_CALL);
                    vm->frames[vm->nframes - 1].retMode = op == OP_SetStaticField ? RM_VALUE : RM_DROP;
                    vm->frames[vm->nframes - 1].after = x;
                }
                if (g_unwind.active) goto unwind;
                RELOAD();
                break;
            }
            if (!PERF && op != OP_SetStaticFieldOnInit) {
                VmClass* declaring = NULL;
                const VmFieldInfo* fi = vmFieldInfo(c, name, &declaring);
                if (fi && fi->access && !vmAccessAllowed(fr->chunk, declaring, fi->access)) { gives = vmAccessDenied("Static field", name, declaring, fi->access, "accessed"); goto staticFailed; }
            }
            if (op == OP_GetStaticField) { bool hit; (void)vmIc(fr->chunk, at, 0, prog, &hit); vmIcSet(fr->chunk, at, 0, &c->svals[i]); if (isRef(c->svals[i])) holdTemp(c->svals[i], &fr->scope->temp); PUSH(c->svals[i]); }
            else {
                Value x = op == OP_SetStaticField ? sp[-1] : POP();
                Value old = c->svals[i];
                {   /* (the checks of the declaration: VM SetStaticField / SetStaticFieldOnInit - the unit, the kind, the type, a typed array) */
                    if (!vmFieldStore(vm, &x, vmFieldInfo(c, name, NULL), name, Undef(), &fr->scope->temp, false)) goto checked;
                    if (op == OP_SetStaticField) sp[-1] = x;
                }
                if (FIRE_UNLIKELY(g_isThread)) {   /* (a static field of the main program from a fire thread: a section, rule 10) */
                    bool ss = sectionScopeEnter(true);
                    /* (one of a plugin: a fresh object goes to the plugin's scope, docs/spec/PLUGINS.md) */
                    if (!toMainGlobals(&x, c->plOwn, "A static field")) { sectionScopeExit(ss); goto checked; }
                    old = c->svals[i];
                    retain(x);
                    c->svals[i] = x;
                    release(old);
                    sectionScopeExit(ss);
                    if (op == OP_SetStaticField) sp[-1] = x;
                    break;
                }
                if (FIRE_UNLIKELY(c->plOwn != NULL)) vmPlClaim(vm, x, c->plOwn);   /* (an unclaimed value of a plugin's static field: its scope's) */
                retain(x);
                c->svals[i] = x;
                release(old);
            }
            break;
        }

        staticFailed: {
            CHECK();
            if (ip[-5] == OP_GetStaticField) { PUSH(gives); adopt(gives, &fr->scope->temp); }
            else if (ip[-5] == OP_SetStaticFieldOnInit) sp--;
            break;
        }

        /* ---- the checks of declarations ---- */
        VM_OP(GuardLocal) {
            uint32_t slot = U16(ip), tag = ip[2];
            const char* what = KNAME(U16(ip + 3));
            uint32_t required = ((tag & 0x7F) + 1) | (tag & 0x80);
            ip += 7;
            if (slot < fr->scope->hi) { if (vmGuardFits(&fr->scope->slots[slot], required)) NEXT; SYNC(); if (vmGuard(&fr->scope->slots[slot], required, what, true)) goto checked; }
            break;
        }
        VM_OP(GuardTop) {
            uint32_t required = (uint32_t)ip[0] + 1;
            const char* what = KNAME(U16(ip + 1));
            ip += 3;
            if (vmGuardFits(&sp[-1], required)) NEXT;
            SYNC();
            if (vmGuard(&sp[-1], required, what, false)) goto checked;
            break;
        }
        case OP_GuardTopType: case OP_GuardLocalType: {
            const uint8_t* at = ip - 1;
            const char* spec;
            const char* what;
            Value* v;
            VmSpec* plain;   /* (kept at the place in the code once a value passed: the declared type, when it is one vmSpecPasses can decide) */
            bool hit, object;
            if (op == OP_GuardTopType) { spec = KNAME(U16(ip)); what = KNAME(U16(ip + 2)); v = &sp[-1]; ip += 4; }
            else { uint32_t slot = U16(ip); spec = KNAME(U16(ip + 2)); what = KNAME(U16(ip + 4)); ip += 6; v = slot < fr->scope->hi ? &fr->scope->slots[slot] : NULL; }
            plain = (VmSpec*)vmIc(fr->chunk, at, 0, prog, &hit);
            if (FIRE_LIKELY(hit) && v && vmSpecPasses(plain, *v)) break;
            SYNC();
            if (spec && spec[0] == '\x07') {   /* (the class is proven: only a destroyed object - SPEC 2.5) */
                if (v && v->kind == K_Class && !leafAlive(*v)) { destroyedError(*v); goto checked; }
                break;
            }
            if (spec && spec[0] == '\x06') {   /* (`trust x`, a `defined` field that may have no object yet - SPEC 8.10b) */
                if (v && v->kind == K_Undefined) { fireError("ArgumentException", what); goto checked; }
                break;
            }
            if (spec && spec[0] == '\x10') {   /* (`&x`: what the variable is declared as - SPEC 8.3) */
                if (v && v->kind == K_PtrVar) {
                    if (spec[1] == 'T') {
                        const char* e = strchr(spec, '\x11');
                        *v = vmVarPtr(vm, *v, spec, vmTArgsOf(vm, fr, NULL, vmIntern(prog, spec + 2, (size_t)(e - spec - 2))), what);
                    }
                    else if (spec[1] == '=' || spec[1] == '[') *v = vmVarPtr(vm, *v, spec, NULL, what);
                    else v->reserved |= (uint16_t)atoi(spec + 1);
                }
                break;
            }
            if (spec && spec[0] == '\x08') {   /* (the loop variable of `foreach`: a destroyed element passes, as enumerating gives it - SPEC 2.5) */
                if (v && v->kind == K_Class && !leafAlive(*v)) break;
                spec++;
            }
            if (spec && spec[0] == '\x0f') {   /* (the result of a native: no string is made of another value, `undefined` takes nothing else - SPEC 8.1) */
                VmSpec* ns = vmSpec(vm, ++spec);
                size_t an = strlen(ns->alts);
                bool fits;
                if (v->kind == K_Undefined) fits = !ns->nonNull;
                else if (!strcmp(ns->alts, "string")) fits = v->kind == K_String;
                else if (!strcmp(ns->alts, "word")) fits = v->kind == K_Word;
                else if (!strcmp(ns->alts, "undefined")) fits = false;
                else if (!strcmp(ns->alts, "any[]")) fits = arrIsAny(*v);
                else if ((an > 2 && ns->alts[an - 1] == ']') || !strncmp(ns->alts, "lambda/", 7)) fits = vmHoldsAlts(vm, *v, ns->alts);
                else {   /* (a class, an interface, an enum: as a declaration of that type) */
                    if (vmGuardType(vm, v, spec, fr->self, fr->ctargs, what, false)) goto checked;
                    break;
                }
                if (fits) break;
                guardNativeFailed(*v, ns->display, what);
                goto checked;
            }
            if (spec && spec[0] == '\x05') {   /* (what a sum of `T`s gives) */
                spec++;
                if (v && vmComputedOf(vm, v, spec, fr->self, fr->ctargs)) break;
            }
            if (op == OP_GuardLocalType && v && v->kind == K_Array && spec && vmFreshDefined(vm, *v, spec, fr->self, fr->ctargs, &fr->scope->own)) break;
            object = v && v->kind == K_Class;
            if (v && spec && vmGuardType(vm, v, spec, fr->self, fr->ctargs, what, op == OP_GuardLocalType)) goto checked;
            if (!hit && object && spec && KNAME(U16(at + (op == OP_GuardTopType ? 1 : 3)))[0] != '\x05') {   /* (\x05: a sum of `T`s is asked first) */
                plain = vmSpec(vm, spec);
                if (plain->typeParam < 0 && !plain->targs) vmIcSet(fr->chunk, at, 0, plain);
            }
            break;
        }
        case OP_CheckWhere: {
            const char* text = KNAME(U16(ip));
            ip += 2;
            SYNC();
            if (!vmCheckWhere(vm, fr, text)) goto checked;
            break;
        }
        VM_OP(CheckUnit) {
            const char* unitText = KNAME(U16(ip));
            bool hit;
            VmDemand* d = (VmDemand*)vmIc(fr->chunk, ip - 1, 0, prog, &hit);   /* (the demand of the text, once looked up) */
            if (FIRE_LIKELY(hit)) { if (sp[-1].unit == d->unit && !d->any && (sp[-1].kind == K_Float || (!d->toFloat && sp[-1].kind == K_Int))) { ip += 2; NEXT; } }
            else if (unitText) { SYNC(); vmIcSet(fr->chunk, ip - 1, 0, vmDemand(vm, unitText)); }
            ip += 2;
            SYNC();
            if (unitText) { sp[-1] = vmAdaptUnit(vm, sp[-1], unitText); CHECK(); }
            break;
        }
        case OP_RequireRefParam: {
            uint32_t slot = U16(ip);
            const char* name = KNAME(U16(ip + 2));
            ip += 4;
            SYNC();
            if (slot < fr->scope->hi) {
                const char* d = fr->proto ? vmTypeAt(fr->proto, (int)slot) : NULL;
                if (d && d[0] == '&' && d[1] == 'g' && d[2] && d[3] && fr->scope->slots[slot].wide) {   /* (`ref T`: what `T` is in this call) */
                    VmSpec* rs = vmSpec(vm, d + 3);
                    const char* targ = rs->typeParam < 0 ? NULL : rs->owner[0] ? vmTypeArgOf(vm, fr->self, rs->owner, rs->typeParam) : vmTArgTextAt(fr->ctargs, (uint32_t)rs->typeParam);
                    requireRefTArg(fr->scope->slots[slot], name ? name : "?", targ);
                } else if (d && d[0] == '&') requireRefOf(fr->scope->slots[slot], name ? name : "?", d + 1, vmSigAt(fr->proto, (int)slot));
                else requireRef(fr->scope->slots[slot], name ? name : "?");
                CHECK();
            }
            break;
        }
        case OP_CastTo: {
            const char* t = KNAME(U16(ip));
            Value v = sp[-1];
            ip += 2;
            SYNC();
            if (t[0] == '$' || t[0] == '=') {   /* (`x!T`, `x!T[]`: of what the type parameter stands for) */
                if (v.kind == K_Class && !leafAlive(v)) { destroyedError(v); goto checked; }
                vmCastToParam(vm, fr, &sp[-1], t);
                CHECK();
                break;
            }
            {   size_t tn = strlen(t);
                if (tn > 2 && t[tn - 1] == ']' && t[tn - 2] == '[') { if (!vmArrayCast(v, t)) goto checked; break; }
            }
            if (v.kind == K_Class && !leafAlive(v) && strcmp(t, "class")) { destroyedError(v); goto checked; }
            if (strchr(t, '<')) { if (v.kind != K_Undefined && !vmCastTypeArgs(vm, v, t, fr->self, fr->ctargs)) goto checked; break; }
            if (v.kind != K_Undefined && !vmIsOfName(vm, v, t)) { castFailed(v, t); goto checked; }
            break;
        }
        VM_OP(IsOfType) {
            const char* t = KNAME(U16(ip));
            Value v = sp[-1];
            const uint8_t* at = ip - 1;
            bool hit;
            uintptr_t seen;
            if (v.kind == K_Class && leafAlive(v)) {   /* (an object: what its class is of was asked here before) */
                seen = (uintptr_t)vmIc(fr->chunk, at, asObj(v)->cls, prog, &hit);
                if (hit) { sp[-1] = Bool(seen & 1); ip += 2; NEXT; }
                hit = !strpbrk(t, "<$=[\x01");
                if (hit) { SYNC(); hit = vmIsOfName(vm, v, t); vmIcSet(fr->chunk, at, asObj(v)->cls, (void*)(uintptr_t)(hit ? 1 : 0)); sp[-1] = Bool(hit); ip += 2; NEXT; }
            }
            ip += 2;
            if (v.kind == K_Int || v.kind == K_Float) {
                if (t[0] == 'b' && !strcmp(t, "bool")) { sp[-1] = Bool(false); NEXT; }
                if (t[0] == 'l' && !strcmp(t, "lambda")) { sp[-1] = Bool(false); NEXT; }
            }
            if (t[0] == 'i' && !strcmp(t, "int")) { sp[-1] = Bool(v.kind == K_Int && v.reserved == 0); break; }   /* (as vmIsOfName) */
            if (t[0] == 'f' && !strcmp(t, "float")) { sp[-1] = Bool(v.kind == K_Float); break; }
            if (t[0] == 's' && !strcmp(t, "string")) { sp[-1] = Bool(v.kind == K_String); break; }
            if (!strncmp(t, "lambda\x01", 7)) {   /* (`x is of lambda<int, T>`: "lambda\x01<n>\x01<the text of CheckLambdaTypes>" - TYPING phase 4) */
                const char* desc = strchr(t + 7, '\x01');
                VmLamT r;
                r.vm = vm; r.self = fr->self; r.ctargs = fr->ctargs;
                sp[-1] = Bool(lambdaIsOf(v, atoi(t + 7), desc ? desc + 1 : "", vmLamTRes, &r, vmLamTypeIsOf, vm));
                break;
            }
            if (v.kind == K_Class && !leafAlive(v) && strcmp(t, "class") && strcmp(t, "bool") && strcmp(t, "int") && strcmp(t, "float") && strcmp(t, "char")
                && strcmp(t, "word") && strcmp(t, "string") && strcmp(t, "undefined")) { SYNC(); RAISE(1, destroyedError(v)); }
            if (t[0] == '$' || t[0] == '=') { SYNC(); sp[-1] = Bool(vmIsOfParam(vm, fr, v, t)); break; }   /* (`x is of T`, `x is of T[]`) */
            {   size_t tn = strlen(t);
                /* (`x is of int[8][]`, `x is of Dog[]`: the array cast's test, without its exception; `x is of List<int>`: the class and the type arguments
                 * the object has as it, as the cast checks them - TYPING 5.1) */
                if (tn > 2 && t[tn - 1] == ']' && t[tn - 2] == '[') { sp[-1] = Bool(v.kind != K_Undefined && vmArrayIsOf(v, t)); break; }
                if (strchr(t, '<')) {
                    char tb[400];
                    const char* r = vmWantedTypeArg(vm, t, tn, fr->self, fr->ctargs, tb, sizeof tb);
                    if (!r) r = t;
                    sp[-1] = Bool((v.kind == K_Class || v.kind == K_Array || v.kind == K_Buffer || v.kind == K_String) && vmIsOfName(vm, v, r) && vmObjFitsTText(vm, v, r));
                    break;
                }
            }
            sp[-1] = Bool(vmIsOfName(vm, v, t));
            break;
        }
        case OP_TypeParamIsOf: {
            const char* param = KNAME(U16(ip));
            const char* target = KNAME(U16(ip + 2));
            TArgs ta = vmTArgsOf(vm, fr, NULL, param);
            const char* is = ta && ta[0] ? vmBareTArg(vm, ta[0]->display) : NULL;
            ip += 4;
            {   /* (a number is of its kind, whatever its width and its unit: `T is of int` in a Box<byte>, in a Box<int:m> - typeNameIn the same) */
                TNum num;
                if (is && targNumParse(is, strlen(is), &num)) { PUSH(Bool(!strcmp(target, num.isFloat ? "float" : "int"))); break; }
            }
            PUSH(Bool(is && (vmTypeTextIsOf(vm, is, target) || vmIfaceExtends(vm, is, strcspn(is, "<"), target))));
            break;
        }
        case OP_Trust: break;
        case OP_RawAdd: ip += 5; break;   /* (read by the call, before the method began: vmRawAdd) */
        case OP_FirstValue: {   /* (what a `T v` without a value starts with: undefined, a `defined` type argument with its first value - SPEC 5.8) */
            const char* param = KNAME(U16(ip));
            TArgs ta = vmTArgsOf(vm, fr, NULL, param);
            const char* targ = ta && ta[0] ? ta[0]->display : NULL;
            Value v;
            ip += 2;
            SYNC();
            if (!targ || targ[0] != '!') { PUSH(Undef()); break; }
            if (vmFirstPlain(vm, targ + 1, &v)) { PUSH(v); break; }
            { char shown[300]; vmTArgDisplay(targ, shown, sizeof shown); fireNoFirstValue(shown); RAISE(0, Undef()); }   /* (an object has none) */
        }
        case OP_FrozenCheck: { uint32_t m = *ip++; SYNC(); if (m == 1) frozenRequire(sp[-1]); else (void)frozenCheckV(sp[-1]); CHECK(); break; }
        case OP_InitNext: vm->initNext = true; break;

        /* ---- arrays ---- */
        case OP_NewArray: {
            Value n = sp[-1];
            SYNC();
            {   /* (`new byte[n]`, `new word[n]`: a buffer - the TypeArray behind it) */
                const uint8_t* t = ip;
                if (t[0] == OP_TypeArray && t[2] == 1 && ((t[1] & 0x3F) == 11 || (t[1] & 0x3F) == 12)) {
                    if ((t[1] & 0x3F) == 11) sp[-1] = n.kind == K_Int && n.i < 0 ? sizeError(n.i, false) : newBuffer(n, &fr->scope->temp);
                    else sp[-1] = newWordBuffer(n, &fr->scope->temp);
                    CHECK();
                    ip = t + 5;
                    break;
                }
                /* (`new int[n]`, `new Dog[n]`: the typed array at once - its elements are the zero of the type: 0, "", an enum's first value) */
                if (t[0] == OP_TypeArray && t[2] == 1) {
                    uint32_t elem = t[1] & 0x3F, unitIdx = U16(t + 3), unit = 0;
                    uint8_t fl = (uint8_t)(((t[1] & 0x40) ? TU_DEFINED : 0) | ((t[1] & 0x80) ? TU_FROZEN : 0));
                    Value unitText = vmConstStrUtf8(prog, "(no unit)");
                    const char* txt = unitIdx != 0xFFFF && unitIdx < fr->chunk->nk ? fr->chunk->kname[unitIdx] : NULL;
                    bool ok = true;
                    if (elem == 13) {
                        uint32_t ac = txt ? vmArrClassOf(vm, txt) : 0;
                        if (!ac) ok = false; else { unit = ac; fl |= 16; unitText = vmConstStrUtf8(prog, g_vmArrClasses[ac - 1].display); }
                    } else if (txt) {
                        VmDemand* d = vmDemand(vm, txt);
                        if (d->any) { fl |= 4; unitText = vmConstStrUtf8(prog, "any"); }
                        else { unit = d->unit; unitText = d->display; fl |= d->dimensionOnly ? 3 : 1; }
                    }
                    if (ok && elem >= 1 && (elem <= 10 || FIRE_IS_W64(elem))) {
                        sp[-1] = newTypedArray(n, (uint8_t)elem, unit, fl, unitText, &fr->scope->temp);
                        CHECK();
                        ip = t + 5;
                        break;
                    }
                }
            }
            sp[-1] = newArray(n, &fr->scope->temp);
            CHECK();
            break;
        }
        case OP_MakeBuffer: { SYNC(); sp[-1] = newBuffer(sp[-1], &fr->scope->temp); CHECK(); break; }
        case OP_MakeArrayLiteral: {
            uint32_t count = U16(ip), i;
            Arr* a;
            ip += 2;
            SYNC();
            a = allocArr(count, &fr->scope->temp);
            sp -= count;
            for (i = 0; i < count; i++) { arrItems(a)[i] = sp[i]; retain(sp[i]); }
            PUSH(ArrV(a));
            claimElements(ArrV(a), &fr->scope->temp);
            break;
        }
        case OP_MakeArrayLiteralParts: {
            uint32_t count = U16(ip), mask = U16(ip + 2) | (U16(ip + 4) << 16), i;
            Arr* a;
            ip += 6;
            SYNC();
            a = allocArr(count, &fr->scope->temp);
            sp -= count;
            for (i = 0; i < count; i++) { arrItems(a)[i] = sp[i]; retain(sp[i]); }
            for (i = 0; i < count && i < 32; i++) if ((mask >> i) & 1) attachPart(ArrV(a), arrItems(a)[i]);
            PUSH(ArrV(a));
            claimElements(ArrV(a), &fr->scope->temp);
            break;
        }
        case OP_ArrayLiteralPart: {
            uint32_t at = U16(ip) | (U16(ip + 2) << 16), count = U16(ip + 4);
            ip += 6;
            SYNC();
            sp -= count;
            arrayLiteralPart(sp[-1], sp, at, count, &fr->scope->temp);
            break;
        }
        case OP_NewJagged: {
            uint32_t ranks = *ip++;
            Value r;
            SYNC();
            sp -= ranks;
            r = newJaggedV(sp, (int)ranks, &fr->scope->temp);
            CHECK();
            PUSH(r);
            break;
        }
        case OP_TypeArray: {
            /* ArrayElem: the type in the low 6 bits (11 U8: a byte buffer, 12 Word, 13 Class), 0x40 defined */
            uint32_t code = ip[0], rank = ip[1], unitIdx = U16(ip + 2);
            ip += 4;
            SYNC();
            vmTypeArrayCode(vm, &sp[-1], code, rank, unitIdx != 0xFFFF && unitIdx < fr->chunk->nk ? fr->chunk->kname[unitIdx] : NULL, &fr->scope->temp, (rank & 0x10) ? vmOwnSeen(fr, ip - 1) : NULL, fr->self, fr->ctargs);
            CHECK();
            break;
        }
        case OP_TypeArrayOfParam: {
            const char* t = KNAME(U16(ip));
            ip += 2;
            SYNC();
            if (t && (t[0] == '[' || (t[0] == '$' && t[1] == '='))) vmTypeArrayOfValue(vm, fr, sp, t); else vmTypeArrayOfParam(vm, sp[-1], t, fr->self, fr->ctargs);
            CHECK();
            break;
        }
        VM_OP(ArrayGet) {
            Value i = sp[-1], a = sp[-2];
            if (a.kind == K_Class) {
                const uint8_t* at = ip - 1;
                VmClass* c;
                VmProto* g;
                bool hit;
                VmDirect* d;
                SYNC();
                if (!leafAlive(a)) RAISE(2, destroyedError(a));
                d = (VmDirect*)vmIc(fr->chunk, at, asObj(a)->cls, prog, &hit);
                if (FIRE_LIKELY(hit)) {   /* (an operator[] that reads an element of its array: the element) */
                    Value e;
                    if (d->field >= 0 && !g_vmLook.any && !g_isThread && vmDirectAt(d, a, i, &e)) {
                        sp--;
                        sp[-1] = e;
                        if (isRef(e)) holdTemp(e, &fr->scope->temp);
                        NEXT;
                    }
                    g = d->proto->aside == 1 ? vmSpecializationFor(vm, d->proto, a, &sp[-1], 1) : d->proto;
                    if (vmPushQuick(vm, fr, g, 1, 1, a, FR_CALL)) { ENTER(); NEXT; }
                    vmPushCall(vm, g, 1, 1, a, FR_CALL);
                    if (g_unwind.active) goto unwind;
                    RELOAD();
                    NEXT;
                }
                c = vmClassOfValue(vm, a);
                g = c ? vmFindMethod(vm, c, vmName(prog, "GetIndex"), 1, &sp[-1], a, NULL) : NULL;
                if (!g) RAISE(2, missingMethod(a, "GetIndex", 1));
                if (!vmCandidates(prog, c, vmName(prog, "GetIndex"), 1)->runtimeChoice) vmIcSet(fr->chunk, at, asObj(a)->cls, vmDirectOf(vm, c, g, a, VD_AT));
                vmPushCall(vm, g, 1, 1, a, FR_CALL);
                if (g_unwind.active) goto unwind;
                RELOAD();
                break;
            }
            SYNC();
            if (FIRE_LIKELY(a.kind == K_Array && VM_INT(&i) && leafAlive(a) && !g_isThread)) {   /* (the usual element: no call, nothing can go wrong) */
                Arr* arr = arrOf(a);
                if (FIRE_LIKELY((uint64_t)i.i < arr->length)) {
                    sp--;
                    sp[-1] = arrElemGet(arr, (FireLen)i.i);
                    if (isRef(sp[-1])) holdTemp(sp[-1], &fr->scope->temp);
                    NEXT;
                }
            }
            sp[-2] = arrayGet(a, i);
            sp--;
            CHECK();
            if (isRef(sp[-1])) holdTemp(sp[-1], &fr->scope->temp);
            break;
        }
        /* ---- `foreach` by an index: [collection, number, index] - the number is -1 with an enumerator (forge: CompileForeach). Of an object
         * the `unit` of the number is the slot of its array + 1 (both numbers are never seen by the program) ---- */
        case OP_ForeachBegin: {
            const uint8_t* at = ip - 1;
            Value v = sp[-1];
            uint32_t to = U16(ip + 6);
            bool ok = false;
            if (v.kind == K_Array || v.kind == K_Buffer) {
                int64_t n;   /* (the whole length, also where the program's `int` does not count so far) */
                if (FIRE_LIKELY(foreachArray(v, &n))) { Value count = Int(0); count.i = n; ok = true; PUSH(count); }
            }
            else if (v.kind == K_Class && U16(ip) != 0xFFFF && leafAlive(v) && !(asObj(v)->h.flags & 8) && !(g_isThread && g_secDepth == 0 && g_domainOn && sharedValue(v))) {
                /* (a shared object of a thread outside a section, and an actor: the call of GetEnumerator goes where it has to) */
                bool hit;
                intptr_t place = (intptr_t)vmIc(fr->chunk, at, asObj(v)->cls, prog, &hit);
                if (!hit) {
                    VmClass* c = vmClassOf(vm, asObj(v)->cls);
                    uint32_t count = U16(ip + 4);
                    place = c ? vmRawPlace(prog, c, KNAME(U16(ip)), KNAME(U16(ip + 2)), count == 0xFFFF ? NULL : KNAME(count)) : -1;
                    vmIcSet(fr->chunk, at, asObj(v)->cls, (void*)place);
                }
                if (place >= 0) {
                    Value a = objFields(asObj(v))[place >> 16];
                    if ((a.kind == K_Array || a.kind == K_Buffer) && leafAlive(a)) {
                        Value n = Int(0);
                        if ((place & 0xFFFF) == 0xFFFF) foreachArray(a, &n.i); else n = objFields(asObj(v))[place & 0xFFFF];
                        if (n.kind == K_Int) { ok = true; if (n.i < 0) n.i = 0; n.reserved = 0; n.unit = (uint32_t)(place >> 16) + 1; PUSH(n); }
                    }
                }
            }
            if (!ok) { ip += 8; break; }
            PUSH(Int(0));
            ip = fr->chunk->code + to;
            break;
        }
        VM_OP(ForeachNext)
            if (FIRE_LIKELY(sp[-2].i >= 0)) { ip = fr->chunk->code + (sp[-1].i < sp[-2].i ? U16(ip) : U16(ip + 2)); NEXT; }
            ip += 4;
            sp[0] = sp[-3];
            sp++;
            break;
        VM_OP(ForeachItem) {
            Value a = sp[-3];
            if (FIRE_UNLIKELY(sp[-2].i < 0)) { ip += 2; PUSH(a); break; }
            SYNC();
            if (a.kind == K_Class) {   /* (the array through the field every time: a collection that grows replaces it) */
                if (FIRE_UNLIKELY(!leafAlive(a))) { a = destroyedError(a); CHECK(); goto foreachGives; }
                a = objFields(asObj(a))[sp[-2].unit - 1];
            }
            a = arrayGetQ(a, sp[-1]);
            CHECK();
        foreachGives:
            sp[-1].i++;
            PUSH(a);
            if (isRef(a)) holdTemp(a, &fr->scope->temp);
            ip = fr->chunk->code + U16(ip);
            NEXT;
        }
        VM_OP(ArraySet) {
            Value v = sp[-1], i = sp[-2], a = sp[-3];
            if (a.kind == K_Class) {
                const uint8_t* at = ip - 1;
                VmClass* c;
                VmProto* s;
                VmDirect* d;
                bool hit;
                SYNC();
                if (!leafAlive(a)) { destroyedError(a); goto elementFailed; }
                d = (VmDirect*)vmIc(fr->chunk, at, asObj(a)->cls, prog, &hit);
                if (FIRE_LIKELY(hit)) {
                    if (d->proto->nspecs != 0 && FIRE_UNLIKELY(d->targs != (const void*)objTArgs(asObj(a)))) {
                        d = vmDirectOf(vm, d->c, d->proto, a, VD_PUT);
                        fr->chunk->icPtr[at - fr->chunk->code] = d;
                    }
                    /* (a List<int>, a List<float>: the number goes into the array of the list, as its operator[] would put it there) */
                    if (d->field >= 0 && !g_vmLook.any && !g_isThread && VM_INT(&i) && vmPlain(&v, (d->guard & 0x1F) == 2 ? K_Int : K_Float)) {
                        Value items = objFields(asObj(a))[d->field];
                        if (items.kind == K_Array && leafAlive(items) && (uint64_t)i.i < arrOf(items)->length && arrOf(items)->typed && arrOf(items)->typed->packed) {
                            arraySet(items, i, v);
                            sp -= 2;
                            sp[-1] = v;
                            CHECK();
                            NEXT;
                        }
                    }
                    s = d->proto;
                    goto callSetIndex;
                }
                c = vmClassOfValue(vm, a);
                s = c ? vmFindMethod(vm, c, vmName(prog, "SetIndex"), 2, &sp[-2], a, NULL) : NULL;
                if (!s) { missingMethod(a, "SetIndex", 2); goto elementFailed; }
                if (!vmCandidates(prog, c, vmName(prog, "SetIndex"), 2)->runtimeChoice) vmIcSet(fr->chunk, at, asObj(a)->cls, vmDirectOf(vm, c, s, a, VD_PUT));
            callSetIndex:
                vm->copyMask = 4u | (4u << 4);   /* (the key and the value are slots of the container: an unclaimed one belongs to the call - VM adoptUnclaimed, SPEC 2.1) */
                if (s->aside == 1) s = vmSpecializationFor(vm, s, a, &sp[-2], 2);
                if (vmPushQuick(vm, fr, s, 2, 1, a, FR_CALL)) { ENTER(); fr->retMode = RM_VALUE; fr->after = v; NEXT; }
                vmPushCall(vm, s, 2, 1, a, FR_CALL);
                if (g_unwind.active) goto unwind;
                vm->frames[vm->nframes - 1].retMode = RM_VALUE;
                vm->frames[vm->nframes - 1].after = v;
                RELOAD();
                break;
            }
            SYNC();
            if (FIRE_UNLIKELY(g_isThread) && g_domainOn) {
                bool ss = sectionScopeEnterV(a);
                if (sharedValue(a) && !toMainHolder(a, &v, "An element of an array of the globals")) { sectionScopeExit(ss); goto elementFailed; }
                sp[-3] = arraySet(a, i, v);
                sectionScopeExit(ss);
            } else sp[-3] = arraySetQ(a, i, v);
            sp -= 2;
            CHECK();
            if (FIRE_UNLIKELY(prog->mode == 0) && v.kind == K_Class && a.kind == K_Array) { if (VM_BLOCKS_OF(fr->chunk)) vmOwnAt(vm, fr, ip - 1, 0); vmDgNote(vm, v, a, NULL); }   /* (Debug, see SetField) */
            break;
        elementFailed:
            CHECK();
            sp[-3] = v;
            sp -= 2;
            break;
        }
        case OP_CheckElementWidth: {   /* [array, index, value]: the value fits the element's width (TYPING 8 phase 4; checkElementWidth) */
            Value a = sp[-3];
            if (a.kind == K_Buffer || a.kind == K_Array) { SYNC(); sp[-1] = checkElementWidth(a, sp[-1]); CHECK(); }
            break;
        }
        case OP_IncDecIndex: {
            bool inc = (ip[0] & 1) != 0, prefix = ip[1] != 0, checked = (ip[0] & 2) != 0;
            int cut = ip[0] >> 2;
            Value i = sp[-1], a = sp[-2], old, nv;
            ip += 2;
            SYNC();
            if (FIRE_UNLIKELY(a.kind == K_Class)) {   /* (`list[i]++`: its GetIndex and SetIndex, the target evaluated once) */
                Value set[2];
                VmClass* c = vmClassOfValue(vm, a);
                VmProto* p;
                if (!leafAlive(a)) RAISE(2, destroyedError(a));
                p = c ? vmFindMethod(vm, c, vmName(prog, "GetIndex"), 1, &i, a, NULL) : NULL;
                if (!p) RAISE(2, missingMethod(a, "GetIndex", 1));
                old = vmCallNested(vm, p, 1, &i, a, FR_NESTED);
                if (g_unwind.active) goto unwind;
                adopt(old, &fr->scope->temp);
                nv = checked ? fire_step(old, !inc, &fr->scope->temp) : fire_stepCut(old, !inc, cut);
                CHECK();
                set[0] = i; set[1] = nv;
                p = vmFindMethod(vm, c, vmName(prog, "SetIndex"), 2, set, a, NULL);
                if (!p) RAISE(2, missingMethod(a, "SetIndex", 2));
                release(vmCallNested(vm, p, 2, set, a, FR_NESTED));
                if (g_unwind.active) goto unwind;
                sp -= 2;
                PUSH(prefix ? nv : old);
                break;
            }
            old = arrayGet(a, i);
            CHECK();
            if (checked) {
                nv = fire_step(old, !inc, &fr->scope->temp);
                CHECK();
                if ((a.kind == K_Buffer || a.kind == K_Array) && nv.kind != K_Float) { nv = checkElementWidth(a, nv); CHECK(); }
            } else {
                nv = fire_stepCut(old, !inc, cut);
                CHECK();
            }
            nv = arraySet(a, i, nv);
            CHECK();
            sp -= 2;
            PUSH(prefix ? nv : old);
            break;
        }

        /* ---- pointers ---- */
        case OP_AddressOfLocal: {
            VmScope* s = scAncestor(fr->scope, U16(ip));
            uint32_t slot = U16(ip + 2);
            ip += 4;
            if (!s->pinned) scPin(s, slot, fr->chunk, 1);
            PUSH(PtrV(scSlot(s, slot)));
            break;
        }
        case OP_AddressOfGlobal: {
            uint32_t slot = U16(ip);
            Vm* of = slot < vm->sharedCount ? vm->top : vm;
            ip += 2;
            if (!of->global->pinned) scPin(of->global, slot, of->frames[0].chunk, 2);
            PUSH(slot < vm->sharedCount ? GlobalPtrV(scSlot(of->global, slot)) : PtrV(scSlot(of->global, slot)));
            break;
        }
        case OP_AddressOfStatic: {
            VmClass* c = vmClassNamed(prog, KNAME(U16(ip)));
            const char* name = KNAME(U16(ip + 2));
            VmClass* declaring = NULL;
            VmFieldInfo* fi;
            Value p;
            int32_t i;
            ip += 4;
            SYNC();
            if (!c || (i = vmStaticIndex(&c, name)) < 0) {
                char text[300];
                snprintf(text, sizeof text, c ? "'%s' has no static field '%s'." : "Class '%s' not found.", KNAME(U16(ip - 4)), name);
                RAISE(0, fireError("MissingMemberException", text));
            }
            fi = (VmFieldInfo*)vmFieldInfo(c, name, &declaring);
            if (!PERF && fi && fi->access && !vmAccessAllowed(fr->chunk, declaring, fi->access)) RAISE(0, vmAccessDenied("Static field", name, declaring, fi->access, "accessed"));
            p = GlobalPtrV(&c->svals[i]);   /* (a fire thread writes it in a section, like a global variable) */
            {
                FireFieldPtr* d = vmFieldPtrOf(vm, fi);
                PUSH(d ? fieldPtrV(p, d) : p);
            }
            break;
        }
        case OP_AddressOfField: {
            const char* name = KNAME(U16(ip));
            Value v = sp[-1];
            VmClass* c = vmClassOfValue(vm, v);
            int32_t idx;
            ip += 2;
            SYNC();
            if (!c) RAISE(1, missingField(v, name));
            if (!leafAlive(v)) RAISE(1, destroyedError(v));
            idx = vmFieldIndex(c, name);
            if (idx < 0) RAISE(1, missingField(v, name));
            if (*ip == OP_GuardTopType && KNAME(U16(ip + 1)) && KNAME(U16(ip + 1))[0] == '\x10') {   /* (`&obj.x` of an `unsafe` block, no `ref`: `*p = v` is the assignment to the field - SPEC 8.3) */
                VmFieldInfo* fi = (VmFieldInfo*)vmFieldInfo(c, name, NULL);
                if (fi) { sp[-1] = fieldPtrPut(objFieldPtr(asObj(v), &objFields(asObj(v))[idx], NULL), v, &fi->putPtrs, name, vmPtrPut, 0, fi->access ? fr->chunk : NULL); break; }
            }
            {   /* (a field declared `defined`: a K_PtrField - what goes through it is checked like an assignment to the field, CppGenerator FieldPtrExpr) */
                FireFieldPtr* d = vmFieldPtrOf(vm, (VmFieldInfo*)vmFieldInfo(c, name, NULL));
                sp[-1] = objFieldPtr(asObj(v), &objFields(asObj(v))[idx], d);
            }
            break;
        }
        case OP_AddressOfIndex: { Value i = POP(); SYNC(); sp[-1] = addressOfIndex(sp[-1], i); CHECK(); break; }
        case OP_PtrRead: { SYNC(); sp[-1] = ptrRead(sp[-1]); CHECK(); break; }
        case OP_PtrWrite: { Value v = POP(); SYNC(); ptrWrite(sp[-1], v); CHECK(); sp[-1] = v; break; }

        /* ---- probes (reflection) ---- */
        case OP_Probe: {   /* (stack: target, handler -> the handle) */
            const char* member = KNAME(U16(ip));
            uint32_t flags = ip[2];
            Value handler = POP(), r;
            ip += 3;
            SYNC();
            if (!vmOpProbe(vm, sp[-1], member, flags, handler, &r)) RAISE(1, Undef());
            sp[-1] = r;
            break;
        }
        case OP_SilenceMember: {
            const char* member = ip[2] ? NULL : KNAME(U16(ip));
            Value target = POP();
            ip += 3;
            SYNC();
            if (!vmOpSilenceMember(target, member)) goto checked;
            break;
        }
        case OP_SilenceValue: { Value v = POP(); SYNC(); if (!vmOpSilenceValue(v)) goto checked; break; }

        /* ---- exceptions ---- */
        case OP_RegisterHandler: {
            VmHandlerT* t = &fr->chunk->handlers[U16(ip)];
            VmHandlerRec* r = (VmHandlerRec*)fire_malloc(sizeof(VmHandlerRec));
            ip += 2;
            if (!r) outOfMemory();
            if (!t->resolved) vmResolveHandler(vm, fr->chunk, t);
            r->vm = vm; r->t = t; r->frame = vm->nframes - 1; r->scope = fr->scope; r->sp = (uint32_t)(sp - st); r->lastTemp = fr->scope->temp.tail; r->extraExits = 0; r->inCatch = false; r->ncarry = 0; r->stepped = false; r->deferred = NULL; r->exitChunk = NULL; r->exitIp = NULL;
            r->h.fn = vmCatchFn; r->h.ctx = r; r->h.info = &t->info;
            pushHandler(&r->h);
            break;
        }
        case OP_UnregisterHandler: {
            VmHandlerRec* r;
            /* (the end of a `try` block: memory that ran out in it is thrown in it - the generated code polls here too, fire_oomPoll) */
            if (FIRE_UNLIKELY(g_guard & FIRE_GUARD_OOM)) { SYNC(); fire_guardTrip(); CHECK(); }
            r = (VmHandlerRec*)g_handlers;
            if (FIRE_UNLIKELY(fr->catchEnded & 1)) {   /* (break/continue out of a catch: the next try it leaves - its own finally's handler, or one of the frame below) */
                if (r) { bool ours = r->h.fn == vmCatchFn; popHandler(); if (ours) free(r); }
                break;
            }
            if (r && r->h.fn == vmCatchFn && r->frame == vm->nframes - 1) { popHandler(); free(r); }
            break;
        }
        case OP_Throw: {
            Value x = POP();
            SYNC();
            throwAt(x, &fr->scope->temp);
            if (FIRE_UNLIKELY(g_unwind.kind == UW_RESUMED) && !fire_resumeWanted()) resumedGo();   /* (a statement: it goes on behind itself) */
            CHECK();
            PUSH(Undef());
            break;
        }
        case OP_ResumeException: { Value v = POP(), e = POP(); SYNC(); resumeValue(e, v); CHECK(); PUSH(Undef()); break; }   /* (a program file from before the feature level Resumes) */
        case OP_Resume: { Value e = POP(); SYNC(); resumeThrow(e); CHECK(); PUSH(Undef()); break; }
        case OP_ClearPendingResume: { Value e = POP(); clearPending(e); break; }
        case OP_EnterFinallyNormal: PUSH(Undef()); PUSH(Int(FIN_K_NORMAL)); break;
        case OP_FinallyHold: {   /* the start (0) / the normal end (1) of the block of a finally, on the completion [payload, kind]: the exception that travels belongs to its scope meanwhile */
            uint32_t mode = *ip++;
            if (sp[-1].i == FIN_K_THROW || sp[-1].i == FIN_K_RETURN) finallyHold(sp[-2], &fr->scope->own, mode == 0);
            break;
        }
        case OP_PushJump: { uint32_t to = U16(ip); ip += 2; PUSH(IntNative((int64_t)to)); PUSH(Int(FIN_K_JUMP)); break; }
        case OP_EndFinally: {
            Value kind = POP(), payload = POP();
            SYNC();
            switch ((int)kind.i) {
                case FIN_K_THROW: throwValue(payload, false); CHECK(); break;
                case FIN_K_JUMP: ip = fr->chunk->code + payload.i; break;
                case FIN_K_LEAVE: startLeave(); goto unwind;   /* (leave/terminate passed through: it goes on after the finally) */
                case FIN_K_RETURN: {
                    if (vmReturnFinally(vm, fr, payload, true)) { RELOAD(); break; }
                    if (fr->kind == FR_CATCH) {   /* (the finally of a try inside a catch block: the return leaves the catch block too - VM_C.md) */
                        vmCatchReturn(vm, fr, payload);
                        goto unwind;
                    }
                    {   /* (the count it carried through the finally goes once vmReturn counted it for its trip) */
                        bool more = vmReturn(vm, payload, base);
                        release(payload);
                        if (!more) return;
                    }
                    RELOAD();
                    goto afterReturn;
                }
                default: break;
            }
            break;
        }

        /* ---- threads, tasks, actors, the end of the program (vm_threads.c) ---- */
        case OP_SetAutoSync: { uint32_t m = *ip++; if (m != GJ_SAFEPOINTS) { g_globalJobs = (uint8_t)m; g_attnMask &= ~(uint32_t)ATTN_SECT; } break; }
        case OP_SetEndWait: { Value t = POP(); SYNC(); fire_setEndWait(t); CHECK(); break; }
        case OP_SetTimeout: { Value t = POP(); SYNC(); setDefaultTimeout(t); CHECK(); break; }
        case OP_SyncGlobals: { int64_t n; SYNC(); n = syncGlobals(); RELOAD(); CHECK(); PUSH(Int(n)); break; }
        case OP_SectionEnter: SYNC(); sectionEnterOp(); break;
        case OP_SectionExit: SYNC(); sectionExitOp(); break;
        case OP_Dedicate: case OP_Undedicate: break;   /* (a fire thread of the VM is a system thread already) */
        case OP_AwaitReply: vm->awaitNext = 1; break;
        case OP_CancelPush: {
            uint32_t f = *ip++, n = f & 0x7F, i;
            Value lv[128];
            for (i = 0; i < n; i++) lv[i] = sp[-(int)n + (int)i];
            if (n == 0) lv[0] = Undef();
            sp -= n;
            SYNC();
            fire_untilPush(lv, n, (f & 0x80) != 0);
            CHECK();
            break;
        }
        case OP_CancelPop: SYNC(); fire_untilPop(); CHECK(); break;
        case OP_Fire: {
            VmProto* body = fr->chunk->fn[U16(ip)];
            uint32_t gs = U16(ip + 2), taking = ip[4], flags = ip[5], handover = ip[6];
            uint32_t with = (flags & 1) == 0 ? 0 : ((flags >> 2) > 1 ? (flags >> 2) : 1);
            bool ok;
            ip += 7;
            SYNC();
            ok = vmFire(vm, fr, body, gs, taking, flags, handover);
            RELOAD();
            sp -= taking + with;
            if (!ok) goto checked;
            break;
        }
        case OP_Sync: { uint32_t f = *ip++; SYNC(); sp[-1] = syncValue(sp[-1], (f & 2) != 0, (f & 1) != 0); CHECK(); break; }
        case OP_Process: { Value v = POP(); SYNC(); processMsg(v, true, &fr->scope->temp); RELOAD(); CHECK(); break; }
        case OP_TryProcess: { Value v = sp[-1]; int n; SYNC(); n = processMsg(v, false, &fr->scope->temp); RELOAD(); CHECK(); sp[-1] = Bool(n > 0); break; }
        case OP_Leave: SYNC(); leaveNow(); goto unwind;
        case OP_Terminate: { Value code = POP(); SYNC(); terminateNow(code); goto unwind; }
        case OP_RegisterThreadsCatch: case OP_RegisterTerminateCatch: {
            VmProto* h = fr->chunk->fn[U16(ip)];
            bool threads = op == OP_RegisterThreadsCatch;
            const char* type = threads && ip[2] ? KNAME(U16(ip + 3)) : NULL;
            ip += threads ? (ip[2] ? 5 : 3) : 2;   /* (the type only with the flag: OpInfo) */
            vmRegisterCatch(vm, h, threads, type);
            break;
        }
        case OP_PostGlobal: {
            uint32_t f = ip[0], with = ip[1];
            bool ok;
            ip += 2;
            SYNC();
            ok = vmPostGlobal(vm, f, with);
            RELOAD();
            if (!ok) goto checked;
            break;
        }
        case 255: {   /* (g_vmUnwindStub: the safe point at a function's entry started an unwinding, or the call could not begin) */
            Value r = vm->callGives;
            SYNC();
            CHECK();
            vm->callGives = Undef();
            if (!vmReturn(vm, r, base)) { release(r); return; }
            release(r);
            RELOAD();
            goto afterReturn;
        }

        default:
            SYNC();
            vmUnsupported("the opcode", op < sizeof g_vmOpNames / sizeof g_vmOpNames[0] && g_vmOpNames[op] ? g_vmOpNames[op] : "?");
        }
        continue;
    afterReturn:
        /* (an operator of an object stood for a JumpIfNot: its result decides the jump now) */
        if (FIRE_UNLIKELY(fr->catchEnded & 2)) {
            Value c = POP();
            bool t;
            fr->catchEnded &= (uint8_t)~2;
            SYNC();
            t = truthy(c);
            CHECK();
            if (!t) { VM_LOOP_POINT(fr->opJump, 0); ip = fr->chunk->code + fr->opJump; }
        }
        continue;
    checked:   /* (a check or a statement of its own threw) */
        CHECK();
        continue;
    unwind:
        if (g_unwind.kind == UW_RESUMED && g_unwind.active) {
            bool called = vm->callFails;
            vm->callFails = false;
            if (called && !vmUnwind(vm, base)) return;   /* (the frame of a call that could not begin goes: its operands went with it) */
            if (!called && vmLeavesSetter(vm)) { called = true; if (!vmUnwind(vm, base)) return; }   /* (what the setter gets does not fit: the assignment failed) */
            if (vmResumedPlace(vm, called)) { RELOAD(); continue; }
        }
        if (FIRE_UNLIKELY(!g_unwind.active)) fatal("internal error of the VM: an unwinding without a reason.");
        vm->copyMask = 0;
        if (!vmUnwind(vm, base)) return;
        RELOAD();
    }
}

/* ---- the place that threw, when the program goes on behind it (SPEC 7.5) ---- */
/* The place of the operation the frame is at: ResumeAt behind the code of its chunk (forge: programfile.c), NULL: it has none */
static const uint8_t* vmResumePlaceOf(const VmFrame* f) {
    uint32_t n, i, at;
    const uint8_t* p = vmResumeTable(f->chunk, &n);
    if (!p || !f->ip || f->ip < f->chunk->code) return NULL;
    at = (uint32_t)(f->ip - f->chunk->code);
    for (i = 0; i < n; i++, p += 11) if (U16(p) < at && at <= U16(p + 2)) return p;
    return NULL;
}
static bool fire_resumeWanted(void) {
    int32_t at = g_vmCur ? g_vmCur->nframes - (g_vmCur->callFails ? 2 : 1) : -1;
    return at >= 0 && vmResumePlaceOf(&g_vmCur->frames[at]) != NULL;
}
/* the top frame is a setter, or `operator[]` = , in the checks of its parameters */
static bool vmLeavesSetter(Vm* vm) {
    const uint8_t* p = vmResumePlaceOf(&vm->frames[vm->nframes - 1]);
    return p != NULL && p[4] == 4;
}
/* What the call of a setter took of the operands that the place of the assignment counts (compiler2.c StoreEnd) */
static uint32_t vmCallTook(uint8_t op) {
    switch (vmPlainOp(op)) {
        case OP_ArraySet: return 3;
        case OP_SetStaticField: case OP_SetStaticFieldOnInit: return 1;
        default: return 0;
    }
}
/* An operation of the top frame threw and was resumed: its place says how the program goes on (bytecode.c, RP_Value ...). Its operands are still on the stack (vm->sp:
 * SYNC), or went with the frame of a call that could not begin (`called`). false: the exception was thrown again - it unwinds. */
static bool vmResumedPlace(Vm* vm, bool called) {
    VmFrame* f = &vm->frames[vm->nframes - 1];
    const uint8_t* p = vmResumePlaceOf(f);
    uint32_t pops, index, slot;
    Value v;
    vmForgetCall(vm);
    if (!p) { resumedGo(); return true; }
    pops = !called ? p[5] : p[4] == 2 ? p[5] - vmCallTook(f->chunk->code[U16(p)]) : 0; index = U16(p + 6); slot = U16(p + 8);
    if (p[4] == 3) { resumedAgain(); return false; }
    resumedGo();
    f = &vm->frames[vm->nframes - 1];
    v = index < 0xFFFE ? f->chunk->k[index] : Undef();
    if (p[4] == 1) {
        slot = vmSlotAt(f, f->ip - 1, slot);
        if (slot < f->scope->hi) { Value old = f->scope->slots[slot]; f->scope->slots[slot] = v; retain(v); release(old); }
        return true;
    }
    if (p[4] == 5) {   /* (the statement is over: what stands on the stack below it stays) */
        vm->sp = f->spBase + p[5];
        pops = 0;
        f->ip = f->chunk->code + slot;
    }
    else if (p[4] == 2) f->ip = f->chunk->code + slot;
    else if (pops == 0xFE) {   /* (ForeachItem: the element, and the loop goes on with the next) */
        vm->stack[vm->sp - 1].i++;
        f->ip = f->chunk->code + U16(f->ip);
        pops = 0;
    }
    vm->sp -= pops;
    if (index != 0xFFFF) vm->stack[vm->sp++] = v;
    return true;
}

/* Lets go of the handlers that were left by another exception and belong to the frame `from` or one above it. (Those of a frame below wait for their landing: a
 * destructor that runs while an exception passes may catch one of its own, and the scopes of the throw site further down are still there.) */
static void vmFreeDead(Vm* vm, int32_t from) {
    VmHandlerRec** at = &vm->dead;
    while (*at) {
        VmHandlerRec* r = *at;
        if (r->frame < from) { at = &r->nextDead; continue; }
        *at = r->nextDead;
        if (FIRE_UNLIKELY(r->deferred != NULL)) { vmLeaveDeferred(vm, r); at = &vm->dead; }   /* (its destructors may have changed the list) */
        free(r);
    }
}
/* A `resume` goes back to the throw that the handler `to` caught: the scopes of the catch blocks left on the way die now (nothing lands). A handler whose try is around
 * that throw is registered again with `to` (throwValueR: h->prev), it is no dead one: the resumed code is still inside its try. */
static void vmResumeDead(Vm* vm, VmHandlerRec* to) {
    VmHandlerRec** at = &vm->dead;
    while (*at) {
        VmHandlerRec* r = *at;
        Handler* h;
        for (h = to->h.prev; h && h != &r->h; h = h->prev) {}   /* (it stands around the throw that goes on - in the same frame, or in one further out) */
        if (!h && r->frame < to->frame) { at = &r->nextDead; continue; }
        *at = r->nextDead;
        if (r->deferred) { vmLeaveDeferred(vm, r); at = &vm->dead; }
        if (h) { r->inCatch = false; r->extraExits = 0; r->ncarry = 0; } else free(r);
    }
}
/* The unwinding state is set (an exception passes, a catch block left with a jump or a return, a resume): the frames go until the one the target belongs
 * to, like the generated functions return one by one. 1: the run goes on (at the landing place), 0: the base frame of this run is gone - the caller (a catch
 * block's callback, a nested call) goes on unwinding. */
static int vmUnwind(Vm* vm, int32_t base) {
    for (;;) {
        VmFrame* f = &vm->frames[vm->nframes - 1];
        Handler* tg = g_unwind.target;
        VmHandlerRec* rec = tg && tg->fn == vmCatchFn ? (VmHandlerRec*)tg : NULL;
        if (rec && rec->frame == vm->nframes - 1) {
            /* the frame that owns the try (a catch block's pseudo frame too: a try inside a catch block): leave the scopes inside it, land */
            uint8_t kind = g_unwind.kind;
            Value v = g_unwind.value;
            uint32_t label = g_unwind.label, extra = rec->extraExits, ncarry = rec->ncarry, ci;
            Value carry[4];
            int32_t fin = rec->t->finallyAddr;
            bool wasInCatch = rec->inCatch;
            for (ci = 0; ci < ncarry; ci++) carry[ci] = rec->carry[ci];
            vm->sp = rec->sp;
            vmLeaveTo(vm, f, rec->scope);
            if (rec->t->isExpr && kind == UW_JUMP) leaveTempsAfter(&f->scope->temp, rec->lastTemp);
            vmLeaveDeferred(vm, rec);   /* (the catch block's scope: after the throw site's) */
            while (extra) { VmScope* s = f->scope; if (s == f->base || s == vm->global) break; f->scope = s->parent; scLeave(vm, s); extra--; }
            clearUnwind();
            free(rec);
            vmFreeDead(vm, vm->nframes - 1);
            if (FIRE_UNLIKELY(vm->stepped != NULL)) vmFreeStepped(vm, vm->nframes - 1);
            switch (kind) {
                case UW_JUMP:
                    if (extra && f->kind == FR_CATCH) {
                        /* (break/continue out of a catch inside a catch: the jump leaves the outer catch block too - its scope, and what is left of the
                         * exits for the frame below) */
                        VmHandlerRec* outer = f->rec;
                        outer->extraExits += extra - 1;
                        outer->ncarry = ncarry;
                        for (ci = 0; ci < ncarry; ci++) outer->carry[ci] = carry[ci];
                        exitJump(&outer->h, label);
                        continue;
                    }
                    for (ci = 0; ci < ncarry; ci++) vm->stack[vm->sp++] = carry[ci];
                    f->ip = f->chunk->code + label;
                    return 1;
                case UW_RETHROW:
                    if (fin >= 0) {   /* the exception passes this try: its finally runs, EndFinally throws it again */
                        vm->stack[vm->sp++] = v;
                        vm->stack[vm->sp++] = Int(FIN_K_THROW);
                        f->ip = f->chunk->code + fin;
                        return 1;
                    }
                    throwValue(v, false);
                    if (!g_unwind.active) return 1;
                    continue;
                case UW_RETURN:
                    if (fin >= 0 && wasInCatch) {
                        vm->stack[vm->sp++] = v;   /* (with the count of its trip: EndFinally lets go of it) */
                        vm->stack[vm->sp++] = Int(FIN_K_RETURN);
                        f->ip = f->chunk->code + fin;
                        return 1;
                    }
                    if (vmReturnFinally(vm, f, v, true)) return 1;   /* (a try with a finally around this one) */
                    if (f->kind == FR_CATCH) { vmCatchReturn(vm, f, v); continue; }   /* (a try inside a catch block: on out of that one) */
                    {
                        bool more = vmReturn(vm, v, base);
                        release(v);   /* (the count of the trip out of the catch) */
                        return more ? 1 : 0;
                    }
                default: fatal("internal error of the VM: an unwinding of an unknown kind.");
            }
        }
        /* leave/terminate (or the end of a thread by an exception nothing caught) pass through: the finally blocks run (completion 4 - EndFinally
         * starts the leaving again), no catch block matches (CppGenerator Landing: UW_LEAVE) */
        if (g_unwind.kind == UW_LEAVE && f->kind != FR_CATCH) {
            while (g_handlers && g_handlers->fn == vmCatchFn && ((VmHandlerRec*)g_handlers)->frame == vm->nframes - 1) {
                VmHandlerRec* r = (VmHandlerRec*)g_handlers;
                popHandler();
                if (r->t->finallyAddr >= 0 && !r->inCatch) {
                    vm->sp = r->sp;
                    vmLeaveTo(vm, f, r->scope);
                    clearUnwind();
                    vm->stack[vm->sp++] = Undef();
                    vm->stack[vm->sp++] = Int(FIN_K_LEAVE);
                    f->ip = f->chunk->code + r->t->finallyAddr;
                    free(r);
                    vmFreeDead(vm, vm->nframes - 1);
                    if (FIRE_UNLIKELY(vm->stepped != NULL)) vmFreeStepped(vm, vm->nframes - 1);
                    return 1;
                }
                free(r);
            }
        }
        /* a frame above the target: it goes */
        if (f->kind == FR_CATCH && tg == &f->rec->h) { f->rec->exitChunk = f->chunk; f->rec->exitIp = f->ip; }   /* (vm_dangle.c) */
        if (f->kind == FR_CATCH && tg != &f->rec->h && !(g_unwind.kind == UW_RESUME && g_unwind.token == f->rec->token)) {
            /* a catch block left by another exception (or a resume of another throw): nothing comes back to its handler - it goes when the
             * runtime is done with it (after its throwValue returned: at the next landing), unless it still has a finally to run */
            if (!(f->rec->t->finallyAddr >= 0 && tg == &f->rec->h)) { f->rec->nextDead = vm->dead; vm->dead = f->rec; }
        }
        if (f->kind == FR_TOP) {
            /* (the bottom of the script: what nothing caught ends it) */
            vm->sp = 0;
            vmDropHandlers(vm, vm->nframes - 1);
            return 0;
        }
        vm->sp = f->spBase;
        vm->nfin = f->nfin;
        if (FIRE_UNLIKELY(g_acc.top > f->accBase) && f->kind != FR_CATCH) g_acc.top = f->accBase;
        vmFrzInitEnd(f);
        vmDropHandlers(vm, vm->nframes - 1);
        if (FIRE_UNLIKELY(vm->stepped != NULL)) vmFreeStepped(vm, vm->nframes - 1);
        if (f->kind == FR_CATCH && f->scope != f->rec->scope && !(g_unwind.kind == UW_RESUME && g_unwind.token == f->rec->token)) {
            /* (a catch block left by a return or another exception: its own scope dies after the throw site's - its handler keeps it) */
            vmLeaveTo(vm, f, f->base);
            vmBlocksLeave(vm, f, f->ip - 1);
            f->scope = f->rec->scope;
            f->rec->deferred = f->base;
        }
        vmLeaveTo(vm, f, vmStopOf(vm, f));
        if (f->kind == FR_CTOR || f->kind == FR_BASECTOR) ctorEnd(f->self);   /* (a constructor that ended with an exception made no object: no destructor) */
        if (FIRE_UNLIKELY(vm->dead != NULL) && f->kind == FR_CATCH && g_unwind.kind == UW_RESUME && g_unwind.token == f->rec->token) vmResumeDead(vm, f->rec);
        vm->nframes--;
        if (vm->nframes <= base) return 0;
        if (g_unwind.kind == UW_RESUMED) return 1;   /* (one frame: a call that could not begin) */
    }
}
